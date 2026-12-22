"""Bank 2 not live: the piano roll opens, ticks and takes messages with no strip (GEN 1d moved ps_tick's body to bank 2).

Reuses test_pianostrip.py's rig (the roll view built on the emulator), then makes b2_live() answer 0 and gives the
page an SDRAM block, as a unit whose bank 2 failed its check has. Expected: nothing builds, the roll keeps stock's
320 x 182, our message and notification hooks pass through to stock, and nothing faults.
"""
import contextlib
import io
import struct
import sys

src = open("test_pianostrip.py", encoding="utf-8").read()
g = {"__name__": "nob2"}
with contextlib.redirect_stdout(io.StringIO()):
    exec(compile(src[:src.index('check("before the block')], "test_pianostrip.py", "exec"), g)
e, V, R, MSG_A, STRIP, SDRAM, KEY = g["e"], g["V"], g["R"], g["MSG"], g["STRIP"], g["SDRAM"], g["KEY"]
tick, msg, rect = g["tick"], g["msg"], g["rect"]
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


e.stub(e.sym["b2_live"] & ~1, value=0)                 # bank 2 not live
e.w32(0x38800F70, SDRAM)                               # the block exists (bank 1 allocates it at boot, live or not)
e.w32(0x38800F74, SDRAM ^ KEY)
e.w32(STRIP, 0)
for _ in range(3):
    tick()
check("ticks without bank 2: no strip built", e.r32(STRIP) != 0x50535432)
check("the roll keeps stock's 320 x 182", rect(R) == (0, 0, 320, 182), rect(R))
try:
    msg(2, 0x27, 1000)                                 # EDIT: GEN is bank 2's, so stock's menu path
    msg(1, 0x7E2, 1100)                                # a strip button's id: nothing there, nothing happens
    ok = True
except Exception as ex:                                # an emulator fault
    ok = False
    print(ex)
check("messages (EDIT, a strip id) run to the end without a fault", ok)
check("still no strip", e.r32(STRIP) != 0x50535432)
print(f"\n{fails} failed")
sys.exit(1 if fails else 0)
