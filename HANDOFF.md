# BBox-lxr (`lxr-synth`) Handoff

## State
- **Worktree:** `E:\bbox mod\BBox-lxr` (branch `lxr-synth`, uncommitted working tree on top of `SONG 0n5` base `e4af92d` + Macro Matrix diff)
- **Latest built image:** `LXR 0g.5`, `B2_ID 0x9306cb20` (PC build, ARM GCC 15.2.1; staged in `E:\bbox mod\flash-lxr-0g5\`)
  - `BLACKBOX.bin`: `784,707 B` (SHA256 `76775336C2AFB930B324EFDC2D22C82AE95CD6F6C6BF8E59554F98680D768FDD`)
  - `BBEXTRA.BIN`: `307,584 B` (SHA256 `2BC9BAE07A3C94F34A336E840FE5BD8E6BCD96BB33E54B82748A944DD2A0D829`)
- **Unit test result (Roi, through `0g.5`):**
  - **Working:** BB 24 dB Filter + Fidelity on LXR pads, `LXR Drv` (`Tube / Fold / Clip`, 10 Hz DC blocker) & `RingMod` in Per-Pad `FX` tab, transient clicks (`CLK#` named list + `CLK SPD`), Page 1/Page 2 layouts (orphan `FLT:` removed), PWM (`0.05..0.95` + active on `Rect`), multi-track MIDI channel routing (`[pad + 0xf4]`).
  - **Open / deferred for next thread:**
    1. `Conf` tab on LXR pads: hiding `Poly Mode` (`0xa0`) did not take effect on the unit — trace how `Conf` list (`page == 4`) is populated in stock PadView (`chop_pages_b2` / `fw_pages`).
    2. LXR Mod Matrix (`INFO` on `LXR` tab knobs `PWM / FM AMT / FM FRQ / DRIVE`): trace why `padmod2` / `MSG_MOD_SET` didn't show/apply mod destinations on the `LXR` tab on the unit.
- **Tests:** All fast suites passed (`test_param_ids.py`, `test_id_collisions.py`, `test_bank2.py`, `tests/test_b2_calls.py`, `test_patchtargets.py`, `test_lxr.py`, `test_env2.py`, `test_padmod.py`, `test_macro_matrix.py`, `test_toolstabs.py`).

## Memory (PC build, ARM GCC 15.2.1 — sync with `FWtjhTWc83H4sWBU5CPxik`)
- **Bank 1 (`.cave`):** `56,011 B / 56,712 B` (**701 B free**).
- **Bank 2 (`BBEXTRA.BIN`):** `307,520 B` (`.bank2` `307,490 B` / `917,504 B`, ~610 KB free; zero `.bss`/`.data`, zero Bank 2 -> Bank 1 calls).
- **SDRAM permanent:** `DYN_END = 0x4e010` **unchanged**.
  - `DYN_LXR_VOICE`: 16 B at `DYN_STATE_OFFSET + 0x90` (cleared on boot & preset load).
  - `DYN_LXR_CFG_OFFSET`: `0x280` B (640 B) at `DYN_ORIGIN + 0x43b80` (in `seqpage`'s unused tail before `PADMOD 0x43e00`; persistent reload cache `struct lxr_cfg_cache` = 616 B).
  - `DYN_LXR_LOAD_UI_OFFSET`: `0x100` B at `ENV2_OFFSET + 0x3700` (Screen 4 `Synth` button widget `0xa0` B in `env2`'s spare tail).
- **SDRAM dynamic:** `DYN_LXR` slot = 8 KB (`DYN_LXR_BYTES = 0x2000`; `struct lxr_state` = 5,688 B incl. `filt_obj[16][0x80]`), `DYN_INSERT` = `0x21800` **unchanged** (`lxr_drv_state`/`lxr_rm_state` unioned with `line[2][INS_LINE]`).
- **Pad store:** **109 / 112** (+7 for `LXR Drv` `0xaf..0xb3` + `RingMod` `0xc5..0xc6`; `Mix` reuses `0x1be`; 0 for LXR synth params).

## What Is Done (through `LXR 0f`)
1. **Rebased onto `SONG 0n5`** (keeps `LFO`, `FX`, `Env 2`, `PadMod`, `Macro Matrix`, `Song Mode`).
2. **LXR-02 Bank 2 Engine (`src/lxr_engine.h`, `src/lxr_engine.c`, `src/lxr/lxr_ctx.h`):**
   - 6 voices (`Drum 1..3`, `Snare`, `Cymbal`, `HiHat`), 32-sample sub-blocks at 48 kHz.
   - 21 registered param IDs (verified free < 500, 0 collisions):
     - `0x17a` Model, `0x16f` Wave (`0..5`, incl. `PWM`), `0x178` FM Amt, `0x17b` FM Frq, `0x184` FM Wav (`0..5`), `0x186` P.Amt, `0x188` P.Dec, `0x194` Click, `0x19a` Drive (smooth curve), `0x13c` PWM, `0xeb` Clk#, `0xec` Snap (`transGen.pitch`), `0xed` Flt (`0..6`: `LP, HP, BP, Notch, Peak, LP2, Off`), `0xee` Mod, `0xde` Decim, `0xd1` Coarse (`0..127`, def 48), `0xd4` Rpt (`0..7` clap repeat), `0xe0` FM2 Wav (`0..5`), `0x19c` Noi Frq (`0..127`), `0x1b5` Osc/Noi (`0..1000`), `0x1e5` FM2 Frq (aliases slot 13).
   - Main Page 0 wired: `0x04` Level (dB -> linear), `0x5c` Pitch (+ `COARSE`), `0x3c..0x40` Attack/Decay/Sustain(Slope)/Release (HiHat D1/D2), `0xc8` Filter & `0x11` Reso (LXR SVF — **BB Filter still needs trace, see Next**).
   - Env 2 / LFO 2 & 3 / Macros 1..8: `insert_cmd_b2` triggers `env2_voice_start_b2` on note-on & `env2_voice_release_b2` on note-off; `insert_process_b2` ticks `env2_voice_tick_b2` and syncs `lxr_sync_pad_b2` every 256-frame audio block (5.3 ms).
3. **Per-Voice PadView `LXR` Tab (`src/env2_ui.c`):**
   - Bottom tabs on LXR pads: `Main | LFO | FX | LXR | Conf` (stock pads unchanged).
   - `...` strip on LXR tab: `Model | Reset | Page 1 | Page 2` (Model button shows active voice name).
   - Voice-specific knob layouts matching LXR-02 Manual pp. 10–13 (zero dead knobs):
     - **Drum 1–3 (8+7):** P1 `WAVE, COARSE, PWM, MOD, FM AMT, FM FRQ, FM WAV, P.AMT` | P2 `P.DEC, CLICK, CLK#, SNAP, DRIVE, DECIM, FLT`
     - **Snare (8+5):** P1 `WAVE, COARSE, PWM, NOI FRQ, OSC/NOI, RPT, P.AMT, P.DEC` | P2 `CLICK, CLK#, SNAP, DRIVE, FLT`
     - **Cymbal (8+7):** P1 `WAVE, COARSE, PWM, FM AMT, FM FRQ, FM WAV, MOD, FM2 FRQ` | P2 `FM2 WAV, RPT, CLICK, CLK#, SNAP, DRIVE, FLT`
     - **HiHat (8+6):** P1 `WAVE, COARSE, PWM, FM AMT, FM FRQ, FM WAV, MOD, FM2 FRQ` | P2 `FM2 WAV, CLICK, CLK#, SNAP, DRIVE, FLT`
4. **Empty-Pad Synth Load Path + Pads Grid + Waveform (`src/lxr_engine.c`, `src/clipsel.c`, `src/clipsel2.c`, `patches/slice.py`):**
   - Screen 4 (`Load and Record`) bottom bar: `Rec | Load | Synth` (`0x080f1558` / `0x080f1588`) — tapping `Synth` sets Drum 1 and opens Waveform directly without a `.wav`.
   - All 5 `0x0809ad74` pad-info callers hooked -> Pads grid, Waveform, PadView, Mixer show `LXR Drum 1`..`LXR HiHat`.
   - Waveform screen shows live LXR wave (incl. PWM duty cycle) + 4 purple 6x8 knobs (`Model:`, `Wave:`, `FM:`, `Click:`).
5. **All 5 Note-On Opcodes + Note-Off (`src/insert_thunk.S`, `src/insert_dsp.c`):**
   - `0x02` (Keys/Pads/Play), `0x05` (MIDI In), `0x11` (Seq/Arp), `0x18` (Pad trig), `0x8b` (one-shot tap), plus `0x03`/`0x06` Note-Off for Env 2 release.
6. **XML Save & Reload (`src/savexml.c`, `patches/savexml.py`, `src/lxr_engine.c`):**
   - Saves `<lxr><lpad p=".." v=".." k0=".." .. k18=".."/></lxr>` inside `<session>` (backward compatible with `0b..0e`, ignored by stock).

## What Is Next (Start Here in New Thread — `LXR 0g`)
1. **Trace & Fix BB Filter on LXR pads (Reverse Engineering First!):**
   - Roi reported: *"The BB filter is not working"*.
   - **Check both suspects before editing:**
     1. Verify the exact param ID that PadView Page 0's `Filter` and `Resonance` knobs read/write in stock firmware (we assumed `0xc8` and `0x11` in `src/lxr_engine.c`; check disassembly around stock PadView Page 0 / `0x080762d8` / `src/filter_dsp.c`).
     2. Check whether Roi wants **Blackbox's own Filter / Fidelity (24 dB Ladder / S950 / stock RBJ biquad)** to also run on LXR audio (currently LXR renders inside `insert_process_b2`, which runs *after* stock's per-voice filter) AND/OR the PadView `Main -> Filter` knob driving LXR's built-in SVF (`FLT: LP/HP/BP/Notch/Peak/LP2/Off`).
2. **Import LXR-02 Drive & Ring Modulator into Per-Pad `FX` tab (`Insert:` — Option A already approved by Roi):**
   - Official Erica Synths LXR-02 DSP sources are already on disk:
     - `E:\bbox mod\lxr-source\Core\Src\Soundengine\DSPAudio\FX\Distortion.c` (+ `Core\Inc\...\Distortion.h`): `DISTORTION_TUBE`, `DISTORTION_FOLD`, `DISTORTION_RAT` (Drive, Colour/p1, Tone/p2, Output/p3, Dry/Wet).
     - `E:\bbox mod\lxr-source\Core\Src\Soundengine\DSPAudio\FX\Ringmod.c` (+ `Core\Inc\...\Ringmod.h`): `OscInfo` modulator (Wave: Sine/Tri/Saw/Rect/Noise, Freq, Dry/Wet).
   - Extend `Insert:` in `src/insert.h`, `src/insert.c`, `src/insert_dsp.c`, `src/env2_ui.c`:
     - `Off | Phaser | Flanger | Gate | Transnt | LXR Drv | RingMod`.
     - **`LXR Drv`:** `Model:` (`Tube / Fold / Clip`), `Drive`, `Colour`, `Tone`, `Output`, `Mix`.
     - **`RingMod`:** `Wave:` (`Sine / Tri / Saw / Rect / Noise`), `Freq`, `Mix`.
   - **Memory:** Put `MasterDistortion` (~150 B) and `Ringmod` (~64 B) in a `union` with `line[2][INS_LINE]` inside `struct ins_state` -> **0 extra SDRAM** (`DYN_INSERT_BYTES` and `DYN_END` unchanged). All DSP in Bank 2; keep Bank 1 (`insert.c`) minimal (~753 B free in `.cave`).
   - **Save format:** Normal pad params in `preset.xml` (verify free param IDs < 500 via `test_param_ids.py`, check pad store entry cap `112` in `env2.c`, stock ignores unknown params).
   - **Emulator preview first** (Rule 2: `preview.py`, `Blue LCD`) if any UI layout changes, and ear test with Roi before calling done (Rule 9).
3. **Finalization (after `LXR 0g` unit test passes):**
   - Run full regression suite including `test_savexml.py`.
   - Update `E:\bbox mod\BANK-MEMORY-MAP.md` and memory map artifact `FWtjhTWc83H4sWBU5CPxik`.
   - Ask Roi before committing on `lxr-synth` (never push).

## Build & Test Reference
- **Build Bank 1 + Bank 2:**
  ```powershell
  $env:PATH = "E:\bbox mod\toolchain\xpack-arm-none-eabi-gcc-15.2.1-1.1\bin;C:\Users\rocky\AppData\Local\Python\bin;" + $env:PATH
  & "C:\Program Files\Git\bin\bash.exe" -c "cd '/e/bbox mod/BBox-lxr' && ./build.sh"
  ```
  *(Run with `BypassSandbox: true` on Windows.)*
- **Patch `BLACKBOX.bin` (exact arg order! `seqmod` before `fx2`):**
  - Release image: `python3.exe patch.py solo slice duck chord cond filter cpu od comp seqfix seqmod fx2 munchi master fault cave`
  - Test image (`test_lxr.py` loads this path): `python3.exe patch.py solo slice duck chord cond filter cpu od comp seqfix fx2 munchi master fault cave`
- **Fast regression suite (10 suites, ~20s):**
  `test_param_ids.py`, `test_id_collisions.py`, `test_bank2.py`, `tests/test_b2_calls.py`, `test_patchtargets.py`, `test_lxr.py`, `test_env2.py`, `test_padmod.py`, `test_macro_matrix.py`, `test_toolstabs.py`
