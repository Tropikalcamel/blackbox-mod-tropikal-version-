"""Which page is up after a change of sequence: GEN, Euclid, Drum and the roll (genpage2.c, euclidpage2.c, drumpage2.c).

Found on the unit with FEU 1c (2026-12-31):
 1. a sequence left on GEN came back on its KEYS roll when it was picked in the header's sequence box (no gap between frames);
 2. a Euclid sequence entered from SEQS after one left on GEN had no header (GEN had hidden it, and does not tick there).
Real firmware runs for the roll view, its tick, and in the last part stock's own change of view (set the sequence, swap the
view, message 0x66). Stand-ins: the cells' mode parameters, the drawing. NOT run: the glass, the touch on the sequence box.
"""
import contextlib
import io
import os
import struct
import sys

os.environ.setdefault("BANK2_NEW", "1")
src = open("test_genpage.py", encoding="utf-8").read()
G = {"__name__": "pagereturn"}
CUT = "e.stubs[0x08099504] = keys_get"
with contextlib.redirect_stdout(io.StringIO()):
    exec(compile(src[:src.index(CUT) + len(CUT)], "test_genpage.py", "exec"), G)
from unicorn.arm_const import UC_ARM_REG_R0  # noqa: E402
e, V, MSG = G["e"], G["V"], G["MSG"]
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  [{detail}]"))
    fails += 0 if ok else 1


EUCP = 0xC0000000 + 0x56800 + 0x3C800 + 0x160       # struct euc_page (the repeat block's tail): its widget is first
HID, ROLL, HEAD = 0x30, V + 0x38, V + 0xB4A4
GEN, EUC, KEYS, DRUM = 0x100, 0x101, 0x102, 0x103   # four sequences, one of each
mode = {}


def cell(ident):
    e.uc.mem_write(MSG + 0x80, struct.pack("<IHH", 0, ident, 0))
    e.call(0x08097CE8, 0x24020088, MSG + 0x80, 0, count=2_000_000)
    return e.uc.reg_read(UC_ARM_REG_R0)


for ident, m in ((GEN, (1, 0)), (EUC, (0, 2)), (KEYS, (1, 0)), (DRUM, (0, 1))):
    mode[cell(ident)] = dict(zip((0xB7, 0x17A), m))
e.stub(0x08093E9C, lambda: e.ret(mode.get(e.arg(0), {}).get(e.arg(1), G["PARAMS"].get(e.arg(1), 0))))
clock = [30000]


def go(n=3):
    for _ in range(n):
        clock[0] += 40
        G["frame"](clock[0])


def up():                                           # what is on the glass
    s = {c for c in G["kids"]() if not e.r8(c + HID)}
    page = "GEN" if G["WIDGET"] in s else "EUC" if EUCP in s else "ROLL" if ROLL in s else "DRUM" if s - {HEAD} else "NOTHING"
    return page, HEAD in s


def box(ident):                                     # picked in the header's sequence box: the same view, no gap
    G["seq"](ident)
    go()
    return up()


def seqs(ident):                                    # by the SEQS page: the roll does not tick for a while
    clock[0] += 1000
    return box(ident)


def back():
    clock[0] += 10
    G["key"](0x07, clock[0])
    go()


def gen():
    G["g"]["tap"](0x27, clock[0] + 5)
    G["g"]["tap"](0x28, clock[0] + 10)
    clock[0] += 10
    go()


check("a KEYS sequence: its roll", box(GEN) == ("ROLL", True), up())
gen()
check("GEN opened on it", up() == ("GEN", False), up())
check("SEQS, a KEYS sequence: the roll", seqs(KEYS) == ("ROLL", True), up())
check("the sequence box, back to the first: GEN again, not KEYS", box(GEN) == ("GEN", False), up())
check("SEQS, the Euclid sequence: its page with the header", seqs(EUC) == ("EUC", True), up())
check("the sequence box, the GEN one: GEN", box(GEN) == ("GEN", False), up())
check("SEQS, the Drum sequence: its page with the header", seqs(DRUM) == ("DRUM", True), up())
check("the sequence box, Euclid: page and header", box(EUC) == ("EUC", True), up())
check("SEQS, the same Euclid again: page and header", seqs(EUC) == ("EUC", True), up())
check("the sequence box, the KEYS one: the roll", box(KEYS) == ("ROLL", True), up())
check("SEQS, the GEN one: GEN", seqs(GEN) == ("GEN", False), up())
back()
check("BACK: the roll", up() == ("ROLL", True), up())
check("... and it stays on the roll: over KEYS by the box", box(KEYS)[0] == "ROLL" and box(GEN) == ("ROLL", True), up())
check("... over Euclid by the box", box(EUC) == ("EUC", True) and box(GEN) == ("ROLL", True), up())
check("... by SEQS", seqs(KEYS)[0] == "ROLL" and seqs(GEN) == ("ROLL", True), up())

# ---- the same with stock's own change of view ----
CONT, REF, M = 0x70020000, 0x70020100, 0x70020200
e.uc.mem_map(CONT, 0x1000)
e.w32(CONT + 52, V)


def stock(ident):
    clock[0] += 1000
    e.uc.mem_write(REF, struct.pack("<IHH", 0x080CFBA4, ident, 0))
    e.call(0x080BFE34, V, REF, count=50_000_000)
    e.call(0x080AB4FC, CONT, V, count=50_000_000)
    e.uc.mem_write(M, struct.pack("<HHIHHIII", 0x66, 0, 0x080CFBA4, ident, 0, 0, 0, 0))
    e.call(0x080C130C, V, M, count=50_000_000)
    go()
    return up()


gen()
check("stock's change of view, GEN to Euclid: page and header", up()[0] == "GEN" and stock(EUC) == ("EUC", True), up())
check("... to GEN", stock(GEN) == ("GEN", False), up())
check("... to KEYS, then the box to GEN", stock(KEYS) == ("ROLL", True) and box(GEN) == ("GEN", False), up())

print("FAILS", fails)
sys.exit(1 if fails else 0)
