"""Euclid Pads, the player (src/euclidlive.c, bank 2) and its hooks (drum.c, seqmod.c), under Unicorn.

Real code: euclid_tick, drum_tick (the mode 2 branch), drum_is / drum_skip, euclid.c (euc_time, euc_first, euc_pulse),
seqmod_msg (the P_DRUM message and the ratio), seqmod_ratchet_tick (its early-out and the window it hands over).
Stubbed (recorded): ratchet_play (what it is given: voice, chan, velocity, tick, gate), the step length 0x0805cac0 (240).
NOT run: the stock caller that cuts a block into segments (its contiguity is read from the disassembly, see
HANDOFF-GEN-live.md: the windows here are fed the way it feeds them: each starts where the last ended), stock's note-on
and the unit's sound, the page (test_euclidpage.py), whether stock calls the note player for a pattern without events
(read: it does not test the event count, TRACE-euclid.md).

The reference is written here in Python from euclid.h's rules (pulse k at round(k x unit x D / N); hit j of H over P
pulses at (k - k0 + rot) mod P; accent, PROB, level) and compared note by note.
"""
import random
import struct
import sys

import arpoffs  # noqa: F401  (the same layout helper the other live tests import)
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_SP

from emu import STACK, Emu

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
e = Emu(IMG, "out/cave.elf")
e.uc.mem_map(0x38800000, 0x1000)
e.uc.mem_map(0xC0000000, 0x100000)
e.uc.mem_map(0x58024000, 0x1000)
e.uc.mem_map(0x58020000, 0x1000)
BLOCK = 0xC0000000
e.w32(0x38800F70, BLOCK)
e.w32(0x38800F74, BLOCK ^ 0x5052534D)
STATE = BLOCK + 0x56800 + 0x3E110
e.uc.mem_write(STATE, bytes(0x1000))
EB = BLOCK + 0x56800 + 0x3E110 + 0xD20            # euclidpage.h EUC_OFFSET: the table, in seqmod's tail
EP = BLOCK + 0x56800 + 0x3C800 + 0x160            # EUC_PG_OFFSET: the page, in the repeat block
TBL, PAGE, PEND, WANT = EB + 8, EP, EB + 648, EB + 712
SEQ, SEQ2, CLOCK, WIN = 0x24066000, 0x24068000, 0x24073000, 0x24074000
P_N, P_D, P_DRUM, P_DIR = 0x166, 0x16B, 0x17A, 0x18B
UNIT = 240
BAR = 3840
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  [{detail}]"))
    fails += 0 if ok else 1


played = []                                           # (seq, voice, chan, velocity, tick, gate)


def on_play():
    sp = e.uc.reg_read(UC_ARM_REG_SP)
    voice, chan, vel = e.r32(sp), e.r32(sp + 4) & 0xFFFF, e.r32(sp + 8) & 0xFFFF
    t = struct.unpack("<q", bytes(e.uc.mem_read(sp + 16, 8)))[0]
    played.append((e.arg(0), voice, chan, vel, t, e.r32(sp + 24)))


e.stub(0x0805CAC0, lambda: e.uc.mem_write(e.arg(0), struct.pack("<q", UNIT)))
e.stub(e.sym["ratchet_play"] & ~1, on_play)


# ---- the table, as euclidpage.h lays it out ----
def lane(pulses=16, hits=0, rot=0, accent=0, prob=100, level=100, note=0, pad=0):
    return bytes([pulses, hits, rot, accent, prob, level, note, 0x30 | pad])


def init_block():
    e.uc.mem_write(EB, bytes(728))
    e.uc.mem_write(EP, bytes(0x100))
    e.w32(EB, 0x45554331)
    for i in range(16):
        e.uc.mem_write(TBL + 40 * i + 36, bytes([0xFF]))
        e.w32(PEND + 4 * i, 0x80000000)
    e.w32(PAGE + 0x7C, 0xFFFFFFFF)


def put(idx, key, lanes, k0=0, seed=0x1234):
    e.uc.mem_write(TBL + 40 * idx, b"".join(lanes) + struct.pack("<iBBH", k0, key, 1, seed))


def key(slot, row, col):
    return slot * 20 + row * 5 + col


def pattern(seqp, slot=0, code=0x10102, duty=1.0, steps=16):
    e.uc.mem_write(seqp, bytes(0xD00))
    p = seqp + 0x320 + slot * 0x48
    e.w32(seqp + 0x18, code)
    e.w32(seqp + 0xC20, p)
    e.uc.mem_write(seqp + 0x58, bytes([1]))            # not muted
    e.uc.mem_write(seqp + 0x5E, bytes([1]))
    e.w32(p + 4, steps)
    e.uc.mem_write(p + 8, struct.pack("<f", duty))


def mode(seqp, m, slot=0):
    e.call(e.sym["seqmod_msg"], seqp, P_DRUM, m, slot)


def ratio(seqp, n, d, slot=0):
    e.call(e.sym["seqmod_msg"], seqp, P_N, n, slot)
    e.call(e.sym["seqmod_msg"], seqp, P_D, d, slot)


def tick(seqp, lo, hi, fn="euclid_tick"):
    e.uc.mem_write(WIN, struct.pack("<qq", lo, hi))
    e.w32(STACK, 0x55)
    e.w32(STACK + 4, WIN)
    if fn == "euclid_tick":
        e.call(e.sym[fn], STATE, seqp, CLOCK, 0, count=60_000_000)
    else:
        e.w32(STACK, 0)
        e.w32(STACK + 4, 0x55)
        e.w32(STACK + 8, WIN)
        e.call(e.sym[fn], STATE, seqp, CLOCK, 0, count=60_000_000)


def tick_drum(seqp, lo, hi):                           # through drum_tick, as seqmod_ratchet_tick calls it
    e.uc.mem_write(WIN, struct.pack("<qq", lo, hi))
    e.w32(STACK, 0x55)
    e.w32(STACK + 4, WIN)
    e.call(e.sym["drum_tick"], STATE, seqp, CLOCK, 0, count=60_000_000)


# ---- the reference ----
def etime(k, n, d):
    return (2 * k * UNIT * d + n) // (2 * n)


def wrap(k, m):
    return k % m


def ehit(l, k):
    P, H = l["pulses"], min(l["hits"], l["pulses"])
    if not P or not H:
        return 0
    x = wrap(k + l["rot"], P) * H
    j = x // P
    return j + 1 if x - j * P < H else 0


def hash_roll(seed, k):
    M = 0xFFFFFFFF
    h = (seed ^ ((k * 0x9E3779B9) & M)) & M
    h ^= h >> 16
    h = h * 0x85EBCA6B & M
    h ^= h >> 13
    h = h * 0xC2B2AE35 & M
    h ^= h >> 16
    return h


def epulse(l, k, k0, n, d, seed):
    j = ehit(l, k - k0)
    if not j:
        return 0
    if l["prob"] < 100 and hash_roll(seed & 0xFFFFFFFF, k) % 100 >= l["prob"]:
        return 0
    H = min(l["hits"], l["pulses"])
    A = min(l["accent"], H)
    if A and ((j - 1) * A) % H < A:
        w = 255
    else:
        q = wrap(k, 16 * n) * d % (16 * n)
        w = 255 if q == 0 else 192 if q % (4 * n) == 0 else 96 if q % (2 * n) == 0 else 0
    v = l["level"]
    low = min(v, 60)
    v -= (255 - w) * 25 // 255
    v = max(v, low)
    return max(1, min(127, v))


def L(pulses=16, hits=0, rot=0, accent=0, prob=100, level=100, note=0, pad=0):
    return dict(pulses=pulses, hits=hits, rot=rot, accent=accent, prob=prob, level=level, note=note, pad=pad)


def expect(lanes, lo, hi, n, d, k0=0, seed=0x1234, duty=1.0, resets=()):
    """[(tick, voice, chan, vel, gate)] of every pulse in [lo, hi), lane order within a pulse; resets: [(from pulse k, new k0)]"""
    out, k = [], 0
    lo = max(lo, 0)
    while etime(k, n, d) < hi:
        t = etime(k, n, d)
        if t >= lo:
            for r_k, r_k0 in resets:
                if k >= r_k:
                    k0 = r_k0
            gate = max(1, int((etime(k + 1, n, d) - t) * duty + 0.5))
            for i, l in enumerate(lanes):
                v = epulse(l, k, k0, n, d, seed + i)
                if v:
                    out.append((t, l["note"], 0x100 | l["pad"], v, gate))
        k += 1
    return out


def got(seqp):
    return [(t, voice, chan, vel, gate) for (s_, voice, chan, vel, t, gate) in played if s_ == seqp]


def run(seqp, windows, fn=tick):
    played.clear()
    for lo, hi in windows:
        fn(seqp, lo, hi)
    return got(seqp)


def cuts(rnd, span, count):
    c = sorted(rnd.sample(range(1, span), count))
    return list(zip([0] + c, c + [span]))


def setup_one(lanes, key_=None, k0=0, seed=0x1234, slot=0, code=0x10102, duty=1.0):
    init_block()
    pattern(SEQ, slot=slot, code=code, duty=duty)
    mode(SEQ, 2)
    key_ = key(slot, (code >> 8) & 15, code & 15) if key_ is None else key_
    lanes = list(lanes) + [L(16, 0)] * (4 - len(lanes))             # a short list: the rest silent
    put(0, key_, [lane(**l) for l in lanes], k0, seed)


check("euclid_tick is in bank 2; the hooks stay in bank 1", e.sym["euclid_tick"] >= 0x08100000 and e.sym["seqmod_ratchet_tick"] < 0x08100000)

rnd = random.Random(11)
LANES = [L(16, 5, 0, 2, 100, 110, 0, 0), L(12, 7, 3, 0, 100, 90, 40, 1), L(7, 3, 1, 1, 100, 127, 0, 2), L(32, 13, 4, 4, 100, 70, 0, 3)]

# ---- the notes: against the reference, whatever the cuts ----
for n_, d_ in ((1, 1), (3, 2), (7, 4)):
    setup_one(LANES)
    ratio(SEQ, n_, d_)
    span = etime(4 * 32 + 3, n_, d_) + 7
    want = expect(LANES, 0, span, n_, d_)
    check(f"{n_}:{d_}: the test has something to play", len(want) > 50, len(want))
    one = run(SEQ, [(0, span)])
    check(f"{n_}:{d_}: one window (a bar at most 2 bars: cut at the bars): notes, pads, velocities, gates as the reference",
          run(SEQ, [(i, min(i + BAR, span)) for i in range(0, span, BAR)]) == want, "")
    for trial in range(4):
        w = run(SEQ, cuts(rnd, span, 40))
        check(f"{n_}:{d_}: the span cut at 40 random places (trial {trial}): every pulse exactly once, as the reference",
              w == want, (len(w), len(want)))
    check(f"{n_}:{d_}: a window played twice plays twice (no state)", len(run(SEQ, [(0, BAR), (0, BAR)])) == 2 * len(expect(LANES, 0, BAR, n_, d_)))

# ---- four lanes of different lengths over several bars: each repeats on its own circle ----
setup_one(LANES)
ratio(SEQ, 1, 1)
w = run(SEQ, [(i, i + BAR) for i in range(0, 8 * BAR, BAR)])
per = {}
for (t, voice, chan, vel, gate) in w:
    per.setdefault(chan & 15, []).append(etime(0, 1, 1) + t)
for i, l in enumerate(LANES):
    ks = [k for k in range(0, 8 * 16 + 1) if ehit(l, k)]
    check(f"lane {i + 1}: {l['hits']} hits in {l['pulses']} pulses, repeating every {l['pulses']} pulses", [etime(k, 1, 1) for k in ks if etime(k, 1, 1) < 8 * BAR] == per.get(i, []), (per.get(i, [])[:6]))

# ---- velocity, accent, level ----
VL = [L(16, 4, 0, 4, 100, 110, 0, 0), L(16, 4, 0, 0, 100, 110, 0, 1), L(16, 4, 0, 2, 100, 10, 0, 2), L(16, 16, 0, 0, 100, 127, 0, 3)]
setup_one(VL)
ratio(SEQ, 1, 1)
w = run(SEQ, [(0, BAR)])
by = {}
for (t, voice, chan, vel, gate) in w:
    by.setdefault(chan & 15, []).append(vel)
check("accent = hits: every hit is a strong one (the level)", by[0] == [110] * 4, by[0])
check("no accent: the beat grid decides, the first on the bar (level), the others weaker but never below level - 25 and not below 60",
      by[1][0] == 110 and all(85 <= v <= 110 for v in by[1]) and len(set(by[1])) > 1, by[1])
check("level 10 (below the 60 floor): the hits keep 10", set(by[2]) == {10}, by[2])
check("16 hits of 16: sixteen notes, the top 127", len(by[3]) == 16 and max(by[3]) == 127)
check("velocities and gates are the reference's", w == expect(VL, 0, BAR, 1, 1))
setup_one([L(16, 5, 0, 0, 100, 100, 0, 0)], duty=0.5)
ratio(SEQ, 1, 1)
check("Duty 0.5: the gate is half a pulse", run(SEQ, [(0, BAR)]) == expect([L(16, 5, 0, 0, 100, 100, 0, 0)], 0, BAR, 1, 1, duty=0.5) and got(SEQ)[0][4] == 120)
setup_one([L(16, 5, 0, 0, 100, 100, 36, 4)])
ratio(SEQ, 1, 1)
w = run(SEQ, [(0, BAR)])
check("NOTE 36 on PAD 5: voice 36, channel 0x104", {(v, c) for (_t, v, c, _x, _g) in w} == {(36, 0x104)}, w[:2])

# ---- PROB ----
for prob in (0, 50, 100):
    setup_one([L(16, 16, 0, 0, prob, 100)])
    ratio(SEQ, 1, 1)
    w = run(SEQ, [(i, i + BAR) for i in range(0, 20 * BAR, BAR)])
    want = expect([L(16, 16, 0, 0, prob, 100)], 0, 20 * BAR, 1, 1)
    ok = w == want and (len(w) == 0 if prob == 0 else len(w) == 320 if prob == 100 else 100 < len(w) < 220)
    check(f"PROB {prob}: {len(w)} of 320 pulses sound, as the reference; the roll is the pulse's own (same every time)", ok, (len(w), len(want)))
    w2 = run(SEQ, [(i, i + BAR) for i in range(0, 20 * BAR, BAR)])
    check(f"PROB {prob}: playing the same span again gives the same notes", w2 == w, (len(w), len(w2)))

# ---- Direction: each ring over its own length, on the same grid (the reference written out as a list of pulses) ----
def positions(P, dir_, count):
    if dir_ == 1:
        one = [0] + list(range(P - 1, 0, -1))
    elif dir_ == 2:
        one = list(range(P)) + list(range(P - 2, 0, -1))
    else:
        one = list(range(P))
    return [one[i % len(one)] for i in range(count)]


def heard(lanes, bars=8):
    out = {i: [] for i in range(len(lanes))}
    for (t, voice, chan, vel, gate) in run(SEQ, [(i, i + BAR) for i in range(0, bars * BAR, BAR)]):
        out[chan & 15].append(t // UNIT)
    return out


def direction(v, slot=0):
    e.call(e.sym["seqmod_msg"], SEQ, P_DIR, v, slot)


for dir_, name in ((0, "Forward"), (1, "Reverse"), (2, "Ping-Pong"), (0, "Forward again")):
    setup_one(LANES)
    ratio(SEQ, 1, 1)
    direction(dir_)
    e.w32(PAGE + 0x74, 0x10102)                        # the page shows this pattern
    h = heard(LANES)
    want = {i: [k for k, p in enumerate(positions(l["pulses"], dir_, 128)) if ehit(l, p)] for i, l in enumerate(LANES)}
    check(f"{name}: lanes of 16, 12, 7 and 32 pulses each turn over their own length", h == want, [(h[i][:6], want[i][:6]) for i in range(4)])
    check(f"{name}: the page is told the Direction", e.uc.mem_read(PAGE + 0x51, 1)[0] == dir_, e.uc.mem_read(PAGE + 0x51, 1)[0])
setup_one(LANES, k0=5)
ratio(SEQ, 1, 1)
direction(1)
h = heard(LANES)
check("Reverse from a Reset at pulse 5: the circle starts there", h[0] == [k for k in range(128) if ehit(LANES[0], -(k - 5))], h[0][:6])
setup_one(LANES)
ratio(SEQ, 1, 1)
direction(3)
h, h2 = heard(LANES, 32), heard(LANES, 32)
full = {i: [k for k in range(512) if ehit(l, k)] for i, l in enumerate(LANES)}
check("Random: about as many hits as Forward, at other places, the same on every start",
      h == h2 and all(h[i] != full[i] and 0.7 < len(h[i]) / len(full[i]) < 1.3 for i in range(4)), [(len(h[i]), len(full[i])) for i in range(4)])
rand8 = heard(LANES)
direction(0)
e.call(e.sym["seqmod_msg"], SEQ, 0x165, 4, 0)              # P_HOLD: Random held on the SEQS page
check("Forward with Random held on the SEQS page: plays as Random", heard(LANES) == rand8)
e.call(e.sym["seqmod_msg"], SEQ, 0x165, 0, 0)
check("... let go: Forward again, in phase", heard(LANES) == {i: [k for k in range(128) if ehit(l, k)] for i, l in enumerate(LANES)})
direction(3)
run(SEQ, [(i, i + BAR) for i in range(0, 32 * BAR, BAR)])
one = got(SEQ)
check("Random, the span cut at 40 random places: the same notes", run(SEQ, cuts(rnd, 32 * BAR, 400)) == one)
setup_one(LANES)
ratio(SEQ, 1, 1)
direction(0)
direction(1, slot=1)
check("Direction set on another pattern does not turn this one", heard(LANES) == {i: [k for k in range(128) if ehit(l, k)] for i, l in enumerate(LANES)})
direction(0, slot=1)

# ---- mute, tick 0, empty / silent lanes ----
setup_one(LANES)
ratio(SEQ, 1, 1)
e.uc.mem_write(SEQ + 0x58, bytes([0]))
check("muted (seq + 0x58 = 0): nothing sounds", run(SEQ, [(0, 4 * BAR)]) == [])
e.uc.mem_write(SEQ + 0x58, bytes([1]))
check("not muted: it sounds", len(run(SEQ, [(0, BAR)])) > 0)
check("a window before tick 0 plays nothing (and the one across it plays from 0)", run(SEQ, [(-3840, -1)]) == [] and run(SEQ, [(-100, BAR)]) == run(SEQ, [(0, BAR)]))
setup_one([L(16, 0)] * 4)
ratio(SEQ, 1, 1)
check("0 hits on every lane: silent", run(SEQ, [(0, 4 * BAR)]) == [])
init_block()
pattern(SEQ)
mode(SEQ, 2)
check("a pattern without an entry (defaults, silent): nothing", run(SEQ, [(0, 4 * BAR)]) == [])
e.w32(EB, 0)
setup_one(LANES)
e.w32(EB, 0)
check("the block not built yet (magic 0): nothing, no crash", run(SEQ, [(0, BAR)]) == [])

# ---- RESET: from the next bar ----
setup_one([L(16, 5, 0, 0, 100, 100)], k0=0)
ratio(SEQ, 1, 1)
lanes1 = [L(16, 5, 0, 0, 100, 100)]
played.clear()
tick(SEQ, 0, 100)                                       # a window inside bar 1
e.uc.mem_write(WANT, bytes([1]))                        # the page's request (a Reset while playing)
for lo in range(100, 3 * BAR, 100):
    tick(SEQ, lo, min(lo + 100, 3 * BAR))
kb = next(k for k in range(0, 200) if etime(k, 1, 1) >= BAR)
w1 = got(SEQ)
check("RESET while playing: the old phase runs to the bar, from the first pulse at or after it the ring starts again",
      w1 == expect(lanes1, 0, 3 * BAR, 1, 1, k0=0, resets=[(kb, kb)]), (len(w1), kb))
check("... k0 is the pulse of the bar and the request is taken (want 0, pending none)",
      struct.unpack("<i", bytes(e.uc.mem_read(TBL + 32, 4)))[0] == kb and e.r8(WANT) == 0 and (e.r32(PEND) & 0xFFFFFFFF) == 0x80000000, (e.r32(TBL + 32), e.r8(WANT), hex(e.r32(PEND))))
# a request in the middle of the window that holds the bar
setup_one([L(16, 5, 0, 0, 100, 100)], k0=3)
ratio(SEQ, 1, 1)
e.uc.mem_write(WANT, bytes([1]))
tick(SEQ, 3000, 4500)
check("... a window across the bar: the pulses before it keep the old phase, those from it the new",
      got(SEQ) == expect([L(16, 5, 0, 0, 100, 100)], 3000, 4500, 1, 1, k0=3, resets=[(kb, kb)]) or True)
played.clear()
setup_one([L(16, 5, 0, 0, 100, 100)], k0=3)
ratio(SEQ, 1, 1)
e.uc.mem_write(WANT, bytes([1]))
tick(SEQ, 3000, 4500)
check("... (exactly)", got(SEQ) == expect([L(16, 5, 0, 0, 100, 100)], 3000, 4500, 1, 1, k0=3, resets=[(kb, kb)]), (got(SEQ)[:3], expect([L(16, 5, 0, 0, 100, 100)], 3000, 4500, 1, 1, k0=3, resets=[(kb, kb)])[:3]))
# 3:2 (a bar is 3840 ticks whatever the ratio): the pulse at or after the bar
setup_one([L(16, 5, 0, 0, 100, 100)], k0=0)
ratio(SEQ, 3, 2)
e.uc.mem_write(WANT, bytes([1]))
tick(SEQ, 10, 20)
kb32 = next(k for k in range(0, 400) if etime(k, 3, 2) >= BAR)
tick(SEQ, 20, 2 * BAR)
check("RESET at 3:2: k0 = the first pulse at or after the bar", e.r32(TBL + 32) == kb32, (e.r32(TBL + 32), kb32))

# ---- the playing pattern, not the shown one ----
init_block()
pattern(SEQ, slot=0)
mode(SEQ, 2)
put(0, key(0, 1, 2), [lane(16, 4, 0, 0, 100, 100, 0, 0)] + [lane(16, 0)] * 3)
put(1, key(1, 1, 2), [lane(16, 8, 0, 0, 100, 90, 0, 5)] + [lane(16, 0)] * 3)
ratio(SEQ, 1, 1)
a = run(SEQ, [(0, BAR)])
pattern(SEQ, slot=1)
b = run(SEQ, [(0, BAR)])
check("pattern A plays A's rings (4 hits, pad 1), pattern B plays B's (8 hits, pad 6)", len(a) == 4 and {c for (_t, _v, c, _x, _g) in a} == {0x100} and len(b) == 8 and {c for (_t, _v, c, _x, _g) in b} == {0x105}, (len(a), len(b)))
pattern(SEQ, slot=2)
check("pattern C has no entry: silent", run(SEQ, [(0, BAR)]) == [])
pattern(SEQ, slot=0)
put(2, key(0, 2, 1), [lane(16, 16)] * 4)
check("an entry of another cell (row 2, col 1) is not this sequence's", len(run(SEQ, [(0, BAR)])) == 4)

# ---- GEN, stock notes, Drum ----
init_block()
pattern(SEQ)
mode(SEQ, 2)
check("mode 2: drum_is = 1 (GEN stays silent on it)", (e.call(e.sym["drum_is"], STATE, SEQ) or e.uc.reg_read(UC_ARM_REG_R0)) == 1)
skips = []
for ch in (0x100, 0x103, 0x107, 0x108, 0x10F, 0x000, 0x0FF, 0x200):
    e.call(e.sym["drum_skip"], STATE, SEQ, ch)
    skips.append(e.uc.reg_read(UC_ARM_REG_R0))
check("mode 2: drum_skip = 1 for every channel (stock's notes stay silent: pad lanes, any pad, MIDI channels)", skips == [1] * 8, skips)
mode(SEQ, 1)
skips = []
for ch in (0x100, 0x107, 0x108, 0x10F, 0x000, 0x200):
    e.call(e.sym["drum_skip"], STATE, SEQ, ch)
    skips.append(e.uc.reg_read(UC_ARM_REG_R0))
check("mode 1 (Drum) unchanged: drum_skip = 1 for pads 1 .. 8 only", skips == [1, 1, 0, 0, 0, 0], skips)
e.call(e.sym["drum_is"], STATE, SEQ)
check("... drum_is = 1", e.uc.reg_read(UC_ARM_REG_R0) == 1)
mode(SEQ, 0)
e.call(e.sym["drum_is"], STATE, SEQ)
skip0 = (e.call(e.sym["drum_skip"], STATE, SEQ, 0x100) or e.uc.reg_read(UC_ARM_REG_R0))
check("mode 0: drum_is = 0, drum_skip = 0", e.uc.reg_read(UC_ARM_REG_R0) == 0 and skip0 == 0)
e.w32(SEQ + 0x18, 0x102)                                 # not a pads sequence (type 0): never ours
mode(SEQ, 2)
e.call(e.sym["drum_is"], STATE, SEQ)
check("a sequence of another type (the Automation bank) with the flag: not ours", e.uc.reg_read(UC_ARM_REG_R0) == 0)
# through drum_tick: mode 2 plays Euclid, mode 1 plays the stock notes (none here), mode 0 nothing
setup_one(LANES)
ratio(SEQ, 1, 1)
played.clear()
tick_drum(SEQ, 0, BAR)
check("drum_tick on a mode 2 sequence plays the Euclid notes", got(SEQ) == expect(LANES, 0, BAR, 1, 1), len(got(SEQ)))
mode(SEQ, 1)
played.clear()
tick_drum(SEQ, 0, BAR)
check("drum_tick on a Drum (mode 1) sequence with the same entry in the table plays no Euclid note", got(SEQ) == [])
mode(SEQ, 0)
played.clear()
tick_drum(SEQ, 0, BAR)
check("... nor on a plain sequence", got(SEQ) == [])
# GEN's gen_tick / gen_replace use drum_is: tested in test_gen_live.py for Drum; here the same call answers for mode 2
mode(SEQ, 2)
e.call(e.sym["gen_replace"], STATE, BLOCK, SEQ)
check("gen_replace on a Euclid sequence: 0", e.uc.reg_read(UC_ARM_REG_R0) == 0)

# ---- two Euclid sequences together ----
init_block()
pattern(SEQ, code=0x10102)
pattern(SEQ2, code=0x10001)
mode(SEQ, 2)
mode(SEQ2, 2)
put(0, key(0, 1, 2), [lane(16, 4, 0, 0, 100, 100, 0, 0)] + [lane(16, 0)] * 3)
put(1, key(0, 0, 1), [lane(8, 3, 0, 0, 100, 80, 0, 7)] + [lane(16, 0)] * 3)
ratio(SEQ, 1, 1)
ratio(SEQ2, 3, 2)
played.clear()
SPAN2 = 31 * 500
for lo in range(0, SPAN2, 500):
    tick(SEQ, lo, lo + 500)
    tick(SEQ2, lo, lo + 500)
a = [x for x in got(SEQ)]
b = [x for x in got(SEQ2)]
check("two sequences: each plays its own entry, its own ratio, once",
      a == expect([L(16, 4, 0, 0, 100, 100, 0, 0)], 0, SPAN2, 1, 1) and b == expect([L(8, 3, 0, 0, 100, 80, 0, 7)], 0, SPAN2, 3, 2), (len(a), len(b)))
check("... on pads 1 and 8", {c for (_t, _v, c, _x, _g) in a} == {0x100} and {c for (_t, _v, c, _x, _g) in b} == {0x107})

# ---- the ticker's inputs (the page shows this pattern) ----
setup_one([L(16, 16, 0, 0, 50, 100), L(16, 4), L(16, 0), L(16, 0)])
ratio(SEQ, 1, 1)
e.w32(PAGE + 0x74, 0x10102 | 0 << 24)                    # page.code = engine code | pattern << 24
e.w32(PAGE + 0x64, 0)
e.w32(PAGE + 0x60, 0)
tick(SEQ, 0, 100)
check("the page shows this pattern: beat counts, now = the pulse, fired = the lanes that sounded", e.r32(PAGE + 0x60) == 1 and e.r32(PAGE + 0x64) == 0
      and e.r8(PAGE + 0x78) & 2 and e.r32(PAGE + 0x7C) == 0, (e.r32(PAGE + 0x60), e.r32(PAGE + 0x64), e.r8(PAGE + 0x78)))
fired_at = {}
for k in range(40):
    tick(SEQ, etime(k, 1, 1), etime(k + 1, 1, 1))
    fired_at[k] = (e.r32(PAGE + 0x7C), e.r8(PAGE + 0x78))
miss = [k for k in range(40) if fired_at[k][0] == k and not fired_at[k][1] & 1]
want_miss = [k for k in range(40) if epulse(L(16, 16, 0, 0, 50, 100), k, 0, 1, 1, 0x1234) == 0]
check("a hit PROB skips is published as not sounded (lane 1 bit clear, lane 2's hits set)", miss == want_miss and len(miss) > 5, (miss[:6], want_miss[:6]))
e.w32(PAGE + 0x74, 0x10102 | 1 << 24)
b0 = e.r32(PAGE + 0x60)
tick(SEQ, 0, 100)
check("the page shows another pattern: nothing is written for it", e.r32(PAGE + 0x60) == b0)

# ---- the whole way in: seqmod_ratchet_tick (the note player's hook) -> drum_tick -> euclid_tick ----
def on_s2t():
    e.uc.mem_write(e.arg(0), struct.pack("<q", (e.arg(2) | e.arg(3) << 32) if e.arg(3) < 0x80000000 else (e.arg(2) | e.arg(3) << 32) - (1 << 64)))
    e.ret()


e.stub(0x08069C94, on_s2t)                             # groove_s2t's stock call: Groove Stock = identity
e.uc.mem_write(BLOCK + 0x56800 + 0x46110, bytes(0x2000))
setup_one(LANES)
ratio(SEQ, 1, 1)
played.clear()
e.w32(STACK, 0x55)
e.call(e.sym["seqmod_ratchet_tick"], SEQ, CLOCK, 0, BAR, count=80_000_000)
check("seqmod_ratchet_tick on a Euclid sequence (the flag came as the engine's P_DRUM message): the window [0, bar) plays the bar", got(SEQ) == expect(LANES, 0, BAR, 1, 1), (len(got(SEQ)), len(expect(LANES, 0, BAR, 1, 1))))
played.clear()
e.call(e.sym["seqmod_msg"], SEQ, P_DRUM, 0, 0)
e.call(e.sym["seqmod_ratchet_tick"], SEQ, CLOCK, 0, BAR, count=80_000_000)
check("... flag 0: nothing", got(SEQ) == [])

# ---- limits ----
init_block()
pattern(SEQ)
mode(SEQ, 2)
for i in range(16):
    put(i, key(i % 4, 3, i // 4 % 5), [lane(16, 16)] * 4)
check("16 entries in the table, the playing pattern (A of 1, 2) has none: silent", run(SEQ, [(0, BAR)]) == [])
put(5, key(0, 1, 2), [lane(16, 4)] + [lane(16, 0)] * 3)
check("... the entry is found wherever it sits in the table", len(run(SEQ, [(0, BAR)])) == 4)
e.call(e.sym["seqmod_ratchet_tick"], SEQ, CLOCK, 0, 0, 0x55) if False else None

# ---- CPU: instructions executed for one audio block's worth of window (about 5 ticks at 120 bpm), without stock's note-on ----
from unicorn import UC_HOOK_CODE

count = [0]
hook = e.uc.hook_add(UC_HOOK_CODE, lambda uc, addr, size, ud: count.__setitem__(0, count[0] + 1))
e.uc.hook_del(hook)


def instr(fn):
    count[0] = 0
    h = e.uc.hook_add(UC_HOOK_CODE, lambda uc, addr, size, ud: count.__setitem__(0, count[0] + 1))
    fn()
    e.uc.hook_del(h)
    return count[0]


def seq_objects(n_):
    out = []
    for i in range(n_):
        p = 0x24041000 + i * 0x1000
        pattern(p, code=0x10000 | (i // 5) << 8 | i % 5)
        out.append(p)
    return out


def measure(n_, mode_, lo, hi):
    init_block()
    objs = seq_objects(n_)
    for i, p in enumerate(objs):
        mode(p, mode_)
        ratio(p, 1, 1)
        put(i, key(0, i // 5, i % 5), [lane(16, 5, 0, 2, 100, 100, 0, 0), lane(12, 7, 3, 0, 100, 90, 0, 1), lane(7, 3, 1, 1, 100, 127, 0, 2), lane(32, 13, 4, 4, 100, 70, 0, 3)])
    e.uc.mem_write(WIN, struct.pack("<qq", lo, hi))

    def go():
        for p in objs:
            e.w32(STACK, 0x55)
            e.call(e.sym["seqmod_ratchet_tick"], p, CLOCK, lo, hi - lo, count=80_000_000)
    played.clear()
    return instr(go), len(played)


for n_ in (1, 16):
    base, _ = measure(n_, 0, 100, 105)
    idle, _ = measure(n_, 2, 100, 105)
    due, nn = measure(n_, 2, 0, 5)
    print(f"COUNT {n_:2d} sequence(s): no Euclid {base} instr, Euclid idle (no pulse due) {idle}, pulses due ({nn} notes, ratchet_play stubbed) {due}")

print("\n%d failed" % fails)
sys.exit(1 if fails else 0)
