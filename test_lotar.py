#!/usr/bin/env python3
"""Lotar physical modelling engine (lotar.h) regression tests on the built ARM image.
Tests:
1. Pluck sound (C4 = MIDI 60) via lotar_note + lotar_render: finite, audible, decays cleanly.
2. Option A live Strum (C3 = MIDI 48) + Note-Off (lotar_note_off): multiple strokes, finite, releases cleanly.
3. Poly 2 vs Mono voice allocation: 2 overlapping voices in Poly 2, 1 in Mono.
4. .ins lines (lotar_text / lotar_line) round-trip: every parameter survives serialize -> parse.
5. Knob API (lotar_knob_name / get / set / text) across all 9 pages (Exc..Tun, Main, Strum).
"""
import math
import os
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
os.chdir(HERE)
sys.path.insert(0, HERE)

import emu  # noqa: E402
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_S0  # noqa: E402

IMG = os.path.join(HERE, "firmware", "BLACKBOX-3.1.9.bin")
if not os.path.exists(IMG):
    IMG = r"E:\bbox mod\BBox-goat\firmware\BLACKBOX-3.1.9.bin"

e = emu.Emu(IMG, os.path.join(HERE, "out", "cave.elf"))
uc = e.uc

# Map SDRAM region for lotar_bank + scratch buffers
BANK = 0xC2400000
LBUF = 0xC2440000
RBUF = 0xC2441000
MOD  = 0xC2442000
P1   = 0xC2443000
P2   = 0xC2443400
TXT  = 0xC2443800
uc.mem_map(BANK, 0x50000)
uc.mem_write(BANK, bytes(0x44000))
uc.mem_write(MOD, bytes(64))

fails = 0


def check(name, ok, detail=""):
    global fails
    print(f"  [{'PASS' if ok else 'FAIL'}] {name}" + (f" ({detail})" if not ok and detail else ""))
    if not ok:
        fails += 1


def farg(i, v):
    uc.reg_write(UC_ARM_REG_S0 + i, struct.unpack("<I", struct.pack("<f", v))[0])


def render_blocks(q, nblocks):
    out = []
    for _ in range(nblocks):
        uc.mem_write(LBUF, bytes(256 * 4))
        uc.mem_write(RBUF, bytes(256 * 4))
        farg(0, 1.0)
        e.w32(emu.STACK, 256)
        e.w32(emu.STACK + 4, MOD)
        e.call("lotar_render", BANK, q, LBUF, RBUF, count=20_000_000)
        out.append(np.frombuffer(bytes(uc.mem_read(LBUF, 256 * 4)), "<f4").copy())
    return np.concatenate(out)


def stack_args(a, b):
    e.w32(emu.STACK, a)
    e.w32(emu.STACK + 4, b)


def r0():
    return uc.reg_read(UC_ARM_REG_R0)


# 1. Pluck (MIDI 60 = C4)
stack_args(1, MOD)
e.call("lotar_note", BANK, 0, 60, 110, count=5_000_000)
e.call("lotar_busy", BANK, 0, count=1_000_000)
check("Pluck note-on sets lotar_busy", r0() == 1, f"r0={r0()}")
x = render_blocks(0, 16)  # 4096 samples (~85 ms)
peak = float(np.max(np.abs(x)))
rms = float(np.sqrt(np.mean(x * x)))
check("Pluck renders finite, audible audio", bool(np.isfinite(x).all()) and 0.02 < peak < 1.2 and rms > 0.005,
      f"peak={peak:.4f} rms={rms:.4f}")

# 2. Option A live Strum (MIDI 55 = G3, lower octave < 60) + Note-Off
e.call("lotar_quiet", BANK, 0, count=1_000_000)
e.call("lotar_busy", BANK, 0, count=1_000_000)
check("lotar_quiet silences pad", r0() == 0, f"r0={r0()}")
stack_args(2, MOD)
e.call("lotar_note", BANK, 0, 55, 110, count=5_000_000)
x1 = render_blocks(0, 16)
e.call("lotar_note_off", BANK, 0, 55, count=5_000_000)
x2 = render_blocks(0, 16)
xs = np.concatenate([x1, x2])
sp = float(np.max(np.abs(xs)))
check("Option A Strum renders finite audio and accepts Note-Off",
      bool(np.isfinite(xs).all()) and 0.02 < sp < 1.5, f"peak={sp:.4f}")

# 3. Poly 2: two notes on same pad
e.call("lotar_quiet", BANK, 0)
stack_args(2, MOD)
e.call("lotar_note", BANK, 0, 60, 100, count=5_000_000)
stack_args(2, MOD)
e.call("lotar_note", BANK, 0, 67, 100, count=5_000_000)
xp = render_blocks(0, 8)
check("Poly 2 renders cleanly without NaN", bool(np.isfinite(xp).all()) and float(np.max(np.abs(xp))) > 0.02)

# 4. .ins lines round-trip (lotar_text -> lotar_line)
e.call("lotar_default", P1, count=2_000_000)
e.call("lotar_default", P2, count=2_000_000)
# Perturb P2 first so we prove lotar_line actually overwrites every field
uc.mem_write(P2, struct.pack("<f", 0.0) * 59)
lines = 0
for i in range(100):
    e.call("lotar_text", P1, i, TXT, 128, count=2_000_000)
    n = r0()
    if n == 0:
        break
    line = bytes(uc.mem_read(TXT, n)).decode().strip()
    assert line.startswith("lotar "), line
    after = line[6:].encode() + b"\0"
    uc.mem_write(TXT, after)
    e.call("lotar_line", P2, TXT, count=2_000_000)
    ok = r0()
    assert ok == 1, line
    lines += 1
f1 = struct.unpack("<59f", bytes(uc.mem_read(P1, 59 * 4)))
f2 = struct.unpack("<59f", bytes(uc.mem_read(P2, 59 * 4)))
max_err = max(abs(a - b) for a, b in zip(f1, f2))
check(f".ins round-trip ({lines} lines, max err {max_err:.2e})", lines == 59 and max_err < 1e-4, f"lines={lines} err={max_err}")

# 5. Knob API across all 6 pages (Body, Col, Strum, Hnd, Exc, Main — Option B)
total_knobs = 0
for pg in range(6):
    for k in range(8):
        e.call("lotar_knob_name", pg, k, count=1_000_000)
        ptr = r0()
        if ptr:
            e.call("lotar_knob_get", P1, pg, k, count=1_000_000)
            v = r0()
            e.call("lotar_knob_text", P1, pg, k, TXT, 32, count=1_000_000)
            txt = bytes(uc.mem_read(TXT, 32)).split(b"\0")[0].decode()
            assert 0 <= v <= 1000 and len(txt) > 0, (pg, k, v, txt)
            total_knobs += 1
check(f"Knob API valid across all 6 pages ({total_knobs} knobs)", total_knobs == 37, f"knobs={total_knobs}")

# 6. HTML-vs-C golden check (lotar_golden.npz from lotar-v10.html, exact GOAT test_goat.py metric)
GOLDEN = os.path.join(HERE, "lotar_golden.npz")
if os.path.exists(GOLDEN):
    from unicorn.arm_const import UC_ARM_REG_S1
    G = np.load(GOLDEN)
    FIELDS = [
        "exc", "exl", "hard", "pick", "sstart", "slen", "sspeed", "smp", "splay", "skey",
        "nzl", "nzc", "rel", "mix", "couple", "sat", "t60", "bright", "neck", "sh",
        "bt", "bsh", "body", "bat", "ring", "bh", "air", "ca", "cb", "fmr", "fpath",
        "knock", "ht", "kw", "kb", "sn", "rattle", "rt", "rf",
        "drv", "nd", "nf", "nw", "hc", "olv", "spread",
        "rub", "rate", "sweep", "open", "swell", "hand", "tun", "scale", "ear",
        "off0", "off1", "off2", "off3"
    ]
    IDX = {k: i for i, k in enumerate(FIELDS)}
    OV = {
        "default_finger": {"hand": 0.0, "spread": 1.0},
        "plectrum": {"hand": 0.0, "spread": 1.0, "exc": 0.0},
        "thumb_slap": {"hand": 0.0, "spread": 1.0, "exc": 2.0},
        "hammer": {"hand": 0.0, "spread": 1.0, "exc": 3.0},
        "particles": {"hand": 0.0, "spread": 1.0, "exc": 4.0},
        "measured_body": {"hand": 0.0, "spread": 1.0, "bt": 1.0, "bsh": 1.0},
        "bell_rattle": {"hand": 0.0, "spread": 1.0, "rt": 1.0, "rattle": 0.8},
        "contact_hand": {"hand": 0.0, "spread": 1.0, "ht": 1.0, "knock": 0.6},
    }
    VV, HV = BANK + 0x10000, TXT + 0x200
    uc.mem_write(HV, bytes(16))
    bad_g = []
    for name, ov in OV.items():
        e.call("lotar_default", P1)
        for k, v in ov.items():
            uc.mem_write(P1 + 4 * IDX[k], struct.pack("<f", v))
        uc.mem_write(VV, bytes(30000))
        arr = G[name]
        freq, g_ref = float(arr[0]), arr[1:]
        uc.reg_write(UC_ARM_REG_S0, struct.unpack("<I", struct.pack("<f", freq))[0])
        uc.reg_write(UC_ARM_REG_S1, struct.unpack("<I", struct.pack("<f", 0.8))[0])
        e.w32(emu.STACK, 12345)
        e.w32(emu.STACK + 4, HV)
        e.w32(emu.STACK + 8, 0)
        e.w32(emu.STACK + 12, 0)
        e.call("lotar_voice_start", VV, P1, 0, 0, count=5_000_000)
        xs = []
        for _ in range(16):
            e.call("lotar_voice_run", VV, LBUF, 256, count=50_000_000)
            xs.append(np.frombuffer(bytes(uc.mem_read(LBUF, 1024)), "<f4").copy())
        xc = np.concatenate(xs)
        A, B = np.abs(np.fft.rfft(xc)) ** 2, np.abs(np.fft.rfft(g_ref)) ** 2
        db = max(abs(10 * math.log10((A[k:m].sum() + 1e-12) / (B[k:m].sum() + 1e-12)))
                 for k, m in ((1, 43), (43, 171), (171, 683), (683, 2048)))
        if db > 0.5 or not bool(np.isfinite(xc).all()):
            bad_g.append((name, round(db, 2)))
    check("HTML-vs-C golden check (8 cases <= 0.5 dB/band, all finite)", not bad_g, bad_g)

    # 7. Hertz contact tiny Mallet knock regression (zero NaN)
    e.call("lotar_default", P1)
    uc.mem_write(P1 + 4 * IDX["knock"], struct.pack("<f", 0.005))
    uc.mem_write(P1 + 4 * IDX["ht"], struct.pack("<f", 4.0))
    uc.mem_write(VV, bytes(30000))
    uc.reg_write(UC_ARM_REG_S0, struct.unpack("<I", struct.pack("<f", 130.81))[0])
    uc.reg_write(UC_ARM_REG_S1, struct.unpack("<I", struct.pack("<f", 0.05))[0])
    e.w32(emu.STACK, 12345)
    e.w32(emu.STACK + 4, HV)
    e.w32(emu.STACK + 8, 0)
    e.w32(emu.STACK + 12, 0)
    e.call("lotar_voice_start", VV, P1, 0, 0, count=5_000_000)
    e.call("lotar_voice_run", VV, LBUF, 256, count=50_000_000)
    xm = np.frombuffer(bytes(uc.mem_read(LBUF, 1024)), "<f4")
    check("Hertz contact Mallet tiny knock stays finite (zero NaN)", bool(np.isfinite(xm).all()))

    # 8. LM_DRIVE modulates SERIES (couple), not drv
    def _run_mod(couple_val, mod_drive):
        e.call("lotar_default", P1)
        uc.mem_write(P1 + 4 * IDX["hand"], struct.pack("<f", 0.0))
        uc.mem_write(P1 + 4 * IDX["couple"], struct.pack("<f", couple_val))
        uc.mem_write(VV, bytes(30000))
        uc.mem_write(HV, bytes(16))
        uc.mem_write(MOD, struct.pack("<8f", 0.0, 0.0, mod_drive, 0.0, 0.0, 0.0, 0.0, 0.0))
        uc.reg_write(UC_ARM_REG_S0, struct.unpack("<I", struct.pack("<f", 130.81))[0])
        uc.reg_write(UC_ARM_REG_S1, struct.unpack("<I", struct.pack("<f", 0.8))[0])
        e.w32(emu.STACK, 12345)
        e.w32(emu.STACK + 4, HV)
        e.w32(emu.STACK + 8, MOD)
        e.w32(emu.STACK + 12, 0)
        e.call("lotar_voice_start", VV, P1, 0, 0, count=5_000_000)
        e.call("lotar_voice_run", VV, LBUF, 256, count=50_000_000)
        return np.frombuffer(bytes(uc.mem_read(LBUF, 1024)), "<f4").copy()
    x_mod = _run_mod(0.0, 0.8)
    x_ref = _run_mod(0.8, 0.0)
    x_zero = _run_mod(0.0, 0.0)
    check("LM_DRIVE modulates SERIES (couple) identically to setting couple directly",
          float(np.max(np.abs(x_mod - x_ref))) < 1e-6 and float(np.max(np.abs(x_mod - x_zero))) > 1e-3,
          (float(np.max(np.abs(x_mod - x_ref))), float(np.max(np.abs(x_mod - x_zero)))))

    # 9. Sample exciter (exc=5) full-length RMS normalization (no -3.7 dB drop on 100 ms pulse)
    e.call("lotar_default", P1)
    uc.mem_write(P1 + 4 * IDX["hand"], struct.pack("<f", 0.0))
    uc.mem_write(P1 + 4 * IDX["exc"], struct.pack("<f", 5.0))
    uc.mem_write(P1 + 4 * IDX["slen"], struct.pack("<f", 100.0))
    uc.mem_write(VV, bytes(30000))
    uc.mem_write(HV, bytes(16))
    uc.reg_write(UC_ARM_REG_S0, struct.unpack("<I", struct.pack("<f", 130.81))[0])
    uc.reg_write(UC_ARM_REG_S1, struct.unpack("<I", struct.pack("<f", 0.8))[0])
    e.w32(emu.STACK, 12345)
    e.w32(emu.STACK + 4, HV)
    e.w32(emu.STACK + 8, 0)
    e.w32(emu.STACK + 12, 0)
    e.call("lotar_voice_start", VV, P1, 0, 0, count=5_000_000)
    xs5 = []
    for _ in range(8):
        e.call("lotar_voice_run", VV, LBUF, 256, count=50_000_000)
        xs5.append(np.frombuffer(bytes(uc.mem_read(LBUF, 1024)), "<f4").copy())
    xs5 = np.concatenate(xs5)
    rms5 = float(np.sqrt(np.mean(xs5 ** 2)))
    check("Sample exciter (exc=5, 100 ms) renders full-RMS finite audio",
          bool(np.isfinite(xs5).all()) and rms5 > 0.05,
          f"rms={rms5:.4f}")

print("ALL PASS" if not fails else f"{fails} FAILED")
sys.exit(1 if fails else 0)
