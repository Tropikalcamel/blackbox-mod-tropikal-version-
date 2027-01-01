/*
 * The drum rack (rack.h), bank 2. Addresses: bbmod-rack/TRACE-multisample.md, all from the 3.1.9 disassembly.
 * Nothing here calls the cave; the caller hands in master_block().
 *
 * Tasks: rack_zone_b2, rack_note_b2, rack_block_b2, rack_env2 and rack_audio_tick run in the audio task, the rest in the GUI
 * task. Shared words are single aligned stores; rack_info.id is written last.
 */
#include "rack.h"
#include "env2.h"
#include "glide.h"
#include "tune.h"
#include "synkit.h"
#include "instr.h"
#include "goat.h"
#include "lotar.h"

#define FN(addr) ((addr) | 1u)
typedef int  (*r_setting_fn)(const void *store, unsigned param);
typedef void (*r_set_fn)(void *store, unsigned param, int value);
typedef int  (*r_set_param_fn)(uint8_t *app, void *ref, int id, int value, int extra);
typedef void *(*r_ref_fn)(uint8_t *app, const void *ref);
typedef void (*r_void_fn)(void *a);
typedef void (*r_two_fn)(void *a, const void *b);
typedef void (*r_int_fn)(void *a, int b);
typedef int  (*r_asset_fn)(uint8_t *app, const char *path, const void *ref, int i);
typedef void (*r_eng_del_fn)(uint8_t *eng, uint32_t id, int a, int b, int c);
typedef void (*r_zone_del_fn)(uint32_t zones, uint32_t id);
typedef int  (*r_empty_fn)(const void *str);
typedef const char *(*r_cstr_fn)(const void *str);
typedef int  (*r_empty2_fn)(const void *kbd, char *out);
typedef char *(*r_dir_fn)(char *out, const void *projects, const char *name);
typedef void (*r_prep_fn)(uint8_t *app, const char *path, const void *ref, int multi);
typedef void (*r_screen_fn)(uint8_t *app, int screen, int a, int b);
typedef int  (*r_list_fn)(void *list, unsigned i, char *out);
typedef char *(*r_join_fn)(char *out, unsigned slash, const char *dir, const char *name);
typedef uint32_t (*r_ticks_fn)(void);
typedef void (*r_note_fn)(uint8_t *eng, uint32_t pad, int note, int a4, int vel);
typedef uint32_t (*r_entry_fn)(const void *entry);
typedef float (*r_exp2_fn)(float x);
typedef int  (*r_frames_fn)(const void *buf);
typedef void (*r_chans_fn)(void *buf, float **l, float **r);
typedef void (*r_text_fn)(const char *text, const int32_t *rect, int colour, void *ctx);
typedef void (*r_xml_open_fn)(void *prn, const char *name, int compact);
typedef void (*r_xml_close_fn)(void *prn, int compact);
typedef void (*r_xml_print_fn)(void *prn, const char *fmt, ...);
typedef void *(*r_xml_find_fn)(void *el, const char *name);
typedef int  (*r_xml_int_fn)(void *attr, int *out);

#define fw_setting    ((r_setting_fn)FN(0x08093e9cu))
#define fw_set        ((r_set_fn)FN(0x08093eccu))
#define fw_set_param  ((r_set_param_fn)FN(0x0809fa50u))
#define fw_cell       ((r_ref_fn)FN(0x08098d0cu))
#define fw_pad_info   ((r_ref_fn)FN(0x0809a778u))
#define fw_asset_load ((r_asset_fn)FN(0x0809b3d8u))     /* one file: root = low key = high key = 36 + i */
#define fw_eng_del    ((r_eng_del_fn)FN(0x08070db0u))
#define fw_zone_del   ((r_zone_del_fn)FN(0x0804bb94u))
#define fw_cell_reset ((r_two_fn)FN(0x08093f20u))
#define fw_str_clear  ((r_void_fn)FN(0x08046034u))
#define fw_empty      ((r_empty_fn)FN(0x08046070u))
#define fw_cstr       ((r_cstr_fn)FN(0x080460bau))
#define fw_prep       ((r_prep_fn)FN(0x080a0ac8u))
#define fw_screen     ((r_screen_fn)FN(0x0809eaecu))
#define fw_list_get   ((r_list_fn)FN(0x0804290cu))
#define fw_path_join  ((r_join_fn)FN(0x080431a4u))
#define fw_ticks      ((r_ticks_fn)FN(0x08088d20u))     /* 1 ms */
#define fw_note_on    ((r_note_fn)FN(0x0804c61cu))
#define fw_note_off   ((r_note_fn)FN(0x0804c5d4u))
#define fw_src_len    ((r_entry_fn)FN(0x080636f0u))
#define fw_src_ready  ((r_entry_fn)FN(0x0806371cu))
#define fw_src_rate   ((r_entry_fn)FN(0x0806377cu))
#define fw_cut_voice  ((r_void_fn)FN(0x0806a698u))      /* a short fade, then the voice ends */
#define fw_exp2       ((r_exp2_fn)FN(0x0805f728u))
#define fw_app_post   ((r_two_fn)FN(0x080b5758u))
#define fw_post       ((r_two_fn)FN(0x080aed14u))
#define fw_btn_ctor   ((r_void_fn)FN(0x080a3d34u))
#define fw_btn_text   ((r_two_fn)FN(0x080a3decu))
#define fw_btn_lit    ((r_int_fn)FN(0x080a3e00u))
#define fw_rect       ((r_two_fn)FN(0x080a3758u))
#define fw_hide       ((r_int_fn)FN(0x080ae586u))
#define fw_add_child  ((r_two_fn)FN(0x080aec44u))
#define fw_remove     ((r_two_fn)FN(0x080aec62u))
#define fw_to_front   ((r_two_fn)FN(0x080aec90u))
#define fw_list_clear ((r_void_fn)FN(0x080a4fc2u))
#define fw_list_add   ((void (*)(void *, unsigned, int))FN(0x080a5038u))
#define fw_buf_frames ((r_frames_fn)FN(0x0804d8e8u))
#define fw_buf_chans  ((r_chans_fn)FN(0x0804d944u))
#define fw_dir_list   ((r_void_fn)FN(0x08097b98u))      /* ask the disk task for a folder's list */
#define fw_pad_clear  ((r_ref_fn)FN(0x0809dfa0u))
#define fw_canvas_text ((r_text_fn)FN(0x0808f23cu))
#define fw_xml_open   ((r_xml_open_fn)FN(0x0804b810u))
#define fw_xml_close  ((r_xml_close_fn)FN(0x0804b30cu))
#define fw_xml_print  ((r_xml_print_fn)FN(0x0804b1c4u))
#define fw_xml_first  ((r_xml_find_fn)FN(0x08049ea4u))
#define fw_xml_next   ((r_xml_find_fn)FN(0x08049f10u))
#define fw_xml_attr   ((r_xml_find_fn)FN(0x0804a4c4u))
#define fw_xml_qint   ((r_xml_int_fn)FN(0x0804a03cu))

#define APP          ((uint8_t *)0x24020088u)
#define ENG          ((uint8_t *)0x2400a9c0u)
#define ENG_ZONES    (*(volatile uint32_t *)(ENG + 0xa684u))
#define APP_CELLS    (0x24020088u + 0x1840u)            /* + row * 0xf0 + col * 0x30 */
#define APP_DIRTY    (APP[0x8cc4])
#define APP_SCREEN   (APP[0x8ca4])
#define SCREEN_WAVE  6
#define SCREEN_BROWSE 8
#define SCREEN_PADFX 0x1b             /* a pad's page 3: FX, and the GOAT tab */
#define SCREEN_LOAD 4                 /* an empty pad's load page */
#define ASSETS       576u
#define ASSET(n)     (APP + 0x3078u + (n) * 0x28u)      /* the sample's settings; + 0x10 its path, + 0x20 its id */
#define FILES        ((void *)0x2401f7f4u)              /* the browser's list */
#define FILES_N      (*(volatile uint32_t *)0x2401f7f4u)
#define REF_TAG      0x080eaf38u
#define MSG_TAG      0x080cfba4u

#define P_LEVEL   0x04u
#define P_RES     0x11u
#define P_PITCH   0x5cu
#define P_MODE    0x8bu
#define P_LOOPM   0x8eu
#define P_START   0x8fu
#define P_LENGTH  0x90u
#define P_LOOPS   0x91u
#define P_LOOPE   0x92u
#define P_POLY    0xa0u
#define P_CUT     0xc8u
#define P_ROOT    0xd0u
#define P_AROW    0xe8u
#define P_ACOL    0xe9u
#define P_MULTI   0xeau
#define P_CHOP    0x14du
#define POLY_8    4                  /* the list is 1, 2, 4, 6, 8, 128 */

#define LIST_WAIT   5000u            /* ms for a folder's list */
#define LEN_UNKNOWN 0x10000000u      /* stock's answer (0x0806370a) for a file that is opened but not read yet */
#define FILE_WAIT   8000u            /* ms for one file to open */
#define GONE_WAIT   1000u            /* ms after which a file counts as the new one, though the old one was not seen closing */
#define LONG_TAP    500u                /* ms a slot is held to open Load (Roi, LXR 1f): a tap only plays it */
#define SAY_MS      4000u

#define ID_SLOT     0x7e0u           /* the slot buttons' ids, eight of them */
#define ID_PREV     0x7e8u
#define ID_MENU     0x7eau           /* "...", Save, Load, Copy, Clear */
#define ID_NEXT     0x7e9u
#define ID_SLOTFILE 0x7efu           /* Save slot, Load slot */
#define ID_NAME     0x11u            /* the Waveform page's name box */

struct ref { uint32_t tag; uint16_t id, r; };

static struct ref ref_of(unsigned q)
{
    struct ref f = { REF_TAG, (uint16_t)((q >> 2) << 4 | (q & 3u)), 0 };
    return f;
}

static int q_of(const void *ref)
{
    uint16_t id = *(const uint16_t *)((const uint8_t *)ref + 4);
    unsigned row = (id >> 4) & 15u, col = id & 15u;
    return (id >> 8) == 0 && row < 4u && col < 4u ? (int)(row * 4u + col) : -1;
}

/* What plays a slot: the white keys from C2 (Roi, LXR 1d). The files' own root keys stay 36 + slot, as stock writes them. */
static const uint8_t white[RACK_SLOTS] = { 36, 38, 40, 41, 43, 45, 47, 48 };

int rack_note(unsigned slot) { return white[slot & 7u]; }

unsigned rack_slot(int note)
{
    unsigned i = 0;
    while (i < RACK_SLOTS && white[i] != note)
        i++;
    return i;
}

/* A sequence stores and plays each note with its pad, 0x100 | 0 .. 15 (0x0804f816, 0x0805d056). */
int rack_event_b2(uint8_t *mem, unsigned chan)
{
    return (chan & ~15u) == 0x100u && kit_of(mem, chan & 15u);
}

static uint32_t eng_pad(unsigned q) { return (q >> 2) << 8 | (q & 3u); }
static uint8_t *cell_of(unsigned q) { return (uint8_t *)(APP_CELLS + (q >> 2) * 0xf0u + (q & 3u) * 0x30u); }

static void slot_default(struct rack_slot *s)
{
    static const struct rack_slot d = { 0, 0, 0, 500, {0, 0, 1000, 200}, {0, 500, 0, 200}, 0, 0 };
    *s = d;
}

static void slots_clear(struct rack_state *r)
{
    for (unsigned i = 0; i < RACK_SLOTS; i++) {
        slot_default(&r->slot[i]);
        r->sid[i] = RACK_NOID;
        r->asset[i] = RACK_NOID;
        r->info[i].id = RACK_NOID;
        r->name[i][0] = 0;
    }
}

struct rack_state *rack_get(uint8_t *mem)
{
    if (!mem)
        return 0;
    struct rack_state *r = (struct rack_state *)(mem + RACK_OFFSET);     /* = RACK(mem); spelled out for test_layout.py */
    if (r->magic != RACK_MAGIC) {                       /* master_alloc clears it at boot */
        uint32_t *w = (uint32_t *)r;
        for (unsigned i = 0; i < sizeof *r / 4u; i++)
            ((volatile uint32_t *)w)[i] = 0;
        r->pad = RACK_NONE;
        r->playing = RACK_NONE;
        slots_clear(r);
        r->magic = RACK_MAGIC;
    }
    return r;
}

int rack_is(uint8_t *mem, unsigned q)
{
    return mem && RACK(mem)->magic == RACK_MAGIC && RACK(mem)->pad == q;
}

int kit_of(uint8_t *mem, unsigned q)
{
    return rack_is(mem, q) ? KIT_SAMPLE : q < 16u && sk_is(mem, q) ? KIT_SYNTH : KIT_NONE;
}

const char *kit_name(uint8_t *mem, unsigned q, unsigned slot)
{
    return kit_of(mem, q) == KIT_SYNTH ? sk_name(mem, slot) : RACK(mem)->name[slot & 7u];
}

/* the selected slot of the kit on pad q, and that slot's settings */
static unsigned kit_sel(uint8_t *mem, unsigned q)
{
    return (kit_of(mem, q) == KIT_SYNTH ? SK(mem)->sel : RACK(mem)->sel) & 7u;
}

static struct rack_slot *kit_slot(uint8_t *mem, unsigned q)
{
    return kit_of(mem, q) == KIT_SYNTH ? &SK(mem)->slot[SK(mem)->sel & 7u].s : &RACK(mem)->slot[RACK(mem)->sel & 7u];
}

/* ---- audio task ---- */

static void rack_pad_note(struct rack_state *r, uint8_t *pad, uint8_t *voice, uint8_t *entry, unsigned slot);

/* The pad's note looked up in the sample table (stock 0x08055054, which plays the first sample when no zone fits).
 * *mine = 0: not the rack, the caller asks stock. Returns the slot's sample entry, 0 = silent. */
void *rack_zone_b2(uint8_t *mem, const uint32_t *table, uint32_t pad_id, int note, uint8_t *pad, uint8_t *voice, int *mine)
{
    unsigned q = ((pad_id >> 8) & 3u) * 4u + (pad_id & 3u);
    *mine = 0;
    if (!rack_is(mem, q) || !pad[0x574])
        return 0;
    struct rack_state *r = RACK(mem);
    *mine = 1;
    if (note == 60)                                     /* the pad itself (stock sends 60 for a multisample) */
        note = RACK_NOTE;
    unsigned slot = rack_slot(note);
    if (slot >= RACK_SLOTS || !table || !table[0] || !table[1])
        return 0;
    uint32_t id = r->sid[slot];
    if (id >= ASSETS)
        return 0;
    const uint8_t *z = (const uint8_t *)table[0] + id * 0x14u;
    if (*(const uint32_t *)z != pad_id || !z[0x12] || *(const int16_t *)(z + 8) != RACK_NOTE + (int)slot)
        return 0;                                       /* the sample went away since the GUI task looked */
    uint8_t *entry = (uint8_t *)table[1] + id * 0x34u;
    rack_pad_note(r, pad, voice, entry, slot);
    return entry;
}

static int voice_slot(const struct rack_state *r, const uint8_t *voice)
{
    const uint8_t *entry = *(const uint8_t *const *)(voice + 0xcu);
    if (!entry)
        return -1;
    uint32_t id = *(const uint32_t *)(entry + 0x24u);
    for (unsigned i = 0; i < RACK_SLOTS; i++)
        if (id < ASSETS && r->sid[i] == id)
            return (int)i;
    return -1;
}

static unsigned voice_q(const uint8_t *voice)
{
    uint32_t id = *(const uint32_t *)(voice + 4u);
    return (((id >> 8) & 3u) * 4u + (id & 3u)) & 15u;
}

/* The filter reads its cutoff through a source pointer, and stock (0x0805623c, at every voice start) copies the pad's: a voice
 * then reads the PAD's value, which the rack leaves at 0, and its own is ignored. So the first source is pointed back at the
 * voice's own block, for cutoff and resonance; the other sources (LFO, Env 2, macros) stay as copied. */
#define V_CUT 0x2f0u                    /* the block; its value at +4, its list of sources at +8 */
#define V_RES 0x32cu

/* FILTER and RES are one setting for the whole rack (kept in slot 1), the rest is the slot's own */
static void voice_values(uint8_t *voice, const struct rack_slot *s, const struct rack_slot *all)
{
    *(float *)(voice + 0x36cu) = (float)s->e1[0] * 0.001f;
    *(float *)(voice + 0x374u) = (float)s->e1[1] * 0.001f;
    *(float *)(voice + 0x380u) = (float)s->e1[2] * 0.001f;
    *(float *)(voice + 0x37cu) = (float)s->e1[3] * 0.001f;
    *(float *)(voice + V_CUT + 4u) = (float)all->cut * 0.001f;
    *(float *)(voice + V_RES + 4u) = (float)all->res * 0.001f;
    *(uint32_t *)(voice + V_CUT + 8u) = (uint32_t)(voice + V_CUT);
    *(uint32_t *)(voice + V_RES + 8u) = (uint32_t)(voice + V_RES);
}

/* the pad's loop, the same for every slot, kept inside the file (the reader takes it from the sample entry) */
static void loop_copy(uint8_t *entry, const uint8_t *pad, int32_t len)
{
    int32_t a = *(const int32_t *)(pad + 0xfcu), b = *(const int32_t *)(pad + 0x100u);
    if (b <= 0 || b > len)
        b = len;
    if (a < 0 || a >= b)
        a = 0;
    *(int32_t *)(entry + 0x28u) = a;
    *(int32_t *)(entry + 0x2cu) = b;
    *(uint32_t *)(entry + 0x30u) = *(const uint32_t *)(pad + 0x108u);
}

struct mod_sum {
    struct { const uint32_t *src; float amount; } in[4];
    uint8_t index[4];
    uint32_t n;
    float min, max, last;
};
static const uint32_t one_source[2] = { 0, 0x3f800000u };   /* a modulation source that is always 1 (value at + 4) */

/* Start for a multisample voice: stock adds pad + 0xf8 only for single samples, but evaluates the voice's Start
 * modulation (a part of the file's length) right after this hook. One more source with the value 1 carries ours. */
static void start_set(uint8_t *voice, int32_t start, int32_t len)
{
    struct mod_sum *m = (struct mod_sum *)(voice + 0x1b8u);
    float part = start > 0 && len > 0 ? ((float)(start < len ? start : len - 1) + 0.5f) / (float)len : 0.0f;
    unsigned n = m->n > 4u ? 4u : m->n;
    for (unsigned i = 0; i < n; i++)
        if (m->in[m->index[i] & 3u].src == one_source) {
            m->in[m->index[i] & 3u].amount = part;
            return;
        }
    if (part == 0.0f || n >= 4u)
        return;
    unsigned used = 0, k = 0;
    for (unsigned i = 0; i < n; i++)
        used |= 1u << (m->index[i] & 3u);
    while (used >> k & 1u)
        k++;
    m->in[k].src = one_source;
    m->in[k].amount = part;
    m->index[n] = (uint8_t)k;
    m->n = n + 1u;
}

void rack_note_b2(uint8_t *mem, uint8_t *voice)
{
    if (!mem || RACK(mem)->magic != RACK_MAGIC || RACK(mem)->pad == RACK_NONE || voice_q(voice) != RACK(mem)->pad)
        return;
    struct rack_state *r = RACK(mem);
    int i = voice_slot(r, voice);
    if (i < 0)
        return;
    const struct rack_slot *s = &r->slot[i];
    uint8_t *entry = *(uint8_t **)(voice + 0xcu);
    voice_values(voice, s, &r->slot[0]);
    uint32_t rate = fw_src_rate(entry);
    *(float *)(voice + 0x18u) = (float)rate * (1.0f / 48000.0f);     /* the file's own pitch, whatever the note, root or tuning */
    GV(voice)->offset = (float)s->pitch * 0.001f;                    /* glide's per-voice offset, held still */
    GV(voice)->step = 0.0f;
}

/* With the pad object at hand (the zone stand-in runs before the voice starts): Pos and Choke. */
static void rack_pad_note(struct rack_state *r, uint8_t *pad, uint8_t *voice, uint8_t *entry, unsigned slot)
{
    if (fw_src_ready(entry)) {
        int32_t len = (int32_t)fw_src_len(entry);
        loop_copy(entry, pad, len);
        start_set(voice, *(const int32_t *)(pad + 0xf8u), len);
    }
    int group = r->slot[slot].choke;
    if (group <= 0)
        return;
    unsigned n = *(const uint32_t *)(pad + 0x6cu);
    for (unsigned k = 0; k < n && k < 16u; k++) {
        uint8_t *v = ((uint8_t **)(pad + 0x2cu))[k];
        if (!v || v == voice || !v[0])
            continue;
        int o = voice_slot(r, v);
        if (o >= 0 && r->slot[o].choke == group)
            fw_cut_voice(v + 0x28u);
    }
}

void rack_block_b2(uint8_t *mem, uint8_t *voice, void *buf, const uint8_t *pad)
{
    if (!mem || RACK(mem)->magic != RACK_MAGIC || RACK(mem)->pad == RACK_NONE || !pad[0x574])
        return;
    uint32_t pid = *(const uint32_t *)(pad + 0x18u);
    struct rack_state *r = RACK(mem);
    if ((((pid >> 8) & 3u) * 4u + (pid & 3u)) != r->pad)
        return;
    int i = voice_slot(r, voice);
    if (i < 0)
        return;
    const struct rack_slot *s = &r->slot[i];
    uint8_t *entry = *(uint8_t **)(voice + 0xcu);
    voice_values(voice, s, &r->slot[0]);
    GV(voice)->offset = (float)s->pitch * 0.001f;                    /* the knob is heard while the sound runs */
    GV(voice)->step = 0.0f;
    if (fw_src_ready(entry)) {
        int32_t len = (int32_t)fw_src_len(entry), part = *(const int32_t *)(pad + 0x104u);
        loop_copy(entry, pad, len);
        if (part > 0 && !*(const uint32_t *)(pad + 0x108u) && !pad[0x10cu]
            && *(const int32_t *)(voice + 0x10u) >= *(const int32_t *)(pad + 0xf8u) + part)
            fw_cut_voice(voice + 0x28u);                             /* Length, on a sound without a loop */
    }
    if (s->level != 0) {
        float *ch[2] = {0, 0};
        int n = fw_buf_frames(buf);
        fw_buf_chans(buf, &ch[0], &ch[1]);
        float g = s->level <= -96000 ? 0.0f : fw_exp2((float)s->level * (0.001f / 6.0206f));
        for (int c = 0; c < 2; c++)
            if (ch[c])
                for (int k = 0; k < n; k++)
                    ch[c][k] *= g;
    }
}

/* Env 2's settings for this voice, 1 = from its slot */
int rack_env2(uint8_t *mem, unsigned p, const uint8_t *voice, struct env2_cfg *out)
{
    if (!rack_is(mem, p) || !voice)
        return 0;
    int i = voice_slot(RACK(mem), voice);
    if (i < 0)
        return 0;
    const struct rack_slot *s = &RACK(mem)->slot[i];
    out->atk = (uint16_t)s->e2[0];
    out->dec = (uint16_t)s->e2[1];
    out->sus = (uint16_t)s->e2[2];
    out->rel = (uint16_t)s->e2[3];
    out->loop = out->sync = 0;
    return 1;
}

/* One slot a block, while a file loads always that one: is its file open, how long is it?
 * The disk task opens files later, and until then the sample entry still answers for the file it had before: `gone` tells
 * the loader that the old one is closed. (engine + 0x2c74 = the sample table: { zones, entries }) */
void rack_audio_tick(uint8_t *mem, const uint8_t *engine)
{
    if (!mem || !engine || RACK(mem)->magic != RACK_MAGIC || RACK(mem)->pad == RACK_NONE)
        return;
    struct rack_state *r = RACK(mem);
    unsigned i = (r->job == RACK_FILE ? r->job_slot : r->scan++) & 7u;
    uint32_t id = r->sid[i];
    const uint8_t *entries = *(const uint8_t *const *)(engine + 0x2c74u + 4u);
    if (id >= ASSETS || !entries) {
        r->info[i].id = RACK_NOID;
        return;
    }
    const uint8_t *e = entries + id * 0x34u;
    if (!fw_src_ready(e)) {
        r->info[i].id = RACK_NOID;
        r->gone = 1;
        return;
    }
    uint32_t len = fw_src_len(e);
    if (!len || len >= LEN_UNKNOWN) {                   /* its header is still being read: the rate may be there, the length is not */
        r->info[i].id = RACK_NOID;
        r->gone = 1;
        return;
    }
    r->info[i].len = len;
    r->info[i].rate = fw_src_rate(e);
    r->info[i].id = id;
}

/* ---- the slots' files (GUI task) ---- */

static void say(struct rack_state *r, const char *t)
{
    unsigned i = 0;
    for (; t[i] && i < sizeof r->say - 1u; i++)
        r->say[i] = t[i];
    r->say[i] = 0;
    r->say_until = fw_ticks() + SAY_MS;
}

static void say_n(struct rack_state *r, unsigned n, const char *t)
{
    char b[32];
    unsigned i = 0;
    if (n >= 100u)
        b[i++] = (char)('0' + n / 100u % 10u);
    if (n >= 10u)
        b[i++] = (char)('0' + n / 10u % 10u);
    b[i++] = (char)('0' + n % 10u);
    for (; *t && i < sizeof b - 1u; t++)
        b[i++] = *t;
    b[i] = 0;
    say(r, b);
}

static void refresh(unsigned q)
{
    uint32_t m[6] = { 0x66u, MSG_TAG, 0, 0, 0, 0 };
    m[2] = ref_of(q).id;
    fw_app_post(APP + 0x30, m);
}

/* "3 HATC" from "HAT CL.wav": the slot's number and four letters of its file's name, without spaces, _ and -. A button
 * is 78 pixels wide and a letter 12: six fit. */
static void slot_name(char *out, unsigned i, const char *path)
{
    const char *base = path;
    for (const char *p = path; *p; p++)
        if (*p == '\\' || *p == '/' || *p == ':')
            base = p + 1;
    unsigned n = 0;
    out[n++] = (char)('1' + i);
    out[n++] = ' ';
    for (; *base && *base != '.' && n < 6u; base++)
        if (*base != ' ' && *base != '_' && *base != '-')
            out[n++] = *base;
    out[n] = 0;
}

/* Read the app's sample table again: which sample is in which slot. 576 rows, on events only. */
static void slots_scan(struct rack_state *r)
{
    unsigned q = r->pad;
    uint32_t sid[RACK_SLOTS];
    if (q >= 16u)
        return;
    for (unsigned i = 0; i < RACK_SLOTS; i++)
        sid[i] = RACK_NOID;
    uint16_t at[RACK_SLOTS];
    for (unsigned n = 0; n < ASSETS; n++) {
        uint8_t *a = ASSET(n);
        if (fw_empty(a + 0x10) || fw_setting(a, P_AROW) != (int)(q >> 2) || fw_setting(a, P_ACOL) != (int)(q & 3u))
            continue;
        unsigned i = (unsigned)(fw_setting(a, P_ROOT) - RACK_NOTE);
        if (i >= RACK_SLOTS || sid[i] != RACK_NOID)
            continue;
        sid[i] = *(uint32_t *)(a + 0x20);
        at[i] = (uint16_t)n;
    }
    for (unsigned i = 0; i < RACK_SLOTS; i++) {
        if (sid[i] == RACK_NOID) {
            r->asset[i] = RACK_NOID;
            r->name[i][0] = (char)('1' + i);
            r->name[i][1] = 0;
        } else {
            r->asset[i] = at[i];
            slot_name(r->name[i], i, fw_cstr(ASSET(at[i]) + 0x10));
        }
        r->sid[i] = sid[i];
    }
    /* the Waveform screen draws the pad's first sample: hand it the selected slot's */
    struct ref f = ref_of(q);
    *(uint32_t *)fw_pad_info(APP, &f) = r->sid[r->sel & 7u];
}

static void slot_remove(struct rack_state *r, unsigned i)
{
    uint32_t id = r->sid[i], zones = ENG_ZONES;
    unsigned n = r->asset[i];
    r->sid[i] = RACK_NOID;
    if (id < ASSETS && zones) {                         /* as 0x0804c3a8 does for a whole pad */
        fw_eng_del(ENG, id, 0, 0, 0);
        fw_zone_del(zones, id);
    }
    if (n < ASSETS) {                                   /* as 0x0809df18 */
        uint8_t *a = ASSET(n), type[4] = { 1, 0, 0, 0 };
        fw_cell_reset(a, type);
        fw_str_clear(a + 0x10);
        *(uint32_t *)(a + 0x18) = 0;
        *(uint32_t *)(a + 0x1c) = 0;
        *(uint32_t *)(a + 0x20) = RACK_NOID;
    }
    r->asset[i] = RACK_NOID;
    r->name[i][0] = (char)('1' + i);
    r->name[i][1] = 0;
}

static int slot_load(struct rack_state *r, unsigned i, const char *path)
{
    struct ref f = ref_of(r->pad);
    slot_remove(r, i);
    r->gone = 0;
    r->info[i].id = RACK_NOID;
    int ok = fw_asset_load(APP, path, &f, (int)i);
    slots_scan(r);
    APP_DIRTY = 1;
    return ok && r->sid[i] != RACK_NOID;
}

static int is_wav(const char *s)
{
    unsigned n = 0;
    while (s[n])
        n++;
    return n > 4u && s[0] != '\\' && s[n - 4u] == '.' && (s[n - 3u] | 32) == 'w' && (s[n - 2u] | 32) == 'a' && (s[n - 1u] | 32) == 'v';
}

static void copy(char *to, const char *from, unsigned size)
{
    unsigned i = 0;
    for (; from[i] && i < size - 1u; i++)
        to[i] = from[i];
    to[i] = 0;
}

/* Stand-in for stock's "give this pad a sample" (0x080a0ac8): the browser's Load (multi 0) and Load All (1).
 * 1 = the pad is the rack and this did it. */
int rack_load_b2(uint8_t *mem, uint8_t *app, const char *path, const void *ref, int multi)
{
    struct rack_state *r = rack_get(mem);
    int q = q_of(ref);
    if (!r || q < 0 || !rack_is(mem, (unsigned)q))
        return 0;
    r->skipped = 0;
    r->say_until = 0;
    r->job_at = fw_ticks();
    if (*(uint16_t *)(app + 0xedc8u) == *(const uint16_t *)((const uint8_t *)ref + 4))
        app[0xedccu] = 0;                               /* as stock's load: nothing previewed is left on the pad */
    if (!multi) {
        r->all = 0;
        r->job_slot = r->sel & 7u;
        r->job = slot_load(r, r->job_slot, path) ? RACK_FILE : RACK_IDLE;
        if (r->job == RACK_IDLE)
            say(r, "No room for this sample");
    } else {
        uint8_t *child = (uint8_t *)path - 0xaca;       /* the browser: the path handed in is its folder */
        char row[256];
        for (unsigned i = 0; i < RACK_SLOTS; i++)
            slot_remove(r, i);
        r->all = 1;
        r->job_slot = 0;
        r->job_item = 0;
        r->job = RACK_NEXT;
        if (fw_list_get(FILES, *(uint32_t *)(child + 0x6e8), row) && row[0] == '\\') {
            char *dir = (char *)child + 0xaca, in[256];              /* on a folder: go into it, as its button does (0x080b334c) */
            if (dir[0]) {
                fw_path_join(in, sizeof in, dir, row);
                copy(dir, in, 256u);
            } else {
                copy(dir, row, 256u);
            }
            child[0xcca] = 0;
            FILES_N = 0;
            fw_dir_list(child + 0xaca);
            r->job = RACK_LIST;
            r->list_n = 0;
        }
        copy(r->dir, path, sizeof r->dir);              /* after the browser went into the folder */
    }
    fw_screen(app, SCREEN_WAVE, 0, 0);
    refresh((unsigned)q);
    return 1;
}

/* The browser plays the file under the cursor and, for the pad it was opened for, empties the pad and puts the file there
 * (0x080a1612, 0x080a11d8). A rack would lose all its slots: 1 = leave the pad alone (the file is still heard on 0x401). */
int rack_keep_b2(uint8_t *mem, uint32_t pad_id)
{
    return rack_is(mem, ((pad_id >> 8) & 0xffu) * 4u + (pad_id & 0xffu)) && !(pad_id >> 16) && (pad_id & 0xffu) < 4u;
}

/* 1 = the pad the screens are on is the rack */
int rack_keys_b2(uint8_t *mem, const uint8_t *app)
{
    int q = q_of(app + 0x10u);
    return q >= 0 && kit_of(mem, (unsigned)q);
}

/* Stand-in for Load All's file by file loads: the rack does them itself (rack_poll). 1 = leave this one out. */
int rack_all_b2(uint8_t *mem, const void *ref)
{
    int q = q_of(ref);
    return q >= 0 && rack_is(mem, (unsigned)q);
}

static void job_end(struct rack_state *r)
{
    r->job = RACK_IDLE;
    slots_scan(r);
    if (r->skipped)
        say_n(r, r->skipped, r->all ? " skipped: over 10 s or bad" : "");
    refresh(r->pad);
}

/* Load All, one file at a time in name order: a file longer than 10 s gives its slot to the next one. */
static void job_step(struct rack_state *r)
{
    uint32_t now = fw_ticks();
    char row[256], path[256];
    if (r->job == RACK_LIST) {                          /* the folder's list arrives from the disk task */
        uint32_t n = FILES_N;
        if (n != r->list_n) {
            r->list_n = n;
            r->job_at = now;
        } else if (n && now - r->job_at > 250u) {
            r->job = RACK_NEXT;
        } else if (now - r->job_at > LIST_WAIT) {
            r->job = RACK_IDLE;
            say(r, "No samples in this folder");
        }
        return;
    }
    if (r->job == RACK_NEXT) {
        if (APP_SCREEN == SCREEN_BROWSE && now - r->job_at > 1000u) {   /* the browser is open again: its list is another one */
            job_end(r);
            return;
        }
        while (r->job_slot < RACK_SLOTS && fw_list_get(FILES, r->job_item, row)) {
            r->job_item++;
            if (!is_wav(row))
                continue;
            const char *p = row;
            if (r->dir[0]) {
                fw_path_join(path, sizeof path, r->dir, row);
                p = path;
            }
            if (!slot_load(r, r->job_slot, p)) {
                say(r, "No room for more samples");
                job_end(r);
                return;
            }
            r->job = RACK_FILE;
            r->job_at = now;
            return;
        }
        job_end(r);
        return;
    }
    unsigned i = r->job_slot & 7u;                      /* RACK_FILE */
    const struct rack_info *f = &r->info[i];
    int bad = 0;
    if (f->id == r->sid[i] && f->rate && (r->gone || now - r->job_at > GONE_WAIT)) {
        bad = f->len > f->rate * RACK_SECS;
    } else if (now - r->job_at > FILE_WAIT) {
        bad = 1;
    } else {
        return;
    }
    if (bad) {
        slot_remove(r, i);
        if (r->skipped < 255u)
            r->skipped++;
    }
    if (r->all == 2) {                                  /* a kit's slot: kit_step goes on */
        if (bad)
            r->kit_skip++;
        r->skipped = 0;
        r->job = RACK_IDLE;
        return;
    }
    if (!r->all) {
        if (bad)
            say(r, f->rate ? "Over 10 s: not loaded" : "Not loaded");
        r->skipped = 0;
        job_end(r);
        return;
    }
    if (!bad)
        r->job_slot++;
    r->job = RACK_NEXT;
}

/* what the kit job (below) is waiting for */
enum { JOB_RACK, JOB_SYNTH, JOB_INS, JOB_PULSE };                  /* kit_synth: whose file it is */
enum { KIT_IDLE, KIT_ASK, KIT_WRITE, KIT_BROWSE, KIT_HEAD, KIT_LINE, KIT_CHECK, KIT_FILE };
static void kit_step(struct rack_state *r);

/* Every GUI frame (dynmem.c dyn_poll) */
void rack_poll(uint8_t *mem)
{
    struct rack_state *r = rack_get(mem);
    sk_poll(mem);
    if (r && r->kit != KIT_IDLE && r->kit_synth != JOB_RACK) {
        if (r->kit_synth == JOB_SYNTH && SK(mem)->pad == RACK_NONE)
            r->kit = KIT_IDLE;
        else
            kit_step(r);
    }
    if (!r || r->pad == RACK_NONE)
        return;
    const uint8_t *c = cell_of(r->pad);
    if (fw_setting(c, P_MULTI) != 1 || fw_setting(c, P_MODE) != 0) {     /* the pad became something else */
        if (r->fromfile && ++r->fresh & 7u)             /* a project is being put in place: 16 s instead of 2 */
            return;
        if (++r->bad >= 120u) {
            r->fromfile = 0;
            r->pad = RACK_NONE;
            r->job = RACK_IDLE;
            slots_clear(r);
        }
        return;
    }
    if (r->fromfile) {
        r->fromfile = 0;
        r->fresh = 60;                                  /* the slots' files: read a moment later */
    }
    r->bad = 0;
    if (r->kit != KIT_IDLE && r->kit_synth == JOB_RACK)
        kit_step(r);
    if (r->job != RACK_IDLE)
        job_step(r);
    else if (++r->fresh >= 90u) {                       /* 1.5 s: a project load, an undo, stock's own edits */
        r->fresh = 0;
        slots_scan(r);
    }
}

/* ---- the Mode list ---- */

int rack_mode_b2(uint8_t *mem, uint8_t *app, void *ref, int pos)
{
    struct rack_state *r = rack_get(mem);
    int q = q_of(ref);
    if (!r || q < 0)
        return 0;
    if (pos != POS_RACK) {
        if (r->pad == (unsigned)q) {
            struct ref f = ref_of((unsigned)q);
            fw_pad_clear(app, &f);                       /* its samples go with it: another mode can't use eight */
            r->pad = RACK_NONE;
            r->job = RACK_IDLE;
            slots_clear(r);
        }
        return 0;
    }
    if (r->pad == (unsigned)q)
        return 1;
    if (r->pad != RACK_NONE) {                          /* one rack per project */
        char t[] = "The rack is on pad 00";
        unsigned n = r->pad + 1u;
        t[19] = (char)(n >= 10u ? '1' : '0' + n);
        t[20] = (char)(n >= 10u ? '0' + n - 10u : 0);
        say(r, t);
        return 1;
    }
    slots_clear(r);
    r->sel = 0;
    r->bad = 0;
    r->fromfile = 0;
    fw_prep(app, "Drum Rack", ref, 1);                  /* an empty multisample pad, as stock's own Load All starts */
    fw_set(cell_of((unsigned)q), P_CHOP, 0);
    fw_set_param(app, ref, P_POLY, POLY_8, 0);
    r->pad = (uint8_t)q;
    slots_scan(r);
    return 1;
}

/* ---- the empty pad's load page (view 0x080beaac, vtable 0x080f1558): Drum as a third choice next to 1x and Multi ----
 * Stock: button 0xe6 opens the list of setting 0x109, a choice comes back as msg 0x3c {index, 0x109}, Load is button 0x5e.
 * Here: the list gets a third entry, stock is told "1x" for it, the button says Drum, and Load makes the pad a rack and
 * shows its slots instead of the file browser. */
#define LP_CHOICE   0x82cu           /* the 1x / Mx button */
#define LP_CELL     0xa20u
#define LP_REF      0xa1cu
#define LP_BUSY     0xa24u           /* recording */
#define LP_MULTI    0xb058u
#define LP_LIST     0xb16cu          /* the list; + 0x30 hidden */
#define LP_TEXT     0x65u            /* a button's text */
#define P_1X_MULTI  0x109u
#define fw_names    ((const char *const *(*)(unsigned))FN(0x0808e278u))
#define fw_view_msg ((int (*)(uint8_t *, const void *))FN(0x080beeb8u))
#define fw_list_fill ((void (*)(uint8_t *, const char *const *, int))FN(0x080bd398u))
#define fw_list_lit ((r_int_fn)FN(0x080bd74eu))

static int same(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

enum { LOAD_DRUM, LOAD_SYNTH, LOAD_INS };                          /* load_synth */
#define LOAD_TO_WAVE (0xf4d0u - 0x3010u)                         /* both pages are parts of stock's one screen object */
static void ins_tap(uint8_t *mem, struct rack_state *r, unsigned q, unsigned slot, uint8_t *view, int load);

static unsigned load_pad(const struct rack_state *r)             /* where the chosen kind of kit already is */
{
    if (r->load_synth == LOAD_INS)
        return RACK_NONE;
    return r->load_synth ? SK((uint8_t *)r - RACK_OFFSET)->pad : r->pad;
}

static int load_drum(const struct rack_state *r, const uint8_t *view)
{
    return r->load_cell && r->load_cell == *(const uint16_t *)(view + LP_CELL) + 1u;
}

void rack_load_tick(uint8_t *mem, uint8_t *view)
{
    struct rack_state *r = rack_get(mem);
    if (!r || !r->load_cell)
        return;
    const char *t = r->load_synth == LOAD_INS ? "Instr" : r->load_synth ? "SynKit" : "Drum";
    if (!load_drum(r, view) || view[LP_BUSY] || load_pad(r) != RACK_NONE) {
        if (load_drum(r, view) && !view[LP_BUSY])
            fw_btn_text(view + LP_CHOICE, "1x");
        r->load_cell = 0;                                /* another pad, a recording, or the rack exists now */
        return;
    }
    if (!same((const char *)view + LP_CHOICE + LP_TEXT, t))
        fw_btn_text(view + LP_CHOICE, t);           /* stock's refresh writes 1x */
}

/* Synth on the load page (Roi, 2026-12-31): the page's own list asks LXR or GOAT. LXR is a drum voice at once, GOAT is a drum from
 * a file: it opens the browser (its back arrow comes back here). */
int rack_load_ask(uint8_t *mem, uint8_t *view, const uint16_t *msg, unsigned id)
{
    static const char *const three[3] = { "LXR", "GOAT", "LOTAR" };
    struct rack_state *r = rack_get(mem);
    int q = q_of(view + LP_REF);
    const uint32_t *arg = (const uint32_t *)(const void *)msg;
    if (!r || q < 0 || view[LP_BUSY])
        return 0;
    if (msg[0] == 2u && arg[3] == id) {
        unsigned v = DYN_LXR_VOICE(mem)[q];
        uint32_t m[6] = { arg[0], arg[1], arg[2], 0xe6u, arg[4], arg[5] };
        if (view[LP_LIST + 0x30u] || r->load_ask)        /* else 1x's list is open: it becomes this one */
            fw_view_msg(view, m);
        r->load_ask = !view[LP_LIST + 0x30u];
        if (r->load_ask) {
            fw_list_fill(view + LP_LIST, three, 3);
            fw_list_lit(view + LP_LIST, v == LOTAR_MODEL ? 2 : v == GOAT_MODEL ? 1 : v ? 0 : -1);
            for (unsigned i = 0; i < 3u; i++) {          /* under Synth instead of under 1x */
                uint8_t *b = view + LP_LIST + 0x34u + i * 0xa0u;
                int32_t rc[4] = { 180, *(const int32_t *)(b + 8), 140, *(const int32_t *)(b + 16) };
                fw_rect(b, rc);
            }
            fw_btn_lit(view + LP_CHOICE, 0);
        }
    } else if (r->load_ask && !view[LP_LIST + 0x30u] && (msg[0] == 0x3cu || msg[0] == 0x3du) && arg[4] == P_1X_MULTI) {
        uint32_t m[6] = { arg[0], arg[1], arg[2], view[LP_MULTI] ? 1u : 0u, arg[4], arg[5] };
        r->load_ask = 0;
        fw_view_msg(view, m);                            /* it closes; 1x or Multi stays as it was */
        if (arg[3] == 0u)
            return 2;
        r->load_cell = 0;
        if (arg[3] == 2u)
            return 3;
        return 4;                                        /* GOAT: open Screen 6 with built-in Taarija default */
    } else {
        return 0;
    }
    return 1;
}

int rack_load_asks(uint8_t *mem, const uint8_t *view)
{
    struct rack_state *r = rack_get(mem);
    if (r && view[LP_LIST + 0x30u])
        r->load_ask = 0;
    return r && r->load_ask;
}

int rack_load_msg(uint8_t *mem, uint8_t *view, const uint16_t *msg)
{
    struct rack_state *r = rack_get(mem);
    int q = q_of(view + LP_REF);
    const uint32_t *arg = (const uint32_t *)(const void *)msg;       /* + 0xc, + 0x10 */
    if (!r || q < 0 || view[LP_BUSY])
        return 0;
    if (msg[0] == 2u && arg[3] == 0xe6u) {
        r->load_ask = 0;
        fw_view_msg(view, msg);
        const char *const *n = fw_names(P_1X_MULTI);
        if (view[LP_LIST + 0x30u] || !n)
            return 1;                                    /* it closed */
        struct sk_state *s = sk_get(mem);
        const char *five[5] = { n[0], n[1], r->load_name, s->load_name, "Instrument" };
        copy(s->load_name, "Synth Kit", sizeof s->load_name);
        if (s->pad != RACK_NONE && s->pad != (unsigned)q) {
            unsigned p = s->pad + 1u, i = 10;
            copy(s->load_name, "Synth pad ", sizeof s->load_name);
            if (p >= 10u)
                s->load_name[i++] = '1';
            s->load_name[i++] = (char)('0' + p % 10u);
            s->load_name[i] = 0;
        }
        copy(r->load_name, "Drum", sizeof r->load_name);
        if (r->pad != RACK_NONE && r->pad != (unsigned)q) {          /* one rack per project: say where it is */
            unsigned p = r->pad + 1u, i = 9;
            copy(r->load_name, "Drum pad ", sizeof r->load_name);
            if (p >= 10u)
                r->load_name[i++] = '1';
            r->load_name[i++] = (char)('0' + p % 10u);
            r->load_name[i] = 0;
        }
        fw_list_fill(view + LP_LIST, five, 5);
        fw_list_lit(view + LP_LIST, load_drum(r, view) ? 2 + r->load_synth : view[LP_MULTI] ? 1 : 0);
        return 1;
    }
    if ((msg[0] == 0x3cu || msg[0] == 0x3du) && arg[4] == P_1X_MULTI) {
        r->load_cell = 0;
        if (arg[3] < 2u || arg[3] > 4u)
            return 0;
        r->load_synth = (uint8_t)(arg[3] - 2u);
        if (load_pad(r) == RACK_NONE)
            r->load_cell = (uint16_t)(*(const uint16_t *)(view + LP_CELL) + 1u);
        uint32_t m[6] = { arg[0], arg[1], arg[2], 0, arg[4], arg[5] };
        fw_view_msg(view, m);                            /* 1x for stock: it knows two choices */
        return 1;
    }
    if (msg[0] == 2u && arg[3] == 0x5eu && load_drum(r, view)) {
        struct ref f = ref_of((unsigned)q);
        if (r->load_synth == LOAD_INS) {
            ins_tap(mem, r, (unsigned)q, IN_PAD, view + LOAD_TO_WAVE, 1);
            return 1;
        }
        r->load_cell = 0;
        if (r->load_synth) {
            sk_make(mem, (unsigned)q);
            fw_screen(APP, SCREEN_WAVE, 0, 0);
            refresh((unsigned)q);
            return 1;
        }
        if (rack_mode_b2(mem, APP, &f, POS_RACK)) {
            if (APP_SCREEN != SCREEN_WAVE)               /* stock's fw_prep goes there itself, before the pad is a rack ... */
                fw_screen(APP, SCREEN_WAVE, 0, 0);
            refresh((unsigned)q);                        /* ... so that screen is read again */
        }
        return 1;
    }
    return 0;
}

/* ---- the selected slot's settings ---- */

static int16_t *half_of(struct rack_slot *s, unsigned id)
{
    switch (id) {
    case P_CUT:       return &s->cut;
    case P_RES:       return &s->res;
    case 0x3c:        return &s->e1[0];
    case 0x3e:        return &s->e1[1];
    case 0x3f:        return &s->e1[2];
    case 0x40:        return &s->e1[3];
    case P_ENV2_ATK:  return &s->e2[0];
    case P_ENV2_DEC:  return &s->e2[1];
    case P_ENV2_SUS:  return &s->e2[2];
    case P_ENV2_REL:  return &s->e2[3];
    }
    return 0;
}

int rack_value(uint8_t *mem, unsigned q, unsigned id, int *out)
{
    struct rack_slot *s = (id == P_CUT || id == P_RES) && rack_is(mem, q) ? &RACK(mem)->slot[0] : kit_slot(mem, q);
    int16_t *h = half_of(s, id);
    if (id == P_LEVEL)
        *out = s->level;
    else if (id == P_PITCH)
        *out = s->pitch;
    else if (h)
        *out = *h;
    else
        return 0;
    return 1;
}

static int limit(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

int rack_edit(uint8_t *mem, unsigned q, unsigned id, int v)
{
    struct rack_slot *s = kit_slot(mem, q);
    int16_t *h = half_of(s, id);
    if (id == P_LEVEL)
        s->level = limit(v, -96000, 12000);
    else if (id == P_PITCH)
        s->pitch = limit(v, -24000, 24000);
    else if ((id == P_CUT || id == P_RES) && kit_of(mem, q) == KIT_SYNTH)       /* the slot's own (Roi, LXR 1g) */
        *h = (int16_t)limit(v, id == P_CUT ? -1000 : 0, 1000);
    else if (id == P_CUT || id == P_RES)                /* the whole rack: every slot is saved with it */
        for (unsigned i = 0; i < RACK_SLOTS; i++)
            *half_of(&RACK(mem)->slot[i], id) = (int16_t)limit(v, id == P_CUT ? -1000 : 0, 1000);
    else if (h)
        *h = (int16_t)limit(v, 0, 1000);
    else
        return 0;
    APP_DIRTY = 1;
    return 1;
}

/* The pad screen's knob list. Main: the slot's eight; Pos: the pad's own five (stock leaves it empty for a multisample). */
void rack_pages(uint8_t *mem, unsigned q, uint32_t *list, int page, int env2, const void *cell)
{
    static const uint16_t main1[8] = { P_LEVEL, P_CUT, P_PITCH, P_RES, 0x3c, 0x3e, 0x3f, 0x40 };
    static const uint16_t main2[4] = { P_ENV2_ATK, P_ENV2_DEC, P_ENV2_SUS, P_ENV2_REL };
    static const uint16_t pos[5] = { P_LOOPM, P_START, P_LENGTH, P_LOOPS, P_LOOPE };
    if (page == 0) {
        fw_list_clear(list);
        for (unsigned k = 0; k < 8u; k++) {
            unsigned id = env2 && k >= 4u ? main2[k - 4u] : main1[k];
            int v = 0;
            rack_value(mem, q, id, &v);
            fw_list_add(list, id, v);
        }
    } else if (page == 1) {
        fw_list_clear(list);
        for (unsigned k = 0; k < 5u; k++)
            fw_list_add(list, pos[k], fw_setting(cell, pos[k]));
    }
}

const char *rack_choke_name(uint8_t *mem, unsigned q)
{
    static const char *const n[RACK_CHOKES + 1] = { "Choke: Off", "Choke: 1", "Choke: 2", "Choke: 3", "Choke: 4" };
    return n[limit(kit_slot(mem, q)->choke, 0, RACK_CHOKES)];
}

void rack_choke_step(uint8_t *mem, unsigned q)
{
    struct rack_slot *s = kit_slot(mem, q);
    s->choke = (int16_t)(s->choke >= RACK_CHOKES ? 0 : s->choke + 1);
    APP_DIRTY = 1;
}

/* ---- the Waveform screen: eight slots ---- */

#define VIEW_WAVE     0x38u
#define VIEW_PAD      0x29cu
#define VIEW_POPUP    0x23fcu        /* the Mode list */
#define VIEW_PICKER   0x3b20u        /* the 16 pads behind the grid icon */
#define WAVE_DIRTY    0x32u
static const uint16_t wave_knobs[4] = { 0x670, 0xc30, 0x950, 0xf10 };

static void slot_select(struct rack_state *r, unsigned i)
{
    if (r->sel == i)
        return;
    r->sel = (uint8_t)i;
    struct ref f = ref_of(r->pad);
    *(uint32_t *)fw_pad_info(APP, &f) = r->sid[i];
    refresh(r->pad);
}

static void kit_select(uint8_t *mem, unsigned q, unsigned i)
{
    if (kit_of(mem, q) == KIT_SAMPLE) {
        slot_select(RACK(mem), i);
    } else if (SK(mem)->sel != i) {
        sk_select(mem, i);
        refresh(q);
    }
}

/* A slot heard from the screen. The last argument must be 0: with anything else the engine only announces the note, for
 * recording, and the pad never plays it (0x0804f744; LXR 1a to 1c passed the velocity there). */
static void slot_stop(struct rack_state *r)
{
    if (r->playing < RACK_SLOTS)
        fw_note_off(ENG, eng_pad(r->play_q), rack_note(r->playing), 0, 0);
    r->playing = RACK_NONE;
}

#define ID_PLAY 3u                      /* the screens' own play button: stock plays the pad at note 0, which is slot 1 */

static void slot_play(struct rack_state *r, unsigned q, unsigned i)
{
    slot_stop(r);
    r->play_q = (uint8_t)q;
    fw_note_on(ENG, eng_pad(q), rack_note(i), 100, 0);
    r->playing = (uint8_t)i;
}

/* ---- kits: \KITS\<name>.kit ----
 *
 *   BBKIT 1 sample
 *   slot 1 <level> <pitch> <cutoff> <res> <att> <dec> <sus> <rel> <att2> <dec2> <sus2> <rel2> <choke> \KIT\KICK.wav
 *
 * The Synth Kit's: "BBKIT 1 synth", and after <choke> the model (1..6, 0 = empty) and its LXR knobs in <lpad>'s order.
 *
 * One line a slot, the units of <rslot>; "-" = no sample. Lines are read and written a buffer at a time, so a long path costs
 * nothing. The GUI task makes and reads the lines, the disk task (rack_disk_b2) does every file access. The kind in the first
 * line: another kind is refused, not misread. */
enum { REQ_NONE, REQ_NEW, REQ_REPLACE, REQ_ADD, REQ_READ, REQ_FIND };
enum { RET_OK, RET_BAD, RET_EXISTS };
#define SCREEN_KEYBOARD 16
#define KEYBOARD(child)  (*(uint8_t **)((child) + 0xac4u))
#define fw_kbd_text   ((r_two_fn)FN(0x080c42acu))       /* its text; 31 letters */
#define fw_kbd_get    ((r_empty2_fn)FN(0x080c4758u))    /* 1 = Enter, with the text (256 bytes) */
#define fw_project_dir ((r_dir_fn)FN(0x080915a0u))
#define PROJECTS      ((uint8_t *)0x2401f508u)
#define WAVE_TO_BROWSER 0x47e8u                         /* both are parts of stock's one screen object */
static const char kit_head[] = "BBKIT 1 sample\n", synth_head[] = "BBKIT 1 synth\n", ins_head[] = "BBINS 1\n";
#define INS_MAX 0x100000u                               /* a longer file is none of ours */
#define INS(r) ((r)->kit_synth == JOB_INS)              /* the job is an instrument file's (instr.h): in_state says which pad or slot */

static unsigned put(char *to, unsigned n, unsigned size, const char *t)
{
    for (; *t && n < size - 1u; t++)
        to[n++] = *t;
    to[n] = 0;
    return n;
}

static unsigned put_int(char *to, unsigned n, unsigned size, int v)
{
    char b[12];
    unsigned i = sizeof b - 1u, u = v < 0 ? 0u - (unsigned)v : (unsigned)v;
    b[i] = 0;
    do
        b[--i] = (char)('0' + u % 10u);
    while (u /= 10u);
    if (v < 0)
        b[--i] = '-';
    b[--i] = ' ';
    return put(to, n, size, b + i);
}

/* a slot's file from the card's top; stock keeps a file of the project's own folder as ".\name" */
void kit_full_path(char *out, const char *path)
{
    if (path[0] == '.' && (path[1] == '\\' || path[1] == '/')) {
        char dir[256];
        fw_project_dir(dir, PROJECTS, fw_cstr(PROJECTS + 0x394u));
        fw_path_join(out, 256u, dir, path + 2);
    } else {
        copy(out, path, 256u);
    }
}

static uint8_t *mem_of(const struct rack_state *r) { return (uint8_t *)r - RACK_OFFSET; }

static unsigned slot_line(const struct rack_state *r, unsigned i, char *to, unsigned size)
{
    const struct sk_slot *y = &SK(mem_of(r))->slot[i];
    int synth = r->kit_synth == JOB_SYNTH;
    const struct rack_slot *s = synth ? &y->s : &r->slot[i];
    int v[13] = { s->level, s->pitch, s->cut, s->res, s->e1[0], s->e1[1], s->e1[2], s->e1[3],
                  s->e2[0], s->e2[1], s->e2[2], s->e2[3], s->choke };
    char path[256];
    unsigned n = put(to, 0, size, "slot");
    n = put_int(to, n, size, (int)i + 1);
    for (unsigned k = 0; k < 13u; k++)
        n = put_int(to, n, size, v[k]);
    if (synth) {
        n = put_int(to, n, size, y->model);
        for (unsigned k = 0; k < P_LXR_COUNT; k++)
            n = put_int(to, n, size, y->k[k]);
        return put(to, n, size, "\n");
    }
    n = put(to, n, size, " ");
    if (r->asset[i] < ASSETS)
        kit_full_path(path, fw_cstr(ASSET(r->asset[i]) + 0x10));
    else
        copy(path, "-", sizeof path);
    n = put(to, n, size, path);
    return put(to, n, size, "\n");
}

static void request(struct rack_state *r, unsigned what)
{
    r->job_at = fw_ticks();
    __asm__ volatile("dmb" ::: "memory");
    r->kit_req = (uint8_t)what;
}

/* the next part of the file being saved: as many whole lines as fit; 0 = there are none left */
static int write_more(struct rack_state *r)
{
    char line[400];
    unsigned n = 0;
    if (INS(r)) {
        uint8_t *mem = mem_of(r);
        for (;;) {
            struct in_state *in = IN(mem);
            uint8_t phase = in->phase;
            uint16_t at = in->at, sub = in->sub;
            unsigned len = in_write(mem, line, sizeof line);
            if (!len)
                break;
            if (n + len >= sizeof r->kit_buf) {         /* the next part starts with it */
                in->phase = phase;
                in->at = at;
                in->sub = sub;
                break;
            }
            n = put(r->kit_buf, n, sizeof r->kit_buf, line);
        }
        r->kit_n = n;
        return n != 0;
    }
    while (r->kit_slot < RACK_SLOTS) {
        unsigned len = slot_line(r, r->kit_slot, line, sizeof line);
        if (n + len >= sizeof r->kit_buf)
            break;
        n = put(r->kit_buf, n, sizeof r->kit_buf, line);
        r->kit_slot++;
    }
    r->kit_n = n;
    return n != 0;
}

/* "3 word" at *p: past the spaces, the number, and on */
static int take_int(const char **p, int lo, int hi)
{
    const char *s = *p;
    int neg = 0, v = 0;
    while (*s == ' ')
        s++;
    if (*s == '-' && s[1] >= '0' && s[1] <= '9')
        neg = 1, s++;
    for (; *s >= '0' && *s <= '9'; s++)
        if (v < 100000000)
            v = v * 10 + (*s - '0');
    *p = s;
    return limit(neg ? -v : v, lo, hi);
}

static void menu_show(struct rack_state *r, int on)
{
    r->menu_on = (uint8_t)on;
    r->menu_armed = 0;
}

static void kit_end(struct rack_state *r, const char *t)
{
    r->kit = KIT_IDLE;
    if (t)
        say(r, t);
}

/* "\KITS\Name.kit" -> the name offered for the next save */
static void kit_named(struct rack_state *r, const char *path)
{
    const char *base = path;
    for (const char *p = path; *p; p++)
        if (*p == '\\' || *p == '/')
            base = p + 1;
    unsigned i = 0;
    for (; base[i] && base[i] != '.' && i < sizeof r->kit_name - 1u; i++)
        r->kit_name[i] = base[i];
    r->kit_name[i] = 0;
}

static const char *kit_dir(const struct rack_state *r) { return r->kit_synth >= JOB_INS ? "\\INSTRUMENTS" : "\\KITS"; }

static uint8_t *kit_browser(const struct rack_state *r) { return (uint8_t *)r->kit_view + WAVE_TO_BROWSER; }

static void kit_ask_name(struct rack_state *r, uint8_t *view)
{
    uint8_t *kbd = KEYBOARD((uint8_t *)view + WAVE_TO_BROWSER);
    if (!kbd)
        return;
    uint32_t m[6] = { 0xd0u, MSG_TAG, 0, 0, 0, 0 };
    r->kit_view = (uint32_t)view;
    r->kit_seen = 0;
    r->job_at = fw_ticks();
    r->kit = KIT_ASK;
    if (INS(r)) {
        char name[32];
        in_name(mem_of(r), name, sizeof name);
        fw_kbd_text(kbd, name);
    } else {
        fw_kbd_text(kbd, r->kit_name[0] ? r->kit_name : "KIT 1");
    }
    fw_post(view, m);
}

static void kit_browse(uint8_t *mem, struct rack_state *r, uint8_t *view)
{
    r->kit_view = (uint32_t)view;
    char *dir = (char *)kit_browser(r) + 0xaca;
    copy(r->dir, dir, sizeof r->dir);                   /* the browser's folder of samples: put back afterwards */
    copy((char *)APP + 0xe990u, r->kit_synth == JOB_PULSE ? "*.wav" : INS(r) ? "*.ins" : "*.kit", 256u);
    APP[0xea8fu] = 0;
    ((struct tune *)(mem + TUNE_OFFSET))->browsing = TUNE_BROWSE_KIT;     /* no preview, and Load comes to rack_kit_pick */
    __asm__ volatile("dmb" ::: "memory");
    r->kit = KIT_BROWSE;
    r->kit_seen = 0;
    fw_screen(APP, SCREEN_BROWSE, 0, 0);
}

static void browser_back(struct rack_state *r)
{
    char *child = (char *)kit_browser(r);
    copy(child + 0xaca, r->dir, 256u);
    child[0xcca] = 0;                                   /* the file it would look for in there */
}

/* ---- GOAT's pulses: a WAV file for a stroke (goat_pulse.c reads it) ---- */

#define PAD_TO_WAVE (0xf4d0u - 0x732d8u)                /* the pad's pages and the Waveform page, parts of one screen object */

static void pulse_say(struct in_state *in, unsigned what)
{
    in->load_say = (uint8_t)what;                       /* env2_ui.c pulse_button's list */
    in->load_until = (fw_ticks() + SAY_MS) | 1u;
}

void rack_pulse_browse(uint8_t *mem, unsigned q, uint8_t *view)
{
    struct rack_state *r = rack_get(mem);
    struct in_state *in = in_get(mem);
    int pst = DYN_LXR_VOICE(mem)[q] == LOTAR_MODEL ? lotar_pulse_state(mem, q) : goat_pulse_state(mem, q, 0);
    if (!r || r->kit != KIT_IDLE || r->kit_req || r->job != RACK_IDLE) {
        pulse_say(in, 1);
    } else if (pst < 0) {
        pulse_say(in, 2);
    } else {
        r->kit_ask[0] = 0;
        r->kit_synth = JOB_PULSE;
        in->q = (uint8_t)q;
        kit_browse(mem, r, view + PAD_TO_WAVE);
    }
}

static void pulse_pick(uint8_t *mem, const char *file, unsigned n)
{
    struct in_state *in = in_get(mem);
    unsigned mv = DYN_LXR_VOICE(mem)[in->q & 15u];
    if (n <= 4u || file[n - 4u] != '.' || (file[n - 3u] | 32) != 'w')       /* a folder, or Load All */
        pulse_say(in, 3);
    else if (mv == LOTAR_MODEL ? !lotar_pulse_set(mem, in->q, file) : (mv != GOAT_MODEL || !goat_pulse_set(mem, in->q, in->goat_stroke, file)))
        pulse_say(in, 0);
    else
        APP_DIRTY = 1;
    fw_screen(APP, SCREEN_PADFX, 0, 0);
}

void rack_kit_pick(uint8_t *mem, uint8_t *app, const char *path)
{
    struct rack_state *r = rack_get(mem);
    unsigned n = 0;
    while (path && path[n])
        n++;
    if (r && r->kit == KIT_BROWSE) {
        char file[256];
        copy(file, path ? path : "", sizeof file);      /* it may lie in the browser's own folder text */
        browser_back(r);
        r->kit = KIT_IDLE;
        if (r->kit_synth == JOB_PULSE) {
            pulse_pick(mem, file, n);
            return;
        }
        int ins = INS(r), there = ins || (r->kit_synth == JOB_SYNTH ? SK(mem)->pad : r->pad) != RACK_NONE;
        if (n > 4u && file[n - 4u] == '.' && (file[n - 3u] | 32) == (ins ? 'i' : 'k') && there && r->job == RACK_IDLE) {
            copy(r->dir, file, sizeof r->dir);
            r->kit_at = 0;
            r->kit_skip = 0;
            r->kit = KIT_HEAD;
            request(r, REQ_READ);
        } else {
            say(r, ins ? "Pick a file, then Load" : "Pick a kit, then Load");       /* a folder, or Load All */
        }
    }
    fw_screen(app, SCREEN_WAVE, 0, 0);
}

/* the line at the start of the buffer: ends it with 0, answers its length with the newline; 0 = there is no whole line */
static unsigned line_end(struct rack_state *r)
{
    unsigned n = r->kit_n;
    for (unsigned i = 0; i < n; i++)
        if (r->kit_buf[i] == '\n') {
            r->kit_buf[i] = 0;
            if (i && r->kit_buf[i - 1u] == '\r')
                r->kit_buf[i - 1u] = 0;
            return i + 1u;
        }
    if (n && n < sizeof r->kit_buf - 1u) {              /* the last line, without a newline */
        r->kit_buf[n] = 0;
        return n;
    }
    return 0;
}

static void ins_done(struct rack_state *r, const char *t)
{
    in_keep(mem_of(r), r->dir);
    IN(mem_of(r))->from = 0;
    kit_end(r, t);
    refresh(IN(mem_of(r))->q);
}

/* The whole file was read and its sample is there (its path in kit_buf): on to the pad or the slot */
static void ins_put(struct rack_state *r)
{
    uint8_t *mem = mem_of(r);
    const struct in_state *in = IN(mem);
    unsigned i = in->slot & 7u;
    const char *no = in_wrong(mem);                     /* the pad may have changed while the file was read */
    if (no || r->job != RACK_IDLE) {
        kit_end(r, no ? no : "Busy");
        return;
    }
    slot_stop(r);
    if (in->slot == IN_PAD) {
        in_apply_pad(mem);
        ins_done(r, "Instrument loaded");
        return;
    }
    in_apply_slot(mem);
    if (kit_of(mem, in->q) == KIT_SYNTH) {
        ins_done(r, "Instrument loaded");
        return;
    }
    r->kit_skip = 0;
    if (!slot_load(r, i, r->kit_buf)) {
        kit_end(r, "No room for this sample");
        return;
    }
    r->all = 2;
    r->job_slot = (uint8_t)i;
    r->job_at = fw_ticks();
    r->job = RACK_FILE;
    r->kit = KIT_FILE;
}

/* The part of an instrument file in kit_buf: every whole line of it. An empty part is the end. */
static void ins_part(struct rack_state *r)
{
    uint8_t *mem = mem_of(r);
    unsigned n = r->kit_n, at = 0;
    char *b = r->kit_buf;
    if (r->kit_at > INS_MAX) {
        kit_end(r, "Not an instrument");
        return;
    }
    if (!n) {
        const char *no = in_wrong(mem);
        if (no) {
            kit_end(r, no);
        } else if (in_sample(mem, b, 256u)) {
            r->kit = KIT_CHECK;
            request(r, REQ_FIND);
        } else {
            ins_put(r);
        }
        return;
    }
    for (unsigned i = 0; i < n; i++)
        if (b[i] == '\n') {
            b[i] = 0;
            if (i > at && b[i - 1u] == '\r')
                b[i - 1u] = 0;
            in_read(mem, b + at);
            at = i + 1u;
        }
    if (!at) {                                          /* the last line, without a newline; or one far too long: skipped */
        b[n] = 0;
        if (n < sizeof r->kit_buf - 1u)
            in_read(mem, b);
        at = n;
    }
    r->kit_at += at;
    request(r, REQ_READ);
}

static void kit_step(struct rack_state *r)
{
    if (r->kit == KIT_ASK) {
        if (APP_SCREEN == SCREEN_KEYBOARD) {
            r->kit_seen = 1;
            return;
        }
        if (!r->kit_seen) {
            if (fw_ticks() - r->job_at > 1000u)
                r->kit = KIT_IDLE;
            return;
        }
        char name[256];
        if (!fw_kbd_get(KEYBOARD(kit_browser(r)), name) || !name[0]) {
            r->kit = KIT_IDLE;
            return;
        }
        unsigned len = 0;
        for (; name[len]; len++)
            if (name[len] == '\\' || name[len] == '/' || name[len] == ':' || name[len] == '.' || name[len] == '*' || name[len] == '?')
                name[len] = '_';
        while (len && name[len - 1u] == ' ')
            name[--len] = 0;
        if (!len) {
            r->kit = KIT_IDLE;
            return;
        }
        name[31] = 0;                                   /* kit_name's and kit_ask's size */
        len = put(r->dir, put(r->dir, 0, sizeof r->dir, kit_dir(r)), sizeof r->dir, "\\");
        put(r->dir, put(r->dir, len, sizeof r->dir, name), sizeof r->dir, INS(r) ? ".ins" : ".kit");
        if (INS(r)) {
            in_keep(mem_of(r), r->dir);
            in_write_start(mem_of(r));
        } else {
            copy(r->kit_name, name, sizeof r->kit_name);
        }
        r->kit_n = put(r->kit_buf, 0, sizeof r->kit_buf, INS(r) ? ins_head : r->kit_synth ? synth_head : kit_head);
        r->kit_slot = 0;
        r->kit_at = 0;
        r->kit = KIT_WRITE;
        request(r, same(r->kit_ask, name) ? REQ_REPLACE : REQ_NEW);
        r->kit_ask[0] = 0;
        return;
    }
    if (r->kit == KIT_BROWSE) {
        if (APP_SCREEN != SCREEN_BROWSE) {              /* left without a kit */
            browser_back(r);
            r->kit = KIT_IDLE;
            if (r->kit_synth == JOB_PULSE && APP_SCREEN == SCREEN_WAVE)     /* its back arrow goes to the Waveform page */
                fw_screen(APP, SCREEN_PADFX, 0, 0);
        } else if (r->kit_seen < 4u) {                  /* it opens in the folder of the pad's sample (0x080b30ae): on to the kits */
            char *dir = (char *)kit_browser(r) + 0xaca;
            r->kit_seen++;
            if (!same(dir, kit_dir(r))) {
                copy(dir, kit_dir(r), 256u);
                dir[0x200] = 0;                         /* +0xcca: no file to look for */
                fw_dir_list(dir);
            }
        }
        return;
    }
    if (r->kit_req) {                                   /* the disk task has it; without a card it never looks */
        if (fw_ticks() - r->job_at > FILE_WAIT) {
            r->kit_req = REQ_NONE;
            kit_end(r, "No card");
        }
        return;
    }
    if (r->kit == KIT_WRITE) {
        if (r->kit_ret == RET_EXISTS) {
            copy(r->kit_ask, INS(r) ? IN(mem_of(r))->name : r->kit_name, sizeof r->kit_ask);
            kit_end(r, "Exists. Save = replace");
        } else if (r->kit_ret != RET_OK) {
            kit_end(r, "Not saved: card error");
        } else if (write_more(r)) {
            request(r, REQ_ADD);
        } else {
            kit_end(r, INS(r) ? "Instrument saved" : "Kit saved");
        }
        return;
    }
    if (r->kit == KIT_FILE) {
        if (r->job != RACK_IDLE)
            return;
        if (INS(r)) {
            slots_scan(r);
            ins_done(r, r->kit_skip ? "Over 10 s: not loaded" : "Instrument loaded");
            return;
        }
        r->kit = KIT_LINE;
        request(r, REQ_READ);
        return;
    }
    if (r->kit == KIT_CHECK) {
        unsigned i = r->kit_slot;
        if (INS(r)) {
            if (r->kit_ret == RET_OK)
                ins_put(r);
            else
                kit_end(r, "Sample missing");
            return;
        }
        if (r->kit_ret == RET_OK && slot_load(r, i, r->kit_buf)) {
            r->all = 2;
            r->job_slot = (uint8_t)i;
            r->job_at = fw_ticks();
            r->job = RACK_FILE;
            r->kit = KIT_FILE;
            return;
        }
        if (r->kit_skip < 255u)
            r->kit_skip++;
        r->kit = KIT_LINE;
        request(r, REQ_READ);
        return;
    }
    /* a line was read */
    if (r->kit_ret != RET_OK) {
        kit_end(r, "Not read: card error");
        return;
    }
    if (INS(r) && r->kit == KIT_LINE) {
        ins_part(r);
        return;
    }
    unsigned len = line_end(r);
    if (r->kit == KIT_HEAD) {
        char want[sizeof kit_head];
        if (INS(r)) {
            copy(want, ins_head, sizeof ins_head - 1u);
            if (!len || !same(r->kit_buf, want)) {
                kit_end(r, "Not an instrument");
                return;
            }
            in_read_start(mem_of(r));
            r->kit = KIT_LINE;
            r->kit_at += len;
            request(r, REQ_READ);
            return;
        }
        if (r->kit_synth)
            copy(want, synth_head, sizeof synth_head - 1u);
        else
            copy(want, kit_head, sizeof kit_head - 1u); /* without the newline */
        if (!len || !same(r->kit_buf, want)) {
            kit_end(r, r->kit_synth ? "Not a synth kit" : "Not a sample kit");
            return;
        }
        kit_named(r, r->dir);
        slot_stop(r);
        if (r->kit_synth) {
            sk_clear(mem_of(r));
            APP_DIRTY = 1;
            r->kit_ask[0] = 0;
            r->kit = KIT_LINE;
            r->kit_at += len;
            request(r, REQ_READ);
            return;
        }
        for (unsigned i = 0; i < RACK_SLOTS; i++) {
            slot_remove(r, i);
            slot_default(&r->slot[i]);
        }
        slots_scan(r);
        APP_DIRTY = 1;
        r->kit_ask[0] = 0;
        r->kit = KIT_LINE;
        r->kit_at += len;
        request(r, REQ_READ);
        return;
    }
    if (!len) {                                         /* the end */
        r->kit = KIT_IDLE;
        if (r->kit_synth) {
            sk_select(mem_of(r), SK(mem_of(r))->sel);
            refresh(SK(mem_of(r))->pad);
            say(r, "Kit loaded");
            return;
        }
        slots_scan(r);
        refresh(r->pad);
        if (r->kit_skip)
            say_n(r, r->kit_skip, " samples missing");
        else
            say(r, "Kit loaded");
        return;
    }
    r->kit_at += len;
    const char *p = r->kit_buf;
    if (p[0] == 's' && p[1] == 'l' && p[2] == 'o' && p[3] == 't') {
        p += 4;
        int i = take_int(&p, 0, 9) - 1;
        if (i >= 0 && i < (int)RACK_SLOTS) {
            struct sk_slot *y = &SK(mem_of(r))->slot[i];
            struct rack_slot *t = r->kit_synth ? &y->s : &r->slot[i];
            t->level = take_int(&p, -96000, 12000);
            t->pitch = take_int(&p, -24000, 24000);
            t->cut = (int16_t)take_int(&p, -1000, 1000);
            t->res = (int16_t)take_int(&p, 0, 1000);
            for (unsigned k = 0; k < 4u; k++)
                t->e1[k] = (int16_t)take_int(&p, 0, 1000);
            for (unsigned k = 0; k < 4u; k++)
                t->e2[k] = (int16_t)take_int(&p, 0, 1000);
            t->choke = (int16_t)take_int(&p, 0, RACK_CHOKES);
            if (r->kit_synth) {
                int model = take_int(&p, 0, 7) % 7;             /* 7 and up: a type this version does not have */
                for (unsigned k = 0; k < P_LXR_COUNT && *p == ' '; k++)     /* a knob the file does not have keeps its default */
                    y->k[k] = (int16_t)take_int(&p, lxr_min[k], lxr_max[k]);
                __asm__ volatile("dmb" ::: "memory");
                y->model = (uint8_t)model;
                request(r, REQ_READ);
                return;
            }
            while (*p == ' ')
                p++;
            if (*p && !(p[0] == '-' && !p[1])) {
                r->kit_slot = (uint8_t)i;
                copy(r->kit_buf, p, sizeof r->kit_buf); /* the sample's path, for REQ_FIND */
                r->kit = KIT_CHECK;
                request(r, REQ_FIND);
                return;
            }
        }
    }
    request(r, REQ_READ);                               /* an empty slot, or a line of a later version */
}

/* ---- the disk task ---- */

typedef struct { uint32_t _[0x58u / 4u]; } kit_fil;
#define fw_f_open  ((int (*)(kit_fil *, const char *, int))FN(0x08086534u))
#define fw_f_read  ((int (*)(kit_fil *, void *, unsigned, unsigned *))FN(0x08086866u))
#define fw_f_write ((int (*)(kit_fil *, const void *, unsigned, unsigned *))FN(0x08086a06u))
#define fw_f_seek  ((int (*)(kit_fil *, uint64_t))FN(0x08086d96u))
#define fw_f_close ((int (*)(kit_fil *))FN(0x08086d76u))
#define fw_f_mkdir ((int (*)(const char *))FN(0x08087558u))
#define FA_READ       1
#define FA_WRITE      2
#define FA_WRITE_NEW  10                                /* write, create always */

static int kit_open(kit_fil *f, const char *path, int how)
{
    volatile uint32_t *w = f->_;
    for (unsigned i = 0; i < 0x58u / 4u; i++)
        w[i] = 0;
    return fw_f_open(f, path, how) == 0;
}

void rack_disk_b2(uint8_t *mem)
{
    struct rack_state *r = RACK(mem);
    if (r->magic != RACK_MAGIC || !r->kit_req)
        return;
    __asm__ volatile("dmb" ::: "memory");
    kit_fil f;
    unsigned what = r->kit_req, n = 0;
    int ret = RET_BAD;
    if (what == REQ_READ) {
        if (kit_open(&f, r->dir, FA_READ)) {
            if (fw_f_seek(&f, r->kit_at) == 0 && fw_f_read(&f, r->kit_buf, sizeof r->kit_buf - 1u, &n) == 0)
                ret = RET_OK;
            fw_f_close(&f);
        }
        r->kit_n = n;
    } else if (what == REQ_FIND) {                      /* is the sample there? */
        ret = kit_open(&f, r->kit_buf, FA_READ) ? RET_OK : RET_BAD;
        if (ret == RET_OK)
            fw_f_close(&f);
    } else {
        if (what == REQ_NEW && kit_open(&f, r->dir, FA_READ)) {
            fw_f_close(&f);
            ret = RET_EXISTS;
        } else {
            if (what != REQ_ADD)
                fw_f_mkdir(kit_dir(r));                   /* there already: an error, and fine */
            if (kit_open(&f, r->dir, what == REQ_ADD ? FA_WRITE : FA_WRITE_NEW)) {
                int ok = what != REQ_ADD || fw_f_seek(&f, r->kit_at) == 0;
                ok = ok && fw_f_write(&f, r->kit_buf, r->kit_n, &n) == 0 && n == r->kit_n;
                ok = fw_f_close(&f) == 0 && ok;
                r->kit_at += n;
                ret = ok ? RET_OK : RET_BAD;
            }
        }
    }
    r->kit_ret = (uint8_t)ret;
    __asm__ volatile("dmb" ::: "memory");
    r->kit_req = REQ_NONE;
}

/* ---- the "..." menu on the slots' page ---- */

enum { MENU_DOTS, MENU_SAVE, MENU_LOAD, MENU_COPY, MENU_CLEAR };

/* 1 = a press on a slot was Copy's second tap */
static int copy_to(uint8_t *mem, struct rack_state *r, unsigned q, unsigned to)
{
    if (r->menu_armed != MENU_COPY)
        return 0;
    unsigned from = kit_sel(mem, q);
    r->menu_armed = 0;
    r->say_until = 0;
    if (to == from)
        return 1;
    if (kit_of(mem, q) == KIT_SYNTH) {
        sk_copy(mem, to, from);
        APP_DIRTY = 1;
        kit_select(mem, q, to);
        return 1;
    }
    char path[256];
    kit_full_path(path, fw_cstr(ASSET(r->asset[from]) + 0x10));
    r->slot[to] = r->slot[from];
    r->skipped = 0;
    r->all = 0;
    r->job_slot = (uint8_t)to;
    r->job_at = fw_ticks();
    r->job = slot_load(r, to, path) ? RACK_FILE : RACK_IDLE;
    if (r->job == RACK_IDLE)
        say(r, "No room for this sample");
    slot_select(r, to);
    refresh(r->pad);
    return 1;
}

/* Save or Load of an instrument: a single pad (slot = IN_PAD) or a kit's slot */
static void ins_tap(uint8_t *mem, struct rack_state *r, unsigned q, unsigned slot, uint8_t *view, int load)
{
    struct in_state *in = in_get(mem);
    r->menu_armed = 0;
    if (r->kit != KIT_IDLE || r->kit_req || r->job != RACK_IDLE) {
        say(r, "Busy");
        return;
    }
    slot_stop(r);
    if (r->kit_synth != JOB_INS)
        r->kit_ask[0] = 0;                              /* the name asked twice was a kit's */
    r->kit_synth = JOB_INS;
    in->q = (uint8_t)q;
    in->slot = (uint8_t)slot;
    in->from = APP_SCREEN;
    if (load)
        kit_browse(mem, r, view);
    else
        kit_ask_name(r, view);
}

static int slot_empty(uint8_t *mem, unsigned q, unsigned i)
{
    return kit_of(mem, q) == KIT_SYNTH ? !SK(mem)->slot[i].model : RACK(mem)->asset[i] >= ASSETS;
}

/* The line of text takes the place of the instruments' entries: a tap on "..." then shows them again, else it opens or closes */
static void menu_dots(struct rack_state *r)
{
    menu_show(r, !r->menu_on || (r->say_until && !r->menu_armed));
    r->say_until = 0;
}

static void menu_tap(uint8_t *mem, struct rack_state *r, unsigned q, uint8_t *view, unsigned k)
{
    unsigned armed = r->menu_armed, i = kit_sel(mem, q);
    int synth = kit_of(mem, q) == KIT_SYNTH;
    if (k == MENU_DOTS) {
        menu_dots(r);
        return;
    }
    r->menu_armed = 0;
    if (r->kit != KIT_IDLE || r->kit_req || r->job != RACK_IDLE) {
        say(r, "Busy");
        return;
    }
    slot_stop(r);
    if (k == MENU_SAVE || k == MENU_LOAD) {
        if (r->kit_synth != synth)
            r->kit_ask[0] = 0;
        r->kit_synth = synth ? JOB_SYNTH : JOB_RACK;
    }
    if (k == MENU_SAVE) {
        for (i = 0; i < RACK_SLOTS && (synth ? !SK(mem)->slot[i].model : r->sid[i] == RACK_NOID); i++)
            ;
        if (i == RACK_SLOTS)
            say(r, synth ? "No sounds to save" : "No samples to save");
        else
            kit_ask_name(r, view);
    } else if (k == MENU_LOAD) {
        kit_browse(mem, r, view);
    } else if (slot_empty(mem, q, i)) {
        say(r, "This slot is empty");
    } else if (armed != k) {
        r->menu_armed = (uint8_t)k;
        say(r, k == MENU_COPY ? "Tap the slot to copy to" : "Clear again to empty it");
    } else if (k == MENU_CLEAR && synth) {
        sk_model(mem, i, 0);
        r->say_until = 0;
        refresh(q);
    } else if (k == MENU_CLEAR) {
        slot_remove(r, i);
        slot_default(&r->slot[i]);
        slots_scan(r);
        APP_DIRTY = 1;
        r->say_until = 0;
        refresh(r->pad);
    } else {
        r->say_until = 0;                               /* Copy again: called off */
    }
}

/* The name box, 185 wide on a page without stock's "..." button: it ends where ours starts, and gets its width back */
#define VIEW_TITLE  0x1ba8u
#define VIEW_DOTS   0x1ce8u          /* stock's "..." of a Slicer pad */
#define BTN_LIT     0x96u
static void title_width(uint8_t *view, int32_t w)
{
    uint8_t *b = view + VIEW_TITLE;
    int32_t rc[4] = { 87, 182, w, 38 };
    if (*(int32_t *)(b + 12u) == w)
        return;
    fw_rect(b, rc);
    ((r_void_fn)(*(uint32_t **)b)[0x3c / 4])(b);        /* centres its text again, as 0x080a3dec does */
}

/* The six drum types of a Synth Kit slot (a hold on it), in stock's own list on this page (it is the Mode list otherwise) */
static void types_close(uint8_t *mem, uint8_t *view)
{
    if (SK(mem)->types)
        fw_hide(view + VIEW_POPUP, 1);
    SK(mem)->types = 0;
}

static void types_open(uint8_t *mem, uint8_t *view)
{
    static const char *const t[6] = { "Drum 1", "Drum 2", "Drum 3", "Snare", "Cymbal", "HiHat" };
    unsigned m = SK(mem)->slot[SK(mem)->sel & 7u].model;
    fw_list_fill(view + VIEW_POPUP, t, 6);
    fw_list_lit(view + VIEW_POPUP, m ? (int)m - 1 : -1);
    fw_hide(view + VIEW_POPUP, 0);
    SK(mem)->types = 1;
}

void rack_wave_tick(uint8_t *mem, uint8_t *view)
{
    struct rack_state *r = rack_get(mem);
    if (!r || !sk_get(mem))
        return;
    struct in_state *in = in_get(mem);
    struct ref f = { REF_TAG, *(uint16_t *)(view + VIEW_PAD), 0 };
    int q = q_of(&f), on = q >= 0 ? kit_of(mem, (unsigned)q) : KIT_NONE;
    int one = q >= 0 && in_single(mem, (unsigned)q);    /* "...", Save and Load of an instrument (instr.h) */
    if (r->say_until) {
        view[VIEW_WAVE + WAVE_DIRTY] = 1;
        if ((int32_t)(fw_ticks() - r->say_until) >= 0) {
            r->say_until = 0;
            if (in->from == SCREEN_LOAD && r->kit == KIT_IDLE && q == in->q && !on && !one) {    /* nothing came: back to where Load was asked */
                in->from = 0;
                fw_screen(APP, SCREEN_LOAD, 0, 0);
                return;
            }
        }
    }
    if ((on || one || r->say_until) && r->ui_view != (uint32_t)view) {
        /* A new child goes to the back of the view's list. The waveform is taken out and put back behind the buttons, so
         * they lie on the waveform and under the Mode list and the other pop-ups. */
        fw_remove(view, view + VIEW_WAVE);
        for (unsigned i = 0; i < RACK_SLOTS; i++) {
            uint8_t *b = r->btn[i];
            static const uint8_t col[4][2] = { { 0, 79 }, { 80, 81 }, { 162, 79 }, { 242, 78 } };   /* no gap on the play line, x 159 */
            int32_t rc[4] = { col[i & 3u][0], 56 - (int32_t)(i >> 2) * 54, col[i & 3u][1], 50 };
            fw_btn_ctor(b);
            *(uint32_t *)(b + 0x14) = ID_SLOT + i;
            fw_add_child(view, b);
            fw_rect(b, rc);
            fw_hide(b, 1);
        }
        for (unsigned k = 0; k < 5u; k++) {             /* over stock's own strip and "...", which a rack does not show */
            static const char *const t[5] = { "...", "Save", "Load", "Copy", "Clear" };
            uint8_t *b = r->menu[k];
            int32_t rc[4] = { k ? (int32_t)(k - 1u) * 80 : 225, k ? 150 : 182, k ? 79 : 47, k ? 31 : 38 };
            fw_btn_ctor(b);
            *(uint32_t *)(b + 0x14) = ID_MENU + k;
            fw_btn_text(b, t[k]);
            fw_add_child(view, b);
            fw_to_front(view, b);
            fw_rect(b, rc);
            fw_hide(b, 1);
        }
        for (unsigned k = 0; k < 2u; k++) {
            uint8_t *b = in->btn[k];
            int32_t rc[4] = { (int32_t)k * 160, 118, 159, 31 };
            fw_btn_ctor(b);
            *(uint32_t *)(b + 0x14) = ID_SLOTFILE + k;
            fw_btn_text(b, k ? "Load slot" : "Save slot");
            fw_add_child(view, b);
            fw_to_front(view, b);
            fw_rect(b, rc);
            fw_hide(b, 1);
        }
        in->ui_one = in->ui_low = in->ui_goat = 0;
        menu_show(r, 0);
        fw_add_child(view, view + VIEW_WAVE);
        for (unsigned k = 0; k < 4u; k++)
            r->wave_rect[k] = *(int32_t *)(view + VIEW_WAVE + 4u + 4u * k);
        r->ui_view = (uint32_t)view;
        r->ui_wave = 0;
    }
    if (r->ui_view != (uint32_t)view)
        return;
    if (r->ui_wave != on) {
        types_close(mem, view);
        r->ui_wave = (uint8_t)on;
        for (unsigned i = 0; i < RACK_SLOTS; i++)
            fw_hide(r->btn[i], !on);
        menu_show(r, 0);
        if (!on)
            for (unsigned k = 0; k < 4u; k++)
                fw_hide(view + wave_knobs[k], 0);
    }
    if (in->ui_one != one || in->ui_q != (uint8_t)q) {
        in->ui_one = (uint8_t)one;
        if (in->ui_q != (uint8_t)q && r->kit == KIT_IDLE)
            r->say_until = 0;                           /* what was said about another pad */
        in->ui_q = (uint8_t)q;
        menu_show(r, 0);
    }
    int pads = !view[VIEW_PICKER + 0x30u];              /* the pad picker is up: pads 1 to 8 are where the slots are */
    int list = pads || !view[VIEW_POPUP + 0x30u];       /* the Mode list is up: it needs the menu's place */
    int strip = one && !view[VIEW_DOTS + 0x30u];        /* a Slicer has a "..." with four entries of stock's: ours go below them */
    if (strip)
        r->menu_on = view[VIEW_DOTS + BTN_LIT] != 0;
    else
        title_width(view, on || one ? 137 : 185);
    if (r->menu_armed && !r->say_until)
        r->menu_armed = 0;                              /* the question is gone, so is the second tap */
    if (in->ui_low != strip) {
        in->ui_low = (uint8_t)strip;
        for (unsigned k = MENU_SAVE; k <= MENU_LOAD; k++) {
            int32_t rc[4] = { (int32_t)(k - 1u) * 80, strip ? 118 : 150, 79, 31 };
            fw_rect(r->menu[k], rc);
        }
    }
    int moved = 0;
    for (unsigned k = 0; k < 7u; k++) {                 /* "...", its four entries, the slot's two */
        uint8_t *b = k < 5u ? r->menu[k] : in->btn[k - 5u];
        int off = !k ? !(on || (one && !strip)) : !r->menu_on || list || (k >= 5u ? !on || r->say_until : k > MENU_LOAD ? !on && !(k == MENU_COPY && in->ui_goat && one && (r->menu_armed || !r->say_until)) : !on && (!one || r->say_until));
        if (b[0x30] != off) {
            fw_hide(b, off);
            moved = 1;
        }
        fw_btn_lit(b, !k ? r->menu_on : k < 5u && r->menu_armed == k);
    }
    int goat = !on && q >= 0 && (DYN_LXR_VOICE(mem)[q] == GOAT_MODEL || DYN_LXR_VOICE(mem)[q] == LOTAR_MODEL);
    if (in->ui_goat != goat) {
        in->ui_goat = (uint8_t)goat;
        fw_btn_text(r->menu[MENU_COPY], goat ? "Reset" : "Copy");
        moved = 1;
    }
    if (!on)
        for (unsigned k = 1; k < 4u && (goat || moved); k++)    /* Wave, FM and Click are the LXR's */
            if (view[wave_knobs[k] + 0x30u] != goat)
                fw_hide(view + wave_knobs[k], goat);
    if (moved)
        view[VIEW_WAVE + WAVE_DIRTY] = 1;
    if (!on)
        return;
    for (unsigned k = 0; k < 4u; k++)                   /* stock's page setup shows them again */
        if (!view[wave_knobs[k] + 0x30u])
            fw_hide(view + wave_knobs[k], 1);
    for (unsigned i = 0; i < RACK_SLOTS; i++) {
        const char *t = kit_name(mem, (unsigned)q, i);
        fw_btn_text(r->btn[i], t[0] ? t : "-");
        fw_btn_lit(r->btn[i], i == kit_sel(mem, (unsigned)q));
    }
    if (on == KIT_SYNTH && !same((const char *)view + VIEW_TITLE + LP_TEXT, "Synth Kit"))
        fw_btn_text(view + VIEW_TITLE, "Synth Kit");
    if (SK(mem)->types && view[VIEW_POPUP + 0x30u])
        SK(mem)->types = 0;                             /* closed by a tap elsewhere */
    for (unsigned i = 0; i < RACK_SLOTS; i++)
        if (r->btn[i][0x30] != pads)
            fw_hide(r->btn[i], pads);
}

/* The screen has two layers: a fixed one below (buttons), drawn on a change, and a moving one above (the waveform), drawn
 * every frame. The waveform fills its area, so the slots are drawn once more on top of it. Then the line over the waveform:
 * what was left out, where the rack is. */
void rack_wave_draw(uint8_t *mem, uint8_t *view, void *ctx)
{
    struct rack_state *r = rack_get(mem);
    const uint8_t *c = ctx;                             /* { fixed layer, moving layer, canvas } */
    if (!r || !c || !c[1] || r->ui_view != (uint32_t)view || !view[VIEW_POPUP + 0x30u] || !view[VIEW_PICKER + 0x30u] ||
        view[VIEW_WAVE + 0x30u])
        return;                                         /* not over the Mode list or the pad picker */
    void *canvas = *(void *const *)(c + 4);
    struct { uint8_t fixed, moving, pad[2]; void *canvas; } top = { 1, 0, {0, 0}, canvas };
    for (unsigned i = 0; i < RACK_SLOTS + 6u; i++) {
        uint8_t *b = i < RACK_SLOTS ? r->btn[i] : i < RACK_SLOTS + 4u ? r->menu[i - RACK_SLOTS + 1u] : IN(mem)->btn[i - RACK_SLOTS - 4u];
        if (!b[0x30])
            ((r_two_fn)(*(uint32_t **)b)[1])(b, &top);
    }
    if (!r->say_until)
        return;
    int32_t rc[4] = { 8, r->ui_wave ? 116 : r->menu_on && IN(mem)->ui_low ? 124 : 162, 304, 16 };
    if (canvas)
        fw_canvas_text(r->say, rc, 15, canvas);
}

int rack_wave_msg_b2(uint8_t *mem, uint8_t *view, const uint16_t *msg)
{
    struct rack_state *r = rack_get(mem);
    if (!r)
        return 0;
    struct ref at = { REF_TAG, *(const uint16_t *)(view + VIEW_PAD), 0 };
    int on = q_of(&at);
    unsigned q = (unsigned)on & 15u;
    int kind = on >= 0 ? kit_of(mem, q) : KIT_NONE;
    if (kind == KIT_SYNTH && SK(mem)->types && (msg[0] == 0x3cu || msg[0] == 0x3du)) {      /* a drum type was picked */
        unsigned pick = ((const uint32_t *)(const void *)msg)[3];
        types_close(mem, view);
        if (pick < 6u) {
            sk_model(mem, SK(mem)->sel, pick + 1u);
            refresh(q);
        }
        return 1;
    }
    if (msg[0] != 1u && msg[0] != 2u)
        return 0;
    unsigned i = msg[6] - ID_SLOT;
    if (msg[6] == ID_PLAY && r->ui_wave && r->ui_view == (uint32_t)view && kind) {
        if (msg[0] == 1u)
            slot_play(r, q, kit_sel(mem, q));
        else
            slot_stop(r);
        return 1;
    }
    int one = on >= 0 && in_single(mem, q);
    if (msg[6] - ID_MENU < 5u) {
        unsigned k = msg[6] - ID_MENU;
        if (msg[0] == 2u && kind)
            menu_tap(mem, r, q, view, k);
        else if (msg[0] == 2u && one && k == MENU_DOTS)
            menu_dots(r);
        else if (msg[0] == 2u && one && k == MENU_COPY && in_get(mem)->ui_goat) {       /* a GOAT pad's Reset */
            int again = r->menu_armed == MENU_COPY;
            r->menu_armed = again ? 0 : MENU_COPY;
            int lot = DYN_LXR_VOICE(mem)[q] == LOTAR_MODEL;
            if (again) {
                if (lot)
                    lotar_reset(mem, q);
                else
                    goat_reset(mem, q);
                APP_DIRTY = 1;
                view[VIEW_WAVE + WAVE_DIRTY] = 1;
            }
            say(r, again ? (lot ? "Lotar as it was loaded" : "Drum as it was loaded") : "Tap Reset again");
        } else if (msg[0] == 2u && one && k <= MENU_LOAD)
            ins_tap(mem, r, q, IN_PAD, view, k == MENU_LOAD);
        return 1;
    }
    if (msg[6] - ID_SLOTFILE < 2u) {
        if (msg[0] == 2u && kind) {
            if (msg[6] == ID_SLOTFILE && slot_empty(mem, q, kit_sel(mem, q)))
                say(r, "This slot is empty");
            else
                ins_tap(mem, r, q, kit_sel(mem, q), view, msg[6] != ID_SLOTFILE);
        }
        return 1;
    }
    if (msg[6] == ID_NAME && one && DYN_LXR_VOICE(mem)[q]) {        /* an LXR pad's name: stock would look for samples */
        if (msg[0] == 2u)
            ins_tap(mem, r, q, IN_PAD, view, 1);
        return 1;
    }
    if (i >= RACK_SLOTS)
        return 0;
    if (!kind)
        return 1;
    if (msg[0] == 1u && copy_to(mem, r, q, i)) {
        r->tap_at = 0;
        r->tap_slot = RACK_NONE;
        return 1;
    }
    uint32_t now = fw_ticks();
    if (msg[0] == 1u) {
        r->tap_slot = (uint8_t)i;
        r->tap_at = now;
        types_close(mem, view);
        kit_select(mem, q, i);
        slot_play(r, q, i);
        return 1;
    }
    slot_stop(r);
    int held = r->tap_slot == i && r->tap_at && now - r->tap_at >= LONG_TAP;
    r->tap_at = 0;
    if (held && kind == KIT_SYNTH) {
        types_open(mem, view);
    } else if (held && r->job == RACK_IDLE) {           /* as the screen's own Load button */
        uint32_t m[6] = { 0x11u, MSG_TAG, *(const uint16_t *)(view + VIEW_PAD), 0, 0, 0 };
        fw_post(view, m);
    }
    return 1;
}

/* ---- the pad screen's slot selector, in the header's name box ---- */

#define VIEW_NAME     0xad0u

void rack_pad_tick(uint8_t *mem, unsigned q, uint8_t *view, int show)
{
    struct rack_state *r = rack_get(mem);
    if (!r)
        return;
    if (r->ui_pview != (uint32_t)view) {
        if (!show)
            return;
        static const int32_t rc[2][4] = { { 87, 182, 28, 38 }, { 197, 182, 28, 38 } };
        for (unsigned k = 0; k < 2u; k++) {
            uint8_t *b = r->btn[RACK_SLOTS + k];
            fw_btn_ctor(b);
            *(uint32_t *)(b + 0x14) = ID_PREV + k;
            fw_btn_text(b, k ? ">" : "<");
            fw_add_child(view, b);
            fw_to_front(view, b);
            fw_rect(b, rc[k]);
        }
        r->ui_pview = (uint32_t)view;
    }
    for (unsigned k = 0; k < 2u; k++)
        fw_hide(r->btn[RACK_SLOTS + k], !show);
    if (show)
        fw_btn_text(view + VIEW_NAME, kit_name(mem, q, kit_sel(mem, q)));
}

int rack_pad_msg(uint8_t *mem, unsigned q, uint8_t *view, const uint16_t *msg)
{
    struct rack_state *r = rack_get(mem);
    (void)view;
    if (!r || (msg[0] != 1u && msg[0] != 2u) || (msg[6] != ID_PREV && msg[6] != ID_NEXT && msg[6] != ID_PLAY))
        return 0;
    if (!kit_of(mem, q))
        return 1;
    if (msg[0] == 1u) {                                 /* the slot, heard while the button is held; an arrow steps first */
        if (msg[6] != ID_PLAY)
            kit_select(mem, q, (kit_sel(mem, q) + (msg[6] == ID_NEXT ? 1u : 7u)) & 7u);
        slot_play(r, q, kit_sel(mem, q));
    } else {
        slot_stop(r);
    }
    return 1;
}

/* ---- project file ---- */

static const char *const s_key[13] = { "level", "pitch", "cutoff", "res", "att", "dec", "sus", "rel",
                                       "att2", "dec2", "sus2", "rel2", "choke" };

void rack_save_xml(void *prn, uint8_t *mem)
{
    if (!prn || !mem || RACK(mem)->magic != RACK_MAGIC || RACK(mem)->pad >= 16u)
        return;
    const struct rack_state *r = RACK(mem);
    fw_xml_open(prn, "rack", 0);
    fw_xml_print(prn, " p=\"%d\"", (int)r->pad);
    for (unsigned i = 0; i < RACK_SLOTS; i++) {
        const struct rack_slot *s = &r->slot[i];
        int v[13] = { s->level, s->pitch, s->cut, s->res, s->e1[0], s->e1[1], s->e1[2], s->e1[3],
                      s->e2[0], s->e2[1], s->e2[2], s->e2[3], s->choke };
        fw_xml_open(prn, "rslot", 0);
        fw_xml_print(prn, " n=\"%d\"", (int)i);
        for (unsigned k = 0; k < 13u; k++)
            fw_xml_print(prn, " %s=\"%d\"", s_key[k], v[k]);
        fw_xml_close(prn, 0);
    }
    fw_xml_close(prn, 0);
}

static int attr(void *el, const char *name, int lo, int hi, int def)
{
    int v = def;
    void *a = fw_xml_attr(el, name);
    if (!a || fw_xml_qint(a, &v) != 0)
        v = def;
    return limit(v, lo, hi);
}

/* session = the project's <session>, or 0. Every load starts without a rack. */
void rack_load_xml(void *session, uint8_t *mem)
{
    struct rack_state *r = rack_get(mem);
    if (!r)
        return;
    r->pad = RACK_NONE;
    r->job = RACK_IDLE;
    if (r->kit != KIT_BROWSE)                           /* a kit half loaded is the old project's */
        r->kit = KIT_IDLE;
    slots_clear(r);
    void *el = session ? fw_xml_first(session, "rack") : 0;
    if (!el)
        return;
    int p = attr(el, "p", -1, 16, -1);
    if (p < 0 || p > 15)
        return;
    for (void *s = fw_xml_first(el, "rslot"); s; s = fw_xml_next(s, "rslot")) {
        int n = attr(s, "n", -1, 8, -1);
        if (n < 0 || n > 7)
            continue;
        struct rack_slot *t = &r->slot[n];
        t->level = attr(s, s_key[0], -96000, 12000, t->level);
        t->pitch = attr(s, s_key[1], -24000, 24000, t->pitch);
        t->cut = (int16_t)attr(s, s_key[2], -1000, 1000, t->cut);
        t->res = (int16_t)attr(s, s_key[3], 0, 1000, t->res);
        for (unsigned k = 0; k < 4u; k++) {
            t->e1[k] = (int16_t)attr(s, s_key[4u + k], 0, 1000, t->e1[k]);
            t->e2[k] = (int16_t)attr(s, s_key[8u + k], 0, 1000, t->e2[k]);
        }
        t->choke = (int16_t)attr(s, s_key[12], 0, RACK_CHOKES, 0);
    }
    r->sel = 0;
    r->bad = 0;
    r->fresh = 60;
    r->fromfile = 1;
    r->pad = (uint8_t)p;
}
