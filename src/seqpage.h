/*
 * The SEQS page and the Mode Matrix (SEQ 0g .. 0k): what both halves share. seqpage.c (bank 1) holds the stand-ins
 * the hooks call; seqpage2.c (bank 2, SEQ 0n: moved for room in bank 1) does the work. Bank 2 reaches nothing in the
 * cave: the block comes in by pointer. Without a live bank 2 the page and SEQS are stock.
 */
#ifndef SEQPAGE_H
#define SEQPAGE_H
#include <stdint.h>
#define STRIP_B2                                  /* seqpage2.c's strip kit is bank 2's own copy (strip2.c) */
#include "strip.h"

#define SP_MAGIC       0x53514730u                /* "SQG0" */
#define SP_BUTTONS     4                          /* All / x2 / Half / Rand */
#define SP_HIDES       4                          /* the list's header buttons the matrix hides */
#define SP_PATTERNS    4
#define SP_STOCK       (-0x7fffffff)              /* from a bank-2 handler: stock's handler decides */

struct seqpage {
    uint32_t magic;
    uint8_t *page;
    uint32_t seen;
    uint8_t side;                                 /* ours is showing */
    uint8_t held[SP_BUTTONS];
    uint8_t sent[16];                             /* what each sequence was last sent (HOLD_* bits) */
    volatile uint8_t want;                        /* app task: the next list opened is the matrix */
    uint8_t matrix;                               /* the list is the matrix */
    uint8_t hid;                                  /* we hid the list's widgets: their states before */
    strip_btn btn[SP_BUTTONS];
    strip_btn pat_btn;                            /* the matrix's pattern button and its pop-up (children of the list) */
    strip_menu pat_box;
    uint8_t was[SP_HIDES];
    uint8_t tab;                                  /* the matrix's tab: Main / Follow */
    volatile uint8_t pat;                         /* the matrix's pattern, A .. D (the app task reads it) */
    uint8_t built;                                /* pat_btn and pat_box are in the list's children */
    uint8_t centred;                              /* the title bar's labels are ours: theirs below */
    uint8_t title_align;
    int32_t title_x, title_w, beat_w;
};
_Static_assert(__builtin_offsetof(struct seqpage, btn) == 36, "4-aligned (stock's strd), where test_seqpage.py reads them");
_Static_assert(__builtin_offsetof(struct seqpage, pat_btn) == 756 && __builtin_offsetof(struct seqpage, pat_box) == 936
               && __builtin_offsetof(struct seqpage, pat) == 5821,
               "where test_seqpage.py and test_seqmod.py read them");
/* follow.h's block sits right behind it (SEQPAGE_OFFSET + 0x16d0 = FOLLOW_OFFSET): growing this struct runs into it */
_Static_assert(sizeof(struct seqpage) == 0x16d0, "struct seqpage ends where follow.h's block starts");

/* bank 2 (seqpage2.c), called by the bank-1 stand-ins only while b2_live(). The message handlers return SP_STOCK
   for "stock's handler takes it", else what the handler returns. */
void sp_tick_b2(struct seqpage *p, uint8_t *page, uint32_t now);
void sp_sync_b2(struct seqpage *p, uint8_t *page);
int sp_msg_b2(struct seqpage *p, uint8_t *page, const uint16_t *msg);
void sp_list_cell_b2(struct seqpage *p, uint8_t *view);
void sp_tabs_b2(struct seqpage *p, uint8_t *info);
int sp_list_note_b2(struct seqpage *p, uint8_t *view, const uint16_t *msg);
void sp_rows_b2(struct seqpage *p, void *buf, int tab);
int sp_list_msg_b2(struct seqpage *p, uint8_t *view, const uint16_t *msg);
void sp_title_b2(struct seqpage *p, uint8_t *info, uint8_t *view, int on);

#endif
