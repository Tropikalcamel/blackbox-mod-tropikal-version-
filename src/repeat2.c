/*
 * Note repeat, the audio half (SEQ 0j, for room in bank 1: repeat_tick was 1,118 bytes of the cave). See repeat.c for
 * what it does. BANK 2: runs only from repeat_tick's stand-in in repeat.c, behind b2_live(), handed the state block.
 * The cave's groove_t2s / groove_s2t come in as pointers (test_bank2: no branch in bank 2 lands in the cave).
 */
#include <stdint.h>
#include "repeat.h"

#define FN(addr) ((addr) | 1u)
typedef void (*inbox_fn)(uint8_t *engine, const void *msg);
typedef void (*raw2s_fn)(int64_t *out, uint8_t *clk, const int64_t *ticks);
#define fw_inbox     ((inbox_fn)FN(0x080518dc))
#define fw_raw2s     ((raw2s_fn)FN(0x0804d798))
typedef int64_t *(*s2t_fn)(int64_t *out, uint8_t *clock, uint32_t lo, int32_t hi);   /* groove.c (cave): handed in, */
typedef int64_t *(*t2s_fn)(int64_t *out, uint8_t *clock, const int64_t *ticks);       /* bank 2 never branches to the cave */

#define APP          ((const uint8_t *)0x24020088u)
#define APP_SCREEN   0x8ca4                  /* current screen: 2 = Pads */
#define SCREEN_PADS  2
#define CLOCK_BPM    0x18
#define CLOCK_PLAYING 0x38
#define CLOCK_SYNC   0x2c68
static const uint16_t div_ticks[DIVS] = {960, 480, 320, 240, 160, 120, 80};

struct note_msg {
    uint8_t cmd, _r[3];
    uint32_t offset, pad, note, vel;
    uint16_t on, a5;
};

static void send(uint8_t *engine, uint8_t cmd, uint32_t pad, int64_t at, int64_t s0, int n)
{
    int64_t off = at - s0;
    struct note_msg m = {cmd, {0, 0, 0}, (uint32_t)(off < 0 ? 0 : off >= n ? n - 1 : off), pad, 0, 0, 1, 0};
    fw_inbox(engine, &m);
}

static int64_t sample_of(t2s_fn groove_t2s, uint8_t *clock, int64_t tick, int triplet)
{
    int64_t s = 0;
    if (triplet)
        fw_raw2s(&s, clock + 8, &tick);
    else
        groove_t2s(&s, clock, &tick);
    return s;
}

static int64_t straight(s2t_fn groove_s2t, uint8_t *clock, int64_t sample)
{
    int64_t t = 0;
    groove_s2t(&t, clock, (uint32_t)sample, (int32_t)(sample >> 32));
    return t;
}

/* duck_block, before the engine's control tick. engine = the engine (its +0 is the sample clock), bufs[0xb] = frames */
void repeat2_tick(volatile struct rpt_state *s, uint8_t *engine, const uint32_t *bufs, s2t_fn groove_s2t, t2s_fn groove_t2s)
{
    if (!s || !engine || !bufs)
        return;
    uint16_t want = s->hold && APP[APP_SCREEN] == SCREEN_PADS ? s->held : 0;
    if (!want && !s->live && !s->off_pending)
        return;
    int n = (int)bufs[0xb];
    if (n <= 0 || n > 1024)
        return;
    int64_t s0 = *(const int64_t *)engine + n, s1 = s0 + n;      /* the block about to be rendered */
    float bpm = *(const float *)(engine + CLOCK_BPM);
    if (!(bpm > 10.0f && bpm < 1000.0f))
        bpm = 120.0f;
    unsigned d = s->div < DIVS ? s->div : DIV_DEFAULT;
    int64_t div = div_ticks[d];
    int triplet = d == 2 || d == 4 || d == 6;
    int playing = engine[CLOCK_PLAYING] != 0 && engine[CLOCK_SYNC] == 0;
    int64_t period = (int32_t)(2880000.0f / bpm * (float)div / 960.0f);   /* samples: 60 s x 48 kHz per beat;
                                                                              32-bit maths (no libgcc here) */
    if (period < 16)
        period = 16;

    for (int i = 0; i < 16; i++) {           /* this block's note-offs first */
        uint16_t bit = (uint16_t)(1u << i);
        if ((s->off_pending & bit) && s->off_at[i] < s1) {
            send(engine, 0x43, s->pad_id[i], s->off_at[i], s0, n);
            s->off_pending = (uint16_t)(s->off_pending & ~bit);
        }
    }
    for (int i = 0; i < 16; i++) {
        uint16_t bit = (uint16_t)(1u << i);
        if (!(want & bit)) {
            s->live = (uint16_t)(s->live & ~bit);   /* let go: its last note-off is already pending */
            continue;
        }
        uint32_t pad = s->pad_id[i];
        if (!(s->live & bit) || s->clocked[i] != (uint8_t)playing) {
            int first = !(s->live & bit);
            s->live = (uint16_t)(s->live | bit);
            s->clocked[i] = (uint8_t)playing;
            if (playing) {
                int64_t t0 = straight(groove_s2t, engine, s0);
                int32_t phase = (int32_t)t0 % (int32_t)div;          /* ticks stay inside int32 for ~150 h */
                if (phase < 0)
                    phase += (int32_t)div;
                s->next[i] = t0 - phase + div;
                if (first && (phase == 0 || phase * 4 <= div)) {
                    send(engine, 0x42, pad, s0, s0, n);              /* just after a grid point: now */
                    s->off_at[i] = s0 + period / 2;
                    s->off_pending = (uint16_t)(s->off_pending | bit);
                }
            } else {
                s->next[i] = s0;                                    /* stopped: now, then every period */
            }
        }
        if (playing) {
            for (int k = 0; k < 8; k++) {
                int64_t at = sample_of(groove_t2s, engine, s->next[i], triplet);   /* due by its own SAMPLE: a triplet on the
                                                                          raw map and a swung 16th both land right */
                if (at >= s1)
                    break;
                if (s->off_pending & bit)                           /* the last one's off first */
                    send(engine, 0x43, pad, at, s0, n);
                send(engine, 0x42, pad, at, s0, n);
                s->off_at[i] = at + period / 2;
                s->off_pending = (uint16_t)(s->off_pending | bit);
                s->next[i] += div;
            }
        } else {
            for (int k = 0; k < 8 && s->next[i] < s1; k++) {
                int64_t at = s->next[i];
                if (s->off_pending & bit)
                    send(engine, 0x43, pad, at, s0, n);
                send(engine, 0x42, pad, at, s0, n);
                s->off_at[i] = at + period / 2;
                s->off_pending = (uint16_t)(s->off_pending | bit);
                s->next[i] += period;
            }
        }
    }
}

