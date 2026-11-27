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
P_N, P_D, P_COUNT, P_LAYER, P_L, P_R = 0x166, 0x16B, 0x86, 0xC0, 0x177, 0x185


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
lists = []
e.stub(0x0808C0D8, lambda: lists.append((e.arg(1), e.cstr(e.arg(2)), [e.cstr(e.r32(e.arg(3) + 4 * k)) for k in range(e.arg(3) and struct.unpack(
    "<i", bytes(e.uc.mem_read(e.uc.reg_read(UC_ARM_REG_SP), 4)))[0])], e.cstr(e.r32(e.uc.reg_read(UC_ARM_REG_SP) + 4)))))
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
    ids = struct.unpack("<9H", at(lst, 18))
    check(f"{name} settings list: Duty, Quant, Launch, Realign, Ratio N, Ratio D, Step Mode, {tail:#x}, end (8 rows)",
          ids == (0x49, 0x46, P_L, P_R, P_N, P_D, 0x88, tail, 0), [hex(i) for i in ids])
regs.clear()
lists.clear()
e.call(e.sym["seqmod_register"], 0x24050000)
check("registered: Ratio N / Ratio D, integers 1..16, saved as rationum / ratioden; the Event editor's REP: 1..8",
      [r[:5] for r in regs] == [(P_N, 1, "Ratio N:", 1, 16), (P_D, 1, "Ratio D:", 1, 16), (0x193, 1, "REP:", 1, 8)],
      regs)
check("xml names", [e.cstr(r[5]) for r in regs] == ["rationum", "ratioden", "ratchetui"])
check("registered: Launch: Bar / Step / Cycle / Continue (launchmode), Realign: Off .. 16 bars (realign)",
      lists == [(P_L, "Launch:", ["Bar", "Step", "Cycle", "Continue"], "launchmode"),
                (P_R, "Realign:", ["Off", "1 bar", "2 bars", "4 bars", "8 bars", "16 bars"], "realign")], lists)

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
check("defaults: stock's 0x7a = 0, then Ratio N = 1, Ratio D = 1, Launch = Bar, Realign = Off",
      e.r16(s0 + 0xA) == 5 and (get(s0, 0x7A), get(s0, P_N), get(s0, P_D), get(s0, P_L), get(s0, P_R)) == (0, 1, 1, 0, 0))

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

# ---- stage 0c: the step grid (seqmod_snap_time, through the firmware's own __aeabi_ldivmod) ----
from unicorn.arm_const import UC_ARM_REG_R1, UC_ARM_REG_R10


def grid(seq, b, step, t):
    base["ticks"] = b
    e.call(e.sym["seqmod_snap_time"], seq, step, t & 0xFFFFFFFF, (t >> 32) & 0xFFFFFFFF)
    return struct.unpack("<q", struct.pack("<II", r0(), e.uc.reg_read(UC_ARM_REG_R1)))[0]


SEQ_G = 0x24063000
check("no ratio: nearest multiple of the step (1000 -> 960)", grid(SEQ_G, 240, 240, 1000) == 960)
check("no ratio: a tie goes up, as stock (1080 -> 1200)", grid(SEQ_G, 240, 240, 1080) == 1200)
check("no ratio: on the grid stays (3840)", grid(SEQ_G, 240, 240, 3840) == 3840)
check("no ratio: a big time (2^33 + 5 -> 2^33 + 0, step 1024)", grid(SEQ_G, 1024, 1024, (1 << 33) + 5) == 1 << 33)
set_ratio(SEQ_G, 7, 4)
check("7:4 on 1/16: step 3 at 411 (3 x 137.14), not 3 x 137", grid(SEQ_G, 240, 137, 414) == 411, grid(SEQ_G, 240, 137, 414))
check("7:4: step 7 lands on the beat, 960 (a 137 grid gives 959)", grid(SEQ_G, 240, 137, 958) == 960, grid(SEQ_G, 240, 137, 958))
check("7:4: 7000 steps in, still on the beat (960000)", grid(SEQ_G, 240, 137, 960003) == 960000)
set_ratio(SEQ_G, 5, 4)
check("5:4 on 1/16: a 192 grid (1000 -> 960, 1100 -> 1152)",
      grid(SEQ_G, 240, 192, 1000) == 960 and grid(SEQ_G, 240, 192, 1100) == 1152)

# the player's step loop, run in Python round the real snap: a step falls due a little late (the block it lands in),
# is snapped, and the next one is due one (rounded) step later. Every 7th step must sit on a beat, for ever.
set_ratio(SEQ_G, 7, 4)
due, ok, worst = 3840, True, 0
for k in range(1000):
    t = grid(SEQ_G, 240, 137, due + (k * 13) % 31)       # 0 .. 30 ticks late, as blocks of 32 samples would make it
    exact = 3840 + k * 960 / 7
    worst = max(worst, abs(t - exact))
    if k % 7 == 0 and t != 3840 + k // 7 * 960:
        ok = False
    due = t + 137
check("1000 steps of 7:4 against a running clock: every 7th on the beat, none off by more than half a tick",
      ok and worst <= 0.5, (ok, worst))
set_ratio(SEQ_G, 5, 3)
due, ok = 0, True
for k in range(600):
    t = grid(SEQ_G, 240, 144, due + (k * 7) % 23)
    ok &= t == k * 144
    due = t + 144
check("600 steps of 5:3 (exact 144): every step on its grid point", ok)
set_ratio(SEQ_G, 1, 1)

# the thunk, entered as the player's b.w at 0x0805dc9c enters it: step at [sp + 0x50], time at [sp + 0x20] / [sp + 0x14]
check("player step snap @0x0805dc9c goes to seqmod_grid_thunk", at(0x0805DC9C, 4) == bw(0x0805DC9C, e.sym["seqmod_grid_thunk"]))
check("loop end @0x0805ddfe skips the Quant round-up (b.w 0x0805de4c)", at(0x0805DDFE, 4) == bw(0x0805DDFE, 0x0805DE4C))
set_ratio(SEQ_G, 7, 4)
base["ticks"] = 240
sp = STACK - 0x200
e.uc.mem_write(sp + 0x50, struct.pack("<II", 137, 0))
e.uc.mem_write(sp + 0x20, struct.pack("<I", 958))
e.uc.mem_write(sp + 0x14, struct.pack("<I", 0))
e.uc.mem_write(sp + 0x2c, struct.pack("<I", 0xDEAD))
e.uc.reg_write(UC_ARM_REG_SP, sp)
e.uc.reg_write(UC_ARM_REG_R11, SEQ_G)
e.uc.reg_write(UC_ARM_REG_R5, 0x5555)
e.uc.emu_start(e.sym["seqmod_grid_thunk"] | 1, 0x0805DD00, count=200_000)
check("thunk: back at 0x0805dd00 with sp, fp and r5 kept",
      e.uc.reg_read(UC_ARM_REG_PC) == 0x0805DD00 and e.uc.reg_read(UC_ARM_REG_SP) == sp
      and e.uc.reg_read(UC_ARM_REG_R11) == SEQ_G and e.uc.reg_read(UC_ARM_REG_R5) == 0x5555)
check("thunk: due time 958 -> 960 in [sp + 0x20] / [sp + 0x14]", (e.r32(sp + 0x20), e.r32(sp + 0x14)) == (960, 0),
      (e.r32(sp + 0x20), e.r32(sp + 0x14)))
check("thunk: the step in sl and [sp + 0x2c], as stock leaves them",
      e.uc.reg_read(UC_ARM_REG_R10) == 137 and e.r32(sp + 0x2c) == 0)
set_ratio(SEQ_G, 1, 1)

# ---- stage 0d: a pattern change starts at the lane's own loop end (seqmod_pattern_time) ----
from unicorn.arm_const import UC_ARM_REG_R3, UC_ARM_REG_R4, UC_ARM_REG_R6, UC_ARM_REG_R8
PAT = 0x24068000
STOCK = -(1 << 63)


def lane(seq, n, d, count, idx, quant=7680):
    set_ratio(seq, n, d)
    e.uc.mem_write(seq + 0xCB0, struct.pack("<q", quant))
    e.w32(seq + 0xC20, PAT + (seq & 0xFFF))
    e.w32(PAT + (seq & 0xFFF) + 4, count)
    e.w32(seq + 0x20, idx)


def ptime(seq, now):
    e.call(e.sym["seqmod_pattern_time"], seq, 0, now & 0xFFFFFFFF, (now >> 32) & 0xFFFFFFFF)
    return struct.unpack("<q", struct.pack("<II", r0(), e.uc.reg_read(UC_ARM_REG_R1)))[0]


SEQ_P = 0x24064000
lane(SEQ_P, 5, 4, 15, 4)
check("pattern change, no step played yet on record: stock", ptime(SEQ_P, 4650) == STOCK)
grid(SEQ_P, 240, 192, 3840 + 4 * 192 + 3)                  # step 5 (index 4) of a 5:4 lane started on bar 2 plays
check("5:4, 15 steps (3 beats) from 3840, at step 5: the change starts at its loop end, 6720 (not the 2-bar line 7680)",
      ptime(SEQ_P, 4650) == 6720, ptime(SEQ_P, 4650))
e.w32(SEQ_P + 0x20, 14)
grid(SEQ_P, 240, 192, 3840 + 14 * 192)
check("... asked on its last step: still that loop end, 6720", ptime(SEQ_P, 6600) == 6720, ptime(SEQ_P, 6600))
lane(SEQ_P, 7, 4, 7, 6)
grid(SEQ_P, 240, 137, 4663)                                # step 7 of a 7-step 7:4 lane, grid point 34 (4662.86)
check("7:4, 7 steps: the loop ends exactly on the beat, 4800", ptime(SEQ_P, 4700) == 4800, ptime(SEQ_P, 4700))
lane(SEQ_P, 1, 1, 5, 2)
grid(SEQ_P, 240, 240, 1440)
check("1:1, a 5-step lane at step 3 (1440): starts at 2160", ptime(SEQ_P, 1500) == 2160, ptime(SEQ_P, 1500))
lane(SEQ_P, 1, 1, 5, 2, quant=0)
check("Quant Off: stock (at once)", ptime(SEQ_P, 1500) == STOCK)
lane(SEQ_P, 1, 1, 5, -1)
check("before the first step (index -1): stock", ptime(SEQ_P, 1500) == STOCK)

check("pattern change @0x0805e494 goes to seqmod_pchange_thunk",
      at(0x0805E494, 4) == bw(0x0805E494, e.sym["seqmod_pchange_thunk"]))


def pchange(seq, now):
    sp = STACK - 0x300
    e.uc.mem_write(sp + 0x20, struct.pack("<q", now))
    e.uc.mem_write(sp + 0x18, struct.pack("<q", -1))
    e.uc.reg_write(UC_ARM_REG_SP, sp)
    e.uc.reg_write(UC_ARM_REG_R7, seq)
    e.uc.reg_write(UC_ARM_REG_R6, 0x6666)
    e.uc.emu_start(e.sym["seqmod_pchange_thunk"] | 1, 0x0805E4F6, count=200_000)
    return sp


lane(SEQ_P, 5, 4, 15, 4)
grid(SEQ_P, 240, 192, 3840 + 4 * 192)
sp = pchange(SEQ_P, 4650)
check("thunk: on to 0x0805e4f6 with the start in r8 / r5 and [sp + 0x18], sp, r6 and r7 kept",
      e.uc.reg_read(UC_ARM_REG_PC) == 0x0805E4F6 and e.uc.reg_read(UC_ARM_REG_R8) == 6720
      and e.uc.reg_read(UC_ARM_REG_R5) == 0 and struct.unpack("<q", bytes(e.uc.mem_read(sp + 0x18, 8)))[0] == 6720
      and e.uc.reg_read(UC_ARM_REG_SP) == sp and e.uc.reg_read(UC_ARM_REG_R6) == 0x6666
      and e.uc.reg_read(UC_ARM_REG_R7) == SEQ_P)
lane(SEQ_P, 1, 1, 5, -1)
sp = STACK - 0x300
e.uc.mem_write(sp + 0x20, struct.pack("<q", 1500))
e.uc.reg_write(UC_ARM_REG_SP, sp)
e.uc.reg_write(UC_ARM_REG_R7, SEQ_P)
e.uc.emu_start(e.sym["seqmod_pchange_thunk"] | 1, 0x0805E498, count=200_000)
check("thunk, stock case: on to 0x0805e498 with Quant's low word in r2, as the replaced ldr.w left it",
      e.uc.reg_read(UC_ARM_REG_PC) == 0x0805E498 and e.uc.reg_read(UC_ARM_REG_R2) == 7680
      and e.uc.reg_read(UC_ARM_REG_SP) == sp)
set_ratio(SEQ_P, 1, 1)

# ---- launch modes (seqmod_launch_time, entered through seqmod_launch_thunk) ----
def ltime(seq, now):
    e.call(e.sym["seqmod_launch_time"], seq, 0, now & 0xFFFFFFFF, (now >> 32) & 0xFFFFFFFF)
    return struct.unpack("<q", struct.pack("<II", r0(), e.uc.reg_read(UC_ARM_REG_R1)))[0]


SEQ_L = 0x24065000
base["ticks"] = 240
lane(SEQ_L, 5, 4, 15, -1)
check("Launch default (no message): Bar = stock", ltime(SEQ_L, 5000) == STOCK)
msg(SEQ_L, P_L, 1)
check("Launch Step, 5:4 (192 grid): now 5000 -> 5184", ltime(SEQ_L, 5000) == 5184, ltime(SEQ_L, 5000))
check("Launch Step: on a grid point already -> that point", ltime(SEQ_L, 5184) == 5184)
msg(SEQ_L, P_L, 2)
check("Launch Cycle, 15 steps of 5:4 = 2880: now 5000 -> 5760 (in phase from Play)",
      ltime(SEQ_L, 5000) == 5760, ltime(SEQ_L, 5000))
lane(SEQ_L, 7, 4, 7, -1)
check("Launch Cycle, 7 of 7:4 = 960: now 4700 -> 4800", ltime(SEQ_L, 4700) == 4800, ltime(SEQ_L, 4700))
msg(SEQ_L, P_L, 1)
check("Launch Step, 7:4: now 4700 -> 4800 (grid point 35 = 4800)", ltime(SEQ_L, 4700) == 4800, ltime(SEQ_L, 4700))
check("Launch Step, 7:4: now 4664 -> 4800, not 4663", ltime(SEQ_L, 4664) == 4800, ltime(SEQ_L, 4664))
msg(SEQ_L, P_L, 0)
check("back to Bar: stock", ltime(SEQ_L, 4700) == STOCK)
msg(SEQ_L, P_L, 2)
check("launch site @0x0805c74a goes to seqmod_launch_thunk",
      at(0x0805C74A, 4) == bw(0x0805C74A, e.sym["seqmod_launch_thunk"]))
sp = STACK - 0x300
e.uc.mem_write(sp + 0x10, struct.pack("<q", 4700))
e.uc.reg_write(UC_ARM_REG_SP, sp)
e.uc.reg_write(UC_ARM_REG_R4, SEQ_L)
e.uc.reg_write(UC_ARM_REG_R7, 0x7777)
e.uc.emu_start(e.sym["seqmod_launch_thunk"] | 1, 0x0805C7A4, count=200_000)
check("thunk: on to 0x0805c7a4 with the start in r6 / r8, sp, r4 and r7 kept",
      e.uc.reg_read(UC_ARM_REG_PC) == 0x0805C7A4 and e.uc.reg_read(UC_ARM_REG_R6) == 4800
      and e.uc.reg_read(UC_ARM_REG_R8) == 0 and e.uc.reg_read(UC_ARM_REG_SP) == sp
      and e.uc.reg_read(UC_ARM_REG_R4) == SEQ_L and e.uc.reg_read(UC_ARM_REG_R7) == 0x7777)
msg(SEQ_L, P_L, 0)
e.uc.reg_write(UC_ARM_REG_SP, sp)
e.uc.reg_write(UC_ARM_REG_R4, SEQ_L)
e.uc.emu_start(e.sym["seqmod_launch_thunk"] | 1, 0x0805C74E, count=200_000)
check("thunk, Bar: on to 0x0805c74e with Quant's low word in r2, as the replaced ldr.w left it",
      e.uc.reg_read(UC_ARM_REG_PC) == 0x0805C74E and e.uc.reg_read(UC_ARM_REG_R2) == 7680)
layout(1, 1, [16, 16, 16, 16], 2)
check("Launch edit goes to layer 0 although pattern 3 is being edited", ui(P_L, 2) == (0, 2))
set_ratio(SEQ_L, 1, 1)

# ---- the step hook (seqmod_step_enter): exact loop start, Continue, Realign ----
SEQ_E, HANDLES, POOLOBJ, POOL = 0x24066000, 0x24069000, 0x24069800, 0x2406A000
PAT_E = PAT + (SEQ_E & 0xFFF)


def notes(starts, stepmode=True):
    for i, st in enumerate(starts):
        e.uc.mem_write(POOL + 0x18 * i, struct.pack("<BBHIII", 1, 0, 0, st, 480, 100 + i) + bytes(8))
        e.uc.mem_write(HANDLES + 2 * i, struct.pack("<H", i))
    e.uc.mem_write(PAT_E + 0x0C, struct.pack("<IIIII", HANDLES, len(starts), 99, 0, POOLOBJ))
    e.uc.mem_write(POOLOBJ, struct.pack("<IIHH", POOL, len(starts), len(starts), 64))
    e.uc.mem_write(SEQ_E + 0x5E, bytes([1 if stepmode else 0]))


def enter(idx, t, count):
    e.w32(STACK, count)                          # the 5th argument: e.call starts with sp = STACK
    e.call(e.sym["seqmod_step_enter"], SEQ_E, idx, t & 0xFFFFFFFF, t >> 32)
    k = struct.unpack("<i", struct.pack("<I", r0()))[0]
    return k, struct.unpack("<q", bytes(e.uc.mem_read(PAT_E + 0x38, 8)))[0], e.r32(PAT_E + 0x14)


def play(seq, b, step, t):                       # the player's snap for one step, then the hook, as the player runs them
    return grid(seq, b, step, t)


lane(SEQ_E, 7, 4, 7, 6)
notes([0, 960, 2880, 5760])
t = play(SEQ_E, 240, 137, 4800)
check("loop start at a wrap under 7:4 (step 0 at 4800): the step's own time, not a 137 multiple (4795)",
      enter(0, t, 7) == (0, 4800, 0), enter(0, t, 7))
lane(SEQ_E, 1, 1, 16, 4)
enter(4, 960, 16)                                # 7:4 -> 1:1 is a step change: let it re-lay once, then a plain step
e.w32(PAT_E + 0x14, 0)
check("a plain step (not 0, nothing set): index kept, loop start and note pointer untouched",
      enter(5, 1200, 16)[0] == 5 and e.r32(PAT_E + 0x14) == 0)
# Continue: launched with Launch = Continue at 5000 on a 1:1 16-step lane of 1/16: steps are 240 apart
lane(SEQ_E, 1, 1, 16, -1)
notes([0, 960, 2880, 5760, 9600, 14400])         # steps 0, 1, 3, 6, 10, 15
msg(SEQ_E, P_L, 3)
base["ticks"] = 240
st = ltime(SEQ_E, 5000)
check("Launch Continue starts on the next step: 5040", st == 5040, st)
t = play(SEQ_E, 240, 240, st)
k, b0, n = enter(0, t, 16)
check("... and enters at step 5 (5040 / 240 = 21, mod 16), loop start 5040 - 5 x 240 = 3840, notes from step 6 on",
      (k, b0, n) == (5, 3840, 3), (k, b0, n))
check("... once only: the next wrap plays step 0 again", enter(0, play(SEQ_E, 240, 240, 7680), 16)[0] == 0)
msg(SEQ_E, P_L, 0)
# Realign every 1 bar on a 5-step 1:1 lane (1/16, 1200 ticks a loop): the step that crosses 3840 is step 1 again
lane(SEQ_E, 1, 1, 5, 0)
notes([0, 960, 1920])
msg(SEQ_E, P_R, 1)
play(SEQ_E, 240, 240, 3600)
check("Realign 1 bar: a step before the line keeps its index", enter(3, 3600, 5)[0] == 3)
t = play(SEQ_E, 240, 240, 3840)
check("Realign 1 bar: the step on the line (3840) becomes step 0, loop start 3840, notes from the first",
      enter(4, t, 5) == (0, 3840, 0), enter(4, t, 5))
lane(SEQ_E, 5, 3, 15, 0)
notes([0, 960])
msg(SEQ_E, P_R, 2)
play(SEQ_E, 240, 144, 7632)
t = play(SEQ_E, 240, 144, 7776)                  # 5:3 (144 grid) never lands on 7680: the first step past it
check("Realign 2 bars under 5:3: the first step past the line (7776) becomes step 0", enter(9, t, 15)[:2] == (0, 7776),
      enter(9, t, 15))
msg(SEQ_E, P_R, 0)
# Step Len change mid-loop keeps the step: a 16-step 1:1 lane from 3840, notes on steps 0, 1, 3, 6, 10, 15
lane(SEQ_E, 1, 1, 16, 0)
notes([0, 960, 2880, 5760, 9600, 14400])
for i in range(6):                               # steps 0..5 at 1/16
    t = play(SEQ_E, 240, 240, 3840 + 240 * i)
    k, b0, n = enter(i, t, 16)
check("steps 0..5 at 1/16: loop start 3840 throughout", (k, b0) == (5, 3840), (k, b0, n))
t = play(SEQ_E, 480, 480, 4800 + 240)            # Step Len -> 1/8: due 5040, snapped to the 480 grid (a tie: up)
check("Step Len 1/16 -> 1/8: the next step lands on the new grid (5280)", t == 5280, t)
check("... and keeps its index 6: loop start 5280 - 6 x 480 = 2400, notes from step 6 on (pointer 3)",
      enter(6, t, 16) == (6, 2400, 3), enter(6, t, 16))
t = play(SEQ_E, 480, 480, 5280 + 480)
check("the step after: a plain step, loop start kept (step 7 at 2400 + 7 x 480 = 5760)",
      enter(7, t, 16) == (7, 2400, 3) and t == 5760, (t, enter(7, t, 16)))
t = play(SEQ_E, 120, 120, 5760 + 480)            # Step Len -> 1/32
check("Step Len 1/8 -> 1/32: step 8 at 6240, loop start 6240 - 8 x 120 = 5280, notes from step 10 on (pointer 4)",
      enter(8, t, 16) == (8, 5280, 4), (t, enter(8, t, 16)))
set_ratio(SEQ_E, 5, 4)                           # a Ratio change is a step change too: 1/32 under 5:4 = 96
t = play(SEQ_E, 120, 96, 6240 + 120)
check("Ratio 1:1 -> 5:4 mid-loop: step 9 keeps its index, loop start re-laid (t - 9 x 96)",
      enter(9, t, 16)[:2] == (9, t - 9 * 96), (t, enter(9, t, 16)))
check("a wrap after a change: step 0 as before", enter(0, play(SEQ_E, 120, 96, t + 96 * 7), 16)[0] == 0)
check("step hook @0x0805ddd0 goes to seqmod_enter_thunk", at(0x0805DDD0, 4) == bw(0x0805DDD0, e.sym["seqmod_enter_thunk"]))
lane(SEQ_E, 1, 1, 16, 4)
sp = STACK - 0x400
e.uc.mem_write(sp + 0x20, struct.pack("<I", 1200))
e.uc.mem_write(sp + 0x14, struct.pack("<I", 0))
e.uc.mem_write(sp + 0x0C, struct.pack("<I", 0xC0FFEE))
e.uc.reg_write(UC_ARM_REG_SP, sp)
e.uc.reg_write(UC_ARM_REG_R11, SEQ_E)
e.uc.reg_write(UC_ARM_REG_R4, 5)
e.uc.reg_write(UC_ARM_REG_R7, 16)
e.uc.emu_start(e.sym["seqmod_enter_thunk"] | 1, 0x0805DDD4, count=200_000)
check("thunk: on to 0x0805ddd4 with r4 = r2 = the index, r3 = [sp + 0xc], sp, r7 and fp kept",
      e.uc.reg_read(UC_ARM_REG_PC) == 0x0805DDD4 and e.uc.reg_read(UC_ARM_REG_R4) == 5
      and e.uc.reg_read(UC_ARM_REG_R2) == 5 and e.uc.reg_read(UC_ARM_REG_R3) == 0xC0FFEE
      and e.uc.reg_read(UC_ARM_REG_SP) == sp and e.uc.reg_read(UC_ARM_REG_R7) == 16
      and e.uc.reg_read(UC_ARM_REG_R11) == SEQ_E)

# SEQ 0b.7: the timing core is in bank 2, the thunks' wrappers in bank 1
for f in ("snap_time", "pattern_time", "launch_time", "step_enter"):
    check(f"seqcore_{f} in bank 2, seqmod_{f} (what the thunk calls) in bank 1",
          e.sym[f"seqcore_{f}"] >= 0x08100000 and 0x080F1E78 <= e.sym[f"seqmod_{f}"] < 0x08100000)
# bank 2 not live (missing, stale or not checked yet): every wrapper does as stock and never calls up there
lane(SEQ_E, 7, 4, 7, 3)
msg(SEQ_E, P_L, 1)
e.uc.mem_write(0x2405FFD0, bytes(4))             # the meter not up: b2_live() says "not yet"
called = []
for f in ("snap_time", "pattern_time", "launch_time", "step_enter"):
    e.stub(e.sym[f"seqcore_{f}"] & ~1, lambda f=f: called.append(f))
check("bank 2 not live: the step snap leaves the time alone (958 stays 958)", grid(SEQ_E, 240, 137, 958) == 958)
check("bank 2 not live: pattern change and launch as stock", ptime(SEQ_E, 4650) == STOCK and ltime(SEQ_E, 4650) == STOCK)
check("bank 2 not live: a step keeps its index", enter(5, 1200, 7)[0] == 5)
check("bank 2 not live: nothing in seqcore was called", called == [], called)
for f in ("snap_time", "pattern_time", "launch_time", "step_enter"):
    del e.stubs[e.sym[f"seqcore_{f}"] & ~1]
e.meter_up()
check("bank 2 live again: the snap is back (958 -> 960)", grid(SEQ_E, 240, 137, 958) == 960)
msg(SEQ_E, P_L, 0)

# ---- ratchets (ratchet.c in bank 2; seqmod.c's wrappers and the three thunks in bank 1) ----
STATE = BLOCK + 0x56800 + 0x3E110
HITS = STATE + 2576                              # hits_used at 2568, hit[32] x 24 bytes from 2576 (seqmod.h)
FRAME, CLOCK, SEQ_R = 0x24072000, 0x24073000, 0x24066000
from unicorn.arm_const import UC_ARM_REG_LR
check("ratchet_note / ratchet_tick in bank 2", e.sym["ratchet_note"] >= 0x08100000 and e.sym["ratchet_tick"] >= 0x08100000)


def hits():
    out = []
    for i in range(32):
        seq, voice, t, gate, chan, vel = struct.unpack("<IIqiHH", bytes(e.uc.mem_read(HITS + 24 * i, 24)))
        if seq:
            out.append((seq, voice, t, gate, chan, vel))
    return sorted(out, key=lambda h: h[2])


def frame(n, length, on=10000, chan=3, vel=90, typ=1):
    e.uc.mem_write(FRAME, bytes(0x80))
    e.uc.mem_write(FRAME + 0x08, struct.pack("<H", chan))
    e.uc.mem_write(FRAME + 0x10, struct.pack("<q", length))
    e.uc.mem_write(FRAME + 0x28, struct.pack("<q", on))
    e.uc.mem_write(FRAME + 0x30, bytes([typ]))
    e.uc.mem_write(FRAME + 0x42, struct.pack("<HH", vel, n))


def duty(seq, d):
    e.uc.mem_write(e.r32(seq + 0xC20) + 8, struct.pack("<f", d))


lane(SEQ_R, 1, 1, 16, 0)
duty(SEQ_R, 1.0)
frame(4, 480)
e.call(e.sym["seqmod_ratchet_note"], SEQ_R, 0xABC, FRAME)
check("ratchet 4 on a 480-tick note: the note itself cut to 120", struct.unpack("<q", bytes(e.uc.mem_read(FRAME + 0x10, 8)))[0] == 120)
check("... and 3 more hits 120 apart (10120, 10240, 10360), gate 120, same voice / chan / velocity",
      hits() == [(SEQ_R, 0xABC, 10000 + 120 * j, 120, 3, 90) for j in (1, 2, 3)], hits())
check("hits_used = 3", e.r32(STATE + 2568) == 3)
# the note-off table and the firmware calls a hit makes, stubbed: sample offset = time - 10000 (a block from 10000)
played, cut = [], []
e.stub(0x0805CEF4, lambda: played.append((e.arg(1), e.arg(2), e.arg(3), *struct.unpack(
    "<II", bytes(e.uc.mem_read(e.uc.reg_read(UC_ARM_REG_SP), 8))))))
e.stub(0x0805D070, lambda: cut.append((e.arg(1), e.arg(2), e.arg(3), e.r32(e.uc.reg_read(UC_ARM_REG_SP)))))
e.stub(0x08069C64, lambda: e.ret((struct.unpack("<q", bytes(e.uc.mem_read(e.arg(1), 8)))[0] - 10000) & 0xFFFFFFFF))
e.stub(0x08069C44, lambda: e.uc.mem_write(e.arg(0), struct.pack("<q", 10000 + struct.unpack("<i", struct.pack("<I", e.arg(2)))[0])))


def offs(seq):
    n = e.r32(seq + 0x270)
    return [struct.unpack("<BxHIq", bytes(e.uc.mem_read(seq + 0x70 + 16 * i, 16))) for i in range(n)]


def tick(seq, limit, a3=7, a5=0x55):
    e.w32(STACK, a5)
    e.uc.mem_write(STACK + 8, struct.pack("<q", limit))
    e.call(e.sym["ratchet_tick"], STATE, seq, CLOCK, a3)


e.uc.mem_write(SEQ_R + 0x70, bytes(0x204))
tick(SEQ_R, 10100)
check("a block ending at 10100: no hit due yet", played == [] and len(hits()) == 3)
tick(SEQ_R, 10130)
check("block to 10130: the hit at 10120 plays at sample 120 (voice, velocity 90, chan 3, 5th arg)",
      played == [(0xABC, 90, 120, 3, 0x55)], played)
check("... its note-off booked: chan 3, voice, at 10120 + 120", offs(SEQ_R) == [(1, 3, 0xABC, 10240)], offs(SEQ_R))
check("... and it is gone from the pending list (2 left, hits_used 2)", len(hits()) == 2 and e.r32(STATE + 2568) == 2)
played.clear()
tick(SEQ_R, 10250)
check("block to 10250: the note still sounding (off at 10240) is cut first, then the hit at 10240 plays",
      cut == [(0xABC, 7, 3, 0x55)] and played == [(0xABC, 90, 240, 3, 0x55)], (cut, played))
check("... the table holds the new hit's note-off only", offs(SEQ_R) == [(1, 3, 0xABC, 10360)], offs(SEQ_R))
played.clear()
tick(SEQ_R, 10360 + 481)
check("a hit left more than 480 ticks behind (the transport stopped): dropped, not played", played == [] and hits() == [])
check("hits_used back to 0", e.r32(STATE + 2568) == 0)
duty(SEQ_R, 0.5)
frame(3, 240)                                    # 480 ticks at Duty 50 %: the player gives 240
e.call(e.sym["seqmod_ratchet_note"], SEQ_R, 0xABC, FRAME)
check("Duty 50 %, ratchet 3 on 480: hits 160 apart, each 80 long",
      struct.unpack("<q", bytes(e.uc.mem_read(FRAME + 0x10, 8)))[0] == 80
      and [(h[2], h[3]) for h in hits()] == [(10160, 80), (10320, 80)], hits())
tick(SEQ_R, 10000 + 481 + 400)
duty(SEQ_R, 1.0)
frame(1, 480)
e.call(e.sym["seqmod_ratchet_note"], SEQ_R, 0xABC, FRAME)
check("ratchet 1 (and 0): a plain note, nothing booked", hits() == [] and struct.unpack("<q", bytes(e.uc.mem_read(FRAME + 0x10, 8)))[0] == 480)
frame(12, 480)
e.call(e.sym["seqmod_ratchet_note"], SEQ_R, 0xABC, FRAME)
check("ratchet 12 is taken as 8", len(hits()) == 7, len(hits()))
tick(SEQ_R, 10000 + 481 + 960)
frame(4, 480, typ=2)
e.call(e.sym["seqmod_ratchet_note"], SEQ_R, 0xABC, FRAME)
check("not a note (automation): nothing", hits() == [])
e.uc.mem_write(0x2405FFD0, bytes(4))             # bank 2 not live: the wrappers do nothing
frame(4, 480)
e.call(e.sym["seqmod_ratchet_note"], SEQ_R, 0xABC, FRAME)
check("bank 2 not live: a ratchet note plays as one plain note", hits() == [] and
      struct.unpack("<q", bytes(e.uc.mem_read(FRAME + 0x10, 8)))[0] == 480)
e.meter_up()
for a in (0x0805CEF4, 0x0805D070, 0x08069C64, 0x08069C44):
    del e.stubs[a]
# the patch sites
check("note player entry @0x0805d1d8 goes to seqmod_ratchet_tick_thunk",
      at(0x0805D1D8, 4) == bw(0x0805D1D8, e.sym["seqmod_ratchet_tick_thunk"]))
check("note-on time @0x0805d40a calls seqmod_ratchet_on_thunk", at(0x0805D40A, 4) == bl(0x0805D40A, e.sym["seqmod_ratchet_on_thunk"]))
check("loader add-event @0x08095cb6 calls seqmod_ratchet_load_thunk",
      at(0x08095CB6, 4) == bl(0x08095CB6, e.sym["seqmod_ratchet_load_thunk"]))
# the entry thunk: nothing pending, so straight back into the player with its arguments and the push done
sp = STACK - 0x200
e.w32(sp, 0x55)
for reg, v in ((UC_ARM_REG_R0, SEQ_R), (UC_ARM_REG_R1, CLOCK), (UC_ARM_REG_R2, 7), (UC_ARM_REG_R3, 9),
               (UC_ARM_REG_SP, sp), (UC_ARM_REG_R4, 0x44), (UC_ARM_REG_LR, 0x0805D9A9)):
    e.uc.reg_write(reg, v)
e.uc.emu_start(e.sym["seqmod_ratchet_tick_thunk"] | 1, 0x0805D1DC, count=200_000_000)   # b2_live re-scans bank 2 after meter_up
check("tick thunk: on at 0x0805d1dc with r0 - r3 as given, the push done (r4 and lr on the stack)",
      e.uc.reg_read(UC_ARM_REG_PC) == 0x0805D1DC and [e.uc.reg_read(r) for r in (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
      UC_ARM_REG_R3)] == [SEQ_R, CLOCK, 7, 9] and e.uc.reg_read(UC_ARM_REG_SP) == sp - 36
      and e.r32(sp - 36) == 0x44 and e.r32(sp - 4) == 0x0805D9A9, (hex(e.uc.reg_read(UC_ARM_REG_PC)), [hex(e.uc.reg_read(r)) for r in (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP)], hex(sp), hex(e.r32(sp - 36)), hex(e.r32(sp - 4) & 0xffffffff)))
# the loader: a note's ratchet attribute (find / parse stubbed: attribute 0x777 holds the value)
EV = 0x24074000
attr = {"v": None}
e.stub(0x0804A4C4, lambda: e.ret(0x777 if attr["v"] is not None and e.cstr(e.arg(1)) == "ratchet" else 0))
e.stub(0x0804A03C, lambda: (e.w32(e.arg(1), attr["v"]), e.ret(0)))


def load(typ, v):
    attr["v"] = v
    e.uc.mem_write(EV, bytes([typ]) + bytes(0x17))
    e.call(e.sym["seqmod_ratchet_load"], EV, 0x1234)
    return struct.unpack("<H", bytes(e.uc.mem_read(EV + 0x14, 2)))[0]


check("load: ratchet=\"4\" on a note -> 4 in +0x14", load(1, 4) == 4)
check("load: no attribute -> 0; ratchet=\"1\" -> 0; ratchet=\"20\" -> 8",
      (load(1, None), load(1, 1), load(1, 20)) == (0, 0, 8))
check("load: not a note -> untouched", load(2, 4) == 0)
del e.stubs[0x0804A4C4], e.stubs[0x0804A03C]

# no SDRAM block (the boot hook did not run): stock
e.w32(0x38800F74, 0)
check("no block: stock's ticks, ratio ignored", ticks(SEQ_B, 960) == 960)
check("no block: set refused", set_ratio(SEQ_B, 5, 4) == 0)
msg(SEQ_B, P_N, 3)
check("no block: a Ratio message changes nothing", ticks(SEQ_B, 960) == 960)

print(f"\n{fails} failure(s)")
sys.exit(1 if fails else 0)
