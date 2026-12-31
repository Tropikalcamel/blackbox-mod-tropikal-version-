/*
 * Sequencer mod, bank 2 side: the step grid, launch and pattern-change timing, and what happens as each step is
 * entered (exact loop start, Launch Continue, Realign, a Step Len change keeping the step). Moved out of seqmod.c
 * for room in bank 1 (SEQ 0b.7). Calls only the firmware and seqmod.h's inlines, never the cave (test_bank2.py);
 * the state block comes in by pointer. Bank 1 (seqmod.c) calls in here only when b2_live() says this payload is
 * the one it was linked with, and does as stock otherwise.
 */
#include <stdint.h>
#include "seqmod.h"
#include "auto.h"

#define FN(addr) ((addr) | 1u)
#define SEQMOD_OFFSET (0x56800u + 0x3e110u)            /* seqmod.c: the state's place in the master block */

/*
 * Stage 0c: the step grid. Stock's player (FUN_0805d8c4), each time a step falls due, puts it on the nearest
 * multiple of the step length counted from sequencer time 0 (0x0805dc9c .. 0x0805dcfc, ties go up), so steps stay on
 * a fixed grid. Under a ratio the step is rounded (7:4 on 1/16 = 137, not 137.14), and a grid of 137s misses the
 * beat: 7 x 137 = 959. So the grid is the exact one instead: step k at k x base x D / N, rounded once per point,
 * never accumulated. Every N steps land on D base steps exactly, for ever (7:4: 7 steps = 960 ticks, every time).
 * No ratio (or N:N): the grid points are the multiples of stock's step, the same choice stock makes.
 * 64-bit division is the firmware's own __aeabi_ldivmod (0x080c8494, which the player itself calls here).
 */
typedef int64_t (*ldiv_fn)(int64_t num, int64_t den);
#define fw_ldiv ((ldiv_fn)FN(0x080c8494))

static int64_t floor_div(int64_t a, int64_t b)           /* b > 0 */
{
    int64_t q = fw_ldiv(a, b);
    if (q * b > a)
        q--;
    return q;
}

/* One step of `seq` is num / den ticks: the exact ratio step, or stock's step (den 1). 0 = no usable step. */
static int64_t step_exact(seqmod_state_t *s, uint8_t *seq, uint32_t step, int64_t *den)
{
    unsigned n, d;
    seqmod_ratio_in(s, seq, &n, &d);
    *den = 1;
    if (n != d) {
        int64_t base;
        seqmod_fw_step_ticks(&base, seq);
        if (base > 0 && base <= 30720 * 4) {
            *den = n;
            return base * d;
        }
    }
    return (int32_t)step;
}

/*
 * Rubato (AUT 1b): row 0 of the pattern's automation table bends the step length, smoothly - a step is the
 * integral of 1 / factor over its eight points (auto.c). The bend lives in the SAME two functions as the ratio
 * grid, so everything that works on step indices (arp, live GEN, Euclid, drum, launch, pattern change) follows
 * it without knowing. `tab` holds each step's start inside one pass, in 1/den ticks, `cycle` the whole pass;
 * with no bend `tab` is 0 and this is stock's exact ratio grid, to the tick.
 */
struct grid {
    int64_t num, den;                                    /* one step is num / den ticks */
    const uint32_t *tab;                                 /* the pattern's rubato table, or 0 */
    int64_t cycle;                                       /* the whole pattern, in 1/den ticks */
    int64_t len;                                         /* its steps */
};

static void grid_in(seqmod_state_t *s, uint8_t *seq, uint32_t step, struct grid *g)
{
    g->num = step_exact(s, seq, step, &g->den);
    g->tab = 0;
    g->cycle = 0;
    g->len = 0;
    if (g->num > 0 && g->num <= (int64_t)AUTO_BASE_MAX) {
        unsigned len = 0;
        uint32_t cycle = 0;
        const uint32_t *t = auto_grid_for((uint8_t *)s - SEQMOD_OFFSET, seq, (uint32_t)g->num, &len, &cycle);
        if (t && len && cycle) {
            g->tab = t;
            g->len = (int64_t)len;
            g->cycle = (int64_t)cycle;
        }
    }
}

static int64_t grid_point(int64_t k, const struct grid *g)  /* step k's time, rounded once, never accumulated */
{
    if (!g->tab)
        return floor_div(2 * k * g->num + g->den, 2 * g->den);
    int64_t c = floor_div(k, g->len), i = k - c * g->len;
    int64_t x = c * g->cycle + (int64_t)g->tab[i];
    return floor_div(2 * x + g->den, 2 * g->den);
}

static int64_t grid_snap(int64_t t, const struct grid *g, int64_t *kout)
{
    int64_t k;
    if (!g->tab) {
        k = floor_div(t * g->den, g->num);
    } else {
        int64_t x = t * g->den, c = floor_div(x, g->cycle), rem = x - c * g->cycle;
        int64_t i = 0;
        while (i < g->len && (int64_t)g->tab[i + 1] <= rem)
            i++;
        k = c * g->len + i;
    }
    int64_t lo = grid_point(k, g), hi = grid_point(k + 1, g);
    if (t - lo >= hi - t) {
        lo = hi;
        k++;
    }
    if (kout)
        *kout = k;
    return lo;
}

static void last_set(seqmod_state_t *s, const void *seq, int64_t t)
{
    int i = seqmod_lane_in(s, seq, 1);
    if (i >= 0) {
        s->last[i].prev = s->last[i].has_t ? s->last[i].t : t;
        s->last[i].t = t;
        s->last[i].has_t = 1;
    }
}

static int last_get(seqmod_state_t *s, const void *seq, int64_t *t)
{
    int i = seqmod_lane_in(s, seq, 0);
    if (i < 0 || !s->last[i].has_t)
        return 0;
    *t = s->last[i].t;
    return 1;
}

int64_t seqcore_snap_time(seqmod_state_t *s, uint8_t *seq, uint32_t step, int64_t t)
{
    struct grid g;
    grid_in(s, seq, step, &g);
    if (g.num <= 0)
        return t;                                        /* stock leaves a zero step alone */
    t = grid_snap(t, &g, 0);
    last_set(s, seq, t);
    return t;
}

/*
 * Stage 0d: a pattern change waits for the lane's own loop end. Stock (FUN_0805e364, a change asked for while the
 * transport runs) starts the new pattern at the next multiple of Quant Size on the master clock, which can cut a lane
 * in the middle of its loop - a 15-step 5:4 lane is 3 beats long and would be cut by a 2-bar grid. Here it starts on
 * the grid point where the lane's current loop ends: (Step Count - the step just played) steps after that step, on
 * the exact grid, so the new pattern begins where the old one's step 1 would have come round again.
 * Quant Off (0) keeps stock's immediate change; so does anything this cannot see (no step played yet, no record).
 * Returns INT64_MIN for "do as stock".
 */
#define SEQ_PLAYING    0xc20     /* -> the playing pattern state (seqfix.c) */
#define SEQ_STEP_INDEX 0x20      /* int: the step just played (-1 before the first) */
#define SEQ_QUANT      0xcb0     /* int64: Quant Size in ticks (0x0805ee38) */
#define PAT_COUNT      0x04      /* int: the pattern's Step Count */

int64_t seqcore_pattern_time(seqmod_state_t *s, uint8_t *seq, int64_t now)
{
    if (*(const int64_t *)(seq + SEQ_QUANT) == 0)
        return SEQ_STOCK;
    const uint8_t *pat = *(uint8_t *const *)(seq + SEQ_PLAYING);
    int idx = *(const int32_t *)(seq + SEQ_STEP_INDEX);
    int64_t last;
    if (!pat || idx < 0 || !last_get(s, seq, &last))
        return SEQ_STOCK;
    int count = *(const int32_t *)(pat + PAT_COUNT);
    if (count < 1 || count > 512 || idx >= count)
        return SEQ_STOCK;
    int64_t step;
    seqmod_step_in(s, &step, seq);                       /* the step the player uses: base x D / N, rounded */
    struct grid g;
    grid_in(s, seq, (uint32_t)step, &g);
    if (g.num <= 0)
        return SEQ_STOCK;
    int64_t k;
    grid_snap(last, &g, &k);
    int64_t end = grid_point(k + (count - idx), &g);
    while (end <= now)                                   /* not expected (a step falls due every block): one loop on */
        end += grid_point(k + 2 * count, &g) - grid_point(k + count, &g);
    return end;
}

/*
 * Stage 0b, launch modes: a sequence launched while the transport runs (FUN_0805c6f0) sets "before step 1" and
 * makes its first step due at now rounded up to Quant Size (0x0805c74a). Bar keeps that. Step starts on the lane's
 * next grid point; Cycle on the next point where the lane would begin a loop had it run since Play (sequencer time
 * 0), so it comes in exactly in phase with itself, whatever was launched before. Returns INT64_MIN for "as stock".
 */
int64_t seqcore_launch_time(seqmod_state_t *s, uint8_t *seq, int64_t now)
{
    int li = seqmod_lane_in(s, seq, 0);
    unsigned mode = li >= 0 ? s->last[li].mode : LAUNCH_BAR;
    const uint8_t *pat = *(uint8_t *const *)(seq + SEQ_PLAYING);
    if (mode == LAUNCH_BAR || !pat)
        return SEQ_STOCK;
    int count = *(const int32_t *)(pat + PAT_COUNT);
    if (count < 1 || count > 512)
        return SEQ_STOCK;
    int64_t step;
    seqmod_step_in(s, &step, seq);
    struct grid g;
    grid_in(s, seq, (uint32_t)step, &g);
    if (g.num <= 0)
        return SEQ_STOCK;
    int64_t k = floor_div(now * g.den + g.num - 1, g.num);  /* the first grid index at or after now */
    if (g.tab)
        grid_snap(now, &g, &k);                          /* a bent grid is not evenly spaced: find it properly */
    while (grid_point(k, &g) < now)
        k++;
    if (mode == LAUNCH_CYCLE) {
        k = floor_div(k + count - 1, count) * count;
        while (grid_point(k, &g) < now)
            k += count;
    }
    if (mode == LAUNCH_CONT) {
        if (li >= 0)
            s->last[li].pending = 1;                /* seqmod_step_enter picks the step when it plays */
    }
    return grid_point(k, &g);
}

/*
 * Every step, just before it plays: FUN_0805d8c4 @0x0805ddd0 hands the step's index to FUN_0805cda0 (which makes it
 * the lane's current step and moves the cursor), its time on the grid at [sp + 0x20] / [sp + 0x14]. At a loop start
 * (index 0) the loop start (the pattern's +0x38, where its notes are counted from) has just been set by the wrap
 * (0x0805e040 .. 0x0805e0ba): to the nearest multiple of the rounded step, which under 7:4 drifts off the exact grid
 * the steps are on (up to half a 137-tick step). Here the loop start becomes the step's own time.
 * The same point enters a lane part way: Launch Continue (the step it would be on had it run since Play), and
 * Realign (a step that crosses the lane's n-bar line becomes step 1). Entering at step k sets the loop start to
 * k steps before now and the pattern's note pointer (its list's play index, +0x14) past every note before step k,
 * so the notes go on from there, as the wrap does for step 0. Returns the index to play.
 * Notes: in Step Mode (+0x5e) a note's start is in steps of 960, played at loop start + (start / 960) x step; off
 * it, plain ticks from the loop start. The pending-note list and note-offs are not touched.
 * A Step Len change mid-loop (the knob, a modulation, a Ratio change: anything that changes the step the player uses)
 * keeps the step: the player already goes on to the next index, snapped to the new grid, but the loop start was
 * laid for the old step, so the notes would come at loop start + k x the NEW step - early (a burst) or late. The
 * first step after the change enters at its own index, which re-lays the loop start and the note pointer for the
 * new step from there on.
 */
#define SEQ_STEPMODE  0x5e
#define PAT_BASE      0x38       /* int64 */
#define PAT_LIST      0x0c       /* the event list; its play index at +0x14 */
#define PAT_INDEX     0x14
typedef int (*list_get_fn)(void *list, uint32_t i, void *event);
#define fw_list_get   ((list_get_fn)FN(0x08063d08))


/*
 * SEQ 0c.6, per pattern (A - D): PGM, Bank and Direction, worked out as each step is entered.
 * A pattern START: another slot than the last step's, or a restart (time went back, or more than two steps since the
 * last step entered: it was stopped, or launched). Looping the same pattern is not a start.
 * PGM / Bank: at a start, when the pattern has a program and the sequence's MIDI Out is on, Bank (CC 0, if set) then
 * the Program Change go out on its channel, before the step's notes. Both join the engine's queue (ctx + 0x15238) as
 * the note-on's 0x50 does (FUN_0805cef4): the bank as stock's own CC message, 0x53 (controller at +0x10, a 14-bit
 * value at +0x14: the data byte is value >> 7), the program as type 0x55, which stock's dispatcher skips and
 * seqmod_pgm_case (bank 1) sends as 0xC0 | channel, program.
 * Direction: the player's own counter runs forward as stock (so the loop end, the wrap and a pattern change stay its);
 * what changes is which step's notes are laid down: the loop start and the note pointer go to the mapped step, the
 * way Launch Continue and Realign enter a step. Reverse plays step count - 1 - k; Ping-Pong walks 0 .. n-1 .. 1 from
 * the pattern's start (no step played twice at the ends); Random any step.
 */
#define SEQ_MIDI_ON   0x44       /* MIDI Out on (param 0x6b != 0, or a MIDI-mode sequence) */
#define SEQ_MIDI_PORT 0x68
#define SEQ_MIDI_CHAN 0x69       /* 0 .. 15 */
#define MSG_PGM       0x55
#define QUEUE_OFF     0x15238u
typedef void (*post_fn)(void *queue, const void *msg);
#define fw_post ((post_fn)FN(0x0804f504))

static void post(uint8_t *ctx, uint32_t type, const uint8_t *seq, uint32_t a, uint32_t b)
{
    uint32_t m[6] = {type, 0, seq[SEQ_MIDI_PORT], seq[SEQ_MIDI_CHAN], a, b};
    fw_post(ctx + QUEUE_OFF, m);
}

#define MSG_CC        0x53

/* Returns the player's step k (low half) and the step whose notes play, m (high half: the cursor shows it). */
#define SHOWN(k, m)   ((int)(((uint32_t)(k) & 0xffffu) | ((uint32_t)(m) & 0xffffu) << 16))

int seqcore_step_enter(seqmod_state_t *s, uint8_t *seq, int idx, int64_t t, int count, uint8_t *ctx)
{
    uint8_t *pat = *(uint8_t **)(seq + SEQ_PLAYING);
    if (!pat || count < 1)
        return SHOWN(idx, idx);
    int k = idx, enter = idx == 0;
    int i = seqmod_lane_in(s, seq, 1);
    int64_t step;
    seqmod_step_in(s, &step, seq);
    struct grid g;
    grid_in(s, seq, (uint32_t)step, &g);
    int64_t num = g.num;
    if (i >= 0 && s->last[i].rephase) {                 /* 0g: a speed hold let go */
        s->last[i].rephase = 0;
        int32_t st0 = step > 0 && step < 0x7fffffff ? (int32_t)step : 240;
        int32_t gap = (int32_t)t - s->last[i].pgm_t;
        if (s->last[i].pgm_t && gap >= 0 && gap <= 2 * st0)
            s->last[i].pending = 1;                     /* running on: back in phase, as Launch Continue enters */
    }
    if (i >= 0 && num > 0) {
        if (s->last[i].pending) {
            s->last[i].pending = 0;
            int64_t kk;
            grid_snap(t, &g, &kk);
            k = (int)(kk - floor_div(kk, count) * count);
            enter = 1;
        } else if (s->last[i].realign && idx != 0 && s->last[i].has_t) {
            int64_t span = (int64_t)BAR_TICKS << (s->last[i].realign - 1);
            int64_t line = floor_div(t, span) * span;
            if (line > s->last[i].prev && line <= t) {
                k = 0;
                enter = 1;
            }
        }
        if (!enter && idx != 0 && s->last[i].step > 0 && s->last[i].step != (int32_t)step)
            enter = 1;                                  /* Step Len changed: keep the index, re-lay for the new step */
        s->last[i].step = (int32_t)step;
    }
    int m = k;                                          /* the step whose notes play */
    if (i >= 0) {
        unsigned slot = seqmod_slot_of(seq);
        int32_t now = (int32_t)t, last = s->last[i].pgm_t, st = step > 0 && step < 0x7fffffff ? (int32_t)step : 240;
        int fresh = s->last[i].pgm_slot != slot || now < last || now - last > 2 * st;
        s->last[i].pgm_t = now;
        s->last[i].pgm_slot = (uint8_t)slot;
        s->last[i].walk = fresh ? 0 : (uint16_t)(s->last[i].walk + 1);
        int e = seqmod_entry_in(s, seq, slot);
        unsigned dir = e >= 0 ? s->ratio[e].dir : DIR_FWD;
        if (s->last[i].hold & HOLD_RAND)
            dir = DIR_RAND;                             /* 0g: Random held on the SEQS page */
        if (dir != s->last[i].lastdir)
            enter = 1;                                  /* 0g: a Direction change (back to Forward too) re-lays the step */
        s->last[i].lastdir = (uint8_t)dir;
        if (fresh && e >= 0 && s->ratio[e].pgm && ctx && seq[SEQ_MIDI_ON]) {
            if (s->ratio[e].bank)
                post(ctx, MSG_CC, seq, 0, (uint32_t)(s->ratio[e].bank - 1u) << 7);
            post(ctx, MSG_PGM, seq, s->ratio[e].pgm - 1u, 0);
        }
        if (dir == DIR_REV) {
            m = count - 1 - k;
        } else if (dir == DIR_PING) {
            int period = 2 * count - 2, w = period > 0 ? s->last[i].walk % period : 0;
            m = w < count ? w : period - w;
        } else if (dir == DIR_RAND) {
            uint32_t x = s->last[i].rnd ? s->last[i].rnd : (uint32_t)now * 2654435761u + 1u;
            x ^= x << 13; x ^= x >> 17; x ^= x << 5;
            s->last[i].rnd = x;
            m = (int)(x % (uint32_t)count);
        }
        if (m < 0 || m >= count)
            m = k;
        if (dir != DIR_FWD)
            enter = 1;                                  /* every step: the mapped step's notes */
    }
    if (!enter || step <= 0)
        return SHOWN(k, m);
    int64_t into = (int64_t)m * step;                   /* where step k sits from the loop start, as the notes count */
    *(int64_t *)(pat + PAT_BASE) = t - into;
    uint32_t n = 0;
    if (m > 0) {
        struct { uint8_t type, cond; uint16_t chan; uint32_t start, len, id; uint16_t pitch, vel; uint32_t x; } ev;
        int steps = seq[SEQ_STEPMODE] != 0;
        while (fw_list_get(pat + PAT_LIST, n, &ev)
               && (steps ? (int64_t)(ev.start / 960u) * step : (int64_t)ev.start) < into)
            n++;
    }
    *(uint32_t *)(pat + PAT_INDEX) = n;
    return SHOWN(k, m);
}
