"""REP (src/rep.h): a note's repeats - the plan of its hits (ratchet.c rep_plan), Rise's soft first hit, the pop-up on the
Event bar (src/repui2.c) and save / load. The rig is test_mutui.py's (its docstring says what is real, what is stubbed).
NOT run: the drawing (preview.py --page mut), GEN's hits through their own player (test_gen_live.py), the sound.
"""
import re
import struct
import sys

import emu

src = open("test_mutui.py", encoding="utf-8").read()
exec(compile(src[:src.index("# ---- an idle page is not drawn again")], "test_mutui.py", "exec"))
print("---- REP ----")
STRAIGHT, TRIPLET, DOTTED, BOUNCE = range(4)
FLAT, FADE, RISE = range(3)
F = lambda n, t=0, s=0: n | t << 4 | s << 6
OUT = 0x2407C000


def plan(f, whole=960, gated=None, vel=100):
    e.uc.mem_write(emu.STACK, struct.pack("<I", vel))          # the 5th argument
    e.call(e.sym["rep_plan"], OUT, f, whole, whole if gated is None else gated)
    n = e.r32(OUT)
    b = bytes(e.uc.mem_read(OUT + 4, 108))
    return n, struct.unpack("<12i", b[:48])[:n], struct.unpack("<12i", b[48:96])[:n], tuple(b[96:96 + n])


# ---- the plan ----
check("one hit (0 and 1), whatever the kind: the note as it is", all(plan(F(n, t, s), 960, 700) == (1, (0,), (700,), (100,))
      for n in (0, 1) for t in range(4) for s in range(3)))
check("Straight 4: as every build before", plan(4, 960, 480) == (4, (0, 240, 480, 720), (120,) * 4, (100,) * 4), plan(4, 960, 480))
check("Triplet 4 fills the note: 6 hits, 2/3 apart", plan(F(4, TRIPLET))[:2] == (6, (0, 160, 320, 480, 640, 800)), plan(F(4, TRIPLET)))
check("Dotted 4: 3 hits, the last cut at the note's end", plan(F(4, DOTTED))[:3] == (3, (0, 360, 720), (360, 360, 240)), plan(F(4, DOTTED)))
check("Dotted 8 plays 6, Triplet 8 plays 12", (plan(F(8, DOTTED))[0], plan(F(8, TRIPLET))[0]) == (6, 12))
n, at, gate, _ = plan(F(8, BOUNCE), 3840)
gaps = [b - a for a, b in zip(at, at[1:] + (3840,))]
check("Bounce 8: the count, faster to the middle, then slower, the same both ways", n == 8 and gaps[0] > gaps[1] > gaps[2] > gaps[3]
      and all(abs(a - b) <= 2 for a, b in zip(gaps, gaps[::-1])) and 3.8 < gaps[0] / gaps[3] < 4.6, gaps)
bad = [(c, t, w, g) for c in range(2, 9) for t in range(4) for w in (7, 60, 239, 240, 960, 61440) for g in (w, w // 2)
       for p in [plan(F(c, t), w, g)] if not all(a < b for a, b in zip(p[1], p[1][1:])) and w > 12
       or any(a + b > w for a, b in zip(p[1], p[2])) and w > 12 or min(p[2]) < 1 or p[0] > 12]
check("every count and timing: hits in order, none past the note's end, each at least a tick", not bad, bad[:5])
check("Fade 4: 100 down to 30", plan(F(4, 0, FADE))[3] == (100, 76, 53, 30), plan(F(4, 0, FADE))[3])
check("Rise 4: 30 up to 100", plan(F(4, 0, RISE))[3] == (30, 53, 76, 100), plan(F(4, 0, RISE))[3])
check("velocity 1 fades to 1, not to silence", min(plan(F(8, 0, FADE), vel=1)[3]) == 1)

# ---- Rise: stock's own note-on is the first hit, so it is softened before it (gen_player_note), the rest rise to the note's velocity ----
FR, SEQ_, STATE_ = 0x2407C400, 0x2407C800, MEM + 0x56800 + 0x3E110


def frame(f, vel, mutf=0):
    e.uc.mem_write(FR, bytes(0x60))
    e.uc.mem_write(FR + 0x30, struct.pack("<BBHIIIHHHH", 1, 0, 0x100, 0, 960, 9, 60, vel, f, mutf))
    e.uc.mem_write(FR + 0x08, struct.pack("<H", 0x100))
    e.uc.mem_write(FR + 0x10, struct.pack("<q", 960))


def played(f, vel):
    frame(f, vel)
    e.call(e.sym["rep_first"], FR)
    first = e.r16(FR + 0x42)
    e.uc.mem_write(SEQ_, bytes(0xD00))
    keep = bytes(e.uc.mem_read(STATE_, 0xD20))
    e.uc.mem_write(STATE_ + 0xA10, bytes(24 * 32))
    e.call(e.sym["ratchet_note"], STATE_, SEQ_, 60, FR)
    raw_ = bytes(e.uc.mem_read(STATE_ + 0xA10, 24 * 32))
    e.uc.mem_write(STATE_, keep)
    hits = [struct.unpack("<IIqiHH", raw_[i:i + 24]) for i in range(0, 768, 24)]
    return [first] + [h[5] for h in hits if h[0]]


check("Rise through the player's frame: 30 53 76 100", played(F(4, 0, RISE), 100) == [30, 53, 76, 100], played(F(4, 0, RISE), 100))
check("Fade: the first at full", played(F(4, 0, FADE), 100) == [100, 76, 53, 30], played(F(4, 0, FADE), 100))
check("Rise on one hit: the note is not softened", played(F(1, 0, RISE), 100) == [100])

# ---- the bar and the pop-up ----
BAR, POP = UI + 0x48, UI + 0x7C
rep = lambda i=1: raw()[i][8]
popped = lambda: e.r8(POP + 0x30) == 0


def tap(x, y, ms=300):
    w = target(x, y)
    if w:
        r.call(e.r32((e.r32(w) & 0xFFFFFFFF) + 16) & ~1, w, PT)
        r.call(e.r32((e.r32(w) & 0xFFFFFFFF) + 24) & ~1, w, PT)
    wait(ms)
    return w


def shown():
    texts.clear()
    e.uc.mem_write(0x2407A300, bytes([1, 1, 0, 0]) + struct.pack("<I", 0x2407A400))
    r.call(e.r32((e.r32(BAR) & 0xFFFFFFFF) + 4) & ~1, BAR, 0x2407A300)
    return texts[-1]


T = [(24 + 3 + 67 * i + 30, 155) for i in range(4)]            # the cells' middles: timings, then shapes
S = [(24 + 3 + 89 * i + 40, 120) for i in range(3)]
check("REP takes a tap on its readout, MUT and VEL keep theirs", target(100, 8) == BAR and target(170, 8) == UI and target(20, 8) not in (BAR, UI))
check("it reads REP: 1, ends before MUT", shown()[0] == "REP: 1" and shown()[1] + 7 * 6 <= 126, shown())
check("shut at first", not popped())
other = raw()[0]
tap(100, 8)
check("a tap on REP opens the pop-up; REP is orange", popped() and shown()[3] == 4)
eng.clear()
keep = raw()[1]
tap(*T[1])
check("Triplet on a one-hit note: 4 hits come with it, the pop-up stays", rep() == F(4, TRIPLET) and popped() and shown()[0] == "REP: 4T", (hex(rep()), shown()))
check("... told to the engine once, nothing else of the note moves", len(eng) == 1 and raw()[1][:8] + raw()[1][9:] == keep[:8] + keep[9:] and raw()[0] == other, eng)
tap(*S[1])
check("Fade under it", rep() == F(4, TRIPLET, FADE), hex(rep()))
knob(2, 2)
check("the knob turns the count, the kind stays", rep() == F(6, TRIPLET, FADE) and shown()[0] == "REP: 6T", hex(rep()))
knob(2, -9)
check("... down to one hit, the kind still kept, no letter", rep() == F(0, TRIPLET, FADE) and shown()[0] == "REP: 1", (hex(rep()), shown()))
knob(2, 3)
got = []
for t in range(4):
    for s in range(3):
        tap(*T[t], 100)
        tap(*S[s], 100)
        got.append(rep() == F(4, t, s))
check("every cell gives its kind (4 x 3)", all(got), got)
eng.clear()
tap(26 + 65 + 1, 155)
check("a tap in the gap between cells: nothing", not eng and popped())
select(0)
check("another note picked: the pop-up shows its own", popped() and shown()[0] == "REP: 1")
select(1)
tap(100, 8)
check("a second tap on REP shuts it", not popped())
tap(100, 8)
tap_mut()
check("MUT tapped with it open: MUT's box comes, the pop-up goes", is_open() and not popped())
tap(100, 8)
check("... and the other way round", popped() and not is_open())
n = len(raw())
e.uc.mem_write(PT, struct.pack("<ii", 310, 100))
r.call(e.sym["ps_roll_down"], V + 0x38, PT, 0, 0)
wait(200)
check("a touch on the roll beside it shuts it, and does nothing else", not popped() and len(raw()) == n)
tap(100, 8)
e.uc.mem_write(0x24079500, struct.pack("<HH", 7, 0) + bytes(20))
r.call(e.sym["ps_key"], APP, 0x24079500)
wait(200)
check("BACK shuts it", not popped())
for name, ident in (("Event off", 0xCC), ("Clear", 0x7E4)):
    tap(100, 8)
    up_ = popped()
    button(ident)
    wait()
    check(f"{name} with it open: shut", up_ and not popped())
    if ident == 0xCC:
        check("... and the readout is gone", e.r8(BAR + 0x30) == 1)
        button(0xCC)
        tick()
        select(1)
    else:
        button(0x7E4)
        wait()
        button(0x7E4)
        wait()

# ---- save and load ----
res, xml, _, _ = r.save(e.sym["savexml"])
check("saved: the plain count, and the kind apart", res == 1 and re.findall(rb'ratchet="(\d+)" repkind="(\d+)"', xml) == [(b"4", b"%d" % (F(0, BOUNCE, RISE) >> 4))],
      re.findall(rb"<seqevent[^>]*>", xml))
want = [x[:5] + x[6:] for x in raw()]
check("another project: none", load(plain()) == 1 and [x[8] for x in raw()] == [0, 0])
check("the saved one again: every field is back", load(xml) == 1 and [x[:5] + x[6:] for x in raw()] == want, (raw(), want))
check("an older file (ratchet alone): Straight, Flat", load(plain(mut=' ratchet="5"')) == 1 and rep() == 5, raw())
res, xml, _, _ = r.save(e.sym["savexml"])
check("... and saved again as it was", b'ratchet="5"' in xml and b"repkind" not in xml)
check("a bad kind in a file is left out", load(plain(mut=' ratchet="5" repkind="12"')) == 1 and rep() == 5 and load(plain(mut=' ratchet="5" repkind="-1"')) == 1 and rep() == 5)

# ---- pages that replace the roll ----
load(xml)
refresh()
tick()
select(1)
tap(100, 8)
up_ = popped()
set_mode(3)
wait()
bound = e.r32(V + 0x10D30 + 0xbf8)
check("switched to DRUM with it open: the pop-up gone, the readout only over a step's note", up_ and not popped() and bound != 0 and e.r8(BAR + 0x30) == 0, (up_, popped(), bound, e.r8(BAR + 0x30)))
set_mode(0)
tick()
tick()
select(1)
wait(200)
check("back on PADS: the pop-up does not come back by itself", not popped() and e.r8(BAR + 0x30) == 0)
tap(100, 8)
up_ = popped()
button(0x27)
button(0x28)
tick()
tick()
check("GEN opened with it open: gone too", up_ and not popped() and e.r8(BAR + 0x30) == 1, (up_, popped(), e.r8(BAR + 0x30), hidden()))

print("\n%d failed" % fails)
sys.exit(1 if fails else 0)
