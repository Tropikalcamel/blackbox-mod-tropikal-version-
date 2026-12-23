# HANDOFF - GEN pitch, stage 2 (2026-12-23)

Worktree `E:\bbox mod\BBox-seq-pg`, branch `seqmod-pitch2`, last commit a550938 (stage 1). Stage 2 is UNCOMMITTED.
Unit test PIT 2b (flash-pit-2b): sound "ok" (Roi); octaves can only be set once the Pitch tab exists (stage 3).

## Done
- Bank 1: nothing. gen_tick (genlive.c) and bake (genpage2.c) are bank 2 already.
- `src/genpitchplay.c` (bank 2, in BANK2_SRCS): `gen_pitch_run` (settings or preset -> gen_pitch_eval, Evolve slot per cell),
  `gen_pitch_midi` (degree -> note via gen_pitch_cents, rounded to the nearest key; Dum base 36, Tak and Clap base 60, + root pc),
  `gen_pitch_gate` (percent), probe text (GEN_PITCH_PROBE only).
- Settings table `struct gen_pset` (10 B x 80 = 800 B) at GEN_PSET_OFFSET = keys tail behind GEN A (0x1ad8 in the block), zeroed with GEN A's
  table at boot (gen.c entry()). All zero = pitch off. NOT saved to the project (stage 3: <gen> attributes, sidecar).
- Evolve state: 8 slots x 144 B at the end of the repeat block (genpitchplay.c, static asserts).
- Pitch output 1,178 B: arp_state.gen_pitch (arp tail); + 4 B pitch_stk[2] (probe). arp tail now ~34 B free.
- genlive.c: knobs_of returns the cell; gen_tick calls gen_pitch_run, uses note/gate/clap_prob. genpage2.c bake does the same (po on the screen task stack).
- build.sh: PITCH_TEST=1 -> -DGEN_PITCH_PRESET=1 -DGEN_PITCH_PROBE=1 (preset on for all GENs + stack readout on RHY tab); PITCH_TEST is in the B2_ID hash.
- cpu.c name "PIT 2b".
- Tests: normal build ./check.sh --fast 41/41. PITCH_TEST build fails test_gen_live, test_gen_live_entry, test_genpage by design (probe reads the
  FreeRTOS TCB, absent in the emulator; those suites expect fixed notes).

## Numbers (PC build, GCC 15.2.1)
- Normal: bank 2 223,044 B, bank 1 55,999 B (713 free). PITCH_TEST: bank 2 223,204 B.
- Stack on the unit (PIT 2b photo): audio task room at the pitch call 8,160 B of 10,240; screen task (Bake) 5,328 B of 8,192. Engine needs ~1,700 B.
  Least seen in one session only.

## Not done / next
1. Bank map doc "Bank 1 / Bank 2 memory map" update (bank 2 +959 B, keys tail 800 B, repeat tail 1,152 B, arp tail 4 B) - NOT done yet.
2. Commit (ask Roi). Full ./check.sh before the commit; only fast check ran.
3. Stage 3: Pitch tab UI (emulator pictures first), settings editable and saved; octave control; trills / slides / graces; Intiqal modulation
   only matters when Keys scale = GEN scale (step A); then step B cents.
4. Bake gate: whole steps only (gate x percent / 100, min 1); live uses fractional ticks.
5. Known limits: quarter tones need Keys scale and root = GEN's; stale slot on eviction restarts a melody.
