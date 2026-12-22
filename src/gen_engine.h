/* GEN rhythm engine, port of emulator v28 (int-only) + v51's Call & Answer coupling. Pure logic, no hooks. */
#ifndef GEN_ENGINE_H
#define GEN_ENGINE_H
#include <stdint.h>
#define GEN_MAX_STEPS 64
#define GEN_MAX_CELLS 64   /* was 16: meter 2/4 at length 64 needs 32 */
enum { GEN_CPL_INTERLOCK, GEN_CPL_INDEPENDENT, GEN_CPL_GHOST_REPLY,
       GEN_CPL_GAP_FILL, GEN_CPL_UNISON_CADENCE, GEN_CPL_CADENCE, GEN_CPL_CALL_ANSWER, GEN_CPL_COUNT };

struct gen_lane_p { uint16_t density, spread; int16_t rotation; uint16_t perf; uint32_t seed; };
/* perf = Drive (Dum) or Life (Tak), 0..1000 */

struct gen_params {
    struct gen_lane_p dum, tak;
    uint16_t grid, clap_macro;
    uint8_t coupling, dyn, meter, grouping, length, _pad[3];
};

struct gen_lane_o {
    uint8_t weight[GEN_MAX_STEPS], hits[GEN_MAX_STEPS], orn[GEN_MAX_STEPS],
            gate[GEN_MAX_STEPS], prob[GEN_MAX_STEPS], ratchet[GEN_MAX_STEPS];
};
struct gen_out {
    struct gen_lane_o dum, tak;
    uint8_t clap[GEN_MAX_STEPS];
    uint8_t clap_prob[GEN_MAX_STEPS];  /* v51: Call & Answer only, else 100 */
    int16_t cells[GEN_MAX_CELLS]; uint8_t ncells;
};

uint32_t gen_xor32(uint32_t s);
int gen_group_cells(uint8_t meter, int grp, uint8_t *c);   /* up to 7 cells */
void gen_eval(const struct gen_params *p, uint32_t bar_count, struct gen_out *o);
#endif
