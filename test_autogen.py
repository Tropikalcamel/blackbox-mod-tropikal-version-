"""Automate, GEN, Drum and Euclid taking turns on the note page (AUT 1b.3).

Why: on AUT 1b.2 choosing AUTO in the "..." menu while an Automate screen was up made the page forget what it had
hidden, so Back left everything under the header black until a power cycle; and GEN chosen there did not show
(Roi, 2026-12-31: "GEN engine is broken .. black screen").
Real firmware runs for: test_drumapp.py's rig (loader, set handler, dispatcher, the roll view), touches through
stock's target search and the widgets' own handlers, the "..." menu and the mode list, the refresh, our pages.
Stubbed: the engine's commands, the app -> view queue, the undo copy, the drawing.
NOT run: the unit, the audio task beside it.
"""
import contextlib
import io
import os
import random
import struct
import sys

os.environ.setdefault("BANK2_NEW", "1")
src_ = open("test_drumapp.py", encoding="utf-8").read()
with contextlib.redirect_stdout(io.StringIO()):
    exec(compile(src_[:src_.index("def button(i):")], "test_drumapp.py", "exec"))
assert not fails, "test_drumapp.py's setup"
e.stub(0x08098254)                                 # the undo copy: its buffers are not built here
PGA, GP = MEM + 0x56800 + 0x43E00 + 0x40, MEM + 0x56800 + 0x3F110 + 0x2940
HEADER, MENU, MODES, H = V + 0xB4A4, V + 0xBC10, V + 0xE2D0, 0x30
cur = [0x100]
e.w32(0x2400008C, 0xC2A00000)                      # stock's heap with room for the rows (their block is taken at the first AUTO)
e.w32(0x24000088, 0xC4000000)


def kids():
    out, c = [], e.r32(V + 0x18) & 0xFFFFFFFF
    while c:
        out.append(c)
        c = e.r32(c + 0x20) & 0xFFFFFFFF
    return out


shown = lambda: [c for c in kids() if not e.r8(c + H)]
auto_up = lambda: e.r8(PGA + 70) != 0
gen_up = lambda: e.r8(GP + 73) != 0


def ticks(n=3, gap=10):
    for i in range(n):
        to_app()
        tick(gap if i == 0 else 10)


def refresh_():
    e.uc.mem_write(MSG, struct.pack("<HHIHHiii", 0x66, 0, 0x080CFBA4, cur[0], 0, 1, 0, 0))
    r.call(VNOTE, V, MSG)


def tap(x, y):
    e.uc.mem_write(PT, struct.pack("<iii", x, y, 0))
    r.call(0x080AEB5E, V, PT, PT + 8)
    w = e.r32(PT + 8) & 0xFFFFFFFF
    if w:
        vt = e.r32(w) & 0xFFFFFFFF
        for slot in (16, 24):
            r.call(e.r32(vt + slot) & ~1, w, PT)
    ticks()


def dots(row):                                     # "..." and one of its rows
    tap(247, 200)
    tap(220, 147 - 35 * row + 15)


def mode(k):                                       # the header's mode button and a row of its list
    if e.r8(HEADER + H) == 0:
        tap(140, 200)
        tap(160, 148 - 28 * k + 13)
        refresh_()
        ticks()


def back():                                        # Automate's own Back box, or the BACK key on GEN
    if auto_up():
        for _ in range(2):                         # curve or picker: to the table first
            if auto_up():
                tap(300, 15)
    elif gen_up():
        r.call(e.sym["gen_back_b2"], MEM)
        ticks()


def seq():
    cur[0] ^= 1
    e.uc.mem_write(V + 0xB490, struct.pack("<IHH", 0x080CFBA4, cur[0], 0))
    ticks()


auto = lambda: dots(3) if e.r8(HEADER + H) == 0 else None
gen = lambda: dots(0) if e.r8(HEADER + H) == 0 else None
leave = lambda: ticks(3, 2000)                     # another page for two seconds
ticks()
mode(1)
plain = shown()
check("a KEYS sequence shows the header, the roll and the strip", HEADER in plain and V + 0x38 in plain and len(plain) > 4, [hex(c) for c in plain])
auto()
check("AUTO in the menu opens Automate", auto_up() and PGA in shown())
auto()
check("AUTO again: still Automate", auto_up() and PGA in shown())
back()
check("Back: the note page is back as it was, not black", shown() == plain and not auto_up(), [hex(c) for c in shown()])
auto()
gen()
check("GEN chosen over Automate: GEN is what shows", gen_up() and not auto_up() and shown() == [GP + 4], [hex(c) for c in shown()])
back()
check("BACK from GEN: the note page as it was", shown() == plain, [hex(c) for c in shown()])

ACT = {"auto": auto, "gen": gen, "back": back, "leave": leave, "seq": seq, "seq+leave": lambda: (seq(), leave()),
       "PADS": lambda: mode(0), "KEYS": lambda: mode(1), "MIDI": lambda: mode(2), "DRUM": lambda: mode(3),
       "EUCLID": lambda: mode(4), "MELODIC": lambda: mode(5)}
for seed in (1, 2, 5):
    rnd, hist, bad = random.Random(seed), [], ""
    for _ in range(90):
        a = rnd.choice(list(ACT))
        hist.append(a)
        try:
            ACT[a]()
        except Exception as x:
            bad = f"{type(x).__name__} {x}"
            break
        v = shown()
        if not v or v == [HEADER] or (HEADER in v) == gen_up() or (auto_up() and gen_up()):
            bad = [hex(c) for c in v]
            break
    check(f"90 turns in a random order ({seed}): there is always a page, the header everywhere but on GEN", not bad, (hist[-10:], bad))
print(f"{fails} failure(s)")
sys.exit(1 if fails else 0)
