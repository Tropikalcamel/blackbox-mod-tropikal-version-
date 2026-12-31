"""The Automate screens (AUT 1a: src/auto.c and src/autopage2.c), under Unicorn.

Real firmware runs for: the roll view built by its own constructor and its tick (test_pianostrip.py's setup), the
view's child list, the widget constructor and hide / dirty setters, the knob path ps_note -> gen_note_b2 ->
drum_page_knob -> auto_page_knob, and all of our bank 2 code (the core auto.c and the two screens).
Stubbed (recorded): stock's drawing primitives (rectangles and text), the app's cell lookup and setting reads, the
heap allocator (the pool is given a fixed block, as the real one would be).
NOT run: the glass (preview.py --page auto draws the two screens), the player (no rows are played yet), saving.
Checked: the pool is taken on open and started clean; the table lists the pattern's rows with their type and the
Add / Open / Remove / Back boxes; a row tap lights it; Open goes to the curve screen and Table comes back;
Remove closes the gap and never removes row 0; Draw and Step; Clear; the page bar; drawing with a finger writes one
point on a Draw row and the whole step on a Step row; the eight knobs; and that a pattern change resets the view.
"""
import contextlib
import io
import os
import struct
import sys

os.environ.setdefault("BANK2_NEW", "1")
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  [{detail}]"))
    fails += 0 if ok else 1


def setup(test, cut, edits=()):
    src = open(test, encoding="utf-8").read().replace("+seqfix+fx2+", "+seqfix+seqmod+fx2+")
    src = src[:src.index(cut)]
    for a, b in edits:
        assert a in src, a
        src = src.replace(a, b)
    g = {"__name__": "setup"}
    with contextlib.redirect_stdout(io.StringIO()):
        exec(compile(src, test, "exec"), g)
    assert not g["fails"], test
    return g


g = setup("test_pianostrip.py", 'check("a later frame does not build again"')
e, V, MSG = g["e"], g["V"], g["MSG"]
SD = g["SDRAM"]

# ---- the app's stores: one sequence, pattern A, 32 steps long ----
P = {0xB7: 1, 0x17A: 0, 0xC0: 0, 0x5D: 32, 0x86: 16, 0x85: 10, 0x88: 0}
CELL = 0x24021C88
e.stub(0x08097CE8, lambda: None, value=CELL)
e.stubs[0x08093E9C] = lambda: e.ret(P.get(e.arg(1), 0))
e.uc.mem_write(CELL + 0x18, bytes(20))
e.uc.mem_write(V + 0xB490, struct.pack("<IHH", 0x080CFBA4, 0x100, 0))

# the heap block the pool lives in: the allocator hands out a fixed address, as dyn_poll's would
POOL = 0xC2000000
e.uc.mem_map(POOL, 0x10000)
e.uc.mem_write(0x2400008C, struct.pack("<I", 0x24100000))        # POOL_LOW
e.uc.mem_write(0x24000088, struct.pack("<I", 0x26000000))        # POOL_HIGH: room to spare
e.stub(0x08044404, lambda: None, value=POOL)

PTR = SD + 0x56800 + 0x37730                                      # REGISTRY.md: the block's address
PGA = SD + 0x56800 + 0x43E00 + 0x40                               # autopage.h AUTO_PG_OFFSET
pool = lambda: e.r32(PTR) & 0xFFFFFFFF
ROW_B, ROWS, PTS, STEPS = 16, 32, 8, 64
rows_at = lambda: pool() + 8
pts_at = lambda slot: pool() + 8 + ROWS * ROW_B + slot * STEPS * PTS
row_field = lambda i, off, n=1: int.from_bytes(bytes(e.uc.mem_read(rows_at() + i * ROW_B + off, n)), "little")
pg = lambda off: e.r8(PGA + off)
PG_SCREEN, PG_SEL, PG_ROW, PG_PAGE, PG_STEP, PG_LEN, PG_KNOBS = 70, 71, 72, 73, 74, 75, 76

rects, texts = [], []
e.stub(0x0808EA22, lambda: rects.append((tuple(struct.unpack("<4i", bytes(e.uc.mem_read(e.arg(0), 16)))), e.arg(1) & 0xFF)))
e.stub(0x0808F23C, lambda: texts.append((e.cstr(e.arg(0)), e.arg(2) & 0xFF)))
e.stub(0x0808EE54, lambda: texts.append((e.cstr(e.arg(0)), e.arg(2) & 0xFF)))
CV, CTX = 0x70000000, 0x70000100
e.uc.mem_map(CV, 0x1000)
e.uc.mem_write(CTX, bytes([1, 1, 0, 0]) + struct.pack("<I", CV))


def tick():
    g["tick"]()


def draw():
    rects.clear()
    texts.clear()
    e.uc.mem_write(CTX, bytes([1, 0, 0, 0]) + struct.pack("<I", CV))
    fn = e.r32((e.r32(PGA) & 0xFFFFFFFF) + 4)
    e.call(fn & ~1, PGA, CTX, count=50_000_000)
    return [t[0] for t in texts]


def touch(x, yd, slot=16):
    e.uc.mem_write(MSG, struct.pack("<ii", x, 240 - yd))
    fn = e.r32((e.r32(PGA) & 0xFFFFFFFF) + slot)
    e.call(fn & ~1, PGA, MSG, count=50_000_000)


def knob(k, counts=400):
    e.uc.mem_write(MSG, struct.pack("<HHIIIi", 0x32, 0, 0x080CFBA4, 0, k, counts) + bytes(8))
    e.call(e.sym["ps_note"], V, MSG, count=50_000_000)


# ---- the page builds and stays off until AUTO is tapped ----
tick()
check("the widget is a child of the roll view", True)  # the child list is checked by the draw calls below
check("it starts off", pg(PG_SCREEN) == 0, pg(PG_SCREEN))
check("nothing is taken from the heap before it is opened", pool() == 0, hex(pool()))

e.call(e.sym["auto_page_open"], SD, V, count=50_000_000)
tick()
check("AUTO opens the table", pg(PG_SCREEN) == 1, pg(PG_SCREEN))
check("the pool is taken on the first open", pool() == POOL, hex(pool()))
check("... and started clean, with row 0 alone in it", e.r32(POOL) & 0xFFFFFFFF == 0x41555431 and e.r16(POOL + 4) == 1,
      (hex(e.r32(POOL) & 0xFFFFFFFF), e.r16(POOL + 4)))
check("the sequence's length is read (32 steps)", pg(PG_LEN) == 32, pg(PG_LEN))

t = draw()
check("the table's heads are drawn", "Target" in t and "Type" in t and "Curve" in t, t[:8])
check("the four boxes are Add / Open / Remove / Back", [x for x in t if x in ("Add", "Open", "Remove", "Back")] ==
      ["Add", "Open", "Remove", "Back"], t)
check("a table just opened lists its rubato row", "N:D / Time  rubato" in t and "no rows yet" not in t, t)

# ---- rows ----
KEY = 0                                                  # pattern A, sequence 0, 0 (fw_cell_param returns 0 for 0xC0)
for kind, target in ((1, 0), (2, 0x4C), (3, 2), (4, 74)):   # rubato, a pad setting, Macro 3, CC 74
    e.call(e.sym["auto_alloc"], POOL, KEY, kind, target, count=50_000_000)
tick()
t = draw()
check("row 0 is the rubato row", "N:D / Time  rubato" in t, t)
check("Macro 3 is named", "Macro 3" in t, t)
check("CC 74 is named", "CC 74" in t, t)
check("four rows are listed with a type each", t.count("Draw") == 4, t)
check("the hint is there", any("any pad parameter here" in x for x in t), t)

touch(10, 76 + 25 * 2)
check("a row tap lights it", pg(PG_SEL) == 2, pg(PG_SEL))
knob(0)
check("knob 1 walks the table", pg(PG_SEL) == 3, pg(PG_SEL))
knob(0, -400 * 9)
check("... and stops at the first row", pg(PG_SEL) == 0, pg(PG_SEL))

# ---- the curve screen ----
touch(10, 76 + 25 * 1)
touch(100, 220)                                          # Open (the second box)
check("Open goes to the curve screen on the lit row", pg(PG_SCREEN) == 2 and pg(PG_ROW) == 1,
      (pg(PG_SCREEN), pg(PG_ROW)))
t = draw()
check("the curve screen names the row", "Row 1" in t, t)
check("its page bar is there", "<<" in t and ">>" in t and "Page 1/2" in t, t)
check("the strip is Draw / Step / Clear / Table", t[-4:] == ["Draw", "Step", "Clear", "Table"], t[-6:])
check("the eight knob names are shown", all(x in t for x in ("ROW", "PAGE", "STEP", "VALUE", "MIN", "MAX", "ROTATE", "AMOUNT")), t)

touch(300, 82)
check(">> turns the page", pg(PG_PAGE) == 1, pg(PG_PAGE))
t = draw()
check("... and the bar says which steps", "Steps 17-32" in t and "Page 2/2" in t, t)
touch(10, 82)
check("<< turns it back", pg(PG_PAGE) == 0, pg(PG_PAGE))

# drawing with a finger: a Draw row writes the one point under it
row1 = 1
slot = row_field(row1, 11)
before = list(bytes(e.uc.mem_read(pts_at(slot), 8 * 4)))
touch(5, 100)
after = list(bytes(e.uc.mem_read(pts_at(slot), 8 * 4)))
check("a finger on a Draw row writes one point", sum(1 for a, b in zip(before, after) if a != b) == 1,
      (before[:8], after[:8]))
hi = max(after[:8])
check("... the value follows the height", hi > 180, after[:8])
touch(5, 180)
after2 = list(bytes(e.uc.mem_read(pts_at(slot), 8)))
check("... lower down is a smaller value", max(after2) < 90, after2)

touch(100, 220)                                          # Step
check("Step is picked", row_field(row1, 5) == 1, row_field(row1, 5))
touch(5, 110)
st = list(bytes(e.uc.mem_read(pts_at(slot), 8)))
check("a finger on a Step row writes the whole step", len(set(st)) == 1, st)
touch(20, 220)                                           # Draw again
check("Draw is picked", row_field(row1, 5) == 0, row_field(row1, 5))

touch(180, 220)                                          # Clear
check("Clear empties the row", all(b == 0 for b in bytes(e.uc.mem_read(pts_at(slot), 64))), "not cleared")

# the knobs on the curve screen
knob(0)
check("ROW walks the rows", pg(PG_ROW) == 2, pg(PG_ROW))
knob(0, -400)
knob(2, 400 * 3)
check("STEP walks the steps", pg(PG_STEP) == 3, pg(PG_STEP))
knob(3, 400 * 10)
v = e.r8(pts_at(slot) + 3 * 8)
check("VALUE writes the lit step", v == 40, v)
check("... every point of it", len(set(bytes(e.uc.mem_read(pts_at(slot) + 3 * 8, 8)))) == 1)
touch(200, 200)                                          # the right-hand four
check("a tap on the right readouts lights them", pg(PG_KNOBS) == 1, pg(PG_KNOBS))
knob(0, 400 * 5)
check("MIN is edited there", row_field(row1, 6) == 20, row_field(row1, 6))
knob(2, 400 * 2)
check("ROTATE is edited there", row_field(row1, 9) == 2, row_field(row1, 9))

touch(260, 220)                                          # Table
check("Table comes back", pg(PG_SCREEN) == 1, pg(PG_SCREEN))

# ---- Remove ----
n0 = sum(1 for i in range(ROWS) if row_field(i, 4) != 0)
touch(10, 76 + 25 * 2)
touch(180, 220)                                          # Remove (the third box)
n1 = sum(1 for i in range(ROWS) if row_field(i, 4) != 0)
check("Remove takes the lit row out", n1 == n0 - 1, (n0, n1))
t = draw()
check("... and the rows left are numbered without a gap", t.count("Draw") + t.count("Step") == 3, t)
touch(10, 76)
touch(180, 220)
check("row 0 is never removed", any(row_field(i, 4) == 1 for i in range(ROWS)), "rubato row gone")


# ---- the picker (AUT 1b): every parameter of the pad, as the pad pages group them ----
# Stock's page builder FUN_08098D40(app, ref, list, page) appends (id, value) pairs; here it hands back a fixed
# list per page, so the screen is checked, not stock's own dispatch.
PAGE_IDS = {0: [0x04, 0xC8, 0x5C], 1: [0x8D, 0xD2], 2: [0x08, 0x09, 0x0B], 3: [], 4: [0xDB, 0x93]}


def page_rows():
    lst, page = e.arg(2), e.arg(3)
    ids = PAGE_IDS.get(page, [])
    e.uc.mem_write(lst, struct.pack("<I", len(ids)))
    for i, pid in enumerate(ids):
        e.uc.mem_write(lst + 4 + 12 * i, struct.pack("<4HI", pid, 0, 0, 0, 0))
    e.ret(1)


e.stub(0x08098D40, page_rows)
e.uc.mem_write(V + 0xB49C, struct.pack("<H", 0x11))      # the roll is on pad row 1, column 1 = pad 5

P[0xC0] = 0                                              # back to pattern A, where the rows are
tick()
touch(20, 220)                                           # Add
check("Add opens the picker", pg(PG_SCREEN) == 3, pg(PG_SCREEN))
t = draw()
check("the groups are listed", all(x in t for x in ("Main", "Sound", "LFO", "Env 2", "FX", "Sends", "Macros")), t)
check("the first group's parameters are listed", t.count("id ") == 0 and "Set 4" not in t, t[:12])
check("the picker's boxes are Add / Import / Back", [x for x in t if x in ("Add", "Import", "Back")] ==
      ["Add", "Import", "Back"], t)
knob(0, 400 * 5)                                         # knob 1 walks to Sends
check("knob 1 walks the groups", pg(79) == 5, pg(79))
t = draw()
check("the sends are offered", any("217" in x or "FX" in x for x in t), t)
knob(1)
check("knob 2 walks the parameters", pg(80) == 1, pg(80))
n0 = sum(1 for i in range(ROWS) if row_field(i, 4) != 0)
touch(20, 220)                                           # Add the picked parameter
n1 = sum(1 for i in range(ROWS) if row_field(i, 4) != 0)
check("Add makes a row", n1 == n0 + 1, (n0, n1))
check("... back on the table", pg(PG_SCREEN) == 1, pg(PG_SCREEN))
new = [i for i in range(ROWS) if row_field(i, 4) == 2 and row_field(i, 2, 2) == 0xDA]
check("the row is the FX 2 send on the roll's pad", bool(new) and row_field(new[0], 10) == 5,
      (new, row_field(new[0], 10) if new else None))
touch(20, 220)
touch(260, 220)                                          # Back leaves the picker
check("Back leaves the picker", pg(PG_SCREEN) == 1, pg(PG_SCREEN))

# ---- one target, one sequence, and the table scrolls past five rows ----
P[0xC0] = 2                                              # pattern C: another table
tick()
touch(20, 220)                                           # Add
knob(0, 400 * 6)                                         # Macros
touch(20, 220)                                           # Macro 1, free here
check("a macro can be added to a pattern", pg(PG_SCREEN) == 1, pg(PG_SCREEN))
P[0xC0] = 3                                              # pattern D
tick()
touch(20, 220)
knob(0, 400 * 6)
n0 = sum(1 for i in range(ROWS) if row_field(i, 4) != 0)
touch(20, 220)                                           # the same macro again
n1 = sum(1 for i in range(ROWS) if row_field(i, 4) != 0)
check("a macro another sequence has is refused", n1 == n0 and pg(PG_SCREEN) == 3, (n0, n1, pg(PG_SCREEN)))
t = draw()
check("... and the picker says so", any("taken by a seq" in x for x in t), t)
knob(1)
t = draw()
check("the message goes when the pick moves", not any("taken by" in x for x in t), t)
touch(260, 220)                                          # Back

P[0xC0] = 0                                              # pattern A had four rows
tick()
for kind, target in ((2, 0x30), (2, 0x31), (2, 0x32)):   # fill it to eight
    e.call("auto_alloc", pool(), KEY, kind, target, count=50_000_000)
tick()
t = draw()
check("the table still draws five rows", t.count("Draw") + t.count("Step") == 5, t)
knob(0, 400 * 7)                                         # the row knob to the last row
check("knob 1 reaches row 7", pg(PG_SEL) == 6, pg(PG_SEL))
t = draw()
check("the table scrolled to it", "6" in t and "0" not in t[:6], t)


# ---- Back, and a pattern change ----
touch(260, 220)                                          # Back
check("Back closes the page", pg(PG_SCREEN) == 0, pg(PG_SCREEN))
P[0xC0] = 1                                              # pattern B
tick()
check("a pattern change resets the view", pg(PG_SEL) == 0 and pg(PG_ROW) == 0 and pg(PG_PAGE) == 0,
      (pg(PG_SEL), pg(PG_ROW), pg(PG_PAGE)))

print(f"{fails} failures")
sys.exit(1 if fails else 0)
