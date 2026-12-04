/*
 * MEM_DIAG (diagnostic only, never a release): how close the SDRAM pool comes to running out, for the restart loop
 * that project "06 DISCOKIT" sets off on the mod (2026-12-03) and not on stock.
 *
 * The firmware's one pool runs 0xc0000000 .. 0xc4000000: permanent buffers bump up from the bottom (FUN_0804436c,
 * pointer 0x2400008c), the heap that holds samples grows down from the top (pointer 0x24000088). When a request does
 * not fit, the firmware spins (b . at 0x0808a37c) and the window watchdog resets the unit ~10 s later. The mod's
 * permanent blocks take ~1 MB that stock leaves free.
 *
 * memdiag_tick (every audio block, from comp.c) keeps the lowest free span seen since boot in backup SRAM, which a
 * reset does not clear; the first tick of a new boot (fault.c's boot count moved on) moves it to "last boot".
 * fault.c's watchdog handler cleans all of backup SRAM out of the data cache before the reset, so the figure from a
 * boot that ended in the watchdog survives; this file also cleans its own line each time the figure drops.
 *
 * Tools (cpu.c's cpu_tools -> mem_labels), all figures in KB:
 *   middle label  "F<now> m<lowest>"     free now, lowest since this boot
 *   right label   "p<lowest> <why>"      the last boot's lowest, and how it ended:
 *                 W<pc> watchdog (its PC: 808a37c = out of memory), F<pc> fault, R a plain reset or power-on
 * Bank 2: called only when b2_live().
 */
#include <stdint.h>
#ifdef MEM_DIAG                                      /* build.sh compiles every C file in src: nothing here otherwise */

#define FN(a) ((a) | 1u)
typedef int (*snprintf_fn)(char *buf, unsigned n, const char *fmt, ...);
#define fw_snprintf ((snprintf_fn)FN(0x080c89f4))
typedef void (*label_fn)(uint8_t *label, const char *text);
#define fw_label_set ((label_fn)FN(0x080a3dec))
#define LABEL_SIZE 0xa0

#define POOL_LOW   (*(volatile uint32_t *)0x2400008cu)
#define POOL_HIGH  (*(volatile uint32_t *)0x24000088u)
#define FAULT_REC  ((volatile uint32_t *)0x38800f78u)    /* fault.c */
#define FAULT_MAGIC 0x31544c46u
#define WDG_REC    ((volatile uint32_t *)0x38800fb8u)
#define WDG_MAGIC  0x31474457u
#define BOOT_REC   ((volatile uint32_t *)0x38800fd8u)    /* [1] RCC_RSR at boot, [2] boot count */
#define MEMD       ((volatile uint32_t *)0x38800ff0u)    /* 4 free words after fault.c's SP watermark (0x38800fe8, 2) */
#define MEMD_MAGIC 0x314d454du                           /* "MEM1" */
#define DCCMVAC    (*(volatile uint32_t *)0xe000ef68u)

static uint32_t free_now(void)
{
    uint32_t lo = POOL_LOW, hi = POOL_HIGH;
    return hi > lo && lo >= 0xc0000000u && hi <= 0xc4000000u ? hi - lo : 0;
}

void memdiag_tick(void)
{
    uint32_t f = free_now(), boots = BOOT_REC[2];
    if (!f)
        return;
    if (MEMD[0] != MEMD_MAGIC) {
        MEMD[1] = f;
        MEMD[2] = 0xffffffffu;   /* no last boot yet */
        MEMD[3] = boots;
        MEMD[0] = MEMD_MAGIC;
    } else if (MEMD[3] != boots) {
        MEMD[2] = MEMD[1];
        MEMD[1] = f;
        MEMD[3] = boots;
    } else if (f < MEMD[1]) {
        MEMD[1] = f;
    } else {
        return;
    }
    DCCMVAC = 0x38800fe0u;       /* the 32-byte line holding MEMD */
    __asm volatile("dsb");
}

void mem_labels(uint8_t *space_label)
{
    char buf[24];
    uint32_t rsr = BOOT_REC[1];
    fw_snprintf(buf, sizeof buf, "F%u m%u", (unsigned)(free_now() >> 10),
                (unsigned)(MEMD[0] == MEMD_MAGIC ? MEMD[1] >> 10 : 0));
    fw_label_set(space_label - LABEL_SIZE, buf);
    char why[12];
    if ((rsr & (1u << 28)) && WDG_REC[0] == WDG_MAGIC)
        fw_snprintf(why, sizeof why, "W%x", (unsigned)WDG_REC[1]);
    else if ((rsr & (1u << 24)) && FAULT_REC[0] == FAULT_MAGIC)
        fw_snprintf(why, sizeof why, "F%x", (unsigned)FAULT_REC[1]);
    else
        why[0] = 'R', why[1] = 0;
    uint32_t last = MEMD[0] == MEMD_MAGIC ? MEMD[2] : 0xffffffffu;
    if (last == 0xffffffffu)
        fw_snprintf(buf, sizeof buf, "p- %s", why);
    else
        fw_snprintf(buf, sizeof buf, "p%u %s", (unsigned)(last >> 10), why);
    fw_label_set(space_label, buf);
}
#endif
