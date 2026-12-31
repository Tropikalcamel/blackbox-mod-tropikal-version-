/*
 * The table of Euclid sequences (euclidpage.h), bank 2: its places, and its way into the project file and back. Original
 * 1010music Blackbox, firmware 3.1.9.
 *
 * File: <euc m=".." a0=".." b0=".." .. a3=".." b3=".."/> inside the sequence's <cell>, after <gen> and <follow>, one for each
 * pattern that has rings of its own. m = euc_seq.mode (1 Euclid Pads, 2 melodic); a / b = a lane's 8 bytes (struct
 * euc_lane) as two numbers, the low byte first: a = pulses, hits, rotate, accent (melodic: MUT); b = prob, level (melodic:
 * VELOCITY), note, pad + octave. Stock reads a cell's children by name and never asks for "euc": it opens the file and drops
 * the tag. The mode itself (P_DRUM) is a stock-style setting and was always saved.
 * Not saved: the last Reset (k0) and the chance's seed (it comes from the cell's place).
 * Same three entries as GEN and Follow (gen.c gen_save, gen_load, gen_drop), behind b2_live().
 *
 * Tasks: the page takes places on the GUI task, a load on the disk task, so taking one and filling it is done with the
 * interrupts off (a few hundred instructions). The audio task only reads: it knows an entry by its cell, written last.
 */
#include <stdint.h>
#include "euclidpage.h"
#include "gen.h"

#pragma GCC optimize("Os", "no-tree-loop-distribute-patterns")

#define FN(addr) ((addr) | 1u)
#define fw_open_el     ((void (*)(void *, const char *, int))FN(0x0804b810))          /* as gen.c's */
#define fw_close_el    ((void (*)(void *, int))FN(0x0804b30c))
#define fw_first_child ((const void *(*)(const void *, const char *))FN(0x08049ea4))
#define fw_setting     ((int (*)(const void *, unsigned))FN(0x08093e9c))

static const char names[EUC_LANES][2][3] = {{"a0", "b0"}, {"a1", "b1"}, {"a2", "b2"}, {"a3", "b3"}};

static uint32_t irq_off(void)
{
    uint32_t pm;
    __asm volatile("mrs %0, primask\n\tcpsid i" : "=r"(pm) : : "memory");
    return pm;
}

static void irq_restore(uint32_t pm)
{
    __asm volatile("msr primask, %0" : : "r"(pm) : "memory");
}

void euc_defaults(struct euc_seq *s, unsigned key)
{
    s->cell = EUC_FREE;                                  /* a reader of the table never sees it half made */
    for (unsigned i = 0; i < EUC_LANES; i++) {
        struct euc_lane *l = &s->lane[i];
        l->pulses = 16; l->hits = 0; l->rot = 0; l->accent = 0; l->prob = 100; l->level = 100; l->note = 0;
        l->pad_oct = (uint8_t)(3u << 4 | i);
    }
    s->k0 = 0;
    s->mode = EUC_MODE_PADS;
    s->seed = (uint16_t)(0x5a5au + key * 0x9e3u);
    __asm volatile("dmb" ::: "memory");
    s->cell = (uint8_t)key;
}

struct euc_seq *euc_find(struct euc_state *st, unsigned key)
{
    for (unsigned i = 0; i < EUC_MAX_SEQS; i++)
        if (st->seq[i].cell == key)
            return &st->seq[i];
    return 0;
}

int euc_still(unsigned key)                              /* the entry's sequence (key mod 20 = row x 5 + column) is in a Euclid mode */
{
    unsigned seq = key % 20u;
    const uint8_t *a = (const uint8_t *)(uintptr_t)(GEN_APP_SEQ + seq / 5u * 0x370u + seq % 5u * 0xb0u);    /* pattern A's store */
    return fw_setting(a, P_DRUM) >= EUC_FLAG;
}

static struct euc_seq *take(struct euc_state *st, unsigned key)
{
    for (int pass = 0; pass < 2; pass++) {
        for (unsigned i = 0; i < EUC_MAX_SEQS; i++)
            if (st->seq[i].cell == EUC_FREE) {
                st->pend[i] = EUC_NONE;
                st->want[i] = 0;
                euc_defaults(&st->seq[i], key);
                return &st->seq[i];
            }
        for (unsigned i = 0; i < EUC_MAX_SEQS; i++)      /* full: the ones that left Euclid go back */
            if (!euc_still(st->seq[i].cell))
                st->seq[i].cell = EUC_FREE;
    }
    return 0;
}

struct euc_seq *euc_alloc(struct euc_state *st, unsigned key)            /* a new entry (the defaults); 0 = all 16 places taken */
{
    uint32_t pm = irq_off();
    struct euc_seq *s = take(st, key);
    irq_restore(pm);
    return s;
}

/* The first Euclid sequence since the start, by the page or by a load: the table and the page's own part */
void euc_start(struct euc_state *st)
{
    struct euc_page *pg = euc_pg(st);
    uint32_t pm = irq_off();
    if (st->magic != EUC_MAGIC) {
        for (uint32_t *p = &st->_r; p < (uint32_t *)(void *)(st + 1); p++)
            *(volatile uint32_t *)p = 0;                 /* volatile: no memset (the cave's) */
        for (uint32_t *p = (uint32_t *)(void *)pg; p < (uint32_t *)(void *)(pg + 1); p++)
            *(volatile uint32_t *)p = 0;                 /* the page lives apart from the table now */
        for (unsigned i = 0; i < EUC_MAX_SEQS; i++) {
            st->seq[i].cell = EUC_FREE;
            st->pend[i] = EUC_NONE;
        }
        pg->seq = EUC_FREE;
        pg->fired_k = -1;                                /* no pulse has sounded yet */
        euc_defaults(&pg->blank, 0);                     /* what a pattern without an entry shows (never in the table) */
        pg->blank.cell = EUC_FREE;
        __asm volatile("dmb" ::: "memory");
        st->magic = EUC_MAGIC;
    }
    irq_restore(pm);
}

/* ---- the project file ---- */

static struct euc_state *table(uint8_t *mem)
{
    return mem ? (struct euc_state *)(mem + EUC_OFFSET) : 0;
}

void euc_drop(uint8_t *mem, const void *seq)             /* the cell goes back to stock's defaults, or loads without rings */
{
    struct euc_state *st = table(mem);
    int key = gen_cell_index(seq);
    struct euc_seq *s = st && st->magic == EUC_MAGIC && key >= 0 ? euc_find(st, (unsigned)key) : 0;
    if (s)
        s->cell = EUC_FREE;
}

void euc_save(uint8_t *mem, void *prn, const void *seq)
{
    struct euc_state *st = table(mem);
    int key = gen_cell_index(seq);
    if (!st || st->magic != EUC_MAGIC || key < 0 || !euc_still((unsigned)key))
        return;
    const struct euc_seq *s = euc_find(st, (unsigned)key);
    if (!s || s->mode < EUC_MODE_PADS || s->mode > EUC_MODE_MEL)
        return;
    fw_open_el(prn, "euc", 0);
    gen_attr_int(prn, "m", s->mode);
    for (unsigned i = 0; i < EUC_LANES; i++) {
        const int32_t *w = (const int32_t *)(const void *)&s->lane[i];
        gen_attr_int(prn, names[i][0], w[0]);
        gen_attr_int(prn, names[i][1], w[1]);
    }
    fw_close_el(prn, 0);
}

static int lane_ok(const struct euc_lane *l, int mel)
{
    return l->pulses >= 1 && l->pulses <= EUC_MAX_PULSES && l->hits <= l->pulses && l->rot < l->pulses
        && l->accent <= (mel ? 100u : l->hits) && l->prob <= 100 && l->level >= 1 && l->level <= 127 && l->note <= 127
        && !(l->pad_oct & 0x80u) && (l->pad_oct >> 4 & 7u) <= 6;
}

void euc_load(uint8_t *mem, const void *seq, const void *element)
{
    struct euc_state *st = table(mem);
    int key = gen_cell_index(seq);
    if (!st || key < 0)
        return;
    euc_drop(mem, seq);                                  /* nothing stays from the last project */
    const void *el = element ? fw_first_child(element, "euc") : 0;
    int m = el ? gen_rd(el, "m", 0, EUC_MODE_PADS, EUC_MODE_MEL) : 0;
    if (!m)
        return;
    struct euc_lane in[EUC_LANES];
    unsigned good = 0;
    for (unsigned i = 0; i < EUC_LANES; i++) {
        int32_t *w = (int32_t *)(void *)&in[i];
        w[0] = gen_rd(el, names[i][0], 0, INT32_MIN, INT32_MAX);         /* missing = 0 pulses: not a lane */
        w[1] = gen_rd(el, names[i][1], 0, INT32_MIN, INT32_MAX);
        good |= (unsigned)lane_ok(&in[i], m == EUC_MODE_MEL) << i;
    }
    euc_start(st);
    uint32_t pm = irq_off();
    struct euc_seq *s = euc_find(st, (unsigned)key);     /* the page may have made one a moment ago */
    if (!s)
        s = take(st, (unsigned)key);
    if (s) {
        s->cell = EUC_FREE;
        for (unsigned i = 0; i < EUC_LANES; i++)
            if (good >> i & 1u)
                s->lane[i] = in[i];
        s->k0 = 0;
        s->mode = (uint8_t)m;
        __asm volatile("dmb" ::: "memory");
        s->cell = (uint8_t)key;
    }
    irq_restore(pm);
}
