# BBox-lxr (`lxr-synth`) Handoff

## STATE (2026-12-29) - READ FIRST
- **Where it is:** LXR 1e, done on the unit by Roi 2026-12-29 ("all is working"). Committed on `lxr-synth` and pushed to the `github` remote (commit named "LXR 1a-1e: the drum rack"). Flash pair: `E:\bbox mod\flash-lxr-1e` (BUILD-NOTE.txt inside). Earlier test folders: flash-lxr-1d, 1c.
- **PC build (GCC 15.2.1):** `.cave` 56,243 (469 free of 56,712), `.bank2` 324,282, `BBEXTRA.BIN` 324,320, B2_ID 0xa62c73d0, `BLACKBOX.bin` 784,939 (sha256 fed16cb7...; the `seqmod` image is the flash one). BBEXTRA sha256 4efc0286...
- **What the rack is (1a-1e):** a drum rack of 8 slots on a pad (rack.c / rack.h, hooks in rackhook.c, thunks in rack_thunk.S; slice keys in pianoslice2.c). Slots on white keys C2..C3, KEYS shows the 8 slots only, DRUM label, play button plays the selected slot, FILTER / RES set the whole rack, a sequence that plays the rack shows 1 to 8, a Keys scale does not move the rack notes. "..." menu on the 8-slot page: Save, Load, Copy, Clear. Kits are small text files in `\KITS` on the card with links to the samples (a missing sample leaves the slot empty).
- **Next stage: LXR kits.** Not started. First question to Roi: what a kit holds beyond the rack (the LXR synth's own sounds / sequences?), and whether kit files should also keep the rack's per-slot settings (pitch, level, filter). Read `src/rack.c` kit save/load and `test_rackkit.py` first. Trace how stock stores a pad's sample and settings before changing the file format (rule 13).
- **Tests (1e, run once each, all pass):** b2_calls, patchtargets, param_ids, id_collisions, registry, rack, rackflow, rackkit, rackseq, pianofold, pianoslice, keystrip, chopmode, cpu, lxr, lxr_tabs, lxr_nosample, scl_parse, tune2, tune_boot. The full check.sh was not run for 1e; the 22 older failures listed below were not re-checked.
- **Still open from before:** the merge with the sequencer builds (Drum + GEN, `seqmod-drum-gen`, `BBox-seq-dg`); Roi said not now. Bank 1 has only 469 bytes free, so measure first.
- **Not in git:** `sound-tests/`.
- **Open questions:** the kit contents above.

## Earlier state (2026-12-28)
- **Where it is:** LXR 0n, commit a0f153a on `lxr-synth`, pushed to the `github` remote, tested on the unit by Roi. Flash pair: `E:\bbox mod\flash-lxr-0n`. No open LXR bug known. This STATE section was written after that commit and is not committed.
- **Done in the "Fix LXR LFO tab knobs" thread:** 0j 0a95fd8 (tabs, LFO 1, Tube MIDI leak), 0k b83d539 (Pos hidden), 0l 8ed28b1 (12 modulation slots kept on load), 0m 3c75da3 (Clip silent after the sound), 0n a0f153a (LFO on Drive / Mix / Ring Mod Freq glides). Details in the sections below.
- **Next:** the merge with the sequencer builds (Drum + GEN, `seqmod-drum-gen`, folder `BBox-seq-dg`). Roi said "not now" on 2026-12-28: there is other work first. Do not start it without Roi's word. Then, first measure whether both fit in bank 1 (617 bytes free here).
- **Bring over in that merge:** the slot fix. The same `env2_defaults` loop is in the source of BBox-seq-dg, -pg, -songmac, -mut and -merge (read, not run). Needs `src/env2.c`, the hook at 0x08094B4C in `patches/duck.py`, `patch_targets.txt` and `test_mod_slots.py`.
- **Check in that merge:** setting numbers. 0xA9, 0xAA, 0xA5 (Drive Model, Ring Mod Wave, Freq) must stay free in every branch; run `test_param_ids.py` and `test_engine_ids.py`. Numbers the engine acts on: `E:\bbox mod\ADDRESSES.md` sections 15 and 16.
- **Limits to know:** Clip's feedback limit holds while Drive's target changes at most once per 128-sample block. Time on the chip was not measured, only emulator instructions.
- **Tests:** 69 of 91 suites pass, plus `test_lxr_glide.py`. The 22 that fail have failed since 0h: b2load, chopmode, clipper, clipsel, comp, discokit, duck, dynmem, filter, insert, layout, lfo, machine, macro_morph, macro_sources, master, motion, prism, smash, stretch, tapescam, transient.
- **Not in git:** `sound-tests/` (the WAV previews Roi chose from).
- **Open questions:** none.

## LXR 0n (2026-12-23, committed on `lxr-synth`; UNIT-TESTED by Roi 2026-12-28: all working)
- **Issue:** an LFO on Drive moved in steps. `insert_tick_b2` reaches each pad once in 16 blocks, so Drive held for 43 ms and then jumped (about 10% at 1 Hz, full depth).
- **Fix (`src/insert_dsp.c`, bank 2):** `b2_lxr_mod` reads the modulated knobs every block, `lxr_glide` runs from the last value to the new one in 8-sample pieces. Covers Drive, Ring Mod's Freq, and Mix on both. Roi chose this by ear from WAV previews (option 2: the others were a new value every block without the glide, and leaving it). Drive matches the chosen WAV within 0.0000005; Mix and Freq were not in the previews.
- **At rest:** one call per block as before, bit-identical.
- **Save format, RAM, hooks:** unchanged. The last values live in `ins_state` fields these types did not use.
- **PC build (GCC 15.2.1):** `.cave` 56,095 (617 free; +8 is the new id's constant), `.bank2` 309,962, `BBEXTRA.BIN` 309,984, B2_ID 0xc9584606, `BLACKBOX.bin` 784,791 (sha256 d5e38fcc3ff856f9...). Test pair: `E:\bbox mod\flash-lxr-0n`.
- **Cost (emulator instructions, not chip cycles):** a pad with Clip goes from about 17,050 to 18,560 per block at rest and 21,100 with an LFO. Audio stack +8 bytes.
- **Test:** `test_lxr_glide.py`.
- **Limit:** Clip's feedback limit from 0m holds because Drive's target changes once per 128-sample block. With Drive jumping every 24 samples or faster it whistles again.

## LXR 0m (2026-12-23, committed on `lxr-synth`; UNIT-TESTED by Roi 2026-12-23: sounds great)
- **Bug:** Drive on Clip with Colour up kept a steady tone after the hit, at the default knobs too. Colour feeds the output back in front of a gain of up to 2,305; the loop gain was 6.6 at the defaults, and the insert sits behind the voice's envelope.
- **Fix (`src/lxr_fx.c`, bank 2):** the feedback is `Colour x min(0.125, 5.407 / gain)`, so the loop gain never passes 0.9 x Colour. Roi chose this by ear from WAV previews (option 2 of 3; the others were Colour following the input level, and a gate at the output).
- **Side effects:** the hit itself sounds different on Clip, and Colour does less (about 8% change at the default Drive). Tube and Fold are bit-identical to 0l.
- **Save format, RAM, hooks:** unchanged. Old projects using Clip with Colour up will sound different.
- **PC build (GCC 15.2.1):** `.cave` 56,087 (625 free), `.bank2` 309,474, `BBEXTRA.BIN` 309,504, B2_ID 0xe7438426, `BLACKBOX.bin` 784,783 (sha256 7630da506a45fbae...). Test pair: `E:\bbox mod\flash-lxr-0m`.
- **Test:** `test_lxr_clip.py`.
- **Found, not changed:** a NaN sample into Clip would stay in its state until the insert type or model changes; nothing found that sends one.

## LXR 0l (2026-12-23, committed on `lxr-synth`; UNIT-TESTED by Roi 2026-12-23: all working)
- **Bug:** a pad with 12 modulation slots of its own lost two on every project load (found in the emulator). Our default Env 2 to Cutoff slot at 0% was added twice, because the loader runs a pad's defaults twice (0x08095986), and each copy took one of stock's 12 places.
- **Fix (`src/env2.c`):** `env2_defaults` adds the default once. New hook `0x08094B4C` to `mod_set_full` (bank 1, 52 bytes): with 12 slots full, a new one takes the place of our default while it is still at 0%. Covers project load, pad type change (0x0809D308) and adding a slot by hand.
- **Side effects:** an Env 2 to Cutoff slot the user leaves at 0% can also be replaced when the pad is full. A pad whose only such slot is number 2 or 3 still shows the empty default in slot 1.
- **Save format, RAM:** unchanged. A route lost by an earlier save is not in the file and does not come back.
- **PC build (GCC 15.2.1):** `.cave` 56,087 (625 free), bank 2 identical to 0k (id 0x4b8fee8a), `BLACKBOX.bin` 784,783 (sha256 1994c0e881d99ab5...). Test pair: `E:\bbox mod\flash-lxr-0l`.
- **Test:** `test_mod_slots.py`. All 90 suites: 68 pass, the same 22 fail as on 0k. New hook recorded in `patch_targets.txt`.

## LXR 0k (2026-12-23, committed on `lxr-synth`; UNIT-TESTED by Roi 2026-12-23: all working)
- **What:** the Pos tab is hidden on LXR pads (Roi's choice): Main, LFO, FX, Conf, LXR, 64 px each. Sample pads keep stock's five.
- **How:** every open goes through stock's 0x080B87B4, which writes the page at view + 0xF6CC. `env2_ui_tick_b2` turns page 1 into page 0 on an LXR pad, lights Main and refreshes. So a pad opened with the last pad's Pos page, or one that becomes LXR while on Pos, lands on Main. Going back to a sample pad from there also shows Main.
- **Save format, RAM, hooks:** unchanged.
- **PC build (GCC 15.2.1):** `.cave` 56,023 (689 free), `.bank2` 309,450, `BBEXTRA.BIN` 309,472, B2_ID 0x4b8fee8a, `BLACKBOX.bin` 784,719 (sha256 14bd0c0c0e6a4180...). Test pair: `E:\bbox mod\flash-lxr-0k`.
- **Test:** `test_lxr_tabs.py` extended. Full run 67 of 89 pass, the same 22 fail as on 0j.

## LXR 0j (2026-12-23, committed on `lxr-synth`, includes 0i; UNIT-TESTED by Roi 2026-12-23: all working)
- **LFO 1 bug (unit test 1):** its knobs snapped back to 0 because a pad without a sample (cell type 0x4C, every LXR pad) has no LFO 1 settings in stock, and stock ignores a set on a missing setting. Fix: `lfo1_defaults()` in `src/lxr_fx.c` (bank 2) adds stock's six defaults. Test: `test_lxr_nosample.py`.
- **MIDI leak on Tube (Roi, unit):** the drive's Model was setting 0xAF. The audio engine reads 0xAF as "the pad live MIDI plays", so Tube (0) also sent notes to pad 1. Roi chose new numbers: Model 0xA9, Ring Mod Wave 0xAA, Freq 0xA5 (`src/lxr_fx.h`): no-ops in the engine and both pad classes, registered by none of the 28 branch builds whose registration ran (BBox-seq-0m3 would not run). Tests: `test_engine_ids.py`, `test_param_ids.py`. My first pick (0x19E, 0x1A2, 0x1A4) hit Prism's block, written as base + k in `master.c`; `test_param_ids.py` caught it. No number above 0x10C is free any more.
- **Save format:** settings are saved by name, so names and old projects are unchanged. Pads without a sample now also save LFO 1's six settings; stock knows the names. No new RAM; sample pads still 109 of 112 settings, pads without one 93.
- **PC build (GCC 15.2.1):** `.cave` 56,023 (689 free), `.bank2` 309,394, `BBEXTRA.BIN` 309,440, B2_ID 0xed87ade3, `BLACKBOX.bin` 784,719 (sha256 07819a36daa301dd...). No new hooks.
- **Tests:** full run 67 of 89 pass; the 22 failures are the same as on 0h and 0i. Test pair: `E:\bbox mod\flash-lxr-0j`.
- **Found, not changed:** Drive's settings refresh about 23 times a second, so an LFO on Drive moves in steps. LXR settings 0xE0 and 0xEC are engine numbers too, but are never sent to the engine by the setter.

## LXR 0i (2026-12-23, never committed alone, part of 0j; test folder `E:\bbox mod\flash-lxr-0i`; on the unit LFO 1's knobs reset and Tube leaked MIDI)
- **Why:** stock PadView treats only pages 0, 2, 3 as knob pages; 1 and 4 are lists. 0h had the LFO on page 1, 0h.1 had FX there. The exact failing spot on the unit is not proven.
- **What:** LXR pads show Main, Pos, LFO, FX, Conf, LXR. Stock's five tabs keep their pages; LXR is a sixth button on stock page 3 plus `env2_state.ui_lxr_tab`. All page 1 workarounds removed (`env2_ui.c`, `padmod2.c`, `master.c`). Pos has no effect on an LXR pad (Roi's choice).
- **PC build (GCC 15.2.1):** `.cave` 56,031 (681 free), `.bank2` 309,298, `BBEXTRA.BIN` 309,344, B2_ID 0x4c1579d4, `BLACKBOX.bin` 784,727 (sha256 094c310f06c40ff3...). No new hooks; 1 byte in `env2_state`; `DYN_END` and save format unchanged.
- **Tests:** `test_lxr_tabs.py` (new, real stock view and knob turns) all pass. Full run: 65 of 87 suites pass; the other 22 fail the same way on 0h (8 have no numpy or host gcc on this PC; the rest are old and not looked into).
- **Not covered by tests:** the real GUI / app tasks, fast knob turns, models other than Drum 1, the Beat / Trig / LFO 3 buttons, the unit.
- **Next:** on the unit check LFO knobs, LFO 1/2/3 on an LXR sound, tab order, and that sample pads are unchanged. Commit only on Roi's go.
- **Unit test 1 (Roi, 2026-12-23):** LFO 2 and 3 work on LXR pads. LFO 1 "does not" (not yet known whether its knobs or its modulation). Roi finds the dead Pos tab odd.
- **LFO 1 trace (emulator only):** matrix source 4, the settings store and the real LXR audio path all work; rate curve and beat table equal stock's (0x08060538, 0x080EC9F4). Defaults are slow: Saw at 0.16 Hz, and Beat starts at 32 beats; with Trig on at the default rate the value stays near -1. No code changed yet.
- Everything below describes 0h.

## State
- **Worktree:** `E:\bbox mod\BBox-lxr` (branch `lxr-synth`, local commit on top of `c14ca90` / `LXR 0g.5`)
- **Latest staged build:** `LXR 0h`, `B2_ID 0x80217c47` (PC build, ARM GCC 15.2.1; staged in `E:\bbox mod\flash-lxr-0h\`)
  - `BLACKBOX.bin`: `784,747 B` (SHA256 `530C34DFC7E7A8FD371DAEA0B72ED7510251D04D2D9444981E69F44C361B0AF3`)
  - `BBEXTRA.BIN`: `309,600 B` (SHA256 `A095B43B922763ACCBB398F48D98E5ED9363CDA3A8304AB79086E704C0517B14`)
- **Other staged folders kept untouched:** `E:\bbox mod\flash-lxr-0g9\` (`B2_ID 0xcad5487d`, pre-Option-A). `flash-lxr-0h1\` was deleted when `0h.1` was reverted.
- **Note:** Local commit only — nothing pushed.

## Hardware Test Status
- **Confirmed working on hardware:**
  - **Option A — 16 independent per-pad LXR voices (`LXR 0h`):** different MIDI channels output different models independently, zero cross-pad bleed or collision.
  - **3 vertical mod-slot cubes** on LXR tab modulatable knobs (`PWM`, `FM AMT`, `FM FRQ`, `DRIVE`) (`LXR 0g.8`).
  - **Mod Matrix modulation to LXR knobs** from `ENV`, `ENV2`, `VEL` (`LXR 0g.8`).
  - **Second `INFO` closes Mod Matrix popup** even when `APP_CAN_MOD=0` (`LXR 0g.8`).
  - **Stock sample pad `LFO` tab** works normally.
- **Still open on hardware:**
  - **LXR `LFO` tab knobs** (Page 1 in `0h`) do not respond properly on real hardware, blocking verification of LFO 1 / LFO 2 / LFO 3 modulation on LXR pads.

## What Was Done Since `c14ca90` (`LXR 0g.5` -> `LXR 0h`)
1. **Option A — 16 independent per-pad LXR voices (`LXR 0h`, confirmed working on hardware):**
   - `src/dyn.h`: bumped `DYN_LXR_BYTES` from `0x2000u` (8 KB) to `0x4000u` (16 KB) in the dynamic SDRAM heap (`DYN_END` untouched at `0x4e010`).
   - `src/lxr/lxr_ctx.h`: added `union lxr_voice_u { DrumVoice; SnareVoice; CymbalVoice; HiHatVoice; }`, replaced the 6 shared voice structs (`drum[3]`, `snare`, `cymbal`, `hihat`) with `voice[16]`, `voice_type[16]`, and 16-entry `trig_seq`, `trig_note`, `trig_vel`, `trig_seen`, `voice_gain`.
   - `src/lxr/DrumVoice.c`, `src/lxr/Snare.c`, `src/lxr/CymbalVoice.c`, `src/lxr/HiHat.c`: refactored `lxr_*_init_one`, `trigger`, `async`, `sync` to take a single per-pad voice pointer (`DrumVoice *dv`, `SnareVoice *sv`, `CymbalVoice *cv`, `HiHatVoice *hv`).
   - `src/lxr_engine.h`, `src/lxr_engine.c`, `src/insert_dsp.c`: added `lxr_ensure_voice(st, q, model)` lazy initializer; updated `lxr_trigger`, `lxr_post_trigger`, `lxr_apply_params`, `lxr_render_voice`, `lxr_mod_src_b2`, `lxr_sync_pad_b2`, `insert_cmd_b2`, `insert_process_b2` to index by pad `q`.
2. **Mod Matrix sources, cubes, and `INFO` popup close (`LXR 0g.8`, confirmed working on hardware):**
   - `src/env2_dsp.c` + `src/lxr_engine.c`: `read_mod_src()` now calls `lxr_mod_src_b2()` on LXR pads (and reads stock voice headers on non-LXR pads) for `ENV (1)`, `LFO (4)`, `VEL (0x0d)`, `KEY (0x0e)`, `PTCH (0x19)`, `MODW (0x1a)`, `MVOL (0x1c)`, `MPAN (0x1d)`. `lxr_note_mod_b2()` / `lxr_block_update_b2()` drive per-pad LFO 1 (free + beat-sync + trig reset). `CC >= 0x8000` left out of `read_mod_src()`.
   - `src/env2_ui.c`: LXR tab 3-cube widgets now use real `VIEW_KNOBS + 0x2a80 + k * 0xdc` (`0x080b7d78`), never `PADVIEW_ROWS`.
   - `src/master.c`: `insert_info()` checks `padmod_key(0x8cu)` before `can` so second `INFO` closes the popup regardless of `APP_CAN_MOD`; adds `0x13c`, `0x178`, `0x17b`, `0x19a` to `can`; reads focused param from `0x080a82ac(view + 0xa5e8)` on `page == 1 && !view[0xa618]`.
   - `src/chopmode2.c`: widened `env2_pages_b2` dispatch from `page == 0..3` to `page >= 0 && page <= 4` so Conf tab hides Poly Mode (`0xa0`).
3. **LFO 2/3 activation + retrigger & multi-pad UI (`LXR 0g.9`):**
   - `src/lfo2.c`: `lfo2_tick()` ORs `3u << (p * 2)` into its local active mask for every pad with `DYN_LXR_VOICE[p] != 0` so LFO 2/3 tick without a stock sample voice.
   - `src/insert_dsp.c`: `insert_cmd_b2()` sets `DUCK_TRIGS |= (1u << q)` (`*(volatile uint16_t *)(0x2405ff70u + 14u)`) on LXR note-on so LFO 2/3 `Retrig`/`Once` reset on LXR hits.
   - `src/clipsel2.c`: `lxr_refresh_knobs()` caches active pad + 4 knob values at `DYN_LXR_LOAD_UI_OFFSET + 0xc0` (24 B inside existing `0x100` slot) and refreshes Waveform knobs + `WAVE_DIRTY` on pad switch or external value change.
   - `src/lxr_engine.c`: `lxr_load_msg_b2()` ("Synth" on Screen 4) auto-picks the first unused model `1..6` (wrapping to `1`); tightened `_Static_assert(sizeof(struct lxr_load_ui) <= 0xc0u)`.
4. **LXR `LFO` tab attempts that did NOT fix hardware:**
   - **`LXR 0g.9`:** `padmod2_note()` forwarded `MSG_KNOB (0x32)` on `page == 1 && view[0xa618] == 0` to `0x080a86a0`, `popup_open()` read `0x080a82ac`, and `env2_ui_msg_b2()` re-asserted `VIEW_LIST_HID=1; VIEW_KNOB_HID=0` after Beat/LFO2/LFO3 toggles. Still failed on hardware.
   - **`LXR 0h` (current HEAD):** added `env2_ui_msg_b2()` intercept on `0x14e` (blocks stock `PadView::msg` @ `0x080b9450` -> `sync_vis` `0x080b8898`, posts `0x152` with `can` at `+0x0c`), added `padview_is_lxr_lfo()` in `src/padmod2.c` (checks `page == 1 && DYN_LXR_VOICE[q] != 0`), and forced `view[0xd80]=1; view[0xa618]=0` around `MSG_KNOB (0x32)`, `0x66`/`0x67`, and `0xd4` in both `padmod2_msg()` and `padmod2_note()`. Still failed on hardware.
   - **`LXR 0h.1` (REVERTED):** moved LXR tabs to `Main | FX | LFO | LXR | Conf` (Option 2) to put `LFO` on Page 2, and deleted the Page 1 hacks. On hardware it was worse ("everything is not in place"). Fully reverted byte-identically to `LXR 0h` (`BLACKBOX.bin` SHA256 `530C34DF...`, `BBEXTRA.BIN` SHA256 `A095B43B...`); `E:\bbox mod\flash-lxr-0h1\` deleted.
5. **Version & tests:**
   - `src/cpu.c`: `SEQ_NAME` = `"LXR 0h"`.
   - `test_lxr.py`: added tests 11..17 (Env 2 stale `_hdr`, Mod Matrix sources, real 3-cube offsets, `lfo2_tick` + `DUCK_TRIGS`, `padmod2_note` + `0x14e`/`0x66` `sync_vis` guards, Waveform cache refresh, `lxr_load_msg_b2` auto-pick + dual parallel Drum/Snare, Option A dual-Snare zero-bleed isolation).
   - `test_padmod.py`: added second `INFO` (`0x8c`) close test and `insert_info` with `APP_CAN_MOD=0` regression test.
   - All 11 fast suites pass (`0` failures) on the committed `LXR 0h` tree.

## Memory & Save Format (PC build, ARM GCC 15.2.1 — sync with `FWtjhTWc83H4sWBU5CPxik`)
- **Bank 1 (`.cave`):** `56,051 B / 56,712 B` (**661 B free**).
- **Bank 2 (`BBEXTRA.BIN`):** `309,600 B` (`.bank2` `309,574 B / 917,504 B`, ~608 KB free; zero `.bss`/`.data`, zero Bank 2 -> Bank 1 calls).
- **SDRAM permanent:** `DYN_END = 0x4e010` **unchanged**.
  - `DYN_LXR_VOICE`: `16 B` at `DYN_STATE_OFFSET + 0x90` (cleared on boot & preset load).
  - `DYN_LXR_CFG_OFFSET`: `0x280 B` (640 B) at `DYN_ORIGIN + 0x43b80` (persistent reload cache `struct lxr_cfg_cache` = 616 B).
  - `DYN_LXR_LOAD_UI_OFFSET`: `0x100 B` at `ENV2_OFFSET + 0x3700` (`0x00..0xbf` Screen 4 `Synth` button `0xa8 B`; `0xc0..0xff` Waveform `lxr_wave_cache` `24 B`).
- **SDRAM dynamic:** `DYN_LXR` slot = `16 KB` (`DYN_LXR_BYTES = 0x4000`; `struct lxr_state` ≈ `12.9 KB`, ~3.4 KB free); `DYN_INSERT` = `0x21800` unchanged.
- **Pad store:** `109 / 112` (+7 for `LXR Drv` `0xaf..0xb3` + `RingMod` `0xc5..0xc6`; `Mix` reuses `0x1be`; 0 for LXR synth params).
- **`patch_targets.txt`:** unchanged (545 sites in 2 images, 0 new hooks).
- **Save format:** LXR synth params saved as `<lxr><lpad p=".." v=".." k0=".." .. k18=".."/></lxr>` inside `<session>` in `preset.xml` (ignored by stock). Insert FX (`LXR Drv` / `RingMod`) saved as normal pad params.

## What Is Next (Start Here in New Thread)
1. **Reverse-engineer the LXR `LFO` tab on hardware FIRST (do not patch blindly):**
   - Disassemble and trace the full stock `PadView` screen/tab/knob path:
     - `0x080b8724` (tab bar switch), `0x080b8898` (`sync_vis`), `0x080b892c` (`refresh`), `0x080b8c0c` (`ctor`), `0x080b91cc` (`note`), `0x080b9400` (`msg`), `0x080a86a0` (`KnobGrid::on_knob`)
     - `lfo_tabs` (`src/lfo.c`) and `App` screen IDs `0x18..0x1c` (`0x0809eaec`)
   - Determine BOTH:
     a. Why physical knobs still failed on LXR Page 1 in `0h` despite the `padmod2_msg`/`padmod2_note`/`env2_ui_msg_b2` guards (check whether the knobs are even receiving `0x32` via `padmod2_note`, whether `lfo_tabs` / `App` overwrites state, or whether `env2_ui_tick_b2` / `build_ui` / `VIEW_KNOBS` binding differs from stock Page 2).
     b. Why `0h.1` (`Main | FX | LFO | LXR | Conf`) put screens/tabs out of place on real hardware (check how stock `App` / `PadView` maps tab clicks, screen IDs, and `lfo_tabs`).
   - Show options + a Blue LCD emulator preview to Roi before editing code or building.
2. **Verify LFO 1 / LFO 2 / LFO 3 modulation audibly on LXR pads** once the `LFO` tab knobs work on hardware.
3. **Finalization:** run full regression suite including `test_savexml.py`, sync `E:\bbox mod\BANK-MEMORY-MAP.md` and memory map artifact `FWtjhTWc83H4sWBU5CPxik`.

## Build & Test Reference
- **Build Bank 1 + Bank 2** *(run with `BypassSandbox: true` on Windows)*:
  ```powershell
  $env:PATH = "E:\bbox mod\toolchain\xpack-arm-none-eabi-gcc-15.2.1-1.1\bin;C:\Users\rocky\AppData\Local\Python\bin;" + $env:PATH
  & "C:\Program Files\Git\bin\bash.exe" -lc "./build.sh"
  ```
- **Patch `BLACKBOX.bin`** *(exact arg order — `seqmod` before `fx2`)*:
  - Test image (`test_lxr.py` loads this path): `python3.exe patch.py solo slice duck chord cond filter cpu od comp seqfix fx2 munchi master fault cave`
  - Release image: `python3.exe patch.py solo slice duck chord cond filter cpu od comp seqfix seqmod fx2 munchi master fault cave`
- **All 11 fast regression suites (~20s):**
  `test_param_ids.py`, `test_id_collisions.py`, `test_bank2.py`, `tests\test_b2_calls.py`, `test_patchtargets.py`, `test_lxr.py`, `test_env2.py`, `test_padmod.py`, `test_macro_matrix.py`, `test_toolstabs.py`, `test_image.py`
