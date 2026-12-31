"""Drum sequencer T1 (src/drum.c, bank 2; hooks in seqmod.c and arp.c), under Unicorn.

Real code: drum_tick, drum_skip, the arp tick entry's drum call, seqmod_arp_noteon_thunk -> seqmod_arp_on, ratchet_play
(through it, stock's note-on is stubbed to record). Built by hand: the engine's sequence object (playing pattern at
+0xc20, its note list as test_arprec.py builds it, Duty at pattern + 8), the drum block (LFO tail, drum.h) and the
seqmod state.
Stubbed: stock's step length (240 ticks), the note map FUN_0806e960 (voice = pitch), note-on / note-off, the sample
offset conversions (offset = time).
NOT checked here (the unit's): that the note player's caller really cuts blocks into contiguous windows, the Ratio
grid against stock's own step times, how it sounds (Roi's ear).
"""
import struct
import sys

from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_SP

from emu import STACK, Emu



def pageoffs(*names):
    """offsets in struct drum_page, from the compiler (sizes of arrays, as arpoffs.py does)"""
    import os, subprocess, tempfile
    d = tempfile.mkdtemp()
    c, o = os.path.join(d, "o.c"), os.path.join(d, "o.o")
    open(c, "w").write('#include "drum.h"\n' + "".join(
        f"char o_{n}[__builtin_offsetof(struct drum_page, {n}) + 1] = {{1}};\n" for n in names))
    subprocess.run(["arm-none-eabi-gcc", "-mcpu=cortex-m7", "-mthumb", "-Isrc", "-c", c, "-o", o], check=True)
    out = subprocess.run(["arm-none-eabi-nm", "-S", o], capture_output=True, text=True, check=True).stdout
    size = {l.split()[3]: int(l.split()[1], 16) - 1 for l in out.splitlines()}
    return [size["o_" + n] for n in names]


IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
e = Emu(IMG, "out/cave.elf")
e.uc.mem_map(0x38800000, 0x1000)
e.uc.mem_map(0xC0000000, 0x100000)
e.uc.mem_map(0x58024000, 0x1000)
e.uc.mem_map(0x58020000, 0x1000)
BLOCK = 0xC0000000
e.w32(0x38800F70, BLOCK)                       # master.c's block pointer and its check word
e.w32(0x38800F74, BLOCK ^ 0x5052534D)
STATE = BLOCK + 0x56800 + 0x3E110
HITS_USED = STATE + 776 + 32 * 56
DRUM_FLAG = STATE + 0xD18                      # seqmod_state.drum (offsetof, GCC 15.2.1; seqmod.c asserts the tail stays clear of GEN)
PAGE_OFFS = pageoffs("code", "beat", "now", "tap", "tap_pitch", "wrote", "wrote_k")
P_DRUM, P_LEN, P_LEN2 = 0x17A, 0x19A, 0x19C
STORES, ITEMS = 0x24021C88, 0x24050000         # the app's pattern stores (row x 0x370, col x 0xb0, pattern x 0x2c)
ROW, COL = 1, 2
SEQ, PAT, HANDLES, POOLOBJ, POOL, CLOCK = 0x24068000, 0x24068320, 0x24044000, 0x24045000, 0x24046000, 0x24073000
P_N, P_D = 0x166, 0x16B
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  [{detail}]"))
    fails += 0 if ok else 1


played = []
e.stub(0x0805CAC0, lambda: e.uc.mem_write(e.arg(0), struct.pack("<q", 240)))
e.stub(0x0806E960, lambda: e.ret(99))              # the sequence's scale: a lane's note must not go through it
e.stub(0x0805CEF4, lambda: played.append((e.r32(e.uc.reg_read(UC_ARM_REG_SP)), e.arg(2), e.arg(3), e.arg(1))))
e.stub(0x0805D070, lambda: None)
e.stub(0x08069C64, lambda: e.ret(struct.unpack("<q", bytes(e.uc.mem_read(e.arg(1), 8)))[0] & 0xFFFFFFFF))
e.stub(0x08069C44, lambda: e.uc.mem_write(e.arg(0), struct.pack("<q", struct.unpack("<i", struct.pack("<I", e.arg(2)))[0])))


def build(events, duty=1.0, ratio=(1, 1), steps=16):
    """events: (start, pad, length, vel) or (.., pitch, repeats, play): a pad note is chan 0x100 | pad, pitch 0 = the pad's root"""
    e.uc.mem_write(SEQ, bytes(0x1000))
    e.uc.mem_write(POOL, bytes(0x18 * 64))
    for i, (st, pad, ln, vel, *more) in enumerate(sorted(events)):
        e.uc.mem_write(POOL + 0x18 * i, struct.pack("<BBHIIIHHHH", 1, (more + [0, 0, 0])[2], 0x100 | pad, st, ln, 100 + i, (more + [0])[0], vel, (more + [0, 0])[1], 0))
        e.uc.mem_write(HANDLES + 2 * i, struct.pack("<H", i))
    e.uc.mem_write(PAT + 0xC, struct.pack("<IIIII", HANDLES, len(events), 0, 0, POOLOBJ))
    e.uc.mem_write(POOLOBJ, struct.pack("<IIHH", POOL, len(events), len(events), 64))
    e.uc.mem_write(PAT + 8, struct.pack("<f", duty))
    e.w32(SEQ + 0xC20, PAT)                      # pattern A's slot
    e.w32(PAT + 4, steps)
    e.w32(SEQ + 0x18, 1 << 16 | ROW << 8 | COL)
    e.uc.mem_write(SEQ + 0x58, b"\x01")         # not muted
    e.uc.mem_write(STATE, bytes(0x1000))
    e.call(e.sym["seqmod_set"], SEQ, 0, P_N, ratio[0])
    e.call(e.sym["seqmod_set"], SEQ, 0, P_D, ratio[1])


def lanes(lst, flag=1, pattern=0):
    """lst: (pad, length): the pattern's store as the app keeps it; the flag as the engine gets it (seqmod_msg)"""
    st = STORES + ROW * 0x370 + COL * 0xB0 + pattern * 0x2C
    w = [0, 0]
    for pad, ln in lst:
        w[pad >> 2] |= ln << 7 * (pad & 3)
    e.uc.mem_write(ITEMS, struct.pack("<HHiHHi", P_LEN, 0, w[0], P_LEN2, 0, w[1]))
    e.uc.mem_write(st, bytes(0x2C))
    e.w32(st + 4, ITEMS)
    e.uc.mem_write(st + 0xA, struct.pack("<HH", 2, 64))
    e.call(e.sym["seqmod_msg"], SEQ, P_DRUM, 1, 0)
    if not flag:
        e.call(e.sym["seqmod_msg"], SEQ, P_DRUM, 0, 0)


def tick(t0, t1, a3=0, a5=0x55):
    e.uc.mem_write(STACK, struct.pack("<II", a5, STACK + 0x40))
    e.uc.mem_write(STACK + 0x40, struct.pack("<qq", t0, t1))
    e.call(e.sym["drum_tick"], STATE, SEQ, CLOCK, a3)


def run(end, window, start=0):
    """contiguous windows of `window` ticks from `start` to `end`, as the player's caller cuts them"""
    played.clear()
    t = start
    while t < end:
        tick(t, min(t + window, end))
        t = min(t + window, end)
    return [(p[2], p[0] & 0xFF) for p in played]                # (time, pad)


check("drum_tick / drum_skip are in bank 2", e.sym["drum_tick"] >= 0x08100000 and e.sym["drum_skip"] >= 0x08100000)

# ---- polymeter: lanes of 5, 7 and 16 against each other, 1:1 ----
build([(0, 0, 120, 100), (240 * 2, 0, 120, 100), (0, 1, 120, 90), (0, 2, 120, 80), (240 * 8, 2, 120, 80)])
lanes([(0, 5), (1, 7), (2, 16)])
got = run(240 * 40 + 1, 100)
want = []
for k in range(0, 41):
    t = 240 * k
    if k % 5 in (0, 2):
        want.append((t, 0))
    if k % 7 == 0:
        want.append((t, 1))
    if k % 16 in (0, 8):
        want.append((t, 2))
check("lanes 5, 7, 16: each plays its own pass again and again, steps 0 .. 40 (the first at the transport's zero)", sorted(got) == sorted(want), (sorted(got)[:8], sorted(want)[:8]))
check("... pad 2 (length 7) and pad 1 (length 5) meet again at step 35 = 5 x 7", (240 * 35, 1) in got and (240 * 35, 0) in got)
got2 = run(240 * 40 + 1, 7)
check("windows of 7 ticks give the same hits as windows of 100 (no run state to lose)", sorted(got2) == sorted(want))
got3 = run(240 * 40 + 1, 400)
check("... and windows of 400", sorted(got3) == sorted(want))
check("velocity and voice from the event: pad 2's hits are chan 0x101, voice 0 (the root), velocity 90",
      any((p[0], p[1], p[3]) == (0x101, 90, 0) for p in played), played[:3])

# ---- velocity, gate, voice ----

# ---- Ratio 7:4: the exact grid ----
build([(0, 0, 120, 100), (240 * 2, 0, 120, 100)], ratio=(7, 4))
lanes([(0, 4)])
got = run(5000, 50)
grid = lambda k: (2 * k * 240 * 4 + 7) // 14
want = []
for k in range(0, 40):
    if grid(k) < 5000 and k % 4 in (0, 2):
        want.append((grid(k), 0))
check("Ratio 7:4 (137.14 a step): hits on the rounded exact grid, lane 4", sorted(got) == sorted(want), (sorted(got)[:6], sorted(want)[:6]))

# ---- gate: length x the step's scale x Duty ----
build([(0, 0, 240, 100)], duty=0.5, ratio=(7, 4))
lanes([(0, 4)])
e.uc.mem_write(SEQ + 0x70, bytes(0x204))
run(700, 100, start=1)
offs = [struct.unpack("<BxHIq", bytes(e.uc.mem_read(SEQ + 0x70 + 16 * i, 16))) for i in range(e.r32(SEQ + 0x270))]
t_on = grid(4)
step = grid(5) - grid(4)
check("gate = 240 x (step / 240) x Duty 0.5 = %d ticks booked from the hit at %d" % (int(step * 0.5 + 0.5), t_on),
      offs and offs[0][3] == t_on + int(step * 0.5 + 0.5), (offs, t_on, step))

# ---- a lane without a length of its own: the pattern's Step Count ----
build([(0, 0, 120, 100), (0, 1, 120, 100)], steps=12)
lanes([(1, 5)])
got = run(240 * 60, 128)
check("pad 1 has no length: it loops on the Step Count (12), pad 2 on its 5; both from the same step 1",
      sorted(got) == sorted([(240 * k, 0) for k in range(0, 60, 12)] + [(240 * k, 1) for k in range(0, 60, 5)]), got[:8])

# ---- Step Mode (stock's default): events are stored at step x 960 whatever the Step Len ----
build([(960 * 3, 0, 960, 100)], duty=0.5, ratio=(7, 4))
lanes([(0, 5)])
e.uc.mem_write(SEQ + 0x5E, b"\x01")
run(grid(3) + 10, 100)
offs = struct.unpack("<BxHIq", bytes(e.uc.mem_read(SEQ + 0x70, 16)))
got = run(240 * 12, 100)
check("Step Mode on: step 4 stored at 2880 plays on steps 4, 9, 14 of the 7:4 grid", [t for t, _ in got][:3] == [grid(k) for k in (3, 8, 13)], got)
check("... a 960 note lasts one step x Duty", offs[3] - grid(3) == int((grid(4) - grid(3)) * 0.5 + 0.5), (offs, grid(3)))

# ---- the time marker's source: the shown pattern's step, whatever plays in it ----
PG = BLOCK + ((0x56800 + 0x37800 + 0x1000 - (4 + 60 * 36)) & ~7) - 0x100 + 8
CODE, BEAT, NOW, TAP, TAP_PITCH, WROTE, WROTE_K = (PG + o for o in PAGE_OFFS)
build([(0, 0, 120, 100)], ratio=(7, 4))
lanes([(0, 5)])
e.w32(CODE, 1 << 16 | ROW << 8 | COL)
seen = []
for t in range(0, 2000, 50):
    tick(t, t + 50)
    seen.append((t + 50, e.r32(NOW)))
check("the marker's step is the last one that began, at 7:4 too", all(grid(k) < end <= grid(k + 1) for end, k in seen), seen[:8])
e.uc.mem_write(SEQ + 0x58, bytes(1))
b = e.r32(BEAT)
tick(2000, 2050)
check("... it goes on while the sequence is muted", e.r32(BEAT) == b + 1)
e.w32(CODE, 1 << 16 | ROW << 8 | COL | 1 << 24)
tick(2050, 2100)
check("... and not for another pattern than the one shown", e.r32(BEAT) == b + 1)

# ---- a small box tapped while the pattern plays ----
def tapped(at, rec, events=(), ratio=(1, 1), end=240 * 12, w=20, ln=5):
    """windows of w ticks; pad 1's box (slice pitch 40) tapped before the window at `at`; -> (hits, written step)"""
    build(list(events), ratio=ratio)
    lanes([(0, ln)])
    e.w32(CODE, 1 << 16 | ROW << 8 | COL)
    e.uc.mem_write(WROTE, bytes(1))
    e.uc.mem_write(SEQ + 0x51, bytes([rec]))
    e.uc.mem_write(SEQ + 0x5F, bytes([rec]))
    played.clear()
    hand = None
    for t in range(0, end, w):
        if t == at:
            e.uc.mem_write(TAP_PITCH, bytes([40]))
            e.uc.mem_write(TAP, bytes([1]))
            n = len(played)
        tick(t, t + w)
        if t == at:
            hand = played[n:]
            if e.r8(WROTE):                       # the page writes it at once, as it does on its next frame
                k = e.r32(WROTE_K)
                build([*events, (240 * (k % ln), 0, 240, 100, 40)], ratio=ratio)
                lanes([(0, ln)])
                e.uc.mem_write(SEQ + 0x51, bytes([rec]))
                e.uc.mem_write(SEQ + 0x5F, bytes([rec]))
    return hand, [(p[2], p[3]) for p in played], (e.r32(WROTE_K) if e.r8(WROTE) else None)


e.uc.mem_write(SEQ + 0x58, b"\x01")
hand, hits, wrote = tapped(500, 0)
check("a box tapped while it plays: the pad sounds in that very block, with the lane's slice, and once",
      hand == [(0x100, 100, 500, 40)] and hits == [(500, 40)] and wrote is None and e.r8(TAP) == 0, (hand, hits, wrote))
hand, hits, wrote = tapped(560, 1)
check("recording, a little after step 3 (480): written on step 3, played from the next pass on", wrote == 2
      and hits == [(560, 40), (240 * 7, 40)], (hits, wrote))
hand, hits, wrote = tapped(640, 1)
check("recording, just before step 4 (720): written on step 4, and step 4 is not played a second time",
      wrote == 3 and hits == [(640, 40), (240 * 8, 40)], (hits, wrote))
hand, hits, wrote = tapped(1300, 1)
check("on a later pass (length 5): the transport's step 5 is this pad's step 1", wrote == 5 and hits == [(1300, 40), (2400, 40)], (hits, wrote))
hand, hits, wrote = tapped(340, 1, ratio=(7, 4), end=1400)
check("at 7:4 (137.14 a step): 340 is nearest step 3 (274) or 4 (411)? 340 - 274 = 66 < 68: step 3", wrote == 2, (hits, wrote))
e.uc.mem_write(SEQ + 0x51, bytes(1))
e.uc.mem_write(SEQ + 0x5F, bytes(1))
build([(0, 0, 120, 100)])

# ---- mute, Drum off, another pattern's lengths ----
e.uc.mem_write(SEQ + 0x58, bytes(1))
check("a muted sequence: nothing", run(2000, 128) == [])
e.uc.mem_write(SEQ + 0x58, b"\x01")
lanes([(1, 5)], flag=0)
check("not in Drum mode: the lanes do not run, the quick flag is down", run(2000, 128) == [] and e.r8(DRUM_FLAG) == 0)
build([(0, 0, 120, 100)])
lanes([(0, 3)], pattern=1)
e.w32(SEQ + 0xC20, SEQ + 0x320 + 0x48)            # pattern B plays: its own slot, its own lengths
e.uc.mem_write(SEQ + 0x320 + 0x48, bytes(e.uc.mem_read(PAT, 0x48)))
check("pattern B plays with pattern B's length (3)", [t for t, _ in run(240 * 9, 128)] == [0, 720, 1440])

# ---- REP and PLAY, the Event bar's fields ----
build([(0, 0, 240, 100, 0, 4)], duty=0.5)
lanes([(0, 16)])
e.uc.mem_write(HITS_USED, bytes(8 + 24 * 32))
run(240, 128)
hits = [struct.unpack("<IIqiHH", bytes(e.uc.mem_read(HITS_USED + 8 + 24 * i, 24))) for i in range(4)]
check("REP 4: the hit and 3 more, 60 ticks apart, gate 240 x 0.5 / 4 = 30, on the pad", len(played) == 1
      and [(h[2], h[3], h[4]) for h in hits if h[0]] == [(60 * j, 30, 0x100) for j in (1, 2, 3)], hits)
for f, name, want in ((0x14, "Triplet 4: 6 hits, 40 apart", [40, 80, 120, 160, 200]), (0x28, "Dotted 8: 6 hits, 45 apart", [45, 90, 135, 180, 225])):
    build([(0, 0, 240, 100, 0, f)], duty=0.5)
    lanes([(0, 16)])
    e.uc.mem_write(HITS_USED, bytes(8 + 24 * 32))
    run(240, 128)
    got = [struct.unpack("<IIqiHH", bytes(e.uc.mem_read(HITS_USED + 8 + 24 * i, 24))) for i in range(12)]
    check(f"REP on a drum lane, {name}", len(played) == 1 and [h[2] for h in got if h[0]] == want, got)
for cond, name, want in ((101, "2:2", [1, 3, 5]), (102, "1:3", [0, 3]), (100, "1:2", [0, 2, 4]), (134, "8:8", [])):
    build([(0, 0, 240, 100, 0, 0, cond)])
    lanes([(0, 5)])
    check(f"PLAY {name} counts the lane's own passes (length 5)", [t // 1200 for t, _ in run(1200 * 6, 128)] == want, played)
rolls = []
e.stub(0x080C89D4, lambda: e.ret(rolls.pop(0)))
build([(0, 0, 240, 100, 0, 0, 50)])
lanes([(0, 4)])
rolls[:] = [50, 151, 0, 99]
check("PLAY 50 %: stock's roll (rand % 100 <= 50): 50 yes, 51 no, 0 yes, 99 no", [t // 960 for t, _ in run(960 * 4, 128)] == [0, 2])

# ---- a pitched pad note, and a pad outside the lanes ----
build([(0, 0, 120, 100, 67), (0, 9, 120, 100)])
lanes([(0, 4)])
run(900, 100)
check("a pad note with a pitch of its own (a slice) keeps it, past the sequence's scale (67); pad 10 is no lane: stock's", [(p[0], p[3]) for p in played] == [(0x100, 67)], played)


# ---- the skip: by the note's chan (0x100 | pad), never by its pitch ----
def noteon(chan, voice=0):
    played.clear()
    e.w32(STACK, chan)
    e.w32(STACK + 4, 0x55)
    e.call(e.sym["seqmod_arp_noteon_thunk"], SEQ, voice, 90, 12)
    return list(played)


build([(0, 0, 120, 100)])
lanes([(0, 4)], flag=1)
check("a drum lane's pad: stock's note-on is skipped", noteon(0x100) == [], played)
check("... with a pitch too", noteon(0x100, 67) == [], played)
check("pad 9, the same pitch (every pad's root is voice 0): stock plays it", noteon(0x108) == [(0x108, 90, 12, 0)], played)
check("pad 10 (no lane), a plain note (chan 0): stock's", len(noteon(0x109)) == 1 and len(noteon(0)) == 1)
check("a pad with no length of its own is a lane too: skipped", noteon(0x101) == [], played)
lanes([(0, 4)], flag=0)
check("Drum off: stock plays the pad", len(noteon(0x100)) == 1, played)
# ---- the note-on time hook: a skipped drum note books no note-off (1 = skip the off), as live GEN's ----
FRAME = 0x24072000


def rnote(chan):
    e.uc.mem_write(FRAME, bytes(0x80))
    e.uc.mem_write(FRAME + 0x32, struct.pack("<H", chan))          # the event's copy at sp + 0x30: chan at + 2
    e.call(e.sym["seqmod_ratchet_note"], SEQ, 0, FRAME)
    return e.uc.reg_read(UC_ARM_REG_R0)


lanes([(0, 4)], flag=1)
check("seqmod_ratchet_note: a drum lane's pad answers 1 (skip the note-off booking)", rnote(0x100) == 1)
check("... another pad answers 0 (stock books its off)", rnote(0x108) == 0)
lanes([(0, 4)], flag=0)
check("... Drum off: 0", rnote(0x100) == 0)
check("the thunk goes on at 0x0805d45b for a skip (literal in the thunk)",
      struct.pack("<I", 0x0805D45B) in bytes(e.uc.mem_read(e.sym["seqmod_ratchet_on_thunk"] & ~1, 64)))

print("\n%d failed" % fails)
sys.exit(1 if fails else 0)
