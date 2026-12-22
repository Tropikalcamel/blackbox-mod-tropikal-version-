/* LFO 2 / 3: state shared by lfo.c (bank 1: settings, routing, UI) and lfo2.c (bank 2: the per-block tick, 3.5.q). */
#pragma once
#include <stdint.h>

enum { W_SAW, W_REVSAW, W_TRI, W_TRIP, W_SINE, W_SINEP, W_SQUARE, W_SQRP, W_RANDOM, W_EXPDN, W_EXPUP, W_DRIFT, WAVES };
enum { T_FREE, T_RETRIG, T_ONCE };
#define RATES 24
#define RATES_TOTAL 28

struct lfo {
    uint32_t pad0;               /* a source is read at pointer + 4 */
    float value;
    uint32_t phase;
    float from, to;              /* Random / Drift: this cycle's value and the next */
    uint8_t wave, rate, trig, done;
    uint32_t offset;             /* as phase */
};
struct lfo_state {
    uint32_t magic;
    float bpm;
    uint32_t active;             /* bit pad * 2 + k: something is routed from it */
    uint32_t rng, scan, last;
    struct lfo l[16][2];
    struct route {
        uint16_t target;
        uint8_t slot, src;       /* src 5 / 6 = routed from LFO 2 / 3, 0 = a free record */
    } routes[16][8];             /* lfo_route: the pad's slots routed from an LFO */
    uint16_t full;               /* bit pad: more routes than records, its flags no longer clear */
};
_Static_assert(sizeof(struct lfo_state) <= 0x1000, "master.c gives the LFOs 0x1000 bytes");
#include "gen.h"
_Static_assert(sizeof(struct lfo_state) <= 0x1000 - GEN2_BYTES - 0x100, "GEN patterns B-D take the tail of the LFO block (gen.h), the drum lanes (drum.h) the 0x100 below them");
#define LFO_MAGIC 0x4c464f73u    /* "LFOs" (3.5.m: slots added; was "LFO2") */
#define DUCK_TRIGS (*(volatile uint16_t *)(0x2405ff70u + 14))   /* duck_state's spare bytes: a bit per pad, set at voice start */
