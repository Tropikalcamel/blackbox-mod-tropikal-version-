# HANDOFF: seqmod-pitch after 0d (2026-12-17 11:55 Berlin)

## State
- Worktree E:\bbox mod\BBox-seq-pitch, branch seqmod-pitch (base c898913 SONG 0j). ALL UNCOMMITTED.
- Build 0d (package flash-pitch-0d): bank 1 56,699 (13 B free), bank 2 160,736, B2_ID 0xbb98f657. check.sh 80 suites clean.
- Unit (Roi): glide works; Allami works on Keys for single-sample pads; label "Allami n/a" when the Keys scale/root has no table (557/972 pairs exist), e.g. Bayati Shuri.
- Memory-map doc NOT updated for glide/0b-0d. Stage plan not updated. Not committed (ask Roi; give commands, Roi runs them).

## Done in 0a-0d
glide.[ch] (bank 1 stand-ins), glide2.c, glide_thunk.S, duck_thunk pre-pass, hooks in patches/seqmod.py (0x0805864C glide_retune_thunk, 0x0805892A glide_start_thunk, render 0x080570b2/0x0805743a), ids 0x16c/0x16e, pad store 96/96 FULL.
Allami embedded in bank 2 (allami_data.c from gen_allami_data.py), tune2.c reads Keys store app+0x3038 directly (keys_get, root=(v+9)%12), nk = r0%12. Tests: test_glide, test_tune2 (5b all 106x12), test_tune_boot.

## Open bugs (Roi's unit reports)
1. Granular and single-sample from MIDI (ch 12): no tuning (SCL also? Roi says SCL ok on MIDI; unclear). Multisample via MIDI is tuned.
2. Multisample pads (factory + Roi's own): Allami quarter tones one key low (Bayati D: D# -42, C gets B's -43; E reads +15). ALLAMI.BIN is CORRECT (Bayati D: E -45, B -43). Single-sample on Keys is right.

## Trace so far (disassembly only, not unit-tested)
- Stock ratio fn 0x0805f6b8 callers: 0x0805864c, 0x0805892a (hooked, both in voice start 0x08058548; r0 = note([sp+0x10]) - pad+0x554 (0->60)); UNHOOKED 0x08065472 (in 0x08065290) and 0x080657fe (in 0x08065550; callers 0x08065a9a, 0x08066b9a, 0x08066cf2). There r0 = [sp+0x40]/[sp+0x64] - root (default 0x3c). Likely Granular/second engine.
- 0x0805f728 (render) callers: 0x080570b2, 0x0805743a (hooked), unhooked 0x0805805e, 0x080589f2, 0x08064b0a, 0x080653b6, 0x080654be, 0x0806577e, 0x08065860, 0x08066524.
- Multisample: zone root not seen at hooked sites; where the zone offset is added is NOT traced. Hypothesis (unproven): note reaching r0 is zone-relative.
- Second engine voice struct differs (+0x24c/+0x250/+0x254): glide slot voice+0xa8+0x58 not valid there.

## Next (Roi chose "B": tuning + glide everywhere, move code to bank 2 as needed)
- 0e: redirect 0x08065472 / 0x080657fe to tune_ratio (0 B), confirm root operand; test that every bl 0x0805f6b8 is patched.
- 0f: multisample shift: trace zone offset, pass absolute note.
- 0g: glide on second engine: trace its voice layout, thunks; free bank 1 by moving code to bank 2.
- Update memory-map doc with every hook change. Ear test by Roi.
Disassembler: capstone script (cloud /tmp/w/d.py, gone): base 0x08040000, firmware/BLACKBOX-3.1.9.bin in worktree.
