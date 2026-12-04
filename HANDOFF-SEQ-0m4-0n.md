# Handoff: SEQ 0m.4 → 0m.5 → 0n (2026-12-03 .. 12-04)

What this session did, where everything is, and what is open. Read this before continuing the arp.

## Status at a glance

| Build | What | Unit result | Where |
|---|---|---|---|
| 0m.3 | last build before this work | restart loop loading "06 DISCOKIT" | commit 290405d on `seqmod-0b` |
| MEM1 | 0m.3 + SDRAM diagnostic | proved the cause (see below) | `E:\bbox mod\flash-seq-MEM1` |
| 0m.4 | SDRAM taken as needed | **notes did not play** (patcher bug) | `flash-seq-0m.4-BAD-notes-dont-play` (do not use) |
| **0m.5** | 0m.4 + patcher fix | **works on the unit** (DISCOKIT loads, notes play) | `flash-seq-0m.5`; **committed f2074e4 on `seqmod-0b`** (not pushed) |
| 0n | 0m.5 + the arp, ported | **arp does not work, Latch does not work** | `flash-seq-0n`; branch `seqmod-arp2`, uncommitted |

Rules kept throughout: package only on the user's go; commit only after the unit confirms, never push; show UI changes with
preview PNGs; never rebuild out/ while check.sh runs; the user's SD cards are read-only (work on copies).

## 1. The restart loop: root cause (proven)

- Project "06 DISCOKIT" (20 pads, 1181 sequence events, Poly 6 and Poly 8 pads, ~14 MB of samples) restarted the unit
  ~10 s after loading on 0m.3; stock 3.1.9 loads it.
- The firmware has one 64 MB SDRAM pool: permanent allocations bump up from the bottom (FUN_0804436c, pointer
  0x2400008c), the sample heap grows down from the top (FUN_08044404 / free FUN_08044470, pointer 0x24000088). When a
  request does not fit, the firmware spins (`b .` at 0x0808a37c) and the window watchdog resets the unit.
- The mod took ~978 KB permanently at boot (Prism 0x56800 + extras + stretch's area). The diagnostic build SEQ MEM1
  showed on the unit: lowest free 10 KB ("DK small"), 46 KB (DISCOKIT / DK mono), and a watchdog reset at
  **W808a37c** = the out-of-memory spin. An empty project: 700 KB. Proven: SDRAM exhaustion while loading.
- The user's choice: no effect is shrunk; find another way ("have always the master FX off in every load" was the
  user's idea; implemented as: everything is handed back before every load, see below).

## 2. SEQ 0m.4 / 0m.5: SDRAM taken as needed

Source of truth now: commit **f2074e4** on `seqmod-0b` (built from `E:\bbox mod\BBox-seq-0m4`, reproduced byte for
byte: BLACKBOX.bin sha256 5fc18574…, BBEXTRA.BIN 31e9aad7…).

- **Permanent at boot: ~59 KB only** (`src/dyn.h`: DYN_FIRST .. DYN_END, offsets keep the old `0x56800 + x` form;
  `master_block()` still returns the base): dyn state, LFOs, S950 bank, note repeat, clipper, filter crossfade, the
  heap-block table, seqmod, pianostrip, seqpage, keystrip.
- **From the sample heap, only while needed** (`src/dynmem.c`, bank 2): Prism / Tape (Master FX is Prism or Tape),
  the pad inserts (a pad's Insert or Input on), stretch's area (a pad's Stretch not Stock, or a screen asks), the EQ
  analyser (the EQ screen asks). Taken only when no preset load runs, the heap edge has been still ~1 s, and ≥ 1 MB
  stays free; one block per second at most. Not enough room → the effect stays bypassed, Tools shows **"NoMem"**.
- **Thread safety**: the firmware heap has no lock. The audio task only decides (`dyn_tick` sets `ask`); the GUI
  task takes the block (`dyn_poll`, from `theme_compose`) with interrupts off for the few instructions; frees too.
- **Before every preset load** (`dyn_request_thunk` on the five calls to RequestPresetLoad FUN_08090b78:
  0x0809E172, 0x0809E1F4, 0x0809E2F6, 0x0809E8A6, 0x0809E94E): every block is handed back (after the audio task
  finishes 2 blocks and the GUI task 2 frames), so the load meets the pool as stock does, less ~59 KB. Prism etc. are
  taken back ~2–3 s after the load. Master FX is NOT switched off: the setting stays, its memory is released.
- **Safety net** (backup SRAM 0x38800f68 LOAD_MARK / 0x38800f6c LOAD_FAILS): two boots in a row that die during
  their own load → the next boot skips its project (empty session, Tools **"Skip"**); any load that finishes clears
  it; a project the user picks (later than ~30 s after boot) is never skipped. (A bug found by the new test, fixed:
  a skip used to reset the count, so the unit would have cycled crash, crash, skip, crash.)
- The overdrive curve moved to bank 2 (`od_dsp.c`) for room in bank 1.
- **0m.4's bug, fixed in 0m.5**: `patches/thumb.py`'s `symbols()` kept the last nm entry; bank 2 has a *static*
  `seq_set`, and once bank 2 grew it won over the global one, so the note-seq vtable's add / update pointed into
  bank 2 → notes did not play. Now a global symbol always wins and a name only statics share is refused. `emu.py` the
  same.

## 3. New and changed tests (all in f2074e4)

- `test_dynmem.py` (38 checks): taking, holding, releasing blocks; never while loading; no room → NoMem; interrupts
  off around the heap; the safety net's count / skip / clear.
- `test_patchtargets.py` + `patch_targets.txt`: every patched branch / pointer into our code (468 sites, 471 with the
  arp) is a symbol's first byte, the global where one has the name, and the one recorded. A deliberate hook change =
  `python3 test_patchtargets.py --update` and read the diff. Proven to fail on the bad 0m.4 image.
- `test_discokit.py` + `testdata/discokit/preset.xml`: DISCOKIT through the firmware's own loader and writer (no
  samples): loads, no out-of-memory, heap given back, every element round-trips, savexml == stock's writer.
  (The user's project file is in the repo: remove before pushing if the repo is public.)
- `test_seqfix.py` checks the vtable in both images; layout tests follow the new offsets.
- Full suite: 64 suites, 0 unexpected failures, 8 known environmental (no clang / Mac DSP here).
- Line endings: `src/dynmem.c` is kept CRLF on purpose — B2_ID is a hash of the raw bank-2 sources; changing its
  endings changes bank 2's id.

## 4. SEQ 0n: the arp ported onto 0m.5 (NOT working on the unit)

- Branch **`seqmod-arp2`** from f2074e4, worktree **`E:\bbox mod\BBox-seq-arp2`**, all changes uncommitted.
- Source of the arp: the main checkout `E:\bbox mod\BBox-seq` (branch `seqmod-arp`, base b2d8120, uncommitted; it is
  0l..0m.3 + the arp). Its arp delta vs 290405d is 17 files; **untouched by this session**.
- Ported: 14 files copied as-is (0m.5 never touched them): `src/arp.c`, `duck.c`, `keystrip.h`, `keystrip2.c`,
  `ratchet.c`, `seqmod.c`, `seqmod.h`, `seqmod_thunk.S`, `seqpage.c`, `seqpage.h`, `seqpage2.c`, `test_keystrip.py`,
  `test_seqmod.py`, `patches/seqmod.py`. Merged by hand: `build.sh` (bank 2 += seqpage2 arp; B2_ID now also hashes
  `seqpage.h seqmod.h dyn.h` — dyn.h was missing in 0m.5), `src/dyn.h` (DYN_END → 0x56800+0x48110: the arp's 0x2000
  at ARP_OFFSET 0x46110), `src/master.c` (the arp's first word cleared at boot), `test_prism.py`, `test_dynmem.py`.
  `test_b2load.py`: two stale checks fixed (they expected a mark after the version name, removed in 0m.1).
  `patch_targets.txt`: +3 arp hooks. Version name "SEQ 0n".
- Emulator: 64 suites, 0 unexpected. Package `flash-seq-0n`: BLACKBOX.bin 1db0b726…, BBEXTRA.BIN dfc6b926….

### On the unit (the user, 2026-12-04): the arp does not work, Latch does not work

Not diagnosed yet. Facts and leads for the next session:
- **The arp was never confirmed on the unit**, also not on the original `seqmod-arp` branch (emulator only). So it is
  open whether the port broke it or it never worked on hardware. First step: flash the original branch's build
  (built from `E:\bbox mod\BBox-seq`, which is 0m.3-based: DISCOKIT will restart there, use another project) and see
  whether arp and Latch work there.
- **Latch was fixed in 0m from the unit's findings** (it holds released keys until the next press or Latch off); check
  on 0m.5 whether it works there (not asked yet), then in 0n it does not. Latch is in `keystrip.c` / `keystrip2.c`; the
  arp branch changed `keystrip2.c` (+94 lines) and added two live-key hooks on the key router's sound call
  (`bl 0x0805F32C` at **0x0804F884** key-on, **0x0804FA44** key-off → `seqmod_arp_keyon/keyoff_thunk` →
  `seqmod_arp_key` → `arp_live_key`). A key the arp claims is not sounded by stock. Latch's held keys go through
  the same path; check whether the hooks swallow Latch's key-ups / re-presses, or whether `keys_up()` /
  `L->pad` logic rejects them.
- Sequence arp: an arp-on sequence's note-on is skipped at **0x0805D3CE** (`seqmod_arp_noteon_thunk`) and the arp is
  supposed to play the notes from `arp_tick`. If nothing sounds: check `ARP_ON` in the lane record actually reaches
  the arp (settings path: keystrip2.c → seqmod.h lane record), `b2_live()` on the unit (Tools shows "!" if not), and
  that `arp_state(master_block())` is not reset every block (master_alloc clears ARP_OFFSET's first word at boot;
  the arp state uses magic ARP1).
- Ask the user exactly what happens: no sound at all, plain notes (arp ignored), stuck notes, or Latch keys not held.

## 5. Where everything is

| Path | What |
|---|---|
| `E:\bbox mod\BBox-seq` | main checkout, branch `seqmod-arp` + uncommitted arp work (other session's; untouched) |
| `E:\bbox mod\BBox-seq-arp2` | worktree, branch `seqmod-arp2` = f2074e4 + the 0n port (uncommitted) — **continue here** |
| `E:\bbox mod\BBox-seq-0m4` | the 0m.4/0m.5 working folder (no .git; its content is f2074e4) |
| `E:\bbox mod\BBox-seq-0m3` | exact 0m.3 source + MEM_DIAG; `RESTART-LOOP.md` = the investigation log |
| `E:\bbox mod\damaged project\` | copies of DISCOKIT and its splits (the card is read-only) |
| `E:\bbox mod\flash-seq-0m.5` | the working release |
| `E:\bbox mod\flash-seq-0n` | the arp test build (arp + Latch broken on the unit) |

Build: `. "/e/bbox mod/shim/env.sh"` then in the worktree `./build.sh`, `python3 patch.py …` (both sets, see
check.sh), `BANK2_NEW=1 ./check.sh` (~25 min; slow suites: confetti, munchi, relapse, savexml), `./release.sh "SEQ x"`.
Previews: `BANK2_NEW=1 python3 preview.py "Blue LCD" --page keys` → `preview/`.

## 6. SEQ 0n.1 (2026-12-04, project thread): why the arp did not run, and the fix

- Cause: 0n caught live keys in router FUN_0804f744 at one of its branches (the pad post at 0x0804F884 / 0x0804FA44).
  A Keys note takes another branch, so the arp never saw a key. The test called the thunks directly, so it passed.
- Fix (note repeat's proven path): chord.c's Keys note hooks ask `seqmod_arp_keys` first (app task) -> `arp_keys_note`
  queues the key (kq, claimed bitmap); `arp_live_tick` (duck_block) takes the queue and posts the arp's notes to the
  engine inbox FUN_080518dc as FUN_0804c61c's own 0x42 / 0x43. Router hooks removed (patch_targets.txt -2).
  ARP also plays on a pad's Keys. ARP_MAGIC "ARP2".
- Tests: test_seqmod presses keys through chord_note_on/off and checks the router sites are stock; test_keystrip
  checks ARP + Latch and ARP on a pad's Keys. 64 suites, 0 unexpected.
- Package: flash-seq-0n.1. Sizes (PC, GCC 15.2.1): bank 1 55,159 (1,553 free), bank 2 124,192.
- Open: the arp's gate vs samples that ring past a note-off (choke / gate mode / own fade), Roi's ear decides.
