# GEN Follow: handoff after FOL 1a (2026-12-29)

State: FOL 1a unit-tested OK by Roi 2026-12-29. Branch seqmod-follow (from 70b5a8e), commit e628e66, pushed to github.
Package: E:\bbox mod\flash-fol-1a (bank 2 id 0x8398e9a2).

Built
- Mode Matrix tabs Main / Follow / Link / Indep; Main has Guide, Call+Answer, Anchor. Chords is now Stabs (same number); seven new roles 13..19.
- No new setting ids. Rows reuse the 16 role-row ids; Main takes the last three (Seq 14..16). Registry entries are rewritten per tab and restored byte for byte (labels too); only the type byte of word 0 is changed (byte 3 is 8 in every entry).
- Nothing plays or follows yet.

Save format (sidecar, stock ignores it)
- `<follow lk in ro [gd ca an]/>` in each sequence cell, after `<gen>` or after `</sequence>`. Only non-default attributes; no element when all default.
- lk 0..16, in 0..100, ro 0 or 13..19 (roles 1..12 stay in P_ROLE; a new role sets P_ROLE to 0). gd 0..2, ca 0..1, an 0..16 in Seq 1's cell of each pattern only.
- Load: bad or missing = default; a cell without `<follow>` is reset. Entered from gen.c (gen_save, gen_load, gen_drop): no bank 1 hook.

Memory
- follow_block 272 B at DYN_ORIGIN + 0x437e0, reserved to 0x43b80 (928 B), right behind struct seqpage (0x16d0). Magic "FOL2" cleared at boot (master.c). 656 B of the range free for run-time state.
- Bank 1 cave 56,023 B (689 B free), bank 2 264,956 B (+2,288 vs 70b5a8e), GCC 15.2.1 PC build.

Tests
- New: test_follow_save.py, test_follow_menu.py (all 28 registry bytes), test_registry.py (in CORE), slot row in test_layout.py.
- Full check.sh: known failing discokit, duck, macro_morph, macro_params, macro_sources, prism. check.sh does not run confetti, munchi, relapse, savexml (counted as failed): run by hand, all pass.
- Not committed in order: registry commit 001df30 (seqmod-pitch2) holds only the registry files; its content is already in e628e66.

Next: rhythm followers, with the leader's hits stored one bar ahead (follower logic, sound; needs Roi's ear).
