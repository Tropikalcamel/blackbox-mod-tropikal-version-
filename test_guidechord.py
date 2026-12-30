"""GEN Follow, Master guide: src/guidechord.c (the chord table and the Bass role's notes), under Unicorn on the built seqmod image.

Real code: gc_build, gc_index, gc_root, gc_fifth, gc_third, gc_bass_note (bank 2, so BANK2_NEW=1). Nothing is stubbed: they are pure
functions on a handle list and the stock event pool, which this test lays out the way the engine keeps them.
Checked: four chords from notes in scrambled order; chords played by hand (starts spread over 0 / 30 / 90 ticks, the old notes hanging
over by 100) stay two clean chords; short stabs hold across silence; the same chord again is one; no notes; events that are not notes;
more than 16 chords; 400 notes do not hang; roots of inversions, a diminished and an augmented chord, a single note; the Bass notes over
Independence 0 .. 100 (hit 0 is the root; below 25 only root and fifth; 25 .. 49 leads into the next root in about half the bars; 50 and
up the third in about half the bars; 75 and up a note beside the next one; always 35 .. 58).
"""
import os
import struct
import sys

os.environ["BANK2_NEW"] = "1"

from unicorn.arm_const import UC_ARM_REG_R0

from emu import STACK, Emu

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
e = Emu(IMG, "out/cave.elf")
POOL, HAND, TBL = 0xC0000000, 0xC0010000, 0xC0020000
e.uc.mem_map(0xC0000000, 0x40000)
fails = 0


def check(label, cond, detail=""):
    global fails
    print(("PASS " if cond else "FAIL ") + label + (f"  [{detail}]" if not cond else ""))
    fails += not cond


syms = ("gc_build", "gc_index", "gc_root", "gc_fifth", "gc_third", "gc_bass_note")
check("the guide's functions are in the image (bank 2)", all(s in e.sym for s in syms))
if fails:
    sys.exit(1)

BEAT = 960
WIN = 240                                           # a quarter of a 1/16 step, as guideplay.c passes it
R0 = lambda: e.uc.reg_read(UC_ARM_REG_R0) & 0xFFFFFFFF


def sgn(v):
    return v - (1 << 32) if v >> 31 else v


def tri(ev, st, ln, a, b, c):
    ev += [(st, ln, a), (st, ln, b), (st, ln, c)]


def lay(ev, order=None):
    """notes (start, length, pitch) or full (type, ...) -> the pool and the handle list the engine would keep; returns the count"""
    e.uc.mem_write(POOL, bytes(0x18 * 600))
    for i, x in enumerate(ev):
        typ, (st, ln, p) = (1, x) if len(x) == 3 else (x[0], x[1])
        e.uc.mem_write(POOL + 0x18 * i, struct.pack("<BBHIIIHHHH", typ, 0, 0x100, st, ln, i, p, 100, 0, 0))
    ids = list(order) if order else list(range(len(ev)))
    e.uc.mem_write(HAND, b"".join(struct.pack("<H", 0xC000 | i) for i in ids) or b"\0\0")      # high bits set: handle & 0x3fff
    return len(ids)


def build(ev, plen, win=WIN, order=None):
    n = lay(ev, order)
    e.uc.mem_write(TBL, b"\xa5" * 72)
    e.w32(STACK, plen)                              # the 5th and 6th arguments are on the stack
    e.w32(STACK + 4, win)
    e.call("gc_build", TBL, HAND, POOL, n, count=20_000_000)
    return R0()


def table():
    n = e.uc.mem_read(TBL + 64, 1)[0]
    return [struct.unpack("<HH", bytes(e.uc.mem_read(TBL + 4 * i, 4))) for i in range(n)]


def at(tick):
    e.call("gc_index", TBL, tick)
    return sgn(R0())


def low(pcs):
    return pcs >> 12


def mask(pcs):
    return pcs & 0xFFF


def pcs_of(notes):
    m = 0
    for p in notes:
        m |= 1 << (p % 12)
    return m | (min(notes) % 12) << 12


# ---- four chords, handed over in scrambled order
ev = []
tri(ev, 8 * BEAT, 4 * BEAT, 48, 52, 55)             # C
tri(ev, 0, 4 * BEAT, 57, 60, 64)                    # Am
tri(ev, 12 * BEAT, 4 * BEAT, 55, 59, 62)            # G
tri(ev, 4 * BEAT, 4 * BEAT, 53, 57, 60)             # F
check("Am F C G, notes in scrambled order: 4 chords", build(ev, 16 * BEAT) == 4)
t = table()
check("... in time order, each a bar (units of 60 ticks)", [c[0] for c in t] == [0, 64, 128, 192], t)
check("... Am = A C E with bass A", mask(t[0][1]) == (1 << 9 | 1 << 0 | 1 << 4) and low(t[0][1]) == 9, hex(t[0][1]))
check("... F, C, G bass notes 5, 0, 7", [low(c[1]) for c in t[1:]] == [5, 0, 7])
check("gc_index: inside the C bar, then the next pass wraps to Am",
      at(9 * BEAT) == 2 and at(16 * BEAT + 1) == 0 and at(0) == 0 and at(15 * BEAT) == 3)

# ---- chords played by hand: starts spread over 0 / 30 / 90 ticks, the old notes hang over by 100
ev = [(0, 4 * BEAT + 100, 57), (30, 4 * BEAT + 100, 60), (90, 4 * BEAT + 100, 64),
      (4 * BEAT, 4 * BEAT + 100, 53), (4 * BEAT + 30, 4 * BEAT + 100, 57), (4 * BEAT + 90, 4 * BEAT + 100, 60),
      (8 * BEAT, BEAT, 48), (8 * BEAT + 60, BEAT, 52), (8 * BEAT + 95, BEAT, 55)]
check("hand-played chords, old notes hanging over by 100 ticks: 3 clean chords", build(ev, 16 * BEAT) == 3, table())
t = table()
check("... Am, F, C, none of the hanging notes in the next chord",
      [mask(c[1]) for c in t] == [pcs_of([57, 60, 64]) & 0xFFF, pcs_of([53, 57, 60]) & 0xFFF, pcs_of([48, 52, 55]) & 0xFFF], t)
check("... each starts at its first note", [c[0] for c in t] == [0, 64, 128], t)

# ---- short stabs hold across silence
ev = []
tri(ev, 0, 240, 57, 60, 64)
tri(ev, 8 * BEAT, 240, 53, 57, 60)
check("short stabs: 2 chords", build(ev, 16 * BEAT) == 2)
check("... the chord holds across the silence, and the next one takes over",
      at(5 * BEAT) == 0 and at(8 * BEAT) == 1 and at(12 * BEAT) == 1 and at(0) == 0)

# ---- the same chord again is one chord
ev = []
tri(ev, 0, 2 * BEAT, 57, 60, 64)
tri(ev, 2 * BEAT, 2 * BEAT, 57, 60, 64)
check("the same chord twice in a row: one chord", build(ev, 8 * BEAT) == 1)

# ---- nothing, and things that are not notes
check("no notes: 0 chords, gc_index answers -1", build([], 16 * BEAT) == 0 and at(0) == -1)
ev = [(2, (0, BEAT, 57)), (2, (0, BEAT, 60)), (3, (0, BEAT, 64))]
check("events that are not notes (type 2, 3) are ignored", build(ev, 16 * BEAT) == 0)
check("a note of length 0 is ignored", build([(0, 0, 57)], 16 * BEAT) == 0)
check("a note past the pattern length is ignored", build([(20 * BEAT, BEAT, 57)], 16 * BEAT) == 0)

# ---- more than 16 chords, and a crowd
ev = [(i * BEAT, BEAT, 36 + i % 12) for i in range(20)]
check("20 different chords: the first 16 are kept", build(ev, 24 * BEAT) == 16)
check("... and in order", [c[0] for c in table()] == [16 * i for i in range(16)], table())
ev = []
tri(ev, 0, BEAT, 57, 60, 64)
tri(ev, 4 * BEAT, BEAT, 53, 57, 60)
check("a window of 0 ticks does not hang (it is read as 1)", build(ev, 16 * BEAT, win=0) == 2)
ev = [(i * 40, 30, 36 + i % 24) for i in range(400)]
check("400 notes do not hang (read at most 256) and make a table", build(ev, 20000) > 0)

# ---- roots: an inversion is seen through
def root(notes):
    e.call("gc_root", pcs_of(notes))
    return R0()


check("root of Am in root position, first and second inversion: A (9)", [root(n) for n in ([57, 60, 64], [60, 64, 69], [64, 69, 72])] == [9, 9, 9])
check("root of C/G (G C E) and G (G B D) in position and inverted: 0 and 7",
      root([55, 60, 64]) == 0 and root([55, 59, 62]) == 7 and root([59, 62, 67]) == 7)
check("root of Am7 in position (A C E G): A; with the third in the bass it is C6, so C", root([45, 48, 52, 55]) == 9 and root([48, 52, 55, 57]) == 0)
check("a single note is its own root (C# = 1)", root([61]) == 1)
check("a diminished chord B D F in position: B (11)", root([59, 62, 65]) == 11)
check("an augmented chord C E G# in position: C (0)", root([48, 52, 56]) == 0)


def fifth(notes, r):
    e.call("gc_fifth", pcs_of(notes), r)
    return R0()


def third(notes, r):
    e.call("gc_third", pcs_of(notes), r)
    return sgn(R0())


check("fifth: 7 in Am, 6 in the diminished, 8 in the augmented, 7 when there is none",
      fifth([57, 60, 64], 9) == 7 and fifth([59, 62, 65], 11) == 6 and fifth([48, 52, 56], 0) == 8 and fifth([57], 9) == 7)
check("third: 3 in Am (C), 4 in C, the sus chord's 5 and 2, -1 for a bare fifth",
      third([57, 60, 64], 9) == 3 and third([48, 52, 55], 0) == 4 and third([48, 53, 55], 0) == 5 and third([48, 50, 55], 0) == 2
      and third([48, 55], 0) == -1)

# ---- the Bass notes
AM, F, C, G = pcs_of([57, 60, 64]), pcs_of([53, 57, 60]), pcs_of([48, 52, 55]), pcs_of([55, 59, 62])
rs = []
x = 12345
for _ in range(400):                                # xorshift: a spread of "the bar's hash"
    x ^= (x << 13) & 0xFFFFFFFF
    x ^= x >> 17
    x ^= (x << 5) & 0xFFFFFFFF
    rs.append(x)


def bn(now, nxt, change, i, inext, ind, rnd):
    e.w32(STACK, inext)
    e.w32(STACK + 4, ind)
    e.w32(STACK + 8, rnd)
    e.call("gc_bass_note", now, nxt, change, i)
    return sgn(R0())


rootAm, fifthAm, thirdAm = 36 + 9, 36 + 9 + 7, 36 + 9 + 3
rootNext = 36 + 5 - 1                               # the lead-in: a semitone under F's root
bad = []
for ind in range(0, 101):
    for r in rs[:12]:
        if bn(AM, F, 0, 0, 1, ind, r) != rootAm or bn(AM, F, 1, 0, 0, ind, r) != rootAm:
            bad.append((ind, r))
check("hit 0 of a chord is its root, at every Independence 0 .. 100", not bad, bad[:3])

bad = []
for ind in range(0, 25):
    for r in rs[:40]:
        for i in range(8):
            for change in (0, 1):
                n = bn(AM, F, change, i, i + 1, ind, r)
                if n not in (rootAm, fifthAm):
                    bad.append((ind, i, change, n))
check("Independence 0 .. 24: only the root and the fifth, over 8 hits", not bad, bad[:3])

bad, leads = [], 0
for ind in (25, 30, 40, 49):
    leads = 0
    for r in rs:
        n = bn(AM, F, 1, 3, 4, ind, r)
        leads += n == rootNext
        if n not in (rootNext, rootAm, fifthAm, rootAm):
            bad.append((ind, n))
    if not 0.3 * len(rs) < leads < 0.7 * len(rs):
        bad.append(("share", ind, leads))
check("Independence 25 .. 49: on a chord change the last hit leads into the next root in about half the bars, otherwise as before", not bad, bad[:3])

bad = []
for ind in (50, 60, 74):
    thirds = 0
    for r in rs:
        n = bn(AM, F, 0, 3, 4, ind, r)
        thirds += n == thirdAm
        if n not in (rootAm, thirdAm):
            bad.append((ind, n))
    if not 0.3 * len(rs) < thirds < 0.7 * len(rs):
        bad.append(("share", ind, thirds))
check("Independence 50 .. 74: hit 3 is the third in about half the bars, else the root", not bad, bad[:3])

bad, res = [], {}
for ind in (75, 85, 100):
    dev = 0
    for r in rs:
        n = bn(AM, F, 0, 1, 2, ind, r)                 # an odd hit before an even one: the next note is the fifth (52)
        if n != rootAm:                                # (not deviating = this hit's own note, the root)
            dev += 1
            if abs(n - fifthAm) not in (1, 2):
                bad.append((ind, n))
    res[ind] = dev
    if dev == 0:
        bad.append(("never", ind))
check("Independence 75 .. 100: a note 1 or 2 semitones beside the next one", not bad, bad[:3])
check("... more often the higher the Independence (all bars at 100)", res[75] < res[85] < res[100] == len(rs), res)

bad = []
for now in (AM, F, C, G, pcs_of([59, 62, 65]), pcs_of([60]), pcs_of([48, 52, 56])):
    for nxt in (AM, F, G, pcs_of([71])):
        for ind in (0, 30, 60, 100):
            for r in rs[:30]:
                for i in range(7):
                    for change in (0, 1):
                        n = bn(now, nxt, change, i, i + 1, ind, r)
                        if not 35 <= n <= 58:
                            bad.append((now, nxt, ind, i, change, n))
check("always 35 .. 58, over seven chords, four nexts, Independence 0 .. 100", not bad, bad[:3])
sys.exit(1 if fails else 0)
