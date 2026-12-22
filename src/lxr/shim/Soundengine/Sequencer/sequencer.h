/* Minimal sequencer.h shim (Blackbox handles sequencing) */
#ifndef LXR_SHIM_SEQUENCER_H
#define LXR_SHIM_SEQUENCER_H
#include <stdint.h>
#define SEQ_DEFAULT_NOTE 60
static inline uint8_t seq_getBpm(void) { return 120; }
#endif
