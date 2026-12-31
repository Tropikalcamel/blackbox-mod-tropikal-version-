/*
 * Drum rack: one pad that holds eight one-shot samples (Roi, 2026-12-29). One rack per project.
 *
 * Underneath it is a stock multisample pad (0xEA = 1, mode 0): sample i has root = low key = high key = 36 + i, so stock
 * keeps the files in the project and a stock Blackbox opens the pad as a plain multisample. What is ours, in rack.c (bank 2):
 *   - the note only picks the slot (the white keys C2..C3; the pad itself plays slot 1; other notes are silent), never the pitch;
 *   - level, pitch, filter, resonance, Env 1, Env 2 and Choke per slot. Position (Pos page), LFO, FX, Conf are the pad's;
 *   - the Waveform screen shows eight slot buttons: a press plays and selects, a hold over 500 ms opens the browser;
 *   - Load All fills the slots with the first eight .wav files (in name order) that are not longer than 10 s.
 * A kit is a text file, \KITS\<name>.kit: the slots' settings and where their samples lie (the samples are not copied).
 * Saved: files and Pos as stock saves them; the slot settings in <rack> in preset.xml (savexml.c), which stock ignores.
 * The pad's own Level, Pitch, Filter ... stay as they were set: they have no effect on a rack pad.
 */
#ifndef RACK_H
#define RACK_H
#include <stdint.h>
#include "dyn.h"

#define RACK_SLOTS   8u
#define RACK_NOTE    36
#define RACK_NONE    0xffu
#define RACK_MAGIC   0x4b434152u     /* "RACK" */
#define RACK_SECS    10u             /* a longer file is refused */
#define RACK_CHOKES  4
#define RACK_NOID    0xffffu
#define POS_RACK     8               /* Drum as a mode number: one past the Mode list, which must stay at eight entries in two
                                        columns (nine opened scrolled to the third and hid Slicer: LXR 1a on the unit). A rack
                                        is made on the empty pad's load page (rack_load_msg). */

struct rack_slot {
    int32_t level;                   /* 1/1000 dB, -96000..12000 */
    int32_t pitch;                   /* 1/1000 semitone, -24000..24000 */
    int16_t cut, res;                /* -1000..1000, 0..1000 */
    int16_t e1[4], e2[4];            /* attack, decay, sustain, release, 0..1000 */
    int16_t choke;                   /* 0 off, 1..4 */
    int16_t _r;
};

/* what the audio task knows about a slot's file; `id` is written last */
struct rack_info {
    volatile uint32_t id, len, rate;
};

enum { RACK_IDLE, RACK_LIST, RACK_NEXT, RACK_FILE };   /* the loader's state (`job`) */

struct rack_state {
    uint32_t magic;
    volatile uint8_t pad;            /* 0..15, RACK_NONE: no rack in this project */
    volatile uint8_t sel;            /* the slot the screens show */
    uint8_t all;                     /* Load All is running (0: one file) */
    volatile uint8_t job;
    uint8_t job_slot, skipped, scan, bad;
    uint16_t job_item, fresh;        /* fresh: the slot tables were just read again */
    uint32_t job_at, list_n;
    uint32_t tap_at;                 /* when the slot button now held went down, 0 = none */
    uint8_t tap_slot, _tap_free, playing, ui_wave;
    uint32_t ui_view, ui_pview;      /* the views the buttons were added to */
    int32_t wave_rect[4];
    uint32_t say_until;              /* the line of text over the waveform */
    char say[32];
    struct rack_slot slot[RACK_SLOTS];
    volatile uint32_t sid[RACK_SLOTS];     /* the slot's sample id, RACK_NOID = empty */
    uint16_t asset[RACK_SLOTS];            /* its row in the app's sample table */
    struct rack_info info[RACK_SLOTS];
    volatile uint8_t gone;                 /* the slot being loaded was seen without an open file: its new file is next */
    uint8_t fromfile;                      /* set by a project load until its pad is seen: the pads may come later */
    uint8_t _r[2];
    char name[RACK_SLOTS][12];
    char dir[256];
    uint8_t btn[RACK_SLOTS + 2u][0xa0];    /* eight slots; the pad screen's < and > */
    uint16_t load_cell;                    /* the load page: the cell Drum was picked for, + 1 (0 = none) */
    char load_name[14];                    /* its third choice, "Drum" or "Drum pad 12" */
    uint8_t menu[5][0xa0];                 /* the slots' page: "..." and its four entries */
    uint8_t menu_on, menu_armed;           /* the entries are shown; Copy or Clear waits for its second tap */
    uint8_t kit, kit_slot;                 /* what the kit job does (enum in rack.c), and for which slot */
    uint8_t kit_seen, kit_skip;            /* the keyboard or browser was up; slots left empty */
    volatile uint8_t kit_req;              /* a request to the disk task, cleared by it when done */
    volatile uint8_t kit_ret;              /* its answer */
    uint32_t kit_at;                       /* place in the file */
    volatile uint32_t kit_n;               /* bytes in kit_buf */
    uint32_t kit_view;                     /* the Waveform page (the browser and the keyboard are found from it) */
    char kit_name[32];                     /* the last kit saved or loaded: offered as the name */
    char kit_ask[32];                      /* a name that exists: saving it again replaces the file */
    char kit_buf[600];
    uint8_t kit_synth;                     /* whose file the kit job is about: the rack's, the Synth Kit's, an instrument (JOB_ in rack.c) */
    uint8_t play_q;                        /* the pad `playing` is on */
    uint8_t load_synth;                    /* the load page: load_cell's choice: Drum, Synth Kit, Instrument (LOAD_ in rack.c) */
    uint8_t load_ask;                      /* the load page's list asks what the Synth button makes: LXR or GOAT */
};
#define RACK_BYTES   0x1000u
_Static_assert(sizeof(struct rack_state) <= RACK_BYTES - 16u, "rack_state exceeds its part of the permanent block");
#define RACK(mem)    ((struct rack_state *)(mem + RACK_OFFSET))

/* All of it lives in bank 2: call only when b2_live(). mem = master_block() (0 = do nothing). */
struct rack_state *rack_get(uint8_t *mem);
int rack_is(uint8_t *mem, unsigned q);                              /* pad q (0..15) is the rack */
/* The Synth Kit (synkit.h) shares the rack's screens: eight slots on the white keys. */
enum { KIT_NONE, KIT_SAMPLE, KIT_SYNTH };
int kit_of(uint8_t *mem, unsigned q);                               /* what pad q holds */
const char *kit_name(uint8_t *mem, unsigned q, unsigned slot);      /* "3 HATC" */

/* audio task */
void *rack_zone_b2(uint8_t *mem, const uint32_t *table, uint32_t pad_id, int note, uint8_t *pad, uint8_t *voice, int *mine);
void rack_note_b2(uint8_t *mem, uint8_t *voice);                    /* a new voice, before its Env 1 starts */
void rack_block_b2(uint8_t *mem, uint8_t *voice, void *buf, const uint8_t *pad);   /* each voice, each block */
struct env2_cfg;
int rack_env2(uint8_t *mem, unsigned p, const uint8_t *voice, struct env2_cfg *out);
void rack_audio_tick(uint8_t *mem, const uint8_t *engine);
int rack_event_b2(uint8_t *mem, unsigned chan);                     /* a sequence note's pad code (0x100 | pad) is the rack's */

/* GUI task */
int rack_load_b2(uint8_t *mem, uint8_t *app, const char *path, const void *ref, int multi);
int rack_all_b2(uint8_t *mem, const void *ref);
int rack_keep_b2(uint8_t *mem, uint32_t pad_id);                    /* 1 = the browser's preview must not empty this pad */
int rack_keys_b2(uint8_t *mem, const uint8_t *app);                 /* 1 = KEYS opens the grid at once */
unsigned rack_slot(int note);                                       /* and back; RACK_SLOTS = none */
int rack_note(unsigned slot);                                       /* the key that plays a slot */
int rack_roll(uint8_t *mem, const uint8_t *view);                   /* the piano roll plays the rack: its pad, else -1 (pianoslice2.c) */
void rack_poll(uint8_t *mem);
void rack_pulse_browse(uint8_t *mem, unsigned q, uint8_t *view);    /* GOAT's Exc page: the browser for a pulse, and back to the pad's page */
int rack_mode_b2(uint8_t *mem, uint8_t *app, void *ref, int pos);   /* a new mode for a pad: 1 = handled (Drum) */
void rack_load_tick(uint8_t *mem, uint8_t *view);                   /* the empty pad's load page: Drum next to 1x and Multi */
int rack_load_ask(uint8_t *mem, uint8_t *view, const uint16_t *msg, unsigned id);   /* the Synth button: 0 = not its message, 1 = handled, 2 = LXR was picked */
int rack_load_asks(uint8_t *mem, const uint8_t *view);              /* that list is open */
int rack_load_msg(uint8_t *mem, uint8_t *view, const uint16_t *msg);   /* 1 = handled */
int rack_value(uint8_t *mem, unsigned q, unsigned id, int *out);    /* a slot setting of the selected slot of the kit on pad q */
int rack_edit(uint8_t *mem, unsigned q, unsigned id, int value);
void rack_pages(uint8_t *mem, unsigned q, uint32_t *list, int page, int env2, const void *cell);
void rack_wave_tick(uint8_t *mem, uint8_t *view);
void rack_wave_draw(uint8_t *mem, uint8_t *view, void *ctx);
int rack_wave_msg_b2(uint8_t *mem, uint8_t *view, const uint16_t *msg);
void rack_pad_tick(uint8_t *mem, unsigned q, uint8_t *view, int show);          /* the pad screen's slot selector */
int rack_pad_msg(uint8_t *mem, unsigned q, uint8_t *view, const uint16_t *msg); /* 1 = a selector button (refresh the page) */
const char *rack_choke_name(uint8_t *mem, unsigned q);
void rack_choke_step(uint8_t *mem, unsigned q);
void rack_kit_pick(uint8_t *mem, uint8_t *app, const char *path);   /* the browser's Load, opened by the menu's Load */
/* disk task */
void kit_full_path(char *out, const char *path);                     /* a sample's place from the card's top, 256 bytes (GUI task) */
void rack_disk_b2(uint8_t *mem);                                    /* a kit file's reads and writes */

/* project file */
void rack_save_xml(void *prn, uint8_t *mem);
void rack_load_xml(void *session, uint8_t *mem);
#endif
