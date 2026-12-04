# The restart loop: handoff after SEQ 0m.3 (2026-12-03)

## Update (2026-12-03 night): DISCOKIT on 0m.3, and the SEQ MEM1 diagnostic

- Stock 3.1.9 loads "06 DISCOKIT" fine; 0m.3 restarts on it (menu load and boot load).
- Test copies in `E:\bbox mod\damaged project\` all load on 0m.3 from the menu. Each is a fresh project with parts of DISCOKIT put back:
  - DK pads, DK seqs, DK rest, DK pads+seqs, DK pads+rest
  - DK pads+rest big (241 KB)
  - DK small (DISCOKIT's exact content, indentation removed, 196 KB)
- 06 DISCOKIT HH (hi-hat pad emptied) loads from the menu but restarts when the unit opens it at boot.
- No single part is the trigger, and the results look marginal.
- Working theory: the SDRAM pool runs out. The firmware then spins (`b .` at 0x0808a37c) and the window watchdog resets the unit ~10 s later.
  - The mod's permanent blocks take ~978 KB that stock leaves free: Prism 0x56800 + EXTRA 0x46110 + stretch's str_bank 0x58000 (sizeof 0x57668).
- `MEM_DIAG=1 ./build.sh` builds "SEQ MEM1".
  - Code: src/memdiag.c in bank 2, with hooks in comp.c and cpu.c behind `#ifdef MEM_DIAG`.
  - Packaged in `../flash-seq-MEM1`, with a new BBEXTRA id.
  - The default build is unchanged: it still gives 0m.3 byte for byte (73eb7ee7..., BBEXTRA 9c3bc391...).
  - Tools middle label: `F<free KB now> m<lowest KB this boot>`.
  - Tools right label: `p<last boot's lowest KB> <how it ended>`:
    - W<pc>: watchdog (808a37c = the out-of-memory spin)
    - F<pc>: fault
    - R: plain reset or power-on
  - State is kept in backup SRAM at 0x38800ff0: MEM1 magic, lowest, last boot's lowest, boot count seen.
  - The diagnostic drops the bank-2 verdict readout (it shows "! no bank 2" instead). So test_b2load's 9 Tools-text checks fail on it by design.
- Planned fix once confirmed:
  - Allocate stretch's 360 KB only when a pad uses it.
  - Add a safety net: start with an empty project after two failed loads.

## Outcome (2026-12-03 evening): it is the old SD card, not the build

- A freshly made card runs (the user). The old card restarts ~10 s after the JOEBOX splash, even with BBEXTRA.BIN renamed away.
- The old card boots project "06 DISCOKIT". Two single-change copies still restarted: A (scale Minor -> Chromatic) and B (Seq 8's Length 15 / Ratio 3:5 / Realign 4 / Launch Cycle reset). So neither the 24-entry scale list nor those settings is the trigger.
- 0l .. 0m.3 save nothing new: the mod's saved XML names are identical in 0k and 0m.3, and every mod field in DISCOKIT is default except Seq 8.
- Both cards have the same global settings (settings.tml differs only in the preset name).
- DISCOKIT stands out: 119 multisample asset cells, 367 MB of samples. JOEBOX 3 also looped on this card.
- Not yet separated: the old card itself vs DISCOKIT's content. One test does it: copy DISCOKIT and its sample folders (0 jam, 0 Micromonsta02, 0 Multi XD, 0 MC202, 0 multisample) to the new card and boot it.
- The new card held 0m's BLACKBOX.bin (sha 3c249b8b...), not 0m.3's, at 18:30.
- The old card was put back as it was (settings.tml -> 06 DISCOKIT, BBEXTRA.BIN). Test copies "06 DISCOKIT A" / "B" are still in its Presets.
- The user continues testing on the new card.

The rest of this note is the earlier handoff.

Read this first. It covers what the last session found and fixed, what the unit shows now, and what to try next.

## What the unit shows

| Build on the unit | Result |
|---|---|
| Stock 3.1.9 | Runs fine. The bootloader is unharmed. |
| 0m, then 0l and JOEBOX 3 reinstalled | Restart cycle. |
| 0m.1, 0m.2 | Restart cycle. Tools reads `!.N`: bank 2 is not used, and the names-read mark is stuck. |
| **0m.3 (latest)** | **Better: the JOEBOX splash shows and bank 2 loads (paired). Still a restart cycle.** |

So the card loader's mark bugs are fixed. With bank 2 live, something still resets the unit. Most likely a crash (fault.c's handler records it, then resets) or the window watchdog.

## This folder

`E:\bbox mod\BBox-seq-0m3` is the exact source of the 0m.3 release:
- `out/` holds its build.
- `flash-seq-0m.3/BLACKBOX.bin` sha256 starts `73eb7ee73ff36ecf`, 785,399 bytes.
- `BBEXTRA.BIN` is unchanged since 0m: id 0xe22ab204, sum 0xecfbbcb8, 115,200 bytes.

How it was proven: the same folder with the 0m.3 change taken out rebuilt the released 0m.2 byte for byte, on both banks.

Work here, not in `BBox-seq`. Since 2026-12-03 ~16:45, `BBox-seq` holds a second session's unfinished arp work. That session moved git to branch `seqmod-arp` and split the SEQS page (seqpage.c / seqpage2.c / seqpage.h, build.sh, keystrip*, seqmod*). This folder has no `.git`. The 0l .. 0m.3 work is still uncommitted; the last commit is b2d8120 = 0k.

Setup:
- Build env: `. "/e/bbox mod/shim/env.sh"`, then cd back (env.sh changes the cwd). The python3 shim points at BBox-seq's .venv, which works from here.
- After every `./build.sh`, re-patch both images:
  - `python3 patch.py solo slice duck chord cond filter cpu od comp seqfix fx2 munchi master fault cave`
  - `python3 patch.py solo slice duck chord cond filter cpu od comp seqfix seqmod fx2 munchi master fault cave`
- `./release.sh "SEQ x"` writes `../flash-seq-x`. Package only on the user's go.

## What 0m.1 – 0m.3 fixed (src/b2load.c, the card loader)

These are three bugs. **JOEBOX 3 (public) has the same loader and all three bugs.**

1. **"Not yet" was taken as "not paired".**
   - The splash calls b2_present on every boot frame. It sums bank 2 under the NAMING mark.
   - The loader's first look often landed mid-read. It took that as unpaired, rewrote a good bank 2, and restarted. Endless.
   - **0m.1:** the loader waits while the pairing is undecided. After 10 s (xTaskGetTickCount, FUN_08088d20) a mark still up is taken as dead.
2. **The loader's restart could land mid-read** and leave NAMING stuck. **0m.2:** restart() clears the mark with interrupts off.
3. **The claim look (owned()) on a paired boot** put the splash's live NAMING back after the splash had taken it down.
   - Every power-on then started with "N" stuck: stock splash, bank 2 off, a rewrite and a restart after 10 s.
   - **0m.3:** no dead-mark rule once paired.
   - test_b2load.py "CLAIM LOOK WITH THE SPLASH MID-READ" reproduces it: it fails on 0m.2 and passes on 0m.3.

Also:
- The try count key is now "TRI4".
- At most 2 rewrites per payload. Only a paired boot clears the count.
- The Tools CPU readout explains an unpaired bank 2: `!` + file verdict (`+` ok, `-` none, `?` wrong, `.` not looked) + `F` (not ours) + the tries digit + a stuck-mark letter (S / N / C).
- **With bank 2 paired there is no `!`**, so the readout says nothing about this loop.

Tests: a full check.sh ran on the 0m.3 code with the old key (61 suites, 0 unexpected failures). After the key change, b2load / image / cpu / splash / bank2 passed here.

## Why 0l and JOEBOX 3 looping does not prove a shared crash

They carry loader bugs 1–3, and bug 1 with a stuck mark loops on its own. 0m.3 is the first build without them. So the loop that remains may be specific to 0l / 0m code, or to saved state on the card.

## Next steps, cheapest first

1. **Ask exactly when it restarts.**
   - During the JOEBOX splash? As the main screen appears? After some seconds on a screen?
   - Which screen does it come up on? The unit opens the LAST screen at boot, so page hooks run at boot. The 0m testing was on the Keys page.
   - Ask for a short video if possible.
2. **Fresh card test.** Use a card with only BLACKBOX.bin + BBEXTRA.BIN: no projects, presets or settings.
   - If the loop stops, saved state is the trigger. Candidates: the last screen (Keys / SEQS); the Scale setting = User or Hijaz Kar (0l); chord / latch / arp settings; project XML (role, ratchet, Mode Matrix).
   - Then put the files back a few at a time.
3. **Crash display build.** `FAULT_SHOW=1 ./build.sh`, for a diagnostic only, never a release.
   - It freezes on the screen with the record:
     - FFFF = fault: rows 1 PC, 2 LR, 3 xPSR, 4 CFSR, 5 HFSR, 6 MMFAR, 7 BFAR.
     - DDDD = watchdog: rows 1 PC, 2 LR, 4 / 5 the two task stamps' ages (over 3,749 = that task stopped).
   - It needs ~743 more bytes of bank 1, and only 9 are free.
     - The image ends at 0x080FFBF7; the limit is 0x080FFC00. That limit is conservative: an image ending at 0x080FFC0B verified.
     - The image size must never be 31 mod 32.
     - So cut some bank-1 feature in the diagnostic copy only.
   - Map the PC with `arm-none-eabi-addr2line -e out/cave.elf <pc>`. A PC in 0x081xxxxx is bank-2 code. A stock address means: follow the LR.
4. **The records are already on the unit, in backup SRAM** (they survive resets):
   - FAULT_REC 0x38800f78 (magic "FLT1" 0x31544c46; PC is word 1).
   - WDG_REC 0x38800fb8 ("WDG1").
   - BOOT_REC 0x38800fd8 ([1] = RCC_RSR at boot: bit 24 software reset = fault handler or loader restart; bit 28 WWDG1 reset).
   - This build has no USB poke (attic/test_usbdev.py), so only a screen display can show them.
   - A small alternative to FAULT_SHOW: show RSR bits + the FAULT_REC PC on the Tools readout. That only helps if the unit stays up long enough to reach Tools.

## 0l / 0m code that runs at boot (suspects, unverified)

- **scales_init (keystrip.c).** It writes the 24th slot of stock's scale table (0x24015a38 + 23 × 0x1c). It does this through the startup-table entry 0x080cab64. The Scale setting is registered with count 24. Is the slot really free?
- **The Keys strip state.** It sits in SDRAM inside master.c's EXTRA_BYTES (`sizeof(struct keystrip) <= 0x2000` assert). 0m added `press[128]`.
- **The chord state** at 0x2405ffa4, exactly 44 bytes, ending at the meter state M 0x2405ffd0.
- **The Keys page hooks**, if the unit boots into Keys. They are chord mode's kc_press (vtable 0x080f0918) and the strip draw (0x080f090c).
- Stock RAM is not cleared on a reset, and the mod has no .bss (cave.ld discards it). State left from a crashed boot is still there on the next boot.

## Rules (the user's)

- Package only on their go.
- Commit only after they confirm on the unit; never push.
- Always show UI changes with preview PNGs.
- Never rebuild out/ while check.sh runs.
- They use Remote Control: put any question, with its choices, in the closing message.
