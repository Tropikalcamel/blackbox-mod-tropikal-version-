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

struct off {                     /* one entry of the note-off table */
    uint8_t active, _r;
    uint16_t chan;
    uint32_t voice;
    int64_t t;
};

void ratchet_note(seqmod_state_t *s, uint8_t *seq, uint32_t voice, uint8_t *frame)
{
    unsigned n = *(const uint16_t *)(frame + F_RATCHET);
    if (frame[F_TYPE] != 1 || n < 2)
        return;
    if (n > RATCHET_MAX)
        n = RATCHET_MAX;
    int64_t len = *(const int64_t *)(frame + F_LEN);
    if (len <= 0 || len > 0x7fffffff)
        return;
    const uint8_t *pat = *(uint8_t *const *)(seq + SEQ_PLAYING);
    float duty = pat ? *(const float *)(pat + PAT_DUTY) : 1.0f;
    int32_t gated = (int32_t)len;
    int32_t whole = duty > 0.01f && duty < 1.0f ? (int32_t)((float)gated / duty + 0.5f) : gated;
    int32_t gate = gated / (int32_t)n, apart = whole / (int32_t)n;
    if (gate < 1)
        gate = 1;
    if (apart < 1)
        return;                                         /* too short to split: one plain note */
    *(int64_t *)(frame + F_LEN) = gate;                 /* the first hit is the note itself, cut short */
    int64_t on = *(const int64_t *)(frame + F_ON);
    uint16_t vel = *(const uint16_t *)(frame + F_VEL);
    for (unsigned j = 1, i = 0; j < n; j++) {
        while (i < RATCHET_HITS && s->hit[i].seq)
            i++;
        if (i == RATCHET_HITS)
            break;                                      /* full: the rest of this note's hits are lost */
        s->hit[i].voice = voice;
        s->hit[i].t = on + (int64_t)j * apart;
        s->hit[i].gate = gate;
        s->hit[i].chan = *(const uint16_t *)(frame + F_CHAN);
        s->hit[i].vel = vel ? vel : 100u;
        s->hit[i].seq = seq;
        s->hits_used++;
    }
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
    for (int i = 0; i < RATCHET_HITS; i++) {
        if (s->hit[i].seq != seq || s->hit[i].t >= limit)
            continue;
        int64_t t = s->hit[i].t;
        uint32_t voice = s->hit[i].voice;
        uint16_t chan = s->hit[i].chan, vel = s->hit[i].vel;
        int32_t gate = s->hit[i].gate;
        s->hit[i].seq = 0;                              /* taken before it plays: never twice */
        if (s->hits_used)
            s->hits_used--;
        if (limit - t <= RATCHET_STALE) {
            gen_tune_note((uint8_t *)s - SEQMOD_OFFSET, seq, chan);
            ratchet_play(seq, clock, a3, a5, voice, chan, vel, t, gate);
        }
    }
}
