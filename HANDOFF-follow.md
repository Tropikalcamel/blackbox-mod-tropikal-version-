# GEN Follow: handoff after FOL 1e (2026-12-30)

State: FOL 1c, 1d and 1e built and tested on the unit by Roi, 2026-12-30: all working by ear, saving works (project load and save keep Role / Independence / Link). Roi is testing longer to fine tune; the numbers to tune are listed below. Branch seqmod-follow.
Packages (all on this PC, not in git): E:\bbox mod\flash-fol-1c (bank 2 id 0xc990fa33), flash-fol-1d (0xa3eace26), flash-fol-1e (0x038685ed, the newest; BLACKBOX.bin sha256 ff76c2b1..., BBEXTRA.BIN 95559e36...). Fallbacks 1d, 1c, 1b. The source of each: flash-fol-1c-source.patch, -1d-, -1e- in E:\bbox mod (against the FOL 1b commit).

Built
- FOL 1c: the Master guide's chord table and the GEN role Bass. Guide = Master (Mode Matrix Main, Seq 1's pattern) reads the Master Seq / Master Pat sequence's notes from its pattern state (playing or not, muted or not) into a table of up to 16 chords (src/guidechord.c, src/guideplay.c, follow_block.gc). A GEN with role Bass and Pitch on plays the root, fifth, third and a lead-in to the next root as Independence goes up (guidechord.c gc_bass_note); one note a step (the lanes merge into one line); PADS output moves only the Tak lane. The table is rebuilt when the master's setting changes (at once) or its notes change (every 16th idle call looks). The master's own Ratio and its Double / Half hold are followed.
- FOL 1d: Keys and MIDI sequences with a melodic role (Stabs, Bass, Melody, Acid, Pad, Drone, Glitch, Shadow .. Ghost) under Guide = Master: each note moves to the nearest note of the master's chord at its time (the lower one of two; a note the Keys scale keeps is preferred), with the chance 100 - Independence (Independence = share of notes that stay as written: 0 every note moves, 100 none). genlive.c gen_player_note, after MUT's roll, from stock's player hook at 0x0805d2a4; the note's time is the player's frame + 0x20. Event pitch 0 (the pad's own note), PADS mode and Drum sequences are never moved.
- FOL 1e: the three-dots menu on the note editor (src/pianostrip2.c). "..." replaces GEN and Event in the header (GEN's old width; the mode button gets the rest); its menu (stock's own EDIT menu, relabelled) has GEN (CLR on a Drum sequence), EVENT (a toggle, lit while the bar is on), FOLLOW, AUTO (grey, inert). FOLLOW turns the menu into a title and three rows for this sequence and the pattern being edited: Role, Independence, Link (the Mode Matrix's values); tap lights a row, any of the four knobs changes it one step a detent, no wrap. A stored role (0..12) is posted to the app as stock's 0x6e setting (saved, project marked changed), roles 13..20 go in follow_block.role; Independence and Link mark the project changed. BACK, a tap beside the rows (the menu has our own touch up / down slots) and leaving the page close it; while it is open no knob reaches the roll or the Event bar.

Follow rules that work
- Drums, Kick, Snare, Hihat, Clap, Perc on a GEN with a Link (FOL 1b, unit-tested).
- Bass on a GEN under Guide = Master (1c).
- All melodic roles on Keys / MIDI sequences under Guide = Master (1d).
- Role, Independence and Link set from the roll's "..." menu or the Mode Matrix (same values).
No effect yet: the other melodic roles on a GEN (Stabs, Melody, Acid, Pad, Drone, Glitch, Shadow .. Ghost), Guide Maqam, Circle, Call and answer, Anchor, AUTO in the menu.

Numbers (PC build, GCC 15.2.1; Unicorn)
- Bank 1 cave 56,023 B (56,031 with some build ids: a constant in b2_ok), unchanged by all three builds, no new hook. Bank 2: 1c 273,408 B, 1d 273,888 B, 1e 275,712 B (270,400 at 1b). SDRAM: +0 (follow_block 868 of the 928 B reserved: gc table 72 B + 12; the menu keeps its flags in struct strip's spare pad0 / pad1).
- Cost: a GEN step call with Bass on is about +11 % (22.7k vs 20.5k instructions, 4-chord master), stack unchanged (2,000 B step, 864 B idle). A Keys note: 367 instructions when not following, about 1.9k with a 12-note master, 6.3k with 255 notes, one 193k rebuild at the first note after the master changes; 236 B stack below the player's frame. (test_guide_play.py --cost, test_guide_keys.py --cost.)

Tests (all in fast.list; the first four run on the real ARM code)
- test_guidechord.py (chord table, roots, Bass notes over Independence 0..100), test_guide_play.py (through gen_tick), test_guide_keys.py (through stock's hook with stock's own scale snap), test_guide_lane.py (stock's load sends the arp defaults, so Seq 1 and a never-started master are in sm->last[]), test_dots.py (header, menu, touch through stock's target search, knobs, Role through the app, limits, patterns A..D, the Mode Matrix both ways, late release, save and load).
- test_pianostrip / test_genpage / test_drumapp reach GEN and CLR through the menu now (tap "..." then the first row); no check was dropped.
- Full check.sh at the FOL 1e commit: only the known failures (discokit, duck, macro_morph, macro_params, macro_sources, prism). confetti, munchi, relapse, savexml are not run by check.sh (they count as failed there): run by hand, all pass (savexml 36, confetti 28, munchi 33, relapse 33; savexml takes about 30 minutes).
- Pictures: `BANK2_NEW=1 python3 preview.py "Blue LCD" --page dots` (dots_pictures.py), from a copy that has its own out/ (preview writes into preview/).

Known limits
- Bass picks up a master edit in the idle calls (every 16th looks): a short lag; the Keys path hashes at each note and has none.
- Two notes of a chord can land on the same note (a nearest-note rule, no spreading).
- Play directions (Reverse, Ping-Pong, Random) on a Keys sequence: the note's time is the player's own (pass start + event start); not proven in the emulator that it is the note's own step.
- Mode Matrix edits of Link / Independence do not mark the project as changed (they only write the block's bytes); the "..." menu does.
- Role from the menu: one post to the app with the value it ends on when a knob turn has several detents.
- "PLAY: ALWAYS" in the Event bar is clipped at the left (the value is too long for its slot); old, stock's layout, the same in FOL 1d.
- The master's pattern longer than 256 notes: the rest is not read; more than 16 distinct chords: the first 16.

Where the tuning numbers live
- Bass notes: src/guidechord.c gc_bass_note (Independence < 25 root / fifth; 25 .. 49 a lead-in to the next root in 50 % of the bars; 50 and up the third in 50 % and the lead-in in 70 %; 75 and up a note a half or whole step beside the next one in 40 .. 100 %) and the motif root root fifth root(third) fifth root in motif().
- Chord grouping: gc_build's window (src/guideplay.c build(): u / 4, a quarter step) and the quarter-step lead of chord_at() (same file): a chord played in a little late counts from its step.
- Keys notes: guide_note() in guideplay.c (nearest chord note, the lower of two; the scale-kept first pass).
- Rhythm followers: the RANGE[] and rule() tables at the top of src/followplay.c (Roi tunes by ear).

Next
- Roi's fine tuning of the Bass and the Keys follow (the numbers above).
- The other melodic roles on a GEN (Stabs, Melody, Pad, Drone, Glitch, Shadow .. Ghost) under the guide; Maqam; Circle; Call and answer; Anchor; AUTO in the menu.
- CPU: about 4 GEN engines is the unit's limit (see the FOL 1b section); a per-bar gen_eval cache is still open.
- Run the tests: `. "/e/bbox mod/shim/env.sh"`, cd back to BBox-seq-follow, ./build.sh, both patch.py lines of check.sh, then ./check.sh --fast; a full check takes a long time (run it in the background, never rebuild out/ meanwhile).

---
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

---
# FOL 1b: rhythm followers (2026-12-30)

State: unit-tested by Roi 2026-12-30: "working, sounds good". Limit found: 5 GENs together made the CPU shaky, about 4 GEN engines is the maximum. Package: E:\bbox mod\flash-fol-1b (bank 2 id 0xac46fee8, BLACKBOX.bin sha256 ad0dd389..., BBEXTRA.BIN b7548cf2...). Fallback flash-fol-1a (loads Drums as None).

Built (src/followplay.c, hooks in src/genlive.c)
- Role Drums (index 20, ro="20") at the end of the list; Drums, Kick, Snare, Hihat, Clap, Perc follow the leader set in Link; Indep 0..100 = how strictly. gen_eval runs unchanged, then every step is scored (leader x role x own hit) and the best N play. Rules and range tables are in one place at the top of followplay.c (Roi tunes by ear).
- Leader = drum sequence, read straight from its events (D = pad 1, T = pads 2 and 5, O = pads 3 4 6 7 8; O halves Hat/Perc `a` on steps the leader's hats and percussion hold) or a playing GEN (D = Dum, T = Tak or Clap), kept one bar ahead in follow_block.slot[8] (64 B each, run time only).
- Leader's next bar is worked out in an idle call in the second half of its bar, after its own leader's next bar (chains 7 -> 2 -> 1 tested; a loop waits 8 calls, then uses the last stored bar). A GEN leader's bar that is missing (start, pattern change) is worked out in the follower's idle call, the follower plays unlinked until then (about the first step). Never two gen_evals in one call.
- Not followers, output as FOL 1a: Link None, self link, other roles, leader stopped / muted / not live / no lane record, ninth leader. Pitch on: Tak is never reshaped; single-drum roles then silence the other voices.
- No effect yet: Guide, Circle, Call+Answer, Anchor, melodic roles. Bake and the GEN page show the GEN's own hits. Drum hits with a play condition are ignored. A pitch leader's Wire edits are not in what is stored.

Numbers (PC build, GCC 15.2.1; Unicorn)
- Bank 2 270,400 B; bank 1 56,023 B (56,031 with some build ids: a constant in b2_ok). follow_block 784 B of the 928 B reserved (144 B free; pitch leaders need ~256 B later: enlarge the range or move the slots).
- gen_tick per call, worst golden vector (gen_eval alone 66k / 162k / 829k at 16 / 32 / 64 steps): unlinked +4..5k, drum leader +26k..95k, GEN leader +18k..62k. Stack 1,372 B per step call, 1,740 B idle, 1,952 B with Pitch on.
- The unit's limit is about 4 GENs together: a CPU budget to look at before more per-GEN work (gen_eval is run again for every step: a per-bar cache would cut it a lot).

Tests: test_follow_play.py (91 checks, model in Python; `--cost` adds the counts, ~10 min), test_follow_menu.py, test_follow_save.py. Full check.sh: known failures discokit, duck, macro_morph, macro_params, macro_sources, prism; confetti, munchi, relapse, savexml are not run by check.sh: run by hand, all pass.

Next
- CPU: cache gen_eval per bar (it is stateless per bar) so a GEN costs one eval a bar, not one a step; then recheck 5+ GENs.
- Melodic followers (Guide, Circle, Anchor, Call+Answer), pitch leaders in the slots, Bake with follow.

## Additions for a fresh thread (2026-12-30)
- No effect yet: Guide, Master Seq / Master Pat, Circle, Call+Answer, Anchor, and the 14 roles that are not Drums, Kick, Snare, Hihat, Clap, Perc (Stabs, Bass, Melody, Acid, Pad, Drone, Glitch, Shadow .. Ghost, None). Bake and the GEN page show the GEN's own hits.
- Where things are: the rule and range tables are at the top of src/followplay.c (RANGE[], rule()); score = own x fit x 16 + hash; the roles are decided in resolve(); the leader's masks in drum_masks() / gen_masks(); the slots in follow.h (struct follow_slot, 8 x 64 B). Hooks in genlive.c: followplay_apply after the pitch run, followplay_record before the step loop, followplay_idle on the no-step return, one velocity line for Perc.
- Known limits: drum hits with a play condition are ignored; a pitch leader's Wire edits are not stored; single-drum roles with Pitch on keep Tak as the melody and silence the other voices; a leader's first step after a start / pattern change plays unlinked; a knob turned after the half bar reaches the follower a bar later.
- Room: follow block 784 of 928 B (144 B left). Pitch leaders need about 256 B: not here; the repeat tail had 544 B (re-measure first, test_layout's slot table).
- CPU: Roi (2026-12-30): about 5 GENs together is shaky, 4 is the practical maximum. Roi's view: the cause is the pads (they take a lot of CPU), not the follower code; it needs more testing (e.g. the same set-up with the pads' load changed, and the 5 GENs without links). Not measured yet. My earlier suspect, not proven and now second: gen_tick runs gen_eval again for the whole bar at every due step, and GENs on the same grid land in the same audio block. First step: a CPU_PROF build on the unit.
- Next, by the plan (https://claude.ai/artifact/TNfM7qjW2aYFXEVTjzjUhM): the travel guide in Master mode with Bass, Melody, Pad, Drone, Stabs; then Circle and Call+Answer; then the other roles; then Maqam. Open question to Roi: Anchor before or after the guide.
- Run the tests: `. "/e/bbox mod/shim/env.sh"`, cd back, ./build.sh, both patch.py lines of check.sh, then ./check.sh --fast (test_follow_play.py is slow, ~4 minutes without --cost); `python3 test_follow_play.py --cost` for the instruction and stack counts (~10 minutes). Full ./check.sh: known failures discokit, duck, macro_morph, macro_params, macro_sources, prism; confetti, munchi, relapse, savexml are not run by it: run them by hand.
