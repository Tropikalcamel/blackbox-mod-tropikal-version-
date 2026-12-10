/*
 * The Keys screen's strip (SEQ 0l, batch 3), bank 1 half: what the Keys views' vtable words point at (patches/
 * seqmod.py: tick slot 0, messages slot 12, notifications slot 13; pk_ the piano, KEYS' first page; ks_ the grid
 * view, KEYS pressed again). Each does stock's work and, while the matching bank 2 is live and master.c's block is
 * there, hands keystrip2.c its part (the strip, the box, the knobs while the box is open). Without them the Keys
 * screen is stock. chord.c's shape goes in on every call and a pick comes back here, since bank 2 may not call the
 * cave. ks_key is pianostrip.c's BACK / INFO hook asking (app task).
 * Memory: master.c's SDRAM block, KEYS_OFFSET (0x2000).
 */
#include "keystrip.h"

#define FN(addr) ((addr) | 1u)

typedef void (*tick_fn)(uint8_t *view, uint8_t *flags);
typedef int (*msg_fn)(uint8_t *view, const uint16_t *msg);
typedef uint32_t (*ticks_fn)(void);
#define fw_keys_tick  ((tick_fn)FN(0x080ae54c))
#define fw_keys_msg   ((msg_fn)FN(0x080adaac))
#define fw_keys_note  ((msg_fn)FN(0x080adf4c))
#define fw_piano_tick ((tick_fn)FN(0x080aeb44))  /* the piano view (KEYS' first page), vtable 0x080f0c48: stock's generic tick */
#define fw_piano_msg  ((msg_fn)FN(0x080afae0))
#define fw_piano_note ((msg_fn)FN(0x080afd8c))
#define GRID_VT       0x080f0978u                 /* the grid Keys view: chord.c's shape shows on its root button */
#define fw_ticks      ((ticks_fn)FN(0x08088d20))  /* xTaskGetTickCount: 1 ms */

uint8_t *master_block(void);                      /* master.c */
int b2_live(void);                                /* cpu.c */
int chord_shape(void);                            /* chord.c */
int chord_shapes(void);
void chord_pick(uint8_t *view, int shape);

#define PRISM_BYTES   0x56800u
#define KEYS_OFFSET   (PRISM_BYTES + 0x44110u)    /* master.c: EXTRA_BYTES gives it 0x2000 */
#define SEEN_MS       150                         /* the page counts as on screen this long after its last frame */
_Static_assert(sizeof(struct keystrip) <= 0x2000, "master.c's EXTRA_BYTES gives the Keys strip 0x2000");
_Static_assert(KEYS_OFFSET + KS_EDIT_GAP == KS_EDIT_OFFSET, "keystrip2.c finds the U Scale editor KS_EDIT_GAP past the strip");

static struct keystrip *block(void)
{
    uint8_t *m = b2_live() ? master_block() : 0;
    return m ? (struct keystrip *)(m + KEYS_OFFSET) : 0;
}

static struct keystrip *live(void)
{
    struct keystrip *k = block();
    if (k) {
        k->shape = (uint8_t)chord_shape();
        k->shapes = (uint8_t)chord_shapes();
    }
    return k;
}

/* The Keys grid's squares (vtable 0x080f0908 slot 1, FUN_080ad708; patches/seqmod.py): in chord mode stock draws
   the square without its note label (+ 0x36), then keystrip2.c names the chord in it */
typedef void (*draw_fn)(uint8_t *w, uint8_t *ctx);
#define fw_cell_draw  ((draw_fn)FN(0x080ad708))
#define CELL_LABEL    0x36

void kc_draw(uint8_t *cell, uint8_t *ctx)
{
    struct keystrip *k = block();
    int ours = k && k->magic == KS_MAGIC && kc_ours_b2(k, cell);
    uint8_t keep = cell[CELL_LABEL];
    if (ours)
        cell[CELL_LABEL] = 0;
    fw_cell_draw(cell, ctx);
    cell[CELL_LABEL] = keep;
    if (ours)
        kc_draw_b2(k, cell, ctx);
}

/* The USER scale (2026-12-03): stock's scale table has 24 slots and fills 23 (RAM 0x24015a38, 0x1c each: id + 0,
   semitone offsets + 1, count + 0x10, short name + 0x14; built at boot by the static initialiser FUN_0806e9dc, whose
   entry in the startup table 0x080cab64 now points here). The 24th became USER in 0l; since 2a.3 (Roi 2026-12-08:
   User last, scales.h) it is RAST, id 0x18 = the Scale setting's value 23 + 1, the first maqam, so without bank 2
   value 23 still plays Rast; User (32) lives only in scales2.c's copy. Raga Bhairav (slot 6, 0 1 4 5 7 8 11) is
   renamed Hijaz Kar / HJKR, the user's name for the same notes. The Scale setting (0x89) lists scale_names:
   patches/seqmod.py gives its registration (0x0808ceb4) the count and the names. */
typedef void (*init_fn)(void);
#define fw_scales_build ((init_fn)FN(0x0806e9dc))
#define SCALE_RAST      ((uint8_t *)(0x24015a38u + 23 * 0x1c))
#define SCALE_HIJAZ_KAR ((uint8_t *)(0x24015a38u + 6 * 0x1c))

/* Stage 2a (2026-12-04): 33 names. Stock scales that are the same notes as a maqam carry its name too (Roi), cut to the 15
   characters the Scale pop-up shows after "Scale: " (Roi: Sikah dropped from Phrygian); 23 .. 31 are the maqamat
   folded to 12 notes, built by scales2.c (scales.h); User is last, 32 (Roi 2026-12-08). SCL 2c: once bank 2 is up,
   scales2.c swaps in its own list of 106 (keys_scales.inc), these 33 first: a name changed here changes there too. */
const char *const scale_names[33] = {
    (const char *)0x080ce7e4, "Major / Ajam",         (const char *)0x080ce7f8, (const char *)0x080ce894,
    (const char *)0x080ce804, (const char *)0x080ce810, "Hijaz Kar",              (const char *)0x080ce82c,
    "Gypsy/NawaAthar",        (const char *)0x080ce840, (const char *)0x080ce848, (const char *)0x080ce854,
    (const char *)0x080ce860, (const char *)0x080ce868, (const char *)0x080ce874, (const char *)0x080ce880,
    (const char *)0x080ce890, (const char *)0x080ce89c, "Phrygian / Kurd",        (const char *)0x080ce8b0,
    (const char *)0x080ce8b8, (const char *)0x080ce8c4, "Locrian / Iraq",
    "Rast", "Nahawand", "Bayati", "Bayati Shuri", "Saba", "Hijaz/PhrDom", "Nikriz", "Huzam", "Suznak", "User"};

void scales_init(void)
{
    static const uint8_t notes[8] = {0, 2, 4, 5, 7, 9, 10, 11};
    uint8_t *s = SCALE_RAST;
    fw_scales_build();
    s[0] = 0x18;
    for (int i = 0; i < 8; i++)
        s[1 + i] = notes[i];
    s[0x10] = 8;
    s[0x14] = 'R';
    s[0x15] = 'A';
    s[0x16] = 'S';
    s[0x17] = 'T';
    s[0x18] = 0;
    s = SCALE_HIJAZ_KAR;                          /* was RAGB */
    s[0x14] = 'H';
    s[0x15] = 'J';
    s[0x16] = 'K';
    s[0x17] = 'R';
    s[0x18] = 0;
}

static void hand_back(struct keystrip *k, uint8_t *view)
{
    if (k->pick != KS_NO_PICK) {
        chord_pick(*(uint32_t *)view == GRID_VT ? view : 0, k->pick);
        k->pick = KS_NO_PICK;
    }
}

static void unlatch(struct keystrip *k, uint8_t *view);

static void tick(tick_fn fw, uint8_t *view, uint8_t *flags)
{
    fw(view, flags);
    struct keystrip *k = live();
    if (k) {
        ks_tick_b2(k, view, fw_ticks());
        hand_back(k, view);
        if (!k->latch && k->latched)
            unlatch(k, view);
    }
}

static int message(msg_fn fw, uint8_t *view, const uint16_t *msg, int note)
{
    struct keystrip *k = live();
    if (k && (note ? ks_note_b2(k, view, msg) : ks_msg_b2(k, view, msg, fw_ticks()))) {
        hand_back(k, view);
        return 0;
    }
    return fw(view, msg);
}

void ks_tick(uint8_t *view, uint8_t *flags) { tick(fw_keys_tick, view, flags); }
int ks_msg(uint8_t *view, const uint16_t *msg) { return message(fw_keys_msg, view, msg, 0); }
int ks_note(uint8_t *view, const uint16_t *msg) { return message(fw_keys_note, view, msg, 1); }
void pk_tick(uint8_t *view, uint8_t *flags) { tick(fw_piano_tick, view, flags); }
int pk_msg(uint8_t *view, const uint16_t *msg) { return message(fw_piano_msg, view, msg, 0); }
int pk_note(uint8_t *view, const uint16_t *msg) { return message(fw_piano_note, view, msg, 1); }

/* ---- Latch (app task: the Keys key-down / key-up, through chord.c) ---- */
void chord_release(uint8_t *engine, int pad, unsigned note, int a4, int a5);   /* chord.c */

static struct keystrip *latching(void)
{
    struct keystrip *k = block();
    return k && k->magic == KS_MAGIC ? k : 0;
}

/* Chord mode playing (SEQ 0m): a grid square pressed is noted (its row and column: the same note ends one row and
   starts the next), and the key-down that follows plays the square's whole chord (chord.c, through the engine
   note-on, so each note records into the sequence on its own: 0l recorded only the square's own note). */
typedef int (*touch_fn)(uint8_t *w, const void *pt, int a, int b);
#define fw_cell_press ((touch_fn)FN(0x080ad688))  /* the key square's press (vtable 0x080f0908 slot 4): posts 0xfd */

int kc_press(uint8_t *cell, const void *pt, int a, int b)
{
    struct keystrip *k = latching();
    if (k)
        kc_press_b2(k, cell);
    return fw_cell_press(cell, pt, a, b);
}

/* the chord of the square this note was pressed on, in chord mode (app task): its notes in out (4 at most), or 0 */
int ks_chord_notes(unsigned note, uint8_t *out)
{
    struct keystrip *k = latching();
    return k ? kc_notes_b2(k, note, out) : 0;
}

/* a key down: the first after every key was up lets the latched ones go */
void ks_latch_down(void)
{
    struct keystrip *k = latching();
    if (!k)
        return;
    if (!k->down) {
        int n = k->latched;
        k->latched = 0;
        for (int i = 0; i < n && i < KS_LATCH_MAX; i++)
            chord_release(k->latch_engine, k->held_up[i].pad, k->held_up[i].note, k->held_up[i].a4, k->held_up[i].a5);
    }
    if (k->down < 32)
        k->down++;
}

/* a key up: 1 = held back (Latch on) */
int ks_latch_up(uint8_t *engine, int pad, unsigned note, int a4, int a5)
{
    struct keystrip *k = latching();
    if (!k)
        return 0;
    if (k->down)
        k->down--;
    if (!k->latch || k->latched >= KS_LATCH_MAX)
        return 0;
    int i = k->latched;
    k->latch_engine = engine;
    k->held_up[i].pad = pad;
    k->held_up[i].a4 = a4;
    k->held_up[i].a5 = a5;
    k->held_up[i].note = note;
    k->latched = (uint8_t)(i + 1);
    return 1;
}

/* Latch turned off (GUI task): the view gets each held key's release again (0xfe, the note at + 0xc, as a key
   cell posts it), so the app's own key-up runs and lets it go */
static void unlatch(struct keystrip *k, uint8_t *view)
{
    uint32_t m[6];
    int n = k->latched;
    k->latched = 0;
    for (int i = 0; i < n && i < KS_LATCH_MAX; i++) {
        m[0] = 0xfe;
        m[1] = 0x080cfba4u;
        m[2] = 0;
        m[3] = k->held_up[i].note;
        m[4] = m[5] = 0;
        ((msg_fn)(*(uint32_t *const *)view)[12])(view, (const uint16_t *)m);
    }
}

/* Stock's SEQS CLR (FUN_0809843c, the root's 0x26) clears only on the SEQS screen (app + 0x8ca4 == 0x2c): the Keys
   strip's Clear, posted from the Keys screens (0x2b the grid, 0x31 the piano), did nothing on the unit (0l). seqmod.py
   puts a bl to this in place of the gate's load and compare (0x08098456 .. 0x0809845f); the beq after it reads Z.
   r0 = the app, kept; r3 only. */
__attribute__((naked)) void ks_clr_gate(void)
{
    __asm volatile(
        "add.w  r3, r0, #0x8000   \n"
        "ldrb.w r3, [r3, #0xca4]  \n"
        "cmp    r3, #0x2c         \n"
        "it     ne                \n"
        "cmpne  r3, #0x2b         \n"
        "it     ne                \n"
        "cmpne  r3, #0x31         \n"
        "bx     lr                \n");
}

/* BACK / INFO (app task), with the Keys screen up. BACK: a box open (or the arp / INFO strip showing), the GUI task
   closes it (or goes back to the main strip) on its next frame. INFO: always ours there, the INFO strip opens or
   closes (stock's INFO on Keys is given up). */
int ks_key(unsigned key)
{
    struct keystrip *k = block();
    if (!k || k->magic != KS_MAGIC || fw_ticks() - k->seen > SEEN_MS)
        return 0;
    if (key == KS_KEY_INFO) {
        k->info = 1;
        return 1;
    }
    if (k->kind == KS_CLOSED && k->mode == KS_MAIN)
        return 0;
    k->close = 1;
    return 1;
}
