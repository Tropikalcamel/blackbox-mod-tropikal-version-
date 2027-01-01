# Lotar Engine — Thread Documentation Log

**Date:** 2027-01-01
**Worktree:** `E:\bbox mod\BBox-lotar` (branch `lotar-engine`, ready to commit)
**Base:** `GOAT 1d` (`0a410c0`, branch `goat-engine` in `E:\bbox mod\BBox-goat`) on Blackbox 3.1.9 (JOEBOX)
**Source of truth:** `E:\bbox mod\claude-memory\emulators\lotar-v10.html` (approved `D0` / `lotar-roi-1`)
**Packaged builds:** `E:\bbox mod\flash-lotar-1a` (superseded), `E:\bbox mod\flash-lotar-1b`, **`E:\bbox mod\flash-lotar-1c`** (final hardware-tested build)

---

## 1. Memory Budget (PC Build, ARM GCC 15.2.1 — Final `LOTAR 1c`)

| Region | Size | Delta vs `GOAT 1d` | Notes |
|---|---:|---:|---|
| Bank 1 (`.cave`) | `56,559 / 56,712 B` | `-32 B` | **153 B free** (shared GOAT dispatch hooks) |
| Bank 2 (`BBEXTRA.BIN`) | `413,280 B` | `+33,142 B` | `B2_ID 0xadb9ef78`, `chk = 0x300d208e` |
| Permanent SDRAM (`DYN_END`) | `0x53410` | `+0 B` | Unchanged |
| Dynamic heap (`DYN_PM`, slot 5) | `272 KB` (`0x44000`) | `-124 KB` vs separate | Shared pool (`sizeof(struct pm_bank) = 270,184 B` / `0x41f68`): 4 voices, 16-pad union, shared 64-file / `128 KB` WAV pulse bank |

---

## 2. Engine & DSP Work (`src/lotar.h`, `src/lotar.c`, `src/lotar_dsp.c`)

1. **Core physical model ported from `lotar-v10.html` (`SR = 48,000 Hz`):**
   - Phase-delay-correct Karplus-Strong string loop (`LOTAR_DL = 1152`) with 4th-order dispersion allpass and pick-position comb (`LOTAR_EXCB = 544`).
   - 12-mode skin / measured bowl body resonator + air mode, one-way string-to-body coupling, neck shelf, DC blocker, notch filter, high-cut, and silence detector.
   - Colour section: tracked fundamental sine with FM (`fmr`, `fm`) + 4-bump soft fold (`soft_fold`, `fpath`).
   - Hand knock (Old Push + Hertz contact `Palm`, `Finger`, `Stick`, `Mallet`, `Knuckle`, with NaN guard).
   - Option A live free-time tremolo strum (lower octave `< 60` = Strum with hold + Note-Off release tail; upper octave `>= 60` = Pluck; 1-octave keymap).
2. **HTML-vs-C golden verification (`lotar_golden.npz`, 48 kHz):**
   - Fixed 3 port mismatches: exact exciter RMS normalization, exact `seed` + `stepPath` fold register, and Hertz contact `sqrt(tn0/tc0)` level trim.
   - All 8 golden cases pass `<= 0.5 dB/band` in `test_lotar.py`.
3. **44.1 kHz vs 48 kHz sample-rate audit:**
   - Confirmed `lotar_golden.npz` and `lotar-v10.html` live WebAudio run at 48 kHz; delay lines, phase-delay/dispersion, string decay, all filters (clamped `<= 0.45 * SR`), strum timers, and 44.1/48 kHz WAV pulse resampling (`ex_pcm_rate = pu->rate / 48000`) verified SR-scaled.
   - Fixed Sample exciter (`exc = 5`) `-3.7 dB` RMS under-normalization (switched to full-length scan up to 4800 samples).
   - Noted non-SR-scaled constants shared by both HTML and C (`T->a` string loop LP, knock/slap/noise body drive, Tap/Breath LP poles, 24-sample plectrum click, `0.002` DC blocker), static soft-fold path drift in C, and 96 kHz WAV truncation to 50 ms (`LOTAR_PCM = 4800`).
4. **Roi's ear-test #4 (resonator clipping fix):**
   - Added passive GOAT-style modal energy border inside the body loop (`bl = 1 / (1 + k * b^2)`, `k = 0.015 * 44100/48000`, `re *= bl`, `im *= bl`).
   - Set default `drv = 0%`, `rattle = 0%`, and switched final output ceiling from `tanh` to GOAT-style `ot / sqrt(1 + ot^2)`.
   - Swept all 34 knobs (`0% -> 100%`) for dB boost (highest baseline peak `-4.9 dBFS`, RMS `-19.2 dBFS`; top boosters were `SERIES` `+4.8 dB RMS`, `RELEASE` `+3.8 dB`, `Exc LEVEL` `+3.7 dB`, `A/B MIX` `+3.4 dB`, `RATTLE` `+2.1 dB`).
   - Capped `Exc LEVEL` (`exl`) at `1.0` (`100%` = `0 dB` max).
5. **Sample exciter & WAV import (`goat_pulse.c` + `lotar.c` + `lotar_dsp.c`):**
   - Wired `"Load pulse"` button on `Exc` page via disk-task WAV loader (`keep->io`, coexisting with GOAT).
   - Wired `sstart` (0–95%), `slen` (2–4000 ms), `sspeed` (-24..+24 st), `splay` (`Once` / `Loop while held` + Note-Off stop), `skey` (`Fixed` / `Follow` note), and 0.5 ms / 3 ms edge fades.
   - Loading an Own WAV automatically sets `exc = 5`, `smp = 3` (`Smp:Own`).
6. **Persistence (`.ins` and XML):**
   - `.ins` format: `BBINS 1`, `set lxrvoice 8`, 59 `lotar <k> <v>` lines + `lotar sample <name>`. Created/updated `instruments/LOTAR/Lotar.ins` (`drv 0`, `rattle 0`).
   - Project XML: `<lpad v="8"><lotar .../></lpad>` (stock-compatible sidecar tag).

---

## 3. UI Evolution & Final Approved Layout (`Blue LCD` Verified)

- **Main (8/8 knobs):**
  - Left: `LEVEL`, `DECAY`, `SIZE`, `VARIATION`
  - Right: `ATTACK`, `RELEASE`, `BRIGHT`, `NECK SIZE`
- **LOTAR tab (5 equal 64 px sub-pages: `Body | Col | Strum | Hnd | Exc`):**
  - **`Body` (7):** `TYPE`, `SHAPE`, `ATTACK`, `RELEASE`, `HARMONY`, `AIR TONE`, `BODY TONE` (`SERIES` removed).
  - **`Col` (7):** `AMOUNT`, `FOLD/FM` (`17/83`), `FM RATIO`, `PATH`, `SOFT FOLD`, `FILTER`, `RES` (`A/B MIX` & `DRIVE` removed; BB `FILTER` & `RES` last).
  - **`Strum` (5):** `FREE TIME`, `TOP SPEED`, `SWEEP`, `OPEN STR`, `SWELL`.
  - **`Hnd` (5):** `KNOCK`, `HAND`, `WEIGHT`, `BOUNCE`, `CRACK` (Metal Rattle removed).
  - **`Exc` (8 + `"Load pulse"` top button):**
    - `EXCITER` cycles 8 options (`Plectrum`, `Finger`, `ThmbSlap`, `Hammer`, `Smp:Tap`, `Smp:Clck`, `Smp:Brth`, `Smp:Own` — `Particles` removed).
    - Left: `EXCITER`, `LEVEL` (`0–100%`, max `0 dB`), `CUTOFF`, `PICK POS`.
    - Right (non-Sample): `NOISE LVL`, `NOISE CUT`, `FNGR DAMP`, `STR HARM`.
    - Right (Sample `Smp:*`, dynamically swapped on `fw_pad_refresh`): `START`, `LENGTH`, `SPEED`, `PLAY` (`Once/Fix`, `Once/Fol`, `Loop/Fix`, `Loop/Fol`).
- **Keys 2×6 table (`src/keystrip2.c`):** Top row = Pluck (`60..72`), bottom row = Strum (lower octave).
- **Model screen (`src/clipsel2.c`):** Resonator spectrum + `Model: Lotar` + temporary diagnostic probe `B: A: N: P: U: F:` (includes free SDRAM `F:<kb>k`).
- **UI preview artifact:** `lotar-final-ui.md` / `lotar-final-ui.png` (montage fixed to `1952×976` from 5 `640×480` emulator captures).

---

## 4. Audits & Bug Fixes Completed

1. **12 C code-review fixes (2 review agents):**
   - Made `l_def` a full `struct lotar_patch` (prevented 64 B `.rodata` read past end in `lotar_get`).
   - Fixed `goat_pulse_poll` / `lotar_pulse_poll` `keep->io` arbitration and `goat_keep` `known` / `lotar_known` gating.
   - Fixed Hertz contact NaN guard + silence detector NaN kill.
   - Fixed `env2_ui.c` `s->ui_eligible = 0` on same-pad model switch; added `"Lotar"` at index 8 in `instr.c`; added `knob_cubes` on `Col` `FILTER`/`RES`.
   - Fixed `lotar_knob_set` to write into `keep->p[q]` when `B:0` and transfer cleanly when `B:1` arrives.
2. **7 GOAT-vs-Lotar comparison fixes (2 comparator agents):**
   - Cleared `r->load_cell = 0` in `src/rack.c` on `Synth -> LOTAR`.
   - Added kit pad guard (`if (kit_of(mem, q)) return 1;`), `fw_pad_clear`, and fresh `lotar_get(0, 0)` load in `src/lxr_engine.c`.
   - Made `struct lotar_file.state` `volatile uint8_t`; cleared stale `k->wait` in `src/goat.c`.
   - Fixed `lotar_pulse_poll` stale `keep->io` reclaim after `dyn_release`, `lp_end` with `dmb`, `GF_FREE + dmb` before `lotar_sounding`, split `fmt ` chunk re-read past 1536 B, `WAVE_FORMAT_EXTENSIBLE` `0xfffe`, and `o->rate / 10u` cap; made `lotar_pulse_state` strictly read-only; flushed `keep->wait` in `lotar_pulse_set`.
3. **4 LXR-vs-Lotar comparison fixes (2 audit agents):**
   - Fixed corrupt `fw_pad_clear()` `ref` struct in `src/lxr_engine.c` (`uint32_t tag = 0x080eaf38u; uint16_t id, r;`) — previously wiped Pad 0 instead of target pad `q`.
   - Fixed `LM_DRIVE` modulation in `src/lotar_dsp.c` to modulate `couple` (`SERIES`) instead of `drv`.
   - Fixed Sample exciter full-length RMS scan in `src/lotar_dsp.c`.
   - Fixed copy-pasted `"Drum as it was loaded"` (`src/rack.c`) and `"No drum yet"` (`src/env2_ui.c`) strings for Lotar.

---

## 5. Audio Examples Rendered (`E:\bbox mod\BBox-lotar\audio-examples\`)

- **ARM Unicorn 48 kHz renders (pre-#4):** `01-default-pluck-phrase.wav`, `02-strum-tremolo-mawal.wav`, `03-exciters-showcase.wav`, `04-body-metal-knock.wav`, `05-colour-softfold-fm.wav`, `06-poly2-pluck-strum-groove.wav`.
- **Resonator border A/B/C/D ear-test (48 kHz, `rattle = 0`):** `ear-A-current.wav`, `ear-B-border-004.wav`, `ear-C-border-004-clean-out.wav`, `ear-D-border-015-clean-out.wav` (**#4 chosen by Roi**).
- **Exciters on #4 (48 kHz):** `exc-0-plectrum.wav`, `exc-1-finger.wav`, `exc-2-thumb-slap.wav`, `exc-3-hammer.wav`, `exc-4-particles.wav`, `exc-5-sample-tap.wav`.
- **New `Exc LEVEL` max `0 dB` (48 kHz):** `exc-level-max-0db.wav`, `exc-full-level-finger.wav`, `exc-full-level-plectrum.wav`.

---

## 6. Test Suites Built & Results (`B2_ID 0x20ead3c0`)

- **New permanent Lotar suites:**
  - `test_lotar.py` — **ALL PASS** (11/11: pluck, strum + Note-Off, Poly 2, `.ins` 59-line round-trip, 37-knob API, 8-case 48 kHz golden `<= 0.5 dB/band`, Hertz NaN guard, `LM_DRIVE -> couple`, Sample exciter full RMS).
  - `test_lotarins.py` — **ALL PASS** (Model screen, Main 8 knobs, 5 LOTAR sub-pages, 8 exciter types + dynamic Sample swap, Conf Poly Mode, audio, `B:0` knobs, GOAT+Lotar WAV import, `.ins` save).
  - `test_lotar_e2e.py` — **ALL PASS** (`dyn_poll` alloc, pluck/strum audio, probe counts, GOAT→Lotar, Slicer→Lotar + Pad 0 preservation, Keys 2×6, Play triggers).
- **`check.sh --fast` + Lotar suites (40 suites total):** **36 / 40 PASS**.
  - 4 failures inspected:
    1. `test_lxr.py` (1): expects max model `7`, now `8`.
    2. `test_goatins.py` (1): expects last model `7 (GOAT)`, now `8 (LOTAR)`.
    3. `test_b2load.py` (1): `master_register` hit `emu.py` 2M instruction cap with 413 KB Bank 2 (`count=5_000_000` added in `test_b2load.py`, not yet re-run).
    4. `test_lfo.py` (5): pre-existing on `GOAT 1d` base (`E:\bbox mod\BBox-goat` verified identical 5 failures).

---

## 7. `NoMem` Resolution (`LOTAR 1b`) & Final Polish (`LOTAR 1c`)

- **Root cause (4 compounding bugs):** `settings.tml` persisted `mfx="2"` (`MFX_PRISM`, `346 KB`) globally; `stretch_bank()` unconditionally requested `DYN_STRETCH` (`352 KB`) on boot; Synth audio required `DYN_INSERT` (`134 KB`) even when Insert FX was Off; `DYN_RESERVE = 1,024 KB` locked >50% of stock's `~1.73 MB` free heap while `DYN_GOAT` (`252 KB`) + `DYN_LOTAR` (`144 KB`) used separate slots and `dynmem.c:needs()` never dropped cleared bits. (`GDRUM TEST` vs `06 DISCOKIT` showed zero XML/WAV limit violations.)
- **Option B + M1 (`LOTAR 1b`, hardware-verified):** Gated `DYN_STRETCH`, decoupled Synth from `DYN_INSERT` (`volatile uint8_t lxr_scan` at `dyn_state + 0x4c`), merged GOAT + Lotar into shared `DYN_PM` (`272 KB`, `src/pm.h`, `src/pm.c`, duplicate WAV parser removed from `lotar.c`), lowered `DYN_RESERVE` to `256 KB`, fixed `scan_needs` / `dyn_release()` / one-shot `s->want` / 2-block LIFO-edge auto-free, added `synth_prepare_pad()`, and reset Master FX to `Off` (`fw_set(SETTINGS, P_MFX, 0)`) in `dyn_release()`. Hardware confirmed **`B:1 A:1 U:00 F:1426k`**, zero `NoMem`, saving & WAV load working.
- **`LOTAR 1c` polish (unit-tested 10/10 & hardware-verified):**
  - `Synth → GOAT` opens **Screen 6** directly with built-in **Taarija** default (`src/rack.c:rack_load_ask` returns `4`; `src/lxr_engine.c:lxr_load_msg_b2` handles `ask == 4`).
  - Lotar locked to **Mono** (`src/env2_ui.c`, `src/chopmode2.c`, `src/insert_dsp.c`, `src/lxr_engine.c`) to prevent 2-voice CPU choke. *(Hardware note: Conf tab Poly Mode row remained visible on hardware while engine/sync locks Lotar to Mono — accepted by Roi.)*
  - Screen 6 debug probe (`B: A: N: P: U: F:`) intentionally kept for upcoming PM engines.
  - Packaged in `E:\bbox mod\flash-lotar-1c` (`BLACKBOX.bin` `785,255 B` sha256 `16fdbfaa515faf42`, `BBEXTRA.BIN` `413,280 B`, `B2_ID 0xadb9ef78`, `chk = 0x300d208e`).
- See [HANDOFF.md](file:///E:/bbox%20mod/BBox-lotar/HANDOFF.md) for the complete final summary, test results, and next steps.
