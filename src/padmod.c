/*
 * Pad parameter modulation popup — Bank 1 half.
 * Thin stand-ins guarded by b2_live(); all logic lives in Bank 2 (padmod2.c).
 */
#include "padmod.h"
int b2_live(void);

#define FN(a) ((a) | 1u)
typedef int (*msg_fn)(uint8_t *view, const uint16_t *msg);

#define fw_pad_msg  ((msg_fn)FN(0x080b9404u))
#define fw_pad_note ((msg_fn)FN(0x080b91ccu))

uint8_t *master_block(void);

static __attribute__((noinline)) uint8_t *pm_mem(void)
{
    return b2_live() ? master_block() : 0;
}

int padmod_key(unsigned key)
{
    uint8_t *mem = pm_mem();
    return mem ? padmod2_key(mem, key) : 0;
}

void padmod_tick(uint8_t *view)
{
    uint8_t *mem = pm_mem();
    if (mem)
        padmod2_tick(mem, view);
}

int env2_ui_msg(uint8_t *view, const uint16_t *msg);

int padmod_msg(uint8_t *view, const uint16_t *msg)
{
    uint8_t *mem = pm_mem();
    if (mem) {
        int r = padmod2_msg(mem, view, msg);
        if (r != PM_STOCK)
            return r;
    }
    return env2_ui_msg(view, msg);
}

int padmod_note(uint8_t *view, const uint16_t *msg)
{
    uint8_t *mem = pm_mem();
    if (mem && padmod2_note(mem, view, msg) != PM_STOCK)
        return 0;
    return fw_pad_note(view, msg);
}
