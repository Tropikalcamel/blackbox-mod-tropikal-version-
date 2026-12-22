# HANDOFF - GEN build 1 (rhythm tab + rhythm engine + Bake), 2026-12-17 19:55 Berlin

Thread "Integrate GEN engine into firmware". Nothing of the firmware code is written yet.

## State
- Worktree E:\bbox mod\BBox-seq-gen, branch **seqmod-gen2** (Roi created), at fxmat 6639a5e (LFO tick moved to bank 2 + PTCH 0f1 name).
- Baseline PC build (GCC 15.2.1): bank 1 55,791 (921 free), bank 2 161,696, id 0x8ccfdc2b. `./check.sh --fast` 14/14 pass.
- Uncommitted in the worktree (test tooling only): check.sh (--fast, copied from BBox-seq-pitch), tests/test_b2_calls.py (reviewed ALLOW list + lfo_tick entry), fast.list (new). firmware/BLACKBOX-3.1.9.bin copied in (gitignored; new worktrees need it).
- From the VM, git needs: `git --git-dir=BBox-seq/.git/worktrees/BBox-seq-gen --work-tree=BBox-seq-gen ...` (Windows gitdir paths).

## Decisions (Roi)
- Order: Bake first, then Live player. Build 1 = RHY tab only + rhythm engine + Bake; then pitch, Live, MUT/DRIFT (stage 2, plan HANDOFF-mutant.md).
- GEN screen: 4 tabs RHY | PIT | PIT2 | SETUP, 12 slots each (3 rows x 4; a row = the 4 knobs' group, orange outline, tap a row to move). Header on ALL tabs: Coupling pop-up button (7 modes) + Dyn fader. Visual above sliders. Colours Dum green, Tak blue, Clap orange (lanes + names). Small fader thumb on thin track.
  - RHY: Dum Dens/Sprd/Rot/Drive; Tak Dens/Sprd/Rot/Life; Clap, Grid sliders; Grouping button (pop-up: default/alt1/alt2 for the meter, GRP table); N:D button (pop-up N, D live + Length locked = Step Count snap rule seqmod_unit/seqmod_snap, max 64). Drive shown in Dum lane: bar height = accent, dim = prob<100, dots = ratchet.
  - PIT: Stability, Evolve, Range, Gravity / Wire, Ornament, Intiqal, Legato (Legato+Portamento merged = note character, overlap now, slide later) / Lock, Decay (= note length), Octave, Reseed pitch button. Scale = small "Rast D (Keys)" label, from Keys.
  - PIT2: Evolve mode, Range mode, Direction, Motif / Phrase, Chords (tick), Follow / Reseed rhy, Reseed all. (Clap pitched, Pitch on, Clap octave up dropped.)
  - SETUP: Bake to (pattern A-D) + Mode (Replace/Merge) buttons, info lines, Dum/Tak/Pit seed + Bar sliders, BAKE, Reseed all. No Undo.
- GEN length max 64 (final). Meter = the sequence's Ratio N:D (one source).
- Entry: GEN replaces the roll header's EDIT button (all 7 EDIT entries already on the roll strip; Fold Notes/Scale can go into the strip's Fold box).
- Bake writes notes + pitch, vel, length, ratchet (+0x14), PLAY % (+1 cond from prob), then returns to the piano roll.
- Storage: **B** = own SDRAM storage per sequence + own readable XML attributes (savexml.c writer + a new load hook). No registry ids (only ~10-20 truly free of 500; see below). Copy/paste of a sequence won't carry them at first.

## Traces (disassembly of 3.1.9, NOT unit-tested)
- EDIT button: roll view ctor ~0x080C0480..0x080C0780; label via fw_label 0x080A3DEC from literal 0x080C0880 -> "Edit" @0x080CF4A8 (literal used only there); id 0x27 at r5+0x8d0; placed via 0x080C5040. Siblings Event 0xcc, 0xe6, 0xe7, 0x119, 0x11c. Plan: repoint literal to "GEN" (data patch) + intercept id 0x27 click in pf_view_msg (pianofold.c, already hooks FUN_080C0A40).
- Event store: UI list = fw_cell(APP,ref,layer)+0x18; insert sorted 0x08063B28 (cap 512/pattern), set-by-id 0x08063B38, delete 0x08063C08, get i-th 0x08063D08, clear 0x08063CC0; engine copy 0x0804C798 add/update by id, 0x0804C7E8 delete; then msg 0x66 via 0x080B5758 + APP+0x8CC4 dirty (pattern = ratchetui2.c). Loader: id 0, start = step*960.
- New-note id: NOT found for UI adds. Engine recorder uses rec[+8]++ (0x0806F6D2). Working idea: max id in pattern + 1; verify.
- Param ids: free runs by literal scan 0x169-16a, 0x171-173, 0x1a2-1a4 (+ <0x100: 0x81, 0xb3, 0xed); 0x1aa-1ac LFO computed, 0x1bc-1bd theme/groove, 0x1c3-1c5 Gate are NOT free. Global store 85/96.
- Macros page model: macropage2.c = one custom-drawn widget (bank 2), stand-ins ~130 B bank 1.

## Next (build 1)
1. Trace savexml.c's sequence element write + the loader for the sequence element (where to read GEN attrs), and where per-sequence SDRAM state lives (seqmod state 4 KB block, master.c offsets).
2. Code: GEN state struct per sequence (bank 2), defaults, save/load attrs; EDIT->GEN label + click; GEN page widget (RHY tab only) in bank 2; rhythm engine gen_engine.c (cloud /mnt/project-files/bbmod-gen/port/src/) into bank 2; Bake into the chosen pattern; return to roll.
3. Tests: engine golden on ARM (emulator), Bake writes N events with right fields, save/load round trip, b2 guards, param_ids unchanged. Emulator picture of the real page (rule 2).
4. Update memory-map doc (rule 11) with the label patch + any stand-in.

## Files
- Mocks (composed, PIL): /mnt/project-files/bbmod-gen/mock/gentab/ (gen-tab1-v5, gen-tab2-pitch-v5, gen-tab3-pit2-v4, gen-tab4-setup-v2, gen-popup-coupling/-grouping/-nd-v2). Script: gentab/script/gentab.py + gm.py (needs fontfile.py staged from BBox-seq-gen/host/fonts and the 3.1.9 bin).
- Engine: /mnt/project-files/bbmod-gen/port/src/gen_engine.c/.h (rhythm, 400/400 golden host); pitch src51/.
- Memory note: bbmod-gen-port.
