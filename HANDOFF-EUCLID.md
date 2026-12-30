# HANDOFF: Euclid Pads (worktree BBox-seq-euclid, branch seqmod-euclid), 2026-12-30

State: screen (rings, cubes, value rows, ticker), mode list (centred, framed, 6x8), per-pattern settings, and the player
are in. In the emulator only; NOT on the unit, NOT committed, nothing pushed. `./check.sh --fast` 40/40; the full check.sh not run.
Read first: TRACE-euclid.md (sections 1-8), src/euclidpage.h, src/euclidpage2.c (page), src/euclidlive.c (player),
src/modelist2.c (mode list), tests test_euclidpage.py and test_euclid_live.py.

Done: A per-pattern entries (cell = pattern x 20 + row x 5 + col), "16 MAX"; B player (drum_tick mode 2 -> euclid_tick);
drum_is true for modes 1 and 2, drum_skip true for every channel in mode 2; RESET at the bar; ticker "fired" mask.
Not done: save / load of the rings (sidecar), the page's own play from a stopped transport, melodic Euclid (mode 3),
Bank 1 / Bank 2 memory map doc update (Claude Doc), the real-unit checks below.
Check on the unit first: an EMPTY pattern in Euclid mode sounds (seq + 0x30 unknown); a 17th sequence is refused (no message);
the mode list rows and frame; RESET at the bar; PROB skipped hit shows the open circle.
Numbers (PC build): bank 1 .cave 56,035 B (677 free by arithmetic from 849), bank2.bin about 208,7xx B, block 900 B.
