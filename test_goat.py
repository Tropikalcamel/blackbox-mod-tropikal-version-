#!/usr/bin/env python3
"""GOAT, the physical modelling engine (goat.h), on the built image.
1. sound: goat_hit / goat_run of every drum in goat_presets.json against the emulator page v39 (goat_golden.npz: its first 4096
   samples of one stroke a drum, no hand drift), once with the low pass gate and once without any filter (page: all before the filter,
   and the skin highs, x 0.7).
2. a pad: notes through insert_cmd_b2, blocks through insert_process_b2; Mono, Poly 2, the pool of four, a cut hit does not click,
   keys and ghosts, Level, the pad's filter, Mute, another model.
3. the `goat` lines: every file in instruments/GOAT gives its drum and is written again the same; nonsense leaves the drum alone.
Not covered: CPU time on the unit (counted in instructions here), how it sounds to an ear, the project file (GOAT 1a2 does not save it).
    python3 test_goat.py"""
import glob
import json
import math
import os
import struct
import subprocess
import sys

import numpy as np

os.chdir(os.path.dirname(os.path.abspath(__file__)))
_s = open("test_synkitsnd.py", encoding="utf-8").read()
exec(compile(_s[:_s.index("\nfresh()\nblock()\n")], "test_synkitsnd.py (setup)", "exec"))
from gen_goat_ins import DK, SK as SK_, lines  # noqa: E402

GB, V, D, S, TXT, PATCH = 0xC2100000, 0xC2200000, 0xC2210000, 0xC2210200, 0xC2211000, 0xC2212000
P = json.load(open("goat_presets.json"))
from unicorn.arm_const import UC_ARM_REG_S0  # noqa: E402
NV, SZ_STROKE = 4, 4 * len(SK_)
f32 = lambda v: struct.pack(f"<{len(v)}f", *v)


def patch(p):
    return (f32([p["d"][k] for k in DK]) + b"".join(f32([s[k] for k in SK_]) for s in p["s"])
            + b"".join(n.encode().ljust(64, b"\0") for n in p.get("pulse", [""] * 4)))


PSZ = len(patch(P["Taarija"]))
# ---- the places in struct goat_voice and goat_bank, asked from the compiler's own layout ----
F0 = 4 * (len(DK) + len(SK_))
VEL = F0 + 32
LEN, POS = VEL + 8 + 12, VEL + 8 + 16
ON = VEL + 8 + 9 * 4
AGE = ON + 8


def farg(i, v):
    from unicorn.arm_const import UC_ARM_REG_S0
    uc.reg_write(UC_ARM_REG_S0 + i, struct.unpack("<I", struct.pack("<f", v))[0])


# ---- 1. sound ----
G = np.load("goat_golden.npz")
bad, worst = [], 0
HAVE = lambda i, p: not p.get("pulse", [""] * 4)[i % 4] or os.path.exists("instruments/GOAT/" + p["pulse"][i % 4])     # the pulses are not in the repository
JOBS = [(i, n_, p_, f_) for f_ in (1, 0) for i, (n_, p_) in enumerate(P.items()) if HAVE(i, p_)]
if len(JOBS) < 2 * len(P):
    print(f"    {2 * len(P) - len(JOBS)} of {2 * len(P)} sounds left out: their pulses (instruments/GOAT/*.wav) are not here")


def sound(i, name, p, flt):
    s = i % 4
    d_ = dict(p["d"], lpd=.5, lpc=.5) if p["d"]["lpd"] == 3 else dict(p["d"])     # the page was rendered with its own gate; the files
    if name == "Burst drum":                                # its strings lie on the skin and a long burst shakes them: compared without
        d_["cont"] = 0
    d_["flt"] = flt                                         # of drums made for the diode filter hold it open (Gate decay 3 s)
    raw = patch({"d": d_, "s": p["s"]})
    uc.mem_write(D, raw[:4 * len(DK)])
    uc.mem_write(S, raw[4 * len(DK) + s * SZ_STROKE:][:SZ_STROKE])
    uc.mem_write(V + F0, f32([.1, -.4, .6, -.2, -.5, .3, .2, .7]))
    farg(0, .8)
    if p.get("pulse", [""] * 4)[s]:                         # struct goat_pulse, as goat_pulse.c would leave it
        w = open("instruments/GOAT/" + p["pulse"][s], "rb").read()
        uc.mem_write(TXT + 16, w[44:])
        uc.mem_write(TXT, struct.pack("<IIff", TXT + 16, (len(w) - 44) // 2, struct.unpack_from("<I", w, 24)[0], 0))
        e.call("goat_pulse_energy", S, TXT, count=5_000_000)
        uc.mem_write(TXT + 12, struct.pack("<I", uc.reg_read(UC_ARM_REG_S0)))
        farg(0, .8)
    else:
        uc.mem_write(TXT, bytes(16))
    e.w32(STACK, TXT)
    e.call("goat_hit", V, D, S, 5 + s, count=5_000_000)
    x = []
    for _ in range(16):
        e.call("goat_run", V, L, 256, count=50_000_000)
        x.append(np.frombuffer(bytes(uc.mem_read(L, 1024)), "<f4"))
    x = np.concatenate(x)
    g = G[name.replace(" ", "_") + ("" if flt else ".off")]
    # strings that lie on the skin (cont) hit it, and each hit makes a rounding difference larger: there only the start is the
    # same sample by sample, and the rest has to be as loud in every band
    n = 1024 if d_["cont"] > 0 else 4096
    r = float(np.sqrt(((x - g[1:])[:n] ** 2).sum() / (g[1:][:n] ** 2).sum()))
    A, B = (np.abs(np.fft.rfft(y)) ** 2 for y in (x, g[1:]))
    db = max(abs(10 * math.log10(A[k:m].sum() / B[k:m].sum())) for k, m in ((1, 43), (43, 171), (171, 683), (683, 2048)))
    ok = r <= .01 and db <= .5 and abs(e.r32(V + LEN) - g[0]) <= 2 and bool(np.isfinite(x).all())
    return r, db, None if ok else (name, flt, s, round(r, 4), round(db, 2), e.r32(V + LEN), float(g[0]))


if sys.argv[1:2] == ["--part"]:                             # one of the four processes below: every fourth sound, as one line
    print("PART " + json.dumps([sound(*j) for j in JOBS[int(sys.argv[2])::4]]))
    sys.exit(0)
kids = [subprocess.Popen([sys.executable, "test_goat.py", "--part", str(k)], stdout=subprocess.PIPE, text=True) for k in range(4)]
res = []
for k in kids:
    res += [r for ln in k.communicate()[0].splitlines() if ln.startswith("PART ") for r in json.loads(ln[5:])]
bad = [r[2] for r in res if r[2]]
worst, wdb = max(r[0] for r in res), max(r[1] for r in res)
print(f"    {len(res)} sounds, with the gate and without a filter, worst difference {100 * worst:.2f} %, {wdb:.2f} dB in a band")
check("every drum sounds as in the emulator page (1 %, 0.5 dB a band), and no drum's file has a filter on", len(res) == len(JOBS) and len(P) == 36 and all(p["d"]["flt"] == 0 for p in P.values()) and not bad, bad)

# the hit itself, all in one block of the audio task: a pulse of 100 ms once took 370,000 instructions, as much as 20 plain hits
over = []
for n_, xc, known in (("Taarija", 0, 0), ("Taarija", 2, 0), ("Sample drum", 3, 0), ("Sample drum", 3, 1)):
    p_ = P[n_]
    raw = patch({"d": p_["d"], "s": [dict(p_["s"][0], xc=xc, xln=.1)] * 4})
    uc.mem_write(D, raw[:4 * len(DK)])
    uc.mem_write(S, raw[4 * len(DK):][:SZ_STROKE])
    uc.mem_write(TXT + 16, struct.pack("<4800h", *[int(9000 * math.sin(i * i / 900)) for i in range(4800)]))
    uc.mem_write(TXT, struct.pack("<IIff", TXT + 16, 4800, 48000, 50. * known))
    farg(0, .8)
    e.w32(STACK, TXT)
    try:
        e.call("goat_hit", V, D, S, 5, count=125_000 if xc > 1 and not known else 30_000)
    except AssertionError:
        over.append((n_, xc, known))
check("no hit costs more than 125,000 instructions; 30,000 with a plain pulse or a sample that was measured before", not over, over)

# ---- 2. a pad ----
uc.mem_write(GB, b"\xa5" * 0x3F000)                          # a new block holds rubbish, but for its first word
e.w32(GB, 0)
GP = STATE + 0x2C                                           # dyn_state.goat
uc.mem_write(STATE + 0x90, b"\x07" + bytes(15))              # pad 1 is GOAT
e.call(0x08093ECC, APP_PADS, 0x3B, 0)


def poly(v):
    e.call(0x08093ECC, APP_PADS, 0xA0, v)


def bank(on=True):
    e.w32(GP, GB if on else 0)


VB = None


def voices():
    """(on, pad, age) of the four"""
    return [struct.unpack("<iII", uc.mem_read(VB + i * VSZ + ON, 12)) for i in range(NV)]


bank(False)
ticks()
check("no block yet: a note is taken and silent", note(60) == 0 and rms(block()) == 0)
bank()
poly(0)
ticks()
note(60)
x = block(2)
check("the pad plays (Taarija, no file loaded)", max(map(abs, x)) > .05, max(map(abs, x)))
# goat_bank: 4 words, 16 pads, 16 fades, fading, voices
PADSZ = PSZ + 4 + 4 + 1 + 7 + 16 + 16
FADES = GB + 16 + 16 * PADSZ
VB = FADES + 16 * 64 * 4 + 4
VSZ = (0x3F000 - 0)                                          # found below: the only live voice is the last of the pool
for sz in range(25000, 27000, 4):
    if [struct.unpack("<i", uc.mem_read(VB + i * sz + ON, 4))[0] for i in range(NV)].count(1) == 1 and e.r32(VB + 3 * sz + ON) == 1 \
            and e.r32(VB + 3 * sz + POS) == 512 and VB + 4 * sz <= GB + 0x3F000:
        VSZ = sz
        break
check("(the pool's layout)", VSZ < 27000, VSZ)
check("... with the built-in Taarija", bytes(uc.mem_read(GB + 16, PSZ)) == patch(P["Taarija"]))


def quiet():
    for q in range(16):
        e.call("goat_quiet", GB, q)
    block()


def live_():
    return sum(v[0] == 1 for v in voices())


for mode, want in ((0, 1), (1, 2), (5, 2)):
    quiet()
    poly(mode)
    for _ in range(5):
        note(60)
        block()
    check(f"Poly Mode {['Mono', 'Poly 2', '4', '6', '8', 'X'][mode]}: five hits, {want} at once", live_() == want, voices())
quiet()
poly(0)
note(62)
a = block(3)
step = max(abs(q - p) for p, q in zip(a[256:], a[257:]))
note(60)
b = block(1)
join = abs(b[0] - a[-1])
check("Mono: the hit that is cut off fades, no jump", join < 1.5 * step, (join, step))
for q in range(16):
    uc.mem_write(STATE + 0x90 + q, b"\x07")
quiet()
poly(1)
for q in (0, 0, 1, 1, 2):
    e.w32(STACK, 2)
    e.call("goat_note", GB, q, 60, 100, count=5_000_000)
v = voices()
check("four at once over all pads, the oldest gives way", live_() == 4 and sorted(x[1] for x in v) == [0, 1, 1, 2], v)

# keys: the stroke is told by its Hardness, which a hit copies
uc.mem_write(GB + 16 + PADSZ * 0, patch(P["Taarija"]))
strokes = [s["hard"] for s in P["Taarija"]["s"]]
poly(0)


def struck(n, vel=100):
    quiet()
    note(n, vel)
    i = [x[0] for x in voices()].index(1)
    d = struct.unpack(f"<{len(SK_)}f", uc.mem_read(VB + i * VSZ + 4 * len(DK), SZ_STROKE))
    vel_, lev = struct.unpack("<2f", uc.mem_read(VB + i * VSZ + VEL, 8))
    return dict(zip(SK_, d)), vel_, lev


def which(n):
    h = struck(n)[0]["hard"]
    return min(range(4), key=lambda k: abs(strokes[k] - h))


got = [which(n) for n in (60, 62, 64, 65, 36, 38, 84, 0)]
check("C D E F play the four strokes, in every octave", got == [0, 1, 2, 3, 0, 1, 0, 0], got)
got = [[which(n) for _ in range(4)] for n in (67, 69, 71)]
check("G A B take turns", got == [[0, 1, 0, 1], [1, 2, 1, 2], [0, 1, 2, 3]], got)
s, vel_, lev = struck(61)
check("a black key is a ghost: softer hand, softer hit, -6 dB", abs(s["hard"] - (strokes[0] - .12)) < 1e-6 and abs(lev - .5012) < 1e-3 and abs(vel_ - .58 * (.1 + .9 * 100 / 127)) < 1e-3, (s["hard"], vel_, lev))
pos = [struck(60)[0]["pos"] for _ in range(12)]
check("no two hits are the same", len(set(pos)) == 12 and max(abs(p - .12) for p in pos) <= .0151, pos)
check("velocity 127 is full force", abs(struck(60, 127)[1] - 1) < 1e-6)

# level, filter, mute, model
quiet()


def one_hit(level=0, cut=0):
    e.call(0x08093ECC, APP_PADS, 4, level & 0xFFFFFFFF)
    e.call(0x08093ECC, APP_PADS, 0xC8, cut & 0xFFFFFFFF)
    quiet()
    for i in range(4):                                       # the same hand each time
        e.w32(GB + 4, 1)
    e.w32(GB + 8, 1)
    uc.mem_write(GB + 16 + PSZ + 4, bytes(5 + 7 + 32))
    ticks()
    note(62)
    return block(6)


full, low, dark = one_hit(), one_hit(-20000), one_hit(0, -700)
check("Level: -20 dB", abs(20 * math.log10(rms(low) / rms(full)) + 20) < 2.5, 20 * math.log10(rms(low) / rms(full)))
check("the pad's FILTER darkens it", bright(dark) < .6 * bright(full), (bright(dark), bright(full)))
one_hit()
uc.mem_write(STATE + 0x90, b"\x01")
ticks()
check("another model on the pad: its hits are over", live_() == 0, voices())
uc.mem_write(STATE + 0x90, b"\x07")

# ---- cost ----
count = [0]
hk = uc.hook_add(UC_HOOK_CODE, lambda *a: count.__setitem__(0, count[0] + 1))
e.call(0x08093ECC, APP_PADS, 0xC8, 0)
quiet()
poly(1)
cost_ = []
for n in range(3):
    count[0] = 0
    block()
    cost_.append(count[0] / N)
    note(60)
uc.hook_del(hk)
print("    instructions per sample, Taarija: idle %.0f, one hit %.0f, two %.0f" % tuple(cost_))

# ---- 3. the lines ----
bad = []
for f in sorted(glob.glob("instruments/GOAT/*.ins")):
    name = os.path.basename(f)[:-4]
    text_ = open(f, newline="").read()
    if text_ != lines(P[name]):
        bad.append((name, "file differs from goat_presets.json: run gen_goat_ins.py"))
    uc.mem_write(PATCH, bytes(PSZ))
    g = [ln[5:] for ln in text_.split("\r\n") if ln.startswith("goat ")]
    for ln in g:
        uc.mem_write(TXT, ln.encode() + b"\0")
        e.call("goat_line", PATCH, TXT)
        if not uc.reg_read(UC_ARM_REG_R0):
            bad.append((name, ln))
    if bytes(uc.mem_read(PATCH, PSZ)) != patch(P[name]):
        a_, b_ = (struct.unpack(f"<{PSZ // 4}f", x) for x in (bytes(uc.mem_read(PATCH, PSZ)), patch(P[name])))
        bad.append((name, [(i, u, w) for i, (u, w) in enumerate(zip(a_, b_)) if u != w][:4]))
    out = []
    for i in range(200):
        e.call("goat_text", PATCH, i, TXT, 400)
        n = uc.reg_read(UC_ARM_REG_R0)
        if not n:
            break
        out.append(bytes(uc.mem_read(TXT, n)).decode())
    if [o[5:].rstrip("\n") for o in out] != g:
        bad.append((name, "written differently", [(a, b) for a, b in zip(out, g) if a[5:].rstrip("\n") != b][:3]))
check("all 36 files: read as the presets are, written again the same", len(P) == 36 and not bad, bad[:4])
was = bytes(uc.mem_read(PATCH, PSZ))
for t in ("", " ", "tune", "tune x", "nosuch 5", "tunes 100", "tun 100", "tune 1e9", "tune --5", "tune .", "pos"):
    uc.mem_write(TXT, t.encode() + b"\0")
    e.call("goat_line", PATCH, TXT)
check("nonsense leaves the drum alone", bytes(uc.mem_read(PATCH, PSZ)) == was)
for t in ("tune 99999999999999999999", "size -5", "ht 77", "pos 9 -9"):
    uc.mem_write(TXT, t.encode() + b"\0")
    e.call("goat_line", PATCH, TXT)
w = struct.unpack(f"<{PSZ // 4}f", uc.mem_read(PATCH, PSZ))
z = [w[DK.index("tune")], round(w[DK.index("size")], 3)] + [round(w[len(DK) + i * len(SK_) + SK_.index(k)], 3) for k, i in (("ht", 0), ("pos", 0), ("pos", 1))]
check("numbers out of range are held at the fader's ends", z == [700, .4, 4, .96, .02], z)
print(f"{fails} failed" if fails else "all passed")
sys.exit(1 if fails else 0)
