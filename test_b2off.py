"""SEQ 0c.5: chop.c and the screen half of clipsel.c are in bank 2. Their bank-1 stand-ins (chopmode.c, clipsel.c) on a
unit whose bank 2 does not match (b2_live() says no): each must do what the stock call it replaced does, and call
nothing in bank 2.

Real firmware runs for: b2_live (the verdict is forced to "not this image's"). Stubbed and recorded: the stock calls the
stand-ins fall back to. NOT run: the same on the unit (an install with BLACKBOX.bin but no BBEXTRA.BIN).
"""
import struct
import sys

sys.path.insert(0, "patches")
from emu import Emu

e = Emu("out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+fx2+munchi+master+fault+cave/BLACKBOX.bin",
        "out/cave.elf")
e.uc.mem_map(0x38800000, 0x1000)
e.uc.mem_map(0x58024000, 0x1000)
fails = 0
from unicorn.arm_const import UC_ARM_REG_R0


def r0(target, *args):
    e.call(target, *args)
    return e.uc.reg_read(UC_ARM_REG_R0)


def check(label, cond, detail=""):
    global fails
    print(("PASS " if cond else "FAIL ") + label + (f"  [{detail}]" if not cond else ""))
    fails += not cond


M, MAGIC, B2CHK = 0x2405FFD0, 0x43505534, 35          # cpu.c: struct cpu_state, b2chk at +35
e.w32(M, MAGIC)
e.uc.mem_write(M + B2CHK, bytes([0x02]))              # B2_UNPAIRED: bank 2 holds another build's payload
check("b2_live() says no", r0("b2_live") == 0)

B2_LO, B2_HI = 0x08100000, 0x081E0000
entered = []
e.uc.hook_add(1 << 2, lambda uc, a, s, d: entered.append(a) if B2_LO <= a < B2_HI else None)   # UC_HOOK_CODE
calls = []
for addr, name, ret in ((0x080A7EE0, "unbind", None), (0x080C3B98, "text", None), (0x080B0CE0, "accel", 5),
                        (0x080A52C4, "zoom", None), (0x080A6F20, "tick", None), (0x080C6E8C, "slices", None)):
    def stub(name=name, ret=ret):
        calls.append((name, e.arg(0), e.arg(1), e.arg(2)))
        if ret is not None:
            e.uc.reg_write(UC_ARM_REG_R0, ret)
        e.ret()
    e.stubs[addr] = stub

BUF, TXT, KNOB, VIEW = 0x24070000, 0x24071000, 0x24072000, 0x24073000
e.uc.mem_write(TXT, b"1236\x00")

e.call("chop_request", 3, 1, 2, 0)
e.call("chop_forget", 3)
e.call("chop_poll")
check("chop_request / chop_forget / chop_poll: nothing", not calls)
check("chop_retempo: 0 (nothing to reuse: the caller asks for a plain chop, which does nothing)",
      r0("chop_retempo", 3, 0, 1) == 0)
r = r0("chop_roll_text", 3, BUF)
check("chop_roll_text: the resting die", bytes(e.uc.mem_read(r, 6)) == b"[:.:]\x00", hex(r))

for f in ("sel_bind_start", "sel_bind_end", "sel_bind_beats", "sel_bind_bpm"):
    calls.clear()
    e.call(f, 0, 0, KNOB)
    check(f + ": stock's unbind, as the hooked call had it", calls == [("unbind", 0, 0, KNOB)], calls)
calls.clear()
e.call("sel_knob_text", KNOB + 0x9C, TXT)
check("sel_knob_text: stock's text set with the text as given", calls == [("text", KNOB + 0x9C, TXT, calls and calls[0][3])], calls)
calls.clear()
check("sel_accel: stock's multiplier as it is", r0("sel_accel", KNOB + 0x294) == 5 and calls[0][0] == "accel", calls)
calls.clear()
e.call("sel_zoom", VIEW, 7)
check("sel_zoom: stock's zoom refresh", calls == [("zoom", VIEW, 7, calls and calls[0][3])], calls)
calls.clear()
e.call("sel_view_tick", VIEW, BUF)
check("sel_view_tick: stock's tick", [c[:3] for c in calls] == [("tick", VIEW, BUF)], calls)
calls.clear()
e.call("sel_wave", VIEW + 0x38, BUF)
check("sel_wave: stock's slice markers", [c[:3] for c in calls] == [("slices", VIEW + 0x38, BUF)], calls)
check("sel_forward: not handled (stock's knob post goes on)", r0("sel_forward", VIEW, BUF) == 0)
e.call("sel_tempo_tick", BUF)
check("nothing above ran a single instruction in bank 2", not entered, [hex(a) for a in entered[:4]])

print(f"\n{fails} failure(s)")
sys.exit(1 if fails else 0)
