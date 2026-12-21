# Handoff — `seqmod-merge` (`SONG 0n4`, Unit-Tested)

- **Worktree:** `E:\bbox mod\BBox-seq-merge`
- **Branch:** `seqmod-merge` (committed locally — **not pushed**).
- **Status:** **`SONG 0n4` UNIT-TESTED AND APPROVED BY ROI (2026-12-21)** (binaries in `E:\bbox mod\flash-song-0n4`).
- **Known-good fallbacks:** `SONG 0m` (`E:\bbox mod\flash-song-0m`), `SONG 0l2` (`E:\bbox mod\flash-song-0l`).

## What Is Included in `SONG 0n4` (on top of `SONG 0m`)
- **PadMod popup (`src/padmod2.c`, `src/pianostrip.c`, `test_padmod.py`):**
  - Second press on `INFO` closes the popup cleanly and marks `PadView` dirty (`view[W_DIRTY] = 1`).
  - `BACK` key interception removed so `BACK` behaves as stock.
- **Merged `LFO` page + `FX` tab (`src/env2.h`, `src/env2_ui.c`, `src/chopmode2.c`, `src/lfo.c`, `test_env2.py`):**
  - `LFO` (Page 2): `...` header button opens `Beat | Trig | LFO 2 | LFO 3` strip; left half = LFO 1 (`Waveform`, `Rate` `0x9`/`0xa` synced via `Beat`, `Depth`), right half switches between LFO 2 and LFO 3.
  - `FX` (Page 3): `LFO+` tab renamed to `FX` on `PadView` (real 4x4 pad grid, waveform button, pad name, Play button); turning `INSERT` dynamically updates knobs (`Off`, `Phaser`, `Flanger`, `Gate`, `Transient`). Granular keeps `Gran`.
- **Mod Matrix destinations (`src/master.c`, `src/env2_dsp.c`, `src/lfo2.c`, `src/insert.c`):**
  - `2 Rate` (`0x1aa`), `3 Rate` (`0x1ae`, smooth `±4 octaves`), Insert `Depth` (`0x1ba`), and Insert `Mix` (`0x1be`) open PadMod popup on `INFO` and respond to all mod sources via `env2_mod_sum_b2`.
- **LFO 2 & LFO 3 Rates (`src/lfo.h`, `src/lfo.c`, `src/lfo2.c`, `test_lfo.py`):**
  - 24 synced divisions (`32 bar` down to `1/64T`, including dotted `1/2.`, `1/4.`, `1/8.`, `1/16.`, `1/32.`, `1/64.`) + 4 block-rate audio Hz entries (`20 Hz`, `40 Hz`, `60 Hz`, `80 Hz`) = 28 entries total on both LFO 2 and LFO 3.

## Build & Memory Stats (`SONG 0n4`, PC build, ARM GCC 15.2.1, `BANK2_NEW=1`)
- **Bank 1 (`.cave`):** `56,423 / 56,712 B` (**`289 B` free**)
- **Bank 2:** `.b2head 16 B` + `.bank2 170,892 B` (`BBEXTRA.BIN` **`170,912 B`**, `B2_ID = 0x4b632921`)
- **SDRAM:** `DYN_END = 0x4e010` (unchanged)
- **Images (`E:\bbox mod\flash-song-0n4`):**
  - `BLACKBOX.bin` (seqmod): `785,123 B`, `sha256 c38bb8d53eb5e560`
  - `BBEXTRA.BIN`: `170,912 B`
- **Memory map sync:** `patch_targets.txt` verified (`0 failures`). Sync Bank 1 / Bank 2 memory map (`https://claude.ai/artifact/FWtjhTWc83H4sWBU5CPxik`) with PC GCC 15.2.1 sizes: `.cave = 56,423 B (289 B free)`, `BBEXTRA.BIN = 170,912 B`.

## Open Items / Next Thread
- Fix 4 remaining old-index (`rate=8`) timing assertions in `test_lfo.py` so `test_lfo.py` is 0 failures.
- Optional: dotted values on stock LFO 1 (`0xa`) if desired later.
- Existing open items (separate):
  - `BBox-seq-gen` (`seqmod-gen2`) GEN Rhythm page WIP.
  - Allami over MIDI 12-TET bug from `PTCH 0f1`.
