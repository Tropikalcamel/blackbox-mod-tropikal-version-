/*
 * SCL 2c step 2, bank 2: Allami quarter-tone tuning (tune.h).
 *
 * Loads ALLAMI.BIN's index at first poll, then tracks the Keys scale and root: when either changes,
 * reads the matching 24-byte record (12 x int16 pre-adjusted cents) from the file into struct tune.
 * The bank 1 hook (tune_ratio in scales.c) reads tune.cents[] every note-on; this side only writes
 * it on the GUI task, so the worst a reader sees is a half-written record for one block.
 */
#include "tune.h"

#define FN(a) ((a) | 1u)
typedef int (*setting_fn)(const void *store, unsigned param);
#define fw_setting       ((setting_fn)FN(0x08093e9c))
#define SETTINGS         ((const void *)(0x24020088u + 0x8c90u))

/* FatFs (stock firmware) */
typedef struct { uint8_t _[568]; } FIL;
typedef unsigned UINT;
typedef int FRESULT;
#define FR_OK 0
#define fw_f_open  ((FRESULT (*)(FIL *, const char *, uint8_t))FN(0x08086534))
#define fw_f_read  ((FRESULT (*)(FIL *, void *, UINT, UINT *))FN(0x08086866))
#define fw_f_lseek ((FRESULT (*)(FIL *, uint64_t))FN(0x08086d96))   /* exFAT build: 64-bit offset (r2:r3) */
#define fw_f_close ((FRESULT (*)(FIL *, ...))FN(0x08086d76))
#define FA_READ    0x01

#define TUNE_OFFSET (0x56800u + 0x4a810u)   /* dyn.h: right after scales2 */

/* tune_register / tune_defaults are in bank 1 (scales.c): they run at boot, before bank 2 is live. */

/* read n bytes from the SD file at offset; returns 1 on success */
static int file_read(const char *path, uint32_t offset, void *buf, unsigned n)
{
    FIL f;
    UINT got;
    for (unsigned i = 0; i < sizeof f; i++)
        ((uint8_t *)&f)[i] = 0;      /* stock clears the FIL before f_open */
    if (fw_f_open(&f, path, FA_READ) != FR_OK)
        return 0;
    if (fw_f_lseek(&f, offset) != FR_OK) {
        fw_f_close(&f);
        return 0;
    }
    int ok = fw_f_read(&f, buf, n, &got) == FR_OK && got == n;
    fw_f_close(&f);
    return ok;
}

/* load the index from ALLAMI.BIN (once, at first poll) */
static int load_index(struct tune *t)
{
    uint8_t hdr[TUNE_HDR_SIZE];
    if (!file_read(TUNE_FILE, 0, hdr, TUNE_HDR_SIZE))
        return 0;
    if (hdr[0] != 'T' || hdr[1] != 'U' || hdr[2] != 'N' || hdr[3] != '1')
        return 0;
    uint16_t count = hdr[4] | (hdr[5] << 8);
    if (count != SCALE_SLOTS)
        return 0;
    if (!file_read(TUNE_FILE, TUNE_HDR_SIZE, t->index, SCALE_SLOTS * 2))
        return 0;
    return 1;
}

/* load the cents record for (scale_id, root_key) from ALLAMI.BIN into t->cents[].
   returns 1 on success, 0 if no tuning for this combination (cents[] zeroed). */
static int load_cents(struct tune *t, unsigned scale_id, unsigned root_key)
{
    for (int i = 0; i < 12; i++)
        t->cents[i] = 0;

    if (scale_id >= SCALE_SLOTS)
        return 0;
    uint16_t off = t->index[scale_id];
    if (!off)
        return 0;

    /* read the root_mask */
    uint16_t root_mask;
    if (!file_read(TUNE_FILE, off, &root_mask, 2))
        return 0;

    if (!(root_mask & (1u << root_key)))
        return 0;   /* no .scl for this root -> 12-TET */

    /* count how many roots come before this one */
    unsigned skip = 0;
    for (unsigned k = 0; k < root_key; k++)
        skip += (root_mask >> k) & 1;

    /* each record = 24 bytes (12 x int16) */
    uint32_t rec_off = off + 2 + skip * 24;
    if (!file_read(TUNE_FILE, rec_off, t->cents, 24))
        return 0;

    return 1;
}

void tune_poll(uint8_t *mem)
{
    if (!mem)
        return;
    struct tune *t = (struct tune *)(mem + TUNE_OFFSET);

    unsigned on = (unsigned)fw_setting(SETTINGS, P_TUNING);
    t->tuning_on = (uint8_t)(on ? 1 : 0);

    if (t->magic != TUNE_MAGIC) {
        /* try the file once only: a missing file must not cost an f_open every frame */
        if (t->active == 0xa5 && t->scale_id == 0xfe && t->root_key == 0xfe)
            return;
        /* first poll: load index */
        for (int i = 0; i < 12; i++)
            t->cents[i] = 0;
        t->active = 0;
        t->scale_id = 0xff;
        t->root_key = 0xff;
        if (load_index(t))
            t->magic = TUNE_MAGIC;
        else {
            t->active = 0xa5;        /* "tried, no file" marker (tune_ratio checks magic first) */
            t->scale_id = 0xfe;
            t->root_key = 0xfe;
        }
        /* if the file is missing, magic stays 0 and tune_ratio returns stock */
        return;
    }

    if (!on) {
        if (t->active) {
            for (int i = 0; i < 12; i++)
                t->cents[i] = 0;
            t->active = 0;
        }
        return;
    }

    /* check if scale or root changed */
    unsigned scale = (unsigned)fw_setting(SETTINGS, P_KEYS_SCALE);
    /* root: the Keys root is at pad +0x554, but the global one lives at param 0x41 (Root Note,
       stock setting, 0 = C4 = MIDI 60). We read the setting. */
    unsigned root_raw = (unsigned)fw_setting(SETTINGS, 0x41);
    unsigned root_key = root_raw % 12;

    if (scale == t->scale_id && root_key == t->root_key)
        return;

    t->scale_id = (uint8_t)scale;
    t->root_key = (uint8_t)root_key;
    t->active = (uint8_t)load_cents(t, scale, root_key);
}
