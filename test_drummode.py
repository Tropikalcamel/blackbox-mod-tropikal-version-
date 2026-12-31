"""Drum mode (batch 7): the mode list's 4th entry (seqmod.c drum_mode_*, patches/seqmod.py) and its view (drumpage2.c).

Real firmware runs for: the registration of the mode list (FUN_0808c158, bl @0x0808d364), the set handler FUN_0809fa50
with param 0xb7 on the real stores and note lists (test_seqmode.py's setup, on the sequencer image), the roll view built
by its own constructor, its header refresh (0x66) and tick (test_pianostrip.py's setup).
Stubbed: the engine's commands, the drawing primitives, the app's stores for the view part.
NOT run: the glass, the app routing the list's pick to the set handler, saving (savexml writes every registered store
entry), stock 3.1.9 opening such a project.
"""
import contextlib
import io
import os
import struct
import sys

os.environ.setdefault("BANK2_NEW", "1")
IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
P_DRUM, DRUM = 0x17A, 3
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


# ---- the set handler ----
g = setup("test_seqmode.py", "# --- stock behaviour kept", [("0x86, 0xB9)", "0x86, 0xB9, 0x17A)")])
e, R, C = g["e"], g["R"], g["C"]
store = g["layer_addr"](R, C, 0)
state = lambda: (g["mode_of"](R, C), g["get_param"](store, P_DRUM))


def shown():
    e.call(e.sym["drum_mode_get"], store, 0xB7)
    return e.uc.reg_read(__import__("unicorn.arm_const", fromlist=["x"]).UC_ARM_REG_R0)


g["reset"]()
g["fill"](R, C, g["PADS_NOTES"])
want = g["cell_notes"](R, C)
check("a new sequence: PADS, not Drum", state() == (0, 0) and shown() == 0, (state(), shown()))
g["switch"](R, C, DRUM)
check("DRUM picked: stock's mode stays PADS (0), our flag is 1, the button reads DRUM", state() == (0, 1) and shown() == DRUM, (state(), shown()))
check("... the Pads notes stay, in every pattern", g["cell_notes"](R, C) == want)
check("... the engine never hears a mode 3", all(not (p == 0xB7 and v == 3) for _, p, v in g["engine"]), g["engine"])
check("... the other sequences are not touched", g["get_param"](g["layer_addr"](0, 0, 0), P_DRUM) == 0)
g["switch"](R, C, DRUM)
check("DRUM picked again: still Drum, notes kept", state() == (0, 1) and g["cell_notes"](R, C) == want)
g["switch"](R, C, 0)
check("back to PADS: the flag goes, the notes stay", state() == (0, 0) and shown() == 0 and g["cell_notes"](R, C) == want)
g["switch"](R, C, DRUM)
g["switch"](R, C, 1)
check("DRUM -> KEYS: as PADS -> KEYS, the notes are cleared, the flag goes", state() == (1, 0) and shown() == 1
      and g["cell_notes"](R, C) == [[], [], [], []], (state(), shown()))
g["switch"](R, C, DRUM)
check("KEYS -> DRUM again: the notes come back, as they do for PADS (seqmode.c)", state() == (0, 1)
      and g["sort"](g["cell_notes"](R, C)) == g["sort"](want), state())
g["switch"](R, C, 2)
check("DRUM -> MIDI: the flag goes", state() == (2, 0) and shown() == 2)

# ---- the registered list ----
img = open(IMG, "rb").read()
from emu import Emu  # noqa: E402
r = Emu(IMG, "out/cave.elf")
for a in (0x38800000, 0x58024000):
    r.uc.mem_map(a, 0x1000)
r.uc.mem_map(0xC0000000, 0x100000)
r.w32(0x2400008C, 0x24060000)                    # stock's heap (the registry's tables)
r.w32(0x24000088, 0x24078000)
r.call(0x0808C158, struct.unpack_from("<I", img, 0x08097820 - 0x08040000)[0], count=200_000_000)
R0 = __import__("unicorn.arm_const", fromlist=["x"]).UC_ARM_REG_R0
r.call(0x0808E278, 0xB7)
names = r.uc.reg_read(R0)
r.call(0x0808E2A4, 0xB7)
n = r.uc.reg_read(R0)
got = [r.cstr(r.r32(names + 4 * i)) for i in range(min(n, 8))]
check("the mode list as the header's pop-up asks for it: PADS, KEYS, MIDI, DRUM, EUCL, MELO", got == ["PADS", "KEYS", "MIDI", "DRUM", "EUCL", "MELO"], (n, got))

# ---- the view ----
g = setup("test_pianostrip.py", 'check("a later frame does not build again"')
e, V, ROLL, MSG = g["e"], g["V"], g["R"], g["MSG"]
P = {0xB7: 0, P_DRUM: 0, 0xC0: 0, 0x86: 16, 0x85: 10, 0x88: 0}
CELL = 0x24021C88
e.stub(0x08097CE8, lambda: None, value=CELL)
e.stub(0x08093E9C)
e.stubs[0x08093E9C] = lambda: e.ret(P.get(e.arg(1), 0))
e.uc.mem_write(CELL + 0x18, bytes(20))
e.uc.mem_write(V + 0xB490, struct.pack("<IHH", 0x080CFBA4, 0x100, 0))
DRUMB = g["SDRAM"] + ((0x56800 + 0x37800 + 0x1000 - (4 + 60 * 36)) & ~7) - 0x100
PAGE = DRUMB + 8
NEXT, HID = 0x20, 0x30


def kids():
    out, c = [], e.r32(V + 0x18) & 0xFFFFFFFF
    while c:
        out.append((c, e.r8(c + HID)))
        c = e.r32(c + NEXT) & 0xFFFFFFFF
    return out


g["tick"]()
before, edit = kids(), e.r8(V + 0xB8BC + HID)
check("PADS: no drum page is built, the roll is up", PAGE not in [k for k, _ in before] and e.r8(ROLL + HID) == 0)
P[P_DRUM] = 1
g["tick"]()
now = dict(kids())
label = lambda: e.cstr(V + 0xB8BC + 0x65)
check("Drum: the page is up (0, 0, 320, 182), the roll and the strip hidden, the header button reads \"...\" (FOL 1e)",
      now.get(PAGE) == 0 and struct.unpack("<4i", e.uc.mem_read(PAGE + 4, 16)) == (0, 0, 320, 182) and e.r8(ROLL + HID) == 1
      and all(now[g["BTN"] + i * 0xB4] for i in range(4)) and label() == "...", (now.get(PAGE), label()))
check("... it is the last child: stock's lists open over it", kids()[-1][0] == PAGE)
g["tick"]()
check("... one page, however many frames", [k for k, _ in kids()].count(PAGE) == 1)
check("... and the \"...\" menu's first row reads CLR (the row's label follows a frame later)", e.cstr(V + 0xBC10 + 0x34 + 0x65) == "CLR", e.cstr(V + 0xBC10 + 0x34 + 0x65))
GENP = g["STRIP"] + 0x2940                        # struct gen_page: magic, widget[13], view, seq, seen, kids, open
e.w32(g["TICKS"], 39990)                       # a frame just before: the page has been on screen
g["tick"]()
g["tap"](0x27, 40000)                           # FOL 1e: "..." opens the menu, its first row is CLR
g["tap"](0x28, 40010)
g["tick"]()
CLR = g["MENU"] + 0x1310                         # the strip's Clear box, lent
item = lambda i: e.cstr(CLR + 0x34 + 0xA0 * i + 0x65)
check("a tap on CLR: its box, Pad 1 and All, over the page; no GEN page, no EDIT menu", e.r8(CLR + HID) == 0 and (item(0), item(1)) == ("Pad 1", "All")
      and e.r8(GENP + 72) == 0 and e.r8(V + 0xBC10 + HID) == 1 and kids()[-1][0] == PAGE, (item(0), item(1)))
g["tap"](0x27, 40060)
g["tap"](0x28, 40070)
g["tick"]()
check("... again: shut, the button up", e.r8(CLR + HID) == 1 and e.r8(V + 0xB8BC + 0x96) == 0)
g["tap"](0x27, 40120)
g["tap"](0x28, 40130)
g["tick"]()
P[P_DRUM] = 0                                    # Drum left with the box open
g["tick"]()
check("Drum left with the box open: it does not stay as the strip's Clear", e.r8(CLR + HID) == 1)
g["tap"](g["ID"] + 2, 42000)
check("... whose own box reads Sel and Seq", e.r8(CLR + HID) == 0 and (item(0), item(1)) == ("Sel", "Seq"), (item(0), item(1)))
g["tap"](g["ID"] + 2, 43000)
P[P_DRUM] = 1
g["tick"]()
# Event: stock's bar on the selected step's note
PANEL = V + 0x10D30
POOL, HANDS, PO = 0x2407B400, 0x2407B000, 0x2407B200
for j, (st, chan, nid, vel) in enumerate([(0, 0x100, 501, 90), (0, 0x101, 502, 80), (960, 0x100, 503, 70)]):
    e.uc.mem_write(POOL + 0x18 * j, struct.pack("<BBHIIIHHHH", 1, 0, chan, st, 240, nid, 0, vel, 0, 0))
    e.uc.mem_write(HANDS + 2 * j, struct.pack("<H", j))
e.w32(PO, POOL)
e.uc.mem_write(CELL + 0x18, struct.pack("<5I", HANDS, 3, 0, 0, PO))
bound, freed, knobs = [], [], []
e.stub(0x080AB004, lambda: bound.append((e.arg(0), e.r32(e.arg(1) + 0xC))))
e.stub(0x080AB034, lambda: freed.append(e.arg(0)))
e.stub(0x080C130C, lambda: knobs.append(e.r32(e.arg(1) + 12)), value=0)


def knob(k):
    knobs.clear()
    e.uc.mem_write(MSG, struct.pack("<HHIIIi", 0x32, 0, 0x080CFBA4, 0, k, 400) + bytes(8))
    e.call(e.sym["ps_note"], V, MSG, count=50_000_000)
    return list(knobs)


g["tick"]()
check("Event off: the four knobs do not reach the hidden roll", [knob(k) for k in range(4)] == [[]] * 4)
g["tap"](0xCC, 41000)
g["tick"]()
check("Event on: stock's bar is up, on step 1's note of pad 1 (not pad 2's at the same step)",
      e.r8(PANEL + HID) == 0 and bound and bound[-1] == (PANEL, 501), (e.r8(PANEL + HID), bound))
for a in (0x0804C798, 0x080B5758):
    e.stub(a)
check("... and its three knobs are stock's; the first, free there, is the step's note (ours)", [knob(k) for k in range(4)] == [[], [1], [2], [3]])
g["tick"]()                                      # the turned knob's label lights: one more
n = len(bound)
g["tick"]()
check("... bound once, not every frame", len(bound) == n)
e.uc.mem_write(PAGE + 139, bytes([4]))            # step 5 selected
g["tick"]()
check("another step: its note", bound[-1] == (PANEL, 503), bound)
freed.clear()
e.uc.mem_write(PAGE + 139, bytes([1]))
g["tick"]()
check("an empty step: the bar shows no note", freed == [PANEL])
g["tap"](0xCC, 42000)
g["tick"]()
check("Event off again: the bar is gone", e.r8(PANEL + HID) == 1 and e.r8(ROLL + HID) == 1)
for a in (0x080AB004, 0x080AB034, 0x080C130C):
    e.stubs.pop(a)
P[P_DRUM] = 0
g["tick"]()
now = kids()
g["tick"]()
check("the header button reads \"...\" and its first row GEN again", label() == "..." and e.cstr(V + 0xBC10 + 0x34 + 0x65) == "GEN", (label(), e.cstr(V + 0xBC10 + 0x34 + 0x65)))
check("back to PADS: the page hidden, every other child as it was", dict(now)[PAGE] == 1
      and [k for k in now if k[0] != PAGE] == before and e.r8(V + 0xB8BC + HID) == edit)
P[0xB7], P[P_DRUM] = 1, 1
g["tick"]()
check("a KEYS sequence with a stray flag: stock's roll", dict(kids())[PAGE] == 1 and e.r8(ROLL + HID) == 0)
P[0xB7] = 0
g["tick"]()
e.w32(DRUMB, 0)                                  # a warm restart: boot clears the block's word, the view is built anew
e.call(0x080C04DC, V, count=50_000_000)
e.uc.mem_write(V + 0xB490, struct.pack("<IHH", 0x080CFBA4, 0x100, 0))
e.w32(g["STRIP"], 0)
g["tick"]()
g["tick"]()
check("after a warm restart the page is built again", dict(kids()).get(PAGE) == 0)

print("\n%d failed" % fails)
sys.exit(1 if fails else 0)
