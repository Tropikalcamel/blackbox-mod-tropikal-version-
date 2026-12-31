/*
 * Melodic Euclid (mode 3, on KEYS) comes here too: the same rings, four lanes on the Play Pad (stock's Keys mode sends every note there,
 * 0x0805cf1a). A note = the lane's degree of the Keys scale (pattern + 0x24, as stock's note player), MUT, the octave, then FOLLOW's
 * guide_note and stock's snap, as a stock Keys note (genlive.c gen_player_note).
 *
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
 * Direction (the playing pattern's, seqmod's own setting; Random held on the SEQS page too): euc_pos turns each lane over
 * its own length. The times stay on the grid, only which pulse of the circle sounds changes.
 * RESET: the page asks (want); the first pulse at or after the next bar becomes k0, the old phase runs till then.
 * The page: where the pulse is (now / beat, only when it shows this pattern) and which lanes sounded (PROB can skip a hit).
 */
#include <stdint.h>
#include "euclidpage.h"
#include "guideplay.h"
#include "followplay.h"

#define SEQ_CODE      0x18
#define SEQ_ON        0x58
#define SEQ_PLAYING   0xc20
#define PAT_DUTY      0x08
#define PAT_SCALE     0x24
#define SEQMOD_OFFSET (0x56800u + 0x3e110u)   /* seqmod.c */
#define fw_snap       ((int (*)(const void *, uint32_t))(0x0806e960u | 1u))     /* the note player's scale snap */
_Static_assert(EUC_FWD == DIR_FWD && EUC_REV == DIR_REV && EUC_PING == DIR_PING && EUC_RAND == DIR_RAND, "Direction values");

#define SEQ_PLAY_PAD  0xcac      /* 0 .. 15 (setting 0xb9) */
#define PADS_AT       (0x24020088u + 0x1840u)  /* the app's pads (0x08098d0c): row x 0xf0 + col x 0x30 */
#define PAD_SLICES    0x2c       /* its slice list's count */
#define P_PAD_MODE    0x8b
#define MODE_SLICER   2
#define fw_setting    ((int (*)(const void *, int))(0x08093e9cu | 1u))

int euc_slices(unsigned pad)
{
    const uint8_t *st = (const uint8_t *)(uintptr_t)(PADS_AT + (pad >> 2 & 3u) * 0xf0u + (pad & 3u) * 0x30u);
    int n = fw_setting(st, P_PAD_MODE) == MODE_SLICER ? *(const volatile int32_t *)(const void *)(st + PAD_SLICES) : 0;
    return n < 0 ? 0 : n > 128 - EUC_SLICE1 ? 128 - EUC_SLICE1 : n;
}

struct scale_ref { const uint8_t *entry; int16_t root; };       /* pattern + 0x24: the Keys scale's table entry, the root (0 = A) */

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
    int mel = drum_melodic(s, seq), slices = mel ? euc_slices(seq[SEQ_PLAY_PAD]) : 0;
    const struct scale_ref *sc = (const struct scale_ref *)(const void *)(pat + PAT_SCALE);
    if (e && (e->mode == EUC_MODE_MEL) != mel)
        e = 0;                                          /* the page has not turned this entry over yet: nothing sounds */
    if (e && st->want[idx]) {                           /* RESET: from the next bar */
        st->want[idx] = 0;
        uint32_t b = ((uint32_t)t0 + BAR_TICKS - 1u) / BAR_TICKS * BAR_TICKS;       /* 32 bit: no library divide (hours fit) */
        st->pend[idx] = (int32_t)euc_first((int64_t)b, unit, n, d);
    }
    int de = seqmod_entry_in(s, seq, slot);
    unsigned dir = seqmod_hold_in(s, seq) & HOLD_RAND ? DIR_RAND : de >= 0 ? s->ratio[de].dir : DIR_FWD;
    int64_t k = euc_first(t0, unit, n, d);
    int64_t tk = euc_time(k, unit, n, d);
    int on = seq[SEQ_ON] != 0;
    uint8_t *mem = (uint8_t *)(uintptr_t)s - SEQMOD_OFFSET;
    int linked = followplay_linked(mem, seq) >= 0;      /* the cheap no: the next lines ask it per hit */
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
                struct euc_lane flat;
                struct rep_plan p;
                p.n = 0;
                if (mel) {                              /* VELOCITY as set on every hit: all of them strong */
                    flat = *l;
                    flat.accent = flat.hits;
                    l = &flat;
                }
                uint32_t seed = (uint32_t)e->seed + i;
                int32_t pos = euc_pos(l, (int32_t)k, e->k0, dir, seed);
                unsigned v = euc_pulse(l, (int32_t)k, (int32_t)k - pos, n, d, seed);
                if (!v)
                    continue;
                fired |= (uint8_t)(1u << i);
                if (on && linked) {                     /* role Glitch: repeats up to the lane's next hit, or the leader's */
                    int room = 1;
                    int32_t span;
                    while (room < 4) {
                        int32_t kn = (int32_t)k + room, pn = euc_pos(l, kn, e->k0, dir, seed);
                        if (euc_pulse(l, kn, kn - pn, n, d, seed))
                            break;
                        room++;
                    }
                    unsigned f = followplay_glitch(mem, s, seq, tk, room, i + 1u, &span);
                    if (f) {
                        rep_plan(&p, f, span, (int32_t)((float)span * duty + 0.5f), v);
                        v = p.vel[0];
                    }
                }
                int32_t g = p.n > 1 ? p.gate[0] : gate < 1 ? 1 : gate;
                uint32_t voice = l->note;
                uint16_t chan = DRUM_CHAN;
                if (on && slices) {                     /* a Slicer: its slices from C2, no scale, no chord to move to */
                    int top = slices - 1, own = l->note > top ? top : l->note, sl = own + euc_mut(&e->lane[i], (int32_t)k, seed);
                    voice = (uint32_t)(EUC_SLICE1 + (sl < 0 ? 0 : sl > top ? top : sl));
                } else if (on && mel) {                        /* the degree, MUT, the octave; then the Master's chord (FOLLOW), as stock's own Keys notes */
                    const uint8_t *en = sc->entry;
                    int q = euc_pitch(en + 1, en[0x10], (sc->root + 9) % 12, l->note + euc_mut(&e->lane[i], (int32_t)k, seed), (int)(l->pad_oct >> 4 & 7u) - 3);
                    q = guide_note(mem, s, seq, tk, q);
                    voice = (uint32_t)fw_snap(sc, (uint32_t)q);
                } else {
                    chan = (uint16_t)(DRUM_CHAN | (l->pad_oct & 15u));
                }
                if (on) {
                    ratchet_play(seq, clock, a3, a5, voice, chan, (uint16_t)v, tk, g);
                    if (p.n > 1)
                        rep_book(s, seq, voice, chan, &p, tk);
                }
            }
            fired_k = k;
        }
        tk = euc_time(++k, unit, n, d);
    }
    struct euc_page *pg = euc_pg(st);
    if (pg->code == (code | slot << 24)) {              /* the page shows this pattern */
        if (fired_k >= 0) {
            pg->fired = fired;
            pg->fired_k = (int32_t)fired_k;
        }
        __asm volatile("dmb" ::: "memory");
        pg->dir = (uint8_t)dir;
        pg->now = (int32_t)(k - 1);
        pg->beat++;
    }
}
