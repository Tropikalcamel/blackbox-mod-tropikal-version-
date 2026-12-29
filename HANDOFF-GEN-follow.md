# HANDOFF - GEN Follow mode, start here (2026-12-29)

For a fresh thread. Nothing of Follow is built. GEN pitch before it is finished and works on the unit (PIT 3f, Roi: "all tested all working great").

- Worktree `E:\bbox mod\BBox-seq-pg`, branch `seqmod-pitch2`, last code commit 173342d, pushed to `github`.
- How each part of GEN pitch works, and why: `HANDOFF-pitch-stage3.md`. Unit packages: `E:\bbox mod\flash-pit-3a` to `flash-pit-3f`.
- Stage plan sections 3 and 3b (https://claude.ai/artifact/Jp2S1SgdtWZYVBrAURzxRS); memory map (https://claude.ai/artifact/FWtjhTWc83H4sWBU5CPxik).

## The first question for Roi
Asked on 2026-12-29, not answered yet, he moved it to the new thread. "Follow" is used for two things:
- A. a sequence follows another one: a master gives chord, root, range; GENs on other sequences follow it (stage plan 3 and 3b);
- B. the Follow button on PIT2, today only Maqam (Intiqal allowed) / Scale (gen_pset flags bit 2), made to do more.
If A: what should follow first, a bass or a melody?

Roi's own words so far (2026-12-28): "Other things will come with the follow mode. Follow mode can also expand the range, and we can do stuff. This is the basic notion."
Range itself now climbs by the Range modes Arch and Jumps, so ask what "expand the range" should add to that.

## What the stage plan says (plan only, never coded)
- Section 3, the simple version: the master is always sequence 16 of the MIDI bank, it holds the chords and still drives when muted. Follow is on / off per
  sequence: a follower's notes snap to the nearest tone of the master's current chord. One logic for all.
- Section 3b (Drive specs of 2026-12-08 and 2026-12-11, the newer one wins): layer 1 is one follow source for the project, Master, Scale or Maqam / Taksim;
  layer 2 is a role per sequence (12 roles: melody, bass, drone, pad, master ...) that limits algorithm, octave window, range and ornament.
- Its open points: the two role tables disagree; octave windows relative or absolute; which of the 48 sequences may take a role.
- Older than GEN pitch: "Tuning stays out of GEN" no longer holds. GEN now has its own scale and tunes the pads it plays (PIT 3b). Two GENs in two
  maqamat are possible, so decide whose scale and tuning a follower uses.

## What is there to build on
- The pitch engine already makes a chord progression of its own with Chords on (gen_pitch_out: nseg, prog[], prog_dim[]). It is worked out inside each GEN's
  call and thrown away after it: no other sequence can read it. Nothing reads a stock sequence's chord yet.
- Per-GEN state in SDRAM: Evolve slots (8, genpitchplay.c), the pad tuning marks (16, tune.h).
- `gen_tick` (genlive.c) plays a GEN step by step in the audio task, one sequence after the other. Not traced: in what order stock runs the sequences, so
  whether a master is always worked out before its followers in the same step. Trace that first for A.
- The engine is held to the emulator's golden files (test_gen_pitch.py). Anything new goes behind a parameter that is 0 for them, as `fit` and rangemode 3, 4.

## Room
- Bank 1: 689 B free. Bank 2: 262,668 B used, plenty left.
- Settings: `struct gen_pset` is 16 B x 80 cells and the keys block tail has 40 B left, so no new byte per GEN fits there. Spare bits: pad[1] bits 5 to 7, no
  others. More than three bits per GEN needs another place in SDRAM.
- Saved as `p0` to `pf` on `<gen>`, one raw byte each, only when any is non-zero; stock ignores them. Never reorder the struct.
- Audio task stack: 8,160 B were free at the pitch call (PIT 2b, on the unit); not measured again since. The engine takes about 1,570 B.

## Build and test
- `. "/e/bbox mod/shim/env.sh"` first, then cd back into this folder (env.sh changes to BBox-seq). `./build.sh`, then patch BOTH images: `patch.py ... seqfix fx2 ...` and
  `patch.py ... seqfix seqmod fx2 ...` (the two lines in check.sh), or the tests read an old image.
- `./check.sh --fast`, and the full `./check.sh` before a unit build. Known failures, the same before and after GEN pitch: discokit, duck, macro_morph, macro_params,
  macro_sources, prism. confetti, munchi, relapse and savexml are never started by check.sh: run them by hand, about 10 minutes.
- Screens: `PIT=1` or `PADS=1 BANK2_NEW=1 python3 preview.py "Blue LCD" --page gen`.
- Sound files for Roi: test_gen_orn.py plays the real player and can write its notes (ORN_DUMP); research/pitchA/previews/live_wav.py turns them into WAVs.
- `struct x = {0}` in bank 2 calls memset in bank 1 (test_bank2.py catches it). Bank 2 has no sqrtf and no 64-bit divide.

## How Roi works
Trace first, options before code, a picture for every screen change, sound files for every sound change, one question at a time, short replies. Ask before a commit,
a push or a unit build. Roi's ear decides.

## Small things left open in GEN pitch
- BAKE writes one bar only: an Arch (4 bars) is baked as its first quarter.
- Baked trills are one note a step, because stock starts stored notes on a step only in Step Mode.
- Ornament's small volume changes are worked out but not played. A note with a ratchet gets no trill.
- When Intiqal moves, the screen does not show it.
- Not built, never asked for again: Decay, octave chance, exact cents per note.
