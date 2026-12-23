/*
 * SCL 2c step 3: Allami quarter-tone tuning + generic .scl file loader (tune2.c, bank 2).
 *
 * Two tuning modes:
 *  1. Allami (P_TUNING == 1): per-maqam tuning from ALLAMI.BIN, 12 cents values per root.
 *  2. Load SCL (P_TUNING == 2): any .scl file from the SD card (default /SCL/TUNING.SCL).
 *     Supports up to 72 notes per period (covers 72-EDO and non-octave scales like Bohlen-Pierce).
 *     Implicit unison 1/1 = 0 cents at degree 0; degrees 1..N are in scl_cents[0..N-1],
 *     where scl_cents[N-1] is the period.
 *
 * Task boundaries:
 *  - GUI task (tune_poll): reads settings, updates P_TUNING label, posts requests. ZERO FatFs calls.
 *  - Disk task (pcmStreamer -> b2load_thunk -> tune_disk_step -> tune_disk_poll): ALL FatFs reads.
 *  - Audio task (tune_ratio -> tune2_ratio): lockless read guarded by active + dmb.
 *
 * Memory: 0x400 bytes SDRAM at 0x56800 + 0x48110 (dyn.h, DYN_END unchanged).
 * Bank 1: thin stand-ins in scales.c (tune_ratio, tune_disk_step).
 * Bank 2: tune2.c (ratio math, streaming .scl parser, GUI poll, disk poll).
 */
#ifndef TUNE_H
#define TUNE_H
#include <stdint.h>

#define TUNE_OFFSET    (0x56800u + 0x48110u)
#define TUNE_BYTES     0x400u

#define P_TUNING       0x112
#define TUNE_MAGIC     0x314e5554u  /* "TUN1": struct initialized */
#define TUNE_SCL_FILE  "/SCL/TUNING.SCL"
#define TUNE_SCL_DIR   "/SCL"

#define TUNE_OFF       0
#define TUNE_ALLAMI    1
#define TUNE_LOAD_SCL  2
#define TUNE_MODES     3

#define TUNE_MAX_NOTES 72
#define TUNE_NAME_MAX  24
#define TUNE_PATH_MAX  128
#define TUNE_READ_BUF  256

#define TUNE_HDR_MAGIC 0
#define TUNE_HDR_COUNT 4
#define TUNE_HDR_SIZE  8

#include "scales.h"

struct tune {
    uint32_t magic;                       /* TUNE_MAGIC once initialized */
    uint16_t index[SCALE_SLOTS];          /* 212 B: Allami file offsets */
    int16_t  allami_cents[12];            /* 24 B: Allami pre-adjusted cents for current scale/root */
    int16_t  scl_cents[TUNE_MAX_NOTES];   /* 144 B: .scl degrees 1..N (scl_cents[N-1] = period) */
    const char *dyn_names[TUNE_MODES];    /* 12 B: runtime label pointers for P_TUNING list */
    volatile uint8_t active;              /* 1 = audio task may apply tuning */
    volatile uint8_t mode;                /* 0 = Allami, 1 = .scl */
    volatile uint8_t tuning_on;           /* P_TUNING value (0 = Off) */
    volatile uint8_t note_count;          /* .scl: N notes per period (1..72) */
    volatile uint8_t scale_id;            /* loaded Allami scale slot (0xff = none) */
    volatile uint8_t root_key;            /* loaded Allami root key 0..11 (0xff = none) */
    volatile uint8_t allami_valid;        /* 1 = allami_cents valid for scale_id/root_key */
    volatile uint8_t want_mode;           /* GUI -> disk: desired P_TUNING */
    volatile uint8_t want_scale;          /* GUI -> disk: desired P_KEYS_SCALE */
    volatile uint8_t want_root;           /* GUI -> disk: desired root_key 0..11 */
    volatile uint8_t req_scl;             /* GUI -> disk: 1 = load req_path */
    uint8_t index_state;                  /* disk: 0 = untried, 1 = loaded, 2 = missing/bad */
    uint8_t scl_state;                    /* disk: 0 = untried, 1 = loaded, 2 = failed */
    volatile uint8_t scl_loaded;          /* 1 = valid .scl in scl_cents/note_count/scl_name */
    volatile uint8_t list_dirty;          /* disk -> GUI: refresh P_TUNING label */
    uint8_t list_taken;                   /* GUI: 1 once dyn_names installed in registry */
    volatile uint8_t browsing;            /* 1 = Screen 8 File Browser is open for *.scl */
    volatile uint8_t allami_na;           /* 1 = Allami has no table for the Keys scale / root (the row says "n/a") */
    uint8_t _pad[2];
    char     scl_name[TUNE_NAME_MAX];     /* 24 B: display name */
    char     req_path[TUNE_PATH_MAX];     /* 128 B: .scl path to load */
    char     read_buf[TUNE_READ_BUF];     /* 256 B: streaming chunk buffer for pcmStreamer */
    /* PIT 3b: a GEN's own tuning per pad (audio task only). A GEN's pitched note marks its pad just before the note-on; the mark
       holds TUNE_MARK_MS, so a pad played by hand or by another sequence keeps the Keys tuning. Allami only. */
    volatile uint32_t gp_ms[16];          /* when it was marked (stock's 1 ms ticks) */
    volatile uint8_t  gp_scale[16];       /* the GEN's scale + 1, 0 = never marked */
    volatile uint8_t  gp_root[16];        /* its root, 0 = C */
#ifdef TUNE_PROBE
    volatile uint32_t pr_count;           /* tune2_ratio calls */
    volatile int16_t  pr_note, pr_r0;     /* last call's args */
    volatile uint8_t  pr_path;            /* 0 = early return, 1 = Allami, 2 = SCL */
    volatile uint8_t  pr_nk;
    volatile uint8_t  pr_poll_scale, pr_poll_root;   /* what tune_poll read from the Keys store */
    char     pr_label[32];
#endif
};
_Static_assert(sizeof(struct tune) <= TUNE_BYTES, "dyn.h gives tune 0x400 bytes");
_Static_assert((__builtin_offsetof(struct tune, dyn_names) & 3u) == 0, "dyn_names must be 4-aligned");
_Static_assert((__builtin_offsetof(struct tune, req_path) & 3u) == 0, "req_path must be 4-aligned");
_Static_assert((__builtin_offsetof(struct tune, read_buf) & 3u) == 0, "read_buf must be 4-aligned");

/* bank 1 (scales.c) */
float tune_ratio(int r0, const uint8_t *engine, int r2, int note);   /* r3 = played note (absolute), r1 = the pad's engine object, r2 unused */
void tune_register(void *table);
void tune_defaults(void *store);
void tune_disk_step(void);
void tune_open_browser(uint8_t *app);
void tune_fb_audition(uint8_t *app, const char *path, int flag);
void tune_fb_load(uint8_t *app, const char *path, void *cell_ref, int load_all);

/* bank 2 (tune2.c) */
#define TUNE_MARK_MS 20u
float tune2_ratio(uint8_t *mem, int r0, int note, const uint8_t *engine);   /* engine: the pad's engine object (its id at + 0x18), or 0 */
int tune_key(unsigned scale, unsigned root_key, int tonic, int want, int key);   /* the key Allami tunes nearest to want (cents above C), key = the rounded one */
void tune_pad_mark(uint8_t *mem, unsigned pad, unsigned scale, unsigned root_key);   /* audio task: pad 0..15, root_key 0 = C */
void tune_poll(uint8_t *mem);
void tune_disk_poll(uint8_t *mem);
void tune2_open_browser(uint8_t *mem, uint8_t *app);
void tune2_fb_load(uint8_t *mem, uint8_t *app, const char *path);

#endif
