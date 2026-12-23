"""Regression tests for Env 2 (polyphonic ADSR + Loop + BPM Sync, smart 64/112 cell sizing, ENV2 source)."""
import os
import struct
import sys

from emu import Emu

ROOT = os.path.dirname(os.path.abspath(__file__))
IMG = os.path.join(
    ROOT,
    "out",
    "solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave",
    "BLACKBOX.bin",
)
ELF = os.path.join(ROOT, "out", "cave.elf")

fails = 0


def check(name, cond, detail=""):
    global fails
    if cond:
        print(f"PASS {name}")
    else:
        fails += 1
        print(f"FAIL {name}  {detail}")


e = Emu(IMG, ELF)

# 1. Source list: ENV2 replaces EXP2 at index 13 (code 2)
names_addr = e.sym["duck_source_names"]
codes_addr = e.sym["duck_source_codes"]
n13_ptr = e.r32(names_addr + 13 * 4)
n13 = e.uc.mem_read(n13_ptr, 8).split(b"\x00")[0].decode("ascii")
c13 = struct.unpack("<H", e.uc.mem_read(codes_addr + 13 * 2, 2))[0]
check("Source list index 13 is ENV2 (code 2)", n13 == "ENV2" and c13 == 2, f"got {n13!r} code {c13}")

# 2. Smart cell store sizing: pad cells -> 112, seq/sub cells -> 64
alloc_calls = []


def stub_alloc():
    alloc_calls.append((e.uc.reg_read(66), e.uc.reg_read(67)))  # (r0=store, r1=cap)


e.stub(0x08093E6A, stub_alloc)
e.call("env2_cell_alloc", 0x24020088 + 0x1840, 64)  # Pad 1
e.call("env2_cell_alloc", 0x24020088 + 0x2000, 64)  # Seq cell
check("env2_cell_alloc: pad -> 112, seq -> 64",
      len(alloc_calls) == 2 and alloc_calls[0][1] == 112 and alloc_calls[1][1] == 64,
      alloc_calls)

# 3. Synced note names in Bank 2
def read_cstr(addr):
    return e.uc.mem_read(addr, 16).split(b"\x00")[0].decode("ascii")


e.call("env2_sync_name_b2", 0)
s0 = read_cstr(e.uc.reg_read(66))
e.call("env2_sync_name_b2", 333)   # idx 7 = 1/16
s7 = read_cstr(e.uc.reg_read(66))
e.call("env2_sync_name_b2", 619)   # idx 13 = 1/4
s13 = read_cstr(e.uc.reg_read(66))
e.call("env2_sync_name_b2", 1000)  # idx 21 = 8 bars
s21 = read_cstr(e.uc.reg_read(66))
check("env2_sync_name_b2 clockwise 0 .. 8 bars",
      s0 == "0" and s7 == "1/16" and s13 == "1/4" and s21 == "8 bars",
      (s0, s7, s13, s21))

# 4. DSP test: Attack -> Decay -> Sustain -> Release + Loop + Sync
STATE = 0x24070000
e.uc.mem_write(STATE, bytes(0x4000))
# magic, bpm=120.0, last_clock=0, pool=0, engine=0
e.uc.mem_write(STATE, struct.pack("<IfIII", 0x32564E45, 120.0, 0, 0, 0))
# Stub fw_setting so refresh_pad_cfg inside env2_voice_start_b2 reads controlled values
dsp_cfg = {0x164: 0, 0x165: 400, 0x167: 250, 0x168: 400, 0x169: 0, 0x16A: 1, 0x8B: 0}
def stub_setting():
    p = e.uc.reg_read(67)
    e.uc.reg_write(66, dsp_cfg.get(p, 0))
e.stub(0x08093E9C, stub_setting)
# Start voice (pad 0, voice 0)
e.call("env2_voice_start_b2", STATE, 0, 0)
v0_off = STATE + 28 + 16 * 12  # header(28) + 16*env2_cfg(12)
# Read voice 0: _hdr(4), level(f), phase(f), start_lvl(f), stage(B), gate(B)
def read_v0():
    return struct.unpack("<IfffBB", e.uc.mem_read(v0_off, 18))


# With sync=1, attack=0 -> "0" (instant), so stage starts at ENV2_DEC (2), level=1.0
_, lvl, _, _, st, gt = read_v0()
check("Sync A=0 starts instant at peak 1.0 in Decay (stage 2, gate 1)", st == 2 and gt == 1 and abs(lvl - 1.0) < 1e-5, (st, gt, lvl))

# Switch to sync=0, atk=0 (instant), dec=500, sus=250, rel=200, loop=1
dsp_cfg.update({0x164: 0, 0x165: 500, 0x167: 250, 0x168: 200, 0x169: 1, 0x16A: 0})
e.call("env2_voice_start_b2", STATE, 0, 0)
_, lvl, _, _, st, gt = read_v0()
check("Unsynced A=0 starts at peak 1.0 in Decay (stage 2)", st == 2 and abs(lvl - 1.0) < 1e-5, (st, lvl))

# Advance past decay (0.5^3 * 480000 = 60000 samples) -> with Loop=1, wraps back to Attack (stage 1)
e.call("env2_voice_tick_b2", STATE, 0, 0, 61000)
_, lvl, _, _, st, gt = read_v0()
check("Loop mode wraps Decay -> Attack while gate held", st == 1 and gt == 1, (st, gt, lvl))

# Release -> enters stage 4, gate 0, then decays to IDLE (0)
e.call("env2_voice_release_b2", STATE, 0, 0)
_, lvl, _, _, st, gt = read_v0()
check("Release enters stage 4 with gate 0", st == 4 and gt == 0, (st, gt))
e.call("env2_voice_tick_b2", STATE, 0, 0, 10000)
_, lvl, _, _, st, gt = read_v0()
check("Release reaches IDLE (stage 0, level 0.0)", st == 0 and lvl == 0.0, (st, lvl))

# 5. PadView UI regression test: P_MODE=0x8b (0=Sample -> eligible, 1=Clip -> ineligible) + '...' click
VIEW = 0xC0100000
e.uc.mem_map(VIEW, 0x12000)   # the whole view: the sixth tab button is at + 0x10818
e.uc.mem_write(VIEW, bytes(0x12000))
# Stub UI calls so env2_ui_tick_b2 / env2_ui_msg_b2 run cleanly in isolation
for addr in (0x080A3D34, 0x080AEC44, 0x080AEC90, 0x080A3758, 0x080AE586, 0x080A3DEC, 0x080C3B98, 0x080A3E00, 0x080A93FC, 0x080A8678, 0x080AED14, 0x08093ECC, 0x080B892C):
    e.stub(addr, lambda: None)

# Pad 1 (ref=0x0000), Page 0, Sample (mode=0) -> ui_eligible == 1
dsp_cfg[0x8B] = 0
e.uc.mem_write(VIEW + 0xD814, struct.pack("<H", 0x0000))
e.uc.mem_write(VIEW + 0xF6CC, struct.pack("<i", 0))
e.uc.mem_write(STATE + 20, bytes(8))  # reset scan..ui_eligible
e.call("env2_ui_tick_b2", STATE, VIEW)
ui_built, ui_open, ui_env2, ui_pad, ui_elig = e.uc.mem_read(STATE + 21, 5)
check("PadView Sample Page 0 -> ui_eligible == 1, ui_built == 1", ui_elig == 1 and ui_built == 1, (ui_elig, ui_built))

# Click '...' (msg[0]=2, msg[6]=0x7f0) -> ui_open toggles to 1
MSG = 0x2407F000
e.uc.mem_write(MSG, struct.pack("<8H", 2, 0, 0, 0, 0, 0, 0x7F0, 0))
e.call("env2_ui_msg_b2", STATE, VIEW, MSG)
ui_open = e.uc.mem_read(STATE + 22, 1)[0]
check("Click '...' toggles ui_open == 1", ui_open == 1, ui_open)

# Click 'Env 2' (msg[6]=0x7f3) -> ui_env2 == 1
e.uc.mem_write(MSG, struct.pack("<8H", 2, 0, 0, 0, 0, 0, 0x7F3, 0))
e.call("env2_ui_msg_b2", STATE, VIEW, MSG)
ui_env2 = e.uc.mem_read(STATE + 23, 1)[0]
check("Click 'Env 2' sets ui_env2 == 1", ui_env2 == 1, ui_env2)

# MSG_EDIT (0x6e) for Env 1 Attack (0x3c) while Env 2 active -> remapped to P_ENV2_ATK (0x164)
e.uc.mem_write(MSG, struct.pack("<6I", 0x6E, 0x080CFBA4, 0, 0x3C, 420, 0))
e.call("env2_ui_msg_b2", STATE, VIEW, MSG)
remapped = struct.unpack("<6I", e.uc.mem_read(MSG, 24))[3]
check("MSG_EDIT 0x6e remaps Env 1 (0x3c) -> Env 2 (0x164) when Env 2 active", remapped == 0x164, hex(remapped))

# Switch pad to Clip (mode=1) -> ui_eligible == 0, ui_open == 0
dsp_cfg[0x8B] = 1
e.call("env2_ui_tick_b2", STATE, VIEW)
ui_open, ui_env2, _, ui_elig = e.uc.mem_read(STATE + 22, 4)
check("Clip pad (P_MODE=1) hides strip (ui_eligible == 0, ui_open == 0)", ui_elig == 0 and ui_open == 0, (ui_elig, ui_open))

# 6. Regression test (SONG 0l1): fw_mod_find(cell, dst, slot, out_ptr) arg order + MAC1 -> Env 2 Decay modulation
ENG = 0xC0200000
e.uc.mem_map(ENG, 0x10000)
e.uc.mem_write(ENG + 0xD71C, struct.pack("<f", 0.5))  # MAC1 = 0.5
e.uc.mem_write(STATE + 16, struct.pack("<I", ENG))
APP_PAD0 = 0x24020088 + 0x1840
e.uc.mem_write(APP_PAD0 + 0x10, struct.pack("<I", 1))  # non-zero mod array marker
mod_find_args = []
def stub_mod_find():
    cell, dst, slot, out_ptr = e.uc.reg_read(66), e.uc.reg_read(67), e.uc.reg_read(68), e.uc.reg_read(69)
    mod_find_args.append((dst, slot, out_ptr))
    if dst == 0x165 and slot == 0:  # P_ENV2_DEC, slot 0: MAC1 (0x13) at +400
        e.uc.mem_write(out_ptr, struct.pack("<iHHhh", 400, 0x13, 0x165, 0, 0))
        e.uc.reg_write(66, 1)
    else:
        e.uc.reg_write(66, 0)
e.stub(0x08094A56, stub_mod_find)
dsp_cfg[0x165] = 300  # base Decay = 300
e.call("env2_voice_start_b2", STATE, 0, 0)
dec_mod = struct.unpack("<H", e.uc.mem_read(STATE + 28 + 2, 2))[0]
bad_args = [a for a in mod_find_args if a[1] > 2 or a[2] < 0x20000000]
check("fw_mod_find arg order (r2=slot 0..2, r3=out_ptr) & MAC1 modulates Decay (300 + 400*0.5 = 500)",
      len(bad_args) == 0 and dec_mod == 500, (bad_args, dec_mod))

# 7. Regression test (SONG 0n1): env2_pages_b2 on Page 2 (LFO) and Page 3 (FX) with REAL fw_list_clear / fw_list_add
LIST_BUF = 0x2407A000
e.uc.mem_write(LIST_BUF, bytes(0x400))
MEM_BASE = 0xC0300000
e.uc.mem_map(MEM_BASE, 0xB0000)
dsp_cfg[0x8B] = 0      # Sample pad
dsp_cfg[0x1B6] = 1     # Insert = Phaser
e.call("env2_pages_b2", MEM_BASE, APP_PAD0, LIST_BUF, 2)
n_p2 = struct.unpack("<I", e.uc.mem_read(LIST_BUF, 4))[0]
ids_p2 = [struct.unpack("<H", e.uc.mem_read(LIST_BUF + 4 + i * 12, 2))[0] for i in range(n_p2)]
check("env2_pages_b2 Page 2 (LFO, Beat=0) -> 8 entries with free Rate 0x9",
      n_p2 == 8 and ids_p2 == [0x8, 0x9, 0xB, 0x8, 0x1A9, 0x1AA, 0x1AB, 0x1AC], (n_p2, [hex(x) for x in ids_p2]))
dsp_cfg[0xC] = 1       # Beat = On
e.call("env2_pages_b2", MEM_BASE, APP_PAD0, LIST_BUF, 2)
ids_p2b = [struct.unpack("<H", e.uc.mem_read(LIST_BUF + 4 + i * 12, 2))[0] for i in range(8)]
check("env2_pages_b2 Page 2 (LFO, Beat=1) -> switches Rate to synced 0xa",
      ids_p2b[1] == 0xA, [hex(x) for x in ids_p2b])
e.call("env2_pages_b2", MEM_BASE, APP_PAD0, LIST_BUF, 3)
n_p3 = struct.unpack("<I", e.uc.mem_read(LIST_BUF, 4))[0]
ids_p3 = [struct.unpack("<H", e.uc.mem_read(LIST_BUF + 4 + i * 12, 2))[0] for i in range(n_p3)]
check("env2_pages_b2 Page 3 (FX, Phaser) calls real fw_list_clear/add -> 8 entries",
      n_p3 == 8 and ids_p3 == [0x1B6, 0x1B7, 0x1B9, 0x1BA, 0x1BB, 0x1BC, 0x1BD, 0x1BE], (n_p3, [hex(x) for x in ids_p3]))

print(f"\n{fails} failure(s)")
sys.exit(1 if fails else 0)
