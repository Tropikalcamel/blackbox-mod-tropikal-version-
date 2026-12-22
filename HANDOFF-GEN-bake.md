# HANDOFF - GEN on A-D + Bake prep (2026-12-22, 10:25 Berlin)

Worktree E:\bbox mod\BBox-seq-gen, branch seqmod-gen2, base 6639a5e. ALL UNCOMMITTED. Not on the unit.
Supersedes HANDOFF-GEN-page.md where they differ. Trace: /mnt/project-files/bbmod-gen/TRACE-savexml.md (sections 1-6).

## Done this thread
- Trace (disasm, not unit-tested): stock seq save 0x0809557C, load 0x08095BFC (store-driven, unknown XML never read),
  `<gen>` = last child of the sequence `<cell>` after `</sequence>`. New addresses added to ADDRESSES.md.
- Struct sizes measured from DWARF (cloud GCC 15.2.1): seqmod_state 0xD18 -> seqmod block 20 B free.
  Heap blocks (dynmem) are freed before every load: no saved state there.
- Roi: GEN on ALL 80 sub-sequences. Coded: index = pattern*20 + row*5 + col; pattern A in seqmod tail (as before),
  B-D in seqpage block tail (GEN2_OFFSET = 0x56800+0x42110+0x2000-0x874, magic "GEN2"; 188 B left there).
  GEN page follows the EDITED pattern (genpage2.c follow(): seq = c). Static asserts in seqpage.c.
  test_gen_save.py extended (B/D entries, block end, B round trip).
- PC build (Roi): bank 1 56,039 (673 free), bank 2 173,092, id 0x1510f6d5. `./check.sh --fast` 17/17 pass.
- Bake trace: stock add-note FUN_08097F1C; new-note id = *(APP+0xE808)++ (UI counter). Delete 0x08063C08 + 0x0804C7E8.

## Decisions (Roi, 2026-12-22)
- Bake pitches: three note rows on SETUP: DUM NOTE / TAK NOTE / CLP NOTE, MIDI 0-127, defaults C2/D2/D#2 (36/38/39),
  4th slot EMPTY (velocity is already in the engine). Reason: slice-mode pads hold drum kits.
- Mock: /mnt/project-files/bbmod-gen/mock/gentab/gen-tab4-setup-v3.png (composed; script /tmp only, based on
  gentab/script/gentab.py build_setup + one note row at y 90, seeds row y 120, BAKE y 154).

## Next
1. gen_knobs: pack coupling (0-6) + grouping (0-2) into one byte to free 3 bytes for dn/tn/cn (keep 36 B; A tail has
   only 20 B). Save/load attrs dn tn cn (range 0..127, defaults 36/38/39); update test_gen_save.py FIELDS + packing.
2. SETUP tab in genpage2.c: Bake to (pattern A-D), Mode (Replace/Merge), note row, seeds row, BAKE, Reseed all.
   Real emulator picture first (`BANK2_NEW=1 python3 preview.py "Blue LCD" --page gen`), Roi approves.
3. Bake loop (bank 2): Replace = delete all notes of target pattern (0x08063C08 + 0x0804C7E8 per id), then per hit:
   event type 1, start step*960, len gate, pitch = lane note, vel, cond from prob, ratchet +0x14, id = APP+0xE808++,
   insert 0x08063B28 + engine 0x0804C798(ENGINE, seqcode, &ev, *(APP+0x8CBC), layer); one msg 0x66 + APP+0x8CC4 = 1.
   Merge: skip a hit if same pitch+step exists (stock add would toggle it off).
4. Tests: Bake writes N events with right fields, ids unique, Replace/Merge; b2 guards. Then unit build note.
5. Memory map doc (rule 11): add bank sizes above + GEN2 table. NOT done yet.

## Open
- Live player (several GENs at once) after Bake: run-time output buffers ~1-1.7 KB each can use the heap (rebuilt after a load).
- Copy/paste of a sequence does not carry GEN.
- Probe leftovers on PC: out/probe/src.tgz, src2.tgz (gitignored).
