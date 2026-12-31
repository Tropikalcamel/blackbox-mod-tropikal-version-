# FEU line: Euclid Pads, Euclid Melodic, REP, follow (branch seqmod-eucmel)

State 2026-12-31: FEU 1g, built on the PC and tested on the unit by Roi (stress test with all sequencers and Prism).
Bank 1 56,315 of 56,712 bytes (397 free), bank 2 290,176 bytes, id 0x2c172ad1. No new permanent SDRAM since FEU 1f.
The commit holds FEU 1b to 1g; the one before it is the merge FEU 1a (0b899bd).

## In it
- 1b Direction on the Euclid rings. 1c Euclid Melodic. 1d page returns (GEN, Euclid, Drum). 1e role Perc = the whole GEN.
- 1f REP kinds (src/rep.h, repui2.c, ratchet.c), GEN ratchets (genrep.c), Dyn fill, Perc close, role Glitch, Euclid on a Slicer pad.
- 1g the Euclid rings saved as <euc> after </sequence> (euclidtab.c), REP drawn once, REP on the Drum page.

## Saved in the project
- REP: `ratchet` = the count, `repkind` = timing and shape. Stock ignores repkind.
- Rings: <euc m a0 b0 .. a3 b3/> per pattern; m 1 = Pads, 2 = Melodic. Stock drops the tag. Reset point and seed are not saved.

## Next
1. A visible mark for Event mode (Roi: "we will do that later"). Pictures with options first. Without it the Drum circles looked dead.
2. FEU 1h, coded and tested in the cloud only: the Drum circles set and remove notes with Event on too. Files for this tree (over FEU 1g):
   project folder euclid/feu-1h (src/cpu.c, src/drumpage2.c, test_drumapp.py, SHA256).

## Open
- Copying a sequence or a pattern does not copy its rings. At most 16 patterns can have rings.
- Dyn's fill is not in Bake. The Glitch amount and the MUT range are to be judged by ear. CPU with Glitch at Independence 100 is not reported.
- Followers do not read a Euclid leader's rings.
- test_prism.py fails, as it did before this line.
