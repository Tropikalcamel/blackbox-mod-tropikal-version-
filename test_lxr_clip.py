"""The LXR Drive's Clip model goes silent after the sound.

The bug this guards: Clip (lxr_drv_block, model 2, bank 2) feeds its output back in front of a gain of 1 + Drive * 2304. The
loop's gain for a small signal was 6.6 at the default knobs, so after a hit it whistled for good: the insert sits behind the
voice's envelope. The feedback is now held so that the loop's peak gain never passes 0.9 x Colour.

First the loop on paper, from the numbers in lxr_fx.c: a bound on its gain at every frequency (not samples of it), then the
same bound for a signal that shrinks by rho every sample. Where that is below 1 the loop has to die at least that fast
whatever its level, because the slew limiter, the clamp and the diode table never give out more than the table's steepest
slope times what goes in. That gives each knob setting its own time limit; none is a value read off the output. What stays
is the table's entry for 0, which is -0.000001 and not 0.

Then the function of this build in the emulator, against those limits, and one LXR hit through insert_process_b2 (the unit
as test_lxr_tabs.py sets it up, up to its first check section). Tube and Fold are compared with samples of LXR 0l, from
before the change. The last checks give the feedback back its old size, in emulator memory only, and must hear the whistle.
Not covered: the time it takes on the chip, and how it sounds.

    python3 test_lxr_clip.py
"""
import cmath
import math
import os
import random
import re
import struct
import sys

os.chdir(os.path.dirname(os.path.abspath(__file__)))
_src = open("test_lxr_tabs.py", encoding="utf-8").read()
_end = _src.find("\n# ---- 1. the tab bar ----")
if _end < 0:
    sys.exit("FAIL test_lxr_tabs.py has no '1. the tab bar' section: the shared setup cannot be found")
exec(compile(_src[:_end], "test_lxr_tabs.py", "exec"))                # check, e, uc, app_set, MEM, LST ...
from unicorn.arm_const import (UC_ARM_REG_S0, UC_ARM_REG_S1, UC_ARM_REG_S2, UC_ARM_REG_S3, UC_ARM_REG_S4)  # noqa: E402

FS = 48000
TUBE, FOLD, CLIP = 0, 1, 2
DEFAULT = (0.4, 0.5, 0.7, 0.7)                # Drive, Colour, Tone, Output

# ---- 1. the loop on paper, with the numbers of the C source ----
C = open("src/lxr_fx.c", encoding="utf-8").read()
CLIP_C = C[C.index("/* LXR_DRV_CLIP"):C.index("void lxr_rm_block")]
NUM = r"(\d+\.\d+)"


def number(pattern, text=CLIP_C):
    got = re.findall(pattern, text)
    if len(got) != 1:
        sys.exit(f"FAIL lxr_fx.c no longer reads as this test expects: {pattern} found {len(got)} times")
    return tuple(map(float, got[0])) if isinstance(got[0], tuple) else float(got[0])


HP1 = number(rf"hp1 \+= {NUM} \* \(sig - hp1\);\s+sig -= hp1;")       # a: state += a (x - state)
LP1 = 1 - number(rf"lp1 \+= \(1\.0 - {NUM}\) \* \(sig - lp1\);\s+sig = lp1;")
HP3 = 1 - number(rf"hp3 \+= \(1\.0 - {NUM}\) \* \(sig - hp3\);\s+sig -= hp3;")
LP2 = 1 - number(rf"lp2 \+= \(1\.0 - {NUM}\) \* \(sig - lp2\);\s+sig = lp2 \* gain;")
GAIN = number(rf"gain = 1\.0 \+ \(double\)drive \* {NUM};")
HELD = number(rf"fb_max = {NUM} / gain;")
FB = number(rf"\(double\)color \* \(fb_max < {NUM} \? fb_max : {NUM}\);")[0]
TONE = number(rf"coff = {NUM} \+ \(double\)tone \* {NUM};", C)
DCR = number(rf"#define LXR_FX_DCR\s+{NUM}f", C)
TABLE = [float(v) for v in re.findall(r"-?\d+\.\d+(?=f)", re.search(r"table_1n914\[257\] = \{(.*?)\};", C, re.S).group(1))]
SLOPE = max(abs(b - a) for a, b in zip(TABLE, TABLE[1:])) * 128      # an entry is 1/128 of the input
OFFSET = abs(TABLE[128])                      # what the diode gives for 0
check("the source has the filters, the gain, both feedback limits and 257 diode values",
      len(TABLE) == 257 and all(0 < a < 1 for a in (HP1, LP1, HP3, LP2, TONE[0], sum(TONE))), (len(TABLE), HP1, LP1, HP3, LP2, TONE))
check("the diode never gives more than its steepest slope times its input (but for its offset at 0)",
      all(abs(v) <= SLOPE * abs(k - 128) / 128 + OFFSET for k, v in enumerate(TABLE)) and 0 < OFFSET < 2e-6, (SLOPE, OFFSET))
STEPS = 3000
OMEGA = [0.0] + [math.pi * 10 ** (5 * (k / STEPS - 1)) for k in range(STEPS)] + [math.pi]
_shape = {}


def shape(tone, rho=1.0):
    """No less than the peak of the loop's filters and its one-sample delay, for signals that go as rho^n. Every pole and zero
    is on the real axis at 0 or right of it, so on a stretch of frequencies each distance to one only grows: the zeros'
    taken at its end and the poles' at its start bound the whole stretch."""
    if (tone, rho) not in _shape:
        lp3 = TONE[0] + tone * TONE[1]
        poles = [1 - a for a in (HP1, LP1, HP3, LP2, lp3)]
        assert all(0 <= p < rho for p in poles)
        k = (1 - HP1) * LP1 * (1 - HP3) * LP2 * lp3 * rho * rho       # three z's of the low-passes over the delay's one
        dist = [[abs(rho * cmath.exp(1j * w) - p) for w in OMEGA] for p in poles + [1.0]]
        # below 0 Hz's neighbour the zero at 1 is nearest at w = 0 for any rho: its distance grows with w as well
        _shape[tone, rho] = max(k * dist[5][i + 1] ** 2 / math.prod(d[i] for d in dist[:5]) for i in range(len(OMEGA) - 1))
    return _shape[tone, rho]


def feedback(drive, colour):
    return colour * min(FB, HELD / (1 + GAIN * drive))


def loop_gain(knobs, rho=1.0):
    drive, colour, tone, out = knobs
    return SLOPE * shape(tone, rho) * (1 + GAIN * drive) * feedback(drive, colour) * out


SWITCH = (HELD / FB - 1) / GAIN               # the Drive where min() changes sides
tones = [shape(k / 20) for k in range(21)]
top = max((1 + GAIN * d) * feedback(d, 1.0) for d in [k / 2000 for k in range(2001)] + [SWITCH])
check("Tone all the way up is the loop's loudest", tones == sorted(tones), [round(v * SLOPE, 4) for v in tones])
check("gain x feedback never passes the held value, over all of Drive", top <= HELD * (1 + 1e-12) and 0.01 < SWITCH < 0.03, (top, SWITCH))
worst = SLOPE * tones[-1] * HELD
check(f"so at every setting and frequency the loop's gain is below 1 (at most {worst:.3f})", 0.8 < worst < 0.95, worst)
before = SLOPE * shape(0.7) * (1 + GAIN * 0.4) * 0.5 * FB * 0.7
check(f"... and with the old feedback it was {before:.1f} at the default knobs", before > 5, before)

RHOS = (0.9925, 0.993, 0.994, 0.995, 0.996, 0.998, 0.999)
_free = {}


def free(rho):
    """The filters without the loop, after an input within 1 (1.1 with the feedback): how much of it still comes out of the
    last low-pass, as the root of the sum of (value / rho^n)^2. Each state starts at the most it can hold."""
    if rho not in _free:
        m = 1 + FB
        most = (m, m, m, 2 * m)                                       # hp1, lp1, hp3 (behind lp1), lp2 (behind 1 - hp3)
        total = 0
        for which in range(4):
            s = [0.0] * 4
            s[which] = most[which]
            acc, weight = 0.0, 1.0
            for _ in range(20000):
                s[0] -= HP1 * s[0]
                s[1] += LP1 * (-s[0] - s[1])
                s[2] += HP3 * (s[1] - s[2])
                s[3] += LP2 * (s[1] - s[2] - s[3])
                weight /= rho
                acc += (s[3] * weight) ** 2
                if weight * max(map(abs, s)) < 1e-6:
                    break
            total += math.sqrt(acc)
        _free[rho] = total
    return _free[rho]


GONE = 1e-6
SILENT = GONE + 9 * OFFSET                    # 1e-5, -100 dB: what may be left of the sound, and the offset round a loop of 0.9


def samples_to_silence(knobs):
    """After so many samples what is left of any sound is below GONE, whatever it was."""
    drive, _, tone, out = knobs
    lp3 = TONE[0] + tone * TONE[1]
    best = 1 << 30
    for rho in RHOS:
        g = loop_gain(knobs, rho)
        if g >= 1:
            continue
        through = lp3 / (1 - (1 - lp3) / rho)                         # the last low-pass is loudest at 0 Hz
        own = 1 / math.sqrt(1 - ((1 - lp3) / rho) ** 2)               # its own state, and the sample on its way round
        c = (SLOPE * through * out * (1 + GAIN * drive) * free(rho) + own + 1) / (1 - g)
        best = min(best, math.ceil(math.log(c / GONE) / -math.log(rho)))
    return best


# ---- 2. the function itself ----
fast = Emu(IMG, "out/cave.elf", align_check=False)                    # for the many; e, with the check on, for one of each
fast.uc.mem_map(0xC0000000, 0x4000000)
ST, LB, RB, BLOCK = 0xC3800000, 0xC3810000, 0xC3830000, 2048
S_REGS = (UC_ARM_REG_S0, UC_ARM_REG_S1, UC_ARM_REG_S2, UC_ARM_REG_S3, UC_ARM_REG_S4)


def drive_block(em, model, knobs, left, right=None, mix=1.0):
    """lxr_drv_block on one block. -> (left, right)"""
    n = len(left)
    em.uc.mem_write(LB, struct.pack(f"<{n}f", *left))
    if right is not None:
        em.uc.mem_write(RB, struct.pack(f"<{n}f", *right))
    for reg, v in zip(S_REGS, (*knobs, mix)):
        em.uc.reg_write(reg, struct.unpack("<I", struct.pack("<f", v))[0])
    em.w32(STACK, n)
    em.call("lxr_drv_block", ST, model, LB, RB if right is not None else 0, count=50_000_000)
    return [struct.unpack(f"<{n}f", bytes(em.uc.mem_read(a, 4 * n))) if a else () for a in (LB, RB if right is not None else 0)]


def clear(em):
    em.uc.mem_write(ST, bytes(256))


def peak(x):
    return max(map(abs, x)) if all(map(math.isfinite, x)) else math.inf


def rest(em, model, knobs, n, stereo=True):
    """n samples of silence in, then 1024 more: the peak of those, left and right."""
    while n > 0:
        k = min(n, BLOCK)
        z = [0.0] * k
        drive_block(em, model, knobs, z, z if stereo else None)
        n -= k
    z = [0.0] * 1024
    return [peak(x) for x in drive_block(em, model, knobs, z, z if stereo else None) if x]


rng = random.Random(1)
BURST = [rng.uniform(-1, 1) for _ in range(512)]
IMPULSE = [1.0] + [0.0] * 511
FAINT = [1e-5] + [0.0] * 511
TONE_2K = [math.sin(2 * math.pi * 2000 * i / FS) for i in range(512)]  # where the loop is loudest


def left_over(em, knobs, left, right):
    clear(em)
    heard = drive_block(em, CLIP, knobs, left, right)
    return [peak(x) for x in heard], rest(em, CLIP, knobs, samples_to_silence(knobs))


DRIVES = (0, 0.01, SWITCH, 0.019, 0.1, 0.4, 1)
GRID = [(d, c, t, o) for d in DRIVES for c in (0.5, 1) for t, o in ((0, 1), (0.7, 0.7), (1, 0.7), (1, 1))]
GRID += [(d, 0, 0.7, 1) for d in DRIVES] + [(d, 1, 1, 0) for d in (0, 1)] + [DEFAULT]
limits = {k: samples_to_silence(k) for k in GRID}
check(f"the time limits are short: at most {1000 * max(limits.values()) / FS:.0f} ms", max(limits.values()) < FS // 5, max(limits.values()))
bad, loud = [], 0
for knobs in GRID:
    heard, left = left_over(fast, knobs, BURST, IMPULSE)
    loud += heard[0] > 1e-3
    if max(left) > SILENT:
        bad.append((knobs, left))
check(f"Clip is silent after a burst and after an impulse, each in its own time, at {len(GRID)} settings",
      not bad and loud >= len(GRID) - 2, (loud, len(bad), bad[:3]))
bad = []
for knobs in [(d, 1, 1, 1) for d in DRIVES] + [DEFAULT]:
    _, left = left_over(fast, knobs, FAINT, TONE_2K)
    if max(left) > SILENT:
        bad.append((knobs, left))
check("... and after a click of 0.00001 and a loud 2 kHz", not bad, bad[:3])
_, left = left_over(e, DEFAULT, BURST, IMPULSE)
check("... the same with every access checked for alignment", max(left) <= SILENT, left)
clear(fast)
a = [drive_block(fast, CLIP, DEFAULT, BURST, IMPULSE), drive_block(fast, CLIP, DEFAULT, IMPULSE, BURST)]
clear(fast)
fast.uc.mem_write(RB, b"\xA5" * 2048)
b = [drive_block(fast, CLIP, DEFAULT, x)[0] for x in (BURST, IMPULSE)]
check("a mono pad (r = 0) gets the left channel's sound, and nothing is written on the right",
      b == [a[0][0], a[1][0]] and bytes(fast.uc.mem_read(RB, 2048)) == b"\xA5" * 2048)

# ---- Colour ----
SOUND = [0.5 * math.sin(2 * math.pi * 110 * i / FS) * math.exp(-i / 3000) for i in range(4096)]
rms = lambda x: math.sqrt(sum(v * v for v in x) / len(x))
got = {}
for c in (0, 0.5, 1):
    clear(fast)
    got[c] = drive_block(fast, CLIP, (0.4, c, 0.7, 0.7), SOUND)[0]
far = {c: rms([x - y for x, y in zip(got[c], got[0])]) / rms(got[0]) for c in (0.5, 1)}
check(f"Colour still changes the sound at the default Drive: {far[0.5]:.0%} at half, {far[1]:.0%} all the way up",
      far[1] > 0.05 and far[1] > far[0.5] > 0.01, far)


# ---- knobs and models that change in the sound ----
def ticks():
    """Drive in steps: the feedback jumps by up to 0.125 on an output that rests at the diode's offset. The loudest that
    makes, at full gain through the loop, twice for a step up and the one down before it."""
    s, last, loudest, g, fb = [0.0] * 5, 0.0, 0.0, 1 + GAIN, feedback(1, 1)
    for _ in range(4000):
        x = OFFSET * FB + last * fb
        s[0] += HP1 * (x - s[0])
        s[1] += LP1 * (x - s[0] - s[1])
        s[2] += HP3 * (s[1] - s[2])
        s[3] += LP2 * (s[1] - s[2] - s[3])
        s[4] += sum(TONE) * (SLOPE * g * s[3] - s[4])
        last = s[4]
        loudest = max(loudest, abs(last))
    return 2 * loudest


TICK = ticks()
check(f"on paper steps of Drive may leave ticks of {20 * math.log10(TICK):.0f} dB, from the diode's offset", TICK < 1e-3, TICK)
UP = (1, 1, 1)
STEPPED = [(period, name, f, rest_of) for period in (128, 2048) for name, f, rest_of in (
    ("0 and 1", lambda k: k % 2, UP), ("either side of the switch", lambda k: (SWITCH * 0.9, SWITCH * 1.1)[k % 2], UP),
    ("anywhere", lambda _: rng.random(), UP), ("0 and 0.8, the other knobs at their defaults", lambda k: 0.8 * (k % 2), DEFAULT[1:]))]
bad = []
for period, name, f, others in STEPPED:                               # 2048: the engine reads a pad's knobs every 16 blocks
    clear(fast)
    blocks = 12288 // period
    z, peaks = [0.0] * period, []
    for k in range(blocks):
        x, y = (((BURST * 4)[:period], (IMPULSE + z)[:period]) if k == 0 else (z, z))
        peaks.append(max(map(peak, drive_block(fast, CLIP, (f(k), *others), x, y))))
    still = rest(fast, CLIP, (0.4, *others), samples_to_silence((0.4, *others)))
    if peaks[0] < 0.01 or max(peaks) > 1 or max(peaks[blocks // 2:]) > TICK or max(still) > SILENT:
        bad.append((period, name, max(peaks[blocks // 2:]), still))
check(f"Drive stepping every 128 or 2048 samples leaves only those ticks, and silence once it stands still", not bad, bad[:3])


def dc_gone(knobs):
    """Tube and Fold: their DC blocker starts within 3 and loses a fixed part each sample."""
    return math.ceil(math.log(3 / GONE) / -math.log(DCR))


bad, tops = [], []
for knobs in (DEFAULT, (1, 1, 1, 1), (SWITCH, 1, 0, 1)):
    for last in (TUBE, FOLD, CLIP):
        clear(fast)
        for k in range(12):                                           # the state is not cleared: harder than on the unit
            x = [rng.uniform(-1, 1) for _ in range(256)]
            out = drive_block(fast, (last + 1 + k) % 3, (rng.random(), *knobs[1:]) if k % 2 else knobs, x, x[::-1])
            tops.append(max(map(peak, out)))
        n = samples_to_silence(knobs) if last == CLIP else dc_gone(knobs)
        left = rest(fast, last, knobs, n)
        if max(left) > SILENT:
            bad.append((last, knobs, left))
check("Model switched in mid-sound: finite, never beyond 1.0 at Mix 1", max(tops) <= 1.0, max(tops))
check("... and each model is silent after it", not bad, bad[:3])

# ---- Tube and Fold as they were ----
# every 71st sample from the 15th of 512, from the bank 2 payload of LXR 0l; both builds agreed bit for bit on 240 random
# settings on 2026-12-23. Compared to 0.000001 here: a compiler may round the last bit another way.
WAS = {(TUBE, DEFAULT): (0.366747022, 0.397684485, 0.42116797, 0.42042318, 0.280648887, -0.0251997113, -0.212170795),
       (FOLD, DEFAULT): (0.226657465, 0.191386908, 0.382776767, 0.630912721, 0.444875985, 0.264699697, 0.165050924),
       (TUBE, (1, 1, 1, 1)): (0.709299743, 0.772248328, 0.828605354, 0.87819922, 0.864269018, 0.130318791, -0.622227013),
       (FOLD, (1, 1, 1, 1)): (-0.929759383, -0.68443954, -0.785030365, -0.0833062381, 0.521732688, 0.912000835, 0.716337681)}
bad = []
for (model, knobs), was in WAS.items():
    clear(fast)
    now = drive_block(fast, model, knobs, [0.8 * math.sin(0.17 * i) * 0.995 ** i for i in range(512)])[0][15::71]
    if len(now) != len(was) or max(abs(x - y) for x, y in zip(now, was)) > 1e-6:
        bad.append((model, knobs, now))
check("Tube and Fold sound as they did before the change", not bad, bad[:1])

# ---- 3. a hit on an LXR pad, through insert_process_b2 ----
BANK, FW, PADOBJ, N = 0xC3900000, 0xC3930000, 0xC3932000, 128
e.stub(0x0804D8E8, value=N)                                           # the mix buffer's length and channels
e.stub(0x0804D944, lambda: (e.w32(e.arg(1), LB), e.w32(e.arg(2), RB)))
H = open("src/lxr_fx.h", encoding="utf-8").read()               # the settings' numbers have moved before
MODEL, *KNOB_IDS = (int(re.search(rf"#define P_INS_LD_{n}\s+0x(\w+?)u", H).group(1), 16) for n in ("MODEL", "DRIVE", "COLOR", "TONE", "OUT"))
INS = 0x1B6


def hit(insert, blocks):
    """One Drum 1 hit on pad 1. -> the peak of every block"""
    uc.mem_write(BANK, bytes(0x22000))
    uc.mem_write(PADOBJ, bytes(0xC00))
    app_set(LXR_PAD, INS, insert)
    app_set(LXR_PAD, MODEL, CLIP)
    queue.clear()
    for _ in range(16):
        e.call("insert_tick_b2", BANK, MEM, LST, count=5_000_000)
    if insert:
        assert tuple(uc.mem_read(BANK + 8, 2)) == (insert, CLIP), "the pad's Drive is not set to Clip"
    e.w32(STACK, 100)
    e.call("lxr_trigger", LST, 0, 1, 60, count=5_000_000)
    peaks = []
    for _ in range(blocks):
        uc.mem_write(LB, bytes(4 * N))
        uc.mem_write(RB, bytes(4 * N))
        e.w32(STACK, FW)
        e.w32(STACK + 4, 0)
        e.call("insert_process_b2", BANK, MEM, LST, PADOBJ, count=50_000_000)
        peaks.append(max(peak(struct.unpack(f"<{N}f", bytes(uc.mem_read(a, 4 * N)))) for a in (LB, RB)))
    return peaks


check("the pad's own Drive settings are the defaults", [stored(i) for i in KNOB_IDS] == [round(1000 * v) for v in DEFAULT],
      [stored(i) for i in KNOB_IDS])
HIT = 130                                                             # blocks: 0.35 s
dry = hit(0, HIT)
# the drive turns 1e-9 into 1e-9 x 922 x the slope: the voice has to be gone for the drive too, not just for the ear
over = max((k for k, v in enumerate(dry) if v > 1e-10), default=0) + 1
wait = over + math.ceil(samples_to_silence(DEFAULT) / N)
wet = hit(5, HIT)
check(f"an LXR hit through Clip at its defaults: heard, then silent from {wait * N / FS:.2f} s on",
      max(dry) > 0.05 and max(wet) > 0.05 and wait < HIT - 40 and max(wet[wait:]) <= SILENT,
      (max(dry), max(wet), over, wait, max(wet[wait:], default=None)))

# ---- the test bites: the old feedback, in emulator memory only ----
held = struct.pack("<d", HELD)
for em in (fast, e):
    at = em.sym["lxr_drv_block"] & ~1
    code = bytes(em.uc.mem_read(at, 0x600))
    assert code.count(held) == 1, "the held value is not in lxr_drv_block once"
    em.uc.mem_write(at + code.index(held), struct.pack("<d", 1e30))
_, left = left_over(fast, DEFAULT, BURST, FAINT)
check(f"with the old feedback it whistles at the default knobs, after a burst and after 0.00001 ({left[0]:.2f})", min(left) > 0.05, left)
caught = sum(max(left_over(fast, k, BURST, IMPULSE)[1]) > SILENT for k in GRID if k[1] and k[0] >= 0.1 and k[2:] == (1, 1))
check("... and at Drive 0.1, 0.4 and 1 with Colour at 0.5 and 1", caught == 6, caught)
wet = hit(5, HIT)
check("... and after an LXR hit", max(wet[wait:]) > 0.05, max(wet[wait:]))

print("ALL PASS" if not fails else f"{fails} FAILED")
sys.exit(1 if fails else 0)
