/*
 * CPU meter for the audio engine. Original 1010music Blackbox, firmware 3.1.9.
 *
 * The audio task (FUN_08041470) waits on a queue for the SAI DMA half / full interrupts, then renders 256 frames
 * (5.33 ms at 48 kHz) and waits again. This wraps that wait: busy = cycles from waking to waiting again,
 * period = cycles between wake-ups, both from the Cortex-M7 DWT cycle counter. Once a second the average and the
 * worst block of that second are kept.
 *
 * Where it shows (3.1.I): the Tools screen's bottom bar has three labels (FUN_080c5450 builds them): the version, an
 * EMPTY middle one, and the card's free space, which FUN_080c5180 fills in whenever Tools refreshes. That refresh now
 * also writes "avg/peak%" into the middle label ("--%" if the cycle counter never moves). So the figure is as fresh
 * as the last time Tools drew itself. (Earlier builds appended it to the version text from the audio task; that never
 * showed on the unit, and the same text was the header of the master knob pages, where it wrapped.)
 *
 * cpu_name still supplies the global cell's name: the version, or a master page's title (master.c).
 */
#include <stdint.h>
#include "b2.h"

#define FN(addr) ((addr) | 1u)

typedef int (*receive_fn)(void *queue, void *item, uint32_t ticks, int peek);
typedef void (*label_fn)(uint8_t *label, const char *s);

#define fw_receive  ((receive_fn)FN(0x08088756))     /* FreeRTOS queue receive */
#define fw_label_set ((label_fn)FN(0x080a3dec))      /* label: set its text, then redraw */

/*
 * Our version text, in the cave. It must NOT be patched over stock's "3.1.9" at 0x080cf290: the compiler pooled
 * that string's last character as the standalone "9", and three tables point at it - the naming keyboard's top
 * row (0x080f0ba8: 5 6 7 8 9 0 q w e r t y) and two numeric value lists. Every build from the first one to 3.2.b
 * patched that byte, so the 9 key typed the build letter instead (reported by a user on the public 3.1.n, which
 * typed "n"; 3.2.b typed "b"). Instead the four places that DISPLAY the version are repointed here (patches/cave.py).
 */
#if defined(PUBLIC_BUILD) && defined(USB_DIAG)
const char fw_version[] = "JOE USB";              /* the USB diagnostic build for testers (usbdev.c, USB_DIAG) */
#elif defined(USB_DIAG)
const char fw_version[] = "3.3.i";                /* 3.3.h + USB_DIAG, for proving the readout on the test unit */
#elif defined(PUBLIC_BUILD) && defined(FAULT_SHOW)
const char fw_version[] = "JOE DIAG";             /* the diagnostic build for testers (fault.c, FAULT_SHOW) */
#elif defined(PUBLIC_BUILD)
#include "release.h"
const char fw_version[] = RELEASE_NAME;
#elif defined(SEQPROOF)
const char fw_version[] = "SEQ PROOF";          /* SEQ 0c.1 + the 0c.2 proof: a follower node sends Seq 1 out on MIDI (seqproof.c) */
#elif defined(RAM_SHOW)
const char fw_version[] = "SEQ RAM";            /* SEQ 0b.10 + RAM_SHOW: TOOLS shows free / permanent SDRAM (stage 0c sizing) */
#elif defined(CPU_PROF)
const char fw_version[] = "3.5.m P";              /* 3.5.m + CPU_PROF: per-block section timings for the peak hunt (prof.c) */
#elif defined(SLICE_DIAG)
const char fw_version[] = "3.3.j";                /* rc4 + SLICE_DIAG: per-trigger rows for the slicer crunch bug (filter.c) */
#elif defined(FAULT_SHOW)
const char fw_version[] = "SEQ 0gF";              /* SEQ 0g + FAULT_SHOW: the boot loop on the unit, 2026-12-02; was 3.3.g = 3.3.e + FAULT_SHOW (3.3.f drew nothing: ARGB1555), for proving the diagnostic on the test unit */
#else
#if defined(MSEQ_KEY1)
#define SEQ_NAME "SEQ 3-B"                         /* 0c.3 diagnostic B: the 16 MSeq nodes on stock's layer-1 keys */
#elif defined(MSEQ_C)
#define SEQ_NAME "SEQ 3-C"                         /* 0c.3 diagnostic C: layer-8 keys, MSeq cells never made from a message */
#elif defined(MEM_DIAG)
#define SEQ_NAME "SEQ MEM2"                        /* SEQ 0m.5 + MEM_DIAG: Tools shows the SDRAM pool's free span, its lowest, and the last boot's (memdiag.c) */
#elif defined(MSEQ_A)
#define SEQ_NAME "SEQ 3-A"                         /* 0c.3 diagnostic A: the bank swap without the MSeq nodes */
#else
#define SEQ_NAME "SEQ 0o.1"                        /* SEQ 0o.1 (on SCL 2b) = SCL 2b + the Mixer strip Solo | Mute | Outs | Cue (MIX: Mixer > Solo > Mute > Outs > Cue), the Outs page (tap / knob 4 steps a pad's Output), Cue to the phones, Tools > Main Phones Out (Master / Cue / Out 4), Out 4 pads and FX returns in the phones (mix2.c, bank 2); SEQ 0n.3 = SEQ 0n.2 + Keys Clear is the main page's Clear Seq (type 0x25: the current pattern, snapshotted for UNDO; 0n.2 sent the SEQS page's CLR 0x26, which did nothing from Keys on the unit, nor did UNDO); the Keys number box (GTE / OCT / SPD, Ratch / Chance) drawn in the background pass as stock's menu rows are (on the unit the piano's black keys covered it); the piano's knobs 1 and 2 are stock's again (0m's Length / Step Mode removed: it did not change the sequence on the unit); SEQ 0n.2 = SEQ 0n.1 + Latch alone repeats the held keys together (the arp engine, type Chord, GTE 127) at its rate, 1/4 .. 2 bars, picked from a list on Latch held (a sample does not hold like a synth); SEQ 0n.1 = SEQ 0n + the live arp takes Keys keys in chord.c's Keys note hooks (as note repeat takes pads) and plays through the engine inbox (0x42 / 0x43); 0n hooked the router's pad post @0x0804f884 / 0x0804fa44, which a Keys key never reached on the unit (the arp and ARP+Latch did nothing); the arp also plays on a pad's Keys; SEQ 0n = SEQ 0m.5 + the arp (arp.c, bank 2): an arp-on sequence's notes are held and played by the arp (its type, gate, octaves, speed from the Keys arp strip), and Keys keys held live are arpeggiated too; the SEQS page's code moved to bank 2 (seqpage2.c); the arp's 0x2000 bytes join the permanent block (dyn.h DYN_END); SEQ 0m.5 = SEQ 0m.4 + the image patcher takes the global symbol when a static in bank 2 has the same name (0m.4 on the unit: notes did not play - the note-seq vtable's add / update pointed at bank 2's static seq_set); SEQ 0m.4 = SEQ 0m.3 + the mod's SDRAM taken as needed (dyn.h, dynmem.c): only ~59 KB permanent at boot (was ~978 KB; "06 DISCOKIT" ran the pool out while loading, a watchdog reset at 0x0808a37c), Prism / Tape, the pad inserts, stretch's area and the EQ analyser from the sample heap after a load, only with 1 MB to spare, all handed back before every preset load; Tools says "NoMem" when one waits for room, "Skip" when two boots in a row died loading and the boot's project was not loaded; the overdrive's curve moved to bank 2; SEQ 0m.3 = SEQ 0m.2 + the card loader's claim look on a paired boot no longer puts back the splash's read mark after the splash has taken it down (it took the live read for a dead one): every power-on after it found "N" stuck - stock's splash, bank 2 off, "!.N" on Tools, a rewrite and a restart (0m.2 on the unit), and a fresh try count; SEQ 0m.2 = SEQ 0m.1 + the card loader's restart clears bank 2's read mark first (interrupts off), so the splash's per-frame read cut off by it is not taken for a dead read next boot ("!.N" on the unit, still looping on 0m.1), and a fresh try count; the version text no longer carries "!"; SEQ 0m.1 = SEQ 0m + the card loader waits while another task is reading bank 2 (the splash, every boot frame) instead of taking it as unpaired and rewriting a bank that was right - the restart loop on the unit - and its try count is cleared only by a paired boot, so write / restart / unpaired stops after two; the Tools load readout says why bank 2 is not paired: after its "!", the card loader's verdict, the writes tried and any stuck read (b2load.c's b2_load_code; on the unit 0m showed a bare "!"); SEQ 0m = SEQ 0l + the unit's findings on the Keys strip: BACK and INFO the right way round (BACK is key 7, INFO 0x0c); Clear works on the Keys screens (stock's clear ran only on SEQS); Latch holds the keys let go until the next press or Latch off; the number box drawn over the piano's keys every frame (the black keys covered it); chord mode's squares play their whole chord (each note records into the sequence), the press deciding which row's chord; on the Keys piano knob 1 the sequence's Length (1 .. 256) and knob 2 its Step Mode, shown in the middle box; SEQ 0l = SEQ 0k + the Keys screen's strip along the bottom (keystrip2.c, bank 2): ARP (tap: on / off; long press: the arp strip ARP | GTE | OCT | SPD, the types a list on knob 4 = top-right, the rest a number in a box in the middle on knob 3 = bottom-right; kept but not played yet: the engine is next), Latch, Clear (the sequence, as SEQS' CLR; long press: its UNDO), Chords (long press: a box of chord.c's shapes); INFO: the INFO strip Ratch | Chance (numbers on knob 3), again or BACK: back; knob 3 on the grid page turns the scale (shown in the header); Chords tapped: chord mode, each grid square names its chord (triad, parallel, 7th, 7th voiced; Roman numerals along the bottom; knob 1 inversion, knob 2 voicing; not played yet); the scale list + USER (Major until Settings edits it), Raga Bhairav renamed Hijaz Kar; the keys laid out above the strip, in both Keys modes (a pad and SEQ) and on the piano (Keys' first page: the strip moves there, its keys fitted above it); the box closes when stock's pad overlay, root or scale list opens; SEQ 0k = SEQ 0j + the Mode Matrix per pattern: a pattern button in the header's corner drops A / B / C / D down, as the piano roll's; the roles and the master settings are each pattern's; a role change on Follow shows at once (the bottom-right knob seemed dead there: the rows were never redrawn); the title centred; SEQ 0j = SEQ 0i + the Mode Matrix in the pads' template: two tabs, Main (Master Seq / Master Pat / Circle) and Follow (the 16 roles), a tab tap no longer sets the sequence's pattern, the title names the knob the list last got (" k3": is the bottom-right one sent?); side menu x2 / Rand (Double / Random overran the cells); SEQ 0i = SEQ 0h + the SEQS side menu labels drawn (stock set-rect lays them out), the Mode Matrix: Master Seq / Master Pat / Circle rows (Seq 1's: GEN's constraints), its tab bar hidden (0h hid the wrong widget); SEQ 0h = SEQ 0g + the strip buttons 4-aligned (0g faulted on the SEQS page's first frame: its buttons at an odd offset, an unaligned strd); SEQ 0g = SEQ 0f + the SEQS page: a third side menu on the bottom-right knob (All / Double / Half / Random, held), the Mode Matrix (SEQS again: the 16 roles, saved as "role"), a Direction change re-lays the step; SEQ 0f = SEQ 0e + the strip kit (strip.c: the piano roll strip rebuilt on it, for every page's strip to come), Clear double tap = one Undo (stock's, as the main page's UNDO); SEQ 0e (0c.10 would be 9 characters: the name field holds 8) = SEQ 0c.8 + REP on VEL and PLAY's line in the Event bar (0c.9 lost it below the bar), image size kept off 31 mod 32 for the installer's verify; SEQ 0c.8 = SEQ 0c.7 + the piano roll strip along the bottom: Fold (Off / Notes / Scale menu), Copy (double-tap: Cut; then Paste), Clear (Sel / Seq menu), Double (hold: Import); SEQ 0c.7 = SEQ 0c.6 + the step cursor follows Direction (it shows the step whose notes play); SEQ 0c.6 = SEQ 0c.5 + the A - D pattern tabs: Ratio N / D per pattern (old projects copied to all four), Direction (Forward / Reverse / Ping-Pong / Random), PGM and Bank (CC 0 + Program Change on MIDI Out as a pattern starts); Launch / Realign kept on a load; SCL 2b: SEQ 0n.3 = SEQ 0n.2 + Keys Clear is the main page's Clear Seq (type 0x25: the current pattern, snapshotted for UNDO; 0n.2 sent the SEQS page's CLR 0x26, which did nothing from Keys on the unit, nor did UNDO); the Keys number box (GTE / OCT / SPD, Ratch / Chance) drawn in the background pass as stock's menu rows are (on the unit the piano's black keys covered it); the piano's knobs 1 and 2 are stock's again (0m's Length / Step Mode removed: it did not change the sequence on the unit); SEQ 0n.2 = SEQ 0n.1 + Latch alone repeats the held keys together (the arp engine, type Chord, GTE 127) at its rate, 1/4 .. 2 bars, picked from a list on Latch held (a sample does not hold like a synth); SEQ 0n.1 = SEQ 0n + the live arp takes Keys keys in chord.c's Keys note hooks (as note repeat takes pads) and plays through the engine inbox (0x42 / 0x43); 0n hooked the router's pad post @0x0804f884 / 0x0804fa44, which a Keys key never reached on the unit (the arp and ARP+Latch did nothing); the arp also plays on a pad's Keys; SEQ 0n = SEQ 0m.5 + the arp (arp.c, bank 2): an arp-on sequence's notes are held and played by the arp (its type, gate, octaves, speed from the Keys arp strip), and Keys keys held live are arpeggiated too; the SEQS page's code moved to bank 2 (seqpage2.c); the arp's 0x2000 bytes join the permanent block (dyn.h DYN_END); SEQ 0m.5 = SEQ 0m.4 + the image patcher takes the global symbol when a static in bank 2 has the same name (0m.4 on the unit: notes did not play - the note-seq vtable's add / update pointed at bank 2's static seq_set); SEQ 0m.4 = SEQ 0m.3 + the mod's SDRAM taken as needed (dyn.h, dynmem.c): only ~59 KB permanent at boot (was ~978 KB; "06 DISCOKIT" ran the pool out while loading, a watchdog reset at 0x0808a37c), Prism / Tape, the pad inserts, stretch's area and the EQ analyser from the sample heap after a load, only with 1 MB to spare, all handed back before every preset load; Tools says "NoMem" when one waits for room, "Skip" when two boots in a row died loading and the boot's project was not loaded; the overdrive's curve moved to bank 2; SEQ 0m.3 = SEQ 0m.2 + the card loader's claim look on a paired boot no longer puts back the splash's read mark after the splash has taken it down (it took the live read for a dead one): every power-on after it found "N" stuck - stock's splash, bank 2 off, "!.N" on Tools, a rewrite and a restart (0m.2 on the unit), and a fresh try count; SEQ 0m.2 = SEQ 0m.1 + the card loader's restart clears bank 2's read mark first (interrupts off), so the splash's per-frame read cut off by it is not taken for a dead read next boot ("!.N" on the unit, still looping on 0m.1), and a fresh try count; the version text no longer carries "!"; SEQ 0m.1 = SEQ 0m + the card loader waits while another task is reading bank 2 (the splash, every boot frame) instead of taking it as unpaired and rewriting a bank that was right - the restart loop on the unit - and its try count is cleared only by a paired boot, so write / restart / unpaired stops after two; the Tools load readout says why bank 2 is not paired: after its "!", the card loader's verdict, the writes tried and any stuck read (b2load.c's b2_load_code; on the unit 0m showed a bare "!"); SEQ 0m = SEQ 0l + the unit's findings on the Keys strip: BACK and INFO the right way round (BACK is key 7, INFO 0x0c); Clear works on the Keys screens (stock's clear ran only on SEQS); Latch holds the keys let go until the next press or Latch off; the number box drawn over the piano's keys every frame (the black keys covered it); chord mode's squares play their whole chord (each note records into the sequence), the press deciding which row's chord; on the Keys piano knob 1 the sequence's Length (1 .. 256) and knob 2 its Step Mode, shown in the middle box; SEQ 0l = SEQ 0k + the Keys screen's strip along the bottom (keystrip2.c, bank 2): ARP (tap: on / off; long press: the arp strip ARP | GTE | OCT | SPD, the types a list on knob 4 = top-right, the rest a number in a box in the middle on knob 3 = bottom-right; kept but not played yet: the engine is next), Latch, Clear (the sequence, as SEQS' CLR; long press: its UNDO), Chords (long press: a box of chord.c's shapes); INFO: the INFO strip Ratch | Chance (numbers on knob 3), again or BACK: back; knob 3 on the grid page turns the scale (shown in the header); Chords tapped: chord mode, each grid square names its chord (triad, parallel, 7th, 7th voiced; Roman numerals along the bottom; knob 1 inversion, knob 2 voicing; not played yet); the scale list + USER (Major until Settings edits it), Raga Bhairav renamed Hijaz Kar; the keys laid out above the strip, in both Keys modes (a pad and SEQ) and on the piano (Keys' first page: the strip moves there, its keys fitted above it); the box closes when stock's pad overlay, root or scale list opens; SEQ 0k = SEQ 0j + the Mode Matrix per pattern: a pattern button in the header's corner drops A / B / C / D down, as the piano roll's; the roles and the master settings are each pattern's; a role change on Follow shows at once (the bottom-right knob seemed dead there: the rows were never redrawn); the title centred; SEQ 0j = SEQ 0i + the Mode Matrix in the pads' template: two tabs, Main (Master Seq / Master Pat / Circle) and Follow (the 16 roles), a tab tap no longer sets the sequence's pattern, the title names the knob the list last got (" k3": is the bottom-right one sent?); side menu x2 / Rand (Double / Random overran the cells); SEQ 0i = SEQ 0h + the SEQS side menu labels drawn (stock set-rect lays them out), the Mode Matrix: Master Seq / Master Pat / Circle rows (Seq 1's: GEN's constraints), its tab bar hidden (0h hid the wrong widget); SEQ 0h = SEQ 0g + the strip buttons 4-aligned (0g faulted on the SEQS page's first frame: its buttons at an odd offset, an unaligned strd); SEQ 0g = SEQ 0f + the SEQS page: a third side menu on the bottom-right knob (All / Double / Half / Random, held), the Mode Matrix (SEQS again: the 16 roles, saved as "role"), a Direction change re-lays the step; SEQ 0f = SEQ 0e + the strip kit (strip.c: the piano roll strip rebuilt on it, for every page's strip to come), Clear double tap = one Undo (stock's, as the main page's UNDO); SEQ 0e (0c.10 would be 9 characters: the name field holds 8) = SEQ 0c.8 + REP on VEL and PLAY's line in the Event bar (0c.9 lost it below the bar), image size kept off 31 mod 32 for the installer's verify; SEQ 0c.8 = SEQ 0c.7 + the piano roll strip along the bottom: Fold (Off / Notes / Scale menu), Copy (double-tap: Cut; then Paste), Clear (Sel / Seq menu), Double (hold: Import); SEQ 0c.7 = SEQ 0c.6 + the step cursor follows Direction (it shows the step whose notes play); SEQ 0c.6 = SEQ 0c.5 + the A - D pattern tabs: Ratio N / D per pattern (old projects copied to all four), Direction (Forward / Reverse / Ping-Pong / Random), PGM and Bank (CC 0 + Program Change on MIDI Out as a pattern starts); Launch / Realign kept on a load */
#endif
_Static_assert(sizeof(SEQ_NAME) - 1 <= 8, "the version name field holds 8 characters (\"SEQ 0c.10\" showed as \"SEQ 0c.1\"): go to the next letter, as 0b.10 -> 0c");
const char fw_version[] = SEQ_NAME;               /* SEQ 0c.3 = SEQ 0c.2 + the MIDI bank: MSeq 1 .. 16 by bank swap (stock screens edit them, 16 MSeq engine nodes, MIDI Out per MSeq), header MSeq n; SEQ 0c.2 = SEQ 0c.1 + the SEQS header reads MIDI / AUTO in those banks (named sequences too); SEQ 0c.1 = SEQ 0b.10 + sequence banks on the SEQS screen: SEQS cycles Internal / MIDI / Automation, the new banks shown in colour, their grid inert (seqbank.c); SEQ 0b.10 = SEQ 0b.9 + the readout named REP: and left-aligned from the middle of the bar (it drew over PLAY); SEQ 0b.9 = SEQ 0b.8 + the Event editor's top-right knob sets the selected note's ratchet, shown as RATCH beside VEL and PLAY (ratchetui.c; rotate.c gone); SEQ 0b.8 = SEQ 0b.7 + ratchets: a note's ratchet 2 .. 8 (event +0x14, xml "ratchet") plays that many hits over its length (ratchet.c, bank 2); no knob yet - a new BBEXTRA.BIN; SEQ 0b.7 = SEQ 0b.6 + the sequencer timing core moved to bank 2 (seqcore.c; stock timing when bank 2 is not live), for room in bank 1 - a new BBEXTRA.BIN; SEQ 0b.6 = SEQ 0b.5 + a Step Len (or Ratio) change mid-loop keeps the step: the loop start and note pointer re-laid for the new step at the next step; SEQ 0b.5 = SEQ 0b.4 + exact loop start at every wrap, Launch Continue, Realign row (Off .. 16 bars); SEQ 0b.4 = SEQ 0d + Launch row per sequence (Bar / Step / Cycle); SEQ 0d = SEQ 0c + a pattern change starts at the lane's own loop end (Quant Off: at once); SEQ 0c = SEQ 0b + stage 0c: steps on the exact ratio grid (no drift), every lane loops on its own length (Quant no longer holds it at the loop end); SEQ 0b = 3.5.m + sequencer stage 0b: Ratio N:D per sequence (seqmod.c: engine, Ratio N / D rows, Step Count snap), USB on the power jack dropped; 3.5.m = 3.5.l + LFO 2 / 3 stop being worked on once no mod slot is routed from them (the in-use flag stayed set until a reboot: ~0.3 %); 3.5.l = 3.5.k + piano roll Fold (Fold to notes / Scale fold: key strip double-tap cycles Off / Notes / Scale, EDIT Fold Notes / Fold Scale; drag, follow and refresh fold-aware, no phantom rows), BR pitch knob steps the shown rows in Scale fold with no end-stop dead detent / skip, pitch range 1..127 (was 24..96); 3.5.k = 3.5.j + the slice-numbered keys all read white (a black key with a slice repainted inside its row lines); 3.5.j = 3.5.i + slice numbers on the piano roll keys (Play Pad a Slicer / ChopShop: C2 = 1, one per semitone, up to the last slice); 3.5.i = 3.5.h + ChopShop attack scan: every chop on a real hit (one whole-file scan per sample, bank 2; grid chops to the nearest hit within half a step, Find / Random pick hits; the 3.5.h snap job is gone); 3.5.h = 3.5.g + ChopShop snap: every chop onto the nearest attack within a beat / 8 (bank 2); 3.5.g = 3.5.f + Find / Random 64 chops, two tumbling dice, a Chop change reuses the known tempo (no detector); 3.5.f = 3.5.e + ChopShop Tempo row (1/2, x1, x2 on the detected tempo; kept in P_SEL_BEATS); 3.5.e = 3.5.d + ChopShop Roll cue (dice, Rolling.., n chops / Fail n; Roll starts mid-range); 3.5.d = 3.5.c + stretch fixes from testers (Smooth reach 640: bass clicks; Smooth side power at joins; Smooth searches staggered by slot; Keyframe interpolated extremum values: top end) + str_bank.prof cycle counters; 3.5.c = 3.5.b + entering ChopShop sets Stretch Cyclic (asked 10-26); 3.5.b = 3.5.a + Find / Random make 32 chops (were 16) + a new sample re-scans (Random / Find re-rolled the old file's scan: zero slices); 3.5.a = 3.4.m + ChopShop (pad mode: Beats / Find / Random chops, Roll, Gate) + Stretch on Slicer pads / Clip Sync = Slice (mk_spawn, str_clip marker branch); 3.4.m = 3.4.l + Beats reads "Guess" (not "Auto"); 3.4.l = 3.4.k + a new sample clears the selection on the paths that skip FUN_0809aa94; 3.4.k = 3.4.j + Beats knob = Beats + 1 (0 Detect, 1 Auto: -1 was unreachable on glass); 3.4.j = 3.4.i + detector job reset (first run after a boot) + Detect is opt in (Beats -> Detect); 3.4.i = 3.4.h + the Waveform tick collects a finished detection; 3.4.h = 3.4.g + auto tempo: retries, shows Detect.. / ~guess / Fail n, keeps the user's edits, re-detect (Beats -> Auto), clears on a new sample */
#endif
/* 1 = a public build: named, and without the raw USB peek / poke (test_usbdev.py and test_cpu.py ask). */
#ifdef PUBLIC_BUILD
__attribute__((used)) const uint8_t release_build = 1;
#else
__attribute__((used)) const uint8_t release_build = 0;
#endif
#define VERSION     (fw_version)
#define LABEL_SIZE  0xa0                             /* the bar's labels sit one after the other */

#define DEMCR      (*(volatile uint32_t *)0xe000edfcu)
#define DWT_CTRL   (*(volatile uint32_t *)0xe0001000u)
#define DWT_CYCCNT (*(volatile uint32_t *)0xe0001004u)
#define DWT_LAR    (*(volatile uint32_t *)0xe0001fb0u)

#define BLOCKS_PER_REPORT 188    /* ~1 s of 5.33 ms blocks */

/*
 * THE READING USED TO INVERT (3.2.c and earlier). Load was busy / period, both measured wake to wake, so when
 * blocks arrived late the period stretched and the ratio FELL: a dropout with four Flanger inserts + clipper +
 * Glue + Prism read 58/78 %, while VHS at 85/99 % was clean. A low number during a dropout was the symptom, not
 * headroom. The denominator is now the NOMINAL block - the shortest period seen in the previous report window -
 * so the figure is busy time against the time the engine actually had, and over 100 % means the render did not
 * fit. Healthy readings are unchanged (nominal == actual when nothing is late), so earlier photos still
 * compare.
 *
 * THE FIGURES SPAN THE TIME BETWEEN DRAWS, not a fixed second. The bar is only written when Tools is ENTERED
 * (FUN_080c5180 runs on msg 0x66 for cell 0x40 and on msg 0xd4), so a per-second average was a stale one-second
 * sample of whenever that happened - useless for "leave Tools, play something, come back", which is the only way
 * to watch the engine under load. Average, peak and the late count now accumulate until the bar is drawn and are
 * cleared by the draw, so one look summarises everything since the last look. The displayed pair is also held, so
 * an immediate second look shows the same figures rather than going blank. Past about five minutes without a look
 * the accumulator halves itself rather than wrapping, which turns the average into a slow fade of the oldest half.
 *
 * Beside it, "+n" counts blocks whose period ran past 1.5x nominal: a boundary the task did not meet. Reading the
 * pair during a dropout says which kind it is:
 *   peak at or over 100 %      -> out of CPU, the render does not fit in a block.
 *   "+n" with peak under 100 % -> something stalled the engine (SDRAM contention, a higher-priority task).
 *   +0 and peak under 100 %    -> NOT the audio task at all. Look at sample streaming starvation instead.
 * The count accumulates until the bar is drawn and is cleared by the draw, so a dropout that happened with another
 * screen up still shows on arriving at Tools (a boot or a preset load will show one too).
 */
struct cpu_state {
    uint32_t magic;
    uint32_t woke;               /* cycle count when the task last woke */
    uint32_t sum;                /* per-mille loads this report */
    uint32_t nom;                /* nominal block, cycles: the smallest report mean seen since boot */
    uint32_t win_start;          /* cycle count when this report began */
    uint16_t n, peak;            /* measured blocks and the worst one SINCE THE BAR WAS LAST DRAWN */
    uint16_t wakes;              /* all wake-ups, measured or not; only the dead-clock check reads it */
    uint16_t win_n;              /* blocks this nominal-estimate window */
    uint16_t avg_shown, peak_shown;   /* what the bar last showed, held so a second look is not blank */
    uint8_t armed, status;
    uint8_t late;                /* late blocks since the bar was last drawn, clamped at 99 */
    uint8_t b2chk;               /* bank 2: B2_PAIR bits 0 not checked, 1 matches this image, 2 does not;
                                    B2_LOOKED and the B2_FILE verdict belong to the card loader (b2load.c) */
};
#define M ((volatile struct cpu_state *)0x2405ffd0u)
#define MAGIC 0x43505534u        /* "CPU4": bumped with the layout */
#define STATUS_NONE    0         /* nothing measured yet */
#define STATUS_OK      1
#define STATUS_NO_CLOCK 2        /* a second of wake-ups and the cycle counter never moved */
#define PERIOD_FLOOR 100000u     /* a plausible block is far longer; two interrupts queued at once are not one */


static void start(void)
{
    DEMCR |= 1u << 24;           /* TRCENA */
    DWT_LAR = 0xc5acce55u;       /* unlock (Cortex-M7) */
    DWT_CTRL |= 1u;              /* CYCCNTENA */
    M->armed = 0;
    M->status = STATUS_NONE;
    M->sum = 0;
    M->nom = 0;
    M->win_start = DWT_CYCCNT;   /* so the first report's mean is a real elapsed time, not the raw counter */
    M->late = 0;
    M->b2chk = 0;
    M->n = M->peak = M->wakes = M->win_n = 0;
    M->magic = MAGIC;
}

static char *put_uint(char *p, unsigned v)
{
    char tmp[4];
    int n = 0;
    do {
        tmp[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v && n < 4);
    while (n)
        *p++ = tmp[--n];
    return p;
}

static uint8_t b2_checked(void);
char *b2_load_code(char *p, unsigned chk);   /* b2load.c: the loader's verdict, after the "!" */

/*
 * "34/71%", "34/71%+3", "--%", or nothing before the first second - and a leading "!" (then why: b2load.c's code, as "!+2 ") while flash bank 2 is NOT the
 * payload this image was built with, so Prism, Confetti and the per-pad insert are switched off. It goes here
 * because this label is redrawn on every entry to Tools; the version text beside it is set once when the screen is
 * built (3.2.y read plain "3.2.y" with the loader's "+" sitting unseen in cpu_name). Writes at most 18 bytes.
 */
#ifdef USB_DIAG
char *usbdev_diag_text(char *p);             /* usbdev.c: "U3r2c1 +0.12%" */
#endif

#ifdef MEM_DIAG
__attribute__((unused))   /* the diagnostic's Tools bar is memdiag.c's (room in bank 1) */
#endif
char dyn_note(uint8_t *mem);     /* dynmem.c */
uint8_t *master_block(void);     /* master.c */
static void compose(char *buf)
{
    char *p = buf;
#ifdef USB_DIAG
    if (M->magic == MAGIC && b2_checked() != B2_PAIRED)
        *p++ = '!';              /* still the bank 2 mark, in front */
    usbdev_diag_text(p);         /* the USB diagnostic build shows this on TOOLS instead of the load */
    return;
#endif
    if (M->magic == MAGIC && b2_checked() != B2_PAIRED) {
        *p++ = '!';
        p = b2_load_code(p, M->b2chk);   /* why: "!+2 " = the card file is right, two writes tried (b2load.c) */
    }
    if (M->magic == MAGIC && M->status == STATUS_OK) {
        p = put_uint(p, (M->avg_shown + 5u) / 10u);
        *p++ = '/';
        p = put_uint(p, (M->peak_shown + 5u) / 10u);
        *p++ = '%';
        if (M->late) {
            *p++ = '+';
            p = put_uint(p, M->late);
        }
    } else if (M->magic == MAGIC && M->status == STATUS_NO_CLOCK) {
        *p++ = '-';
        *p++ = '-';
        *p++ = '%';
    }
    char note = b2_live() ? dyn_note(master_block()) : 0;   /* SEQ 0m.4 (dynmem.c): "NoMem" an effect is waiting for
                                                               memory it cannot get, "Skip" the boot's load was skipped */
    if (note)
        for (const char *t = note == 'S' ? " Skip" : " NoMem"; *t; t++)
            *p++ = *t;
    *p = 0;
}

#ifdef CPU_PROF
void prof_block_start(void);    /* prof.c */
void prof_block_end(uint32_t busy, uint32_t nom);
#endif

/* Replaces the audio task's queue wait (bl @0x080414e4). */
int cpu_wait(void *queue, void *item, uint32_t ticks, int peek)
{
    if (M->magic != MAGIC)
        start();
    uint32_t idle_from = DWT_CYCCNT, busy = idle_from - M->woke;
#ifdef CPU_PROF
    if (M->armed)
        prof_block_end(busy, M->nom);
#endif
    int got = fw_receive(queue, item, ticks, peek);
    uint32_t now = DWT_CYCCNT, period = now - M->woke;
    if (got != 1) {
        M->armed = 0;
        return got;
    }
    if (M->armed && period > 1000u) {
        uint32_t base = M->nom ? M->nom : period;            /* first report: as it was before, busy / period */
        if (M->nom && period > base + (base >> 1) && M->late < 99u)
            M->late++;                                       /* a block boundary the task did not meet */
        uint32_t load = busy / (base / 1000u + 1u);          /* per mille of the time the engine actually had */
        if (load > 9990u)
            load = 9990u;
        if (M->n >= 60000u) {        /* ~5 minutes without a look: forget the oldest half rather than wrap */
            M->sum >>= 1;
            M->n >>= 1;
        }
        M->sum += load;
        M->n++;
        if (load > M->peak)
            M->peak = (uint16_t)load;
        if (++M->win_n >= BLOCKS_PER_REPORT) {
            M->status = STATUS_OK;
            /*
             * The nominal block, re-estimated: this report's MEAN period. The task cannot wake more often than the
             * SAI DMA fires, so a report's mean can never fall below the true block and anything that goes wrong
             * (late blocks, a missed interrupt, catching up on a backlog) only pushes it UP. Keeping the smallest
             * mean seen since boot therefore settles on the hardware's own rate after one quiet report and is never
             * dragged down by an outlier - which a per-period minimum would be, since a task working through two
             * queued interrupts shows one very short period.
             */
            uint32_t mean = (now - M->win_start) / M->win_n;
            if (mean > PERIOD_FLOOR && (M->nom == 0 || mean < M->nom))
                M->nom = mean;
            M->win_start = now;
            M->win_n = 0;
        }
    }
    if (++M->wakes >= 2 * BLOCKS_PER_REPORT) {
        if (M->n == 0)
            M->status = STATUS_NO_CLOCK;
        M->wakes = 0;
    }
#ifdef CPU_PROF
    prof_block_start();
    now = DWT_CYCCNT;                                        /* the block starts after the profiler's own setup */
#endif
    M->woke = now;
    M->armed = 1;
    return got;
}

/*
 * Replaces the 6-byte copy of the version string into the global cell's info (FUN_0809ad74, address 0x40, the
 * `ldr; ldr; str; ldrh; strh` @0x0809ad84). dest is the info's name field. The knob screen draws that name as its
 * header from three quarters of the way across, and what does not fit wraps round to the left edge (the 3.1.H
 * photos: "Prism 1/" then the "2" at the far left), so a title is 8 characters at most.
 */
const char *master_title(void);  /* master.c: the header for a Compressor / Master FX knob page, or 0 */
int b2_ok(void);                 /* b2head.c: is flash bank 2 the payload this image was built with */

/*
 * The same answer, cached, for the audio path - b2_ok() sums the whole payload and the engine asks every block.
 * The three effects whose DSP lives in bank 2 (Prism, Confetti, the per-pad insert) call this and BYPASS
 * themselves when it is false, because the alternative is what 3.2.l did on 2026-10-10 when bank 2 was erased
 * underneath it: the engine called into 0xff, hard-faulted, and the unit boot-looped on a saved preset. An
 * advisory marker on the version label was NOT enough; a missing or mismatched bank 2 has to be survivable.
 */
/*
 * b2_ok() ALONE IS NOT ENOUGH, and that is the bug that crashed every build from 3.2.m to 3.2.r. It checks the id,
 * which is a hash of bank 2's SOURCE FILES, and a sum that the payload carries about ITSELF - so a payload linked
 * against an older cave passes both: same sources, internally consistent, and calling cave addresses that have
 * since moved. Confetti's `bl rev4_step` went to the middle of relapse_block that way.
 *
 * So bank 1 now carries the sum of the bank 2 payload it was actually LINKED against (build.sh writes it here
 * after the link), and the payload on the unit must carry the same one. A different linked binary has a different
 * sum whatever its sources say, the version gains its "!", and the three effects bypass instead of crashing.
 */
__attribute__((used)) const volatile uint32_t b2_expect_sum = 0xffffffffu;
#define B2_SUM_ON_UNIT (*(const volatile uint32_t *)0x0810000cu)

/*
 * AND THE FLASH ITSELF HAS TO READ CLEANLY (3.2.t). This chip corrects one flipped bit per 256-bit flash word
 * without telling anyone and bus-faults on two, so a marginally written payload passes every check above - the
 * bytes are right - and then kills an instruction fetch once in a while. That was the "random crash while it was
 * playing" on 3.2.s (2026-10-11): the payload written on 2026-10-10 misread about once in 700 word reads.
 * So before trusting bank 2: clear the two ECC flags, read every flash word of the payload B2_SCANS times with
 * the data cache invalidated first (a cached read never touches the flash), and refuse the lot if either flag is
 * set. At that error rate sixteen passes miss it about once in five thousand boots; one pass missed it more often
 * than not. A healthy payload costs ~0.2 ms, once.
 * Not handled, and it matters for the public loader: a word that is PERMANENTLY uncorrectable faults inside this
 * scan on every boot. NOTES has the design (a scan-in-progress mark in backup SRAM that the next boot honours).
 */
#define FLASH_SR2   (*(volatile uint32_t *)0x52002110u)
#define FLASH_CCR2  (*(volatile uint32_t *)0x52002114u)   /* bank 2's flag-clear register: no unlock, no operation */
#define FLASH_ECC   ((1u << 25) | (1u << 26))             /* SNECCERR | DBECCERR */
#define DCIMVAC     (*(volatile uint32_t *)0xe000ef5cu)   /* data cache: forget the line holding this address */
#define B2_SCANS    16
#define B2_BYTE     ((volatile uint8_t *)&M->b2chk)

/*
 * One step on b2chk: clear `clear`, set `set`, return what it held - with interrupts masked, so no other task can
 * get in between the read and the write. NOT LDREXB / STREXB (the compiler's atomic builtins, used until rc4): on
 * later units (serials from ~2001009700, rev V like the test unit) the exclusive load of this byte bus-faults -
 * PRECISERR, BFAR 0x2405FFF3 - while a plain load of it one instruction earlier is fine. JOE DIAG caught it on two
 * units (2026-10-16); why their exclusives take an error and the test unit's do not is not known.
 */
static uint8_t b2_step(uint8_t set, uint8_t clear)
{
    uint32_t primask;
    __asm volatile("mrs %0, primask\n\tcpsid i" : "=r"(primask) : : "memory");
    uint8_t old = *B2_BYTE;
    *B2_BYTE = (uint8_t)((old & ~clear) | set);
    __asm volatile("msr primask, %0" : : "r"(primask) : "memory");
    return old;
}

/*
 * 1 = bank 2 is this image's payload and reads cleanly, 0 = it is not, -1 = another task is in here right now.
 *
 * THE SCAN CAN KILL THE UNIT, and before 3.3.a it would have done so on every boot: a flash word with two bad bits
 * cannot be corrected, the read bus-faults, the fault handler resets, and the next boot reads the same word. So
 * the scan announces itself in backup SRAM first (B2_MARK, see b2.h) and takes the announcement down when it comes
 * back. A boot that finds it still up does not read bank 2 at all: unpaired, effects off, "!" on Tools - and the
 * card loader, if the file is there, erases and rewrites the bank, which is the only thing that can clear a bad
 * word. b2_rescan takes the mark down after a rewrite.
 * B2_SCANNING in b2chk is the same announcement for THIS boot, so a task that preempts another mid-scan does not
 * mistake the mark for a dead scan (b2chk starts from zero every boot - cpu_boot - where the mark does not).
 */
static int b2_paired(void)
{
    if (b2_step(B2_SCANNING, 0) & B2_SCANNING)
        return -1;
    int ok = 0;
    bkp_enable();
    uint32_t mark = *B2_MARK;
    if (mark == B2_MARK_NAMING || mark == B2_MARK_CLAIMING) {
        ok = -1;                 /* the screen task is in b2_present right now, or the loader is looking the bank
                                    over - or one of them was, when an earlier boot died there. Either way no
                                    verdict: the loader's rewrite is what clears a stuck one. */
    } else if (mark != B2_MARK_SCANNING) {
        bkp_put(B2_MARK, B2_MARK_SCANNING);
        if (b2_ok() && B2_SUM_ON_UNIT == b2_expect_sum) {
            uint32_t len = *(const volatile uint32_t *)(B2_BASE + 8u);    /* b2_ok has just range-checked it */
            FLASH_CCR2 = FLASH_ECC;
            for (int pass = 0; pass < B2_SCANS; pass++)
                for (uint32_t a = B2_BASE; a < B2_BASE + len; a += 32u) {
                    DCIMVAC = a;
                    (void)*(const volatile uint32_t *)a;              /* any read of the word checks all 256 bits */
                }
            ok = !(FLASH_SR2 & FLASH_ECC);
        }
        bkp_put(B2_MARK, 0);
    }
    b2_step(0, B2_SCANNING);
    return ok;
}

/*
 * b2chk is written from three tasks - the audio task (b2_live), the screen task (cpu_name) and the disk task (the
 * card loader) - so every change to it is one b2_step (interrupts masked), never a bare read followed by a write.
 * Two tasks that both find it unchecked may both scan; they OR in the same answer. If a marginal flash made them
 * disagree the pair bits read 3, which is not 1, so the effects stay off: the safe direction.
 */
uint8_t b2_state(void)
{
    return M->magic == MAGIC ? M->b2chk : 0u;
}

void b2_flag(uint8_t bits)
{
    b2_step(bits, 0);
}

/* Has the meter's state been set up (the audio task has run), so that b2chk means something? */
int b2_ready(void)
{
    return M->magic == MAGIC;
}

static uint8_t b2_checked(void)
{
    if (!(M->b2chk & B2_PAIR)) {
        int paired = b2_paired();
        if (paired >= 0)         /* -1: someone else is scanning, and will write the verdict */
            b2_flag(paired ? B2_PAIRED : B2_UNPAIRED);
    }
    return M->b2chk & B2_PAIR;
}

int b2_live(void)
{
    if (M->magic != MAGIC)
        return 0;                /* before the meter's first block there is no b2chk to hold a verdict: not yet */
    return b2_checked() == B2_PAIRED;
}

/*
 * Is this image's payload in bank 2? The question the NAME LISTS ask when they are registered, which is while the
 * app is being built - long before the meter is up, so b2_live() would only say "not yet". No ECC passes (that is
 * b2_live's job, and it decides whether anything RUNS); this only decides what the lists call the three effects.
 * The read sits behind a mark of its own (b2.h: B2_MARK_NAMING), so a bank 2 that cannot be read is "not there"
 * from the second boot on instead of a fault on every one. This runs in the screen task, as the app is built.
 * A unit with no payload - someone copied BLACKBOX.bin to the card and nothing else - then shows "---" where
 * Prism, Confetti and the insert types would be, the way stock marks its own unused delay type, instead of
 * effects that can be chosen and do nothing. The places stay, so a preset saved with one keeps its value.
 */
int b2_present(void)
{
    bkp_enable();
    uint32_t mark = *B2_MARK;
    if (mark == B2_MARK_SCANNING || mark == B2_MARK_NAMING || mark == B2_MARK_CLAIMING)
        return 0;                /* a read of bank 2 never came back (or one is under way): do not add another */
    bkp_put(B2_MARK, B2_MARK_NAMING);
    int ok = b2_ok() && B2_SUM_ON_UNIT == b2_expect_sum;
    bkp_put(B2_MARK, 0);
    return ok;
}

/*
 * Once per boot, from fault.c's instrument_boot (so before any audio block): forget the meter's state, b2chk with
 * it. This RAM is not cleared by a reset, and until 3.3.a nothing cleared it - so after a restart without a power
 * cycle (a crash, or an install with the unit left on, as on 2026-10-11) the new boot inherited the old one's
 * "bank 2 is paired, and the loader has looked". A new image with a new payload would have run the old one.
 */
void cpu_boot(void)
{
    M->magic = 0;
}

/* The card loader has just rewritten bank 2: forget the old verdict and scan what is there now. */
int b2_rescan(void)
{
    bkp_enable();
    bkp_put(B2_MARK, 0);         /* what an earlier boot's scan died on has just been erased */
    int ok = b2_paired() > 0;
    if (ok) {
        b2_step(0, B2_PAIR);
        b2_flag(B2_PAIRED);
    }
    return ok;
}

void cpu_name(char *dest)
{
    const char *from = master_title();
    char *p = dest;
    if (!from)
        from = VERSION;
    while (*from && p < dest + 8)
        *p++ = *from++;
    /* Until SEQ 0m.1 a "!" (bank 2 not paired) and the card loader's verdict followed the version here. Neither
       showed where it mattered: the version is set when Tools is built, before the loader looks, and every name
       now fills the eight characters ("SEQ 0m.1", "JOEBOX 3"). The Tools load readout carries both, and more
       (compose, b2load.c's b2_load_code). */
    *p = 0;
}

/*
 * Replaces the Tools refresh's call that sets the free-space label (bl FUN_080a3dec @0x080c52a4): the empty label
 * before it in the bar gets the load. GUI task.
 */
void cpu_ram_label(uint8_t *space_label, const char *space);

#ifdef MEM_DIAG
void mem_labels(uint8_t *space_label);   /* memdiag.c, bank 2 */
#endif
void cpu_tools(uint8_t *space_label, const char *space)
{
#ifdef MEM_DIAG
    fw_label_set(space_label, space);
    if (b2_live())
        mem_labels(space_label);
    else
        fw_label_set(space_label - LABEL_SIZE, "! no bank 2");
    return;
#endif
    char buf[32];                /* "!+F2S 100/100%+99 NoMem" at the most */
#ifdef RAM_SHOW
    cpu_ram_label(space_label, space);
#else
    fw_label_set(space_label, space);
#endif
    if (M->n) {                  /* close off the period being reported BEFORE composing it, not after */
        M->avg_shown = (uint16_t)(M->sum / M->n);
        M->peak_shown = M->peak;
        M->sum = 0;
        M->n = M->peak = 0;
    }
    compose(buf);                /* reads avg_shown / peak_shown / late */
    M->late = 0;                 /* drawn: the next look reports only what happens from here */
    fw_label_set(space_label - LABEL_SIZE, buf);
}

#ifdef RAM_SHOW
/*
 * RAM_SHOW (stage 0c sizing): the SD free-space label shows the SDRAM pool instead. The firmware's one pool runs from
 * 0xc0000000 to 0xc4000000: permanent buffers bump up from the bottom (FUN_0804436c, pointer at 0x2400008c), the
 * heap that holds samples grows down from the top (FUN_08044404, pointer at 0x24000088). "F" = free between them,
 * "S" = the heap (samples and the like), "P" = permanent, all in MB with one decimal.
 */
typedef int (*snprintf_fn)(char *buf, unsigned n, const char *fmt, ...);
#define fw_snprintf ((snprintf_fn)FN(0x080c89f4))
#define POOL_LOW  (*(volatile uint32_t *)0x2400008cu)
#define POOL_HIGH (*(volatile uint32_t *)0x24000088u)

static unsigned tenths(uint32_t bytes)
{
    return (unsigned)((bytes / 1024u * 10u + 512u) / 1024u);      /* MB x 10, rounded */
}

void cpu_ram_label(uint8_t *space_label, const char *space)
{
    (void)space;
    char buf[32];
    uint32_t lo = POOL_LOW, hi = POOL_HIGH;
    unsigned f = hi > lo ? tenths(hi - lo) : 0, s = tenths(0xc4000000u - hi), p = tenths(lo - 0xc0000000u);
    fw_snprintf(buf, sizeof buf, "F%d.%d S%d.%d P%d.%d", (int)(f / 10), (int)(f % 10), (int)(s / 10), (int)(s % 10), (int)(p / 10), (int)(p % 10));
    fw_label_set(space_label, buf);
}
#endif
