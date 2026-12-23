/*
 * GEN live playback (GEN 1e), bank 2: a sequence whose GEN is LIVE plays its rhythm from the audio block, nothing is
 * written to the pattern (Bake stays as it is). Original 1010music Blackbox, firmware 3.1.9. Bank 2 only: bank 1 has
 * the hooks (seqmod.c: seqmod_ratchet_tick calls gen_tick, seqmod_arp_on / seqmod_ratchet_note ask gen_replace) and
 * never calls the cave from here.
 *
 * How it plays (traced 2026-12-22, disassembly + source; see HANDOFF-GEN-live.md):
 *  - The stock note player (FUN_0805d1d8) is called once per segment of an audio block per playing sequence, from
 *    FUN_0805d8c4. The caller cuts the block at every step boundary and calls it with a = the segment's offset in the
 *    block, b = its length, the clock fixed. So the window [s2t(clock + a), s2t(clock + a + b)) of two calls follow
 *    on without a gap or an overlap: no run state is kept, the steps due are the grid points in the window.
 *  - The window is in straight ticks (swing removed), like the arp's: ratchet_play puts a note at its tick through
 *    stock's t2off, so the groove applies as it does to a stock note.
 *  - The knobs are the playing pattern's (A - D): the engine's cell code at seq + 0x18 and the playing slot
 *    (seq + 0xc20 - 0x320) / 0x48, the same index gen.c keeps them by. A cell code of type 2 is the Automation bank
 *    (stock's FUN_08097ce8 sends it to another table): never GEN.
 *  - The grid is the sequence's: step k at round(k x step x D / N) from the pass's start (pat + 0x38), the step the
 *    stock step function gives (Step Len x 960), under the Ratio as seqcore.c's grid. Step Count at pat + 4.
 *    seq + 0x5e is Step Mode (param 0x88; on is stock's default): the player puts a note at (start / 960) x step and
 *    scales its length by step / 960 (0x0805d244, 0x0805d496), so Bake's notes (s x 960 then) follow the Ratio. Live
 *    ignores the mode: its steps are the ratio grid either way (the same grid, to a few ticks at 7:4, and with Step
 *    Mode off Bake's s x unit ignores the Ratio, live does not). It once returned here when 0x5e was set, thinking it
 *    meant a stretched sequence: LIVE was silent on every Step Mode sequence (GEN 1e, fixed in 1f).
 *  - Bar for gen_eval: the pass number from the transport, round(pass start / pass length). Bake is bar 0.
 *  - A hit: pitch dn / tn / cn through stock's note mapping (FUN_0806e960, the scale), velocity and gate as bake()
 *    (genpage2.c), the chance a stateless roll (seed, bar, step, lane), ratchets in the shared hit table.
 *  - Replace: while LIVE the sequence's own notes do not sound and do not book a note-off (bank 1 skips both).
 *  - gen_eval's output (1026 B) is the scratch at the end of the arp block: only the audio task uses it.
 * gen_knobs.used: bit 0 data, bit 1 GEN_LEFT_OPEN, bit 2 LIVE, bit 3 REPLACE (reserved: LIVE replaces now).
 */
#include <stdint.h>
#include "seqmod.h"
#include "gen.h"
#include "gen_engine.h"
#include "drum.h"
#include "mut.h"
#include "tune.h"

#define FN(addr) ((addr) | 1u)

typedef int64_t (*ldiv_fn)(int64_t num, int64_t den);
typedef uint32_t (*voice_fn)(const void *pattern_scale, uint32_t pitch);
#define fw_ldiv  ((ldiv_fn)FN(0x080c8494))
#define fw_voice ((voice_fn)FN(0x0806e960))      /* the note player's pitch -> voice (r0 = pattern + 0x24) */

#define SEQ_CODE      0x18
#define SEQ_PLAYING   0xc20
#define SEQ_SLOT0     0x320
#define SLOT_SIZE     0x48
#define PAT_STEPS     0x04       /* int32: Step Count */
#define PAT_DUTY      0x08       /* float */
#define PAT_SCALE     0x24
#define PAT_BASE      0x38       /* int64: this pass's loop start */
#define EV_CHAN       0x100      /* every stock note has chan 256 (bake) */
#define SEQ_NOT_MIDI  0x59       /* 0 = MIDI mode (setting 0xb7) */
#define SEQ_KEYS      0xca9      /* 1 = KEYS mode (setting 0xb8): every note goes to the Play Pad .. */
#define SEQ_PLAY_PAD  0xcac      /* .. 0 .. 15 (setting 0xb9) */
#define SEQMOD_OFFSET (0x56800u + 0x3e110u)   /* seqmod.c */

static int64_t floor_div(int64_t a, int64_t b)           /* b > 0 */
{
    int64_t q = fw_ldiv(a, b);
    if (q * b > a)
        q--;
    return q;
}

/* the entry of the pattern the sequence plays, 0 unless it has GEN data; *pat = the playing pattern */
static struct gen_knobs *knobs_of(uint8_t *mem, const uint8_t *seq, const uint8_t **pat, int *cell)
{
    if (!mem || !seq)
        return 0;
    const uint8_t *p = *(const uint8_t *const *)(seq + SEQ_PLAYING);
    uint32_t off = (uint32_t)(uintptr_t)p - (uint32_t)(uintptr_t)seq - SEQ_SLOT0;
    uint32_t code = *(const uint32_t *)(seq + SEQ_CODE), row = (code >> 8) & 0xfu, col = code & 0xfu;
    if (!p || ((code >> 16) & 0x1fu) == 2u || off >= 4u * SLOT_SIZE || off % SLOT_SIZE || row > 3u || col > 4u)
        return 0;
    int ix = (int)(off / SLOT_SIZE * GEN_CELLS + row * 5u + col);
    struct gen_knobs *g = gen_entry(mem, ix);
    if (!g || !(g->used & 1u))
        return 0;
    *pat = p;
    if (cell)
        *cell = ix;
    return g;
}

/* bank 1, the note player's note-on and its note-off booking: is this sequence's GEN live (its own notes replaced)? */
int gen_replace(seqmod_state_t *s, uint8_t *mem, const uint8_t *seq)
{
    const uint8_t *pat;
    if (drum_is(s, seq))                          /* GD 1a: GEN is silent on a Drum sequence */
        return 0;
    struct gen_knobs *g = knobs_of(mem, seq, &pat, 0);
    return g && (g->used & GEN_LIVE);
}

/* PIT 3b, Allami: a note of this sequence is about to sound. If its GEN has the pitch on, the pad it goes to is marked with the
   GEN's own scale and root (tune2.c reads the mark at the note-on, a moment later). Live notes, their ratchets, and baked notes
   through stock's player come by here. The pad as stock's note-on picks it (0x0805cf0c): KEYS the Play Pad, else the channel's.
   3 pads: only the Tak pad carries the melody. */
void gen_tune_note(uint8_t *mem, const uint8_t *seq, unsigned chan)
{
    const uint8_t *pat;
    int cell = 0;
    struct gen_knobs *g = knobs_of(mem, seq, &pat, &cell);
    if (!g || !seq[SEQ_NOT_MIDI])
        return;
    const struct gen_pset *ps = gen_pset(mem, cell);
    if (!ps || !(ps->flags & GEN_PSET_ON) || (chan & 0x1e0u) != EV_CHAN || drum_is((seqmod_state_t *)(mem + SEQMOD_OFFSET), seq))
        return;
    unsigned pad = chan & 0x1fu;
    if ((ps->flags & GEN_PSET_PADS) && pad != GEN_PSET_PAD(ps, 1))
        return;
    if (seq[SEQ_KEYS])
        pad = *(const uint32_t *)(const void *)(seq + SEQ_PLAY_PAD);
    tune_pad_mark(mem, pad, g->scale, (g->root + 9u) % 12u);
}

/* seqmod_mut_pitch (bank 1), at stock's player's scale snap: frame = the player's, the event's copy at + 0x30 */
int gen_player_note(uint8_t *mem, const uint8_t *seq, const uint8_t *frame, int pitch)
{
    if (mem)
        gen_tune_note(mem, seq, *(const uint16_t *)(const void *)(frame + 0x32));
    unsigned m = *(const uint16_t *)(const void *)(frame + 0x30 + MUT_FIELD);
    return m ? mut_pitch(m, pitch) : pitch;
}

/* duck_block, every block: is any GEN live (the note player's early-out must let the sequences through) */
void gen_live_scan(arp_state_t *a, uint8_t *mem)
{
    unsigned any = 0;
    for (int i = 0; i < GEN_ALL && !any; i++) {
        const struct gen_knobs *g = gen_entry(mem, i);
        any = g && (g->used & 1u) && (g->used & GEN_LIVE);
    }
    a->gen_live = (uint8_t)any;
}

static int64_t grid_t(int64_t k, int64_t unit, unsigned n, unsigned d)     /* step k's tick in the pass, rounded once */
{
    return floor_div(2 * k * unit * (int64_t)d + (int64_t)n, 2 * (int64_t)n);
}

static void lane_note(seqmod_state_t *s, uint8_t *seq, uint8_t *clock, int32_t a3, uint32_t a5, uint32_t voice, uint16_t chan,
                      uint8_t vel, int64_t t, int32_t gated, int32_t whole, unsigned rat)
{
    int32_t gate = gated, apart = whole;
    if (rat > 1u) {
        gate = gated / (int32_t)rat;
        apart = whole / (int32_t)rat;
        if (apart < 1)
            rat = 1;
    }
    if (gate < 1)
        gate = 1;
    ratchet_play(seq, clock, a3, a5, voice, chan, vel, t, gate);
    for (unsigned j = 1, i = 0; j < rat; j++) {
        while (i < RATCHET_HITS && s->hit[i].seq)
            i++;
        if (i == RATCHET_HITS)
            break;                                      /* full: the rest of this note's hits are lost */
        s->hit[i].voice = voice;
        s->hit[i].t = t + (int64_t)j * apart;
        s->hit[i].gate = gate;
        s->hit[i].chan = chan;
        s->hit[i].vel = vel;
        s->hit[i].seq = seq;
        s->hits_used++;
    }
}

/* the chance: a roll that is the same for the same seed, bar, step and lane */
static int rolls(uint32_t seed, uint32_t bar, int step, int lane, int prob)
{
    if (prob >= 100)
        return 1;
    uint32_t h = gen_xor32(seed ^ (bar * 0x9e3779b9u) ^ ((uint32_t)(step + 1) * 0x85ebca6bu) ^ ((uint32_t)lane * 0xc2b2ae35u));
    return (int)(h % 100u) < prob;
}

/* From seqmod_ratchet_tick (bank 1): win[0] .. win[1] = this segment's window in straight ticks. */
void gen_tick(seqmod_state_t *s, uint8_t *mem, uint8_t *seq, uint8_t *clock, int32_t a3, uint32_t a5, const int64_t *win)
{
    const uint8_t *pat;
    if (drum_is(s, seq))                          /* GD 1a: GEN is silent on a Drum sequence */
        return;
    int cell = 0;
    struct gen_knobs *g = knobs_of(mem, seq, &pat, &cell);
    if (!g || !(g->used & GEN_LIVE))
        return;
    int64_t unit = 0, base = *(const int64_t *)(pat + PAT_BASE);
    seqmod_fw_step_ticks(&unit, seq);
    int len = *(const int32_t *)(pat + PAT_STEPS);
    if (unit <= 0 || unit > 30720 * 4 || len < 1)
        return;
    if (len > GEN_MAX_STEPS)
        len = GEN_MAX_STEPS;
    unsigned n, d;
    seqmod_ratio_in(s, seq, &n, &d);
    int64_t lo = win[0] - base, hi = win[1] - base;
    if (hi <= lo || hi <= 0)
        return;
    int64_t k = floor_div(lo * (int64_t)n, unit * (int64_t)d) - 1;
    if (k < 0)
        k = 0;
    while (k < len && grid_t(k, unit, n, d) < lo)
        k++;
    if (k >= len || grid_t(k, unit, n, d) >= hi)
        return;                                         /* no step falls in this window */

    arp_state_t *a = (arp_state_t *)(mem + ARP_OFFSET);
    struct gen_out *o = (struct gen_out *)&a->gen_scratch;
    struct gen_params p;
    p.dum = (struct gen_lane_p){g->dum.density, g->dum.spread, g->dum.rotation, g->dum.perf, g->dum.seed};
    p.tak = (struct gen_lane_p){g->tak.density, g->tak.spread, g->tak.rotation, g->tak.perf, g->tak.seed};
    p.grid = g->grid;
    p.clap_macro = g->clap_macro;
    p.coupling = g->coupling;
    p.dyn = g->dyn;
    p.meter = (uint8_t)(n >= 2 && n <= 16 ? n : 8);     /* as the page: Ratio 1:1 reads as 8 */
    p.grouping = g->grouping;
    p.length = (uint8_t)len;
    int64_t pass = grid_t(len, unit, n, d);
    uint32_t bar = base > 0 && pass > 0 ? (uint32_t)floor_div(base + pass / 2, pass) : 0u;
    gen_eval(&p, bar, o);
    /* PITCH 2: the pitch engine (settings on): notes from the scale, and its Wire edits to the hits in o */
    struct gen_pitch_out *po = (struct gen_pitch_out *)&a->gen_pitch;
    int pitched = gen_pitch_run(mem, cell, g, &p, bar, o, po, 0);

    /* PADS output (gen.h GEN_PSET_PADS): each lane plays its own pad, chan 0x100 | pad as drum mode does (stock's note-on, 0x0805cf1a: PADS
       mode takes the pad from the channel; KEYS mode, setting 0xb8 = 1, sends every note to the Play Pad, 0xb9), the note raw (a Slicer: 36 = slice 1; not through the sequence's scale).
       Pitch on: only Tak is pitched, around its note; Dum and Clap stay plain hits. */
    const struct gen_pset *ps = gen_pset(mem, cell);
    int padm = ps && (ps->flags & GEN_PSET_PADS);
    float duty = *(const float *)(pat + PAT_DUTY);
    if (!(duty > 0.01f && duty < 1.0f))
        duty = 1.0f;
    for (int guard = 0; k < len && guard < GEN_MAX_STEPS; k++, guard++) {
        int64_t at = grid_t(k, unit, n, d);
        if (at >= hi)
            break;
        int st = (int)k;
        for (int lane = 0; lane < 3; lane++) {
            const struct gen_lane_o *L = lane == 0 ? &o->dum : &o->tak;
            unsigned pitch = lane == 0 ? g->dum_note : lane == 1 ? g->tak_note : g->clp_note;
            int vel, gate = 1, prob = 100, rat = 0, gpct = 100;
            uint32_t seed = lane == 1 ? g->tak.seed : g->dum.seed;
            if (lane == 2) {
                if (!o->clap[st])
                    continue;
                vel = 100;
                prob = pitched ? po->clap_prob[st] : o->clap_prob[st];
            } else if (L->hits[st]) {
                vel = 70 + L->weight[st] * 57 / 255;
                gate = L->gate[st] ? L->gate[st] : 1;
                prob = L->prob[st];
                rat = L->ratchet[st] > 1 ? L->ratchet[st] : 0;
            } else if (L->orn[st]) {
                vel = L->orn[st];
                prob = L->prob[st];
            } else {
                continue;
            }
            if (!rolls(seed, bar, st, lane, prob))
                continue;
            if (pitched && (!padm || lane == 1)) {
                int m = gen_pitch_midi(g, po, lane, st, pitched);      /* lane 0 Dum, 1 Tak, 2 Clap */
                if (m >= 0) {
                    if (padm)
                        m = (int)g->tak_note + m - 60;           /* around the Tak note */
                    pitch = (unsigned)(m < 0 ? 0 : m > 127 ? 127 : m);
                }
                gpct = gen_pitch_gate(po, lane, st);
            }
            if (rat > RATCHET_MAX)
                rat = RATCHET_MAX;
            int32_t whole = (int32_t)(grid_t(k + gate, unit, n, d) - at);       /* gate steps of the ratio grid */
            int32_t gated = (int32_t)((float)whole * duty * (float)gpct / 100.0f + 0.5f);
            uint32_t voice = padm || pitched ? pitch : fw_voice(pat + PAT_SCALE, pitch);   /* pitched: GEN's scale, not the sequence's */
            uint16_t chan = padm ? (uint16_t)(EV_CHAN + GEN_PSET_PAD(ps, lane)) : EV_CHAN;
            gen_tune_note(mem, seq, chan);
            lane_note(s, seq, clock, a3, a5, voice, chan, (uint8_t)(vel < 1 ? 1 : vel > 127 ? 127 : vel), base + at, gated, whole,
                      (unsigned)rat);
        }
    }
}
