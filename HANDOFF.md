# Handoff — `seqmod-merge` (`SONG 0n5` — Macro Matrix)

- **Worktree:** `E:\bbox mod\BBox-seq-merge`
- **Branch:** `seqmod-merge` (uncommitted local changes — **not pushed**).
- **Status:** Macro Matrix popup UI, slow knob speed, FX1/FX2 pad send modulation, and SEQ 1..16 MIDI CC **unit-tested and confirmed working by Roi (2026-12-22)** (`E:\bbox mod\flash-song-0n5`). **Option A `preset.xml` save/load round-trip** is now implemented, built (PC GCC 15.2.1), and emulator-verified (`test_macro_matrix_save.py` 20/20 PASS); pending unit test.
- **Known-good fallbacks:** `SONG 0n4` (`E:\bbox mod\flash-song-0n4`), `SONG 0m` (`E:\bbox mod\flash-song-0m`).

## What Is Included in `SONG 0n5` (on top of `SONG 0n4`)
- **Macro Matrix (`src/macro.h`, `src/macro2.c`, `src/macropage2.c`, `src/macropage.c`, `src/pianostrip.c`, `src/strip2.c`, `src/insert.c`, `src/insert_thunk.S`, `src/duck.c`, `src/savexml.c`, `src/padmod.h`, `test_macro_matrix.py`):**
  - **UI Popup (`macropage2.c`, `strip2.c`):** Pressing `INFO` on the Macros page toggles a centered 8-row `8x12` popup (`MACRO 1..8 | DST | NUM | AMT`) for the active macro. `BACK`, second `INFO`, or tap outside closes it.
  - **4-Knob Editing (PadMod speed, unit-tested):** Knob 1 = Slot (`1..8`, 400 counts/step), Knob 2 = `DST` (`Off`, `SEQ 1..16`, `FX1`, `FX2`, 400 counts/step), Knob 3 = `NUM` (`CC 000..127` at 150 counts/step or `PAD 1..16` at 400 counts/step), Knob 4 = `AMT` (`0..+100%` unipolar for CC, `-100%..+100%` bipolar for FX1/FX2, 100 counts/step). Touching a row selects it.
  - **FX1 / FX2 Pad Send Modulation (Option A, unit-tested):** `macro_feed()` sums per-pad FX1/FX2 offsets into SDRAM; `insert_on()` forces a separate mix buffer when active; `insert_process()` calls `macro_fx_apply_b2()` to write `clamp(base + fx_mod, 0, 1)` to `pad + 0x558/0x55c` (Class A) or `pad + 0xb84/0xb88` (Class B) and restores base send when cleared.
  - **SEQ 1..16 MIDI CC Out (unit-tested — documented working path):**
    - `duck_block(engine, a, b)` receives the exact MIDI output queue (`sb`) as its 3rd argument `b`.
    - `fw_process(engine, a, b)` resets `b` at the start of each block, so `macro_cc_flush_b2(master_block(), (void *)b)` MUST run **after** `fw_process(engine, a, b)` (right before stock's MIDI dispatcher `0x0804d008` / `0x0804cfcc` drains `b`).
    - Reads `port = seq[0x68]` and `chan = seq[0x69]` (`0..15`) directly from the live engine sequence object in `seqmod_state_t.last[k].seq` (note: engine sequence objects live in SDRAM `0xC0000000+`, not AXI SRAM), falling back to `SEQ_STORES` (`0x7a` = `midiseqcellchan`, `0x6b` = `midioutchan`).
    - Posts stock `MSG_CC = 0x53` `{0x53, 0, port, chan, cc_num, cc_val << 7}` via `fw_midi_post` (`0x0804f504`), deduped per slot (`cc_last[8][8]`).
  - **Save / Reload (Option A — emulator-verified, pending unit test):**
    - **Save (`savexml.c` -> `macro_save_xml_b2()` in Bank 2):** emits `<macromatrix><mslot m=".." s=".." d=".." n=".." a=".."/></macromatrix>` inside `<session>` only when at least one slot is non-Off AND `PresetMgr` command byte (`*(uint8_t *)(0x2401f508 + 0x14)`) is `0x20` (Save), `0x21` (Save As), or `0` (direct test). Skips `0x15` (New Preset), `0x22` (legacy `.xml` migration), `0x23` (Pack), `0x24` (Clean) so live matrix never leaks into new/packed presets.
    - **Load (`macro.c` `macro_xml_load_hook` @ `0x08097028` -> `macro_load_xml_b2()` in Bank 2):** hooks `FUN_08096ad8` `FirstChildElement(doc_el, "session")` after all `<cell>`s load. Runs only on `cmd 0x22` (Load Preset) or `0` (direct test), skipping `0x23` (Pack) and `0x24` (Clean). Clears all 64 slots, resets `cc_last` to `-1`, moves `fx_active_mask` into `fx_dirty_mask`, then parses and clamps `<mslot>` entries with `dmb` ordering. Stock 3.1.9 loads our `preset.xml` cleanly and drops `<macromatrix>` if re-saved.

## Build & Memory Stats (`SONG 0n5` + Option A XML Reload, PC build, ARM GCC 15.2.1, `BANK2_NEW=1`)
- **Bank 1 (`.cave`):** `56,611 / 56,712 B` (**`101 B` free**, `+72 B` vs `SONG 0n5`)
- **Bank 2:** `.b2head 16 B` + `.bank2 174,052 B` (`BBEXTRA.BIN` **`174,080 B`**, `B2_ID = 0x6430f6c8`)
- **SDRAM:** `DYN_END = 0x4e010` (unchanged; Macro Matrix uses `0x200 B` at `0x43f00..0x44100`, reclaimed from `padmod`'s `0x200 B` tail)
- **Images (`E:\bbox mod\BBox-seq-merge\out\`):**
  - `BLACKBOX.bin` (`seqmod`): `785,307 B`, `sha256 734adede5ae2e010`
  - `BBEXTRA.BIN`: `174,080 B` (must flash **both** `BLACKBOX.bin` and `BBEXTRA.BIN`)
- **Tests:** `test_macro_matrix_save.py` (20/20), `test_macro_matrix.py` (13/13), `test_macro_save.py` (13/13), `test_macropage.py` (39/39), `test_bank2.py` (23/23), `test_patchtargets.py` (521/521), `tests/test_b2_calls.py` (1/1) — **0 failures**.
- **Memory map sync:** `patch_targets.txt` updated & verified (`521/521`). Sync Bank 1 / Bank 2 memory map (`https://claude.ai/artifact/FWtjhTWc83H4sWBU5CPxik`) with PC GCC 15.2.1 sizes: `.cave = 56,611 B (101 B free)`, `BBEXTRA.BIN = 174,080 B`.

## Open Issues / Next Thread
1. **Unit-test Macro Matrix Save / Reload:** flash both `BLACKBOX.bin` and `BBEXTRA.BIN`, verify Save → Load another preset → Reload restores SEQ CC & FX1/FX2 slots, and New Preset starts with an empty matrix.
2. **Later:** per-channel CC name list on the Macro Matrix popup; consider moving `savexml` body to Bank 2 if Bank 1 (`101 B` free) needs room.
3. **Existing open items:** `test_lfo.py` 4 old-index timing assertions, `BBox-seq-gen` GEN Rhythm page, Allami over MIDI 12-TET bug.
