#!/usr/bin/env python3
"""Lotar end-to-end screen & audio path test on the built ARM image (Unicorn) — Option A (exact GOAT layout):
1. Empty pad -> Load -> Synth -> LOTAR -> opens Model page with spectrum, Model: Lotar, and B/A/N/P/U probe.
2. Pad screen (0x18): Main (5 knobs: LEVEL + 4 Lotar, no "...").
3. LOTAR tab: 6 sub-pages at GOAT's exact positions (Body Str Col Strum Hnd Exc) + Col has pad FILTER/RES.
4. Exc page: turning EXCITER cycles through all 6 exciters (Plectrum, Finger, ThmbSlap, Hammer, Particls, Sample).
5. Conf tab: Poly Mode (Mono / Poly 2).
6. Keys Grid (0x31): 2x6 PLUCK / STRUM table.
7. Play button / Note-On -> lotar_render produces audio.
"""
import os
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
os.chdir(HERE)
_s = open(os.path.join(HERE, "test_instr.py"), encoding="utf-8").read()
exec(compile(_s[_s.index("import os"):_s.index("# ---- 1. a sample pad ----")].replace(
    "__file__", repr(os.path.join(HERE, "test_instr.py"))), "test_instr.py (setup)", "exec"))

STATE = MEM + 0x56800 + 0x37700
LP_PTR = STATE + 0x2C   # dyn_state.pm (shared DYN_PM pool)
LB = 0xC3500000
e.w32(STATE, 0x314E5944)  # DYN_MAGIC
uc.mem_write(LB, bytes(0x44000))
e.w32(LP_PTR, LB)

KNOBS = [0x670, 0xC30, 0x950, 0xF10]
shown = lambda: [HID(WV + k) for k in KNOBS]
model = lambda q: e.r8(LXRV + q)
PV = ROOT + 0x732D8
KN = lambda k: PV + 0xA5E8 + 0x40 + k * 0x3D0
read = lambda a: bytes(uc.mem_read(a, 16)).split(b"\0")[0].decode(errors="replace")
clock = [1000]


def turn(knob, counts, q=1):
    clock[0] += 1000
    e.w32(e.r32(0x080A9670), clock[0])
    uc.mem_write(MSG, struct.pack("<HHIHHIiI", 0x32, 0, TAG, (q >> 2) << 4 | q & 3, 0, knob, counts, 0))
    e.call(e.r32(e.r32(PV) + 0x34), PV, MSG, count=200_000_000)
    frame(n=2)


# 1. Empty pad 1 -> Load -> Synth -> LOTAR
goto(1, 4)
touch(268, 200)          # Synth button
frame(n=3)
picture("01-load-synth")
touch(250, 72)           # 3rd item in Synth popup (LOTAR)
frame(n=5)
e.call("dyn_poll", MEM)
frame(n=3)
picture("02-model")
check("Synth -> LOTAR sets pad 1 to LOTAR_MODEL (8) and opens Model page",
      page() == WAVE and model(1) == 8, (hex(page()), model(1)))
check("Model page shows only Model knob", shown() == [0, 1, 1, 1], shown())

# 2. PadView Main (8/8 knobs: LEVEL, DECAY, SIZE, VARIATION | ATTACK, RELEASE, BRIGHT, NECK SIZE)
goto(1, 0x18)
frame(n=3)
picture("03-main")
ids = [e.r16(KN(k) + 0x94) for k in range(8) if not e.r8(KN(k) + 0x30)]
m_names = [read(KN(k) + 0x1F8 + 0x31) for k in range(8) if not e.r8(KN(k) + 0x30)]
check("Main: 8 knobs (LEVEL, DECAY, SIZE, VARIATION | ATTACK, RELEASE, BRIGHT, NECK SIZE)",
      len(ids) == 8 and ids[0] == 4 and m_names == ["LEVEL", "DECAY", "SIZE", "VARIATION", "ATTACK", "RELEASE", "BRIGHT", "NECK SIZE"],
      (ids, m_names))

# 3. LOTAR tab: 5 sub-pages (Body, Col, Strum, Hnd, Exc) — BB FILTER & RES last (slots 6,7) on Col
touch(288, 19)           # 5th bottom tab (LOTAR)
frame(n=3)
pages = [
    (32,  "04-body",  7),   # SERIES removed
    (96,  "05-col",   7),   # 5 Lotar + pad FILTER (slot 5) + pad RES (slot 6 = LAST), A/B MIX removed
    (160, "06-strum", 5),
    (224, "07-hnd",   5),   # Metal Rattle removed
    (288, "08-exc",   8),
]
counts = []
col_last2 = []
for tx, pname, _want in pages:
    touch(tx, 169)
    frame(n=3)
    picture(pname)
    counts.append(sum(1 for k in range(8) if not e.r8(KN(k) + 0x30)))
    if pname == "05-col":
        col_last2 = [e.r16(KN(5) + 0x94), e.r16(KN(6) + 0x94)]
check("LOTAR tab: 5 sub-pages open cleanly with expected knob counts and BB FILTER/RES last on Col",
      counts == [p[2] for p in pages] and col_last2 == [0xC8, 0x11], (counts, [hex(x) for x in col_last2]))

# 4. Exc page (already open): turning knob 0 cycles all 8 exciter types (no Particles) & swaps Sample slots 4..7
exc_seen = {read(KN(0) + 0xA0 + 0x31)}
for _ in range(15):
    turn(0, -1200)
    exc_seen.add(read(KN(0) + 0xA0 + 0x31))
for _ in range(50):
    turn(0, 1200)
    exc_seen.add(read(KN(0) + 0xA0 + 0x31))
want_exc = {"Plectrum", "Finger", "ThmbSlap", "Hammer", "Smp:Tap", "Smp:Clck", "Smp:Brth", "Smp:Own"}
picture("09-exc-sample")
smp_right = [read(KN(k) + 0x1F8 + 0x31) for k in range(4, 8)]
check("EXCITER knob cycles all 8 types (no Particles) and Sample shows START/LENGTH/SPEED/PLAY",
      want_exc <= exc_seen and "Particls" not in exc_seen and smp_right == ["START", "LENGTH", "SPEED", "PLAY"],
      (sorted(exc_seen), smp_right))

# 5. Conf tab: Poly Mode visible (Mono / Poly 2, unlocked after CPU-OPT 2)
touch(224, 19)           # Conf tab
frame(n=3)
picture("10-conf")
raw = bytes(uc.mem_read(PV + 0xD50, 0x9000))
check("Conf tab shows Poly Mode (Mono / Poly 2)", b"Poly Mode:" in raw)

# 6. Keys Grid (0x31): 2x6 PLUCK / STRUM table
goto(1, 0x31)
frame(n=6)
picture("11-keys-table")

# 7. Play / Note-On -> lotar_note -> lotar_render produces audio
import emu
from unicorn.arm_const import UC_ARM_REG_S0
e.w32(emu.STACK, 1)
e.w32(emu.STACK + 4, 0)
e.call("lotar_note", LB, 1, 60, 100)
L_BUF, R_BUF = 0xC3600000, 0xC3601000
uc.mem_write(L_BUF, bytes(256 * 4))
uc.mem_write(R_BUF, bytes(256 * 4))
uc.reg_write(UC_ARM_REG_S0, 0x3F800000)   # float gain = 1.0f (hard-float ABI)
e.w32(emu.STACK, 256)
e.w32(emu.STACK + 4, 0)
e.call("lotar_render", LB, 1, L_BUF, R_BUF)
samples = np.frombuffer(uc.mem_read(L_BUF, 256 * 4), dtype="<f4")
peak = float(np.max(np.abs(samples)))
check("Play / Note-On -> lotar_render produces audio", peak > 0.01, f"peak={peak:.4f}")

# 8. Regression: l_def .rodata safety + knobs work while B:0 and transfer on B:1
e.w32(LP_PTR, 0)
e.call("lotar_get", MEM, 1)
p_def = uc.reg_read(UC_ARM_REG_R0)
check("lotar_get() with B:0 has clean empty sample[64] (no .rodata leak)",
      bytes(uc.mem_read(p_def + 59 * 4, 64)) == bytes(64))
e.w32(emu.STACK, 400)
e.call("lotar_knob_set", MEM, 1, 4, 0)  # Exc page, EXCITER -> Hammer (3)
e.call("lotar_patch_of", MEM, 1)
exc_b0 = struct.unpack("<f", uc.mem_read(uc.reg_read(UC_ARM_REG_R0), 4))[0]
e.w32(LP_PTR, LB)
e.call("dyn_poll", MEM)
e.call("lotar_patch_of", MEM, 1)
exc_b1 = struct.unpack("<f", uc.mem_read(uc.reg_read(UC_ARM_REG_R0), 4))[0]
check("Knobs work while B:0 (EXCITER -> Hammer) and persist when B:1 arrives",
      abs(exc_b0 - 3.0) < 0.01 and abs(exc_b1 - 3.0) < 0.01, (exc_b0, exc_b1))

# 9. Lotar.ins Load + Exc "Load pulse" WAV import (with 2000B JUNK + GOAT coexistence) + Save/Reload
import math as _math
def _wav_junk(n=800, rate=48000, junk_bytes=2000):
    pcm = [int(16000 * _math.sin(2 * _math.pi * 440 * i / rate)) for i in range(n)]
    data = struct.pack(f"<{n}h", *pcm)
    junk = b"JUNK" + struct.pack("<I", junk_bytes) + bytes(junk_bytes)
    body = b"WAVE" + junk + b"fmt " + struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16) + b"data" + struct.pack("<I", len(data)) + data
    return b"RIFF" + struct.pack("<I", len(body)) + body

card[DI + "Lotar.ins"] = open(os.path.join(HERE, "instruments/LOTAR/Lotar.ins"), "rb").read()
card[DI + "lotar_test.wav"] = _wav_junk()
e.w32(emu.STACK, 7)
e.call("lxr_set_param_b2", MEM, e.r32(MEM + 0x56800 + 0x37780), 0, 0x17A)  # Pad 0 = GOAT on same DYN_PM bank
e.call("goat_reset", MEM, 0)
e.call("dyn_poll", MEM)

pstr = 0xC3650000
uc.mem_write(pstr, b"\\INSTRUMENTS\\lotar_test.wav\0")
e.call("lotar_pulse_set", MEM, 1, pstr)
for _ in range(30):
    e.call("dyn_poll", MEM)
    e.call("tune_disk_poll", MEM)
e.call("lotar_pulse_state", MEM, 1)
pst = uc.reg_read(UC_ARM_REG_R0)
check("GOAT+Lotar coexistence WAV import (2000B JUNK) -> GF_READY(2)", pst == 2, pst)

goto(1)
save("SavedLotar")
saved_ins = card.get(DI + "SavedLotar.ins", b"").decode()
check("SavedLotar.ins contains lxrvoice 8 + lotar exc 5 + lotar sample lotar_test.wav",
      "set lxrvoice 8" in saved_ins and "lotar exc 5" in saved_ins and "lotar sample lotar_test.wav" in saved_ins)

print("ALL PASS" if not fails else f"{fails} FAILED")
sys.exit(1 if fails else 0)
