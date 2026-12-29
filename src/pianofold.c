/*
 * Piano roll Fold: Bank 1 stand-ins. Body lives in pianofold2.c (Bank 2).
 * Original 1010music Blackbox, firmware 3.1.9.
 */
#include "b2.h"
#include "scales.h"
#include <stdint.h>

#define FN(addr) ((addr) | 1u)

typedef void (*roll_int_fn)(uint8_t *roll, int a);
typedef void (*tick_fn)(uint8_t *roll, uint8_t *dirty);
typedef void (*follow_fn)(uint8_t *roll, int step, int pitch);
typedef void (*view_fn)(uint8_t *view);
typedef void (*menu_add_fn)(uint8_t *menu, const char *label, int id, int style);
typedef int (*msg_fn)(uint8_t *view, const uint16_t *msg);
typedef const uint8_t *(*scale_entry_fn)(unsigned id);

#define fw_fold_off   ((roll_int_fn)FN(0x080bba40))
#define fw_tick       ((tick_fn)FN(0x080bd048))
#define fw_follow     ((follow_fn)FN(0x080bbb50))
#define fw_refresh    ((view_fn)FN(0x080bfeec))
#define fw_pitch      ((roll_int_fn)FN(0x080bbbc4))
#define fw_menu_add   ((menu_add_fn)FN(0x080bd5b8))
#define fw_view_msg   ((msg_fn)FN(0x080c0a40))

void ps_tick(uint8_t *roll);                    /* pianostrip.c */
int ps_msg(uint8_t *view, const uint16_t *msg);

void pf_build_b2(uint8_t *roll, scale_entry_fn get_entry);
uint8_t *master_block(void);                    /* master.c */
void pf_set_b2(uint8_t *mem, uint8_t *roll, int mode);
void pf_tap_b2(uint8_t *mem, uint8_t *roll);
void pf_tick_b2(uint8_t *roll, uint8_t *dirty);
void pf_follow_b2(uint8_t *roll, int step, int pitch, scale_entry_fn get_entry);
void pf_refresh_b2(uint8_t *mem, uint8_t *view);
void pf_pitch_b2(uint8_t *roll, int counts);
void pf_menu_add_b2(uint8_t *menu, const char *label, int id, int style);
int pf_view_msg_b2(uint8_t *mem, uint8_t *view, const uint16_t *msg);

void pf_build(uint8_t *roll)
{
    if (b2_live())
        pf_build_b2(roll, scale_entry);
}

void pf_set(uint8_t *roll, int mode)
{
    if (b2_live())
        pf_set_b2(master_block(), roll, mode);
    else if (!mode)
        fw_fold_off(roll, 0);
}

void pf_tap(uint8_t *roll)
{
    if (b2_live())
        pf_tap_b2(master_block(), roll);
    else
        fw_fold_off(roll, 0);
}

void pf_tick(uint8_t *roll, uint8_t *dirty)
{
    ps_tick(roll);
    if (b2_live())
        pf_tick_b2(roll, dirty);
    else
        fw_tick(roll, dirty);
}

void pf_follow(uint8_t *roll, int step, int pitch)
{
    if (b2_live())
        pf_follow_b2(roll, step, pitch, scale_entry);
    else
        fw_follow(roll, step, pitch);
}

void pf_refresh(uint8_t *view)
{
    if (b2_live())
        pf_refresh_b2(master_block(), view);
    else
        fw_refresh(view);
}

void pf_pitch(uint8_t *roll, int counts)
{
    if (b2_live())
        pf_pitch_b2(roll, counts);
    else
        fw_pitch(roll, counts);
}

void pf_menu_add(uint8_t *menu, const char *label, int id, int style)
{
    if (b2_live())
        pf_menu_add_b2(menu, label, id, style);
    else
        fw_menu_add(menu, label, id, style);
}

int pf_view_msg(uint8_t *view, const uint16_t *msg)
{
    if (ps_msg(view, msg))
        return 0;
    if (b2_live())
        return pf_view_msg_b2(master_block(), view, msg);
    return fw_view_msg(view, msg);
}
