"""An LFO on LXR Drive's Drive or Mix, or on Ring Mod's Freq or Mix, runs smoothly.

The bug this guards: insert_tick_b2 reads one pad's settings per audio block, so each pad's come round every 16 blocks
(43 ms), and a modulated knob moved in steps of that length. Now insert_process_b2 reads the two modulated knobs every
block (b2_lxr_mod), and lxr_glide runs from the last block's value to this one's in pieces of 8 samples.

What is looked at is each call of lxr_drv_block / lxr_rm_block: a hook at their entry notes the values and the samples they
are given. First ins_render by itself, then the real path: a note through insert_cmd_b2, then insert_tick_b2 and
insert_process_b2 once a block, as the audio task does, with stock's own settings, routes and setters (the unit as
test_lxr_tabs.py sets it up, up to its first check section). LFO 1 on the LXR pad is the pad's own. On the sample pad its
value is written into a stand-in voice, and the audio is ours. How far a value may move in 8 samples comes from the LFO's
rate and wave.
The old behaviour is put back in emulator memory only (the tick's values held, no glide), and the same checks must fail.
Phaser, Flanger, Gate and Transient are compared with samples of LXR 0m, from before the change.
Not covered: the time it takes on the chip, how it sounds, and other tasks changing settings in the middle of a block.

    python3 test_lxr_glide.py
"""
import math
import os
import random
import re
import struct
import sys
from collections import namedtuple

os.chdir(os.path.dirname(os.path.abspath(__file__)))
_src = open("test_lxr_tabs.py", encoding="utf-8").read()
_end = _src.find("\n# ---- 1. the tab bar ----")
if _end < 0:
    sys.exit("FAIL test_lxr_tabs.py has no '1. the tab bar' section: the shared setup cannot be found")
exec(compile(_src[:_end], "test_lxr_tabs.py", "exec"))                # check, e, uc, app_set, MEM, LST, ENV2 ...
from unicorn.arm_const import (UC_ARM_REG_S0, UC_ARM_REG_S1, UC_ARM_REG_S2, UC_ARM_REG_S3, UC_ARM_REG_S4,  # noqa: E402
                               UC_ARM_REG_SP)

H = open("src/lxr_fx.h", encoding="utf-8").read()                     # the settings' numbers have moved before
ID = {n: int(re.search(rf"#define P_INS_{n}\s+0x(\w+?)u", H).group(1), 16)
      for n in ("LD_MODEL", "LD_DRIVE", "LD_COLOR", "LD_TONE", "LD_OUT", "RM_WAVE", "RM_FREQ")}
DRIVE, FREQ, MIX = ID["LD_DRIVE"], ID["RM_FREQ"], 0x1BE
OFF, PHASER, FLANGER, GATE, TRANS, DRV, RM = range(7)                 # insert types
MODELS = {PHASER: 5, FLANGER: 4, GATE: 1, TRANS: 3, DRV: 3, RM: 5}
MODEL_ID = {PHASER: 0x1B7, FLANGER: 0x1B8, TRANS: 0x170, DRV: ID["LD_MODEL"], RM: ID["RM_WAVE"]}
CLIP, PIECE = 2, 8                            # Drive's third model; samples in one step of the glide
FS, N = 48000, 128                            # the engine's block
EPS = 3e-7                                    # single precision, near 1
S_REGS = (UC_ARM_REG_S0, UC_ARM_REG_S1, UC_ARM_REG_S2, UC_ARM_REG_S3, UC_ARM_REG_S4)
f32 = lambda v: struct.unpack("<f", struct.pack("<f", v))[0]

# ---- the hook: every call of the two effects ----
Call = namedtuple("Call", "type model value mix others l r n")
calls = []


def sreg(em, reg):
    return struct.unpack("<f", struct.pack("<I", em.uc.reg_read(reg)))[0]


def listen(em):
    def drv(*_):
        v = [sreg(em, r) for r in S_REGS]
        sp = em.uc.reg_read(UC_ARM_REG_SP)
        calls.append(Call(DRV, em.arg(1), v[0], v[4], tuple(v[1:4]), em.arg(2), em.arg(3), em.r32(sp)))

    def rm(*_):
        sp = em.uc.reg_read(UC_ARM_REG_SP)
        calls.append(Call(RM, em.arg(1), sreg(em, UC_ARM_REG_S0), sreg(em, UC_ARM_REG_S1), (), em.arg(2), em.arg(3), em.r32(sp)))
    for name, fn in (("lxr_drv_block", drv), ("lxr_rm_block", rm)):
        at = em.sym[name] & ~1
        em.uc.hook_add(UC_HOOK_CODE, fn, begin=at, end=at)


# ---- 1. ins_render by itself ----
fast = Emu(IMG, "out/cave.elf", align_check=False)                    # for the many; e, with the check on, in part 2
fast.uc.mem_map(0xC0000000, 0x4000000)
listen(fast)
listen(e)
ST, SET, LB, RB, ST_SIZE, UNION = 0xC3800000, 0xC3810000, 0xC3820000, 0xC3830000, 0x2100, 0x100   # struct ins_state
GUARD = b"\xA5" * 64
rng = random.Random(1)


def ins_set(kind, model, knobs, gate=(0,) * 5, trans=(0,) * 6):
    """struct ins_set; knobs = rate, depth, manual, fb, spread, mix"""
    return struct.pack("<4B6f5fI6f", kind, model, 0, 0, *knobs, *gate, model if kind == TRANS else 0, *trans)


def clear(em=fast):
    em.uc.mem_write(ST, bytes(ST_SIZE))


def sound(em, fn, left, right):
    """fn on the two buffers, 64 bytes watched on either side. -> (left, right, nothing written outside)"""
    n, bufs = len(left), [(LB, left)] + ([(RB, right)] if right is not None else [])
    for at, x in bufs:
        em.uc.mem_write(at - 64, GUARD + struct.pack(f"<{n}f", *x) + GUARD)
    fn(LB, RB if right is not None else 0, n)
    got = [bytes(em.uc.mem_read(at - 64, 4 * n + 128)) for at, _ in bufs]
    return [x[64:-64] for x in got], all(x[:64] == x[-64:] == GUARD for x in got)


def render(kind, model, knobs, left, right=None, em=fast, **more):
    def fn(l, r, n):
        em.uc.mem_write(SET, ins_set(kind, model, knobs, **more))
        em.w32(STACK, n)
        em.call("ins_render", ST, SET, l, r, count=50_000_000)
    calls.clear()
    return sound(em, fn, left, right)


def direct(kind, model, value, mix, others, left, right=None, em=fast):
    """The effect's own function on the whole block."""
    def fn(l, r, n):
        for reg, v in zip(S_REGS, (value, *others, mix) if kind == DRV else (value, mix)):
            em.uc.reg_write(reg, struct.unpack("<I", struct.pack("<f", v))[0])
        em.w32(STACK, n)
        em.call("lxr_drv_block" if kind == DRV else "lxr_rm_block", ST + UNION, model, l, r, count=50_000_000)
    return sound(em, fn, left, right)


def noise(n):
    return [rng.uniform(-1, 1) for _ in range(n)]


def floats(raw):
    return struct.unpack(f"<{len(raw) // 4}f", raw)


OTHERS = (0.5, 0.7, 0.7)                      # Colour, Tone, Output: depth, manual, fb of the set


def knobs_of(value, mix, others=OTHERS):
    return (value, *others, 0.25, mix)


bad, wrong_calls = [], []
for kind in (DRV, RM):
    for model in range(MODELS[kind]):
        for n, stereo in ((128, True), (128, False), (100, True), (7, False), (1, True)):
            value, mix = f32(rng.random()), f32(rng.random())
            blocks = [(noise(n), noise(n) if stereo else None) for _ in range(3)]
            clear()
            now = []
            for l, r in blocks:                                       # the first one starts from nothing
                now.append(render(kind, model, knobs_of(value, mix), l, r))
                if len(calls) != 1 or calls[0][2:4] != (value, mix) or calls[0].n != n:
                    wrong_calls.append((kind, model, n, calls[:2]))
            state = bytes(fast.uc.mem_read(ST + UNION, 0x80))
            clear()
            want = [direct(kind, model, value, mix, OTHERS, l, r) for l, r in blocks]
            if now != want or state != bytes(fast.uc.mem_read(ST + UNION, 0x80)):
                bad.append((kind, model, n, stereo))
check("knobs at rest: 3 models, 5 waves, stereo and mono: bit for bit what one call of the effect gives, state too",
      not bad, bad[:3])
check("... and there is one call a block, from the first block on", not wrong_calls, wrong_calls[:2])

bad, silent = [], 0
SIZES = (128, 1, 7, 8, 9, 15, 16, 17, 100, 127, 129, 256)
for kind in (DRV, RM):
    for k, n in enumerate(SIZES * 2):
        model, stereo = k % MODELS[kind], k >= len(SIZES)
        a, b = [(f32(rng.random()), f32(rng.random())) for _ in range(2)]
        if k % 3 == 1:
            b = (a[0], b[1])                                          # only Mix moves
        elif k % 3 == 2:
            b = (b[0], a[1])                                          # only Drive or Freq
        clear()
        x, y = noise(n), noise(n) if stereo else None
        render(kind, model, knobs_of(*a), x, y)
        before = bytes(fast.uc.mem_read(ST + UNION, 0x80))
        out, inside = render(kind, model, knobs_of(*b), x, y)
        got, errs, at = list(calls), [], 0
        for c in got:
            if (c.type, c.model, c.l, c.r) != (kind, model, LB + 4 * at, RB + 4 * at if stereo else 0) or not 0 < c.n <= PIECE:
                errs.append(("piece", at, c))
            at += c.n
            for v, p, q in ((c.value, a[0], b[0]), (c.mix, a[1], b[1])):
                if abs(v - (p + (q - p) * at / n)) > EPS:
                    errs.append(("not on the line", at, v))
            if kind == DRV and c.others != tuple(map(f32, OTHERS)):
                errs.append(("Colour, Tone, Output", c.others))
        if at != n or len(got) != math.ceil(n / PIECE):
            errs.append(("covered", at, len(got)))
        if got[-1][2:4] != b:
            errs.append(("end", got[-1][2:4], b))
        if not inside:
            errs.append("written outside the block")
        fast.uc.mem_write(ST + UNION, before)                         # the same pieces by hand: the same sound
        hand, at = [b"", b""], 0
        for c in got:
            part, _ = direct(kind, model, c.value, c.mix, OTHERS, x[at:at + c.n], y[at:at + c.n] if stereo else None)
            hand = [h + p for h, p in zip(hand, part + [b""])]
            at += c.n
        if hand[:len(out)] != out:
            errs.append("not the sound of its pieces")
        render(kind, model, knobs_of(*b), x, y)
        if len(calls) != 1 or calls[0][2:4] != b:
            errs.append(("at rest after it", calls[:2]))
        if errs:
            bad.append((kind, model, n, stereo, errs[:2]))
check("a knob that moved: pieces of at most 8 samples in a straight line, one after the other, the whole block and no more, "
      f"{len(SIZES)} sizes, stereo and r = 0", not bad, bad[:2])
check("... the last piece is exactly the new value, and the next block is one call again", not bad, bad[:2])

# ---- Clip: Drive as fast as it can go, from one end to the other every block ----
bad = []
for others in ((1, 1, 1), OTHERS):
    clear()
    z, peaks = [0.0] * N, []
    for k in range(90):
        out, _ = render(DRV, CLIP, knobs_of(k % 2, 1, others), noise(N) if k < 6 else z, noise(N) if k < 6 else z)
        peaks.append(max(map(abs, floats(out[0] + out[1]))))
    if not 0.05 < max(peaks[:6]) <= 1 or not max(peaks[60:]) < 1e-4 or len(calls) != N // PIECE:
        bad.append((others, peaks[:6], max(peaks[60:])))
check("Clip with Drive from 0 to 1 and back every two blocks is silent after the sound (-80 dB)", not bad, bad)

# ---- the other four ----
# samples 37 and 101 of the third block of 128, left then right, from ins_render of LXR 0m; both builds agreed bit for bit,
# state included, on 936 blocks of random settings on 2026-12-23. To 0.000001: a compiler may round the last bit another way
WAS = {(PHASER, 0): (-0.084266938, 0.34299177, -0.27216884, -0.12488679),
       (PHASER, 1): (0.24594538, 0.11000099, 0.16856821, -0.15924938),
       (PHASER, 2): (0.59498441, 0.34230256, -0.28401145, -0.55032551),
       (PHASER, 3): (0.58008778, 0.056503199, -0.069370084, -0.096800677),
       (PHASER, 4): (0.8421818, 1.11277, 0.24344696, 0.28927946),
       (FLANGER, 0): (0.45171785, 0.87758529, 0.65758646, -0.57815957),
       (FLANGER, 1): (-0.090603925, 0.19026691, -0.35798997, -0.065061517),
       (FLANGER, 2): (-0.82654554, -0.67601269, 0.10581896, -0.81451267),
       (FLANGER, 3): (-0.42448825, -0.36533973, -0.04551772, 0.091231301),
       (GATE, 0): (0.50840348, 0.6998049, 0.24690206, -0.269889),
       (TRANS, 0): (1.0856951, 1.2823284, 0.52725911, -0.49454686),
       (TRANS, 1): (0.73601639, 0.84948123, 0.35744047, -0.32761365),
       (TRANS, 2): (1.2941027, 1.5281214, 0.62847054, -0.58934021)}


def other(kind, model):
    clear()
    for k in range(3):
        x = [0.7 * math.sin(0.11 * (i + N * k)) for i in range(N)]
        out, _ = render(kind, model, (0.6 + 0.1 * k, 0.8, 0.4, 0.5, 0.3, 0.6), x, x[::-1],
                        gate=(0.9, 0.3, 0.02, 0.1, 0.2), trans=(0.8, -0.5, 0.5, 0.4, 0.55, 0.9))
    return tuple(floats(c)[i] for c in out for i in (37, 101))


bad = []
for (kind, model), was in WAS.items():
    now = other(kind, model)
    if max(abs(x - y) for x, y in zip(now, was)) > 1e-6 or calls:
        bad.append((kind, model, now))
check("Phaser, Flanger, Gate and Transient, every model: as before the change", len(WAS) == 13 and not bad, bad[:2])

# ---- 2. the real path ----
BANK, FW, PADOBJ, CMD, REC, VOICE, ENGINE = (0xC3900000 + 0x30000 * k for k in range(7))
e.stub(0x0804D8E8, value=N)                                           # the mix buffer's length and channels
e.stub(0x0804D944, lambda: (e.w32(e.arg(1), LB), e.w32(e.arg(2), RB)))
SET_AT, SET_SIZE, ST_AT = BANK + 8, 76, BANK + 8 + 16 * 76
LFO1, VELOCITY, MACRO1 = 4, 0xD, 0x13         # modulation sources
MACRO1_AT = 0xD718 + 4                        # its value in the engine
WAVE, RATE, DEPTH, SYNC, TRIG = 8, 9, 0xB, 0xC, 0xD                   # LFO 1's settings
TRI, SQUARE = 2, 6
if e.r32(ENV2) != 0x32564E45:                                         # env2_state: duck.c's tick makes it, not run here
    uc.mem_write(ENV2, struct.pack("<If", 0x32564E45, 120.0))
e.w32(ENV2 + 0x10, ENGINE)
SLOT = ENV2 + 0x1C + 16 * 12 + 32 * 20 * SAMPLE_PAD                   # the sample pad's voice in it: a stand-in, sounding
uc.mem_write(SLOT, struct.pack("<IfffB", VOICE, 0, 0, 0, 3))
e.w32(ENV2 + 0xC, VOICE)
uc.mem_write(VOICE + 0x2C, b"\x01")
hold = {"on": "", "set": None}               # "knobs": the tick's values; "glide": one call a block


def old_way(*_):
    """What insert_process_b2 did: the tick's values, and one call a block."""
    st, at = e.arg(0), e.arg(1)
    if "knobs" in hold["on"]:
        uc.mem_write(at + 4, hold["set"][4:8])
        uc.mem_write(at + 24, hold["set"][24:28])
    if "glide" in hold["on"]:
        uc.mem_write(st + 16, bytes(uc.mem_read(at + 4, 4)))
        uc.mem_write(st + 28, bytes(uc.mem_read(at + 24, 4)))


uc.hook_add(UC_HOOK_CODE, old_way, begin=e.sym["ins_render"] & ~1, end=e.sym["ins_render"] & ~1)


def route(cell, dest, src, amount, slot=0):
    uc.mem_write(REC, struct.pack("<iHHhH", amount, src, dest, slot, 0))
    e.call(0x08094A98, APP_PADS + cell * 0x30, REC)


def settings(cell, kind, model=0, **ids):
    for i, v in ids.items():
        app_set(cell, {"drive": DRIVE, "freq": FREQ, "mix": MIX}[i], v)
    if kind in MODEL_ID:
        app_set(cell, MODEL_ID[kind], model)
    app_set(cell, P_INS, kind)
    queue.clear()


def ticks(n=16):
    for _ in range(n):
        e.call("insert_tick_b2", BANK, MEM, LST, count=5_000_000)


def block(cell, x=None, y=None, tick=True):
    """One audio block of a pad. -> (calls of the effect, left, right)"""
    if tick:
        ticks(1)
    at = SET_AT + cell * SET_SIZE
    hold["set"] = bytes(uc.mem_read(at, SET_SIZE))
    calls.clear()
    x = x or [0.0] * N
    uc.mem_write(LB, struct.pack(f"<{N}f", *x))
    uc.mem_write(RB, struct.pack(f"<{N}f", *(y or x)))
    e.w32(PADOBJ + 0x18, cell)
    e.w32(STACK, FW)
    e.w32(STACK + 4, 0)
    e.call("insert_process_b2", BANK, MEM, LST, PADOBJ, count=50_000_000)
    return list(calls), bytes(uc.mem_read(LB, 4 * N)), bytes(uc.mem_read(RB, 4 * N))


def fresh_bank():
    uc.mem_write(BANK, bytes(0x22000))


def note_on():
    """A pad hit (0x18, velocity 100) through the command hook's body."""
    uc.mem_write(CMD, struct.pack("<8I", 0x18, 0, 0, 60, 100, 0, 0, 0))
    e.w32(PADOBJ + 0x18, LXR_PAD)
    e.call("insert_cmd_b2", MEM, LST, PADOBJ, CMD, count=5_000_000)
    return e.r8(CMD) == 0


def lfo1():
    e.call("lxr_mod_src_b2", MEM, LXR_PAD, LFO1)
    return sreg(e, UC_ARM_REG_S0)


clamp = lambda v: min(1.0, max(0.0, v))


def follow(rate, wave, blocks, amount, on, knobs=(0.5, 0.5)):
    """The LXR pad after a hit, with LFO 1 on `value` (Drive or Freq), `mix` or both. -> what is wrong with the values the
    effect got. knobs: where those two stand."""
    app_set(LXR_PAD, RATE, rate)
    app_set(LXR_PAD, WAVE, wave)
    queue.clear()
    fresh_bank()
    ticks()
    assert note_on(), "the note was not taken"
    hz = 0.1 * 2 ** (7 * rate / 1000) * 1.004                         # lxr_exp2 is within 0.3 %
    slope = {TRI: 4 * hz * PIECE / FS, SQUARE: 2 * PIECE / N}[wave]   # a square goes from end to end within one block
    errs, last, moved = [], None, 0
    for k in range(blocks):
        got = block(LXR_PAD)[0]
        want = {f: clamp(knob + (amount if f in on else 0) * lfo1()) for f, knob in zip(("value", "mix"), knobs)}
        for f, w in want.items():
            if not got or abs(getattr(got[-1], f) - w) > EPS:
                errs.append(f"block {k}: {f} ends at {got and getattr(got[-1], f)}, the LFO is at {w}")
            path = ([last[f]] if last else []) + [getattr(c, f) for c in got]
            far = max((abs(q - p) for p, q in zip(path, path[1:])), default=0)
            if far > (slope * amount * 1.0001 if f in on else 0) + EPS:
                errs.append(f"block {k}: {f} jumps by {far:.4f}, {slope * amount:.4f} at most in 8 samples")
            if wave == TRI and f in on and last and len(set(path)) < 3:
                errs.append(f"block {k}: {f} stands still")
        last = {f: getattr(got[-1], f) for f in want}
        moved += len(got) == N // PIECE
    if moved < (blocks - 2 if wave == TRI else 1):
        errs.append(f"only {moved} blocks in pieces")
    return errs


for p, v in ((DEPTH, 1000), (SYNC, 0), (TRIG, 1)):
    app_set(LXR_PAD, p, v)
AIMS = [("Drive", DRV, DRIVE, "value", CLIP), ("Drive's Mix", DRV, MIX, "mix", 0), ("Ring Mod's Freq", RM, FREQ, "value", 0),
        ("Ring Mod's Mix", RM, MIX, "mix", 4)]
for name, kind, dest, field, model in AIMS:
    settings(LXR_PAD, kind, model, drive=500, freq=500, mix=500)
    route(LXR_PAD, dest, LFO1, 400)
    errs, old = [], []
    for rate, wave, blocks in ((1000, TRI, 32), (500, TRI, 12), (0, TRI, 12), (1000, SQUARE, 32)):
        errs += follow(rate, wave, blocks, 0.4, (field,))
    check(f"LFO 1 on {name}, 0.1 to 12.8 Hz: every block ends on the LFO, no step larger than 8 samples of it", not errs, errs[:3])
    hold["on"] = "knobs, glide"
    for rate in (1000, 0):
        errs = follow(rate, TRI, 20, 0.4, (field,))
        old.append((any("jumps" in x for x in errs), any("stands still" in x for x in errs), any("ends at" in x for x in errs)))
    hold["on"] = "glide"
    errs = follow(1000, TRI, 8, 0.4, (field,))
    hold["on"] = ""
    check("... and the old way, a value held for 16 blocks, fails, slow or fast: it stands still and jumps",
          all(map(all, old)), old)
    check("... and so does a new value every block without the glide", any("jumps" in x for x in errs), errs[:2])
    route(LXR_PAD, dest, 0, 0)
settings(LXR_PAD, DRV, 1, drive=500, mix=500)
route(LXR_PAD, DRIVE, LFO1, 400)
route(LXR_PAD, MIX, LFO1, 400)
errs = follow(1000, TRI, 32, 0.4, ("value", "mix"))
check("... on Drive and Mix at once", not errs, errs[:3])
route(LXR_PAD, MIX, 0, 0)

# ---- the LFO and the knob together stay in 0..1 ----
settings(LXR_PAD, DRV, CLIP, drive=900, mix=500)
route(LXR_PAD, DRIVE, LFO1, 1000)
errs = follow(1000, TRI, 40, 1.0, ("value",), (0.9, 0.5))             # over 0 and 1 by a lot: it does stand still at the ends
errs = [x for x in errs if "stands still" not in x and "in pieces" not in x]
seen = []
for _ in range(40):
    seen += [c.value for c in block(LXR_PAD)[0]]
check("Drive at 90 % and the LFO at full depth: from exactly 0 to exactly 1, never beyond",
      not errs and (min(seen), max(seen)) == (0, 1), (errs[:2], min(seen), max(seen)))

# ---- Clip after a hit, with the LFO over all of Drive ----
settings(LXR_PAD, OFF)


def hit(blocks):
    fresh_bank()
    ticks()
    assert note_on(), "the note was not taken"
    out, ways = [], []
    for _ in range(blocks):
        got, l, r = block(LXR_PAD)
        out.append(max(map(abs, floats(l + r))))
        ways.append([c.value for c in got])
    return out, ways


app_set(LXR_PAD, WAVE, TRI)
dry, _ = hit(60)
settings(LXR_PAD, DRV, CLIP, drive=500, mix=500)
route(LXR_PAD, DRIVE, LFO1, 500)
results = []
for wave in (TRI, SQUARE):
    app_set(LXR_PAD, WAVE, wave)
    wet, ways = hit(80)
    late = [v for w in ways[50:] for v in w]
    results.append((max(wet), max(wet[50:]), min(late), max(late)))
check("Clip with LFO 1 from 0 to 1 on Drive, triangle and square: a hit is heard, then silent (-80 dB) while the LFO goes on",
      max(dry) > 0.05 and max(dry[50:]) < 1e-9 and all(a > 0.05 and b < 1e-4 and lo < 0.1 and hi > 0.9 for a, b, lo, hi in results),
      (max(dry), max(dry[50:]), results))
held = struct.pack("<d", float(re.search(r"fb_max = (\d+\.\d+) / gain;", open("src/lxr_fx.c", encoding="utf-8").read()).group(1)))
at = (e.sym["lxr_drv_block"] & ~1) + bytes(uc.mem_read(e.sym["lxr_drv_block"] & ~1, 0x600)).index(held)
uc.mem_write(at, struct.pack("<d", 1e30))
app_set(LXR_PAD, WAVE, TRI)
wet, _ = hit(80)
uc.mem_write(at, held)
check("... and with the feedback it had before LXR 0m it whistles", max(wet[50:]) > 0.05, max(wet[50:]))
route(LXR_PAD, DRIVE, 0, 0)

# ---- the sample pad: our own audio, and LFO 1's value in a stand-in voice ----
PAD2 = SAMPLE_PAD
uc.mem_write(PADOBJ, bytes(0xC00))
TONE = [[0.6 * math.sin(0.13 * (i + N * k)) for i in range(N)] for k in range(8)]


def lfo_is(v):
    uc.mem_write(VOICE + 0x524, struct.pack("<f", v))


AT = lambda setting: f32(setting * f32(0.001))                        # as b2_knob makes it


def ends(got):
    return [(c.value, c.mix) for c in got]


errs = []
for kind, dest in ((DRV, DRIVE), (RM, FREQ)):
    settings(PAD2, kind, 0, drive=250, freq=250, mix=750)
    fresh_bank()
    ticks()
    got = [block(PAD2, x)[0] for x in TONE[:4]]
    if any(ends(g) != [(AT(250), AT(750))] for g in got):
        errs.append((kind, "no route", [ends(g)[:2] for g in got]))
    route(PAD2, dest, VELOCITY, 500)                                  # a source that does not move
    uc.mem_write(VOICE + 0x88, struct.pack("<f", 0.5))
    got = [block(PAD2, x)[0] for x in TONE[:4]]
    if len(got[0]) != N // PIECE or ends(got[0])[-1] != (0.5, AT(750)) or any(ends(g) != [(0.5, AT(750))] for g in got[1:]):
        errs.append((kind, "velocity", [ends(g)[:2] for g in got]))
    route(PAD2, dest, 0, 0)
check("a sample pad, nothing moving: one call a block with the knobs' values, also with a route from velocity", not errs, errs[:2])

errs = []
for kind, name in ((DRV, "drive"), (RM, "freq")):
    settings(PAD2, kind, 0, **{name: 200}, mix=300)
    fresh_bank()
    ticks()
    block(PAD2, TONE[0])
    for value, mix in ((900, 300), (900, 1000), (0, 0), (1000, 1), (1000, 1)):
        turned = (value, mix) != (stored_now := tuple(round(1000 * v) for v in ends(calls)[-1]))
        app_set(PAD2, {"drive": DRIVE, "freq": FREQ}[name], value)
        app_set(PAD2, MIX, mix)
        got = [ends(block(PAD2, x)[0]) for x in TONE[:3]]             # the tick is with other pads: it need not wait
        want = (AT(value), AT(mix))
        if len(got[0]) != (N // PIECE if turned else 1) or got[0][-1] != want or got[1:] != [[want]] * 2:
            errs.append((name, value, mix, stored_now, [g[-1] for g in got], [len(g) for g in got]))
queue.clear()
check("a knob turned without modulation: there at the end of the next block, exactly, and it stays", not errs, errs[:2])

errs = []
settings(PAD2, DRV, 1, drive=100, mix=1000)
route(PAD2, DRIVE, MACRO1, 800)
fresh_bank()
ticks()
last = None
for v in (0, 0, 1, 1, 0.5, 0.501, 0):
    uc.mem_write(ENGINE + MACRO1_AT, struct.pack("<f", v))
    got = [x for x, _ in ends(block(PAD2, TONE[0])[0])]
    want, path = 0.1 + 0.8 * v, ([last] if last is not None else []) + got
    far = max((abs(q - p) for p, q in zip(path, path[1:])), default=0)
    if abs(got[-1] - want) > EPS or far > (abs(want - path[0]) * PIECE / N + EPS):
        errs.append((v, got[-1], far))
    last = got[-1]
route(PAD2, DRIVE, 0, 0)
check("Macro 1 on Drive: each new value is reached within the block, in 16 steps", not errs, errs[:2])

# ---- another effect or model on the pad ----
def loud_settings():
    for i, v in ((0x1B9, 700), (0x1BA, 950), (0x1BB, 200), (0x1BC, 600), (0x1BD, 300)):   # Rate .. Spread
        app_set(PAD2, i, v)
    queue.clear()


loud_settings()
route(PAD2, DRIVE, LFO1, 300)
route(PAD2, FREQ, LFO1, 300)


def go(steps):
    """The pad's effect changed step by step, four blocks each. -> [(calls, left, right)] of the last step's blocks"""
    fresh_bank()
    for kind, model in steps:
        settings(PAD2, kind, model, drive=400, freq=400, mix=650)
        lfo_is(0.5)
        ticks()
        out = []
        for k in range(4):
            out.append(block(PAD2, TONE[k], TONE[k + 1]))
            lfo_is(0.5 - 0.3 * (k + 1))
    return out


errs = []
BEFORE = [(OFF, 0), (PHASER, 2), (FLANGER, 1), (GATE, 0), (TRANS, 1), (DRV, 0), (DRV, CLIP), (RM, 0), (RM, 3)]
for new in ((DRV, 1), (DRV, CLIP), (RM, 1), (RM, 4)):
    clean = go([new])
    first = f32(0.4 + 0.3 * 0.5)
    for was in [b for b in BEFORE if b != new]:
        out = go([was, new])
        first_calls = out[0][0]
        if len(first_calls) != 1 or abs(first_calls[0].value - first) > EPS or abs(first_calls[0].mix - 0.65) > EPS:
            errs.append((was, new, "starts at", ends(first_calls)[:2]))
        if [len(g[0]) for g in out[1:]] != [N // PIECE] * 3:
            errs.append((was, new, "does not follow the LFO", [len(g[0]) for g in out]))
        if [x[1:] for x in out] != [x[1:] for x in clean]:
            errs.append((was, new, "does not sound as on a clean pad"))
check("Drive or Ring Mod switched on, after every other effect and model: the first block starts on its value, "
      "bit for bit as on a clean pad", not errs, (len(errs), errs[:3]))
errs = []
for new in ((PHASER, 0), (PHASER, 4), (FLANGER, 0), (FLANGER, 3), (GATE, 0), (TRANS, 2)):
    clean = go([new])
    for was in ((DRV, CLIP), (RM, 2)):
        out = go([was, new])
        if [x[1:] for x in out] != [x[1:] for x in clean] or any(x[0] for x in out):
            errs.append((was, new))
check("Phaser, Flanger, Gate and Transient after Drive or Ring Mod: bit for bit as on a clean pad", not errs, errs)
errs = []
route(PAD2, MIX, LFO1, 500)
for kind in (PHASER, FLANGER, GATE, TRANS):
    settings(PAD2, kind, 0, mix=400)
    lfo_is(0.2)
    fresh_bank()
    ticks()
    was = bytes(uc.mem_read(SET_AT, 16 * SET_SIZE))
    lfo_is(-0.6)
    block(PAD2, TONE[0], tick=False)
    if bytes(uc.mem_read(SET_AT, 16 * SET_SIZE)) != was or was[SET_SIZE * PAD2] != kind:
        errs.append(kind)
check("... and their settings stay the tick's business", not errs, errs)

print("ALL PASS" if not fails else f"{fails} FAILED")
sys.exit(1 if fails else 0)
