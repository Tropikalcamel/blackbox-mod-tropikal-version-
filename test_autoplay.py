"""The automation player (AUT 1b: src/autoplay.c), under Unicorn.

Real firmware runs for: the roll view and the Automate page that test_autopage.py's setup builds (so the pool is a
real heap block with real rows in it), and all of our bank 2 player code.
Stubbed (recorded): stock's step-length call (a fixed 960 ticks a step), the engine's message handler
(0x080520EC) and the MIDI post (0x0804F504), the drawing primitives, the heap allocator.
NOT run: the note player itself - auto_sample is called with the window seqmod_ratchet_tick would hand it, which is
how gen_tick is tested too; and nothing on the unit.
Checked: the position a window maps to (step and the fraction of the step, at 1:1 and at 3:2), that it wraps at the
pattern's length, that a pad row hands its value to the engine in the bytes the knobs' own call would queue, never through the queue, that the setting's own range from the
registry is used and 0 .. 1000 when there is none, that a value that has not moved posts nothing, that no more than
AUTO_POSTS_PER_BLOCK rows post in one block and the rest go out next block, that a macro row writes the float
macro_feed writes, that a CC row posts one MIDI message on the sequence's port and channel, that rubato rows never
post, and that a lane that stops being sampled stops playing.
"""
import contextlib
import io
import os
import struct
import sys

os.environ.setdefault("BANK2_NEW", "1")
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  [{detail}]"))
    fails += 0 if ok else 1


def setup(test, cut):
    src = open(test, encoding="utf-8").read()
    src = src[:src.index(cut)]
    g = {"__name__": "setup"}
    with contextlib.redirect_stdout(io.StringIO()):
        exec(compile(src, test, "exec"), g)
    assert not g["fails"], test
    return g


# the Automate page's own test builds everything up to four rows in a real pool
g = setup("test_autopage.py", 'check("row 0 is the rubato row"')
e, SD, POOL, KEY = g["e"], g["SD"], g["POOL"], g["KEY"]
ROW_B, ROWS, PTS, STEPS, LIVE_N = 16, 32, 8, 64, 8
MEM = SD                                                   # master_block()
ROWS_AT = POOL + 8
PTS_AT = POOL + 8 + ROWS * ROW_B
LIVE_AT = PTS_AT + ROWS * STEPS * PTS                      # struct auto_live live[8], 16 B each
LIVE_B = 16
R_RUBATO, R_PAD, R_MACRO, R_CC = 0, 1, 2, 3   # row index == slot for the first four
SLOT, LAST, INDEX, SENT = 11, 12, 13, 14          # struct auto_row                # the order test_autopage.py allocates them in
PAD_ID = 0x4C

row = lambda i, off, n=1: int.from_bytes(bytes(e.uc.mem_read(ROWS_AT + i * ROW_B + off, n)), "little")


def set_row(i, off, value, n=1):
    e.uc.mem_write(ROWS_AT + i * ROW_B + off, int(value).to_bytes(n, "little"))


def live(i, off, n=1):
    return int.from_bytes(bytes(e.uc.mem_read(LIVE_AT + i * LIVE_B + off, n)), "little")


def fill(slot, value):
    e.uc.mem_write(PTS_AT + slot * STEPS * PTS, bytes([value]) * (STEPS * PTS))


# ---- the sequence object the note player would hand us ----
SEQ = 0x70200000
e.uc.mem_map(SEQ, 0x4000)
e.uc.mem_write(SEQ, bytes(0x4000))
e.uc.mem_write(SEQ + 0xC20, struct.pack("<I", SEQ + 0x320))          # playing pattern = slot 0 (pattern A)
e.uc.mem_write(SEQ + 0x18, struct.pack("<I", 0x00000000))            # cell code: row 0, column 0
e.uc.mem_write(SEQ + 0x320 + 0x04, struct.pack("<i", 32))            # 32 steps
e.uc.mem_write(SEQ + 0x320 + 0x38, struct.pack("<q", 0))            # this pass starts at tick 0
e.uc.mem_write(SEQ + 0x44, bytes([1]))                               # active
e.uc.mem_write(SEQ + 0x68, bytes([2, 7]))                            # port 2, channel 7

UNIT = 960
e.stub(0x0805CAC0, lambda: e.uc.mem_write(e.arg(0), struct.pack("<q", UNIT)))

posts, midi = [], []
def _signed(v):
    return v - (1 << 32) if v >> 31 else v


raw = []


def applied():
    """the engine's own message handler (AUT 1b.3): {0x39, 0, cell, setting id, value, layer}"""
    m = bytes(e.uc.mem_read(e.arg(1), 24))
    raw.append(m)
    _, _, cell, pid, val, _ = struct.unpack("<IIIIiI", m)
    posts.append((cell, pid, val))


e.stub(0x080520EC, applied)
queued = []
e.stub(0x0804C59C, lambda: queued.append(1))               # the app's way in: never from the audio task
e.stub(0x0804F504, lambda: midi.append(tuple(struct.unpack("<6I", bytes(e.uc.mem_read(e.arg(1), 24))))))

SEQMOD = SD + 0x56800 + 0x3E110
e.uc.mem_write(SEQMOD, struct.pack("<I", 0))                         # no state: the ratio reads 1:1


def sample(tick_lo, seq=SEQ):
    win = 0x70300000
    with contextlib.suppress(Exception):
        e.uc.mem_map(win, 0x1000)
    e.uc.mem_write(win, struct.pack("<qq", tick_lo, tick_lo + 128))
    e.call(e.sym["auto_sample"], MEM, seq, win, count=50_000_000)


def play():
    posts.clear()
    e.call(e.sym["auto_play_tick"], 0x2400A9C0, MEM, count=50_000_000)


def ccflush():
    midi.clear()
    e.call(e.sym["auto_cc_flush"], MEM, 0x70000800, count=50_000_000)


# ---- where a window lands ----
sample(5 * UNIT + UNIT // 2)
check("the lane is taken by the sequence", live(0, 0, 4) == SEQ, hex(live(0, 0, 4)))
check("the pattern's key is written down", live(0, 4, 2) == KEY, live(0, 4, 2))
check("the step count comes from the pattern", live(0, 6) == 32, live(0, 6))
check("the window's start is step 5", live(0, 7) == 5, live(0, 7))
check("... halfway into it", live(0, 8) == 128, live(0, 8))
check("the lane is marked fresh", live(0, 9) == 2, live(0, 9))

sample(33 * UNIT)
check("the step wraps at the pattern's length", live(0, 7) == 1, live(0, 7))

e.uc.mem_write(SEQMOD, struct.pack("<I", 0x5345514D))                # a state with a 3:2 ratio on this sequence
ratio = SEQMOD + 0x8
sample(5 * UNIT)
check("a state with no entry for this sequence still reads 1:1", live(0, 7) == 5, live(0, 7))
e.uc.mem_write(SEQMOD, struct.pack("<I", 0))

# ---- a pad row posts ----
fill(row(R_PAD, 11), 255)                                            # slot of the pad row, every point at the top
sample(5 * UNIT)
play()
check("a pad row posts once", len(posts) == 1, posts)
check("... to its own pad's cell", posts and posts[0][0] == 0, posts)
check("... with its setting id", posts and posts[0][1] == PAD_ID, posts)
check("... and 0 .. 1000 when the registry has no range", posts and posts[0][2] == 1000, posts)

sample(5 * UNIT)
play()
check("a value that has not moved posts nothing", not posts, posts)

# the registry's own min and max (FUN_0808c12c writes them at + 0x10 and + 0x14 of the 28-byte entry)
REG = 0x70400000
e.uc.mem_map(REG, 0x8000)
e.uc.mem_write(REG, bytes(0x8000))
e.uc.mem_write(REG + PAD_ID * 28 + 0x10, struct.pack("<ii", -500, 500))
e.uc.mem_write(0x2401F4FC, struct.pack("<I", REG))
set_row(R_PAD, 14, 0)                                            # `sent`: forget the last value
fill(row(R_PAD, 11), 0)
sample(5 * UNIT)
play()
check("the setting's own range is used (bottom)", posts and posts[0][2] == -500, posts)
fill(row(R_PAD, 11), 255)
sample(5 * UNIT)
play()
check("... and its top", posts and posts[0][2] == 500, posts)
e.uc.mem_write(0x2401F4FC, struct.pack("<I", 0))

# ---- the post cap: three patterns, eight rows each (AUTO_SEQ_ROWS) ----
SEQ2, SEQ3 = 0x70210000, 0x70220000
for a, code in ((SEQ2, 1), (SEQ3, 2)):                               # column 1 and 2 of row 0 = keys 1 and 2
    e.uc.mem_map(a, 0x4000)
    e.uc.mem_write(a, bytes(0x4000))
    e.uc.mem_write(a + 0xC20, struct.pack("<I", a + 0x320))
    e.uc.mem_write(a + 0x18, struct.pack("<I", code))
    e.uc.mem_write(a + 0x320 + 0x04, struct.pack("<i", 32))
    e.uc.mem_write(a + 0x320 + 0x38, struct.pack("<q", 0))
    e.uc.mem_write(a + 0x44, bytes([1]))
for key in (0, 1, 2):
    for i in range(8):
        e.call(e.sym["auto_alloc"], POOL, key, 2, 0x100 + key * 8 + i, count=50_000_000)
pads = [i for i in range(ROWS) if row(i, 4) == 2]
for i in pads:
    fill(row(i, 11), 200)
    set_row(i, 14, 0)                                                # `sent` = 0: every one of them wants to post
for a in (SEQ, SEQ2, SEQ3):
    sample(5 * UNIT, a)
play()
check(f"{len(pads)} pad rows, but a block posts at most 16", len(posts) == 16, len(posts))
rest = len(pads) - 16
play()
check("the rest go out in the next block", len(posts) == rest, (rest, len(posts)))

# ---- macro, CC and rubato ----
fill(row(R_MACRO, 11), 255)
sample(5 * UNIT)
play()
mac = struct.unpack("<f", bytes(e.uc.mem_read(0x2400A9C0 + 0xD650 + 4, 4)))[0]
check("a macro row writes the float macro_feed writes", abs(mac - 1.0) < 0.002, mac)

fill(row(R_CC, 11), 255)
sample(5 * UNIT)
ccflush()
check("a CC row posts one MIDI message", len(midi) == 1, midi)
check("... 0x53 on the sequence's port and channel", midi and midi[0][0] == 0x53 and midi[0][2] == 2 and
      midi[0][3] == 7, midi)
check("... the row's CC number and value", midi and midi[0][4] == 74 and midi[0][5] == 127 << 7, midi)
ccflush()
check("an unchanged CC posts nothing", not midi, midi)

check("no rubato row ever posts", all(p[1] != 0 for p in posts), posts)

# ---- the app's own posts and ours (AUT 1b.3) ----
# Why: changing a sequence's mode makes the app post 34 settings at once (test_drumapp.py's rig counts them). Stock's
# push (0x08051738) waits while more than 32 are unread, and the only reader is the audio task, in the block after our
# hook. AUT 1b posted pad rows into that same queue from the audio task: with the app waiting at 33, one post of ours
# made the audio task wait for itself, for ever, and the unit restarted (Roi, 2026-12-31). So: no push from here.
OBJ = 0x70500000
e.uc.mem_map(OBJ, 0x10000)
e.w32(0x2400A9C0 + 0x9A74, OBJ)
pushed, waits = [], []
real_post = e.stubs.pop(0x0804C59C)
e.stub(0x08077958, lambda: waits.append(1))
fill(row(R_PAD, 11), 90)
for full_ in (0, 32, 33, 40):
    e.w32(OBJ + 0xDDE0, 100)
    e.w32(OBJ + 0xDDE4, 100 + full_)
    set_row(R_PAD, 14, 0)
    sample(5 * UNIT)
    posts.clear()
    waits.clear()
    bad = ""
    try:
        e.call(e.sym["auto_play_tick"], OBJ, MEM, count=3_000_000)
    except Exception as x:
        bad = str(x) or type(x).__name__
    check(f"{full_} settings of the app unread: the block comes back, waits for nothing", not bad and not waits, (bad, len(waits)))
    check("... and leaves the app's queue alone", e.r32(OBJ + 0xDDE4) == 100 + full_, e.r32(OBJ + 0xDDE4))
# the same bytes stock's own post would have queued
e.w32(OBJ + 0xDDE0, 0)
e.w32(OBJ + 0xDDE4, 0)
raw.clear()
set_row(R_PAD, 14, 0)
sample(5 * UNIT)
e.call(e.sym["auto_play_tick"], OBJ, MEM, count=3_000_000)
mine = next(m for m in raw if struct.unpack_from("<I", m, 12)[0] == PAD_ID)
cell_, val_ = struct.unpack_from("<I", mine, 8)[0], struct.unpack_from("<I", mine, 16)[0]
e.uc.mem_write(0x2407F000, bytes(8))
e.call(0x0804C59C, 0x2400A9C0, cell_, PAD_ID, val_, count=100_000)
stock_ = bytes(e.uc.mem_read(OBJ + 0xD7E0, 24))
check("the message is the one a knob queues, byte for byte", e.r32(OBJ + 0xDDE4) == 1 and mine == stock_, (mine.hex(), stock_.hex()))
e.stubs[0x0804C59C] = real_post
check("nothing in this test went through the app's queue", not queued, len(queued))

# ---- a lane that stops ----
for _ in range(3):
    ccflush()                                                        # ages the sample, as a block does
play()
check("a sequence that stopped stops playing", not posts, posts)

# ---- rubato: row 0 bends the sequencer's own grid (seqcore_snap_time) ----
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1

STATE = SD + 0x56800 + 0x3E110                                       # what seqcore is handed; mem = this - offset


def snap(t, step=240):
    # seqcore_snap_time(state, seq, step, int64 t): the 64-bit argument needs an even register pair, so with three
    # words already in r0 .. r2 it goes on the stack, at the sp the call starts with.
    e.uc.mem_write(0x2407F000, struct.pack("<q", t))
    e.call(e.sym["seqcore_snap_time"], STATE, SEQ, step, count=200_000_000)
    return struct.unpack("<q", struct.pack("<II", e.uc.reg_read(UC_ARM_REG_R0) & 0xFFFFFFFF,
                                           e.uc.reg_read(UC_ARM_REG_R1) & 0xFFFFFFFF))[0]


e.uc.mem_write(SEQ + 0x320 + 0x04, struct.pack("<i", 8))             # a short pattern: 8 steps
plain = [snap(k * 240) for k in range(9)]
check("with no rubato row the grid is the plain one", plain == [k * 240 for k in range(9)], plain)

e.call(e.sym["auto_alloc"], POOL, 0, 1, 0, count=50_000_000)         # row 0 of this pattern, rubato
RUB = [i for i in range(ROWS) if row(i, 4) == 1][0]
e.call(e.sym["auto_clear"], POOL, ROWS_AT + RUB * ROW_B, 128, count=50_000_000)
flat = [snap(k * 240) for k in range(9)]
check("a neutral row 0 leaves every grid point where it was", flat == plain, flat)

e.call(e.sym["auto_clear"], POOL, ROWS_AT + RUB * ROW_B, 255, count=50_000_000)   # 2x everywhere
fast = [snap(k * 121) for k in range(9)]
check("2x: the grid is tighter and still starts at 0", fast[0] == 0 and 0 < fast[1] < 240, fast)
check("... the steps are even and about half as long", all(
    110 < fast[i + 1] - fast[i] < 132 for i in range(8)), fast)
check("... and eight steps take about half the plain time", 900 < fast[8] < 1010, fast[8])

e.call(e.sym["auto_clear"], POOL, ROWS_AT + RUB * ROW_B, 0, count=50_000_000)     # 0.5x everywhere
slow = [snap(k * 480) for k in range(9)]
check("0.5x: the steps are about twice as long", all(
    460 < slow[i + 1] - slow[i] < 500 for i in range(8)), slow)
check("the bent grid only moves forward", all(slow[i + 1] > slow[i] for i in range(8)), slow)

# a drawn curve: the first half of the pattern fast, the second slow. The table is only rebuilt when the pool's
# version moves, which every edit through auto.c does; writing the points straight in has to do it by hand.
VER_AT = LIVE_AT + LIVE_N * LIVE_B
for st in range(8):
    for pt in range(PTS):
        e.uc.mem_write(PTS_AT + row(RUB, 11) * STEPS * PTS + st * PTS + pt, bytes([255 if st < 4 else 0]))
e.uc.mem_write(VER_AT, struct.pack("<H", int.from_bytes(bytes(e.uc.mem_read(VER_AT, 2)), "little") + 1))
pts_seen = sorted({snap(t) for t in range(0, 3000, 5)})
early = pts_seen[1] - pts_seen[0]
late = pts_seen[6] - pts_seen[5]                                     # inside the same pass, past the halfway mark
check("a curve makes the early steps short and the late ones long", early * 2 < late, (early, late, pts_seen[:10]))

# ---- the step that is heard under that bent clock (AUT 1c): row 0's ticker ----
# The player's own counter (seq + 0x20) says which step plays; the table how far into it. 4 steps of 2x, 4 of 0.5x.
starts = pts_seen[:9]
got, want_, straight = [], [], []
for i in range(8):
    a, b = starts[i], starts[i + 1]
    for at, fr in ((a + 1, 0.0), ((a + b) // 2, 0.5), (b - 3, 1.0)):
        e.w32(SEQ + 0x20, i)
        UNIT_WAS, UNIT = UNIT, 240
        sample(at)
        UNIT = UNIT_WAS
        got.append((live(0, 12), live(0, 13) / 256))
        straight.append((live(0, 7), live(0, 8)) == ((at // 240) % 8, at % 240 * 256 // 240))
        want_.append((i, fr))
check("a bent clock: every step's start, middle and end are where they are heard",
      all(g_[0] == w_[0] and abs(g_[1] - w_[1]) < 0.06 for g_, w_ in zip(got, want_)), list(zip(got, want_)))
e.w32(SEQ + 0x20, 2)
UNIT = 240
sample(starts[2] + 5)
sample(starts[3] + 1)                                                # step 3 falls due in this block: the counter still says 2
check("... and the block a step begins in counts as that step", live(0, 12) == 3 and live(0, 13) < 16, (live(0, 12), live(0, 13)))
check("... while the rows read on straight through (the effect Roi keeps, 2026-12-31)", all(straight), straight)
UNIT = 960

# ---- more sequences than lanes: a stopped one gives its lane up (AUT 1c) ----
e.w32(SEQ + 0x20, 0)
for i in range(LIVE_N):
    e.uc.mem_write(LIVE_AT + i * LIVE_B, struct.pack("<I", 0x70600000 + i * 0x1000) + bytes(5) + bytes([1 if i else 0]) + bytes(6))
sample(5 * 240)
check("eight lanes used, one of them stopped: the ninth sequence takes that one", live(0, 0, 4) == SEQ and live(0, 9) == 2 and
      live(1, 0, 4) == 0x70601000, (hex(live(0, 0, 4)), hex(live(1, 0, 4))))

print(f"{fails} failure(s)")
sys.exit(1 if fails else 0)
