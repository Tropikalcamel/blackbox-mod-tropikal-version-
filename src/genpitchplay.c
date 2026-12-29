/*
 * PITCH stage 2 (bank 2): the glue between GEN's players and the pitch engine (gen_pitch.c).
 * Used by genlive.c (the live player, audio task) and genpage2.c (Bake, GUI task). No bank 1 hook: both callers are
 * bank 2 already.
 *
 *  - gen_pitch_run: the pitch settings of a cell (gen.h gen_pset, or the test preset) -> gen_pitch_params, then
 *    gen_pitch_eval. It also edits the rhythm in `o` (Wire: dropped hits, ratchets). Returns 0 when the cell has pitch off:
 *    the caller plays its three fixed notes as before.
 *  - gen_pitch_midi: a step's scale degree -> MIDI note. Step A: whole notes only. The engine's cents are rounded to the
 *    key Allami tunes nearest to them (tune2.c tune_key), and the note's pad is marked with the GEN's scale and root
 *    (genlive.c gen_tune_note), so the quarter tones come from the tuning hook with GEN's own scale, whatever Keys has.
 *    Base octave: Dum C2 (36), Tak and Clap C4 (60), plus the root's pitch class. Ear test: these are guesses.
 *  - Evolve state: 8 slots of gen_evo_state in the tail of the note repeat's block (repeat.h), claimed per cell.
 *
 * Not played: slides (the pad's own Glide does them), per-note cents, Ornament's small velocity changes.
 */
#include <stdint.h>
#include "seqmod.h"
#include "gen.h"
#include "gen_pitch.h"
#include "repeat.h"
#include "tune.h"

#pragma GCC optimize("Os", "no-tree-loop-distribute-patterns")

/* the pitch engine's settings while there is no Pitch tab: GEN_PITCH_PRESET=1 turns this on for every GEN */
#ifndef GEN_PITCH_PRESET
#define GEN_PITCH_PRESET 0
#endif

#define EVO_SLOTS 8
struct evo_slot {
    uint32_t owner;                     /* 0x47450000 | cell + 1, else free */
    struct gen_evo_state es;
};
struct evo_block { struct evo_slot s[EVO_SLOTS]; };
#define EVO_BYTES  1152u               /* 8 x 144 (asserted below) */
#define GEN_EVO_OFFSET (REPEAT_OFFSET + 0x800u - 1152u)
_Static_assert(sizeof(struct evo_block) == EVO_BYTES, "evo block size");
#define EVO_TOKEN  0x47450000u
_Static_assert(sizeof(struct rpt_state) <= 0x800u - EVO_BYTES, "the Evolve slots take the end of note repeat's 0x800");
_Static_assert((GEN_EVO_OFFSET & 3u) == 0, "evo slots are word aligned");

static struct gen_evo_state *evo_for(uint8_t *mem, int cell)
{
    struct evo_slot *sl = ((struct evo_block *)(mem + GEN_EVO_OFFSET))->s;
    uint32_t tok = EVO_TOKEN | (uint32_t)(cell + 1);
    int free_ = -1;
    for (int i = 0; i < EVO_SLOTS; i++) {
        if (sl[i].owner == tok)
            return &sl[i].es;
        if ((sl[i].owner & 0xffff0000u) != EVO_TOKEN && free_ < 0)
            free_ = i;
    }
    int i = free_ >= 0 ? free_ : cell % EVO_SLOTS;      /* all taken: evict (its GEN starts a fresh melody next bar) */
    sl[i].owner = tok;
    sl[i].es.valid = 0;
    return &sl[i].es;
}

static int fdiv_(int a, int b)
{
    int q = a / b;
    return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
}

extern const uint16_t gen_fit_at[GEN_NMAQAM * 12];      /* gen_intiqal_fit.c */
extern const uint8_t gen_fit[];

const uint8_t *gen_intiqal_fit(int scale, int root)
{
    for (int j = 0; j < GEN_NMAQAM; j++)
        if (GEN_MAQAM_SLOTS[j] == scale)
            return gen_fit + gen_fit_at[j * 12 + root];
    return gen_fit;                                     /* not a maqam: a count of 0 (the engine does not ask) */
}

int gen_pitch_run(uint8_t *mem, int cell, const struct gen_knobs *g, const struct gen_params *gp, uint32_t bar,
                  struct gen_out *o, struct gen_pitch_out *po, int task)
{
    struct gen_pitch_params P;
    (void)task;
    const struct gen_pset *ps = gen_pset(mem, cell);
    if (!ps)
        return 0;
#if GEN_PITCH_PRESET
    (void)ps;   /* (the octave offsets still come from ps) */
    P.stab = 600; P.evolve = 300; P.range = 500; P.wire = 0; P.orn = 0; P.intiqal = 0;
    P.grav = 0; P.lock = 50; P.motif = 0; P.phrase = 0; P.rangemode = 0; P.evomode = 0;
    P.chord_on = 0; P.follow = 0; P.gravdir = 0;
#else
    if (!(ps->flags & GEN_PSET_ON))
        return 0;
    P.stab = (uint16_t)(ps->stab * 10u); P.evolve = (uint16_t)(ps->evolve * 10u); P.range = (uint16_t)(ps->range * 10u);
    P.wire = (uint16_t)(ps->wire * 10u); P.orn = (uint16_t)(ps->orn * 10u); P.intiqal = (uint16_t)(ps->intiqal * 10u);
    P.grav = (int16_t)(ps->grav * 10); P.lock = ps->lock;
    P.motif = ps->mode & 3u; P.phrase = (ps->mode >> 2) & 3u; P.rangemode = (uint8_t)GEN_PSET_RNG(ps); P.evomode = (ps->mode >> 6) & 3u;
    P.chord_on = (ps->flags & GEN_PSET_CHORD) ? 1 : 0; P.follow = (ps->flags & GEN_PSET_SCALE) ? 1 : 0;
    P.gravdir = (int8_t)GEN_PSET_GDIR(ps->flags);
#endif
    P.scale = g->scale < GEN_NKEYS ? g->scale : 0;
    P.root = (uint8_t)((g->root + 9u) % 12u);               /* GEN's root 0 = A, the engine's 0 = C */
    P.fit = gen_intiqal_fit(P.scale, P.root);
    P.seed = g->tak.seed ^ (g->dum.seed * 0x9e3779b9u) ^ ((uint32_t)ps->pseed * 0x7f4a7c15u);
#ifdef GEN_PITCH_PROBE
    {   /* the room below this frame: sp - the task's stack base (FreeRTOS pxCurrentTCB 0x2401f2a8, TCB + 0x30 = pxStack) */
        uint32_t sp, base = *(const uint32_t *)(*(const uint32_t *)0x2401f2a8u + 0x30u);
        __asm__ volatile("mov %0, sp" : "=r"(sp));
        uint32_t room = sp > base ? sp - base : 0;
        volatile uint16_t *m = (volatile uint16_t *)(mem + ARP_OFFSET + __builtin_offsetof(struct arp_state, pitch_stk)) + (task & 1);
        if (!*m || room < *m)
            *m = (uint16_t)(room > 0xffffu ? 0xffffu : room);
    }
#endif
    gen_pitch_eval(&P, gp, bar, o, po, evo_for(mem, cell));
    /* the return value carries the octave offsets on to gen_pitch_midi: bit 0 = on, then 3 x 4 bits (offset + 3) */
    int pk = 1;
    for (int l = 0; l < 3; l++)
        pk |= (GEN_PSET_OCT(ps, l) + 3) << (4 + 4 * l);
    return pk;
}

/* a degree of scale sc, its tonic moved by shift cents -> the key Allami tunes to it (from C) */
static int key_of_deg(const struct gen_knobs *g, int sc, int deg, int desc, int shift)
{
    int own = g->scale < GEN_NKEYS ? g->scale : 0, root = (int)((g->root + 9u) % 12u), home = gen_home_tonic(own, root);
    int cents = gen_pitch_cents(sc, deg, desc, home + shift);
    return tune_key((unsigned)own, (unsigned)root, home, cents, fdiv_(cents + 50, 100));
}

static int note_at(int lane, int pk, int key, int oct)
{
    int m = (lane ? 60 : 36) + oct + 12 * (((pk >> (4 + 4 * lane)) & 15) - 3) + key;
    return m < 0 ? 0 : m > 127 ? 127 : m;
}

/* lane 0 Dum, 1 Tak, 2 Clap, GEN_LANE_UP Tak a degree higher; st = step. -1 = this step has no pitch (play the fixed note) */
int gen_pitch_midi(const struct gen_knobs *g, const struct gen_pitch_out *po, int lane, int st, int pk)
{
    int deg, sc = g->scale < GEN_NKEYS ? g->scale : 0, shift = 0, desc = 0, oct = 0, up = lane == GEN_LANE_UP;
    if (up)
        lane = 1;
    if (lane == 0) {
        deg = po->dum[st];
    } else if (lane == 1) {
        deg = po->tak[st];
        desc = po->tfl[st] & GEN_TF_DESC; oct = (po->tfl[st] & GEN_TF_OCT) ? 12 : 0;
        if (po->tm_sc[st] >= 0) { sc = po->tm_sc[st]; shift = po->tm_t[st]; }
    } else {
        deg = po->clap[st];
        desc = po->cfl[st] & GEN_CF_DESC;
        if (po->cm_sc[st] >= 0) { sc = po->cm_sc[st]; shift = po->cm_t[st]; }
    }
    if (deg == GEN_DEG_NONE)
        return -1;
    return note_at(lane, pk, key_of_deg(g, sc, deg + up, desc, shift), oct);
}

int gen_pitch_ghost(const struct gen_knobs *g, const struct gen_pitch_out *po, int st, int nx, int pk)
{
    int sc = g->scale < GEN_NKEYS ? g->scale : 0, shift = 0;
    if (po->tak[nx] == GEN_DEG_NONE)
        return -1;
    if (po->tm_sc[nx] >= 0) { sc = po->tm_sc[nx]; shift = po->tm_t[nx]; }
    return note_at(1, pk, key_of_deg(g, sc, po->tak[nx] - (po->gdeg[st] != GEN_GRACE_NONE), po->tfl[nx] & GEN_TF_DESC, shift), 0);
}

int gen_prev(uint64_t hits, int st, int len)
{
    for (int i = 1; i < len; i++) {
        int q = st - i < 0 ? st - i + len : st - i;
        if (hits >> q & 1u)
            return q;
    }
    return st;
}

int gen_next(uint64_t hits, int st, int len)
{
    for (int i = 1; i < len; i++) {
        int q = st + i >= len ? st + i - len : st + i;
        if (hits >> q & 1u)
            return i;
    }
    return len;
}

/* 0 = as it was; up to 10 (50 on the screen) it grows to the lane's next hit; from there it lies over the next notes, at 20 (100) for a
   whole pass: a drone on a pad that sustains. Stock ends at most 32 notes a sequence (the table at seq + 0x70): more would never end, so
   the overlap is kept to what 20 notes at once give. */
int32_t gen_length(unsigned len20, int32_t now, int32_t next, int32_t pass, int hits)
{
    if (!len20)
        return now;
    int32_t full = next > now ? next : now;
    if (len20 <= 10u)
        return now + (int32_t)((float)(full - now) * (float)len20 * 0.1f + 0.5f);
    if (hits > 20)
        pass = (int32_t)((float)pass * 20.0f / (float)hits);
    int32_t x = (int32_t)(len20 > 20u ? 10u : len20 - 10u);
    return pass <= full ? full : full + (int32_t)((float)(pass - full) * (float)(x * x) * 0.01f + 0.5f);
}

#ifdef GEN_PITCH_PROBE
void gen_pitch_probe_text(const uint8_t *mem, char *out)
{
    const volatile uint16_t *m = (const volatile uint16_t *)(mem + ARP_OFFSET + __builtin_offsetof(struct arp_state, pitch_stk));
    const char *k = "stk A";
    while (*k)
        *out++ = *k++;
    for (int t = 0; t < 2; t++) {
        unsigned v = m[t];
        char b[6]; int n = 0;
        do { b[n++] = (char)('0' + v % 10); v /= 10; } while (v);
        while (n)
            *out++ = b[--n];
        if (!t) { *out++ = ' '; *out++ = 'G'; }
    }
    *out = 0;
}
#endif

/* the engine's gate for this step, percent (100 = unchanged) */
int gen_pitch_gate(const struct gen_pitch_out *po, int lane, int st)
{
    return lane == 0 ? po->dgate[st] : lane == 1 ? po->tgate[st] : po->cgate[st];
}
