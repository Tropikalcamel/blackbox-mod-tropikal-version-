/*
 * Instrument files (instr.h), bank 2, GUI task: the lines of a pad or a kit's slot, and a pad or slot from its lines.
 * All addresses from the 3.1.9 disassembly. Nothing here calls the cave.
 * LXR 1j2: this line only, for a new bank 2 id (1j's payload was not taken by the unit, 2026-12-30).
 */
#include "instr.h"
#include "lotar.h"
#include "rack.h"
#include "synkit.h"
#include "env2.h"

#define FN(addr) ((addr) | 1u)
#define fw_get       ((int (*)(const void *, unsigned))FN(0x08093e9cu))
#define fw_set       ((void (*)(void *, unsigned, int))FN(0x08093eccu))
#define fw_nth       ((int (*)(const void *, unsigned, uint16_t *, int32_t *))FN(0x080947ecu))
#define fw_id_name   ((const char *(*)(unsigned))FN(0x0808e33cu))
#define fw_name_id   ((unsigned (*)(const char *))FN(0x0808e368u))
#define fw_src_name  ((const char *(*)(unsigned))FN(0x0808e3d0u))
#define fw_name_src  ((unsigned (*)(const char *))FN(0x0808e3f4u))
#define fw_mod_nth   ((int (*)(const void *, unsigned, struct mod *))FN(0x08094a30u))
#define fw_slice_nth ((int (*)(const void *, unsigned, int32_t *))FN(0x08093c9eu))
#define fw_slice_add ((void (*)(void *, int))FN(0x08093ccau))
#define fw_slice_new ((void (*)(void *))FN(0x08093c7cu))        /* empty; takes its memory the first time */
#define fw_kind      ((void (*)(void *, const uint8_t *))FN(0x08094a1cu))   /* a store with the defaults of its kind */
#define fw_row_kind  ((void (*)(void *, const uint8_t *))FN(0x08093f20u))   /* ... without modulation slots (a sample row) */
#define fw_str_new   ((void (*)(void *))FN(0x0804604au))
#define fw_str_clear ((void (*)(void *))FN(0x08046034u))
#define fw_str_set   ((void (*)(void *, const char *))FN(0x0804607cu))
#define fw_str_none  ((int (*)(const void *))FN(0x08046070u))
#define fw_str       ((const char *(*)(const void *))FN(0x080460bau))
#define fw_pad_clear ((void (*)(uint8_t *, const void *))FN(0x0809dfa0u))
#define fw_paste     ((void (*)(uint8_t *, const void *))FN(0x080a1e38u))
#define fw_send_sets ((void (*)(uint8_t *, unsigned, unsigned))FN(0x08099200u))   /* a pad's settings to the engine */
#define fw_send_mods ((void (*)(uint8_t *, const void *))FN(0x0809a538u))         /* ... its modulation slots */

#define APP        ((uint8_t *)0x24020088u)
#define APP_SCREEN (APP[0x8ca4])
#define PASTE_AT   2                    /* the screen (Pads) Paste wants to be on */
#define ROWS       576u
#define ROW(n)     (APP + 0x3078u + (n) * 0x28u)
#define COPY       (APP + 0x8d78u)      /* stock's Copy buffer: a pad store ... */
#define COPY_ROW(n) (APP + 0x8e08u + (n) * 0x28u)   /* ... and the samples of a multisample */
#define PATH       0x10u                /* a row's path, a store's name */
#define NAME       0x18u
#define SLICES     0x28u
#define REF_TAG    0x080eaf38u
#define KIND_SAMPLE 3u
#define KIND_NONE  76u
#define MODS       12u
#define P_LEVEL    0x04u
#define P_RES      0x11u
#define P_PITCH    0x5cu
#define P_MODE     0x8bu
#define P_CUT      0xc8u
#define P_AROW     0xe8u
#define P_ACOL     0xe9u
#define P_MULTI    0xeau

struct mod { int32_t amount; uint16_t src, dest; int16_t slot, _r; };
struct ref { uint32_t tag; uint16_t id, r; };

/* a slot's settings: an index into rack_slot's fields in slot_get / slot_put */
static const uint16_t slot_ids[12] = { P_LEVEL, P_PITCH, P_CUT, P_RES, 0x3c, 0x3e, 0x3f, 0x40,
                                       P_ENV2_ATK, P_ENV2_DEC, P_ENV2_SUS, P_ENV2_REL };

static uint8_t *store_of(unsigned q) { return APP + 0x1840u + (q >> 2) * 0xf0u + (q & 3u) * 0x30u; }

struct in_state *in_get(uint8_t *mem)
{
    struct in_state *s = (struct in_state *)(mem + IN_OFFSET);
    if (s->magic != IN_MAGIC) {
        for (unsigned i = 0; i < sizeof *s / 4u; i++)
            ((volatile uint32_t *)s)[i] = 0;
        s->magic = IN_MAGIC;
    }
    return s;
}

int in_single(uint8_t *mem, unsigned q)
{
    return q < 16u && !kit_of(mem, q) && (DYN_LXR_VOICE(mem)[q] || !fw_str_none(store_of(q) + NAME));
}

/* ---- text ---- */

static unsigned add(char *to, unsigned n, unsigned size, const char *t)
{
    for (; *t && n < size - 1u; t++)
        to[n++] = *t;
    to[n] = 0;
    return n;
}

static unsigned add_int(char *to, unsigned n, unsigned size, int32_t v)
{
    char b[13];
    unsigned i = sizeof b - 1u;
    uint32_t u = v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
    b[i] = 0;
    do
        b[--i] = (char)('0' + u % 10u);
    while (u /= 10u);
    if (v < 0)
        b[--i] = '-';
    b[--i] = ' ';
    return add(to, n, size, b + i);
}

static unsigned add_set(char *to, unsigned size, const char *name, int32_t v)
{
    unsigned n = add(to, add(to, 0, size, "set "), size, name);
    return add(to, add_int(to, n, size, v), size, "\n");
}

/* the word at *p without the spaces before it; "" at the end of the line */
static void word(const char **p, char *out, unsigned size)
{
    const char *s = *p;
    unsigned n = 0;
    while (*s == ' ')
        s++;
    for (; *s && *s != ' '; s++)
        if (n < size - 1u)
            out[n++] = *s;
    out[n] = 0;
    *p = s;
}

static int number(const char **p, int32_t *v)
{
    char w[16];
    word(p, w, sizeof w);
    const char *s = w[0] == '-' ? w + 1 : w;
    uint32_t u = 0;
    if (*s < '0' || *s > '9')
        return 0;
    for (; *s >= '0' && *s <= '9'; s++)
        u = u * 10u + (uint32_t)(*s - '0');
    *v = (int32_t)(w[0] == '-' ? 0u - u : u);
    return 1;
}

static const char *after(const char *line, const char *key)     /* what follows "key " */
{
    while (*key && *line == *key)
        line++, key++;
    return *key || *line != ' ' ? 0 : line + 1;
}

/* ---- names ---- */

static const char *lxr_model(unsigned v)
{
    static const char *const t[8] = { "Drum 1", "Drum 2", "Drum 3", "Snare", "Cymbal", "HiHat", "GOAT", "Lotar" };
    return t[(v - 1u) % 8u];
}

void in_name(uint8_t *mem, char *out, unsigned size)
{
    struct in_state *s = in_get(mem);
    unsigned at = ((unsigned)s->q << 8 | s->slot) + 1u, v = 0;
    const char *path = "";
    if (s->name_at == at && s->name[0]) {
        add(out, 0, size, s->name);
        return;
    }
    if (s->slot == IN_PAD) {
        v = DYN_LXR_VOICE(mem)[s->q];
        path = fw_str(store_of(s->q) + NAME);
    } else if (kit_of(mem, s->q) == KIT_SYNTH) {
        v = SK(mem)->slot[s->slot & 7u].model;
    } else if (RACK(mem)->asset[s->slot & 7u] < ROWS) {
        path = fw_str(ROW(RACK(mem)->asset[s->slot & 7u]) + PATH);
    }
    if (v) {
        add(out, 0, size, lxr_model(v));
        return;
    }
    const char *base = path;
    for (const char *p = path; *p; p++)
        if (*p == '\\' || *p == '/' || *p == ':')
            base = p + 1;
    unsigned n = 0;
    for (; base[n] && base[n] != '.' && n < size - 1u; n++)
        out[n] = base[n];
    out[n] = 0;
    if (!n)
        add(out, 0, size, "INSTRUMENT");
}

void in_keep(uint8_t *mem, const char *path)
{
    struct in_state *s = in_get(mem);
    const char *base = path;
    unsigned n = 0;
    for (const char *p = path; *p; p++)
        if (*p == '\\' || *p == '/')
            base = p + 1;
    for (; base[n] && base[n] != '.' && n < sizeof s->name - 1u; n++)
        s->name[n] = base[n];
    s->name[n] = 0;
    s->name_at = (uint16_t)(((unsigned)s->q << 8 | s->slot) + 1u);
}

/* ---- writing ---- */

enum { W_TYPE, W_FILE, W_SETS, W_MODS, W_SLICES, W_LXR, W_GOAT, W_CHOKE, W_ROWS, W_END };

static int32_t slot_get(const struct rack_slot *t, unsigned i)
{
    return i == 0 ? t->level : i == 1 ? t->pitch : i == 2 ? t->cut : i == 3 ? t->res : i < 8u ? t->e1[i - 4u] : t->e2[i - 8u];
}

static const struct rack_slot *slot_of(uint8_t *mem, const struct in_state *s)
{
    return kit_of(mem, s->q) == KIT_SYNTH ? &SK(mem)->slot[s->slot & 7u].s : &RACK(mem)->slot[s->slot & 7u];
}

void in_write_start(uint8_t *mem)
{
    struct in_state *s = in_get(mem);
    s->phase = W_TYPE;
    s->at = s->sub = 0;
}

static struct lxr_state *lxr_of(uint8_t *mem)
{
    uint32_t p = *dyn_slot_ptr(mem, DYN_LXR);
    return p >= 0xc0000000u && p < 0xc4000000u ? (struct lxr_state *)p : 0;
}

const struct goat_patch *in_drum(uint8_t *mem, unsigned q)
{
    return goat_drum_of(mem, q);
}

static const struct goat_patch *drum_of(uint8_t *mem, const struct in_state *s)
{
    return goat_drum_of(mem, s->q);
}

/* the i-th setting of a store as a line: 0 = there is no i-th, 1 = nothing to write, else its length */
static unsigned set_line(const void *store, unsigned i, char *to, unsigned size)
{
    uint16_t id = 0;
    int32_t v = 0;
    if (!fw_nth(store, i, &id, &v))
        return 0;
    const char *name = id == P_AROW || id == P_ACOL ? 0 : fw_id_name(id);
    return name && name[0] ? add_set(to, size, name, v) : 1u;
}

unsigned in_write(uint8_t *mem, char *to, unsigned size)
{
    struct in_state *s = in_get(mem);
    const uint8_t *store = store_of(s->q & 15u);
    int slot = s->slot != IN_PAD, synth = slot && kit_of(mem, s->q) == KIT_SYNTH;
    unsigned voice = synth ? SK(mem)->slot[s->slot & 7u].model : slot ? 0u : DYN_LXR_VOICE(mem)[s->q & 15u], n;
    char path[256];
    to[0] = 0;
    for (;;) {
        unsigned i = s->at++;
        switch (s->phase) {
        case W_TYPE:
            s->phase = W_FILE;
            s->at = 0;
            n = add(to, 0, size, "type");
            n = add_int(to, n, size, slot ? (int32_t)(voice ? KIND_NONE : KIND_SAMPLE) : store[8]);
            return add(to, n, size, "\n");
        case W_FILE: {
            const uint8_t *str = store + NAME;
            s->phase = W_SETS;
            s->at = 0;
            if (slot)
                str = !synth && RACK(mem)->asset[s->slot & 7u] < ROWS ? ROW(RACK(mem)->asset[s->slot & 7u]) + PATH : 0;
            if (voice || !str || fw_str_none(str))
                break;
            kit_full_path(path, fw_str(str));
            return add(to, add(to, add(to, 0, size, "file "), size, path), size, "\n");
        }
        case W_SETS:
            if (slot) {
                if (i < 12u)
                    return add_set(to, size, fw_id_name(slot_ids[i]), slot_get(slot_of(mem, s), i));
                n = 0;
            } else {
                n = set_line(store, i, to, size);
            }
            if (n > 1u)
                return n;
            if (!n) {
                s->phase = slot ? W_LXR : W_MODS;
                s->at = 0;
            }
            break;
        case W_MODS: {
            struct mod m;
            if (!fw_mod_nth(store, i, &m)) {
                s->phase = W_SLICES;
                s->at = 0;
                break;
            }
            const char *dest = fw_id_name(m.dest), *src = m.src & 0x8000u ? 0 : fw_src_name(m.src);
            if (!dest || !dest[0])
                break;
            n = add(to, add(to, 0, size, "mod "), size, dest);
            if (src && src[0]) {
                n = add(to, add(to, n, size, " "), size, src);
            } else {                                    /* a MIDI controller: its code holds channel and number */
                n = add_int(to, n, size, m.src);
                for (unsigned k = n; k; k--)
                    if (to[k] == ' ') {
                        for (unsigned j = ++n; j > k + 1u; j--)
                            to[j] = to[j - 1u];
                        to[k + 1u] = '#';
                        break;
                    }
            }
            n = add_int(to, add_int(to, n, size, m.slot), size, m.amount);
            return add(to, n, size, "\n");
        }
        case W_SLICES: {
            int32_t v;
            unsigned k = 0;
            n = add(to, 0, size, "slice");
            for (i *= 8u; k < 8u && fw_slice_nth(store + SLICES, i + k, &v); k++)
                n = add_int(to, n, size, v);
            if (k)
                return add(to, n, size, "\n");
            s->phase = W_LXR;
            s->at = 0;
            break;
        }
        case W_LXR:
            if (voice && i <= ((voice == GOAT_MODEL || voice == LOTAR_MODEL) ? 0u : P_LXR_COUNT)) {
                unsigned id = i ? lxr_ids[i - 1u] : P_LXR_VOICE;
                int v = !i ? (int)voice : synth ? SK(mem)->slot[s->slot & 7u].k[i - 1u] : lxr_get_param_b2(mem, lxr_of(mem), s->q, id);
                return add_set(to, size, fw_id_name(id), v);
            }
            s->phase = W_GOAT;
            s->at = 0;
            break;
        case W_GOAT:
            n = !slot && voice == GOAT_MODEL ? goat_text(drum_of(mem, s), i, to, size)
              : !slot && voice == LOTAR_MODEL ? lotar_text(lotar_patch_of(mem, s->q), i, to, size) : 0u;
            if (n)
                return n;
            s->phase = slot ? W_CHOKE : W_ROWS;
            s->at = s->sub = 0;
            break;
        case W_CHOKE:
            s->phase = W_END;
            n = add_int(to, add(to, 0, size, "choke"), size, slot_of(mem, s)->choke);
            return add(to, n, size, "\n");
        case W_ROWS: {                                  /* at = the row, sub = 0: its path, else its settings from 1 */
            if (voice || i >= ROWS || fw_get(store, P_MULTI) != 1 || fw_get(store, P_MODE) != 0) {
                s->phase = W_END;
                break;
            }
            const uint8_t *a = ROW(i);
            if (fw_str_none(a + PATH) || fw_get(a, P_AROW) != (int)(s->q >> 2) || fw_get(a, P_ACOL) != (int)(s->q & 3u))
                break;
            if (!s->sub) {
                s->at = (uint16_t)i;
                s->sub = 1;
                kit_full_path(path, fw_str(a + PATH));
                return add(to, add(to, add(to, 0, size, "asset "), size, path), size, "\n");
            }
            n = set_line(a, s->sub - 1u, to, size);
            if (!n) {
                s->sub = 0;                             /* on to the next row */
                break;
            }
            s->at = (uint16_t)i;
            s->sub++;
            if (n > 1u)
                return n;
            break;
        }
        default:
            s->phase = W_END;
            to[0] = 0;
            return 0;
        }
    }
}

/* ---- reading: into stock's Copy buffer ---- */

static void copy_kind(unsigned kind)
{
    uint8_t t[4] = { (uint8_t)kind, 0, 0, 0 };
    fw_kind(COPY, t);
    *(uint16_t *)(COPY + 0x14) = 0;                     /* a kind can bring modulation slots along (env2.c): the file has its own */
}

static void rows_clear(struct in_state *s)              /* as stock's Copy starts */
{
    uint8_t t[4] = { 1, 0, 0, 0 };
    if (s->rows_clean)
        return;
    s->rows_clean = 1;
    for (unsigned n = 0; n < ROWS; n++) {
        uint8_t *a = COPY_ROW(n);
        fw_row_kind(a, t);
        fw_str_clear(a + PATH);
        *(uint32_t *)(a + 0x18) = 0;
        *(uint32_t *)(a + 0x1c) = 0;
        *(uint32_t *)(a + 0x20) = 0xffffu;
    }
}

void in_read_start(uint8_t *mem)
{
    struct in_state *s = in_get(mem);
    goat_default(goat_reader(mem));
    s->voice = s->choke = s->rows_clean = 0;
    s->row = -1;
    for (unsigned i = 0; i < P_LXR_COUNT; i++)
        s->k[i] = lxr_def[i];
    fw_str_new(COPY + NAME);
    fw_str_clear(COPY + NAME);
    *(uint32_t *)(COPY + 0x20) = 0;
    *(uint32_t *)(COPY + 0x24) = 0;
    fw_slice_new(COPY + SLICES);
    copy_kind(KIND_SAMPLE);
}

static int limit(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void in_read(uint8_t *mem, const char *line)
{
    struct in_state *s = in_get(mem);
    const char *p;
    char name[32], src[32];
    int32_t v, w;
    if ((p = after(line, "set")) != 0) {
        word(&p, name, sizeof name);
        unsigned id = fw_name_id(name);
        if (!id || !number(&p, &v) || id == P_AROW || id == P_ACOL)
            return;
        int k = lxr_param_idx(id);
        if (s->row >= 0) {
            fw_set(COPY_ROW((unsigned)s->row), id, v);  /* stock's own 0xd1 is in there, under the name of an LXR knob */
        } else if (id == P_LXR_VOICE) {
            s->voice = (uint8_t)limit(v, 0, (int)LOTAR_MODEL);
            if (s->voice == LOTAR_MODEL)
                lotar_default(lotar_reader(mem));
        } else if (k >= 0) {
            s->k[k] = (int16_t)limit(v, lxr_min[k], lxr_max[k]);
        } else {
            fw_set(COPY, id, v);
        }
    } else if ((p = after(line, "type")) != 0) {
        if (number(&p, &v) && v == (int32_t)KIND_NONE)
            copy_kind(KIND_NONE);
    } else if ((p = after(line, "file")) != 0) {
        fw_str_set(COPY + NAME, p);
    } else if ((p = after(line, "mod")) != 0) {
        word(&p, name, sizeof name);
        word(&p, src, sizeof src);
        unsigned dest = fw_name_id(name), from = 0, n = *(uint16_t *)(COPY + 0x14);
        const char *c = src + 1;
        if (src[0] == '#')
            from = number(&c, &v) ? (uint16_t)v : 0u;
        else if (src[0])
            from = fw_name_src(src);
        struct mod *m = *(struct mod **)(COPY + 0x10);
        if (!dest || !number(&p, &v) || !number(&p, &w) || !m || n >= MODS)
            return;
        m[n].amount = w;
        m[n].src = (uint16_t)from;
        m[n].dest = (uint16_t)dest;
        m[n].slot = (int16_t)v;
        *(uint16_t *)(COPY + 0x14) = (uint16_t)(n + 1u);
    } else if ((p = after(line, "slice")) != 0) {
        while (number(&p, &v))
            fw_slice_add(COPY + SLICES, v);
    } else if ((p = after(line, "goat")) != 0) {
        goat_line(goat_reader(mem), p);
    } else if ((p = after(line, "lotar")) != 0) {
        lotar_line(lotar_reader(mem), p);
    } else if ((p = after(line, "choke")) != 0) {
        if (number(&p, &v))
            s->choke = (uint8_t)limit(v, 0, RACK_CHOKES);
    } else if ((p = after(line, "asset")) != 0) {
        rows_clear(s);
        if (s->row + 1 >= (int)ROWS)
            return;
        s->row++;
        fw_str_set(COPY_ROW((unsigned)s->row) + PATH, p);
    }
}

static int multi(void) { return fw_get(COPY, P_MULTI) == 1 && fw_get(COPY, P_MODE) == 0; }

const char *in_wrong(uint8_t *mem)
{
    const struct in_state *s = in_get(mem);
    if (!s->voice && (fw_str_none(COPY + NAME) || (multi() && s->row < 0)))
        return "Nothing in this file";
    if (s->slot == IN_PAD)
        return kit_of(mem, s->q) ? "This pad is a kit" : 0;
    int kind = kit_of(mem, s->q);
    if (kind && (s->voice == GOAT_MODEL || s->voice == LOTAR_MODEL))
        return "PM synth needs its own pad";
    if (kind == KIT_SYNTH && !s->voice)
        return "Not an LXR sound";
    if (kind == KIT_SAMPLE && (s->voice || multi()))
        return s->voice ? "Not a sample" : "Not for one slot";
    return kind ? 0 : "The kit is gone";
}

int in_sample(uint8_t *mem, char *out, unsigned size)
{
    const struct in_state *s = in_get(mem);
    if (s->voice)
        return 0;
    add(out, 0, size, fw_str(multi() ? COPY_ROW(0) + PATH : COPY + NAME));
    return 1;
}

void in_apply_pad(uint8_t *mem)
{
    struct in_state *s = in_get(mem);
    unsigned q = s->q & 15u;
    struct ref f = { REF_TAG, (uint16_t)((q >> 2) << 4 | (q & 3u)), 0 };
    if (!s->voice) {
        volatile uint32_t m[6];                         /* Paste's message: the cell. volatile: no call to memset, which is in bank 1 */
        uint8_t screen = APP_SCREEN;
        for (unsigned i = 0; i < 6u; i++)
            m[i] = i == 2u ? f.id : 0u;
        lxr_set_param_b2(mem, 0, q, P_LXR_VOICE, 0);
        APP_SCREEN = PASTE_AT;
        fw_paste(APP, (const void *)m);
        APP_SCREEN = screen;
        return;
    }
    uint8_t *to = store_of(q);
    fw_pad_clear(APP, &f);
    const uint32_t *a = *(uint32_t **)(COPY + 4);
    uint32_t *b = *(uint32_t **)(to + 4);
    unsigned n = *(uint16_t *)(COPY + 0xa);
    if (n > *(uint16_t *)(to + 0xc))
        n = *(uint16_t *)(to + 0xc);
    for (unsigned i = 0; i < n * 2u; i++)
        b[i] = a[i];
    to[8] = COPY[8];
    *(uint16_t *)(to + 0xa) = (uint16_t)n;
    a = *(uint32_t **)(COPY + 0x10);
    b = *(uint32_t **)(to + 0x10);
    n = a && b ? *(uint16_t *)(COPY + 0x14) : 0u;
    for (unsigned i = 0; i < n * 3u; i++)
        b[i] = a[i];
    *(uint16_t *)(to + 0x14) = (uint16_t)n;
    fw_set(to, P_MODE, 0);
    fw_set(to, P_MULTI, 0);
    for (unsigned i = 0; i < P_LXR_COUNT; i++)
        lxr_set_param_b2(mem, 0, q, lxr_ids[i], s->k[i]);
    lxr_set_param_b2(mem, 0, q, P_LXR_VOICE, s->voice);
    if (s->voice == GOAT_MODEL) {
        goat_load(mem, q, goat_reader(mem));
        goat_poll(mem);
    } else if (s->voice == LOTAR_MODEL) {
        lotar_load(mem, q, lotar_reader(mem));
        lotar_poll(mem);
    }
    fw_send_sets(APP, q >> 2, q & 3u);
    fw_send_mods(APP, &f);
    APP[0x8cc4] = 1;
}

void in_apply_slot(uint8_t *mem)
{
    static const int32_t lo[4] = { -96000, -24000, -1000, 0 }, hi[4] = { 12000, 24000, 1000, 1000 };
    struct in_state *s = in_get(mem);
    unsigned i = s->slot & 7u;
    int synth = kit_of(mem, s->q) == KIT_SYNTH;
    struct sk_slot *y = &SK(mem)->slot[i];
    struct rack_slot *t = synth ? &y->s : &RACK(mem)->slot[i], n = *t;
    int32_t v[12];
    for (unsigned k = 0; k < 12u; k++)
        v[k] = limit(fw_get(COPY, slot_ids[k]), k < 4u ? lo[k] : 0, k < 4u ? hi[k] : 1000);
    n.level = v[0];
    n.pitch = v[1];
    if (synth) {                                        /* the sample kit has one FILTER and RES for all its slots: they stay */
        n.cut = (int16_t)v[2];
        n.res = (int16_t)v[3];
    }
    for (unsigned k = 0; k < 4u; k++) {
        n.e1[k] = (int16_t)v[4u + k];
        n.e2[k] = (int16_t)v[8u + k];
    }
    n.choke = s->choke;
    *t = n;
    if (synth) {
        for (unsigned k = 0; k < P_LXR_COUNT; k++)
            y->k[k] = s->k[k];
        __asm__ volatile("dmb" ::: "memory");
        y->model = s->voice;
        sk_select(mem, SK(mem)->sel);
    }
    APP[0x8cc4] = 1;
}
