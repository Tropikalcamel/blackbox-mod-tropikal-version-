/*
 * Sequencer mod, stage 0b: Ratio N:D per sequence. Original 1010music Blackbox, firmware 3.1.9.
 *
 * Stock: a sequence's step length comes from one engine function, FUN_0805cac0(out, seq): the current pattern's
 * Step Len index (pattern state [0], seq + 0xc20) picks a beat value from the float table at 0x080eca6c, times 960,
 * rounded to whole ticks into the int64 at out. Only the sequence player calls it (5 calls, 0x0805d464 ..
 * 0x0805e51a). Notes are stored per step, so a longer or shorter step plays the whole sequence slower or faster
 * (checked on the unit: 1/16 -> 1/8 plays at half speed).
 *
 * Ratio N:D: one step = base x D / N, so N steps take the time of D base steps (5:3 on 1/16 = 5 steps in the time of
 * 3 sixteenths). This wraps the 5 calls: stock computes the base, then the ratio scales it. 1:1 (or no entry) is
 * stock, bit for bit; so is any N:N. Ticks stay int32 here (the firmware has no 64-bit division, as groove.c notes; a
 * step is at most 32 beats = 30720 ticks, times 16 still far inside int32).
 *
 * Rounding: a step is whole ticks, so 7:4 on 1/16 is 137 ticks, not 137.14. Within one loop that is at most a few
 * ticks off; the loop-start correction that keeps it from adding up loop after loop comes with the continue logic.
 *
 * Engine state: 4 KB of the boot-time SDRAM block (master.c, SEQMOD_OFFSET), keyed by sequence object like seqfix.c's
 * clock slots. No block (the boot hook did not run) = stock.
 *
 * The setting: two rows on the sequence settings page, "Ratio N:" and "Ratio D:" (1..16), params P_RATIO_N /
 * P_RATIO_D in the cell's layer 0 store, beside Duty Cycle and Quant Size. They go where stock's own sequence settings
 * go:
 *  - the page: appended to stock's two zero-ended row lists in place (Normal 0x080eef28, MIDI 0x080eeee0; each has 36
 *    halfword slots and only the two sites 0x08098f96 / 0x0809983a read them), after Quant Size. A page holds 8 rows;
 *    both lists go from 4 to 6;
 *  - the store: added after the sequence cell's last default (bl store_add @0x08094426, "0x7a = 0"); a store holds 64
 *    entries, a sequence cell had 13;
 *  - the save: the registration's xml names ("rationum", "ratioden") in the project file. Stock ignores attributes it
 *    does not know, so the project opens on stock and plays at its base Step Len;
 *  - the engine: the app's set handler sends every sequence param to the cell's engine object (FUN_0804c59c), and
 *    loading or switching a cell re-sends its whole layer 0 store (FUN_080985a0). The object's message loop handles
 *    Step Len / Step Count / Duty at 0x0805ed38 and drops the rest at 0x0805ed64 (cmp #0x49; bne): seqmod_msg_thunk
 *    takes that drop, with the sequence object in r5, and sets the ratio there. So the ratio lives on the engine side
 *    exactly as long as the cell does;
 *  - the layer: the set handler writes a sequence param into the pattern being edited (the cell's 0xc0), except Duty
 *    Cycle, which goes to layer 0. seqmod_layer_thunk (the bl that reads 0xc0, @0x0809fe48) does the same for ours.
 *
 * Step Count snaps to multiples of N / gcd(N, D): every that many steps land back on the base grid (5:4 -> 5, 10, 15
 * .. 255; 6:4 = 3:2 -> 3, 6, 9 ..; N:N -> no snapping). Turning it up goes to the next multiple, down to the one below,
 * so the knob never sticks. A ratio change re-snaps all four patterns' counts to the multiple at or below (one unit
 * when the count is below that) and sends them to the engine, as stock sends its own.
 */
#include <stdint.h>

#define FN(addr) ((addr) | 1u)

typedef int64_t *(*step_ticks_fn)(int64_t *out, uint8_t *seq);
typedef void (*register_num_fn)(void *table, int param, int type, const char *label, int min, int max, const char *xml);
typedef void (*store_add_fn)(void *store, int param, int value);
typedef int (*setting_fn)(const void *store, int param);
typedef void (*store_set_fn)(void *store, int param, int value);
typedef void (*register_list_fn)(void *table, int param, const char *label, const char *const *names, int count,
                                 const char *xml);
typedef void (*send_fn)(void *engine, uint32_t cell, int param, int value, int zero, unsigned layer);

#define fw_step_ticks   ((step_ticks_fn)FN(0x0805cac0))
#define fw_register_num ((register_num_fn)FN(0x0808c12c))
#define fw_store_add    ((store_add_fn)FN(0x08093ef6))
#define fw_setting      ((setting_fn)FN(0x08093e9c))
#define fw_store_set    ((store_set_fn)FN(0x08093ecc))
#define fw_register_list ((register_list_fn)FN(0x0808c0d8))
#define fw_send         ((send_fn)FN(0x0804c59c))        /* app -> engine: one param of one cell layer */
#define ENGINE          ((void *)0x2400a9c0u)

#define P_RATIO_N     0x166      /* clean ids: unregistered by stock and no immediate in its code; test_param_ids.py checks */
#define P_RATIO_D     0x16b      /* (not 0x1ad / 0x1ae: lfo.c computes LFO 3 onto them) */
#define P_LAUNCH      0x177      /* launch mode: free in stock's registry, its code and ours (test_param_ids.py) */
#define LAUNCH_BAR    0          /* stock: the next multiple of Quant Size */
#define LAUNCH_STEP   1          /* the lane's next step on its own grid */
#define LAUNCH_CYCLE  2          /* the next start of a loop, as if it had run since Play: in phase */
#define LAUNCH_CONT   3          /* the next step, entered at the step it would be on had it run since Play */
#define LAUNCH_MODES  4
#define P_REALIGN     0x185      /* realign: back to step 1 on every n-bar line (free id, as P_LAUNCH) */
#define REALIGNS      6
#define BAR_TICKS     3840       /* 4 beats x 960 (the Step Len table is in beats, x 960: 1/16 = 240) */
#define P_STEP_COUNT  0x86
#define P_LAYER       0xc0       /* in layer 0: the pattern being edited */
#define TYPE_INT      1          /* as chopmode.c's Roll */
#define LAYERS        4
#define LAYER_SIZE    0x2c       /* a cell's four layer stores sit side by side (FUN_08097ce8) */
#define COUNT_MAX     256u       /* Step Count's registered range is 1 .. 256 */

uint8_t *master_block(void);                 /* master.c: the boot-time SDRAM block, or 0 */

#define PRISM_BYTES   0x56800u               /* master.c */
#define SEQMOD_OFFSET (PRISM_BYTES + 0x3e110u)
#define SEQMOD_BYTES  0x1000u
#define MAGIC         0x53514d34u            /* "SQM4": the lane record has the step length it last played */
#define SLOTS         64                     /* sequence objects: 20 engine cells, room to spare */

struct seqmod_state {
    uint32_t magic;
    struct {
        const void *seq;
        uint8_t n, d, _r[2];
    } ratio[SLOTS];
    struct {                                 /* per lane: the grid time of its last played step (0d), its launch mode */
        const void *seq;
        uint8_t mode, realign, pending, has_t;   /* launch mode; realign index; a Continue entry is due */
        int64_t t, prev;                         /* this step's grid time, the one before */
        int32_t step;                            /* the (rounded) step it last entered with; 0 = none yet */
    } last[SLOTS];
};
_Static_assert(sizeof(struct seqmod_state) <= SEQMOD_BYTES, "master.c gives seqmod.c 0x1000 bytes");

static volatile struct seqmod_state *state(void)
{
    uint8_t *mem = master_block();
    if (!mem)
        return 0;
    volatile struct seqmod_state *s = (volatile struct seqmod_state *)(mem + SEQMOD_OFFSET);
    if (s->magic != MAGIC) {
        for (int i = 0; i < SLOTS; i++) {
            s->ratio[i].seq = 0;
            s->ratio[i].n = s->ratio[i].d = 1;
            s->last[i].seq = 0;
        }
        s->magic = MAGIC;
    }
    return s;
}

static int find(volatile struct seqmod_state *s, const void *seq, int create)
{
    int free_slot = -1;
    for (int i = 0; i < SLOTS; i++) {
        if (s->ratio[i].seq == seq)
            return i;
        if (free_slot < 0 && !s->ratio[i].seq)
            free_slot = i;
    }
    if (create && free_slot >= 0) {
        s->ratio[free_slot].seq = seq;
        s->ratio[free_slot].n = s->ratio[free_slot].d = 1;
    }
    return create ? free_slot : -1;
}

/* Set a sequence's ratio; 1:1 frees its slot. Any other N:N keeps it (and plays as stock), so N and D, which arrive
   one message at a time, never lose each other. Returns 0 when it cannot be kept (no block, no free slot). */
int seqmod_set_ratio(const void *seq, unsigned n, unsigned d)
{
    volatile struct seqmod_state *s = state();
    if (!s || n < 1 || n > 16 || d < 1 || d > 16)
        return 0;
    if (n == 1 && d == 1) {
        int i = find(s, seq, 0);
        if (i >= 0)
            s->ratio[i].seq = 0;
        return 1;
    }
    int i = find(s, seq, 1);
    if (i < 0)
        return 0;
    s->ratio[i].n = (uint8_t)n;
    s->ratio[i].d = (uint8_t)d;
    return 1;
}

/* A sequence's ratio, 1:1 when it has none. */
void seqmod_ratio(const void *seq, unsigned *n, unsigned *d)
{
    volatile struct seqmod_state *s = state();
    int i = s ? find(s, seq, 0) : -1;
    *n = i >= 0 ? s->ratio[i].n : 1u;
    *d = i >= 0 ? s->ratio[i].d : 1u;
}

/* Replaces the player's 5 calls to FUN_0805cac0: the stock step, then base x D / N, rounded to the nearest tick. */
int64_t *seqmod_step_ticks(int64_t *out, uint8_t *seq)
{
    fw_step_ticks(out, seq);
    unsigned n, d;
    seqmod_ratio(seq, &n, &d);
    if (n == d)
        return out;
    int32_t t = (int32_t)*out;
    if (t <= 0 || t > 30720 * 4)
        return out;                          /* not a step length this knows: leave stock's */
    int32_t scaled = (t * (int32_t)d + (int32_t)n / 2) / (int32_t)n;
    *out = scaled > 0 ? scaled : 1;
    return out;
}

/* ---- the setting ---- */

static unsigned clamp16(int v)
{
    return v < 1 ? 1u : v > 16 ? 16u : (unsigned)v;
}

/* The Step Count unit under N:D: N / gcd(N, D), the steps it takes to land back on the base grid. */
unsigned seqmod_unit(unsigned n, unsigned d)
{
    unsigned a = n, b = d;
    while (b) {
        unsigned t = a % b;
        a = b;
        b = t;
    }
    return a ? n / a : 1u;
}

/* Step Count `count` as a multiple of `unit` in 1 .. 256: up to the next one when it went up from `old`, else down
   to the one at or below; never below one unit. unit <= 1 leaves it alone. */
int seqmod_snap(unsigned unit, int count, int old)
{
    if (unit <= 1)
        return count;
    int u = (int)unit, top = (int)(COUNT_MAX - COUNT_MAX % unit);
    int c = count > old ? (count + u - 1) / u * u : count / u * u;
    return c < u ? u : c > top ? top : c;
}

static const char *const launch_names[LAUNCH_MODES] = {"Bar", "Step", "Cycle", "Continue"};
static const char *const realign_names[REALIGNS] = {"Off", "1 bar", "2 bars", "4 bars", "8 bars", "16 bars"};

void seqmod_register(void *table)                     /* from comp_register, with the other registrations */
{
    fw_register_num(table, P_RATIO_N, TYPE_INT, "Ratio N:", 1, 16, "rationum");
    fw_register_num(table, P_RATIO_D, TYPE_INT, "Ratio D:", 1, 16, "ratioden");
    fw_register_list(table, P_LAUNCH, "Launch:", launch_names, LAUNCH_MODES, "launchmode");
    fw_register_list(table, P_REALIGN, "Realign:", realign_names, REALIGNS, "realign");
}

/* Replaces the sequence cell's last default (bl FUN_08093ef6 @0x08094426, "0x7a = 0"): ours follow it, at 1:1. */
void seqmod_defaults(void *store, int param, int value)
{
    fw_store_add(store, param, value);
    fw_store_add(store, P_RATIO_N, 1);
    fw_store_add(store, P_RATIO_D, 1);
    fw_store_add(store, P_LAUNCH, LAUNCH_BAR);
    fw_store_add(store, P_REALIGN, 0);
}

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
static int64_t step_exact(uint8_t *seq, uint32_t step, int64_t *den)
{
    unsigned n, d;
    seqmod_ratio(seq, &n, &d);
    *den = 1;
    if (n != d) {
        int64_t base;
        fw_step_ticks(&base, seq);
        if (base > 0 && base <= 30720 * 4) {
            *den = n;
            return base * d;
        }
    }
    return (int32_t)step;
}

static int64_t grid_point(int64_t k, int64_t num, int64_t den)  /* step k's time: k x num / den, rounded once */
{
    return floor_div(2 * k * num + den, 2 * den);
}

static int64_t grid_snap(int64_t t, int64_t num, int64_t den, int64_t *kout)
{
    int64_t k = floor_div(t * den, num);
    int64_t lo = grid_point(k, num, den), hi = grid_point(k + 1, num, den);
    if (t - lo >= hi - t) {
        lo = hi;
        k++;
    }
    if (kout)
        *kout = k;
    return lo;
}

/* The lane record: a lane's last played step, by grid time (0d), and its launch mode. -1 = none (or no block). */
static int lane_slot(const void *seq, int create)
{
    volatile struct seqmod_state *s = state();
    if (!s)
        return -1;
    int free_slot = -1;
    for (int i = 0; i < SLOTS; i++) {
        if (s->last[i].seq == seq)
            return i;
        if (free_slot < 0 && !s->last[i].seq)
            free_slot = i;
    }
    if (create && free_slot >= 0) {
        s->last[free_slot].mode = LAUNCH_BAR;
        s->last[free_slot].realign = 0;
        s->last[free_slot].pending = 0;
        s->last[free_slot].has_t = 0;
        s->last[free_slot].step = 0;
        s->last[free_slot].seq = seq;
        return free_slot;
    }
    return -1;
}

static void last_set(const void *seq, int64_t t)
{
    int i = lane_slot(seq, 1);
    if (i >= 0) {
        volatile struct seqmod_state *s = state();
        s->last[i].prev = s->last[i].has_t ? s->last[i].t : t;
        s->last[i].t = t;
        s->last[i].has_t = 1;
    }
}

static int last_get(const void *seq, int64_t *t)
{
    int i = lane_slot(seq, 0);
    if (i < 0 || !state()->last[i].has_t)
        return 0;
    *t = state()->last[i].t;
    return 1;
}

unsigned seqmod_launch_mode(const void *seq)
{
    int i = lane_slot(seq, 0);
    return i >= 0 ? state()->last[i].mode : LAUNCH_BAR;
}

int64_t seqmod_snap_time(uint8_t *seq, uint32_t step, int64_t t)
{
    int64_t den, num = step_exact(seq, step, &den);
    if (num <= 0)
        return t;                                        /* stock leaves a zero step alone */
    t = grid_snap(t, num, den, 0);
    last_set(seq, t);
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
#define STOCK          ((int64_t)1 << 63)

int64_t seqmod_pattern_time(uint8_t *seq, int64_t now)
{
    if (*(const int64_t *)(seq + SEQ_QUANT) == 0)
        return STOCK;
    const uint8_t *pat = *(uint8_t *const *)(seq + SEQ_PLAYING);
    int idx = *(const int32_t *)(seq + SEQ_STEP_INDEX);
    int64_t last;
    if (!pat || idx < 0 || !last_get(seq, &last))
        return STOCK;
    int count = *(const int32_t *)(pat + PAT_COUNT);
    if (count < 1 || count > 512 || idx >= count)
        return STOCK;
    int64_t step, den;
    seqmod_step_ticks(&step, seq);                       /* the step the player uses: base x D / N, rounded */
    int64_t num = step_exact(seq, (uint32_t)step, &den);
    if (num <= 0)
        return STOCK;
    int64_t k;
    grid_snap(last, num, den, &k);
    int64_t end = grid_point(k + (count - idx), num, den);
    while (end <= now)                                   /* not expected (a step falls due every block): one loop on */
        end += grid_point(k + 2 * count, num, den) - grid_point(k + count, num, den);
    return end;
}

/*
 * Stage 0b, launch modes: a sequence launched while the transport runs (FUN_0805c6f0) sets "before step 1" and
 * makes its first step due at now rounded up to Quant Size (0x0805c74a). Bar keeps that. Step starts on the lane's
 * next grid point; Cycle on the next point where the lane would begin a loop had it run since Play (sequencer time
 * 0), so it comes in exactly in phase with itself, whatever was launched before. Returns INT64_MIN for "as stock".
 */
int64_t seqmod_launch_time(uint8_t *seq, int64_t now)
{
    unsigned mode = seqmod_launch_mode(seq);
    const uint8_t *pat = *(uint8_t *const *)(seq + SEQ_PLAYING);
    if (mode == LAUNCH_BAR || !pat)
        return STOCK;
    int count = *(const int32_t *)(pat + PAT_COUNT);
    if (count < 1 || count > 512)
        return STOCK;
    int64_t step, den;
    seqmod_step_ticks(&step, seq);
    int64_t num = step_exact(seq, (uint32_t)step, &den);
    if (num <= 0)
        return STOCK;
    int64_t k = floor_div(now * den + num - 1, num);    /* the first grid index at or after now */
    while (grid_point(k, num, den) < now)
        k++;
    if (mode == LAUNCH_CYCLE) {
        k = floor_div(k + count - 1, count) * count;
        while (grid_point(k, num, den) < now)
            k += count;
    }
    if (mode == LAUNCH_CONT) {
        int i = lane_slot(seq, 0);
        if (i >= 0)
            state()->last[i].pending = 1;                /* seqmod_step_enter picks the step when it plays */
    }
    return grid_point(k, num, den);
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

int seqmod_step_enter(uint8_t *seq, int idx, int64_t t, int count)
{
    uint8_t *pat = *(uint8_t **)(seq + SEQ_PLAYING);
    if (!pat || count < 1)
        return idx;
    int k = idx, enter = idx == 0;
    int i = lane_slot(seq, 0);
    int64_t den, step;
    seqmod_step_ticks(&step, seq);
    int64_t num = step_exact(seq, (uint32_t)step, &den);
    if (i >= 0 && num > 0) {
        volatile struct seqmod_state *s = state();
        if (s->last[i].pending) {
            s->last[i].pending = 0;
            int64_t kk;
            grid_snap(t, num, den, &kk);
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
    if (!enter || step <= 0)
        return k;
    int64_t into = (int64_t)k * step;                   /* where step k sits from the loop start, as the notes count */
    *(int64_t *)(pat + PAT_BASE) = t - into;
    uint32_t n = 0;
    if (k > 0) {
        struct { uint8_t type, cond; uint16_t chan; uint32_t start, len, id; uint16_t pitch, vel; uint32_t x; } ev;
        int steps = seq[SEQ_STEPMODE] != 0;
        while (fw_list_get(pat + PAT_LIST, n, &ev)
               && (steps ? (int64_t)(ev.start / 960u) * step : (int64_t)ev.start) < into)
            n++;
    }
    *(uint32_t *)(pat + PAT_INDEX) = n;
    return k;
}

/* Engine task, from seqmod_msg_thunk: a param message stock's sequence object does not handle. */
void seqmod_msg(uint8_t *seq, unsigned param, int value)
{
    if (param == P_LAUNCH || param == P_REALIGN) {
        int max = param == P_LAUNCH ? LAUNCH_MODES : REALIGNS;
        int i = lane_slot(seq, value != 0);
        if (i < 0)
            return;
        uint8_t v = value >= 0 && value < max ? (uint8_t)value : 0;
        if (param == P_LAUNCH)
            state()->last[i].mode = v;
        else
            state()->last[i].realign = v;
        return;
    }
    if (param != P_RATIO_N && param != P_RATIO_D)
        return;
    unsigned n, d;
    seqmod_ratio(seq, &n, &d);
    if (param == P_RATIO_N)
        n = clamp16(value);
    else
        d = clamp16(value);
    seqmod_set_ratio(seq, n, d);
}

/* App task, from seqmod_layer_thunk, in the set handler's sequence branch before it stores `value` in a layer and
   sends it to the engine. Returns the layer (low word: ours -> 0, else stock's 0xc0) and the value to store (high
   word: Step Count snapped). A ratio change also re-snaps the four patterns' Step Counts here. */
uint64_t seqmod_ui_set(uint8_t *store0, unsigned param, int value, const uint8_t *ref)
{
    unsigned layer;
    if (param == P_LAUNCH || param == P_REALIGN) {
        layer = 0;                                       /* one launch mode per sequence, like Duty Cycle */
    } else if (param == P_RATIO_N || param == P_RATIO_D) {
        layer = 0;
        unsigned n = clamp16(param == P_RATIO_N ? value : fw_setting(store0, P_RATIO_N));
        unsigned d = clamp16(param == P_RATIO_D ? value : fw_setting(store0, P_RATIO_D));
        unsigned unit = seqmod_unit(n, d);
        uint16_t a = *(const uint16_t *)(ref + 4);
        uint32_t cell = ((a >> 8) & 0x1fu) << 16 | ((a >> 4) & 0xfu) << 8 | (a & 0xfu);   /* as the handler builds it */
        for (unsigned k = 0; k < LAYERS; k++) {
            uint8_t *store = store0 + k * LAYER_SIZE;
            int c = fw_setting(store, P_STEP_COUNT);
            int s = seqmod_snap(unit, c, c);
            if (c > 0 && s != c) {
                fw_store_set(store, P_STEP_COUNT, s);
                fw_send(ENGINE, cell, P_STEP_COUNT, s, 0, k);
            }
        }
    } else {
        layer = (unsigned)fw_setting(store0, P_LAYER);
        if (param == P_STEP_COUNT && (layer & 0xffu) < LAYERS) {
            unsigned unit = seqmod_unit(clamp16(fw_setting(store0, P_RATIO_N)), clamp16(fw_setting(store0, P_RATIO_D)));
            value = seqmod_snap(unit, value, fw_setting(store0 + (layer & 0xffu) * LAYER_SIZE, P_STEP_COUNT));
        }
    }
    return (uint64_t)(uint32_t)value << 32 | layer;
}
