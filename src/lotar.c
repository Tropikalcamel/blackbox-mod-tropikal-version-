/*
 * Lotar (lotar.h), Bank 2: per-pad state, 1-octave keymap, Mono/Poly 2 voices,
 * .ins `lotar` lines, <lotar> project XML, Model resonator spectrum, and 9 knob pages.
 * Shares GOAT_KEEP_OFFSET per-pad storage as a union (0 B DYN_END growth).
 * Nothing here calls Bank 1.
 */
#include "pm.h"
#include "dyn.h"
#include "lxr_engine.h"
#include "goat_math.h"
#include "instr.h"

#pragma GCC optimize("O2", "no-tree-loop-distribute-patterns")

struct l_range { char name[8]; float lo, hi; };
static const struct l_range l_rng[LOTAR_PN] = {
    {"exc", 0, 5}, {"exl", 0, 1}, {"hard", 0, 1}, {"pick", .05f, .5f},
    {"sstart", 0, .95f}, {"slen", 2, 4000}, {"sspeed", -24, 24}, {"smp", 0, 3}, {"splay", 0, 1}, {"skey", 0, 1},
    {"nzl", 0, 1}, {"nzc", 200, 12000}, {"rel", .03f, 4},
    {"mix", 0, 1}, {"couple", 0, 3},
    {"sat", 0, 2}, {"t60", .1f, 4}, {"bright", 0, 1}, {"neck", 0, 1}, {"sh", 0, 1},
    {"bt", 0, 1}, {"bsh", 0, 2}, {"body", 50, 320}, {"bat", 0, 2}, {"ring", .05f, .8f}, {"bh", -1, 1}, {"air", 40, 300},
    {"ca", 0, 1}, {"cb", 0, 1}, {"fmr", .5f, 4}, {"fpath", 0, 1},
    {"knock", 0, 1}, {"ht", 0, 5}, {"kw", 0, 1}, {"kb", 0, 1}, {"sn", 0, 1},
    {"rattle", 0, 1}, {"rt", 0, 1}, {"rf", 400, 4000},
    {"drv", 0, 1}, {"nd", 0, 1}, {"nf", 150, 6000}, {"nw", 0, 1}, {"hc", 500, 16000}, {"olv", .1f, 2}, {"spread", .3f, 1},
    {"rub", 0, 1}, {"rate", 4, 18}, {"sweep", 0, 25}, {"open", 0, 1}, {"swell", 0, 1},
    {"hand", 0, 1}, {"tun", 0, 1}, {"scale", 0, 2}, {"ear", 0, 30},
    {"off0", -1, 1}, {"off1", -1, 1}, {"off2", -1, 1}, {"off3", -1, 1}
};

/* Approved lotar-v10.html D0 + Roi ear-test #4 (C standard, Finger, FM 87 ratio 3, Fold 29, Rattle 0, Drive 0, body border k=0.015, Notch 62 @ 1313 Hz) */
static const struct lotar_patch l_def = {
    {
        1.0f, 1.0f, 0.369f, 0.392f, 0.0f, 120.0f, 0.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 3000.0f, 4.0f,
        0.591f, 1.062f,
        0.0f, 1.022f, 0.565f, 0.929f, 0.0f,
        0.0f, 1.0f, 204.08f, 0.0f, 0.447f, 0.0f, 125.04f,
        0.865f, 0.83006f, 3.0f, 0.765f,
        0.2f, 0.0f, 0.5f, 0.0f, 0.0f,
        0.0f, 0.0f, 1200.0f,
        0.0f, 0.618f, 1312.51f, 0.531f, 16000.0f, 1.0f, 0.838f,
        0.653f, 10.762f, 16.75f, 0.274f, 0.914f,
        0.589f, 1.0f, 0.0f, 10.0f,
        {0.2f, -0.7f, 0.6f, -0.4f}
    },
    ""
};

static const uint8_t l_tun_midi[2][4] = {{45, 50, 55, 60}, {48, 53, 58, 63}};
static const uint8_t l_scales[3][5] = {{0, 3, 5, 7, 10}, {0, 2, 4, 7, 9}, {0, 1, 5, 7, 8}};

void lotar_default(struct lotar_patch *p)
{
    for (unsigned i = 0; i < LOTAR_PN; i++)
        ((volatile float *)&p->d)[i] = ((const float *)&l_def.d)[i];
    for (unsigned i = 0; i < LOTAR_NAME; i++)
        p->sample[i] = 0;
}

struct lotar_bank *lotar_of(uint8_t *mem)
{
    return pm_of(mem);
}

static uint32_t irq_off(void)
{
    uint32_t pm;
    __asm volatile("mrs %0, primask\n\tcpsid i" : "=r"(pm) : : "memory");
    return pm;
}

static void irq_restore(uint32_t pm)
{
    __asm volatile("msr primask, %0" : : "r"(pm) : "memory");
}

static uint32_t rnd(struct lotar_bank *b)
{
    uint32_t x = b->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return b->rng = x;
}

static float rnd1(struct lotar_bank *b) { return (float)(rnd(b) >> 8) * (1.0f / 16777216.0f); }

static void fresh(struct lotar_bank *b, struct lotar_pad *a)
{
    a->hreg = (uint8_t)(rnd(b) >> 9);
    a->path_reg = (uint8_t)(rnd(b) >> 9);
    for (unsigned i = 0; i < 4u; i++)
        a->hv[i] = a->pv[i] = 0.0f;
    a->set = LOTAR_MAGIC;
}

static struct lotar_pad *pad_of(struct lotar_bank *b, unsigned q)
{
    struct lotar_pad *a = &b->pad[q].l;
    if (b->pad_kind[q] != LOTAR_MODEL || a->set != LOTAR_MAGIC) {
        lotar_default(&a->p);
        fresh(b, a);
        b->pad_kind[q] = LOTAR_MODEL;
    }
    return a;
}

int lotar_give(uint8_t *mem, unsigned q, const struct lotar_patch *p)
{
    struct lotar_bank *b = lotar_of(mem);
    if (!b || q >= 16u)
        return 0;
    if (b->magic != PM_MAGIC)
        pm_start(b);
    uint32_t pm = irq_off();
    struct lotar_pad *a = &b->pad[q].l;
    for (unsigned i = 0; i < sizeof(struct lotar_patch) / 4u; i++)
        ((volatile uint32_t *)&a->p)[i] = ((const uint32_t *)p)[i];
    fresh(b, a);
    b->pad_kind[q] = LOTAR_MODEL;
    irq_restore(pm);
    return 1;
}

const struct lotar_patch *lotar_get(uint8_t *mem, unsigned q)
{
    struct lotar_bank *b = lotar_of(mem);
    if (!b || q >= 16u || b->magic != PM_MAGIC || b->pad_kind[q] != LOTAR_MODEL || b->pad[q].l.set != LOTAR_MAGIC)
        return &l_def;
    return &b->pad[q].l.p;
}

/* ---- Permanent keep (shares GOAT_KEEP_OFFSET per-pad union: 0 B DYN_END growth) ---- */

static struct goat_keep *keep_of(uint8_t *mem)
{
    struct goat_keep *k = (struct goat_keep *)(mem + GOAT_KEEP_OFFSET);
    if (k->magic != GOAT_MAGIC) {
        k->wait = k->known = 0;
        k->io.req = k->io.step = 0;
        k->magic = GOAT_MAGIC;
    }
    return k;
}

static void wait_for(struct goat_keep *k, uint32_t bit, int on)
{
    uint32_t pm = irq_off();
    k->wait = on ? k->wait | bit : k->wait & ~bit;
    irq_restore(pm);
}

void lotar_load(uint8_t *mem, unsigned q, const struct lotar_patch *p)
{
    struct goat_keep *k = keep_of(mem);
    if (q >= 16u)
        return;
    wait_for(k, 1u << q, 0);
    struct lotar_patch *dst = (struct lotar_patch *)&k->p[q];
    if (p != dst) {
        for (unsigned i = 0; i < sizeof(struct lotar_patch) / 4u; i++)
            ((volatile uint32_t *)dst)[i] = ((const uint32_t *)p)[i];
    }
    k->known &= ~(1u << q);
    in_get(mem)->lotar_known |= (uint16_t)(1u << q);
    __asm volatile("dmb" ::: "memory");
    wait_for(k, 1u << q, 1);
}

struct lotar_patch *lotar_reader(uint8_t *mem)
{
    return (struct lotar_patch *)&keep_of(mem)->p[GOAT_READER];
}

void lotar_reset(uint8_t *mem, unsigned q)
{
    struct goat_keep *k = keep_of(mem);
    if (q >= 16u)
        return;
    if (in_get(mem)->lotar_known >> q & 1u) {
        wait_for(k, 1u << q, 1);
    } else {
        struct lotar_patch def;
        lotar_default(&def);
        lotar_load(mem, q, &def);
    }
    lotar_poll(mem);
}

void lotar_poll(uint8_t *mem)
{
    struct goat_keep *k = keep_of(mem);
    uint16_t lk = in_get(mem)->lotar_known;
    for (unsigned q = 0; k->wait && q < 16u; q++)
        if ((k->wait >> q & 1u) && DYN_LXR_VOICE(mem)[q] == LOTAR_MODEL) {
            if (!(lk >> q & 1u) || lotar_give(mem, q, (const struct lotar_patch *)&k->p[q]))
                wait_for(k, 1u << q, 0);
        }
}

const struct lotar_patch *lotar_patch_of(uint8_t *mem, unsigned q)
{
    struct goat_keep *k = keep_of(mem);
    if (q < 16u && (k->wait >> q & 1u) && (in_get(mem)->lotar_known >> q & 1u) && DYN_LXR_VOICE(mem)[q] == LOTAR_MODEL)
        return (const struct lotar_patch *)&k->p[q];
    return lotar_get(mem, q);
}

/* ---- Voices & 1-octave keymap (audio task) ---- */

static void step_reg(struct lotar_bank *b, uint8_t *reg, float v[4])
{
    unsigned bit = (unsigned)(*reg >> 7) ^ (rnd1(b) < 0.25f);
    *reg = (uint8_t)(*reg << 1 | bit);
    for (unsigned i = 0; i < 4u; i++) {
        unsigned n = ((unsigned)*reg >> (2u * i) | (unsigned)*reg << (8u - 2u * i)) & 15u;
        v[i] += ((float)n * (1.0f / 7.5f) - 1.0f - v[i]) * 0.75f;
    }
}

void lotar_note(struct lotar_bank *b, unsigned q, unsigned note, unsigned vel, int voices, const float *mod)
{
    if (!b || q >= 16u)
        return;
    if (b->magic != PM_MAGIC)
        pm_start(b);
    struct lotar_pad *a = pad_of(b, q);
    int tun = a->p.d.tun >= 0.5f ? 1 : 0;
    int is_strum = note < 60u;
    int semi = is_strum ? (note == 12u ? 12 : (int)(note % 12u)) : (note == 72u ? 12 : (int)(note % 12u));
    int m = (int)l_tun_midi[tun][0] + semi;
    int si = 0;
    while (si < 3 && (int)l_tun_midi[tun][si + 1] <= m)
        si++;
    float f = 440.0f * g_exp2(((float)m - 69.0f + a->p.d.off[si] * a->p.d.ear * 0.01f) * (1.0f / 12.0f));
    float vv = g_min(1.0f, 0.1f + 0.9f * (float)vel * (1.0f / 127.0f));

    step_reg(b, &a->hreg, a->hv);
    struct lotar_voice *x = &b->v[pm_voice_take(b, q, voices < 1 ? 1 : voices > 2 ? 2 : voices, LOTAR_MODEL)].l;
    int32_t z = (int32_t)(b->seed % 127773u) * 16807 - (int32_t)(b->seed / 127773u) * 2836;
    b->seed = (uint32_t)(z > 0 ? z : z + 2147483647);
    struct goat_pulse pu;
    pu.d = 0;
    pu.n = 0;
    pu.rate = 0.0f;
    pu.e = 0.0f;
    if (b->pick[q][0] && a->p.sample[0]) {
        const struct goat_file *gf = &b->file[b->pick[q][0] - 1u];
        if (gf->state == GF_READY) {
            pu.d = b->pcm + gf->at;
            pu.n = (int)gf->n;
            pu.rate = gf->rate;
        }
    }
    lotar_voice_start(x, &a->p.d, f, is_strum, si, vv, b->seed, a->hv, mod, &pu);
    x->pad = q;
    x->note = (uint8_t)note;
    x->age = b->age++;
}

void lotar_note_off(struct lotar_bank *b, unsigned q, unsigned note)
{
    if (!b || q >= 16u || b->magic != PM_MAGIC)
        return;
    for (unsigned k = 0; k < PM_VOICES; k++) {
        if (b->v_kind[k] != LOTAR_MODEL)
            continue;
        struct lotar_voice *v = &b->v[k].l;
        if (v->on && v->pad == q && (v->note == note || note == 0u))
            lotar_voice_release(v);
    }
}

void lotar_render(struct lotar_bank *b, unsigned q, float gain, float *l, float *r, int n, const float *mod)
{
    float t[64];
    if (!b || q >= 16u || b->magic != PM_MAGIC)
        return;
    pm_fade_add(b, q, gain, l, r, n);
    for (unsigned k = 0; k < PM_VOICES; k++) {
        if (b->v_kind[k] != LOTAR_MODEL)
            continue;
        struct lotar_voice *v = &b->v[k].l;
        if (!v->on || v->pad != q)
            continue;
        float g = gain * v->level;
        lotar_voice_move(v, mod);
        for (int at = 0; at < n && v->on; at += 64) {
            int m = n - at < 64 ? n - at : 64;
            lotar_voice_run(v, t, m);
            for (int i = 0; i < m; i++) {
                float x = t[i] * g;
                l[at + i] += x;
                if (r) r[at + i] += x;
            }
        }
        if (!v->on)
            b->v_kind[k] = 0;
    }
}

void lotar_quiet(struct lotar_bank *b, unsigned q)
{
    pm_quiet(b, q, LOTAR_MODEL);
}

int lotar_busy(const struct lotar_bank *b, unsigned q)
{
    if (b && b->magic == PM_MAGIC)
        for (unsigned k = 0; k < PM_VOICES; k++)
            if (b->v_kind[k] == LOTAR_MODEL && b->v[k].l.on && b->v[k].l.pad == q)
                return 1;
    return 0;
}

/* ---- .ins lines (`lotar <name> <val>`) ---- */

static int number(const char **p, float *out)
{
    const char *s = *p;
    double v = 0, scale = 1;
    int neg = 0, digits = 0;
    while (*s == ' ') s++;
    if (*s == '-') neg = 1, s++;
    for (; *s >= '0' && *s <= '9'; s++, digits++)
        if (v < 1e9) v = v * 10.0 + (*s - '0');
    if (*s == '.')
        for (s++; *s >= '0' && *s <= '9'; s++, digits++)
            if (scale < 1e9) { v = v * 10.0 + (*s - '0'); scale *= 10.0; }
    if (!digits || (*s && *s != ' '))
        return 0;
    v /= scale;
    *out = (float)(neg ? -v : v);
    *p = s;
    return 1;
}

static unsigned put(char *to, unsigned n, unsigned size, char c)
{
    if (n < size - 1u) to[n++] = c;
    to[n] = 0;
    return n;
}

static unsigned put_num(char *to, unsigned n, unsigned size, float v)
{
    char b[12];
    unsigned k = 0, dec = 0;
    double x = v < 0 ? -(double)v : (double)v;
    n = put(to, n, size, ' ');
    if (v < 0) n = put(to, n, size, '-');
    while (dec < 9u && x < 999999.5 && x > 0) x *= 10.0, dec++;
    uint32_t u = (uint32_t)(x + 0.5);
    while (dec && u % 10u == 0u) u /= 10u, dec--;
    do b[k++] = (char)('0' + u % 10u); while ((u /= 10u) != 0u && k < 10u);
    while (k <= dec) b[k++] = '0';
    while (k) {
        if (k == dec) n = put(to, n, size, '.');
        n = put(to, n, size, b[--k]);
    }
    return n;
}

int lotar_line(struct lotar_patch *p, const char *s)
{
    char name[8];
    unsigned n = 0, i;
    while (*s == ' ') s++;
    for (; *s && *s != ' '; s++)
        if (n < sizeof name - 1u) name[n++] = *s;
    name[n] = 0;
    if (n == 6u && name[0] == 's' && name[1] == 'a' && name[2] == 'm' && name[3] == 'p' && name[4] == 'l' && name[5] == 'e') {
        while (*s == ' ') s++;
        unsigned k = 0;
        while (s[k] && s[k] != '\r' && s[k] != '\n' && k < LOTAR_NAME - 1u) {
            p->sample[k] = s[k];
            k++;
        }
        for (; k < LOTAR_NAME; k++)
            p->sample[k] = 0;
        return 1;
    }
    for (i = 0; i < LOTAR_PN; i++) {
        unsigned k = 0;
        while (k < 7u && l_rng[i].name[k] && l_rng[i].name[k] == name[k]) k++;
        if (n == k && (k == 7u || !l_rng[i].name[k])) break;
    }
    if (i == LOTAR_PN)
        return 0;
    float v;
    if (!number(&s, &v))
        return 0;
    ((float *)&p->d)[i] = g_lim(v, l_rng[i].lo, l_rng[i].hi);
    return 1;
}

unsigned lotar_text(const struct lotar_patch *p, unsigned i, char *to, unsigned size)
{
    unsigned n = 0;
    to[0] = 0;
    if (i == LOTAR_PN) {
        if (!p->sample[0])
            return 0;
        for (const char *s = "lotar sample "; *s; s++)
            n = put(to, n, size, *s);
        for (unsigned k = 0; k < LOTAR_NAME - 1u && p->sample[k]; k++)
            n = put(to, n, size, p->sample[k]);
        return put(to, n, size, '\n');
    }
    if (i > LOTAR_PN)
        return 0;
    for (const char *s = "lotar "; *s; s++)
        n = put(to, n, size, *s);
    for (unsigned k = 0; k < 7u && l_rng[i].name[k]; k++)
        n = put(to, n, size, l_rng[i].name[k]);
    n = put_num(to, n, size, ((const float *)&p->d)[i]);
    return put(to, n, size, '\n');
}

/* ---- Project XML (<lotar ...> inside <lpad>) ---- */

#define FN(a) ((a) | 1u)
#define xml_open  ((void (*)(void *, const char *, int))FN(0x0804b810u))
#define xml_close ((void (*)(void *, int))FN(0x0804b30cu))
#define xml_print ((void (*)(void *, const char *, ...))FN(0x0804b1c4u))
#define xml_first ((void *(*)(void *, const char *))FN(0x08049ea4u))
#define xml_attr  ((void *(*)(void *, const char *))FN(0x0804a4c4u))
#define xml_text  ((void (*)(void *, const char *, int))FN(0x0804b6e8u))
#define xml_str   ((const char *(*)(void *, const char *, const char *))FN(0x0804a66cu))
#define xml_qint  ((int (*)(void *, int *))FN(0x0804a03cu))
#define fw_ticks  ((uint32_t (*)(void))FN(0x08088d20u))

static double unit_of(unsigned i) { return l_rng[i].hi > 2000.0f ? 1e4 : 1e6; }

void lotar_save_xml(void *prn, const struct lotar_patch *p)
{
    xml_open(prn, "lotar", 0);
    for (unsigned i = 0; i < LOTAR_PN; i++) {
        char name[8];
        unsigned n = 0;
        for (; n < 7u && l_rng[i].name[n]; n++)
            name[n] = l_rng[i].name[n];
        name[n] = 0;
        double v = (double)((const float *)&p->d)[i] * unit_of(i);
        xml_print(prn, " %s=\"%d\"", name, (int)(v < 0 ? v - 0.5 : v + 0.5));
    }
    if (p->sample[0]) {
        xml_print(prn, " sample=\"");
        xml_text(prn, p->sample, 0);
        xml_print(prn, "\"");
    }
    xml_close(prn, 0);
}

void lotar_load_xml(void *lpad, uint8_t *mem, unsigned q)
{
    void *el = lpad ? xml_first(lpad, "lotar") : 0;
    if (q >= 16u)
        return;
    struct goat_keep *keep = keep_of(mem);
    struct lotar_patch *p = (struct lotar_patch *)&keep->p[q];
    wait_for(keep, 1u << q, 0);
    lotar_default(p);
    for (unsigned i = 0; el && i < LOTAR_PN; i++) {
        char name[8];
        unsigned n = 0;
        for (; n < 7u && l_rng[i].name[n]; n++)
            name[n] = l_rng[i].name[n];
        name[n] = 0;
        int v = 0;
        void *a = xml_attr(el, name);
        if (a && xml_qint(a, &v) == 0)
            ((float *)&p->d)[i] = g_lim((float)((double)v / unit_of(i)), l_rng[i].lo, l_rng[i].hi);
    }
    if (el) {
        const char *s = xml_str(el, "sample", 0);
        for (unsigned i = 0; s && i < LOTAR_NAME - 1u && s[i]; i++)
            p->sample[i] = s[i];
    }
    lotar_load(mem, q, p);
}

/* ---- WAV sample import (shares GOAT's disk-task & shared pm_bank file/pcm pool) ---- */

static int same_name(const char *a, const char *b)
{
    unsigned i = 0;
    while (i < LOTAR_NAME && a[i] && a[i] == b[i])
        i++;
    return i == LOTAR_NAME || a[i] == b[i];
}

void lotar_pulse_poll(uint8_t *mem)
{
    goat_pulse_poll(mem);
}

int lotar_pulse_state(uint8_t *mem, unsigned q)
{
    const struct pm_bank *b = pm_of(mem);
    if (!b || b->magic != PM_MAGIC || q >= 16u || b->pad_kind[q] != LOTAR_MODEL || b->pad[q].l.set != LOTAR_MAGIC)
        return -1;
    if (!b->pad[q].l.p.sample[0])
        return GF_FREE;
    for (unsigned i = 0; i < GOAT_FILES; i++)
        if (b->file[i].state != GF_FREE && same_name(b->file[i].name, b->pad[q].l.p.sample))
            return (int)b->file[i].state;
    return GF_LOAD;
}

int lotar_pulse_set(uint8_t *mem, unsigned q, const char *path)
{
    static const char dir[] = "\\INSTRUMENTS\\";
    struct pm_bank *b = pm_of(mem);
    unsigned n = 0, i = 0;
    if (!b || q >= 16u)
        return 0;
    struct goat_keep *keep = keep_of(mem);
    if ((keep->wait >> q & 1u) && (in_get(mem)->lotar_known >> q & 1u))
        lotar_poll(mem);                                /* flush pending patch so it won't overwrite sample[] */
    if (b->magic != PM_MAGIC)
        pm_start(b);
    struct lotar_pad *a = pad_of(b, q);
    while (dir[i] && (path[i] == dir[i] || (path[i] | 32) == (dir[i] | 32)))
        i++;
    if (!dir[i])
        path += i;
    while (path[n])
        n++;
    if (!n || n >= LOTAR_NAME)
        return 0;
    uint32_t pm = irq_off();
    for (i = 0; i < GOAT_FILES; i++)
        if (b->file[i].state >= GF_BAD && same_name(b->file[i].name, path))
            b->file[i].state = GF_FREE;
    char *to = a->p.sample;
    for (i = 0; i < LOTAR_NAME; i++)
        to[i] = i < n ? path[i] : 0;
    a->p.d.exc = 5.0f; /* Sample exciter */
    a->p.d.smp = 3.0f; /* Own WAV */
    irq_restore(pm);
    return 1;
}

/* ---- Model page resonator spectrum ---- */

#define PIC_X0  12
#define PIC_W   296
#define PIC_TOP 120
#define PIC_BOT 212

int lotar_x(float hz)
{
    return PIC_X0 + (int)(PIC_W * g_log(g_lim(hz, 50.0f, 8000.0f) * (1.0f / 50.0f)) * (1.0f / 5.0751738f));
}

void lotar_draw(const struct lotar_patch *p, uint8_t *buf, int cw, int ch)
{
    static const uint8_t ink[3] = {11, 15, 20}; /* string cyan, body white, air yellow */
    static const float grid[3] = {100.0f, 1000.0f, 5000.0f};
    struct lotar_mark m[32];
    if (cw < 320 || ch < 240)
        return;
    uint8_t ground = buf[92 * cw + 316];
    for (int y = 90; y < 240; y++)
        for (int x = y < PIC_TOP - 8 ? 146 : 0; x < (y < PIC_TOP - 8 ? 174 : 320); x++)
            buf[y * cw + x] = ground;
    for (int i = 0; i < 3; i++)
        for (int y = PIC_TOP; y < PIC_BOT; y += 3)
            buf[y * cw + lotar_x(grid[i])] = 7;
    for (int x = PIC_X0; x < PIC_X0 + PIC_W; x++)
        buf[PIC_BOT * cw + x] = 7;
    int n = lotar_tones(&p->d, m);
    for (int i = 0; i < n; i++) {
        int x = lotar_x(m[i].hz);
        if (m[i].kind == 2) {
            for (int y = PIC_TOP + 4; y < PIC_BOT; y += 5)
                buf[y * cw + x] = buf[y * cw + x + 1] = ink[2];
        } else {
            int h = (int)((PIC_BOT - PIC_TOP - 4) * g_lim(m[i].level, 0.0f, 1.0f));
            for (int y = PIC_BOT - h; y < PIC_BOT; y++)
                buf[y * cw + x] = buf[y * cw + x + 1] = ink[m[i].kind];
        }
    }
}

/* ---- 2x6 Keys Table helper ---- */

void lotar_scale_notes(const struct lotar_patch *p, uint8_t out_midi[6], uint8_t out_open[6])
{
    int tun = p->d.tun >= 0.5f ? 1 : 0;
    int sc = (int)g_lim(g_round(p->d.scale), 0.0f, 2.0f);
    uint8_t root = l_tun_midi[tun][0];
    for (int i = 0; i < 6; i++) {
        uint8_t m = (uint8_t)(root + (i < 5 ? l_scales[sc][i] : 12));
        out_midi[i] = m;
        out_open[i] = 0;
        for (int s = 0; s < 4; s++)
            if (l_tun_midi[tun][s] == m)
                out_open[i] = (uint8_t)(s + 1);
    }
}

/* ---- Knobs (pages 0..6 LOTAR tab, 7 Main, 8 Strum) ---- */

enum {
    LK_PCT, LK_X, LK_HZ, LK_TIME, LK_MS, LK_RATE, LK_EXC, LK_SMP, LK_PLAY, LK_KEY,
    LK_SEMI, LK_REL, LK_HC, LK_BT, LK_BSH, LK_BOTH, LK_CB, LK_FMR, LK_HT, LK_RT,
    LK_TUN, LK_SCALE, LK_CT, LK_OFF, LK_AGAIN, LK_KMAP, LK_SFOLD, LK_SLEN, LK_PLAYMODE
};
#define F_(f) ((uint8_t)(__builtin_offsetof(struct lotar_params, f) / 4u))

struct l_knob_desc { char name[10]; uint8_t f, how; };

static const struct l_knob_desc l_knobs[6][8] = {
    /* 0: Body (7/8 — SERIES removed) */
    {{"TYPE", F_(bt), LK_BT}, {"SHAPE", F_(bsh), LK_BSH}, {"ATTACK", F_(bat), LK_TIME}, {"RELEASE", F_(ring), LK_TIME},
     {"HARMONY", F_(bh), LK_BOTH}, {"AIR TONE", F_(air), LK_HZ}, {"BODY TONE", F_(body), LK_HZ}, {"", 0, 0}},
    /* 1: Col (5 Lotar + pad FILTER/RES at slots 6,7 = LAST — A/B MIX removed) */
    {{"AMOUNT", F_(ca), LK_PCT}, {"FOLD/FM", F_(cb), LK_CB}, {"FM RATIO", F_(fmr), LK_FMR}, {"PATH", F_(fpath), LK_PCT},
     {"SOFT FOLD", F_(cb), LK_SFOLD}, {"", 0, 0}, {"", 0, 0}, {"", 0, 0}},
    /* 2: Strum (5/8) */
    {{"FREE TIME", F_(rub), LK_PCT}, {"TOP SPEED", F_(rate), LK_RATE}, {"SWEEP", F_(sweep), LK_MS}, {"OPEN STR", F_(open), LK_PCT},
     {"SWELL", F_(swell), LK_PCT}, {"", 0, 0}, {"", 0, 0}, {"", 0, 0}},
    /* 3: Hnd (5/8 — Metal Rattle removed) */
    {{"KNOCK", F_(knock), LK_PCT}, {"HAND", F_(ht), LK_HT}, {"WEIGHT", F_(kw), LK_PCT}, {"BOUNCE", F_(kb), LK_PCT},
     {"CRACK", F_(sn), LK_PCT}, {"", 0, 0}, {"", 0, 0}, {"", 0, 0}},
    /* 4: Exc (8/8 — LEVEL max 0 dB; slots 4..7 swap to Sample controls when EXCITER is Smp:*) */
    {{"EXCITER", F_(exc), LK_EXC}, {"LEVEL", F_(exl), LK_PCT}, {"CUTOFF", F_(hard), LK_PCT}, {"PICK POS", F_(pick), LK_PCT},
     {"NOISE LVL", F_(nzl), LK_PCT}, {"NOISE CUT", F_(nzc), LK_HZ}, {"FNGR DAMP", F_(rel), LK_REL}, {"STR HARM", F_(sh), LK_PCT}},
    /* 5: Main (7 Lotar knobs after pad LEVEL = 8/8: Left=LEVEL,DECAY,SIZE,VARIATION | Right=ATTACK,RELEASE,BRIGHT,NECK SIZE) */
    {{"DECAY", F_(ring), LK_TIME}, {"SIZE", F_(body), LK_HZ}, {"VARIATION", F_(hand), LK_PCT},
     {"ATTACK", F_(sat), LK_TIME}, {"RELEASE", F_(t60), LK_TIME}, {"BRIGHT", F_(bright), LK_PCT}, {"NECK SIZE", F_(neck), LK_PCT}, {"", 0, 0}}
};

static const struct l_knob_desc l_exc_smp[4] = {
    {"START", F_(sstart), LK_PCT}, {"LENGTH", F_(slen), LK_SLEN}, {"SPEED", F_(sspeed), LK_SEMI}, {"PLAY", F_(splay), LK_PLAYMODE}
};

static const struct l_knob_desc *knob_desc(const struct lotar_patch *p, unsigned page, unsigned k)
{
    if (page > LOTAR_MAIN || k >= 8u)
        return 0;
    if (page == LOTAR_EXC && k >= 4u && p && p->d.exc >= 4.5f)
        return &l_exc_smp[k - 4u];
    return l_knobs[page][k].name[0] ? &l_knobs[page][k] : 0;
}

const uint16_t lotar_mod_ids[LM_COUNT] = {
    P_LXR_COARSE, P_LXR_MOD, P_LXR_DRIVE, P_LXR_FM_AMT, P_LXR_P_DEC, P_LXR_SNAP, P_LXR_PWM, P_LXR_CLICK
};

unsigned lotar_target(unsigned page, unsigned k)
{
    static const uint8_t f[LM_COUNT] = {
        F_(body), F_(mix), F_(couple), F_(ca), F_(t60), F_(bright), F_(pick), F_(ring)
    };
    const struct l_knob_desc *d = knob_desc(0, page, k);
    if (!d)
        return 0;
    for (unsigned i = 0; i < LM_COUNT; i++)
        if (f[i] == d->f)
            return lotar_mod_ids[i];
    return 0;
}

const char *lotar_knob_name_p(const struct lotar_patch *p, unsigned page, unsigned k)
{
    const struct l_knob_desc *d = knob_desc(p, page, k);
    return d ? d->name : 0;
}

const char *lotar_knob_name(unsigned page, unsigned k)
{
    return lotar_knob_name_p(0, page, k);
}

static int by_ear(unsigned how) { return how == LK_HZ || how == LK_TIME || how == LK_REL || how == LK_HC || how == LK_SLEN; }

static unsigned exc_to_idx(const struct lotar_patch *p)
{
    int e = (int)g_lim(g_round(p->d.exc), 0.0f, 5.0f);
    if (e >= 5)
        return 4u + (unsigned)g_lim(g_round(p->d.smp), 0.0f, 3.0f);
    if (e == 4)
        return 1u; /* legacy Particles -> Finger */
    return (unsigned)e;
}

int lotar_knob_get(const struct lotar_patch *p, unsigned page, unsigned k)
{
    const struct l_knob_desc *d = knob_desc(p, page, k);
    if (!d)
        return 0;
    unsigned how = d->how;
    if (how == LK_AGAIN || how == LK_KMAP)
        return 0;
    if (how == LK_EXC)
        return (int)(exc_to_idx(p) * 1000u / 7u);
    if (how == LK_PLAYMODE) {
        unsigned m = (p->d.splay >= 0.5f ? 2u : 0u) | (p->d.skey >= 0.5f ? 1u : 0u);
        return (int)(m * 1000u / 3u);
    }
    if (how == LK_SFOLD) {
        float sf = p->d.ca * g_min(1.0f, 2.0f * (1.0f - p->d.cb));
        return (int)(g_lim(sf, 0.0f, 1.0f) * 1000.0f + 0.5f);
    }
    unsigned fi = d->f;
    const struct l_range *r = &l_rng[fi];
    float v = g_lim(((const float *)&p->d)[fi], r->lo, r->hi);
    float x = (by_ear(how) && r->lo > 0.0f) ? g_log(v / r->lo) / g_log(r->hi / r->lo) : (v - r->lo) / (r->hi - r->lo);
    return (int)(x * 1000.0f + 0.5f);
}

void lotar_knob_set(uint8_t *mem, unsigned q, unsigned page, unsigned k, int v)
{
    if (!mem || q >= 16u)
        return;
    struct lotar_bank *b = lotar_of(mem);
    struct goat_keep *keep = keep_of(mem);
    struct lotar_patch *tp;
    if (b) {
        if ((keep->wait >> q & 1u) && (in_get(mem)->lotar_known >> q & 1u))
            lotar_poll(mem);
        if (b->magic != PM_MAGIC || b->pad_kind[q] != LOTAR_MODEL || b->pad[q].l.set != LOTAR_MAGIC) {
            struct lotar_patch def;
            lotar_default(&def);
            lotar_give(mem, q, &def);
        }
        tp = &b->pad[q].l.p;
    } else {
        tp = (struct lotar_patch *)&keep->p[q];
        if (!(in_get(mem)->lotar_known >> q & 1u)) {
            lotar_default(tp);
            in_get(mem)->lotar_known |= (uint16_t)(1u << q);
        }
        keep->known &= ~(1u << q);
        wait_for(keep, 1u << q, 1);
    }
    const struct l_knob_desc *d = knob_desc(tp, page, k);
    if (!d)
        return;
    unsigned how = d->how;
    if (how == LK_KMAP)
        return;
    if (how == LK_AGAIN) {
        if (b)
            for (int i = 0; i < 4; i++)
                tp->d.off[i] = g_round((rnd1(b) * 2.0f - 1.0f) * 100.0f) * 0.01f;
        return;
    }
    if (how == LK_EXC) {
        float x = g_lim((float)v * 0.001f, 0.0f, 1.0f);
        unsigned idx = (unsigned)g_min(g_floor(x * 8.0f), 7.0f);
        if (idx < 4u) {
            tp->d.exc = (float)idx;
        } else {
            tp->d.exc = 5.0f;
            tp->d.smp = (float)(idx - 4u);
        }
        return;
    }
    if (how == LK_PLAYMODE) {
        float x = g_lim((float)v * 0.001f, 0.0f, 1.0f);
        unsigned m = (unsigned)g_min(g_floor(x * 4.0f), 3.0f);
        tp->d.splay = (m & 2u) ? 1.0f : 0.0f;
        tp->d.skey = (m & 1u) ? 1.0f : 0.0f;
        return;
    }
    if (how == LK_SFOLD) {
        float sf = g_lim((float)v * 0.001f, 0.0f, 1.0f);
        float fm = tp->d.ca * g_min(1.0f, 2.0f * tp->d.cb);
        float ca = g_max(sf, fm);
        float cb = ca > 1e-6f ? (fm >= sf ? 1.0f - sf / (2.0f * ca) : fm / (2.0f * ca)) : 0.5f;
        tp->d.ca = ca;
        tp->d.cb = g_lim(cb, 0.0f, 1.0f);
        return;
    }
    unsigned fi = d->f;
    const struct l_range *r = &l_rng[fi];
    float x = g_lim((float)v * 0.001f, 0.0f, 1.0f);
    if (how == LK_SMP || how == LK_PLAY || how == LK_KEY || how == LK_BT ||
        how == LK_BSH || how == LK_HT || how == LK_RT || how == LK_TUN || how == LK_SCALE)
        x = g_min(g_floor(x * (r->hi + 1.0f)), r->hi) / r->hi;
    float val = (by_ear(how) && r->lo > 0.0f) ? r->lo * g_pow(r->hi / r->lo, x) : r->lo + (r->hi - r->lo) * x;
    if (how == LK_FMR) {
        static const float rats[5] = {0.5f, 1.0f, 2.0f, 3.0f, 4.0f};
        float best = rats[0];
        for (int i = 1; i < 5; i++)
            if (g_abs(rats[i] - val) < g_abs(best - val)) best = rats[i];
        val = best;
    }
    ((float *)&tp->d)[fi] = val;
}

static unsigned put_dec(char *to, unsigned n, unsigned size, float v, unsigned dec)
{
    static const uint16_t ten[4] = {1, 10, 100, 1000};
    unsigned u = (unsigned)(v * (float)ten[dec] + 0.5f), d = 1;
    while (d <= u / 10u || d < ten[dec]) d *= 10u;
    for (; d; d /= 10u) {
        n = put(to, n, size, (char)('0' + u / d % 10u));
        if (dec && d == ten[dec]) n = put(to, n, size, '.');
    }
    return n;
}

void lotar_knob_text(const struct lotar_patch *p, unsigned page, unsigned k, char *to, unsigned size)
{
    static const char *const excs[8] = {"Plectrum", "Finger", "ThmbSlap", "Hammer", "Smp:Tap", "Smp:Clck", "Smp:Brth", "Smp:Own"};
    static const char *const smps[4] = {"Tap", "Click", "Breath", "Own"};
    static const char *const pms[4] = {"Once/Fix", "Once/Fol", "Loop/Fix", "Loop/Fol"};
    static const char *const hts[6] = {"OldPush", "Palm", "Finger", "Stick", "Mallet", "Knuckle"};
    static const char *const scs[3] = {"MinPent", "MajPent", "Hijaz"};
    static const char *const bshs[3] = {"Square", "Rounded", "Round"};
    unsigned n = 0;
    to[0] = 0;
    const struct l_knob_desc *d = knob_desc(p, page, k);
    if (!d)
        return;
    unsigned how = d->how;
    unsigned fi = d->f;
    float v = ((const float *)&p->d)[fi];
    const char *unit = "";

    if (how == LK_PCT || how == LK_SFOLD)
        n = put_dec(to, n, size, (float)lotar_knob_get(p, page, k) * 0.1f, 0), unit = "%";
    else if (how == LK_X)
        n = put_dec(to, n, size, v, 2), unit = "x";
    else if (how == LK_HZ)
        n = put_dec(to, n, size, v < 1000.0f ? v : v * 0.001f, v < 1000.0f ? 0 : 1), unit = v < 1000.0f ? "Hz" : "kHz";
    else if (how == LK_HC) {
        if (v >= 15900.0f) unit = "Off";
        else n = put_dec(to, n, size, v < 1000.0f ? v : v * 0.001f, v < 1000.0f ? 0 : 1), unit = v < 1000.0f ? "Hz" : "kHz";
    } else if (how == LK_REL) {
        if (v >= 3.9f) unit = "Off";
        else n = v < 1.0f ? put_dec(to, n, size, v * 1000.0f, 0) : put_dec(to, n, size, v, 2), unit = v < 1.0f ? "ms" : "s";
    } else if (how == LK_TIME)
        n = v < 1.0f ? put_dec(to, n, size, v * 1000.0f, 0) : put_dec(to, n, size, v, 2), unit = v < 1.0f ? "ms" : "s";
    else if (how == LK_SLEN)
        n = v < 1000.0f ? put_dec(to, n, size, v, 0) : put_dec(to, n, size, v * 0.001f, 2), unit = v < 1000.0f ? "ms" : "s";
    else if (how == LK_SEMI) {
        float sr = g_round(v);
        if (sr > 0.5f) n = put(to, n, size, '+');
        else if (sr < -0.5f) n = put(to, n, size, '-');
        n = put_dec(to, n, size, g_abs(sr), 0);
        unit = "st";
    } else if (how == LK_MS)
        n = put_dec(to, n, size, v, 0), unit = "ms";
    else if (how == LK_RATE)
        n = put_dec(to, n, size, v, 1), unit = "/s";
    else if (how == LK_EXC)
        unit = excs[exc_to_idx(p)];
    else if (how == LK_PLAYMODE)
        unit = pms[(p->d.splay >= 0.5f ? 2u : 0u) | (p->d.skey >= 0.5f ? 1u : 0u)];
    else if (how == LK_SMP)
        unit = smps[(unsigned)g_lim(g_round(v), 0.0f, 3.0f)];
    else if (how == LK_PLAY)
        unit = v < 0.5f ? "Once" : "Loop";
    else if (how == LK_KEY)
        unit = v < 0.5f ? "Fixed" : "Follow";
    else if (how == LK_BT)
        unit = v < 0.5f ? "Skin" : "Body";
    else if (how == LK_BSH)
        unit = bshs[(unsigned)g_lim(g_round(v), 0.0f, 2.0f)];
    else if (how == LK_HT)
        unit = hts[(unsigned)g_lim(g_round(v), 0.0f, 5.0f)];
    else if (how == LK_RT)
        unit = v < 0.5f ? "Rings" : "Bell";
    else if (how == LK_TUN)
        unit = v < 0.5f ? "A" : "C";
    else if (how == LK_SCALE)
        unit = scs[(unsigned)g_lim(g_round(v), 0.0f, 2.0f)];
    else if (how == LK_FMR)
        n = put_dec(to, n, size, v, v < 1.0f ? 1 : 0), unit = "x";
    else if (how == LK_CB) {
        if (v < 0.02f) unit = "Fold";
        else if (v > 0.98f) unit = "FM";
        else {
            n = put_dec(to, n, size, (1.0f - v) * 100.0f, 0);
            n = put(to, n, size, '/');
            n = put_dec(to, n, size, v * 100.0f, 0);
        }
    } else if (how == LK_CT)
        n = put_dec(to, n, size, v, 0), unit = "ct";
    else if (how == LK_OFF) {
        float ct = v * p->d.ear;
        n = put(to, n, size, ct < -0.4f ? '-' : '+');
        n = put_dec(to, n, size, g_abs(ct), 0);
        unit = "ct";
    } else if (how == LK_BOTH) {
        if (g_abs(v) >= 0.005f) n = put(to, n, size, v < 0 ? '-' : '+');
        n = put_dec(to, n, size, g_abs(v) * 100.0f, 0);
        unit = "%";
    } else if (how == LK_AGAIN)
        unit = "Turn";
    else if (how == LK_KMAP)
        unit = p->d.tun >= 0.5f ? "C3/C4" : "A2/A3";

    while (*unit)
        n = put(to, n, size, *unit++);
}
