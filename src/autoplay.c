/*
 * The automation player (AUT 1b). Bank 2. See auto.h for the model and /mnt/project-files/automation/ for the plan.
 *
 * Two halves, because the setting queue's only consumer is the audio task itself, inside fw_process
 * (TRACE-cc-out-and-tick.md): a burst of posts from inside the note player would wait for a drain that has not
 * happened yet. So
 *   auto_sample      runs from seqmod_ratchet_tick, at the note player's entry, once a block for each sequence that
 *                    plays. It only writes down WHERE that sequence is: step and the fraction of the step, worked
 *                    out from the window in ticks exactly as gen_tick does it (TRACE-player-placement.md).
 *   auto_play_tick   runs from duck_block, before fw_process, and does the writing: pad settings through the engine's
 *                    own message handler, macros where macro_feed writes. At most AUTO_POSTS_PER_BLOCK posts a block,
 *                    round robin over the rows.
 *   auto_cc_flush    runs from duck_block after fw_process, beside macro_cc_flush_b2: the MIDI CC rows.
 * The cost is one audio block of lag, well under a millisecond, and no field read from disassembly alone.
 *
 * Roi picked this split on 2026-12-31 (option B of three).
 */
#include <stdint.h>
#include "auto.h"
#include "seqmod.h"
#include "macro.h"

#pragma GCC optimize("Os")

#define FN(addr) ((addr) | 1u)
typedef int64_t (*ldiv_fn)(int64_t num, int64_t den);
typedef void (*apply_fn)(void *engine, const uint32_t *msg);
typedef void (*midi_post_fn)(void *queue, const uint32_t *msg);
#define fw_ldiv      ((ldiv_fn)FN(0x080c8494))
#define fw_apply     ((apply_fn)FN(0x080520ec))      /* the engine's own message handler, as its block calls it */
#define fw_midi_post ((midi_post_fn)FN(0x0804f504))  /* as macro2.c's CC out */

#define SETTING_REG   (*(uint8_t *const volatile *)0x2401f4fcu)   /* 28 B an id (ADDRESSES s14) */
#define REG_ENTRY     28u
#define REG_IDS       500u
#define REG_TYPE      0x02u            /* byte: how it is shown */
#define REG_NAMES     0x08u            /* a list param's names */
#define REG_COUNT     0x0cu            /* .. and how many */
#define REG_MIN       0x10u            /* int32 */
#define REG_MAX       0x14u            /* int32 (both read from FUN_0808c12c, TRACE-setting-range.md) */

#define SEQ_CODE      0x18
#define SEQ_STEP_INDEX 0x20            /* int32: the step just played, -1 before the first (seqcore.c) */
#define SEQ_ACTIVE    0x44
#define SEQ_PORT      0x68
#define SEQ_CHAN      0x69
#define SEQ_PLAYING   0xc20
#define SEQ_SLOT0     0x320
#define SLOT_SIZE     0x48
#define PAT_STEPS     0x04             /* int32: Step Count */
#define PAT_BASE      0x38             /* int64: this pass's loop start */
#define SEQMOD_OFFSET (0x56800u + 0x3e110u)
#define MSG_CC        0x53u
#define MSG_PARAM     0x39u            /* one setting of one cell, what FUN_0804c59c posts */

struct auto_pool *auto_pool_get(uint8_t *mem, int make);   /* autopage2.c: the heap block, 0 if there is none */

static int64_t floor_div(int64_t a, int64_t b)       /* b > 0 */
{
    int64_t q = fw_ldiv(a, b);
    if (q * b > a)
        q--;
    return q;
}

/* ---- what a row writes onto ---- */

/*
 * A pad setting's own range, from the registry entry stock built at boot: min at + 0x10, max at + 0x14, the way
 * FUN_0808c12c lays the 28 bytes out (it is handed min and max on the stack and stores them there). A list
 * parameter is registered by the other call and carries 0 .. count - 1 instead. Anything that still looks wrong
 * falls back to 0 .. 1000, which is what nearly every pad percentage is.
 */
static void range_of(unsigned id, int *lo, int *hi)
{
    *lo = 0;
    *hi = 1000;
    const uint8_t *reg = SETTING_REG;
    if (!reg || id >= REG_IDS)
        return;
    const uint8_t *e = reg + id * REG_ENTRY;
    int mn = *(const int32_t *)(const void *)(e + REG_MIN);
    int mx = *(const int32_t *)(const void *)(e + REG_MAX);
    if (mx > mn) {
        *lo = mn;
        *hi = mx;
        return;
    }
    int n = *(const int32_t *)(const void *)(e + REG_COUNT);        /* a list: 0 .. count - 1 */
    if (n > 1 && n < 1000 && *(const uint32_t *)(const void *)(e + REG_NAMES) >= 0x08000000u) {
        *lo = 0;
        *hi = n - 1;
    }
}

/* the row's 0 .. 255 onto [lo, hi], rounded to the nearest */
static int scale_to(unsigned v, int lo, int hi)
{
    int span = hi - lo;
    return lo + (int)(((uint32_t)v * (uint32_t)span + 127u) / 255u);
}

/* ---- the sample half ---- */

void auto_live_drop(struct auto_pool *p)
{
    if (!p)
        return;
    for (unsigned i = 0; i < AUTO_LIVE; i++) {
        p->live[i].seq = 0;
        p->live[i].on = 0;
    }
}

static struct auto_live *live_slot(struct auto_pool *p, const uint8_t *seq)
{
    struct auto_live *free_ = 0;
    for (unsigned i = 0; i < AUTO_LIVE; i++) {
        if (p->live[i].seq == seq)
            return &p->live[i];
        if (!free_ && !p->live[i].on)                /* never used, or its sequence stopped */
            free_ = &p->live[i];
    }
    if (free_)
        free_->idx = 0xffu;
    return free_;
}

/*
 * The cell key of the pattern a sequence is PLAYING: the slot it points at gives the pattern (A .. D), the code
 * at + 0x18 the row and column. knobs_of in genlive.c reads the same three things; this one does not need GEN.
 */
static int key_of(const uint8_t *seq, const uint8_t **pat)
{
    const uint8_t *p = *(const uint8_t *const *)(seq + SEQ_PLAYING);
    if (!p)
        return -1;
    uint32_t off = (uint32_t)(uintptr_t)p - (uint32_t)(uintptr_t)seq - SEQ_SLOT0;
    uint32_t code = *(const uint32_t *)(const void *)(seq + SEQ_CODE);
    uint32_t row = (code >> 8) & 0xfu, col = code & 0xfu;
    if (off >= 4u * SLOT_SIZE || off % SLOT_SIZE || row > 3u || col > 4u)
        return -1;
    *pat = p;
    return (int)(off / SLOT_SIZE * 20u + row * 5u + col);
}

/*
 * The clock's way in (seqcore.c). Answers the pattern's rubato table and how long its whole cycle is, both in
 * 1/den ticks, or 0 when this sequence bends nothing. Called from the audio task on every grid question, so it
 * does no more than a key lookup unless the table is stale.
 */
const uint32_t *auto_grid_for(uint8_t *mem, const uint8_t *seq, uint32_t base, unsigned *len, uint32_t *cycle)
{
    if (!mem || !seq)
        return 0;
    struct auto_pool *p = auto_pool_get(mem, 0);
    if (!p)
        return 0;
    const uint8_t *pat = 0;
    int key = key_of(seq, &pat);
    if (key < 0)
        return 0;
    int n = *(const int32_t *)(const void *)(pat + PAT_STEPS);
    if (n < 1)
        return 0;
    if (n > (int)AUTO_STEPS)
        n = (int)AUTO_STEPS;
    const uint32_t *tab = auto_grid_of(p, (unsigned)key, (unsigned)n, base, cycle);
    if (tab && len)
        *len = (unsigned)n;
    return tab;
}

void auto_sample(uint8_t *mem, const uint8_t *seq, const int64_t *win)
{
    if (!mem || !seq || !win)
        return;
    struct auto_pool *p = auto_pool_get(mem, 0);     /* never takes a block from the audio task */
    if (!p || !p->used)
        return;
    const uint8_t *pat = 0;
    int key = key_of(seq, &pat);
    if (key < 0 || !auto_rows_of(p, (unsigned)key))
        return;
    int64_t unit = 0, base = *(const int64_t *)(const void *)(pat + PAT_BASE);
    seqmod_fw_step_ticks(&unit, (uint8_t *)(uintptr_t)seq);
    int len = *(const int32_t *)(const void *)(pat + PAT_STEPS);
    if (unit <= 0 || unit > 30720 * 4 || len < 1)
        return;
    unsigned n = 1u, d = 1u;
    seqmod_state_t *s = (seqmod_state_t *)(mem + SEQMOD_OFFSET);
    seqmod_ratio_in(s->magic ? s : 0, seq, &n, &d);
    int64_t den = unit * (int64_t)d;                 /* ticks of one step at this ratio, x n */
    if (den <= 0 || !n)
        return;
    int64_t num = (win[0] - base) * (int64_t)n;
    if (num < 0)
        num = 0;
    int64_t step = floor_div(num, den);
    int64_t rem = num - step * den;
    unsigned ln = (unsigned)(len > (int)AUTO_STEPS ? (int)AUTO_STEPS : len);
    struct auto_live *L = live_slot(p, seq);
    if (!L)
        return;
    L->seq = seq;
    L->key = (uint16_t)key;
    L->len = (uint8_t)ln;
    L->step = (uint8_t)(step - floor_div(step, (int64_t)ln) * (int64_t)ln);   /* no 64-bit divide in the firmware */
    L->frac = (uint8_t)(den > 0 ? (unsigned)floor_div(rem * 256, den) & 0xffu : 0u);
    /* AUT 1c. The rows stay on this straight clock while rubato bends the steps: Roi likes what that does
       (2026-12-31). What is heard is worked out beside it, for row 0's ticker only: the table tells how far into its
       step the window is, and WHICH step it is, is the player's own counter. That counter moves inside this block,
       after us, when a step falls due, so a step that began since the counter last moved counts one on. */
    uint32_t cycle = 0;
    unsigned tl = 0;
    const uint32_t *tab = den <= (int64_t)AUTO_BASE_MAX ? auto_grid_for(mem, seq, (uint32_t)den, &tl, &cycle) : 0;
    int played = *(const int32_t *)(const void *)(seq + SEQ_STEP_INDEX);
    if (tab && tl && cycle && played >= 0) {
        int64_t x = win[0] * (int64_t)n;
        x -= floor_div(x, (int64_t)cycle) * (int64_t)cycle;
        unsigned i = 0;
        while (i + 1u < tl && tab[i + 1u] <= (uint32_t)x)
            i++;
        if (L->idx != (uint8_t)played) {
            L->idx = (uint8_t)played;
            L->gi = (uint8_t)i;
        }
        uint32_t span = tab[i + 1u] - tab[i];
        L->hstep = (uint8_t)(((unsigned)played + (i != L->gi)) % ln);
        L->hfrac = (uint8_t)(span ? (unsigned)floor_div((x - (int64_t)tab[i]) * 256, (int64_t)span) & 0xffu : 0u);
    } else {
        L->idx = 0xffu;
        L->hstep = L->step;
        L->hfrac = L->frac;
    }
    L->on = 2;                                       /* fresh; auto_cc_flush ages it, so a stopped lane falls out */
}

/* ---- the writing half ---- */

/*
 * AUT 1b.3: handed to the engine directly, NOT through FUN_0804c59c. That posts into the app's setting queue, whose
 * push waits while more than 32 are unread, and the only reader is this very task, in fw_process right after us. A
 * mode change (PADS / KEYS ..) posts 34 settings at once, so the app sits waiting at 33 and one post from here made
 * the audio task wait for itself until the watchdog restarted the unit. The block's start (0x08053c46) reads a
 * message and calls 0x080520ec(engine, msg); this does the same call with the same 24 bytes, a few lines earlier.
 */
static void write_pad(void *engine, const struct auto_row *r, unsigned v)
{
    int lo, hi;
    range_of(r->target, &lo, &hi);
    uint32_t cell = (uint32_t)((r->pad & 3u) | ((r->pad >> 2) << 8));
    uint32_t msg[6] = {MSG_PARAM, 0u, cell, r->target, (uint32_t)scale_to(v, lo, hi), 0u};
    fw_apply(engine, msg);
}

static void write_macro(uint8_t *engine, const struct auto_row *r, unsigned v)
{
    static const uint16_t obj[MACROS] = {MACRO_SRC_OBJS};
    unsigned i = r->target & 7u;
    *(float *)(void *)(engine + obj[i] + 4u) = (float)v * (1.0f / 255.0f);
}

void auto_play_tick(uint8_t *engine, uint8_t *mem)
{
    if (!mem)
        return;
    struct auto_pool *p = auto_pool_get(mem, 0);
    if (!p || !p->used)
        return;
    unsigned posts = 0;
    unsigned start = p->rr % AUTO_MAX_ROWS;
    for (unsigned k = 0; k < AUTO_MAX_ROWS; k++) {
        unsigned i = (start + k) % AUTO_MAX_ROWS;
        struct auto_row *r = &p->row[i];
        if (r->kind == AUTO_K_FREE || r->kind == AUTO_K_RUBATO || r->kind == AUTO_K_CC)
            continue;                                /* rubato bends the clock; CC goes out after fw_process */
        struct auto_live *L = 0;
        for (unsigned j = 0; j < AUTO_LIVE; j++)
            if (p->live[j].on && p->live[j].key == r->key)
                L = &p->live[j];
        if (!L)
            continue;
        unsigned v = auto_value(p, r, L->len, L->step, L->frac);
        if (r->kind == AUTO_K_MACRO) {
            if (engine)
                write_macro(engine, r, v);           /* a float in the engine: no queue, no cap */
            r->last = (uint8_t)v;
            r->sent = 1;
            continue;
        }
        if (r->sent && (uint8_t)v == r->last)        /* a pad post only when the value really moved */
            continue;
        if (posts >= AUTO_POSTS_PER_BLOCK) {
            p->rr = (uint8_t)i;                      /* the rest go out next block */
            return;
        }
        if (engine)
            write_pad(engine, r, v);
        r->last = (uint8_t)v;
        r->sent = 1;
        posts++;
    }
    p->rr = 0;
}

void auto_cc_flush(uint8_t *mem, void *midi_q)
{
    if (!mem || !midi_q)
        return;
    struct auto_pool *p = auto_pool_get(mem, 0);
    if (!p || !p->used)
        return;
    for (unsigned i = 0; i < AUTO_MAX_ROWS; i++) {
        struct auto_row *r = &p->row[i];
        if (r->kind != AUTO_K_CC)
            continue;
        struct auto_live *L = 0;
        for (unsigned j = 0; j < AUTO_LIVE; j++)
            if (p->live[j].on && p->live[j].key == r->key)
                L = &p->live[j];
        if (!L || !L->seq || !L->seq[SEQ_ACTIVE])
            continue;
        unsigned cc = auto_value(p, r, L->len, L->step, L->frac) >> 1;   /* 0 .. 255 -> 0 .. 127 */
        if (cc > 127u)
            cc = 127u;
        if (r->sent && (uint8_t)cc == r->last)
            continue;
        r->last = (uint8_t)cc;
        r->sent = 1;
        uint32_t msg[6] = {MSG_CC, 0u, (uint32_t)L->seq[SEQ_PORT], (uint32_t)(L->seq[SEQ_CHAN] & 0xfu),
                           (uint32_t)(r->target & 0x7fu), cc << 7};
        fw_midi_post(midi_q, msg);
    }
    /* The last of the three calls in a block: age the samples. A sequence that stopped is not sampled again, so
       its lane reaches 0 and the writers leave it alone. */
    for (unsigned j = 0; j < AUTO_LIVE; j++)
        if (p->live[j].on)
            p->live[j].on--;
}
