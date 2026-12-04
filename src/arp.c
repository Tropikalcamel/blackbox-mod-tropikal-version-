/*
 * The arp (SEQ 0n), playback: a sequence whose arp is on hands its notes to the arp instead of sounding them, and the
 * arp plays them back one step at a time. Bank 2 (seqmod.c calls in only when b2_live()). Original 1010music
 * Blackbox, firmware 3.1.9.
 *
 * The settings are the sequence's (seqmod.h ARP_*, its lane record): type (14), SPD (a Step Len index: 1/16 = 10),
 * OCT (0 .. 3 octaves above), GTE (0 .. 127 of the step), Ratch (0 = off, 1 .. 7 = 2 .. 8 hits a step) and Chance
 * (0 .. 10: tens of % of the steps that ratchet).
 *
 * The note player (FUN_0805d1d8) plays a due note with FUN_0805cef4 @0x0805d3ce; for an arp-on sequence that call is
 * skipped (seqmod_arp_noteon_thunk), the note-off is still booked as stock books it (it then lets go of whatever arp
 * note of the same pitch is sounding: a key let go), and arp_note (from the ratchet hook @0x0805d40a, where the
 * note's time and length are known) takes the note into the run's held set: from its time to its time + length.
 *
 * The arp's grid is the sequence's: one step = SPD's beats x 960 ticks, x D / N under the sequence's Ratio, with
 * step k at k x base x D / N rounded once (as seqcore.c's grid: never accumulated, so N steps are D base steps
 * exactly). A run starts on the grid point nearest its first note and goes on while any note is held. Its position
 * starts again at every 2 bars of ratio time (the cycle), so a part stays in phase with the bar.
 *
 * Each step (arp_tick, at the note player's entry, every block) plays the held notes' pick for the type at the step's
 * sample in the block, with gate = step x GTE / 127, through ratchet_play (the same note-on, a same-pitch note still
 * sounding cut first, the note-off booked in the sequence's table). So the arp's notes sound and go out on MIDI the
 * way the sequence's own do. Ratchets: the step's note plays 2 .. 8 times within the step (the ratchet hit table).
 *
 * The types (the strip's list, keystrip2.c), over the held notes sorted low to high and then OCT octaves above them
 * (L notes in all; Played: in the order they came instead):
 *   Up, 3 Up (1-2-3, 2-3-4, ..), Down, 3 Down, Up/Dn (the ends repeat: 1 2 3 3 2 1), Random, Played, Dn/Up,
 *   Conv (outside in: 1 L 2 L-1 ..), Diverg (inside out), Thumb (the lowest between the others: 1 2 1 3 1 4),
 *   Pinky (the highest between: 1 L 2 L 3 L), Walk (a step up or down at random), Chord (all held, an octave up
 *   each step through OCT).
 * A note added mid-run takes its place in the order; the position goes on (a key added keeps the run's place).
 */
#include <stdint.h>
#include "seqmod.h"

#define FN(addr) ((addr) | 1u)

typedef int64_t (*ldiv_fn)(int64_t num, int64_t den);
#define fw_ldiv ((ldiv_fn)FN(0x080c8494))     /* the firmware's __aeabi_ldivmod (seqcore.c) */

#define STEP_BEATS   ((const float *)0x080eca6cu)   /* Step Len, in beats: 8 bars .. 1/64 (15) */

#define F_CHAN       0x08        /* the note player's frame (ratchet.c) */
#define F_LEN        0x10
#define F_ON         0x28
#define F_TYPE       0x30
#define F_VEL        0x42

enum { T_UP, T_3UP, T_DOWN, T_3DOWN, T_UPDN, T_RAND, T_PLAYED, T_DNUP, T_CONV, T_DIVERG, T_THUMB, T_PINKY, T_WALK,
       T_CHORD };

static int64_t floor_div(int64_t a, int64_t b)           /* b > 0 */
{
    int64_t q = fw_ldiv(a, b);
    if (q * b > a)
        q--;
    return q;
}

arp_state_t *arp_state(uint8_t *mem)
{
    if (!mem)
        return 0;
    arp_state_t *a = (volatile struct arp_state *)(mem + ARP_OFFSET);
    if (a->magic != ARP_MAGIC) {
        volatile uint32_t *w = (volatile uint32_t *)a;
        for (unsigned i = 0; i < sizeof(struct arp_state) / 4; i++)      /* word by word: no memset (the cave) */
            w[i] = 0;
        a->magic = ARP_MAGIC;
    }
    return a;
}

static volatile struct arp_run *run_of(arp_state_t *a, const void *seq, int create)
{
    volatile struct arp_run *free_run = 0;
    for (int i = 0; i < ARP_RUNS; i++) {
        if (a->run[i].seq == seq)
            return &a->run[i];
        if (!free_run && !a->run[i].seq)
            free_run = &a->run[i];
    }
    if (!create || !free_run)
        return 0;
    free_run->running = 0;
    free_run->n = 0;
    free_run->walk = 0;
    free_run->pos = 0;
    free_run->order = 0;
    free_run->rnd = 0x9e3779b9u ^ (uint32_t)(uintptr_t)seq;
    free_run->seq = seq;
    a->used++;
    return free_run;
}

static void run_free(arp_state_t *a, volatile struct arp_run *r)
{
    r->seq = 0;
    r->n = 0;
    r->running = 0;
    if (a->used)
        a->used--;
}

static void drop(volatile struct arp_run *r, int i)     /* the last takes its place (field by field: no memcpy) */
{
    int last = --r->n;
    r->held[i].on = r->held[last].on;
    r->held[i].off = r->held[last].off;
    r->held[i].voice = r->held[last].voice;
    r->held[i].order = r->held[last].order;
    r->held[i].chan = r->held[last].chan;
    r->held[i].vel = r->held[last].vel;
}

static uint32_t rnd_next(volatile struct arp_run *r)
{
    uint32_t x = r->rnd;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    r->rnd = x ? x : 1u;
    return r->rnd;
}

/* the arp grid of the sequence: base ticks (stock's beats x 960) and the ratio */
static int32_t grid_base(unsigned spd)
{
    if (spd >= ARP_SPDS)
        spd = ARP_SPD_1_16;
    int32_t base = (int32_t)(STEP_BEATS[spd] * 960.0f + 0.5f);
    return base > 0 ? base : 240;
}

static int64_t grid_t(int64_t k, int32_t base, unsigned n, unsigned d)          /* step k's time, rounded once */
{
    return floor_div(2 * k * base * (int64_t)d + (int64_t)n, 2 * (int64_t)n);
}

/* a note into the run's held set (or the same pitch / channel again: its new times) */
static void hold(volatile struct arp_run *r, uint32_t voice, uint16_t chan, uint8_t vel, int64_t on, int64_t off)
{
    int i;
    for (i = 0; i < r->n; i++)
        if (r->held[i].voice == voice && r->held[i].chan == chan)
            break;
    if (i == r->n) {
        if (r->n == ARP_HELD) {                         /* full: the oldest goes */
            int old = 0;
            for (int j = 1; j < r->n; j++)
                if (r->held[j].order < r->held[old].order)
                    old = j;
            i = old;
        } else {
            r->n++;
        }
        r->held[i].order = ++r->order;
    }
    r->held[i].voice = voice;
    r->held[i].chan = chan;
    r->held[i].vel = vel;
    r->held[i].on = on;
    r->held[i].off = off;
}

void arp_note(seqmod_state_t *s, arp_state_t *a, uint8_t *seq, uint32_t voice, uint8_t *frame)
{
    if (!a || frame[F_TYPE] != 1)
        return;
    int lane = seqmod_lane_in(s, seq, 0);
    if (lane < 0)
        return;
    volatile struct arp_run *r = run_of(a, seq, 1);
    if (!r)
        return;                                         /* every run taken: this note is lost (8 arps at once) */
    int64_t on = *(const int64_t *)(frame + F_ON), len = *(const int64_t *)(frame + F_LEN);
    if (len < 1)
        len = 1;
    uint16_t vel = *(const uint16_t *)(frame + F_VEL);
    hold(r, voice, *(const uint16_t *)(frame + F_CHAN), (uint8_t)(vel && vel < 128 ? vel : 100), on, on + len);
    if (!r->running) {                                  /* a run starts: the grid point nearest the note */
        unsigned n, d;
        seqmod_ratio_in(s, seq, &n, &d);
        int64_t base = grid_base(s->last[lane].arp[ARP_S_SPD]);
        r->k = floor_div(2 * on * (int64_t)n + base * (int64_t)d, 2 * base * (int64_t)d);
        r->pos = 0;
        r->walk = 0;
        r->running = 1;
    }
}

/* the notes held at t, in the type's order: low to high, or as they came (Played). Returns how many. */
static int active(volatile struct arp_run *r, int64_t t, int played, uint8_t *idx)
{
    int m = 0;
    for (int i = 0; i < r->n; i++) {
        if (r->held[i].on > t || r->held[i].off <= t)
            continue;
        int j = m++;                                    /* insertion sort: 16 at most */
        while (j > 0) {
            volatile struct arp_note *p = &r->held[idx[j - 1]], *q = &r->held[i];
            if (played ? p->order <= q->order : p->voice <= q->voice)
                break;
            idx[j] = idx[j - 1];
            j--;
        }
        idx[j] = (uint8_t)i;
    }
    return m;
}

/* the type's pick at position p of L notes (L >= 1) */
static int pick(volatile struct arp_run *r, unsigned type, uint32_t p, int L)
{
    uint32_t l = (uint32_t)L, q;
    switch (type) {
    case T_3UP:
        return (int)((p / 3u + p % 3u) % l);
    case T_DOWN:
        return L - 1 - (int)(p % l);
    case T_3DOWN:
        return L - 1 - (int)((p / 3u + p % 3u) % l);
    case T_UPDN:
        q = p % (2u * l);
        return (int)(q < l ? q : 2u * l - 1u - q);
    case T_DNUP:
        q = p % (2u * l);
        return (int)(q < l ? l - 1u - q : q - l);
    case T_RAND:
        return (int)(rnd_next(r) % l);
    case T_CONV:
        q = p % l;
        return (int)(q & 1u ? l - 1u - q / 2u : q / 2u);
    case T_DIVERG:
        q = l - 1u - p % l;                             /* Conv backwards: the middle first, out to the ends */
        return (int)(q & 1u ? l - 1u - q / 2u : q / 2u);
    case T_THUMB:
        if (l < 2)
            return 0;
        q = p % (2u * (l - 1u));
        return (int)(q & 1u ? q / 2u + 1u : 0u);
    case T_PINKY:
        if (l < 2)
            return 0;
        q = p % (2u * (l - 1u));
        return (int)(q & 1u ? l - 1u : q / 2u);
    case T_WALK:                                        /* a step up or down; off an end: back the other way */
        q = r->walk;
        if (p == 0 || q >= l)
            q = 0;
        else if (l > 1u && rnd_next(r) & 1u)
            q = q + 1u < l ? q + 1u : q - 1u;
        else if (l > 1u)
            q = q ? q - 1u : 1u;
        r->walk = (uint8_t)q;
        return r->walk;
    default:                                            /* T_UP, T_PLAYED (its own order) */
        return (int)(p % l);
    }
}

/* The step's notes at t over the settings `set` (a lane's arp[]): their held indices in sel[], each + 12 x up[]
   semitones. How many: 0 = none held at t. The run's position moves on when something plays. */
static int step_notes(volatile struct arp_run *r, const volatile uint8_t *set, int64_t t, uint8_t *sel, uint8_t *up)
{
    unsigned type = set[ARP_S_TYPE], oct = set[ARP_S_OCT] % 4u;
    uint8_t idx[ARP_HELD];
    int m = active(r, t, type == T_PLAYED, idx);
    if (m <= 0)
        return 0;
    int out = 0;
    if (type == T_CHORD) {
        for (int j = 0; j < m; j++) {
            sel[out] = idx[j];
            up[out++] = (uint8_t)(r->pos % (oct + 1u));
        }
    } else {
        int L = m * (int)(oct + 1u);
        int e = pick(r, type, r->pos, L);
        sel[0] = idx[e % m];
        up[0] = (uint8_t)(e / m);
        out = 1;
    }
    r->pos++;
    return out;
}

/* the notes let go by t leave the set; how many are left */
static int let_go(volatile struct arp_run *r, int64_t t)
{
    int left = 0;
    for (int i = 0; i < r->n; i++)
        if (r->held[i].off <= t) {
            drop(r, i);
            i--;
        } else {
            left++;
        }
    return left;
}

/* a 2-bar cycle begins at step k (ratio time: k base steps): the run starts again */
static void cycle(volatile struct arp_run *r, int64_t k, int32_t base)
{
    int64_t at = k * base;
    if (at - floor_div(at, 2 * BAR_TICKS) * (2 * BAR_TICKS) < base)
        r->pos = 0;
}

static unsigned ratchets(volatile struct arp_run *r, const volatile uint8_t *set)
{
    unsigned ratch = set[ARP_S_RATCH] % 8u;
    return ratch && rnd_next(r) % 10u < set[ARP_S_CHANCE] ? ratch + 1u : 1u;
}

/* one note of the step, ratchets and all (the sequence's own note-on, its note-off booked in the sequence) */
static void sound(seqmod_state_t *s, uint8_t *seq, uint8_t *clock, int32_t a3, uint32_t a5, volatile struct arp_note *nt,
                  uint32_t voice, int64_t t, int32_t step, int32_t gate, unsigned hits)
{
    int32_t apart = step / (int32_t)hits, g = hits > 1 ? gate / (int32_t)hits : gate;
    if (g < 1)
        g = 1;
    uint16_t chan = nt->chan, vel = nt->vel;
    ratchet_play(seq, clock, a3, a5, voice, chan, vel, t, g);
    for (unsigned j = 1, i = 0; j < hits && apart > 0; j++) {
        while (i < RATCHET_HITS && s->hit[i].seq)
            i++;
        if (i == RATCHET_HITS)
            break;
        s->hit[i].voice = voice;
        s->hit[i].t = t + (int64_t)j * apart;
        s->hit[i].gate = g;
        s->hit[i].chan = chan;
        s->hit[i].vel = vel;
        s->hit[i].seq = seq;
        s->hits_used++;
    }
}

/* ---- SEQ 0n.3: replace while recording with the live arp ----
 *
 * The live arp's notes record into the sequence that is recording (the recorder FUN_0805c810: seq + 0x51 and + 0x5f
 * set), which is what the user wants. On a short loop the notes of the last pass played again under the new ones.
 * Now, while the live arp holds notes, a recording sequence's notes that come due in this block (start in
 * [the last block's end, this one's) of the playing pattern, from the play index on) are skipped: the play index
 * moves past them (the player's own index, seqfix.c), so they do not sound, and they go into live.del[] for the GUI
 * task to delete in the app (0xdb {cell + 8, id + 0xc}: FUN_08098110 deletes from the cell's edit pattern and tells
 * the engine). Notes recorded on this pass land behind the window, so they stay. A note at the very start of the
 * loop can slip past once (the player's wrap resets the index in the block we do not see). The seq's id at + 0x18
 * is the engine's cell code (type << 16 | row << 8 | col, as FUN_0804c7e8 sends it), its playing pattern's index
 * at pattern + 0x40 (both as the recorder copies them into a recorded note, 0x0805c91e / 0x0805c926).
 */
#define SEQ_RECORDING 0x51
#define SEQ_REC_ARMED 0x5f
#define SEQ_CODE      0x18
#define SEQ_STRETCHED 0x5e
#define SEQ_PLAYING   0xc20
#define PAT_LIST      0x0c       /* [0] u16 *handles (sorted by start), [1] count, [2] play index, [4] -> pool */
#define PAT_BASE      0x38       /* int64: this pass's loop start */
#define PAT_INDEX     0x40
#define EV_SIZE       0x18
#define EV_START      0x04
#define EV_ID         0x0c

void arp_replace(arp_state_t *a, uint8_t *seq, int64_t now)
{
    volatile struct arp_live *L = &a->live;
    uint8_t *pat = *(uint8_t **)(seq + SEQ_PLAYING);
    if (!seq[SEQ_RECORDING] || !seq[SEQ_REC_ARMED] || seq[SEQ_STRETCHED] || !pat)
        return;
    int64_t rel = now - *(const int64_t *)(pat + PAT_BASE);
    if (L->rep_seq != seq || !L->rep_has) {           /* the first block: the window starts here */
        L->rep_seq = seq;
        L->rep_prev = rel;
        L->rep_has = 1;
        return;
    }
    int64_t from = rel < L->rep_prev ? 0 : L->rep_prev;   /* the loop went round: from its start */
    L->rep_prev = rel;
    uint32_t *list = (uint32_t *)(pat + PAT_LIST);
    const uint16_t *h = (const uint16_t *)list[0];
    const uint8_t *pool = list[4] ? *(const uint8_t **)list[4] : 0;
    if (!h || !pool)
        return;
    uint32_t code = *(const uint32_t *)(seq + SEQ_CODE);
    uint16_t cell = (uint16_t)((((code >> 16) & 0x1fu) << 8) | (((code >> 8) & 0xfu) << 4) | (code & 0xfu));
    if (cell != L->keys_cell)                          /* only the sequence on Keys (the one the arp records into) */
        return;
    uint32_t k = list[2], count = list[1];
    while (k < count) {
        const uint8_t *ev = pool + (h[k] & 0x3fffu) * EV_SIZE;
        int64_t st = (int64_t)*(const uint32_t *)(ev + EV_START);
        if (st >= rel || st < from)                    /* not due yet; or behind the window (just recorded): stock's */
            break;
        uint8_t w = L->del_w;
        if ((uint8_t)(w - L->del_r) >= ARP_DELS)       /* the queue full: leave it to play (deleted next pass) */
            break;
        L->del[w & (ARP_DELS - 1)].cell = cell;
        L->del[w & (ARP_DELS - 1)].pat = (uint8_t)*(const uint16_t *)(pat + PAT_INDEX);
        L->del[w & (ARP_DELS - 1)].id = *(const uint32_t *)(ev + EV_ID);
        __asm volatile("dmb" ::: "memory");
        L->del_w = (uint8_t)(w + 1);
        k++;
    }
    list[2] = k;
}

void arp_tick(seqmod_state_t *s, arp_state_t *a, uint8_t *seq, uint8_t *clock, int32_t a3, uint32_t a5, int64_t limit)
{
    if (a && a->live.replace)
        arp_replace(a, seq, limit);
    if (!a || !a->used)
        return;
    volatile struct arp_run *r = run_of(a, seq, 0);
    if (!r)
        return;
    int lane = seqmod_lane_in(s, seq, 0);
    if (lane < 0 || s->last[lane].arp[ARP_ON] != 1) {   /* the arp switched off: the run goes */
        run_free(a, r);
        return;
    }
    if (!r->running)
        return;
    const volatile uint8_t *set = s->last[lane].arp;
    unsigned n, d;
    seqmod_ratio_in(s, seq, &n, &d);
    int32_t base = grid_base(set[ARP_S_SPD]);
    int64_t t = grid_t(r->k, base, n, d);
    int64_t far = (int64_t)(2u * BAR_TICKS * d / n) + RATCHET_STALE;
    if (t < limit - far || t > limit + far) {           /* the clock jumped (stopped, started again): start over */
        run_free(a, r);
        return;
    }
    for (int guard = 0; t < limit && guard < 64; guard++) {
        int32_t step = (int32_t)(grid_t(r->k + 1, base, n, d) - t);
        cycle(r, r->k, base);
        if (!let_go(r, t)) {
            run_free(a, r);
            return;
        }
        uint8_t sel[ARP_HELD], up[ARP_HELD];
        int m = step_notes(r, set, t, sel, up);
        if (m > 0) {
            int32_t gate = step * (int32_t)set[ARP_S_GATE] / 127;       /* 32 bits: 8 bars x 16 x 127 fits */
            if (gate < 1)
                gate = 1;
            unsigned hits = ratchets(r, set);
            for (int j = 0; j < m; j++)
                sound(s, seq, clock, a3, a5, &r->held[sel[j]], r->held[sel[j]].voice + 12u * up[j], t, step, gate, hits);
        }
        r->k++;
        t = grid_t(r->k, base, n, d);
    }
}

/* ---- stage B: live keys on the Keys screen ----
 *
 * SEQ 0n.1: the keys are taken where note repeat takes its pads (proven on the unit): chord.c's hooks on the Keys
 * page's engine note-on / note-off (app task) ask arp_keys_note first. A key the arp takes is not sent; it goes
 * into a queue (kq) the audio block reads. The arp's notes go into the engine's inbox (FUN_080518dc) as 0x42 / 0x43
 * at a sample offset in the coming block, the message the Keys page itself sends (FUN_0804c61c), so the router plays,
 * records and lights them as key presses. (0n took the keys in the router's pad post @0x0804f884 / 0x0804fa44: on
 * the unit a Keys key never went that way, and the arp never ran.)
 */

typedef void (*inbox_fn)(uint8_t *engine, const void *msg);
typedef int64_t *(*s2t_fn)(int64_t *out, uint8_t *clock, uint32_t lo, int32_t hi);
typedef int64_t *(*t2s_fn)(int64_t *out, uint8_t *clock, const int64_t *ticks);
#define fw_inbox      ((inbox_fn)FN(0x080518dc))     /* the engine's inbox (repeat.c) */
#define fw_s2t        ((s2t_fn)FN(0x08069c94))       /* samples -> sequencer ticks (stock's swing) */
#define fw_t2s        ((t2s_fn)FN(0x08069e84))       /* ticks -> samples */
#define APP_SCREEN    (*(const volatile uint8_t *)(0x24020088u + 0x8ca4u))
#define SCREEN_KEYS   0x2b       /* the Keys grid */
#define SCREEN_PIANO  0x31       /* the Keys piano */
#define CLOCK_BPM     0x18
#define CLOCK_PLAYING 0x38
#define CLOCK_SYNC    0x2c68
#define CMD_NOTE_ON   0x42       /* FUN_0804c61c's message */
#define CMD_NOTE_OFF  0x43       /* FUN_0804c5d4's */

static int keys_up(arp_state_t *a)
{
    unsigned sc = APP_SCREEN;
    return a->live.arp[ARP_ON] == 1 && (sc == SCREEN_KEYS || sc == SCREEN_PIANO);
}

/* FUN_0804c61c's message, byte for byte: cmd, offset (+4), pad (+8), note (+0xc), velocity (+0x10), 1 (+0x14),
   the 5th argument (+0x16) */
struct note_msg {
    uint8_t cmd, _r[3];
    uint32_t offset, pad, note, vel;
    uint16_t one, a5;
};

static void post(volatile struct arp_live *L, uint8_t cmd, uint32_t note, uint32_t vel, int64_t at, int64_t s0, int n)
{
    int64_t off = at - s0;
    struct note_msg m;                                  /* field by field: no memset (the cave) */
    m.cmd = cmd;
    m._r[0] = m._r[1] = m._r[2] = 0;
    m.offset = (uint32_t)(off < 0 ? 0 : off >= n ? n - 1 : off);
    m.pad = L->pad;
    m.note = note;
    m.vel = vel;
    m.one = 1;
    m.a5 = L->a5;
    fw_inbox(L->engine, &m);
}

static void queue(volatile struct arp_live *L, uint8_t on, uint32_t note, uint8_t vel, int64_t at)
{
    for (int i = 0; i < ARP_EVS; i++)
        if (!L->ev[i].used) {
            L->ev[i].at = at;
            L->ev[i].note = (uint8_t)note;
            L->ev[i].vel = vel;
            L->ev[i].on = on;
            L->ev[i].used = 1;
            return;
        }
}

/* every note-off still pending, now (the arp off) */
static void flush_offs(volatile struct arp_live *L, int64_t s0, int n)
{
    for (int i = 0; i < ARP_EVS; i++)
        if (L->ev[i].used) {
            if (!L->ev[i].on && L->engine)
                post(L, CMD_NOTE_OFF, L->ev[i].note, 0, s0, s0, n);
            L->ev[i].used = 0;
        }
}

/* one step of the live run at sample `at` (the next at `next`): its notes posted, their offs and ratchets queued.
   0 = nothing held any more (the run stops). */
static int live_step(volatile struct arp_live *L, int64_t k, int32_t base, int64_t at, int64_t next, int64_t s0, int n)
{
    volatile struct arp_run *r = &L->run;
    const volatile uint8_t *set = L->arp;
    cycle(r, k, base);
    if (!let_go(r, at))
        return 0;
    uint8_t sel[ARP_HELD], up[ARP_HELD];
    int m = step_notes(r, set, at, sel, up);
    if (m <= 0)
        return 1;
    int32_t step = (int32_t)(next - at);
    if (step < 1)
        step = 1;
    int32_t gate = step * (int32_t)set[ARP_S_GATE] / 127;
    if (gate < 1)
        gate = 1;
    unsigned hits = ratchets(r, set);
    int32_t apart = step / (int32_t)hits, g = hits > 1 ? gate / (int32_t)hits : gate;
    if (g < 1)
        g = 1;
    for (int j = 0; j < m; j++) {
        uint32_t note = r->held[sel[j]].voice + 12u * up[j];
        if (note > 127)
            continue;
        for (unsigned h = 0; h < hits; h++) {
            int64_t on = at + (int64_t)h * apart;
            if (h == 0)
                post(L, CMD_NOTE_ON, note, r->held[sel[j]].vel, on, s0, n);
            else
                queue(L, 1, note, r->held[sel[j]].vel, on);
            queue(L, 0, note, 0, on + g);
        }
    }
    return 1;
}

/* the step k's first sample: on the sequencer's ratio grid (playing), else on the free grid from the first press */
static int64_t step_at(volatile struct arp_live *L, uint8_t *engine, int64_t k, int32_t base, unsigned n, unsigned d,
                       int32_t period)
{
    if (!L->clocked)
        return L->s_first + k * period;
    int64_t tick = grid_t(k, base, n, d), at = 0;
    fw_t2s(&at, engine, &tick);
    return at;
}

/* App task, from chord.c (seqmod_arp_keys): a Keys key's note-on (on = 1) or note-off. 1 = the arp takes it (the
   caller sends nothing). A note-on is the arp's only while its arp is on and a Keys page is up; a note-off is the
   arp's when its note-on was. Only this task writes kq[] / kq_w / claimed[]. */
int arp_keys_note(arp_state_t *a, uint32_t pad, unsigned note, int vel, int a5, int on)
{
    if (!a || note > 127)
        return 0;
    volatile struct arp_live *L = &a->live;
    uint32_t bit = 1u << (note & 31u);
    volatile uint32_t *c = &L->claimed[note >> 5];
    if (on ? !keys_up(a) : !(*c & bit))
        return 0;
    unsigned w = L->kq_w;
    if (((w + 1u) & (ARP_KQ - 1u)) == L->kq_r)
        return on ? 0 : (*c &= ~bit, 0);                /* full (the audio task stopped?): stock's */
    volatile struct arp_key *q = &L->kq[w];
    q->pad = pad;
    q->note = (uint8_t)note;
    q->vel = (uint8_t)(vel > 0 && vel < 128 ? vel : 100);
    q->on = (uint8_t)(on != 0);
    q->a5 = (uint16_t)a5;
    __asm volatile("dmb" ::: "memory");                 /* the entry before the index that hands it over */
    L->kq_w = (uint8_t)((w + 1u) & (ARP_KQ - 1u));
    if (on)
        *c |= bit;
    else
        *c &= ~bit;
    return 1;
}

/* the queued keys into the held set, at the coming block's first sample (audio task) */
static void take_keys(volatile struct arp_live *L, int64_t s0)
{
    volatile struct arp_run *r = &L->run;
    while (L->kq_r != L->kq_w) {
        __asm volatile("dmb" ::: "memory");
        volatile struct arp_key *q = &L->kq[L->kq_r];
        uint32_t note = q->note;
        if (q->on) {
            if (r->n && q->pad != L->pad)
                r->n = 0;                               /* another pad's keys: the run starts over on it */
            L->pad = q->pad;
            L->a5 = q->a5;
            hold(r, note, 0, q->vel, s0, ARP_FOREVER);
            if (!r->running) {
                r->running = 1;
                r->pos = 0;
                r->walk = 0;
                if (!r->rnd)
                    r->rnd = 0x2545f491u;
                L->clocked = 0xff;                      /* the grid is found below */
            }
        } else {
            for (int i = 0; i < r->n; i++)
                if (r->held[i].voice == note && r->held[i].off == ARP_FOREVER)
                    r->held[i].off = s0 > r->held[i].on ? s0 : r->held[i].on + 1;
        }
        L->kq_r = (uint8_t)((L->kq_r + 1u) & (ARP_KQ - 1u));
    }
}

/* duck_block, before the engine drains its inbox (as repeat_tick): the queued keys, then the coming block's arp
   notes, posted at their samples. frames = the block's length. */
void arp_live_tick(arp_state_t *a, uint8_t *engine, int frames)
{
    if (!a || !engine || frames <= 0 || frames > 1024)
        return;
    volatile struct arp_live *L = &a->live;
    volatile struct arp_run *r = &L->run;
    int64_t s0 = *(const int64_t *)engine + frames, s1 = s0 + frames;
    L->now = s0;
    L->engine = engine;
    take_keys(L, s0);
    uint8_t rep = L->run.n && L->arp[ARP_ON] == 1;     /* 0n.3: the live arp holds notes: replace */
    if (!rep)
        L->rep_has = 0;                                /* off: the next time starts a fresh window */
    L->replace = rep;
    const volatile uint8_t *set = L->arp;
    unsigned n = L->n >= 1 && L->n <= 16 ? L->n : 1u, d = L->d >= 1 && L->d <= 16 ? L->d : 1u;
    int32_t base = grid_base(set[ARP_S_SPD]);
    float bpm = *(const float *)(engine + CLOCK_BPM);
    if (!(bpm > 10.0f && bpm < 1000.0f))
        bpm = 120.0f;
    int32_t period = (int32_t)(2880000.0f / bpm * (float)base / 960.0f * (float)d / (float)n);   /* samples a step */
    if (period < 16)
        period = 16;
    uint8_t playing = engine[CLOCK_PLAYING] != 0 && engine[CLOCK_SYNC] == 0;
    L->playing = playing;
    L->period = period;
    if (!r->n && !r->running) {
        for (int i = 0; i < ARP_EVS; i++)               /* the last notes' offs */
            if (L->ev[i].used && L->ev[i].at < s1) {
                post(L, CMD_NOTE_OFF, L->ev[i].note, 0, L->ev[i].at, s0, frames);
                L->ev[i].used = 0;
            }
        return;
    }
    if (L->arp[ARP_ON] != 1) {                          /* the arp switched off: everything stops */
        r->n = 0;
        r->running = 0;
        flush_offs(L, s0, frames);
        return;
    }
    for (int i = 0; i < ARP_EVS; i++)                   /* due offs first, then ons */
        if (L->ev[i].used && !L->ev[i].on && L->ev[i].at < s1) {
            post(L, CMD_NOTE_OFF, L->ev[i].note, 0, L->ev[i].at, s0, frames);
            L->ev[i].used = 0;
        }
    for (int i = 0; i < ARP_EVS; i++)
        if (L->ev[i].used && L->ev[i].on && L->ev[i].at < s1) {
            post(L, CMD_NOTE_ON, L->ev[i].note, L->ev[i].vel, L->ev[i].at, s0, frames);
            L->ev[i].used = 0;
        }
    if (!r->running)
        return;
    if (L->clocked != playing) {                        /* new, or Play / Stop: find the grid again */
        L->clocked = playing;
        if (playing) {
            int64_t t0 = 0;
            fw_s2t(&t0, engine, (uint32_t)s0, (int32_t)(s0 >> 32));
            r->k = floor_div(t0 * (int64_t)n + (int64_t)base * d - 1, (int64_t)base * d);   /* the next grid point */
            if (grid_t(r->k - 1, base, n, d) >= t0 - base / 4)
                r->k--;                                 /* just after a grid point: that one, now */
        } else {
            L->s_first = r->n && r->held[0].on < s0 ? r->held[0].on : s0;   /* stopped: from the first press */
            r->k = 0;
        }
    }
    for (int guard = 0; guard < 16; guard++) {
        int64_t at = step_at(L, engine, r->k, base, n, d, period);
        if (at >= s1)
            break;
        int64_t next = step_at(L, engine, r->k + 1, base, n, d, period);
        if (at < s0 - 4 * (int64_t)period) {            /* far behind (a jump): skip on */
            r->k++;
            continue;
        }
        if (at < s0)
            at = s0;
        if (!live_step(L, r->k, base, at, next, s0, frames)) {
            r->running = 0;
            break;
        }
        r->k++;
    }
}
