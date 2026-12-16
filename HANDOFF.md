# Macros (BBox-seq-macro, branch seqmod-macro) - handoff 2026-12-10

State: SEQ 0p = macros stage 1 on SEQ 0o.4 (f81695a). Packaged, NOT committed, NOT tested on the unit.
- Package: E:\bbox mod\flash-seq-0p (BLACKBOX.bin, BBEXTRA.BIN, BUILD-NOTE.txt), patcher E:\bbox mod\seq-0p-patcher.html
- Pictures: E:\bbox mod\flash-seq-0p-pictures (page-1-open.png, source-mac1-8.png); redraw: test_macropage.py --pictures, preview_macsrc.py
- Sizes (PC build, GCC 15.2.1): bank 1 56,059 of 56,712 (653 free); bank 2 133,612 (two flash sectors), id 0xcc45e458

Done: page, GrabA / GrabB, A/B instant switch, MAC1-8 sources, save / load, loader tests for flash sector 1
(test_b2load.py), memory map and stage plan docs. check.sh: 74 suites, 0 unexpected.

Next: Roi's unit test (BUILD-NOTE.txt), above all the first start (two sectors) and the ear test. Commit only on Roi's go.
Then stage 2: Morph / Trns (macro_morph in macro2.c is written and tested, nothing calls it).

Open: knob feel (macropage2.c COUNTS 12); zipper noise on MAC sources (value goes in per audio block, no smoothing);
the mod pop-up (Roi 2026-12-10: left out for now; the small boxes on the page are drawn empty);
bank 1 has 653 bytes left: stage 2 code goes to bank 2 only.
Files: src/macro.h macro.c macro2.c macro_thunk.S macropage.c macropage2.c, hooks in patches/comp.py and patches/duck.py.
