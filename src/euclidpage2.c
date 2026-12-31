/*
 * The Euclid Pads view. Bank 2. The piano roll's per-frame tick (pianostrip2.c) comes here before Drum's. A sequence in
 * Euclid Pads mode (PADS + P_DRUM = 2, euclidpage.h) gets this page where the Pads roll is: a child widget of the roll
 * view under stock's header row, as drumpage2.c's. Stock's header stays (A - D, the mode button reading EUCLID);
 * RESET is the first row of the "..." menu (pianostrip2.c). The page is black whatever the theme (palette entry 14: black in Stock and Amber VFD, near
 * black in Midnight, dark blue in Blue LCD: none of the 34 entries is black in every theme).
 *
 * Page, native 320 x 240, y down (the code works in y down and flips for stock's y-up fills):
 *   y 0 .. 57       stock's header
 *   y 61 .. 155     four rings round (160, 108): the picked lane on the outer one (47, white outline), the others
 *                   inward in lane order (37, 27, 17). Pulse 0 at 12 o'clock, clockwise. A hit is a lane-coloured dot
 *                   (radius pi r / pulses - 0.5, 1 .. 3), an empty pulse a 1 .. 3 px dim dot.
 *   y 158 .. 186    four cubes (x = 4 + 79 i, 74 wide): a colour bar on the left (white while that lane's pulse is a hit),
 *                   lane and pad name, hits / pulses; the picked one lit
 *   y 190 .. 239    two value rows: PULSES HITS ROTATE ACCENT / PROB LEVEL PAD NOTE (melodic: VELOCITY for ACCENT, MUT for LEVEL, OCT for PAD); the four knobs edit the lit row
 * The ticker is one marker a lane on its own ring (the overlay pass, over everything): a hit = a white disc of radius 5,
 * an empty pulse = a black ring of radius 3 with a white outline. Nothing is drawn while the transport stands.
 * Touch: a cube picks its lane, a value row lights. Knobs (through drum_page_knob): a detent changes a value by 1.
 */
#include <stdint.h>

#define STRIP_B2
#include "strip.h"
#include "euclidpage.h"
#include "scales.h"

#pragma GCC optimize("Os", "no-tree-loop-distribute-patterns")

#define FN(addr) ((addr) | 1u)
typedef void (*fill_fn)(const int32_t *rect, int colour, void *canvas);
typedef void (*text_fn)(const char *s, const int32_t *rect, int colour, void *canvas);
typedef void (*ctor_fn)(void *w);
typedef void (*child_fn)(void *view, void *w);
typedef uint8_t *(*cell_fn)(uint8_t *app, const void *ref, unsigned layer);
typedef int (*cell_param_fn)(const uint8_t *cell, unsigned param);
typedef int (*name_fn)(uint8_t *app, const void *ref, char *out);
typedef void (*unbind_fn)(uint8_t *panel);
#define fw_fill       ((fill_fn)FN(0x0808ea22))
#define fw_text_small ((text_fn)FN(0x0808f23c))
#define fw_text_big   ((text_fn)FN(0x0808ee54))
#define fw_widget     ((ctor_fn)FN(0x080aec08))
#define fw_add_child  ((child_fn)FN(0x080aec44))
#define fw_cell       ((cell_fn)FN(0x08097ce8))
#define fw_cell_param ((cell_param_fn)FN(0x08093e9c))
#define fw_cell_name  ((name_fn)FN(0x0809ad74))
#define fw_unbind     ((unbind_fn)FN(0x080ab034))
#define fw_param_get  ((void (*)(uint8_t *, const void *, unsigned, uint32_t *))FN(0x08099504))
#define SONG_TAG      0x080eaf38u
#define SONG_ID       0x233
#define P_KEYROOT     0x8a                       /* 0 = A */
#define MSG_KNOB      0x32
#define P_LAYER       0xc0                       /* the pattern being edited, A - D = 0 .. 3 */
#define P_PLAY_PAD    0xb9
#define COUNTS        400                        /* encoder counts a detent */
#define APP           ((uint8_t *)0x24020088u)
#define VIEW_SEQ      0xb494                     /* the shown sequence's id */
#define VIEW_MENU     0xbc10                     /* the "..." menu (pianostrip2.c): RESET / FOLLOW / AUTO here */
#define VIEW_PANEL    0x10d30                    /* the Event bar */
#define VIEW_PAT_LIST 0xcf20                     /* stock's lists: A - D, and the modes */
#define VIEW_MODE_LIST 0xe2d0
#define W_DIRTY_OVER  0x32
#define W_CHILD       0x18
#define W_NEXT        0x20
#define GUI_PTR       (*(uint8_t *const volatile *)0x24002e6cu)
#define GUI_HOLDER    0x280
#define PAGE_H        182
#define LIT_MS        600
#define BLACK         14                         /* palette entry: black where the theme has one */
enum { C_BAR = 1, C_TEXT = 3, C_ORANGE = 4, C_BLUE = 5, C_GREEN = 11, C_DIM = 9, C_CELL = 16, C_YELLOW = 20, C_CYAN = 23 };

static const uint8_t lane_colour[EUC_LANES] = {C_ORANGE, C_CYAN, C_YELLOW, C_GREEN};
static const uint16_t sine[65] = {      /* 1024 sin(i / 64 of a quarter turn) */
    0, 25, 50, 75, 100, 125, 150, 175, 200, 224, 249, 273, 297, 321, 345, 369, 392, 415, 438, 460, 483, 505, 526, 548,
    569, 590, 610, 630, 650, 669, 688, 706, 724, 742, 759, 775, 792, 807, 822, 837, 851, 865, 878, 891, 903, 915, 926,
    936, 946, 955, 964, 972, 980, 987, 993, 999, 1004, 1009, 1013, 1016, 1019, 1021, 1023, 1024, 1024};
#define CX      160
#define CY      108
#define OUTER   47

struct ref { uint32_t tag; uint16_t id, _r; };

/* ---- drawing, in y down ---- */

static void rect(int x, int yd, int w, int h, int c, void *cv)
{
    int32_t r[4] = {x, 240 - yd - h, w, h};
    if (w > 0 && h > 0)
        fw_fill(r, c, cv);
}

static void disc(int cx, int cyd, int r, int c, void *cv)     /* 2r wide and high */
{
    int half = 0;
    for (int dy = r - 1; dy >= 0; dy--) {
        while ((2 * half + 1) * (2 * half + 1) + (2 * dy + 1) * (2 * dy + 1) <= 4 * r * r)
            half++;
        rect(cx - half, cyd + dy, 2 * half, 1, c, cv);
        rect(cx - half, cyd - 1 - dy, 2 * half, 1, c, cv);
    }
}

static int isqrt(int v)
{
    int r = 0;
    while ((r + 1) * (r + 1) <= v)
        r++;
    return r;
}

static void ring(int cx, int cyd, int r, int c, void *cv)      /* a circle one pixel thick */
{
    for (int dy = -r; dy <= r; dy++) {
        int ox = isqrt(r * r - dy * dy), ix = dy > -r + 1 && dy < r - 1 ? isqrt((r - 1) * (r - 1) - dy * dy) : -1;
        if (ix < 0) {
            rect(cx - ox, cyd + dy, 2 * ox + 1, 1, c, cv);
        } else {
            rect(cx - ox, cyd + dy, ox - ix, 1, c, cv);
            rect(cx + ix + 1, cyd + dy, ox - ix, 1, c, cv);
        }
    }
}

static int len(const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}

static void small(const char *s, int x, int yd, int c, void *cv)
{
    int32_t r[4] = {x, 240 - yd - 8, len(s) * 6, 8};
    fw_text_small(s, r, c, cv);
}

static void big(const char *s, int x, int yd, int c, void *cv)
{
    int32_t r[4] = {x, 240 - yd - 16, len(s) * 12, 16};
    fw_text_big(s, r, c, cv);
}

static char *put(char *p, const char *s)
{
    while (*s)
        *p++ = *s++;
    *p = 0;
    return p;
}

static char *num(char *p, unsigned u)
{
    char t[12];
    int n = 0;
    do { t[n++] = (char)('0' + u % 10u); u /= 10u; } while (u);
    while (n)
        *p++ = t[--n];
    *p = 0;
    return p;
}

/* a point on the circle of radius r, pulse c of n: 0 at 12 o'clock, clockwise (integers, no float library) */
static int sin4096(int a)                                       /* a: 4096 to the turn */
{
    a &= 4095;
    int q = a >> 10, f = a & 1023;
    if (q & 1)
        f = 1024 - f;
    int i = f >> 4, w = f & 15, v = (sine[i] * (16 - w) + sine[i + 1] * w) >> 4;
    return q >= 2 ? -v : v;
}

static void spot(int r, unsigned c, unsigned n, int *x, int *yd)
{
    int a = (int)(c * 4096u / n);
    *x = CX + (r * sin4096(a) + (sin4096(a) < 0 ? -512 : 512)) / 1024;
    int cs = sin4096(a + 1024);
    *yd = CY - (r * cs + (cs < 0 ? -512 : 512)) / 1024;
}

/* ---- the table ---- */

static struct euc_state *block(uint8_t *mem) { return (struct euc_state *)(mem + EUC_OFFSET); }

static uint8_t *cell_of(unsigned id, unsigned layer)
{
    struct ref ref = {0, (uint16_t)id, 0};
    return fw_cell(APP, &ref, layer);
}

/* an entry goes over to the other Euclid: the rings stay (pulses, hits, rotate, prob), what the modes read differently starts anew */
static void turn_over(struct euc_seq *s, int mel, int slices)
{
    s->mode = 0;                                         /* the player leaves it alone meanwhile */
    __asm volatile("dmb" ::: "memory");
    for (unsigned i = 0; i < EUC_LANES; i++) {
        struct euc_lane *l = &s->lane[i];
        l->accent = 0;
        l->level = 100;
        l->note = mel ? (uint8_t)(slices ? i : 2u * i)   /* a Slicer: slices 1 .. 4, from C2; else root, third, fifth, seventh */
                : euc_slices(i) ? EUC_SLICE1 : 0u;       /* Pads: slice 1 on a Slicer, else the pad's own note */
        l->pad_oct = (uint8_t)(3u << 4 | (mel ? 0u : i));
    }
    __asm volatile("dmb" ::: "memory");
    s->mode = mel ? EUC_MODE_MEL : EUC_MODE_PADS;
}

static unsigned pad_of(const struct euc_lane *l) { return l->pad_oct & 15u; }
static unsigned pad_id(unsigned pad) { return pad >> 2 << 4 | (pad & 3); }       /* pad = row x 4 + col */

/* ---- the values ---- */

enum { F_PULSES, F_HITS, F_ROT, F_ACCENT, F_PROB, F_LEVEL, F_PAD, F_NOTE };
static const char *const labels[2][8] = {{"PULSES", "HITS", "ROTATE", "ACCENT", "PROB", "LEVEL", "PAD", "NOTE"},
                                         {"PULSES", "HITS", "ROTATE", "VELOCITY", "PROB", "MUT", "OCT", "NOTE"}};
enum { F_VEL = F_ACCENT, F_MUT = F_LEVEL, F_OCT = F_PAD };       /* melodic: the same places */
static const char *const note_names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

/* the Keys scale, as the unit has it: scales2.c's table in the same block once it is built, else stock's 24 */
static const uint8_t *scale_of(const struct euc_page *pg)
{
    const struct scales *t = (const struct scales *)((const uint8_t *)pg - EUC_PG_OFFSET + SCALES_OFFSET);
    int big = t->magic == SCALES_MAGIC;
    return (big ? t->e[0] : SCALE_STOCK) + (pg->kmode < (big ? SCALE_SLOTS : SCALE_STOCK_SLOTS) ? pg->kmode : 0) * SCALE_BYTES;
}
static int oct_of(const struct euc_lane *l) { return (int)(l->pad_oct >> 4 & 7u) - 3; }
static int pitch_of(const struct euc_page *pg, const struct euc_lane *l)
{
    const uint8_t *e = scale_of(pg);
    return euc_pitch(e + 1, e[SCALE_COUNT], pg->kroot, l->note, oct_of(l));
}

static unsigned song(unsigned param)                     /* a project setting, as pianofold2.c */
{
    struct ref ref = {SONG_TAG, SONG_ID, 0};
    uint32_t v = 0;
    fw_param_get(APP, &ref, param, &v);
    return v;
}

/* the slices of the pad a lane plays, 0 = not a Slicer; the slice it plays, 1 .. (0 = the pad's own, Euclid Pads only) */
static int slices_of(const struct euc_page *pg, const struct euc_lane *l) { return pg->mel ? pg->slices : euc_slices(pad_of(l)); }
static int slice_of(const struct euc_page *pg, const struct euc_lane *l, int slices)
{
    int v = pg->mel ? l->note + 1 : l->note ? l->note - EUC_SLICE1 + 1 : 0;
    return v > slices ? slices : v < 0 ? 0 : v;
}

static int get(const struct euc_lane *l, unsigned f, int mel)
{
    if (mel && f == F_VEL)
        return l->level;
    if (mel && f == F_MUT)
        return l->accent;
    if (mel && f == F_OCT)
        return oct_of(l);
    switch (f) {
    case F_PULSES: return l->pulses;
    case F_HITS:   return l->hits;
    case F_ROT:    return l->rot;
    case F_ACCENT: return l->accent;
    case F_PROB:   return l->prob;
    case F_LEVEL:  return l->level;
    case F_PAD:    return (int)pad_of(l) + 1;
    default:       return l->note;
    }
}

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* a value n detents on; what depends on it is clamped when it drops */
static void edit(const struct euc_page *pg, struct euc_lane *l, unsigned f, int n)
{
    int mel = pg->mel, v = get(l, f, mel) + n, slices = slices_of(pg, l);
    if (slices && f == F_NOTE) {                         /* a Slicer: slice 1 (C2) .. the last one; Pads: under it the pad's own */
        v = clamp(slice_of(pg, l, slices) + n, mel ? 1 : 0, slices);
        l->note = (uint8_t)(mel ? v - 1 : v ? v + EUC_SLICE1 - 1 : 0);
    } else if (slices && mel && f == F_OCT) {
        return;                                          /* no octaves in slices */
    } else if (mel && f == F_VEL)
        l->level = (uint8_t)clamp(v, 1, 127);
    else if (mel && f == F_MUT)
        l->accent = (uint8_t)clamp(v, 0, 100);
    else if (mel && f == F_OCT)
        l->pad_oct = (uint8_t)((l->pad_oct & 15u) | (unsigned)(clamp(v, -3, 3) + 3) << 4);
    else if (mel && f == F_NOTE)
        l->note = (uint8_t)clamp(v, 0, EUC_MAX_DEGREE);
    else switch (f) {
    case F_PULSES:
        l->pulses = (uint8_t)clamp(v, 1, EUC_MAX_PULSES);
        break;
    case F_HITS:
        l->hits = (uint8_t)clamp(v, 0, l->pulses);
        break;
    case F_ROT:
        l->rot = (uint8_t)clamp(v, 0, l->pulses - 1);
        break;
    case F_ACCENT:
        l->accent = (uint8_t)clamp(v, 0, l->hits);
        break;
    case F_PROB:
        l->prob = (uint8_t)clamp(v, 0, 100);
        break;
    case F_LEVEL:
        l->level = (uint8_t)clamp(v, 1, 127);
        break;
    case F_PAD:
        l->pad_oct = (uint8_t)((l->pad_oct & 0xf0u) | (unsigned)(clamp(v, 1, 16) - 1));
        if (!slices != !slices_of(pg, l))                /* on to a Slicer: its slice 1; off it: the pad's own note */
            l->note = slices ? 0u : EUC_SLICE1;
        break;
    default:
        l->note = (uint8_t)clamp(v, 0, 127);
        break;
    }
    if (l->hits > l->pulses)
        l->hits = l->pulses;
    if (l->rot >= l->pulses)
        l->rot = (uint8_t)(l->pulses - 1);
    if (!mel && l->accent > l->hits)
        l->accent = l->hits;
}

static uint32_t mix(uint32_t h, uint32_t v)
{
    h = (h ^ v) * 0x01000193u;
    return h ^ h >> 15;
}

static uint32_t look(const struct euc_page *pg, const struct euc_seq *s)
{
    uint32_t h = mix(mix(pg->mel | (uint32_t)pg->kmode << 8 | (uint32_t)pg->kroot << 16, pg->lane), pg->row | (uint32_t)pg->msg << 8);
    for (unsigned i = 0; i < EUC_LANES; i++)
        for (unsigned f = 0; f < 8; f++)
            h = mix(h, (uint32_t)get(&s->lane[i], f, pg->mel) | (uint32_t)(f ? 0 : slices_of(pg, &s->lane[i])) << 16);
    return h;
}

/* ---- the page ---- */

static unsigned ring_of(const struct euc_page *pg, unsigned lane)       /* 0 = outer: the picked lane, then lane order */
{
    return lane == pg->lane ? 0u : lane < pg->lane ? lane + 1u : lane;
}
static int radius(const struct euc_page *pg, unsigned lane) { return OUTER - 10 * (int)ring_of(pg, lane); }

static void pad_name(char *out, unsigned pad)
{
    struct ref ref = {0, (uint16_t)pad_id(pad), 0};
    char t[0x80];
    t[0] = 0;
    fw_cell_name(APP, &ref, t);
    char *p = t;
    for (int i = 0; i < 17 && *p; i++, p++)
        if (p[0] == '.' && (p[1] | 0x20) == 'w' && (p[2] | 0x20) == 'a')
            break;
    *p = 0;
    int n = 0;
    for (const char *q = t; *q && n < 8; q++)
        out[n++] = *q;
    out[n] = 0;
}

static void draw(struct euc_page *pg, const struct euc_seq *s, void *cv)
{
    char t[24];
    rect(0, 58, 320, PAGE_H, BLACK, cv);
    for (unsigned lane = 0; lane < EUC_LANES; lane++)             /* the rings: the others dim, the picked one white */
        if (lane != pg->lane)
            ring(CX, CY, radius(pg, lane), C_CELL, cv);
    ring(CX, CY, OUTER, C_TEXT, cv);
    for (unsigned lane = 0; lane < EUC_LANES; lane++) {
        const struct euc_lane *l = &s->lane[lane];
        int r = radius(pg, lane), n = l->pulses, m = 314 * r / n, dot = clamp(m / 100, 1, 3);
        for (int p = 0; p < n; p++) {
            int x, y;
            spot(r, (unsigned)p, (unsigned)n, &x, &y);
            if (euc_hit(l, p))
                disc(x, y, dot, lane_colour[lane], cv);
            else
                rect(x - dot / 2, y - dot / 2, dot, dot, C_DIM, cv);
        }
    }
    for (unsigned i = 0; i < EUC_LANES; i++) {                    /* the cubes */
        const struct euc_lane *l = &s->lane[i];
        int x = 4 + 79 * (int)i;
        rect(x, 158, 74, 29, i == pg->lane ? C_BLUE : C_BAR, cv);
        rect(x, 158, 5, 29, lane_colour[i], cv);
        char *p = num(t, i + 1u);
        *p++ = ' ';
        int slices = slices_of(pg, l);
        if (pg->mel && slices) {
            num(put(p, "SL "), (unsigned)slice_of(pg, l, slices));
        } else if (pg->mel) {                                     /* all on the Play Pad: the note instead of the pad's name */
            int pitch = pitch_of(pg, l), oct = pitch / 12 - 1;
            p = put(p, note_names[pitch % 12]);
            if (oct < 0)
                *p++ = '-';
            num(p, (unsigned)(oct < 0 ? -oct : oct));
        } else {
            pad_name(p, pad_of(l));
        }
        small(t, x + 8, 162, C_TEXT, cv);
        p = num(t, l->hits);
        *p++ = '/';
        num(p, l->pulses);
        small(t, x + 8, 174, C_TEXT, cv);
    }
    for (unsigned row = 0; row < 2; row++) {                      /* the value rows */
        const struct euc_lane *l = &s->lane[pg->lane];
        int y = row ? 216 : 190, lit = row == pg->row;
        if (lit)
            rect(0, y, 320, 24, C_BAR, cv);
        for (unsigned k = 0; k < 4; k++) {
            unsigned f = row * 4u + k;
            int cx = 40 + 80 * (int)k;
            int slices = slices_of(pg, l);
            const char *label = slices && f == F_NOTE ? "SLICE" : labels[pg->mel][f];
            small(label, cx - len(label) * 3, y, lit ? C_ORANGE : C_DIM, cv);
            int v = get(l, f, pg->mel);
            if (slices && f == F_NOTE && slice_of(pg, l, slices))
                num(t, (unsigned)slice_of(pg, l, slices));
            else if (slices && pg->mel && f == F_OCT)
                put(t, "-");
            else if (pg->mel && f == F_NOTE)
                put(t, note_names[pitch_of(pg, l) % 12]);
            else if (f == F_NOTE && !v)
                put(t, "PAD");
            else if (pg->mel && f == F_OCT && v)
                num(put(t, v < 0 ? "-" : "+"), (unsigned)(v < 0 ? -v : v));
            else
                num(t, (unsigned)v);
            if (lit && pg->msg)
                continue;
            big(t, cx - len(t) * 6, y + 8, lit ? C_TEXT : C_DIM, cv);
        }
        if (lit && pg->msg)                                       /* all 16 places taken: a value did not change */
            big("16 MAX", 160 - 36, y + 4, C_ORANGE, cv);
    }
}

/* the ticker, on the overlay: one marker on each lane's own ring, and the white bar of a cube whose pulse is a hit */
static void draw_now(const struct euc_page *pg, const struct euc_seq *s, void *cv)
{
    if (!pg->run || !pg->view[VIEW_MODE_LIST + W_HIDDEN] || !pg->view[VIEW_PAT_LIST + W_HIDDEN] || !pg->view[VIEW_MENU + W_HIDDEN])
        return;                                          /* stopped, or one of stock's lists or the "..." menu is over us */
    for (unsigned lane = 0; lane < EUC_LANES; lane++) {
        const struct euc_lane *l = &s->lane[lane];
        int n = l->pulses, x, y;
        int c = (int)((euc_pos(l, pg->k, s->k0, pg->dir, (uint32_t)s->seed + lane) % n + n) % n);
        spot(radius(pg, lane), (unsigned)c, (unsigned)n, &x, &y);
        int hit = euc_hit(l, c) != 0;
        if (hit && pg->fired_k == pg->k && !(pg->fired >> lane & 1))
            hit = 0;                                     /* a hit PROB skipped: the open circle */
        if (hit) {
            disc(x, y, 5, C_TEXT, cv);
            rect(4 + 79 * (int)lane, 158, 5, 29, C_TEXT, cv);
        } else {
            disc(x, y, 3, C_TEXT, cv);
            disc(x, y, 2, BLACK, cv);
        }
    }
}

/* ---- touch and knobs ---- */

static void light(struct euc_page *pg, unsigned row)
{
    pg->row = (uint8_t)row;
}

static void ep_down(uint8_t *w, const int32_t *pt)
{
    struct euc_page *pg = (struct euc_page *)(void *)w;
    int x = pt[0], yd = 240 - pt[1];
    if (x < 0 || x >= 320)
        return;
    if (yd >= 158 && yd < 188) {                         /* the cubes */
        int i = (x - 4) / 79;
        if (x >= 4 && (x - 4) % 79 < 74 && i < EUC_LANES)
            pg->lane = (uint8_t)i;
    } else if (yd >= 189 && yd < 215) {
        light(pg, 0);
    } else if (yd >= 215) {
        light(pg, 1);
    }
}

static void nothing(void) {}
static int yes(void) { return 1; }
static void ep_draw(uint8_t *w, uint8_t *dc);

#define STOCK(a) ((const void *)FN(a))
static const void *const ep_vtable[18] = {              /* drumpage2.c's dp_vtable: the same slots */
    (const void *)nothing, (const void *)ep_draw, (const void *)nothing, STOCK(0x080aebaa),
    (const void *)ep_down, (const void *)nothing, (const void *)nothing, (const void *)yes,
    STOCK(0x080a3714), STOCK(0x080a3316), STOCK(0x080aeb5e), STOCK(0x080a331a),
    STOCK(0x080aec04), STOCK(0x080a3320), (const void *)nothing, (const void *)nothing,
    (const void *)nothing, (const void *)nothing,
};

static void ep_draw(uint8_t *w, uint8_t *dc)
{
    struct euc_page *pg = (struct euc_page *)(void *)w;                  /* the widget is the page's first member */
    struct euc_state *st = (struct euc_state *)(void *)((uint8_t *)pg - EUC_PG_OFFSET + EUC_OFFSET);
    struct euc_seq *s = pg->seq < EUC_MAX_SEQS ? &st->seq[pg->seq] : &pg->blank;
    if (dc[0])
        draw(pg, s, *(void **)(void *)(dc + 4));
    if (dc[1])
        draw_now(pg, s, *(void **)(void *)(dc + 4));
}

static void redraw_all(void)
{
    uint8_t *g = GUI_PTR;
    if (g) {
        g[GUI_HOLDER + 0x38] = 1;
        g[GUI_HOLDER + 0x39] = 1;
    }
}

/* the page on or off: the view's children below the header row are hidden while it is up; the "..." button stays */
static void show(struct euc_page *pg, uint8_t *view, int on)
{
    uint8_t *me = (uint8_t *)pg->widget;
    unsigned bit = 0;
    if (on)
        pg->kids = 0;
    for (uint8_t *c = *(uint8_t **)(void *)(view + W_CHILD); c && bit < 32; c = *(uint8_t **)(void *)(c + W_NEXT)) {
        const int32_t *r = (const int32_t *)(void *)(c + 4);
        if (c == me || c == view + VIEW_PANEL)
            continue;
        if (on && !c[W_HIDDEN] && r[1] < PAGE_H) {
            pg->kids |= 1u << bit;
            strip_hide(c, 1);
        } else if (!on && pg->kids >> bit & 1) {
            strip_hide(c, 0);
        }
        bit++;
    }
    if (!on && pg->panel_hid)                                        /* the Event bar was up when the page came */
        strip_hide(view + VIEW_PANEL, 0);
    pg->panel_hid = 0;
    me[W_HIDDEN] = !on;
    pg->shown = (uint8_t)on;
    pg->sum = 0;
    redraw_all();
}

/* RESET (the "..." menu's first row, pianostrip2.c): the shown pattern's pulses count from here again */
void euclid_page_reset(uint8_t *mem)
{
    struct euc_state *st = block(mem);
    struct euc_page *pg = euc_pg(st);
    if (st->magic != EUC_MAGIC || !pg->shown)
        return;
    pg->reset++;
    struct euc_seq *s = euc_find(st, pg->key);
    if (s && pg->run)
        st->want[s - st->seq] = 1;                       /* playing: at the next bar (the player) */
    else if (s)
        s->k0 = 0;                                       /* stopped: from the start */
}

int euclid_page_up(uint8_t *mem)
{
    const struct euc_state *st = (const struct euc_state *)(mem + EUC_OFFSET);
    const struct euc_page *pg = (const struct euc_page *)(mem + EUC_PG_OFFSET);
    return st->magic == EUC_MAGIC && pg->shown;
}

int euclid_page_knob(uint8_t *mem, uint8_t *view, const uint16_t *msg)
{
    (void)view;
    if (msg[0] != MSG_KNOB || !euclid_page_up(mem))
        return 0;
    struct euc_state *st = block(mem);
    struct euc_page *pg = euc_pg(st);
    unsigned k = *(const uint32_t *)(const void *)(msg + 6);
    if (k > 3)
        return 1;
    int acc = pg->acc[k] + *(const int32_t *)(const void *)(msg + 8), n = acc / COUNTS;
    pg->acc[k] = (int16_t)(acc - n * COUNTS);
    if (n) {
        struct euc_seq *s = pg->seq < EUC_MAX_SEQS && st->seq[pg->seq].cell == pg->key ? &st->seq[pg->seq] : euc_find(st, pg->key);
        if (!s)
            s = euc_alloc(st, pg->key);
        if (s && s->mode != (pg->mel ? EUC_MODE_MEL : EUC_MODE_PADS))
            turn_over(s, pg->mel, pg->slices);                       /* new: the defaults are Euclid Pads' */
        if (!s) {                                        /* a pattern without an entry and no place left: nothing changes */
            pg->msg = 1;
            pg->msg_until = strip_now() + 1500u;
        } else {
            pg->seq = (uint8_t)(s - st->seq);
            edit(pg, &s->lane[pg->lane], pg->row * 4u + k, n);
        }
        pg->sum = 0;
    }
    return 1;
}

void gen_aside(uint8_t *mem, uint8_t *view);             /* genpage2.c */

int euclid_page_tick(uint8_t *mem, uint8_t *view)
{
    struct euc_state *st = block(mem);
    struct euc_page *pg = euc_pg(st);
    unsigned id = view[VIEW_SEQ], layer = 0;
    int want = 0, mel = 0;
    if (id >> 4 <= 3 && (id & 0xf) <= 4) {
        const uint8_t *a = cell_of(id | 0x100u, 0);
        int mode = fw_cell_param(a, P_MODE), flag = fw_cell_param(a, P_DRUM);
        mel = mode == 1 && flag == EUC_FLAG_MEL;
        want = mel || (!mode && flag == EUC_FLAG);
        layer = (unsigned)fw_cell_param(a, P_LAYER) & 3u;
    }
    if (!want && (st->magic != EUC_MAGIC || !pg->shown))
        return 0;
    if (st->magic != EUC_MAGIC)                          /* the first Euclid sequence since the start (or a load came first) */
        euc_start(st);
    if (pg->view != view) {
        uint8_t *me = (uint8_t *)pg->widget;
        fw_widget(me);
        pg->widget[0] = (uint32_t)ep_vtable;
        int32_t *r = (int32_t *)(void *)(me + 4);
        r[0] = r[1] = 0;
        r[2] = 320;
        r[3] = PAGE_H;
        me[W_HIDDEN] = 1;
        fw_add_child(view, me);                          /* the end of the list: under stock's lists */
        pg->view = view;
        pg->shown = 0;
    }
    /* a sequence that left Euclid gives its entry back, one a frame */
    pg->scan = (uint8_t)((pg->scan + 1u) % EUC_MAX_SEQS);
    unsigned c = st->seq[pg->scan].cell;
    if (c != EUC_FREE && !euc_still(c))
        st->seq[pg->scan].cell = EUC_FREE;
    if (!want && !pg->shown)
        return 0;
    unsigned key = EUC_KEY(layer, id >> 4, id & 0xfu);
    struct euc_seq *s = want ? euc_find(st, key) : 0;
    if (want && !pg->shown) {                            /* mode entry: this pattern gets its place (if one is left) */
        if (!s)
            s = euc_alloc(st, key);
        if (!s) {
            pg->msg = 1;
            pg->msg_until = strip_now() + 1500u;
        }
    }
    if (want) {
        pg->slices = mel ? (uint8_t)euc_slices((unsigned)fw_cell_param(cell_of(id | 0x100u, 0), P_PLAY_PAD) & 15u) : 0u;
        if (pg->blank.mode != (mel ? EUC_MODE_MEL : EUC_MODE_PADS))
            turn_over(&pg->blank, mel, pg->slices);
        pg->mel = (uint8_t)mel;
        if (mel) {
            pg->kmode = (uint8_t)song(P_KEYS_SCALE);
            pg->kroot = (uint8_t)((song(P_KEYROOT) + 9u) % 12u);
        }
    }
    if (s && s->mode != (mel ? EUC_MODE_MEL : EUC_MODE_PADS))
        turn_over(s, mel, pg->slices);
    if (want != pg->shown) {
        if (want)
            gen_aside(mem, view);                        /* GEN left open: the header comes back before we look at what is up */
        show(pg, view, want);
    }
    if (!want)
        return 0;
    {
        uint8_t i = s ? (uint8_t)(s - st->seq) : EUC_FREE;
        if (pg->seq != i || pg->key != (uint8_t)key) {
            pg->seq = i;
            pg->key = (uint8_t)key;
            pg->sum = 0;
        }
    }
    if (pg->msg && (int32_t)(strip_now() - pg->msg_until) >= 0) {
        pg->msg = 0;
        pg->sum = 0;
    }
    pg->code = 1u << 16 | (id >> 4) << 8 | (id & 0xfu) | layer << 24;
    if (!view[VIEW_PANEL + W_HIDDEN]) {                  /* the Event bar, left on: it would sit over the second value row */
        strip_hide(view + VIEW_PANEL, 1);
        pg->panel_hid = 1;
    }
    uint32_t sum = look(pg, s ? s : &pg->blank);
    if (sum != pg->sum) {
        pg->sum = sum;
        fw_unbind(view + VIEW_PANEL);
        ((uint8_t *)pg->widget)[W_DIRTY] = 1;
        if (!view[VIEW_MENU + W_HIDDEN])
            view[VIEW_MENU + W_DIRTY] = 1;               /* over the page again */
        redraw_all();
    }
    /* the ticker: where the transport is, while it moves */
    uint32_t now = strip_now(), beat = pg->beat;
    if (beat != pg->seen_beat) {
        pg->seen_beat = beat;
        pg->seen_ms = now;
    }
    int run = beat && now - pg->seen_ms < 200;
    if (run != pg->run || (run && pg->k != pg->now)) {
        uint8_t *g = GUI_PTR;
        pg->run = (uint8_t)run;
        pg->k = pg->now;
        ((uint8_t *)pg->widget)[W_DIRTY_OVER] = 1;
        if (g)
            g[GUI_HOLDER + 0x39] = 1;                    /* the overlay layer only */
    }
    return 1;
}
