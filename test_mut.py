"""MUT, a note's alternative pitch and its chance (src/mut.h, src/mut.c, seqmod.c, seqmod_thunk.S), under Unicorn.

Real code runs for: the patch site, seqmod_mut_thunk entered as the note player's frame hands it (bl @0x0805d2a4),
seqmod_mut_pitch, mut_pitch (bank 2), and seqmod_ratchet_load with both attributes.
Stubbed: stock's rand() 0x080c89d4 (a set value), the scale snap 0x0806e960 (recorded), b2_live (live or not), the
attribute find / parse (as test_seqmod.py).
NOT run here: stock's note player around the hook (the frame layout, event copy at sp + 0x30, is read from disassembly
at 0x0805d26c .. 0x0805d2a8), the save (savexml.c writes "mut" next to "ratchet": test_savexml.py's file compare).
"""
import struct
import sys

from unicorn.arm_const import UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, \
    UC_ARM_REG_SP, UC_ARM_REG_LR

from emu import STACK, Emu
sys.path.insert(0, "patches")
from thumb import bl

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
e = Emu(IMG, "out/cave.elf")
img = open(IMG, "rb").read()
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


def pack(off, ch):
    return (ch & 0x7F) | (off & 0x7F) << 7


check("the scale snap @0x0805d2a4 calls seqmod_mut_thunk",
      img[0x0805D2A4 - 0x08040000:0x0805D2A8 - 0x08040000] == bl(0x0805D2A4, e.sym["seqmod_mut_thunk"]))
check("mut_pitch is in bank 2, the thunk and seqmod_mut_pitch in the cave",
      e.sym["mut_pitch"] >= 0x08100000 and e.sym["seqmod_mut_thunk"] < 0x08100000
      and e.sym["seqmod_mut_pitch"] < 0x08100000)

roll = {"v": 0}
e.stub(0x080C89D4, lambda: e.ret(roll["v"]))
live = {"v": 1}
e.stub(e.sym["b2_live"], lambda: e.ret(live["v"]))
e.stub(e.sym["master_block"], lambda: e.ret(0))          # no block: MUT alone, no GEN tuning mark (that is in test_gen_tune.py)


def mp(m, pitch, r):
    roll["v"] = r
    e.call("mut_pitch", m, pitch)
    return e.uc.reg_read(UC_ARM_REG_R0)


m40 = pack(3, 40)
check("chance 40: a roll of 39 (39 % 100 < 40) plays +3", mp(m40, 60, 39) == 63)
check("... a roll of 40 plays the note's own", mp(m40, 60, 40) == 60)
check("... the roll is taken % 100: 139 -> 39 -> +3, 1040 -> 40 -> own", (mp(m40, 60, 139), mp(m40, 60, 1040)) == (63, 60))
check("chance 100: always; chance 1: only a roll of 0", (mp(pack(-5, 100), 60, 99), mp(pack(7, 1), 60, 0), mp(pack(7, 1), 60, 1)) == (55, 67, 60))
check("negative offsets: -12 and -64 (the field's low end)", (mp(pack(-12, 100), 60, 0), mp(pack(-64, 100), 70, 0)) == (48, 6))
check("clamped to 0 .. 127", (mp(pack(-24, 100), 10, 0), mp(pack(24, 100), 120, 0)) == (0, 127))
check("off: chance 0, offset 0, chance over 100, spare bits set: the note's own",
      [mp(m, 60, 0) for m in (pack(5, 0), pack(0, 50), pack(5, 101), pack(5, 50) | 0x4000)] == [60] * 4)

# the thunk, as the player calls it: sp = the player's frame (the event copy at + 0x30), r0 = scale, r1 = pitch
snap = []
e.stub(0x0806E960, lambda: (snap.append((e.arg(0), e.arg(1), e.arg(2), e.arg(3))), e.ret(0x1234)))
SP = STACK - 0x400


def thunk(m, pitch, r, b2=1):
    roll["v"], live["v"] = r, b2
    e.uc.mem_write(SP, bytes(0x4C))
    e.uc.mem_write(SP + 0x30, struct.pack("<BBHIIIHHHH", 1, 0, 0x100, 0, 960, 7, pitch, 100, 0, m))
    snap.clear()
    for reg, v in ((UC_ARM_REG_R0, 0x24066344), (UC_ARM_REG_R1, pitch + 2), (UC_ARM_REG_R2, 0x22),
                   (UC_ARM_REG_R3, 0x33), (UC_ARM_REG_SP, SP), (UC_ARM_REG_LR, 0x0805D2A9)):
        e.uc.reg_write(reg, v)
    e.uc.emu_start(e.sym["seqmod_mut_thunk"] | 1, 0x0805D2A8, count=5_000_000)
    return (snap[0] if snap else None, e.uc.reg_read(UC_ARM_REG_PC), e.uc.reg_read(UC_ARM_REG_SP),
            e.uc.reg_read(UC_ARM_REG_R0))


got = thunk(m40, 60, 10)
check("thunk: the snap gets the scale, the pitch + modulation + 3, r2 / r3 as they came",
      got[0] == (0x24066344, 65, 0x22, 0x33), got)
check("... and returns to the player with sp as it was and the snap's answer in r0",
      got[1:] == (0x0805D2A8, SP, 0x1234), [hex(x) for x in got[1:]])
check("thunk, roll missed: the pitch + modulation as it came", thunk(m40, 60, 50)[0][1] == 62)
check("thunk, no MUT on the note: as it came (bank 2 not asked)", thunk(0, 60, 0)[0][1] == 62)
check("thunk, bank 2 not live: as it came", thunk(m40, 60, 0, b2=0)[0][1] == 62)

# the loader: "ratchet" and "mut" (find / parse stubbed: attribute ids by name)
EV = 0x24074000
attrs = {}
e.stub(0x0804A4C4, lambda: e.ret(0x700 + list(attrs).index(e.cstr(e.arg(1))) if e.cstr(e.arg(1)) in attrs else 0))
e.stub(0x0804A03C, lambda: (e.w32(e.arg(1), list(attrs.values())[e.arg(0) - 0x700]), e.ret(0)))


def load(typ, **a):
    attrs.clear()
    attrs.update(a)
    e.uc.mem_write(EV, bytes([typ]) + bytes(0x17))
    e.call(e.sym["seqmod_ratchet_load"], EV, 0x1234)
    return struct.unpack("<HH", bytes(e.uc.mem_read(EV + 0x14, 4)))


check("load: mut on a note -> +0x16", load(1, mut=m40) == (0, m40))
check("load: ratchet and mut together", load(1, ratchet=4, mut=pack(-7, 100)) == (4, pack(-7, 100)))
check("load: bad mut values are dropped (chance 0 / 101, offset 0, spare bits, negative)",
      [load(1, mut=v)[1] for v in (pack(3, 0), pack(3, 101), pack(0, 50), m40 | 0x4000, -1)] == [0] * 5)
check("load: not a note -> untouched", load(2, mut=m40) == (0, 0))

print(f"\n{fails} failure(s)")
sys.exit(1 if fails else 0)
