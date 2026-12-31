# Shared registry: LXR line and GEN line

Made 2026-12-29. LXR = `lxr-synth` a0f153a (BBox-lxr). GEN = `seqmod-pitch2` 70b5a8e (BBox-seq-pg) and what grows from it (BBox-seq-follow).
Common ancestor: e4af92d (SONG 0n4). Everything here is read from source, from the PC builds' cave.elf / cave.map, or from the 3.1.9
disassembly. Nothing in this file was tested on the unit. No code was changed.

- `ids.csv`: all 500 setting ids, with the xml name on each line.
- `hooks.csv`: 319 hook sites (branches and pointers into our code) on each line. Byte edits of stock are not in it.
- `test_registry.py`: the test, see section 6.

## Rules
1. Claim here BEFORE writing code: add the row first, then use the id, area or hook.
2. A claim holds for both lines, also when only one line uses it.
3. Never take an id with status `never`, `stock`, `lxr`, `gen`, `shared` or `CLASH`. `candidate` needs an app-side trace first.
4. Fixes in shared code go to both lines in the same step (section 5).
5. This folder is the master. Worktree copies are copies: never edit them alone.

## 1. Setting ids
500 slots, 0x000 to 0x1f3. Stock registers 271, LXR 199 of ours, GEN 174 of ours.

| Status | Count | Meaning |
|---|---:|---|
| stock | 271 | stock's own (five of them are registered again by our hooks) |
| shared | 171 | same number, same setting on both lines |
| lxr | 25 | LXR only |
| gen | 0 | GEN only without a clash: none |
| CLASH | 3 | same number, two different settings |
| never | 10 | free in the registry, but stock acts on them (0x000 and 0x001: too common in its code to trust) |
| candidate | 20 | free on both lines, not proven safe |

**No proven free id is left on both lines.** Every number above 0x0c7 is taken.

### Clashes
| Id | LXR | GEN |
|---|---|---|
| 0x17a | Model (`lxrvoice`) | Drum mode on (`drum`) |
| 0x19a | Drive (`lxrdrive`) | Drum lengths, pads 1-4 (`drumlen`) |
| 0x19c | Noise freq (`lxrnoifrq`) | Drum lengths, pads 5-8 (`drumlenb`) |

0x17a on seqmod-euclid (2026-12-30): 1 = Drum, 2 = Euclid Pads, 3 kept for melodic Euclid. Earlier GEN builds register it with maximum 1.

They do no harm while the builds stay apart: projects keep settings by name, not by number. One side must get new numbers before a merge.

### The 8 ids the Follow trace called free
0x13c 0x16f 0x178 0x17b 0x184 0x186 0x188 0x194 are free on GEN only. LXR uses all 8. Follow has dropped them.

### Candidates
0x003 0x00f 0x015 0x01a 0x01b 0x036 0x03d 0x04f 0x050 0x051 0x05a 0x05e 0x05f 0x06f 0x072 0x077 0x081 0x09e 0x0ac 0x0c7

Checked: neither line nor stock registers them, and four stock handlers do nothing with them: engine (table 0x08050844), pad class A
(0x0805A16C), pad class B (tbh at 0x0806767E), sequence (tbh at 0x0805EBDA). NOT checked: the app and screen code. Trace that before using one.

### Risky numbers LXR already uses
0x1b5 and 0x1e5 (stock uses them internally; its setter 0x0809FA50 treats 0x1e5 as a flag), 0x0e0 and 0x0ec (the engine acts on them).
LXR's own test shows its synth settings are never posted to the engine, so no fault is known. Do not copy the pattern.

## 2. SDRAM (permanent block, DYN_END 0x4e010, the same on both lines)
Offsets are DYN_ORIGIN + x. The two lines use **no overlapping areas**.

| Area | Bytes | Line | Use |
|---|---:|---|---|
| **0x3772c** | **4** | **LXR (claimed 2026-12-30, GOAT 1a)** | address of the GOAT heap block (last word of struct dyn_state) |
| 0x37780 | 4 | LXR | address of the LXR heap block (dyn_state tail) |
| 0x37790 | 16 | LXR | LXR voice per pad (dyn_state tail) |
| 0x43b80 .. 0x43e00 | 640 | LXR up to 1f; free from LXR 1g on | was the LXR settings cache (sequence page tail) |
| 0x4df10 .. 0x4e010 | 256 | LXR | Synth button, waveform cache (Env 2 tail) |
| **0x4e010 .. 0x4f010** | **4,096** | **LXR (claimed 2026-12-29)** | drum rack (rack.h), 2,448 used. Moves DYN_END to 0x4f010 on LXR; GEN keeps 0x4e010 and must not use this area |
| **0x4f010 .. 0x4f410** | **1,024** | **LXR (claimed 2026-12-29, LXR 1g)** | Synth Kit slots (synkit.h), 728 used |
| **0x4f410 .. 0x4f810** | **1,024** | **LXR (claimed 2026-12-29, LXR 1g)** | LXR settings cache, moved from 0x43b80 because of two more knobs. DYN_END on LXR is now 0x4f810; GEN must not use this area |
| **0x4f810 .. 0x4fc10** | **1,024** | **LXR (claimed 2026-12-30, LXR 1j)** | instrument files (instr.h), 416 used (GOAT 1a2: 888, the drum that waits for its block). DYN_END on LXR 1j..GOAT 1a2 is 0x4fc10; GEN must not use this area |
| **0x4fc10 .. 0x53410** | **14,336** | **LXR (claimed 2026-12-31, GOAT 1b, committed 9df38a0)** | GOAT drums as loaded, 16 pads, and the pulse being read from the card (goat.h, struct goat_keep); magic cleared at boot in master.c. DYN_END on LXR is now 0x53410; GEN must not use this area |
| LFO block tail | 0x100 + 0x874 | GEN | drum lanes, GEN patterns B-D |
| repeat tail | 1,152 | GEN | Evolve state |
| pianostrip tail | 0x138 + 0x48 | GEN | GEN page, MUT screen |
| keys tail 0x45910 on | 724 + 1,280 | GEN | GEN pattern A, pitch settings |
| arp tail | in arp_state | GEN | pitch output |
| tune | in struct tune | GEN | GEN tuning marks per pad |
| **0x437e0 .. 0x43b80** | **928** | **RESERVED: GEN Follow** | sequence page tail, below LXR's cache |
| **seqmod tail +0xd20 (merge tree seqmod-eucmel, from follow eda04ef)** | **728** | **GEN, Euclid (2026-12-30)** | Euclid table: 16 sequences, pending Resets, requests; 8 B left in the slot |
| **repeat tail +0x160 (same tree)** | **172** | **GEN, Euclid (2026-12-30)** | Euclid page; 372 B left below / around pitch's Evolve slots. On the unmerged seqmod-euclid both parts are one 900 B block at repeat +0x160 |
| **0x37730** | **4** | **GEN, Automation (claimed 2026-12-31, AUT 1a)** | address of the automation heap block (struct auto_pool, auto.h), 0 = not held; struct dyn_state tail, above LXR's 0x3772c |
| **0x37734** | **4** | **GEN, Automation (claimed 2026-12-31, AUT 1a)** | the automation block's ask / flags word, same tail |

Free tails on GEN: seqmod 736, repeat 544, keys 44, arp 32 (test_layout.py, Follow thread). After Follow's claim the sequence page tail is full,
except for 212 B behind padmod and 60 B in the macro matrix part.
Heap, not permanent: LXR takes one more 16 KB block (DYN_LXR) while a pad uses LXR.
AUT 1a (2026-12-31, automation table): no new setting ids and no new permanent area beyond the two words above. The curves and the
row table live in a heap block taken on demand (AUTO_POOL_BYTES, about 17 KB) and handed back before every preset load, like Prism's
and the inserts'. Widget ids 0x830 .. 0x83f (the Automate table's rows and its curve screen; free: padmod uses 0x820 .. 0x823).
Hooks: no new stock hook for the screens (the "..." menu's AUTO row and the pad mod pop-up already exist, both bank 2). Bank 1 gains
only the per-block tick call in duck_block and the rubato call inside seqmod_step_ticks.

GOAT 1c (2026-12-31, committed 1a574ec): no new setting ids. In the modulation slots of a GOAT pad eight LXR numbers mean the drum's knobs: 0xd1 TUNE, 0x178 FM, 0x19a MIX FOLD, 0xee SUB, 0x188 DECAY, 0x186 PITCH ENV, 0x13c POSITION, 0x194 HARD (goat.h goat_mod_ids). Widget ids on the pad screen: 0x7f5 pulse button, 0x7f6 Pitch page.

GOAT 1a2 (2026-12-30): one more heap block, 115,712 B (DYN_GOAT), while a pad's model is GOAT. No new setting ids: model 7 of `lxrvoice`, stock's 0xa0 `polymode`. No new hooks.
Pad store: LXR uses 109 of 112 entries, so three are left for new pad settings after a merge.

## 3. Bank 1 and bank 2 (PC build, GCC 15.2.1)
| | LXR 0n | GEN 70b5a8e |
|---|---:|---:|
| Bank 1 used of 56,712 | 56,095 (617 free) | 56,023 (689 free) |
| Bank 2 used of 917,504 | 309,962 | 262,668 |

Merge estimate from the per-file sizes, no build made: bank 1 about 55,600 (about 1,100 free), bank 2 about 398,000. It fits because each line
has moved different code to bank 2: LXR the insert tick (about 980 B), GEN the piano strip and slice numbers (about 1,360 B).

## 4. Hooks
290 sites are the same on both, 21 are LXR only (7 of them the drum rack, claimed 2026-12-29), 7 GEN only, 3 differ.

| Site | LXR | GEN | At a merge |
|---|---|---|---|
| 0x0805D2A4 | rack_snap_play | seqmod_mut_thunk | chain both: MUT's thunk, with the rack's test in place of its scale call (LXR 1e, 2026-12-29) |
| 0x08065472, 0x080657FE | tune_ratio | tune_ratio_b | take GEN's (PIT 3b, it also passes the pad) |

One byte edit differs too: 0x0808CF0E, the length of the pad Mode list, 9 on LXR (8 before the drum rack) and 7 on GEN. Take LXR's.

## 5. Shared fixes missing on one side (read in the source, not run)
Roi 2026-12-29: not ported now. Both come together at the merge: keep the LXR mod-slot fix and the GEN macro matrix load.

| Fix | Has it | Missing on |
|---|---|---|
| A pad keeps its 12 mod slots on load (LXR 0l) | LXR | GEN: pitch2, follow, and drum-gen, gen-live, mut, merge, songmac, autotune |
| Macro matrix is loaded from the project (SONG 0n7). LXR saves it but has no code to load it | GEN | LXR |
| Macro matrix is written only on Save / Save As, not on Pack or Clean | GEN | LXR |
| A second INFO press closes the mod pop-up | LXR | GEN |
| ENV, LFO 1, velocity and key as sources for insert and LFO knobs, on sample pads (env2_dsp.c read_mod_src) | LXR | GEN; effect there not checked |
| Memory layout test with the slot table and the pinned DYN_END | GEN | LXR |
| Room in bank 1: insert tick moved to bank 2, about 980 B | LXR | GEN |
| Room in bank 1: piano strip and slice numbers moved, about 1,360 B | GEN | LXR |

**Projects across the two builds:** each build writes only what it knows. Loading a GEN project on LXR and saving it drops the GEN, MUT and Drum
data. Loading an LXR project on GEN and saving it drops the LXR sounds. Keep separate project folders.

## 6. Where it lives, and the test (Roi's OK 2026-12-29)
- Master: this folder (/mnt/project-files/registry/). Copies: `registry/` in BBox-lxr and BBox-seq-pg. BBox-seq-follow: its own thread adds it.
- `registry/line.txt` says which line a worktree is: LXR or GEN.
- `test_registry.py` sits in the worktree root and in the CORE list of check.sh. It runs the build's real registration code and fails on an id or
  hook that is not listed for that line, or that has another name or function.
- After a new claim: change the master, then copy ids.csv, hooks.csv and REGISTRY.md to every worktree.
- It does not cover SDRAM: test_layout.py does that on GEN, and its slot table still has to go to LXR.
- Run 2026-12-29 on the PC in BBox-lxr and BBox-seq-pg: both pass.
