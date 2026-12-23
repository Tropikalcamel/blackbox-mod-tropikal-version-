# HANDOFF - GEN pitch, stage 1 on the PC (2026-12-23)

Worktree `E:\bbox mod\BBox-seq-pg`, branch `seqmod-pitch2` at MUT 0b `74890ba`. UNCOMMITTED. Not on the unit.
The SDRAM-thread edits already here (gen.h, keystrip.c, seqmod.c, test_layout.py and other tests; GEN pattern A at
keys +0x1800) are kept as they were.

## Done
- Engine files copied from the cloud (stageA): `src/gen_pitch.c/.h`, `src/gen_keys.c/.h` (CRLF). Firmware
  `src/gen_engine.c/.h` untouched.
- `build.sh`: `gen_pitch gen_keys` added to BANK2_SRCS; `gen_pitch.h gen_keys.h` added to the B2_ID hash list.
- Golden check on the PC. The PC has no host C compiler, so the check runs the ARM build (bank 2 flags) under
  Unicorn: `research/pitchA/pitch_arm.c` (twin of pitch_check.c), `run_pitch_arm.py`, `link_arm.ld`,
  `golden_check_file.js` (golden_check_v51.js that also reads a .txt). Golden: `research/pitchA/golden/pitch-v52*.json`.
  Result: stepped 800/800 + 96/96 longbars. Deepest stack 1,560 B.
- New suite `test_gen_pitch.py` (in fast.list): both golden sets + stack <= 1,624 B.
- PC build (GCC 15.2.1): `.bank2` 222,084 B (+18,296: gen_pitch 8,248, gen_keys 10,046), bank2.bin 222,112 B,
  id 0xb34ece44. `.cave` 56,007 / 56,712 (705 free). The +8 B in bank 1 is b2head.c / b2load.c encoding the new
  B2_ID literal (+4 each), not new code. Bank map doc updated.

## Audio task stack (read from disassembly only)
- Task table at 0x080CFBB0, 20 B entries {name, entry, prio, inst, stack words}: audioTask = entry 0x08043E65
  (calls FUN_08041470), prio 3, 0xA00 words. osThreadCreate 0x08087A70 -> xTaskCreate 0x08088AD8 does
  `lsls r5, r2, #2`: stack = 0xA00 x 4 = **10,240 B**. defaultTask 0x800 words, pcmStreamer 0x800 words.
- No 0xA5 stack fill in stock's xTaskCreate: no stock high-water mark to read.
- Known path to the GEN hook: note player FUN_0805D1D8 is called from FUN_0805D8C4 (frame 184 B to the call), called
  from FUN_0805E58C (112 B), which is vtable slot 3 of the vtable at 0x080D0744 (virtual call; caller not traced yet).
  Then seqmod_ratchet_tick 88 + gen_tick 256 (-fstack-usage). Today gen_eval below gen_tick: 640 + lane_hits 192.
- Pitch runs after gen_eval, not inside it: whole gen_eval + gen_pitch_eval max = 1,560 B, so the net growth over
  today is about 1,560 - 840 = ~720 B. Plus 104 B for an interrupt frame with FPU state on the task stack.
- Static walk (option 1, Roi's pick, scripts in the session scratchpad; addresses in ADDRESSES.md section 12):
  GEN path with pitch = (stock depth at the slot-3 call) + duck_block 56 + 112 + 184 + thunk 32 + ratchet_tick 88
  + gen_tick 256 + pitch 1,560 + interrupt frame 104. Likely caller (fw_process, 448-496 B): ~2.9 KB. Worst ordinary
  indirect site (1,956 B): ~4.3 KB. Both under 10,240 B. Stock's own deepest direct path is 3,984 B (error path).
  Not proven: which slot-3 call site reaches 0x0805E58C; chains of two or more indirect calls are not counted.

## RAM homes (stage 2)
- Pitch output 1,178 B: arp tail (1,216 free -> 38 left).
- Settings ~800 B: keystrip tail behind GEN A (1,324 -> ~524 left).
- Evolve state 8 x 140 = 1,120 B: proposed repeat tail (rpt_state slot 0x3C800, 1,696 free -> 576 left).

## Next
1. Roi decides how to settle the stack question (probe build / static walk / move pitch out of the audio task).
2. Stage 2: hook into gen_tick + Bake, evo state slots, test_layout.py entries for the new tails.
3. Ask Roi before commit; never push.
