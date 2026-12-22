# HANDOFF: GEN 1d = GEN 1c merged onto SONG 0n7 (2026-12-22)

Worktree `E:\bbox mod\BBox-seq-gm`, branch `seqmod-gen-song`, base 7165267 (SONG 0n7), merged `seqmod-gen2` 21ca570 (GEN 1c).
State: committed locally (see git log), unit-tested by Roi 2026-12-22: all working. Nothing pushed. PC build with GCC 15.2.1 (toolchain/xpack-arm-none-eabi-gcc-15.2.1-1.1/bin on PATH).

## Numbers (PC build)
- Bank 1 `.cave` 56,331 of 56,712 B: 381 B free (0n7: 101; the plain merge overflowed by 151 B).
- Bank 2: `.b2head` 16 + `.bank2` 190,196 B; BBEXTRA.BIN 190,240 B; B2_ID 0x15d7e681 (new id).
- BLACKBOX.bin (seqmod set) 785,027 B, sha256 1b0385810ba8074b.
- SDRAM: DYN_END unchanged 0x4e010.

## What the merge did
- Conflicts: build.sh (source lists), patch_targets.txt, cpu.c (version "GEN 1d"), savexml.c (both saves), fast.list, test_b2_calls.py, test_b2load.py (EOL churn only: kept 0n7's).
- GEN pattern B-D table moved from seqpage's tail (sat on PadMod 0x43e00 and the Macro Matrix 0x43f00) to the tail of the LFO block: GEN2_OFFSET = (0x56800+0x37800+0x1000-0x874) & ~7 (gen.h). lfo.h asserts lfo_state (0x59c) stays below. master.c clears both GEN magics at boot.
- ps_tick body moved to bank 2: src/pianostrip2.c (ps_tick_b2); struct strip and ids in src/pianostrip.h. Bank 1 ps_tick = `mem && b2_live()` then call. Bank 2 not live: no strip, stock page.
- Restored 0n7's LF line endings in scales.h / scales2.c (GEN 1c's commit had flipped them to CRLF).
- Carried the three uncommitted test edits of BBox-seq-merge as copies: fast.list, test_lfo.py, test_macro_matrix_save.py (that tree untouched).

## Tests
- New: test_sdram_layout.py (no two owners share a byte, DYN_END fixed; mutation-checked), test_pianostrip_nob2.py (bank 2 off).
- `./check.sh --fast`: 31/31 after dropping test_pianostrip.py (see below). test_lfo.py (0n7 fix) passes.
- Full check.sh: failures all also fail on 0n7 or GEN 1c alone (numpy missing for test_clipsel, macro_params/morph/sources, duck, prism, discokit, test_layout's env2_dsp line), except test_layout's genpage2 GEN_PAGE_OFFSET line (GEN 1c, not run before). test_confetti/munchi/relapse/savexml produced no log on this PC.
- test_pianostrip.py: stale for GEN (EDIT now opens the GEN page; "BACK with nothing open" fails on GEN 1c alone). Not in fast.list.
- test_gen_save.py: second save compared without `src="env2"` modsource rows (an Env 2 load adds slot 1 rows in the rig; not GEN's; worth a look in the macro/env2 tree).

## Unit result
Roi, 2026-12-22: GEN 1d works on the unit (flash-gen-1d: BLACKBOX.bin sha256 1b0385810ba8074b, BBEXTRA.BIN 014b9848c952d4e9).

## Extra checks done after the first handoff
- test_prism: stale expected number (0x13110; real permanent block is 0x16910 = DYN_END - DYN_FIRST). Fails on 0n7 too.
- test_discokit: 58 vs 95 modsource rows = Env 2 rows added by the first save after a load; stable afterwards (4 rounds, file size constant). Fails on 0n7 too.
- test_pianostrip.py updated: EDIT opens the GEN page; back in fast.list. Fast set 32/32.

## Next
1. Live GEN playback builds on this branch (seqmod-gen-song): bank 1 has 381 B free, GEN B-D table at LFO tail (gen.h), no free SDRAM left in the LFO tail beyond 496 B.
2. Update the stage plan status table. Push only if Roi asks.
