"""The SEQS page (src/seqpage.c, SEQ 0g .. 0k) under Unicorn: the third side menu and the Mode Matrix.

Real firmware runs for: the SEQS page built by its own constructor (FUN_080b4f34: tiles, both side panels, the knob
counter), stock's button constructor, style, label and hide functions, the knob counter's range and step
(FUN_080b0984, FUN_080b0b74), the page's tick, notification handler (the knob: msg 0x32) and message handler (stock's
for anything not ours), all through the patched vtable words.
Stubbed (recorded): the app -> engine send FUN_0804c59c (what each hold sends), messages up (FUN_080aed14),
set_screen, the settings list's own cell / rows / message / title functions, stock's setting read (the roles).
The matrix's tabs (SEQ 0j) run on stock's real settings list, built by its own constructor (FUN_080a797c): its cell
function, tab bar (FUN_080a7330 -> FUN_080996b0 through sp_tabs), row fill (FUN_080a729c), notification and message
handlers (stub: the row add, to record the rows). SEQ 0k: the header's pattern button and drop-down (our buttons
in the real view), the per-pattern rows, the redraw for any sequence's change, the title bar's labels built by its
own constructor (FUN_080ab614) and centred.
NOT run: the glass (how the column and the list look; the labels' layout is checked), the engine (test_seqmod.py runs P_HOLD there), the app's set
handler storing a role (seqmod_ui_set's layer, the matrix's pattern: test_seqmod.py), the list scrolling 16 rows,
touches (which widget a tap reaches: the drop-down is the view's front child, as stock's menus are).
"""
import struct
import sys

sys.path.insert(0, "patches")

from unicorn.arm_const import UC_ARM_REG_R0

from emu import Emu

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


P = 0x24030000                                        # the page (0x4300 bytes and some)
HEAP, HEAP_END, MSG, DC = 0x24060000, 0x24078000, 0x24079000, 0x2407A200
SDRAM, PRISM, KEY = 0xC0000000, 0x56800, 0x5052534D
SP = SDRAM + PRISM + 0x42110
TICKS = 0x2401F1A4
APP = 0x24020088
GUI, VIEW = 0x24100000, 0x24100000 + 0x2A040
ID = 0x7F0                                            # All, x2, Half, Rand
P_HOLD, P_ROLE = 0x165, 0x163
P_MSEQ, P_MPAT, P_CIRCLE = 0x181, 0x182, 0x183         # SEQ 0i: the master and the circle, Seq 1's
GUIDE, CALL, ANCHOR = 0x15B, 0x15F, 0x160              # GEN Follow: Main reuses the last three role-row ids (Guide, Call+Answer, Anchor)
MAIN_IDS = [GUIDE, P_MSEQ, P_MPAT, P_CIRCLE, CALL, ANCHOR]     # Main's rows, in order
PAT_AT, BTN_AT, BOX_AT = 5821, 756, 936              # SEQ 0k: the matrix's pattern, its pattern button and pop-up
PAT_ID, PICK_ID, BOX_ID = 0x7F4, 0x7F5, 0x7F9         # the button, its items A .. D, the pop-up (stock's menu)
ROWS = [0x14E, 0x14F, 0x150, 0x151, 0x152, 0x153, 0x154, 0x155, 0x156, 0x157, 0x158, 0x159, 0x15A, 0x15B, 0x15F, 0x160]

e = Emu(IMG, "out/cave.elf")
for a in (0x38800000, 0x58024000):
    e.uc.mem_map(a, 0x1000)
e.uc.mem_map(SDRAM, 0xB0000)
e.uc.mem_map(GUI, 0x40000)
img = open(IMG, "rb").read()
word = lambda a: struct.unpack_from("<I", img, a - 0x08040000)[0]
rect = lambda a: struct.unpack("<4i", e.uc.mem_read(a + 4, 16))
hidden = lambda a: e.r8(a + 0x30) == 1

sent, posted, screens, cells, rows, listmsgs = [], [], [], [], [], []
e.stub(0x0804C59C, lambda: sent.append((e.arg(1), e.arg(2), e.arg(3))))
e.stub(0x080AED14, lambda: posted.append(bytes(e.uc.mem_read(e.arg(1), 0x18))))
e.stub(0x0809EAEC, lambda: screens.append(e.arg(1)))
for a in (0x0806381C, 0x08063814, 0x08097D48, 0x0808EA22, 0x0808E994, 0x0808EA7E, 0x0808F23C, 0x080AEAF8,
          0x080B55F4):                                  # stock's page tick: it reads the app's player state
    e.stub(a, value=0)

e.uc.mem_write(P, bytes(0x5000))
e.w32(0x2400008C, HEAP)
e.w32(0x24000088, HEAP_END)
e.call(0x080B4F34, P, count=50_000_000)
check("vtable words: tick, message handler, notifications are ours",
      (word(0x080F0E90), word(0x080F0EC0), word(0x080F0EC4))
      == (e.sym["sp_tick"] | 1, e.sym["sp_msg"] | 1, e.sym["sp_note"] | 1))
TICK, PMSG, NOTE = word(0x080F0E90), word(0x080F0EC0), word(0x080F0EC4)


def tick(t):
    e.w32(TICKS, t)
    e.uc.mem_write(DC, bytes(8))
    e.call(TICK, P, DC, count=5_000_000)


def knob(detents):
    per = e.r32(P + 0x1AE0 + 8)
    e.uc.mem_write(MSG, struct.pack("<HHIIIi", 0x32, 0, 0x080CFBA4, 0, 3, int(detents * per)) + bytes(8))
    e.call(NOTE, P, MSG, count=5_000_000)
    return e.r32(P + 0x1AE0 + 0xC)


def press(b, kind, t):
    e.w32(TICKS, t)
    e.uc.mem_write(MSG, struct.pack("<HHIHHiii", kind, 0, 0x080CFBA4, 0, 0, ID + b, 0, 0))
    sent.clear()
    posted.clear()
    e.call(PMSG, P, MSG, count=5_000_000)
    return sorted(sent)


cell = lambda i: 1 << 16 | (i // 4) << 8 | i % 4

tick(1000)
check("no SDRAM block: nothing built", e.r32(SP) != 0x53514730)
e.w32(0x38800F70, SDRAM)
e.w32(0x38800F74, SDRAM ^ KEY)
e.w32(SP, 0)
tick(1100)
BTN = SP + 36                                         # struct seqpage: the buttons, 4-aligned after 33 bytes of state
check("the buttons are 4-aligned (stock's strd faults otherwise, and Unicorn does not trap it: 0g's boot loop)", BTN % 4 == 0)
check("first frame: built", e.r32(SP) == 0x53514730 and e.r32(SP + 4) == P and e.r32(BTN + 0x14) == ID)
btn = lambda b: BTN + b * 0xB4
check("four buttons, ids 0x7f0 .. 0x7f3, the column's cells (x 257, 62 x 54), All on top, Random at the bottom",
      [rect(btn(b)) for b in range(4)] == [(257, 166, 62, 54), (257, 111, 62, 54), (257, 56, 62, 54), (257, 1, 62, 54)]
      and [e.r32(btn(b) + 0x14) for b in range(4)] == [ID + b for b in range(4)], [rect(btn(b)) for b in range(4)])
lab = lambda b: struct.unpack("<2i", e.uc.mem_read(btn(b) + 0x38, 8))   # the label widget (+ 0x34): its x, y
inside = lambda b: rect(btn(b))[0] <= lab(b)[0] < rect(btn(b))[0] + rect(btn(b))[2] and \
    rect(btn(b))[1] <= lab(b)[1] < rect(btn(b))[1] + rect(btn(b))[3]
check("each label laid out inside its button (stock's set-rect places it; 0h wrote the rect straight in and the labels "
      "sat at y -8: blank buttons on the unit)", all(inside(b) for b in range(4)), [lab(b) for b in range(4)])
check("their labels: All / x2 / Half / Rand (0i's Double / Random overran the 62 px cells)",
      [e.cstr(btn(b) + 0x65) for b in range(4)] == ["All", "x2", "Half", "Rand"], [e.cstr(btn(b) + 0x65) for b in range(4)])
check("... hidden; stock's Undo / Clr / Off panel showing", all(hidden(btn(b)) for b in range(4))
      and not hidden(P + 0x3D5C) and hidden(P + 0x4010))
check("the knob counter has 3 positions now", e.r32(P + 0x1AE0 + 0x10) == 3)
# stock's counter has hysteresis: a turn ending right on a boundary stays, so turns here cross by half a detent
check("knob one detent: A - D (stock's), ours hidden", knob(1.5) == 1 and hidden(P + 0x3D5C) and not hidden(P + 0x4010)
      and all(hidden(btn(b)) for b in range(4)))
check("knob another: ours, both stock panels hidden", knob(1) == 2 and hidden(P + 0x3D5C) and hidden(P + 0x4010)
      and not any(hidden(btn(b)) for b in range(4)))
tick(1200)
check("... and a frame keeps it so", hidden(P + 0x3D5C) and hidden(P + 0x4010) and not hidden(btn(0)))

e.uc.mem_write(P + 0x1A90, struct.pack("<H", 0x12))  # sequence 7 (row 1, col 2) selected
check("Double pressed: the selected sequence's hold = x2", press(1, 1, 2000) == [(cell(6), P_HOLD, 1)], sent)
check("... the button shows down", e.r8(btn(1) + 0x96) == 1)
check("... and the page's own handler is not asked", posted == [])
check("Double let go: its hold off", press(1, 2, 2400) == [(cell(6), P_HOLD, 0)], sent)
press(2, 1, 3000)
check("Half held: x0.5 (2)", sent == [(cell(6), P_HOLD, 2)], sent)
check("Double too: both (3)", press(1, 1, 3100) == [(cell(6), P_HOLD, 3)], sent)
press(1, 2, 3200)
press(2, 2, 3300)
press(0, 1, 4000)
check("All alone sends nothing", sent == [], sent)
out = press(3, 1, 4100)
check("All held + Random: all 16 sequences get Random (4)", out == sorted((cell(i), P_HOLD, 4) for i in range(16)), out)
out = press(0, 2, 4200)
check("All let go (Random still held): back to the selected one only", out == sorted(
    (cell(i), P_HOLD, 0) for i in range(16) if i != 6), out)
out = press(3, 2, 4300)
check("Random let go", out == [(cell(6), P_HOLD, 0)], out)
tick(4950)                                            # a frame: the page is on screen
press(1, 1, 5000)
e.uc.mem_write(P + 0x1A90, struct.pack("<H", 0x00))  # the selection moves to sequence 1 while Double is held
sent.clear()
tick(5100)
check("the selection moves under a hold: the old one let go, the new one held", sorted(sent) == [
    (cell(0), P_HOLD, 1), (cell(6), P_HOLD, 0)], sent)
tick(5200)
sent.clear()
tick(6500)
check("away from the page and back (no frame for a while): every hold let go", sent == [(cell(0), P_HOLD, 0)], sent)
press(1, 1, 7000)
sent.clear()
knob(-1.5)
check("knob turned on while held: let go, ours hidden, A - D back",
      sent == [(cell(0), P_HOLD, 0)] and all(hidden(btn(b)) for b in range(4)) and not hidden(P + 0x4010),
      (sent, e.r32(P + 0x1AEC)))
e.w32(TICKS, 7100)
e.uc.mem_write(MSG, struct.pack("<HHIHHiii", 2, 0, 0x080CFBA4, 0, 0, 0x11E, 0, 0))
posted.clear()
e.call(PMSG, P, MSG, count=5_000_000)
check("stock's own buttons still go to stock's handler (UNDO's release posts 0x11e)",
      any(struct.unpack_from("<H", m)[0] == 0x11E for m in posted), posted)

# ---- the Mode Matrix ----
e.w32(0x24002E6C, GUI)
check("hooks: SEQS button, the list's cell / rows / edits, the title, its tabs and notifications", (
    img[0x080A3292 - 0x08040000:][:4], img[0x0808BB44 - 0x08040000:][:4], img[0x080A7314 - 0x08040000:][:4],
    word(0x080F00B4), img[0x080AB7B2 - 0x08040000:][:4], img[0x080A7344 - 0x08040000:][:4], word(0x080F00B8)) == (
    __import__("thumb").bl(0x080A3292, e.sym["sp_seqs"]), __import__("thumb").bl(0x0808BB44, e.sym["sp_list_cell"]),
    __import__("thumb").bl(0x080A7314, e.sym["sp_rows"]), e.sym["sp_list_msg"] | 1,
    __import__("thumb").bl(0x080AB7B2, e.sym["sp_title"]), __import__("thumb").bl(0x080A7344, e.sym["sp_tabs"]),
    e.sym["sp_list_note"] | 1))


def seqs(screen):
    e.uc.mem_write(APP + 0x8CA4, bytes([screen]))
    screens.clear()
    e.call(e.sym["sp_seqs"], APP, 0x2C, 0, 0)
    return list(screens)


check("SEQS on another screen: stock's (0x2c)", seqs(0x12) == [0x2C])
check("SEQS on the SEQS page: the settings list screen (0x1e)", seqs(0x2C) == [0x1E])
e.stub(0x080A7230, lambda: cells.append(e.arg(0)))
e.uc.mem_write(VIEW, bytes(0xC000))
e.uc.mem_write(VIEW + 0x7AC + 0x30, b"\x00")
e.call(e.sym["sp_list_cell"], VIEW, MSG)
HIDE = (0x7AC, 0x84C, 0x8EC, 0x990)                   # the header's buttons (the tab bar is the matrix's now)
check("the list given its cell (stock's, called): the header buttons hidden, the tab bar not",
      cells == [VIEW] and all(hidden(VIEW + o) for o in HIDE) and not hidden(VIEW + 0xB5F0))
roles = {i: (i * 5) % 13 for i in range(16)}
master = {P_MSEQ: 7, P_MPAT: 2, P_CIRCLE: 1}
master_b = {P_MSEQ: 12, P_MPAT: 3, P_CIRCLE: 2}        # pattern B's
seq_of = lambda a: ((a - APP - 0x1C00) // 0x370) * 4 + ((a - APP - 0x1C00) % 0x370) // 0xB0
pat_of = lambda a: ((a - APP - 0x1C00) % 0x370) % 0xB0 // 0x2C     # a cell's four pattern stores, 0x2c apart


def setting(a, prm):
    seq, k = seq_of(a), pat_of(a)
    if prm == P_ROLE:
        return (roles[seq] + k) % 13
    return ((master_b if k == 1 else master)[prm] + 100 * seq) if prm in master else 0


e.stub(0x08093E9C, lambda: e.uc.reg_write(UC_ARM_REG_R0, setting(e.arg(0), e.arg(1))))
e.stub(0x080A5038, lambda: rows.append((e.arg(1), e.arg(2))))
e.stub(0x08098D40, lambda: rows.append("stock"))
e.call(e.sym["sp_rows"], APP, VIEW + 0x34, MSG, 0)
check("its rows, tab Main: Guide, Master Seq / Master Pat / Circle (Seq 1's), Call+Answer, Anchor (the new ones 0: RAM only)",
      rows == [(GUIDE, 0), (P_MSEQ, 7), (P_MPAT, 2), (P_CIRCLE, 1), (CALL, 0), (ANCHOR, 0)], rows)
rows.clear()
e.call(e.sym["sp_rows"], APP, VIEW + 0x34, MSG, 1)
check("... tab Follow: Seq 1 .. Seq 16, each its sequence's role", rows == [(ROWS[i], roles[i]) for i in range(16)], rows)
e.uc.mem_write(SP + PAT_AT, bytes([1]))
rows.clear()
e.call(e.sym["sp_rows"], APP, VIEW + 0x34, MSG, 0)
check("the matrix on pattern B: Main's rows from Seq 1's pattern B store",
      rows == [(GUIDE, 0), (P_MSEQ, 12), (P_MPAT, 3), (P_CIRCLE, 2), (CALL, 0), (ANCHOR, 0)], rows)
rows.clear()
e.call(e.sym["sp_rows"], APP, VIEW + 0x34, MSG, 1)
check("... Follow's from each sequence's pattern B store", rows == [(ROWS[i], (roles[i] + 1) % 13) for i in range(16)], rows)
e.uc.mem_write(SP + PAT_AT, bytes([0]))
e.stub(0x080A7468, lambda: listmsgs.append(e.r16(e.arg(1))), value=0)


def edit(param, value):
    e.uc.mem_write(MSG, struct.pack("<HHIHHii", 0x56, 0, 0, 0, 0, param, value) + bytes(4))
    posted.clear()
    listmsgs.clear()
    e.call(e.sym["sp_list_msg"], VIEW, MSG)


edit(ROWS[5], 3)
m = posted[0] if posted else bytes(24)
check("a row changed (Seq 6 -> Acid... 3): posted up as sequence 6's (cell 0x111) P_ROLE edit, stock's not asked",
      struct.unpack_from("<HHIHHii", m) == (0x56, 0, 0x080CFBA4, 0x111, 0, P_ROLE, 3) and listmsgs == [],
      struct.unpack_from("<HHIHHii", m))
for prm, v in ((P_MSEQ, 12), (P_MPAT, 3), (P_CIRCLE, 2)):
    edit(prm, v)
    m = posted[0] if posted else bytes(24)
    check(f"{prm:#x} changed to {v}: Seq 1's (cell 0x100) edit, stock's not asked",
          struct.unpack_from("<HHIHHii", m) == (0x56, 0, 0x080CFBA4, 0x100, 0, prm, v) and listmsgs == [],
          struct.unpack_from("<HHIHHii", m))
e.stub(0x0809BBF8, value=1)
INFO = 0x24079800
e.uc.mem_write(INFO, bytes(0x40))
e.w32(GUI + 0x280 + 0x34, VIEW)
e.uc.mem_write(VIEW + 0x7AC + 0x30, b"\x00")       # stock's layout showed the header again
e.call(e.sym["sp_title"], APP, INFO)
check("title: Mode Matrix while the matrix is on screen", e.cstr(INFO + 8) == "Mode Matrix", e.cstr(INFO + 8))
check("... and the header hidden again", hidden(VIEW + 0x7AC))
check("SEQS on the matrix: back to the SEQS page", seqs(0x1E) == [0x2C])
cells.clear()
e.call(e.sym["sp_list_cell"], VIEW, MSG)
check("the list opened by stock (INFO): not the matrix, its widgets as they were (the header shown again)",
      cells == [VIEW] and not hidden(VIEW + 0x7AC))
rows.clear()
e.call(e.sym["sp_rows"], APP, VIEW + 0x34, MSG, 0)
check("... stock's rows", rows == ["stock"], rows)
edit(ROWS[5], 3)
check("... a change goes to stock's handler", listmsgs == [0x56] and posted == [], (listmsgs, posted))
e.uc.mem_write(INFO, bytes(0x40))
e.call(e.sym["sp_title"], APP, INFO)
check("... the title stock's", e.cstr(INFO + 8) == "")
check("SEQS on stock's list (not the matrix): stock's SEQS", seqs(0x1E) == [0x2C])

# ---- SEQ 0j: the matrix's tabs on stock's real list (its own constructor, cell, tab bar, rows, handlers) ----
e = Emu(IMG, "out/cave.elf")
for a in (0x38800000, 0x58024000):
    e.uc.mem_map(a, 0x1000)
e.uc.mem_map(SDRAM, 0xB0000)
e.uc.mem_map(GUI, 0x40000)
e.w32(0x2400008C, HEAP)
e.w32(0x24000088, HEAP_END)
e.w32(0x38800F70, SDRAM)
e.w32(0x38800F74, SDRAM ^ KEY)
e.w32(0x24002E6C, GUI)
e.call(0x080A797C, VIEW, count=200_000_000)
check("stock's list built by its own constructor", e.r32(VIEW) == 0x080F0084)
NOTE, LMSG = word(0x080F00B8), word(0x080F00B4)
rows, screens = [], []
e.stub(0x080A5038, lambda: rows.append(e.arg(1)))
e.stub(0x0809EAEC, lambda: screens.append(e.arg(1)))
tab_label = lambda i: e.cstr(VIEW + 0xB968 + 0xA0 * i + 0x65)


def tabs():
    n = e.r16(VIEW + 0xB626)
    return (e.r32(VIEW + 0x98C), [tab_label(i) for i in range(n)], [e.r8(VIEW + 0xB968 + 0xA0 * i + 0x96) for i in range(n)])


def note(kind, index=0, counts=0, cell=0):
    e.uc.mem_write(MSG, struct.pack("<HHIHHhhhh", kind, 0, 0x080CFBA4, cell, 0, index, 0, counts, 0) + bytes(8))
    rows.clear()
    e.call(NOTE, VIEW, MSG, count=50_000_000)


def tap(i):
    e.uc.mem_write(MSG, struct.pack("<HHIHHiii", 1, 0, 0x080CFBA4, 0, 0, 0x12F + i, 0, 0))
    rows.clear()
    posted.clear()
    e.call(LMSG, VIEW, MSG, count=50_000_000)


def open_list(matrix):
    e.uc.mem_write(APP + 0x8CA4, bytes([0x2C if matrix else 0x12]))
    e.call(e.sym["sp_seqs"], APP, 0x2C, 0, 0)
    e.uc.mem_write(MSG, struct.pack("<IHH", 0x080CFBA4, 0x100, 0) + bytes(16))   # stock's 0xbc: Seq 1's cell
    e.call(e.sym["sp_list_cell"], VIEW, MSG, count=50_000_000)


posted = []
e.stub(0x080AED14, lambda: posted.append(bytes(e.uc.mem_read(e.arg(1), 0x18))))
open_list(True)
note(0xD4)
check("the matrix shown: four tabs, Main, Follow, Link and Indep, Main lit (stock would light the pattern's, A .. D)",
      tabs() == (0, ["Main", "Follow", "Link", "Indep"], [1, 0, 0, 0]), tabs())
note(0x66, cell=0x100)
check("... its rows (stock's refresh): Main's six", rows == MAIN_IDS, [hex(r) for r in rows])
e.stub(0x0809BBF8, value=1)
INFO = 0x24079800
BAR = GUI + 0x280 + 0x3C                         # the root's title bar, built by its own constructor
e.call(0x080AB614, BAR, count=50_000_000)
e.w32(GUI + 0x280 + 0x34, VIEW)                  # the matrix is the page on screen
label = lambda off: (rect(BAR + off), e.r8(BAR + off + 0x51))
check("the title bar as stock builds it: beat {10, 222, 100, 20}, title {140, 222, 140, 20}, both left-aligned (1)",
      (label(0x34), label(0x13C)) == (((10, 222, 100, 20), 1), ((140, 222, 140, 20), 1)), (label(0x34), label(0x13C)))


def title():
    e.uc.mem_write(INFO, bytes(0x40))
    e.call(e.sym["sp_title"], APP, INFO)
    return e.cstr(INFO + 8)


check("title: Mode Matrix, centred on the screen (its label over 85 .. 235, centred), the beat's cut to 10 .. 85",
      title() == "Mode Matrix" and label(0x13C) == ((85, 222, 150, 20), 2) and label(0x34) == ((10, 222, 75, 20), 1),
      (title(), label(0x13C), label(0x34)))
note(0x32, 3, 400)
check("bottom-right knob (index 3): stock's (the row's value, as the pads' Insert row), no tab change",
      tabs()[0] == 0 and rows == [], tabs())
note(0x66, cell=0x111)
check("Seq 6's settings changed (0x66, cell 0x111): the rows redrawn (stock's only for its own cell, Seq 1's: a role "
      "turned on Follow never showed, the knob looked dead)", rows == MAIN_IDS, [hex(r) for r in rows])
note(0x66, cell=0x205)
check("... another kind of cell's (0x205): not", rows == [])
B, BOX = SP + BTN_AT, SP + BOX_AT
ITEM = lambda i: BOX + 0x34 + 0xA0 * i               # stock's menu: its item buttons
lit = lambda a: e.r8(a + 0x96) == 1
u32 = lambda a: e.r32(a) & 0xFFFFFFFF
kids, c = [], u32(VIEW + 0x18)                   # the children from the head (to-front puts one there: drawn last)
while c and len(kids) < 200:
    kids.append(c)
    c = u32(c + 0x20)
check("the header: one pattern button, A, in the upper-left corner {0, 182, 48, 38}, shown; its pop-up hidden",
      e.cstr(B + 0x65) == "A" and rect(B) == (0, 182, 48, 38) and not hidden(B) and hidden(BOX),
      (e.cstr(B + 0x65), rect(B), hidden(B), hidden(BOX)))
check("... the pop-up is stock's menu (the piano roll's A - D, FUN_080bd2e4): right under the button {0, 2, 48, 180}, "
      "one column of 4, items 40 wide, A .. D (ids 0x7F5 ..), its own id 0x7F9, the view's front child (over the rows), "
      "the button next (drawn after the header's background, which wiped it when it was appended)",
      e.r32(BOX) == word(0x080BD33C) and rect(BOX) == (0, 2, 48, 180) and e.r32(BOX + 0x1308) == 4
      and e.r32(BOX + 0x130C) == 40 and e.r32(BOX + 0x14) == BOX_ID and kids[:2] == [BOX, B]
      and [e.cstr(ITEM(i) + 0x65) for i in range(4)] == ["A", "B", "C", "D"]
      and [e.r32(ITEM(i) + 0x14) for i in range(4)] == [PICK_ID + i for i in range(4)],
      (hex(e.r32(BOX)), rect(BOX), [hex(k) for k in kids[:3]], [rect(ITEM(i)) for i in range(4)]))


def press(kind=1):
    e.uc.mem_write(MSG, struct.pack("<HHIHHiii", kind, 0, 0x080CFBA4, 0, 0, PAT_ID, 0, 0))
    rows.clear()
    posted.clear()
    e.call(LMSG, VIEW, MSG, count=50_000_000)
    return e.uc.reg_read(UC_ARM_REG_R0)


def pick(k):
    """item k tapped, as on the unit: its press and release go to stock's menu (its parent); the release is passed
    up (r0 1: the menu's + 0x1304, set by its add-item, so it posts no 0x3c of its own), on to the list"""
    for kind in (1, 2):
        e.uc.mem_write(MSG, struct.pack("<HHIHHiii", kind, 0, 0x080CFBA4, 0, 0, PICK_ID + k, 0, 0))
        posted.clear()
        e.call(0x080BD25C, BOX, MSG, count=50_000_000)
    up = (e.uc.reg_read(UC_ARM_REG_R0), posted[:])
    rows.clear()
    posted.clear()
    e.call(LMSG, VIEW, MSG, count=50_000_000)
    return up


def turn(param, value, kind=0x3C):
    """a row turned by a knob: its control posts 0x3c (a list's) / 0x3d (a number's) up, value at + 0xc, its id
    (the row's param) at + 0x10 (FUN_080b0d54); returns what goes up from the list"""
    e.uc.mem_write(MSG, struct.pack("<HHIHHiii", kind, 0, 0x080CFBA4, 0, 0, value, param, 0))
    rows.clear()
    posted.clear()
    e.call(LMSG, VIEW, MSG, count=50_000_000)
    return [struct.unpack_from("<HxxIHxxiii", m) for m in posted]       # + 2, + 0xa: stock leaves them as they were


press()
check("pattern button tapped: the pop-up open, A lit in it (the menu's current, + 0x12f8), the button lit (the piano "
      "roll's), nothing posted", not hidden(BOX) and e.r32(BOX + 0x12F8) == 0
      and [lit(ITEM(i)) for i in range(4)] == [True, False, False, False] and lit(B) and rows == [] and posted == [],
      ([lit(ITEM(i)) for i in range(4)], lit(B)))
check("... its release ours too (nothing up)", press(2) == 0 and posted == [] and not hidden(BOX))
up = pick(2)
check("C tapped in the pop-up: stock's menu passes the item's release up (as the piano roll's boxes), posts nothing",
      up == (1, []), up)
check("... the button reads C and is out, pattern C's rows (Main's), nothing posted",
      e.cstr(B + 0x65) == "C" and hidden(BOX) and not lit(B)
      and rows == MAIN_IDS and posted == [] and e.r8(SP + PAT_AT) == 2,
      (e.cstr(B + 0x65), hidden(BOX), rows, posted))
r0 = lambda: e.uc.reg_read(UC_ARM_REG_R0)
e.call(e.sym["sp_pattern"])
check("... the app's edits go there: sp_pattern = 2 (C)", r0() == 2)
press()
check("open again: C lit in it", not hidden(BOX) and [lit(ITEM(i)) for i in range(4)] == [False, False, True, False]
      and e.r32(BOX + 0x12F8) == 2, [lit(ITEM(i)) for i in range(4)])
tap(1)
check("Follow tapped (the pop-up open): Follow, its rows, the pop-up shut, nothing posted up (stock's tap sets "
      "the sequence's pattern, P_LAYER)", tabs()[0] == 1 and rows == ROWS and posted == [] and hidden(BOX)
      and not lit(B), (tabs(), posted))
got = turn(ROWS[5], 3)
check("Follow, Seq 6's row turned by a knob to Acid... 3 (0x3c): goes up as Seq 6's (cell 0x111) P_ROLE, 0x6e (0h .. 0j "
      "sent stock's: Seq 1's cell and the row's display-only id, so no role changed and the knob looked dead)",
      got == [(0x6E, 0x080CFBA4, 0x111, P_ROLE, 3, 0)], got)
got = turn(ROWS[15], 12)
check("... Seq 16's: cell 0x133", got == [(0x6E, 0x080CFBA4, 0x133, P_ROLE, 12, 0)], got)
got = turn(ROWS[0], 1, 0x3D)
check("... a number row's 0x3d the same: Seq 1's (cell 0x100)", got == [(0x6E, 0x080CFBA4, 0x100, P_ROLE, 1, 0)], got)
tap(0)
check("Main tapped: Main", tabs()[0] == 0 and rows == MAIN_IDS)
got = turn(P_MSEQ, 12)
check("Main's Master Seq turned (0x3c): stock's, 0x6e on Seq 1's cell (seqmod_ui_set puts it in the matrix's pattern)",
      got == [(0x6E, 0x080CFBA4, 0x100, P_MSEQ, 12, 0)], got)
tap(1)
open_list(True)
note(0xD4)
e.call(e.sym["sp_pattern"])
check("opened again: back on Main, on A", tabs() == (0, ["Main", "Follow", "Link", "Indep"], [1, 0, 0, 0]) and e.cstr(B + 0x65) == "A"
      and r0() == 0, tabs())
open_list(False)
e.stub(0x08098D40, value=1)                          # stock's rows for a sequence (the app's stores: not here)
posted.clear()
tap(1)
check("stock's list (INFO, not the matrix): a tab tap is stock's (posts the pattern change, 0x6e)",
      any(struct.unpack_from("<H", m)[0] == 0x6E for m in posted), posted)
check("... our pattern button and pop-up hidden", hidden(B) and hidden(BOX))
got = turn(ROWS[5], 3)
check("... a row turned: stock's (its own cell)", got == [(0x6E, 0x080CFBA4, 0x100, ROWS[5], 3, 0)], got)
title()
check("... the title bar's labels back as stock built them",
      (label(0x34), label(0x13C)) == (((10, 222, 100, 20), 1), ((140, 222, 140, 20), 1)), (label(0x34), label(0x13C)))

print(f"\n{fails} failure(s)")
sys.exit(1 if fails else 0)
