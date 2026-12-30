/*
 * The drum view (batch 7). Bank 2: the piano roll's per-frame tick (pianostrip2.c) comes
 * here first. A sequence in Drum mode (PADS + P_DRUM, drum.h) gets this page where the Pads roll is: a child widget of
 * the roll view under stock's header row, so A - D, the mode button (it reads DRUM) and Event stay stock's own, with
 * their lists drawn over us. Drum is not part of GEN: where the header has GEN it reads CLR:
 * a small box with this pad's number and All (the roll strip's Clear box, which is not in use here: pianostrip2.c). The
 * cell goes to stock's UNDO buffer first, so UNDO on the SEQS page brings the notes back. Lengths stay.
 * Event: stock's button and stock's bar (VEL, REP, PLAY; 16 px at the bottom, FUN_080aac28), bound to the selected
 * step's note with stock's own function, so its knobs edit that note as on the roll.
 *
 * Page 320 x 182, y up:   pages (4 ticks of 16 steps) | 2 x 8 steps as circles | pad name, length | 8 thumbnails |
 *                         knobs: Root, Rotate, Level, Tune (the pad's own stock settings; Rotate moves the notes)
 * Shown: the edited pattern's real events (chan 0x100 | pad), looked at every frame; drawn again only on a change.
 *
 * Touch: a circle toggles its step and selects it; a second tap on it within 400 ms takes that back and makes it the
 * lane's end instead (any circle, the dimmed ones past the end too: that is how a lane gets longer). So that a double
 * tap loses nothing, a note is only taken off once the 400 ms are over (it shows off at once); a new one goes in at once. With Event on a tap
 * only selects. A small box is the pad: it picks it and plays it
 * (what the lane plays: its slice, or the pad's own note). While the shown pattern plays and records, the hit goes on the
 * nearest step of that pad's own length. A page tick turns the page.
 * Knobs (Event off): Root, Level, Tune are the pad's own stock settings, sent as stock's lists send them (0x6e); Rotate
 * moves the lane's notes inside its length, the end wrapping to the start. On a Slicer pad Root does nothing for the
 * slices, so the first knob is Slice: it moves the slice of every note on the lane together, and new steps take it.
 * Event on: the first knob (stock leaves it free there) sets the selected step's own note: its slice, or its pitch on
 * another pad. PAD / ROOT = pitch 0, what the pad plays by itself.
 * The strip takes a finger too: a drag right or up is a turn up, 8 px a click.
 * Time: the selected lane's step that plays is lit in the circles.
 * It is drawn on the overlay layer alone, as the Mixer's meters are, so a step does not redraw the page.
 * Notes are written as GEN's Bake writes them (genpage2.c bake: the app's list, the engine, one refresh).
 */
#include <stdint.h>

#define STRIP_B2
#include "strip.h"
#include "drum.h"

#pragma GCC optimize("Os", "no-tree-loop-distribute-patterns")

#define FN(addr) ((addr) | 1u)
typedef void (*fill_fn)(const int32_t *rect, int colour, void *canvas);
typedef void (*text_fn)(const char *s, const int32_t *rect, int colour, void *canvas);
typedef void (*ctor_fn)(void *w);
typedef void (*child_fn)(void *view, void *w);
typedef uint8_t *(*cell_fn)(uint8_t *app, const void *ref, unsigned layer);
typedef int (*cell_param_fn)(const uint8_t *cell, unsigned param);
typedef int (*name_fn)(uint8_t *app, const void *ref, char *out);
typedef const char *const *(*names_fn)(unsigned param);
typedef void (*bind_fn)(uint8_t *panel, const void *event);
typedef void (*unbind_fn)(uint8_t *panel);
#define fw_fill       ((fill_fn)FN(0x0808ea22))
#define fw_text_small ((text_fn)FN(0x0808f23c))
#define fw_text_big   ((text_fn)FN(0x0808ee54))
#define fw_widget     ((ctor_fn)FN(0x080aec08))
#define fw_add_child  ((child_fn)FN(0x080aec44))
#define fw_cell       ((cell_fn)FN(0x08097ce8))
typedef uint8_t *(*pad_cell_fn)(uint8_t *app, const void *ref);
#define fw_pad_cell   ((pad_cell_fn)FN(0x08098d0c))      /* pads only; fw_cell knows sequences only, whatever the id says */
#define fw_cell_param ((cell_param_fn)FN(0x08093e9c))
#define fw_cell_name  ((name_fn)FN(0x0809ad74))          /* a cell's name, as the pads' settings list heads it */
#define fw_names      ((names_fn)FN(0x0808e278))         /* a list param's names */

#define fw_bind       ((bind_fn)FN(0x080ab004))          /* the Event bar shows this note */
#define fw_unbind     ((unbind_fn)FN(0x080ab034))        /* ... and none */
typedef void (*list_fn)(void *list, void *event);
typedef void (*list_del_fn)(void *list, uint32_t id);
typedef void (*eng_add_fn)(uint8_t *engine, uint32_t seq, const void *event, uint32_t arg, unsigned layer);
typedef void (*eng_del_fn)(uint8_t *engine, uint32_t seq, uint32_t id, unsigned layer);
typedef void (*app_post_fn)(uint8_t *queue, const void *msg);
typedef int (*view_post_fn)(uint8_t *view, const void *msg);
typedef void (*backup_fn)(uint8_t *app, const void *ref);
#define fw_backup      ((backup_fn)FN(0x08098254))       /* the cell -> the buffer the SEQS page's UNDO restores (seqmode.c) */
typedef void (*store_set_fn)(void *store, int param, int value);
#define fw_list_insert ((list_fn)FN(0x08063b28))
#define fw_list_remove ((list_del_fn)FN(0x08063c08))
#define fw_eng_add     ((eng_add_fn)FN(0x0804c798))
#define fw_eng_del     ((eng_del_fn)FN(0x0804c7e8))
#define fw_app_post    ((app_post_fn)FN(0x080b5758))
#define fw_view_post   ((view_post_fn)FN(0x080aed14))
#define fw_store_set   ((store_set_fn)FN(0x08093ecc))
#define ENGINE         ((uint8_t *)0x2400a9c0u)
typedef void (*pad_note_fn)(uint8_t *engine, uint32_t pad, int note, int vel, int a5);
#define fw_pad_on      ((pad_note_fn)FN(0x0804c61c))     /* what a touch on the PADS screen sends (0x080a0a44); vel 0 = the slider's */
#define fw_pad_off     ((pad_note_fn)FN(0x0804c5d4))
#define APP_QUEUE      0x30
#define APP_ENG_ARG    0x8cbc
#define APP_DIRTY      0x8cc4
#define APP_ID_COUNTER 0xe808
#define MSG_REFRESH    0x66
#define MSG_SET        0x6e
#define MSG_KNOB       0x32
#define MSG_TAG        0x080cfba4u
#define COUNTS         400                       /* encoder counts a detent */

#define APP           ((uint8_t *)0x24020088u)
#define VIEW_SEQ      0xb494                     /* the shown sequence's id */
#define VIEW_EDIT     0xb8bc                     /* stock's EDIT button (GEN) */
#define VIEW_EVENT_ON 0xb8b2                     /* the Event button is down (ratchetui2.c) */
#define VIEW_PANEL    0x10d30                    /* the Event bar */
#define VIEW_PAT_LIST 0xcf20                     /* stock's lists: A - D, and the modes */
#define VIEW_MODE_LIST 0xe2d0
#define W_DIRTY_OVER  0x32                       /* drawn again on the overlay pass */
#define STEP_TABLE    ((const float *)0x080eca6cu)
#define CELL_LIST     0x18
#define P_LAYER       0xc0
#define P_STEP_LEN    0x85
#define P_STEPS       0x86
#define P_GRID        0x88                       /* nonzero: plain 960 ticks a step (genpage2.c tick_per_step) */
#define P_PAD_LEVEL   0x04                       /* mdB */
#define P_PAD_PITCH   0x5c                       /* milli-semitones */
#define P_PAD_ROOT    0xd0
#define P_PAD_MODE    0x8b                       /* 2 = Slicer, ChopShop too (pianoslice.c) */
#define MODE_SLICER   2
#define CELL_SLICES   0x2c                       /* the pad's slice count */
#define SLICE1        36                         /* C2: the engine plays slice (note - 36), at most the last */

#define W_CHILD       0x18
#define W_NEXT        0x20
#define GUI_PTR       (*(uint8_t *const volatile *)0x24002e6cu)
#define GUI_HOLDER    0x280

#define PAGE_H        182
#define LIT_MS        600
enum { C_BAR = 1, C_BG = 2, C_TEXT = 3, C_ORANGE = 4, C_BLUE = 5, C_DIM = 9, C_OFF = 14, C_CELL = 16, C_TRACK = 26 };

struct ref { uint32_t tag; uint16_t id, _r; };
struct event {
    uint8_t type, cond;
    uint16_t chan;
    uint32_t start, length, id;
    uint16_t pitch, velocity, ratchet, silayer;
};
struct ev_list {
    uint16_t *handles;
    uint32_t count, index, _r;
    struct event **pool;
};

/* ---- drawing ---- */

static void box(int x, int y, int w, int h, int c, void *cv)
{
    int32_t r[4] = {x, y, w, h};
    if (w > 0 && h > 0)
        fw_fill(r, c, cv);
}

static void disc(int cx, int cy, int r, int c, void *cv)     /* 2r wide and high */
{
    int half = 0;
    for (int dy = r - 1; dy >= 0; dy--) {
        while ((2 * half + 1) * (2 * half + 1) + (2 * dy + 1) * (2 * dy + 1) <= 4 * r * r)
            half++;
        box(cx - half, cy + dy, 2 * half, 1, c, cv);
        box(cx - half, cy - 1 - dy, 2 * half, 1, c, cv);
    }
}

static int len(const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}

static void small(const char *s, int x, int y, int c, void *cv)
{
    int32_t r[4] = {x, y, len(s) * 6, 8};
    fw_text_small(s, r, c, cv);
}

static void big(const char *s, int x, int y, int c, void *cv)
{
    int32_t r[4] = {x, y, len(s) * 12, 16};
    fw_text_big(s, r, c, cv);
}

static char *put(char *p, const char *s)
{
    while (*s)
        *p++ = *s++;
    *p = 0;
    return p;
}

static char *num(char *p, unsigned u, int digits)
{
    char t[12];
    int n = 0;
    do { t[n++] = (char)('0' + u % 10u); u /= 10u; } while (u || n < digits);
    while (n)
        *p++ = t[--n];
    *p = 0;
    return p;
}

static void fixed(char *p, int milli, int digits)            /* +1.2 (1 digit), +1.23 (2); at most 6 letters (-24.00, -96.0) */
{
    unsigned u = milli < 0 ? (unsigned)-milli : (unsigned)milli;
    *p++ = milli < 0 ? '-' : '+';
    p = num(p, u / 1000u, 1);
    *p++ = '.';
    num(p, digits == 1 ? u % 1000u / 100u : u % 1000u / 10u, digits);
}

/* ---- the sequence ---- */

static uint8_t *cell_of(unsigned id, unsigned layer)
{
    struct ref ref = {0, (uint16_t)id, 0};
    return fw_cell(APP, &ref, layer);
}

static unsigned pad_id(unsigned lane) { return lane >> 2 << 4 | (lane & 3); }     /* pad = row x 4 + col */

static const uint8_t *pad_store(unsigned lane)           /* the pad's own settings */
{
    struct ref ref = {0, (uint16_t)pad_id(lane), 0};
    return fw_pad_cell(APP, &ref);
}

/* the pad's slices, 0 = not a Slicer (or none cut) */
static int slices(unsigned lane)
{
    const uint8_t *st = pad_store(lane);
    int n = fw_cell_param(st, P_PAD_MODE) == MODE_SLICER ? *(const int32_t *)(const void *)(st + CELL_SLICES) : 0;
    return n < 0 ? 0 : n > 128 - SLICE1 ? 128 - SLICE1 : n;
}

static uint32_t mix(uint32_t h, uint32_t v)
{
    h = (h ^ v) * 0x01000193u;
    return h ^ h >> 15;
}

enum { TAP_NONE, TAP_ON, TAP_OFF };                      /* what the last tap did: nothing, a note in, a note to go */

/* the edited pattern: its store, layer, step length in ticks and Step Count (1 .. 64 here) */
struct pat { uint8_t *st; unsigned id, layer; int unit, steps; };

static struct pat edited(unsigned id)
{
    struct pat p;
    uint8_t *a = cell_of(id, 0);
    p.id = id;
    p.layer = (unsigned)fw_cell_param(a, P_LAYER) & 3u;
    p.st = cell_of(id, p.layer);
    p.unit = 960;
    if (!fw_cell_param(a, P_GRID))
        p.unit = (int)(STEP_TABLE[fw_cell_param(p.st, P_STEP_LEN)] * 960.0f + 0.5f);
    if (p.unit < 1)
        p.unit = 1;
    p.steps = fw_cell_param(p.st, P_STEPS);
    p.steps = p.steps < 1 ? 16 : p.steps > DRUM_MAX_LEN ? DRUM_MAX_LEN : p.steps;
    return p;
}

static int lane_of(const struct event *e)                /* 0 .. 7, -1 = not a lane's note */
{
    return e->type == 1 && e->chan - DRUM_CHAN < DRUM_LANES ? (int)(e->chan - DRUM_CHAN) : -1;
}

/* the edited pattern's lanes, and everything drawn summed; *sel = the selected step's note, 0 = none */
static uint32_t look(struct drum_page *pg, unsigned id, const struct event **sel)
{
    struct pat p = edited(id);
    for (unsigned i = 0; i < DRUM_LANES; i++) {
        int own = drum_len(p.st, i);
        pg->hit[i] = 0;
        pg->len[i] = (uint8_t)(own ? own : p.steps);
    }
    const struct ev_list *l = (const struct ev_list *)(const void *)(p.st + CELL_LIST);
    uint32_t of = id | p.layer << 16, got = 0, notes = 0;
    if (l->handles && l->pool)
        for (uint32_t i = 0; i < l->count; i++) {
            const struct event *e = &(*l->pool)[l->handles[i] & 0x3fff];
            uint32_t k = e->start / (uint32_t)p.unit;
            int lane = lane_of(e);
            if (lane < 0 || k >= DRUM_MAX_LEN)
                continue;
            if (pg->tap_did == TAP_OFF && lane == pg->lane && k == pg->tap_step)
                continue;                                /* tapped off: it goes when no second tap comes */
            pg->hit[lane] |= (uint64_t)1 << k;
            if (lane == pg->lane)
                notes = mix(notes, e->pitch);
            if (pg->note_of != of && !(got >> lane & 1)) {       /* another pattern shown: each lane's first note */
                got |= 1u << lane;
                pg->note[lane] = (uint8_t)e->pitch;
            }
            if (!*sel && lane == pg->lane && k == pg->step)
                *sel = e;
        }
    if (pg->note_of != of) {
        for (unsigned i = 0; i < DRUM_LANES; i++)
            if (!(got >> i & 1))
                pg->note[i] = 0;
        pg->note_of = of;
    }
    uint32_t h = mix(mix(mix(id, p.layer), pg->lane), (uint32_t)pg->page << 8 | pg->step);
    for (int i = 0; i < DRUM_LANES; i++)
        h = mix(mix(mix(h, (uint32_t)pg->hit[i]), (uint32_t)(pg->hit[i] >> 32)), pg->len[i]);
    h = mix(h, (uint32_t)pg->lit << 16 | (uint32_t)pg->event << 8 | (uint8_t)pg->rot);
    if (*sel)                                            /* what the Event bar shows of it */
        h = mix(mix(h, (*sel)->id), (uint32_t)(*sel)->velocity << 16 | (uint32_t)(*sel)->ratchet << 8 | (*sel)->cond);
    const uint8_t *pad = pad_store(pg->lane);
    h = mix(mix(mix(h, notes), pg->note[pg->lane]), (uint32_t)slices(pg->lane));
    h = mix(h, (uint32_t)fw_cell_param(pad, P_PAD_ROOT));
    h = mix(h, (uint32_t)fw_cell_param(pad, P_PAD_LEVEL));
    return mix(h, (uint32_t)fw_cell_param(pad, P_PAD_PITCH));
}

/* ---- the page ---- */

static void knob(int k, int lit, const char *label, const char *value, void *cv)
{
    int cx = 40 + 80 * k;
    small(label, cx - len(label) * 3, 21, k + 1 == lit ? C_ORANGE : C_DIM, cv);
    big(value, cx - len(value) * 6, 2, C_TEXT, cv);
}

/* the shown lane's note on step k, 0 = none */
static struct event *note_at(const struct drum_page *pg, unsigned k)
{
    struct pat p = edited(pg->view[VIEW_SEQ] | 0x100u);
    const struct ev_list *l = (const struct ev_list *)(const void *)(p.st + CELL_LIST);
    if (l->handles && l->pool)
        for (uint32_t i = 0; i < l->count; i++) {
            struct event *e = &(*l->pool)[l->handles[i] & 0x3fff];
            if (lane_of(e) == pg->lane && e->start / (uint32_t)p.unit == k)
                return e;
        }
    return 0;
}

/* a lane note's pitch as it reads: "PAD" or the slice's number on a Slicer, "ROOT" or its name elsewhere; at most 6
   letters (stock's names go on, "C4 (60)"). Returns the end. */
static char *note_text(char *p, unsigned lane, unsigned pitch)
{
    if (slices(lane))
        return pitch ? num(p, pitch < SLICE1 ? 0 : pitch - SLICE1 + 1, 1) : put(p, "PAD");
    if (!pitch)
        return put(p, "ROOT");
    const char *const *names = fw_names(P_PAD_ROOT);
    char *q = p;
    if (names && pitch < 128)
        for (const char *s = names[pitch]; *s > ' ' && p < q + 6; s++)
            *p++ = *s;
    *p = 0;
    return p;
}

/* the lowest and highest pitch on the shown lane inside its length; an empty lane: what a new step gets */
static void lane_span(const struct drum_page *pg, int *lo, int *hi)
{
    struct pat p = edited(pg->view[VIEW_SEQ] | 0x100u);
    const struct ev_list *l = (const struct ev_list *)(const void *)(p.st + CELL_LIST);
    *lo = 128;
    *hi = -1;
    if (l->handles && l->pool)
        for (uint32_t i = 0; i < l->count; i++) {
            const struct event *e = &(*l->pool)[l->handles[i] & 0x3fff];
            if (lane_of(e) != pg->lane)
                continue;
            *lo = e->pitch < *lo ? e->pitch : *lo;
            *hi = e->pitch > *hi ? e->pitch : *hi;
        }
    if (*hi < 0)
        *lo = *hi = pg->note[pg->lane];
}

/* the time marker, on the overlay */
static void draw_now(const struct drum_page *pg, void *cv)
{
    if (pg->pos < 0 || pg->clr || !pg->view[VIEW_MODE_LIST + W_HIDDEN] || !pg->view[VIEW_PAT_LIST + W_HIDDEN])
        return;                                          /* stopped, or one of stock's lists is over us */
    unsigned s = (unsigned)pg->pos % pg->len[pg->lane], k = s & 15u;
    if (s >> 4 != pg->page)
        return;
    char t[4];
    int cx = (int)(20 + 40 * (k & 7)), cy = k < 8 ? 151 : 112;
    disc(cx, cy, 13, pg->hit[pg->lane] >> s & 1 ? C_TEXT : C_BLUE, cv);
    num(t, s + 1, 1);
    small(t, cx - len(t) * 3, cy - 4, C_BG, cv);
}

static void draw(struct drum_page *pg, void *cv)
{
    char t[0x80];                                        /* the name function fills up to 0x40 and a tail */
    unsigned lane = pg->lane, n = pg->len[lane];
    box(0, 0, 320, PAGE_H, C_BG, cv);
    for (unsigned p = 0; p < 4; p++)                     /* the pages: this one lit, the lane's others, past its end */
        box((int)(4 + 79 * p), 175, 75, 5, p == pg->page ? C_BLUE : p * 16 < n ? C_TRACK : C_CELL, cv);
    for (unsigned i = 0; i < 16; i++) {
        unsigned s = pg->page * 16u + i;
        int cx = (int)(20 + 40 * (i & 7)), cy = i < 8 ? 151 : 112, on = (int)(pg->hit[lane] >> s & 1);
        if (s == pg->step)
            disc(cx, cy, 18, C_BLUE, cv);
        disc(cx, cy, 15, s < n ? C_TRACK : C_CELL, cv);
        if (s < n)
            disc(cx, cy, 13, on ? C_ORANGE : C_BAR, cv);
        num(t, s + 1, 1);
        small(t, cx - len(t) * 3, cy - 4, s >= n ? C_TRACK : on ? C_BG : C_TEXT, cv);
        if (s + 1 == n)
            box(cx - 1, cy + 14, 3, 8, C_TEXT, cv);      /* the lane's end */
    }
    struct ref ref = {0, (uint16_t)pad_id(lane), 0};
    char *p = t;                                         /* the number is up in the header */
    *p = 0;
    fw_cell_name(APP, &ref, p);
    for (int i = 0; i < 17 && *p; i++, p++)              /* 17 letters, without the file's ending */
        if (p[0] == '.' && (p[1] | 0x20) == 'w' && (p[2] | 0x20) == 'a')
            break;
    *p = 0;
    big(t, 4, 77, C_TEXT, cv);
    num(put(t, "LEN "), n, 1);
    big(t, 316 - len(t) * 12, 77, C_DIM, cv);
    for (unsigned i = 0; i < DRUM_LANES; i++) {          /* the thumbnails: the same page of every lane */
        int x = (int)(4 + 39 * i), cur = i == lane;
        box(x, 35, 37, 38, cur ? C_BLUE : C_BAR, cv);
        num(t, i + 1, 1);
        small(t, x + 3, 63, C_TEXT, cv);
        for (unsigned k = 0; k < 16; k++) {
            unsigned s = pg->page * 16u + k;
            if (s < pg->len[i])
                box(x + 3 + (int)(k & 7) * 4, k < 8 ? 50 : 39, 3, 9, pg->hit[i] >> s & 1 ? C_ORANGE : cur ? C_TRACK : C_BG, cv);
        }
    }
    box(0, 0, 320, 32, C_BAR, cv);
    if (pg->event) {                                     /* stock's bar covers the bottom 16 px */
        p = num(put(t, "STEP "), pg->step + 1u, 1);
        const struct event *e = note_at(pg, pg->step);
        if (!e)
            put(p, ": no note");
        else
            note_text(put(p, slices(lane) ? "  SLICE " : "  NOTE "), lane, e->pitch);
        big(t, 160 - len(t) * 6, 16, C_TEXT, cv);
        return;
    }
    const uint8_t *pad = pad_store(lane);
    int root = fw_cell_param(pad, P_PAD_ROOT);
    const char *const *names = fw_names(P_PAD_ROOT);
    int cut = slices(lane);
    p = t;                                               /* stock's name without what follows a blank: 80 px hold 6 letters,
                                                            and stock's text does not clip at the left edge */
    if (names && root >= 0 && root < 128)
        for (const char *s = names[root]; *s > ' ' && p < t + 6; s++)
            *p++ = *s;
    *p = 0;
    if (cut) {                                           /* the lane's slice of how many; MIX = its notes differ */
        int lo, hi;
        lane_span(pg, &lo, &hi);
        if (lo != hi) {
            put(t, "MIX");
        } else {
            p = note_text(t, lane, (unsigned)lo);
            if (lo) {
                *p++ = '/';
                num(p, (unsigned)cut, 1);
            }
        }
    }
    knob(0, pg->lit, cut ? "SLICE" : "ROOT", t, cv);
    p = t;
    if (pg->rot)
        *p++ = pg->rot < 0 ? '-' : '+';
    num(p, (unsigned)(pg->rot < 0 ? -pg->rot : pg->rot), 1);
    knob(1, pg->lit, "ROTATE", t, cv);
    fixed(t, fw_cell_param(pad, P_PAD_LEVEL), 1);
    knob(2, pg->lit, "LEVEL", t, cv);
    fixed(t, fw_cell_param(pad, P_PAD_PITCH), 2);
    knob(3, pg->lit, "TUNE", t, cv);
}

/* ---- edits ---- */

static uint32_t eng_seq(unsigned id) { return (id & 0xfu) | (id >> 8 & 0x1fu) << 16 | (id >> 4 & 0xfu) << 8; }

static struct ev_list *list_of(const struct pat *p) { return (struct ev_list *)(void *)(p->st + CELL_LIST); }

static void add(const struct pat *p, struct event *e)
{
    uint32_t *id = (uint32_t *)(void *)(APP + APP_ID_COUNTER);
    e->id = (*id)++;
    fw_list_insert(list_of(p), e);
    fw_eng_add(ENGINE, eng_seq(p->id), e, *(uint32_t *)(void *)(APP + APP_ENG_ARG), p->layer);
}

static void drop(const struct pat *p, uint32_t id)      /* never with id 0: stock's remove then empties the whole list */
{
    if (!id)
        return;
    fw_list_remove(list_of(p), id);
    fw_eng_del(ENGINE, eng_seq(p->id), id, p->layer);
}

struct msg { uint16_t id, _r0; uint32_t tag; uint16_t cell, _r1; int32_t a, b, c; };

static void changed(const struct pat *p)
{
    struct msg m = {MSG_REFRESH, 0, MSG_TAG, (uint16_t)p->id, 0, 0, 0, 0};
    fw_app_post(APP + APP_QUEUE, &m);
    APP[APP_DIRTY] = 1;
}

static unsigned shown_id(const struct drum_page *pg) { return pg->view[VIEW_SEQ] | 0x100u; }

/* the lane's step k: on = a note goes in if it has none (the pad's root, a step long, velocity 100); off = its notes go */
static void step_set_on(const struct drum_page *pg, unsigned lane, unsigned id, unsigned k, int on)
{
    struct pat p = edited(id);
    struct ev_list *l = list_of(&p);
    int had = 0;
    for (int i = (int)l->count - 1; i >= 0; i--) {
        const struct event *e = &(*l->pool)[l->handles[i] & 0x3fff];
        if (lane_of(e) != (int)lane || e->start / (uint32_t)p.unit != k)
            continue;
        had = 1;
        if (!on)
            drop(&p, e->id);                             /* from the end: what is left to look at has not moved */
    }
    if (on && !had) {
        struct event e = {1, 0, (uint16_t)(DRUM_CHAN | lane), k * (uint32_t)p.unit, (uint32_t)p.unit, 0, pg->note[lane], 100, 0, 0};
        add(&p, &e);
    }
    changed(&p);
}

static void step_set(const struct drum_page *pg, unsigned id, unsigned k, int on)
{
    step_set_on(pg, pg->lane, id, k, on);
}

/* the lane's own length in the edited pattern */
static void set_len(const struct drum_page *pg, unsigned steps)
{
    struct pat p = edited(shown_id(pg));
    int param = pg->lane < 4 ? P_DRUM_LEN : P_DRUM_LEN2, sh = 7 * (pg->lane & 3);
    int v = fw_cell_param(p.st, (unsigned)param);
    fw_store_set(p.st, param, (v & ~(127 << sh)) | (int)steps << sh);
    changed(&p);
}

/* the lane's notes by steps to the right inside its length, wrapping. One note at a time, each marked done by its new id
   (ids only grow), so nothing is copied to a table. */
static void rotate(struct drum_page *pg, int by)
{
    struct pat p = edited(shown_id(pg));
    struct ev_list *l = list_of(&p);
    int n = pg->len[pg->lane], moved = 0;
    uint32_t first = *(uint32_t *)(void *)(APP + APP_ID_COUNTER);
    by %= n;
    if (by < 0)
        by += n;
    if (!by)
        return;
    for (uint32_t i = 0; i < l->count && moved < 0x400;) {
        const struct event *e = &(*l->pool)[l->handles[i] & 0x3fff];
        uint32_t k = e->start / (uint32_t)p.unit;
        if (lane_of(e) != pg->lane || k >= (uint32_t)n || e->id >= first || !e->id) {
            i++;
            continue;
        }
        struct event c;                                  /* field by field: no memcpy (the cave's) */
        c.type = e->type; c.cond = e->cond; c.chan = e->chan;
        c.start = e->start - k * (uint32_t)p.unit + (k + (uint32_t)by) % (uint32_t)n * (uint32_t)p.unit;
        c.length = e->length; c.pitch = e->pitch; c.velocity = e->velocity;
        c.ratchet = e->ratchet; c.silayer = e->silayer;
        drop(&p, e->id);
        add(&p, &c);
        moved++;
        i = 0;                                           /* the list has moved: from the start again */
    }
    changed(&p);
}

static void pad_set(const struct drum_page *pg, int param, int step, int lo, int hi)
{
    unsigned id = pad_id(pg->lane);
    int v = fw_cell_param(pad_store(pg->lane), (unsigned)param) + step;
    struct msg m = {MSG_SET, 0, MSG_TAG, (uint16_t)id, 0, param, v < lo ? lo : v > hi ? hi : v, 0};
    fw_view_post(pg->view, &m);
}

/* a note tapped off goes now */
static void settle(struct drum_page *pg)
{
    if (pg->tap_did == TAP_OFF)
        step_set(pg, pg->tap_id, pg->tap_step, 0);
    pg->tap_did = TAP_NONE;
    pg->tap_ms = 0;
}

/* a value is being turned: its label lights, from the first count, before a click is complete */
static void light(struct drum_page *pg, unsigned k)
{
    pg->lit = (uint8_t)(k + 1);
    pg->lit_ms = strip_now();
}

static void pick(struct drum_page *pg, unsigned lane)
{
    settle(pg);
    if (lane != pg->lane)
        pg->rot = 0;
    pg->lane = (uint8_t)lane;
}

static uint32_t pad_code(unsigned lane) { return (lane >> 2) << 8 | (lane & 3); }

static void let_go(struct drum_page *pg)
{
    if (pg->held)
        fw_pad_off(ENGINE, pad_code(pg->held - 1u), pg->held_pitch, 0, 0);
    pg->held = 0;
}

/* the box of a lane hit: by the audio task while the pattern plays, else as a touch on the PADS screen */
static void play(struct drum_page *pg, unsigned lane)
{
    let_go(pg);
    if (pg->pos >= 0) {
        pg->tap_pitch = pg->note[lane];
        __asm volatile("dmb" ::: "memory");
        pg->tap = (uint8_t)(lane + 1);
        return;
    }
    pg->held_pitch = pg->note[lane];
    pg->held = (uint8_t)(lane + 1);
    fw_pad_on(ENGINE, pad_code(lane), pg->held_pitch, 0, 0);
}

static void dp_down(uint8_t *w, const int32_t *pt)
{
    struct drum_page *pg = (struct drum_page *)(void *)w;
    int x = pt[0], y = pt[1];
    if (pg->clr) {                                       /* a tap beside the CLR box only shuts it */
        pg->clr = 0;
        return;
    }
    if (x < 0 || x >= 320)
        return;
    if (y < 32 && !pg->event) {                          /* the strip: a drag turns it */
        pg->drag = (uint8_t)(x / 80 + 1);
        pg->drag_at = (int16_t)(x + y);
        light(pg, pg->drag - 1u);
        return;
    }
    if (y >= 171) {                                      /* the page ticks */
        pg->page = (uint8_t)(x / 80);
        return;
    }
    if (y >= 33 && y < 75) {                             /* the thumbnails */
        pick(pg, (unsigned)(x / 40));
        play(pg, pg->lane);
        return;
    }
    if (y < 94 || y >= 171)
        return;
    unsigned k = pg->page * 16u + (y < 132 ? 8u : 0u) + (unsigned)(x / 40);
    uint32_t now = strip_now();
    int second = pg->tap_ms && now - pg->tap_ms < STRIP_TAP2_MS && k == pg->tap_step;
    if (pg->event) {
        settle(pg);
        pg->step = (uint8_t)k;                           /* Event: only which note the bar shows */
        return;
    }
    if (second) {
        if (pg->tap_did == TAP_ON)
            step_set(pg, pg->tap_id, k, 0);              /* the first tap's note goes again; one tapped off stays */
        pg->tap_did = TAP_NONE;
        pg->tap_ms = 0;
        pg->rot = 0;
        set_len(pg, k + 1);
        return;
    }
    settle(pg);
    pg->step = (uint8_t)k;
    if (k < pg->len[pg->lane]) {                         /* past the end a single tap sets nothing */
        if (pg->hit[pg->lane] >> k & 1) {
            pg->tap_did = TAP_OFF;
        } else {
            step_set(pg, shown_id(pg), k, 1);
            pg->tap_did = TAP_ON;
        }
    }
    pg->tap_step = (uint8_t)k;
    pg->tap_id = (uint16_t)shown_id(pg);
    pg->tap_ms = now ? now : 1;
}

/* a slice pitch n steps on: PAD (0), then slice 1 .. the last */
static int slice_step(int pitch, int n, int cut)
{
    int v = (pitch < SLICE1 ? 0 : pitch - SLICE1 + 1) + n;
    v = v < 0 ? 0 : v > cut ? cut : v;
    return v ? v + SLICE1 - 1 : 0;
}

static void repitch(const struct pat *p, struct event *e, int pitch)
{
    if (!e->id || e->pitch == pitch)
        return;
    e->pitch = (uint16_t)pitch;
    fw_eng_add(ENGINE, eng_seq(p->id), e, *(uint32_t *)(void *)(APP + APP_ENG_ARG), p->layer);   /* the same id: it is updated */
}

/* Slice: every note of the lane n slices on, all together (what sets them apart stays: the first at an end stops all) */
static void lane_slice(struct drum_page *pg, int n, int cut)
{
    struct pat p = edited(shown_id(pg));
    struct ev_list *l = list_of(&p);
    int lo, hi;
    lane_span(pg, &lo, &hi);
    if (lo != hi) {                                      /* apart: stay among the slices */
        int a = lo < SLICE1 ? 0 : lo - SLICE1 + 1, b = hi < SLICE1 ? 0 : hi - SLICE1 + 1;
        n = n < -a ? -a : n > cut - b ? cut - b : n;
    }
    for (uint32_t i = 0; i < l->count; i++) {
        struct event *e = &(*l->pool)[l->handles[i] & 0x3fff];
        if (lane_of(e) == pg->lane)
            repitch(&p, e, slice_step(e->pitch, n, cut));
    }
    pg->note[pg->lane] = (uint8_t)slice_step(lo == hi ? lo : pg->note[pg->lane], n, cut);
    changed(&p);
}

/* Event on: the selected step's own note */
static void step_note(struct drum_page *pg, int n)
{
    struct pat p = edited(shown_id(pg));
    struct event *e = note_at(pg, pg->step);
    int cut = slices(pg->lane), v;
    if (!e)
        return;
    if (cut) {
        v = slice_step(e->pitch, n, cut);
    } else {
        int root = fw_cell_param(pad_store(pg->lane), P_PAD_ROOT);
        v = (e->pitch ? e->pitch : root) + n;
        v = v < 1 ? 1 : v > 127 ? 127 : v;
        if (v == root)
            v = 0;                                       /* the root itself: it follows the pad's setting */
    }
    repitch(&p, e, v);
    changed(&p);
}

/* knob k by n clicks */
static void turn(struct drum_page *pg, unsigned k, int n)
{
    settle(pg);
    int cut = slices(pg->lane);
    if (k == 0 && cut) {
        lane_slice(pg, n, cut);
    } else if (k == 0) {
        pad_set(pg, P_PAD_ROOT, n, 0, 127);
    } else if (k == 1) {
        int len_ = pg->len[pg->lane];
        rotate(pg, n);
        pg->rot = (int8_t)((pg->rot + n) % (len_ ? len_ : 1));
    } else if (k == 2) {
        pad_set(pg, P_PAD_LEVEL, n * 500, -96000, 12000);       /* 0.5 dB a click */
    } else {
        pad_set(pg, P_PAD_PITCH, n * 1000, -24000, 24000);      /* a semitone a click */
    }
}

static void dp_move(uint8_t *w, const int32_t *pt)
{
    struct drum_page *pg = (struct drum_page *)(void *)w;
    if (!pg->drag)
        return;
    int n = (pt[0] + pt[1] - pg->drag_at) / 8;
    if (n) {
        pg->drag_at = (int16_t)(pg->drag_at + n * 8);
        light(pg, pg->drag - 1u);
        turn(pg, pg->drag - 1u, n);
    }
}

static void dp_up(uint8_t *w)
{
    struct drum_page *pg = (struct drum_page *)(void *)w;
    pg->drag = 0;
    let_go(pg);
}

/* ---- the widget ---- */

static void dp_draw(uint8_t *w, uint8_t *dc)
{
    struct drum_page *pg = (struct drum_page *)(void *)w;                 /* the widget is the page's first member */
    if (dc[0])
        draw(pg, *(void **)(void *)(dc + 4));
    if (dc[1])
        draw_now(pg, *(void **)(void *)(dc + 4));
}

static void nothing(void) {}
static int yes(void) { return 1; }

#define STOCK(a) ((const void *)FN(a))
static const void *const dp_vtable[18] = {              /* genpage2.c's gp_vtable: the same slots */
    (const void *)nothing, (const void *)dp_draw, (const void *)nothing, STOCK(0x080aebaa),
    (const void *)dp_down, (const void *)dp_move, (const void *)dp_up, (const void *)yes,
    STOCK(0x080a3714), STOCK(0x080a3316), STOCK(0x080aeb5e), STOCK(0x080a331a),
    STOCK(0x080aec04), STOCK(0x080a3320), (const void *)nothing, (const void *)nothing,
    (const void *)nothing, (const void *)nothing,
};

static void redraw_all(void)
{
    uint8_t *g = GUI_PTR;
    if (g) {
        g[GUI_HOLDER + 0x38] = 1;
        g[GUI_HOLDER + 0x39] = 1;
    }
}

/* our page on or off: the view's children below the header row (the roll, the strip) are hidden while it is up */
static void show(struct drum_page *pg, uint8_t *view, int on)
{
    uint8_t *me = (uint8_t *)pg->widget;
    unsigned bit = 0;
    if (on)
        pg->kids = 0;
    for (uint8_t *c = *(uint8_t **)(void *)(view + W_CHILD); c && bit < 32; c = *(uint8_t **)(void *)(c + W_NEXT)) {
        const int32_t *r = (const int32_t *)(void *)(c + 4);
        if (c == me || c == view + VIEW_PANEL)           /* the Event bar stays stock's to show and hide */
            continue;
        if (on && !c[W_HIDDEN] && r[1] < PAGE_H) {
            pg->kids |= 1u << bit;
            strip_hide(c, 1);
        } else if (!on && pg->kids >> bit & 1) {
            strip_hide(c, 0);
        }
        bit++;
    }
    strip_label(view + VIEW_EDIT, on ? "CLR" : "GEN");     /* GEN: ps_gen_label (pianostrip.c) */
    pg->clr = 0;
    me[W_HIDDEN] = !on;
    pg->shown = (uint8_t)on;
    pg->sum = 0;
    redraw_all();
}

int drum_page_up(uint8_t *mem)
{
    const struct drum_state *dr = (const struct drum_state *)(mem + DRUM_OFFSET);
    return dr->magic == DRUM_MAGIC && dr->page.shown;
}

int drum_page_clr(uint8_t *mem, int set)
{
    struct drum_page *pg = &((struct drum_state *)(mem + DRUM_OFFSET))->page;
    if (!drum_page_up(mem))
        return 0;
    if (set >= 0)
        pg->clr = set != 0;
    return pg->clr;
}

unsigned drum_page_lane(uint8_t *mem) { return ((struct drum_state *)(mem + DRUM_OFFSET))->page.lane; }

void drum_page_clear(uint8_t *mem, int all)
{
    struct drum_page *pg = &((struct drum_state *)(mem + DRUM_OFFSET))->page;
    settle(pg);
    struct pat p = edited(shown_id(pg));
    struct ev_list *l = list_of(&p);
    int any = 0;
    for (int pass = 0; pass < 2; pass++)                 /* look first: nothing to clear leaves UNDO's buffer alone */
        for (int i = (int)l->count - 1; i >= 0; i--) {
            const struct event *e = &(*l->pool)[l->handles[i] & 0x3fff];
            if (all ? e->type != 1 : lane_of(e) != pg->lane)
                continue;
            if (pass) {
                drop(&p, e->id);
            } else if (!any) {
                struct ref ref = {0, (uint16_t)p.id, 0};
                any = 1;
                fw_backup(APP, &ref);
            }
        }
    pg->rot = 0;
    if (any)
        changed(&p);
}

/* a knob on the roll view, {0x32, tag, 0, knob, counts}: 1 = ours. With Event down only the first is (the step's note),
   the others are stock's (the bar edits the bound note); the roll under us never gets one: it would scroll, or change notes nobody sees. */
int euclid_page_knob(uint8_t *mem, uint8_t *view, const uint16_t *msg);   /* euclidpage2.c: the Euclid Pads view's */

int drum_page_knob(uint8_t *mem, uint8_t *view, const uint16_t *msg)
{
    if (euclid_page_knob(mem, view, msg))
        return 1;
    struct drum_page *pg = &((struct drum_state *)(mem + DRUM_OFFSET))->page;
    if (msg[0] != MSG_KNOB || !drum_page_up(mem))
        return 0;
    unsigned k = *(const uint32_t *)(const void *)(msg + 6);
    if (view[VIEW_EVENT_ON] && k)
        return 0;
    if (k > 3)
        return 1;
    light(pg, k);
    int acc = pg->acc[k] + *(const int32_t *)(const void *)(msg + 8), n = acc / COUNTS;
    pg->acc[k] = (int16_t)(acc - n * COUNTS);
    if (!n)
        return 1;
    if (view[VIEW_EVENT_ON])
        step_note(pg, n);
    else
        turn(pg, k, n);
    return 1;
}

int drum_page_tick(uint8_t *mem, uint8_t *view)
{
    struct drum_state *dr = (struct drum_state *)(mem + DRUM_OFFSET);
    struct drum_page *pg = &dr->page;
    unsigned id = view[VIEW_SEQ];
    int want = 0;
    if (id >> 4 <= 3 && (id & 0xf) <= 4) {
        const uint8_t *a = cell_of(id | 0x100u, 0);
        want = !fw_cell_param(a, P_MODE) && fw_cell_param(a, P_DRUM) == 1;
    }
    if (!want && (dr->magic != DRUM_MAGIC || !pg->shown))
        return 0;
    if (dr->magic != DRUM_MAGIC) {                       /* the first Drum sequence since the start */
        for (uint32_t *p = &dr->_r; p < (uint32_t *)(dr + 1); p++)
            *(volatile uint32_t *)p = 0;                 /* volatile: no memset (the cave's) */
        __asm volatile("dmb" ::: "memory");
        pg->pos = -1;
        dr->magic = DRUM_MAGIC;
    }
    if (pg->view != view) {
        uint8_t *me = (uint8_t *)pg->widget;
        fw_widget(me);
        pg->widget[0] = (uint32_t)dp_vtable;
        int32_t *r = (int32_t *)(void *)(me + 4);
        r[0] = r[1] = 0;
        r[2] = 320;
        r[3] = PAGE_H;
        me[W_HIDDEN] = 1;
        fw_add_child(view, me);                          /* the end of the list: under stock's lists */
        pg->view = view;
        pg->shown = 0;
    }
    if (!want) {
        settle(pg);
        let_go(pg);
    }
    if (want != pg->shown)
        show(pg, view, want);
    if (!want)
        return 0;
    if (pg->tap_ms && strip_now() - pg->tap_ms >= STRIP_TAP2_MS)
        settle(pg);
    if (pg->lit && strip_now() - pg->lit_ms >= LIT_MS)
        pg->lit = 0;
    unsigned hit = pg->wrote;
    if (hit) {                                           /* a box tapped while recording: on its step */
        int len_ = pg->len[hit - 1u], k = pg->wrote_k % (len_ ? len_ : 16);
        pg->wrote = 0;
        settle(pg);
        step_set_on(pg, hit - 1u, id | 0x100u, (unsigned)(k < 0 ? 0 : k), 1);
        if (hit - 1u == pg->lane)
            pg->step = (uint8_t)k;
    }
    const struct event *sel = 0;
    pg->event = view[VIEW_EVENT_ON] != 0;
    uint32_t sum = look(pg, id | 0x100u, &sel);
    if (sum != pg->sum) {
        pg->sum = sum;
        if (pg->event && sel)
            fw_bind(view + VIEW_PANEL, sel);
        else
            fw_unbind(view + VIEW_PANEL);
        ((uint8_t *)pg->widget)[W_DIRTY] = 1;
        redraw_all();
    }
    /* the time marker */
    uint32_t now = strip_now(), beat = pg->beat;
    uint32_t layer = (uint32_t)fw_cell_param(cell_of(id | 0x100u, 0), P_LAYER) & 3u;
    pg->code = 1u << 16 | (uint32_t)(id >> 4) << 8 | (id & 0xfu) | layer << 24;
    if (beat != pg->seen_beat) {
        pg->seen_beat = beat;
        pg->seen_ms = now;
    }
    int pos = beat && now - pg->seen_ms < 200 ? pg->now : -1;
    if (pos < 0)
        pg->tap = 0;                                     /* stopped before it was taken: not at the next Play */
    if (pos != pg->pos) {
        uint8_t *g = GUI_PTR;
        pg->pos = pos;
        ((uint8_t *)pg->widget)[W_DIRTY_OVER] = 1;
        if (g)
            g[GUI_HOLDER + 0x39] = 1;                    /* the overlay layer only */
    }
    return 1;
}
