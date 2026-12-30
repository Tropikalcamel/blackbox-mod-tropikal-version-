/*
 * The Synth Kit (synkit.h), bank 2: its slots, its eight voices, its part of the project file. The screens are in rack.c.
 * Nothing here calls the cave.
 */
#include "synkit.h"
#include "env2.h"
void filt_lxr_core(uint8_t *obj, float *l, float *r, int n, const uint8_t *pad, uint8_t *mem, float knob, float res);   /* filter_dsp.c */
#include "lxr/lxr_ctx.h"

#define FN(addr) ((addr) | 1u)
#define fw_xml_open  ((void (*)(void *, const char *, int))FN(0x0804b810u))
#define fw_xml_close ((void (*)(void *, int))FN(0x0804b30cu))
#define fw_xml_print ((void (*)(void *, const char *, ...))FN(0x0804b1c4u))
#define fw_xml_first ((void *(*)(void *, const char *))FN(0x08049ea4u))
#define fw_xml_next  ((void *(*)(void *, const char *))FN(0x08049f10u))
#define fw_xml_attr  ((void *(*)(void *, const char *))FN(0x0804a4c4u))
#define fw_xml_qint  ((int (*)(void *, int *))FN(0x0804a03cu))
#define APP_DIRTY    (*(volatile uint8_t *)(0x24020088u + 0x8cc4u))

#define SK_CHUNK 128
#define SK_TAIL  48u                 /* blocks a slot is still rendered after its envelope ended: the filters ring out (~0.25 s) */

struct sk_run {
    uint32_t magic;
    uint8_t live[RACK_SLOTS];        /* blocks left to render, 0 = silent and skipped */
    uint8_t cut[RACK_SLOTS];         /* choked: fades out over the next chunk */
    float buf[SK_CHUNK];
};
_Static_assert(sizeof(struct lxr_state) <= DYN_LXR_PADS_BYTES, "lxr_state exceeds its half");
_Static_assert(2u * DYN_LXR_PADS_BYTES + sizeof(struct sk_run) <= DYN_LXR_BYTES, "the Synth Kit's voices exceed DYN_LXR_BYTES");

float env2_mod_sum_b2(uint8_t *mem, const void *store, unsigned q, unsigned pid);
void env2_voice_start_b2(struct env2_state *s, unsigned p, unsigned vi);
void env2_voice_release_b2(struct env2_state *s, unsigned p, unsigned vi);

/* ---- the slots (GUI task) ---- */

static void slot_reset(struct sk_slot *t, unsigned model)
{
    static const struct rack_slot d = { 0, 0, 0, 500, {0, 0, 1000, 200}, {0, 500, 0, 200}, 0, 0 };
    t->model = 0;                                       /* silent while its values change */
    for (unsigned k = 0; k < P_LXR_COUNT; k++)
        t->k[k] = lxr_def[k];
    t->s = d;
    __asm__ volatile("dmb" ::: "memory");
    t->model = (uint8_t)model;
}

struct sk_state *sk_get(uint8_t *mem)
{
    if (!mem)
        return 0;
    struct sk_state *s = (struct sk_state *)(mem + SK_OFFSET);
    if (s->magic != SK_MAGIC) {                         /* master_alloc clears it at boot */
        s->pad = RACK_NONE;
        s->sel = s->cur = s->types = 0;
        for (unsigned i = 0; i < RACK_SLOTS; i++)
            slot_reset(&s->slot[i], 0);
        __asm__ volatile("dmb" ::: "memory");
        s->magic = SK_MAGIC;
    }
    return s;
}

/* the pad's entry in the LXR table follows the selected slot */
static void sk_follow(uint8_t *mem)
{
    struct sk_state *s = SK(mem);
    unsigned m = s->slot[s->sel & 7u].model;
    if (s->pad < 16u)
        DYN_LXR_VOICE(mem)[s->pad] = (uint8_t)(m ? m : 1u);
}

void sk_make(uint8_t *mem, unsigned q)
{
    struct sk_state *s = sk_get(mem);
    if (!s || q >= 16u)
        return;
    s->pad = RACK_NONE;
    for (unsigned i = 0; i < RACK_SLOTS; i++)
        slot_reset(&s->slot[i], i < 6u ? i + 1u : 0u);
    s->sel = s->cur = s->types = 0;
    DYN_LXR_VOICE(mem)[q] = 1u;
    s->pad = (uint8_t)q;
    DYN_WANT(mem, DYN_LXR);
    DYN_WANT(mem, DYN_INSERT);
    APP_DIRTY = 1;
}

void sk_drop(uint8_t *mem)
{
    struct sk_state *s = sk_get(mem);
    if (!s)
        return;
    s->pad = RACK_NONE;
    s->types = 0;
}

void sk_poll(uint8_t *mem)
{
    struct sk_state *s = sk_get(mem);
    if (s && s->pad < 16u && DYN_LXR_VOICE(mem)[s->pad] == 0u)      /* the pad was cleared or got another mode */
        sk_drop(mem);
}

void sk_select(uint8_t *mem, unsigned i)
{
    SK(mem)->sel = (uint8_t)(i & 7u);
    sk_follow(mem);
}

void sk_model(uint8_t *mem, unsigned i, unsigned model)
{
    struct sk_slot *t = &SK(mem)->slot[i & 7u];
    if (model > 6u)
        return;
    if (!model || !t->model)
        slot_reset(t, model);
    else
        t->model = (uint8_t)model;                      /* from one type to another the knobs stay, as on an LXR pad */
    sk_follow(mem);
    APP_DIRTY = 1;
}

void sk_copy(uint8_t *mem, unsigned to, unsigned from)
{
    struct sk_slot *a = &SK(mem)->slot[to & 7u];
    const struct sk_slot *b = &SK(mem)->slot[from & 7u];
    a->model = 0;
    for (unsigned k = 0; k < P_LXR_COUNT; k++)
        a->k[k] = b->k[k];
    a->s = b->s;
    __asm__ volatile("dmb" ::: "memory");
    a->model = b->model;
}

void sk_reset(uint8_t *mem)
{
    struct sk_slot *t = &SK(mem)->slot[SK(mem)->sel & 7u];
    for (unsigned k = 0; k < P_LXR_COUNT; k++)
        t->k[k] = lxr_def[k];
    APP_DIRTY = 1;
}

void sk_clear(uint8_t *mem)
{
    for (unsigned i = 0; i < RACK_SLOTS; i++)
        slot_reset(&SK(mem)->slot[i], 0);
    sk_follow(mem);
}

const char *sk_name(uint8_t *mem, unsigned i)
{
    static const char n[7][5] = { "", "DRM1", "DRM2", "DRM3", "SNAR", "CYMB", "HHAT" };
    struct sk_state *s = SK(mem);
    i &= 7u;
    unsigned m = s->slot[i].model, k = 0;
    char *o = s->name[i];
    o[0] = (char)('1' + i);
    if (m && m <= 6u) {
        o[1] = ' ';
        for (; k < 4u; k++)
            o[2u + k] = n[m][k];
        o[6] = 0;
    } else {
        o[1] = 0;
    }
    return o;
}

/* ---- the voices (audio task) ---- */

struct lxr_state *sk_voices(struct lxr_state *lst)
{
    return (struct lxr_state *)((uint8_t *)lst + DYN_LXR_PADS_BYTES);
}

static struct sk_run *run_of(struct lxr_state *lst)
{
    struct sk_run *r = (struct sk_run *)((uint8_t *)lst + 2u * DYN_LXR_PADS_BYTES);
    if (r->magic != SK_MAGIC) {
        /* the heap block is new: dynmem.c clears only its first word */
        sk_voices(lst)->magic = 0;
        for (unsigned i = 0; i < RACK_SLOTS; i++)
            r->live[i] = r->cut[i] = 0;
        r->magic = SK_MAGIC;
    }
    return r;
}

static SlopeEg2 *eg_of(struct lxr_state *st, unsigned i)
{
    switch (st->voice_type[i]) {
    case 1:  return &st->voice[i].drum.oscVolEg;
    case 4:  return &st->voice[i].snare.oscVolEg;
    case 5:  return &st->voice[i].cymbal.oscVolEg;
    case 6:  return &st->voice[i].hihat.oscVolEg;
    }
    return 0;
}

static int ended(const SlopeEg2 *eg)
{
    return !eg || eg->state == EG_STOPPED || (eg->state != EG_A && eg->state != EG_REPEAT && eg->value <= 0.0);
}

/* A note for the kit's pad. The pad itself is note 60 (insert_cmd_b2) or 0. */
void sk_note(uint8_t *mem, struct lxr_state *lst, unsigned q, unsigned note, unsigned vel, int off)
{
    struct sk_state *s = SK(mem);
    struct env2_state *e2 = (struct env2_state *)(mem + ENV2_OFFSET);
    unsigned i = note == 60u || note == 0u ? 0u : rack_slot((int)note);
    if (i >= RACK_SLOTS || !s->slot[i].model)
        return;
    if (off) {
        if (e2->magic == ENV2_MAGIC)
            env2_voice_release_b2(e2, q, i);
        return;
    }
    struct sk_run *r = run_of(lst);
    struct lxr_state *st = sk_voices(lst);
    int group = s->slot[i].s.choke;
    for (unsigned k = 0; k < RACK_SLOTS && group > 0; k++)
        if (k != i && r->live[k] && s->slot[k].s.choke == group)
            r->cut[k] = 1;
    r->cut[i] = 0;
    s->cur = (uint8_t)i;
    if (st->magic != LXR_MAGIC)
        lxr_init(st);
    /* note 60 = the slot's own pitch, whichever key plays it. Rendering starts the voice, after it got the slot's values. */
    lxr_post_trigger(st, i, 60u, (uint8_t)vel);
    st->last_vel[i] = (float)vel * (1.0f / 127.0f);
    st->last_key[i] = 0.0f;
    r->live[i] = SK_TAIL;
    if (e2->magic == ENV2_MAGIC) {
        e2->v[q][i]._hdr = 0u;
        env2_voice_start_b2(e2, q, i);
    }
}

/* Env 2's settings of a slot's voice, 1 = from the slot */
int sk_env2(uint8_t *mem, unsigned p, unsigned vi, struct env2_cfg *out)
{
    if (!sk_is(mem, p) || vi >= RACK_SLOTS)
        return 0;
    const struct rack_slot *s = &SK(mem)->slot[vi].s;
    out->atk = (uint16_t)s->e2[0];
    out->dec = (uint16_t)s->e2[1];
    out->sus = (uint16_t)s->e2[2];
    out->rel = (uint16_t)s->e2[3];
    out->loop = out->sync = 0;
    return 1;
}

/* Adds the sounding slots to the pad's buffer. A slot whose sound is over costs nothing. */
void sk_render(uint8_t *mem, struct lxr_state *lst, unsigned q, const void *store, float *l, float *r, int n)
{
    struct sk_state *s = SK(mem);
    struct sk_run *run = run_of(lst);
    struct lxr_state *st = sk_voices(lst);
    unsigned last = s->cur;
    for (unsigned i = 0; i < RACK_SLOTS; i++) {
        const struct sk_slot *t = &s->slot[i];
        unsigned model = t->model;
        if (!run->live[i])
            continue;
        if (!model || model > 6u) {
            run->live[i] = 0;
            continue;
        }
        s->cur = (uint8_t)i;                            /* the modulation sources Env 1, Env 2, velocity: this slot's */
        struct lxr_main m = { t->s.level, t->s.pitch, t->s.cut, t->s.res, t->s.e1[0], t->s.e1[1], t->s.e1[2], t->s.e1[3] };
        lxr_sync_core(mem, st, i, q, model, t->k, store, &m);
        int bb = t->k[11] == (int16_t)LXR_FLT_BB;
        float knob = 0.0f, res = 0.0f;
        if (bb) {
            knob = (float)m.cut * 0.001f + env2_mod_sum_b2(mem, store, q, 0xc8u);
            res = (float)m.res * 0.001f + env2_mod_sum_b2(mem, store, q, 0x11u);
        }
        for (int at = 0; at < n; at += SK_CHUNK) {
            int c = n - at < SK_CHUNK ? n - at : SK_CHUNK;
            for (int k = 0; k < c; k++)
                run->buf[k] = 0.0f;
            lxr_render_voice(st, i, model, run->buf, 0, c);
            filt_lxr_core(lxr_filt_obj_b2(st, i), run->buf, 0, c, 0, mem, knob, res);
            float g = 1.0f, step = run->cut[i] ? 1.0f / (float)c : 0.0f;
            for (int k = 0; k < c; k++) {
                l[at + k] += run->buf[k] * g;
                if (r)
                    r[at + k] += run->buf[k] * g;
                g -= step;
            }
            if (run->cut[i]) {
                SlopeEg2 *eg = eg_of(st, i);
                if (eg) {
                    eg->state = EG_STOPPED;
                    eg->value = 0.0;
                }
                run->cut[i] = 0;
                run->live[i] = 1;                       /* counted down below: over */
                break;
            }
        }
        if (ended(eg_of(st, i)))
            run->live[i]--;
        else
            run->live[i] = SK_TAIL;
    }
    s->cur = (uint8_t)last;
}

/* ---- project file ---- */

static const char *const s_key[13] = { "level", "pitch", "cutoff", "res", "att", "dec", "sus", "rel",
                                       "att2", "dec2", "sus2", "rel2", "choke" };

static void key_of(char *o, unsigned k)                 /* "k0" .. "k20", as <lpad> has them */
{
    unsigned n = 0;
    o[n++] = 'k';
    if (k >= 10u)
        o[n++] = (char)('0' + k / 10u);
    o[n++] = (char)('0' + k % 10u);
    o[n] = 0;
}

void sk_save_xml(void *prn, uint8_t *mem)
{
    if (!prn || !mem || SK(mem)->magic != SK_MAGIC || SK(mem)->pad >= 16u)
        return;
    const struct sk_state *s = SK(mem);
    fw_xml_open(prn, "synkit", 0);
    fw_xml_print(prn, " p=\"%d\"", (int)s->pad);
    for (unsigned i = 0; i < RACK_SLOTS; i++) {
        const struct sk_slot *t = &s->slot[i];
        const struct rack_slot *a = &t->s;
        int v[13] = { a->level, a->pitch, a->cut, a->res, a->e1[0], a->e1[1], a->e1[2], a->e1[3],
                      a->e2[0], a->e2[1], a->e2[2], a->e2[3], a->choke };
        if (!t->model)
            continue;
        fw_xml_open(prn, "sslot", 0);
        fw_xml_print(prn, " n=\"%d\"", (int)i);
        fw_xml_print(prn, " v=\"%d\"", (int)t->model);
        for (unsigned k = 0; k < 13u; k++)
            fw_xml_print(prn, " %s=\"%d\"", s_key[k], v[k]);
        for (unsigned k = 0; k < P_LXR_COUNT; k++) {
            char key[5];
            key_of(key, k);
            fw_xml_print(prn, " %s=\"%d\"", key, (int)t->k[k]);
        }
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
    return v < lo ? lo : v > hi ? hi : v;
}

/* session = the project's <session>, or 0. Every load starts without a Synth Kit. */
void sk_load_xml(void *session, uint8_t *mem)
{
    struct sk_state *s = sk_get(mem);
    if (!s)
        return;
    s->pad = RACK_NONE;
    s->sel = s->cur = s->types = 0;
    for (unsigned i = 0; i < RACK_SLOTS; i++)
        slot_reset(&s->slot[i], 0);
    void *el = session ? fw_xml_first(session, "synkit") : 0;
    if (!el)
        return;
    int p = attr(el, "p", -1, 16, -1);
    if (p < 0 || p > 15)
        return;
    for (void *x = fw_xml_first(el, "sslot"); x; x = fw_xml_next(x, "sslot")) {
        int n = attr(x, "n", -1, 8, -1), v = attr(x, "v", 0, 7, 0);
        if (n < 0 || n > 7 || v < 1 || v > 6)
            continue;
        struct sk_slot *t = &s->slot[n];
        struct rack_slot *a = &t->s;
        a->level = attr(x, s_key[0], -96000, 12000, a->level);
        a->pitch = attr(x, s_key[1], -24000, 24000, a->pitch);
        a->cut = (int16_t)attr(x, s_key[2], -1000, 1000, a->cut);
        a->res = (int16_t)attr(x, s_key[3], 0, 1000, a->res);
        for (unsigned k = 0; k < 4u; k++) {
            a->e1[k] = (int16_t)attr(x, s_key[4u + k], 0, 1000, a->e1[k]);
            a->e2[k] = (int16_t)attr(x, s_key[8u + k], 0, 1000, a->e2[k]);
        }
        a->choke = (int16_t)attr(x, s_key[12], 0, RACK_CHOKES, 0);
        for (unsigned k = 0; k < P_LXR_COUNT; k++) {
            char key[5];
            key_of(key, k);
            t->k[k] = (int16_t)attr(x, key, lxr_min[k], lxr_max[k], lxr_def[k]);
        }
        t->model = (uint8_t)v;
    }
    s->pad = (uint8_t)p;
    sk_follow(mem);
    DYN_WANT(mem, DYN_LXR);
    DYN_WANT(mem, DYN_INSERT);
}
