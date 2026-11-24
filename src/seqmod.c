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
 * stock, bit for bit. Ticks stay int32 here (the firmware has no 64-bit division, as groove.c notes; a step is at
 * most 32 beats = 30720 ticks, times 16 still far inside int32).
 *
 * Rounding: a step is whole ticks, so 7:4 on 1/16 is 137 ticks, not 137.14. Within one loop that is at most a few
 * ticks off; the loop-start correction that keeps it from adding up loop after loop comes with the continue logic.
 *
 * State: 4 KB of the boot-time SDRAM block (master.c, SEQMOD_OFFSET), keyed by sequence object like seqfix.c's
 * clock slots. No block (the boot hook did not run) = stock.
 */
#include <stdint.h>

#define FN(addr) ((addr) | 1u)

typedef int64_t *(*step_ticks_fn)(int64_t *out, uint8_t *seq);
#define fw_step_ticks ((step_ticks_fn)FN(0x0805cac0))

uint8_t *master_block(void);                 /* master.c: the boot-time SDRAM block, or 0 */

#define PRISM_BYTES   0x56800u               /* master.c */
#define SEQMOD_OFFSET (PRISM_BYTES + 0x3e110u)
#define SEQMOD_BYTES  0x1000u
#define MAGIC         0x53514d31u            /* "SQM1" */
#define SLOTS         64                     /* sequence objects: 20 engine cells, room to spare */

struct seqmod_state {
    uint32_t magic;
    struct {
        const void *seq;
        uint8_t n, d, _r[2];
    } ratio[SLOTS];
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

/* Set a sequence's ratio; 1:1 frees its slot. Returns 0 when it cannot be kept (no block, no free slot). */
int seqmod_set_ratio(const void *seq, unsigned n, unsigned d)
{
    volatile struct seqmod_state *s = state();
    if (!s || n < 1 || n > 16 || d < 1 || d > 16)
        return 0;
    if (n == d) {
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

/* Step Count under a ratio: the nearest multiple of N at or below `count` (at least N), at most 256. */
unsigned seqmod_snap_count(const void *seq, unsigned count)
{
    unsigned n, d;
    seqmod_ratio(seq, &n, &d);
    if (n <= 1)
        return count;
    if (count > 256u)
        count = 256u;
    unsigned c = count - count % n;
    return c ? c : n;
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
