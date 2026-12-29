/*
 * Env 2: polyphonic ADSR + Loop + BPM Sync for Sample / Granular / Multi-sample pads.
 * Shared header between Bank 1 (env2.c) and Bank 2 (env2_dsp.c, env2_ui.c).
 */
#ifndef ENV2_H
#define ENV2_H

#include "dyn.h"
#include <stdint.h>

/* Parameter IDs (all verified free < 500 at runtime; stock 3.1.9 ignores them on load) */
#define P_ENV2_ATK   0x164u
#define P_ENV2_DEC   0x165u
#define P_ENV2_SUS   0x167u
#define P_ENV2_REL   0x168u
#define P_ENV2_LOOP  0x169u
#define P_ENV2_SYNC  0x16au

/* Stock modulation source code 2 ("env2" in <modsource>); replaces EXP2 in duck.c */
#define SRC_ENV2     2u
#define P_CUTOFF     0xc8u

/* Synced note values: 22 entries, 0 (instant) then 1/64 up to 8 bars (straight, dotted, triplet) */
#define ENV2_SYNC_COUNT 22u

/* Voice stages */
enum {
    ENV2_IDLE = 0,
    ENV2_ATK  = 1,
    ENV2_DEC  = 2,
    ENV2_SUS  = 3,
    ENV2_REL  = 4
};

/* Per-voice state (20 bytes). Stock reads modulation source value at (ptr + 4) = level. */
struct env2_voice {
    uint32_t _hdr;       /* +0x00: unused by stock mod reader */
    float level;         /* +0x04: 0.0f .. 1.0f, read by stock mod engine */
    float phase;         /* +0x08: 0.0f .. 1.0f progress in current stage */
    float start_lvl;     /* +0x0c: level at start of Release (or Attack retrigger) */
    uint8_t stage;       /* +0x10: ENV2_IDLE..ENV2_REL */
    uint8_t gate;        /* +0x11: 1 while note held, 0 after release */
    uint8_t _r[2];
};

/* Cached per-pad settings (refreshed in audio tick, 1 pad per block like lfo.c) */
struct env2_cfg {
    uint16_t atk, dec, sus, rel;   /* 0..1000 */
    uint8_t loop, sync;            /* 0 or 1 */
    uint8_t _r[2];
};

/* SDRAM layout at ENV2_OFFSET (0x3800 bytes total) */
#define ENV2_MAGIC   0x32564e45u   /* "ENV2" */
#define ENV2_VOICES  32u
#define ENV2_PADS    16u
#define ENV2_BTN_SZ  0x2c0u        /* Button object size (aligned, > stock 0x260) */

struct env2_state {
    uint32_t magic;
    float bpm;
    uint32_t last_clock;
    uint32_t pool;                 /* global Class A 32-voice pool pointer ([pad + 0x24]) */
    uint32_t engine;               /* engine pointer from duck_block */
    uint8_t scan;
    uint8_t ui_built;
    uint8_t ui_open;               /* 1 when Sync|Loop|Env 2|Env 1 strip is open */
    uint8_t ui_env2;               /* 1 when knobs 4..7 show Env 2, 0 = Env 1 */
    uint8_t ui_pad;                /* last pad index shown */
    uint8_t ui_eligible;           /* 0=none, 1=Env2(p0), 2=LFO(p2), 3=FX(p3), 4=LXR tab (p3 + ui_lxr_tab) */
    uint8_t ui_lfo3;               /* 0=LFO 2, 1=LFO 3 on Page 2 */
    uint8_t ui_ins_type;           /* last P_INS value seen on Page 3 (FX) */
    struct env2_cfg cfg[ENV2_PADS];
    struct env2_voice v[ENV2_PADS][ENV2_VOICES];
    uint8_t btns[5][ENV2_BTN_SZ];  /* 0 = '...', 1..4 = Sync, Loop, Env 2, Env 1 */
    uint8_t ui_lxr_p2;             /* 0=LXR Page 1 (8 knobs), 1=LXR Page 2 (6 knobs) */
    uint8_t ui_lxr_on;             /* 1 if last PadView pad was in LXR mode */
    uint8_t ui_lxr_tab;            /* LXR pads, stock page 3: 1 = the LXR tab (sixth), 0 = FX */
    uint8_t ui_rack;               /* the pad on the PadView is the drum rack (rack.h) */
};

/* Bank 1 entry points */
void env2_register(void *table);
void env2_defaults(void *store);
void env2_cell_alloc(void *store, int cap);
void env2_cell_defaults_alloc(void *store, int cap);
void env2_tempo(float bpm);
void env2_set_pool(const uint8_t *pad);
void *env2_source(const uint8_t *pad, const uint8_t *voice);
void env2_note_on_a(uint8_t *env_obj);
void env2_voice_start(const uint8_t *pad, const uint8_t *voice);
void env2_voice_release(const uint8_t *pad, const uint8_t *voice);
void env2_voice_tick(const uint8_t *pad, const uint8_t *voice, uint32_t frames);
void env2_block_tick(uint8_t *engine, uint32_t now);
void env2_ui_tick(uint8_t *view);
int env2_ui_msg(uint8_t *view, const uint16_t *msg);

/* Bank 2 implementations */
void env2_voice_start_b2(struct env2_state *s, unsigned p, unsigned vi);
void env2_voice_release_b2(struct env2_state *s, unsigned p, unsigned vi);
void env2_voice_tick_b2(struct env2_state *s, unsigned p, unsigned vi, uint32_t frames);
void env2_block_tick_b2(struct env2_state *s, uint8_t *engine, uint32_t now);
void env2_ui_tick_b2(struct env2_state *s, uint8_t *view);
int env2_ui_msg_b2(struct env2_state *s, uint8_t *view, const uint16_t *msg);
void env2_pages_b2(uint8_t *mem, const void *cell, uint32_t *list, int page);
const char *env2_sync_name_b2(unsigned raw);

#endif
