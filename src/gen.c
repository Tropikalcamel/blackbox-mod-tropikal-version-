/*
 * GEN per-sequence knobs, bank 2: storage, save and load. Called only from bank 1 behind b2_live() (seqmod.c),
 * with mem = master_block(); never calls the cave.
 *
 * Storage (gen.h): one entry per pattern store (A-D) of row 0..3, column 0..4 = 80. Pattern A: the last GEN_BYTES
 * of seqmod.c's 0x1000 SDRAM block; B-D: the last GEN2_BYTES of seqpage.c's 0x2000 block. Stores sit at fixed
 * addresses, so the index is worked out from the pointer.
 *
 * (GEN Follow: follow.c's <follow .../> rides the same three entry points, gen_save / gen_load / gen_drop.)
 * Save: <gen dd=".." .../> after </sequence>, inside the cell, only for a cell whose entry is used. Stock's loader
 * reads children by name and never asks for "gen", so stock opens the file as before and drops the tag.
 * Load: after stock has loaded the cell, its <gen> child (if any) is read; a cell without one is marked unused,
 * so the last project's knobs do not stay on.
 *
 * Attribute names: dd/ds/dr/dp/dx = Dum density/spread/rotation/Drive/seed, td/ts/tr/tp/tx = Tak (tp = Life),
 * p0 .. pf = the pitch / pads / chance settings (struct gen_pset, one raw byte 0..255 each, in order; written only when any is non-zero; missing = 0 = off),
 * gr grid, cm clap macro, cp coupling, dy dyn, gp grouping, dn/tn/cn bake notes, lv live bits (GEN 1e: 0..3, bit 0 LIVE; written when non-zero; missing = 0). Meter and length come from Ratio and Step Count at bake.
 */
#include <stdint.h>
#include "gen.h"
#include "gen_engine.h"
#include "follow.h"

#pragma GCC optimize("Os", "no-tree-loop-distribute-patterns")

#define FN(addr) ((addr) | 1u)

typedef void (*print_fn)(void *prn, const char *fmt, ...);
typedef void (*pstring_fn)(void *prn, const char *s, int restricted);
typedef void (*open_el_fn)(void *prn, const char *name, int compact);
typedef void (*close_el_fn)(void *prn, int compact);
typedef const void *(*find_attr_fn)(const void *element, const char *name);
typedef int (*parse_int_fn)(const void *attr, int32_t *out);
typedef const void *(*first_child_fn)(const void *element, const char *name);

#define fw_print        ((print_fn)FN(0x0804b1c4))     /* XMLPrinter::Print */
#define fw_print_string ((pstring_fn)FN(0x0804b6e8))   /* XMLPrinter::PrintString */
#define fw_open_el      ((open_el_fn)FN(0x0804b810))   /* XMLPrinter::OpenElement */
#define fw_close_el     ((close_el_fn)FN(0x0804b30c))  /* XMLPrinter::CloseElement */
#define fw_find_attr    ((find_attr_fn)FN(0x0804a4c4)) /* XMLElement::FindAttribute */
#define fw_parse_int    ((parse_int_fn)FN(0x0804a03c)) /* XMLAttribute::QueryIntValue, 0 = ok */
#define fw_first_child  ((first_child_fn)FN(0x08049ea4)) /* XMLNode::FirstChildElement(name): disassembly only */

#define FMT_ATTR  ((const char *)0x080cb0bc)   /* " %s=\"" */
#define FMT_QUOTE ((const char *)0x080cb0c0)   /* "\"" */

/* the entry for index 0..79 (pattern x 20 + row x 5 + col), each table checked for its magic first */
static struct gen_knobs *entry(uint8_t *mem, int i)
{
    if (!mem || i < 0 || i >= GEN_ALL)
        return 0;
    if (i < GEN_CELLS) {
        struct gen_block *b = (struct gen_block *)(mem + GEN_OFFSET);
        if (b->magic != GEN_MAGIC) {
            for (int k = 0; k < GEN_CELLS; k++)
                b->cell[k].used = 0;
            for (uint32_t k = 0; k < GEN_PSET_BYTES; k++)    /* PITCH 2: the pitch settings start off with the table */
                ((uint8_t *)mem + GEN_PSET_OFFSET)[k] = 0;
            b->magic = GEN_MAGIC;
        }
        return &b->cell[i];
    }
    struct gen_block2 *b = (struct gen_block2 *)(mem + GEN2_OFFSET);
    if (b->magic != GEN2_MAGIC) {
        for (int k = 0; k < GEN2_CELLS; k++)
            b->cell[k].used = 0;
        b->magic = GEN2_MAGIC;
    }
    return &b->cell[i - GEN_CELLS];
}

struct gen_pset *gen_pset(uint8_t *mem, int i)
{
    if (!entry(mem, 0) || i < 0 || i >= GEN_ALL)       /* entry(0) starts the tables (and the settings) if needed */
        return 0;
    return (struct gen_pset *)((uint8_t *)mem + GEN_PSET_OFFSET) + i;
}

static void pset_clear(uint8_t *mem, int i)          /* a cell's pitch / pads settings back to off */
{
    struct gen_pset *ps = gen_pset(mem, i);
    if (ps)
        for (uint32_t k = 0; k < sizeof *ps; k++)
            ((uint8_t *)ps)[k] = 0;
}

struct gen_knobs *gen_entry(uint8_t *mem, int i)
{
    return entry(mem, i);
}

int gen_cell_index(const void *seq)
{
    uint32_t off = (uint32_t)seq - GEN_APP_SEQ;
    if ((uint32_t)seq < GEN_APP_SEQ || off >= 4u * 0x370u)
        return -1;
    uint32_t row = off / 0x370u, in = off % 0x370u;
    uint32_t col = in / 0xb0u, pin = in % 0xb0u;
    if (col >= 5u || pin % 0x2cu || pin / 0x2cu >= 4u)
        return -1;                                   /* between cells or between pattern stores */
    return (int)((pin / 0x2cu) * GEN_CELLS + row * 5u + col);
}

void gen_defaults(struct gen_knobs *g)
{
    g->dum.density = 500;
    g->dum.spread = 0;
    g->dum.rotation = 0;
    g->dum.perf = 0;
    g->dum.seed = 0x44554d31;                        /* "DUM1" */
    g->tak.density = 300;
    g->tak.spread = 200;
    g->tak.rotation = 0;
    g->tak.perf = 500;
    g->tak.seed = 0x54414b31;                        /* "TAK1" */
    g->grid = 0;
    g->clap_macro = 0;
    g->coupling = 0;
    g->dyn = 0;
    g->grouping = 0;
    g->scale = g->root = 0;
    g->dum_note = 36;
    g->tak_note = 38;
    g->clp_note = 39;
}

/* a new GEN cell starts in the project's Keys scale and root (stock's settings 0x89 / 0x8a, cell 0x233) */
typedef int (*param_get_fn)(uint8_t *app, const void *ctx, unsigned param, unsigned *out);
#define fw_param_get ((param_get_fn)0x08099505u)

static void keys_scale(struct gen_knobs *g)
{
    uint32_t ctx[2] = {0, 0x233};
    unsigned v = 0;
    fw_param_get((uint8_t *)0x24020088u, ctx, 0x89, &v);
    g->scale = (uint8_t)(v < 106 ? v : 0);
    v = 0;
    fw_param_get((uint8_t *)0x24020088u, ctx, 0x8a, &v);
    g->root = (uint8_t)(v % 12);
}

struct gen_knobs *gen_find(uint8_t *mem, const void *seq)
{
    struct gen_knobs *g = entry(mem, gen_cell_index(seq));
    return g && g->used ? g : 0;
}

struct gen_knobs *gen_get(uint8_t *mem, const void *seq)
{
    struct gen_knobs *g = entry(mem, gen_cell_index(seq));
    if (!g)
        return 0;
    if (!g->used) {
        pset_clear(mem, gen_cell_index(seq));
        gen_defaults(g);
        keys_scale(g);
        g->used = 1;
    }
    return g;
}

/* stock's cell defaults (seqmod_defaults): boot, a new project, a cell cleared, and every cell as a project loads
   (before gen_load reads its <gen> back) */
void gen_drop(uint8_t *mem, const void *seq)
{
    struct gen_knobs *g = gen_find(mem, seq);
    if (g) {
        g->used = 0;
        pset_clear(mem, gen_cell_index(seq));
    }
    follow_drop(mem, seq);                               /* the Follow settings (follow.c) go with the cell, GEN data or not */
    euc_drop(mem, seq);                                  /* and its Euclid rings */
}

/* ---- save ---- */

void gen_attr_int(void *prn, const char *name, int32_t v)
{
    char buf[12];
    char *p = buf + sizeof buf;
    uint32_t u = v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
    *--p = 0;
    do { *--p = (char)('0' + u % 10u); u /= 10u; } while (u);
    if (v < 0) *--p = '-';
    fw_print(prn, FMT_ATTR, name);
    fw_print_string(prn, p, 0);
    fw_print(prn, FMT_QUOTE);
}

static void save_gen(uint8_t *mem, void *prn, const void *seq)
{
    const struct gen_knobs *g = gen_find(mem, seq);
    if (!g)
        return;
    fw_open_el(prn, "gen", 0);
    gen_attr_int(prn, "dd", g->dum.density);
    gen_attr_int(prn, "ds", g->dum.spread);
    gen_attr_int(prn, "dr", g->dum.rotation);
    gen_attr_int(prn, "dp", g->dum.perf);
    gen_attr_int(prn, "dx", (int32_t)g->dum.seed);
    gen_attr_int(prn, "td", g->tak.density);
    gen_attr_int(prn, "ts", g->tak.spread);
    gen_attr_int(prn, "tr", g->tak.rotation);
    gen_attr_int(prn, "tp", g->tak.perf);
    gen_attr_int(prn, "tx", (int32_t)g->tak.seed);
    gen_attr_int(prn, "gr", g->grid);
    gen_attr_int(prn, "cm", g->clap_macro);
    gen_attr_int(prn, "cp", g->coupling);
    gen_attr_int(prn, "dy", g->dyn);
    gen_attr_int(prn, "gp", g->grouping);
    gen_attr_int(prn, "sc", g->scale);
    gen_attr_int(prn, "rt", g->root);
    gen_attr_int(prn, "dn", g->dum_note);
    gen_attr_int(prn, "tn", g->tak_note);
    gen_attr_int(prn, "cn", g->clp_note);
    if (g->used & 12u)                                   /* GEN live (bit 2, REPLACE bit 3): stock ignores it */
        gen_attr_int(prn, "lv", (g->used >> 2) & 3);
    const uint8_t *pb = (const uint8_t *)gen_pset(mem, gen_cell_index(seq));    /* PITCH 3: the pitch / pads settings */
    int any = 0;
    for (unsigned k = 0; pb && k < sizeof(struct gen_pset); k++)
        any |= pb[k];
    if (any) {
        static const char names[16][3] = {"p0", "p1", "p2", "p3", "p4", "p5", "p6", "p7", "p8", "p9", "pa", "pb", "pc", "pd", "pe", "pf"};
        for (unsigned k = 0; k < sizeof(struct gen_pset); k++)
            gen_attr_int(prn, names[k], pb[k]);
    }
    fw_close_el(prn, 0);
}

/* <gen> if the cell has GEN data, then <follow> if it has any Follow value (follow.c): a cell can have either alone */
void gen_save(uint8_t *mem, void *prn, const void *seq)
{
    save_gen(mem, prn, seq);
    follow_save(mem, prn, seq);
    euc_save(mem, prn, seq);                             /* the Euclid rings (euclidtab.c), if the pattern has any */
}

/* ---- load ---- */

int32_t gen_rd(const void *el, const char *name, int32_t def, int32_t lo, int32_t hi)
{
    const void *a = fw_find_attr(el, name);
    int32_t v = def;
    if (!a || fw_parse_int(a, &v) != 0)
        return def;
    return v < lo || v > hi ? def : v;
}

static void load_gen(uint8_t *mem, const void *seq, const void *element)
{
    struct gen_knobs *g = entry(mem, gen_cell_index(seq));
    if (!g || !element)
        return;
    pset_clear(mem, gen_cell_index(seq));
    const void *el = fw_first_child(element, "gen");
    if (!el) {
        g->used = 0;
        return;
    }
    gen_defaults(g);
    g->dum.density  = (uint16_t)gen_rd(el, "dd", g->dum.density, 0, 1000);
    g->dum.spread   = (uint16_t)gen_rd(el, "ds", g->dum.spread, 0, 1000);
    g->dum.rotation = (int16_t)gen_rd(el, "dr", 0, -64, 64);
    g->dum.perf     = (uint16_t)gen_rd(el, "dp", g->dum.perf, 0, 1000);
    g->dum.seed     = (uint32_t)gen_rd(el, "dx", (int32_t)g->dum.seed, INT32_MIN, INT32_MAX);
    g->tak.density  = (uint16_t)gen_rd(el, "td", g->tak.density, 0, 1000);
    g->tak.spread   = (uint16_t)gen_rd(el, "ts", g->tak.spread, 0, 1000);
    g->tak.rotation = (int16_t)gen_rd(el, "tr", 0, -64, 64);
    g->tak.perf     = (uint16_t)gen_rd(el, "tp", g->tak.perf, 0, 1000);
    g->tak.seed     = (uint32_t)gen_rd(el, "tx", (int32_t)g->tak.seed, INT32_MIN, INT32_MAX);
    g->grid         = (uint16_t)gen_rd(el, "gr", 0, 0, 1000);
    g->clap_macro   = (uint16_t)gen_rd(el, "cm", 0, 0, 1000);
    g->coupling     = (uint8_t)gen_rd(el, "cp", 0, 0, GEN_CPL_COUNT - 1);
    g->dyn          = (uint8_t)gen_rd(el, "dy", 0, 0, 100);
    g->grouping     = (uint8_t)gen_rd(el, "gp", 0, 0, 2);
    g->scale        = (uint8_t)gen_rd(el, "sc", 0, 0, 105);
    g->root         = (uint8_t)gen_rd(el, "rt", 0, 0, 11);
    g->dum_note     = (uint8_t)gen_rd(el, "dn", 36, 0, 127);
    g->tak_note     = (uint8_t)gen_rd(el, "tn", 38, 0, 127);
    g->clp_note     = (uint8_t)gen_rd(el, "cn", 39, 0, 127);
    {
        static const char names[16][3] = {"p0", "p1", "p2", "p3", "p4", "p5", "p6", "p7", "p8", "p9", "pa", "pb", "pc", "pd", "pe", "pf"};
        uint8_t *pb = (uint8_t *)gen_pset(mem, gen_cell_index(seq));
        for (unsigned k = 0; pb && k < sizeof(struct gen_pset); k++)
            pb[k] = (uint8_t)gen_rd(el, names[k], 0, 0, 255);
    }
    g->used = (uint8_t)(1u | (unsigned)gen_rd(el, "lv", 0, 0, 3) << 2);   /* the live bits after the data bit; no lv (a file from 1d or older) = live off */
}

/* the cell's <gen>, then its <follow> (follow.c): neither needs the other */
void gen_load(uint8_t *mem, const void *seq, const void *element)
{
    load_gen(mem, seq, element);
    follow_load(mem, seq, element);
    euc_load(mem, seq, element);
}
