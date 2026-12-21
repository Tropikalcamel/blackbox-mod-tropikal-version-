#!/usr/bin/env python3
"""Regression (3.3 pitch 0c, 2026-12-17): tune_poll runs on the GUI task every frame FROM BOOT. 0c made it call stock's
param dispatcher FUN_08099504 every frame; on the unit bank 2 then failed at boot ("!+2" on Tools: the loader rewrote
bank 2 twice and gave up) and a touch put the unit into a restart loop. test_tune2.py could not see it: it replaced
stock's functions with stand-ins.

Here NOTHING of stock's is stubbed except the card (FatFs): tune_poll / tune_disk_poll run against the real stock
image, app memory as at boot (all zero: no project, empty stores), then with the Keys store filled. Any read or write
of unmapped memory, or a run that never returns, fails. It does not prove the unit's exact fault (no crash address was
read from the unit); it proves the per-frame path is safe in the boot state.
"""
import struct
import sys

from unicorn import UcError
from unicorn.arm_const import UC_ARM_REG_PC, UC_ARM_REG_R0

from emu import Emu

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
ELF = "out/cave.elf"
MEM = 0xC0000000
APP = 0x24020088
GLOBAL_STORE = APP + 0x8C90
KEYS_STORE = APP + 0x3038
FATFS = (0x08086534, 0x08086866, 0x08086D96, 0x08086D76)
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  [{detail}]"))
    fails += 0 if ok else 1


def store(addr, entries, at):
    """a stock settings store: entries pointer + 4, count + 0xa, capacity + 0xc; entries {u16 id, u16 0, i32 value}"""
    e.w32(addr + 4, at)
    e.uc.mem_write(addr + 0xA, struct.pack("<HH", len(entries), 64))
    for i, (pid, v) in enumerate(entries):
        e.uc.mem_write(at + 8 * i, struct.pack("<HHi", pid, 0, v))


def frames(label, n=60):
    try:
        for _ in range(n):
            e.call("tune_poll", MEM, count=500_000)
            e.call("tune_disk_poll", MEM, count=500_000)
        check(f"{label}: {n} frames of tune_poll + tune_disk_poll against real stock code, no fault", True)
    except UcError as err:
        check(f"{label}: no fault", False, f"{err} at pc {e.uc.reg_read(UC_ARM_REG_PC):#010x}")


e = Emu(IMG, ELF)
e.uc.mem_map(MEM, 0x100000)
for f in FATFS:                                   # no card in the emulator: every open fails
    e.stub(f, value=4)

# 1. boot: app memory all zero, no project, every store empty, Tuning row never set
frames("boot state, all stores empty")

# 2. Tuning = Allami, Keys store still empty (the project not loaded yet)
store(GLOBAL_STORE, [(0x112, 1)], 0x24070000)
frames("Allami on, Keys store empty")

# 3. a project loaded: Keys scale Rast (23), root C (index 3)
store(KEYS_STORE, [(0x89, 23), (0x8A, 3)], 0x24070400)
frames("Allami on, Keys store filled")
active = e.uc.mem_read(MEM + 0x56800 + 0x48110 + 4 + 212 + 24 + 144 + 12, 1)[0]
check("...and Allami is active for Rast on C (the table is in bank 2)", active == 1, active)

print(f"\n{fails} failure(s)")
sys.exit(1 if fails else 0)
