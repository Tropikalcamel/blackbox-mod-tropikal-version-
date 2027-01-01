/*
 * The mod's big SDRAM buffers, taken from the sample heap only while needed (SEQ 0m.4). Bank 2: bank 1 calls in
 * only when b2_live(). The layout and the why are in dyn.h.
 *
 * Firmware (3.1.9):
 *  - Heap: FUN_08044404(bytes) takes a block from the top of the pool (it spins at 0x0808a37c if it does not fit,
 *    so we never ask unless it fits with DYN_RESERVE to spare); FUN_08044470(ptr) frees one. Neither takes a lock:
 *    the edge is a plain read-modify-write. So the audio task (it pre-empts every other task, one of which could be
 *    half way through its own allocation) never calls them: it only decides (dyn_tick sets ask), and the GUI task
 *    takes the block (dyn_poll), interrupts off for the few instructions it takes; every free is done the same way. Freeing the lowest block
 *    moves the heap's edge (0x24000088) back up past every freed block above it. Nothing else in the firmware writes
 *    the edge, so a block we hold is never swept away by a load.
 *  - Preset loads: PresetMgr (0x2401f508) RequestPresetLoad FUN_08090b78 copies the preset's path into its string at
 *    +0x390 and queues the load; it rejects a load while that string is not empty ("Rejecting Stacked Load"). The
 *    file task's "load finished" reply (type 3, read by FUN_080905d0) empties it. So: path not empty = a load runs.
 *    Every load (boot, PSET, New) goes through one of five calls to FUN_08090b78; master.c's thunk runs
 *    dyn_release before each.
 *
 * Safety net (backup SRAM, survives resets): a load that started and never finished is a boot that died loading.
 * After two such boots in a row, the next boot's own load (its first request, within ~30 s) is skipped (the unit comes up with an empty
 * session; Tools says "Skip"). Any load that finishes clears the count.
 */
#include "rack.h"
#include <stdint.h>
#include "dyn.h"
#include "macro.h"
#include "goat.h"
#include "lotar.h"
#include "instr.h"

#define FN(a) ((a) | 1u)
typedef int (*setting_fn)(const void *store, unsigned param);
typedef void (*set_fn)(void *store, unsigned param, int val);
typedef uint8_t *(*heap_alloc_fn)(uint32_t bytes);
typedef void (*heap_free_fn)(void *p);
#define fw_setting    ((setting_fn)FN(0x08093e9c))
#define fw_set        ((set_fn)FN(0x08093ecc))
#define fw_heap_alloc ((heap_alloc_fn)FN(0x08044404))
#define fw_heap_free  ((heap_free_fn)FN(0x08044470))

#define POOL_LOW   (*(volatile uint32_t *)0x2400008cu)   /* permanent allocations end here */
#define POOL_HIGH  (*(volatile uint32_t *)0x24000088u)   /* the heap starts here */
#define LOAD_PATH  (*(char *volatile *)(0x2401f508u + 0x390u))
#define SETTINGS   ((const void *)(0x24020088u + 0x8c90u))
#define APP_PADS   (0x24020088u + 0x1840u)               /* pad stores: + row * 0xf0 + col * 0x30 */
#define P_MFX      0x1db
#define MFX_PRISM  2
#define MFX_TAPE   3
#define P_INS      0x1b6
#define P_INS_IN   0x1c7
#define P_STRETCH  0x14c

#define BOOT_COUNT (((volatile uint32_t *)0x38800fd8u)[2])   /* fault.c's boot record: boots since cleared */
#define LOAD_MARK  (*(volatile uint32_t *)0x38800f68u)       /* 0x4c44xxxx: a load started on boot xxxx, not finished */
#define LOAD_FAILS (*(volatile uint32_t *)0x38800f6cu)       /* 0x4641000n: n boots in a row died loading */
#define MARK_TAG   0x4c440000u
#define FAILS_TAG  0x46410000u
#define DCCMVAC    (*(volatile uint32_t *)0xe000ef68u)
#define RCC_AHB4ENR (*(volatile uint32_t *)0x580244e0u)
#define PWR_CR1     (*(volatile uint32_t *)0x58024800u)

#define STILL_BLOCKS 200u        /* ~1 s of 256-frame blocks with the heap's edge unmoved */
#define HOLD_BLOCKS  400u        /* ~2 s after a release before anything is taken again */
#define BOOT_BLOCKS  6000u       /* ~30 s: a first request later than this is the user's, never skipped */
#define SCAN_EVERY   8u          /* one pad's settings every 8 blocks: all 16 in ~0.7 s */
#define IDLE_SCANS   50u         /* ~2.1 s (50 * 8 blocks) unneeded before a LIFO-edge slot is freed */
#define WAIT_SPINS   20000000u   /* ~50 ms: the most a release waits for the audio task and the GUI task */

static uint32_t irq_off(void)
{
    uint32_t pm;
    __asm volatile("mrs %0, primask\n\tcpsid i" : "=r"(pm) : : "memory");
    return pm;
}

static void irq_restore(uint32_t pm)
{
    __asm volatile("msr primask, %0" : : "r"(pm) : "memory");
}

static const uint32_t slot_bytes[DYN_SLOTS] = {DYN_STRETCH_BYTES, DYN_PRISM_BYTES, DYN_INSERT_BYTES, DYN_RTA_BYTES, DYN_LXR_BYTES, DYN_PM_BYTES};

static volatile uint32_t *slot_ptr(uint8_t *mem, unsigned slot)
{
    return slot == DYN_PM ? &DYN_PM_PTR(mem) : dyn_slot_ptr(mem, slot);
}

static volatile struct dyn_state *st(uint8_t *mem)
{
    volatile struct dyn_state *s = (volatile struct dyn_state *)(mem + DYN_STATE_OFFSET);
    if (s->magic != DYN_MAGIC) {
        uint32_t *w = (uint32_t *)s;
        for (unsigned i = 0; i < sizeof(struct dyn_state) / 4; i++)
            w[i] = 0;
        s->magic = DYN_MAGIC;
    }
    return s;
}

static int loading(void)
{
    const char *p = LOAD_PATH;
    return p && (uint32_t)p >= 0x20000000u && p[0] != 0;
}

static void bkp_write(volatile uint32_t *at, uint32_t v)
{
    if (!(RCC_AHB4ENR & (1u << 28))) {
        RCC_AHB4ENR |= 1u << 28;
        (void)RCC_AHB4ENR;
    }
    if (!(PWR_CR1 & (1u << 8)))
        PWR_CR1 |= 1u << 8;
    *at = v;
    DCCMVAC = (uint32_t)at & ~31u;    /* out of the data cache now: a reset does not write it back (fault.c) */
    __asm volatile("dsb");
}

static unsigned fails(void)
{
    uint32_t f = LOAD_FAILS;
    return (f & 0xffff0000u) == FAILS_TAG ? (unsigned)(f & 0xffu) : 0u;
}

#ifdef MEM_DIAG
#define MEMD ((volatile uint32_t *)0x38800ff0u)            /* memdiag.c: [1] this boot's lowest */
#endif

/* Before every preset load request (master.c's thunk, the load's own task). Returns 0 to skip the request. */
int dyn_release(uint8_t *mem)
{
    if (!mem)
        return 1;
    volatile struct dyn_state *s = st(mem);
    if (loading())
        return 1;                    /* the request will be rejected as stacked: change nothing */
    macro_stop(mem);                 /* macro.h: a morph must not write into the project being loaded */
    fw_set((void *)SETTINGS, P_MFX, 0); /* Option M1: Master FX always starts Off on boot & every project load */

    if (s->requests++ == 0 && s->blocks < BOOT_BLOCKS) {   /* the boot's own load: did the last boots die loading? */
        uint32_t mark = LOAD_MARK;
        unsigned n = fails();
        if ((mark & 0xffff0000u) == MARK_TAG && (mark & 0xffffu) != (BOOT_COUNT & 0xffffu))
            n++;                     /* no mark: the count stands (only a finished load clears it, dyn_tick) */
        bkp_write(&LOAD_FAILS, FAILS_TAG | (n > 255 ? 255 : n));
        if (n >= 2) {
            bkp_write(&LOAD_MARK, 0);
            s->note = 'S';
            return 0;                /* skipped: an empty session, the count stays until a load finishes */
        }
    }
    bkp_write(&LOAD_MARK, MARK_TAG | (BOOT_COUNT & 0xffffu));

    for (int i = 0; i < 16; i++)
        DYN_LXR_VOICE(mem)[i] = 0;
    goat_forget(mem);
    *(volatile uint32_t *)(mem + DYN_LXR_CFG_OFFSET) = 0;
    uint32_t held[DYN_SLOTS], any = 0, pending_free = 0;
    uint32_t pm = irq_off();         /* dyn_poll (GUI task) cannot take a block half way through this */
    s->holdoff = HOLD_BLOCKS;
    s->ask = 0;
    s->drop = 0;
    s->pad_needs = 0;
    s->scan_needs = 0;
    s->scan = 0;
    s->loading_seen = 0;
    s->want = 0;
    s->unmet = 0;
    pending_free = s->free_ptr;
    s->free_ptr = 0;
    for (int i = 0; i < DYN_SLOTS; i++) {
        s->idle[i] = 0;
        volatile uint32_t *slotp = slot_ptr(mem, (unsigned)i);
        held[i] = *slotp;
        *slotp = 0;                  /* the audio task and the screens see nothing from now on */
        any |= held[i];
    }
    any |= pending_free;
    irq_restore(pm);
    if (any) {
        /* let the audio task finish the block, and the GUI task the frame (ChopShop writes into stretch's area),
           that may still be using them; bounded, as this may itself be the GUI task */
        uint32_t b0 = s->blocks, f0 = s->frames;
        for (uint32_t spin = 0; (s->blocks - b0 < 2u || s->frames - f0 < 2u) && spin < WAIT_SPINS; spin++)
            __asm volatile("nop");
        if (pending_free) {
            pm = irq_off();
            fw_heap_free((void *)pending_free);
            irq_restore(pm);
        }
        for (int i = DYN_SLOTS - 1; i >= 0; i--)
            if (held[i]) {
                pm = irq_off();
                fw_heap_free((void *)held[i]);
                irq_restore(pm);
            }
    }
#ifdef MEM_DIAG
    {
        uint32_t lo = POOL_LOW, hi = POOL_HIGH;
        if (MEMD[0] == 0x314d454du && hi > lo)
            MEMD[1] = hi - lo;           /* "m" from this load on */
    }
#endif
    return 1;
}

/* Which slots the current settings need (one pad per call, Master FX every call). */
static uint32_t needs(uint8_t *mem, volatile struct dyn_state *s)
{
    uint32_t need = 0;
    int mfx = fw_setting(SETTINGS, P_MFX);
    if (mfx == MFX_PRISM || mfx == MFX_TAPE)
        need |= 1u << DYN_PRISM;
    unsigned q = s->scan & 15u;
    const void *store = (const void *)(APP_PADS + (q >> 2) * 0xf0u + (q & 3u) * 0x30u);
    uint32_t bits = 0;
    if (q == 0)
        s->scan_needs = 0;           /* a new pass: collect only what this pass finds */
    if (fw_setting(store, P_INS) != 0 || fw_setting(store, P_INS_IN) != 0)
        bits |= 1u << DYN_INSERT;
    if (fw_setting(store, P_STRETCH) != 0 || (fw_setting(store, 0x8bu) == 2 && fw_setting(store, 0x14du) != 0))
        bits |= 1u << DYN_STRETCH;
    if (DYN_LXR_VOICE(mem)[q] != 0)
        bits |= 1u << DYN_LXR;
    if (DYN_LXR_VOICE(mem)[q] == GOAT_MODEL || DYN_LXR_VOICE(mem)[q] == LOTAR_MODEL)
        bits |= 1u << DYN_PM;
    s->scan_needs |= bits;
    s->scan = (uint8_t)(q + 1u);
    if (q == 15u)
        s->pad_needs = s->scan_needs; /* whole pass seen: replace with only what this pass found */
    else
        s->pad_needs |= bits;         /* mid-pass: add newly enabled pads at once, drop only at pass end */
    return need | s->pad_needs | s->want;
}

/* Audio task, every block (comp.c, before anything else). */
void dyn_tick(uint8_t *mem)
{
    if (!mem)
        return;
    volatile struct dyn_state *s = st(mem);
    s->blocks++;
    uint32_t hi = POOL_HIGH;
    if (hi != s->heap_seen) {
        s->heap_seen = hi;
        s->still = 0;
    } else if (s->still < 0xffffu) {
        s->still++;
    }
    if (loading()) {
        s->loading_seen = 1;
        s->ask = 0;
        return;
    }
    if (s->loading_seen) {           /* a load just finished: the safety net's count starts over */
        s->loading_seen = 0;
        if (LOAD_MARK)
            bkp_write(&LOAD_MARK, 0);
        if (LOAD_FAILS)
            bkp_write(&LOAD_FAILS, 0);
        s->note = 0;
    }
    if (s->holdoff) {
        s->holdoff--;
        s->ask = 0;
        return;
    }
    if (s->blocks % SCAN_EVERY)
        return;
    uint32_t need = needs(mem, s);
    uint32_t unmet = 0, ask = 0, drop = 0;
    for (int i = 0; i < DYN_SLOTS; i++) {
        uint32_t p = *slot_ptr(mem, (unsigned)i);
        if (p) {
            if (need & (1u << i)) {
                s->idle[i] = 0;
            } else if (s->still >= STILL_BLOCKS) {
                if (s->idle[i] < 0xffffu)
                    s->idle[i]++;
                if (s->idle[i] >= IDLE_SCANS && !s->free_ptr &&
                    p >= 0xc0000010u && p < 0xc4000000u &&
                    *(const volatile uint32_t *)(p - 12u) == 0u) {
                    drop = (uint32_t)i + 1u;
                }
            }
            continue;
        }
        s->idle[i] = 0;
        if (!(need & (1u << i)))
            continue;
        uint32_t lo = POOL_LOW, top = POOL_HIGH, bytes = slot_bytes[i];
        if (s->still < STILL_BLOCKS || top <= lo || top - lo < bytes + 0x20u + DYN_RESERVE) {
            if (s->still >= STILL_BLOCKS)
                unmet |= 1u << i;    /* no room: the effect stays bypassed */
            continue;
        }
        if (!ask)
            ask = (uint32_t)i + 1u;  /* the GUI task takes it (dyn_poll); one block a second at most */
    }
    s->ask = ask;
    s->drop = (ask || s->free_ptr) ? 0u : drop;
    s->unmet = unmet;
}

/* GUI task, every frame (theme.c): takes the block the audio task asked for, interrupts off while the heap's edge
   moves. Checks everything again in there: a release (another task) may have come in between. */
void dyn_poll(uint8_t *mem)
{
    if (!mem)
        return;
    volatile struct dyn_state *s = st(mem);
    s->frames++;
    rack_poll(mem);                                          /* rack.c: Load All, the slots' names */
    goat_poll(mem);                                          /* goat.c: a drum that waited for the block */
    lotar_poll(mem);                                         /* lotar.c: a lotar patch that waited for the block */
    if (s->free_ptr && s->blocks - s->free_b0 >= 2u) {
        uint32_t pm = irq_off();
        uint32_t fp = s->free_ptr;
        s->free_ptr = 0;
        if (fp)
            fw_heap_free((void *)fp);
        irq_restore(pm);
    }
    uint32_t a = s->ask;
    if (!a || a > DYN_SLOTS) {
        uint32_t d = s->drop;
        if (!s->free_ptr && d && d <= DYN_SLOTS) {
            unsigned i = d - 1u;
            volatile uint32_t *slotp = slot_ptr(mem, i);
            uint32_t pm = irq_off();
            uint32_t p = *slotp;
            if (s->drop == d && !s->holdoff && !loading() &&
                p >= 0xc0000010u && p < 0xc4000000u &&
                *(const volatile uint32_t *)(p - 12u) == 0u) {
                *slotp = 0;
                s->idle[i] = 0;
                s->free_ptr = p;
                s->free_b0 = s->blocks;
            }
            s->drop = 0;
            irq_restore(pm);
        }
        return;
    }
    unsigned i = a - 1u;
    volatile uint32_t *slotp = slot_ptr(mem, i);
    uint32_t pm = irq_off();
    uint32_t lo = POOL_LOW, top = POOL_HIGH, bytes = slot_bytes[i];
    if (s->ask == a && !*slotp && !s->holdoff && !loading() && top > lo && top - lo >= bytes + 0x20u + DYN_RESERVE) {
        uint8_t *p = fw_heap_alloc(bytes);   /* straight-line code when it fits: no call, no wait */
        if (p) {
            *(volatile uint32_t *)p = 0;     /* no magic: its owner starts it clean */
            if (i == DYN_LXR)
                *(volatile uint32_t *)(p + 2u * DYN_LXR_PADS_BYTES) = 0;     /* nor the Synth Kit's voices (synkit.c run_of) */
            *slotp = (uint32_t)p;
            s->idle[i] = 0;
            s->want &= ~(1u << i);           /* one-shot ask satisfied; screens re-ask only while needed */
        }
    }
    s->ask = 0;
    irq_restore(pm);
}

char dyn_note(uint8_t *mem)
{
    if (!mem)
        return 0;
    volatile struct dyn_state *s = st(mem);
    return s->note ? (char)s->note : s->unmet ? 'M' : 0;
}
