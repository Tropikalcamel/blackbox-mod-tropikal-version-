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
 * Not in step A (skipped, not wrong): grace notes, trills, slides, per-note cents.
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
    P.motif = ps->mode & 3u; P.phrase = (ps->mode >> 2) & 3u; P.rangemode = (ps->mode >> 4) & 3u; P.evomode = (ps->mode >> 6) & 3u;
    P.chord_on = (ps->flags & GEN_PSET_CHORD) ? 1 : 0; P.follow = (ps->flags & GEN_PSET_SCALE) ? 1 : 0;
    P.gravdir = (int8_t)GEN_PSET_GDIR(ps->flags);
#endif
    P.scale = g->scale < GEN_NKEYS ? g->scale : 0;
    P.root = (uint8_t)((g->root + 9u) % 12u);               /* GEN's root 0 = A, the engine's 0 = C */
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

/* lane 0 Dum, 1 Tak, 2 Clap; st = step. -1 = this step has no pitch (play the fixed note) */
int gen_pitch_midi(const struct gen_knobs *g, const struct gen_pitch_out *po, int lane, int st, int pk)
{
    int deg, sc = g->scale < GEN_NKEYS ? g->scale : 0, shift = 0, desc = 0, oct = 0, base;
    int home = gen_home_tonic(sc, (int)((g->root + 9u) % 12u));
    if (lane == 0) {
        deg = po->dum[st]; base = 36;
    } else if (lane == 1) {
        deg = po->tak[st]; base = 60;
        desc = po->tfl[st] & GEN_TF_DESC; oct = (po->tfl[st] & GEN_TF_OCT) ? 12 : 0;
        if (po->tm_sc[st] >= 0) { sc = po->tm_sc[st]; shift = po->tm_t[st]; }
    } else {
        deg = po->clap[st]; base = 60;
        desc = po->cfl[st] & GEN_CF_DESC;
        if (po->cm_sc[st] >= 0) { sc = po->cm_sc[st]; shift = po->cm_t[st]; }
    }
    if (deg == GEN_DEG_NONE)
        return -1;
    int cents = gen_pitch_cents(sc, deg, desc, home + shift);
    int m = base + oct + 12 * (((pk >> (4 + 4 * lane)) & 15) - 3) + tune_key((unsigned)(g->scale < GEN_NKEYS ? g->scale : 0), (g->root + 9u) % 12u, home, cents, fdiv_(cents + 50, 100));
    return m < 0 ? 0 : m > 127 ? 127 : m;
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
