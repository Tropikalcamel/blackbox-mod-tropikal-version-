# GEN build 1, part A: state + save/load (2026-12-18)

Worktree `E:\bbox mod\BBox-seq-gen`, branch `seqmod-gen2`, base 6639a5e. **Uncommitted.** Nothing on the card.
Stopped at weekly usage 93% (rule 12). Earlier handoff: HANDOFF-GEN-build1.md (decisions, EDIT button trace).

## Done (built on PC, GCC 15.2.1; fast set 15/15; test_gen_save.py 23/23)
- `src/gen.h`, `src/gen.c` (bank 2, in BANK2_SRCS + B2_ID hash): `struct gen_knobs` 32 B x 20 cells (row*5+col,
  pattern A only), magic "GEN1", in the LAST 0x284 bytes of seqmod's 0x1000 SDRAM block
  (GEN_OFFSET = 0x56800+0x3e110+0xd7c). seqmod_state = 0xd18 measured -> 100 B free. Static asserts in seqmod.c.
  API takes `mem` (bank 2 never calls the cave): gen_cell_index, gen_find, gen_get (defaults on first use),
  gen_defaults, gen_save, gen_load (range-checked; no <gen> child -> entry unused).
- Bank 1 (`seqmod.c`): `seqmod_gen_load` / `seqmod_gen_save`, each `if (b2_live())` + master_block().
  `seqmod_thunk.S`: `seqmod_gen_load_thunk` wraps FUN_08095bfc. `savexml.c`: `seqmod_gen_save(prn, seq)` after
  </sequence> (savexml is BANK 1, not 2 as the earlier handoff said).
- Hook `0x08096DB4` bl FUN_08095bfc -> seqmod_gen_load_thunk (r0 = <cell>, r1 = store ptr; disassembly only).
  `0x08096F92` = song sections (+0x1180), left stock. patch_targets.txt updated (LF endings!).
- tests/test_b2_calls.py: guard entry for the two stand-ins. fast.list: + test_gen_save.py.
- XML: `<gen dd ds dr dp dx td ts tr tp tx gr cm cp dy gp/>`; stock 3.1.9 loads it and drops it.
- Sizes: .cave 55,891 / 56,712 (821 free), bank2 162,848. Memory map doc updated (rev 92).

## Facts learned
- The linker DISCARDS .data/.bss: mod code has no static RAM. State goes in SDRAM via master_block().
- New FW address (disassembly only): FUN_08095bfc = sequence cell loader (push r4-r9,lr; pop at 0x08095e6c);
  callers 0x08096db4 (sequence cells) and 0x08096f92 (sections). 0x08049ea4 = FirstChildElement(name).
  Add these to ADDRESSES.md.

## Next
1. New empty project does not clear GEN (only a loaded project does). Find stock's "new project" path and clear.
2. EDIT->GEN button (id 0x27, roll ctor ~0x080C0480) + RHY tab page in bank 2 (macropage2.c model); emulator
   pictures first (rule 2).
3. Port gen_engine.c to bank 2 (watch: zeroed local arrays -> cave memset, test_bank2.py), then Bake.
4. Full ./check.sh before asking Roi to commit.

## Open questions
- GEN per pattern (A-D) or per sequence? Now pattern A only.
