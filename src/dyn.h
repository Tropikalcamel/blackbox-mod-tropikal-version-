/*
 * The mod's SDRAM (SEQ 0m.4): a small permanent block at boot, the big buffers only while they are used.
 *
 * Why (2026-12-03): the firmware's one pool is 64 MB; permanent buffers bump up from the bottom (FUN_0804436c), the
 * heap that holds samples grows down from the top (FUN_08044404, freed by FUN_08044470). When a request does not fit
 * the firmware spins (b . at 0x0808a37c) and the window watchdog resets the unit ~10 s later. Up to 0m.3 the mod took
 * ~978 KB permanently at boot; project "06 DISCOKIT" then came within 10 KB of the end while loading (SEQ MEM1 on the
 * unit: lowest 10 / 46 KB, and a watchdog reset at 0x0808a37c), where stock keeps ~1 MB to spare.
 *
 * Now (dynmem.c):
 *  - Permanent, at boot (master_alloc): only what is always in use, DYN_FIRST .. DYN_END below (~70 KB): the LFOs, the
 *    S950 bank, note repeat, the clipper, the filter crossfade, the table below, the sequencer, the strips, the arp, the
 *    Mixer's Cue / Out 4 state.
 *  - From the sample heap, only while needed, and never while a preset loads:
 *      Prism / Tape (Master FX is Prism or Tape), the pad inserts (a pad's Insert or Input is on), the stretch area
 *      (a pad's Stretch is not Stock, or the Waveform / ChopShop screens ask), the EQ analyser (the EQ screen asks).
 *    Taken only once no preset load is running, the heap has been still for ~1 s, and at least DYN_RESERVE stays free.
 *    All of it is handed back just before every preset load (the load request hook), so a load meets the pool as
 *    stock would, less the permanent ~59 KB.
 *
 * Addresses: master_block() still returns the base the offsets below are counted from ("PRISM_BYTES in" is where
 * the old block's extras started), so every OFFSET keeps its 0x56800 + x form. The permanent block is the part from
 * DYN_FIRST to DYN_END; the base itself is never dereferenced below DYN_FIRST.
 */
#ifndef DYN_H
#define DYN_H
#include <stdint.h>

#define DYN_ORIGIN    0x56800u                     /* the old PRISM_BYTES: offsets are "0x56800 + x" */
#define DYN_FIRST     (DYN_ORIGIN + 0x37700u)      /* first byte of the permanent block */
#define DYN_END       (DYN_ORIGIN + 0x53410u)      /* one past the last (+0x3800 for goat.h; +0x400 for instr.h; +0x800 for the Synth Kit, synkit.h; +0x1000 for the drum rack, rack.h; +0x3800 for ENV2; net -0x2000 boot SDRAM via 0x47 cell cap 96->64) */
#define DYN_PERM      (DYN_END - DYN_FIRST)        /* what master_alloc takes from the permanent allocator */

/* the permanent block, low to high */
#define DYN_STATE_OFFSET (DYN_ORIGIN + 0x37700u)   /* struct dyn_state, 0x100 */
#define LFO_OFFSET       (DYN_ORIGIN + 0x37800u)   /* lfo.c, 0x1000 */
#define S9_OFFSET        (DYN_ORIGIN + 0x38800u)   /* filter_dsp.c's S950 bank, hold stash, pad settings, meter, prof: 0x4000 */
#define REPEAT_OFFSET    (DYN_ORIGIN + 0x3c800u)   /* repeat.c, 0x800 */
#define CLIP_OFFSET      (DYN_ORIGIN + 0x3d000u)   /* comp.c's clipper, 0x100 */
#define XF_OFFSET        (DYN_ORIGIN + 0x3d100u)   /* the filter's switch crossfade, 0x1000 */
#define DYN_TABLE_OFFSET     (DYN_ORIGIN + 0x3e100u) /* 4 words: slots 0..3 (STRETCH..RTA; stretch.c asserts this) */
#define DYN_LXR_PTR_OFFSET   (DYN_STATE_OFFSET + 0x80u) /* 1 word in dyn_state's spare tail: slot 4 (DYN_LXR) */
#define DYN_LXR_VOICE_OFFSET (DYN_STATE_OFFSET + 0x90u) /* 16 bytes in dyn_state's spare tail: per-pad LXR voice 0..6 */
#define DYN_LXR_VOICE(mem)   ((volatile uint8_t *)((mem) + DYN_LXR_VOICE_OFFSET))
#define DYN_LXR_CFG_OFFSET   (DYN_ORIGIN + 0x4f410u)    /* XML reload cache (at 0x43b80, 0x280 B, until LXR 1g's two new knobs) */
#define DYN_LXR_CFG_BYTES    0x400u
#define IN_OFFSET        (DYN_ORIGIN + 0x4f810u)   /* instr.h: instrument files */
#define IN_BYTES         0x400u
#define GOAT_KEEP_OFFSET (DYN_ORIGIN + 0x4fc10u)   /* goat.h: each pad's drum as it was loaded */
#define GOAT_KEEP_BYTES  0x3800u
#define ENV2_OFFSET      (DYN_ORIGIN + 0x4a810u)   /* env2.h: 16x32 polyphonic Env 2 + PadView strip UI, 0x3800 */
#define RACK_OFFSET      (DYN_ORIGIN + 0x4e010u)   /* rack.h: the drum rack, 0x1000 */
#define SK_OFFSET        (DYN_ORIGIN + 0x4f010u)   /* synkit.h: the Synth Kit's slots */
#define SK_BYTES         0x400u
#define DYN_LXR_LOAD_UI_OFFSET (ENV2_OFFSET + 0x3700u)  /* 0x100 B in env2's spare tail: Screen 4 Synth button (0xa0 B) */
/* 0x3e110 seqmod.c 0x1000, 0x3f110 pianostrip.c 0x2c00, 0x41d10 songstrip.h 0x400, 0x42110 seqpage.c 0x2000, 0x44110 keystrip.c 0x2000,
   0x46110 arp.c 0x2000 (seqmod.h ARP_OFFSET), 0x48110 tune.h 0x400 (struct tune + streaming read buffer, SCL fix),
   0x48510 keystrip2.c's U Scale editor 0xa00 (keystrip.h KS_EDIT_OFFSET: its 12 note squares and the bar),
   0x48f10 mix2.c 0xc00 (mix.h MIX_OFFSET, SEQ 0o; at 0x48110 before it sat on SCL 2b),
   0x49b10 0x100 left for the macros (seqmod-macro's macro.h), 0x49c10 scales2.c 0xc00 (scales.h SCALES_OFFSET),
   0x4a810 = DYN_END (tune.h moved from here to 0x48110) */

/* the table's slots, and what each one holds */
enum { DYN_STRETCH, DYN_PRISM, DYN_INSERT, DYN_RTA, DYN_LXR, DYN_PM, DYN_SLOTS };
#define DYN_GOAT          DYN_PM                   /* shared physical-modelling pool (pm.h) */
#define DYN_LOTAR         DYN_PM
#define DYN_PRISM_BYTES   0x56800u                 /* prism.c (Tape borrows it) */
#define DYN_INSERT_BYTES  0x21800u                 /* insert.c's struct ins_bank */
#define DYN_RTA_BYTES     0x10000u                 /* rta.h */
#define DYN_STRETCH_BYTES 0x58000u                 /* stretch.c's STR_BYTES (it asserts) */
#define DYN_LXR_PADS_BYTES 0x4000u                 /* lxr_engine.c's struct lxr_state (16 KB, 16 per-pad voices) */
#define DYN_LXR_BYTES     0x8400u                  /* and a second one for the Synth Kit's eight voices, + its struct sk_run */
#define DYN_PM_BYTES      0x44000u                 /* pm.h's shared struct pm_bank (272 KB: GOAT + Lotar + future PM engines) */

/* bank 1 uses it too, and has no room: slot DYN_PM's word is DYN_PM_PTR, not here */
static inline volatile uint32_t *dyn_slot_ptr(uint8_t *mem, unsigned slot)
{
    return slot == DYN_LXR ? (volatile uint32_t *)(mem + DYN_LXR_PTR_OFFSET)
                           : &((volatile uint32_t *)(mem + DYN_TABLE_OFFSET))[slot];
}

#define DYN_RESERVE   0x40000u                     /* 256 KB headroom (dyn_release frees all slots before every preset load) */

/* Asks from screen code (set in the table's neighbour, dyn_state.want): the stretch area and the analyser are wanted
   while their screens are up, not by a setting the audio task can read. */
#define DYN_WANT(mem, slot) \
    (((volatile struct dyn_state *)((mem) + DYN_STATE_OFFSET))->want |= 1u << (slot))

struct dyn_state {
    uint32_t magic;               /* DYN_MAGIC; 0 at every boot (master_alloc) */
    volatile uint32_t blocks;     /* audio blocks run */
    volatile uint32_t want;       /* bit per slot: a screen asked (DYN_WANT) */
    volatile uint32_t unmet;      /* bit per slot: needed, but no room */
    uint32_t heap_seen, still;    /* the heap's edge last block, and for how many blocks it has not moved */
    uint32_t holdoff;             /* blocks before anything may be taken again (after a release) */
    uint8_t loading_seen;         /* a preset load has been seen running since the last release */
    uint8_t requests;             /* load requests this boot (the safety net acts on the first) */
    uint8_t note;                 /* Tools: 'S' the boot's load was skipped (the safety net) */
    uint8_t scan;                 /* pad scan position */
    uint32_t pad_needs;           /* bit per slot, from the last full pad scan */
    volatile uint32_t ask;        /* slot + 1: the audio task asks the GUI task to take that block (0 = nothing) */
    volatile uint32_t frames;     /* GUI frames run (dyn_poll) */
    volatile uint32_t pm;         /* +0x2c: address of the shared PM block (DYN_PM), 0 = none */
    volatile uint32_t drop;       /* +0x30: slot + 1 to free on LIFO edge in dyn_poll (0 = none) */
    uint32_t free_ptr;            /* +0x34: detached LIFO-edge block waiting 2 audio blocks before fw_heap_free */
    uint32_t free_b0;             /* +0x38: blocks count when free_ptr was detached */
    uint16_t idle[DYN_SLOTS];     /* +0x3c: scans each held slot has been unneeded */
    uint32_t scan_needs;          /* +0x48: accumulator for current 16-pad scan pass */
    volatile uint8_t lxr_scan;    /* +0x4c: pad scan cursor for insert_tick_b2 when DYN_INSERT is absent */
};
_Static_assert(sizeof(struct dyn_state) <= 0x80u, "dyn_state reaches the LXR's words in its tail");
#define DYN_PM_PTR(mem)    (((volatile struct dyn_state *)((mem) + DYN_STATE_OFFSET))->pm)
#define DYN_GOAT_PTR(mem)  DYN_PM_PTR(mem)
#define DYN_LOTAR_PTR(mem) DYN_PM_PTR(mem)
#define DYN_MAGIC 0x314e5944u     /* "DYN1" */

/* bank 2 (dynmem.c); bank 1 calls them only when b2_live() */
void dyn_tick(uint8_t *mem);                       /* audio task, every block */
int dyn_release(uint8_t *mem);                     /* before a preset load request: 0 = skip this load */
char dyn_note(uint8_t *mem);                       /* Tools: 0, 'M' something needs memory it could not get, 'S' */
void dyn_poll(uint8_t *mem);                       /* GUI task, every frame: takes the block the audio task asked for */

/* bank 1 (master.c): a slot's block, or 0 */
uint8_t *dyn_block(unsigned slot);

#endif
