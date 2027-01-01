# CPU Optimization Thread — Handoff (`cpu-opt`)

**Date:** 2027-01-01
**Worktree:** `E:\bbox mod\BBox-cpu` (branch `cpu-opt`)
**Base:** `LOTAR 1c` (`1ae80a8` on `lotar-engine` in `E:\bbox mod\BBox-lotar`)
**Clean packaged build:** `E:\bbox mod\flash-cpu-opt\` (`BLACKBOX.bin` `785,255 B` sha256 `AFDDE336…`, `BBEXTRA.BIN` `437,824 B` `B2_ID 0xffe66463` sha256 `015DDA17…`)

---

## 1. Hardware Findings (Tested on Unit via DWT / Register Probe)

### STM32H7 Cache, MPU & FMC (Stock 3.1.9 — already optimal)
- `SCB_CCR` (`0xE000ED14`) = `0x00070210`: L1 I-Cache ON, L1 D-Cache ON, Branch Prediction ON.
- `MPU_CTRL` (`0xE000ED94`) = `0x05`: MPU enabled + privileged default map.
- `SDRAM MPU_RASR` (`0xC0000000`, 64 MB) = `0x13030033`: **Write-Back cached** (`TEX=0, S=0, C=1, B=1`, XN=1, full RW).
- `FMC_SDCR1` (`0x52004140`) = `0x00003969`, `FMC_SDTR1` (`0x52004148`) = `0x01116371`: **32-bit SDRAM bus, HCLK/2, CAS Latency 2, Read Burst ON**.
- **Conclusion:** Stock already runs FMC/MPU/Cache at full speed; no MPU or FMC register changes needed.

### Measured Per-Engine Audio Block Budget (`B = 1,064k` cycles / block)
| Engine | Baseline (`LOTAR 1c`) | Final (`cpu-opt`) | Notes |
|---|---:|---:|---|
| **Lotar Pluck (1 voice)** | `193k / 229k` (18% / 22%) | **`119k / 157k` (11% / 15%)** | **-39%** steady |
| **Lotar Poly 2 (2 Plucks)** | *(choked; locked Mono)* | **`240k / 317k` (23% / 30%)** | Unlocked & hardware-verified |
| **Lotar Strum (4 strings)** | `448k / 945k` (42% / 89%) | **`239k / 728k` (22.5% / 68%)** | **-47%** steady (`1.87×` faster) |
| **Lotar Note-On (`N`)** | `402k` (38%) | **`55k–80k` (5–7.5%)** | **5× faster** warm trigger |
| **GOAT Mono (Taarija)** | `189k / 207k` (18%) | `189k / 207k` (18%) | Stack-staging `t[48]` tested & reverted (L1 D-Cache already keeps 1.1 KB hot); fast LUT trig + 2-sample LPG kept |
| **GOAT Poly 2** | `290k / 400k` (27% / 38%) | `290k / 400k` (27% / 38%) | `N: 71/132k` |
| **LXR single pad** | — | **`46k / 51k` (4%)** | After `-O2`; `N: 1/2k` |
| **Synth Kit (multi-voice)** | — | **`66k–81k / 149k` (6–8%, peak 14%)** | After `-O2`; `N: 5/6k` |
| **Pad Filter (`FLT`)** | — | **`0–1k` (< 0.1%)** | Negligible |

---

## 2. What Was Done (Memory & Code)

- **Memory (PC build, ARM GCC 15.2.1):**
  - Bank 1 (`.cave`): `56,559 / 56,712 B` (**+0 B** vs `LOTAR 1c`, `153 B` free).
  - Bank 2 (`BBEXTRA.BIN`): `437,824 B` (`.bank2` `437,782 B`, `+24.5 KB` for shared 4 KB sin LUT + `-O2` on Bank 2 DSP).
  - Permanent SDRAM (`DYN_END`): `0x53410` (**+0 B**).
  - Dynamic heap (`DYN_PM`): `272 KB` unchanged (`struct pm_bank` grew `+2.5 KB`, fits cleanly inside `DYN_PM_BYTES`).
  - Save format: **unchanged**.
- **Files modified:**
  - `src/lotar_sin.inc` (new): 1024-entry `pm_sin_tab[1025]` (`-106 dB` linear-interp error, Bank 2 `.rodata`).
  - `src/pm.h`, `src/pm.c`: export `pm_sin_tab`, `-O2` on `pm.c`.
  - `src/lotar.h`, `src/lotar_dsp.c`, `src/lotar.c`: `pm_sin_tab` for Colour/FM and Hann exciters, 129-entry `soft_fold` LUT, inline exciter fast-path, 8-sample `en_sq` decimation, exact `c*sqrt(c)`/`c*c*sqrt(c)` Hertz contact, stack-staged 13-mode body resonator, integer `zi/zf` delay read, precomputed Skin `body_modes` power tables, `-O2` on `lotar.c`.
  - `src/goat_dsp.c`, `src/goat.c`: `pm_sin_tab` LUT for FM/buzz/shake/sub/LPG/hit pulse, 2-sample LPG decay update (exact during attack), `-O2` on `goat.c`.
  - `src/env2_ui.c`, `src/chopmode2.c`, `src/lxr_engine.c`, `src/insert_dsp.c`: unlocked `Mono / Poly 2` on Lotar.
  - `src/od_dsp.c`, `src/env2_dsp.c`, `build.sh`: `-O2` on LXR-02, Synth Kit, Munchi Delay, Overdrive, Env 2; added `src/lotar_sin.inc` to `B2_ID` hash.
  - `test_lotarins.py`, `test_lotar_e2e.py`: updated Poly Mode assertions for unlocked Lotar Poly 2.

---

## 3. Verification

- `./check.sh --fast`: **40 / 41 PASS** (only failure is pre-existing `test_lfo.py` from `GOAT 1d` base).
- Golden audio tests: `test_lotar.py` **11/11 PASS** (8 cases `<= 0.5 dB/band`), `test_goat.py` **46/46 PASS** (worst diff `0.26% / 0.17 dB/band`).
- Hardware ear-test: **PASSED** by Roi (Lotar Pluck, Strum, Poly 2, GOAT, Synth Kit).

---

## 4. Next Steps & Open Questions

- **Merge:** `cpu-opt` is ready to merge into `lotar-engine` (or carry forward into upcoming PM engines: Gimbri, Ghaita, Gasba, Bass — all future PM engines can reuse `pm_sin_tab` in `pm.h`).
- **Diagnostic folders:** temporary probe builds (`flash-cpu-probe`, `flash-cpu-probe2`, `flash-cpu-opt1`, `flash-cpu-opt2`, `flash-cpu-opt3`) can be deleted whenever Roi wants; `flash-cpu-opt` is the clean final build.
