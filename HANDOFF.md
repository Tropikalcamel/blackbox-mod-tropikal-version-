# Handoff: `LOTAR 1c` — Lotar Engine, Shared `DYN_PM` Pool, `NoMem` Fixes & Master FX Reset

**Date:** 2027-01-01
**Worktree:** `E:\bbox mod\BBox-lotar` (branch `lotar-engine`, base `GOAT 1d` `0a410c0`)
**Hardware-tested build:** `E:\bbox mod\flash-lotar-1c` (`BLACKBOX.bin` `785,255 B`, sha256 `16fdbfaa515faf42`; `BBEXTRA.BIN` `413,280 B`; `Lotar.ins` `909 B`; `BUILD-NOTE.txt`)

## Memory Budget (PC Build, ARM GCC 15.2.1)

| Region | Size | Delta vs `GOAT 1d` | Notes |
|---|---:|---:|---|
| Bank 1 (`.cave`) | `56,559 / 56,712 B` | `-32 B` | **153 B free** |
| Bank 2 (`BBEXTRA.BIN`) | `413,280 B` | `+33,142 B` | `B2_ID 0xadb9ef78`, `chk = 0x300d208e` |
| Permanent SDRAM (`DYN_END`) | `0x53410` | `+0 B` | Unchanged |
| Unified `DYN_PM` (slot 5) | `272 KB` (`0x44000`) | `-124 KB` vs separate | Replaces `DYN_GOAT` (`252 KB`) + `DYN_LOTAR` (`144 KB`) = `396 KB`; `sizeof(struct pm_bank) = 270,184 B` (`0x41f68`): `union pm_voice = 29,136 B` × 4 voices, `union pm_pad = 764 B` × 16 pads, shared 64-file / `128 KB` WAV pulse bank. Future PM engines add `0 B` SDRAM. |
| `DYN_RESERVE` | `256 KB` (`0x40000`) | `-768 KB` | Lowered from `1,024 KB` |
| Stock 3.1.9 idle free heap | `~1,731 KB` | — | Hardware confirmed `F:1426k` with `DYN_LXR` + `DYN_PM` loaded |

- `patch_targets.txt` is unchanged (`test_patchtargets.py` passes with 571 sites).
- **Action needed:** Update the Bank 1 / Bank 2 memory map (`https://claude.ai/artifact/FWtjhTWc83H4sWBU5CPxik`) with the PC GCC 15.2.1 sizes above.

---

## 1. Root Cause & Fixes (`NoMem` / Synth Load Path — Option B + Option M1)

### Root Cause (4 Compounding Bugs)
Read-only audit + `F:\` SD card comparison (`GDRUM TEST` vs `06 DISCOKIT` showed zero XML/WAV limit violations):
1. **`settings.tml` persisted `mfx="2"` (`MFX_PRISM`, `346 KB`)** globally across projects and firmware reflashes.
2. **`theme_compose → chop_poll → stretch_bank()`** unconditionally called `DYN_WANT(m, DYN_STRETCH)` (`352 KB`) on Frame 1 of every boot.
3. **Synth audio (`insert_tick` / `insert_process_b2`)** was hard-coupled to `DYN_INSERT` (`134 KB`) even when Insert FX was Off.
4. **`DYN_RESERVE = 1,024 KB`** locked >50% of stock 3.1.9's `~1.73 MB` free heap; `DYN_GOAT` + `DYN_LOTAR` used separate slots (`396 KB`); and `needs()` in `src/dynmem.c` could never drop bits from `pad_needs` once set.

### Option B Fixes (`LOTAR 1b`)
- **Gated `DYN_STRETCH`:** Only requested for stretch-mode pads (`src/stretch.c`, `src/dynmem.c`, `src/chopmode2.c`, `src/clipsel2.c`).
- **Decoupled Synth from `DYN_INSERT`:** Synth ticks and processes without `DYN_INSERT` (`src/insert.c`, `src/insert_dsp.c`, `src/dynmem.c`, `src/lxr_engine.c`, `src/synkit.c`, dedicated `volatile uint8_t lxr_scan` at `dyn_state + 0x4c`).
- **Unified `DYN_PM` shared pool:** Added `src/pm.h`, `src/pm.c` (added to `build.sh`); refactored `src/goat.h`, `src/goat.c`, `src/goat_pulse.c`, `src/lotar.h`, `src/lotar.c` to share one 4-voice pool, one 16-pad union, and one WAV pulse bank (removed 160-line duplicate WAV parser from `lotar.c`).
- **`dynmem.c` lifecycle fixes:** Lowered `DYN_RESERVE` to `0x40000` (`256 KB`), added `scan_needs` pass accumulator in `src/dyn.h` + `src/dynmem.c` so `pad_needs` drops cleared bits after each 16-pad pass, cleared tracking fields in `dyn_release()`, cleared one-shot `s->want` bit on alloc in `dyn_poll()`, and added 2-block delayed LIFO-edge auto-free of idle slots.
- **Unified pad init:** Added `synth_prepare_pad()` in `src/lxr_engine.c`.

### Option M1 (`LOTAR 1b`)
- `dyn_release()` calls `fw_set((void *)SETTINGS, P_MFX, 0)` so Master FX resets to `Off` on boot and every project load. Does not corrupt stock `settings.tml`.

### Voice & FX Capacity Facts
- Delay FX1 (Munchi / Motion / Relapse / Confetti) and Reverb FX2 (Room) reuse stock's pre-allocated buffers (`0 KB` dynamic SDRAM).
- All 32 sample voices and the `38.44 MB` streamer pool are pre-allocated once at boot (`0 KB` dynamic SDRAM).

---

## 2. Lotar Engine, UI, `LOTAR 1c` Polish & Save Format

- **Lotar DSP (variant #4, ear-tested & approved by Roi):**
  - Ported from `lotar-v10.html` at 48 kHz; passive GOAT-style modal energy border (`k = 0.015 * 44100/48000`), default `Drive = 0%`, `Rattle = 0%`, soft output `ot / sqrt(1 + ot^2)`, `Exc LEVEL` max `100%` (`0 dB`).
  - Sample exciter (`sstart`, `slen`, `sspeed`, `splay` Once/Loop + Note-Off stop, `skey` Fixed/Follow, full-length RMS norm) + disk-task WAV pulse loader.
  - 8-case 48 kHz golden reference (`lotar_golden.npz`) passes `<= 0.5 dB/band`.
- **UI Layout (`Blue LCD` verified in Unicorn):**
  - **Main (8):** Left `LEVEL`, `DECAY`, `SIZE`, `VARIATION` | Right `ATTACK`, `RELEASE`, `BRIGHT`, `NECK SIZE`.
  - **LOTAR tab (5 equal 64 px sub-pages):** `Body` (7), `Col` (7), `Strum` (5), `Hnd` (5), `Exc` (8 + `"Load pulse"` button; right 4 knobs swap dynamically to `START`, `LENGTH`, `SPEED`, `PLAY` when `Smp:*` is selected).
  - **Keys 2×6 table:** Top row Pluck (`60..72`), bottom row Strum (lower octave).
- **`LOTAR 1c` Changes:**
  - **`Synth → GOAT` opens Screen 6 directly** with built-in **Taarija** default (`src/rack.c:rack_load_ask` returns `4`; `src/lxr_engine.c:lxr_load_msg_b2` handles `ask == 4`), matching LXR and Lotar (load `.ins` presets via Screen 6 `... → Load`).
  - **Lotar locked to Mono** (`src/env2_ui.c`, `src/chopmode2.c`, `src/insert_dsp.c`, `src/lxr_engine.c`) to prevent 2-voice CPU choke. *(Hardware note: Conf tab Poly Mode row remained visible on hardware while engine/sync locks Lotar to Mono — accepted by Roi.)*
  - **Screen 6 debug probe (`B: A: N: P: U: F:`)** intentionally kept for upcoming PM engines.
- **Save Format:**
  - Preset `.ins`: `BBINS 1`, `set lxrvoice 8`, 59 `lotar <k> <v>` lines + `lotar sample <name>` (`instruments/LOTAR/Lotar.ins`).
  - Project XML: `<lpad v="8"><lotar .../></lpad>` (stock-compatible sidecar tag).
  - Master FX reset writes `P_MFX = 0` on boot/load without breaking stock `settings.tml`.

---

## 3. Verification (`LOTAR 1b` & `LOTAR 1c`)

### Hardware Verification (Roi)
- **`GDRUM TEST` (`LOTAR 1b`):** All good. Confirmed **`B:1 A:1 U:00 F:1426k`**, zero `NoMem`, Master FX reset works, all knobs + WAV sample load + save/reload work.
- **Stress test:** GOAT + Lotar + Prism + Confetti/Munchi reached CPU 81–121% with zero `NoMem`. (2-voice Lotar CPU choke observed on `1b` → locked to Mono in `1c`.)
- **`LOTAR 1c`:** `Synth → GOAT` opens Screen 6 with Taarija, Lotar locked to Mono, accepted for commit (Conf tab Poly Mode row visibility noted above and accepted).

### Automated Tests (`LOTAR 1c`, `B2_ID 0xadb9ef78` — `./check.sh --fast`: 40/41 PASS)
- `fast.list` updated with `test_dynmem.py`, `test_lotar.py`, `test_lotarins.py`, and `test_lotar_e2e.py`.
- `test_b2load.py` updated for the 7-item LXR insert list (`["Off", "Phaser", "Flanger", "Gate", "Transnt", "LXR Drv", "RingMod"]`) — **0 failed**.
- `test_lotar_e2e.py` extended with check `8` (`Synth → GOAT` opens Screen 6 directly with built-in Taarija, no browser, `DYN_INSERT=0`) — **ALL PASS**.
- Only failure across all 41 suites: pre-existing `GOAT 1d`-base `test_lfo.py` (same 5 checks).
- Slowest suites (PC Windows): `test_goatins.py` (416s), `test_b2load.py` (332s), `test_instr.py` (313s), `test_goat.py` (295s), `test_synkit.py` (257s), `test_rackkit.py` (166s).

---

## 4. Files Modified / Added

- **Modified (27):** `HANDOFF.md`, `build.sh`, `registry/REGISTRY.md`, `src/chopmode2.c`, `src/clipsel2.c`, `src/cpu.c`, `src/dyn.h`, `src/dynmem.c`, `src/env2_ui.c`, `src/goat.c`, `src/goat.h`, `src/goat_pulse.c`, `src/insert.c`, `src/insert_dsp.c`, `src/instr.c`, `src/instr.h`, `src/keystrip2.c`, `src/lxr_engine.c`, `src/padmod2.c`, `src/rack.c`, `src/stretch.c`, `src/synkit.c`, `test_b2load.py`, `test_dynmem.py`, `test_goat.py`, `test_goatins.py`, `test_lxr.py`.
- **Added (11):** `LOTAR-THREAD-LOG.md`, `instruments/LOTAR/Lotar.ins`, `lotar_golden.npz`, `src/lotar.c`, `src/lotar.h`, `src/lotar_dsp.c`, `src/pm.c`, `src/pm.h`, `test_lotar.py`, `test_lotar_e2e.py`, `test_lotarins.py`.
- **Intentionally excluded from git:** `audio-examples/` (rendered `.wav` files).

## Next Steps
1. Roi pushes `lotar-engine` to GitHub (`git -C "E:\bbox mod\BBox-lotar" push -u github lotar-engine`).
2. Sync the Claude Bank 1 / Bank 2 memory map (`56,559 / 56,712 B`, `153 B` free; Bank 2 `413,280 B`, `B2_ID 0xadb9ef78`).
3. Build upcoming physical-modeling engines (Gasba, Gimbri, Ghaita, Bass) inside the shared `DYN_PM` pool (`0 B` added SDRAM).
4. Optional follow-up: hide the Poly Mode row on Lotar's Conf tab; investigate multi-Drum-Rack limits if needed.
