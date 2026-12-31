/*
 * Ratchets: a note plays 2 .. 8 times, the hits spread evenly over its length. Bank 2 (seqmod.c calls in only when
 * b2_live()). Original 1010music Blackbox, firmware 3.1.9.
 *
 * The count is the note event's +0x14 halfword (value2_lo, which stock uses only on automation events; on a note it
 * is 0, and 0 or 1 = one hit). Saved as the note's "ratchet" attribute (savexml.c), read back by seqmod_ratchet_load.
 * Stock ignores the attribute, so the project plays plain notes there.
 *
 * Stock's note player (FUN_0805d1d8, once a block per playing sequence) plays a due note with FUN_0805cef4 and then
 * books its note-off in the sequence's table (seq + 0x70: 32 entries of 16 bytes, active / chan / voice / off time,
 * the count at seq + 0x270): off = the note-on's time + length x Duty. Its frame, when it asks for the note-on's
 * time (bl 0x08069c44 @0x0805d40a, the hook): the event at sp + 0x30 (count at sp + 0x44), its chan at sp + 8, the
 * scaled length at sp + 0x10, the note-on's time at sp + 0x28 once that call returns.
 *
 * ratchet_note (at that hook): the first hit is the note itself, cut to gate = length x Duty / N; hits 2 .. N go in
 * the pending table, one note length / N apart, with the same gate. ratchet_tick (at the note player's entry, every
 * block): a pending hit whose time is before this block's end plays the way stock plays a note - a still-sounding
 * note of the same voice and chan is cut first (FUN_0805d070) and its entry dropped, then the note-on at the hit's
 * sample in the block, then its note-off booked in the same table. A hit left behind by more than RATCHET_STALE
 * ticks (the transport stopped, the sequence was not played) is dropped rather than played late.
 */
#include <stdint.h>
#include "seqmod.h"
#include "followplay.h"

#define FN(addr) ((addr) | 1u)
#define SEQMOD_OFFSET (0x56800u + 0x3e110u)            /* seqmod.c: the state's place in the master block */

typedef void (*note_on_fn)(uint8_t *seq, uint32_t voice, uint32_t vel, int32_t offset, uint32_t chan, uint32_t a5);
typedef void (*note_off_fn)(uint8_t *seq, uint32_t voice, int32_t a3, uint32_t chan, uint32_t a5);
typedef int32_t (*t2off_fn)(uint8_t *clock, const int64_t *t);
typedef int64_t *(*off2t_fn)(int64_t *out, uint8_t *clock, int32_t offset);

#define fw_note_on   ((note_on_fn)FN(0x0805cef4))
#define fw_note_off  ((note_off_fn)FN(0x0805d070))
#define fw_t2off     ((t2off_fn)FN(0x08069c64))     /* sequencer time -> sample offset in this block */
#define fw_off2t     ((off2t_fn)FN(0x08069c44))     /* sample offset in this block -> sequencer time */

#define SEQ_PLAYING  0xc20
#define PAT_DUTY     0x08        /* float: Duty Cycle */
#define SEQ_OFFS     0x70        /* the note-off table */
#define SEQ_OFFS_N   0x270
#define OFFS_MAX     32

#define F_CHAN       0x08        /* note player's frame */
#define F_LEN        0x10        /* int64: length x Duty, ticks */
#define F_ON         0x28        /* int64: the note-on's time */
#define F_TYPE       0x30
#define F_VEL        0x42
#define F_RATCHET    0x44
#define F_KEPT       0x46        /* MUT's halfword: Rise keeps the note's velocity here (rep_first) */

struct off {                     /* one entry of the note-off table */
    uint8_t active, _r;
    uint16_t chan;
    uint32_t voice;
    int64_t t;
};

static float root(float x)
{
    __asm__("vsqrt.f32 %0, %0" : "+t"(x));              /* bank 2 has no libm */
    return x;
}

/* Bounce: a hit's share of the note, long at both ends, 4 times shorter in the middle (Roi's ear, 2026-12-31) */
static float bounce_w(int i, int n)
{
    float x = (float)(2 * i + 1) / (float)n - 1.0f;
    x = x < 0.0f ? -x : x;
    return 1.0f + 5.0f * x * root(x);
}

void rep_plan(struct rep_plan *p, unsigned f, int32_t whole, int32_t gated, unsigned vel)
{
    int n = (int)rep_count(f), m = n;
    unsigned timing = REP_TIMING(f), shape = REP_SHAPE(f);
    p->n = 1;
    p->at[0] = 0;
    p->gate[0] = gated < 1 ? 1 : gated;
    p->vel[0] = (uint8_t)(vel > 127u ? 127u : vel);
    if (n < 2 || whole / n < 1 || whole > 0x4000000 || gated > 0x4000000)
        return;                                         /* one hit, too short to split, or past 32-bit products (17,000 bars) */
    if (timing == REP_BOUNCE) {
        float sum = 0.0f, t = 0.0f, k;
        for (int i = 0; i < n; i++)
            sum += bounce_w(i, n);
        k = (float)whole / sum;
        for (int i = 0; i < n; i++) {
            float w = bounce_w(i, n);
            p->at[i] = (int32_t)(t * k + 0.5f);
            p->gate[i] = (int32_t)((float)gated / sum * w);
            t += w;
        }
    } else {
        int num = timing == REP_TRIPLET ? 2 : timing == REP_DOTTED ? 3 : 1, den = timing == REP_TRIPLET ? 3 : timing == REP_DOTTED ? 2 : 1;
        int32_t apart = whole / n, gate = gated * num / (n * den);
        m = (n * den + num - 1) / num;                  /* all that start inside the note */
        for (int i = 0; i < m; i++) {
            p->at[i] = timing == REP_STRAIGHT ? i * apart : whole * (i * num) / (n * den);
            p->gate[i] = gate;
        }
        if (m > 1 && p->gate[m - 1] > whole - p->at[m - 1])
            p->gate[m - 1] = whole - p->at[m - 1];      /* the last one ends with the note */
    }
    for (int i = 0; i < m; i++) {
        unsigned v = shape == REP_FADE ? vel * (unsigned)(10 * (m - 1) - 7 * i) / (unsigned)(10 * (m - 1))
                   : shape == REP_RISE ? vel * (unsigned)(3 * (m - 1) + 7 * i) / (unsigned)(10 * (m - 1)) : vel;
        p->vel[i] = (uint8_t)(v < 1u ? 1u : v > 127u ? 127u : v);
        if (p->gate[i] < 1)
            p->gate[i] = 1;
    }
    p->n = m;
}

/* the list: the state's 32, then the ones behind the S950 bank */
static volatile struct rep_more *more_of(seqmod_state_t *s)
{
    uint8_t *mem = (uint8_t *)(uintptr_t)s - SEQMOD_OFFSET;
    volatile struct rep_more *m = (volatile struct rep_more *)(mem + REP_MORE_OFFSET);
    if (m->magic != REP_MORE_MAGIC) {
        for (int i = 0; i < RATCHET_MORE; i++)
            m->hit[i].seq = 0;
        m->magic = REP_MORE_MAGIC;
    }
    return m;
}

void rep_put(seqmod_state_t *s, const void *seq, uint32_t voice, uint16_t chan, uint16_t vel, int64_t t, int32_t gate)
{
    volatile struct rep_hit *h = s->hit;
    int i = 0;
    while (i < RATCHET_HITS && h[i].seq)
        i++;
    if (i == RATCHET_HITS) {
        h = more_of(s)->hit;
        for (i = 0; i < RATCHET_MORE && h[i].seq;)
            i++;
        if (i == RATCHET_MORE)
            return;
    }
    h[i].voice = voice;
    h[i].t = t;
    h[i].gate = gate < 1 ? 1 : gate;
    h[i].chan = chan;
    h[i].vel = vel;
    h[i].seq = seq;
    s->hits_used++;
}

/* hits 2 .. n of a plan into the list; the first is the note itself, played by the caller at t */
void rep_book(seqmod_state_t *s, const void *seq, uint32_t voice, uint16_t chan, const struct rep_plan *p, int64_t t)
{
    for (int j = 1; j < p->n; j++)
        rep_put(s, seq, voice, chan, p->vel[j], t + p->at[j], p->gate[j]);
}

/* Before the note-on (genlive.c gen_player_note, MUT's hook): Rise starts soft, and the player's own note-on is its first hit.
   The note's velocity is kept in the frame's MUT halfword, read already. */
void rep_first(uint8_t *frame)
{
    unsigned f = *(const uint16_t *)(const void *)(frame + F_RATCHET);
    uint16_t *vel = (uint16_t *)(void *)(frame + F_VEL);
    if (frame[F_TYPE] != 1 || rep_count(f) < 2 || REP_SHAPE(f) != REP_RISE)
        return;
    unsigned v = *vel ? *vel : 100u;
    *(uint16_t *)(void *)(frame + F_KEPT) = (uint16_t)v;
    *vel = (uint16_t)(v * 3u / 10u ? v * 3u / 10u : 1u);
}

void ratchet_note(seqmod_state_t *s, uint8_t *seq, uint32_t voice, uint8_t *frame)
{
    unsigned f = *(const uint16_t *)(frame + F_RATCHET);
    if (frame[F_TYPE] != 1 || rep_count(f) < 2)
        return;
    int64_t len = *(const int64_t *)(frame + F_LEN);
    if (len <= 0 || len > 0x7fffffff)
        return;
    const uint8_t *pat = *(uint8_t *const *)(seq + SEQ_PLAYING);
    float duty = pat ? *(const float *)(pat + PAT_DUTY) : 1.0f;
    int32_t gated = (int32_t)len;
    int32_t whole = duty > 0.01f && duty < 1.0f ? (int32_t)((float)gated / duty + 0.5f) : gated;
    uint16_t vel = *(const uint16_t *)(frame + (REP_SHAPE(f) == REP_RISE ? F_KEPT : F_VEL));
    struct rep_plan p;
    int32_t span = f >> 8 ? (int32_t)(f >> 8) * followplay_step(s, seq) : 0;    /* Glitch: the first steps only, then the note is held */
    if (span > 0 && span < gated) {
        rep_plan(&p, f, span, span, vel ? vel : 100u);
        p.gate[p.n - 1] = gated - p.at[p.n - 1];
    } else {
        rep_plan(&p, f, whole, gated, vel ? vel : 100u);
    }
    if (p.n < 2)
        return;                                         /* too short to split: one plain note */
    *(int64_t *)(frame + F_LEN) = p.gate[0];            /* the first hit is the note itself, cut short */
    rep_book(s, seq, voice, *(const uint16_t *)(frame + F_CHAN), &p, *(const int64_t *)(frame + F_ON));
}

void ratchet_play(uint8_t *seq, uint8_t *clock, int32_t a3, uint32_t a5, uint32_t voice, uint16_t chan,
                  uint16_t vel, int64_t t, int32_t gate)
{
    volatile struct off *tab = (volatile struct off *)(seq + SEQ_OFFS);
    volatile uint32_t *count = (volatile uint32_t *)(seq + SEQ_OFFS_N);
    uint32_t c = *count;
    if (c > OFFS_MAX)
        return;
    for (uint32_t i = 0; i < c; i++)                    /* the same note still sounding: cut it, as stock does */
        if (tab[i].active && tab[i].voice == voice && tab[i].chan == chan) {
            fw_note_off(seq, voice, a3, chan, a5);
            for (uint32_t k = i; k + 1 < c; k++) {
                tab[k].active = tab[k + 1].active;
                tab[k].chan = tab[k + 1].chan;
                tab[k].voice = tab[k + 1].voice;
                tab[k].t = tab[k + 1].t;
            }
            *count = --c;
            break;
        }
    int32_t offset = fw_t2off(clock, &t);
    if (offset < 0)
        offset = 0;
    fw_note_on(seq, voice, vel, offset, chan, a5);
    int64_t on;
    fw_off2t(&on, clock, offset);
    if (c < OFFS_MAX) {
        tab[c].chan = chan;
        tab[c].voice = voice;
        tab[c].t = on + gate;
        tab[c].active = 1;
        *count = c + 1;
    }
}

void ratchet_tick(seqmod_state_t *s, uint8_t *seq, uint8_t *clock, int32_t a3, uint32_t a5, int64_t limit)
{
    volatile struct rep_hit *h = s->hit;
    uint32_t left = s->hits_used;                       /* no farther than the last one waiting */
    for (int i = 0; left; i++) {
        if (i == RATCHET_HITS)
            h = more_of(s)->hit - RATCHET_HITS;
        else if (i == RATCHET_HITS + RATCHET_MORE)
            break;
        if (!h[i].seq)
            continue;
        left--;
        if (h[i].seq != seq || h[i].t >= limit)
            continue;
        int64_t t = h[i].t;
        uint32_t voice = h[i].voice;
        uint16_t chan = h[i].chan, vel = h[i].vel;
        int32_t gate = h[i].gate;
        h[i].seq = 0;                                   /* taken before it plays: never twice */
        if (s->hits_used)
            s->hits_used--;
        if (limit - t <= RATCHET_STALE) {
            gen_tune_note((uint8_t *)s - SEQMOD_OFFSET, seq, chan);
            ratchet_play(seq, clock, a3, a5, voice, chan, vel, t, gate);
        }
    }
}
