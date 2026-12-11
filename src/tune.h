/*
 * SCL 2c step 2: Allami quarter-tone tuning (tune2.c, bank 2).
 *
 * When a maqam scale is selected on the Keys page, its Allami tuning data loads from ALLAMI.BIN
 * on the SD card. The ratio hook at the two pitch call sites (0x0805864c, 0x0805892a) replaces
 * stock's equal-temperament ratio with one computed from the loaded cents table.
 *
 * The formula: ratio = 2^(cents[note_key] / 1200), where cents[note_key] is already pre-adjusted
 * in ALLAMI.BIN as (scl_degree_cents - root_key * 100). This means:
 *  - For a 12-TET-rooted maqam (e.g. Rast on C), the root key's cents entry is 0, so it sounds
 *    at stock pitch; other keys deviate by the Allami quarter-tone offsets.
 *  - For a quarter-tone-rooted maqam (e.g. Segah on E-half-flat), the root key's cents entry is
 *    nonzero (-45.5c for Segah on E), shifting the root to its correct Allami pitch.
 *
 * Memory: ~244 bytes SDRAM (struct tune in the permanent block), ~14 KB on SD (ALLAMI.BIN).
 * Bank 1: two branch patches (~20 bytes each at the hook sites).
 * Bank 2: tune2.c (~120 bytes code + data).
 */
#ifndef TUNE_H
#define TUNE_H
#include <stdint.h>

#define P_TUNING       0x112      /* global setting: Off / Allami (settings.tml "tuning") */
#define TUNE_MAGIC     0x314e5554u  /* "TUN1" */
#define TUNE_FILE      "/SCL/ALLAMI.BIN"

/* the binary file's header */
#define TUNE_HDR_MAGIC  0   /* 4 bytes: "TUN1" */
#define TUNE_HDR_COUNT  4   /* uint16: scale count (106) */
#define TUNE_HDR_SIZE   8

/* index: SCALE_SLOTS x uint16 file offsets; 0 = no tuning for this slot */
/* blocks: uint16 root_mask + (popcount(root_mask)) x 24 bytes (12 x int16 cents) */

#include "scales.h"

struct tune {
    uint32_t magic;                  /* TUNE_MAGIC once loaded */
    uint16_t index[SCALE_SLOTS];     /* file offset for each scale, 0 = no tuning (from ALLAMI.BIN) */
    int16_t  cents[12];              /* the active 12 cents values (pre-adjusted), or all 0 */
    uint8_t  active;                 /* 1 = a tuning is loaded and applies */
    uint8_t  scale_id;               /* the scale slot that loaded the current cents */
    uint8_t  root_key;               /* the root key that loaded the current cents (0..11) */
    uint8_t  tuning_on;              /* the P_TUNING setting's value (0 = Off) */
};
_Static_assert(sizeof(struct tune) <= 0x100, "dyn.h gives tune 0x100 bytes");

/* bank 1 (scales.c): the tuning ratio, called from the two hook sites */
float tune_ratio(int r0);

/* bank 1 (scales.c): boot-time registration; must NOT live in bank 2 */
void tune_register(void *table);
void tune_defaults(void *store);

/* bank 2 (tune2.c) */
void tune_poll(uint8_t *mem);         /* GUI task, every frame: load tuning when scale/root changes */

#endif
