/*
 * Shared physical-modelling heap pool (pm.h), Bank 2.
 * Manages one 4-voice pool, one 16-pad union, fade buffers, and the shared WAV pulse table
 * for GOAT, Lotar, and future physical-modelling engines. Nothing here calls Bank 1.
 */
#include "pm.h"
#include "lotar_sin.inc"

#pragma GCC optimize("O2", "no-tree-loop-distribute-patterns")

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

struct pm_bank *pm_of(uint8_t *mem)
{
    if (!mem)
        return 0;
    uint32_t p = DYN_PM_PTR(mem);
    if (p < 0xc0000000u || p >= 0xc4000000u)
        return 0;
    return (struct pm_bank *)p;
}

void pm_start(struct pm_bank *b)
{
    uint32_t pm = irq_off();
    if (b->magic != PM_MAGIC) {
        for (unsigned q = 0; q < 16u; q++) {
            b->pad_kind[q] = 0;
            b->pad[q].g.set = 0;
            b->pad[q].l.set = 0;
        }
        for (unsigned i = 0; i < PM_VOICES; i++) {
            b->v_kind[i] = 0;
            b->v[i].g.on = 0;
            b->v[i].l.on = 0;
        }
        for (unsigned i = 0; i < GOAT_FILES; i++)
            b->file[i].state = GF_FREE;
        for (unsigned i = 0; i < 16u * GOAT_STROKES; i++) {
            b->pick[i / GOAT_STROKES][i % GOAT_STROKES] = 0;
            b->sum[i / GOAT_STROKES][i % GOAT_STROKES].e = 0.0f;
        }
        b->rng = 0x2545f491u;
        b->seed = 1u;
        b->age = 0;
        b->fading = 0;
        b->magic = PM_MAGIC;
    }
    irq_restore(pm);
}

void pm_voice_cut(struct pm_bank *b, unsigned idx)
{
    float t[GOAT_FADE];
    if (!b || idx >= PM_VOICES)
        return;
    uint8_t kind = b->v_kind[idx];
    if (kind == GOAT_MODEL && b->v[idx].g.on) {
        struct goat_voice *v = &b->v[idx].g;
        unsigned q = v->pad & 15u;
        float *f = b->fade[q];
        goat_run(v, t, GOAT_FADE);
        int more = (b->fading >> q) & 1u;
        for (int i = 0; i < GOAT_FADE; i++) {
            float x = t[i] * v->level * (1.0f - ((float)i + 0.5f) * (1.0f / GOAT_FADE));
            f[i] = more ? f[i] + x : x;
        }
        b->fading |= 1u << q;
        v->on = 0;
    } else if (kind == LOTAR_MODEL && b->v[idx].l.on) {
        struct lotar_voice *v = &b->v[idx].l;
        unsigned q = v->pad & 15u;
        float *f = b->fade[q];
        lotar_voice_run(v, t, GOAT_FADE);
        int more = (b->fading >> q) & 1u;
        for (int i = 0; i < GOAT_FADE; i++) {
            float x = t[i] * v->level * (1.0f - ((float)i + 0.5f) * (1.0f / GOAT_FADE));
            f[i] = more ? f[i] + x : x;
        }
        b->fading |= 1u << q;
        v->on = 0;
    }
    b->v_kind[idx] = 0;
}

unsigned pm_voice_take(struct pm_bank *b, unsigned q, int voices, uint8_t kind)
{
    unsigned free_i = PM_VOICES, mine_i = PM_VOICES, old_i = 0;
    uint32_t mine_age = 0, old_age = 0;
    int have_old = 0, n = 0;
    for (unsigned i = 0; i < PM_VOICES; i++) {
        uint8_t k = b->v_kind[i];
        int on = k == GOAT_MODEL ? b->v[i].g.on : (k == LOTAR_MODEL ? b->v[i].l.on : 0);
        if (!on) {
            b->v_kind[i] = 0;
            free_i = i;
            continue;
        }
        uint32_t age = k == GOAT_MODEL ? b->v[i].g.age : b->v[i].l.age;
        uint32_t pad = k == GOAT_MODEL ? b->v[i].g.pad : b->v[i].l.pad;
        if (!have_old || (int32_t)(age - old_age) < 0) {
            old_i = i;
            old_age = age;
            have_old = 1;
        }
        if (pad == q) {
            if (kind == LOTAR_MODEL && k == LOTAR_MODEL)
                lotar_voice_choke(&b->v[i].l);
            n++;
            if (mine_i == PM_VOICES || (int32_t)(age - mine_age) < 0) {
                mine_i = i;
                mine_age = age;
            }
        }
    }
    unsigned idx = (n >= voices && mine_i < PM_VOICES) ? mine_i : (free_i < PM_VOICES ? free_i : old_i);
    pm_voice_cut(b, idx);
    b->v_kind[idx] = kind;
    return idx;
}

void pm_quiet(struct pm_bank *b, unsigned q, uint8_t kind)
{
    if (!b || b->magic != PM_MAGIC)
        return;
    int any_other = 0;
    for (unsigned i = 0; i < PM_VOICES; i++) {
        uint8_t k = b->v_kind[i];
        if (k == kind) {
            if (k == GOAT_MODEL && b->v[i].g.pad == q) {
                b->v[i].g.on = 0;
                b->v_kind[i] = 0;
            } else if (k == LOTAR_MODEL && b->v[i].l.pad == q) {
                b->v[i].l.on = 0;
                b->v_kind[i] = 0;
            }
        } else if (k != 0) {
            uint32_t pad = k == GOAT_MODEL ? b->v[i].g.pad : b->v[i].l.pad;
            int on = k == GOAT_MODEL ? b->v[i].g.on : b->v[i].l.on;
            if (on && pad == q)
                any_other = 1;
        }
    }
    if (!any_other)
        b->fading &= ~(1u << q);
}

void pm_fade_add(struct pm_bank *b, unsigned q, float gain, float *l, float *r, int n)
{
    if (!((b->fading >> q) & 1u))
        return;
    for (int i = 0; i < GOAT_FADE && i < n; i++) {
        float x = b->fade[q][i] * gain;
        l[i] += x;
        if (r) r[i] += x;
    }
    b->fading &= ~(1u << q);
}
