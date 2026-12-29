# Range: three ways for GEN's melody (2026-12-28)

Roi chose from these files and asked to keep them: "lets do three, keep this files in the documentation".
All three are on the Range mode button of the PIT2 tab since PIT 3f.

| File | What | Range mode |
| --- | --- | --- |
| range-1-now.wav | as before: the melody stays near the root whatever Range says | 1 Width (2 Split and 3 Leap are alike) |
| range-2-slow-arch.wav | over 4 bars the melody climbs up to about an octave and a half and comes home, with a new height and peak each time | 4 Arch |
| range-3-octave-jumps.wav | half bars jump up an octave, more often with Range | 5 Jumps |
| range-2-slow-arch-stability-20.wav | the slow arch, Stability 20 | 4 Arch |
| range-2-slow-arch-stability-95.wav | the slow arch, Stability 95 | 4 Arch |

The same GEN in all five: Rast on D, 8 bars, Range 100, Evolve 30, Stability 60 unless the name says so, LENGTH 50.
The notes come from the firmware's own player run in the emulator, on a simple piano-like tone, not on a pad of the unit.

**Why it was needed.** Tak's melody starts on the root every bar and moves in small steps, so Range only gave it room it never reached.
Measured on 40 GENs at Range 100: the highest note was on average less than one step above the root, and none reached the octave.

**Made with** research/pitchA/previews/range/ren.py (the trial build with gen_pitch-two-ways.patch) and research/pitchA/previews/live_wav.py,
then halved to 24 kHz. The build that ships follows the same rules; its reach is 1.5 x the scale's notes, the trial's was its notes + 4
(the same 11 steps in a 7-note scale).
