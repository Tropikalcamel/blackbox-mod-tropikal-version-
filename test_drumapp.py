"""Drum mode on the app's real data (batch 7): touch, knobs, Event, save and load, all in one emulator.

Real firmware runs for: the project loader FUN_08096ad8 and our writer (test_gen_save.py's rig), the set handler
FUN_0809fa50, the app's message dispatcher FUN_080a1718 (what the view posts goes in there), the note lists, the roll
view with its header, Event bar and message / knob handlers; ours whole: drumpage2.c, pianostrip2.c, the mode hooks.
Stubbed: the engine's commands (recorded), the app -> view queue, the drawing primitives, the clock (set by hand).
NOT run: the glass (touch coordinates are given to the page's own touch slot), stock 3.1.9 on such a project.
"""
import os
import re
import struct
import sys

os.environ.setdefault("BANK2_NEW", "1")
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_SP  # noqa: E402

cut = open("test_gen_save.py", encoding="utf-8").read()
cut = cut[:cut.index("g, r = rig()")]
G = {"__name__": "rig"}
exec(compile(cut, "test_gen_save.py", "exec"), G)
g, r = G["rig"]()
e, MEM = r.e, G["MEM"]
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  [{detail}]"))
    fails += 0 if ok else 1


src = open("test_drum.py", encoding="utf-8").read()
exec(src[src.index("def pageoffs"):src.index('IMG = "out/solo')])
OFFS = pageoffs("beat", "now", "tap", "wrote", "wrote_k")
APP, V, MSG, REF, PT = 0x24020088, 0x24040000, 0x24079000, 0x24079100, 0x24079200
P_DRUM, P_LEN, P_LEN2, MODE = 0x17A, 0x19A, 0x19C, 0xB7
TICKS, PANEL, EVENT_ON = 0x2401F1A4, V + 0x10D30, V + 0xB8B2
DR = MEM + ((0x56800 + 0x37800 + 0x1000 - (4 + 60 * 36)) & ~7) - 0x100
PAGE = DR + 8
LANE = PAGE + 137                                  # lane, page, step
e.stubs[e.sym["b2_live"]] = lambda: e.ret(1)
e.stubs[e.sym["master_block"]] = lambda: e.ret(MEM)
e.uc.mem_write(MEM + 0x56800 + 0x37700, bytes(0x4E010 - 0x37700))
eng, up = [], []
stack = lambda n: e.r32(e.uc.reg_read(UC_ARM_REG_SP) + 4 * n)
e.stub(0x0804C59C, lambda: eng.append(("param", e.arg(1), e.arg(2), e.arg(3))))
e.stub(0x0804C7E8, lambda: eng.append(("del", e.arg(1), e.arg(2), e.arg(3))))
e.stub(0x0804C798, lambda: eng.append(("add", e.arg(1), e.r32(e.arg(2) + 0xC), stack(0))))
e.stub(0x080B5758)                                 # the app -> view queue
pads = []
e.stub(0x0804C61C, lambda: pads.append(("on", e.arg(1), e.arg(2), e.arg(3))))
e.stub(0x0804C5D4, lambda: pads.append(("off", e.arg(1), e.arg(2))))


def seq_xml(row, col, sub, params="", events=""):
    return (f'<cell row="{row}" column="{col}" layer="1" seqsublayer="{sub}" type="noteseq"><params {params}/>'
            f'<sequence>{events}</sequence></cell>')


def project(*cells):
    return ('<?xml version="1.0" encoding="UTF-8"?><document><session version="2">' + "".join(cells) + "</session></document>").encode()


def store(row, col, sub=0):
    return 0x24021C88 + row * 0x370 + col * 0xB0 + sub * 0x2C


def get(st, p):
    v = r.call(0x08093E9C, st, p)
    return struct.unpack("<i", struct.pack("<I", v))[0]


def notes(row=0, col=0, sub=0):
    """(step, pad, velocity, repeats, play), sorted"""
    l = store(row, col, sub) + 0x18
    h, n, _, _, po = struct.unpack("<5I", e.uc.mem_read(l, 20))
    out = []
    for i in range(n):
        ev = struct.unpack("<BBHIIIHHHH", e.uc.mem_read((e.r32(po) & 0xFFFFFFFF) + 0x18 * (e.r16(h + 2 * i) & 0x3FFF), 0x18))
        out.append((ev[3] / 960, ev[2] & 0xFF, ev[7], ev[8], ev[1]))
    return sorted(out)


def set_mode(m, cell=0x100):
    e.uc.mem_write(REF, struct.pack("<IHH", 0x080CFBA4, cell, 0))
    e.uc.mem_write(0x2407F000, bytes(8))
    r.call(0x0809FA50, APP, REF, MODE, m)


def load(xml):
    """the loader, then what the app's load does next: every note gets an id (FUN_08063c58; the loader leaves 0)"""
    res = r.load(xml)
    if e.r32(APP + 0xE808) == 0:
        e.w32(APP + 0xE808, 1)
    for sub in range(4):
        r.call(0x08063C58, store(0, 0, sub) + 0x18, APP + 0xE808, 1)
    return res


EV = '<seqevent step="{0}" type="note" chan="{1}" strtks="{2}" pitch="0" lentks="960" velocity="{3}"/>'
events = "".join(EV.format(s, 256 + p, s * 960, v) for s, p, v in ((0, 0, 101), (4, 0, 102), (4, 1, 80), (6, 9, 70)))
check("a project loads", load(project(seq_xml(0, 0, 0, 'notesteplen="10" notestepcount="16"', events), seq_xml(0, 0, 1))) == 1)
base = notes()
check("its notes are where they were written", [n[:3] for n in base] == [(0, 0, 101), (4, 0, 102), (4, 1, 80), (6, 9, 70)], base)
check("... in PADS, no Drum, no lengths", (get(store(0, 0), MODE), get(store(0, 0), P_DRUM), get(store(0, 0), P_LEN)) == (0, 0, 0))
set_mode(3)
check("DRUM picked: PADS + the flag, the notes stay, the engine is told the flag, never a mode 3",
      (get(store(0, 0), MODE), get(store(0, 0), P_DRUM)) == (0, 1) and notes() == base
      and any(x[:1] + x[2:] == ("param", P_DRUM, 1) for x in eng) and not any(x[2:] == (MODE, 3) for x in eng), eng[:5])

# ---- the view on it ----
for a in (0x0808EA22, 0x0808E994, 0x0808EA7E, 0x0808F23C, 0x0808EE54):
    e.stub(a, value=0)
e.w32(0x2400008C, 0x24060000)
e.w32(0x24000088, 0x24078000)
r.call(0x080C04DC, V)
PARENT = 0x24079300
e.w32(PARENT, PARENT + 0x10)
e.w32(PARENT + 0x10 + 0x30, 0x0807FF01)            # the view's parent: its message slot records
e.stub(0x0807FF00, lambda: up.append(bytes(e.uc.mem_read(e.arg(1), 0x18))), value=0)
e.w32(V + 0x2C, PARENT)
e.uc.mem_write(V + 0xB490, struct.pack("<IHH", 0x080CFBA4, 0x100, 0))
img = open("out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin", "rb").read()
word = lambda a: struct.unpack_from("<I", img, a - 0x08040000)[0] & ~1
VMSG, VNOTE, TICK = word(0x080F1688), word(0x080F168C), word(0x080F13DC)
now = [100000]


def to_app():
    """what the view posted, handed to the app's dispatcher"""
    for m in up[:]:
        e.uc.mem_write(MSG, m)
        r.call(0x080A1718, APP, MSG)
    n = len(up)
    up.clear()
    return n


def tick(ms=10):
    now[0] += ms
    e.w32(TICKS, now[0])
    e.uc.mem_write(0x2407A200, bytes(8))
    r.call(TICK, V + 0x38, 0x2407A200)


def refresh():
    e.uc.mem_write(MSG, struct.pack("<HHIHHiii", 0x66, 0, 0x080CFBA4, 0x100, 0, 1, 0, 0))
    r.call(VNOTE, V, MSG)


def button(i):
    for k in (1, 2):
        e.uc.mem_write(MSG, struct.pack("<HHIHHiii", k, 0, 0x080CFBA4, 0, 0, i, 0, 0))
        r.call(VMSG, V, MSG)
    up.clear()


def touch(x, y, wait=10):
    e.uc.mem_write(PT, struct.pack("<ii", x, y))
    r.call(e.r32((e.r32(PAGE) & 0xFFFFFFFF) + 16) & ~1, PAGE, PT)
    tick(wait)


def step(k, wait=500):
    touch(20 + 40 * (k & 7), 151 if (k & 15) < 8 else 112, wait)


def knob(k, detents):
    e.uc.mem_write(MSG, struct.pack("<HHIIIi", 0x32, 0, 0x080CFBA4, 0, k, 400 * detents) + bytes(8))
    r.call(VNOTE, V, MSG)
    n = to_app()
    tick()
    return n


refresh()
tick()
tick()
check("the drum view is up", e.r8(PAGE + 0x30) == 0 and e.r32(DR) == 0x44524D31)

# ---- touch ----
step(2)
check("an empty circle: a note on pad 1 (velocity 100), selected", notes() == sorted(base + [(2, 0, 100, 0, 0)]) and e.r8(LANE + 2) == 2, notes())
check("... told to the engine", eng[-1][0] == "add", eng[-1])
step(2)
check("again, a moment later: gone", notes() == base, notes())
step(4, wait=10)
check("a note tapped off shows off at once but is still there (a second tap may come)", notes() == base and not e.r8(PAGE + 64) & 16)
tick(500)
check("... and goes when none does; pad 2's note on the same step stays", notes() == [n for n in base if n[:2] != (4, 0)], notes())
step(4)
step(4)
load(project(seq_xml(0, 0, 0, 'notesteplen="10" notestepcount="16" drum="1"', events), seq_xml(0, 0, 1)))
tick()
for k in (4, 5):
    step(k, wait=100)
    step(k)
    check(f"double tap on step {k + 1}: the end is there, the notes as they were (velocity too)",
          notes() == base and get(store(0, 0), P_LEN) & 127 == k + 1 and e.r8(PAGE + 128) == k + 1, (notes(), get(store(0, 0), P_LEN)))
step(9)
check("one tap past the end: nothing", notes() == base)
step(9, wait=100)
step(9)
check("a double tap past the end: the lane is longer (10)", get(store(0, 0), P_LEN) & 127 == 10 and notes() == base)
touch(39 * 5 + 10, 50)
check("thumbnail 6: pad 6", e.r8(LANE) == 5)
touch(300, 176)
step(15, wait=100)
step(15)
check("page 4, last circle, double tap: 64 steps on pad 6 only", get(store(0, 0), P_LEN2) == 64 << 7 and get(store(0, 0), P_LEN) == 10,
      (hex(get(store(0, 0), P_LEN2)), get(store(0, 0), P_LEN)))
step(3)
check("... a note at step 52", (51, 5, 100, 0, 0) in notes(), notes())
touch(10, 176)
touch(10, 50)
r.call(e.r32((e.r32(PAGE) & 0xFFFFFFFF) + 24) & ~1, PAGE)
check("back on pad 1, page 1", (e.r8(LANE), e.r8(LANE + 1)) == (0, 0))

# ---- the small boxes are the pads ----
pads.clear()
lift = lambda: r.call(e.r32((e.r32(PAGE) & 0xFFFFFFFF) + 24) & ~1, PAGE)
before = notes()
touch(39 * 5 + 10, 50)
check("stopped, box 6 pressed: pad 6 sounds as a touch on the PADS screen does (row 1, col 1)", pads == [("on", 0x101, 0, 0)] and e.r8(LANE) == 5, pads)
lift()
check("... until the finger is up", pads[1:] == [("off", 0x101, 0)], pads)
pads.clear()
O = dict(zip(("beat", "now", "tap", "wrote", "wrote_k"), OFFS))
beat = [e.r32(PAGE + O["beat"])]


def runs(k):
    beat[0] += 1
    e.w32(PAGE + O["beat"], beat[0])
    e.w32(PAGE + O["now"], k)
    tick()


runs(3)
touch(10, 50)
lift()
check("playing: the audio task gets the tap (lane 1), no pad message that stock would record", e.r8(PAGE + O["tap"]) == 1 and pads == [], pads)
e.uc.mem_write(PAGE + O["tap"], bytes(1))
e.w32(PAGE + O["wrote_k"], 27)                     # the audio task's answer while recording: transport step 27
e.uc.mem_write(PAGE + O["wrote"], bytes([1]))
runs(28)
check("the recorded hit: step 27 mod 10 = 8 on pad 1, once", notes() == sorted(before + [(7, 0, 100, 0, 0)]) and e.r8(PAGE + O["wrote"]) == 0, notes())
e.uc.mem_write(PAGE + O["wrote"], bytes([1]))
runs(28)
check("the same step hit again: still one note", notes() == sorted(before + [(7, 0, 100, 0, 0)]))
tick(300)
touch(10, 50)
check("stopped again: the pad message", pads == [("on", 0, 0, 0)], pads)
lift()
step(7)
check("(taken off again)", notes() == before, notes())

# ---- knobs ----
pad = 0x24020088 + 0x1840
def pad_set(cell, param, v):
    e.uc.mem_write(REF, struct.pack("<IHH", 0x080CFBA4, cell, 0))
    e.uc.mem_write(0x2407F000, bytes(8))
    r.call(0x0809FA50, APP, REF, param, v)


for p, v, w in ((0xD0, 60, 48), (0x04, -3000, -6000), (0x5C, 2000, -7000)):   # not 0: 0a read them from a sequence's store
    pad_set(0x00, p, v)
    pad_set(0x01, p, w)
r0 = [get(pad, p) for p in (0xD0, 0x04, 0x5C)]
check("pads 1 and 2 have settings of their own", r0 == [60, -3000, 2000] and [get(pad + 0x30, p) for p in (0xD0, 0x04, 0x5C)] == [48, -6000, -7000], r0)
sent = [knob(0, 2), knob(2, -3), knob(3, 5)]
r1 = [get(pad, p) for p in (0xD0, 0x04, 0x5C)]
check("Root +2, Level -1.5 dB, Tune +5 semitones, through the app's own set handler", [b - a for a, b in zip(r0, r1)] == [2, -1500, 5000]
      and len(sent) == 3, (r0, r1, sent))
check("... pad 2's are as they were", [get(pad + 0x30, p) for p in (0xD0, 0x04, 0x5C)] == [48, -6000, -7000])
knob(3, 60)
check("... Tune stops at +24", get(pad, 0x5C) == 24000, get(pad, 0x5C))


def drag(x, y, *to):
    e.uc.mem_write(PT, struct.pack("<ii", x, y))
    vt = e.r32(PAGE) & 0xFFFFFFFF
    r.call(e.r32(vt + 16) & ~1, PAGE, PT)
    for xx, yy in to:
        e.uc.mem_write(PT, struct.pack("<ii", xx, yy))
        r.call(e.r32(vt + 20) & ~1, PAGE, PT)
        to_app()
        tick()
    r.call(e.r32(vt + 24) & ~1, PAGE)
    r.call(e.r32(vt + 20) & ~1, PAGE, PT)          # a stray move after the finger is up
    return to_app()


knob(3, -24)
drag(280, 10, (284, 10), (296, 10), (304, 26))     # right 24, up 16: 5 clicks of 8 px
check("a finger on Tune, dragged right and up 40 px: +5 semitones; nothing after it is up", get(pad, 0x5C) == 5000, get(pad, 0x5C))
drag(200, 26, (200, 2))
check("... on Level, down 24 px: -1.5 dB more", get(pad, 0x04) == r1[1] - 1500, get(pad, 0x04))
drag(200, 2, (200, 26))
for _ in range(16):                                # a slow turn: 25 counts a message
    e.uc.mem_write(MSG, struct.pack("<HHIIIi", 0x32, 0, 0x080CFBA4, 0, 0, 25) + bytes(8))
    r.call(VNOTE, V, MSG)
    to_app()
check("a slow turn adds up: 16 messages of 25 counts are one click of Root", get(pad, 0xD0) == r1[0] + 1, get(pad, 0xD0))
b4 = notes()
knob(1, 1)
check("Rotate +1: pad 1's notes one step on inside its 10, velocity kept, no other pad's",
      notes() == sorted([(1, 0, 101, 0, 0), (5, 0, 102, 0, 0)] + [n for n in b4 if n[1]]), notes())
knob(1, -2)
check("Rotate -2: past the start wraps to the lane's end (step 10)",
      notes() == sorted([(9, 0, 101, 0, 0), (3, 0, 102, 0, 0)] + [n for n in b4 if n[1]]), notes())
knob(1, 1)
check("... and back", notes() == b4, notes())

# ---- a Slicer pad: the first knob is the slice ----
def raw():
    l = store(0, 0) + 0x18
    h, n, _, _, po = struct.unpack("<5I", e.uc.mem_read(l, 20))
    return [struct.unpack("<BBHIIIHHHH", e.uc.mem_read((e.r32(po) & 0xFFFFFFFF) + 0x18 * (e.r16(h + 2 * i) & 0x3FFF), 0x18)) for i in range(n)]


def pitches(p):
    return [x[6] for x in sorted(raw(), key=lambda x: x[3]) if x[2] == 0x100 | p]


r.call(0x08093ECC, pad, 0x8B, 2)                   # the store itself: the set handler would rebuild the pad's voice
e.w32(pad + 0x2C, 16)                              # 16 slices
root = get(pad, 0xD0)
check("before: the lane plays what the pad plays (pitch 0)", pitches(0) == [0, 0] and get(pad, 0x8B) == 2, pitches(0))
eng.clear()
knob(0, 1)
check("one click: slice 1 = C2 (36) on both notes of the pad", pitches(0) == [36, 36], pitches(0))
check("... the engine has both, the pad's Root is not touched", [x[0] for x in eng].count("add") == 2 and get(pad, 0xD0) == root, eng)
knob(0, 4)
check("four more: slice 5", pitches(0) == [40, 40] and pitches(1) == [0], pitches(0))
knob(0, 50)
check("it stops at the last slice (16)", pitches(0) == [51, 51], pitches(0))
knob(0, -4)
step(7)
check("a new step takes the lane's slice (12)", pitches(0) == [47, 47, 47], pitches(0))
step(7)
button(0xCC)
tick()
step(4)
knob(0, 2)
check("Event on: only this step's slice (14)", pitches(0) == [47, 49], pitches(0))
button(0xCC)
tick()
knob(0, -3)
check("Event off, the notes differ: they move together (9 and 11)", pitches(0) == [44, 46], pitches(0))
knob(0, 40)
check("... and stop together at the last slice, still 2 apart", pitches(0) == [49, 51], pitches(0))
knob(0, -40)
check("... and at the bottom", pitches(0) == [0, 37], pitches(0))
knob(0, 1)
button(0xCC)
tick()
step(4)
knob(0, -10)
step(0)
knob(0, -10)
check("a step back to PAD (0)", pitches(0) == [0, 0], pitches(0))
r.call(0x08093ECC, pad, 0x8B, 0)
tick()
step(4)
knob(0, 3)
check("on a Sample pad a step's note starts from the pad's Root", pitches(0) == [0, root + 3], (pitches(0), root))
knob(0, -3)
check("... and back at the Root it follows the pad again (0)", pitches(0) == [0, 0], pitches(0))
button(0xCC)
tick()
check("all of it left the other notes alone", notes() == b4, notes())

# ---- CLR ----
BOX = MEM + 0x56800 + 0x3F110 + 28 + 4 * 0xB4 + 0x1310
shut = lambda: e.r8(BOX + 0x30)
UNDO = APP + 0xE868                                # stock's buffer, set up as the app's start does (FUN_0809a028)
for sub in range(4):
    u, items, hands = UNDO + 0x2C * sub, 0xC0200000 + 0x1000 * sub, 0xC0210000 + 0x1000 * sub
    e.w32(u + 4, items)
    e.uc.mem_write(u + 0xA, struct.pack("<HH", 0, 64))
    e.uc.mem_write(u + 0x18, struct.pack("<5I", hands, 0, 0, 0, e.r32(store(0, 0, sub) + 0x28) & 0xFFFFFFFF))
full, lens = raw(), (get(store(0, 0), P_LEN), get(store(0, 0), P_LEN2))
eng.clear()
button(0x27)                                       # FOL 1e: "..." opens the menu, its first row is CLR
button(0x28)
tick()
check("CLR: the box is open", shut() == 0)
touch(150, 150)
check("a tap beside it shuts it and does nothing else", shut() == 1 and raw() == full)
button(0x27)                                       # FOL 1e: "..." opens the menu, its first row is CLR
button(0x28)
tick()
button(0x7E9)
tick()
check("Pad 1: only pad 1's notes go, the engine is told, the box is shut, the lengths stay",
      [x[2] for x in raw()] == [x[2] for x in full if x[2] != 0x100] and [x[0] for x in eng] == ["del"] * 2 and shut() == 1
      and (get(store(0, 0), P_LEN), get(store(0, 0), P_LEN2)) == lens, (raw(), eng))
e.uc.mem_write(REF, struct.pack("<IHH", 0x080CFBA4, 0x100, 0))
r.call(0x080988D4, APP, REF)                       # stock's UNDO on the SEQS page
check("UNDO on the SEQS page brings them back", notes() == b4, notes())
button(0x27)                                       # FOL 1e: "..." opens the menu, its first row is CLR
button(0x28)
tick()
button(0x7EA)
tick()
check("All: the pattern is empty, pads 9 to 16 too", raw() == [], raw())
button(0x27)                                       # FOL 1e: "..." opens the menu, its first row is CLR
button(0x28)
tick()
button(0x7EA)                                      # nothing left to clear
r.call(0x080988D4, APP, REF)
check("All on an empty pattern does not spoil the UNDO", notes() == b4, notes())
tick()
tick()

# ---- Event: a knob turned in the bar changes the note ----
button(0xCC)
tick()
check("Event is on", e.r8(EVENT_ON) == 1 and e.r8(PANEL + 0x30) == 0)
step(4)
check("a tap only selects: nothing is taken away", notes() == b4 and e.r8(LANE + 2) == 4)
find = lambda: next(n for n in notes() if n[:2] == (4, 0))
knob(1, -7)
v1 = find()
check("the VEL knob changes this note's velocity in the project", v1[2] == 95 and [n for n in notes() if n[:2] != (4, 0)] == [n for n in b4 if n[:2] != (4, 0)], v1)
check("... and tells the engine", eng[-1][0] in ("add", "param"), eng[-1])
tick()
knob(3, -10)
v2 = find()
check("the PLAY knob changes its chance", v2[4] == 90, v2)
knob(2, 3)
check("the REP knob: 4 repeats", find()[3] == 4, find())

# ---- REP's readout and pop-up over the Drum page's own Event bar (Roi, 2026-12-31: it was not there) ----
UI = MEM + 0x56800 + 0x3F110 + 0x2C00 - 0xC0       # mutui.h struct mut_ui
BAR, POP = UI + 0x48, UI + 0x7C
popped = lambda: e.r8(POP + 0x30) == 0


def target(x, y):
    """the widget a touch reaches: stock's own hit test"""
    e.uc.mem_write(PT, struct.pack("<iii", x, y, 0))
    r.call(0x080AEB5E, V, PT, PT + 8)
    return e.r32(PT + 8) & 0xFFFFFFFF


def tap(x, y):
    w = target(x, y)
    e.uc.mem_write(PT, struct.pack("<ii", x, y))
    r.call(e.r32((e.r32(w) & 0xFFFFFFFF) + 16) & ~1, w, PT)
    r.call(e.r32((e.r32(w) & 0xFFFFFFFF) + 24) & ~1, w, PT)
    to_app()
    tick()
    tick()


tick()
others = lambda: [n for n in notes() if n[:2] != (4, 0)]
rest = others()
check("Drum, Event on, a step with a note: REP's readout is up and takes the tap", target(100, 8) == BAR, hex(target(100, 8)))
tap(100, 8)
check("a tap on it opens the pop-up", popped() and target(160, 100) == POP)
eng.clear()
tap(130, 160)
check("Triplet: written to this step's note, the engine told, the others as they were",
      find()[3] == 0x14 and any(x[0] == "add" for x in eng) and others() == rest, (hex(find()[3]), eng))
tap(160, 125)
check("Fade too, the pop-up stays", find()[3] == 0x54 and popped(), hex(find()[3]))
knob(2, 1)
check("the REP knob turns the count and keeps Triplet and Fade", find()[3] == 0x55 and popped(), hex(find()[3]))
knob(2, -1)
before, sel = notes(), e.r8(LANE + 2)
tap(20 + 40 * 2, 42)
check("a tap beside it (a pad's thumbnail) only shuts it: no note, lane or step changes", not popped() and notes() == before and (e.r8(LANE), e.r8(LANE + 2)) == (0, sel),
      (notes(), e.r8(LANE), e.r8(LANE + 2)))
tap(100, 8)
tap(100, 8)
check("REP again shuts it", not popped())
tap(100, 8)
step(4)                                            # beside: shut; then an empty step
step(6)
check("an empty step: no readout, no pop-up", not popped() and e.r8(BAR + 0x30) == 1)
step(4)
check("back on the note: the readout, not the pop-up", not popped() and e.r8(BAR + 0x30) == 0 and find()[3] == 0x54)
tap(100, 8)
button(0xCC)
tick()
check("Event off with it open: gone", not popped() and e.r8(BAR + 0x30) == 1)
button(0xCC)
tick()
tick()
check("Event on again: the readout only", not popped() and e.r8(BAR + 0x30) == 0)
tap(100, 8)
set_mode(0)
refresh()
tick()
tick()
check("KEYS / PADS picked with it open: the pop-up is gone", not popped())
set_mode(3)
refresh()
tick()
tick()
step(4)
check("DRUM again: no pop-up by itself", not popped() and find()[3] == 0x54)
button(0xCC)
tick()

# ---- save and load ----
r.call(0x08093ECC, pad, 0x8B, 2)                   # the store itself: the set handler would rebuild the pad's voice
knob(0, 7)
check("slice 7 on the lane before the save", pitches(0) == [42, 42], pitches(0))
want_p = pitches(0)
want = (notes(), get(store(0, 0), P_LEN), get(store(0, 0), P_LEN2))
res, xml, _, _ = r.save(e.sym["savexml"])
c = re.search(rb'<cell row="0" column="0" layer="1" seqsublayer="0"[^>]*>\s*<params[^>]*>', xml, re.S)
check("saved: PADS for stock (dispmode 0), drum 1 and both length words", res == 1 and c is not None and b'dispmode="0"' in c.group(0)
      and b'drum="1"' in c.group(0) and f'drumlen="{want[1]}"'.encode() in c.group(0) and f'drumlenb="{want[2]}"'.encode() in c.group(0),
      c.group(0) if c else xml[:300])
check("another project without Drum loads over it: PADS, no lengths", load(project(seq_xml(0, 0, 0), seq_xml(0, 0, 1))) == 1
      and [get(store(0, 0), p) for p in (P_DRUM, P_LEN, P_LEN2)] == [0, 0, 0])
check("the saved file loads: Drum, the lengths and every note (velocity, repeats, chance) are back", load(xml) == 1
      and get(store(0, 0), P_DRUM) == 1 and (notes(), get(store(0, 0), P_LEN), get(store(0, 0), P_LEN2)) == want and pitches(0) == want_p,
      ((notes(), get(store(0, 0), P_LEN), get(store(0, 0), P_LEN2)), want))
eng.clear()
e.uc.mem_write(REF, struct.pack("<IHH", 0x080CFBA4, 0x100, 0))
r.call(0x080985A0, APP, REF, 0)                    # what the load's upload runs for every cell and layer
check("the upload tells the engine this is a Drum sequence", [x[1:] for x in eng if x[2] == P_DRUM] == [(0x10000, P_DRUM, 1)],
      [x for x in eng if x[2] == P_DRUM])
refresh()
tick()
tick()
check("... and the drum view opens on it", e.r8(PAGE + 0x30) == 0)

print("\n%d failed" % fails)
sys.exit(1 if fails else 0)
