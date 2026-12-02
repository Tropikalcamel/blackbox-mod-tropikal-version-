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
- v1 sets up only the Mode Matrix, by running test_seqpage.py's setup. A new page needs its own setup block (the
  same pattern: build the page, then call `screen()` / `shot()`).
- It caught the hidden A - D button (section 1) before any install.

## 8. Checklist for a new page

1. **Memory.** A block in master.c's SDRAM (`X_OFFSET`, EXTRA_BYTES and its comment), plus the sizes the tests hold:
   test_prism.py (map and text), test_seqmod.py (offset, clear).
2. **Storage.** stock objects at multiples of 4 (`strip_btn`, `strip_menu` types); `_Static_assert` the offsets
   tests read; run `test_layout.py`.
3. **Ids.** Pick free ones and note them here. In use:
   - 0x7e0 / 0x7e1 pianofold;
   - 0x7e2 .. 0x7e8 pianostrip;
   - 0x7f0 .. 0x7f3 SEQS side menu;
   - 0x7f4 .. 0x7f9 Mode Matrix pattern button, items, menu;
   - 0x7e01 fxout tab.
4. **Draw order.** Anything that must show over stock's own parts: `strip_front`. Anything stock's panels and menus
   must cover: leave it at the tail.
5. **Every row's knob path.** Does 0x3c / 0x3d reach the right cell and param? A turn test per row kind.
6. **Redraw.** Does the page refill when the cells it shows change?
7. **Menus.** Pick on the item's release, hide the menu yourself, light the current item.
8. **Preview, then tests the fast way** (the touched suite first, then one full `check.sh`), then the unit.
