#!/usr/bin/env python3
"""Glide (src/glide.h, glide.c, glide2.c, glide_thunk.S, the duck_thunk.S pre-pass) under Unicorn.

Ported from synb0x test_glide.py (MIT, (c) 2026 Justin Joe, Tony Trujillo) and adapted: the per-pad table is in the
Mixer block's tail (not backup SRAM), 16 pads, the logic is in bank 2 (glide2_*), the bank 1 stand-ins go through
b2_live() / master_block().

Real firmware runs for: our glide code in both banks. Stubbed: stock's settings lookup (0x08093e9c), 2^x
(0x0805f728), tune_ratio (recorded), b2_live / master_block where the test says so.
NOT checked: how it sounds, the stock note-on paths themselves, flash layout of bank 2 (test_bank2.py, test_b2_calls.py,
test_patchtargets.py), that stock zeroes the filter object (hardware).
"""
import math
import struct
import sys

from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R3, UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7,
                               UC_ARM_REG_S0)

from emu import Emu

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
e = Emu(IMG, "out/cave.elf")
MEM = 0xC0000000
e.uc.mem_map(MEM, 0x100000)
P_GLIDE, P_GLIDETIME = 0x16C, 0x16E
OFF, ALWAYS, LEGATO = 0, 1, 2
FS = 48000.0
TAB = MEM + 0x56800 + 0x48F10 + 0xB60          # glide.h GLIDE_OFFSET
FW_SETTING, FW_EXP2 = 0x08093E9C, 0x0805F728
fails = 0
cfg = {P_GLIDE: ALWAYS, P_GLIDETIME: 400}
live = {"b2": 1, "mem": MEM}
tuned = []


def check(label, cond, detail=""):
    global fails
    print(("PASS " if cond else "FAIL ") + label + (f"  [{detail}]" if not cond else ""))
    fails += not cond


def f32r(a):
    return struct.unpack("<f", e.uc.mem_read(a, 4))[0]


def f32w(a, v):
    e.uc.mem_write(a, struct.pack("<f", v))


def sget():
    return struct.unpack("<f", struct.pack("<I", e.uc.reg_read(UC_ARM_REG_S0)))[0]


def sset(v):
    e.uc.reg_write(UC_ARM_REG_S0, struct.unpack("<I", struct.pack("<f", v))[0])


e.stubs[FW_SETTING] = lambda: e.ret(cfg.get(e.arg(1), 0))
e.stubs[FW_EXP2] = lambda: (sset(2.0 ** sget()), e.ret())[0]
e.stubs[e.sym["b2_live"] & ~1] = lambda: e.ret(live["b2"])
e.stubs[e.sym["master_block"] & ~1] = lambda: e.ret(live["mem"])
e.stubs[e.sym["tune_ratio"] & ~1] = lambda: (tuned.append(e.arg(0)), notes.append(e.arg(3)), e.ret(0))[0]
notes = []

PAD = 0x24060000
VOICES = [0x24062000 + i * 0x600 for i in range(5)]
ROW, COL = 1, 3
IDX = ROW * 4 + COL


def pad_voices(*voices, row=ROW, col=COL):
    e.uc.mem_write(PAD, bytes(0x80))
    e.w32(PAD + 0x18, row << 8 | col)
    for i, v in enumerate(voices):
        e.w32(PAD + 0x2C + 4 * i, v)
    e.w32(PAD + 0x6C, len(voices))


def voice(v, active=1, stage=1, choked=0):
    e.uc.mem_write(v, bytes(0x600))               # the filter object (+0xa8) zeroed, as stock's voice start does
    e.uc.mem_write(v, bytes([active]))
    e.uc.mem_write(v + 0x2C, bytes([stage]))
    e.uc.mem_write(v + 0x40, bytes([choked]))


def off(v):
    return f32r(v + 0xA8 + 0x58)


def step(v):
    return f32r(v + 0xA8 + 0x5C)


def seconds(t):
    return 10 * (t / 1000) ** 3


def advance(v, frames):
    e.call("glide_advance", v + 0xA8, frames)


def note(v, n, pre=True):
    if pre:
        e.call("glide_pre", PAD)
    e.call("glide_start", v, PAD, n)


e.uc.mem_write(TAB, bytes(0x100))                  # garbage-free start; the magic is not set yet: first use initialises
e.uc.mem_write(TAB, b"\xa5" * 0x90)                # ... and a table full of junk is replaced, not trusted

# --- the first note after power-on: nothing to slide from (also proves a junk table is reset)
cfg[P_GLIDE], cfg[P_GLIDETIME] = ALWAYS, 400
pad_voices(VOICES[0])
voice(VOICES[0])
note(VOICES[0], 60)
check("first note: nothing to slide from", off(VOICES[0]) == 0.0 and step(VOICES[0]) == 0.0, off(VOICES[0]))
check("table magic written", e.r32(TAB) == 0x474C4433, hex(e.r32(TAB) & 0xFFFFFFFF))

# --- Always: every note slides from the last one, over Glide Time whatever the interval
voice(VOICES[1])
pad_voices(VOICES[0], VOICES[1])
note(VOICES[1], 67)
check("Always: 67 after 60 starts 7 semitones low", off(VOICES[1]) == -7.0, off(VOICES[1]))
t = seconds(400)
blocks = int(t * FS / 256)
for _ in range(blocks // 2):
    advance(VOICES[1], 256)
check(f"halfway through Glide Time 400 ({t:.2f} s): -3.5 semitones", abs(off(VOICES[1]) + 3.5) < 0.05, off(VOICES[1]))
for _ in range(blocks):
    advance(VOICES[1], 256)
check("at Glide Time: at pitch, offset exactly 0", off(VOICES[1]) == 0.0, off(VOICES[1]))

voice(VOICES[2])
pad_voices(VOICES[1], VOICES[2])
note(VOICES[2], 43, pre=False)                     # two octaves down: the same time
n = 0
while off(VOICES[2]) != 0.0 and n < 10 * blocks:
    advance(VOICES[2], 256)
    n += 1
check("constant time: 24 semitones take as long as 7", abs(n - blocks) <= 1, (n, blocks))

voice(VOICES[3])
pad_voices(VOICES[2], VOICES[3])
note(VOICES[3], 48, pre=False)
for _ in range(blocks // 4):
    advance(VOICES[3], 256)
mid = 48 + off(VOICES[3])
voice(VOICES[0])
pad_voices(VOICES[3], VOICES[0])
note(VOICES[0], 60)
check(f"a note during a slide starts from where the pitch is ({mid:.2f})", abs(60 + off(VOICES[0]) - mid) < 1e-4,
      (60 + off(VOICES[0]), mid))

# --- the sliding voice is recycled for the next note: pre-pass remembers where the pitch was before stock zeroes it
cfg[P_GLIDE] = OFF
voice(VOICES[3])
pad_voices(VOICES[3])
note(VOICES[3], 48)
cfg[P_GLIDE] = ALWAYS
voice(VOICES[2])
pad_voices(VOICES[3], VOICES[2])
e.call("glide_pre", PAD)
voice(VOICES[2])
e.call("glide_start", VOICES[2], PAD, 55)
check("Always after an Off note: slides from that note (48 -> 55)", off(VOICES[2]) == -7.0, off(VOICES[2]))

# --- Legato: only while another note of the pad is held
cfg[P_GLIDE] = LEGATO
voice(VOICES[0], active=0)                         # the voice about to start is not running yet at the pre-pass
pad_voices(VOICES[0])
e.call("glide_pre", PAD)
voice(VOICES[0], stage=1)
e.call("glide_start", VOICES[0], PAD, 60)          # nothing held yet
check("Legato: no note held -> no slide", off(VOICES[0]) == 0.0, off(VOICES[0]))
pad_voices(VOICES[0], VOICES[1])
voice(VOICES[1], active=0)
e.call("glide_pre", PAD)                           # VOICES[0] is held (stage 1 = attack)
voice(VOICES[1])
e.call("glide_start", VOICES[1], PAD, 64)
check("Legato: a note held -> slides from it", off(VOICES[1]) == -4.0, off(VOICES[1]))
for stage, held in ((1, 1), (2, 1), (3, 1), (4, 0), (5, 0), (0, 0)):
    voice(VOICES[2], stage=stage)
    voice(VOICES[3], active=0)
    pad_voices(VOICES[2], VOICES[3])
    e.call("glide_pre", PAD)
    voice(VOICES[3])
    e.call("glide_start", VOICES[3], PAD, 70 + 2 * stage)    # a different note each time: no slide would mean same pitch
    check(f"Legato: amp stage {stage} {'held' if held else 'not held'}", (off(VOICES[3]) != 0.0) == bool(held), off(VOICES[3]))
voice(VOICES[2], choked=1)
voice(VOICES[3], active=0)
pad_voices(VOICES[2], VOICES[3])
e.call("glide_pre", PAD)
voice(VOICES[3])
e.call("glide_start", VOICES[3], PAD, 100)
check("Legato: a choked voice is not held", off(VOICES[3]) == 0.0, off(VOICES[3]))

# --- time 0, Off, range
cfg[P_GLIDE], cfg[P_GLIDETIME] = ALWAYS, 0
voice(VOICES[0])
voice(VOICES[1])
pad_voices(VOICES[0], VOICES[1])
note(VOICES[0], 60)
note(VOICES[1], 72)
check("Glide Time 0: no slide", off(VOICES[1]) == 0.0, off(VOICES[1]))
cfg[P_GLIDETIME] = 400
note(VOICES[0], 0)
e.uc.mem_write(VOICES[0] + 0xA8 + 0x58, struct.pack("<ff", 0.0, 0.0))     # settled at note 0
voice(VOICES[1])
note(VOICES[1], 127)
check("a jump of 127 semitones (> 120) is not slid", off(VOICES[1]) == 0.0, off(VOICES[1]))
cfg[P_GLIDE] = OFF
voice(VOICES[1])
note(VOICES[1], 60)
check("Off: no slide", off(VOICES[1]) == 0.0 and step(VOICES[1]) == 0.0, off(VOICES[1]))
cfg[P_GLIDE] = ALWAYS
cfg[P_GLIDETIME] = 5000
voice(VOICES[0])
note(VOICES[0], 50)
voice(VOICES[1])
note(VOICES[1], 55)
check("Glide Time above 1000 is clamped (10 s)", abs(step(VOICES[1]) * FS * 10.0 - 5.0) < 1e-3, step(VOICES[1]))

# --- other pads share nothing; a pad outside the 4 x 4 grid is not tracked
cfg[P_GLIDETIME] = 400
voice(VOICES[0])
pad_voices(VOICES[0], row=0, col=0)
note(VOICES[0], 60)
voice(VOICES[1])
pad_voices(VOICES[1], row=0, col=1)
note(VOICES[1], 72)
check("another pad: its own history (first note there: no slide)", off(VOICES[1]) == 0.0, off(VOICES[1]))
voice(VOICES[2])
pad_voices(VOICES[2], row=0, col=4)
e.uc.mem_write(VOICES[2] + 0xA8 + 0x58, struct.pack("<ff", 3.0, 4.0))
note(VOICES[2], 60)
check("a pad outside the grid: slide cleared, nothing tracked", off(VOICES[2]) == 0.0 and step(VOICES[2]) == 0.0, off(VOICES[2]))

# --- advance: both directions, never overshoots, silent for 0 frames
e.uc.mem_write(VOICES[4] + 0xA8 + 0x58, struct.pack("<ff", 1.0, 0.001))
advance(VOICES[4], 100)
check("advance: 1.0 - 0.1", abs(off(VOICES[4]) - 0.9) < 1e-6, off(VOICES[4]))
advance(VOICES[4], 0)
check("advance: 0 frames do nothing", abs(off(VOICES[4]) - 0.9) < 1e-6, off(VOICES[4]))
advance(VOICES[4], 5000)
check("advance: stops at exactly 0 (positive)", off(VOICES[4]) == 0.0, off(VOICES[4]))
e.uc.mem_write(VOICES[4] + 0xA8 + 0x58, struct.pack("<ff", -1.0, 0.001))
advance(VOICES[4], 5000)
check("advance: stops at exactly 0 (negative)", off(VOICES[4]) == 0.0, off(VOICES[4]))

# --- the reader's rate: 2^(octaves + offset / 12)
def rate(octaves, offs):
    e.uc.mem_write(VOICES[4] + 0xA8 + 0x58, struct.pack("<f", offs))
    sset(octaves)
    e.uc.reg_write(UC_ARM_REG_R0, VOICES[4])
    e.call("glide_rate", VOICES[4])
    return sget()


check("rate: offset 0 = plain 2^x", abs(rate(0.25, 0.0) - 2 ** 0.25) < 1e-6)
check("rate: -12 semitones = an octave down", abs(rate(0.0, -12.0) - 0.5) < 1e-6, rate(0.0, -12.0))
check("rate: +7 semitones on top of the pitch", abs(rate(0.5, 7.0) - 2 ** (0.5 + 7 / 12)) < 1e-6)

# --- bank 1 without bank 2: every note-on clears the slide, nothing else is touched
live["b2"] = 0
e.uc.mem_write(VOICES[4] + 0xA8 + 0x58, struct.pack("<ff", 5.0, 5.0))
e.call("glide_start", VOICES[4], PAD, 60)
check("no bank 2: note-on clears the voice's slide", off(VOICES[4]) == 0.0 and step(VOICES[4]) == 0.0)
e.call("glide_pre", PAD)
live["b2"] = 1
live["mem"] = 0
e.uc.mem_write(VOICES[4] + 0xA8 + 0x58, struct.pack("<ff", 5.0, 5.0))
e.call("glide_start", VOICES[4], PAD, 60)
check("no master block: note-on clears the voice's slide", off(VOICES[4]) == 0.0 and step(VOICES[4]) == 0.0)
live["mem"] = MEM

# --- the call-site thunks: right arguments in, tune_ratio gets the stock argument (note - root) untouched
cfg[P_GLIDE], cfg[P_GLIDETIME] = ALWAYS, 400
voice(VOICES[0])
pad_voices(VOICES[0])
note(VOICES[0], 60)
e.uc.mem_write(VOICES[0] + 0xA8 + 0x58, struct.pack("<ff", 0.0, 0.0))     # settled at 60
voice(VOICES[1])
pad_voices(VOICES[0], VOICES[1])
e.call("glide_pre", PAD)
tuned.clear()
for r, v in ((UC_ARM_REG_R5, VOICES[1]), (UC_ARM_REG_R4, PAD), (UC_ARM_REG_R7, 67)):
    e.uc.reg_write(r, v)
e.call("glide_start_thunk", 7)                    # r0 = note - root, as stock passes it
check("glide_start_thunk: slides (r5 voice, r4 pad, r7 note)", off(VOICES[1]) == -7.0, off(VOICES[1]))
check("glide_start_thunk: tune_ratio is called with r0 unchanged", tuned == [7], tuned)
check("glide_start_thunk: tune_ratio gets the played note in r3 (PITCH 0f)", notes[-1:] == [67], notes)
e.uc.mem_write(VOICES[1] + 0xA8 + 0x58, struct.pack("<ff", 0.0, 0.0))     # settled at 67
voice(VOICES[2])
pad_voices(VOICES[1], VOICES[2])
e.call("glide_pre", PAD)
tuned.clear()
for r, v in ((UC_ARM_REG_R6, VOICES[2]), (UC_ARM_REG_R4, PAD), (UC_ARM_REG_R3, 60)):
    e.uc.reg_write(r, v)
e.call("glide_retune_thunk", 0xFFFFFFFC)           # r0 = -4
check("glide_retune_thunk: slides (r6 voice, r4 pad, r3 note)", off(VOICES[2]) == 7.0, off(VOICES[2]))
check("glide_retune_thunk: tune_ratio gets r0 = -4", tuned == [0xFFFFFFFC], tuned)
check("glide_retune_thunk: tune_ratio gets the played note in r3 (PITCH 0f)", notes[-1:] == [60], notes)
e.uc.mem_write(VOICES[4] + 0xA8 + 0x58, struct.pack("<ff", -12.0, 0.0))
e.uc.reg_write(UC_ARM_REG_R4, VOICES[4])
sset(0.0)
e.call("glide_rate_thunk")
check("glide_rate_thunk: voice r4, octaves s0", abs(sget() - 0.5) < 1e-6, sget())

# --- layout: the table is inside the Mixer block's tail (glide.h asserts it at build time as well)
check("table address: Mixer block + 0xb60", TAB == MEM + 0x56800 + 0x48F10 + 0xB60)

print("glide:", "FAIL" if fails else "ok", f"({fails} failed)" if fails else "")
sys.exit(1 if fails else 0)
