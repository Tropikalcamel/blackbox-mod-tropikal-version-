"""MUT on the Event bar (src/mutui2.c, bank 2) on the app's real data: tap, box, knobs 3 / 4, save and load.

The rig is test_drumapp.py's (its docstring says what is real and what is stubbed), on a plain sequence. Real here too:
stock's touch target search, the Event button, the bar's bind and layout, the strip's boxes, the BACK key's hook.
NOT run: the glass itself, the drawing primitives (what the readout writes is recorded), the engine's playing of it
(test_mut.py).
"""
import re
import struct
import sys

src = open("test_drumapp.py", encoding="utf-8").read()
cut = src.index('refresh()\ntick()\ntick()\ncheck("the drum view is up"')
exec(compile(src[:cut], "test_drumapp.py", "exec"))
print("---- MUT ----")
EV = '<seqevent step="{0}" type="note" chan="256" strtks="{1}" pitch="{2}" lentks="960" velocity="100"{3}/>'
STRIP = MEM + 0x56800 + 0x3F110
UI, BOX, CLEAR_BTN = STRIP + 0x2B40, STRIP + 28 + 4 * 0xB4 + 0x1310, STRIP + 28 + 2 * 0xB4
PACK = lambda off, ch: (off & 0x7F) << 7 | ch
plain = lambda **m: project(seq_xml(0, 0, 0, 'notesteplen="10" notestepcount="16"',
                                    EV.format(0, 0, 60, "") + EV.format(4, 3840, 64, m.get("mut", ""))), seq_xml(0, 0, 1))
texts, clears = [], []
e.stub(0x0808F23C, lambda: texts.append((e.cstr(e.arg(0)), *struct.unpack("<2i", e.uc.mem_read(e.arg(1), 8)), e.arg(2))), value=0)


def raw():
    l = store(0, 0) + 0x18
    h, n, _, _, po = struct.unpack("<5I", e.uc.mem_read(l, 20))
    pool = e.r32(po) & 0xFFFFFFFF if n else 0
    at = [pool + 0x18 * (e.r16(h + 2 * i) & 0x3FFF) for i in range(n)]
    return sorted((struct.unpack("<BBHIIIHHHH", e.uc.mem_read(a, 0x18)) for a in at), key=lambda x: x[3])


def mut(i=1):
    return raw()[i][9]


def select(i):
    ev = raw()[i]
    e.uc.mem_write(0x24079400, struct.pack("<BBHIIIHHHH", *ev))
    r.call(0x080AB004, PANEL, 0x24079400)
    tick()


def target(x, y):
    e.uc.mem_write(PT, struct.pack("<ii", x, y))
    e.w32(PT + 8, 0)
    r.call(0x080AEB5E, V, PT, PT + 8)
    return e.r32(PT + 8) & 0xFFFFFFFF


def wait(ms=500):
    """frame by frame: a gap over 150 ms counts as having left the page, which shuts every box by itself"""
    for _ in range(ms // 100):
        tick(100)


def tap_mut(ms=500):
    w = target(170, 8)
    if w:
        r.call(e.r32((e.r32(w) & 0xFFFFFFFF) + 16) & ~1, w, PT)
        r.call(e.r32((e.r32(w) & 0xFFFFFFFF) + 24) & ~1, w, PT)
    wait(ms)
    return w


def readout():
    texts.clear()
    e.uc.mem_write(0x2407A300, bytes([1, 1, 0, 0]) + struct.pack("<I", 0x2407A400))
    r.call(e.r32((e.r32(UI) & 0xFFFFFFFF) + 4) & ~1, UI, 0x2407A300)
    return texts[-1]


is_open = lambda: e.r8(BOX + 0x30) == 0
rows = lambda: tuple(e.cstr(BOX + 0x34 + 0xA0 * i + 0x34 + 0x31) for i in range(2))
hidden = lambda: e.r8(UI + 0x30) == 1

check("a plain project loads over it", load(plain()) == 1 and get(store(0, 0), P_DRUM) == 0 and [x[6] for x in raw()] == [60, 64], raw())
refresh()
tick()
tick()
check("Event off: no MUT", hidden())
button(0xCC)
tick()
check("Event on, no note picked: no MUT, no taps taken", e.r8(EVENT_ON) == 1 and hidden() and target(170, 8) != UI)
select(1)
check("a note picked: MUT is there and takes the tap", not hidden() and target(170, 8) == UI)
check("... VEL, REP and PLAY do not", all(target(x, 8) != UI for x in (20, 100, 280)))
vel = struct.unpack("<4i", e.uc.mem_read(PANEL + 0x318 + 0xF8, 16))
rep = struct.unpack("<4i", e.uc.mem_read(PANEL + 0x5F8 + 0xF8, 16))
play = struct.unpack("<4i", e.uc.mem_read(PANEL + 0x8D8 + 0xF8, 16))
t = readout()
check("it reads MUT: off, on VEL's line", t[0] == "MUT: off" and t[2] == vel[1], (t, vel))
check("the widest MUT (-24 100%) ends before PLAY's, starts after REP's", rep[0] + 6 * 6 <= t[1] and t[1] + 13 * 6 <= play[0] + play[2] - 10 * 6, (rep, t, play))

# ---- an idle page is not drawn again (the bar's own + 0x31 holds whatever the memory held) ----
FAKE_GUI = 0x2407B000
e.w32(0x24002E6C, FAKE_GUI)
marks = lambda: bytes(e.uc.mem_read(FAKE_GUI + 0x280 + 0x38, 2))
e.uc.mem_write(PANEL + 0x31, b"\xa5")
tick()
e.uc.mem_write(FAKE_GUI + 0x280 + 0x38, bytes(2))
for _ in range(5):
    tick()
check("five frames with nothing changed: no redraw asked", marks() == bytes(2), marks())

# ---- the box and the knobs ----
b4 = raw()
knob(3, -10)
knob(2, 1)
check("box shut: knob 3 is PLAY's, knob 4 is REP's, MUT untouched", (raw()[1][1], raw()[1][8], mut()) == (90, 2, 0), raw())
tap_mut()
check("a tap on MUT opens the box: 0 st over 0%", is_open() and rows() == ("0 st", "0%"), (is_open(), rows()))
check("... Clear's button is not lit, the readout is orange", e.r8(CLEAR_BTN + 0x96) == 0 and readout()[3] == 4)
eng.clear()
keep = raw()[1][:9]
knob(3, 3)
check("knob 3: +3, with a first chance of 50 %", mut() == PACK(3, 50) and rows() == ("+3 st", "50%"), (hex(mut()), rows()))
check("... told to the engine; nothing else of the note moves; the other note neither",
      eng and eng[-1][:3] == ("add", 0x10000, raw()[1][5]) and raw()[1][:9] == keep and raw()[0] == b4[0], (eng, raw()))
check("... and read on the bar, the page drawn again", readout()[0] == "MUT: +3 50%" and marks() == b"\x01\x01", (readout(), marks()))
knob(2, -2)
check("knob 4: 5 % a click", mut() == PACK(3, 40) and rows()[1] == "40%", (hex(mut()), rows()))
knob(2, 99)
knob(3, -99)
check("the ends: -24, 100 %", mut() == PACK(-24, 100) and readout()[0] == "MUT: -24 100%", (hex(mut()), readout()))
knob(3, 99)
check("... +24", mut() == PACK(24, 100))
knob(2, -99)
check("chance 0: off on the bar, the pitch kept in the box", readout()[0] == "MUT: off" and rows() == ("+24 st", "0%"), (readout(), rows()))
knob(2, 8)
knob(3, -21)
v = raw()[1][7]
knob(1, -5)
check("VEL still turns with the box open", raw()[1][7] == v - 5 and mut() == PACK(3, 40), raw()[1])

# ---- ways to shut it, and the lent box is never a Clear ----
select(0)
check("another note picked: the box shows its values", is_open() and rows() == ("0 st", "0%") and mut(0) == 0, rows())
select(1)
n = len(raw())
sent = []
e.stub(0x080BA9EC, lambda: sent.append("sel"), value=0)
for ident in (0x7E9, 0x7EA):
    button(ident)
    wait()
    check(f"a tap on its row {ident - 0x7E9}: shut, no note cleared", not is_open() and len(raw()) == n and not sent and not up, (sent, up))
    tap_mut()
    check("... opens again", is_open())
for k in (1, 2):                                     # the press, then BACK before the release
    e.uc.mem_write(MSG, struct.pack("<HHIHHiii", k, 0, 0x080CFBA4, 0, 0, 0x7EA, 0, 0))
    r.call(VMSG, V, MSG)
    if k == 1:
        e.uc.mem_write(0x24079500, struct.pack("<HH", 7, 0) + bytes(20))
        r.call(e.sym["ps_key"], APP, 0x24079500)
        tick()
        check("BACK shuts it", not is_open())
check("... the late release clears nothing", len(raw()) == n and not up, up)
tap_mut()
tap_mut()
check("a second tap on MUT shuts it", not is_open())
tap_mut()
button(0xCC)
wait()
check("Event off with the box open: shut, MUT gone", not is_open() and hidden())
button(0xCC)
tick()
select(1)
tap_mut()
button(0x7E4)
wait()
check("Clear tapped with the box open: shut", not is_open())
button(0x7E4)
wait()
check("... again: its own box, Sel / Seq, and knob 3 is PLAY's", is_open() and rows() == ("Sel", "Seq"), rows())
p = raw()[1][1]
knob(3, 1)
check("... (knob 3)", mut() == PACK(3, 40) and raw()[1][1] == p + 1, raw()[1])
tap_mut()
check("MUT tapped with Clear's box up: that one goes, MUT's comes", is_open() and rows() == ("+3 st", "40%"), rows())
tap_mut()

# ---- save and load ----
res, xml, _, _ = r.save(e.sym["savexml"])
check("saved: mut on that note only", res == 1 and re.findall(rb'mut="(\d+)"', xml) == [b"%d" % PACK(3, 40)], re.findall(rb"<seqevent[^>]*>", xml))
want = [x[:5] + x[6:] for x in raw()]
check("another project: no MUT", load(plain()) == 1 and [x[9] for x in raw()] == [0, 0])
check("the saved one again: every field of every note is back", load(xml) == 1 and [x[:5] + x[6:] for x in raw()] == want, (raw(), want))
check("a bad mut in a file is left out", load(plain(mut=' mut="65535"')) == 1 and mut() == 0, raw())

# ---- a Drum sequence, and the GEN page ----
load(xml)
refresh()
tick()
select(1)
tap_mut()
set_mode(3)
wait()
tick()
check("switched to DRUM with the box open: box and MUT gone, the drum view up", not is_open() and hidden() and e.r8(PAGE + 0x30) == 0)
set_mode(0)
tick()
tick()
select(1)
check("back on PADS: MUT is there", not hidden())
tap_mut()
button(0x27)                                      # FOL 1e: "..." opens the menu, its first row is GEN
button(0x28)
tick()
tick()
check("GEN opened: box and MUT gone", not is_open() and hidden())

print("\n%d failed" % fails)
sys.exit(1 if fails else 0)
