# GEN build 1: handoff after the Rhythm page (2026-12-18)

Worktree `E:\bbox mod\BBox-seq-gen`, branch `seqmod-gen2`, base 6639a5e. ALL UNCOMMITTED. Not on the unit yet.
Supersedes HANDOFF-GEN-savel.md where they differ.

## Done (emulator only)
- GEN state per sequence cell (pattern A), SDRAM tail of the seqmod block: `gen.h` / `gen.c` (bank 2). 36 bytes a cell,
  GEN_BYTES 0x2d4 (seqmod_state 0xd18 measured, 20 bytes free). Saved as `<gen dd ds dr dp dx td ts tr tp tx gr cm cp dy gp sc rt/>`
  inside `<sequence>`; stock 3.1.9 skips it. Load hook 0x08096DB4 (bank-1 thunk), save in savexml.c, gen_drop in seqmod_defaults.
- Engine `gen_engine.c` (bank 2): v28 rhythm + v51 Call & Answer (coupling 6, Tak chance + clap chance).
  Matches v28 (400 vectors) and v51 (400 vectors, all 7 couplings): tests/gen_golden/{golden.json, golden_v51.json}.
  Stack 828 B. `gen_group_cells()` gives the Grouping options per meter.
- Page `genpage2.c` (bank 2) + stand-ins in `pianostrip.c` (bank 1, each behind b2_live()):
  EDIT label -> "GEN" (literal 0x080C0880), EDIT (id 0x27) opens the page, roll view slot 13 (0x080F168C) = ps_note
  for the knobs, BACK closes (pop-up first). Page state in the piano strip part's tail (+0x2940, 0x2c0).
  Layout (Roi-approved in thread): top knob row Coupling | DYN mini fader | SCALE | ROOT; D/T/C grid (Dum teal, Tak
  yellow, Clap orange) in fixed 16 / 32 / 64 views, past-length slots dark; info line; rows Dum, Tak, Clap/Grid/Grouping/N:D;
  small tabs RHY | PIT | PIT2 | SETUP (only RHY works).
  Pop-ups: Coupling and Grouping centred (title, rows, help line; knob 2 or tap picks; BACK / outside closes).
  Scale / Root: no list, stock-style one-line box ("Scale: Hijaz Kar", "Root: C#"), 1.5 s, knob 3 / 4.
  Scale/root are GEN's own per sequence (Roi option 2), seeded from the project's Keys 0x89 / 0x8a (cell 0x233).
- Sizes (PC build GCC 15.2.1): .cave 56,039 of 56,712 (673 free), .bank2 173,068.
  Memory map doc updated up to .bank2 170,804 (rev 93); needs the latest number.

## Tests
test_gen_save.py 25/25, test_gen_engine.py (v28 + v51 + no cave + stack), test_genpage.py 17/17, test_b2_calls and
test_patchtargets updated (patch_targets.txt has the 2 new words for normal + seqmod). Last full fast set before the
pop-ups passed except those two registries (now fixed). Run full ./check.sh before commit.
Pictures: `BANK2_NEW=1 python3 preview.py "Blue LCD" --page gen` -> preview/gen-rhy-*.png.

## Pitfalls
- `. shim/env.sh` cds to BBox-seq: always `cd "/e/bbox mod/BBox-seq-gen"` after it (one build ran in BBox-seq by
  mistake on 2026-12-18; only its out/ was overwritten).
- Re-patch both images after build.sh before running a test alone (check.sh does it).
- gen_page offsets used by tests: open +72, shown +73, row +74, lanes +0x6c.

## Next
1. Bake: write the generated hits into the chosen pattern (event insert 0x08063B28, id = max+1), then back to the roll.
   Writes notes into Roi's pattern: needs Roi's go on the unit.
2. Tests for the pop-ups / scale box (only pictures now).
3. Unit build note + Roi's ear (rule 9), then commit on Roi's OK. Add new addresses to ADDRESSES.md.
Open: GEN on patterns B-D (now A only); PIT / PIT2 / SETUP tabs.
