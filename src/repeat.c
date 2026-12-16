/*
 * Note repeat on the Pads screen. Original 1010music Blackbox, firmware 3.1.9.
 *
 * Asked for (2026-10-19): hold a control + hold pads = each pad retriggers on the beat at a chosen division, like an
 * MPC's Note Repeat, on the Swing / Groove grid, and recorded when a sequence records. Map: research/NOTE_REPEAT_RE.md.
 *
 * Controls (solo.c): the Pads column's third position (MUTE / SOLO / blank / blank) now reads MUTE / SOLO / RPT / 1/16.
 * Hold RPT and hold pads: they repeat. Tap the fourth button: the division steps 1/4, 1/8, 1/8T, 1/16, 1/16T, 1/32,
 * 1/32T. Velocity = the VEL slider (a repeat carries velocity 0, which the controller replaces with the slider's
 * value, as for a tap). Toggle pads (Launch Mode 2) are not repeated: they would play every other hit.
 *
 * Paths:
 *  - Screen task. The app's pad-down note-on (bl FUN_0804c61c @0x080a0a44) and pad-up note-off (bl FUN_0804c5d4
 *    @0x080a1a72) come here first. With RPT held, a pad's own note-on is NOT sent: the scheduler owns that pad until
 *    it is let go (its note-off is dropped too; the scheduler sends its own). The rest of the tap (select, light)
 *    is stock's.
 *  - Audio task, from duck_block before the engine's control tick (so before stock advances the clock and drains the
 *    inbox): repeat_tick puts each due repeat into the controller inbox with FUN_080518dc(engine, msg) - cmd 0x42 at a
 *    SAMPLE OFFSET in the coming block, +0x14 = 1, as stock's own CV path does - and its note-off (0x43) half a
 *    division later. The router plays the pad, records it and lights it, exactly as for a tap. (Never the app->engine
 *    ring from here: it sleeps while full and only this task empties it.)
 *    The coming block starts at clock + N (the player computes offsets after the advance: SWING_RE.md, FUN_080696d8
 *    adds the block before anything plays). Grid: straight ticks (960 a quarter); a repeat's sample =
 *    groove_t2s(next) (triplets on the raw map: an MPC does not swing them), due when that sample is in the block.
 *    Transport stopped: a free grid in samples from the press at the tempo.
 *  - Recording: the recorder stamps a note with the block start's RAW tick (bl FUN_08069c38 @0x0805c936), so a note
 *    that sounded swung was stored as if straight and swung again on playback. repeat_rec_tick returns the block
 *    start's STRAIGHT tick through the Groove instead (picked in testing: "straight grid"); with Swing 50 % and Groove Stock
 *    that is bit for bit stock's. This covers taps as well as repeats. External clock (+0x2c68 set): stock's.
 * First hit: at once if the press lands within a quarter of a division after a grid point (or the transport is
 * stopped), else on the next grid point.
 * State: in the permanent block (dyn.h REPEAT_OFFSET, 0x800; until 0m.3 the insert bank's spare tail).
 * CPU (estimate): idle ~10 instructions a block; a held pad ~2 map calls + a message per block (~0.02 %); each repeat
 * costs what a tap on that pad costs.
 */
#include <stdint.h>
#include "repeat.h"

#define FN(addr) ((addr) | 1u)

typedef void (*note_fn)(void *app, uint32_t pad, int note, int vel, int a5);
typedef void (*inbox_fn)(uint8_t *engine, const void *msg);
typedef void (*raw2s_fn)(int64_t *out, uint8_t *clk, const int64_t *ticks);
typedef int (*setting_fn)(const void *store, unsigned param);
#define fw_note_on   ((note_fn)FN(0x0804c61c))
#define fw_note_off  ((note_fn)FN(0x0804c5d4))
#define fw_inbox     ((inbox_fn)FN(0x080518dc))
#define fw_raw2s     ((raw2s_fn)FN(0x0804d798))
#define fw_setting   ((setting_fn)FN(0x08093e9c))
int64_t *groove_s2t(int64_t *out, uint8_t *clock, uint32_t lo, int32_t hi);   /* groove.c */
int64_t *groove_t2s(int64_t *out, uint8_t *clock, const int64_t *ticks);
int b2_live(void);                                                             /* cpu.c */
uint8_t *master_block(void);                                                   /* master.c */

#define APP          ((const uint8_t *)0x24020088u)
#define APP_SCREEN   0x8ca4                  /* current screen: 2 = Pads */
#define SCREEN_PADS  2
#define APP_PADS     (0x24020088u + 0x1840u)  /* pad stores: + row * 0xf0 + col * 0x30 */
#define P_LAUNCH     0x93                    /* Launch Mode: Trigger, Gate, Toggle */
#define LAUNCH_TOGGLE 2
#define CLOCK_BPM    0x18
#define CLOCK_PLAYING 0x38
#define CLOCK_SYNC   0x2c68                  /* external clock state (FUN_080696d8: param_1[0xb1a]) */
#define CLOCK_RAW    0x30

static const char *const div_names[DIVS] = {"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32", "1/32T"};


static volatile struct rpt_state *state(void)
{
    uint8_t *mem = master_block();
    if (!mem)
        return 0;
    volatile struct rpt_state *s = (volatile struct rpt_state *)(mem + REPEAT_OFFSET);
    if (s->magic != MAGIC) {                  /* the SDRAM keeps whatever an older build left: garbage, not ours */
        s->hold = 0;
        s->div = DIV_DEFAULT;
        s->held = 0;
        s->live = 0;
        s->off_pending = 0;
        s->magic = MAGIC;
    }
    return s;
}

static int pad_index(uint32_t pad)
{
    unsigned row = (pad >> 8) & 0xf, col = pad & 0xf;
    return row <= 3 && col <= 3 ? (int)(row * 4 + col) : -1;
}

/* ---- screen task ---- */

/* Replaces the app's pad-down note-on (bl @0x080a0a44). */
void repeat_pad_down(void *app, uint32_t pad, int note, int vel, int a5)
{
    volatile struct rpt_state *s = state();
    int i = pad_index(pad);
    if (s && s->hold && i >= 0) {
        const void *store = (const void *)(APP_PADS + (unsigned)(i >> 2) * 0xf0u + (unsigned)(i & 3) * 0x30u);
        if (fw_setting(store, P_LAUNCH) != LAUNCH_TOGGLE) {
            s->pad_id[i] = pad;
            s->held = (uint16_t)(s->held | (1u << i));
            return;                           /* the scheduler plays it, on the grid */
        }
    }
    fw_note_on(app, pad, note, vel, a5);
}

/* Replaces the app's pad-up note-off (bl @0x080a1a72). */
void repeat_pad_up(void *app, uint32_t pad, int note, int vel, int a5)
{
    volatile struct rpt_state *s = state();
    int i = pad_index(pad);
    if (s && i >= 0 && (s->held >> i) & 1) {
        s->held = (uint16_t)(s->held & ~(1u << i));
        return;                               /* the scheduler sends this pad's last note-off itself */
    }
    fw_note_off(app, pad, note, vel, a5);
}

/* solo.c: RPT pressed (1) / released (0), the division button, its label */
void repeat_hold(int on)
{
    volatile struct rpt_state *s = state();
    if (s)
        s->hold = (uint8_t)(on != 0);
}

void repeat_next_div(void)
{
    volatile struct rpt_state *s = state();
    if (s)
        s->div = (uint8_t)(s->div + 1u < DIVS ? s->div + 1u : 0u);
}

const char *repeat_div_name(void)
{
    volatile struct rpt_state *s = state();
    return div_names[s && s->div < DIVS ? s->div : DIV_DEFAULT];
}

int repeat_held(void)
{
    volatile struct rpt_state *s = state();
    return s && s->hold;
}

/* ---- audio task ---- */

/* duck_block, before the engine's control tick. engine = the engine (its +0 is the sample clock), bufs[0xb] = frames.
   SEQ 0j: the body is repeat2.c's, in bank 2 (for room in bank 1); this is its stand-in. Without bank 2 note repeat
   does nothing (the pads still sound). state() stays here: it initialises the block, and the bank 2 half gets it. */
void repeat2_tick(volatile struct rpt_state *s, uint8_t *engine, const uint32_t *bufs,
                  int64_t *(*s2t)(int64_t *, uint8_t *, uint32_t, int32_t), int64_t *(*t2s)(int64_t *, uint8_t *, const int64_t *));   /* repeat2.c */
void repeat_tick(uint8_t *engine, const uint32_t *bufs)
{
    if (!b2_live())
        return;
    volatile struct rpt_state *s = state();
    if (s)
        repeat2_tick(s, engine, bufs, groove_s2t, groove_t2s);
}

/* Replaces the recorder's block tick (bl FUN_08069c38 @0x0805c936): the block start's straight tick, through the
   Groove, so a recorded note plays back on the grid it was heard on. Audio task. */
void repeat_rec_tick(int64_t *out, uint8_t *clock)
{
    if (clock[CLOCK_SYNC]) {
        *out = *(const int64_t *)(clock + CLOCK_RAW);              /* external clock: stock's */
        return;
    }
    int64_t sample = *(const int64_t *)clock;
    groove_s2t(out, clock, (uint32_t)sample, (int32_t)(sample >> 32));
}
