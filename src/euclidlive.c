/*
 * Euclid Pads, the player. Bank 2: drum_tick (drum.c) hands over a sequence whose mode is 2 (P_DRUM = 2, euclidpage.h),
 * from seqmod_ratchet_tick, only when b2_live(). See euclid.h for the maths, TRACE-euclid.md for what was read.
 *
 * Time: pulse k sits at euc_time(k) = round(k x unit x D / N) ticks of sequencer time from the transport's zero (unit =
 * stock's Step Len x 960, N:D = the playing pattern's Ratio, as drum.c's steps). The note player's caller cuts every
 * audio block at the step boundaries and hands contiguous windows, so the tick keeps no run state: it plays the pulses
 * whose time falls in [win[0], win[1]). Every pulse once: euc_first gives the first one at or after win[0], and the loop
 * stops at the first one at or after win[1], so a window cut anywhere neither drops nor repeats one.
 * A lane plays at a hit (euc_pulse: PROB, accent, level) a note on its pad: chan DRUM_CHAN | pad, pitch = NOTE (0 = the
 * pad's own), through ratchet_play (stock's note-on, its note-off booked in the sequence's table), gate = the pulse's
 * length x Duty. The sequence's own stock notes do not sound while it is Euclid (drum.c: drum_skip answers yes for
 * every channel), they stay in the pattern. The ring settings are the PLAYING pattern's (not the shown one), the
 * sequence's mute (+ 0x58) is respected. Nothing before tick 0.
 * RESET: the page asks (want); the first pulse at or after the next bar becomes k0, the old phase runs till then.
 * The page: where the pulse is (now / beat, only when it shows this pattern) and which lanes sounded (PROB can skip a hit).
 */
#include <stdint.h>
#include "euclidpage.h"

#define SEQ_CODE      0x18
#define SEQ_ON        0x58
#define SEQ_PLAYING   0xc20
#define PAT_DUTY      0x08

void euclid_tick(seqmod_state_t *s, uint8_t *seq, uint8_t *clock, int32_t a3, uint32_t a5, const int64_t *win)
{
    const uint8_t *pat = *(uint8_t *const *)(seq + SEQ_PLAYING);
    int64_t t0 = win[0], t1 = win[1];
    if (!pat || t1 <= t0 || t1 <= 0 || t1 - t0 > 2 * BAR_TICKS)
        return;
    struct euc_state *st = euc_block(s);
    if (st->magic != EUC_MAGIC)
        return;
    int64_t base;
    seqmod_fw_step_ticks(&base, seq);                   /* stock's step */
    if (base <= 0 || base > 30720)
        return;
    unsigned n, d;
    seqmod_ratio_in(s, seq, &n, &d);
    uint32_t code = *(const uint32_t *)(seq + SEQ_CODE), slot = seqmod_slot_of(seq);
    unsigned row = code >> 8 & 0xf, col = code & 0xf, key = EUC_KEY(slot, row, col);
    if (row > 3 || col > 4 || slot > 3)
        return;
    struct euc_seq *e = 0;
    unsigned idx = 0;
    for (; idx < EUC_MAX_SEQS; idx++)
        if (st->seq[idx].cell == key) {
            e = &st->seq[idx];
            break;
        }
    if (t0 < 0)
        t0 = 0;
    if (t0 >= 0x7fff0000)
        return;
    int32_t unit = (int32_t)base;
    if (e && st->want[idx]) {                           /* RESET: from the next bar */
        st->want[idx] = 0;
        uint32_t b = ((uint32_t)t0 + BAR_TICKS - 1u) / BAR_TICKS * BAR_TICKS;       /* 32 bit: no library divide (hours fit) */
        st->pend[idx] = (int32_t)euc_first((int64_t)b, unit, n, d);
    }
    int64_t k = euc_first(t0, unit, n, d);
    int64_t tk = euc_time(k, unit, n, d);
    int on = seq[SEQ_ON] != 0;
    float duty = *(const float *)(const void *)(pat + PAT_DUTY);
    if (!(duty > 0.01f && duty < 1.0f))
        duty = 1.0f;
    uint8_t fired = 0;
    int64_t fired_k = -1;
    for (int guard = 0; tk < t1 && guard < 64; guard++) {
        if (e) {
            if (st->pend[idx] != EUC_NONE && k >= st->pend[idx]) {
                e->k0 = st->pend[idx];
                st->pend[idx] = EUC_NONE;
            }
            int64_t next = euc_time(k + 1, unit, n, d);
            int32_t gate = (int32_t)((float)(int32_t)(next - tk) * duty + 0.5f);
            fired = 0;
            for (unsigned i = 0; i < EUC_LANES; i++) {
                const struct euc_lane *l = &e->lane[i];
                unsigned v = euc_pulse(l, (int32_t)k, e->k0, n, d, (uint32_t)e->seed + i);
                if (!v)
                    continue;
                fired |= (uint8_t)(1u << i);
                if (on)
                    ratchet_play(seq, clock, a3, a5, l->note, (uint16_t)(DRUM_CHAN | (l->pad_oct & 15u)), (uint16_t)v, tk, gate < 1 ? 1 : gate);
            }
            fired_k = k;
        }
        tk = euc_time(++k, unit, n, d);
    }
    struct euc_page *pg = &st->page;
    if (pg->code == (code | slot << 24)) {              /* the page shows this pattern */
        if (fired_k >= 0) {
            pg->fired = fired;
            pg->fired_k = (int32_t)fired_k;
        }
        __asm volatile("dmb" ::: "memory");
        pg->now = (int32_t)(k - 1);
        pg->beat++;
    }
}
