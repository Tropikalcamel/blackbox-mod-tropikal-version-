"""Stage 0c.2 proof (src/seqproof.c, seqproof_thunk) under Unicorn. SEQPROOF=1 image.

Stubbed: the permanent allocator, the sequence constructor and init, the earlier node's connect (all recorded).
NOT run: the real graph builder around the hook, the engine processing the follower, MIDI out (a unit check).
"""
import struct
import sys

from unicorn.arm_const import UC_ARM_REG_PC, UC_ARM_REG_R3, UC_ARM_REG_R5, UC_ARM_REG_R7, UC_ARM_REG_R9, \
    UC_ARM_REG_R10, UC_ARM_REG_SP

sys.path.insert(0, "patches")
from emu import STACK, Emu
from thumb import bw

import os

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+seqproof+fx2+munchi+master+fault+cave/BLACKBOX.bin"
if not os.path.exists(IMG) or "seqproof_thunk" not in open("out/cave.map").read():
    print("SKIP: needs a SEQPROOF=1 build patched with `seqproof`")
    sys.exit(0)
e = Emu(IMG, "out/cave.elf")
fails = 0
COUNTER, LIST, TABLE, VT, INIT = 0x24040000, 0x24041000, 0x24042000, 0x24050000, 0x24051111
SEQ16, OTHER, NEW = 0x24060000, 0x24062000, 0x24070000
log = []
e.stub(0x0804436C, lambda: (log.append(("alloc", e.arg(0))), e.ret(NEW)))
e.stub(0x0805C518, lambda: log.append(("ctor", e.arg(0))))
e.stub(0x0805C674, lambda: log.append(("init", e.arg(0), e.arg(1))))
CONNECT = 0x24052001
e.uc.mem_write(CONNECT - 1, b"\x70\x47")                     # bx lr (the hook below records first)
e.stub(CONNECT - 1, lambda: log.append(("connect", e.arg(0), e.arg(1))))


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


def setup():
    log.clear()
    for a in (COUNTER, LIST, TABLE, SEQ16, OTHER, NEW):
        e.uc.mem_write(a, bytes(0x1000 if a != TABLE else 0x14000))
    e.uc.mem_write(VT, bytes(0x40))
    e.w32(VT + 0x18, CONNECT)
    e.w32(SEQ16, VT)
    e.w32(NEW, VT)
    e.w32(LIST + 0xC08, OTHER)                                 # OTHER -> SEQ16
    e.w32(OTHER + 0x10, SEQ16)
    e.w32(LIST + 0xC0C, SEQ16)
    e.w32(COUNTER + 0x8D0, 33)
    e.w32(COUNTER + 0x7CC, 77)


def run_thunk():
    sp = STACK - 0x200
    e.w32(sp, INIT)
    for reg, v in ((UC_ARM_REG_SP, sp), (UC_ARM_REG_R3, COUNTER), (UC_ARM_REG_R10, LIST), (UC_ARM_REG_R9, TABLE),
                   (UC_ARM_REG_R7, SEQ16)):
        e.uc.reg_write(reg, v)
    e.uc.emu_start(e.sym["seqproof_thunk"] | 1, 0x080529F0, count=200_000)
    return sp


check("builder @0x080529ec branches to seqproof_thunk", bytes(e.uc.mem_read(0x080529EC, 4)) == bw(0x080529EC, e.sym["seqproof_thunk"]))
setup()
sp = run_thunk()
check("first build: a 0xcb8 node from the permanent pool, constructed, inited with the builder's [sp] object",
      log[:3] == [("alloc", 0xCB8), ("ctor", NEW), ("init", NEW, INIT)], log)
check("... linked after the tail, which it becomes", e.r32(SEQ16 + 0x10) == NEW and e.r32(LIST + 0xC0C) == NEW)
check("... its own key, alive, Seq 1's cell key, MIDI on, pad off",
      e.r32(NEW + 0x14) == 0x7F5E0001 and e.r8(NEW + 5) == 1 and e.r32(NEW + 0x18) == 0x10000
      and e.r8(NEW + 0x44) == 1 and e.r8(NEW + 0x69) == 15 and e.r8(NEW + 0x59) == 0)
check("... in the router at entry 33, count 34", e.r32(TABLE + (0x49F4 + 33) * 4) == NEW and e.r32(COUNTER + 0x8D0) == 34)
check("... Seq 16 connected to it", ("connect", SEQ16, NEW) in log, log)
check("thunk: on at 0x080529f0, the chain goes on from the follower (r7), r5 = the key counter, r3 and sp kept",
      e.uc.reg_read(UC_ARM_REG_PC) == 0x080529F0 and e.uc.reg_read(UC_ARM_REG_R7) == NEW
      and e.uc.reg_read(UC_ARM_REG_R5) == 77 and e.uc.reg_read(UC_ARM_REG_R3) == COUNTER
      and e.uc.reg_read(UC_ARM_REG_SP) == sp)
check("stock's key counter untouched", e.r32(COUNTER + 0x7CC) == 77)
log.clear()
e.w32(NEW + 5, 0)
e.w32(COUNTER + 0x8D0, 20)
run_thunk()
check("a rebuild: the same node found by its key, no new allocation", not any(x[0] in ("alloc", "ctor") for x in log)
      and ("init", NEW, INIT) in log and e.r8(NEW + 5) == 1, log)
check("... routed and connected again", e.r32(TABLE + (0x49F4 + 20) * 4) == NEW and ("connect", SEQ16, NEW) in log)
setup()
e.w32(COUNTER + 0x8D0, 0x3F)
run_thunk()
check("router full: no entry added (no overrun)", e.r32(COUNTER + 0x8D0) == 0x3F)
# the per-block hold
e.w32(NEW + 0x14, 0x7F5E0001)
e.uc.mem_write(NEW + 0x44, b"\x00")
e.uc.mem_write(NEW + 0x59, b"\x01")
e.uc.mem_write(NEW + 0x69, b"\xff")
e.call("seqproof_hold", NEW)
check("hold: the follower back to MIDI on, channel 16, pad off",
      e.r8(NEW + 0x44) == 1 and e.r8(NEW + 0x69) == 15 and e.r8(NEW + 0x59) == 0)
e.uc.mem_write(SEQ16 + 0x44, b"\x00")
e.uc.mem_write(SEQ16 + 0x59, b"\x01")
e.call("seqproof_hold", SEQ16)
check("hold: any other sequence untouched", e.r8(SEQ16 + 0x44) == 0 and e.r8(SEQ16 + 0x59) == 1)

print(f"\n{fails} failure(s)")
sys.exit(1 if fails else 0)
