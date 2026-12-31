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
#include "genrep.h"
#include "seqmod.h"
#include "gen.h"
#include "gen_engine.h"
#include "drum.h"
#include "mut.h"
#include "tune.h"
#include "followplay.h"
#include "guideplay.h"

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
#define SEQ_OFFS_N    0x270      /* how many notes wait for their end (ratchet.c) */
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
/* role Glitch on a Keys or MIDI sequence: a plain note gets repeats now and then. They go into the player's own copy of the event
   (frame + 0x30): its REP field, and above it the steps the repeats fill (ratchet_note). A note with a REP of its own keeps it. */
static void glitch_note(uint8_t *mem, seqmod_state_t *s, const uint8_t *seq, uint8_t *frame)
{
    uint16_t *rep = (uint16_t *)(void *)(frame + 0x44);
    if (frame[0x30] != 1 || followplay_linked(mem, seq) < 0 || rep_count(*rep) > 1u || drum_is(s, seq) || gen_replace(s, mem, seq))
        return;
    int32_t step = followplay_step(s, seq), len = *(const int32_t *)(const void *)(frame + 0x38), span = 0;
    if (step < 1 || len < 1)
        return;
    if (seq[0x5e])                                      /* step mode: the event counts 960 to a step */
        len = len > 8 * 960 ? 8 * step : len * step / 960;
    unsigned f = followplay_glitch(mem, s, seq, *(const int64_t *)(const void *)(frame + 0x20), len > 4 * step ? 4 : (len + step / 2) / step, 0, &span);
    if (!f)
        return;
    unsigned steps = (unsigned)((span + step / 2) / step);
    if (len > span)
        f = (f & 0x3fu) | REP_RISE << 6;                /* the note is held on after them: at its own velocity */
    *rep = (uint16_t)(f | steps << 8);
}

int gen_player_note(uint8_t *mem, const uint8_t *seq, uint8_t *frame, int pitch)
{
    if (mem)
        gen_tune_note(mem, seq, *(const uint16_t *)(const void *)(frame + 0x32));
    unsigned m = *(const uint16_t *)(const void *)(frame + 0x30 + MUT_FIELD);
    if (m)
        pitch = mut_pitch(m, pitch);
    if (mem && !seqmod_arp_in((seqmod_state_t *)(mem + SEQMOD_OFFSET), seq))
    {
        glitch_note(mem, (seqmod_state_t *)(mem + SEQMOD_OFFSET), seq, frame);
        rep_first(frame);                               /* REP's Rise; an arp's held note keeps its velocity */
    }
    /* FOL: a melodic Keys / MIDI sequence under a Master guide moves to the master's chord. frame + 0x20 = the note's time as the player
       compared it (pass start + its start, 0x0805d252 .. 0x0805d262); an event pitch of 0 (frame + 0x40) is the pad's own note */
    if (mem && *(const uint16_t *)(const void *)(frame + 0x40))
        pitch = guide_note(mem, (seqmod_state_t *)(mem + SEQMOD_OFFSET), seq, *(const int64_t *)(const void *)(frame + 0x20), pitch);
    return pitch;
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
    struct rep_plan p;
    rep_plan(&p, rat, whole, gated, vel);
    ratchet_play(seq, clock, a3, a5, voice, chan, p.vel[0], t, p.gate[0]);
    rep_book(s, seq, voice, chan, &p, t);
}

/* the chance: a roll that is the same for the same seed, bar, step and lane */
static int rolls(uint32_t seed, uint32_t bar, int step, int lane, int prob)
{
    if (prob >= 100)
        return 1;
    uint32_t h = gen_xor32(seed ^ (bar * 0x9e3779b9u) ^ ((uint32_t)(step + 1) * 0x85ebca6bu) ^ ((uint32_t)lane * 0xc2b2ae35u));
    return (int)(h % 100u) < prob;
}

/* ---- PIT 3e: Tak's trills ----
   Two ways, and every trill lies somewhere between them (Roi, 2026-12-28: "coming and going, not static"): straight = quick even plucks right
   on the note (GEN emulator v52), free = the gimbri emulator's strum (v15, strumStrokes): slow single strokes that speed up and ease off
   again, small slips in time, a weaker up stroke, a swell. free wanders over 8 bars, with a bit of chance for each trill. */
typedef float (*exp2_fn)(float x);
typedef int64_t *(*off2t_fn)(int64_t *out, uint8_t *clock, int32_t offset);
#define fw_exp2  ((exp2_fn)FN(0x0805f728))
#define fw_off2t ((off2t_fn)FN(0x08069c44))      /* sample offset -> sequencer time: the tempo */
#define TRILL_MAX 10

struct trill { int n; int32_t at[TRILL_MAX], gate[TRILL_MAX]; uint8_t vel[TRILL_MAX]; };   /* stroke 0 is the note itself; the odd ones go a degree up */

static float smooth(float x)
{
    x = x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x;
    return x * x * (3.0f - 2.0f * x);
}

/* -1 .. 1 from the next hash */
static float rnd1(uint32_t *h)
{
    *h = gen_xor32(*h + 0x9e3779b9u);
    return (float)(*h >> 8 & 0xffffu) * (1.0f / 32768.0f) - 1.0f;
}

/* hold = ticks to Tak's next note, step = ticks of a step, persec = ticks of a second */
static void trill_plan(struct trill *q, uint32_t seed, uint32_t bar, int st, int vel, int32_t hold, int32_t step, int32_t persec)
{
    uint32_t h = gen_xor32(seed ^ 0x7121u ^ (bar * 0x9e3779b9u) ^ ((uint32_t)(st + 1) * 0x85ebca6bu));
    unsigned b = bar & 7u;
    float free_ = (float)(b < 4u ? b : 8u - b) * 0.25f * 0.6f + 0.2f + 0.3f * rnd1(&h);
    free_ = free_ < 0.0f ? 0.0f : free_ > 1.0f ? 1.0f : free_;
    int longer = hold >= 3 * step && rnd1(&h) < free_ * 1.4f - 0.5f;
    float sec = (float)persec, top = sec / (10.0f - 3.5f * free_);          /* the fastest stroke, in ticks */
    float room = (float)hold * 0.94f, loose = 0.0f, p1 = 0.44f + 0.05f * rnd1(&h), p2 = p1 + 0.3f + 0.03f * rnd1(&h), t = 0.0f;
    int max = TRILL_MAX;
    if (longer) {
        loose = 0.793f * free_ * smooth((room / sec - 0.1f) / 0.7f);
        for (int i = 0; i < 12 && top * fw_exp2(2.2f * loose) > room * 0.3f; i++)
            loose *= 0.8f;                              /* room for a trill, not just two notes */
    } else {
        float fast = (float)step * 0.183f;                                    /* v52: 3 more plucks within 0.55 step */
        top = fast + (top - fast) * free_;
        max = 4;
    }
    q->n = 0;
    while (q->n < max) {
        int k = q->n;
        float u = t / room;
        float c = u < p1 ? 1.0f - smooth(u / p1) : u < p2 ? 0.85f * smooth((u - p1 - 0.06f) / (p2 - p1 - 0.06f))
                                                : 0.85f - 0.8f * smooth((u - p2) / (1.0f - p2) * 1.2f);     /* 1 slowest, 0 full speed */
        float T = longer ? top * fw_exp2(2.2f * loose * c) : top;
        if (k && t >= room - 0.5f * T)
            break;
        float x = u > 1.0f ? 1.0f : u;
        __asm__("vsqrt.f32 %0, %0" : "+t"(x));                  /* bank 2 has no libm */
        float calm = 1.0f - 4.0f * x * (1.0f - x);
        float v = longer ? 1.0f - 0.48f * free_ * (calm + (c - calm) * loose) : k ? 0.55f + 0.25f * free_ : 1.0f;
        if (k & 1)
            v *= 1.0f - 0.22f * free_;
        v *= 1.0f + 0.12f * free_ * rnd1(&h);
        float slip = k ? T * (0.07f + 0.06f * loose) * free_ * rnd1(&h) : 0.0f;
        int w = (int)((float)vel * v);
        q->at[k] = (int32_t)(t + slip);
        q->gate[k] = (int32_t)(T * 1.02f);
        q->vel[k] = (uint8_t)(w < 1 ? 1 : w > 127 ? 127 : w);
        t += T;
        q->n = k + 1;
    }
}

/* which steps a lane really plays this bar, after every chance. Tak's soft ghost hits do not count: a note is held through them */
uint64_t genlive_lane_hits(const struct gen_out *o, const uint8_t *clap_prob, const struct gen_pset *ps, uint32_t seed, uint32_t bar, int lane, int len)
{
    const struct gen_lane_o *L = lane == 0 ? &o->dum : &o->tak;
    uint64_t m = 0;
    for (int st = 0; st < len; st++)
        if (lane == 2 ? o->clap[st] : L->hits[st])
            if (rolls(seed, bar, st, lane, gen_chance(ps, lane == 2 ? clap_prob[st] : L->prob[st])))
                m |= (uint64_t)1 << st;
    return m;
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
    arp_state_t *a = (arp_state_t *)(mem + ARP_OFFSET);
    struct gen_out *o = (struct gen_out *)&a->gen_scratch;
    if (k >= len || grid_t(k, unit, n, d) >= hi) {      /* no step falls in this window: a followed GEN works out its next bar (followplay.c) */
        if (guide_idle(mem, s, cell))
            return;
        followplay_idle(mem, s, seq, cell, g, len, unit, n, d, base, k, o);
        return;
    }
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
    gen_rep_marks(&p, bar, o);
    /* PITCH 2: the pitch engine (settings on): notes from the scale, and its Wire edits to the hits in o */
    struct gen_pitch_out *po = (struct gen_pitch_out *)&a->gen_pitch;
    int pitched = gen_pitch_run(mem, cell, g, &p, bar, o, po, 0);
    struct gen_follow how;                             /* field by field: a whole zero would be a memset, which sits in bank 1 */
    how.role = how.ind = how.keep_tak = 0;
    how.lead = 0;
    uint64_t soft = 0;                                  /* FOL 1b: a follower reshapes o to its leader's rhythm; soft = Perc hits next to the kick */
    followplay_apply(mem, s, seq, cell, g, pitched, bar, len, unit, n, d, base, o, pitched ? po->clap_prob : 0, &soft, &how);
    soft &= ~gen_reps(&p, bar, o, pitched ? po->tfl : 0, &how);        /* the ratchets as REP fields (rep.h) */

    /* PADS output (gen.h GEN_PSET_PADS): each lane plays its own pad, chan 0x100 | pad as drum mode does (stock's note-on, 0x0805cf1a: PADS
       mode takes the pad from the channel; KEYS mode, setting 0xb8 = 1, sends every note to the Play Pad, 0xb9), the note raw (a Slicer: 36 = slice 1; not through the sequence's scale).
       Pitch on: only Tak is pitched, around its note; Dum and Clap stay plain hits. */
    const struct gen_pset *ps = gen_pset(mem, cell);
    int padm = ps && (ps->flags & GEN_PSET_PADS);
    float duty = *(const float *)(pat + PAT_DUTY);
    if (!(duty > 0.01f && duty < 1.0f))
        duty = 1.0f;
    uint64_t hits[3];
    int total = 0;
    for (int i = 0; i < 3; i++) {
        hits[i] = genlive_lane_hits(o, pitched ? po->clap_prob : o->clap_prob, ps, i == 1 ? g->tak.seed : g->dum.seed, bar, i, len);
        for (uint64_t m = hits[i]; m; m &= m - 1u)
            total++;
    }
    followplay_record(mem, seq, bar, len, hits);        /* a followed GEN keeps what it plays this bar for its followers */
    int bass = pitched && guide_bass(mem, s, cell);       /* role Bass under a Master guide: its notes are the master's chord roots */
    uint64_t line = padm ? hits[1] : hits[0] | hits[1] | hits[2];
    struct guide_at ga = {cell, len, unit, base, n, d, bar, g->tak.seed ^ g->dum.seed};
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
                rat = L->ratchet[st];
            } else if (L->orn[st]) {
                vel = L->orn[st];
                prob = L->prob[st];
            } else {
                continue;
            }
            if (!rolls(seed, bar, st, lane, gen_chance(ps, prob)))   /* CHANCE: the same roll, so turning it down only takes hits away */
                continue;
            if (soft >> st & 1u)
                vel = vel * 65 / 100;                   /* Perc next to the kick */
            int main = lane == 2 || L->hits[st], nx = gen_next(hits[lane], st, len), melody = pitched && (!padm || lane == 1), up = -1;
            int low = bass && melody;
            if (low) {
                if (!padm && ((main ? 0u : (unsigned)(line >> st)) | (lane > 0 && (hits[0] >> st & 1u)) | (lane > 1 && (hits[1] >> st & 1u))) & 1u)
                    continue;                           /* another lane has this step already */
                nx = gen_next(line, st, len);
            }
            int hold = !rat;                              /* LENGTH; repeats stay short, and so does a ghost hit unless it is on the key of the
                                                           note before: stock cuts that one here, so the ghost hit holds on for it */
            if (low) {
                int m = guide_bass_midi(mem, s, &ga, line, st);
                m += 12 * GEN_PSET_OCT(ps, lane);
                if (padm)
                    m = (int)g->tak_note + m - 36;      /* C = the Tak note */
                pitch = (unsigned)(m < 0 ? 0 : m > 127 ? 127 : m);
                if (!main)
                    hold = 0;
            } else if (melody) {
                int m = main ? gen_pitch_midi(g, po, lane, st, pitched)      /* lane 0 Dum, 1 Tak, 2 Clap */
                             : gen_pitch_ghost(g, po, st, (st + nx) % len, pitched);   /* a soft ghost hit leads into Tak's next note */
                if (!main && m != gen_pitch_midi(g, po, 1, gen_prev(hits[1], st, len), pitched))
                    hold = 0;
                if (lane == 1 && main && (po->tfl[st] & GEN_TF_TRILL) && !rat)
                    up = gen_pitch_midi(g, po, GEN_LANE_UP, st, pitched);
                if (m >= 0) {
                    if (padm)
                        m = (int)g->tak_note + m - 60;           /* around the Tak note */
                    pitch = (unsigned)(m < 0 ? 0 : m > 127 ? 127 : m);
                }
                gpct = gen_pitch_gate(po, lane, st);
            }
            int32_t whole = (int32_t)(grid_t(k + gate, unit, n, d) - at);       /* gate steps of the ratio grid */
            int32_t gated = (int32_t)((float)whole * duty * (float)gpct / 100.0f + 0.5f);
            if (!hits[lane])
                hold = 0;                               /* only ghost hits: nothing to hold on for */
            int32_t next = (int32_t)(grid_t(k + nx, unit, n, d) - at);
            if (hold) {                                 /* LENGTH */
                int32_t g0 = gated;
                gated = gen_length(ps ? GEN_PSET_LEN(ps) : 0u, g0, next, (int32_t)pass, total);
                if (gated > next && gated > g0 && *(const volatile uint32_t *)(seq + SEQ_OFFS_N) >= 20u)
                    gated = next > g0 ? next : g0;      /* many notes held already (stock can end 32): no overlap for this one */
            }
            uint32_t voice = padm || pitched ? pitch : fw_voice(pat + PAT_SCALE, pitch);   /* pitched: GEN's scale, not the sequence's */
            uint16_t chan = padm ? (uint16_t)(EV_CHAN + GEN_PSET_PAD(ps, lane)) : EV_CHAN;
            gen_tune_note(mem, seq, chan);
            if (up >= 0) {
                struct trill q;
                int64_t t0 = 0, t1 = 0;
                if (padm)
                    up = (int)g->tak_note + up - 60;
                up = up < 0 ? 0 : up > 127 ? 127 : up;
                fw_off2t(&t0, clock, 0);
                fw_off2t(&t1, clock, 48000);
                int32_t step = (int32_t)(grid_t(k + 1, unit, n, d) - at), persec = (int32_t)(t1 - t0);
                if (persec < step || persec > step * 64)
                    persec = step * 6;                  /* no tempo to be had: as if 96 BPM */
                trill_plan(&q, seed, bar, st, vel, next, step, persec);
                for (int j = 0; j < q.n; j++) {
                    int32_t end = gated > next ? gated : next, gl = j + 1 < q.n ? q.gate[j] : end - q.at[j];   /* the last one is held as the note would be */
                    if (j)
                        rep_put(s, seq, j & 1 ? (uint32_t)up : voice, chan, q.vel[j], base + at + q.at[j], gl);
                    else
                        ratchet_play(seq, clock, a3, a5, voice, chan, q.vel[0], base + at, gl < 1 ? 1 : gl);
                }
                continue;
            }
            lane_note(s, seq, clock, a3, a5, voice, chan, (uint8_t)(vel < 1 ? 1 : vel > 127 ? 127 : vel), base + at, gated, whole,
                      (unsigned)rat);
        }
    }
}
