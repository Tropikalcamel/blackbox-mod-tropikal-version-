# HANDOFF - GEN pitch, stage 3 (2026-12-23)

Worktree `E:\bbox mod\BBox-seq-pg`, branch `seqmod-pitch2`, stage 2 is 9f935b5, stage 3 is 7629e6e (PIT 3a) to 173342d (PIT 3f), all pushed. DONE: works on the unit.
Unit test build: PIT 3a, `E:\bbox mod\flash-pit-3a`, note in BUILD-NOTE-pit-3a.txt. On the unit 2026-12-23: pitch works; the 3 pads output works on a PADS-mode sequence.
A rebuild of this commit's sources gives the flashed bank 2 file byte for byte.

## Done
- PIT and PIT2 tabs, SETUP OUTPUT 1 pad / 3 pads (genpage2.c). First look at PIT / PIT2 sets Stab 60, Evolve 30, Range 50, Lock 50
  (flag GEN_PSET_INIT): all-zero knobs would play one flat note.
- Roi's choices: octave steppers on PIT2 (A); three destinations, Dum / Tak / Clap, only Tak pitched (C); a pad AND a note fader each.
- Mode names come from the emulator notes and Roi's screenshot (Motif: 1 Seeded, 2 Root+5th, 3 Dyn roll; short forms are mine).
- `struct gen_pset` 15 B x 80 (keys tail, 120 B left): + oct[2] (signed nibbles), pseed, pad[2] (nibbles, 0..7). Direction bits: 0 Off, 1 Up, 2 Down.
- Saved as p0 .. pe on `<gen>`, one raw byte each, only when any is non-zero. Reordering the struct breaks saved projects.
- 3 pads: note = raw (not through the sequence's scale), chan 0x100 | pad. Tak pitched = TAK NOTE + engine note - 60 (root and octave included).
  Same rules in genlive.c (live) and genpage2.c (bake): change both.

## Numbers and tests (PC build, GCC 15.2.1)
- .bank2 227,300 B, BBEXTRA.BIN 227,328 B, id in out/; bank 1 56,007 of 56,712 B (705 free, no new code there).
- Full check.sh: the same 10 names as before stage 3. Really failing: discokit, duck, macro_morph, macro_params, macro_sources, prism.
  confetti, munchi, relapse, savexml are never started by check.sh (old bug, see HANDOFF-MUT.md); run by hand on this build: all pass (~10 min).

## Traced (disassembly only)
- Note-on 0x0805CEF4: at 0x0805CF1A, (chan & 0x1e0) == 0x100 -> pad table 0x240150F0[chan & 0xff]. Then seq + 0xca9 != 0 -> table[seq + 0xcac].
- Engine sequence settings (switch at 0x0805EBDA, index = setting - 0x45): 0xb7 Mode -> seq + 0x59 = (mode != MIDI); 0xb8 -> + 0xca9;
  0xb9 Play Pad -> + 0xcac. The app sends 0xb8 = (mode == KEYS) at 0x08098636. So 3 pads needs PADS mode; the page shows a hint.
- Copied into `E:\bbox mod\ADDRESSES.md`, section 17.

## Traps
- `struct x = {0}` in bank 2 makes gcc call memset in bank 1 (test_bank2.py catches it). Use a static const or a byte loop.
- preview.py / test_pianostrip.py use the image WITHOUT seqmod: patch both images after a build, or they fail oddly.

## Roi's remarks after PIT 3a on the unit (2026-12-23) = the next work
Pitch works, the algorithms are "tuned quite okay". It needs more testing. Then:
1. **3 pads output works in PADS mode** (Roi, 2026-12-23, after first reporting it dead): the sequence was in KEYS mode, where stock sends every
   note to the Play Pad. So the orange "needs PADS" hint is too easy to miss. Ideas, not decided: a clearer message when OUTPUT is tapped, or
   offer the mode switch there (stock clears the notes on KEYS <-> PADS, so never switch silently).
   The melody on the TAK PAD works too (Roi tested, 2026-12-23: "very balanced"). Stock's real note-on run in the emulator agrees. By disassembly:
   a Sample pad pitches by note - root (0x0805A734 -> 0x08058548); a Slicer only picks the slice, note - 36, clamped to the last (0x08065E9C).
2. **Pads 1 .. 16 and a clear "needs PADS" message: BUILT, in PIT 3f** (2026-12-28). OUTPUT tapped to 3 pads on a
   KEYS / MIDI sequence shows a 3 s box, and the button stays orange with "needs PADS". Pictures sent to Roi.
3. **CHANCE fader after LOCK on PIT: BUILT in PIT 3d** (2026-12-28, `E:\bbox mod\flash-pit-3d`, with 3c in it; ok on the unit).
   gen_pset.thin = 100 - chance (0 = all, so old files are unchanged), byte 16, saved as pf. gen_chance() in gen.h scales each hit's own chance;
   live uses the same roll (turning it down only removes hits), Bake writes it as the note's PLAY value. The keys tail has 40 B left.
4. - 6. **Range, the lane octaves, Stability: BUILT as PIT 3f** (2026-12-28, `E:\bbox mod\flash-pit-3f`, BUILD-NOTE-pit-3f.txt, with item 2 in it;
   on the unit 2026-12-29, Roi: "all tested all working great"). Roi, after the sound files: "lets do three, keep this files in the documentation" -> docs/sounds/range (README there), read as all three
   ways with a switch.
   - The cause (the first guess here, Evolve's memory, was wrong): Tak's melody starts at the tonic every bar and walks a step at a time, so Range only
     widened limits it never reached: 40 GENs at Range 100, highest note 0.5 degree above the tonic on average, 1.9 different notes a bar.
   - Range mode 4 Arch and 5 Jumps (gen_pitch.c, rangemode 3 and 4): Tak is lifted after Evolve and before the phrases. The emulator's modes 0 .. 2 are
     untouched, the golden files still match. Stored: mode bits 4-5 = 3, pad[1] bit 4 = Jumps (GEN_PSET_RNG). Clap copies Tak, Dum stays low.
   - test_gen_range.py measures the climb. The octave steppers stay a transpose after the engine.
   - Bake writes bar 0 only, so an arch is baked as its first quarter. Not solved, told to Roi.
7. **Allami from GEN's own scale: BUILT as PIT 3b** (Roi chose B, a tuning per pad, 2026-12-23: "two pads wont play at the same time").
   `E:\bbox mod\flash-pit-3b`, note in BUILD-NOTE-pit-3b.txt. On the unit, Roi's ear, 2026-12-23: "sounds good".
   - Each pitched GEN note (live, its ratchets, baked through stock's player) marks its pad with the GEN's scale and root (genlive.c gen_tune_note ->
     tune2.c tune_pad_mark). tune2_ratio uses the mark for 20 ms, then the pad is on Keys again. Assumed, not measured on the unit: the note-on
     is handled within those 20 ms. If a GEN pad sounds in the Keys scale now and then, raise TUNE_MARK_MS.
   - tune_ratio's four callers all have the pad's engine object in r4 (disassembly only for 0x08065472 / 0x080657FE, thunk tune_ratio_b).
   - Found by test_gen_tune.py: rounding a quarter tone to the nearest key took the wrong key in 235 of 1,272 scale / root pairs (PIT 2b, 3a too).
     tune_key now takes the key Allami tunes to the pitch. Left: 44 pairs a comma (24 cents) off in Allami's own table (Keys plays them so too).
     (Awsh and Besendidah on G# needed a look two keys away: right since PIT 3c.)
   - Pitched live notes skip the sequence's own Scale snap (pattern + 0x24); baked notes still pass it.

8. **Intiqal stays in the home tuning: BUILT as PIT 3c** (Roi, 2026-12-23: "remove from the algo the ones that does not fit", instead of moving the
   tuning). `E:\bbox mod\flash-pit-3c`, BUILD-NOTE-pit-3c.txt, ok on the unit.
   - gen_intiqal_fit.py works out, per home maqam and root, which moves have only notes the home Allami table has (FIT = 25 cents), and writes
     src/gen_intiqal_fit.c (30 KB, bank 2). Run it again when gen_keys.c or ALLAMI.BIN changes; test_gen_intiqal.py fails until then.
   - gen_pitch_params.fit points at the home's entry; 0 = every move, which the emulator golden files use, so they still match 896 of 896.
   - 43 % of the moves are left; 5 of 972 homes have none. Looser or stricter: FIT.

9. **Ornament, trills and LENGTH: BUILT as PIT 3e** (2026-12-28, `E:\bbox mod\flash-pit-3e`, BUILD-NOTE-pit-3e.txt). On the unit, Roi, 2026-12-28: "all working sounds great", committed.
   PIT 3d on the unit before it: all working, save ok, Intiqal "working well" (3b had more of a Taksim character, "but its good").
   - Roi's choices: trills between quick / straight and slow / free (his gimbri emulator's strumStrokes, preview B), "coming and going, not static". LENGTH is only a
     note length ("this is a MIDI tool"): sliding comes from the pad's Glide / Legato; LIFE stays as it is; the far end may be a drone.
   - LENGTH: 0 .. 20 (x 5) in spare bits, oct[1] bits 4-7 + flags bit 7 (GEN_PSET_LEN). gen_length(): 10 = to the lane's next hit, 20 = a whole pass, the
     overlap kept to about 20 notes at once because stock can end only 32 a sequence (table at seq + 0x70). Live looks at the hits that really play (every
     chance rolled); round the bar's end it takes this bar's first hit. A ghost hit on the held note's key holds on (stock cuts the note there).
   - Trills: genlive.c trill_plan (calculated, no table), strokes 2 .. n go into the shared hit table (32). Not on a note that has a ratchet (the emulator
     alternated ratchets: not built, Roi told). Bake: a note a step, stock starts stored notes on a step only in Step Mode (0x0805D244).
   - Graces: gen_pitch_ghost. Tak's ghost hits had no pitch before and played the TAK NOTE. Ornament's small velocity changes (hits[]) are still unused.
   - Sound files: ORN_DUMP=x.json python3 test_gen_orn.py, then research/pitchA/previews/live_wav.py with a numpy Python.
10. Follow mode: moved to a thread of its own (Roi, 2026-12-29). Start from HANDOFF-GEN-follow.md; the small things still open in GEN pitch are listed there too.
