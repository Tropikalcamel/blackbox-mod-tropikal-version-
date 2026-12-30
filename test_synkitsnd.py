#!/usr/bin/env python3
"""The Synth Kit's sound (synkit.c, LXR 1g) and the LXR filter types, on the built image: the engine's own note and block functions,
256 samples at a time. Every slot heard, silent ones free of cost, Choke, each slot's own level, pitch and filter, Env 2; then one plain
LXR pad: a filter type of its own is not filtered a second time by the pad's 24 dB filter (LXR 1f and before did), type BB still is.
Not covered: CPU time on the unit, and how it sounds to an ear.
    python3 test_synkitsnd.py"""
import cmath
import math
import os
import struct
import sys

os.chdir(os.path.dirname(os.path.abspath(__file__)))
_s = open("test_lxr_tabs.py", encoding="utf-8").read()
exec(compile(_s[:_s.index("\n# ---- 1. the tab bar ----")], "test_lxr_tabs.py (setup)", "exec"))
from unicorn import UC_HOOK_CODE  # noqa: E402

SK, SKS = MEM + 0x56800 + 0x4F010, 76
VOICES, RUN = LST + 0x4000, LST + 0x8000                     # the kit's struct lxr_state, struct sk_run
PAD, BUF, L, R, BANK, CMD = 0xC2000000, 0xC2001000, 0xC2002000, 0xC2003000, 0xC2010000, 0xC2001800
WHITE = [36, 38, 40, 41, 43, 45, 47, 48]
Q, N = 0, 256
F = dict(level=(0, "<i"), pitch=(4, "<i"), cut=(8, "<h"), res=(10, "<h"), a2=(20, "<h"), choke=(28, "<h"))
e.w32(PAD + 0x18, 0)                                         # pad 1
e.w32(PAD + 0xF4, 1)
e.stub(0x0804D8E8, lambda: e.ret(N))


def _chans():
    e.w32(e.arg(1), L)
    e.w32(e.arg(2), R)


e.stub(0x0804D944, _chans)


def sk(i, name, v):
    a, f = (2 + 2 * int(name[1:]), "<h") if name[0] == "k" else (44 + F[name][0], F[name][1])
    uc.mem_write(SK + 8 + SKS * i + a, struct.pack(f, v))


def note(n, vel=100, op=2):
    uc.mem_write(CMD, struct.pack("<IIIII", op, 0, 0, n, vel))
    e.call("insert_cmd_b2", MEM, LST, PAD, CMD, count=5_000_000)
    return e.r8(CMD)


def block(n=1):
    out = []
    for _ in range(n):
        uc.mem_write(L, bytes(4 * N))
        uc.mem_write(R, bytes(4 * N))
        e.w32(STACK, BUF)
        e.w32(STACK + 4, 0)
        e.call("insert_process_b2", BANK, MEM, LST, PAD, BUF, 0, count=50_000_000)
        out += struct.unpack(f"<{N}f", uc.mem_read(L, 4 * N))
    return out


def rms(x):
    return math.sqrt(sum(v * v for v in x) / len(x))


def bright(x):
    """the share of the step from sample to sample: high = more treble"""
    return rms([b - a for a, b in zip(x, x[1:])]) / (rms(x) + 1e-12)


def live():
    return list(uc.mem_read(RUN + 4, 8))


def ticks():
    for _ in range(16):                                      # one pad's settings each
        e.call("insert_tick_b2", BANK, MEM, LST, count=5_000_000)


def fresh():
    """a new Synth Kit, all quiet"""
    e.w32(RUN, 0)
    e.call("sk_make", MEM, Q, count=1_000_000)
    ticks()


fresh()
block()
check("nothing played: silence", rms(block()) == 0 and live() == [0] * 8, live())
peaks = []
for i in range(6):
    fresh()
    taken = note(WHITE[i]) == 0
    x = block(6)
    peaks.append((taken, round(max(map(abs, x)), 3), live().count(0)))
check("each of the six types is heard, by its own key, alone", all(t and 0.02 < p < 2.5 and z == 7 for t, p, z in peaks), peaks)
fresh()
for n in WHITE[6:] + [35, 37, 39, 42, 49, 61, 100]:
    note(n)
check("empty slots and other keys: silent", rms(block(2)) == 0 and live() == [0] * 8, live())
for op, n in ((0x18, 0), (0x8B, 0), (2, 60), (2, 0)):
    fresh()
    note(n, op=op)
    check(f"the pad itself (command {op:#x}, note {n}) plays slot 1", live()[0] and rms(block(2)) > 0.01 and live()[1:] == [0] * 7, live())

# ---- one after the other and together ----
one = []
for n in (WHITE[0], WHITE[1]):
    fresh()
    sk(0, "pitch", -12000)
    sk(1, "pitch", 7000)
    note(n)
    one.append(block(4))
fresh()
sk(0, "pitch", -12000)
sk(1, "pitch", 7000)
note(WHITE[0])
note(WHITE[1])
both = block(4)
err = max(abs(a + b - c) for a, b, c in zip(*one, both))
check("two slots at once = the sum of both", err < 1e-4, err)
f0 = [sum(1 for a, b in zip(x[256:], x[257:]) if a < 0 <= b) for x in one]
check("each at its own pitch", f0[1] > 1.5 * f0[0], f0)

fresh()
sk(3, "level", -20000)
note(WHITE[3])
low = rms(block(4))
fresh()
note(WHITE[3])
full = rms(block(4))
check("each at its own level: -20 dB", abs(20 * math.log10(low / full) + 20) < 2.5, 20 * math.log10(low / full))

for typ in (0, 6):
    b = []
    for cut in (0, -700):
        for key in (0, 1):                                   # slot 1 has the FILTER, slot 2 is the same sound without it
            fresh()
            sk(0, "cut", cut)
            for i in (0, 1):
                sk(i, "k11", typ)
                sk(i, "k0", 2)                               # a saw: the emulator's noise source is silent
            note(WHITE[key])
            b.append(bright(block(4)))
    check(f"FILTER of slot 1 darkens slot 1 only (type {'LP' if typ == 0 else 'BB'})", b[2] < 0.6 * b[0] and b[3] == b[1], b)

# ---- P.AMT: to 1.00 as before LXR 1h, on to 32 times at 2.00 as the LXR ----
def start_pitch(model, amt):
    """how fast the sine starts, in Hz: slow pitch decay, no click, no LXR filter"""
    fresh()
    i = 0 if model < 4 else 3
    for k, v in ((0, 0), (1, 0), (4, amt), (5, 1000), (6, 0), (7, 0), (9, 2), (11, 6), (14, 60), (18, 0), (19, 1000)):
        sk(i, f"k{k}", v)
    note(WHITE[i])
    x = block(4)[128:]
    up = [j for j in range(1, len(x)) if x[j - 1] < 0 <= x[j]]
    return 44100 * (len(up) - 1) / (up[-1] - up[0]) if len(up) > 1 else 0


for model in (1, 4):
    f = [start_pitch(model, a) for a in (0, 1000, 1200, 1600, 2000, 9999)]
    r = [round(v / f[0], 2) for v in f]
    want = [1, 2, 3, 9, 33, 33]
    check(f"P.AMT 0, 1.00, 1.20, 1.60, 2.00, over the top: 1, 2, 3, 9, 33 times the pitch ({'drum' if model == 1 else 'snare'})",
          all(abs(a / b - 1) < 0.12 for a, b in zip(r, want)), (r, f[0]))

# ---- Choke ----
fresh()
for i in (4, 5):
    sk(i, "choke", 2)
uc.mem_write(SK + 8 + SKS * 4 + 44 + 14, struct.pack("<h", 900))   # a long cymbal
note(WHITE[4])
block(3)
was = live()
note(WHITE[5])
x = block()
check("Choke: the hat cuts the cymbal within one block", was[4] and live()[4] in (0, 1) and live()[5] > 1, (was, live()))
block()
check("... and it stays off", live()[4] == 0, live())
fresh()
for i in (4, 5):
    sk(i, "choke", i - 3)
note(WHITE[4])
note(WHITE[5])
block(2)
check("different groups do not cut each other", live()[4] and live()[5], live())

# ---- cost ----
count = [0]
hk = uc.hook_add(UC_HOOK_CODE, lambda *a: count.__setitem__(0, count[0] + 1))


def cost():
    count[0] = 0
    block()
    return count[0] / N


fresh()
quiet = cost()
note(WHITE[0])
c1 = cost()
for i in (6, 7):
    e.call("sk_model", MEM, i, 1)
for n in WHITE:
    note(n)
c8 = cost()
uc.hook_del(hk)
print(f"    instructions per sample: idle {quiet:.0f}, one drum {c1:.0f}, eight slots {c8:.0f}")
check("a silent kit costs next to nothing", quiet < 40, quiet)
fresh()
note(WHITE[3])
n = 0
while live()[3] and n < 400:
    block()
    n += 1
check("a slot whose sound is over is not rendered any more", n < 400, n)
print(f"    the snare is dropped {n * N / 44100:.2f} s after the hit")
e.call("sk_env2", MEM, Q, 2, 0xC2001900)
uc.mem_write(SK + 8 + SKS * 2 + 44 + 20, struct.pack("<4h", 11, 22, 33, 44))
e.call("sk_env2", MEM, Q, 2, 0xC2001900)
check("Env 2: the slot's own four values", struct.unpack("<4H", uc.mem_read(0xC2001900, 8)) == (11, 22, 33, 44), uc.mem_read(0xC2001900, 8).hex())
check("a mono and a stereo buffer stay finite", all(math.isfinite(v) for v in block(2)))

# ---- a plain LXR pad: one filter at a time ----
WAVE = 0x16f
e.call("sk_drop", MEM)
uc.mem_write(STATE + 0x90, b"\1")                            # a drum, with a saw


def play(typ, cut):
    e.call("lxr_init", LST, count=5_000_000)
    app_set(0, 0xED, typ)
    app_set(0, WAVE, 2)
    e.call(0x08093ECC, APP_PADS, 0xC8, cut & 0xFFFFFFFF)
    ticks()
    note(60)
    return block(6)


got = {}
for typ, name in enumerate(("LP", "HP", "BP", "Notch", "Peak", "LP2", "BB")):
    got[name] = {c: play(typ, c) for c in (0, -600)}
    print(f"    {name:5} rms {rms(got[name][0]):.3f} / {rms(got[name][-600]):.3f}   treble {bright(got[name][0]):.2f} / {bright(got[name][-600]):.2f}")
check("all types: finite, not silent at FILTER 0", all(math.isfinite(v) for t in got.values() for x in t.values() for v in x) and all(rms(t[0]) > 0.005 for t in got.values()))
check("LP and BB: FILTER to the left darkens", all(bright(got[t][-600]) < 0.6 * bright(got[t][0]) for t in ("LP", "BB")))
treble = {k: rms(x) * bright(x) for k, x in got["HP"].items()}
check("HP keeps its treble with FILTER to the left (a second low pass took it away before)", treble[-600] > 0.7 * treble[0], treble)
check("the types differ from each other", len({round(bright(t[-600]) * 1000) for t in got.values()}) >= 6)
print(f"{fails} failed" if fails else "all passed")
sys.exit(1 if fails else 0)
