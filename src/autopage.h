/*
 * The Automate screens (autopage2.c, bank 2). See auto.h for the model, /mnt/project-files/automation/ for the
 * plan and the mocks Roi approved.
 *
 * Two screens, both a child widget of the piano roll's view, where Euclid's and Drum's pages sit:
 *   TABLE  the pattern's rows (number, target, type, a thumbnail of the curve) and Open / Remove / Import / Back
 *   CURVE  one row drawn big, a page bar of 16 steps, the eight knob readouts, and Draw / Step / Clear / Table
 * Opened from the "..." menu's AUTO row (pianostrip2.c), which was already there and dim.
 *
 * STATE. The page's own state is 192 B in the tail of the pad mod pop-up's slot (padmod.h takes 0x100 and uses 44),
 * claimed in REGISTRY.md on 2026-12-31. It has to be permanent: the widget stays a child of the view, so it may not
 * live in the heap block, which is handed back before a preset load. The rows and the curves are in that block
 * (auto.h, struct auto_pool), taken when the Automate page first opens.
 */
#ifndef AUTOPAGE_H
#define AUTOPAGE_H
#include <stdint.h>
#include "auto.h"
#include "padmod.h"

#define AUTO_PG_OFFSET  (PADMOD_OFFSET + 0x40u)    /* struct padmod is 44 B of its 0x100 slot */
#define AUTO_PG_BYTES   0xc0u                      /* 192 B, to the end of that slot */
#define AUTO_PG_MAGIC   0x41555047u                /* "AUPG" */

/* widget ids, claimed in REGISTRY.md (padmod uses 0x820 .. 0x823) */
#define AUTO_ID_FIRST   0x830
#define AUTO_BUTTONS    4                          /* Open / Remove / Import / Back, or Draw / Step / Clear / Table */
#define AUTO_ID_LAST    (AUTO_ID_FIRST + AUTO_BUTTONS - 1)
#define AUTO_ID_BOX     (AUTO_ID_FIRST + AUTO_BUTTONS)

enum { AUTO_SCREEN_OFF = 0, AUTO_SCREEN_TABLE, AUTO_SCREEN_CURVE, AUTO_SCREEN_PICK };

/* the picker's groups: the pad's five page tabs, then the two sends, then the macros */
#define AUTO_GRP_PAGES  5
#define AUTO_GRP_SEND   AUTO_GRP_PAGES
#define AUTO_GRP_MACRO  (AUTO_GRP_PAGES + 1)
#define AUTO_GROUPS     (AUTO_GRP_PAGES + 2)

#define AUTO_PAGE_STEPS 16u                        /* steps on one page of the curve screen */

struct auto_page {
    uint32_t widget[13];                           /* a stock widget's base (0x34) and our vtable */
    uint8_t *view;                                 /* the roll view it hangs on (0 = not added) */
    uint32_t kids;                                 /* the view's children it hid */
    uint32_t sum;                                  /* what is drawn, summed: a change draws again */
    uint32_t code;                                 /* the sequence and pattern shown (drum.h's engine code | pattern << 24) */
    uint16_t key;                                  /* the pattern's cell key (auto.h) */
    uint8_t  screen;                               /* AUTO_SCREEN_* */
    uint8_t  sel;                                  /* the lit row of the table */
    uint8_t  row;                                  /* the row the curve screen shows */
    uint8_t  page;                                 /* which 16 steps */
    uint8_t  step;                                 /* the lit step */
    uint8_t  len;                                  /* the sequence's length in steps, clamped to AUTO_STEPS */
    uint8_t  knobs;                                /* 0 = the left four (Row, Page, Step, Value), 1 = the right four */
    uint8_t  drawing;                              /* a finger is down in the curve area */
    uint8_t  panel_hid;                            /* the Event bar was up and we hid it */
    uint8_t  grp;                                  /* the picker's group */
    uint8_t  pick;                                 /* the picker's parameter inside that group */
    uint8_t  _r;
    int16_t  acc[4];                               /* knob counts not yet a detent */
    uint32_t msg_until;                            /* a message on the value row until this ms */
    char     msg[16];
    uint16_t now;                                  /* where the rows read, in quarter steps; AUTO_NOW_OFF = stopped */
    uint16_t heard;                                /* .. and the step that is heard: the same but under rubato */
};
#define AUTO_NOW_OFF 0xffffu
_Static_assert(sizeof(struct auto_page) <= AUTO_PG_BYTES, "the automation page lives in padmod's slot tail");
_Static_assert((AUTO_PG_OFFSET & 7u) == 0, "8-aligned");

/* bank 2 */
struct auto_pool *auto_pool_get(uint8_t *mem, int make);   /* the heap block; make = take one if there is none */
int  auto_page_tick(uint8_t *mem, uint8_t *view);          /* every roll frame; 1 = an Automate screen is up */
int  auto_page_up(uint8_t *mem);
void auto_page_open(uint8_t *mem, uint8_t *view);          /* the "..." menu's AUTO row */
void auto_page_close(uint8_t *mem, uint8_t *view);
int  auto_page_knob(uint8_t *mem, uint8_t *view, const uint16_t *msg);   /* 1 = the knob is ours */
int  auto_page_msg(uint8_t *mem, uint8_t *view, const uint16_t *msg);    /* 1 = the message is ours */

#endif
