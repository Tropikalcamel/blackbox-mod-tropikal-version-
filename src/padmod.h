/*
 * Pad parameter modulation popup (3-row 8x12 centered overlay on PadView).
 *
 * Replaces stock Screen 0x13 (ModView) when INFO is pressed on a modulatable pad parameter:
 *   TL (knob 1) / TR (knob 4) or row tap : select mod slot 1..3
 *   BL (knob 2)                          : scroll modulation Source (0..15)
 *   BR (knob 3)                          : edit modulation Amount (-100%..+100%)
 *   INFO / BACK / leaving PadView        : close popup
 *
 * Bank 1 (padmod.c): thin stand-ins guarded by b2_live().
 * Bank 2 (padmod2.c): all popup UI, slot reading (0x0809a518), and msg 0x71 writes.
 *
 * SDRAM: 0x200 bytes at PADMOD_OFFSET (reclaimed from seqpage's unused tail 0x43e00..0x44000;
 * DYN_END unchanged). The popup's strip_menu (0x1310 B) borrows keystrip's box while PadView
 * is open and clears keystrip's magic on close so Keys rebuilds cleanly on next visit.
 */
#ifndef PADMOD_H
#define PADMOD_H
#include <stdint.h>

#define PADMOD_OFFSET    (0x56800u + 0x43e00u)   /* 0x100 B in seqpage's unused tail (0x43f00..0x44100 = macro matrix; DYN_END unchanged) */
#define PADMOD_BYTES     0x100u
#define PADMOD_MAGIC     0x504d4f44u             /* "PMOD" */

#define PM_SLOTS         3
#define PM_ID_FIRST      0x820                   /* free widget IDs (after songstrip 0x810..0x819) */
#define PM_ID_LAST       (PM_ID_FIRST + PM_SLOTS - 1)
#define PM_BOX_ID        (PM_ID_FIRST + PM_SLOTS)
#define PM_STOCK         (-1)                    /* pass message on to stock PadView::msg / note */

struct padmod {
    uint32_t magic;                              /* PADMOD_MAGIC once initialized */
    uint8_t *view;                               /* PadView pointer */
    uint8_t open;                                /* 1 = 3-row mod popup is open */
    uint8_t sel;                                 /* 0..2 highlighted slot */
    volatile uint8_t want_info;                  /* App task -> GUI task: toggle popup */
    volatile uint8_t want_back;                  /* App task -> GUI task: close popup */
    uint32_t seen;                               /* last PadView tick ms */
    uint16_t cell;                               /* active pad cell id (app[0x14]) */
    uint16_t param;                              /* active modulatable param id */
    int16_t acc[4];                              /* knob accumulators while popup is open */
    uint8_t src_idx[PM_SLOTS];                   /* 0..15 index into source table */
    int16_t amt[PM_SLOTS];                       /* -1000..+1000 (-100%..+100%) */
    uint16_t raw_src[PM_SLOTS];                  /* raw source code (preserves MIDI CC ch/cc) */
};
_Static_assert(sizeof(struct padmod) <= PADMOD_BYTES, "padmod must fit its 0x200 SDRAM slot");

/* Bank 1 (padmod.c) */
int  padmod_key(unsigned key);                   /* 0x0c = INFO, 0x07 = BACK */
void padmod_tick(uint8_t *view);
int  padmod_msg(uint8_t *view, const uint16_t *msg);
int  padmod_note(uint8_t *view, const uint16_t *msg);

/* Bank 2 (padmod2.c) */
int  padmod2_key(uint8_t *mem, unsigned key);
void padmod2_tick(uint8_t *mem, uint8_t *view);
int  padmod2_msg(uint8_t *mem, uint8_t *view, const uint16_t *msg);
int  padmod2_note(uint8_t *mem, uint8_t *view, const uint16_t *msg);

#endif
