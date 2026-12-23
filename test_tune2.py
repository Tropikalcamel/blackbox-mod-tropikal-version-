#!/usr/bin/env python3
"""Regression tests for SCL 2c tuning fixes (src/tune.h, src/scales.c, src/tune2.c) under Unicorn.

Verifies every bug found in the 2026-12-14 code review:
  1. tune_poll() (GUI task) makes ZERO FatFs calls across Off / Allami / Load SCL / scale+root changes.
  2. tune_disk_poll() (pcmStreamer) tries a missing ALLAMI.BIN exactly once (no infinite retry loop).
  3. tune_disk_poll() tries a missing .scl file exactly once (no infinite retry loop).
  4. .scl mode works even when ALLAMI.BIN is missing (not blocked by Allami magic).
  5. Scala .scl degree 0 = implicit 1/1 (0 cents), degree 1 = 1st line, period = N-th line (incl. non-octave 3/1).
  6. Streaming large .scl files (> 256 B, CRLF split across 256-byte chunks) parses cleanly.
  7. Allami mode loads once, applies quarter-tone shifts, and switching Off <-> Allami <-> SCL makes 0 extra f_open calls.
  8. Stack frames of tune_poll, tune_disk_poll, and load_scl stay small (< 512 B, no 2 KB stack buffer).
"""
import math
import os
import re
import struct
import subprocess
import sys

from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_S0

from emu import Emu

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
ELF = "out/cave.elf"

MEM = 0xC0000000
TUNE_OFF = 0x56800 + 0x48110
TUNE_ADDR = MEM + TUNE_OFF
DYN_NAMES_OFF = 4 + 212 + 24 + 144      # struct tune (tune.h): dyn_names, then active
ACTIVE_OFF = DYN_NAMES_OFF + 12
REGISTRY_PTR = 0x2401F4FC
REGISTRY_ADDR = 0x24050000

F_OPEN = 0x08086534
F_READ = 0x08086866
F_LSEEK = 0x08086D96
F_CLOSE = 0x08086D76
FW_SETTING = 0x08093E9C

fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  [{detail}]"))
    if not ok:
        fails += 1


def make_allami_bin(scale_id, root_key, cents12):
    """Build a minimal valid ALLAMI.BIN with one scale/root entry."""
    hdr = b"TUN1" + struct.pack("<HH", 106, 0)
    idx_off = 8 + 106 * 2
    offsets = [0] * 106
    offsets[scale_id] = idx_off
    idx = struct.pack("<106H", *offsets)
    block = struct.pack("<H", 1 << root_key) + struct.pack("<12h", *cents12)
    return hdr + idx + block


def read_cstr(e, addr, maxlen=256):
    raw = bytes(e.uc.mem_read(addr, maxlen))
    return raw.split(b"\x00", 1)[0].decode("ascii", "replace")


def call_ratio(e, r0, note=None):
    """r0 = note - root as stock passes it; note = the played note (default: pad root C, 60)."""
    e.call("tune2_ratio", MEM, r0 & 0xFFFFFFFF, (r0 + 60 if note is None else note) & 0xFFFFFFFF, 0)
    raw = e.uc.reg_read(UC_ARM_REG_S0)
    return struct.unpack("<f", struct.pack("<I", raw))[0]


def main():
    e = Emu(IMG, ELF)
    e.uc.mem_map(0xC0000000, 0x100000)
    e.uc.mem_write(MEM + 0x56800 + 0x48110, b"\x00" * 0x400)
    e.w32(REGISTRY_PTR, REGISTRY_ADDR)

    # Virtual SD filesystem + call counters
    files = {}
    handles = {}
    fatfs_calls = {"open": [], "read": 0, "lseek": 0, "close": 0}

    def stub_open():
        fil = e.uc.reg_read(UC_ARM_REG_R0)
        path = read_cstr(e, e.uc.reg_read(UC_ARM_REG_R1))
        fatfs_calls["open"].append(path)
        if path in files:
            handles[fil] = [files[path], 0]
            e.ret(0)
        else:
            e.ret(4)  # FR_NO_FILE

    def stub_lseek():
        fil = e.uc.reg_read(UC_ARM_REG_R0)
        # uint64_t offset in r2:r3 (AAPCS 8-byte aligned)
        off = e.uc.reg_read(UC_ARM_REG_R2)
        fatfs_calls["lseek"] += 1
        if fil in handles:
            handles[fil][1] = off
            e.ret(0)
        else:
            e.ret(1)

    def stub_read():
        fil = e.uc.reg_read(UC_ARM_REG_R0)
        buf = e.uc.reg_read(UC_ARM_REG_R1)
        n = e.uc.reg_read(UC_ARM_REG_R2)
        got_ptr = e.uc.reg_read(UC_ARM_REG_R3)
        fatfs_calls["read"] += 1
        if fil not in handles:
            e.w32(got_ptr, 0)
            e.ret(1)
            return
        data, pos = handles[fil]
        chunk = data[pos:pos + n]
        if chunk:
            e.uc.mem_write(buf, chunk)
        handles[fil][1] = pos + len(chunk)
        e.w32(got_ptr, len(chunk))
        e.ret(0)

    def stub_close():
        fil = e.uc.reg_read(UC_ARM_REG_R0)
        fatfs_calls["close"] += 1
        handles.pop(fil, None)
        e.ret(0)

    e.stubs[F_OPEN] = stub_open
    e.stubs[F_READ] = stub_read
    e.stubs[F_LSEEK] = stub_lseek
    e.stubs[F_CLOSE] = stub_close

    cfg = {0x112: 0, 0x89: 23, 0x8A: 3}   # Keys scale 23 (Rast), root index 3 = C (stock's index 0 = A)

    def stub_setting():
        p = e.uc.reg_read(UC_ARM_REG_R1)
        e.ret(cfg.get(p, 0))

    e.stubs[FW_SETTING] = stub_setting

    def stub_param_get():
        # stock's FUN_08099504(app, ctx, param, out): the Keys scale / root come from the Keys cell 0x233, not the global store
        ctx = e.uc.reg_read(UC_ARM_REG_R1)
        assert e.r32(ctx + 4) == 0x233, "Keys settings are read from cell 0x233"
        e.w32(e.uc.reg_read(UC_ARM_REG_R3), cfg.get(e.uc.reg_read(UC_ARM_REG_R2), 0))
        e.ret(1)

    # the Keys cell's store (app + 0x3038): tune2.c reads it with the plain store lookup
    KEYS_STORE = 0x24020088 + 0x3038
    e.w32(KEYS_STORE + 4, 0x24070000)
    e.uc.mem_write(KEYS_STORE + 0xA, struct.pack("<H", 2))

    def stub_setting():
        store = e.uc.reg_read(UC_ARM_REG_R0)
        p = e.uc.reg_read(UC_ARM_REG_R1)
        if store != KEYS_STORE and p in (0x89, 0x8A):
            e.ret(0)          # the global store has no Keys scale / root
        else:
            e.ret(cfg.get(p, 0))

    e.stubs[FW_SETTING] = stub_setting

    # --- 1. GUI task (tune_poll) makes ZERO FatFs calls ---
    for mode in (0, 1, 2, 1, 0, 2):
        cfg[0x112] = mode
        for s in (23, 25, 28):
            cfg[0x89] = s
            for r in (0, 2, 4):
                cfg[0x8a] = (r + 3) % 12
                e.call("tune_poll", MEM)
    check("GUI tune_poll makes ZERO FatFs calls",
          len(fatfs_calls["open"]) == 0 and fatfs_calls["read"] == 0, fatfs_calls)

    # --- 2. Allami never touches the card (its table is in bank 2); missing TUNING.SCL tried ONCE, no retry loop ---
    e.uc.mem_write(TUNE_ADDR, b"\x00" * 0x400)
    cfg[0x112] = 0
    e.call("tune_poll", MEM)
    for _ in range(50):
        e.call("tune_disk_poll", MEM)
        e.call("tune_poll", MEM)
    check("Allami table is in bank 2: no card access in TUNE_OFF",
          fatfs_calls["open"] == [], fatfs_calls["open"])

    cfg[0x112] = 1
    for _ in range(50):
        e.call("tune_poll", MEM)
        e.call("tune_disk_poll", MEM)
    check("Allami table is in bank 2: no card access in TUNE_ALLAMI",
          fatfs_calls["open"] == [], fatfs_calls["open"])

    cfg[0x112] = 2
    for _ in range(50):
        e.call("tune_poll", MEM)
        e.call("tune_disk_poll", MEM)
    check("missing /SCL/TUNING.SCL tried exactly once (no retry loop)",
          fatfs_calls["open"] == ["/SCL/TUNING.SCL"], fatfs_calls["open"])

    # --- 3. .scl works even when ALLAMI.BIN is missing + Scala degree 0 = 1/1 + period = N-th entry ---
    def load_scl_text(text):
        files["/SCL/TUNING.SCL"] = text.encode("ascii")
        # Reset struct so a fresh .scl load is requested (still no ALLAMI.BIN!)
        e.uc.mem_write(TUNE_ADDR, b"\x00" * 0x400)
        cfg[0x112] = 2
        e.call("tune_poll", MEM)
        e.call("tune_disk_poll", MEM)
        e.call("tune_poll", MEM)

    # 3a. 12-TET
    scl_12 = "! 12-TET\n12-TET\n 12\n" + "".join(f" {k * 100}.0\n" for k in range(1, 13))
    load_scl_text(scl_12)
    check("12-TET .scl works with missing ALLAMI.BIN: r0=0 -> 1.0 (not +100c!)",
          abs(call_ratio(e, 0) - 1.0) < 1e-5, call_ratio(e, 0))
    check("12-TET .scl: r0=1 -> 2^(1/12), r0=12 -> 2.0, r0=-1 -> 2^(-1/12), r0=-12 -> 0.5",
          abs(call_ratio(e, 1) - 2 ** (1 / 12)) < 1e-4
          and abs(call_ratio(e, 12) - 2.0) < 1e-4
          and abs(call_ratio(e, -1) - 2 ** (-1 / 12)) < 1e-4
          and abs(call_ratio(e, -12) - 0.5) < 1e-4,
          (call_ratio(e, 1), call_ratio(e, 12), call_ratio(e, -1), call_ratio(e, -12)))

    # 3b. 24-EDO (50c steps, 24 keys per octave)
    scl_24 = "24-EDO\n 24\n" + "".join(f" {k * 50}.0\n" for k in range(1, 25))
    load_scl_text(scl_24)
    check("24-EDO .scl: r0=0 -> 1.0, r0=1 -> 2^(50/1200), r0=24 -> 2.0, r0=-1 -> 2^(-50/1200)",
          abs(call_ratio(e, 0) - 1.0) < 1e-5
          and abs(call_ratio(e, 1) - 2 ** (50 / 1200)) < 1e-4
          and abs(call_ratio(e, 24) - 2.0) < 1e-4
          and abs(call_ratio(e, -1) - 2 ** (-50 / 1200)) < 1e-4,
          (call_ratio(e, 0), call_ratio(e, 1), call_ratio(e, 24), call_ratio(e, -1)))

    # 3c. Bohlen-Pierce 13-note (non-octave 3/1 = 1902c period!)
    bp_lines = [f" {round(1901.955 * k / 13, 3)}\n" for k in range(1, 13)] + [" 3/1\n"]
    load_scl_text("Bohlen-Pierce\n 13\n" + "".join(bp_lines))
    check("Bohlen-Pierce (3/1 period): r0=0 -> 1.0, r0=13 -> 3.0, r0=-13 -> 1/3",
          abs(call_ratio(e, 0) - 1.0) < 1e-5
          and abs(call_ratio(e, 13) - 3.0) < 1e-3
          and abs(call_ratio(e, -13) - (1.0 / 3.0)) < 1e-3,
          (call_ratio(e, 0), call_ratio(e, 13), call_ratio(e, -13)))

    # --- 4. Streaming large .scl (> 256 B with CRLF split across chunk boundaries) ---
    big_comments = "! " + ("x" * 250) + "\r\n! " + ("y" * 250) + "\r\n"
    scl_72 = big_comments + "72-EDO\r\n 72\r\n" + "".join(f" {1200.0 * k / 72:.4f}\r\n" for k in range(1, 73))
    assert len(scl_72) > 1000
    load_scl_text(scl_72)
    check("Large 72-EDO .scl (>1 KB, CRLF) streams cleanly: r0=0 -> 1.0, r0=72 -> 2.0",
          abs(call_ratio(e, 0) - 1.0) < 1e-5 and abs(call_ratio(e, 72) - 2.0) < 1e-4,
          (call_ratio(e, 0), call_ratio(e, 72)))

    # --- 5. Allami mode + switching Off <-> Allami <-> SCL with 0 extra f_open calls ---
    # the embedded table (allami_data.c = SCL/ALLAMI.BIN): Rast on C has E at 355 cents
    e.uc.mem_write(TUNE_ADDR, b"\x00" * 0x400)
    fatfs_calls["open"].clear()
    cfg[0x112] = 1
    cfg[0x89] = 23
    cfg[0x8a] = 3
    e.call("tune_poll", MEM)
    e.call("tune_disk_poll", MEM)
    e.call("tune_poll", MEM)
    r_e = call_ratio(e, 4)
    want_e = 2 ** (355 / 1200)
    check("Allami mode applies quarter-tone shift on E (355c)",
          abs(r_e - want_e) < 1e-4, (r_e, want_e))

    # --- 5c. PITCH 0f regression: a multisample zone rooted on D (62). Unit bug 2026-12-17: the correction was picked
    # by r0 % 12 (pitch class relative to the zone root), so quarter tones landed one key off. Played E (64): r0 = 2,
    # E's -45 c must apply (155 c in all), not D's 0 c (200 c).
    r_z = call_ratio(e, 2, 64)
    want_z = 2 ** (155 / 1200)
    check("multisample zone root D: E played -> E's correction (155c)", abs(r_z - want_z) < 1e-4, (r_z, want_z))
    r_z2 = call_ratio(e, 0, 64)       # zone root E (64), E played: r0 = 0, still E's -45 c
    check("multisample zone root E: E played -> -45c", abs(r_z2 - 2 ** (-45 / 1200)) < 1e-4, r_z2)
    r_bad = call_ratio(e, 4, -1)      # out-of-range note -> old r0 behaviour
    check("note out of range falls back to r0 % 12", abs(r_bad - want_e) < 1e-4, r_bad)

    # --- 5b. every scale / root of the shipped table: active with the right cents, or the row says n/a ---
    import math
    blob = open("SCL/ALLAMI.BIN", "rb").read()
    idx = struct.unpack("<106H", blob[8:220])
    bad, n_ok, n_na = [], 0, 0
    for sc in range(106):
        for rk in range(12):
            rec = None
            if idx[sc]:
                m = struct.unpack("<H", blob[idx[sc]:idx[sc] + 2])[0]
                if m >> rk & 1:
                    k = bin(m & ((1 << rk) - 1)).count("1")
                    rec = struct.unpack("<12h", blob[idx[sc] + 2 + 24 * k:idx[sc] + 26 + 24 * k])
            e.uc.mem_write(TUNE_ADDR, b"\x00" * 0x400)
            cfg[0x112], cfg[0x89], cfg[0x8a] = 1, sc, (rk + 3) % 12
            for _ in range(3):
                e.call("tune_poll", MEM)
                e.call("tune_disk_poll", MEM)
            e.call("tune_poll", MEM)
            active = e.uc.mem_read(TUNE_ADDR + ACTIVE_OFF, 1)[0]
            label = read_cstr(e, e.r32(TUNE_ADDR + DYN_NAMES_OFF + 4) & 0xFFFFFFFF)
            if rec is None:
                n_na += 1
                if active != 0 or label != "Allami n/a":
                    bad.append((sc, rk, "no table", active, label))
                continue
            n_ok += 1
            if not active or label != "Allami":
                bad.append((sc, rk, "table", active, label))
                continue
            for r0 in range(12):
                nk = r0 % 12
                want = 2 ** ((r0 * 100 + rec[nk] - (nk - rk) * 100) / 1200)
                got = call_ratio(e, r0)
                if abs(got / want - 1) > 2e-4:
                    bad.append((sc, rk, r0, got, want))
                    break
    check(f"Allami: {n_ok} scale/root pairs tuned from the table, {n_na} say n/a", not bad and n_ok == 557, (n_ok, bad[:4]))

    # Load SCL once, then switch Off <-> Allami <-> SCL repeatedly: 0 extra opens!
    cfg[0x112] = 2
    e.call("tune_poll", MEM)
    e.call("tune_disk_poll", MEM)
    e.call("tune_poll", MEM)
    opens_after_load = len(fatfs_calls["open"])
    for mode in (0, 1, 2, 0, 2, 1, 2):
        cfg[0x112] = mode
        e.call("tune_poll", MEM)
        e.call("tune_disk_poll", MEM)
    check("Switching Off <-> Allami <-> loaded SCL makes 0 extra f_open calls",
          len(fatfs_calls["open"]) == opens_after_load,
          (opens_after_load, len(fatfs_calls["open"])))

    # --- 6. Screen 8 File Browser (*.scl) flow: open, skip audition, Load queues to pcmStreamer, BACK clears ---
    APP = 0x24020088
    screens = []
    auditions = []
    stock_loads = []
    e.stub(0x0809EAEC, lambda: screens.append((e.arg(1), e.arg(2))))
    e.stub(0x080A1560, lambda: auditions.append(e.arg(1)))
    e.stub(0x080A0AC8, lambda: stock_loads.append(e.arg(1)))
    e.stub(0x08093ECC, lambda: cfg.__setitem__(e.arg(1), e.arg(2)))

    # Set up master_block() + b2_live() so Bank-1 stand-ins (tune_open_browser, tune_fb_audition, tune_fb_load) work
    e.uc.mem_map(0x38800000, 0x1000)
    e.uc.mem_map(0x58024000, 0x1000)
    e.w32(0x38800F70, MEM)
    e.w32(0x38800F74, MEM ^ 0x5052534D)
    e.stub(e.sym["b2_live"] & ~1, value=1)

    # 6a. Open browser: sets app+0xe990 = "*.scl", calls set_screen(app, 8, 1, 0)
    e.uc.mem_write(APP + 0x8CA4, bytes([8]))
    e.call("tune_open_browser", APP)
    filt = read_cstr(e, APP + 0xE990, 16)
    check("tune_open_browser sets filter '*.scl' and opens Screen 8 (mode 1)",
          filt == "*.scl" and screens[-1] == (8, 1), (filt, screens))

    # 6b. WAV audition is skipped while browsing *.scl
    e.call("tune_fb_audition", APP, 0x24070000, 1)
    check("tune_fb_audition skips WAV preview while browsing *.scl", len(auditions) == 0, auditions)

    # 6c. Load in File Browser copies path, queues req_scl to pcmStreamer, sets P_TUNING=2, returns to Tools (0x25)
    custom_path = "/SCL/custom_bp.scl"
    e.uc.mem_write(0x24070000, custom_path.encode("ascii") + b"\x00")
    files[custom_path] = ("Custom BP\n 13\n" + "".join(bp_lines)).encode("ascii")
    e.call("tune_fb_load", APP, 0x24070000, 0x24070100, 0)
    check("tune_fb_load intercepts Load (no stock WAV/MIDI load) and returns to Tools (0x25)",
          len(stock_loads) == 0 and screens[-1] == (0x25, 0) and cfg[0x112] == 2, (stock_loads, screens, cfg[0x112]))

    # pcmStreamer loads the chosen custom .scl file
    e.call("tune_poll", MEM)
    e.call("tune_disk_poll", MEM)
    e.call("tune_poll", MEM)
    check("pcmStreamer loads chosen /SCL/custom_bp.scl and plays 3/1 period",
          abs(call_ratio(e, 13) - 3.0) < 1e-3, call_ratio(e, 13))

    # 6d. When NOT browsing *.scl, WAV audition and Load pass straight through to stock
    e.call("tune_fb_audition", APP, 0x24070000, 1)
    e.call("tune_fb_load", APP, 0x24070000, 0x24070100, 0)
    check("When not browsing *.scl, audition and Load pass through to stock",
          len(auditions) == 1 and len(stock_loads) == 1, (auditions, stock_loads))

    # 6e. Leaving Screen 8 (e.g. BACK to Tools) auto-clears browsing flag on next tune_poll
    e.call("tune_open_browser", APP)
    e.uc.mem_write(APP + 0x8CA4, bytes([0x25]))  # back on Tools
    e.call("tune_poll", MEM)
    e.call("tune_fb_audition", APP, 0x24070000, 1)
    check("Leaving Screen 8 auto-clears browsing flag (audition resumes for WAVs)",
          len(auditions) == 2, auditions)

    # --- 7. Stack frame check via objdump: no 2 KB stack array ---
    for fn in ("tune_poll", "tune_disk_poll", "load_scl"):
        dis = subprocess.run(["arm-none-eabi-objdump", "-d", ELF, f"--disassemble={fn}"],
                             capture_output=True, text=True, check=True).stdout
        subs = [int(m.group(1)) for m in re.finditer(r"sub(?:\.w)?\s+sp,\s*(?:sp,\s*)?#(\d+)", dis)]
        max_sub = max(subs) if subs else 0
        check(f"{fn} stack frame < 512 B (got {max_sub} B)", max_sub < 512, max_sub)

    print(f"\n{fails} failure(s)")
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
