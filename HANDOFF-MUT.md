# HANDOFF: MUT note events (MUT 0b, steps 1 and 2), 2026-12-22

Worktree `E:\bbox mod\BBox-seq-mut`, branch `seqmod-mut`, base GD 1a 55d914e (seqmod-drum-gen). Committed locally on seqmod-mut on Roi's word ("yes please", 2026-12-22 20:21 UTC), NOT pushed, NOT packaged, NOT tested on the unit. Roi's go for the code: "lets go" (2026-12-22 19:18).

## What MUT is (decided with Roi)
- A note's alternative pitch (semitone offset) and the chance it plays instead of the note's own, like a p-lock with a chance. No cents, no slides.
- Field: the note event's +0x16 (u16, `silayer`, free on notes): bits 0-6 chance 1..100 (0 = off), bits 7-13 offset s7, bits 14-15 spare. `src/mut.h` (MUT_CHANCE / MUT_OFFSET / MUT_PACK / MUT_VALID).
- Saved as the note attribute `mut` (raw halfword, only when valid). Stock ignores it and plays the home note. No sidecar.
- Editor (step 2, built): Roi chose option A. A tap on a MUT readout on the Event bar opens a small box. Knob 3 (bottom right, enc3, PLAY's knob) sets the pitch, knob 4 (top right, enc2, REP's knob) sets the chance.
- MUT on DRUM sequences: left out (drum.c plays notes itself via ratchet_play, so the hook never sees them). Later option: a bank 2 change in drum.c.

## Step 1 done (this build)
- Play: `bl 0x0806e960 @0x0805D2A4` (the note player's scale snap; r0 = pattern + 0x24, r1 = pitch + modulation) -> `seqmod_mut_thunk` (seqmod_thunk.S) -> `seqmod_mut_pitch(frame, pitch)` (seqmod.c, cave; event copy at frame + 0x30, field at frame + 0x46) -> `mut_pitch` (src/mut.c, bank 2, only when b2_live()). Roll = stock rand() % 100 < chance. Result clamped 0..127, then snapped to the Keys scale as usual.
- Load: `seqmod_ratchet_load` (existing hook 0x08095cb6) also reads `mut`.
- Save: savexml.c writes `mut` next to `ratchet`.
- Version name "MUT 0a" (cpu.c). build.sh: `mut` in BANK2_SRCS, src/mut.h in the B2_ID hash. patches/seqmod.py: one new line. patch_targets.txt updated.

## Sizes (PC build GCC 15.2.1)
Bank 1 .cave 55,999 of 56,712 (713 free; +136 B vs GD 1a 55,863). Bank 2 .bank2 202,484 (+64), bank2.bin 202,528 B, id 0xcad39564. Bank map doc updated (row above the summary table).

## Tests
- test_mut.py (new, in fast.list): 18 PASS (patch site, roll edges, thunk registers and stack, load valid / invalid).
- test_b2load.py now runs on both builds (a second process with B2LOAD_SEQ=1): 125 + 125 PASS.
- tests/test_b2_calls.py: seqmod_mut_pitch added to the reviewed list (b2_live() in the stand-in).
- `./check.sh --fast`: 39 suites, the only failure was test_b2_calls before the fix above; re-run of that suite OK. Full check.sh not run yet.
- test_savexml.py: ALL PASS (37 checks, on the MUT 0a build, 2026-12-22). Its synthetic notes have silayer 0 / 3 / 0xFFFF, all invalid MUT, so the byte-identical compare is unchanged. It does not test that `mut` is written: add a note with a valid MUT to a save round trip (open).

## Traced facts (disassembly, not unit-tested), see memory mut-note-events.md
- Stock app paths keep +0x16: list add/update 0x08063b28 / 0x08063b38 and get 0x08063d08 copy whole 24 B; field edit 0x08098bd4 reads the whole record first; resend 0x08098640. New recorded notes (0x08097f20) zero +0x14 / +0x16. drumpage2.c lane rotate copies silayer.
- Event bar taps: stock's bar takes none (target search slot 10 0x080aeb5e needs slot 3 contains + slot 7 wants-touch; panel and readout slot 7 = 0x080a3711 returns 0). Plan: patch the panel's own vtable 0x080f06fc (one reference) slots 3 / 7 / 4 (+6 up). Do NOT touch the readout vtable 0x080f0c88 (11 users).
- Knobs in Event mode (tbb 0x080c176c): enc0 scroll 0x080bbf90, enc1 VEL (bl 0x080b0d54 @0x080c178a), enc2 ratchet_knob (ours, @0x080c179a), enc3 PLAY (bl 0x080b0d54 @0x080c17c4, needs a hook for the box).
- Readout slot +0x38 is free (anchor 1). Mock layout that fits one line: VEL x 0, REP x 78, MUT x 150, PLAY right (scratch scripts in the session scratchpad: mut/evbar.py + mock.py).

## Step 2: the readout and the box (MUT 0b, 2026-12-22). Built in a scratch copy, not packaged, not tested on the unit
- All in bank 2, no new hook (the vtable patch and the knob 3 hook planned above were not needed):
  - `src/mutui2.c` / `mutui.h` (new): the readout is a widget of our own over the bar (x 126 .. 250, its own vtable, so it takes the tap; VEL / REP / PLAY stay stock's). "MUT: off" or "MUT: +3 40%", orange while the box is open.
  - The box = the strip's Clear box lent (as the drum CLR), two rows: pitch over chance. Shut by a tap on it, on MUT, on the roll, BACK, leaving the page. `lent` stays up until Clear sets its own labels, so a late release on a row can never clear notes.
  - Knobs: through ps_note -> gen_note_b2 -> mut_ui_knob, only while the box is open. Knob 3 pitch, 1 semitone a click, -24 .. +24. Knob 4 chance, 5 % a click. First pitch turn on a note without MUT: chance 50 %. Pitch 0 or chance 0 = off.
  - `ratchetui2.c`: the note finder and the send are now roll_note2 / roll_note_send2, shared.
  - REP moved left (REP_LEFT 82) to make room.
- SDRAM: 0xc0 B in the piano strip's part, after the GEN page (GEN_PAGE_BYTES 0x2c0 -> 0x200, it uses less). No growth, DYN_END unchanged.
- Numbers (PC build GCC 15.2.1): bank 1 .cave 55,999 (713 free, +0 B for step 2). bank 2 .bank2 203,788, bank2.bin 203,808 B, id 0x280ca350.
- Traps: the Event bar's own +0x31 is never set up nor cleared by stock (heap garbage): reading it redrew the page every frame. In a test, a gap over 150 ms between frames counts as leaving the page and shuts every box.
- Tests: test_mutui.py (new, in fast.list): tap through stock's target search, knobs, every way to shut it, idle frames, `mut` through a real save and load, DRUM and GEN. test_ratchetui.py: REP's new place.
- Pictures: `BANK2_NEW=1 python3 preview.py "Blue LCD" --page mut` (WORDS=1: also the box with words, a drawing only, not built). Roi picks A (numbers, built) or B (words).

## Test results on the final code (scratch copy, PC build GCC 15.2.1, id 0x6e577f06; bank 1 55,999, .bank2 203,788)
- Fast check 40 of 40. test_layout.py: 2 old lines left (env2_dsp LFO_OFFSET, GEN_OFFSET % 8).
- Full check: 11 suites, none new: discokit, duck, layout, macro_morph / params / sources, prism fail as on the base; confetti, munchi, relapse, savexml never ran, see next.
- check.sh BUG (old, not fixed): in the full run SUITES is one name per line, but the SLOW loop matches with spaces, so those four are never started ("no result on this PC"). Fix: `SUITES=$(ls test_*.py | tr "\n" " ")`; the full check then takes 20 min or more.
- Run by hand: munchi 33 PASS (20 min), relapse 33 PASS (18 min). savexml: every check passes (29 in 20 min, the poked project run apart): the file is byte for byte stock's. confetti: 19 PASS, none failed, then the 20 min limit; not finished.

## Filling MUT from code (for Bake and the pitch engine)
- Field: `silayer`, the u16 at +0x16 of the 0x18-byte note event (type 1 only). Bits 0-6 chance 1 .. 100, bits 7-13 offset in semitones, signed (-64 .. 63; the box stops at +-24), bits 14-15 zero. Off = chance 0 or offset 0.
- Set it with `MUT_PACK(offset, chance)` (src/mut.h, a macro, no call); read with MUT_OFFSET / MUT_CHANCE, test with MUT_VALID. An offset of 0 is off, whatever the chance: write 0.
- Bake makes new notes: put `ev.silayer = MUT_PACK(off, ch)` in the event before fw_list_insert and fw_eng_add; both copy the whole 24 bytes (read from disassembly). Today bake() in genpage2.c leaves it 0.
- An existing note changed in place: write e->silayer, then `roll_note_send2(view, e, layer)` (ratchetui2.c, bank 2): engine by id, refresh, project marked changed. `mut_ui_knob` (mutui2.c) is the one place that does so now.
- The offset is added BEFORE the Keys scale snap (mut_pitch, then 0x0806e960), so the heard note can differ from offset semitones, or be the home note again.
- Live GEN (genlive.c) and Drum play through ratchet_play and never reach the MUT hook: a live pitch engine rolls its own.

## Next (Roi, 2026-12-22 19:48 UTC)
- Box A (numbers, as built) is chosen; B is dropped.
- NO unit build of MUT 0b: the pitch engine comes next, on top of this folder, then one complete build for the unit (ear test then, rule 9).
- Plan doc for the pitch engine: https://claude.ai/artifact/FX3GnFKqbJV89hPjwbym5L (section 7, build map).
- out/ here is still the MUT 0a build: rebuild and re-patch both images before any test. (0b was built in a scratch copy, id 0x280ca350; the last source edit after it only dropped casts, so the id will differ.)

## Open
- DYN (separate, parked by Roi until pitch is done): the GEN page and Bake always use bar 0 (genpage2.c gen_eval(&p, 0, ..)). See memory gen-live-playback.md.
- Bake fixes from GEN 1g (ids start at 1 / skip id 0 in Replace; Step Mode off ignores the Ratio): not done.
