/*
 * GEN Follow settings, bank 2: storage, save and load (follow.h). Called from gen.c's entry points (gen_save, gen_load,
 * gen_drop), which bank 1 reaches only behind b2_live(), so bank 1 needs no hook or stand-in of its own. Never calls the cave.
 *
 * File: <follow lk ro in> after <gen> in the sequence's cell; gd ca an on Seq 1's cells only (see follow.h). The writer
 * and the reader are stock's (XMLPrinter, XMLElement), as gen.c's.
 */
#include <stdint.h>
#include "follow.h"

#pragma GCC optimize("Os", "no-tree-loop-distribute-patterns")

#define FN(addr) ((addr) | 1u)

typedef void (*open_el_fn)(void *prn, const char *name, int compact);
typedef void (*close_el_fn)(void *prn, int compact);
typedef const void *(*first_child_fn)(const void *element, const char *name);

#define fw_open_el      ((open_el_fn)FN(0x0804b810))   /* XMLPrinter::OpenElement */
#define fw_close_el     ((close_el_fn)FN(0x0804b30c))  /* XMLPrinter::CloseElement */
#define fw_first_child  ((first_child_fn)FN(0x08049ea4)) /* XMLNode::FirstChildElement(name): disassembly only */

struct follow_block *follow_get(uint8_t *mem)
{
    if (!mem)
        return 0;
    struct follow_block *f = (struct follow_block *)(mem + FOLLOW_OFFSET);
    if (f->magic != FOLLOW_MAGIC) {                      /* master.c clears the magic at every boot */
        uint8_t *b = (uint8_t *)f;
        for (uint32_t k = 0; k < sizeof *f; k++)
            b[k] = 0;
        f->magic = FOLLOW_MAGIC;
    }
    return f;
}

int follow_index(int seq, unsigned pattern)
{
    if (seq < 0 || seq > 15 || pattern >= FOLLOW_PATTERNS)
        return -1;
    return (int)(pattern * GEN_CELLS) + (seq / 4) * 5 + seq % 4;
}

/* a cell's values back to default (its pattern's Guide / Call+Answer / Anchor too when it is Seq 1's) */
static void clear_cell(struct follow_block *f, int i)
{
    f->link[i] = f->indep[i] = f->role[i] = 0;
    if (i % GEN_CELLS == 0) {
        unsigned p = (unsigned)i / GEN_CELLS;
        f->guide[p] = f->call[p] = f->anchor[p] = 0;
    }
}

void follow_drop(uint8_t *mem, const void *seq)
{
    int i = gen_cell_index(seq);
    struct follow_block *f = i >= 0 ? follow_get(mem) : 0;
    if (f)
        clear_cell(f, i);
}

/* ---- save ---- */

static unsigned within(unsigned v, unsigned hi)         /* a value in memory that is out of range saves as default */
{
    return v <= hi ? v : 0u;
}

void follow_save(uint8_t *mem, void *prn, const void *seq)
{
    int i = gen_cell_index(seq);
    struct follow_block *f = i >= 0 ? follow_get(mem) : 0;
    if (!f)
        return;
    unsigned lk = within(f->link[i], FOLLOW_LINK_MAX), in = within(f->indep[i], FOLLOW_INDEP_MAX);
    unsigned ro = f->role[i] >= FOLLOW_ROLE_MIN && f->role[i] <= FOLLOW_ROLE_MAX ? f->role[i] : 0u;
    unsigned gd = 0, ca = 0, an = 0;
    if (i % GEN_CELLS == 0) {
        unsigned p = (unsigned)i / GEN_CELLS;
        gd = within(f->guide[p], FOLLOW_GUIDE_MAX);
        ca = within(f->call[p], FOLLOW_CALL_MAX);
        an = within(f->anchor[p], FOLLOW_ANCHOR_MAX);
    }
    if (!(lk | in | ro | gd | ca | an))
        return;
    fw_open_el(prn, "follow", 0);
    if (lk)
        gen_attr_int(prn, "lk", (int32_t)lk);
    if (in)
        gen_attr_int(prn, "in", (int32_t)in);
    if (ro)
        gen_attr_int(prn, "ro", (int32_t)ro);
    if (gd)
        gen_attr_int(prn, "gd", (int32_t)gd);
    if (ca)
        gen_attr_int(prn, "ca", (int32_t)ca);
    if (an)
        gen_attr_int(prn, "an", (int32_t)an);
    fw_close_el(prn, 0);
}

/* ---- load ---- */

void follow_load(uint8_t *mem, const void *seq, const void *element)
{
    int i = gen_cell_index(seq);
    struct follow_block *f = i >= 0 ? follow_get(mem) : 0;
    if (!f)
        return;
    clear_cell(f, i);                                    /* a cell without <follow> is default: nothing stays from the last project */
    const void *el = element ? fw_first_child(element, "follow") : 0;
    if (!el)
        return;
    f->link[i] = (uint8_t)gen_rd(el, "lk", 0, 0, FOLLOW_LINK_MAX);
    f->indep[i] = (uint8_t)gen_rd(el, "in", 0, 0, FOLLOW_INDEP_MAX);
    int ro = gen_rd(el, "ro", 0, 0, FOLLOW_ROLE_MAX);
    f->role[i] = (uint8_t)(ro >= FOLLOW_ROLE_MIN ? ro : 0);   /* 1 .. 12 are stored in P_ROLE, not here: bad here */
    if (i % GEN_CELLS == 0) {
        unsigned p = (unsigned)i / GEN_CELLS;
        f->guide[p] = (uint8_t)gen_rd(el, "gd", 0, 0, FOLLOW_GUIDE_MAX);
        f->call[p] = (uint8_t)gen_rd(el, "ca", 0, 0, FOLLOW_CALL_MAX);
        f->anchor[p] = (uint8_t)gen_rd(el, "an", 0, 0, FOLLOW_ANCHOR_MAX);
    }
}
