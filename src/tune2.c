/*
 * SCL 2c step 3, bank 2: Allami tuning + generic .scl file loader (tune.h).
 *
 * Task boundaries:
 *  - tune_poll (GUI task): reads settings, updates P_TUNING label, posts requests. ZERO FatFs calls.
 *  - tune_disk_poll (pcmStreamer disk task): ALL FatFs reads (the .scl files; Allami is in bank 2, allami_data.c).
 *  - tune2_ratio (audio task): lockless read guarded by active + dmb.
 */
#pragma GCC optimize("Os", "no-tree-loop-distribute-patterns")
#include "tune.h"

#define FN(a) ((a) | 1u)
typedef int (*setting_fn)(const void *store, unsigned param);
typedef void (*store_set_fn)(void *store, unsigned param, int value);
typedef void (*set_screen_fn)(uint8_t *app, int screen, int a, int b);
typedef float (*ratio_fn)(int semitones);
#define fw_setting       ((setting_fn)FN(0x08093e9c))
#define fw_store_set     ((store_set_fn)FN(0x08093ecc))
#define fw_set_screen    ((set_screen_fn)FN(0x0809eaec))
#define fw_stock_ratio   ((ratio_fn)FN(0x0805f6b8))
#define APP_BASE         ((uint8_t *)0x24020088u)
#define P_KEYS_ROOT      0x8a            /* index 0 = A */
#define SETTINGS         ((void *)(0x24020088u + 0x8c90u))
#define APP_SCREEN_OFF   0x8ca4u
#define APP_FILTER_OFF   0xe990u
#define APP_FILTER_END   0xea8fu
#define SCREEN_BROWSER   8
#define SCREEN_TOOLS     0x25

/* FatFs (stock firmware): FIL is 0x58 bytes (matching b2load.c) */
#define FIL_WORDS  (0x58u / 4u)
typedef struct { uint32_t _[FIL_WORDS]; } FIL;
typedef unsigned UINT;
typedef int FRESULT;
#define FR_OK 0
#define fw_f_open  ((FRESULT (*)(FIL *, const char *, uint8_t))FN(0x08086534))
#define fw_f_read  ((FRESULT (*)(FIL *, void *, UINT, UINT *))FN(0x08086866))
#define fw_f_lseek ((FRESULT (*)(FIL *, uint64_t))FN(0x08086d96))
#define fw_f_close ((FRESULT (*)(FIL *, ...))FN(0x08086d76))
#define FA_READ    0x01

/* stock's setting registry: same as scales2.c */
#define REGISTRY (*(uint8_t *volatile *)0x2401f4fcu)

static void zero_fil(FIL *f)
{
    volatile uint32_t *p = f->_;
    for (unsigned i = 0; i < FIL_WORDS; i++)
        p[i] = 0;
}

/* update the Tuning list to show the loaded filename */
static void tune_list_update(struct tune *t)
{
    t->dyn_names[0] = "Off";
    t->dyn_names[1] = t->allami_na ? "Allami n/a" : "Allami";   /* n/a: no table for this Keys scale and root */
#ifdef TUNE_PROBE
    t->dyn_names[1] = t->pr_label;
#endif
    t->dyn_names[2] = t->scl_loaded ? t->scl_name : "Load SCL";

    uint8_t *reg = REGISTRY;
    if (!reg)
        return;
    uint8_t *e = reg + P_TUNING * 28u;
    *(const char *const *volatile *)(e + 8) = t->dyn_names;
    __asm__ volatile("dmb" ::: "memory");
}

/* Allami's table is part of bank 2 (allami_data.c, from SCL/ALLAMI.BIN): no card file, no FatFs (3.3 pitch 0a: the card
   read of /SCL/ALLAMI.BIN failed silently on the unit). Copies n bytes at offset; 1 on success. */
extern const uint8_t allami_bin[];
extern const uint32_t allami_bin_len;
static int table_read(uint32_t offset, void *buf, unsigned n)
{
    if (offset > allami_bin_len || n > allami_bin_len - offset)
        return 0;
    for (unsigned i = 0; i < n; i++)
        ((uint8_t *)buf)[i] = allami_bin[offset + i];
    return 1;
}

/* parse a .scl text buffer: extract note count N and up to TUNE_MAX_NOTES cent values.
   returns N on success, 0 on failure. name_out receives the description line (up to name_max-1 chars).
   Scala format: '!' lines are comments; line 1 = description (may be empty); line 2 = note count;
   then N pitch lines: with a '.' = cents, otherwise a ratio n/d or n (= n/1). */
/* log2(x) for x > 0: split off the octaves, then the atanh series on [1, 2).
   y = (x-1)/(x+1) <= 1/3, four terms: error well under 0.01 cent. */
static float log2_f(float x)
{
    float oct = 0.0f;
    while (x >= 2.0f) { x *= 0.5f; oct += 1.0f; }
    while (x < 1.0f)  { x *= 2.0f; oct -= 1.0f; }
    float y = (x - 1.0f) / (x + 1.0f);
    float y2 = y * y;
    float s = y * (1.0f + y2 * (1.0f / 3.0f + y2 * (1.0f / 5.0f + y2 * (1.0f / 7.0f))));
    return oct + s * 2.88539008f;   /* 2 / ln 2 */
}

#define SCL_LINE_MAX 96

struct scl_parser {
    int16_t *cents;
    char *name_out;
    int name_max;
    int name_done;
    int count_done;
    int note_count;
    int notes_read;
    int failed;
    int line_len;
    int prev_cr;
    char line[SCL_LINE_MAX];
};

static void scl_init(struct scl_parser *p, int16_t *cents, char *name_out, int name_max)
{
    p->cents = cents;
    p->name_out = name_out;
    p->name_max = name_max;
    p->name_done = 0;
    p->count_done = 0;
    p->note_count = 0;
    p->notes_read = 0;
    p->failed = 0;
    p->line_len = 0;
    p->prev_cr = 0;
    if (name_max > 0)
        name_out[0] = '\0';
}

static void scl_feed_line(struct scl_parser *p)
{
    if (p->failed || (p->count_done && p->notes_read >= p->note_count))
        return;

    const char *buf = p->line;
    int line_end = p->line_len;

    /* comment lines start with ! (in column 1, per the format) */
    if (line_end > 0 && buf[0] == '!')
        return;

    if (!p->name_done) {
        int n = line_end;
        if (n > p->name_max - 1)
            n = p->name_max - 1;
        for (int i = 0; i < n; i++)
            p->name_out[i] = buf[i];
        if (p->name_max > 0)
            p->name_out[n] = '\0';
        p->name_done = 1;
        return;
    }

    /* strip leading whitespace; blank lines after the description are skipped */
    int i = 0;
    while (i < line_end && (buf[i] == ' ' || buf[i] == '\t'))
        i++;
    if (i >= line_end)
        return;

    if (!p->count_done) {
        int val = 0, digits = 0;
        while (i < line_end && buf[i] >= '0' && buf[i] <= '9') {
            val = val * 10 + (buf[i] - '0');
            if (val > 1000) {
                p->failed = 1;
                return;
            }
            digits++;
            i++;
        }
        if (!digits || val < 1 || val > TUNE_MAX_NOTES) {
            p->failed = 1;
            return;
        }
        p->note_count = val;
        p->count_done = 1;
        return;
    }

    int sign = 1;
    if (buf[i] == '-') {
        sign = -1;
        i++;
    }
    float intpart = 0.0f;
    int digits = 0;
    while (i < line_end && buf[i] >= '0' && buf[i] <= '9') {
        intpart = intpart * 10.0f + (float)(buf[i] - '0');
        digits++;
        i++;
    }

    float value;
    if (i < line_end && buf[i] == '.') {
        /* cents */
        i++;
        float frac = 0.0f, div = 1.0f;
        while (i < line_end && buf[i] >= '0' && buf[i] <= '9') {
            frac = frac * 10.0f + (float)(buf[i] - '0');
            div *= 10.0f;
            i++;
        }
        value = (float)sign * (intpart + frac / div);
    } else {
        /* ratio n/d, or n alone = n/1; a ratio cannot be negative */
        if (!digits || sign < 0) {
            p->failed = 1;
            return;
        }
        float denom = 1.0f;
        if (i < line_end && buf[i] == '/') {
            i++;
            denom = 0.0f;
            int dd = 0;
            while (i < line_end && buf[i] >= '0' && buf[i] <= '9') {
                denom = denom * 10.0f + (float)(buf[i] - '0');
                dd++;
                i++;
            }
            if (!dd) {
                p->failed = 1;
                return;
            }
        }
        if (intpart < 1.0f || denom < 1.0f) {
            p->failed = 1;
            return;
        }
        value = 1200.0f * log2_f(intpart / denom);
    }

    /* store as whole cents in int16 */
    if (value > 32767.0f) value = 32767.0f;
    if (value < -32768.0f) value = -32768.0f;
    p->cents[p->notes_read] = (int16_t)(value + (value >= 0.0f ? 0.5f : -0.5f));
    p->notes_read++;
}

static void scl_feed_chunk(struct scl_parser *p, const char *chunk, unsigned len)
{
    for (unsigned pos = 0; pos < len && !p->failed; pos++) {
        char c = chunk[pos];
        if (p->prev_cr) {
            p->prev_cr = 0;
            if (c == '\n')
                continue;
        }
        if (c == '\r' || c == '\n') {
            scl_feed_line(p);
            p->line_len = 0;
            if (c == '\r')
                p->prev_cr = 1;
            continue;
        }
        if (p->line_len < SCL_LINE_MAX)
            p->line[p->line_len++] = c;
    }
}

static int scl_finish(struct scl_parser *p)
{
    if (!p->failed && p->line_len > 0) {
        scl_feed_line(p);
        p->line_len = 0;
    }
    if (p->failed || !p->count_done || p->notes_read != p->note_count)
        return 0;
    return p->note_count;
}

__attribute__((unused))
static int parse_scl(const char *buf, unsigned len, int16_t *cents, char *name_out, int name_max)
{
    struct scl_parser p;
    scl_init(&p, cents, name_out, name_max);
    scl_feed_chunk(&p, buf, len);
    return scl_finish(&p);
}

/* load a .scl file, streaming in TUNE_READ_BUF chunks on pcmStreamer */
static int load_scl(struct tune *t)
{
    FIL f;
    zero_fil(&f);
    if (fw_f_open(&f, t->req_path, FA_READ) != FR_OK)
        return 0;

    int16_t new_cents[TUNE_MAX_NOTES];
    char name[TUNE_NAME_MAX];
    for (int i = 0; i < TUNE_NAME_MAX; i++)
        name[i] = '\0';

    struct scl_parser p;
    scl_init(&p, new_cents, name, TUNE_NAME_MAX);

    for (;;) {
        UINT got = 0;
        if (fw_f_read(&f, t->read_buf, TUNE_READ_BUF, &got) != FR_OK) {
            fw_f_close(&f);
            return 0;
        }
        if (!got)
            break;
        scl_feed_chunk(&p, t->read_buf, got);
        if (p.failed || (p.count_done && p.notes_read >= p.note_count))
            break;
    }
    fw_f_close(&f);

    int N = scl_finish(&p);
    if (N < 1)
        return 0;

    /* atomic handoff to audio task */
    t->active = 0;
    __asm__ volatile("dmb" ::: "memory");

    for (int i = 0; i < N; i++)
        t->scl_cents[i] = new_cents[i];
    for (int i = N; i < TUNE_MAX_NOTES; i++)
        t->scl_cents[i] = 0;
    for (int i = 0; i < TUNE_NAME_MAX; i++)
        t->scl_name[i] = name[i];

    t->note_count = (uint8_t)N;
    t->scl_loaded = 1;
    t->scl_state = 1;
    t->list_dirty = 1;
    __asm__ volatile("dmb" ::: "memory");

    if (t->want_mode == TUNE_LOAD_SCL) {
        t->mode = 1;
        __asm__ volatile("dmb" ::: "memory");
        t->active = 1;
    }
    return 1;
}

/* Allami index loading (pcmStreamer only) */
static int load_index(struct tune *t)
{
    uint8_t hdr[TUNE_HDR_SIZE];
    if (!table_read(0, hdr, TUNE_HDR_SIZE))
        return 0;
    if (hdr[0] != 'T' || hdr[1] != 'U' || hdr[2] != 'N' || hdr[3] != '1')
        return 0;
    uint16_t count = (uint16_t)(hdr[4] | (hdr[5] << 8));
    if (count != SCALE_SLOTS)
        return 0;
    if (!table_read(TUNE_HDR_SIZE, t->index, SCALE_SLOTS * 2))
        return 0;
    return 1;
}

/* where Allami's 12 cents for this scale and root are in the table, 0 = none */
static uint32_t cents_at(unsigned scale_id, unsigned root_key)
{
    uint16_t off = 0;
    if (scale_id >= SCALE_SLOTS || !table_read(TUNE_HDR_SIZE + scale_id * 2u, &off, 2))
        return 0;
    if (!off)
        return 0;

    uint16_t root_mask = 0;
    if (!table_read(off, &root_mask, 2))
        return 0;

    if (!(root_mask & (1u << root_key)))
        return 0;

    unsigned skip = 0;
    for (unsigned k = 0; k < root_key; k++)
        skip += (root_mask >> k) & 1u;

    return (uint32_t)off + 2u + skip * 24u;
}

static int load_cents(struct tune *t, unsigned scale_id, unsigned root_key)
{
    int16_t tmp[12];
    for (int i = 0; i < 12; i++)
        tmp[i] = 0;
    uint32_t rec_off = cents_at(scale_id, root_key);
    if (!rec_off || !table_read(rec_off, tmp, 24))
        return 0;

    for (int i = 0; i < 12; i++)
        t->allami_cents[i] = tmp[i];
    return 1;
}

static void init_struct(struct tune *t)
{
    volatile uint8_t *p = (volatile uint8_t *)t;
    for (unsigned i = 0; i < sizeof *t; i++)
        p[i] = 0;
    t->scale_id = 0xff;
    t->root_key = 0xff;
    const char *def = TUNE_SCL_FILE;
    unsigned i = 0;
    while (def[i] && i < TUNE_PATH_MAX - 1u) {
        t->req_path[i] = def[i];
        i++;
    }
    t->req_path[i] = '\0';
    __asm__ volatile("dmb" ::: "memory");
    t->magic = TUNE_MAGIC;
}

/* The Keys cell's own settings store: stock's param get (FUN_08099504) maps cell 0x233 to app + 0x3038 and reads it with
   the plain store lookup (0x08093e9c). Read it directly, and only once the store has entries (it is empty at boot). */
#define KEYS_STORE       (APP_BASE + 0x3038u)
static unsigned keys_get(unsigned param)
{
    const uint8_t *st = KEYS_STORE;
    if (!*(const volatile uint32_t *)(st + 4) || !*(const volatile uint16_t *)(st + 0xa))
        return 0;
    return (unsigned)fw_setting(st, param);
}

#ifdef TUNE_PROBE
static char *pr_num(char *p, int v)
{
    char b[8]; int n = 0;
    if (v < 0) { *p++ = '-'; v = -v; }
    do { b[n++] = (char)('0' + v % 10); v /= 10; } while (v && n < 7);
    while (n) *p++ = b[--n];
    return p;
}
/* row text: A<active> P<path> N<note> R<r0> K<nk> S<keys scale>/<loaded> T<keys root>/<loaded> C<count%1000> */
static void probe_label(struct tune *t)
{
    char *p = t->pr_label;
    *p++ = 'A'; p = pr_num(p, t->active);
    *p++ = 'P'; p = pr_num(p, t->pr_path);
    *p++ = 'N'; p = pr_num(p, t->pr_note);
    *p++ = 'R'; p = pr_num(p, t->pr_r0);
    *p++ = 'K'; p = pr_num(p, t->pr_nk);
    *p++ = 'S'; p = pr_num(p, t->pr_poll_scale); *p++ = '/'; p = pr_num(p, t->scale_id);
    *p++ = 'T'; p = pr_num(p, t->pr_poll_root); *p++ = '/'; p = pr_num(p, t->root_key);
    *p++ = 'C'; p = pr_num(p, (int)(t->pr_count % 1000u));
    *p = 0;
}
#endif

/* GUI task, every frame (theme.c): ZERO FatFs calls. */
void tune_poll(uint8_t *mem)
{
    if (!mem)
        return;
    struct tune *t = (struct tune *)(mem + TUNE_OFFSET);

    if (t->magic != TUNE_MAGIC)
        init_struct(t);

    /* Auto-clear browsing flag if the user left Screen 8 (BACK, PADS, KEYS, etc.) */
    if (t->browsing && APP_BASE[APP_SCREEN_OFF] != SCREEN_BROWSER)
        t->browsing = 0;

    if (!t->list_taken || t->list_dirty) {
        t->list_dirty = 0;
        tune_list_update(t);
        t->list_taken = 1;
    }

    unsigned on = (unsigned)fw_setting(SETTINGS, P_TUNING);
    /* The Keys scale (0x89) and root (0x8a, index 0 = A) live in the Keys settings' cell 0x233, not in the global store:
       read them the way keystrip2.c does, through stock's param get (3.3 pitch 0b: this used to read the global store,
       found 0 and 0, and Allami never had a table). */
    unsigned scale = keys_get(P_KEYS_SCALE);
    unsigned root_key = (keys_get(P_KEYS_ROOT) + 9u) % 12u;
#ifdef TUNE_PROBE
    t->pr_poll_scale = (uint8_t)scale;
    t->pr_poll_root = (uint8_t)root_key;
    probe_label(t);
#endif

    t->want_mode = (uint8_t)on;
    t->want_scale = (uint8_t)scale;
    t->want_root = (uint8_t)root_key;
    t->tuning_on = (uint8_t)(on ? 1 : 0);

    if (on == TUNE_OFF) {
        t->active = 0;
        return;
    }

    if (on == TUNE_LOAD_SCL) {
        if (t->scl_loaded) {
            t->mode = 1;
            __asm__ volatile("dmb" ::: "memory");
            t->active = 1;
        } else {
            t->active = 0;
            if (t->scl_state == 0 && !t->req_scl && t->req_path[0])
                t->req_scl = 1;
        }
        return;
    }

    /* on == TUNE_ALLAMI */
    {
        /* the row says when Allami has nothing for the current Keys scale and root (or its table is bad) */
        uint8_t na = t->index_state == 2u ||
                     (t->index_state == 1u && t->scale_id == scale && t->root_key == root_key && !t->allami_valid);
        if (na != t->allami_na) {
            t->allami_na = na;
            t->list_dirty = 1;
        }
    }
    if (t->index_state == 1 && t->scale_id == scale && t->root_key == root_key) {
        t->mode = 0;
        __asm__ volatile("dmb" ::: "memory");
        t->active = t->allami_valid;
    } else {
        t->active = 0;
    }
}

/* pcmStreamer disk task (b2load_thunk -> tune_disk_step): ALL FatFs reads run here. */
void tune_disk_poll(uint8_t *mem)
{
    if (!mem)
        return;
    struct tune *t = (struct tune *)(mem + TUNE_OFFSET);
    if (t->magic != TUNE_MAGIC)
        return;

    /* 1. Allami index: try ONCE per boot */
    if (t->index_state == 0)
        t->index_state = load_index(t) ? 1u : 2u;

    /* 2. Allami per-maqam cents: load on scale/root change */
    if (t->index_state == 1 && t->want_mode == TUNE_ALLAMI) {
        uint8_t ws = t->want_scale;
        uint8_t wr = t->want_root;
        if (ws != t->scale_id || wr != t->root_key) {
            t->active = 0;
            __asm__ volatile("dmb" ::: "memory");
            int ok = load_cents(t, ws, wr);
            t->allami_valid = (uint8_t)ok;
            t->scale_id = ws;
            t->root_key = wr;
            __asm__ volatile("dmb" ::: "memory");
            if (t->want_mode == TUNE_ALLAMI) {
                t->mode = 0;
                __asm__ volatile("dmb" ::: "memory");
                t->active = (uint8_t)ok;
            }
        }
    }

    /* 3. .scl file load on request */
    if (t->req_scl) {
        t->req_scl = 0;
        if (!load_scl(t))
            t->scl_state = 2;
    }
}

/* Allami: the ratio for r0 semitones, moved by what the table says for the played key (cents[] = pitch classes, from root rk) */
static float allami_ratio(int r0, int cents, int nk, int rk)
{
    float x = (float)(cents - (nk - rk) * 100) * 5.776226505e-04f;   /* ln(2) / 1200 */
    return fw_stock_ratio(r0) * (1.0f + x * (1.0f + x * (0.5f + x * 0.16666667f)));
}

/* PITCH 0f: pitch class of the PLAYED note (absolute), not of note - root: a multisample zone's root (e.g. D) made r0 % 12 pick
   the neighbour key's cents. Out of range -> old behaviour (root C). */
static int key_of(int r0, int note)
{
    int nk = (note >= 0 && note < 128) ? note % 12 : r0 % 12;
    return nk < 0 ? nk + 12 : nk;
}

/* Quarter tones lie half way between two keys: rounding alone takes the wrong one for 235 of the 1,272 scale / root pairs (the table
   tunes the other key to the note). So GEN takes, of the rounded key and its neighbours, the one the table puts nearest to the
   wanted pitch, both measured from the tonic (Allami moves some tonics a few cents). No table: the rounded key. */
int tune_key(unsigned scale, unsigned root_key, int tonic, int want, int key)
{
    int16_t c[12];
    uint32_t at = cents_at(scale, root_key);
    if (!at || !table_read(at, c, 24))
        return key;
    int home = tonic + 50 >= 0 ? (tonic + 50) / 100 : -((-tonic - 50 + 99) / 100), best = key, err = 1 << 30;
    for (int i = 0; i < 4; i++) {                       /* the key itself (it wins a tie), one below, one above; first the tonic's own shift */
        int k = i == 0 ? home : i == 1 ? key : i == 2 ? key - 1 : key + 1;
        int pc = ((k % 12) + 12) % 12, at_c = k * 100 + c[pc] - (pc - (int)root_key) * 100;
        if (i == 0) {
            want += at_c - tonic;
            continue;
        }
        int d = at_c > want ? at_c - want : want - at_c;
        if (d < err) {
            err = d;
            best = k;
        }
    }
    return best;
}

#define MS_NOW (*(const volatile uint32_t *)0x2401f1a4u)

/* a GEN's pitched note is about to sound on this pad (genlive.c gen_tune_note) */
void tune_pad_mark(uint8_t *mem, unsigned pad, unsigned scale, unsigned root_key)
{
    struct tune *t = (struct tune *)(mem + TUNE_OFFSET);
    if (t->magic != TUNE_MAGIC || pad > 15u || scale >= SCALE_SLOTS)
        return;
    t->gp_scale[pad] = (uint8_t)(scale + 1u);
    t->gp_root[pad] = (uint8_t)(root_key % 12u);
    t->gp_ms[pad] = MS_NOW;
}

/* the engine object's pad if a GEN marked it just now, else -1. Its id at + 0x18: bank << 16 | row << 8 | col (glide2.c) */
static int marked_pad(const volatile struct tune *t, const uint8_t *engine)
{
    if (!engine)
        return -1;
    uint32_t id = *(const uint32_t *)(const void *)(engine + 0x18);
    unsigned row = (id >> 8) & 0xffu, col = id & 0xffu, i = row * 4u + col;
    return row < 4u && col < 4u && t->gp_scale[i] && MS_NOW - t->gp_ms[i] <= TUNE_MARK_MS ? (int)i : -1;
}

/* Audio task (scales.c tune_ratio): lockless pitch ratio calculation */
float tune2_ratio(uint8_t *mem, int r0, int note, const uint8_t *engine)
{
#ifdef TUNE_PROBE
    volatile struct tune *t = (volatile struct tune *)(mem + TUNE_OFFSET);
    if (t->magic == TUNE_MAGIC) {
        t->pr_count++;
        t->pr_note = (int16_t)note;
        t->pr_r0 = (int16_t)r0;
        t->pr_path = 0;
    }
#else
    const volatile struct tune *t = (const volatile struct tune *)(mem + TUNE_OFFSET);
#endif
    if (t->magic != TUNE_MAGIC || !t->tuning_on)
        return fw_stock_ratio(r0);
    if (t->want_mode == TUNE_ALLAMI && t->index_state == 1u) {    /* PIT 3b: a GEN's note: its own scale and root, whatever Keys has */
        int pad = marked_pad(t, engine);
        if (pad >= 0) {
            int rk = (int)t->gp_root[pad], nk = key_of(r0, note);
            uint32_t at = cents_at(t->gp_scale[pad] - 1u, (unsigned)rk);
            int16_t c;
            if (!at || !table_read(at + (uint32_t)nk * 2u, &c, 2))
                return fw_stock_ratio(r0);                          /* Allami has nothing for it: the plain keys */
            return allami_ratio(r0, c, nk, rk);
        }
    }
    if (!t->active)
        return fw_stock_ratio(r0);

    if (!t->mode) {
        /* Allami: 12-note pre-adjusted cents */
        int nk = key_of(r0, note);
#ifdef TUNE_PROBE
        t->pr_path = 1;
        t->pr_nk = (uint8_t)nk;
#endif
        return allami_ratio(r0, t->allami_cents[nk], nk, (int)t->root_key);
    }

    /* SCL mode: implicit unison 1/1 = 0 cents at degree 0;
       degrees 1..N are in scl_cents[0..N-1] with period = scl_cents[N-1]. */
#ifdef TUNE_PROBE
    t->pr_path = 2;
#endif
    int N = (int)t->note_count;
    if (N < 1 || N > TUNE_MAX_NOTES)
        return fw_stock_ratio(r0);

    int octave, degree;
    if (r0 >= 0) {
        octave = r0 / N;
        degree = r0 % N;
    } else {
        octave = (r0 - N + 1) / N;         /* floor division */
        degree = r0 - octave * N;
    }

    int period = (int)t->scl_cents[N - 1];
    int deg_cents = degree ? (int)t->scl_cents[degree - 1] : 0;
    float total_cents = (float)(octave * period + deg_cents);

    int semi;
    if (total_cents >= 0.0f)
        semi = (int)(total_cents * 0.01f + 0.5f);
    else
        semi = (int)(total_cents * 0.01f - 0.5f);

    float base = fw_stock_ratio(semi);
    float delta = total_cents - (float)(semi * 100);
    float x = delta * 5.776226505e-04f;
    float corr = 1.0f + x * (1.0f + x * (0.5f + x * 0.16666667f));
    return base * corr;
}

/* Open stock File Browser (Screen 8) filtered to "*.scl" (same pattern as Seq Import "*.mid"). */
void tune2_open_browser(uint8_t *mem, uint8_t *app)
{
    if (!mem || !app)
        return;
    struct tune *t = (struct tune *)(mem + TUNE_OFFSET);
    if (t->magic != TUNE_MAGIC)
        init_struct(t);

    static const char pat[] = "*.scl";
    uint8_t *dst = app + APP_FILTER_OFF;
    for (unsigned i = 0; i < sizeof pat; i++)
        dst[i] = (uint8_t)pat[i];
    app[APP_FILTER_END] = 0;
    t->browsing = 1;
    __asm__ volatile("dmb" ::: "memory");
    fw_set_screen(app, SCREEN_BROWSER, 1, 0);
}

/* File Browser Load intercepted while browsing *.scl: copy path, queue to pcmStreamer, return to Tools. */
void tune2_fb_load(uint8_t *mem, uint8_t *app, const char *path)
{
    if (!mem || !app)
        return;
    struct tune *t = (struct tune *)(mem + TUNE_OFFSET);
    t->browsing = 0;
    if (path && path[0]) {
        unsigned i = 0;
        while (path[i] && i < TUNE_PATH_MAX - 1u) {
            t->req_path[i] = path[i];
            i++;
        }
        t->req_path[i] = '\0';
        t->scl_state = 0;
        __asm__ volatile("dmb" ::: "memory");
        t->req_scl = 1;
        fw_store_set(SETTINGS, P_TUNING, TUNE_LOAD_SCL);
    }
    fw_set_screen(app, SCREEN_TOOLS, 0, 0);
}
