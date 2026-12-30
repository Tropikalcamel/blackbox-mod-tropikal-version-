/*
 * Drum mode, the lanes' player. Bank 2: seqmod.c calls in only when b2_live(). See drum.h.
 *
 * Time: the lanes share one step grid, step k at round(k x unit x D / N) ticks of sequencer time from the transport's
 * zero (unit = stock's Step Len x 960, N:D = the playing pattern's Ratio; the same rounding as arp.c's grid). A lane of
 * length L plays, at step k, the notes stored at step (k mod L) of the pattern: those that start in that step.
 * The note player's caller cuts every audio block at the step boundaries and hands the player contiguous windows
 * (read from disassembly by the live GEN work), so the tick keeps no run state: it plays the steps whose time falls in
 * [win[0], win[1]).
 *
 * A note sounds through ratchet_play (stock's note-on 0x0805cef4, its note-off booked in the sequence's table), with the
 * pitch as stored: 0 = the pad's own (0x0805d470), on a Slicer 36 .. = slice 1 .. . Not through the sequence's scale
 * (FUN_0806e960), which would turn a slice into its neighbour.
 *   gate      the event's length in steps x the step's time x Duty, as stock's in Step Mode
 *   REP       as ratchet.c: the length and the gate split, hits 2 .. N in the shared table (32 for all; full = lost)
 *   PLAY      1 .. 99: stock's roll (rand() % 100 <= value); A:B: the lane's own passes are counted, not the sequence's
 *   mute      the sequence's own flag (+ 0x58), which stock's player tests before a note
 * A small box of the drum view tapped while its pattern plays sounds from here too, a step long, at once. When the
 * sequence records it goes on the nearest step: if that is the one to come, it is not played again when it comes.
 * Not done: the pitch modulation; stored starts inside a step play on the step.
 */
#include <stdint.h>
#include "drum.h"

void euclid_tick(seqmod_state_t *s, uint8_t *seq, uint8_t *clock, int32_t a3, uint32_t a5, const int64_t *win);   /* euclidlive.c */

#define FN(addr) ((addr) | 1u)

typedef int64_t (*ldiv_fn)(int64_t a, int64_t b);
typedef int (*rand_fn)(void);
typedef int (*setting_fn)(const void *store, int param);
#define fw_ldiv    ((ldiv_fn)FN(0x080c8494))        /* the firmware's __aeabi_ldivmod (seqcore.c, arp.c) */
#define fw_rand    ((rand_fn)FN(0x080c89d4))
#define fw_setting ((setting_fn)FN(0x08093e9c))

#define SEQ_CODE      0x18       /* type << 16 | row << 8 | col */
#define SEQ_ON        0x58       /* 0 = muted: stock's player drops the note (0x0805d274) */
#define SEQ_PLAYING   0xc20
#define SEQ_RECORDING 0x51       /* stock's recorder writes notes when both are set (0x0805c83e) */
#define SEQ_REC_ARMED 0x5f
#define SEQ_STEPMODE  0x5e       /* Step Mode on (stock's default): events sit at step x 960 whatever the Step Len, and the
                                    player scales start and length by step / 960 (0x0805d244, 0x0805d496); off: real ticks */
#define PAT_STEPS     0x04
#define PAT_DUTY      0x08
#define PAT_LIST      0x0c       /* [0] u16 *handles (sorted by start), [1] count, [4] -> pool */
#define SEQ_STORES    0x24021c88u                    /* the app's pattern stores (seqmod.c): row x 0x370, col x 0xb0, pattern x 0x2c */

struct event {                   /* 0x18 bytes */
    uint8_t type, cond;
    uint16_t chan;
    uint32_t start, length, id;
    uint16_t pitch, velocity;
    uint16_t ratchet, silayer;
};

static int64_t floor_div(int64_t a, int64_t b)           /* b > 0 */
{
    int64_t q = fw_ldiv(a, b);
    if (q * b > a)
        q--;
    return q;
}

static int64_t grid_t(int64_t k, int64_t unit, unsigned n, unsigned d)     /* step k's time, rounded once */
{
    return floor_div(2 * k * unit * (int64_t)d + (int64_t)n, 2 * (int64_t)n);
}

int drum_len(const void *store, unsigned lane)
{
    unsigned v = (unsigned)fw_setting(store, lane < 4 ? P_DRUM_LEN : P_DRUM_LEN2) >> 7 * (lane & 3) & 127u;
    return v > DRUM_MAX_LEN ? 0 : (int)v;
}

/* the sequence's drum.h mode: 1 = Drum, 2 = Euclid Pads (the P_DRUM message's value), 0 = neither */
static unsigned drum_mode(seqmod_state_t *s, const uint8_t *seq)
{
    int i = seqmod_lane_in(s, seq, 0);
    return i >= 0 && (*(const uint32_t *)(seq + SEQ_CODE) >> 16 & 0x1f) == 1 ? s->last[i].drum : 0u;
}

int drum_is(seqmod_state_t *s, const uint8_t *seq)     /* 1 = Drum or Euclid Pads: GEN stays silent (genlive.c) */
{
    return drum_mode(s, seq) != 0;
}

int drum_skip(seqmod_state_t *s, const uint8_t *seq, unsigned chan)
{
    unsigned m = drum_mode(s, seq);
    return m == 2 || (m == 1 && chan - DRUM_CHAN < DRUM_LANES);     /* Euclid: stock's notes all stay silent */
}

/* does a note with this PLAY value sound on the lane's pass-th time round? */
static int plays(unsigned cond, int64_t pass)
{
    if (!cond)
        return 1;
    if (cond < 100)
        return fw_rand() % 100 <= (int)cond;
    unsigned i = cond - 100, b = 2;                     /* A:B, as cond.c counts them: 1:2, 2:2, 1:3 .. 8:8 */
    while (i >= b)
        i -= b++;
    return b > 8 || pass - floor_div(pass, b) * (int64_t)b == (int64_t)i;
}

static void sound(seqmod_state_t *s, uint8_t *seq, uint8_t *clock, int32_t a3, uint32_t a5, const struct event *e,
                  uint32_t voice, int64_t t, int32_t whole, float duty)
{
    unsigned n = e->ratchet < 2 ? 1 : e->ratchet > RATCHET_MAX ? RATCHET_MAX : e->ratchet;
    int32_t gate = (int32_t)((float)whole * duty + 0.5f) / (int32_t)n, apart = whole / (int32_t)n;
    uint16_t vel = e->velocity && e->velocity < 128 ? e->velocity : 100u;
    if (apart < 1)
        n = 1;
    if (gate < 1)
        gate = 1;
    ratchet_play(seq, clock, a3, a5, voice, e->chan, vel, t, gate);
    for (unsigned j = 1, i = 0; j < n; j++) {
        while (i < RATCHET_HITS && s->hit[i].seq)
            i++;
        if (i == RATCHET_HITS)
            break;
        s->hit[i].voice = voice;
        s->hit[i].t = t + (int64_t)j * apart;
        s->hit[i].gate = gate;
        s->hit[i].chan = e->chan;
        s->hit[i].vel = vel;
        s->hit[i].seq = seq;
        s->hits_used++;
    }
}

void drum_tick(seqmod_state_t *s, uint8_t *seq, uint8_t *clock, int32_t a3, uint32_t a5, const int64_t *win)
{
    const uint8_t *pat = *(uint8_t *const *)(seq + SEQ_PLAYING);
    int64_t t0 = win[0], t1 = win[1];
    unsigned mode = drum_mode(s, seq);
    if (mode == 2) {                                    /* Euclid Pads: euclidlive.c */
        euclid_tick(s, seq, clock, a3, a5, win);
        return;
    }
    if (!pat || t1 <= t0 || t1 - t0 > 2 * BAR_TICKS || mode != 1)
        return;
    int64_t base;
    seqmod_fw_step_ticks(&base, seq);                   /* stock's step: where the events sit */
    if (base <= 0 || base > 30720)
        return;
    uint32_t unit = seq[SEQ_STEPMODE] ? 960u : (uint32_t)base;   /* a step, as the events are stored */
    unsigned n, d;
    seqmod_ratio_in(s, seq, &n, &d);
    int64_t k = floor_div(t0 * (int64_t)n, base * (int64_t)d) - 1, t = 0;
    int guard = 0;
    while (guard++ < 4 && (t = grid_t(k, base, n, d)) < t0)      /* the first step not before the window */
        k++;
    uint32_t code = *(const uint32_t *)(seq + SEQ_CODE), slot = seqmod_slot_of(seq);
    struct drum_page *pg = &drum_block(s)->page;
    if (pg->code == (code | slot << 24)) {              /* the drum view shows this pattern: where it is, muted or not */
        int64_t at = k, end = t;
        for (guard = 0; end < t1 && guard < 64; guard++)
            end = grid_t(++at, base, n, d);
        pg->now = (int32_t)(at - 1);
        pg->beat++;
        if (pg->skip && (uint32_t)(pg->skip_k - (int32_t)(k - 1)) > 1u)
            pg->skip = 0;                               /* past, or the transport is somewhere else now */
        unsigned hit = pg->tap;
        if (hit) {
            int64_t from = grid_t(at - 1, base, n, d);
            int32_t step = (int32_t)(end - from);
            pg->tap = 0;
            ratchet_play(seq, clock, a3, a5, pg->tap_pitch, (uint16_t)(DRUM_CHAN + hit - 1u), 100u, t0, step < 1 ? 1 : step);
            if (seq[SEQ_RECORDING] && seq[SEQ_REC_ARMED]) {
                int32_t to = (int32_t)(t0 - from > step / 2 ? at : at - 1);
                pg->wrote_k = to;
                pg->skip_k = to;
                pg->skip = (uint8_t)hit;
                __asm volatile("dmb" ::: "memory");
                pg->wrote = (uint8_t)hit;
            }
        }
    }
    if (t < t0 || t >= t1 || !seq[SEQ_ON])
        return;                                         /* most windows: no step starts here */

    const uint32_t *list = (const uint32_t *)(const void *)(pat + PAT_LIST);
    const uint16_t *h = (const uint16_t *)list[0];
    const struct event *pool = list[4] ? *(const struct event *const *)list[4] : 0;
    uint32_t count = list[1];
    unsigned row = code >> 8 & 0xf, col = code & 0xf;
    if (!h || !pool || !count || row > 3 || col > 4 || slot > 3)
        return;
    const void *store = (const void *)(uintptr_t)(SEQ_STORES + row * 0x370u + col * 0xb0u + slot * 0x2cu);
    int steps = *(const int32_t *)(const void *)(pat + PAT_STEPS), len[DRUM_LANES];
    for (unsigned i = 0; i < DRUM_LANES; i++) {
        len[i] = drum_len(store, i);
        if (!len[i])
            len[i] = steps < 1 ? 16 : steps;
    }
    float duty = *(const float *)(const void *)(pat + PAT_DUTY);
    if (!(duty > 0.01f && duty < 1.0f))
        duty = 1.0f;
    for (guard = 0; t < t1 && guard < 64; guard++, k++, t = grid_t(k, base, n, d)) {
        int32_t step = (int32_t)(grid_t(k + 1, base, n, d) - t);
        for (uint32_t j = 0; j < count; j++) {
            const struct event *e = &pool[h[j] & 0x3fffu];
            unsigned lane = e->chan - DRUM_CHAN;
            if (e->type != 1 || lane >= DRUM_LANES)
                continue;
            if (pg->skip == lane + 1 && pg->skip_k == (int32_t)k && pg->code == (code | slot << 24))
                continue;                               /* just played by hand */
            int64_t pass = floor_div(k, len[lane]);
            if ((int64_t)(e->start / unit) != k - pass * len[lane] || !plays(e->cond, pass))
                continue;
            int32_t whole = (int32_t)((float)e->length * (float)step / (float)(int32_t)unit + 0.5f);
            sound(s, seq, clock, a3, a5, e, e->pitch, t, whole < 1 ? 1 : whole, duty);
        }
    }
}
