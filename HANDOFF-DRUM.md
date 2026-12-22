# HANDOFF: Drum sequencer (batch 7), 2026-12-22, DRUM 0c packaged

Worktree `E:\bbox mod\BBox-seq-drum`, branch `seqmod-drum`, from GEN 1d 69f98ff. DRUM 0c is committed locally (never pushed). Package `E:\bbox mod\flash-drum-0c` went to Roi. Commit only on Roi's word.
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

## Merge with GEN 1e
Shared: seqmod_arp_on (now takes chan), seqmod_ratchet_note + thunk (same shape), seqmod_ratchet_tick (both compute win[2]: once is enough), genpage2.c gen_note_b2, cpu.c name. genlive.c returns when seq + 0x5e is set = Step Mode: told the coordinator.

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
