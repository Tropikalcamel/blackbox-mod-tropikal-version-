/* Note repeat's state (repeat.c, bank 1: the screen task) and its audio half (repeat2.c, bank 2). */
#pragma once
#include <stdint.h>

#define REPEAT_OFFSET (0x56800u + 0x3c800u)    /* dyn.h's permanent block (SEQ 0m.4: was insert.c's bank tail) */
#define DIVS 7
#define DIV_DEFAULT 3                         /* 1/16 */
struct rpt_state {
    uint32_t magic;
    uint8_t hold;                             /* RPT is held (screen task) */
    uint8_t div;                              /* index into div_ticks (screen task) */
    uint16_t held;                            /* pads held while RPT was (screen task) */
    uint32_t pad_id[16];                      /* each held pad's engine-form id (screen task) */
    uint16_t live, off_pending;               /* audio task */
    uint8_t clocked[16];                      /* audio: next[] is in ticks (1) or samples (0) */
    int64_t next[16];                         /* audio: the next repeat, straight tick or sample */
    int64_t off_at[16];                       /* audio: the sample of the pending note-off */
};
_Static_assert(sizeof(struct rpt_state) <= 0x800, "the insert bank's tail gives note repeat 0x800");
#define MAGIC 0x52505431u                     /* "RPT1" */
