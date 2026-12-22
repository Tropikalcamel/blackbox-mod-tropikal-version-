# HANDOFF: DRUM 0e + GEN 1g merge (GD 1a), 2026-12-22

Worktree `E:\bbox mod\BBox-seq-dg`, branch `seqmod-drum-gen`, merge of seqmod-drum 3248011 and seqmod-gen-live d7eeb4b (base 69f98ff). Tested on the unit by Roi ("all is working well"), committed and pushed to `github` (this branch only) on Roi's word. Package: `E:\bbox mod\flash-gd-1a`.
Env: `. "/e/bbox mod/shim/env.sh"` CHANGES DIRECTORY to BBox-seq (the arp folder): cd back to this folder before build.sh / check.sh. (My first build ran there by mistake: only out/ was rewritten.)
The stock image `firmware/BLACKBOX-3.1.9.bin` and `preview/` are ignored by git: copied here from BBox-seq-drum.

## How the shared spots were merged
- `seqmod_arp_on(seq, chan)`: arp, or drum lane (`s->drum && drum_skip`), or `gen_replace`.
- `seqmod_ratchet_note`: the same two skips (drum reads chan at frame + 0x32). One thunk, on to 0x0805D45B.
- `seqmod_ratchet_tick`: early-out has `!s->drum` and `a->gen_live`; the window is worked out once, then drum_tick, then gen_tick, both before arp_tick / ratchet_tick.
- Hit table (32): shared, as before.
- build.sh BANK2_SRCS has both lists. cpu.c SEQ_NAME "GD 1a". fast.list has both sides' suites.
- DECISION (proposed to Roi, in the build Roi tested and accepted): GEN is silent on a Drum sequence. `gen_replace(s, mem, seq)` (new first argument) and `gen_tick` answer no when `drum_is(s, seq)` (drum.c, was static is_drum). Test in test_gen_live.py (a cell type 1 sequence; type 0 is not a Drum sequence).

## Numbers (PC build GCC 15.2.1)
- Bank 1 `.cave` 55,863 of 56,712 B: 849 free (DRUM 0e 949, GEN 1g 237). Merge costs ~100 B. MUT needs ~190 B by estimate: fits.
- Bank 2 `.bank2` 202,420 B + `.b2head` 16, BBEXTRA.BIN 202,464 B, new id 0xcd44eb04.
- SDRAM: drum block at GEN2_OFFSET - 0x100 (LFO tail), GEN scratch inside the arp block (0x1b40 of 0x2000): no overlap, DYN_END unchanged. Saved settings: drum / drumlen / drumlenb (setting ids 0x17a, 0x19a, 0x19c) and lv in `<gen>`: no shared id (test_param_ids passes).
- Bank map doc updated (rule 11).

## Tests
- Fast check: 38 of 38 after fixing test_gen_live.py (new Drum + GEN check; its thunk helper now sets r0 as stock does, it relied on a leftover register).
- Full check.sh: 11 UNEXPECTED, 8 known environmental. The 11 are the base's: confetti, munchi, relapse, savexml (no result on this PC), discokit, duck, macro_morph / params / sources, prism (numpy), layout (env2_dsp, genpage2, GEN_OFFSET % 8: three old lines; genlive's ARP_OFFSET line from GEN 1g is gone). test_smash passed (about 200 s).

## Not done
- Build note: BUILD-NOTE.txt.
- No test that runs a Drum sequence and a live GEN on another sequence through stock's caller together (hit table shared).
- Open from the sides: Bake ignores Ratio with Step Mode off; Bake Replace with id 0; drum: playhead, hardware pads, Copy Seq and P_DRUM, stock 3.1.9 opening a DRUM project.

## On the unit (Roi, 2026-12-22)
- Packaged as `E:\bbox mod\flash-gd-1a` (BLACKBOX.bin sha256 8fa4acd4ea1d227c, BBEXTRA.BIN 202,464 B, sha256 a645eba52be42711).
- First try showed "!?" (b2load.c: the card's BBEXTRA.BIN is another payload or damaged). Copied again: bank 2 loads. No code change.
- test_b2load.py uses the image WITHOUT seqmod; run on the packaged seqmod image by hand: 0 failed.
- Roi, 2026-12-22: "all is working well lets commit and push".
