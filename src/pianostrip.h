/* The piano roll strip's shared part: pianostrip.c (bank 1: hooks, touches, keys) and pianostrip2.c (bank 2: the
   per-frame tick that builds the strip and keeps its labels). SDRAM: STRIP_OFFSET's part, struct strip first. */
#ifndef PIANOSTRIP_H
#define PIANOSTRIP_H
#include <stdint.h>
#include "strip.h"
#include "genpage.h"

#define PRISM_BYTES   0x56800u
#define STRIP_OFFSET  (PRISM_BYTES + 0x3f110u)    /* master.c: EXTRA_BYTES gives it 0x3000 */
#define MAGIC         0x50535432u                 /* "PST2" */

#define VIEW_ROLL     0x38
#define VIEW_SEQ      0xb494                      /* the sequence: its number in the low byte */
#define VIEW_MENU     0xbc10                      /* EDIT's menu */
#define VIEW_EDIT     0xb8bc                      /* the EDIT button */
#define ROLL_FOLD     0xb2b4
#define ROLL_SCALE    0xb2b5
#define KEY_BACK      0x07                        /* the unit (SEQ 0l): 7 is BACK, 0x0c INFO */
#define KEY_INFO      0x0c

#define PAGE_W        320
#define SEEN_MS       150                         /* the page counts as on screen this long after its last frame */

enum { B_FOLD, B_COPY, B_CLEAR, B_DOUBLE, BUTTONS };
enum { M_FOLD, M_CLEAR, MENUS };
#define ID_FIRST      0x7e2                       /* pianofold.c has 0x7e0 / 0x7e1 */
#define ID_FOLD_OFF   (ID_FIRST + BUTTONS)        /* 0x7e6 .. 0x7e8: Off, Notes, Scale */
#define ID_CLR_SEL    (ID_FOLD_OFF + 3)           /* 0x7e9 */
#define ID_CLR_SEQ    (ID_CLR_SEL + 1)            /* 0x7ea */
#define ID_LAST       ID_CLR_SEQ

#define E_COPY        0x29                        /* the EDIT menu's ids, as the view handles them */
#define E_CUT         0x28
#define E_PASTE       0x2a
#define E_CLEAR_SEQ   0x25
#define E_CLEAR_SEL   0x199
#define E_DOUBLE      0x186
#define E_IMPORT      0x12
#define E_EDIT        0x27                        /* the EDIT button */
#define E_UNDO        0x11e                       /* the main page's UNDO */
#define MSG_TARGET    0x080cfba4u                 /* the + 4 word of every click message the pages post */

struct strip {
    uint32_t magic;
    uint8_t *view;
    uint32_t pad0, pad1;
    uint32_t seen;                                /* the page's last frame */
    int32_t y;                                    /* the strip's y now */
    uint8_t copied;                               /* the button reads Paste */
    uint8_t fold;                                 /* the fold the Fold label shows */
    uint8_t close;                                /* BACK asked (app task): close the boxes, show it all */
    uint8_t eat;                                  /* a roll touch that closed a box: its move / up are not the roll's */
    strip_btn btn[BUTTONS];
    strip_menu menu[MENUS];
    struct tap tap[BUTTONS];
};
_Static_assert(sizeof(struct strip) <= GEN_PAGE_OFFSET - STRIP_OFFSET, "the GEN page (genpage.h) has the part's tail");
_Static_assert(sizeof(struct strip) <= 0x2c00, "master.c's EXTRA_BYTES gives the strip 0x2c00 (0x400 to songstrip)");
_Static_assert(__builtin_offsetof(struct strip, copied) == 24 && __builtin_offsetof(struct strip, btn) == 28,
               "test_pianostrip.py reads these where they have always been");

#endif
