/*
 * GOAT's recordings (goat.h), bank 2: the wave files a drum's hits name for the exciter Sample. They lie on the card, beside the
 * instrument files in \INSTRUMENTS (Roi, 2026-12-31), or anywhere else with their whole path in the name.
 *
 * Every frame the GUI task looks which files the pads name (goat_pulse_poll). One that the block does not hold yet is read a buffer at
 * a time: the disk task does the reading (goat_pulse_disk), the GUI task finds the sound in it, mixes it to one channel of 16 bits
 * and puts it into the block. So nothing but the GUI task writes the block, which can go away while the disk task reads. Only
 * the first 100 ms are kept (GOAT_PULSE_S). Two pads with the same file share it. A stroke whose file is not there plays the plain pulse.
 */
#include "pm.h"
#include "goat_math.h"
#include "lxr_engine.h"

#pragma GCC optimize("no-tree-loop-distribute-patterns")

#define FN(a) ((a) | 1u)
typedef struct { uint32_t _[0x58u / 4u]; } p_fil;
#define fw_f_open  ((int (*)(p_fil *, const char *, int))FN(0x08086534u))
#define fw_f_read  ((int (*)(p_fil *, void *, unsigned, unsigned *))FN(0x08086866u))
#define fw_f_seek  ((int (*)(p_fil *, uint64_t))FN(0x08086d96u))
#define fw_f_close ((int (*)(p_fil *))FN(0x08086d76u))
#define fw_ticks   ((uint32_t (*)(void))FN(0x08088d20u))

enum { S_IDLE, S_CHUNKS, S_SOUND };
#define WAIT_MS 5000u

static int same(const char *a, const char *b)
{
    unsigned i = 0;
    while (i < GOAT_NAME && a[i] && a[i] == b[i])
        i++;
    return i == GOAT_NAME || a[i] == b[i];
}

static struct goat_io *io_of(uint8_t *mem) { return &((struct goat_keep *)(mem + GOAT_KEEP_OFFSET))->io; }

/* ---- the disk task ---- */

void goat_pulse_disk(uint8_t *mem)
{
    if (((struct goat_keep *)(mem + GOAT_KEEP_OFFSET))->magic != GOAT_MAGIC)
        return;
    struct goat_io *o = io_of(mem);
    if (o->req != 1u)
        return;
    o->req = 2;                                         /* reading: the GUI task waits, however long it takes */
    __asm volatile("dmb" ::: "memory");
    p_fil f;
    volatile uint32_t *w = f._;
    for (unsigned i = 0; i < sizeof f / 4u; i++)
        w[i] = 0;
    unsigned n = 0;
    uint8_t ok = 0;
    if (fw_f_open(&f, o->path, 1) == 0) {
        ok = fw_f_seek(&f, o->at) == 0 && fw_f_read(&f, o->buf, o->want, &n) == 0;
        fw_f_close(&f);
    }
    o->got = n;
    o->ok = ok;
    __asm volatile("dmb" ::: "memory");
    o->req = 0;
}

/* ---- the GUI task ---- */

static void ask(struct goat_io *o, uint32_t at, uint32_t want)
{
    o->at = at;
    o->want = want;
    o->asked = fw_ticks();
    __asm volatile("dmb" ::: "memory");
    o->req = 1;
}

static uint32_t u16(const uint8_t *b) { return b[0] | (uint32_t)b[1] << 8; }
static uint32_t u32(const uint8_t *b) { return u16(b) | u16(b + 2) << 16; }
static int is(const uint8_t *b, const char *t) { return b[0] == t[0] && b[1] == t[1] && b[2] == t[2] && b[3] == t[3]; }

static int sounding(const struct pm_bank *b, const struct goat_file *f)
{
    const int16_t *p = b->pcm + f->at;
    for (unsigned i = 0; i < PM_VOICES; i++) {
        if (b->v_kind[i] == GOAT_MODEL && b->v[i].g.on && b->v[i].g.ex.kind == 3 && b->v[i].g.ex.p.d == p)
            return 1;
        if (b->v_kind[i] == LOTAR_MODEL && b->v[i].l.on && b->v[i].l.pu.d == p)
            return 1;
    }
    return 0;
}

/* room for n samples: the first gap, 0 = there is none */
static int room(struct goat_bank *b, struct goat_file *me, uint32_t n)
{
    uint32_t at = 0;
    for (unsigned i = 0; i < GOAT_FILES; i++) {
        const struct goat_file *f = &b->file[i];
        if (f != me && f->state != GF_FREE && f->n && at < f->at + f->n && f->at < at + n) {
            at = f->at + f->n;
            i = ~0u;                                    /* moved on: look at all of them again */
        }
    }
    if (at + n > GOAT_PCM)
        return 0;
    me->at = at;
    me->n = n;
    return 1;
}

static void end(struct goat_io *o, struct goat_file *f, uint32_t state)
{
    if (state != GF_READY)
        f->n = 0;
    __asm volatile("dmb" ::: "memory");
    f->state = state;
    o->step = S_IDLE;
}

/* one sample, -32768 .. 32767, of any kind a wave file has */
static float value(const struct goat_io *o, const uint8_t *p)
{
    if (o->tag == 3u) {
        union { uint32_t u; float f; } x = { u32(p) };
        return x.f == x.f ? g_lim(x.f * 32768.0f, -32768.0f, 32767.0f) : 0.0f;
    }
    if (o->bits == 8u)
        return ((float)p[0] - 128.0f) * 256.0f;
    return (float)(int32_t)((o->bits == 16u ? u16(p) : u32(p + o->bits / 8u - 4u) >> 16) << 16) * (1.0f / 65536.0f);
}

static void chunks(struct goat_bank *b, struct goat_io *o, struct goat_file *f)
{
    const uint8_t *p = o->buf;
    uint32_t n = o->got, i = 0;
    if (o->at == 0) {
        if (n < 12u || !is(p, "RIFF") || !is(p + 8, "WAVE")) {
            end(o, f, GF_BAD);
            return;
        }
        i = 12;
    }
    while (i + 8u <= n) {
        uint32_t len = u32(p + i + 4u);
        if (is(p + i, "fmt ")) {
            if (i + 24u > n)
                break;                                  /* read again from its start */
            o->tag = (uint16_t)u16(p + i + 8u);
            o->ch = (uint16_t)u16(p + i + 10u);
            o->rate = u32(p + i + 12u);
            o->bits = (uint16_t)u16(p + i + 22u);
            if (o->tag == 0xfffeu) {
                if (i + 34u > n)
                    break;
                o->tag = (uint16_t)u16(p + i + 32u);
            }
            o->frame = (uint16_t)(o->ch * o->bits / 8u);
        } else if (is(p + i, "data")) {
            int good = o->ch >= 1u && o->ch <= 8u && o->rate >= 4000u && o->rate <= 192000u &&
                       ((o->tag == 1u && (o->bits == 8u || o->bits == 16u || o->bits == 24u || o->bits == 32u)) || (o->tag == 3u && o->bits == 32u));
            if (!good) {
                end(o, f, GF_BAD);
                return;
            }
            uint32_t k = len / o->frame, max = o->rate / 10u;       /* GOAT_PULSE_S */
            if (k > max)
                k = max;
            if (k < 4u) {
                end(o, f, GF_BAD);
                return;
            }
            if (!room(b, f, k)) {
                end(o, f, GF_FULL);
                return;
            }
            f->rate = (float)o->rate;
            o->put = 0;
            o->left = k * o->frame;
            o->step = S_SOUND;
            uint32_t want = sizeof o->buf / o->frame * o->frame;
            ask(o, o->at + i + 8u, want < o->left ? want : o->left);
            return;
        }
        if (len > 0x7fffff00u) {
            end(o, f, GF_BAD);
            return;
        }
        i += 8u + len + (len & 1u);
    }
    if (n < 8u || ++o->tries > 32u)                     /* the end of the file, and no sound in it */
        end(o, f, GF_BAD);
    else
        ask(o, o->at + i, sizeof o->buf);
}

static void sound(struct goat_bank *b, struct goat_io *o, struct goat_file *f)
{
    uint32_t size = o->bits / 8u, n = o->got / o->frame;
    float mix = 1.0f / (float)o->ch;
    for (uint32_t i = 0; i < n && o->put < f->n; i++) {
        float x = 0;
        for (uint32_t c = 0; c < o->ch; c++)
            x += value(o, o->buf + i * o->frame + c * size);
        x *= mix;
        b->pcm[f->at + o->put++] = (int16_t)(x < 0 ? x - .5f : x + .5f > 32767.0f ? 32767.0f : x + .5f);
    }
    if (o->got < o->want || o->put >= f->n) {           /* all, or the file ends before its header says */
        f->n = o->put;
        end(o, f, f->n >= 4u ? GF_READY : GF_BAD);
        return;
    }
    o->left -= o->got;
    ask(o, o->at + o->got, o->want < o->left ? o->want : o->left);
}

/* one stroke a frame: what goat_hit would otherwise have to add up at the hit */
static void energy(struct pm_bank *b)
{
    for (unsigned q = 0; q < 16u; q++) {
        if (b->pad_kind[q] != GOAT_MODEL || b->pad[q].g.set != GOAT_MAGIC)
            continue;
        for (unsigned k = 0; k < GOAT_STROKES; k++) {
            const struct goat_stroke *s = &b->pad[q].g.p.s[k];
            unsigned at = b->pick[q][k];
            if (!at || s->xc < 2.5f || (b->sum[q][k].e > 0.0f && b->sum[q][k].xln == s->xln && b->sum[q][k].xst == s->xst && b->sum[q][k].xsp == s->xsp))
                continue;
            const struct goat_file *f = &b->file[at - 1u];
            struct goat_pulse p = {b->pcm + f->at, (int)f->n, f->rate, 0.0f};
            b->sum[q][k].e = 0.0f;
            __asm volatile("dmb" ::: "memory");
            b->sum[q][k].xln = s->xln;
            b->sum[q][k].xst = s->xst;
            b->sum[q][k].xsp = s->xsp;
            float e = goat_pulse_energy(s, &p);
            __asm volatile("dmb" ::: "memory");
            b->sum[q][k].e = e;
            return;
        }
    }
}

void goat_pulse_poll(uint8_t *mem)
{
    struct pm_bank *b = pm_of(mem);
    struct goat_io *o = io_of(mem);
    if (!b || b->magic != PM_MAGIC)
        return;
    /* which pads / strokes name which files across GOAT and Lotar */
    uint8_t used[GOAT_FILES];
    volatile uint8_t *u = used;
    const char *want = 0;
    for (unsigned i = 0; i < GOAT_FILES; i++)
        u[i] = 0;
    for (unsigned q = 0; q < 16u; q++) {
        uint8_t mv = DYN_LXR_VOICE(mem)[q];
        if (mv == GOAT_MODEL && b->pad_kind[q] == GOAT_MODEL && b->pad[q].g.set == GOAT_MAGIC) {
            for (unsigned k = 0; k < GOAT_STROKES; k++) {
                const char *name = b->pad[q].g.p.pulse[k];
                unsigned i = GOAT_FILES;
                if (name[0]) {
                    for (i = 0; i < GOAT_FILES; i++)
                        if (b->file[i].state != GF_FREE && same(b->file[i].name, name))
                            break;
                    if (i < GOAT_FILES)
                        u[i] = 1;
                    else if (!want)
                        want = name;
                }
                uint8_t now = (uint8_t)(i < GOAT_FILES && b->file[i].state == GF_READY ? i + 1u : 0u);
                if (b->pick[q][k] != now)
                    b->sum[q][k].e = 0.0f;              /* another sound */
                b->pick[q][k] = now;
            }
        } else if (mv == LOTAR_MODEL && b->pad_kind[q] == LOTAR_MODEL && b->pad[q].l.set == LOTAR_MAGIC) {
            const char *name = b->pad[q].l.p.sample;
            unsigned i = GOAT_FILES;
            if (name[0]) {
                for (i = 0; i < GOAT_FILES; i++)
                    if (b->file[i].state != GF_FREE && same(b->file[i].name, name))
                        break;
                if (i < GOAT_FILES)
                    u[i] = 1;
                else if (!want)
                    want = name;
            }
            b->pick[q][0] = (uint8_t)(i < GOAT_FILES && b->file[i].state == GF_READY ? i + 1u : 0u);
            for (unsigned k = 1u; k < GOAT_STROKES; k++)
                b->pick[q][k] = 0u;
        } else {
            for (unsigned k = 0; k < GOAT_STROKES; k++)
                b->pick[q][k] = 0u;
        }
    }
    energy(b);
    /* the read that runs */
    if (o->req) {
        if (o->req == 2u || fw_ticks() - o->asked < WAIT_MS)
            return;
        o->req = 0;                                     /* no card: the disk task never looks */
        o->ok = 0;
    }
    if (o->step != S_IDLE) {
        struct goat_file *f = &b->file[o->file % GOAT_FILES];
        if (o->bank != (uint32_t)b || f->state != GF_LOAD || !u[o->file % GOAT_FILES]) {      /* another block, or nobody wants it now */
            if (o->bank == (uint32_t)b && f->state == GF_LOAD)
                end(o, f, GF_FREE);
            o->step = S_IDLE;
        } else if (!o->ok) {
            end(o, f, GF_BAD);
        } else if (o->step == S_CHUNKS) {
            chunks(b, o, f);
        } else {
            sound(b, o, f);
        }
        return;
    }
    if (!want)
        return;
    /* a new one takes an entry; those that no stroke names any more make room */
    unsigned at = GOAT_FILES, i;
    for (i = 0; i < GOAT_FILES; i++) {
        struct goat_file *f = &b->file[i];
        if (f->state != GF_FREE && !u[i] && !sounding(b, f))
            f->state = GF_FREE;
        if (f->state == GF_FREE && at == GOAT_FILES)
            at = i;
    }
    if (at == GOAT_FILES)
        return;
    struct goat_file *f = &b->file[at];
    unsigned n = 0, k = 0;
    const char *dir = want[0] == '\\' || want[0] == '/' || want[1] == ':' ? "" : "\\INSTRUMENTS\\";
    for (; dir[n]; n++)
        o->path[n] = dir[n];
    for (; k < GOAT_NAME - 1u && want[k]; k++)
        o->path[n++] = f->name[k] = want[k];
    o->path[n] = 0;
    for (; k < GOAT_NAME; k++)
        f->name[k] = 0;
    f->n = 0;
    f->state = GF_LOAD;
    o->bank = (uint32_t)b;
    o->file = at;
    o->tries = 0;
    o->ch = o->frame = 0;
    o->rate = 0;
    o->step = S_CHUNKS;
    ask(o, 0, sizeof o->buf);
}

int goat_pulse_state(uint8_t *mem, unsigned q, unsigned stroke)
{
    const struct pm_bank *b = pm_of(mem);
    if (!b || b->magic != PM_MAGIC || q >= 16u || b->pad_kind[q] != GOAT_MODEL || b->pad[q].g.set != GOAT_MAGIC)
        return -1;                                      /* the drum is not there yet */
    if (!b->pad[q].g.p.pulse[stroke & 3u][0])
        return GF_FREE;
    for (unsigned i = 0; i < GOAT_FILES; i++)
        if (b->file[i].state != GF_FREE && same(b->file[i].name, b->pad[q].g.p.pulse[stroke & 3u]))
            return (int)b->file[i].state;
    return GF_LOAD;
}

/* a file picked for a stroke: its exciter becomes Sample */
int goat_pulse_set(uint8_t *mem, unsigned q, unsigned stroke, const char *path)
{
    static const char dir[] = "\\INSTRUMENTS\\";
    struct pm_bank *b = pm_of(mem);
    unsigned n = 0, i = 0;
    if (!b || b->magic != PM_MAGIC || q >= 16u || b->pad_kind[q] != GOAT_MODEL || b->pad[q].g.set != GOAT_MAGIC)
        return 0;
    while (dir[i] && (path[i] == dir[i] || (path[i] | 32) == (dir[i] | 32)))
        i++;
    if (!dir[i])
        path += i;                                      /* only the name: the file can move to another card's folder with the .ins */
    while (path[n])
        n++;
    if (!n || n >= GOAT_NAME)
        return 0;
    struct goat_file *f = b->file;
    for (i = 0; i < GOAT_FILES; i++)                    /* one that was not there is looked for again */
        if (f[i].state >= GF_BAD && same(f[i].name, path))
            f[i].state = GF_FREE;
    char *to = b->pad[q].g.p.pulse[stroke & 3u];
    for (i = 0; i < GOAT_NAME; i++)
        to[i] = i < n ? path[i] : 0;
    b->pad[q].g.p.s[stroke & 3u].xc = 3.0f;
    return 1;
}
