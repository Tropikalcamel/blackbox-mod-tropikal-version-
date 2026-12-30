# HANDOFF: Euclid (worktree E:\bbox mod\BBox-seq-euclid, branch seqmod-euclid), 2026-12-30

## State
- EUC 1a (package E:\bbox mod\flash-euc-1a) was tested on the unit by Roi on 2026-12-30: "all working". Base GD 1a 55d914e.
- Commits on seqmod-euclid (pushed to the remote `github`, this branch only): 16ab2fc "EUC 1a: Euclid Pads ..." and the follow-up that
  put the source files back to LF line endings (16ab2fc carried CRLF in 16 files by mistake: use `git diff -w` or the follow-up).
- Bank 2 id of EUC 1a: 0x6d188309. A rebuild of the committed (LF) tree gives another id (the id hashes the source text), the
  bank 2 code is byte for byte the same (only the 4 id bytes differ).
- Sizes (PC build, GCC 15.2.1): bank 1 .cave 56,035 of 56,712 B (677 free); bank2.bin 208,736 B; Euclid SDRAM block 900 B. DYN_END unchanged.
- `./check.sh --fast` 40/40. The full check.sh was NOT run.

## Mode values (P_DRUM 0x17a, pattern A's store, registered 0 .. 3; stock's mode (0xb7) stays PADS)
1 = Drum, 2 = Euclid Pads, 3 = kept for melodic Euclid (MODE_EUCLID 4 is the list's 5th name; a 6th name is the room for melodic).
The engine's lane record `last[].drum` holds 0 / 1 / 2 (seqmod_msg); `seqmod_state.drum` is the OR of them.

## Files
- src/euclid.h / euclid.c: the maths (pulse time, hit, accent, PROB, level). tests/euclid/: host test and ARM bench (not run: no host gcc).
- src/euclidpage.h: the block (table of 16 entries + page + pending Reset), keys, offsets. EUC_OFFSET = REPEAT_OFFSET + 0x160 (900 B of the 1,696 B free tail).
- src/euclidpage2.c (bank 2): the page: rings, cubes, value rows, ticker, touch, knobs (a detent = 1), entries per pattern, "16 MAX".
- src/euclidlive.c (bank 2): the player, called from drum_tick for mode 2. Window [win0, win1), euc_first / euc_time, ratchet_play, RESET at the bar.
- src/modelist2.c (bank 2): the mode list laid out again (centred, 128 x 26 rows, frame, 6x8), only for our names table; room for six rows.
- Hooks (bank 1): seqmod.c drum_mode_set / drum_mode_get / mode_list_populate (0x080C0CA6) / the P_DRUM message (value 1 or 2 -> lane mode);
  patches/seqmod.py (name count 5 at 0x0808D358, names table, the list call site); drum.c drum_mode / drum_is (modes 1, 2) / drum_skip (every channel in 2);
  drumpage2.c drum_page_knob calls euclid_page_knob; pianostrip2.c calls euclid_page_tick; master.c clears the block's magic at boot; cpu.c version "EUC 1a".
- Tests: test_euclidpage.py (mode list, page, knobs, entries), test_euclid_live.py (player vs a Python reference, CPU counts); both in fast.list.
- TRACE-euclid.md: the reverse engineering (sections 1-8), with D / E marks.

## Per-pattern table
cell = pattern x 20 + row x 5 + col (gen.h's number); 16 places shared by all patterns of all Euclid sequences. A pattern without an entry shows
the silent defaults, gets an entry on its first value change or on mode entry. Entries of a sequence that left Euclid are given back lazily.
RESET: the page sets `want[entry]` (playing) or k0 = 0 (stopped); the player moves it to the next bar (`pend[entry]`).

## Open items
- Save / load of the rings is NOT written (rings are lost on load or switch off). Use a sidecar element like GEN's <gen> (gen_save / gen_load, TRACE section 4).
- Rings are not copied with a pattern or a sequence copy; leaving Euclid drops them. No message on a refused 17th sequence.
- True black on Blue LCD (needs a 35th palette entry in theme.c, TRACE / report). Full check.sh not run.
- The 900 B Euclid block must move at the merge with the pitch line (check test_sdram_layout.py after the merge).
- Bank 1 / Bank 2 memory map Claude Doc not updated (Roi's rule 11).
- Merge with the newer GEN build: shared spots are drum.c (drum_is / drum_skip / drum_tick), seqmod.c (drum_mode_*, mode_list_populate, the P_DRUM message), genlive.c is untouched.

## Melodic Euclid: decided
4 lanes on the SAME pad, a note and an octave (-3 to +3) per lane (struct euc_lane has note and pad_oct bits 4-6 = octave + 3), knobs step by 1;
later it follows the travel guide. Mode 3. Needs: a 6th row in the mode list (modelist2.c has room), a page variant, a player branch
(euclidlive.c: the lane's pad is the one pad, the voice = the note + 12 x octave through the pad's pitch path), and an answer on how the
sequence's scale applies (rule 5: show options first).
