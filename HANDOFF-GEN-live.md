# HANDOFF: GEN live playback (GEN 1g), DONE on the unit, committed (2026-12-22)

Worktree `E:\bbox mod\BBox-seq-live`, branch `seqmod-gen-live`, base 69f98ff (GEN 1d). BUILT and `./check.sh --fast` 33/33 on the PC (Roi's go, 2026-12-22). NOT committed, NOT packaged, not on the unit.

## Decisions (Roi)
- Route A1: a note-player hook in the arp's style, GEN plays from the audio block, nothing is written to the pattern. Bake stays.
- REPLACE first: while a GEN is LIVE the sequence's own notes do not sound. Option B for the same-pitch problem: they also book no note-off (booking skipped in the thunk).
- Bar counter A: the pass number from the transport time (round(pass start / pass length)). Can change after Roi's ear.
- Bake at a non-1:1 ratio is a separate step AFTER this thread (see Found).

## What the code does (read from disassembly and source, not unit-tested)
- Stock caller FUN_0805d8c4 cuts each audio block at every step boundary and calls the player (FUN_0805d1d8) per segment with a = offset in block, b = length, the clock fixed; a += b after each call. So the window [s2t(clock+a), s2t(clock+a+b)) is contiguous: gen_tick keeps NO run state.
- `src/genlive.c` (bank 2, new): `gen_tick` (called from `seqmod_ratchet_tick` when `arp.gen_live`), `gen_replace` (called from `seqmod_arp_on` and `seqmod_ratchet_note`), `gen_live_scan` (called from `seqmod_arp_live`, each block: sets `arp.gen_live` when any GEN is live).
- Which knobs: engine cell code at seq+0x18 (row = bits 8-11, col = bits 0-3; type (bits 16-20) 2 = Automation bank: never GEN, as stock's FUN_08097ce8) and the playing slot (seq+0xc20 - seq - 0x320) / 0x48 = pattern A-D. Index = slot x 20 + row x 5 + col (gen.h).
- Grid: unit = stock step ticks (0x0805cac0, Step Len x 960), step k at round(k x unit x D / N) from the pass start (pat+0x38), Step Count at pat+4. Bar = round(pass start / (len steps' ticks)). meter = N in 2..16 else 8 (as the page).
- A hit: pitch dn / tn / cn through stock's note map FUN_0806e960 (pat+0x24), velocity and gate as bake() (genpage2.c), gate x Duty (pat+8), chance by a stateless roll (seed, bar, step, lane), ratchets in the shared hit table (32, hits lost when full).
- Notes sound through `ratchet_play` (stock note-on 0x0805cef4, off booked in seq+0x70): pad, MIDI port / channel are the sequence's own.
- Scratch: `struct gen_out` (1026 B) at the end of `struct arp_state` (arp block 0x2000: used 0x1b40 now, was 0x1738). Only the audio task touches it. No new SDRAM, DYN_END unchanged.
- LIVE bit: `gen_knobs.used` bit 2 (bit 3 reserved for REPLACE; LIVE replaces now). Saved as attribute `lv` (0..3) in `<gen>`, only when non-zero; stock ignores it; old files load with live off. gen.c sets the data bit and the live bits together at load.
- UI: LIVE button in the free 4th slot of the SETUP note row (genpage2.c `live_button`, tap toggles). Picture: the mock-up posted in the thread (real 1d shot + drawn button); take a REAL emulator shot after the build (preview.py --page gen, SETUP=1, BANK2_NEW=1).
- Thunk (bank 1, seqmod_thunk.S `seqmod_ratchet_on_thunk`): `seqmod_ratchet_note` answers 1 for a note skipped for a live GEN; the thunk then returns to 0x0805d45a (past the player's note-off booking, r4 / r5 intact there) instead of 0x0805d40e.

## Bank 1 cost, measured (PC build GCC 15.2.1): .cave 56,475 of 56,712 B (237 free, +144 B vs 1d; estimate was ~90). Bank 2 .bank2 192,028 B (+1,832). B2_ID 0x452b0511. Bank map doc updated (2026-12-22). BUILD-NOTE.txt is the unit note.
Bank 2: + genlive.c (size unknown until built). New B2_ID: gen.h comment touched, source set changed (genlive added to BANK2_SRCS in build.sh).

## Files
src/genlive.c (new), src/gen.c (gen_entry, lv save/load), src/gen.h (GEN_LIVE, gen_entry, used bits), src/seqmod.h (arp_state gen_live + gen_scratch, protos, includes gen_engine.h), src/seqmod.c (hooks), src/seqmod_thunk.S, src/genpage2.c (LIVE button), src/cpu.c (version GEN 1e), build.sh (genlive), arpoffs.py (gen_live, gen_scratch), test_gen_live.py (new, in fast.list), test_gen_save.py (lv round trip added).

## Test plan
- `./check.sh --fast` then the full `./check.sh` before a commit. Unverified by me: that test_gen_live.py passes (never run), and that existing suites using arp_state (test_arprec, test_keystrip, test_seqmod) still pass with the bigger struct.
- Not testable here: the stock caller's segment cutting (read only), stop / mute (the all-notes-off FUN_0805d56c walks the off table, GEN notes are in it; due offs are processed in the caller's tail 0x0805dbc4 even when the player is skipped), pattern change flush.

## On the unit, what to check (build note draft)
GEN 1e: LIVE toggle on GEN > SETUP (4th slot of the note row). LIVE on: the sequence plays GEN, its roll notes are silent. Check: (1) one GEN, then 2-8 GENs on different sequences; (2) stop mid-note, mute mid-note, pattern change mid-note (no hanging notes); (3) roll notes and GEN on the SAME PITCH: listen for early cut-offs (option B should have removed them); (4) ratio 3:2 / 7:4 with LIVE; (5) arp on one sequence, GEN on another; (6) save, reload: LIVE comes back; (7) Roi's ear: does it sound like Bake bar 0 on the first pass, and does it move on bar 4 and with Dyn.

## Found / open
- Bake ignores the Ratio: it writes starts at step x 240 at every ratio (emulator check, 7:4 x 14 steps: last start 3120, 3:2 x 15: 3360). The stock player's pass is Step Count x (240 x D / N), so notes may fall past the pass end at 7:4 / 3:2. A Unicorn test with the real player decides; changing Bake is Roi's call, AFTER this thread (new note events on the ratio grid).
- Same-pitch cut (a skipped roll note's off cutting a GEN note): option B in this build. If it is still heard, look at the booking skip.
- Pitch is rhythm-only (dn / tn / cn), no pitch engine yet. Pitch modulation (the player's mod x 15) is not applied to GEN notes.
- The 32-entry hit table is shared by all ratchets and the arp: 8 GENs with heavy ratchets lose hits (no crash; tested).

## Packaged (2026-12-22)
`E:\bbox mod\flash-gen-1e` = BLACKBOX.bin (785,171 B, sha256 047abaa997e9429c) + BBEXTRA.BIN (192,064 B, id 0x452b0511) + NOTES.txt (the unit checklist). Both byte-identical to out/ (cmp, sha256). test_b2load.py (125 PASS) and test_image.py (12 PASS) run on out/ = those two files. NOT committed, NOT pushed: commit after Roi has tested it on the unit and says so.

## BANK 1 IS DOWN TO 237 B (56,475 of 56,712). The drum thread builds from the 1d base (381 B free) and needs about 20 to 40 B plus three menu hooks: it must fit in what is left here if it takes this build as its base, or move code to bank 2 first.

## GEN 1f (2026-12-22): Step Mode fix. Packaged: `E:\bbox mod\flash-gen-1f` (BLACKBOX.bin sha256 6685b071f8ba7d55, BBEXTRA.BIN 192,096 B, id 0xe05efe1c). 1e is SUPERSEDED.
- seq + 0x5e is STEP MODE (param 0x88, engine write at 0x0805ef94), not "time-stretched" (my 1e comment and seqfix.c's / arp.c's names are wrong). genlive.c returned early on it: LIVE was silent on every Step Mode sequence (stock default). Fixed: no early return. Tests were run with Step Mode off only (my fake sequence had 0 there); they now run both modes.
- In Step Mode the player puts a note at (start / 960) x step and scales its length by step / 960 (0x0805d244, 0x0805d496; step = the patched ratio-aware step), so Bake's notes (tick_per_step returns 960 when param 0x88 is set) follow the Ratio. My finding "Bake writes step x 240 at every ratio" holds ONLY with Step Mode off (my emulator check had it off). Live uses the exact ratio grid in both modes (a few ticks from Bake's k x rounded-step at 7:4).
- Gate: now g steps of the ratio grid (grid_t(k+g) - grid_t(k)), was g x unit (ratio ignored). Test added at 7:4.
- Open (Bake, not changed): `fw_list_remove(l, 0)` (FUN_08063c08, id 0) EMPTIES the whole list. Bake Replace calls it for every note's id; a note with id 0 (the UI counter at app + 0xe808 starts at 0?) wipes automation too. Bake also hands out `counter++` ids, which can be 0. Fix proposal: counter >= 1 before the first insert; skip id 0 in Replace. Roi's call.

## GEN 1g (2026-12-22): LIVE follows the GEN page. Packaged: `E:\bbox mod\flash-gen-1g` (BLACKBOX.bin sha256 5b43a5a1ddda7439, BBEXTRA.BIN 192,128 B, id 0xb5fd114a). 1e and 1f are SUPERSEDED.
- Roi: "GEN is supposed to play when the sequence plays and Play is pressed". LIVE (gen_knobs.used bit 2) is now set by EDIT opening the GEN page (gen_open_b2) and cleared by BACK to the roll (gen_back_b2); leaving the roll with GEN up keeps it (GEN_LEFT_OPEN is RAM only, but the LIVE bit is saved as lv, so a reloaded sequence still plays GEN). The SETUP button toggles it. No GEN entry = nothing changes; a project from 1d or older has no lv = LIVE off = its roll plays as before.
- Why not "on by default": gen_get creates an entry the moment a GEN page is drawn, and EDIT opens GEN on every sequence, so an on-by-default entry would silence the roll of any sequence the user merely opened.
- test_gen_live_entry.py (new): STOCK's caller FUN_0805d8c4 and player run for real on a fake sequence (empty roll, Step Mode on / off), the duck block's per-block call first: LIVE on plays the engine's notes; no entry, used = 1 (old project), Automation bank: silent; LIVE cleared: silent; a roll note plays when GEN is off, and with LIVE on it is skipped and books no note-off. Not run: the caller's step-boundary handling (the next boundary is set far away).
- test_genpage.py: EDIT makes used = 5, BACK makes it 1. test_gen_save.py: lv round trip.

## Final state (2026-12-22, after Roi's unit test of 1g: "all is working")
- Committed on `seqmod-gen-live` (BBox-seq-live) and pushed to the remote `github` (this branch only, not main). Package: `E:\bbox mod\flash-gen-1g`. 1e and 1f are superseded.
- Roi still tests several GENs at once (hit table 32 entries: heavy ratchets on many GENs lose hits, no crash; stop / mute / pattern change with several GENs).
- Full check.sh (5m52s on this PC): 12 failures, all in HANDOFF-GEN-merge.md's list (numpy missing: clipsel, macro_params / morph / sources, duck, prism, discokit; no log: confetti, munchi, relapse, savexml; test_layout's env2_dsp / genpage2 / GEN_OFFSET lines). The one new line, genlive.c's ARP_OFFSET cast, was fixed in test_layout.py. 8 known environmental suites skipped.
- B2_ID: the tested pair has 0xb5fd114a; a rebuild of the commit gives 0xb231c6a0 with identical code (the tested build read genlive.c with CRLF endings, the commit has LF; the 4 id bytes are the only difference).
- BANK 1 IS DOWN TO 237 B (56,475 of 56,712). The drum thread (builds from 1d, needs ~20-40 B + three menu hooks) and anything after it must fit or move code to bank 2 first.
- Not done: Bake at Step Mode off ignores the Ratio; Bake Replace with a note of id 0 empties the list (FUN_08063c08); the "stretched" naming of seq+0x5e in seqfix.c / arp.c is wrong (it is Step Mode); arp_replace returns early on Step Mode (same naming mistake, probably also wrong); pitch is rhythm only (dn / tn / cn), the player's pitch modulation is not applied to GEN notes; Replace bit (used bit 3) reserved for a Layer / Replace switch.
- Merge with the drum thread: genlive.c's old early return on seq+0x5e is gone; both hooks compute win[]: one is enough; seqmod_arp_on / seqmod_ratchet_note shapes differ (drum passes chan).
