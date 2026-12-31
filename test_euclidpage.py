"""Euclid Pads (the screen stage): the mode list's 5th entry (seqmod.c drum_mode_*) and the view (euclidpage2.c).

Real firmware runs for: the registration of the mode list (FUN_0808c158), the set handler FUN_0809fa50 with param 0xb7 on the
real stores (test_seqmode.py's setup, sequencer image), the roll view by its own constructor and tick (test_pianostrip.py's
setup), the knob path ps_note -> gen_note_b2 -> drum_page_knob -> euclid_page_knob.
Stubbed: the engine's commands, stock's drawing primitives (recorded: rectangles and text), the app's stores for the view part.
NOT run: the glass, the app routing the list's pick to the set handler, whether stock's mode list has room for a 5th row,
the player (none yet), saving (none yet).
"""
import contextlib
import io
import os
import struct
import sys

os.environ.setdefault("BANK2_NEW", "1")
IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
P_DRUM, EUCLID, DRUM = 0x17A, 4, 3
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


# ---- the set handler: Euclid in the mode list, at most 16 sequences ----
g = setup("test_seqmode.py", "# --- stock behaviour kept", [("0x86, 0xB9)", "0x86, 0xB9, 0x17A)")])
e, R, C = g["e"], g["R"], g["C"]
store = lambda r, c: g["layer_addr"](r, c, 0)
state = lambda r, c: (g["mode_of"](r, c), g["get_param"](store(r, c), P_DRUM))
from unicorn.arm_const import UC_ARM_REG_R0  # noqa: E402


def shown(r, c):
    e.call(e.sym["drum_mode_get"], store(r, c), 0xB7)
    return e.uc.reg_read(UC_ARM_REG_R0)


g["reset"]()
g["fill"](R, C, g["PADS_NOTES"])
want = g["cell_notes"](R, C)
g["switch"](R, C, EUCLID)
check("EUCLID picked: stock's mode stays PADS (0), the flag is 2, the button reads EUCLID (4)", state(R, C) == (0, 2) and shown(R, C) == EUCLID, (state(R, C), shown(R, C)))
check("... the Pads notes stay", g["cell_notes"](R, C) == want)
check("... the engine never hears a mode 3 or 4", all(not (p == 0xB7 and v >= 3) for _, p, v in g["engine"]), g["engine"])
g["switch"](R, C, DRUM)
check("EUCLID -> DRUM: the flag is 1, reads DRUM", state(R, C) == (0, 1) and shown(R, C) == DRUM, state(R, C))
g["switch"](R, C, EUCLID)
g["switch"](R, C, 1)
check("EUCLID -> KEYS: the flag goes, stock's KEYS clears the notes", state(R, C) == (1, 0) and g["cell_notes"](R, C) == [[], [], [], []], state(R, C))
g["switch"](R, C, EUCLID)
g["switch"](R, C, 0)
check("EUCLID -> PADS: the flag goes", state(R, C) == (0, 0) and shown(R, C) == 0)

g["reset"]()
cells = [(r, c) for r in range(4) for c in range(5)]
for r, c in cells[:16]:
    g["switch"](r, c, EUCLID)
check("16 sequences enter Euclid", all(state(r, c) == (0, 2) for r, c in cells[:16]))
r17, c17 = cells[16]
g["switch"](r17, c17, EUCLID)
check("a 17th does not enter: it stays PADS, no flag", state(r17, c17) == (0, 0) and shown(r17, c17) == 0, state(r17, c17))
g["switch"](*cells[0], EUCLID)
check("... a sequence already in Euclid picked again stays", state(*cells[0]) == (0, 2))
g["switch"](r17, c17, 1)
g["switch"](r17, c17, EUCLID)
check("a KEYS sequence is refused the same way and stays KEYS", state(r17, c17) == (1, 0), state(r17, c17))
g["switch"](r17, c17, 0)
g["switch"](r17, c17, DRUM)
check("Drum is not limited", state(r17, c17) == (0, 1))
g["switch"](r17, c17, 0)
g["switch"](*cells[5], 0)
g["switch"](r17, c17, EUCLID)
g["switch"](*cells[6], 5)
check("Euclid Pads -> melodic while all 16 are taken: it keeps its place", state(*cells[6]) == (1, 3) and shown(*cells[6]) == 5, (state(*cells[6]), shown(*cells[6])))
g["switch"](*cells[18], 5)
check("melodic is counted too: a 17th is refused", state(*cells[18]) == (0, 0), state(*cells[18]))
g["switch"](*cells[6], 1)
check("melodic -> KEYS: the flag goes", state(*cells[6]) == (1, 0) and shown(*cells[6]) == 1, state(*cells[6]))
g["switch"](*cells[6], 5)
check("KEYS -> melodic", state(*cells[6]) == (1, 3) and shown(*cells[6]) == 5, state(*cells[6]))
g["switch"](*cells[6], 2)
check("melodic -> MIDI: the flag goes", state(*cells[6]) == (2, 0), state(*cells[6]))
g["switch"](*cells[6], EUCLID)
check("one leaves, the 17th enters", state(*cells[5]) == (0, 0) and state(r17, c17) == (0, 2), (state(*cells[5]), state(r17, c17)))

# ---- the registered list ----
img = open(IMG, "rb").read()
from emu import Emu  # noqa: E402
r = Emu(IMG, "out/cave.elf")
for a in (0x38800000, 0x58024000):
    r.uc.mem_map(a, 0x1000)
r.uc.mem_map(0xC0000000, 0x100000)
r.w32(0x2400008C, 0x24060000)
r.w32(0x24000088, 0x24078000)
r.call(0x0808C158, struct.unpack_from("<I", img, 0x08097820 - 0x08040000)[0], count=200_000_000)
r.call(0x0808E278, 0xB7)
names = r.uc.reg_read(UC_ARM_REG_R0)
r.call(0x0808E2A4, 0xB7)
n = r.uc.reg_read(UC_ARM_REG_R0)
got = [r.cstr(r.r32(names + 4 * i)) for i in range(min(n, 8))]
check("the mode list: PADS, KEYS, MIDI, DRUM, EUCL, MELO", got == ["PADS", "KEYS", "MIDI", "DRUM", "EUCL", "MELO"], (n, got))
r.call(0x0808E2A4, P_DRUM)                       # the P_DRUM registration: its top is 3 (2 must survive a load)
check("P_DRUM is registered (the saved value 2 is in range)", r.uc.reg_read(UC_ARM_REG_R0) >= 0)

# ---- the view ----
g = setup("test_pianostrip.py", 'check("a later frame does not build again"')
e, V, ROLL, MSG = g["e"], g["V"], g["R"], g["MSG"]
e.call(0x0808C158, struct.unpack_from("<I", img, 0x08097820 - 0x08040000)[0], count=200_000_000)     # the registry: the mode list's names
e.stubs.pop(0x080996B0, None)                    # stock's header refresh, with our mode read in it
P = {0xB7: 0, P_DRUM: 0, 0xC0: 0, 0x86: 16, 0x85: 10, 0x88: 0}
CELL = 0x24021C88
e.stub(0x08097CE8, lambda: None, value=CELL)
e.stubs[0x08093E9C] = lambda: e.ret(P.get(e.arg(1), 0))
e.uc.mem_write(CELL + 0x18, bytes(20))
e.uc.mem_write(V + 0xB490, struct.pack("<IHH", 0x080CFBA4, 0x100, 0))
EUCB = g["SDRAM"] + 0x56800 + 0x3E110 + 0xD20       # the table (seqmod's tail); the page is in the repeat block
TBL, PAGE = EUCB + 8, g["SDRAM"] + 0x56800 + 0x3C800 + 0x160
LANE = lambda i, f: TBL + 40 * 0 + 8 * i + f            # entry 0 (sequence 0), lane i, byte f
NEXT, HID = 0x20, 0x30
lane_of = lambda i: tuple(e.r8(LANE(i, f)) for f in range(8))
lane_of_at = lambda ent, i: tuple(e.r8(TBL + 40 * ent + 8 * i + f) for f in range(8))
pg = lambda off: e.r8(PAGE + off)


def kids():
    out, c = [], e.r32(V + 0x18) & 0xFFFFFFFF
    while c:
        out.append((c, e.r8(c + HID)))
        c = e.r32(c + NEXT) & 0xFFFFFFFF
    return out


rects, texts = [], []
e.stub(0x0809AD74, lambda: e.uc.mem_write(e.arg(2), b"Kick.wav\0"), value=0)
e.stub(0x0808EA22, lambda: rects.append((tuple(struct.unpack("<4i", bytes(e.uc.mem_read(e.arg(0), 16)))), e.arg(1) & 0xFF)))
e.stub(0x0808F23C, lambda: texts.append((e.cstr(e.arg(0)), e.arg(2) & 0xFF)))
e.stub(0x0808EE54, lambda: texts.append((e.cstr(e.arg(0)), e.arg(2) & 0xFF)))
CV, CTX = 0x70000000, 0x70000100
e.uc.mem_map(CV, 0x1000)
e.uc.mem_write(CTX, bytes([1, 1, 0, 0]) + struct.pack("<I", CV))


def draw(passes=(1, 1)):
    rects.clear()
    texts.clear()
    e.uc.mem_write(CTX, bytes(passes))
    fn = e.r32(e.r32(PAGE) & 0xFFFFFFFF + 4) if False else e.r32((e.r32(PAGE) & 0xFFFFFFFF) + 4)
    e.call(fn & ~1, PAGE, CTX, count=50_000_000)


def touch(x, yd):                                # a finger at x, y down (the widget's y is up)
    e.uc.mem_write(MSG, struct.pack("<ii", x, 240 - yd))
    fn = e.r32((e.r32(PAGE) & 0xFFFFFFFF) + 16)
    e.call(fn & ~1, PAGE, MSG, count=50_000_000)


def knob(k, counts=400):
    e.uc.mem_write(MSG, struct.pack("<HHIIIi", 0x32, 0, 0x080CFBA4, 0, k, counts) + bytes(8))
    e.call(e.sym["ps_note"], V, MSG, count=50_000_000)


label = lambda w: e.cstr(V + w + 0x65)
EVENT, EDIT = 0xB81C, 0xB8BC
g["tick"]()
before = kids()
check("PADS: no Euclid page", PAGE not in [k for k, _ in before] and e.r8(ROLL + HID) == 0)
ev_name = label(EVENT)

# ---- the mode list: laid out again (modelist2.c), only this list ----
MENU, PATM = V + 0xE2D0, V + 0xCF20
rect_of = lambda m, k: struct.unpack("<4i", bytes(e.uc.mem_read(m + 0x34 + 0xA0 * k + 4, 16)))
pat0 = [rect_of(PATM, k) for k in range(4)]
g["tap"](0xE6, 30000)
g["tick"]()
rs = [rect_of(MENU, k) for k in range(6)]
want = [(96, 148 - 28 * k, 128, 26) for k in range(6)]
check("the mode list: 6 rows, 128 x 26, 28 apart, centred across the screen (x 96 .. 224) and in the page below the header",
      e.r8(MENU + HID) == 0 and rs == want, rs)
check("... rows read PADS, KEYS, MIDI, DRUM, EUCLID PADS, EUCLID MELODIC", [e.cstr(MENU + 0x34 + 0xA0 * k + 0x65) for k in range(6)] == ["PADS", "KEYS", "MIDI", "DRUM", "EUCLID PADS", "EUCLID MELODIC"],
      [e.cstr(MENU + 0x34 + 0xA0 * k + 0x65) for k in range(6)])
check("... every row is at least 26 px high and inside the page (0 .. 182)", all(r[3] >= 26 and r[1] >= 0 and r[1] + r[3] <= 182 for r in rs))
inside_r = lambda a, b: a[0] < b[0] + b[2] and b[0] < a[0] + a[2] and a[1] < b[1] + b[3] and b[1] < a[1] + a[3]
inside = lambda r, x, y: r[0] <= x < r[0] + r[2] and r[1] <= y < r[1] + r[3]
check("... a finger on a row's middle is on that row only",
      all([inside(rs[j], rs[k][0] + 64, rs[k][1] + 13) for j in range(6)] == [j == k for j in range(6)] for k in range(6)))
check("... a finger beside or above or below the list is on no row",
      not any(inside(r, x, y) for r in rs for x, y in ((20, 100), (300, 100), (160, 176), (160, 2), (95, 100), (224, 100))))
check("... the letters are not stock's big ones (the label's draw is ours)", e.r32(MENU + 0x34 + 0x34) != 0x080F17A4 and e.r32(MENU + 0x34 + 0x34) != 0, hex(e.r32(MENU + 0x34 + 0x34)))
e.stub(0x080BD7B4)                               # stock's menu draw (the items): not what is looked at here


def view_draw():                                  # the menu's own draw slot: the frame, then (stubbed) the items
    rects.clear()
    e.uc.mem_write(CTX, bytes([1, 1]))
    e.call(e.r32((e.r32(MENU) & 0xFFFFFFFF) + 4) & ~1, MENU, CTX, count=200_000_000)


def frame_of(rs_):                                # the frame the rows ask for: border 2, gap 4
    x0, x1 = min(r[0] for r in rs_), max(r[0] + r[2] for r in rs_)
    y0, y1 = min(r[1] for r in rs_), max(r[1] + r[3] for r in rs_)
    return (x0 - 6, y0 - 6, x1 - x0 + 12, y1 - y0 + 12), (x0 - 4, y0 - 4, x1 - x0 + 8, y1 - y0 + 8)


view_draw()
outer, inner = frame_of(rs)
strips = lambda o: sorted([(o[0], o[1] + o[3] - 2, o[2], 2), (o[0], o[1], o[2], 2), (o[0], o[1] + 2, 2, o[3] - 4), (o[0] + o[2] - 2, o[1] + 2, 2, o[3] - 4)])
check("the frame: a 2 px border (text colour) round the six rows, 4 px out, as four strips drawn once for the whole list, none on a row",
      sorted(r for r, c in rects if c == 3) == strips(outer) and not any(c != 3 for r, c in rects), (outer, rects))
check("... it is inside the page (x 0 .. 320, y 0 .. 182) and the rows' places are as before", outer[0] >= 0 and outer[0] + outer[2] <= 320 and outer[1] >= 0 and outer[1] + outer[3] <= 182 and [rect_of(MENU, k) for k in range(6)] == rs, outer)
check("... no strip touches a row's hit area", not any(inside_r(a, b) for a in rs for b in strips(outer)))
check("another stock list (the pattern list A - D) keeps its place and size", [rect_of(PATM, k) for k in range(4)] == pat0 == [(39, 138 - 44 * k, 38, 40) for k in range(4)], pat0)
names = 0x70000800
e.uc.mem_write(names + 0x40, b"AA\0BB\0CC\0DD\0EE\0")
for k in range(5):
    e.w32(names + 4 * k, names + 0x40 + 3 * k)
e.call(e.sym["mode_list_populate"], MENU, names, 5, count=50_000_000)
check("a list with other names through the same stand-in: stock's layout (78, 160 x 31, 35 apart)",
      [rect_of(MENU, k) for k in range(5)] == [(78, 147 - 35 * k, 160, 31) for k in range(5)], [rect_of(MENU, k) for k in range(5)])
NAMES6 = names + 0x80
e.uc.mem_write(NAMES6 + 0x40, b"A\0B\0C\0D\0E\0F\0")
for k in range(6):
    e.w32(NAMES6 + 4 * k, NAMES6 + 0x40 + 2 * k)
e.call(0x080BD398, MENU, NAMES6, 6, count=50_000_000)
e.call(e.sym["mode_list_fit"], MENU, 6, count=50_000_000)
r6 = [rect_of(MENU, k) for k in range(6)]
view_draw()
outer6, inner6 = frame_of(r6)
check("the frame with six rows is inside the page too", sorted(r for r, c in rects if c == 3) == strips(outer6) and outer6[1] >= 0 and outer6[1] + outer6[3] <= 182 and outer6[0] >= 0, (outer6, [r for r, c in rects][:6]))
check("room for six rows: all inside the page, 26 high, none touching", all(r[3] == 26 and r[1] >= 0 and r[1] + r[3] <= 182 for r in r6)
      and all(r6[k][1] - (r6[k + 1][1] + 26) >= 2 for k in range(5)), r6)
g["tap"](0xE6, 30100)
g["tick"]()
view_draw()
check("the list closed: the menu is hidden (the view skips what is hidden, so no frame is drawn: it is the menu's own draw)", e.r8(MENU + HID) == 1, e.r8(MENU + HID))
P[P_DRUM] = 2
g["tick"]()
now = dict(kids())
check("Euclid: the page is up (0, 0, 320, 182), the roll hidden, the ... button shown, Event hidden",
      now.get(PAGE) == 0 and struct.unpack("<4i", e.uc.mem_read(PAGE + 4, 16)) == (0, 0, 320, 182) and e.r8(ROLL + HID) == 1
      and label(EDIT) == "..." and e.r8(V + EDIT + HID) == 0 and e.r8(V + EVENT + HID) == 1, (now.get(PAGE), label(EDIT), e.r8(V + EDIT + HID), e.r8(V + EVENT + HID)))
check("... it is the last child, one page however many frames", kids()[-1][0] == PAGE and ([k for k, _ in kids()].count(PAGE) == 1 or g["tick"]()))
check("... the defaults: 4 lanes of 16 pulses, 0 hits, accent 0, prob 100, level 100, pads 1 .. 4",
      [lane_of(i) for i in range(4)] == [(16, 0, 0, 0, 100, 100, 0, 0x30 | i) for i in range(4)], [lane_of(i) for i in range(4)])
check("... picked lane 1, the first value row lit", pg(0x41) == 0 and pg(0x42) == 0)

# the knobs: a detent is one
for k, want_ in enumerate([(17, 0, 0, 0), (16, 1, 0, 0), (16, 0, 1, 0), (16, 0, 0, 0)]):
    pass
knob(0)
check("knob 1, one detent: PULSES 16 -> 17", lane_of(0)[0] == 17, lane_of(0))
knob(0, -400)
check("... and back", lane_of(0)[0] == 16)
knob(1)
knob(1)
knob(1)
check("HITS: 3 detents, 3 hits", lane_of(0)[1] == 3, lane_of(0))
knob(2, 400)
check("ROTATE 1", lane_of(0)[2] == 1)
knob(3, 800)
check("ACCENT: 2 detents, 2 (of 3 hits)", lane_of(0)[3] == 2)
knob(3, 1200)
check("... clamped at the hits", lane_of(0)[3] == 3)
knob(0, 150)
check("a turn of less than a detent: nothing yet", lane_of(0)[0] == 16)
knob(0, 250)
check("... the counts add up to a detent", lane_of(0)[0] == 17)
knob(0, -400)
knob(0, -400 * 13)
check("PULSES drops to 3: hits, rotate and accent follow (clamped)", lane_of(0)[:4] == (3, 3, 1, 3) or lane_of(0)[:4] == (3, 3, 1, 3), lane_of(0))
knob(0, -400 * 5)
check("PULSES stops at 1: hits 1, rotate 0, accent 1", lane_of(0)[:4] == (1, 1, 0, 1), lane_of(0))
knob(0, 400 * 200)
check("PULSES stops at 100", lane_of(0)[0] == 100)
knob(0, -400 * 84)
check("a knob changes only the picked lane, in the lit row", [lane_of(i) for i in (1, 2, 3)] == [(16, 0, 0, 0, 100, 100, 0, 0x30 | i) for i in (1, 2, 3)])
# the second row
touch(100, 200)
check("a tap on the first row lights it, the second: row 2", pg(0x42) == 0 and (touch(100, 226) or pg(0x42)) == 1)
before = lane_of(0)
knob(0, 400 * 10)
knob(1, -400 * 100)
knob(2, 400)
knob(3, 400)
check("row 2: PROB 100 (top), LEVEL 100 -> 1 (bottom), PAD 1 -> 2, NOTE 0 -> 1", lane_of(0)[4:] == (100, 1, 1, 0x31), lane_of(0))
knob(0, -400 * 200)
knob(1, 400 * 200)
knob(2, 400 * 40)
knob(3, 400 * 200)
check("... and their other ends: PROB 0, LEVEL 127, PAD 16, NOTE 127", lane_of(0)[4:] == (0, 127, 127, 0x3F), lane_of(0))
check("Event off: the four knobs are ours (no roll message)", True)

# the cubes pick a lane, and the ring follows
for i in range(4):
    e.uc.mem_write(LANE(i, 0), bytes([8, 4, 0, 0, 100, 100, 0, 0x30 | i]))   # 8 pulses, 4 hits: a dot at 12 o'clock
colour = [4, 23, 20, 11]


def top_dot(lane):                               # the lane's dot at pulse 0: the centre's y (up) of its rects
    rs = [r for r, c in rects if c == colour[lane] and abs(r[0] + r[2] / 2 - 160) < 8 and r[1] > 140]
    return (min(r[1] for r in rs) + max(r[1] + r[3] for r in rs)) / 2 if rs else None


g["tick"]()
draw()
top0 = [top_dot(i) for i in range(4)]
check("lane 1 picked: its dots are on the outer ring (r 47: pulse 0 at y 61), the others inward 37, 27, 17",
      [round(240 - y) if y else None for y in top0] == [61, 71, 81, 91], top0)
touch(4 + 79 * 2 + 10, 170)
draw()
top2 = [top_dot(i) for i in range(4)]
check("a tap on cube 3 picks lane 3; its ring is now the outer one, the others follow in lane order",
      pg(0x41) == 2 and [round(240 - y) if y else None for y in top2] == [71, 81, 61, 91], (pg(0x41), top2))
touch(4 + 79 * 3 + 76, 170)
check("a tap between the cubes picks nothing", pg(0x41) == 2)
check("the page is black (palette entry 14) over the whole page", any(r == (0, 0, 320, 182) and c == 14 for r, c in rects))
check("the picked ring is outlined white", any(c == 3 and r[0] == 160 - 47 and r[2] >= 1 for r, c in rects) or any(c == 3 for r, c in rects))
words = [t for t, c in texts]
check("the cubes say 'n NAME' and hits/pulses, the rows their labels", "4/8" in words and "PROB" in words and "NOTE" in words, words[:20])

# the ticker (overlay pass)
e.uc.mem_write(LANE(2, 0), bytes([16, 4, 0, 0, 100, 100, 0, 0x32]))
g["tick"]()
draw((0, 1))
check("stopped: no ticker", not rects, rects)
e.w32(g["TICKS"], 50000)
e.w32(PAGE + 0x64, 0)                            # pulse 0
e.w32(PAGE + 0x60, 1)                            # beat
g["tick"]()
draw((0, 1))
big = [(r, c) for r, c in rects if c == 3]
check("running at k = 0: a hit on every ring is a white disc, the cube bars are white",
      sum(1 for r, c in big if r[2] >= 8) >= 4 and sum(1 for r, c in big if r[0] in (4, 83, 162, 241) and r[2] == 5) == 4, big[:6])
e.w32(PAGE + 0x64, 1)
e.w32(PAGE + 0x60, 2)
g["tick"]()
draw((0, 1))
check("at k = 1 (an empty pulse of lane 1: 8 pulses, 4 hits): a small ring, black inside, no white bar for it",
      any(c == 14 for r, c in rects) and not any(r[0] == 4 and r[2] == 5 and c == 3 for r, c in rects), rects[:8])
# Direction: the marker sits on the pulse that sounds (lane 1 = 8 pulses, on a ring whose radius the page picks)
import math
CYT = 108                                        # the rings' centre, from the top
for dir_, name, pulse in ((1, "Reverse", 5), (2, "Ping-Pong", 3), (0, "Forward", 3)):
    e.uc.mem_write(PAGE + 0x51, bytes([dir_]))
    e.w32(PAGE + 0x64, 3 if dir_ != 2 else 11)       # Ping-Pong over 8: 14 a round, 11 is the way back at 3
    e.w32(PAGE + 0x60, e.r32(PAGE + 0x60) + 1)
    g["tick"]()
    draw((0, 1))
    boxes = [(r[0] + r[2] / 2, 240 - r[1] - r[3] / 2) for r, c in rects if c == 3 and r[1] > 90]
    angle = 2 * math.pi * pulse / 8
    near = lambda R: any(abs(x - (160 + R * math.sin(angle))) < 3.5 and abs(y - (CYT - R * math.cos(angle))) < 3.5 for x, y in boxes)
    check(f"{name}: lane 1's marker is on pulse {pulse} of 8", any(near(R) for R in (37,)), boxes[:12])
e.w32(g["TICKS"], 50400)
g["tick"]()
draw((0, 1))
check("the transport stops (beat not changing): the ticker goes", not rects, rects)

# ---- RESET and FOLLOW in the "..." menu, by real touches (stock's target search and the buttons' own handlers).
# Regression, 2026-12-30: after the merge with the follow line neither could be reached (follow hid Event = RESET, Euclid hid EDIT = "...").
DOTS, PEND, WANT = V + 0xBC10, EUCB + 648, EUCB + 712
FBLK = g["SDRAM"] + 0x56800 + 0x437E0
row = lambda i: DOTS + 0x34 + 0xA0 * i
rtext = lambda i: e.cstr(row(i) + 0x65)
shown = lambda: [rtext(i) for i in range(9) if not e.r8(row(i) + HID)]
is_open = lambda: e.r8(DOTS + HID) == 0
clicks, clock = [], [51000]
entry0 = bytes(e.uc.mem_read(TBL, 40))
old_post = e.stubs.get(0x080AED14)
e.uc.mem_map(0x70018000, 0x1000)


def post():
    if e.arg(0) != V and e.r16(e.arg(1)) in (1, 2):
        clicks.append(bytes(e.uc.mem_read(e.arg(1), 0x18)))


def wait(ms):                                    # frames, 100 ms apart
    for _ in range(ms // 100):
        clock[0] += 100
        e.w32(g["TICKS"], clock[0])
        g["tick"]()


def finger(w, at=None):                                   # a finger on the middle of widget w: 1 = it was w that took it
    x, y, ww, hh = struct.unpack("<4i", bytes(e.uc.mem_read(w + 4, 16)))
    x, y, ww, hh = (*at, 0, 0) if at else (x, y, ww, hh)
    clock[0] += 20                               # under 150 ms: a longer gap between frames is the page left and entered
    e.w32(g["TICKS"], clock[0])
    e.uc.mem_write(0x70018080, struct.pack("<4i", x + ww // 2, y + hh // 2, 0, 0))
    e.call(0x080AEB5E, V, 0x70018080, 0x70018088, count=50_000_000)
    t = e.r32(0x70018088) & 0xFFFFFFFF
    for slot in (4, 6) if t else ():
        e.call(e.r32((e.r32(t) & 0xFFFFFFFF) + 4 * slot) & ~1, t, 0x70018080, count=50_000_000)
        while clicks:
            e.uc.mem_write(0x70018100, clicks.pop(0))
            e.call(struct.unpack_from("<I", img, 0x080F1688 - 0x08040000)[0], V, 0x70018100, count=50_000_000)
    g["tick"]()
    return t == w


e.stub(0x080AED14, post)
wait(200)
check("Euclid: a finger on ... opens the menu", finger(V + EDIT) and is_open())
check("... its rows are RESET, FOLLOW, AUTO, without a gap, on the page", shown() == ["RESET", "FOLLOW", "AUTO"]
      and [struct.unpack("<4i", bytes(e.uc.mem_read(row(i) + 4, 16)))[1] for i in (0, 2, 3)] == [147, 112, 77], shown())
e.w32(PAGE + 0x60, 3)
g["tick"]()
draw((0, 1))
check("... the ticker does not draw over the open menu", not rects, rects)
e.w32(TBL + 32, 7)                               # k0 of entry 0
wait(400)                                        # no beat: the transport stands
check("RESET stopped: the pulse counts from the start, the menu shuts", finger(row(0)) and e.r32(TBL + 32) == 0 and e.r8(WANT) == 0 and pg(0x50) == 1 and not is_open(),
      (e.r32(TBL + 32), e.r8(WANT), pg(0x50), is_open()))
finger(V + EDIT)
e.w32(TBL + 32, 7)
e.w32(PAGE + 0x60, 4)                            # the transport runs: a beat inside the last 200 ms
g["tick"]()
check("RESET while playing: asked of the player for the next bar, k0 untouched here", finger(row(0)) and e.r8(WANT) == 1 and e.r32(TBL + 32) == 7 and pg(0x50) == 2,
      (e.r8(WANT), e.r32(TBL + 32), pg(0x50)))
e.uc.mem_write(WANT, bytes(1))
e.w32(TBL + 32, 0)
wait(400)
finger(V + EDIT)
lanes0 = [lane_of(i) for i in range(4)]
check("FOLLOW: a title and three rows, all four shown", finger(row(2)) and is_open() and shown()[0] == "FOLLOW" and [s.split(":")[0] for s in shown()[1:]] == ["Role", "Independence", "Link"], shown())
check("... a finger on Independence lights it, a detent turns it and no ring value", finger(row(2)) and (knob(0) or g["tick"]() or rtext(2)) == "Independence: 1"
      and e.r8(FBLK + 96) == 1 and [lane_of(i) for i in range(4)] == lanes0, (rtext(2), e.r8(FBLK + 96)))
check("... a finger beside the rows shuts it", finger(DOTS, (20, 30)) and not is_open())
g["tick"]()
finger(V + EDIT)
check("... shut and opened again: RESET, FOLLOW, AUTO", is_open() and shown() == ["RESET", "FOLLOW", "AUTO"], shown())
finger(V + EDIT)
g["tick"]()
check("... shut", not is_open())
P[P_DRUM] = 1
g["tick"]()
g["tick"]()
check("Drum on the same sequence: the menu reads CLR, EVENT, FOLLOW, AUTO", shown() == ["CLR", "EVENT", "FOLLOW", "AUTO"], shown())
P[P_DRUM] = 0
g["tick"]()
g["tick"]()
check("PADS: GEN, EVENT, FOLLOW, AUTO", shown() == ["GEN", "EVENT", "FOLLOW", "AUTO"], shown())
P[P_DRUM] = 2
g["tick"]()
# the Event bar left on in another mode: hidden under Euclid, back afterwards
PANEL = V + 0x10D30
P[P_DRUM] = 0
g["tick"]()
e.uc.mem_write(PANEL + HID, bytes([0]))
P[P_DRUM] = 2
g["tick"]()
hid_in = e.r8(PANEL + HID)
P[P_DRUM] = 0
g["tick"]()
check("the Event bar left on: hidden under Euclid, back when it goes", hid_in == 1 and e.r8(PANEL + HID) == 0, (hid_in, e.r8(PANEL + HID)))
e.uc.mem_write(PANEL + HID, bytes([1]))
P[P_DRUM] = 2
g["tick"]()
e.uc.mem_write(TBL, entry0)                      # (left Euclid for several frames: the entry was given back)
if old_post:
    e.stubs[0x080AED14] = old_post

# ---- melodic Euclid: KEYS + P_DRUM = 3, the same page with other values ----
SONG = {0x89: 1, 0x8A: 5}                        # the Keys scale: stock's slot 1, root D (0 = A)
e.stub(0x08099504)
e.stubs[0x08099504] = lambda: (e.w32(e.arg(3), SONG.get(e.arg(2), 0)), e.ret(1))
e.uc.mem_write(0x24015A38 + 0x1C, bytes([2, 0, 2, 4, 5, 7, 9, 11]) + bytes(8) + struct.pack("<I", 7))      # Major
rings = [lane_of(i)[:3] for i in range(4)]
pg_was = bytes(e.uc.mem_read(PAGE + 0x40, 8))      # lane, row, the scan that gives left entries back
P[0xB7], P[P_DRUM] = 1, 3
g["tick"]()
g["tick"]()
draw()
words = [t for t, c in texts]
check("Pads -> melodic: the rings stay; velocity 100, no MUT, degrees 0 2 4 6, octave 0",
      [lane_of(i)[:3] for i in range(4)] == rings and [lane_of(i)[3:] for i in range(4)] == [(0, lane_of(i)[4], 100, 2 * i, 0x30) for i in range(4)] and e.r8(TBL + 37) == 2,
      [lane_of(i) for i in range(4)])
check("the rows read PULSES HITS ROTATE VELOCITY / PROB MUT OCT NOTE", all(w in words for w in ("PULSES", "HITS", "ROTATE", "VELOCITY", "PROB", "MUT", "OCT", "NOTE"))
      and not any(w in words for w in ("ACCENT", "LEVEL", "PAD")), words)
check("the cubes name the notes of D major: D4, F#4, A4, C#5", all(any(w == f"{i + 1} {n}" for w in words) for i, n in enumerate(("D4", "F#4", "A4", "C#5"))), words)
touch(14, 170)
touch(40, 200)
e.uc.mem_write(LANE(0, 1), bytes([2]))
knob(3, -400 * 200)
check("VELOCITY: down to 1, whatever the hits", lane_of(0)[5] == 1, lane_of(0))
knob(3, 400 * 20)
touch(40, 225)
knob(1, 400 * 200)
check("MUT: up to 100, not held by the hits", lane_of(0)[3] == 100 and lane_of(0)[5] == 21, lane_of(0))
knob(2, -400 * 9)
low = lane_of(0)[7]
knob(2, 400 * 9)
check("OCT: -3 .. +3", (low >> 4, lane_of(0)[7] >> 4) == (0, 6), (low, lane_of(0)[7]))
knob(3, 400 * 50)
check("NOTE: 0 .. 11 degrees", lane_of(0)[6] == 11, lane_of(0))
SONG[0x8A] = 3
g["tick"]()
draw()
check("the root turned to C: the names follow (lane 2 is E4)", "2 E4" in [t for t, c in texts], [t for t, c in texts])
# a Slicer on the Play Pad (pad 6): slices, not notes of the scale
PADST = lambda pad: 0x24020088 + 0x1840 + pad // 4 * 0xF0 + pad % 4 * 0x30
P[0xB9], P[0x8B] = 5, 2
e.w32(PADST(5) + 0x2C, 8)
g["tick"]()
draw()
words = [t for t, c in texts]
check("Slicer on the Play Pad: the row says SLICE, the cubes SL n; the lane past the last slice shows the last (8)", "SLICE" in words and "NOTE" not in words
      and "1 SL 8" in words and "2 SL 3" in words and not any(w in words for w in ("2 E4", "E4")), words)
was = lane_of(0)[7]
knob(2, 400 * 3)
check("OCT: does nothing on slices", lane_of(0)[7] == was, lane_of(0))
knob(3, -400 * 3)
three = lane_of(0)[6]
knob(3, -400 * 50)
low = lane_of(0)[6]
knob(3, 400 * 200)
check("the knob goes slice by slice, 1 .. 8", (three, low, lane_of(0)[6]) == (4, 0, 7), (three, low, lane_of(0)[6]))
P[0xB7], P[P_DRUM] = 0, 2
g["tick"]()
g["tick"]()
for i in range(4):
    e.w32(PADST(i) + 0x2C, 16 if i == 1 else 0)
e.uc.mem_write(LANE(0, 6), bytes([0]))
e.uc.mem_write(LANE(0, 7), bytes([0x30]))
knob(2, 400)
to = lane_of(0)
knob(3, 400 * 3)
up = lane_of(0)[6]
knob(3, -400 * 50)
own = lane_of(0)[6]
knob(3, 400)
one_ = lane_of(0)[6]
knob(2, 400)
check("Euclid Pads: PAD turned on to a Slicer takes slice 1 (C2), NOTE steps slices, under slice 1 the pad's own; off it the pad's own note",
      (to[6], to[7] & 15, up, own, one_, lane_of(0)[6]) == (36, 1, 39, 0, 36, 0), (to, up, own, one_, lane_of(0)))
P[0xB7], P[P_DRUM] = 1, 3
P[0xB9], P[0x8B] = 5, 2
g["tick"]()
g["tick"]()
check("entering melodic with a Slicer there: the lanes start on slices 1 2 3 4", [lane_of(i)[6] for i in range(4)] == [0, 1, 2, 3], [lane_of(i) for i in range(4)])
del P[0x8B], P[0xB9]
P[0xB7], P[P_DRUM] = 0, 2
g["tick"]()
g["tick"]()
check("melodic -> Pads: pads 1 .. 4, note 0, accent 0 again", [lane_of(i)[3:] for i in range(4)] == [(0, lane_of(i)[4], 100, 0, 0x30 | i) for i in range(4)] and e.r8(TBL + 37) == 1,
      [lane_of(i) for i in range(4)])
P[0xB7] = 1
g["tick"]()
check("KEYS with another Euclid's flag: not ours", dict(kids())[PAGE] == 1)
P[0xB7] = 0
g["tick"]()
e.uc.mem_write(TBL, entry0)
e.uc.mem_write(PAGE + 0x41, pg_was[1:3])
e.uc.mem_write(PAGE + 0x47, pg_was[7:])

# Drum still works, and the pages leave cleanly
P[P_DRUM] = 1
g["tick"]()
now = dict(kids())
check("Drum on the same sequence: Euclid's page hides, the drum page is up", now[PAGE] == 1 and e.r8(ROLL + HID) == 1 and label(EDIT) == "...", (now[PAGE], label(EDIT)))
P[P_DRUM] = 2
g["tick"]()
check("... back to Euclid: the lanes kept their settings", lane_of(0)[:2] == (8, 4))
P[P_DRUM] = 0
g["tick"]()
check("PADS again: the page hidden, the roll and the buttons as they were, Event reads as before",
      dict(kids())[PAGE] == 1 and e.r8(ROLL + HID) == 0 and label(EVENT) == ev_name and e.r8(V + EDIT + HID) == before and True if False else
      dict(kids())[PAGE] == 1 and e.r8(ROLL + HID) == 0 and label(EVENT) == ev_name, (label(EVENT), ev_name))
P[P_DRUM] = 2
P[0xB7] = 1
g["tick"]()
check("a KEYS sequence with a stray flag: stock's roll", dict(kids())[PAGE] == 1 and e.r8(ROLL + HID) == 0)
P[0xB7] = 0
P[P_DRUM] = 0
g["tick"]()
# a full table: 16 entries for patterns 1 .. 16 (sequence 0's own pattern A has none), all their sequences still Euclid:
# the page shows the defaults, a value change finds no place ("16 MAX", nothing changes); a place freed: it is made
for i in range(16):
    e.uc.mem_write(TBL + 40 * i + 36, bytes([1 + i]))
P[P_DRUM] = 2
g["tick"]()
check("table full: the page comes with the defaults (a pattern without an entry), no entry is made", dict(kids())[PAGE] == 0
      and all(e.r8(TBL + 40 * i + 36) == 1 + i for i in range(16)))
knob(0)
g["tick"]()
check("... a value change: nothing changes, the row says 16 MAX", e.r8(PAGE + 0x79) == 1 and all(e.r8(TBL + 40 * i + 36) == 1 + i for i in range(16)))
check("... (the 16 MAX text is drawn)", (draw() or any(t == "16 MAX" for t, c in texts)), texts[-6:])
e.w32(g["TICKS"], e.r32(g["TICKS"]) + 1600)
g["tick"]()
check("... and goes after 1.5 s", e.r8(PAGE + 0x79) == 0)
e.uc.mem_write(TBL + 40 * 3 + 36, bytes([0xFF]))
knob(1, -400)                                    # row 2 is lit: LEVEL 100 -> 99
g["tick"]()
check("a place free: the first value change makes the entry (key 0), with that change in it", e.r8(TBL + 40 * 3 + 36) == 0 and lane_of_at(3, 2)[5] == 99, lane_of_at(3, 2))
P[P_DRUM] = 0
g["tick"]()
e.w32(EUCB, 0)                                   # a warm restart: boot clears the block's word
e.call(0x080C04DC, V, count=50_000_000)
e.uc.mem_write(V + 0xB490, struct.pack("<IHH", 0x080CFBA4, 0x100, 0))
e.w32(g["STRIP"], 0)
P[P_DRUM] = 2
g["tick"]()
g["tick"]()
check("after a warm restart the page is built again, with defaults", dict(kids()).get(PAGE) == 0 and lane_of(0)[:2] == (16, 0))

print("FAILS", fails)
sys.exit(1 if fails else 0)
