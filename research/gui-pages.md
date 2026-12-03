# Building a page on stock's GUI

What SEQ 0f .. 0k taught, written so the next page (KEYS, MIX, FX, Pads, Song) gets its knobs, menus and drawing right
the first time. Firmware 3.1.9. Addresses are stock's; the source files named hold the working code.

## 1. Widgets and the screen

- Screen 320 x 240, **y goes up**. The title bar is y 220 .. 240; a page is 320 x 220 under it.
- A widget: rect at + 4 (x, y, w, h as s16), id at + 0x14, parent at + 0x2c, hidden at + 0x30
  (FUN_080ae586: not drawn, takes no touch), dirty at + 0x31 / + 0x32.
- A widget's storage in our memory must sit at a multiple of 4: stock writes a rect with `strd`, which faults
  (UsageFault, CFSR 0x01000000) on an unaligned address. SEQ 0g boot-looped on this. `test_layout.py` checks
  every holder struct; keep `_Static_assert`s on the offsets the tests read.

### Draw order (the "where did my button go" rule)

- Children: parent + 0x18 head, + 0x1c tail; child + 0x20 next, + 0x24 prev.
- A container draws **tail first, head last** (FUN_080aeaf8), so the head is on top. A touch is tested head first
  (FUN_080aebaa).
- `add_child` (FUN_080aec44) appends at the tail: a widget added late is drawn **under** everything already there.
  On the Mode Matrix, stock's header background (colour 0) wiped the A - D button. Fix: `strip_front(view, w)`
  (to_front, FUN_080aec90) once it is built.
- The bottom strips go at the tail on purpose, so their menus and stock's panels draw over them (pianostrip.c).

## 2. How a message travels

- A button (FUN_080a3d34): press posts type 1, release type 2, its id at msg + 0xc (`msg[6]` as u16 words), to the
  parent's handler.
- Posting up (FUN_080aed14): calls the parent's vtable + 0x30 handler. **If it returns nonzero, the message goes on
  to the grandparent**, and so on. Return 0 when the page has handled a message.
- Hardware keys reach the app as 0xf9, index at msg + 0xc (table 0x080a3244).
- The app task and the GUI task are different tasks: pass state between them in a byte (seqpage.c's `want`), not by
  calling across.

## 3. Knobs on a list page (the knob 3 lesson)

Stock's settings list (the view at GUI + 0x2a040, ctor FUN_080a797c, vtable 0x080f0084) and the pads' list
pages share this.

1. A knob turn arrives as note 0x32 (vtable slot 13, FUN_080a789c): knob index s16 at + 0xc.
   **Knobs 0 and 2 (top) scroll; knobs 1 and 3 (bottom) change the selected row's value.**
2. The value change: FUN_080b9a3c -> FUN_080b0d54(control, delta). The row's control posts up:
   - **0x3c** for list rows (types 4, 5, 6), **0x3d** for number rows (type 1);
   - value at + 0xc, the row control's id (= its param) at + 0x10.
3. The view's handler (0x080a77be) turns that into **0x6e** and posts it to the app:
   `{u16 0x6e, -, tag 0x080cfba4 @ + 4, u16 cell @ + 8, -, param @ + 0xc, value @ + 0x10, 0 @ + 0x14}`.
   **The cell is always the view's own (view + 0x38).**

**The trap.** A row that stands for another cell, or whose id is only a display id, sends its turn to the wrong
place. The value is never stored, the next redraw shows the old value, and the knob looks dead. Follow's rows
("Seq 1:" .. "Seq 16:", ids 0x14e ..) did this on 0h .. 0j. Two wrong guesses came first: a lost knob message, then
the redraw. The cause was step 3.

**The rule.** For every row whose id is not a real param of view + 0x38's cell:
- catch 0x3c / 0x3d in the view's handler (wrap its vtable slot);
- post 0x6e yourself with the right cell and real param (seqpage.c `role_row` + `post_edit`);
- return 0.

Rows that are stock's own params of the view's cell pass through untouched.

**The redraw.** Stock refills the rows on 0x66 only when msg + 8 == view + 0x38. A page that shows other cells'
values must refill on those too (seqpage.c refills on any sequence cell, `fw_list_fill`).

**Not the same path:** the view's 0x56 is an edit coming from elsewhere (cell + 8, param + 0xc, value + 0x10, 0 at
+ 0x14). Rewrite it the same way, but it is not what a knob sends.

**Test it.** `test_seqpage.py`'s `turn(param, value, kind)` feeds 0x3c / 0x3d to the real view and unpacks the 0x6e
the app gets (`"<HxxIHxxiii"`). Give every kind of row a turn check, stock's rows included (they must stay
stock's).

## 4. Stock's pop-up menu

FUN_080bd2e4, 0x1310 bytes, handler 0x080bd25c. The piano roll's A - D and the Mode Matrix's A - D are both this.

| what | where |
|---|---|
| items | + 0x34 + i * 0xa0 (each a stock button) |
| rows, column width | + 0x1308, + 0x130c |
| the menu's own id | + 0x14 (give it one apart from its items') |
| current item | + 0x12f8 (a press unpresses it) |

- Add-item (FUN_080bd5b8) sets + 0x1304 = 1. Because of that, **an item's release is not handled by the menu**: the
  handler returns 1 and the release (type 2, item id at msg + 0xc) bubbles to the menu's parent.
- The menu posts no 0x3c and **does not hide itself**. The page picks on the release and hides the menu
  (pianostrip.c `close_menus`, seqpage.c `pick`).
- To show the current choice lit when it opens: `strip_box_current(box, n, k)` (presses item k, sets + 0x12f8).
- strip.h: `strip_box` (a centred pop-up), `strip_box_at` (any rect and column width), `strip_box_show`,
  `strip_box_open`.

## 5. The title bar

- root + 0x3c (ctor FUN_080ab614, update FUN_080ab78c every frame).
- Beat label at + 0x34 {10, 222, 100, 20}; title label at + 0x13c {140, 222, 140, 20}.
- A label (draw FUN_080c3d2c): text + 0x31, align + 0x51 (1 left, 2 centred, 3 right), colour + 0x53, + 0x54 == 0x10
  for 2x text.
- The title text is copied in every frame from the page's info (FUN_0809bbf8, bl @0x080ab7b2). Stock's titles are
  left-aligned and only look centred because they are short.
- For a long title, move and centre the label while the page is up, and put it back after (seqpage.c, "Mode Matrix").

## 6. Text

- The font record is RAM at 0x240000d0: {table 0x080ecdc4, w 6, h 8}, filled by the boot's data copy (0x080f1d80 ->
  0x24000000, 0xf8 bytes, palette first).
- Big text is drawn 2 x 2 (12 x 16 a character, FUN_0808ed4c); small text 1 x (FUN_0808f23c). Width = strlen x w x 2
  (FUN_0808ed28): a full-width big line holds 26 characters, a 62 px column button 5.
- The glyph code is generic (any width up to 24, any height, 1 bit, monospace), so a different font would be a data
  swap. Fonts are on hold for a later phase (host/fonts has original 5 x 8 designs; preview.py `--compare-fonts`).

## 7. See it before the unit: preview.py

`python3 preview.py ["Blue LCD"]` runs stock's own draw code in the emulator and writes `preview/matrix-*.png` at
2x size. Blue LCD is the theme on the user's unit.

- The page is drawn through its vtable slot 1 (+ 4) into a canvas {buf, u16 w, u16 h, u8 format 5, u8 rot 1}.
- Rect fills (DMA2D, 0x08041c68) are done in Python.
- Colour 0 is see-through: it shows palette 2.
- The parameter registry is built as at boot (FUN_0808c158), so rows are stock's real rows.
- Each page reuses its test's own setup, run up to a marker line (`setup(test, cut)`): the Mode Matrix from
  test_seqpage.py, the Keys screen (`--page keys`) from test_keystrip.py. A new page adds its marker and its shots.
- It caught the hidden A - D button (section 1) before any install.

## 8. A page in bank 2 (the Keys strip, SEQ 0l)

Bank 1 (the cave) had under 1.5 KB left after 0k, so new pages go in bank 2, as keystrip2.c does:

- **Bank 2 calls only the firmware.** strip2.c compiles the strip kit again under `strip2_` names (define
  `STRIP_B2` before strip.h), and build.sh hashes strip.c, strip.h and keystrip.h into the bank 2 id.
- **Bank 1 keeps small stand-ins** (keystrip.c) that the vtable words point at. Each one:
  - does stock's work;
  - calls bank 2 only while `b2_live()` and master.c's block are there;
  - hands bank 2 the block by pointer.
- **Anything bank 2 needs from the cave goes through the block.** keystrip.c writes chord.c's shape into the block
  on every call, and a chord bank 2 picks comes back the same way.
- **No zeroed arrays in bank 2.** `uint16_t m[12] = {type}` compiles to a `memset` call, which is in the cave.
  `test_bank2.py` caught it ("no branch in bank 2 lands in the cave"). Fill message buffers word by word.
- **Re-patch both images after a rebuild.** A stale plain image fails test_image, test_bank2 and test_prism
  together, because bank 2 no longer pairs with it.

The Keys view, for the next change there:
- ctor FUN_080ae1a0 at GUI + 0x6ebe8; vtable 0x080f0978 (tick slot 0, messages slot 12 FUN_080adaac,
  notifications slot 13 FUN_080adf4c); refresh FUN_080ad978.
- Two key grids, + 0x34 (keys) and + 0xe30 (a slicer's slices). Each lays its keys out from its own rect with
  FUN_080ad03e (base note at + 0xc64), so giving a grid a smaller rect and laying it out again makes room.
- The header row is at + 0x1c34; the pad's cell (0x100 | row << 4 | col) is at + 0x1c30.
- Knobs (0x32): if + 0x4148 is 0 they go to the scale list at + 0x4118; otherwise all four turn the root stepper
  (+ 0x2068). chord.c takes encoder 2.
- This view's keyboard is the grid in scale (rows of octaves, a label on each root; Chromatic shows black and white).
- **The first Keys page is the piano, a view of its own** (KEYS again: the grid view above): GUI + 0x57780, ctor
  FUN_080af910, vtable 0x080f0c48 (tick slot 0 is stock's generic 0x080aeb44, messages 0x080afae0, notifications 0x080afd8c). Header << < > >> and
  the same pad icon; pad cell at + 0x38, pad overlay + 0xce0, SEQ mode at + 0x1884. Its keyboard (+ 0x3b4, vtable
  0x080f0c08) is child widgets laid out by FUN_080af610 on every scroll, **182 tall whatever its rect** (white the
  whole height, black the top 91 from its rect's y), so keystrip2.c fits each key above the strip every frame.
  One strip serves both views: it moves to the view that ticks (stock's remove child FUN_080aec62, then add child).
  I missed this page in 0l's first pass (2026-12-03) by trusting a spike of one view: check every view a key cycles.
- **The pad overlay, Blackbox 3's Keys page** (the "Guide to New Features": Keys screen and MIDI sequences):
  - the grid icon top left (+ 0x1fb0, a toggle, id 0x119) opens it: + 0x2080 (vtable 0x080f09b8) over the whole
    page {0, 0, 320, 182}, pads 1 .. 16 and a SEQ button (id 0x104) at the bottom left, over our strip;
  - SEQ flips + 0x4554 (saved as setting 0x1e5, posted as 0x6e): Keys plays the selected sequence's MIDI out. The
    icon is then hidden and a SEQ button (+ 0x2c24, id 0x103) opens the overlay instead;
  - the root list (+ 0x2d64, id 0x142) and scale list (+ 0x4118, id 0x143) are stock's other pop-ups there.
  keystrip2.c closes its box when any of the three is up (`stock_popup`), since the box is at the front.

## 8b. The parameter strip (the user's menu system, SEQ 0l's arp strip; for Pads next)

The user asked (2026-12-03) for one menu system to reuse on Keys and Pads:
- a strip of parameter buttons along the bottom (Keys' arp: ARP | GTE | OCT | SPD, shown while ARP is held);
- **a choice among names is a vertical list**: stock's pop-up menu centred over the page like the piano roll's Fold,
  the one in use lit, **knob 4** moves through it (taken as it turns), a tap picks and shuts it (the arp types);
- **a number is one box alone in the middle** (a stock button, pressed look), **knob 3** turns it: GTE 0 .. 127
  (100 counts a step), OCT 0 .. 3, SPD the sequencer's own Step Len values (stock's names at 0x080eca30, 8 bars ..
  1/64, the beats as floats at 0x080eca6c; 1/16 is index 10). No list for numbers: it wastes the page;
- a parameter button tapped opens its list or number (again: shuts it); BACK shuts it, then leaves the strip;
- a second set of parameters can sit on a front key: Keys' **INFO strip** (Ratch | Chance | - | -, numbers only, the
  first one up as it opens; INFO again or BACK leaves it). The app's key handler FUN_080a2e60 gets the front keys as
  msg[0]: **7 = INFO** (stock posts 0x54, then a per-screen switch on app + 0x8ca4: the Mixer's 0x2e / 0x2f case is
  the manual's "INFO enters Mute mode"), 0x0c = BACK, 8, 0xf4 .. 0xf9 (0xf9 the screen keys, index at + 0xc).
  pianostrip.c's ps_key wraps it; keystrip.c's ks_key takes BACK / INFO while the Keys page had a frame in the last
  150 ms (stock's INFO on Keys, a switch between its two views, is given up). In the emulator a frame must run before
  the key, or the hook rightly hands it to stock.

Knob names: stock's index is 0 top-left, 1 bottom-left, 2 top-right, 3 bottom-right. The user's **knob 3 is the
bottom-right one** (the knob that picks on Follow and in the piano roll's menus; the 0j title showed it as " k3"), and
knob 4 the top-right one, which scrolls stock's lists (keystrip2.c KNOB_NUMBER 3, KNOB_LIST 2). 0l's first build had
them the other way round (knob 3 = index 2). On the Keys grid page knob 3 also turns the scale: it posts what stock's scale list posts (0x6e, cell
0x233, param 0x89) and the page refreshes when the app answers. In the emulator the app is not running and every
setting reads 0: preview.py stands in for it (keeps what is posted, answers param get FUN_08099504 with it).
The scale names come from stock's scale table, built by FUN_0806e9dc (24 entries of 0x1c at 0x24015a38, the short
name at + 0x14); the tests and preview call it, or the scale button shows blank.

**Scales (SEQ 0l):** the table's slot 23 was free. keystrip.c's scales_init takes FUN_0806e9dc's place in the startup
table (0x080cab64), calls it, then fills slot 23 = **USER** (id 0x18, Major's notes until Settings edits them) and
renames slot 6 (Raga Bhairav, 0 1 4 5 7 8 11) **Hijaz Kar** (short HJKR, the same notes). The Scale setting is param
0x89, a type-5 list in the RAM param table (entry + 8 names, + 0xc count), registered at 0x0808cebc: seqmod.py makes
its count 24 (`movs r3, #0x18` at 0x0808ceb4) and points its names at keystrip.c's scale_names (literal 0x0808d080).
More than 24 scales need the table moved and its users redirected (0x0806e910 / 0x0806e95c / 0x0806ecf4, their loops
`cmp #0x18`; 0x080adaa4 / 0x080adaa8 in the Keys view).

**Chord mode (Chords tapped):** each grid square (cell vtable 0x080f0908, slot 1 = FUN_080ad708, patched to
keystrip.c's kc_draw) shows the chord built on its degree of the scale: rows bottom to top = triad, its parallel
(major <-> minor), the 7th, the 7th voiced; the bottom row also the Roman numeral (7-note scales), the top row the
voicing tag. Names are spelled from the intervals (keystrip2.c suffix: m, 7 / M7 / 6, s2 / s4, b5 / #5; E(b5), not
Eb5), a 7th past 6 letters falls back to its triad's name. Big text (FUN_0808ee54) when it fits, else small
(FUN_0808f23c, which clips to the rect's w, h: pass all four). Knob 1 = inversion, knob 2 = row 4's voicing, each shown
1.5 s in the middle box. The squares do not play their chords yet.

## 9. Checklist for a new page

1. **Bank.** Bank 1 is nearly full: new pages go in bank 2 behind bank-1 stand-ins (section 8).
2. **Memory.** A block in master.c's SDRAM (`X_OFFSET`, EXTRA_BYTES and its comment), plus the sizes the tests hold:
   test_prism.py (map and text), test_seqmod.py (offset, clear).
3. **Storage.** stock objects at multiples of 4 (`strip_btn`, `strip_menu` types); `_Static_assert` the offsets
   tests read; run `test_layout.py`.
4. **Ids.** Pick free ones and note them here. In use:
   - 0x7e0 / 0x7e1 pianofold;
   - 0x7e2 .. 0x7e8 pianostrip;
   - 0x7f0 .. 0x7f3 SEQS side menu;
   - 0x7f4 .. 0x7f9 Mode Matrix pattern button, items, menu;
   - 0x7fa .. 0x803 Keys strip: buttons, box rows, box, number box (SEQ 0l);
   - 0x7e01 fxout tab.
5. **Draw order.** Anything that must show over stock's own parts: `strip_front`. Anything stock's panels and menus
   must cover: leave it at the tail.
6. **Every row's knob path.** Does 0x3c / 0x3d reach the right cell and param? A turn test per row kind.
7. **Redraw.** Does the page refill when the cells it shows change?
8. **Menus.** Pick on the item's release, hide the menu yourself, light the current item.
9. **Preview, then tests the fast way** (the touched suite first, then one full `check.sh`), then the unit.
