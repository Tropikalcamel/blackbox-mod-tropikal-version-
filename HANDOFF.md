# Handoff — `seqmod-merge` (`SONG 0m`, Unit-Tested)

- **Worktree:** `E:\bbox mod\BBox-seq-merge`
- **Branch:** `seqmod-merge` (merge of `0b2aca0` `SONG 0l2` + `6639a5e` `PTCH 0f1`; committed locally — **not pushed**).
- **Status:** **`SONG 0m` UNIT-TESTED AND APPROVED BY ROI (2026-12-21)** (binaries in `E:\bbox mod\flash-song-0m`).
- **Known-good fallbacks:** `SONG 0l2` (`E:\bbox mod\flash-song-0l`), `PTCH 0f1` (`E:\bbox mod\flash-seq-PTCH 0f1`).

## What Is Included in `SONG 0m`
- **From `SONG 0l2` (`0b2aca0`):**
  - `pianofold.c` moved to Bank 2 (`src/pianofold2.c`).
  - Env 2 (`src/env2.h`, `src/env2.c`, `src/env2_dsp.c`, `src/env2_ui.c`, `test_env2.py`), IDs `0x164, 0x165, 0x167..0x16a`, smart cell store sizing (`env2_cell_alloc` 112 pad / 64 seq), `ENV2` source replacing `EXP2`.
  - Bank 2 flash/cache/DSB fix + `B2_DIAG` (`0x388003d4`) in `src/b2.h`, `src/b2load.c`, `src/cpu.c`.
  - PadMod 8x12 `INFO` popup (`src/padmod*`, `src/strip*`, `src/keystrip2.c`, `test_padmod.py`).
- **From `PTCH 0f1` (`6639a5e`):**
  - Glide (`src/glide.h`, `src/glide.c`, `src/glide2.c`, `src/glide_thunk.S`, `src/duck_thunk.S`, `src/filter.c`, `test_glide.py`), IDs `0x16c, 0x16e`.
  - Allami tables embedded in Bank 2 (`src/allami_data.c`), Keys store read in `src/tune2.c`, second-engine ratio hooks `0x08065472`/`0x080657FE`, `tune_ratio(..., note)` in `r3`.
  - `lfo_tick` moved to Bank 2 (`src/lfo.h`, `src/lfo2.c`).
- **Merge tooling & tests:**
  - `check.sh --fast` + `fast.list` (19 suites, skips slow FX/XML and known environmental suites).
  - Updated `test_lfo.py` for Env 2 params/defaults + 112-slot hooks (`19/19` fast suites passing).
  - Updated `tests/test_b2_calls.py` allow-list (`lfo_tick` + reviewed 2026-12-17 entries).

## Build & Memory Stats (`SONG 0m`, PC build, ARM GCC 15.2.1, `BANK2_NEW=1`)
- **Bank 1 (`.cave`):** `56,083 / 56,712 B` (**`629 B` free**)
- **Bank 2:** `.b2head 16 B` + `.bank2 169,796 B` = `169,812 B` (`BBEXTRA.BIN` **`169,824 B`**, `B2_ID = 0x641cf987`)
- **SDRAM:** `DYN_END = 0x4e010` (`ENV2_OFFSET = 0x4a810..0x4e010`, `glide_tab` in `MIX_OFFSET + 0xb60`, pad store cap 112 slots)
- **Images (`E:\bbox mod\flash-song-0m`):**
  - `BLACKBOX.bin` (seqmod): `784,779 B`, `sha256 b7206e7a00c850ec`
  - `BBEXTRA.BIN`: `169,824 B`
- **Memory map sync:** `patch_targets.txt` verified (`0 failures`). Sync Bank 1 / Bank 2 memory map (`https://claude.ai/artifact/FWtjhTWc83H4sWBU5CPxik`) with PC GCC 15.2.1 sizes: `.cave = 56,083 B (629 B free)`, `BBEXTRA.BIN = 169,824 B`.

## Open Items / Next Thread (`LFO change`)
- Next work: `LFO change` on top of `SONG 0m` (`seqmod-merge` in `E:\bbox mod\BBox-seq-merge`).
- Existing open items (separate):
  - `BBox-seq-gen` (`seqmod-gen2`) GEN Rhythm page WIP (uncommitted, based on `6639a5e`).
  - Allami over MIDI 12-TET bug from `PTCH 0f1` (`BBox-seq-pitch/HANDOFF-pitch-0f.md`).
