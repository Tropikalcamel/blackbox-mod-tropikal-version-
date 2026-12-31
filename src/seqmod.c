/*
 * Sequencer mod, stage 0b: Ratio N:D per sequence. Original 1010music Blackbox, firmware 3.1.9.
 *
 * Stock: a sequence's step length comes from one engine function, FUN_0805cac0(out, seq): the current pattern's
 * Step Len index (pattern state [0], seq + 0xc20) picks a beat value from the float table at 0x080eca6c, times 960,
 * rounded to whole ticks into the int64 at out. Only the sequence player calls it (5 calls, 0x0805d464 ..
 * 0x0805e51a). Notes are stored per step, so a longer or shorter step plays the whole sequence slower or faster
 * (checked on the unit: 1/16 -> 1/8 plays at half speed).
 *
 * Ratio N:D: one step = base x D / N, so N steps take the time of D base steps (5:3 on 1/16 = 5 steps in the time of
 * 3 sixteenths). This wraps the 5 calls: stock computes the base, then the ratio scales it. 1:1 (or no entry) is
 * stock, bit for bit; so is any N:N. Ticks stay int32 here (the firmware has no 64-bit division, as groove.c notes; a
 * step is at most 32 beats = 30720 ticks, times 16 still far inside int32).
 *
 * Rounding: a step is whole ticks, so 7:4 on 1/16 is 137 ticks, not 137.14. Within one loop that is at most a few
 * ticks off; the loop-start correction that keeps it from adding up loop after loop comes with the continue logic.
 *
 * Engine state: 4 KB of the boot-time SDRAM block (master.c, SEQMOD_OFFSET), keyed by sequence object like seqfix.c's
 * clock slots. No block (the boot hook did not run) = stock.
 *
 * The setting: two rows on the sequence settings page, "Ratio N:" and "Ratio D:" (1..16), params P_RATIO_N /
 * P_RATIO_D in the cell's layer 0 store, beside Duty Cycle and Quant Size. They go where stock's own sequence settings
 * go:
 *  - the page: appended to stock's two zero-ended row lists in place (Normal 0x080eef28, MIDI 0x080eeee0; each has 36
 *    halfword slots and only the two sites 0x08098f96 / 0x0809983a read them), after Quant Size. A page holds 8 rows;
 *    both lists go from 4 to 6;
 *  - the store: added after the sequence cell's last default (bl store_add @0x08094426, "0x7a = 0"); a store holds 64
 *    entries, a sequence cell had 13;
 *  - the save: the registration's xml names ("rationum", "ratioden") in the project file. Stock ignores attributes it
 *    does not know, so the project opens on stock and plays at its base Step Len;
 *  - the engine: the app's set handler sends every sequence param to the cell's engine object (FUN_0804c59c), and
 *    loading or switching a cell re-sends its whole layer 0 store (FUN_080985a0). The object's message loop handles
 *    Step Len / Step Count / Duty at 0x0805ed38 and drops the rest at 0x0805ed64 (cmp #0x49; bne): seqmod_msg_thunk
 *    takes that drop, with the sequence object in r5, and sets the ratio there. So the ratio lives on the engine side
 *    exactly as long as the cell does;
 *  - the layer: the set handler writes a sequence param into the pattern being edited (the cell's 0xc0), except Duty
 *    Cycle, which goes to layer 0. seqmod_layer_thunk (the bl that reads 0xc0, @0x0809fe48) does the same for ours.
 *
 * Step Count snaps to multiples of N / gcd(N, D): every that many steps land back on the base grid (5:4 -> 5, 10, 15
 * .. 255; 6:4 = 3:2 -> 3, 6, 9 ..; N:N -> no snapping). Turning it up goes to the next multiple, down to the one below,
 * so the knob never sticks. A ratio change re-snaps all four patterns' counts to the multiple at or below (one unit
 * when the count is below that) and sends them to the engine, as stock sends its own.
 *
 * SEQ 0c.6: RATIO AND PGM PER PATTERN. A ratio is relative to Step Len, which stock keeps per pattern (A - D), so Ratio
 * N / D moved from the Seq tab to the pattern tabs (stock's one list for tabs 1 - 4, 0x080eee98: Step Len, Step Count),
 * beside a new PGM row (0 = none, 1 .. 128). Every pattern store already had our entries (the defaults hook runs for
 * every type-0x47 store, the template at app + 0x8dd8 included, which is why stock's pattern upload sends them for
 * B - D too); now they are written to the pattern being edited, as Step Len is, and the engine keeps them per pattern
 * slot (the message loop has found the slot when it drops the message: its index is in r3). The step uses the playing
 * slot's ratio; seqcore_pgm sends the playing slot's program as a pattern starts. Launch / Realign are taken from
 * pattern A's message only (B - D's uploads carry the defaults and overwrote them on a load before 0c.6).
 * Projects saved before 0c.6 have their ratio on pattern A only: seqmod_migrate (at the start of stock's upload of a
 * loaded project) copies it to B - D once and marks the cell (P_RFMT), so they play as they did.
 */
#include <stdint.h>
#include "seqmod.h"
#include "auto.h"
#include "gen.h"
#include "drum.h"
#include "mut.h"

#define FN(addr) ((addr) | 1u)

typedef int64_t *(*step_ticks_fn)(int64_t *out, uint8_t *seq);
typedef void (*register_num_fn)(void *table, int param, int type, const char *label, int min, int max, const char *xml);
typedef void (*store_add_fn)(void *store, int param, int value);
typedef int (*setting_fn)(const void *store, int param);
typedef void (*store_set_fn)(void *store, int param, int value);
typedef void (*register_list_fn)(void *table, int param, const char *label, const char *const *names, int count,
                                 const char *xml);
typedef void (*send_fn)(void *engine, uint32_t cell, int param, int value, int zero, unsigned layer);

#define fw_step_ticks   ((step_ticks_fn)FN(0x0805cac0))
#define fw_register_num ((register_num_fn)FN(0x0808c12c))
#define fw_store_add    ((store_add_fn)FN(0x08093ef6))
#define fw_setting      ((setting_fn)FN(0x08093e9c))
#define fw_store_set    ((store_set_fn)FN(0x08093ecc))
#define fw_register_list ((register_list_fn)FN(0x0808c0d8))
#define fw_send         ((send_fn)FN(0x0804c59c))        /* app -> engine: one param of one cell layer */
#define ENGINE          ((void *)0x2400a9c0u)

#define P_RATIO_N     0x166      /* clean ids: unregistered by stock and no immediate in its code; test_param_ids.py checks */
#define P_RATIO_D     0x16b      /* (not 0x1ad / 0x1ae: lfo.c computes LFO 3 onto them) */
#define P_LAUNCH      0x177      /* launch mode: free in stock's registry, its code and ours (test_param_ids.py) */
#define P_RATCHET     0x193      /* the Event editor's RATCH readout (ratchetui.c); free id, as P_LAUNCH */
#define P_REALIGN     0x185      /* realign: back to step 1 on every n-bar line (free id, as P_LAUNCH) */
#define P_PGM         0x187      /* PGM per pattern (0c.6): free id, as P_LAUNCH */
#define P_BANK        0x18a      /* Bank per pattern (0c.6): CC 0 before the program; free id, as P_LAUNCH */
#define P_DIR         0x18b      /* Direction per pattern (0c.6): Forward / Reverse / Ping-Pong / Random */
#define P_RFMT        0x192      /* in pattern A's store: 1 = the ratio is per pattern (0c.6 or later) */
#define P_HOLD        0x165      /* 0g: the SEQS page's holds, app -> engine only (never stored or registered) */
#define P_ROLE        0x163      /* 0g: the sequence's role (Mode Matrix), saved as "role"; 0k: per pattern (A .. D) */
#define P_MSEQ        0x181      /* 0i: the Mode Matrix's master: sequence 1..16, its pattern A..D, the circle the others
                                    follow (Off / 4th / 5th): GEN's constraints. Every pattern store has them; Seq 1's
                                    are the project's (0k: per pattern, as the roles). Free ids (test_param_ids.py; not
                                    0x19f: master.c's P_PR_FX block) */
#define P_MPAT        0x182
#define P_CIRCLE      0x183
#define P_STEP_COUNT  0x86
#define P_LAYER       0xc0       /* in layer 0: the pattern being edited */
#define TYPE_INT      1          /* as chopmode.c's Roll */
#define LAYERS        4
#define LAYER_SIZE    0x2c       /* a cell's four layer stores sit side by side (FUN_08097ce8) */
#define COUNT_MAX     256u       /* Step Count's registered range is 1 .. 256 */

uint8_t *master_block(void);                 /* master.c: the boot-time SDRAM block, or 0 */
int b2_live(void);                           /* cpu.c */

#define PRISM_BYTES   0x56800u               /* master.c */
#define SEQMOD_OFFSET (PRISM_BYTES + 0x3e110u)
#define SEQMOD_BYTES  0x1000u
#define MAGIC         0x53514d39u            /* "SQM9": + the SEQS page's holds per lane (0g) */

_Static_assert(sizeof(struct seqmod_state) <= SEQMOD_BYTES, "master.c gives seqmod.c 0x1000 bytes");
_Static_assert(sizeof(struct arp_state) <= ARP_BYTES, "master.c gives arp.c 0x2000 bytes");

static volatile struct seqmod_state *state(void)
{
    uint8_t *mem = master_block();
    if (!mem)
        return 0;
    volatile struct seqmod_state *s = (volatile struct seqmod_state *)(mem + SEQMOD_OFFSET);
    if (s->magic != MAGIC) {
        for (int i = 0; i < SLOTS; i++)
            s->ratio[i].seq = 0;
        for (int i = 0; i < LANES; i++)
            s->last[i].seq = 0;
        s->hits_used = 0;
        s->bank = 0;
        s->mseq = 0;
        for (int i = 0; i < RATCHET_HITS; i++) {
            s->hit[i].seq = 0;
        }
        s->magic = MAGIC;
    }
    return s;
}

/* Replaces the player's 5 calls to FUN_0805cac0: the stock step, then base x D / N, rounded to the nearest tick. */
int64_t *seqmod_step_ticks(int64_t *out, uint8_t *seq)
{
    return seqmod_step_in(state(), out, seq);
}

/* ---- the setting ---- */

static unsigned clamp16(int v)
{
    return v < 1 ? 1u : v > 16 ? 16u : (unsigned)v;
}

/* Set one value of a sequence's pattern slot: Ratio N, Ratio D, PGM, Bank or Direction. An entry back at 1:1, Forward,
   with no program and no bank is freed;
   any N:N keeps it (and plays as stock), so N and D, which arrive one message at a time, never lose each other.
   Returns 0 when it cannot be kept (no block, no free entry). */
int seqmod_set(const void *seq, unsigned slot, unsigned param, int value)
{
    volatile struct seqmod_state *s = state();
    if (!s)
        return 0;
    int i = seqmod_entry_in(s, seq, slot);
    if (i < 0) {
        for (i = 0; i < SLOTS && s->ratio[i].seq; i++)
            ;
        if (i == SLOTS)
            return 0;
        s->ratio[i].n = s->ratio[i].d = 1;
        s->ratio[i].slot = (uint8_t)slot;
        s->ratio[i].pgm = s->ratio[i].bank = s->ratio[i].dir = 0;
        s->ratio[i].seq = seq;
    }
    if (param == P_PGM || param == P_BANK) {
        uint8_t v = (uint8_t)(value < 0 ? 0 : value > 128 ? 128 : value);
        if (param == P_PGM)
            s->ratio[i].pgm = v;
        else
            s->ratio[i].bank = v;
    } else if (param == P_DIR)
        s->ratio[i].dir = (uint8_t)(value > 0 && value < DIRS ? value : DIR_FWD);
    else if (param == P_RATIO_N)
        s->ratio[i].n = (uint8_t)clamp16(value);
    else
        s->ratio[i].d = (uint8_t)clamp16(value);
    if (s->ratio[i].n == 1 && s->ratio[i].d == 1 && !s->ratio[i].pgm && !s->ratio[i].bank && !s->ratio[i].dir)
        s->ratio[i].seq = 0;
    return 1;
}

/* The Step Count unit under N:D: N / gcd(N, D), the steps it takes to land back on the base grid. */
unsigned seqmod_unit(unsigned n, unsigned d)
{
    unsigned a = n, b = d;
    while (b) {
        unsigned t = a % b;
        a = b;
        b = t;
    }
    return a ? n / a : 1u;
}

/* Step Count `count` as a multiple of `unit` in 1 .. 256: up to the next one when it went up from `old`, else down
   to the one at or below; never below one unit. unit <= 1 leaves it alone. */
int seqmod_snap(unsigned unit, int count, int old)
{
    if (unit <= 1)
        return count;
    int u = (int)unit, top = (int)(COUNT_MAX - COUNT_MAX % unit);
    int c = count > old ? (count + u - 1) / u * u : count / u * u;
    return c < u ? u : c > top ? top : c;
}

static const char *const launch_names[LAUNCH_MODES] = {"Bar", "Step", "Cycle", "Continue"};
static const char *const realign_names[REALIGNS] = {"Off", "1 bar", "2 bars", "4 bars", "8 bars", "16 bars"};
static const char *const dir_names[DIRS] = {"Forward", "Reverse", "Ping-Pong", "Random"};
const char *const seqmod_role_names[13] = {"None", "Stabs", "Bass", "Melody", "Perc", "Kick", "Snare", "Hihat",
                                           "Clap", "Acid", "Pad", "Drone", "Glitch"};
static const char *const mpat_names[4] = {"A", "B", "C", "D"};
static const char *const circle_names[3] = {"Off", "4th", "5th"};
/* The Mode Matrix's rows (seqpage.c): one registered list per sequence, label "Seq n:", never stored - each row is
   its sequence's P_ROLE in the pattern the matrix shows. Ids free in stock's registry and ours (test_param_ids.py). */
const uint16_t seqmod_role_rows[16] = {0x14e, 0x14f, 0x150, 0x151, 0x152, 0x153, 0x154, 0x155,
                                       0x156, 0x157, 0x158, 0x159, 0x15a, 0x15b, 0x15f, 0x160};
static const char *const row_xml[16] = {"mmrow1", "mmrow2", "mmrow3", "mmrow4", "mmrow5", "mmrow6", "mmrow7", "mmrow8",
                                        "mmrow9", "mmrow10", "mmrow11", "mmrow12", "mmrow13", "mmrow14", "mmrow15",
                                        "mmrow16"};        /* never stored (no store entry): unique, as every xml name
                                                              is (test_prism.py) */
static const char *const row_labels[16] = {"Seq 1:", "Seq 2:", "Seq 3:", "Seq 4:", "Seq 5:", "Seq 6:", "Seq 7:",
                                           "Seq 8:", "Seq 9:", "Seq 10:", "Seq 11:", "Seq 12:", "Seq 13:", "Seq 14:",
                                           "Seq 15:", "Seq 16:"};

/* SEQ 0n, the arp's settings (seqmod.h): ids, ranges, defaults (Off, Up, 1/16, no octaves, gate 64, no ratchets,
   chance 100 %), saved names */
static const uint16_t arp_param[ARP_SETTINGS] = {P_ARP_ON, P_ARP_TYPE, P_ARP_SPD, P_ARP_OCT, P_ARP_GATE, P_ARP_RATCH,
                                                 P_ARP_CHANCE};
static const uint8_t arp_max[ARP_SETTINGS] = {1, ARP_TYPES - 1, ARP_SPDS - 1, 3, 127, 7, 10};
static const uint8_t arp_def[ARP_SETTINGS] = {0, 0, ARP_SPD_1_16, 0, 64, 0, 10};
static const char *const arp_xml[ARP_SETTINGS] = {"arp", "arptype", "arpspd", "arpoct", "arpgate", "arpratch",
                                                  "arpchance"};

static int arp_index(unsigned param)
{
    for (int i = 0; i < ARP_SETTINGS; i++)
        if (param == arp_param[i])
            return i;
    return -1;
}

void seqmod_register(void *table)                     /* from comp_register, with the other registrations */
{
    fw_register_num(table, P_RATIO_N, TYPE_INT, "Ratio D:", 1, 16, "rationum");
    fw_register_num(table, P_RATIO_D, TYPE_INT, "Ratio N:", 1, 16, "ratioden");
    fw_register_list(table, P_LAUNCH, "Launch:", launch_names, LAUNCH_MODES, "launchmode");
    fw_register_list(table, P_REALIGN, "Realign:", realign_names, REALIGNS, "realign");
    fw_register_num(table, P_PGM, TYPE_INT, "PGM:", 0, 128, "pgm");          /* 0 = none */
    fw_register_num(table, P_BANK, TYPE_INT, "Bank:", 0, 128, "bank");       /* 0 = none */
    fw_register_list(table, P_DIR, "Direction:", dir_names, DIRS, "direction");
    fw_register_num(table, P_RFMT, TYPE_INT, "RFmt:", 0, 1, "ratiopat");      /* on no page: only saved and loaded */
    fw_register_list(table, P_ROLE, "Role:", seqmod_role_names, 13, "role");
    fw_register_num(table, P_MSEQ, TYPE_INT, "Master Seq:", 1, 16, "mastseq");
    fw_register_list(table, P_MPAT, "Master Pat:", mpat_names, 4, "mastpat");
    fw_register_list(table, P_CIRCLE, "Circle:", circle_names, 3, "circle");
    for (int i = 0; i < 16; i++)
        fw_register_list(table, seqmod_role_rows[i], row_labels[i], seqmod_role_names, 13, row_xml[i]);
    fw_register_num(table, P_RATCHET, TYPE_INT, "REP:", 1, RATCHET_MAX, "ratchetui");   /* ratchetui.c's readout; the colon makes
                                                                                 the label small, as VEL: / PLAY: */
    for (int i = 0; i < ARP_SETTINGS; i++)                /* SEQ 0n: the arp's, on no page (the Keys strip shows them) */
        fw_register_num(table, arp_param[i], TYPE_INT, "Arp:", 0, arp_max[i], arp_xml[i]);
    fw_register_num(table, P_DRUM, TYPE_INT, "drum", 0, 3, "drum");         /* on no page: only saved and loaded */
    fw_register_num(table, P_DRUM_LEN, TYPE_INT, "drum", 0, 0xfffffff, "drumlen");
    fw_register_num(table, P_DRUM_LEN2, TYPE_INT, "drum", 0, 0xfffffff, "drumlenb");
}

/* Replaces the sequence cell's last default (bl FUN_08093ef6 @0x08094426, "0x7a = 0"): ours follow it, at 1:1. */
/* Is this a sequence's pattern A store? The app's sequence stores (FUN_08097ce8): app + 0x1c00 + row x 0x370 +
   col x 0xb0 + pattern x LAYER_SIZE. A store anywhere else is taken as one (the arp's defaults go in, as before 0n.1). */
#define SEQ_STORES    0x24021c88u
static int pattern_a(const void *store)
{
    uint32_t off = (uint32_t)(uintptr_t)store - SEQ_STORES;
    return off >= 4u * 0x370u || off % 0xb0u < LAYER_SIZE;
}

void seqmod_defaults(void *store, int param, int value)
{
    fw_store_add(store, param, value);
    fw_store_add(store, P_RATIO_N, 1);
    fw_store_add(store, P_RATIO_D, 1);
    fw_store_add(store, P_LAUNCH, LAUNCH_BAR);
    fw_store_add(store, P_REALIGN, 0);
    fw_store_add(store, P_PGM, 0);
    fw_store_add(store, P_BANK, 0);
    fw_store_add(store, P_DIR, DIR_FWD);
    fw_store_add(store, P_RFMT, 0);
    fw_store_add(store, P_ROLE, 0);
    fw_store_add(store, P_MSEQ, 1);
    fw_store_add(store, P_MPAT, 0);
    fw_store_add(store, P_CIRCLE, 0);
    fw_store_add(store, P_DRUM_LEN, 0);          /* batch 7: the drum lanes' own lengths, per pattern (drum.h) */
    fw_store_add(store, P_DRUM_LEN2, 0);
    if (pattern_a(store)) {                      /* the arp is the sequence's: pattern A's store only (not B - D) */
        for (int i = 0; i < ARP_SETTINGS; i++)
            fw_store_add(store, arp_param[i], arp_def[i]);
        fw_store_add(store, P_DRUM, 0);          /* batch 7: Drum mode's flag, the sequence's too */
    }
    if (b2_live())                               /* GEN: a cell back to defaults has no GEN knobs (gen.c) */
        gen_drop(master_block(), store);
}

/*
 * The timing logic lives in bank 2 (seqcore.c). These are what the thunks call: with the matching bank 2 live they
 * hand over the state block; without it (erased, stale, or not checked yet) they do as stock, so the player never
 * calls into a bank 2 it cannot trust.
 */
int b2_live(void);                           /* cpu.c */

seqmod_state_t *seqmod_state(void)              /* seqbank.c */
{
    return state();
}

static seqmod_state_t *live_state(void)
{
    return b2_live() ? state() : 0;
}

int64_t seqmod_snap_time(uint8_t *seq, uint32_t step, int64_t t)
{
    seqmod_state_t *s = live_state();
    return s ? seqcore_snap_time(s, seq, step, t) : t;
}

int64_t seqmod_pattern_time(uint8_t *seq, int64_t now)
{
    seqmod_state_t *s = live_state();
    return s ? seqcore_pattern_time(s, seq, now) : SEQ_STOCK;
}

int64_t seqmod_launch_time(uint8_t *seq, int64_t now)
{
    seqmod_state_t *s = live_state();
    return s ? seqcore_launch_time(s, seq, now) : SEQ_STOCK;
}

/* ctx: the player's third argument (its engine context; the step's own call gets it next), for seqcore_pgm's message.
   Returns the step to play (low half) and the step the cursor shows (high half: the one whose notes play, under
   Direction; seqmod_play_thunk hands it to the screen). */
int seqmod_step_enter(uint8_t *seq, int idx, int64_t t, int count, uint8_t *ctx)
{
    seqmod_state_t *s = live_state();
    if (!s)
        return (int)((uint32_t)idx & 0xffffu) | (int)((uint32_t)idx << 16);
    return seqcore_step_enter(s, seq, idx, t, count, ctx);
}

/*
 * Ratchets (ratchet.c, bank 2). From seqmod_ratchet_on_thunk, when stock's note player has just played a note and
 * has its note-on time: the note's other hits are booked. frame = the note player's sp.
 */
int seqmod_ratchet_note(uint8_t *seq, uint32_t voice, uint8_t *frame)
{
    seqmod_state_t *s = live_state();
    if (!s)
        return 0;
    if ((s->drum && drum_skip(s, seq, *(const uint16_t *)(frame + 0x32)))   /* batch 7: the event's chan: a drum lane's note */
        || gen_replace(s, master_block(), seq))     /* GEN 1e: a live GEN's sequence (never a Drum one, genlive.c) */
           /* the note was skipped: nothing is booked for it (1 = skip the off) */
        return 1;
    if (seqmod_arp_in(s, seq))                   /* SEQ 0n: the arp holds the note (arp.c) */
        arp_note(s, arp_state(master_block()), seq, voice, frame);
    else
        ratchet_note(s, seq, voice, frame);
    return 0;
}

/* SEQ 0n.1, live keys: from chord.c's Keys note-on / note-off (app task): 1 = the arp takes the key, nothing sent */
int seqmod_arp_keys(int pad, unsigned note, int vel, int a5, int on)
{
    return b2_live() ? arp_keys_note(arp_state(master_block()), (uint32_t)pad, note, vel, a5, on) : 0;
}

/* duck_block, before the engine's control tick: the live arp's notes for the coming block */
void seqmod_arp_live(uint8_t *engine, const uint32_t *bufs)
{
    uint8_t *mem = master_block();               /* no block (as repeat_tick): nothing, not even the buffers read */
    if (mem && engine && bufs && b2_live()) {
        gen_live_scan(arp_state(mem), mem);      /* GEN 1e: is any GEN live (the note player's early-out) */
        arp_live_tick(arp_state(mem), engine, (int)bufs[0xb]);
    }
}

/* SEQ 0n, from seqmod_arp_noteon_thunk (the note player's note-on @0x0805d3ce): 1 = the sequence's arp is on, the
   note is the arp's to play (not sounded here). Bank 2 not live: 0, plain notes. */
int seqmod_arp_on(uint8_t *seq, unsigned chan)
{
    seqmod_state_t *s = live_state();
    return s && (seqmod_arp_in(s, seq) || (s->drum && drum_skip(s, seq, chan))   /* batch 7: a drum lane's note is the lane's */
                 || gen_replace(s, master_block(), seq));                          /* GEN 1e: live GEN replaces the notes */
}

/* From seqmod_ratchet_tick_thunk, at the note player's entry (its own arguments): the hits due in this block play.
   The block's end is worked out as the player does it (sequencer time of clock + a3 + a4, through groove.c). */
int64_t *groove_s2t(int64_t *out, uint8_t *clock, uint32_t lo, int32_t hi);

void seqmod_ratchet_tick(uint8_t *seq, uint8_t *clock, int32_t a3, int32_t a4, uint32_t a5)
{
    seqmod_state_t *s = live_state();
    if (!s)
        return;
    uint8_t *mem = master_block();
    arp_state_t *a = arp_state(mem);              /* SEQ 0n: the arp's steps first, then every hit due (theirs too) */
    /* AUT 1b: the automation player takes its position from this window (TRACE-player-placement.md). The pool's
       pointer answers "does this project automate anything" without a bank 2 call, so a project with none
       costs one load. */
    int autom = mem && b2_live() && *(const volatile uint32_t *)(mem + AUTO_PTR_OFFSET) != 0u;
    if (!autom && !s->hits_used && !s->drum && !(a && (a->used || a->live.replace || a->gen_live)))   /* 0n.3: replace runs in arp_tick too */
        return;
    int64_t now = *(const int64_t *)clock + a3 + a4, limit;
    groove_s2t(&limit, clock, (uint32_t)now, (int32_t)(now >> 32));
    if (autom || s->drum || (a && a->gen_live)) {   /* batch 7 / GEN 1e: the window [start, end) of this segment, in ticks */
        int64_t win[2], from = *(const int64_t *)clock + a3;
        groove_s2t(&win[0], clock, (uint32_t)from, (int32_t)(from >> 32));
        win[1] = limit;
        if (autom)
            auto_sample(mem, seq, win);          /* autoplay.c: only writes the step and the fraction down */
        if (s->drum)
            drum_tick(s, seq, clock, a3, a5, win);
        if (a && a->gen_live)
            gen_tick(s, mem, seq, clock, a3, a5, win);   /* answers no for a Drum sequence */
    }
    arp_tick(s, a, seq, clock, a3, a5, limit);
    if (s->hits_used)
        ratchet_tick(s, seq, clock, a3, a5, limit);
}

/* From seqmod_ratchet_load_thunk, as the project loader adds an event (0x08095cb6, element in r4): a note's
   "ratchet" attribute, 2 .. 8, into its +0x14 (the loader has zeroed it). App task; bank 1, no bank 2 needed. */
typedef const void *(*find_attr_fn)(const void *element, const char *name);
typedef int (*parse_int_fn)(const void *attr, int32_t *out);
#define fw_find_attr ((find_attr_fn)FN(0x0804a4c4))
#define fw_parse_int ((parse_int_fn)FN(0x0804a03c))

void seqmod_ratchet_load(uint8_t *event, const void *element)
{
    if (event[0] != 1 || !element)
        return;
    const void *a = fw_find_attr(element, "ratchet");
    int32_t v = 0;
    if (a && fw_parse_int(a, &v) == 0 && v >= 2)
        *(uint16_t *)(event + 0x14) = (uint16_t)(v > RATCHET_MAX ? RATCHET_MAX : v);
    a = fw_find_attr(element, "repkind");            /* REP's timing and velocity (rep.h) */
    if (a && fw_parse_int(a, &v) == 0 && REP_KIND_OK(v))
        *(uint16_t *)(event + 0x14) |= (uint16_t)((uint32_t)v << 4);
    a = fw_find_attr(element, "mut");                /* MUT (mut.h): the raw halfword */
    if (a && fw_parse_int(a, &v) == 0 && MUT_VALID(v))
        *(uint16_t *)(event + MUT_FIELD) = (uint16_t)v;
}

/* MUT (mut.c): from seqmod_mut_thunk, at the note player's scale snap (bl 0x0806e960 @0x0805d2a4): frame = the
   player's sp (the note's event copy at + 0x30), pitch = what it snaps. Returns the pitch to snap. */
int seqmod_mut_pitch(uint8_t *frame, int pitch, const uint8_t *seq)
{
    return b2_live() ? gen_player_note(master_block(), seq, frame, pitch) : pitch;   /* PIT 3b: + the pad's tuning (genlive.c) */
}

/* Batch 7, Drum in the mode list (drum.h). The list is stock's registration of 0xb7 with a 4th name (patches/seqmod.py).
   The set handler (case 0xb7) reads the cell's old mode at 0x0809febc: drum_mode_thunk comes here with the new value.
   Low word: the old mode, as stock asked; high word: the new one, Drum turned into PADS + the flag. PADS <-> Drum does
   not cross PADS, so the notes stay; KEYS / MIDI clear the flag. */
const char *const drum_mode_names[6] = {(const char *)0x080ce5f0u, (const char *)0x080ce5f8u, (const char *)0x080cafc0u,
                                        "DRUM", "EUCL", "MELO"};      /* stock's PADS, KEYS, MIDI */

/* Euclid Pads (euclidpage.h) keeps at most EUC_MAX_SEQS sequences: a 17th is not entered (the mode stays as it was) */
static int euc_full(const void *self)
{
    int n = 0;
    for (unsigned r = 0; r < 4; r++)
        for (unsigned c = 0; c < 5; c++) {
            const uint8_t *st = (const uint8_t *)0x24020088u + 0x1c00u + r * 0x370u + c * 0xb0u;      /* a sequence's pattern A store: layer 0 */
            n += st != self && fw_setting(st, P_DRUM) >= 2;
        }
    return n >= 16;
}

/* The header mode button's click handler fills stock's list with FUN_080bd398 (0x080c0ca6): stock's fill, then, for this
   list only (its names table is ours) and with bank 2 live, the list laid out again (modelist2.c) */
void mode_list_fit(uint8_t *menu, int n);                /* modelist2.c, bank 2 */
void mode_list_populate(uint8_t *menu, const char *const *names, int n)
{
    ((void (*)(uint8_t *, const char *const *, int))(0x080bd398u | 1u))(menu, names, n);
    if (names == drum_mode_names && b2_live())
        mode_list_fit(menu, n);
}

uint64_t drum_mode_set(void *store, int param, int value)
{
    int old = fw_setting(store, param), was = fw_setting(store, P_DRUM);
    int flag = value >= MODE_DRUM ? value - MODE_DRUM + 1 : 0;       /* 1 Drum, 2 Euclid Pads, 3 melodic Euclid */
    if (flag >= 2 && was < 2 && euc_full(store)) {
        value = old;                                     /* refused: as it was */
        flag = was;
    }
    fw_store_set(store, P_DRUM, flag);
    return (uint64_t)(uint32_t)(value >= MODE_DRUM ? value == MODE_EUCMEL : value) << 32 | (uint32_t)old;
}

/* The piano roll header's mode button and its list (bl @0x0809986c): the mode to show. With bank 2 not
   live a Drum sequence reads DRUM over the stock Pads roll, and plays as Pads. */
int drum_mode_get(const void *store, int param)
{
    int mode = fw_setting(store, param);
    int flag = fw_setting(store, P_DRUM);
    return flag && mode == (flag == 3) ? MODE_DRUM - 1 + flag : mode;       /* melodic Euclid sits on KEYS, the others on PADS */
}

/* Engine task, from seqmod_msg_thunk: a param message stock's sequence object does not handle. where = the pattern
   slot the loop found for it (low byte) | the message's layer << 8. */
void seqmod_msg(uint8_t *seq, unsigned param, int value, unsigned where)
{
    if (param == P_HOLD) {                               /* 0g: Double / Half / Random held on the SEQS page */
        volatile struct seqmod_state *s = state();
        int i = seqmod_lane_in(s, seq, value != 0);
        if (i < 0)
            return;
        unsigned old = s->last[i].hold, now = (unsigned)value & HOLD_ALL;
        s->last[i].hold = (uint8_t)now;
        if ((old & (HOLD_X2 | HOLD_HALF)) != (now & (HOLD_X2 | HOLD_HALF)) && !(now & (HOLD_X2 | HOLD_HALF)))
            s->last[i].rephase = 1;                      /* back to its own speed: in phase again at the next step */
        return;
    }
    if (param == P_DRUM) {                               /* batch 7: Drum mode on or off (pattern A's store only) */
        int i = where >> 8 ? -1 : seqmod_lane_in(state(), seq, value != 0);
        if (i < 0)
            return;
        state()->last[i].drum = value >= 1 && value <= 3 ? (uint8_t)value : 0;   /* 1 = Drum, 2 = Euclid Pads, 3 = melodic (drum.c: drum_mode) */
        uint8_t any = 0;
        for (i = 0; i < LANES; i++)
            any |= state()->last[i].drum;
        state()->drum = any;
        return;
    }
    int a = arp_index(param);
    if (a >= 0) {                                        /* SEQ 0n: the arp's, per sequence (pattern A's store) */
        int i = where >> 8 ? -1 : seqmod_lane_in(state(), seq, 1);
        if (i >= 0)
            state()->last[i].arp[a] = (uint8_t)(value >= 0 && value <= arp_max[a] ? value : arp_def[a]);
        return;
    }
    if (param == P_LAUNCH || param == P_REALIGN) {
        if (where >> 8)
            return;                                      /* the Seq tab's: pattern A's store (B - D carry defaults) */
        int max = param == P_LAUNCH ? LAUNCH_MODES : REALIGNS;
        int i = seqmod_lane_in(state(), seq, value != 0);
        if (i < 0)
            return;
        uint8_t v = value >= 0 && value < max ? (uint8_t)value : 0;
        if (param == P_LAUNCH)
            state()->last[i].mode = v;
        else
            state()->last[i].realign = v;
        return;
    }
    if (param == P_RATIO_N || param == P_RATIO_D || param == P_PGM || param == P_BANK || param == P_DIR)
        seqmod_set(seq, where & 0xffu, param, value);
}

/* App task, from seqmod_layer_thunk, in the set handler's sequence branch before it stores `value` in a layer and
   sends it to the engine. Returns the layer (low word: Launch / Realign -> 0, else stock's 0xc0, the pattern being
   edited; the Mode Matrix's settings -> the pattern the matrix shows, SEQ 0k) and the value to store (high word: Step
   Count snapped). A ratio change re-snaps that pattern's Step Count. */
unsigned sp_pattern(void);                            /* seqpage.c */

static unsigned unit_of(const uint8_t *store)
{
    return seqmod_unit(clamp16(fw_setting(store, P_RATIO_N)), clamp16(fw_setting(store, P_RATIO_D)));
}

uint64_t seqmod_ui_set(uint8_t *store0, unsigned param, int value, const uint8_t *ref)
{
    if (param == P_LAUNCH || param == P_REALIGN || arp_index(param) >= 0)
        return (uint64_t)(uint32_t)value << 32;          /* one per sequence, like Duty Cycle: pattern A's store */
    if (param == P_ROLE || param == P_MSEQ || param == P_MPAT || param == P_CIRCLE)
        return (uint64_t)(uint32_t)value << 32 | sp_pattern();   /* only the matrix edits them: its pattern's store */
    unsigned layer = (unsigned)fw_setting(store0, P_LAYER), k = layer & 0xffu;
    uint8_t *store = store0 + (k < LAYERS ? k : 0) * LAYER_SIZE;
    if (param == P_RATIO_N || param == P_RATIO_D) {
        fw_store_set(store0, P_RFMT, 1);                 /* per pattern from now on: no migration on the next load */
        unsigned n = clamp16(param == P_RATIO_N ? value : fw_setting(store, P_RATIO_N));
        unsigned d = clamp16(param == P_RATIO_D ? value : fw_setting(store, P_RATIO_D));
        int c = fw_setting(store, P_STEP_COUNT), sn = seqmod_snap(seqmod_unit(n, d), c, c);
        if (c > 0 && sn != c && k < LAYERS) {
            uint16_t a = *(const uint16_t *)(ref + 4);
            uint32_t cell = ((a >> 8) & 0x1fu) << 16 | ((a >> 4) & 0xfu) << 8 | (a & 0xfu);   /* as the handler builds it */
            fw_store_set(store, P_STEP_COUNT, sn);
            fw_send(ENGINE, cell, P_STEP_COUNT, sn, 0, k);
        }
    } else if (param == P_STEP_COUNT && k < LAYERS) {
        value = seqmod_snap(unit_of(store), value, fw_setting(store, P_STEP_COUNT));
    }
    return (uint64_t)(uint32_t)value << 32 | layer;
}

/*
 * A project loaded (stock's upload of every cell to the engine, FUN_0809cb4c, is about to start: seqmod_load_thunk at
 * 0x0809cc84). A sequence cell from before 0c.6 has its ratio on pattern A only (and B - D at 1:1, which it never
 * used): copy A's to B - D, as it played, and mark the cell. Runs before the upload, so the engine gets the copies.
 * Sequence cells: app + 0x1c00 + row x 0x370 + col x 0xb0, the four pattern stores 0x2c apart (FUN_08097ce8).
 */
#define APP           ((uint8_t *)0x24020088u)
#define SEQ_CELLS     0x1c00u

/* GEN (gen.c, bank 2): the cell loader's wrap (seqmod_gen_load_thunk) hands each loaded sequence and its <cell>. */
void seqmod_gen_load(const void *seq, const void *element)
{
    if (b2_live())
        gen_load(master_block(), seq, element);
}

void seqmod_gen_save(void *prn, const void *seq)      /* savexml.c, after a cell's </sequence> */
{
    if (b2_live())
        gen_save(master_block(), prn, seq);
}


void seqmod_migrate(void)
{
    for (unsigned r = 0; r < 4; r++)
        for (unsigned c = 0; c < 5; c++) {
            uint8_t *s0 = APP + SEQ_CELLS + r * 0x370u + c * 0xb0u;
            if (fw_setting(s0, P_RFMT))
                continue;
            int n = fw_setting(s0, P_RATIO_N), d = fw_setting(s0, P_RATIO_D);
            if (n >= 1 && d >= 1 && (n != 1 || d != 1))
                for (unsigned k = 1; k < LAYERS; k++) {
                    fw_store_set(s0 + k * LAYER_SIZE, P_RATIO_N, n);
                    fw_store_set(s0 + k * LAYER_SIZE, P_RATIO_D, d);
                }
            fw_store_set(s0, P_RFMT, 1);
        }
}
