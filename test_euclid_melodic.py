"""Melodic Euclid, the player (src/euclidlive.c mode 3, euclid.c euc_pitch / euc_mut, guideplay.c's gate), under Unicorn.

Real code: seqmod_msg, drum_tick -> euclid_tick, guide_note, stock's scale snap 0x0806e960 on a real scale object at pattern + 0x24.
Stubbed (recorded): ratchet_play, the step length; stock's rand in the FOLLOW part. NOT run: stock's note-on (that KEYS mode sends the
note to the Play Pad is read from disassembly, 0x0805cf1a) and the page (test_euclidpage.py).
"""
import struct
import sys

src = open("test_euclid_live.py", encoding="utf-8").read()
G = {"__name__": "mel"}
exec(compile(src[:src.index("# ---- the notes: against the reference")], "test_euclid_live.py", "exec"), G)
e, check, SEQ, TBL, BAR = G["e"], G["check"], G["SEQ"], G["TBL"], G["BAR"]
e.stubs.pop(0x0806E960, None)
MAJOR, CHROM, MINOR_P = [0, 2, 4, 5, 7, 9, 11], list(range(12)), [0, 3, 5, 7, 10]
SCALE_T = 0x24062000


def scale(degrees, root_a, slot=0):                     # root_a: stock's index, 0 = A
    tbl = SCALE_T + 0x40 * slot
    e.uc.mem_write(tbl, bytes([1]) + bytes(degrees) + bytes(15 - len(degrees)) + struct.pack("<I", len(degrees)))
    pat = SEQ + 0x320 + slot * 0x48
    e.w32(pat + 0x24, tbl)
    e.uc.mem_write(pat + 0x28, struct.pack("<h", root_a))


def M(pulses, hits, rot=0, vel=100, prob=100, mut=0, octave=0, note=0):
    return bytes([pulses, hits, rot, mut, prob, vel, note, (octave + 3) << 4])


def rig(lanes, degrees=MAJOR, root_a=3, entry_mode=2, flag=3):
    G["init_block"]()
    G["pattern"](SEQ)
    e.uc.mem_write(SEQ + 0x59, b"\1")
    e.uc.mem_write(SEQ + 0xCA9, b"\1")
    scale(degrees, root_a)
    G["mode"](SEQ, flag)
    G["ratio"](SEQ, 1, 1)
    G["put"](0, G["key"](0, 1, 2), list(lanes) + [M(16, 0)] * (4 - len(lanes)))
    e.uc.mem_write(TBL + 37, bytes([entry_mode]))


def play(bars=1):
    return G["run"](SEQ, [(i * BAR, (i + 1) * BAR) for i in range(bars)], G["tick_drum"])


rig([M(16, 4, vel=93, note=0), M(16, 4, 2, vel=20, note=2), M(12, 3, vel=127, octave=-1, note=4), M(16, 1, octave=2, note=8)], root_a=5)
w = play()
by = {}
for t, voice, chan, vel, gate in w:
    by.setdefault((voice, vel), []).append(t // 240)
check("D major: degree 0 = D4 (62), 2 = F#4 (66), 4 an octave down = A3 (57), 8 (past the 7th) two up = E7 (100)",
      {v for v, _ in by} == {62, 66, 57, 100}, by)
check("VELOCITY: every hit as set, no beat accent", set(by) == {(62, 93), (66, 20), (57, 127), (100, 100)}, by)
check("the rings as Euclid Pads': 4 of 16, turned by 2", by[(62, 93)] == [0, 4, 8, 12] and by[(66, 20)] == [2, 6, 10, 14], by)
check("all on channel 0x100: stock's Keys mode sends it to the Play Pad", {c for _, _, c, _, _ in w} == {0x100})
for root in range(12):
    rig([M(16, 16, note=n) for n in (0, 1, 2, 4)], MINOR_P, root)
    got = {v for _, v, _, _, _ in play()}
    want = {60 + (root + 9) % 12 + o for o in (0, 3, 5, 10)}
    check(f"root index {root}: the pentatonic's own notes, stock's snap moves none", got == want, (got, want))
rig([M(16, 16, note=11, octave=3)], CHROM, 2)
check("the highest there is stays a MIDI note", all(0 <= v < 128 and v % 12 == 10 for _, v, _, _, _ in play()), G["got"](SEQ)[:2])

rig([M(16, 16, note=2, mut=0)], MAJOR)
check("MUT 0: the lane's own note only", {v for _, v, _, _, _ in play(32)} == {64})
rig([M(16, 16, note=2, mut=40)], MAJOR)
one, two = play(64), play(64)
v = [x[1] for x in one]
off = sum(x != 64 for x in v)
check("MUT 40: about 40 % of the hits take a neighbour (1 .. 3 degrees), all in C major, the same on every start",
      one == two and 0.34 < off / len(v) < 0.46 and set(v) <= {59, 60, 62, 64, 65, 67, 69} and len(set(v)) == 7, (off / len(v), sorted(set(v))))
rig([M(16, 16, note=0, mut=100)], MAJOR)
v = {x[1] for x in play(32)}
check("MUT 100: never its own; below the root it goes down into the octave under", v == {55, 57, 59, 62, 64, 65}, v)

rig([M(16, 4)], entry_mode=1)
check("an entry still laid out for Euclid Pads is not played as notes", play() == [])
rig([M(16, 4)], flag=2)
check("... nor a melodic one as pads", play() == [])
rig([M(16, 4)])
e.uc.mem_write(SEQ + 0x58, b"\0")
check("muted: silent", play() == [])
rig([M(16, 4)])
R0 = __import__("unicorn.arm_const", fromlist=["x"]).UC_ARM_REG_R0


def ask(name, *a):
    e.call(e.sym[name], *a)
    return e.uc.reg_read(R0)


check("GEN and stock's own notes are silent on it", ask("drum_is", G["STATE"], SEQ) == 1 and ask("drum_skip", G["STATE"], SEQ, 0x100) == 1)

# ---- a Slicer on the Play Pad (Roi, 2026-12-31: "it should not follow the scale but the slice range"): slices from C2, raw ----
PADS = 0x24020088 + 0x1840
MODE_OF = {}                                             # pad store -> setting 0x8b
e.stub(0x08093E9C, lambda: e.ret(MODE_OF.get(e.arg(0), 0) if e.arg(1) == 0x8B else 0))
snaps = []


def slicer(pad, count):
    st = PADS + pad // 4 * 0xF0 + pad % 4 * 0x30
    MODE_OF[st] = 2
    e.w32(st + 0x2C, count)
    e.uc.mem_write(SEQ + 0xCAC, bytes([pad]))


def slices_played(lanes, pad=6, count=16, bars=1):
    rig(lanes, MINOR_P, 0)
    slicer(pad, count)
    return {v for _, v, _, _, _ in play(bars)}


got = [slices_played([M(16, 16, note=n)]) for n in range(16)]
check("Slicer: NOTE 0 .. 15 = slices 1 .. 16 = notes 36 (C2) .. 51, whatever the scale and root", got == [{36 + n} for n in range(16)], got)
check("... the octave moves nothing", slices_played([M(16, 16, note=2, octave=2)]) == {38} == slices_played([M(16, 16, note=2, octave=-3)]))
check("... a lane past the last slice plays the last one", slices_played([M(16, 16, note=11)], count=8) == {43})
v = slices_played([M(16, 16, note=0, mut=100)], count=3, bars=16)
check("MUT stays inside the slices", v <= {36, 37, 38} and len(v) > 1, v)
v = slices_played([M(16, 16, note=8, mut=100)], count=16, bars=16)
check("MUT: a neighbour slice, 1 .. 3 away", v == {41, 42, 43, 45, 46, 47}, v)
rig([M(16, 16, note=2)], MAJOR)
e.uc.mem_write(SEQ + 0xCAC, bytes([5]))
check("another Play Pad that is no Slicer: the scale as before", {v for _, v, _, _, _ in play()} == {64})
slicer(5, 0)
check("a Slicer without slices: the scale as before", {v for _, v, _, _, _ in play()} == {64})
MODE_OF.clear()

# ---- FOLLOW: the guide rig (Am F C G, a chord every 960 ticks here; the riff rig of test_guide_keys.py) ----
src = open("test_guide_keys.py", encoding="utf-8").read()
K = {"__name__": "keys2"}
exec(compile(src[:src.index("def riff(")], "test_guide_keys.py", "exec"), K)
e, SEQ, BLOCK = K["e"], K["SEQ"], K["BLOCK"]
STATE = BLOCK + 0x56800 + 0x3E110
EB, TBL = STATE + 0xD20, STATE + 0xD20 + 8
from emu import STACK  # noqa: E402
from unicorn.arm_const import UC_ARM_REG_SP  # noqa: E402
played = []


def on_play():
    sp = e.uc.reg_read(UC_ARM_REG_SP)
    played.append((struct.unpack("<q", bytes(e.uc.mem_read(sp + 16, 8)))[0], e.r32(sp)))


e.stub(e.sym["ratchet_play"] & ~1, on_play)
e.stub(0x0805CAC0, lambda: e.uc.mem_write(e.arg(0), struct.pack("<q", 240)))


def follow(ind, role, note=1, **kw):
    K["setup"](ind=ind, role=role, scale=MAJOR, **kw)
    e.call(e.sym["seqmod_msg"], SEQ, 0x17A, 3, 0)
    e.uc.mem_write(EB, bytes(728))
    e.w32(EB, 0x45554331)
    for i in range(16):
        e.uc.mem_write(TBL + 40 * i + 36, b"\xff")
        e.w32(EB + 648 + 4 * i, 0x80000000)
    e.uc.mem_write(TBL, M(16, 16, note=note) + M(16, 0) * 3 + struct.pack("<iBBH", 0, K["CELL"], 2, 7))
    e.uc.mem_write(SEQ + 0x58, b"\1")
    e.w32(SEQ + 0xC20, SEQ + 0x320)
    e.uc.mem_write(SEQ + 0x328, struct.pack("<f", 1.0))
    played.clear()
    for b in range(4):
        e.uc.mem_write(0x24074000, struct.pack("<qq", b * BAR, (b + 1) * BAR))
        e.w32(STACK, 0x55)
        e.w32(STACK + 4, 0x24074000)
        e.call(e.sym["euclid_tick"], STATE, SEQ, 0x24073000, 0, count=80_000_000)
    return [[v for t, v in played if t // 960 % 4 == b] for b in range(4)]


follow(0, 3)                                             # the first call starts the follow block (it clears it)
F = follow(0, 3)                                         # D4 = 62 over Am F C G
check("FOLLOW, role Melody, Independence 0: D goes to the nearest chord note, the lower of two: C, C, C, D",
      [set(b) for b in F] == [{60}, {60}, {60}, {62}] and all(len(b) == 16 for b in F), [set(b) for b in F])
F = follow(100, 3)
check("Independence 100: as set", all(set(b) == {62} for b in F), [set(b) for b in F])
F = follow(50, 3)
n = sum(v != 62 for b in F[:3] for v in b)
check("Independence 50: about half follow", 12 <= n <= 36, n)
F = follow(0, 0)
check("role None: as set", all(set(b) == {62} for b in F), [set(b) for b in F])
F = follow(0, 3, guide=0)
check("no Master guide: as set", all(set(b) == {62} for b in F), [set(b) for b in F])

bad = G["fails"] + K["G"].get("fails", 0)
print(f"\n{bad} failed")
sys.exit(1 if bad else 0)
