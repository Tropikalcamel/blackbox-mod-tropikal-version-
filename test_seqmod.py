"""Sequencer mod stage 0b, Ratio N:D (src/seqmod.c, src/seqmod_thunk.S), under Unicorn.

Real code runs for: seqmod_step_ticks, the registration, the defaults hook, both thunks (entered with the registers
and stack the patched sites hand them) and everything behind them, on the patched image; stock's store functions
(FUN_08093e9c get, FUN_08093ecc set, FUN_08093ef6 add) run for real on stores laid out as stock's (items pointer at
+4, count at +0xa, capacity at +0xc, four layers 0x2c apart).
Stubbed: stock's step-length function FUN_0805cac0 (returns a set number of ticks), the registration FUN_0808c12c and
the app -> engine send FUN_0804c59c (both recorded).
NOT run: the sequence player (that the whole sequence plays at the new rate is a hardware check, as stock's own Step
Len change was), the app's set handler and the engine's message loop around the two thunks (that a Ratio row edit
reaches them, and that a project load re-sends layer 0, are read from the disassembly: hardware check), the page
drawing.
"""
import struct
import sys

from unicorn.arm_const import UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R2, UC_ARM_REG_R5, UC_ARM_REG_R7, \
    UC_ARM_REG_R11, UC_ARM_REG_SP

from emu import STACK, Emu
sys.path.insert(0, "patches")
from thumb import bl, bw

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
P_N, P_D, P_COUNT, P_LAYER = 0x166, 0x16B, 0x86, 0xC0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


def r0():
    return e.uc.reg_read(UC_ARM_REG_R0)


base = {"ticks": 240}
e.stub(0x0805CAC0, lambda: e.uc.mem_write(e.arg(0), struct.pack("<q", base["ticks"])))
regs, sent = [], []
e.stub(0x0808C12C, lambda: regs.append((e.arg(1), e.arg(2), e.cstr(e.arg(3)), *struct.unpack(
    "<iiI", bytes(e.uc.mem_read(e.uc.reg_read(UC_ARM_REG_SP), 12))))))
e.stub(0x0804C59C, lambda: sent.append((e.arg(0), e.arg(1), e.arg(2), e.arg(3), *struct.unpack(
    "<iI", bytes(e.uc.mem_read(e.uc.reg_read(UC_ARM_REG_SP), 8))))))
OUT, SEQ_A, SEQ_B, SEQ_C = 0x24070000, 0x24060000, 0x24061000, 0x24062000


def ticks(seq, b):
    base["ticks"] = b
    e.call(e.sym["seqmod_step_ticks"], OUT, seq)
    return struct.unpack("<q", bytes(e.uc.mem_read(OUT, 8)))[0]


def set_ratio(seq, n, d):
    e.call(e.sym["seqmod_set_ratio"], seq, n, d)
    return r0()


def snap(unit, c, old):
    e.call(e.sym["seqmod_snap"], unit, c, old)
    return struct.unpack("<i", struct.pack("<I", r0()))[0]


def unit(n, d):
    e.call(e.sym["seqmod_unit"], n, d)
    return r0()


img = open(IMG, "rb").read()


def at(a, n):
    return img[a - 0x08040000:a - 0x08040000 + n]


for a in (0x0805D464, 0x0805D95E, 0x0805E02A, 0x0805E3BE, 0x0805E51A):
    check(f"player call {a:#x} goes to seqmod_step_ticks", at(a, 4) == bl(a, e.sym["seqmod_step_ticks"]))

# ---- the engine side ----
check("no ratio: stock's ticks (1/16 = 240)", ticks(SEQ_A, 240) == 240)
check("set 5:3", set_ratio(SEQ_A, 5, 3) == 1)
check("5:3 on 1/16 = 144 ticks (5 steps in 3 sixteenths)", ticks(SEQ_A, 240) == 144, ticks(SEQ_A, 240))
check("5:3 only on that sequence", ticks(SEQ_B, 240) == 240)
check("5:4 on 1/4 = 768", set_ratio(SEQ_B, 5, 4) and ticks(SEQ_B, 960) == 768, ticks(SEQ_B, 960))
check("7:4 on 1/16 = 137 (137.14 rounded)", set_ratio(SEQ_A, 7, 4) and ticks(SEQ_A, 240) == 137, ticks(SEQ_A, 240))
check("3:2 on 8 bars (30720) stays in range", set_ratio(SEQ_A, 3, 2) and ticks(SEQ_A, 30720) == 20480)
check("N:N plays as stock", set_ratio(SEQ_A, 4, 4) and ticks(SEQ_A, 240) == 240)
check("1:1 frees the slot: stock again", set_ratio(SEQ_A, 1, 1) and ticks(SEQ_A, 240) == 240)
check("out-of-range ratio refused", set_ratio(SEQ_A, 0, 3) == 0 and set_ratio(SEQ_A, 17, 3) == 0)

# ---- Step Count snapping ----
check("unit 5:4 = 5, 6:4 = 3, 4:4 = 1, 1:3 = 1, 16:12 = 4",
      (unit(5, 4), unit(6, 4), unit(4, 4), unit(1, 3), unit(16, 12)) == (5, 3, 1, 1, 4))
check("Step Count 13 (down from 15) under 5:4 snaps to 10", snap(5, 13, 15) == 10, snap(5, 13, 15))
check("Step Count 11 (up from 10) under 5:4 snaps to 15", snap(5, 11, 10) == 15, snap(5, 11, 10))
check("Step Count 4 (down from 5) stays at one unit, 5", snap(5, 4, 5) == 5)
check("Step Count 256 under 5:4 caps at 255", snap(5, 256, 255) == 255, snap(5, 256, 255))
check("Step Count with unit 1 is untouched", snap(1, 13, 12) == 13)

# ---- the rows ----
for lst, tail, name in ((0x080EEF28, 0x6B, "Normal"), (0x080EEEE0, 0x7A, "MIDI")):
    ids = struct.unpack("<7H", at(lst, 14))
    check(f"{name} settings list: Duty, Quant, Ratio N, Ratio D, Step Mode, {tail:#x}, end",
          ids == (0x49, 0x46, P_N, P_D, 0x88, tail, 0), [hex(i) for i in ids])
regs.clear()
e.call(e.sym["seqmod_register"], 0x24050000)
check("registered: Ratio N / Ratio D, integers 1..16, saved as rationum / ratioden",
      [r[:5] for r in regs] == [(P_N, 1, "Ratio N:", 1, 16), (P_D, 1, "Ratio D:", 1, 16)], regs)
check("xml names", [e.cstr(r[5]) for r in regs] == ["rationum", "ratioden"])

# ---- the store: four layer stores 0x2c apart, items in RAM, as stock lays them out ----
STORE0, ITEMS = 0x24040000, 0x24041000


def make_store(k, entries, cap=64):
    s, items = STORE0 + k * 0x2C, ITEMS + k * 0x400
    e.uc.mem_write(s, bytes(0x2C))
    e.w32(s + 4, items)
    e.uc.mem_write(s + 0xA, struct.pack("<HH", len(entries), cap))
    for i, (p, v) in enumerate(entries):
        e.uc.mem_write(items + 8 * i, struct.pack("<HHi", p, 0, v))
    return s


def get(store, p):
    e.call(0x08093E9C, store, p)
    return struct.unpack("<i", struct.pack("<I", r0()))[0]


check("defaults hook at 0x08094426", at(0x08094426, 4) == bl(0x08094426, e.sym["seqmod_defaults"]))
s0 = make_store(0, [])
e.call(e.sym["seqmod_defaults"], s0, 0x7A, 0)
check("defaults: stock's 0x7a = 0, then Ratio N = 1, Ratio D = 1",
      e.r16(s0 + 0xA) == 3 and (get(s0, 0x7A), get(s0, P_N), get(s0, P_D)) == (0, 1, 1))

# ---- the engine thunk: entered by the b.w at 0x0805ed64 with r2 = param, r5 = seq, the value at [sp + 0x28] ----
check("engine loop @0x0805ed64 branches to seqmod_msg_thunk (+ nop)",
      at(0x0805ED64, 6) == bw(0x0805ED64, e.sym["seqmod_msg_thunk"]) + b"\x00\xbf")


def msg(seq, param, value):
    sp = STACK - 0x100
    e.uc.mem_write(sp + 0x28, struct.pack("<i", value))
    e.uc.reg_write(UC_ARM_REG_SP, sp)
    e.uc.reg_write(UC_ARM_REG_R2, param)
    e.uc.reg_write(UC_ARM_REG_R5, seq)
    e.uc.emu_start(e.sym["seqmod_msg_thunk"] | 1, 0x0805E5C8, count=200_000)
    return e.uc.reg_read(UC_ARM_REG_PC), e.uc.reg_read(UC_ARM_REG_SP) == sp, e.uc.reg_read(UC_ARM_REG_R5) == seq


pc, sp_ok, r5_ok = msg(SEQ_C, P_N, 5)
check("Ratio N message: back to the loop at 0x0805e5c8, sp and r5 kept", pc == 0x0805E5C8 and sp_ok and r5_ok, hex(pc))
check("Ratio N = 5 alone: 5:1 on 1/16 = 48", ticks(SEQ_C, 240) == 48, ticks(SEQ_C, 240))
msg(SEQ_C, P_D, 4)
check("then Ratio D = 4: 5:4 on 1/16 = 192", ticks(SEQ_C, 240) == 192, ticks(SEQ_C, 240))
msg(SEQ_C, P_N, 4)
msg(SEQ_C, P_D, 3)
check("N = 4 (4:4, plays stock) then D = 3: 4:3 = 180, not 1:3", ticks(SEQ_C, 240) == 180, ticks(SEQ_C, 240))
msg(SEQ_C, P_N, 1)
msg(SEQ_C, P_D, 1)
check("back to 1:1: stock", ticks(SEQ_C, 240) == 240)
msg(SEQ_C, 0x1C0, 7)
check("someone else's param: ignored", ticks(SEQ_C, 240) == 240)
sp = STACK - 0x100
e.uc.reg_write(UC_ARM_REG_SP, sp)
e.uc.reg_write(UC_ARM_REG_R2, 0x49)
e.uc.emu_start(e.sym["seqmod_msg_thunk"] | 1, 0x0805ED6A, count=1000)
check("Duty Cycle (0x49) goes on to stock's handling at 0x0805ed6a", e.uc.reg_read(UC_ARM_REG_PC) == 0x0805ED6A)

# ---- the app thunk: entered by the bl at 0x0809fe48, r0 = layer 0 store, r1 = 0xc0, r5 param, r11 value, r7 ref ----
check("set handler @0x0809fe48 calls seqmod_layer_thunk", at(0x0809FE48, 4) == bl(0x0809FE48, e.sym["seqmod_layer_thunk"]))
REF = 0x24042000
e.uc.mem_write(REF, struct.pack("<HHH", 0, 0, 0x0123))          # a sequence cell (type 1), row 2, col 3


def layout(n, d, counts, editing):
    make_store(0, [(0x85, 10), (P_COUNT, counts[0]), (P_LAYER, editing), (P_N, n), (P_D, d)])
    for k in (1, 2, 3):
        make_store(k, [(0x85, 10), (P_COUNT, counts[k]), (P_LAYER, 0), (P_N, 1), (P_D, 1)])


def ui(param, value):
    sent.clear()
    e.uc.reg_write(UC_ARM_REG_R5, param)
    e.uc.reg_write(UC_ARM_REG_R11, value)
    e.uc.reg_write(UC_ARM_REG_R7, REF)
    e.call(e.sym["seqmod_layer_thunk"], STORE0, P_LAYER)
    v = e.uc.reg_read(UC_ARM_REG_R11)
    return r0(), struct.unpack("<i", struct.pack("<I", v))[0]


def counts():
    return [get(STORE0 + k * 0x2C, P_COUNT) for k in range(4)]


layout(1, 1, [16, 16, 16, 16], 2)
check("Step Len under 1:1: stock's layer (pattern being edited = 2), value as given", ui(0x85, 7) == (2, 7))
check("Step Count under 1:1: untouched", ui(P_COUNT, 13) == (2, 13))
layout(5, 4, [16, 15, 10, 16], 2)
check("Step Count 11 up from pattern 3's 10 under 5:4 -> 15, layer 2", ui(P_COUNT, 11) == (2, 15), ui(P_COUNT, 11))
check("Step Count 9 down from 10 under 5:4 -> 5", ui(P_COUNT, 9) == (2, 5), ui(P_COUNT, 9))
check("nothing sent for a Step Count edit (stock sends it after)", not sent)

layout(1, 1, [16, 16, 13, 3], 2)
lay, val = ui(P_N, 5)
check("Ratio N edit goes to layer 0 although pattern 3 is being edited", (lay, val) == (0, 5))
check("Ratio N 5 (D 1): the four Step Counts 16 16 13 3 re-snap to 15 15 10 5", counts() == [15, 15, 10, 5], counts())
check("... and each change is sent to the engine: (engine, cell 0x10203, 0x86, value, 0, layer)",
      sent == [(0x2400A9C0, 0x10203, P_COUNT, 15, 0, 0), (0x2400A9C0, 0x10203, P_COUNT, 15, 0, 1),
               (0x2400A9C0, 0x10203, P_COUNT, 10, 0, 2), (0x2400A9C0, 0x10203, P_COUNT, 5, 0, 3)],
      [tuple(hex(x) for x in s) for s in sent])
layout(6, 1, [16, 16, 16, 16], 0)
ui(P_D, 4)
check("Ratio D 4 with N 6 (3:2): counts snap to 15", counts() == [15, 15, 15, 15], counts())
layout(4, 1, [16, 13, 16, 16], 0)
ui(P_D, 4)
check("Ratio D 4 with N 4 (4:4): no snapping, nothing sent", counts() == [16, 13, 16, 16] and not sent)

# no SDRAM block (the boot hook did not run): stock
e.w32(0x38800F74, 0)
check("no block: stock's ticks, ratio ignored", ticks(SEQ_B, 960) == 960)
check("no block: set refused", set_ratio(SEQ_B, 5, 4) == 0)
msg(SEQ_B, P_N, 3)
check("no block: a Ratio message changes nothing", ticks(SEQ_B, 960) == 960)

print(f"\n{fails} failure(s)")
sys.exit(1 if fails else 0)
