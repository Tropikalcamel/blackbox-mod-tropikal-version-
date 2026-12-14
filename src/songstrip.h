/*
 * Song screen bottom strip, double-tap Rename, Section INFO polyrhythm params (Ratio D/N, Duration)
 * and gradual BPM glide.
 *
 * Bank 1 (songstrip.c): param registration, section cell defaults, thin stand-ins guarded by b2_live().
 * Bank 2 (songstrip2.c): 4-button bottom strip (Add | Copy/Paste | Delete | Grab), double-tap name Rename,
 * polyrhythm duration math, and smooth BPM glide.
 *
 * SDRAM: 0x400 bytes at SONGSTRIP_OFFSET (reclaimed from pianostrip.c's unused tail 0x41d10..0x42110;
 * DYN_END unchanged).
 */
#ifndef SONGSTRIP_H
#define SONGSTRIP_H
#include <stdint.h>
#include "strip.h"

#define SONGSTRIP_OFFSET (0x56800u + 0x41d10u)   /* 0x400 B reclaimed from pianostrip (0x3f110 + 0x2c00) */
#define SONGSTRIP_BYTES  0x400u
#define SONGSTRIP_MAGIC  0x534e4731u             /* "SNG1" */
#define SONG_BPM_MAGIC   0x42504d31u             /* "BPM1" */

/* Section INFO params (cell type 78 = "section", layer 2 in preset.xml).
   Ratio D (0x166) and Ratio N (0x16b) reuse seqmod.c's registered params. */
#define P_SEC_REPEATS    0xc3
#define P_SEC_D          0x166                   /* "Ratio D:", 1..16 */
#define P_SEC_N          0x16b                   /* "Ratio N:", 1..16 */
#define P_SEC_DUR        0x1f0                   /* "Duration:", 0=Auto, 1..256 */
#define P_SEC_BPM        0x1f3                   /* "BPM:", 0=Off, 20..300 */
#define P_SEC_GLIDE      0x1f2                   /* "BPM Glide:", 0=Off .. 6=16 Bars */
#define SEC_GLIDE_MODES  7

/* Song strip button widget IDs (free; strip.h / gui-pages.md uses up to 0x803) */
enum { SB_ADD, SB_COPY, SB_CLEAR, SB_GRAB, SB_BUTTONS };
#define SB_ID_FIRST      0x810
#define SB_ID_LAST       (SB_ID_FIRST + SB_BUTTONS - 1)
#define SB_POP_ROWS      6
#define SB_POP_FIRST     0x814
#define SB_POP_LAST      (SB_POP_FIRST + SB_POP_ROWS - 1)

/* Hardware key codes (App task, FUN_080a2e60 — unit-verified in keystrip.h) */
#define SONG_KEY_BACK    0x07u
#define SONG_KEY_INFO    0x0cu

/* Stock SongView EDIT menu action IDs (disassembly 0x080c3184..0x080c31f0) */
#define SONG_ACT_CUT     0x10d
#define SONG_ACT_COPY    0x10e
#define SONG_ACT_PASTE   0x10f
#define SONG_ACT_CLEAR   0x110
#define SONG_ACT_DEL     0x111
#define SONG_ACT_ADD     0x112
#define SONG_ACT_RENAME  0x113
#define SONG_ACT_GRAB    0x114

#define SONG_STOCK       (-1)                    /* pass message on to stock SongView::msg */

struct songstrip {
    uint32_t init_magic;                         /* offset +0: cleared by master_alloc() on EVERY boot */
    uint32_t strip_magic;                        /* SONGSTRIP_MAGIC once SongView strip buttons are built */
    uint8_t *view;
    uint8_t copied;                              /* 1 = Copy button currently reads "Paste" */
    uint8_t hidden;                              /* 1 = strip hidden under Sequences/Pads overlay */
    uint8_t popup_open;                          /* 1 = centered Section INFO popup is open */
    uint8_t popup_sel;                           /* 0..5 highlighted row in Section INFO popup */
    volatile uint8_t want_info;                  /* App task -> GUI task: toggle INFO popup */
    volatile uint8_t want_back;                  /* App task -> GUI task: close INFO popup */
    uint8_t _r0, _r1;
    uint32_t seen;                               /* last Song screen tick ms (for App-task key check) */
    int32_t popup_sec;                           /* section index currently loaded into popup */
    int16_t acc[4];                              /* knob accumulators while popup is open */
    int16_t popup_val[SB_POP_ROWS];              /* cached row values for lag-free knob editing */
    uint32_t last_row_ms;                        /* double-tap timer for section name Rename */
    int32_t last_row_idx;                        /* section index of last name tap (-1 = none) */
    /* BPM glide state (GUI task only — zero audio-task sharing) */
    uint32_t last_bpm_ms;                        /* last GUI tick ms for glide dt */
    float cur_bpm;
    float start_bpm;
    float target_bpm;
    uint32_t glide_pos;                          /* frames elapsed in current glide */
    uint32_t glide_len;                          /* total frames for current glide (0 = idle) */
    int32_t active_sec;                          /* last active section index (-1 = none) */
    strip_btn btn[SB_BUTTONS];                   /* 4 x 0xb4 = 0x2d0 bytes, 4-aligned */
    struct tap tap[SB_BUTTONS];
};
_Static_assert(sizeof(struct songstrip) <= SONGSTRIP_BYTES, "songstrip must fit its 0x400 SDRAM slot");

/* Bank 1 (songstrip.c) */
void song_register(void *table);
void song_sec_defaults(void *store, int param, int value);
void song_tick(uint8_t *view, void *arg);
int  song_msg(uint8_t *view, const uint16_t *msg);
int  song_note(uint8_t *view, const uint16_t *msg);
int  song_key(unsigned key);
void song_row_down(uint8_t *row, const void *pt, int a, int b);
void song_sec_ticks(int64_t *out, uint8_t *app, int sec_idx);
void song_sec_set(void *store, int param, int value);
void song_sec_send(void *engine, uint32_t cell, int param, int value, int zero, unsigned layer);
void song_rows_fix(void *model, void *buf);
void song_title_fix(void *model, uint8_t *info);

/* Bank 2 (songstrip2.c) */
void song2_tick(uint8_t *mem, uint8_t *view);
int  song2_msg(uint8_t *mem, uint8_t *view, const uint16_t *msg);
int  song2_note(uint8_t *mem, uint8_t *view, const uint16_t *msg);
void song2_note_after(uint8_t *mem, uint8_t *view, const uint16_t *msg);
int  song2_key(uint8_t *mem, unsigned key);
void song2_sync_vis(uint8_t *mem, uint8_t *view);
void song2_row_down(uint8_t *mem, uint8_t *row, const void *pt);
void song2_sec_set(void *store, int param, int value);
int64_t song2_sec_ticks(int ratio_d, int ratio_n, int duration, int repeats);
float song2_bpm_step(uint8_t *mem, float current_bpm, int target_bpm, int glide_mode, int n_frames);
void song2_rows_fix(void *model, void *buf);
void song2_title_fix(uint8_t *mem, void *model, uint8_t *info, uint8_t *song_view);

#endif
