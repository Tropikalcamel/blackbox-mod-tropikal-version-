/*
 * GEN Follow travel guide, Master mode. See guideplay.h; the chords and the bass rules are guidechord.c's.
 *
 * The master = Master Seq / Master Pat of Seq 1's playing pattern (Mode Matrix, Main). Its notes are read where the stock keeps them,
 * from its pattern state, playing or not, muted or not: the master is only a list of chords. The table is built again when that setting
 * changes (at once) or the pattern's notes do (looked at every 16th idle call). Where the master is in time: its own pass start when it
 * plays that pattern, else the transport as if it had started at 0. All on the audio task, so nothing is read half written by us.
 * Addresses read from disassembly only (pattern states seq + 0x320, 0x48 each; list + 0xc), as followplay.c's drum_masks.
 */
#include <stdint.h>
#include "guideplay.h"
#include "follow.h"
#include "gen_engine.h"
#include "drum.h"

#pragma GCC optimize("Os", "no-tree-loop-distribute-patterns")

#define FN(addr) ((addr) | 1u)
typedef int64_t (*ldiv_fn)(int64_t num, int64_t den);
typedef int (*setting_fn)(const void *store, int param);
#define fw_ldiv    ((ldiv_fn)FN(0x080c8494))
#define fw_setting ((setting_fn)FN(0x08093e9c))

#define SEQ_CODE     0x18
#define SEQ_PLAYING  0xc20
#define SEQ_SLOT0    0x320
#define SLOT_SIZE    0x48
#define SEQ_ON       0x58
#define SEQ_STEPMODE 0x5e
#define PAT_STEPLEN  0x00
#define PAT_STEPS    0x04
#define PAT_LIST     0x0c
#define PAT_BASE     0x38
#define STEP_TABLE   ((const float *)0x080eca6cu)
#define SEQ_STORES   0x24021c88u
#define P_ROLE       0x163
#define P_MSEQ       0x181
#define P_MPAT       0x182
#define R_BASS       2
#define GUIDE_MASTER 1

typedef int (*rand_fn)(void);
typedef uint32_t (*snap_fn)(const void *pattern_scale, uint32_t pitch);
#define fw_rand    ((rand_fn)FN(0x080c89d4))
#define fw_snap    ((snap_fn)FN(0x0806e960))     /* the player's scale snap, as genlive.c's fw_voice */
#define SEQ_NOT_MIDI 0x59
#define SEQ_KEYS     0xca9
#define PAT_SCALE    0x24

static int64_t floor_div(int64_t a, int64_t b)           /* b > 0 */
{
    int64_t q = fw_ldiv(a, b);
    if (q * b > a)
        q--;
    return q;
}

static int64_t grid_t(int64_t k, int64_t unit, unsigned n, unsigned d)
{
    return floor_div(2 * k * unit * (int64_t)d + (int64_t)n, 2 * (int64_t)n);
}

static const uint8_t *seq_no(seqmod_state_t *sm, unsigned no)          /* 0..15 */
{
    for (int i = 0; i < LANES; i++) {
        const uint8_t *q = (const uint8_t *)sm->last[i].seq;
        if (!q)
            continue;
        uint32_t code = *(const uint32_t *)(const void *)(q + SEQ_CODE);
        if (((code >> 16) & 0x1fu) == 1u && ((code >> 8) & 0xfu) == no / 4u && (code & 0xfu) == no % 4u)
            return q;
    }
    return 0;
}

struct master {
    const uint8_t *seq, *pat;
    unsigned key;                        /* 1 + sequence x 4 + pattern: what the table was built for */
    uint32_t u, plen;                    /* a step and the whole pattern in the ticks its notes are stored in */
    int64_t pass, base;                  /* the pattern's real length and its start, transport ticks */
};

/* the master as the matrix has it now; 0 = guide not Master, not there, or a drum sequence */
static int master_of(seqmod_state_t *sm, const struct follow_block *f, struct master *m)
{
    const uint8_t *s1 = seq_no(sm, 0);
    unsigned k = s1 ? seqmod_slot_of(s1) : 0u;
    if (k > 3u || f->guide[k] != GUIDE_MASTER)
        return 0;
    const void *store = (const void *)(uintptr_t)(SEQ_STORES + k * 0x2cu);
    int ms = fw_setting(store, P_MSEQ), mp = fw_setting(store, P_MPAT);
    if (ms < 1 || ms > 16 || mp < 0 || mp > 3)
        return 0;
    m->seq = seq_no(sm, (unsigned)ms - 1u);
    if (!m->seq || drum_is(sm, m->seq))
        return 0;
    m->pat = m->seq + SEQ_SLOT0 + (unsigned)mp * SLOT_SIZE;
    m->key = 1u + ((unsigned)ms - 1u) * 4u + (unsigned)mp;
    unsigned ix = m->pat[PAT_STEPLEN];
    int32_t steps = *(const int32_t *)(const void *)(m->pat + PAT_STEPS);
    if (ix > 15u || steps < 1 || steps > 256)
        return 0;
    int32_t unit = (int32_t)(STEP_TABLE[ix] * 960.0f + 0.5f);
    if (unit < 1 || unit > 30720)
        return 0;
    unsigned n = 1, d = 1;
    int e = seqmod_entry_in(sm, m->seq, (unsigned)mp);
    if (e >= 0 && sm->ratio[e].n && sm->ratio[e].d) {
        n = sm->ratio[e].n;
        d = sm->ratio[e].d;
    }
    unsigned hold = seqmod_hold_in(sm, m->seq);        /* the SEQS page's speed hold, as seqmod_ratio_in */
    if (hold & HOLD_X2)
        n *= 2u;
    if (hold & HOLD_HALF)
        d *= 2u;
    m->u = m->seq[SEQ_STEPMODE] ? 960u : (uint32_t)unit;
    m->plen = (uint32_t)steps * m->u;
    m->pass = grid_t(steps, unit, n, d);
    m->base = m->seq[SEQ_ON] && *(const uint8_t *const *)(const void *)(m->seq + SEQ_PLAYING) == m->pat
                  ? *(const int64_t *)(const void *)(m->pat + PAT_BASE) : 0;
    return m->pass > 0;
}

/* the pattern's notes, 0 if there are none */
static uint32_t notes_of(const struct master *m, const uint16_t **h, const struct gc_ev **pool)
{
    const uint32_t *list = (const uint32_t *)(const void *)(m->pat + PAT_LIST);
    *h = (const uint16_t *)(uintptr_t)list[0];
    *pool = list[4] ? *(const struct gc_ev *const *)(uintptr_t)list[4] : 0;
    return *h && *pool ? list[1] : 0u;
}

static uint32_t hash_of(const struct master *m)
{
    const uint16_t *h;
    const struct gc_ev *pool;
    uint32_t count = notes_of(m, &h, &pool), x = (m->plen ^ count * 0x9e3779b9u) * 16777619u;
    if (count > GC_EVENTS)
        count = GC_EVENTS;
    for (uint32_t j = 0; j < count; j++) {
        const struct gc_ev *e = &pool[h[j] & 0x3fffu];
        x = (x ^ e->start) * 16777619u;
        x = (x ^ e->length ^ (uint32_t)e->pitch << 20 ^ (uint32_t)e->type << 28) * 16777619u;
        x ^= x >> 15;
    }
    return x;
}

static void build(struct follow_block *f, const struct master *m, uint32_t hash)
{
    const uint16_t *h;
    const struct gc_ev *pool;
    uint32_t count = notes_of(m, &h, &pool);
    f->gc_key = (uint8_t)m->key;
    f->gc_hash = hash;
    gc_build(&f->gc, h, pool, count, m->plen, m->u / 4u);
}

static int is_bass(const struct follow_block *f, int cell)
{
    if (cell < 0 || cell >= GEN_ALL || cell % GEN_CELLS % 5 > 3 || f->role[cell] >= FOLLOW_ROLE_MIN)
        return 0;
    int rc = cell % GEN_CELLS;
    return fw_setting((const void *)(uintptr_t)(SEQ_STORES + (unsigned)(rc / 5) * 0x370u + (unsigned)(rc % 5) * 0xb0u +
                                                (unsigned)(cell / GEN_CELLS) * 0x2cu), P_ROLE) == R_BASS;
}

int guide_bass(uint8_t *mem, seqmod_state_t *sm, int cell)
{
    struct follow_block *f = follow_get(mem);
    struct master m;
    if (!f || !sm || !is_bass(f, cell) || !master_of(sm, f, &m))
        return 0;
    if (m.key == 1u + (unsigned)(cell % GEN_CELLS / 5 * 4 + cell % GEN_CELLS % 5) * 4u + (unsigned)(cell / GEN_CELLS))
        return 0;                                      /* the master itself */
    if (f->gc_key != (uint8_t)m.key)
        build(f, &m, hash_of(&m));
    return f->gc.n > 0;
}

int guide_idle(uint8_t *mem, seqmod_state_t *sm, int cell)
{
    struct follow_block *f = follow_get(mem);
    struct master m;
    if (!f || !sm || !is_bass(f, cell) || (++f->gc_wait & 15u) || !master_of(sm, f, &m))
        return 0;
    uint32_t x = hash_of(&m);
    if (f->gc_key == (uint8_t)m.key && f->gc_hash == x)
        return 0;
    build(f, &m, x);
    return 1;
}

/* the chord at transport time t. A quarter step early: a chord played in a little late still counts from its step */
static int chord_at(const struct follow_block *f, const struct master *m, int64_t t)
{
    int64_t r = t - m->base;
    r -= floor_div(r, m->pass) * m->pass;
    return gc_index(&f->gc, (uint32_t)floor_div(r * (int64_t)m->plen, m->pass) + m->u / 4u);
}

int guide_bass_midi(uint8_t *mem, seqmod_state_t *sm, const struct guide_at *q, uint64_t hits, int st)
{
    struct follow_block *f = follow_get(mem);
    struct master m;
    if (!f || !master_of(sm, f, &m) || !f->gc.n)
        return -1;
    int now = chord_at(f, &m, q->base + grid_t(st, q->unit, q->n, q->d)), nx = 1;
    while (nx < q->len && !(hits >> ((st + nx) % q->len) & 1u))
        nx++;
    int next = chord_at(f, &m, q->base + grid_t(st + nx, q->unit, q->n, q->d));
    unsigned i = 0;                                    /* hits since the chord began, or since the bar did */
    for (int s = st - 1; s >= 0; s--)
        if (hits >> s & 1u) {
            if (chord_at(f, &m, q->base + grid_t(s, q->unit, q->n, q->d)) != now)
                break;
            i++;
        }
    int ind = f->indep[q->cell] > FOLLOW_INDEP_MAX ? FOLLOW_INDEP_MAX : f->indep[q->cell];
    uint32_t rnd = gen_xor32(gen_xor32(q->seed ^ 0x62a55u ^ q->bar * 0x9e3779b9u) + 0x9e3779b9u);
    return gc_bass_note(f->gc.c[now].pcs, f->gc.c[next].pcs, next != now, i, st + nx >= q->len ? 0u : i + 1u, ind, rnd);
}

/* roles that carry a melody: Stabs, Bass, Melody, Acid, Pad, Drone, Glitch (P_ROLE) and Shadow .. Ghost (follow_block.role); not the drums */
#define MELODIC 0x1e0eu

static int melodic(const struct follow_block *f, int cell)
{
    unsigned r = f->role[cell];
    if (r >= FOLLOW_ROLE_MIN)
        return r != FOLLOW_ROLE_DRUMS;
    int rc = cell % GEN_CELLS;
    r = (unsigned)fw_setting((const void *)(uintptr_t)(SEQ_STORES + (unsigned)(rc / 5) * 0x370u + (unsigned)(rc % 5) * 0xb0u +
                                                      (unsigned)(cell / GEN_CELLS) * 0x2cu), P_ROLE);
    return r < 16u && (MELODIC >> r & 1u);
}

int guide_note(uint8_t *mem, seqmod_state_t *sm, const uint8_t *seq, int64_t t, int pitch)
{
    struct follow_block *f = follow_get(mem);
    if (!f || !sm || !seq || pitch < 0 || pitch > 127 || (seq[SEQ_NOT_MIDI] && !seq[SEQ_KEYS]) ||
        (drum_is(sm, seq) && !drum_melodic(sm, seq)))
        return pitch;                                  /* PADS mode: the pad's own note, nothing to move */
    uint32_t code = *(const uint32_t *)(const void *)(seq + SEQ_CODE), row = code >> 8 & 0xfu, col = code & 0xfu;
    unsigned k = seqmod_slot_of(seq);
    if ((code >> 16 & 0x1fu) != 1u || row > 3u || col > 3u || k > 3u)
        return pitch;
    int cell = (int)(k * GEN_CELLS + row * 5u + col);
    unsigned ind = f->indep[cell];
    struct master m;
    if (ind >= FOLLOW_INDEP_MAX || !melodic(f, cell) || !master_of(sm, f, &m) || m.key == 1u + (row * 4u + col) * 4u + k)
        return pitch;
    if (ind && (unsigned)fw_rand() % 100u < ind)
        return pitch;                                  /* this one stays as written */
    uint32_t x = hash_of(&m);                          /* cheap, and an edit of the master is heard at the next note */
    if (f->gc_key != (uint8_t)m.key || f->gc_hash != x)
        build(f, &m, x);
    int c = chord_at(f, &m, t);
    if (c < 0)
        return pitch;
    /* the nearest chord note, the lower one of two. First one the Keys scale leaves alone (the player snaps to it next), else any */
    const void *scale = seq + SEQ_SLOT0 + k * SLOT_SIZE + PAT_SCALE;
    for (int any = 0; any < 2; any++)
        for (int d = 0; d < 12; d++)
            for (int up = 0; up < 2; up++) {
                int p = up ? pitch + d : pitch - d;
                if (p >= 0 && p < 128 && (f->gc.c[c].pcs >> (unsigned)p % 12u & 1u) && (any || (int)fw_snap(scale, (uint32_t)p) == p))
                    return p;
            }
    return pitch;
}
