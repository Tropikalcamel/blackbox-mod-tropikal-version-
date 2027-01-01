"""The Automate screens over stock's real code (AUT 1b.2), under Unicorn.

Why: AUT 1b.1 restarted on the unit when Automate was used (Roi, 2026-12-31). The picker asks stock's page builder
FUN_08098D40 for a pad page's ids into a list on our stack; test_autopage.py stubs that call, so nobody saw that for a
sample pad stock also writes 8 bytes at list + 0x248 (strd @0x0809913c), past the 568 bytes we gave it: the return
address was overwritten and the unit jumped to nowhere.
Real firmware runs for: the roll view and its "..." menu (test_dots.py's setup), touches through stock's target search,
the heap's allocator on a 64 MB pool, the page builder with its class dispatch and tables, the setting registry, the
drawing down to the rectangle fill, the three screens. SDRAM and the page's state are junk first.
Stubbed: the rectangle fill (recorded), the app's setting reads and sequence cell lookup, the mod slot walk
(FUN_08094A30: none), the pads' class call (answers the class asked for here).
NOT run: the unit, the audio task beside it, the app's queue.
"""
import contextlib
import io
import os
import struct
import sys

os.environ["BANK2_NEW"] = "1"
src = open("test_dots.py", encoding="utf-8").read()
with contextlib.redirect_stdout(io.StringIO()):
    exec(compile(src[:src.index('check("the menu is shut and its rows are GEN')], "test_dots.py", "exec"))
assert not G["fails"], "test_dots.py's setup"
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  [{detail}]"))
    fails += 0 if ok else 1


def runs(name, fn):
    """a fault here is what restarts the unit; nothing after it can be trusted, so stop"""
    try:
        return fn()
    except Exception as x:
        check(name, False, f"{type(x).__name__} {x}")
        print(f"{fails} failure(s)")
        sys.exit(1)


PGA, PTR = SDRAM + 0x56800 + 0x43E00 + 0x40, SDRAM + 0x56800 + 0x37730
e.uc.mem_map(SDRAM + 0xB0000, 0x4000000 - 0xB0000)
e.uc.mem_write(PGA, bytes(4) + b"\xa5" * 0xBC)                    # master_alloc clears the first word only
e.w32(PTR, 0)
e.uc.mem_write(0xC3FF0000, b"\xa5" * 0x10000)
e.w32(0x2400008C, SDRAM + 0x2A00000)
e.w32(0x24000088, 0xC4000000)
e.w32(0x24002E7C, 0)
for a in (0x0808EA22, 0x0808E994, 0x0808EA7E, 0x0808F23C, 0x080AEAF8):
    e.stubs.pop(a, None)
CANVAS, CTX, BUF = 0x70000000, 0x70000100, 0x70001000
e.uc.mem_map(CANVAS, 0x14000)
e.uc.mem_write(CANVAS, struct.pack("<IHHBB", BUF, 320, 240, 5, 1) + bytes(6))
fills = []
e.stub(0x08041C68, lambda: fills.append(struct.unpack("<4H", e.uc.mem_read(e.arg(2) + 4, 8))))
e.call(0x0808C158, struct.unpack_from("<I", img, 0x08097820 - 0x08040000)[0], count=200_000_000)      # the registry

CLASS, MODE_OF = {"v": 0x4C}, {"v": 0}
CODE, VT = 0x70018200, 0x70018240
e.uc.mem_write(CODE, struct.pack("<HH", 0x4770, 0x4770))
e.w32(VT, CODE | 1)
e.stub(CODE, lambda: e.ret(CLASS["v"]))
for r in range(4):
    for c in range(5):
        e.w32(APPB + 0x1840 + r * 0xF0 + c * 0x30, VT)
e.stub(0x08094A30, lambda: e.ret(0))
e.stub(0x08093E9C, lambda: e.ret(MODE_OF["v"] if e.arg(1) == 0x8B else 32 if e.arg(1) == 0x5D else LAYER["v"] if e.arg(1) == 0xC0 else 0))
e.uc.mem_write(V + 0xB49C, struct.pack("<H", 0x11))


def draw():
    fills.clear()
    for ctx in ((1, 1), (0, 1)):
        e.uc.mem_write(CTX, bytes([*ctx, 0, 0]) + struct.pack("<I", CANVAS))
        e.call(e.r32((e.r32(V) & 0xFFFFFFFF) + 4) & ~1 & 0xFFFFFFFF, V, CTX, count=200_000_000)


def tap(x, yd):
    touch(x, 240 - yd, now())
    frame(now())
    draw()


screen = lambda: e.r8(PGA + 70)
pool = lambda: e.r32(PTR) & 0xFFFFFFFF
used = lambda: e.r16(pool() + 4)
row = lambda i: bytes(e.uc.mem_read(pool() + 8 + 16 * i, 16))
knob_ = lambda k, d: (knob(k, d, now()), frame(now()), draw())

frame(now())
runs("open", lambda: (touch(*centre(EDIT), now()), frame(now()), touch(*centre(item(3)), now()), frame(now()), draw()))
check("AUTO in the menu opens the table, drawn by stock's code", screen() == 1 and len(fills) > 20, (screen(), len(fills)))
check("the pool comes from stock's own heap", 0xC3FF0000 < pool() < 0xC4000000, hex(pool()))
check("row 0, the rubato row, is there from the start", used() == 1 and row(0)[4] == 1 and row(0)[13] == 0, (used(), row(0).hex()))

for lay in (1, 2, 3, 0):
    LAYER["v"] = lay
    runs("another pattern", lambda: (frame(now()), draw()))
check("A .. D looked at: each has its row 0, and an untouched one is given back", used() == 1, used())

TABS = ["Main", "Sound", "LFO", "Env 2", "FX", "Sends", "Macros"]
# class 0x4c = a sample pad (modes 0 .. 3), 0x16 = the other one stock lists
for cls, modes in ((0x4C, (0, 1, 2, 3)), (0x16, (0,))):
    for m in modes:
        CLASS["v"], MODE_OF["v"] = cls, m
        name = f"class {cls:#x} mode {m}"
        runs(f"{name}: Add", lambda: tap(20, 225))
        check(f"{name}: Add opens the picker", screen() == 3, screen())
        for g_, t in enumerate(TABS):
            runs(f"{name}: the tab {t} is listed and drawn", lambda: tap(20, 78 + 19 * g_ + 5))
            runs(f"{name}: a parameter of {t} is lit by touch", lambda: tap(200, 80))
            runs(f"{name}: the knobs walk {t}", lambda: (knob_(1, 60), knob_(1, -60)))
        runs(f"{name}: Back", lambda: tap(300, 225))
        check(f"{name}: all seven tabs, and Back to the table", screen() == 1, screen())
CLASS["v"], MODE_OF["v"] = 0x4C, 0

# rows from real tabs, then the curve of each
for g_, y in ((0, 80), (1, 99), (5, 80), (6, 80)):
    runs("add a row", lambda: (tap(20, 225), tap(20, 78 + 19 * g_ + 5), tap(200, y), tap(20, 225)))
check("four parameters became rows 1 .. 4 beside row 0", used() == 5 and screen() == 1, (used(), screen()))
for i in range(5):
    runs("open a row", lambda: (tap(100, 80 + 25 * i), tap(120, 225)))
    check(f"row {i}: Open shows its curve", screen() == 2 and e.r8(PGA + 72) == i, (screen(), e.r8(PGA + 72)))
    runs("draw", lambda: (tap(160, 100), tap(300, 180), tap(120, 225), tap(20, 225)))
    runs("all eight knobs", lambda: [knob_(k, d) for side in (40, 200) for _ in (tap(side, 200),) for k in range(1, 4) for d in (3, -3)])
    runs("Table", lambda: tap(300, 225))
# the ticker (AUT 1c): the overlay layer alone, from what the audio task wrote into the pool
LIVE = pool() + 8 + 32 * 16 + 32 * 512
KEY_ = e.r16(PGA + 68)
LEN = e.r8(PGA + 75)


def over(step, frac=0, on=2, key=None, heard=None):
    e.uc.mem_write(LIVE, struct.pack("<IHBBBBBBBBH", 0x24060000, KEY_ if key is None else key, LEN, step, frac, on, 0, 0, step if heard is None else heard, frac, 0))
    e.uc.mem_write(PGA + 0x32, bytes(1))
    frame(now())
    dirty = e.r8(PGA + 0x32)
    fills.clear()
    e.uc.mem_write(CTX, bytes([0, 1, 0, 0]) + struct.pack("<I", CANVAS))
    e.call(e.r32((e.r32(PGA) & 0xFFFFFFFF) + 4) & ~1, PGA, CTX, count=50_000_000)
    return dirty, list(fills)


check("the pattern here is 32 steps", LEN == 32, LEN)
d, f = over(8)
check("table: one line over the thumbnails of the five rows, a quarter of the way", d and f == [(2, 25, 255, 139), (2, 100, 255, 39)], (d, f))
draw_ = (fills.clear(), e.uc.mem_write(CTX, bytes([1, 1])), e.call(e.r32((e.r32(PGA) & 0xFFFFFFFF) + 4) & ~1, PGA, CTX, count=200_000_000))
check("... a whole draw puts the line on last, over the page", fills[-1] == (2, 100, 255, 39), fills[-1])
d, f = over(8, heard=16)
check("under rubato row 0's line is at the step heard, the others' where the rows read", d and f == [(2, 25, 275, 139), (2, 100, 255, 39)], (d, f))
over(8)
d, f = over(8)
check("... nothing moved: no new drawing asked for", not d, d)
d, f = over(8, key=KEY_ + 1)
check("... another pattern playing: no ticker here", f == [], f)
d, f = over(8, on=0)
check("... stopped: gone", f == [], f)
runs("open a row", lambda: tap(120, 225))
d, f = over(8, 128)
check("curve, steps 1-16: the line at step 9 and a half, and the mark on the bar", (2, 95, 170, 53) in f and len(f) == 2, f)
d, f = over(8, 128, heard=2)
check("... of row 1 .., not where the bent steps are", (2, 95, 170, 53) in f or e.r8(PGA + 72) == 0, (f, e.r8(PGA + 72)))
d, f = over(20)
check("curve, step 21 is on the next page: only the mark on the bar", len(f) == 1 and f[0][:2] == (6, 3), f)
runs("the next page", lambda: tap(300, 82))
d, f = over(20)
check("... there the line is at its fifth step", (2, 95, 80, 53) in f, f)
over(0, on=0)
runs("Table", lambda: tap(300, 225))

runs("Back", lambda: tap(300, 225))
check("Back leaves Automate", screen() == 0, screen())
check("every rectangle fits the screen", all(x + w <= 320 and y + h <= 240 for w, h, x, y in fills), fills[:3])
print(f"{fails} failure(s)")
sys.exit(1 if fails else 0)
