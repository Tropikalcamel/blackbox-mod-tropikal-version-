/*
 * The Keys screen's strip (SEQ 0l, batch 3): what both halves share. keystrip.c (bank 1) holds the stand-ins the
 * hooks call; keystrip2.c (bank 2) builds and runs the strip. Bank 2 reaches nothing in the cave: the block comes in
 * by pointer, and what bank 1 has to do (a chord shape picked) goes back through the block.
 */
#ifndef KEYSTRIP_H
#define KEYSTRIP_H
#include <stdint.h>
#define STRIP_B2                                  /* keystrip2.c's strip kit is bank 2's own copy (strip2.c) */
#include "strip.h"

#define KS_MAGIC      0x4b535431u                 /* "KST1" */
#define KS_BUTTONS    4                           /* ARP | Latch | U Scale | Chords (2b: U Scale was Clear) */
#define KS_SHOWN      4                           /* a box shows four rows; the knobs scroll it */
#define KS_ID         0x7fa                       /* 0x7fa .. 0x7fd the buttons, 0x7fe .. 0x801 the box's rows */
#define KS_ROW_ID     (KS_ID + KS_BUTTONS)
#define KS_BOX_ID     (KS_ROW_ID + KS_SHOWN)      /* 0x802 the box itself */
#define KS_VAL_ID     (KS_BOX_ID + 1)             /* 0x803 the number box (GTE / OCT / SPD) */
/* SCL 2b: the U Scale editor (Roi 2026-12-08: Clear's button, which never worked on the unit, opens it). 12 note
   squares (0x804 .. 0x80f, semitones 0 .. 11 above the root) and a text bar (0x810), stock buttons in their own 0xa00
   of the permanent block (dyn.h): keystrip's own 0x2000 has 2,056 bytes left, the 13 need 2,340. */
#define KS_NOTES      12
#define KS_EDIT_ID    (KS_VAL_ID + 1)
#define KS_BAR_ID     (KS_EDIT_ID + KS_NOTES)
#define KS_EDIT_OFFSET (0x56800u + 0x48510u)
#define KS_EDIT_GAP   (0x48510u - 0x44110u)       /* from the struct keystrip (keystrip.c KEYS_OFFSET) to the editor */
struct ks_edit {
    strip_btn sq[KS_NOTES];
    strip_btn bar;
};
_Static_assert(sizeof(struct ks_edit) <= 0xa00, "dyn.h gives the U Scale editor 0xa00");
#define KS_NO_PICK    0xff
#define KS_LATCH_MAX  8                           /* key-ups Latch holds back */
#define KS_KEY_INFO   0x0c                        /* the app's key codes (FUN_080a2e60): INFO, BACK (unit, 0l: 7 is */
#define KS_KEY_BACK   0x07                        /* BACK - master.c's master_back sits in its code at 0x080a3220) */

enum { KS_ARP, KS_LATCH, KS_USCALE, KS_CHORDS };     /* the main strip */
enum { KS_U_CLEAR, KS_U_MAJOR, KS_U_MINOR, KS_U_DONE };   /* the U Scale editor's strip */
enum { KS_P_ARP, KS_P_GTE, KS_P_OCT, KS_P_SPD };     /* the arp strip (ARP held): its parameters */
enum { KS_P_RATCH, KS_P_CHANCE };                  /* the INFO strip: its parameters */
enum { KS_MAIN, KS_ARP_STRIP, KS_INFO_STRIP, KS_USER_STRIP };
enum { KS_CLOSED, KS_BOX_ARP, KS_BOX_CHORDS, KS_NUMBER, KS_READOUT, KS_BOX_LATCH };   /* KS_BOX_LATCH (0n.2): Latch's
                                                              repeat rates */   /* KS_READOUT: the number box showing a
                                                              chord-mode knob's value for a moment */   /* KS_BOX_ARP: the arp types' list; KS_NUMBER: the number
                                                              box of the arp strip's GTE / OCT / SPD */

/* the arp's settings, one byte each, in row order; ks_arp_rows (keystrip2.c) gives each its range and names */
enum { ARP_TYPE, ARP_RATE, ARP_OCT, ARP_GATE, ARP_RATCH, ARP_CHANCE, ARP_N, ARP_D, ARP_ROWS };

struct keystrip {
    uint32_t magic;                               /* KS_MAGIC once built */
    uint8_t *view;
    uint32_t seen;                                /* the page's last frame (ms): BACK acts only while it is up */
    struct tap tap[KS_BUTTONS];
    strip_btn btn[KS_BUTTONS];                    /* stock's buttons: 4-aligned (test_layout.py) */
    strip_menu box;                               /* stock's menu, the one box both lists use */
    int16_t acc[4];                               /* each knob's counts not yet a step */
    uint8_t arp[ARP_ROWS];
    uint8_t kind;                                 /* KS_CLOSED, KS_BOX_ARP, KS_BOX_CHORDS */
    uint8_t top, sel;                             /* the first row shown, the row lit */
    uint8_t arp_on, latch;
    volatile uint8_t close;                       /* BACK pressed (app task): the GUI task closes the box, or else
                                                     leaves the arp strip */
    /* bank 1 <-> bank 2: chord.c's shape, handed in on every call; a pick handed back */
    uint8_t shape, shapes;
    uint8_t lit_shape;                            /* the shape the Chords button last showed */
    uint8_t pick;                                 /* KS_NO_PICK, or the shape picked (bank 1 sets it, then clears) */
    uint8_t mode;                                 /* KS_MAIN or KS_ARP_STRIP: which four buttons the strip shows */
    uint8_t param;                                /* the arp strip's parameter (KS_P_*) open, or last opened */
    uint8_t number;                               /* the number parameter knob 3 turns (KS_P_GTE .. KS_P_SPD) */
    strip_btn val;                                /* the number box: a stock button in the middle of the keys */
    volatile uint8_t info;                        /* INFO pressed (app task): the GUI task opens or leaves the INFO
                                                     strip */
    uint8_t info_number;                          /* the INFO strip's number knob 3 turns (KS_P_RATCH, KS_P_CHANCE) */
    /* chord mode (Chords tapped): the grid's squares are chords, named in the middle (keystrip2.c, kc_draw) */
    uint8_t chord_on;
    uint8_t inv;                                  /* knob 1: Root, 1st, 2nd, 3rd inversion (the whole grid) */
    uint8_t voicing;                              /* knob 2: row 4's voicing, Close / Drop 2 / Open / Spread / Shell */
    uint8_t scale_now;                            /* the Keys scale (stock's table index), read each frame */
    uint32_t ro_until;                            /* KS_READOUT shuts at this frame time (ms) */
    /* Latch (bank 1, keystrip.c; app task but unlatch): key-ups held back while Latch is on, let go by the next press
       after every key is up, or by Latch turned off (the view gets the keys' releases again, 0xfe) */
    uint8_t down;                                 /* Keys keys down now */
    uint8_t latched;                              /* key-ups held back in held_up */
    uint8_t *latch_engine;
    struct { int32_t pad, a4, a5; uint32_t note; } held_up[KS_LATCH_MAX];
    /* chord mode playing: the square each note was last pressed on (GUI task, kc_press), 0x80 | row << 4 | col, 0 =
       not a chord square; the app task's key-down reads it (the same note ends one row and starts the next) */
    uint8_t press[128];
    /* SEQ 0n: whose arp settings arp[] / arp_on show: the sequence cell they were loaded from (0 = none yet). Each
       sequence keeps its own (seqmod.h, P_ARP_*, saved in pattern A's store); a change is posted to the app (0x6e). */
    uint16_t arp_cell;
    /* SEQ 0n.2: Latch repeats its held keys (the arp engine, all of them together) at this rate, an index into
       keystrip2.c's latch_rates (1/4, 1/2, 1 bar, 2 bars): a sample does not hold like a synth. Not saved. */
    uint8_t latch_rate;
    /* SCL 2b: the U Scale editor. While it is open the keys are hidden (their hidden flags kept here to put back)
       and the 12 squares show the User scale (umask, bit n = n semitones above the root, the root always in). */
    uint8_t editing;
    uint8_t edit_root;                            /* the root (semitones above C) the squares are named from */
    uint8_t hid[2];                               /* the two grids' (the piano: its keyboard's) hidden flags */
    uint16_t umask;
};

/* bank 2 (keystrip2.c), called by the bank-1 stand-ins only while b2_live() */
void ks_tick_b2(struct keystrip *k, uint8_t *view, uint32_t now);
int ks_msg_b2(struct keystrip *k, uint8_t *view, const uint16_t *msg, uint32_t now);    /* 1 = ours, handled */
int ks_note_b2(struct keystrip *k, uint8_t *view, const uint16_t *msg);                  /* 1 = ours, handled */
int kc_ours_b2(const struct keystrip *k, const uint8_t *cell);   /* a square of the chord grid: named by us */
void kc_draw_b2(const struct keystrip *k, const uint8_t *cell, const uint8_t *ctx);
void kc_press_b2(struct keystrip *k, const uint8_t *cell);                     /* a grid square pressed (GUI task) */
int kc_notes_b2(const struct keystrip *k, unsigned note, uint8_t *out);        /* its chord's notes, or 0 */

#endif
