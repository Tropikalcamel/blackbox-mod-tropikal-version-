/*
 * The Mixer's Solo and Cue pages, bank 2 (SEQ 0o, batch 4). See mix.h for the page cycle and memory.
 *
 * The Solo half is JOEBOX's solo.c Mixer code (3.1.S .. 3.1.o), moved here unchanged in behaviour so bank 1 keeps only
 * stand-ins (bank 1 had 9 bytes free at SEQ 0m.3). The Pads screen's MUTE / SOLO buttons stay in solo.c: they share
 * the same solo state, which lives in patch RAM and comes in by pointer.
 *
 * Cue: the Mute page again, with a third flag. A tap toggles the pad's bit in mix_state.cue; nothing is posted to the
 * app and no mute changes. The cells draw grey, the cued ones blue (palette indices, so themes colour them).
 * Audio: mix2_tap adds a cued pad's post-fader buffer into the cue bus with stock's own bus add (FUN_0804da6c: copy
 * into an empty bus, add otherwise); mix2_phones puts the bus into the phones' buffers while Phones Out is Cue and any
 * pad is cued, then
 * empties it for the next block. Cost: one buffer add per cued pad (~2 instructions a sample a channel) and one copy
 * of 2 x 128 floats a block while a pad is cued; nothing when none is.
 *
 * Out 4 (Phones Out = Out 4): a pad whose Output is Out 4 leaves Out 1 .. 3 at the same tap and goes into the Out 4 bus,
 * which the phones play; an FX return set to Out 4 goes there too (fxout.c's fxret_mix, through meter.c's mix_out4).
 * Out 4 is on the two Output lists ("Out4" on the pad's, "Out 4" on the FX returns') only while Phones Out is Out 4: block_end points the registry at our longer lists
 * then. The pad's own Output stays Out1; the mask of Out 4 pads is a setting of the project's global cell (mix.h).
 *
 * GUI task and audio task (marked). Every firmware call goes through an absolute address; nothing in the cave is
 * called.
 */
#include <stdint.h>

#include "mix.h"
#define STRIP_B2
#include "strip.h"

#define FN(addr) ((addr) | 1u)

typedef void (*fill_fn)(void *rect, int color, void *fb);
typedef void (*post_fn)(void *view, void *msg);
typedef void (*cell_set_fn)(void *cell, int unmuted);
typedef int (*hit_fn)(void *view, void *pt, uint8_t **cell);

#define fw_fill        ((fill_fn)FN(0x0808ea22))
#define fw_outline     ((fill_fn)FN(0x0808e994))
#define fw_post        ((post_fn)FN(0x080aed14))
#define fw_cell_set    ((cell_set_fn)FN(0x080a4f10))
#define fw_hit         ((hit_fn)FN(0x080b5e78))
typedef void (*set_screen_fn)(void *app, int screen, int a, int b);
#define fw_set_screen  ((set_screen_fn)FN(0x0809eaec))
typedef void (*bus_add_fn)(void *dst, const void *src);
#define fw_bus_add     ((bus_add_fn)FN(0x0804da6c))
typedef int (*setting_fn)(const void *store, unsigned param);
typedef void (*set_fn)(void *store, unsigned param, int value);
#define fw_setting     ((setting_fn)FN(0x08093e9c))
#define fw_set         ((set_fn)FN(0x08093ecc))
#define APP_FX         (0x24020088u + 0x2fc0u)  /* app: FX cell records, 0x18 each: row 0 delay, row 1 reverb (fxout.c) */

#define SCREEN_MIXER 0x2e
#define SCREEN_MUTE  0x2f
#define VIEW_MUTE    0x1e40      /* mixer view: mute-mode flag */
#define VIEW_CELLS   0x3ac       /* mixer view: first of 16 cells */
#define CELL_SIZE    0x1a0
#define CELL_HIDDEN  0x30
#define CELL_PAD     0x38        /* u16 pad id: bits 0-3 col, 4-7 row */
#define CELL_DIRTY   0x17c
#define CELL_STEREO  0x188       /* stock: 1 = the pad's Output is a stereo pair (its pan bar shown). JOEBOX read it as
                                    "has content": a pad on a mono out (Out1L ..) looked empty (0o.2 on the unit) */
#define CELL_NAME_TXT 0xa1       /* the name label's text (label + 0x70, text at + 0x31): "" = an empty pad */
#define CELL_UNMUTED 0x189
#define COLOR_SOLO_FILL 0x1c     /* palette: rgb(119,113,0) */
#define COLOR_SOLO_EDGE 0x14     /* palette: rgb(255,255,0) */
#define COLOR_CUE_OFF   9        /* palette: rgb(102,102,102), grey */
#define COLOR_CUE_ON    5        /* palette: rgb(9,215,245), blue */
#define DOT             4        /* the Mixer page's cue dot: 4 x 4 px */
#define COLOR_CUE_RING  1        /* palette: navy (Blue LCD rgb(29,47,158)), a 1 px ring round the dot */
#define COLOR_CUE_DOT   3        /* palette: white (Blue LCD rgb(223,232,255)); white dot + navy ring reads on
                                    the light-blue Mute cells and the blue Out 4 cell (Roi 2026-12-09, style C) */
#define DOT_X           56       /* from the cell's left: right edge on the meter's (meter.c: x + 57 .. 60) */
#define DOT_TOP         2        /* px below the cell's top edge (y goes up), clear of the meter (y + 15 .. 48) */
#define MSG_PAD_MUTE 0x44
#define MSG_TAG      0x080cfba4u
#define APP          ((uint8_t *)0x24020088u)
#define APP_PADS     0x8a88      /* app: pad records, [row * 0x78 + col * 0x18]; +0xd = muted (what msg 0x44 mirrors) */

struct pad_msg {
    uint16_t id, _r0;
    uint32_t tag;
    uint16_t pad, _r1;
    uint32_t unmuted;
    uint32_t a, b;
};

static uint8_t *cell_at(uint8_t *view, int i)
{
    return view + VIEW_CELLS + i * CELL_SIZE;
}

static int pad_ok(uint8_t *cell)
{
    return (*(uint16_t *)(cell + CELL_PAD) & 0xf) <= 3;
}

static int cell_index(uint8_t *view, uint8_t *cell)
{
    if (!view || cell < cell_at(view, 0) || cell > cell_at(view, 15))
        return -1;
    int off = cell - cell_at(view, 0);
    return off % CELL_SIZE ? -1 : off / CELL_SIZE;
}

static int cue_on(const struct mix_state *m)
{
    return m && m->magic == MIX_MAGIC;
}

/* the Outs page (below, after the Output lists) */
static void outs_enter(struct mix_state *m, uint8_t *view);
static void outs_fill(struct mix_state *m, uint8_t *view, uint8_t *rect, void *fb);
static void outs_unpan(const struct mix_state *m, uint8_t *view, void *canvas);
static void outs_tap(struct mix_state *m, uint8_t *view, uint8_t *cell);
static int cell_live(uint8_t *c);

/* ---- Solo (JOEBOX solo.c, unchanged behaviour) ---- */

/*
 * The solo set counts while every soloed pad is still unmuted. (3.1.d and earlier also required every other pad to be
 * muted; a pad that does not hold a mute, such as an empty one, then broke the set.)
 */
static int solo_valid(volatile struct solo_state *s, uint8_t *view)
{
    uint16_t mask = s->mask;
    if (!mask)
        return 0;
    for (int i = 0; i < 16; i++) {
        uint8_t *c = cell_at(view, i);
        if (pad_ok(c) && ((mask >> i) & 1) && !c[CELL_UNMUTED])
            return 0;
    }
    return 1;
}

/* A set with nothing muted outside it (by the app's own pad records) is left over from before a load: forget it. */
static void drop_stale(volatile struct solo_state *s)
{
    uint16_t mask = s->mask;
    if (!mask || mask == 0xffff)
        return;
    for (int i = 0; i < 16; i++)
        if (!((mask >> i) & 1) && APP[APP_PADS + (i >> 2) * 0x78 + (i & 3) * 0x18 + 0xd])
            return;
    s->mask = 0;
}

static void mark_dirty(uint8_t *view)
{
    for (int i = 0; i < 16; i++)
        cell_at(view, i)[CELL_DIRTY] = 1;
}

static void apply(volatile struct solo_state *s, uint8_t *view)
{
    uint16_t mask = s->mask, saved = s->saved;
    for (int i = 0; i < 16; i++) {
        uint8_t *c = cell_at(view, i);
        if (!pad_ok(c))
            continue;
        int want = mask ? (mask >> i) & 1 : !((saved >> i) & 1);
        if (mask && c[CELL_UNMUTED] == want)
            continue;
        struct pad_msg msg = {MSG_PAD_MUTE, 0, MSG_TAG, *(uint16_t *)(c + CELL_PAD), 0, (uint32_t)want, 0, 0};
        fw_post(view, &msg);
        fw_cell_set(c, want);
    }
    mark_dirty(view);
}

static void solo_toggle(volatile struct solo_state *s, uint8_t *view, uint8_t *cell)
{
    int i = cell_index(view, cell);
    if (i < 0 || !pad_ok(cell))
        return;
    if (!s->mask) {
        uint16_t saved = 0;
        for (int j = 0; j < 16; j++)
            if (!cell_at(view, j)[CELL_UNMUTED])
                saved |= 1u << j;
        s->saved = saved;
    }
    s->mask ^= 1u << i;
    apply(s, view);
}

/* ---- Cue ---- */

static void cue_toggle(struct mix_state *m, uint8_t *view, uint8_t *cell)
{
    int i = cell_index(view, cell);
    if (i < 0 || !pad_ok(cell))
        return;
    m->cue ^= (uint16_t)(1u << i);
    mark_dirty(view);
}

/* ---- what solo.c's stand-ins call ---- */

/* The Mixer's pages, in the strip's order (Roi, 2026-12-04): Mixer (screen 0x2e), then Solo, Mute, Outs and Cue, all
   stock's mute mode (screen 0x2f) told apart by our flags. While a solo set is alive Mute comes up as Solo (solo.c's
   rule: the mutes cannot be edited by hand under a solo), so MIX goes Mixer -> Solo -> Outs -> Cue -> Mixer then.
   Without the mix state (no SDRAM block) there is no Outs and no Cue page. */
enum { PG_MIXER, PG_SOLO, PG_MUTE, PG_OUTS, PG_CUE, PG_N };

static int page_now(volatile struct solo_state *s, const struct mix_state *m, const uint8_t *view)
{
    if (!view || !view[VIEW_MUTE])
        return PG_MIXER;
    if (cue_on(m) && m->cue_active)
        return PG_CUE;
    if (cue_on(m) && m->outs_active)
        return PG_OUTS;
    return s->active ? PG_SOLO : PG_MUTE;
}

/* what a page asked for becomes: the solo rule, and no Outs / Cue without the mix state */
static int page_fix(volatile struct solo_state *s, const struct mix_state *m, int p)
{
    if ((p == PG_OUTS || p == PG_CUE) && !cue_on(m))
        p = PG_N;
    if (p == PG_MUTE && s->mask)
        p = PG_SOLO;
    return p >= PG_N ? PG_MIXER : p;
}

/* ask for a page: taken by the next set-mode (mix2_set_mode); the screen it is on */
static int page_ask(volatile struct solo_state *s, struct mix_state *m, int p)
{
    s->pending = p == PG_SOLO;
    if (cue_on(m))
        m->want = (uint8_t)(p + 1);
    return p == PG_MIXER ? SCREEN_MIXER : SCREEN_MUTE;
}

/* MIX pressed: the next page to the right, after Cue the Mixer. From another screen: the Mixer. */
int mix2_next_screen(volatile struct solo_state *s, struct mix_state *m, int cur)
{
    if (cur != SCREEN_MIXER && cur != SCREEN_MUTE)
        return SCREEN_MIXER;
    int p = cur == SCREEN_MIXER ? PG_MIXER : page_now(s, m, s->view);
    int next = page_fix(s, m, p + 1);
    if (next == p)                                   /* Solo -> Mute under a solo set: on to Outs */
        next = page_fix(s, m, p + 2);
    return page_ask(s, m, next);
}

static void bus_init(struct mix_bus *b, float *l, float *r)
{
    b->n0 = MIX_FRAMES;
    b->n = 0;
    b->l = l;
    b->r = r;
    b->silent = 1;
    b->stereo = 0;
}

/* The block is allocated again every boot and not zeroed. Both tasks may get here first (the Mixer's first show, the
   first audio block): they write the same values, and the magic goes last. */
static void mix_init(struct mix_state *m)
{
    if (m->magic == MIX_MAGIC)
        return;
    m->cue = 0;
    m->cue_active = 0;
    m->cue_pending = 0;
    m->own = 0;
    m->phones = PHONES_MASTER;
    m->phones_seen = 0xff;
    m->cue_live = 0;
    m->out4_live = 0;
    bus_init(&m->cue_bus, m->cue_l, m->cue_r);
    bus_init(&m->out4_bus, m->out4_l, m->out4_r);
    m->pad_orig = 0;
    m->fx_orig = 0;
    __asm__ volatile("dmb" ::: "memory");           /* the audio task acts on the magic: everything else first */
    m->magic = MIX_MAGIC;
}

/* After stock's set-mode, on every mixer (re)show: which page the mute-mode screen is. A re-show keeps the page. */
void mix2_set_mode(volatile struct solo_state *s, struct mix_state *m, uint8_t *view, int mute_mode)
{
    s->view = view;
    drop_stale(s);
    if (m)
        mix_init(m);
    int p;
    if (!mute_mode)
        p = PG_MIXER;
    else if (cue_on(m) && m->want)
        p = m->want - 1;
    else if (s->pending)
        p = PG_SOLO;
    else
        p = page_now(s, m, view);                    /* view[VIEW_MUTE] is set by now: the flags of before */
    p = mute_mode ? page_fix(s, m, p) : PG_MIXER;
    if (mute_mode && p == PG_MIXER)
        p = s->mask ? PG_SOLO : PG_MUTE;             /* stock is in mute mode: one of its pages */
    s->active = p == PG_SOLO;
    s->pending = 0;
    if (cue_on(m)) {
        if (p == PG_OUTS && !m->outs_active)
            outs_enter(m, view);
        m->cue_active = p == PG_CUE;
        m->outs_active = p == PG_OUTS;
        m->cue_pending = 0;
        m->want = 0;
    }
    mark_dirty(view);
}

/* In place of the green / red fill of a mixer cell in mute mode. rect = cell + 4. */
void mix2_fill(volatile struct solo_state *s, struct mix_state *m, uint8_t *rect, int color, void *fb)
{
    uint8_t *view = s->view;
    if (cue_on(m) && m->outs_active && view && view[VIEW_MUTE]) {
        outs_fill(m, view, rect, fb);
        return;
    }
    if (cue_on(m) && m->cue_active) {
        int i = cell_index(view, rect - 4);
        if (i >= 0)
            color = (m->cue >> i) & 1 ? COLOR_CUE_ON : COLOR_CUE_OFF;
        fw_fill(rect, color, fb);
        return;
    }
    int i = s->active ? cell_index(view, rect - 4) : -1;
    if (i >= 0 && solo_valid(s, view) && ((s->mask >> i) & 1))
        color = COLOR_SOLO_FILL;
    fw_fill(rect, color, fb);
    if (i >= 0) {
        int *r = (int *)rect;
        int inner[4] = {r[0] + 1, r[1] + 1, r[2] - 2, r[3] - 2};
        fw_outline(rect, COLOR_SOLO_EDGE, fb);
        fw_outline(inner, COLOR_SOLO_EDGE, fb);
    }
}

int mix2_touch_down(volatile struct solo_state *s, struct mix_state *m, uint8_t *view, void *pt)
{
    if (!view[VIEW_MUTE])
        return 0;
    if (cue_on(m) && m->outs_active) {
        uint8_t *cell = 0;
        if (fw_hit(view, pt, &cell) && cell)
            outs_tap(m, view, cell);
        return 1;
    }
    int cue = cue_on(m) && m->cue_active;
    if (!cue && !s->active)
        return 0;
    uint8_t *cell = 0;
    if (fw_hit(view, pt, &cell) && cell) {
        if (cue)
            cue_toggle(m, view, cell);
        else
            solo_toggle(s, view, cell);
    }
    return 1;
}

int mix2_touch_move(volatile struct solo_state *s, struct mix_state *m, uint8_t *view)
{
    return view[VIEW_MUTE] && (s->active || (cue_on(m) && (m->cue_active || m->outs_active)));
}

/* The Mixer, Mute and Solo pages (Roi, 2026-12-04): a blue dot in the top-right corner of each cued pad's cell. Not on
   the Cue page, whose cells are blue already. Drawn after stock's draw on every pass, so it sits on the cells' fills. */
void mix2_dots(const struct mix_state *m, uint8_t *view, void *canvas)
{
    if (cue_on(m) && m->outs_active && view[VIEW_MUTE])
        outs_unpan(m, view, canvas);
    if (!cue_on(m) || !m->cue || m->cue_active)
        return;
    for (int i = 0; i < 16; i++) {
        uint8_t *c = cell_at(view, i);
        if (!((m->cue >> i) & 1) || !cell_live(c))
            continue;
        const int32_t *r = (const int32_t *)(c + 4);
        int32_t dot[4] = {r[0] + DOT_X, r[1] + r[3] - DOT_TOP - DOT, DOT, DOT};
        int32_t ring[4] = {dot[0] - 1, dot[1] - 1, DOT + 2, DOT + 2};
        fw_outline(ring, COLOR_CUE_RING, canvas);        /* navy ring first, the white dot over it */
        fw_fill(dot, COLOR_CUE_DOT, canvas);
    }
}

/* ---- audio task ---- */

/* A pad's post-fader mix on its way into its output bus. pad + 0x18: col | row << 8 | bank << 16. Returns the bus
   stock adds it to: its own, or 0 for an Out 4 pad (it goes to the Out 4 bus only). */
uint8_t *mix2_tap(struct mix_state *m, const uint8_t *pad, uint8_t *bus, const struct mix_bus *buf)
{
    uint16_t own = m->own;
    if (m->magic != MIX_MAGIC || !own || !pad || !buf)
        return bus;
    uint32_t id = *(const uint32_t *)(pad + 0x18);
    uint32_t col = id & 0xffu, row = (id >> 8) & 0xffu;
    if (col > 3 || row > 3 || (id >> 16) != 0)
        return bus;
    uint16_t bit = (uint16_t)(1u << (row * 4u + col));
    int n = buf->n ? buf->n : buf->n0;
    int ok = !buf->silent && n > 0 && n <= MIX_FRAMES;
    if (m->out4_live & bit) {
        if (ok)
            fw_bus_add(&m->out4_bus, buf);
        return 0;                                    /* not on Out 1 .. 3 */
    }
    if ((m->cue_live & bit) && ok)
        fw_bus_add(&m->cue_bus, buf);
    return bus;
}

/* the registry entry of a list parameter (FUN_0808c0a8: 28 bytes an id at *0x2401f4fc; names + 8, count + 0xc) */
#define REGISTRY   (*(uint8_t *volatile *)0x2401f4fcu)
#define OUT4_NAME  "Out4"                        /* the pad list and the Outs page: stock's Out1, Out2 ... */
#define OUT4_FX    "Out 4"                       /* the FX returns' list: fxout.c's Out 1, Out 2, Out 3 */

static void list_switch(const char **mine, const char *const **orig, uint32_t *count, unsigned id, unsigned n,
                        const char *last, int on)
{
    uint8_t *t = REGISTRY;
    if (!t)
        return;
    uint8_t *e = t + id * 28u;
    const char *const *volatile *names = (const char *const *volatile *)(e + 8);
    volatile uint32_t *cnt = (volatile uint32_t *)(e + 0xc);
    if (on) {
        if (*orig)
            return;                                  /* already ours */
        if (*names == 0 || *cnt != n)
            return;                                  /* not the list we know: leave it */
        for (unsigned i = 0; i < n; i++)
            mine[i] = (*names)[i];
        mine[n] = last;
        *orig = *names;
        *count = n;
        *names = mine;
        __asm__ volatile("dmb" ::: "memory");       /* a reader that sees n + 1 also sees our names */
        *cnt = n + 1u;
    } else if (*orig) {
        *cnt = *count;
        __asm__ volatile("dmb" ::: "memory");
        *names = *orig;
        *orig = 0;
    }
}

/* Phones Out changed (not at boot): no pad and no FX return stays on Out 4 (Roi, 2026-12-04) */
static void out4_clear(void)
{
    fw_set(MIX_CELL, MIX_PARAM_OUT4, 0);
    for (unsigned k = 0; k < 2; k++) {               /* the delay's and the reverb's cell (fxout.c) */
        void *cell = (void *)(APP_FX + k * 0x18u);
        if (fw_setting(cell, P_FX_DEST) == FX_DEST_OUT4)
            fw_set(cell, P_FX_DEST, 0);
    }
}

/* The block is over: what the next one does. Phones Out and the mask are read once a block, so a change takes effect
   from the next block (128 frames, 2.7 ms). */
static void block_end(struct mix_state *m)
{
    int ph = fw_setting(MIX_SETTINGS, MIX_PARAM_PHONES);
    if (ph != m->phones_seen) {
        int on = ph == PHONES_OUT4;
        list_switch(m->pad_names, &m->pad_orig, &m->pad_count, P_OUTBUS, OUTBUS_OUT4, OUT4_NAME, on);
        list_switch(m->fx_names, &m->fx_orig, &m->fx_count, P_FX_DEST, FX_DEST_OUT4, OUT4_FX, on);
        if (m->phones_seen != 0xff)
            out4_clear();
        m->phones_seen = (uint8_t)ph;
    }
    uint16_t cue = ph == PHONES_CUE ? m->cue : 0;
    uint16_t o4 = ph == PHONES_OUT4 ? (uint16_t)fw_setting(MIX_CELL, MIX_PARAM_OUT4) : 0;
    m->cue_live = cue;
    m->out4_live = o4;
    m->own = cue | o4;
    m->phones = (uint8_t)ph;
}

static void bus_empty(struct mix_bus *b)
{
    b->n = 0;
    b->silent = 1;
    b->stereo = 0;
}

/* The phones' left (right = 0) or right buffer, just before stock's Headphone gain.
   Phones Out = Cue: while any pad is cued, only the cue bus (silence while the cued pads are silent); none cued, stock.
   Phones Out = Out 4: only the Out 4 bus (the Out 4 pads and FX returns; silence with none: Roi, 2026-12-04).
   Master: stock's mix as it is. */
void mix2_phones(struct mix_state *m, float *out, int n, int right)
{
    mix_init(m);
    struct mix_bus *b = m->phones == PHONES_OUT4 ? &m->out4_bus : m->cue_live ? &m->cue_bus : 0;
    if (b && out && n > 0) {
        const float *src = b->silent || b->n != n ? 0 : right && b->stereo ? b->r : b->l;
        for (int i = 0; i < n; i++)
            out[i] = src ? src[i] : 0.0f;
    }
    if (right) {                                    /* the block is over: empty both for the next one */
        bus_empty(&m->cue_bus);
        bus_empty(&m->out4_bus);
        block_end(m);
    }
}

/* ---- GUI task: a pad's Output list (chopmode.c's hooks) ---- */

static int pad_bit(const void *ref)                  /* the app's cell ref -> the pad's bit, 0 = not a pad */
{
    uint16_t id = *(const uint16_t *)((const uint8_t *)ref + 4);
    unsigned row = (id >> 4) & 0xfu, col = id & 0xfu;
    return row < 4 && col < 4 ? 1 << (row * 4 + col) : 0;
}

/* the app's set handler (msg 0x6e), Output: position 9 = Out 4 -> stock gets Out1, the mask gets the pad */
int mix2_out_set(const void *ref, int value)
{
    int bit = pad_bit(ref);
    if (!bit)
        return value;
    int on = value == OUTBUS_OUT4 && fw_setting(MIX_SETTINGS, MIX_PARAM_PHONES) == PHONES_OUT4;
    unsigned mask = (unsigned)fw_setting(MIX_CELL, MIX_PARAM_OUT4);
    mask = on ? mask | (unsigned)bit : mask & ~(unsigned)bit;
    fw_set(MIX_CELL, MIX_PARAM_OUT4, (int)(mask & 0xffffu));
    return value >= OUTBUS_OUT4 ? 0 : value;
}

/* the pad view's page builder: an Out 4 pad's Output row shows Out 4 (rows: u32 count, then 12 bytes: id @+0,
   value @+8; FUN_080a5038) */
void mix2_pages(const void *ref, uint32_t *list)
{
    int bit = pad_bit(ref);
    if (!bit || fw_setting(MIX_SETTINGS, MIX_PARAM_PHONES) != PHONES_OUT4
        || !(fw_setting(MIX_CELL, MIX_PARAM_OUT4) & bit))
        return;
    uint32_t n = list[0];
    for (uint32_t i = 0; i < n && i < 47; i++) {
        uint8_t *e = (uint8_t *)(list + 1) + i * 12u;
        if (*(uint16_t *)e == P_OUTBUS)
            *(int32_t *)(e + 8) = OUTBUS_OUT4;
    }
}

/* ---- GUI task: the strip under the Mixer (Solo | Mute | Outs | Cue; Roi, 2026-12-04) ---- */

/* A Mixer cell (stock, 63 x 54, rows at y 1, 56, 111, 166; y goes up) and the four widgets in it, by the offset of
   their rects: its background, the name, the level, a third label. Shortened to 46 high, rows at y 33 + 47 k, so the
   strip (y 0 .. 32) fits under them. The widgets keep stock's offsets from the cell's bottom (pan bar 1 .. 10,
   level 11 .. 27), but the name drops 2 (29 .. 45 -> 27 .. 43): at stock's its letters (rows 31 .. 44) touched the
   cell's top edge and the outlines; now 29 .. 42, two rows clear of the level's letters (13 .. 26) and of the top
   (Roi, 2026-12-09). Only the full-height ones (the background) are shortened. */
#define CELL_H_STOCK 54
#define CELL_H_STRIP 46
#define ROW_PITCH    47
#define ROW_BASE     (STRIP_H + 1)
static const uint16_t cell_kids[4] = {0x40, 0x74, 0xcc, 0x124};
static const int8_t cell_drop[4] = {0, 2, 0, 0};      /* the name label, down 2 */

static void shorten(uint8_t *view)
{
    for (unsigned i = 0; i < 16; i++) {
        uint8_t *c = view + VIEW_CELLS + i * CELL_SIZE;
        int32_t *r = (int32_t *)(c + 4);
        if (r[3] != CELL_H_STOCK)
            continue;                                /* already, or not the cell we know */
        int32_t y = ROW_BASE + (int32_t)(i / 4) * ROW_PITCH;
        for (unsigned k = 0; k < 4; k++) {
            int32_t *kr = (int32_t *)(c + cell_kids[k]);
            kr[1] = y + (kr[1] - r[1]) - cell_drop[k];
            if (kr[3] == CELL_H_STOCK)
                kr[3] = CELL_H_STRIP;
        }
        r[1] = y;
        r[3] = CELL_H_STRIP;
        c[W_DIRTY] = 1;
    }
}

static const char *const strip_names[4] = {"Solo", "Mute", "Outs", "Cue"};
static const uint8_t strip_page[4] = {PG_SOLO, PG_MUTE, PG_OUTS, PG_CUE};
#define LIT_NONE 4

/* ---- the Outs page: each cell's level label shows its pad's Output; a tap steps it, knob 4 steps the selected one ---- */

typedef int (*param_get_fn)(uint8_t *app, const void *ctx, unsigned param, unsigned *out);
typedef int (*text_fn)(void *label, const char *s);
typedef int (*note_fn)(uint8_t *view, const void *msg);
#define fw_param_get  ((param_get_fn)FN(0x08099504))
#define fw_text       ((text_fn)FN(0x080c3b98))     /* a label's text, copied; nonzero = it changed (cell FUN_080a4d8a) */
#define fw_mix_note   ((note_fn)FN(0x080b5c70))     /* the Mixer's notifications (vtable slot 13, stock's) */
#define CELL_LEVEL    0xc8                          /* the cell's level label (its rect at + 0xcc) */
#define VIEW_SEL      0x1e08                        /* stock's selected pad id (msg 0x63), disassembly only */
#define MSG_SELECT    0x63                          /* select a pad: cell + 8 (stock's Mixer, 0x080b5a62) */
#define MSG_EDIT      0x6e                          /* a setting to the app: cell + 8, param + 0xc, value + 0x10 */
#define MSG_REFRESH   0x67                          /* the Mixer reads its pads again (names, levels) */
#define MSG_PRESS     1
#define MSG_RELEASE   2
#define MSG_KNOB      0x32
#define KNOB_1        0                             /* stock's index 0: the level on the Mixer (0x080b5e0e) */
#define KNOB_4        2                             /* stock's index 2, top-right: the level too (0x080b5e26) */
#define COUNTS        400                           /* a knob's counts a step: keystrip2.c's feel */

/* the step order (Roi, 2026-12-04): Out1, Out2, Out3, Out 4 (while Phones Out is Out 4), then the mono halves */
static const uint8_t out_order[10] = {0, 1, 2, OUTBUS_OUT4, 3, 4, 5, 6, 7, 8};

static int out4_on(void)
{
    return fw_setting(MIX_SETTINGS, MIX_PARAM_PHONES) == PHONES_OUT4;
}

/* the pad as the app's 0x6e takes it (ref + 4, FUN_080a1718 copies msg + 8): row << 4 | col, as the Mixer's mute
   posts it. 0x100 | row << 4 | col is the pad's sequence (keystrip2.c, seqpage2.c): 0o.1 set the sequence's Output,
   so a tap on the Outs page changed nothing on the pad (Roi, 2026-12-09). */
static unsigned cell_id(const uint8_t *cell)
{
    return *(const uint16_t *)(cell + CELL_PAD) & 0xffu;
}

/* a pad's Output as the list shows it: stock's 0 .. 8, or 9 = Out 4 (the mask, while Phones Out is Out 4) */
static unsigned out_get(const uint8_t *cell)
{
    uint32_t ctx[2] = {0, cell_id(cell)};
    unsigned v = 0, id = *(const uint16_t *)(cell + CELL_PAD);
    unsigned bit = 1u << (((id >> 4) & 3u) * 4u + (id & 3u));
    if (out4_on() && (fw_setting(MIX_CELL, MIX_PARAM_OUT4) & bit))
        return OUTBUS_OUT4;
    fw_param_get(APP, ctx, P_OUTBUS, &v);
    return v < OUTBUS_OUT4 ? v : 0;
}

/* set it as the pad page's list does (0x6e, through chop_set_b2 -> mix2_out_set for Out 4) */
static void out_set(uint8_t *view, const uint8_t *cell, unsigned v)
{
    uint32_t msg[6] = {MSG_EDIT, MSG_TAG, cell_id(cell), P_OUTBUS, v, 0};
    fw_post(view, msg);
}

static int out_pos(unsigned v)
{
    for (int k = 0; k < 10; k++)
        if (out_order[k] == v)
            return k;
    return 0;
}

/* steps along the order: wrap = a tap (round and round), else the knob (stops at the ends) */
static void out_step(uint8_t *view, uint8_t *cell, int steps, int wrap)
{
    int on = out4_on(), k = out_pos(out_get(cell)), was = k;
    while (steps) {
        int d = steps > 0 ? 1 : -1, n = k + d;
        if (n < 0 || n > 9) {
            if (!wrap)
                break;
            n = n < 0 ? 9 : 0;
        }
        k = n;
        if (out_order[k] == OUTBUS_OUT4 && !on)
            continue;                                /* not on the list now: skipped, not counted */
        steps -= d;
    }
    if (k != was)
        out_set(view, cell, out_order[k]);
}

static const char *out_name(unsigned v)
{
    if (v == OUTBUS_OUT4)
        return OUT4_NAME;
    uint8_t *t = REGISTRY;
    const char *const *names = t ? *(const char *const *const *)(t + P_OUTBUS * 28u + 8) : 0;
    return names && names[v] ? names[v] : "";
}

/* a pad shown and loaded: any Output (0o.2 tested + 0x188, which stock sets only for a stereo Output) */
static int cell_live(uint8_t *c)
{
    return !c[CELL_HIDDEN] && pad_ok(c) && c[CELL_NAME_TXT];
}

/* the selected pad, as the Mixer page has it: stock's own selection (view + 0x1e08, set by the app's 0x63) */
static void outs_follow(struct mix_state *m, uint8_t *view)
{
    unsigned sel = *(const uint16_t *)(view + VIEW_SEL) & 0xffu;
    m->outs_sel = 0xff;
    for (int i = 0; i < 16; i++)
        if ((*(const uint16_t *)(cell_at(view, i) + CELL_PAD) & 0xffu) == sel)
            m->outs_sel = (uint8_t)i;
}

static void outs_enter(struct mix_state *m, uint8_t *view)
{
    outs_follow(m, view);
    m->outs_acc = 0;
}

/* in place of the mute fill: grey, an Out 4 pad blue (the phones' colour, as Cue), the selected one outlined */
static void outs_fill(struct mix_state *m, uint8_t *view, uint8_t *rect, void *fb)
{
    uint8_t *c = rect - 4;
    int i = cell_index(view, c);
    int o4 = i >= 0 && cell_live(c) && out_get(c) == OUTBUS_OUT4;
    fw_fill(rect, o4 ? COLOR_CUE_ON : COLOR_CUE_OFF, fb);
    if (i >= 0 && i == m->outs_sel) {
        int *r = (int *)rect;
        int inner[4] = {r[0] + 1, r[1] + 1, r[2] - 2, r[3] - 2};
        fw_outline(rect, COLOR_SOLO_EDGE, fb);
        fw_outline(inner, COLOR_SOLO_EDGE, fb);
    }
}

/* The Outs page routes, it sets no level: stock's view draw puts each pad's pan bar in the cell's bottom 11 rows (y + 0
   .. 10; disassembly and emulator, not in the cell's own widgets), after our fill. Painted over with the cell's Outs
   colour on every pass, the selected pad's outline drawn again (Roi, 2026-12-09). */
#define PAN_ROWS 11

static void outs_unpan(const struct mix_state *m, uint8_t *view, void *canvas)
{
    for (int i = 0; i < 16; i++) {
        uint8_t *c = cell_at(view, i);
        if (c[CELL_HIDDEN])
            continue;
        int *r = (int *)(c + 4);
        int band[4] = {r[0], r[1], r[2], PAN_ROWS};
        int o4 = cell_live(c) && out_get(c) == OUTBUS_OUT4;
        fw_fill(band, o4 ? COLOR_CUE_ON : COLOR_CUE_OFF, canvas);
        if (i == m->outs_sel) {
            int inner[4] = {r[0] + 1, r[1] + 1, r[2] - 2, r[3] - 2};
            fw_outline(r, COLOR_SOLO_EDGE, canvas);
            fw_outline(inner, COLOR_SOLO_EDGE, canvas);
        }
    }
}

/* a tap selects the pad as on the Mixer page (stock's cell press: 0x63 with the pad to the app, which sends it back to
   every view; 0x080b5a60). The knobs then step its Output (Roi, 2026-12-09: 0o.2 stepped it on the tap). */
static void outs_tap(struct mix_state *m, uint8_t *view, uint8_t *cell)
{
    int i = cell_index(view, cell);
    if (i < 0 || !cell_live(cell))
        return;
    uint32_t msg[6] = {MSG_SELECT, MSG_TAG, cell_id(cell), 0, 0, 0};
    fw_post(view, msg);
    m->outs_sel = (uint8_t)i;                        /* at once; the app's 0x63 confirms it */
    m->outs_acc = 0;
    mark_dirty(view);
}

/* each tick while Outs is up: the level labels say the Output (stock writes its level there again on a change:
   written back here the next tick); after Outs, stock reads its pads again */
static void outs_labels(struct mix_state *m, uint8_t *view)
{
    if (m->outs_active && view[VIEW_MUTE]) {
        unsigned was = m->outs_sel;
        outs_follow(m, view);
        if (m->outs_sel != was) {
            m->outs_acc = 0;
            mark_dirty(view);
        }
        for (int i = 0; i < 16; i++) {
            uint8_t *c = cell_at(view, i);
            if (cell_live(c) && fw_text(c + CELL_LEVEL, out_name(out_get(c))))
                c[CELL_DIRTY] = 1;
        }
        m->outs_shown = 1;
    } else if (m->outs_shown) {
        uint32_t msg[6] = {MSG_REFRESH, MSG_TAG, 0, 0, 0, 0};
        fw_mix_note(view, msg);
        m->outs_shown = 0;
        mark_dirty(view);
    }
}

void mix2_tick(volatile struct solo_state *s, struct mix_state *m, uint8_t *view)
{
    mix_init(m);
    strip_btn *btn = (strip_btn *)m->btn;
    if (m->ui_view != view) {
        strip_buttons(view, btn, 4, MIX_STRIP_ID, strip_names);
        strip_place(btn, 4, 0, 0);
        for (int k = 0; k < 4; k++)
            strip_front(view, btn[k]);               /* appended they draw first: stock's side panels covered their ends */
        shorten(view);
        m->ui_view = view;
        m->lit = 0xff;
    }
    int p = page_now(s, m, view), lit = LIT_NONE;
    for (int k = 0; k < 4; k++)
        if (strip_page[k] == p)
            lit = k;
    if (lit != m->lit) {
        for (int k = 0; k < 4; k++)
            strip_pressed(btn[k], k == lit);
        m->lit = (uint8_t)lit;
    }
    outs_labels(m, view);
}

/* the strip's buttons (stock's: a press posts type 1, a release type 2, the id at msg + 0xc): a press goes to its page,
   the lit one's back to the Mixer. Mute-mode page to mute-mode page stays on screen 0x2f: set here, as a re-show would. */
int mix2_msg(volatile struct solo_state *s, struct mix_state *m, uint8_t *view, const uint16_t *msg)
{
    if (!cue_on(m) || m->ui_view != view || (msg[0] != MSG_PRESS && msg[0] != MSG_RELEASE))
        return 0;
    unsigned k = (unsigned)msg[6] - MIX_STRIP_ID;
    if (k > 3)
        return 0;
    if (msg[0] == MSG_RELEASE)
        return 1;
    int p = page_now(s, m, view), want = strip_page[k];
    if (page_fix(s, m, want) == p)
        want = PG_MIXER;                             /* the lit button (Mute under a solo set is Solo's) */
    int screen = page_ask(s, m, want);
    if (screen == SCREEN_MUTE && view[VIEW_MUTE]) {
        mix2_set_mode(s, m, view, 1);
    } else {
        fw_set_screen(APP, screen, 0, 0);
    }
    return 1;
}

/* knobs 1 and 4 on the Outs page (the Mixer's level knobs): the selected pad's Output, a step every COUNTS, stopping
   at the ends. The pan knobs (index 1, 3): stock's. */
int mix2_note(volatile struct solo_state *s, struct mix_state *m, uint8_t *view, const uint16_t *msg)
{
    (void)s;
    int k = (int16_t)msg[6];
    if (!cue_on(m) || !m->outs_active || !view[VIEW_MUTE] || msg[0] != MSG_KNOB || (k != KNOB_1 && k != KNOB_4))
        return 0;
    if (m->outs_sel > 15)
        return 1;
    uint8_t *c = cell_at(view, m->outs_sel);
    if (!cell_live(c))
        return 1;
    int acc = m->outs_acc + (int16_t)msg[8], steps = acc / COUNTS;
    m->outs_acc = (int16_t)(acc - steps * COUNTS);
    if (steps) {
        out_step(view, c, steps, 0);
        mark_dirty(view);
    }
    return 1;
}
