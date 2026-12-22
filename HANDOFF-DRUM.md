# HANDOFF: Drum sequencer (batch 7), 2026-12-22, DRUM 0e packaged

Worktree `E:\bbox mod\BBox-seq-drum`, branch `seqmod-drum`, from GEN 1d 69f98ff. DRUM 0e is committed and pushed (github, branch seqmod-drum) on Roi's word. Package `E:\bbox mod\flash-drum-0e`. Commit only on Roi's word.
Env: `. "/e/bbox mod/shim/env.sh"` first, then cd here. Parallel thread: BBox-seq-live (seqmod-gen-live), do not edit.
Design doc: https://claude.ai/artifact/PcKtfzHYQ4TQRGhmWRMsW9. Memory: drum-seq-plan.md. Checklist: BUILD-NOTE.txt.

## Roi's decisions
True polymeter by our own player, shared Ratio; Drum is not GEN, a 4th mode beside PADS / KEYS / MIDI, PADS default, will replace Pads later; stored as PADS + a flag so stock opens it; layout approved; pad number in the header where GEN is; a pad's length is free (1 .. 64) whatever N:D locks; yes to moving code to bank 2.

## How it works
- src/drum.h (read first), src/drum.c (player, bank 2), src/drumpage2.c (view, touch, knobs, bank 2), hooks in src/seqmod.c, seqmod_thunk.S, patches/seqmod.py.
- Settings: P_DRUM 0x17a (pattern A's store), P_DRUM_LEN 0x19a / P_DRUM_LEN2 0x19c (every pattern, 7 bits a pad). Saved as drum / drumlen / drumlenb. 0 = the pattern's Step Count.
- Engine: P_DRUM arrives as a param message -> last[lane].drum and the quick flag state.drum; lengths are read from the app's stores when a step is due. All 8 pads of a Drum sequence are played by drum_tick from the segment's window (as GEN 1e's gen_tick); no run state. Phase = transport time.
- A pad note = chan 0x100 | pad (row x 4 + col), pitch 0 = root. Step Mode (seq + 0x5e, param 0x88, default on): events at step x 960; off: step x Step Len ticks.
- A tapped-off note leaves after 400 ms, so a double tap loses nothing.
- Bank 1 room: ps_msg -> pianostrip2.c, slice numbers -> pianoslice2.c.

## Traps found
- Setting ids >= 0x1f4 never register (0x0808c0a8), so they are not saved. test_param_ids.py checks it.
- 0x16a is ENV2's. Literal greps miss computed ids: use the registration run in test_param_ids.py.
- FUN_08063c08 with id 0 empties the list. The loader leaves ids 0; the app's load gives them after (0x08063c58).
- Stock's big text does not clip at the left edge: too long a string writes outside the picture.

## Numbers (PC build GCC 15.2.1)
Bank 1 .cave 55,771 (941 free; GEN 1d 381). bank2.bin 197,472, id 0x322378a6. SDRAM 0x100 at GEN2_OFFSET - 0x100 (page only), DYN_END unchanged. Fast check 36/36. The full check.sh has NOT been run.

## Merge with GEN 1g: its own thread, once Roi agrees. NOT started
Partner: d7eeb4b on seqmod-gen-live (GEN 1g, pushed, tested on the unit by Roi). Ours: the head of seqmod-drum (DRUM 0e). Common base 69f98ff. A trial `git merge-tree` of 5207f06 and d7eeb4b (no file touched): conflicts in BUILD-NOTE.txt, build.sh, fast.list, src/cpu.c, src/seqmod.c, src/seqmod_thunk.S; genpage2.c, seqmod.h and tests/test_b2_calls.py merge by themselves (read the result all the same).

Shared spots:
| Spot | Drum | GEN 1g | Together |
|---|---|---|---|
| seqmod_arp_on (note-on skip, 0x0805D3CE) | now (seq, chan): arp or `s->drum && drum_skip(s, seq, chan)`; the thunk loads chan from [sp, #24] | (seq): gen_replace or arp | (seq, chan), all three; keep the thunk's extra load |
| seqmod_ratchet_note + seqmod_ratchet_on_thunk (note-off booking skip, 0x0805D40A) | returns 1 for a lane's note, chan read at frame + 0x32 | returns 1 for gen_replace; thunk the same: on to 0x0805D45B | one thunk (they differ in the comment only), one `if` with both |
| seqmod_ratchet_tick (0x0805D1D8) | early-out also `!s->drum`; win[2], then drum_tick | early-out also `a->gen_live`; win[2], then gen_tick | win[2] worked out once for both; both before arp_tick and ratchet_tick |
| hit table (32 for everything) | repeats of lane notes | repeats of GEN hits | shared, full = hits lost |
| build.sh BANK2_SRCS and B2_ID hash | drum drumpage2 pianoslice2, src/drum.h | genlive | both lists; new B2_ID by itself |
| cpu.c SEQ_NAME | DRUM 0e | GEN 1g | a new name |

To decide in the merge: a sequence that is GEN LIVE and is then switched to DRUM would be played by both, by reading (GEN's page cannot be reached in Drum to switch LIVE off). Proposal: gen_replace and gen_tick answer no for a Drum sequence (last[lane].drum). Needs a test.

SDRAM (offsets from master_block; DYN_END unchanged on both sides):
- Drum: 0x8e688 .. 0x8e788 (DRUM_OFFSET = GEN2_OFFSET - 0x100, in the LFO block's tail): the drum view only. lfo_state ends at 0x8e000 + 0x59c, so 0xec B are free between them; GEN's patterns B-D start at 0x8e788.
- Drum: one byte at the end of struct seqmod_state (+ 0xd18; the struct is now 0xd20, GEN's pattern A block starts at + 0xd2c) and one byte per lane that was spare.
- GEN 1g: gen_live and gen_scratch inside struct arp_state (0x1b40 of 0x2000). No overlap with ours.

Bank 1 (.cave, of 56,712 B): GEN 1d 56,331 (381 free). GEN 1g 56,475 (237 free, +144). DRUM 0e 55,763 (949 free, -568). Expected after the merge about 800 free: measure it.

## Not done / not checked
Playhead in the view; hardware pads pick the pad, REC tap-in (T4); Copy Seq and P_DRUM (0x08099cc2 copies 0xb7 only, by reading); stock's right-hand pad grid still shows in DRUM; pitch modulation on lane notes; stock 3.1.9 opening a DRUM project; anything on the unit.

## DRUM 0b (after Roi ran 0a on the unit: works, the polymeter sounds good, no time marker, the four knobs "not working")
- Bug: 0a read the pad's Root / Level / Tune with FUN_08097ce8, which knows sequences only (whatever the id); pads need FUN_08098d0c. The view showed a sequence's store (0) and a turn set the pad to 0 +/- one click. preview.py's stand-in answered for pads too and hid it; test_drumapp.py now starts from values that are not 0 and fails on 0a.
- Rotate does not use that path and works in the emulator, slow turns too: why Roi saw nothing there is NOT found. 0b lights the label orange as soon as a knob message arrives: if it stays dim on the unit, the message never gets to the view.
- New: finger drag on the strip (8 px a click); time marker (drum_page.now / beat written by drum_tick for the shown pattern, drawn on the overlay pass, hidden 200 ms after the last look or while a stock list is open).
- Numbers: bank 1 .cave 55,763 (949 free), bank2.bin 198,272, id 0xafc237eb. Fast check 36/36. Full check.sh NOT run.
- Next: Roi's answer on 0b, then hardware pads pick the pad and REC tap-in; full check and commit on Roi's word.

## DRUM 0c (Roi on 0b: all working, knobs and marker; wants the marker off the small boxes and a way to the slice of a Slicer pad)
- Slicer pad (pad param 0x8b == 2, count at store + 0x2c): event pitch 36 (C2) = slice 1 (0x08065e9c), clamped to the last; 1 .. 35 stop the voice (0x08065934); 0 = the pad's own slice (0x08065e20, FUN_080649e0: its start slice / Slice Seq).
- First knob: Slicer = SLICE (moves every note of the lane together, new steps take it, MIX when they differ), else ROOT. Event on: first knob (free in stock's bar) = the selected step's note, any pad.
- Lane notes no longer go through the sequence's scale (drum.c). drum_page.note[] (a new step's pitch) is RAM only: it is taken from the lane's first note when a pattern is shown.
- Numbers: bank 1 .cave 55,771 (941 free), bank2.bin 199,456, id 0xd24691b1. Fast check 36/36.
- Full check.sh run on 0c: failing suites are the base's (known environmental 8; discokit, duck, layout, macro_morph, macro_params, macro_sources, prism fail the same way in BBox-seq-gm). confetti, munchi, savexml, relapse give no result on this PC (base too, HANDOFF-GEN-merge.md); savexml stopped at 100 s with no line printed.
- Next: Roi's test and commit word; then hardware pads pick the pad, REC tap-in.

## Next stage, "hardware pads" (T4): traced, NOT built. Waits for Roi's choice
- DRUM 0c is commit 5207f06 (local, on Roi's "yes lets go").
- The design doc's "hardware pads" are not on the unit: the Blackbox has a touch screen, knobs and buttons. By reading, a pad is played by a touch on the PADS screen (0x080a0a10: select, FUN_0804c61c(ENGINE, cell code, note, velocity 0, 0) = message 0x42, refresh 0x37) or by outside MIDI.
- Option A (recommended): the 8 small boxes are the pads. A tap picks AND plays; with REC on and the transport running it writes a note on the nearest step of that pad's own length.
- Option B: hits from the PADS screen or a MIDI controller are put on steps while a Drum sequence records.
- Stock's recorder FUN_0805c810 (one caller, 0x0805e8ba): records when seq + 0x51 and seq + 0x5f are set; the note's start is the block's tick (0x0805c936, already hooked: repeat_rec_tick), its pitch goes through the sequence's scale (0x0806e960). It knows the sequence's pass, not a lane's length, so for B the start must become (nearest transport step mod the lane's length). drum.c plays a note on the step it starts IN, so a hit just before a step would land one step early without that.
- Both can come; A needs no recorder change.

## DRUM 0d (Roi: "lets keep it as stock A" = option A, stock's recorder untouched). UNCOMMITTED on top of 5207f06
- A small box picks and plays its pad. Stopped: stock's own pad message (0x0804c61c / 0x0804c5d4). Playing: drum_page.tap, taken by drum_tick in the next block (so stock's recorder does not write it too), one step long, velocity 100.
- Recording (seq + 0x51 and + 0x5f): drum_tick answers the nearest transport step (wrote / wrote_k), the page writes the note at that step mod the lane's length; if that step is still to come it is skipped once (skip / skip_k).
- Not known: whether REC on this screen sets those two flags for the shown sequence on the unit (read from the recorder's own test, 0x0805c83e). If check 3 writes nothing, look there first.
- Numbers: bank 1 .cave 55,763 (949 free), bank2.bin 200000, id 0x0235f80d. Fast check 36/36. Full check not run on 0d.
- Next: Roi's test, commit word; option B only if Roi asks; the merge with GEN 1g in its own thread.

## DRUM 0e (Roi on 0d: working; no "Pad 1" title, a CLR there with this pad / all in a pop-up). UNCOMMITTED with 0d on top of 5207f06
- 0d is tested on the unit. Its diff alone is not kept in git; 0d and 0e can go in one commit.
- CLR = stock's EDIT button (view + 0xb8bc); its box is the roll strip's Clear box, lent (pianostrip2.c drum_clr, labels set as it opens; no new SDRAM). drum_page.clr is what is asked, the strip's tick shows it. BACK shuts it through ps_key's p->close.
- drum_page_clear: the cell to stock's UNDO buffer first (FUN_08098254), only when there is something to clear; then the notes of the lane, or every note of the pattern. Lengths and automation stay.
- Numbers: bank 1 .cave 55,763 (949 free), bank2.bin 200512, id 0xc8dccb98. Fast check 36/36. Full check not run since 0c.
- Next: Roi's test and commit word; the merge with GEN 1g in its own thread.

## DRUM 0e tested on the unit (Roi, 2026-12-22: working), committed and pushed
- Full check on 0e, run by hand, 8 at a time, tests/ too: the suites that fail do so with the same lines as on the base (BBox-seq-gm); tests/test_rows_listed.py also missed drum, drumlen, drumlenb: added to its list (it still fails for the base's own macro and env2 settings). confetti, munchi, savexml and relapse were left out (no result on this PC).
- Next: the merge with GEN 1g, in its own thread: see "Merge with GEN 1g" above.
