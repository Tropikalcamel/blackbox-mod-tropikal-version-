/*
 * GEN Follow: the settings of the Mode Matrix's Follow, Link and Indep tabs and Main's Guide / Call+Answer / Anchor rows.
 * Bank 2 (follow.c). No new setting ids: the stock settings file is not touched.
 *
 * Storage: one struct in SDRAM right behind struct seqpage (seqpage.c's 0x2000 block, SEQPAGE_OFFSET + 0x16d0), in the
 * range 0x437e0 .. 0x43b80 (928 B) kept for it; padmod's block starts at 0x43e00. Per pattern store (index = gen_cell_index,
 * 0..79 = pattern x 20 + row x 5 + col): Link 0..16 (0 = none, else a sequence), Indep 0..100, and a role 13..19 (the new
 * ones; 0 = the stored role P_ROLE 0..12 is the sequence's). Per pattern A..D (Seq 1's cell): Guide 0..2, Call+Answer 0..1,
 * Anchor 0..16.
 *
 * Save: a <follow lk=".." in=".." ro=".." [gd=".." ca=".." an=".."]/> element in the sequence's cell, after <gen> (or
 * after </sequence> without GEN data): only the attributes that are not default, no element when all are. gd / ca / an
 * are written in Seq 1's cells only (the pattern's own). Stock never asks for the element and drops it.
 * Load: after stock has loaded the cell (gen.c's gen_load, the same entry); a cell without <follow> is reset to defaults,
 * so nothing stays on from the last project. A missing or bad value is the default.
 * Bank 2 never calls the cave: every entry takes mem = master_block() from its bank 1 caller (or the seqpage block's base).
 */
#ifndef FOLLOW_H
#define FOLLOW_H
#include <stdint.h>
#include "dyn.h"
#include "gen.h"
#include "guidechord.h"

#define FOLLOW_OFFSET     (DYN_ORIGIN + 0x437e0u)   /* 8-aligned; behind struct seqpage (0x16d0 at SEQPAGE_AT) */
#define FOLLOW_END        (DYN_ORIGIN + 0x43b80u)   /* the reserved range ends here (LXR's cache starts there) */
#define FOLLOW_SEQPAGE_AT (DYN_ORIGIN + 0x42110u)   /* seqpage.c's SEQPAGE_OFFSET: bank 2's seqpage code derives mem from its pointer */
#define FOLLOW_MAGIC      0x464f4c32u               /* "FOL2" */
#define FOLLOW_ROLE_MIN   13                        /* roles 13..19 are the new ones (Shadow .. Ghost) */
#define FOLLOW_ROLE_MAX   20                        /* 20 = Drums (FOL 1b): a GEN that plays as a kit */
#define FOLLOW_ROLE_DRUMS 20
#define FOLLOW_SLOTS      8                         /* leaders whose hits are kept one bar ahead (followplay.c) */
#define FOLLOW_LINK_MAX   16
#define FOLLOW_INDEP_MAX  100
#define FOLLOW_GUIDE_MAX  2
#define FOLLOW_CALL_MAX   1
#define FOLLOW_ANCHOR_MAX 16
#define FOLLOW_PATTERNS   4

/* A leader's played hits, for its followers (followplay.c): this bar and the next one, one bit a step of the leader's own
   steps, per lane (0 Dum / kick, 1 Tak / snare, 2 Clap). Run-time only, never saved. 64 bytes. */
struct follow_bar {
    uint32_t bar1;                   /* the leader's bar number + 1 it is for; 0 = none */
    uint32_t hit[3][2];              /* lane x (low word, high word) of the step mask */
};
struct follow_slot {
    uint8_t seq1;                    /* the leader: sequence 1 .. 16, 0 = free */
    uint8_t pat;                     /* the pattern A .. D it was stored for */
    uint8_t len;                     /* its Step Count then */
    uint8_t _r;
    struct follow_bar b[2];
    uint32_t _pad;
};
_Static_assert(sizeof(struct follow_slot) == 64, "follow_slot is 64 bytes");

struct follow_block {
    uint32_t magic;
    uint32_t lbl[3];                 /* run time, not saved: the labels of the three role rows Main reuses, as stock's registry had them */
    uint8_t  link[GEN_ALL];          /* per pattern store, 0..16 */
    uint8_t  indep[GEN_ALL];         /* 0..100 */
    uint8_t  role[GEN_ALL];          /* 0, or 13..20 (20 = Drums) */
    uint8_t  guide[FOLLOW_PATTERNS]; /* per pattern, Seq 1's: 0..2 */
    uint8_t  call[FOLLOW_PATTERNS];  /* 0..1 */
    uint8_t  anchor[FOLLOW_PATTERNS];/* 0..16 */
    uint8_t  lbl_ok;                 /* run time: lbl[] taken */
    uint8_t  pad[3];
    struct follow_slot slot[FOLLOW_SLOTS];   /* run time: the leaders' hits */
    struct gc_table gc;              /* run time: the Master sequence's chords (guidechord.c), built by guideplay.c; 72 B */
    uint32_t gc_hash;                /* run time: what the master's notes were when gc was built */
    uint8_t gc_key;                  /* run time: the master (sequence, pattern) gc is for, 0 = none */
    uint8_t gc_wait, _gc[6];         /* run time: idle calls counted between two looks at the master's notes */
};
_Static_assert(sizeof(struct follow_block) == 272 + 64 * FOLLOW_SLOTS + 84, "follow_block size");
_Static_assert(FOLLOW_OFFSET % 8u == 0 && FOLLOW_OFFSET + sizeof(struct follow_block) <= FOLLOW_END,
               "follow_block stays in the range kept for it");
_Static_assert(FOLLOW_END - FOLLOW_OFFSET == 0x3a0u, "928 B kept");

/* bank 2 */
struct follow_block *follow_get(uint8_t *mem);                    /* the block, started (magic) if new; 0 without mem */
int follow_index(int seq, unsigned pattern);                      /* sequence 0..15 of the matrix, pattern 0..3 -> 0..79 */
void follow_drop(uint8_t *mem, const void *seq);                  /* stock reset the cell to defaults */
void follow_save(uint8_t *mem, void *prn, const void *seq);       /* <follow .../> if any value is not default */
void follow_load(uint8_t *mem, const void *seq, const void *element);

#endif
