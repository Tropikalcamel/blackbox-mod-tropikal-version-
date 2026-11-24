"""Sequencer mod stage 0b, Ratio N:D (src/seqmod.c), under Unicorn.

Real code runs for: seqmod_step_ticks on the patched image, and the patched player call sites (checked to branch to
it). Stubbed: stock's step-length function FUN_0805cac0 (returns a set number of ticks).
NOT run: the sequence player, so that the whole sequence really plays at the new rate is a hardware check (stock's
own behaviour on a Step Len change, checked on the unit: 1/16 -> 1/8 plays at half speed).
"""
import struct
import sys

from emu import Emu
sys.path.insert(0, "patches")
from thumb import bl

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
e = Emu(IMG, "out/cave.elf")
e.uc.mem_map(0x38800000, 0x1000)
e.uc.mem_map(0xC0000000, 0x100000)
e.uc.mem_map(0x58024000, 0x1000)
e.uc.mem_map(0x58020000, 0x1000)
BLOCK = 0xC0000000
e.w32(0x38800F70, BLOCK)                       # master.c's block pointer and its check word
e.w32(0x38800F74, BLOCK ^ 0x5052534D)
e.uc.mem_write(BLOCK + 0x56800 + 0x3E110, bytes(0x1000))
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


base = {"ticks": 240}
e.stub(0x0805CAC0, lambda: e.uc.mem_write(e.arg(0), struct.pack("<q", base["ticks"])))
OUT, SEQ_A, SEQ_B = 0x24070000, 0x24060000, 0x24061000


def ticks(seq, b):
    base["ticks"] = b
    e.call(e.sym["seqmod_step_ticks"], OUT, seq)
    return struct.unpack("<q", bytes(e.uc.mem_read(OUT, 8)))[0]


def set_ratio(seq, n, d):
    e.call(e.sym["seqmod_set_ratio"], seq, n, d)
    return e.uc.reg_read(__import__("unicorn").arm_const.UC_ARM_REG_R0)


def snap(seq, c):
    e.call(e.sym["seqmod_snap_count"], seq, c)
    return e.uc.reg_read(__import__("unicorn").arm_const.UC_ARM_REG_R0)


img = open(IMG, "rb").read()
for at in (0x0805D464, 0x0805D95E, 0x0805E02A, 0x0805E3BE, 0x0805E51A):
    o = at - 0x08040000
    check(f"player call {at:#x} goes to seqmod_step_ticks", img[o:o + 4] == bl(at, e.sym["seqmod_step_ticks"]))

check("no ratio: stock's ticks (1/16 = 240)", ticks(SEQ_A, 240) == 240)
check("set 5:3", set_ratio(SEQ_A, 5, 3) == 1)
check("5:3 on 1/16 = 144 ticks (5 steps in 3 sixteenths)", ticks(SEQ_A, 240) == 144, ticks(SEQ_A, 240))
check("5:3 only on that sequence", ticks(SEQ_B, 240) == 240)
check("5:4 on 1/4 = 768", set_ratio(SEQ_B, 5, 4) and ticks(SEQ_B, 960) == 768, ticks(SEQ_B, 960))
check("7:4 on 1/16 = 137 (137.14 rounded)", set_ratio(SEQ_A, 7, 4) and ticks(SEQ_A, 240) == 137, ticks(SEQ_A, 240))
check("3:2 on 8 bars (30720) stays in range", set_ratio(SEQ_A, 3, 2) and ticks(SEQ_A, 30720) == 20480)
check("1:1 frees the slot: stock again", set_ratio(SEQ_A, 4, 4) and ticks(SEQ_A, 240) == 240)
check("out-of-range ratio refused", set_ratio(SEQ_A, 0, 3) == 0 and set_ratio(SEQ_A, 17, 3) == 0)
check("Step Count 13 under 5:4 snaps to 10", snap(SEQ_B, 13) == 10, snap(SEQ_B, 13))
check("Step Count 3 under 5:4 snaps up to 5", snap(SEQ_B, 3) == 5)
check("Step Count 300 under 5:4 caps at 255", snap(SEQ_B, 300) == 255, snap(SEQ_B, 300))
check("Step Count without a ratio is untouched", snap(SEQ_A, 13) == 13)

# no SDRAM block (the boot hook did not run): stock
e.w32(0x38800F74, 0)
check("no block: stock's ticks, ratio ignored", ticks(SEQ_B, 960) == 960)
check("no block: set refused", set_ratio(SEQ_B, 5, 4) == 0)

print(f"\n{fails} failure(s)")
sys.exit(1 if fails else 0)
