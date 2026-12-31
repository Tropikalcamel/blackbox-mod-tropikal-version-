/*
 * GOAT (goat.h), bank 2: the pads' drums and hits, and the `goat` lines of an instrument file. The sound is goat_dsp.c.
 *
 * goat <drum number> v            goat tune 260
 * goat <stroke number> v v v v    goat pos 0.12 0.86 0.8 0.42      (strokes 1 to 4)
 *
 * Keys: C D E F = strokes 1 to 4, G = 1 and 2 in turn, A = 2 and 3 in turn, B = all four in turn; a black key = a ghost of
 * the white key to its left; the same in every octave. The pad itself (note 60) is stroke 1.
 * Nothing here calls the cave.
 */
#include "goat.h"
#include "dyn.h"
#include "lxr_engine.h"
#include "goat_math.h"

#pragma GCC optimize("no-tree-loop-distribute-patterns")

#define FIELDS (GOAT_DN + GOAT_SN)
struct range { char name[8]; float lo, hi; };
static const struct range g_rng[] = {             /* the emulator's faders, in the structs' order; outside them the sound is untested */
    {"tune", 30, 700}, {"decay", .05f, 3}, {"tilt", 0, 2.5f}, {"thick", 0, 1}, {"glide", 0, 48}, {"rough", 0, 1}, {"sat", 0, 1},
    {"bfreq", 30, 1500}, {"couple", 0, .7f}, {"bring", .03f, 1.5f}, {"air", 0, 12}, {"cfreq", 100, 4000}, {"cring", .01f, .8f},
    {"clay", 0, 1}, {"ratio", .25f, 8}, {"fm", 0, 1}, {"am", 0, 1}, {"growl", 0, 1}, {"cfm", 0, 1}, {"ceil", 400, 8000},
    {"mfold", 0, 1}, {"buzz", 0, 1}, {"sdet", 0, 100}, {"sring", .03f, 3}, {"sdly", 0, .008f}, {"fold", 0, 1}, {"size", .4f, 2.5f},
    {"cbuzz", 0, 1}, {"fbk", 0, 1}, {"shkt", .05f, 2}, {"shake", 0, 1}, {"shkr", 4, 60}, {"hum", 0, 1}, {"rise", 0, .4f},
    {"cont", 0, 1}, {"wall", 0, 1}, {"sfold", 0, 1}, {"fpath", 0, 1}, {"gsk", 0, 1}, {"shi", 0, 1}, {"sht", .03f, .6f},
    {"sub", 0, 1}, {"sbt", -36, 12}, {"sbd", .03f, 3}, {"lpd", .05f, 3}, {"lpc", 0, 1}, {"mft", 0, 1}, {"msy", 0, 1}, {"flt", 0, 1},
    {"gld", 0, 1}, {"gsl", -1, 1},
    {"pos", .02f, .96f}, {"hard", 0, 1}, {"noise", 0, 1}, {"mute", 0, 1}, {"mdr", 0, 1}, {"exl", 0, 1}, {"exlp", 200, 20000},
    {"nzlp", 200, 20000}, {"nzt", 0, 1.5f}, {"xc", 0, 3}, {"wgt", 0, 1}, {"bnc", 0, 1}, {"ht", 0, 4},
    {"xln", .002f, GOAT_PULSE_S}, {"xst", 0, 1}, {"xsp", -24, 24}
};
_Static_assert(sizeof g_rng / sizeof g_rng[0] == FIELDS, "one range per number, in the structs' order");
_Static_assert(sizeof(struct goat_bank) <= DYN_GOAT_BYTES, "goat_bank exceeds its block");

static const float g_def[GOAT_PN] = {
#include "goat_def.inc"
};

/* ---- the pads ---- */

void goat_default(struct goat_patch *p)
{
    for (unsigned i = 0; i < GOAT_PN; i++)
        ((float *)p)[i] = g_def[i];
}

struct goat_bank *goat_of(uint8_t *mem)
{
    if (!mem)
        return 0;
    uint32_t p = DYN_GOAT_PTR(mem);
    if (p < 0xc0000000u || p >= 0xc4000000u)
        return 0;
    return (struct goat_bank *)p;
}

/* a new block holds whatever was there: its owners start it, the GUI task when it hands over a drum and the audio task at the
   first hit. Interrupts off, so that only one of them does. */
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

static void start(struct goat_bank *b)
{
    uint32_t pm = irq_off();
    if (b->magic != GOAT_MAGIC) {
        for (unsigned q = 0; q < 16u; q++)
            b->pad[q].set = 0;
        for (unsigned i = 0; i < GOAT_VOICES; i++)
            b->v[i].on = 0;
        for (unsigned i = 0; i < GOAT_FILES; i++)
            b->file[i].state = GF_FREE;
        for (unsigned i = 0; i < 16u * GOAT_STROKES; i++)
            b->pick[i / GOAT_STROKES][i % GOAT_STROKES] = 0, b->sum[i / GOAT_STROKES][i % GOAT_STROKES].e = 0.0f;
        b->rng = 0x2545f491u;
        b->seed = 1u;
        b->age = 0;
        b->fading = 0;
        b->magic = GOAT_MAGIC;
    }
    irq_restore(pm);
}

static uint32_t rnd(struct goat_bank *b)
{
    uint32_t x = b->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return b->rng = x;
}

static float rnd1(struct goat_bank *b) { return (float)(rnd(b) >> 8) * (1.0f / 16777216.0f); }      /* 0 .. 1 */

/* everything of a pad but its drum */
static void fresh(struct goat_bank *b, struct goat_pad *a)
{
    for (unsigned i = 0; i < GOAT_STROKES; i++) {
        a->reg[i] = (uint8_t)(rnd(b) >> 9);
        a->dv[i] = 0;
        a->pv[i] = 0;
    }
    a->path = (uint8_t)(rnd(b) >> 9);
    for (unsigned i = 0; i < sizeof a->turn; i++)
        a->turn[i] = 0;
    a->set = GOAT_MAGIC;
}

static struct goat_pad *pad_of(struct goat_bank *b, unsigned q)
{
    struct goat_pad *a = &b->pad[q];
    if (a->set != GOAT_MAGIC) {
        goat_default(&a->p);
        fresh(b, a);
    }
    return a;
}

int goat_give(uint8_t *mem, unsigned q, const struct goat_patch *p)
{
    struct goat_bank *b = goat_of(mem);
    if (!b || q >= 16u)
        return 0;
    if (b->magic != GOAT_MAGIC)
        start(b);
    uint32_t pm = irq_off();                            /* 464 bytes: no hit may read half a drum */
    struct goat_pad *a = &b->pad[q];
    for (unsigned i = 0; i < GOAT_PN; i++)
        ((float *)&a->p)[i] = ((const float *)p)[i];
    fresh(b, a);
    irq_restore(pm);
    return 1;
}

const struct goat_patch *goat_get(uint8_t *mem, unsigned q)
{
    struct goat_bank *b = goat_of(mem);
    if (!b || q >= 16u || b->magic != GOAT_MAGIC || b->pad[q].set != GOAT_MAGIC)
        return (const struct goat_patch *)g_def;
    return &b->pad[q].p;
}

/* ---- as loaded ---- */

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
    uint32_t pm = irq_off();                            /* the load's task and the GUI task both write it */
    k->wait = on ? k->wait | bit : k->wait & ~bit;
    irq_restore(pm);
}

void goat_forget(uint8_t *mem)
{
    struct goat_keep *k = keep_of(mem);
    k->wait = 0;
    k->known = 0;
}

void goat_load(uint8_t *mem, unsigned q, const struct goat_patch *p)
{
    struct goat_keep *k = keep_of(mem);
    if (q >= 16u)
        return;
    wait_for(k, 1u << q, 0);
    for (unsigned i = 0; i < GOAT_PN && p != &k->p[q]; i++)
        ((volatile float *)&k->p[q])[i] = ((const float *)p)[i];
    k->known |= 1u << q;
    __asm volatile("dmb" ::: "memory");
    wait_for(k, 1u << q, 1);
}

struct goat_patch *goat_reader(uint8_t *mem) { return &keep_of(mem)->p[GOAT_READER]; }

void goat_reset(uint8_t *mem, unsigned q)
{
    struct goat_keep *k = keep_of(mem);
    if (q >= 16u)
        return;
    if (k->known >> q & 1u)
        wait_for(k, 1u << q, 1);
    else
        goat_load(mem, q, (const struct goat_patch *)g_def);
    goat_poll(mem);
}

void goat_poll(uint8_t *mem)
{
    struct goat_keep *k = keep_of(mem);
    for (unsigned q = 0; k->wait && q < 16u; q++)
        if ((k->wait >> q & 1u) && (DYN_LXR_VOICE(mem)[q] != GOAT_MODEL || goat_give(mem, q, &k->p[q])))
            wait_for(k, 1u << q, 0);
    goat_pulse_poll(mem);
}

const struct goat_patch *goat_drum_of(uint8_t *mem, unsigned q)
{
    struct goat_keep *k = keep_of(mem);
    return q < 16u && (k->wait >> q & 1u) ? &k->p[q] : goat_get(mem, q);
}

/* ---- hits, audio task ---- */

/* Mute drift: eight bits go round, the one that falls out comes back in, one time in four flipped; the value follows slowly */
static float drift(struct goat_bank *b, uint8_t *reg, float *v)
{
    unsigned bit = (unsigned)(*reg >> 7) ^ (rnd1(b) < .25f);
    *reg = (uint8_t)(*reg << 1 | bit);
    *v += (((float)*reg * (1.0f / 127.5f) - 1.0f) - *v) * .35f;
    return g_lim(*v * 1.6f, -1.0f, 1.0f) * .93f + (rnd1(b) - .5f) * .14f;
}

/* Path: a second register moves the soft fold's four points */
static void path(struct goat_bank *b, struct goat_pad *a)
{
    unsigned bit = (unsigned)(a->path >> 7) ^ (rnd1(b) < .25f);
    a->path = (uint8_t)(a->path << 1 | bit);
    for (unsigned i = 0; i < 4u; i++) {
        unsigned n = ((unsigned)a->path >> (2u * i) | (unsigned)a->path << (8u - 2u * i)) & 15u;
        a->pv[i] += ((float)n * (1.0f / 7.5f) - 1.0f - a->pv[i]) * .75f;
    }
}

/* the end of a hit that has to stop, faded into its pad's fade buffer */
static void cut(struct goat_bank *b, struct goat_voice *v)
{
    unsigned q = v->pad & 15u;
    float t[GOAT_FADE], *f = b->fade[q];
    if (!v->on)
        return;
    goat_run(v, t, GOAT_FADE);
    int more = (b->fading >> q) & 1u;
    for (int i = 0; i < GOAT_FADE; i++) {
        float x = t[i] * v->level * (1.0f - ((float)i + .5f) * (1.0f / GOAT_FADE));
        f[i] = more ? f[i] + x : x;
    }
    b->fading |= 1u << q;
    v->on = 0;
}

static struct goat_voice *take(struct goat_bank *b, unsigned q, int voices)
{
    struct goat_voice *free = 0, *mine = 0, *old = 0;
    int n = 0;
    for (unsigned i = 0; i < GOAT_VOICES; i++) {
        struct goat_voice *v = &b->v[i];
        if (!v->on) {
            free = v;
            continue;
        }
        if (!old || (int32_t)(v->age - old->age) < 0)
            old = v;
        if (v->pad == q) {
            n++;
            if (!mine || (int32_t)(v->age - mine->age) < 0)
                mine = v;
        }
    }
    struct goat_voice *v = n >= voices ? mine : free ? free : old;
    cut(b, v);
    return v;
}

void goat_note(struct goat_bank *b, unsigned q, unsigned note, unsigned vel, int voices, const float *mod)
{
    static const uint8_t white[12] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
    if (!b || q >= 16u)
        return;
    if (b->magic != GOAT_MAGIC)
        start(b);
    struct goat_pad *a = pad_of(b, q);
    unsigned pc = note % 12u, w = white[pc], k = w;
    int ghost = (0x54au >> pc) & 1u;                    /* C# D# F# G# A# */
    if (w >= 4u) {
        unsigned t = a->turn[w]++;
        k = w == 4u ? (t & 1u) : w == 5u ? 1u + (t & 1u) : (t & 3u);
    }
    struct goat_stroke s;
    for (unsigned i = 0; i < GOAT_SN; i++)
        ((volatile float *)&s)[i] = ((const float *)&a->p.s[k])[i];      /* volatile: no call to memcpy, which is in bank 1 */
    struct goat_drum d;
    for (unsigned i = 0; i < GOAT_DN; i++)
        ((volatile float *)&d)[i] = ((const float *)&a->p.d)[i];
    if (mod[GM_DECAY] != 0.0f)
        d.decay = g_lim(d.decay * g_exp2(mod[GM_DECAY] * 5.9068906f), .05f, 3.0f);        /* .05 .. 3 s */
    if (d.gld <= 0 && mod[GM_DECAY] != 0.0f)
        d.gld = a->p.d.decay * .25f * g_sqrt(d.size);                    /* the pitch envelope's time is not DECAY's target */
    d.glide = g_lim(d.glide + mod[GM_PENV] * 48.0f, 0.0f, 48.0f);
    d.fm = g_max(d.fm, mod[GM_FM] != 0.0f ? 1e-6f : 0.0f);
    d.mfold = g_max(d.mfold, mod[GM_MFOLD] != 0.0f ? 1e-6f : 0.0f);
    d.sub = g_max(d.sub, mod[GM_SUB] != 0.0f ? 1e-6f : 0.0f);
    s.pos += mod[GM_POS] * .94f;
    s.hard = g_lim(s.hard + mod[GM_HARD], 0.0f, 1.0f);
    float v = g_min(1.0f, .1f + .9f * (float)vel * (1.0f / 127.0f)), level = 1.0f;
    if (ghost) {
        s.pos += g_max(0.0f, .8f - s.pos) * .27f;
        s.hard = g_max(0.0f, s.hard - .12f);
        s.mute = g_min(1.0f, s.mute + (1.0f - s.mute) * .18f);
        v = g_max(.06f, v * .58f);
        level = .50118723f;                             /* -6 dB */
    }
    s.pos = g_lim(s.pos + (rnd1(b) - .5f) * .03f, .02f, .96f);
    s.mute = g_lim(s.mute + drift(b, &a->reg[k], &a->dv[k]) * .15f * s.mdr, 0.0f, 1.0f);
    struct goat_voice *x = take(b, q, voices < 1 ? 1 : voices > 2 ? 2 : voices);
    for (unsigned i = 0; i < 4u; i++)
        x->f0[i] = a->pv[i];
    if (a->p.d.sfold > 0)
        path(b, a);
    for (unsigned i = 0; i < 4u; i++)
        x->f1[i] = a->pv[i];
    int32_t z = (int32_t)(b->seed % 127773u) * 16807 - (int32_t)(b->seed / 127773u) * 2836;      /* seed * 16807 % (2^31 - 1), in 32 bits */
    b->seed = (uint32_t)(z > 0 ? z : z + 2147483647);
    struct goat_pulse pu;                               /* no { 0 }: it becomes a call of memset, in bank 1 */
    pu.d = 0;
    pu.n = 0;
    pu.rate = pu.e = 0.0f;
    if (b->pick[q][k]) {
        const struct goat_file *f = &b->file[b->pick[q][k] - 1u];
        pu.d = b->pcm + f->at;
        pu.n = (int)f->n;
        pu.rate = f->rate;
        if (b->sum[q][k].xln == s.xln && b->sum[q][k].xst == s.xst && b->sum[q][k].xsp == s.xsp)
            pu.e = b->sum[q][k].e;
    }
    goat_hit(x, &d, &s, v, (int)b->seed, &pu);
    goat_move(x, mod, 1);
    x->level = level;                                   /* goat_hit clears it */
    x->pad = q;
    x->age = b->age++;
}

void goat_render(struct goat_bank *b, unsigned q, float gain, float *l, float *r, int n, const float *mod)
{
    float t[64];
    if (!b || q >= 16u || b->magic != GOAT_MAGIC)
        return;
    if ((b->fading >> q) & 1u) {
        for (int i = 0; i < GOAT_FADE && i < n; i++) {
            float x = b->fade[q][i] * gain;
            l[i] += x;
            if (r)
                r[i] += x;
        }
        b->fading &= ~(1u << q);
    }
    for (unsigned k = 0; k < GOAT_VOICES; k++) {
        struct goat_voice *v = &b->v[k];
        if (!v->on || v->pad != q)
            continue;
        float g = gain * v->level;
        goat_move(v, mod, 0);
        for (int at = 0; at < n && v->on; at += 64) {
            int m = n - at < 64 ? n - at : 64;
            goat_run(v, t, m);
            for (int i = 0; i < m; i++) {
                float x = t[i] * g;
                l[at + i] += x;
                if (r)
                    r[at + i] += x;
            }
        }
    }
}

void goat_quiet(struct goat_bank *b, unsigned q)
{
    if (!b || b->magic != GOAT_MAGIC)
        return;
    for (unsigned k = 0; k < GOAT_VOICES; k++)
        if (b->v[k].pad == q)
            b->v[k].on = 0;
    b->fading &= ~(1u << q);
}

int goat_busy(const struct goat_bank *b, unsigned q)
{
    if (b && b->magic == GOAT_MAGIC)
        for (unsigned k = 0; k < GOAT_VOICES; k++)
            if (b->v[k].on && b->v[k].pad == q)
                return 1;
    return 0;
}

/* ---- the lines ---- */

/* "-0.012" at *p; no exponent */
static int number(const char **p, float *out)
{
    const char *s = *p;
    double v = 0, scale = 1;
    int neg = 0, digits = 0;
    while (*s == ' ')
        s++;
    if (*s == '-')
        neg = 1, s++;
    for (; *s >= '0' && *s <= '9'; s++, digits++)
        if (v < 1e9)
            v = v * 10.0 + (*s - '0');
    if (*s == '.')
        for (s++; *s >= '0' && *s <= '9'; s++, digits++)
            if (scale < 1e9) {
                v = v * 10.0 + (*s - '0');
                scale *= 10.0;
            }
    if (!digits || (*s && *s != ' '))
        return 0;
    v /= scale;
    *out = (float)(neg ? -v : v);
    *p = s;
    return 1;
}

int goat_line(struct goat_patch *p, const char *s)
{
    char name[8];
    unsigned n = 0, i;
    while (*s == ' ')
        s++;
    for (; *s && *s != ' '; s++)
        if (n < sizeof name - 1u)
            name[n++] = *s;
    name[n] = 0;
    if (n == 6u && name[0] == 'p' && name[1] == 'u' && name[2] == 'l' && name[5] >= '1' && name[5] <= '4') {     /* "pulse1 Bendir dum.wav" */
        char *to = p->pulse[name[5] - '1'];
        for (n = 0; *s == ' ';)
            s++;
        for (i = 0; s[i];)
            i++;
        if (i >= GOAT_NAME)
            return 0;
        for (; *s; s++)
            to[n++] = *s;
        while (n < GOAT_NAME)
            to[n++] = 0;
        return 1;
    }
    for (i = 0; i < FIELDS; i++) {
        unsigned k = 0;
        while (k < 7u && g_rng[i].name[k] && g_rng[i].name[k] == name[k])
            k++;
        if (n == k && (k == 7u || !g_rng[i].name[k]))
            break;
    }
    if (i == FIELDS)
        return 0;
    for (unsigned k = 0; k < (i < GOAT_DN ? 1u : GOAT_STROKES); k++) {
        float v;
        if (!number(&s, &v))
            return k != 0;
        v = g_lim(v, g_rng[i].lo, g_rng[i].hi);
        if (i < GOAT_DN)
            ((float *)&p->d)[i] = v;
        else
            ((float *)&p->s[k])[i - GOAT_DN] = v;
    }
    return 1;
}

static unsigned put(char *to, unsigned n, unsigned size, char c)
{
    if (n < size - 1u)
        to[n++] = c;
    to[n] = 0;
    return n;
}

/* seven digits: enough that 0.45 comes back as the same number */
static unsigned put_num(char *to, unsigned n, unsigned size, float v)
{
    char b[12];
    unsigned k = 0, dec = 0;
    double x = v < 0 ? -(double)v : (double)v;
    n = put(to, n, size, ' ');
    if (v < 0)
        n = put(to, n, size, '-');
    while (dec < 9u && x < 999999.5 && x > 0)
        x *= 10.0, dec++;
    uint32_t u = (uint32_t)(x + .5);
    while (dec && u % 10u == 0u)
        u /= 10u, dec--;
    do
        b[k++] = (char)('0' + u % 10u);
    while ((u /= 10u) != 0u && k < 10u);
    while (k <= dec)
        b[k++] = '0';
    while (k) {
        if (k == dec)
            n = put(to, n, size, '.');
        n = put(to, n, size, b[--k]);
    }
    return n;
}

unsigned goat_text(const struct goat_patch *p, unsigned i, char *to, unsigned size)
{
    unsigned n = 0;
    to[0] = 0;
    if (i >= FIELDS) {                                  /* the strokes that have a recording */
        unsigned k = 0;
        for (i -= FIELDS; k < GOAT_STROKES && (!p->pulse[k][0] || i--);)
            k++;
        if (k == GOAT_STROKES)
            return 0;
        for (const char *s = "goat pulse"; *s; s++)
            n = put(to, n, size, *s);
        n = put(to, n, size, (char)('1' + k));
        n = put(to, n, size, ' ');
        for (unsigned j = 0; j < GOAT_NAME && p->pulse[k][j]; j++)
            n = put(to, n, size, p->pulse[k][j]);
        return put(to, n, size, '\n');
    }
    for (const char *s = "goat "; *s; s++)
        n = put(to, n, size, *s);
    for (unsigned k = 0; k < 7u && g_rng[i].name[k]; k++)
        n = put(to, n, size, g_rng[i].name[k]);
    if (i < GOAT_DN)
        n = put_num(to, n, size, ((const float *)&p->d)[i]);
    else
        for (unsigned k = 0; k < GOAT_STROKES; k++)
            n = put_num(to, n, size, ((const float *)&p->s[k])[i - GOAT_DN]);
    return put(to, n, size, '\n');
}

/* ---- the project file ---- */

#define FN(a) ((a) | 1u)
#define xml_open  ((void (*)(void *, const char *, int))FN(0x0804b810u))
#define xml_close ((void (*)(void *, int))FN(0x0804b30cu))
#define xml_print ((void (*)(void *, const char *, ...))FN(0x0804b1c4u))
#define xml_first ((void *(*)(void *, const char *))FN(0x08049ea4u))
#define xml_attr  ((void *(*)(void *, const char *))FN(0x0804a4c4u))
#define xml_text  ((void (*)(void *, const char *, int))FN(0x0804b6e8u))            /* with &amp; and the like */
#define xml_str   ((const char *(*)(void *, const char *, const char *))FN(0x0804a66cu))
#define xml_qint  ((int (*)(void *, int *))FN(0x0804a03cu))

static double unit_of(unsigned i) { return g_rng[i].hi > 2000.0f ? 1e4 : 1e6; }     /* so that the largest fits 31 bits */

/* the attribute of field i, stroke k: "tune", "pos1" */
static void attr_name(char *to, unsigned i, unsigned k)
{
    unsigned n = 0;
    to[0] = 0;
    for (const char *s = g_rng[i].name; n < 7u && s[n];)
        n = put(to, n, 10, s[n]);
    if (i >= GOAT_DN)
        put(to, n, 10, (char)('1' + k));
}

void goat_save_xml(void *prn, const struct goat_patch *p)
{
    xml_open(prn, "goat", 0);
    for (unsigned i = 0; i < FIELDS; i++)
        for (unsigned k = 0; k < (i < GOAT_DN ? 1u : GOAT_STROKES); k++) {
            char name[10];
            double v = (double)((const float *)p)[i + k * GOAT_SN] * unit_of(i);
            attr_name(name, i, k);
            xml_print(prn, " %s=\"%d\"", name, (int)(v < 0 ? v - .5 : v + .5));
        }
    for (unsigned k = 0; k < GOAT_STROKES; k++)
        if (p->pulse[k][0]) {
            xml_print(prn, " pulse%d=\"", (int)k + 1);
            xml_text(prn, p->pulse[k], 0);
            xml_print(prn, "\"");
        }
    xml_close(prn, 0);
}

void goat_load_xml(void *lpad, uint8_t *mem, unsigned q)
{
    void *el = lpad ? xml_first(lpad, "goat") : 0;
    if (q >= 16u)
        return;
    struct goat_keep *keep = keep_of(mem);
    struct goat_patch *p = &keep->p[q];                 /* no copy on this task's stack */
    wait_for(keep, 1u << q, 0);
    goat_default(p);
    for (unsigned i = 0; el && i < FIELDS; i++)
        for (unsigned k = 0; k < (i < GOAT_DN ? 1u : GOAT_STROKES); k++) {
            char name[10];
            int v = 0;
            attr_name(name, i, k);
            void *a = xml_attr(el, name);
            if (a && xml_qint(a, &v) == 0)
                ((float *)p)[i + k * GOAT_SN] = g_lim((float)((double)v / unit_of(i)), g_rng[i].lo, g_rng[i].hi);
        }
    for (unsigned k = 0; el && k < GOAT_STROKES; k++) {
        char name[8] = "pulse1";
        name[5] = (char)('1' + k);
        const char *s = xml_str(el, name, 0);
        for (unsigned i = 0; s && s[i] && i < GOAT_NAME - 1u; i++)
            p->pulse[k][i] = s[i];
    }
    goat_load(mem, q, p);
}

/* ---- the picture on the Model page ---- */

#define PIC_X0  12
#define PIC_W   296
#define PIC_TOP 124
#define PIC_BOT 216                                     /* below it: the frequencies, clipsel2.c */
#define PIC_DB  48.0f

int goat_x(float hz) { return PIC_X0 + (int)(PIC_W * g_log(g_lim(hz, 50.0f, 12000.0f) * (1.0f / 50.0f)) * (1.0f / 5.4806389f)); }

/* the tones of stroke 1: a line for each resonator, from 50 Hz to 12 kHz, as high as it is loud (48 dB). The stock waveform's zero
   line and marker are in the way: painted over with the ground beside them */
void goat_draw(const struct goat_patch *p, uint8_t *buf, int cw, int ch)
{
    static const uint8_t ink[4] = {11, 24, 15, 15};     /* skin and air, wall, strings, sine */
    static const float grid[3] = {100, 1000, 10000};
    struct goat_mark m[GOAT_TONES + 6];
    float top = 1e-9f;
    if (cw < 320 || ch < 240)
        return;
    uint8_t ground = buf[92 * cw + 316];
    for (int y = 90; y < 240; y++)
        for (int x = y < PIC_TOP - 8 ? 146 : 0; x < (y < PIC_TOP - 8 ? 174 : 320); x++)
            buf[y * cw + x] = ground;
    for (int i = 0; i < 3; i++)
        for (int y = PIC_TOP; y < PIC_BOT; y += 3)
            buf[y * cw + goat_x(grid[i])] = 7;
    for (int x = PIC_X0; x < PIC_X0 + PIC_W; x++)
        buf[PIC_BOT * cw + x] = 7;
    int n = goat_tones(&p->d, &p->s[0], m);
    for (int i = 0; i < n; i++)
        top = g_max(top, m[i].level);
    for (int i = 0; i < n; i++) {
        float db = m[i].level > top * 1e-4f ? 8.6858896f * g_log(m[i].level / top) : -99.0f;
        int h = (int)((PIC_BOT - PIC_TOP) * (1.0f + db / PIC_DB)), x = goat_x(m[i].hz);
        for (int y = PIC_BOT - h; y < PIC_BOT; y++)
            buf[y * cw + x] = buf[y * cw + x + 1] = ink[m[i].kind];
    }
}

/* ---- the knobs ---- */

enum { K_PCT, K_HZ, K_TIME, K_X, K_SIZE, K_MS, K_LEN, K_STROKE, K_GATE, K_KIND, K_HAND, K_SEMI, K_DROP, K_FALL, K_BOTH, K_FOLD };      /* how a knob runs and reads; HZ, TIME, X, SIZE and FALL in equal steps by ear */
#define D_(f) (__builtin_offsetof(struct goat_drum, f) / 4u)
#define S_(f) (GOAT_DN + __builtin_offsetof(struct goat_stroke, f) / 4u)
static const struct { char name[10]; uint8_t f, how; } g_knobs[7][8] = {       /* in the grid's order: left block down, down, then the right one */
    {{"TILT", D_(tilt), K_PCT}, {"THICK", D_(thick), K_PCT}, {"AIR TONE", D_(bfreq), K_HZ}, {"AIR DEC", D_(bring), K_TIME},
     {"WALL TONE", D_(cfreq), K_HZ}, {"WALL DEC", D_(cring), K_TIME}, {"WALL LVL", D_(clay), K_PCT}, {"HIGHS", D_(shi), K_PCT}},
    {{"RATIO", D_(ratio), K_X}, {"STR DEC", D_(sring), K_TIME}, {"FOLD", D_(fold), K_PCT}, {"CONTACT", D_(cont), K_PCT},
     {"FEEDBACK", D_(fbk), K_PCT}, {"SUSTAIN", D_(shkt), K_TIME}, {"PHASE", D_(sdly), K_MS}, {"HUM", D_(hum), K_PCT}},
    {{"FM", D_(fm), K_PCT}, {"AM", D_(am), K_PCT}, {"CEILING", D_(ceil), K_HZ}, {"STR GROWL", D_(growl), K_PCT},
     {"FOLD TYPE", D_(mft), K_FOLD}, {"SOFT FOLD", D_(sfold), K_PCT}},
    {{"STROKE", 0, K_STROKE}, {"POSITION", S_(pos), K_PCT}, {"HARD", S_(hard), K_PCT}, {"MUTE", S_(mute), K_PCT},
     {"LEVEL", S_(exl), K_PCT}, {"CUTOFF", S_(exlp), K_HZ}, {"NOISE", S_(noise), K_PCT}, {"NOISE LEN", S_(nzt), K_LEN}},
    {{"STROKE", 0, K_STROKE}, {"EXCITER", S_(xc), K_KIND}, {"LENGTH", S_(xln), K_TIME}, {"START", S_(xst), K_PCT},
     {"SPEED", S_(xsp), K_SEMI}, {"HAND", S_(ht), K_HAND}, {"WEIGHT", S_(wgt), K_PCT}, {"BOUNCE", S_(bnc), K_PCT}},
    {{"TUNE", D_(tune), K_HZ}, {"PITCH ENV", D_(glide), K_DROP}, {"ENV TIME", D_(gld), K_FALL}, {"SLOPE", D_(gsl), K_BOTH},
     {"SUB", D_(sub), K_PCT}, {"SUB PITCH", D_(sbt), K_SEMI}, {"SUB DEC", D_(sbd), K_TIME}, {"DECAY", D_(decay), K_TIME}},
    {{"TUNE", D_(tune), K_HZ}, {"DECAY", D_(decay), K_TIME}, {"LPG", D_(lpd), K_GATE}, {"SIZE", D_(size), K_SIZE}, {"STRINGS", D_(buzz), K_PCT},
     {"MIX FOLD", D_(mfold), K_PCT}, {"SYMMETRY", D_(msy), K_PCT}}
};

const uint16_t goat_mod_ids[GM_COUNT] = {P_LXR_COARSE, P_LXR_FM_AMT, P_LXR_DRIVE, P_LXR_MOD, P_LXR_P_DEC, P_LXR_P_AMT, P_LXR_PWM, P_LXR_CLICK};

unsigned goat_target(unsigned page, unsigned k)
{
    static const uint8_t f[GM_COUNT] = {D_(tune), D_(fm), D_(mfold), D_(sub), D_(decay), D_(glide), S_(pos), S_(hard)};
    for (unsigned i = 0; goat_knob_name(page, k) && g_knobs[page][k].how != K_STROKE && i < GM_COUNT; i++)
        if (f[i] == g_knobs[page][k].f)
            return goat_mod_ids[i];
    return 0;
}

const char *goat_knob_name(unsigned page, unsigned k)
{
    return page <= GOAT_MAIN && k < 8u && g_knobs[page][k].name[0] ? g_knobs[page][k].name : 0;
}

static const char *const g_hits[GOAT_STROKES] = {"Dum", "Tak", "Ka", "Hit 4"};      /* for every drum (Roi, 2026-12-31) */
static const char *const g_kinds[4] = {"Pulse", "Contact", "Burst", "Sample"};
static const char *const g_types[5] = {"Palm", "Fingertip", "Hard stick", "Soft mallet", "Knuckle"};

static unsigned place(unsigned page, unsigned k, unsigned stroke)
{
    unsigned f = g_knobs[page][k].f;
    return f < GOAT_DN ? f : f + (stroke & 3u) * GOAT_SN;
}

static const struct range g_fall = {"", .003f, 1.0f};    /* ENV TIME: the number itself may be 0 (goat.h gld) */
static const struct range *range_of(unsigned page, unsigned k) { return g_knobs[page][k].how == K_FALL ? &g_fall : &g_rng[g_knobs[page][k].f]; }
static float value_of(const struct goat_patch *p, unsigned page, unsigned k, unsigned stroke)
{
    float v = ((const float *)p)[place(page, k, stroke)];
    return g_knobs[page][k].how == K_FALL && v <= 0 ? p->d.decay * .25f * g_sqrt(p->d.size) : v;
}
static int by_ear(unsigned how) { return how == K_FALL || how == K_HZ || how == K_TIME || how == K_X || how == K_SIZE || how == K_GATE; }

int goat_knob_get(const struct goat_patch *p, unsigned page, unsigned k, unsigned stroke)
{
    unsigned how = g_knobs[page][k].how;
    const struct range *r = range_of(page, k);
    if (how == K_STROKE)
        return (int)(stroke & 3u) * 333;
    if (how == K_GATE && p->d.flt < .5f)                /* the low pass gate: its closing time, and no gate at the right end */
        return 1000;
    float v = g_lim(value_of(p, page, k, stroke), r->lo, r->hi);
    float x = by_ear(how) ? g_log(v / r->lo) / g_log(r->hi / r->lo) : (v - r->lo) / (r->hi - r->lo);
    int n = (int)(x * 1000.0f + .5f);
    return how == K_GATE && n > 999 ? 999 : n;
}

void goat_knob_set(uint8_t *mem, unsigned q, unsigned page, unsigned k, unsigned stroke, int v)
{
    struct goat_bank *b = goat_of(mem);
    if (!b || q >= 16u || !goat_knob_name(page, k) || g_knobs[page][k].how == K_STROKE)
        return;
    if (b->magic != GOAT_MAGIC || b->pad[q].set != GOAT_MAGIC)
        goat_give(mem, q, (const struct goat_patch *)g_def);
    struct goat_pad *a = &b->pad[q];
    const struct range *r = range_of(page, k);
    float x = g_lim((float)v * .001f, 0.0f, 1.0f);
    if (g_knobs[page][k].how == K_KIND || g_knobs[page][k].how == K_FOLD || g_knobs[page][k].how == K_HAND)       /* one of a few: equal parts of the turn */
        x = g_min(g_floor(x * (r->hi + 1.0f)), r->hi) / r->hi;
    x = by_ear(g_knobs[page][k].how) ? r->lo * g_pow(r->hi / r->lo, x) : r->lo + (r->hi - r->lo) * x;
    if (g_knobs[page][k].how == K_GATE) {
        a->p.d.flt = v < 1000 ? 1.0f : 0.0f;
        if (v >= 1000)
            return;
    }
    ((float *)&a->p)[place(page, k, stroke)] = x;
}

static unsigned put_dec(char *to, unsigned n, unsigned size, float v, unsigned dec)
{
    static const uint16_t ten[4] = {1, 10, 100, 1000};
    unsigned u = (unsigned)(v * (float)ten[dec] + .5f), d = 1;
    while (d <= u / 10u || d < ten[dec])
        d *= 10u;
    for (; d; d /= 10u) {
        n = put(to, n, size, (char)('0' + u / d % 10u));
        if (dec && d == ten[dec])
            n = put(to, n, size, '.');
    }
    return n;
}

void goat_knob_text(const struct goat_patch *p, unsigned page, unsigned k, unsigned stroke, char *to, unsigned size)
{
    unsigned how = g_knobs[page][k].how, n = 0;
    const char *unit = "%";
    float v = how == K_STROKE ? 0.0f : value_of(p, page, k, stroke);
    to[0] = 0;
    if (how == K_PCT)
        n = put_dec(to, n, size, (float)goat_knob_get(p, page, k, stroke) * .1f, 0);
    else if (how == K_SIZE)
        n = put_dec(to, n, size, v * 100.0f, 0);
    else if (how == K_HZ)
        n = put_dec(to, n, size, v < 1000.0f ? v : v * .001f, v < 1000.0f ? 0 : 1), unit = v < 1000.0f ? "Hz" : "kHz";
    else if (how == K_MS)
        n = put_dec(to, n, size, v * 1000.0f, 1), unit = "ms";
    else if (how == K_X)
        n = put_dec(to, n, size, v, 2), unit = "x";
    else if (how == K_STROKE)
        unit = g_hits[stroke & 3u];
    else if (how == K_KIND)
        unit = g_kinds[(unsigned)g_lim(g_round(v), 0.0f, 3.0f)];
    else if (how == K_FOLD)
        unit = v < .5f ? "Triangle" : "Buchla";
    else if (how == K_HAND)
        unit = g_types[(unsigned)g_lim(g_round(v), 0.0f, 4.0f)];
    else if (how == K_DROP)
        n = put_dec(to, n, size, v, 1), unit = "st";
    else if (how == K_SEMI)
        n = put(to, n, size, v < -.05f ? '-' : '+'), n = put_dec(to, n, size, g_abs(v), 1), unit = "";
    else if (how == K_BOTH) {
        if (g_abs(v) >= .005f)
            n = put(to, n, size, v < 0 ? '-' : '+');
        n = put_dec(to, n, size, g_abs(v) * 100.0f, 0);
    } else if (how == K_GATE && p->d.flt < .5f)
        unit = "Off";
    else
        n = v < 1.0f ? put_dec(to, n, size, v * 1000.0f, 0) : put_dec(to, n, size, v, 2), unit = v < 1.0f ? "ms" : "s";
    while (*unit)
        n = put(to, n, size, *unit++);
}
