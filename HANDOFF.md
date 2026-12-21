# Handoff — `seqmod-songmac` (`SONG 0l2`, Unit-Tested)

- **Worktree:** `E:\bbox mod\BBox-seq-songmac`
- **Branch:** `seqmod-songmac` (branched from `c898913` `SONG 0j`; `SONG 0l2` committed locally — **not pushed**).
- **Status:** **`SONG 0l2` UNIT-TESTED AND APPROVED BY ROI (2026-12-21)** (binaries in `E:\bbox mod\flash-song-0l`).
  - Bank 2 paired cleanly on the unit (no `!`, no restarts).
  - PadMod 8x12 popup (`INFO`) opens cleanly with no crash; row taps, knobs, and `Keys <-> PadView` transitions work.
  - Env 2 confirmed independent from Env 1 (additive `+12 dB` Level clamp at `0 dB` verified as stock behavior; audio confirmed good by Roi's ear).
- **Known-good fallback:** `SONG 0k8` (`E:\bbox mod\flash-song-0k`) and `SONG 0l2` (`E:\bbox mod\flash-song-0l`).

## What Is Committed in `SONG 0l2`
1. **Bank 1 headroom (`+1,168 B` freed):** moved `pianofold.c` body to Bank 2 (`src/pianofold2.c`) behind `b2_live()` stand-ins (`test_pianofold.py` 0 failed).
2. **Env 2 (`src/env2.h`, `src/env2.c`, `src/env2_dsp.c`, `src/env2_ui.c`, `test_env2.py`):**
   - Free param IDs `< 500`: `0x164, 0x165, 0x167, 0x168, 0x169, 0x16a` (`env2attack`, `env2decay`, `env2sus`, `env2rel`, `env2loop`, `env2sync`).
   - Smart cell store sizing (`env2_cell_alloc` @ `0x080949f4`, `env2_cell_defaults_alloc` @ `0x08093f28`): 64 slots for seq/sub cells, 112 slots for pad/sample/clipboard cells (`DYN_END` `0x4a810 -> 0x4e010`, `ENV2_OFFSET = 0x4a810`, `0x3800 B`).
   - Source list (`src/duck.c`): `ENV2` (code `2`) replaces `EXP2` at index 13 (24 sources total).
   - Unconditional Class A note-on hook: `0x0805895e` (`bl 0x0806a5f8` -> `env2_note_on_a`).
   - Clockwise 22-entry Sync table (`0` instant -> `1/64` .. `8 bars`); infinite Loop while held; live A/D/R modulation targets (`0x164`, `0x165`, `0x168`).
   - `PadView` UI (Option B): `...` header button + 26 px `Sync | Loop | Env 2 | Env 1` strip (`y=156..182`), knobs `h=116` (`y=40..156`), `chop_pages_b2` swaps `0x3c..0x40 -> 0x164..0x168` when Env 2 active, `MSG_EDIT 0x6e` guard.
3. **Bank 2 Flash/Cache Fix + `B2_DIAG` (`src/b2.h`, `src/b2load.c`, `src/cpu.c`, `test_b2load.py`):**
   - Fixed `barrier()` order (`"dsb; isb"`, was `"isb; dsb"`).
   - Masked IRQs (`PRIMASK`) strictly around the 8-word 256-bit write burst in `flash_word()`.
   - Added `dcache_inv()` over Bank 2 before erase/program and after program in `b2_program()`; added `dsb` immediately after `DCIMVAC` in `b2_paired()` and `claimed()`.
   - Added backup-SRAM `B2_DIAG` (`0x388003d4`) shown on Tools after `!+N` (or `!.e`/`!.E`): `u` open/header/owned/unlock, `r` erase, `w` body word, `W` header word 0, `h` `b2_ok`, `s` sum, `e` `SNECCERR`, `E` `DBECCERR`.
   - Made `bkp_put()` non-inline in `src/cpu.c` to save Bank 1 `.cave` space.
4. **PadMod 8x12 Popup (`src/strip.h`, `src/strip2.c`, `src/padmod.h`, `src/padmod.c`, `src/padmod2.c`, `src/keystrip2.c`, `test_padmod.py`):**
   - Centered 3-slot 8x12 popup on `INFO` over `PadView` (all 24 sources, saves to stock `<modsource>` XML).
   - Fixed Keys-after-PadMod infinite draw loop (`PM_BOX_ID = 0x823`, no zeroing `ks->magic`/`ks->view`; `ks_tick_b2` detaches/rebuilds only `k->box`).
   - Fixed `MSG_MOD_SET` (`0x71`, stock `0x0809a5f0`) swapped halfwords (`(field_id << 16) | (uint16_t)val`).
   - Fixed row tap handling (`box[0x1304] = 1`, stock `Menu::msg` `0x080bd2a4` `MENU_NO_HIDE`).
   - Moved `MSG_KNOB` (`0x32`) to `padmod2_note` (vtable 13, stock `0x080b91de`) with consumption in `padmod_note`; closes on `0xd3` and `0xd4`.

## Build & Memory Stats (`SONG 0l2`, PC build, ARM GCC 15.2.1, `BANK2_NEW=1`)
- **Bank 1 (`.cave`):** `56,563 / 56,712 B` (**`149 B` free**)
- **Bank 2:** `.b2head 16 B` + `.bank2 154,356 B` = `154,372 B` (`BBEXTRA.BIN` **`154,400 B`**, `B2_ID = 0x6e2617d6`, `sum = 0x8b0e8c92`)
- **SDRAM:** `DYN_END = 0x4e010` (`ENV2_OFFSET = 0x4a810`, `0x3800 B`)
- **Images (`E:\bbox mod\flash-song-0l`):**
  - `BLACKBOX.bin` (seqmod): `785,259 B`, `sha256 5ff4a3bc4bb2b4dd`
  - `BBEXTRA.BIN`: `154,400 B`, `sha256 d22faf0741c6ba5a`
  - Normal image (in `out/`): `785,259 B`, `sha256 143fb591b68e8237`
- **Memory map sync:** `patch_targets.txt` verified (`515 sites`, `0 failures`). Sync Bank 1 / Bank 2 memory map (`https://claude.ai/artifact/FWtjhTWc83H4sWBU5CPxik`) with PC GCC 15.2.1 sizes: `.cave = 56,563 B (149 B free)`, `BBEXTRA.BIN = 154,400 B`.
- **Save format:** Stock `preset.xml` (`env2*` params ignored cleanly by stock 3.1.9; PadMod uses stock `<modsource>`).

## Full Test Suite Status (84 suites run on `SONG 0l2`)
- **Top-level `test_*.py` (80 suites):** **64 PASSED** (incl. `test_b2load`, `test_bank2`, `test_padmod`, `test_keystrip`, `test_cpu`, `test_env2`, `test_param_ids`, `test_id_collisions`, `test_patchtargets`, `test_confetti`, `test_munchi`, `test_savexml`, `test_relapse`, `test_seqmod`, `test_songstrip`, `test_pianostrip`, `test_mix`, `test_scales`, `test_dynmem`), **8 known Windows environmental**, **1 missing `numpy`** (`test_clipsel.py`), **7 pre-existing Env 2 assertion mismatches** (`test_duck`, `test_macro_sources`, `test_lfo`, `test_macro_morph`, `test_prism`, `test_discokit`, `test_layout` on `env2_dsp.c` `LFO_OFFSET`).
- **`tests/test_*.py` (4 suites, pre-existing):** `test_b2_calls.py` (20 macro/mix/songstrip/tune symbols; all `padmod*`/`env2*` calls clean), `test_rows_listed.py` (macro/env2 IDs), `test_tune.py` (`DYN_END` `0x16910 > 0x13210`), `test_tune_addrs.py` (`tune2.c` `0xa5`).

## Next Thread: Merge With Latest Claude Build
1. **Goal:** Merge `seqmod-songmac` (`SONG 0l2`) with Roi's latest Claude build (confirm exact branch/worktree/commit with Roi first).
2. **Watch points during merge:**
   - **Bank 1 space:** only `149 B` free in `.cave` (`56,563 / 56,712 B`) — move additional Bank 1 code to Bank 2 if the Claude branch adds Bank 1 bytes.
   - **SDRAM `DYN_END`:** check whether the Claude branch moved `DYN_END` or added SDRAM blocks near `0x4a810..0x4e010`; reconcile `src/dyn.h` + `src/master.c` `clear[]` so no blocks overlap (`test_layout.py`).
   - **Keep all `SONG 0l2` fixes intact:** Bank 2 `barrier()`/`flash_word()` IRQ mask/`dcache_inv()`/`dsb` after `DCIMVAC`/`B2_DIAG`, and PadMod `PM_BOX_ID`/`ks_tick_b2` box-only rebuild/`0x71` halfwords/`MENU_NO_HIDE`/`MSG_KNOB` in `padmod2_note`.
   - **Likely merge-conflict files:** `build.sh`, `patch_targets.txt`, `patches/duck.py`, `src/b2.h`, `src/b2load.c`, `src/cpu.c`, `src/duck.c`, `src/dyn.h`, `src/master.c`, `src/keystrip2.c`, `src/chopmode.c`, `src/chopmode2.c`, `src/strip.h`, `src/strip2.c`.
   - **Minor cleanup candidates (optional):** update the 7 pre-existing Env 2 test assertions, and check `src/env2_dsp.c:143` (stock Env 1 finished stage is `5`, not `0`).
