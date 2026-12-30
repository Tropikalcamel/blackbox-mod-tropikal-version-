# TRACE-euclid.md: how Drum is wired in, so Euclid Pads can follow (2026-12-30)

Base 55d914e (GD 1a). Read-only trace of src/ and the stock image. Marks: **U** = tested on the unit (Roi, DRUM 0e / GD 1a, 2026-12-22);
**D** = read from disassembly only. Nothing here is new on the unit.

## 1. Mode list (P_MODE 0xb7)

| What | Address | Mark |
|---|---|---|
| Registration of 0xb7: `movs r2,#3` is the name count, names pointer is a literal at 0x0808D4B4 | 0x0808D358 / 0x0808D364 (bl 0x0808c0d8) | U (patched to 4 for Drum) |
| Names table: stock's PADS, KEYS, MIDI + our 4th "DRUM" (`drum_mode_names[4]`, seqmod.c) | 0x0808D4B4 (literal) | U |
| Set handler, case 0xb7: reads the cell's old mode at 0x0809FEBC (`bl 0x08093e9c`) then compares `old==0` with `new==0` (clz) at 0x0809FEC0..FECC; if they differ it clears every note of the cell | 0x0809FEBA | U |
| Hook there: `drum_mode_thunk` -> `drum_mode_set(store, 0xb7, value)`. Low word = old mode, high word = new mode with Drum turned into 0 (PADS) | 0x0809FEBC | U |
| Mode button / list in the roll header: `drum_mode_get` returns 3 when mode == 0 and P_DRUM is true | 0x0809986C (bl 0x08093e9c) | U |

So Drum is "PADS + flag": the stored mode stays 0 and **P_DRUM (0x17a, layer 0 store of pattern A)** carries it. PADS <-> Drum does not cross PADS, notes stay.
Stock opens such a file as a plain Pads sequence (the unknown attribute `drum` is ignored).

### Reusing P_DRUM for Euclid (1 = Drum, 2 = Euclid Pads): places that must change
Found by grep (P_DRUM, `.drum`, `->drum`):
1. `seqmod.c:266` registration `fw_register_num(table, P_DRUM, TYPE_INT, "drum", 0, 1, "drum")`: max 1. Must become 0..3 (else a loaded `drum="2"` is out of range and dropped). D.
2. `seqmod.c:481-489` `seqmod_msg`: `last[i].drum = value != 0`. Must be `== 1`, else an Euclid sequence is played by drum_tick. D.
3. `seqmod.c:451-456` `drum_mode_set`: `drum = value == MODE_DRUM` -> flag = (value==3 ? 1 : value==4 ? 2 : 0), high word still 0 for both. D.
4. `seqmod.c:460-463` `drum_mode_get`: `!mode && flag ? MODE_DRUM : mode` -> `!mode && flag ? 2 + flag : mode`. D.
5. `drumpage2.c:922` already tests `== 1`. OK. `drum.c:76` uses `last[].drum` (bool from 2.). OK.
6. Names: 4 -> 5 names (`movs r2,#4` -> `#5`, patch at 0x0808D358) and `MODE_EUCLID 4`. **Open:** whether the mode list widget (view + 0xe2d0) has room for a 5th row. Not traced; the emulator picture and the unit must show it. Report if it clips.
7. A 17th sequence: the refusal belongs in `drum_mode_set` (it can answer with the unchanged flag and not store). It needs the Euclid table's count, in bank 2: bank 1 may only call it through a b2_live wrapper like `seqmod_gen_load`. D.

No other reader of P_DRUM exists in src/ (genlive.c uses `drum_is`, i.e. `last[].drum`).

## 2. The page on the roll view, touch and knobs

- The roll's per-frame tick (`pianostrip2.c:150`) calls `drum_page_tick(mem, view)` first. It builds a stock widget child of the roll view once (`fw_widget` 0x080AEC08, vtable ours, `fw_add_child` 0x080AEC44 into the view's child list: the end, under stock's lists), hidden until wanted. `want` = shown sequence (view + 0xb494) is cell P_MODE == 0 && P_DRUM == 1 (cell via 0x08097ce8, param 0x08093e9c). U.
- Stock's header row (A-D, mode button, Event) stays; the page is 320 x 182 below it, drawn in the vtable's draw (fill 0x0808EA22, text 0x0808F23C / 0x0808EE54). U.
- Redraw only on a change (`sum`), overlay-only layer for the playhead (`W_DIRTY_OVER` 0x32 + GUI holder +0x39). U.
- Touch: the widget's own touch handler in its vtable (drumpage2.c, dp_vtable). Knobs: `gen_note_b2` (genpage2.c:1157) first asks `drum_page_knob(mem, view, msg)`; knob message {0x32, tag, 0, knob, counts}, 400 counts a detent (COUNTS). The knob routing sits in GEN's file (genpage2.c): **Euclid must hook the same line; that is a GEN file, so I will not edit it.** Options in 3.
- Values to the app: stock's set message 0x6e via `fw_app_post` (0x080B5758) to the app queue (APP + 0x30); notes via `fw_eng_add` 0x0804C798 / `fw_eng_del` 0x0804C7E8. U.

## 3. Where the Euclid page's knobs and tick get in without touching gen*.c

- Tick: `pianostrip2.c` (not a GEN file) calls `drum_page_tick` ; Euclid adds a second call next to it (own file `euclidpage2.c`). D.
- Knobs: `gen_note_b2` is in genpage2.c (GEN). Options: (A) a call from `pianostrip2.c`'s own message path if it sees knob messages before `gen_note_b2` (to be traced in the code, D); (B) one line in genpage2.c (a GEN edit: stop and report first, as the brief says); (C) call `euclid_page_knob` from inside `drum_page_knob` (drumpage2.c, a Drum file, not GEN). **C needs no GEN file** and is the plan, unless Roi objects.

## 4. Save and load (not written in this step)

- Settings: P_DRUM is a registered number setting in the layer-0 store (`fw_store_add`, seqmod.c:301), saved by stock's own save as attribute `drum`. U.
- Sidecar elements: `gen_save(mem, prn, seq)` is called from savexml.c:375 right after a cell's `</sequence>` (via `seqmod_gen_save`, bank 2 only if live); it opens `<gen .../>` with `fw_open_el`, attributes through `fw_print` / `fw_print_string`. `gen_load` runs after the cell loader returns (`seqmod_gen_load_thunk`, hook at 0x08096DB4, replacing `bl 0x08095BFC`), finds the child with `fw_first_child(element, "gen")` and reads attributes with `fw_find_attr` 0x0804A4C4 / `fw_parse_int` 0x0804A03C. U (GEN 1d/1g tested on the unit).
- For Euclid: a second element `<euc .../>` written the same way next to `<gen>`; a stock reader skips it. That means a second call in savexml.c and in the load thunk (bank 1 stand-ins), or one call that does both inside bank 2. **Not built now.**

## 5. SDRAM

- REPEAT block: `REPEAT_OFFSET` (dyn.h, 0x800 B). `struct rpt_state` is 0x15c B, free tail 0x6a4 = 1700 B. Table of 16 `euc_seq` + magic = 648 B; page state fits in the rest (about 1050 B). Layout test: `test_sdram_layout.py` TOP has `("repeat", ..., 0x800)`: add a TAIL entry `euclid` inside "repeat" and a `_Static_assert` in euclid.h's page header. DYN_END unchanged.
- `drum_block()` style pointer arithmetic from `seqmod_state_t *` gives the audio task its pointer (drum.h); Euclid does the same from REPEAT_OFFSET.

## 6. Open points to report

1. Mode list room for a 5th name (item 1.6).
2. Knob routing (section 3): option C chosen, needs Roi's nod only if it later turns out to touch GEN.
3. A black palette index in every theme: not traced yet (step 2).
4. `fw_register_num` max for P_DRUM (item 1.1).

## 7. The sequence mode list (header mode button): trace and change (2026-12-30)

Marks: **D** = disassembly only; **E** = run in the emulator (preview / test_euclidpage.py); nothing here is tested on the unit.

- The header's mode button posts a click that the roll view's handler turns into the list: it reads the names table (FUN_0808e278(param), count FUN_0808e2a4(param)) for param 0xb7 and calls `FUN_080bd398(menu = view + 0xe2d0, names, count)` at **0x080c0ca6** (the call site). Then it marks the current item (FUN_080bd74e) and shows the menu (FUN_080bd24c). D, E.
- The menu is stock's menu widget (constructor FUN_080bd2e4; the strip kit's boxes are the same class). Its own rect is the page, (0, 0, 320, 182) y up: it also catches a tap outside, which shuts it. Items are stock buttons 0xa0 apart from menu + 0x34 (+ 0x14 the id, + 0x34 the label object with its vtable 0x080f17a4, text at the label + 0x31). D, E.
- `FUN_080bd398` places the items: 160 wide, 31 high, 35 apart, from the top, x 78 (menu + 0x1000 + 0x2fc), height 0xb6 (+0x300), at most 7 rows (+0x308). Row height and width come from these fields and the rect; big text is stock's 12 x 16 (6 x 8 doubled). D, E.
- The pattern list A - D (menu at view + 0xcf20) is the same class, built once with the view, a different call; it is never run through 0x080c0ca6. A tap on a row, BACK and the knob are the menu's own (FUN_080bd25c): they index items by their position in the menu, not by rectangle, so moving the items does not change what a tap picks. D (the tap by coordinates is the GUI's hit test, not run in the emulator).
- One names table feeds the list and the button (the header refresh, 0x080996b0): the button reads EUCL. The list gives its own row text after the fill (modelist2.c), so the 5th row reads EUCLID PADS.
- Change (option A): the call at 0x080c0ca6 goes to `mode_list_populate` (seqmod.c, bank 1, 40 B): stock's fill, then, only when the names pointer is our table (`drum_mode_names`) and bank 2 is live, `mode_list_fit` (modelist2.c, bank 2): rows 128 x 26, 29 apart, centred across the screen and in the page under the header, room for six rows, labels EUCLID PADS etc., letters stock's 6 x 8 at 1x, framed (2 px border, 4 px gap, modelist2.c). With bank 2 off, stock's list is untouched. The pattern list and every other list are not reached.
- Vertical centre: the middle of the page under the header (y up 91), not of the 240 px screen: the menu's rect stops at 182, so a row above it would not take a tap, and five rows centred on 120 would reach 187.

## 8. The player (2026-12-30): what was read, what it needs

Marks as before: D = disassembly only, E = run in the emulator (test_euclid_live.py), none tested on the unit.

- **Does stock run the note player for a pattern with no events?** By reading, yes: the segment function FUN_0805d8c4 calls the note player (0x0805d9a4, bl 0x0805d1d8) after testing only `seq + 0x60 == 0`, `seq + 0x58 != 0` (not muted), `seq + 0x30 != 0` and `seq + 0x41 == 0`; none of these is an event count (the player walks the list itself). Our hook sits on the player's entry (0x0805D1D8), so it runs whenever the player would be called. **`seq + 0x30` is not identified** (read: a "running" flag): the unit must confirm that a Euclid sequence on an EMPTY pattern sounds. D.
- **Who calls drum_is / drum_skip:** genlive.c (gen_replace, gen_tick: wants "Drum or Euclid", yes), seqmod.c (drum_skip at the note-on skip and the note-off booking skip: Euclid skips every channel, Drum pads 1 .. 8), drum.c (drum_tick: its own `drum_mode()`: 1 = Drum, 2 = Euclid). drumpage2.c tests `P_DRUM == 1` itself. `last[].drum` is now the mode (0, 1, 2); `s->drum` (the quick flag) is any of them.
- **Stock pattern copy / clear, sequence copy / delete, and our entries:** the pattern copy (FUN_08099c3c, 0x08099c70 ..) copies a list of settings from the table at app + 0x8dd8, then 0x88 and 0xb7: not P_DRUM and not our table. So copying a Euclid sequence gives a plain Pads sequence (the flag is not copied, as for Drum), and copying a pattern does not copy its rings. A cell reset (seqmod_defaults) sets P_DRUM back to 0. Entries are not touched by any of these: an entry whose sequence is no longer in Euclid mode (flag != 2: left, copied over, cleared, deleted) is given back, one a frame by the page while it is up and all at once when a new entry finds the table full. Its rings are lost then. Pattern clear (notes) leaves the rings, they are not notes. D.
- **When a sequence leaves Euclid mode:** its entries stay in the table until that sweep; the player does not look at the flag of the entry, only the engine's mode of the sequence (`last[].drum == 2`), so it stops at once.
- **SDRAM:** the block is 900 B at REPEAT_OFFSET + 0x160 (of 1,696 free): the 16-entry table with its magic (648), the page (172), the pending Reset pulses (64) and requests (16). Nothing else moved; DYN_END is unchanged.
- **Reset:** the page asks (`want[entry]`) while the ticker runs, else sets k0 = 0; the player turns a request into `pend[entry]` = the first pulse at or after the next bar and sets k0 there. The pending value is in the block's own array, not in the 40 B entry.
