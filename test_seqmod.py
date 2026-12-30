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
    UC_ARM_REG_R11, UC_ARM_REG_SP, UC_ARM_REG_R3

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
P_PGM, P_BANK, P_DIR, P_RFMT = 0x187, 0x18A, 0x18B, 0x192
P_MSEQ, P_MPAT, P_CIRCLE = 0x181, 0x182, 0x183          # SEQ 0i: the Mode Matrix's master and circle
P_HOLD, P_ROLE = 0x165, 0x163                    # SEQ 0g: the SEQS page's holds (engine only), the Mode Matrix's role
ROLES = ["None", "Stabs", "Bass", "Melody", "Perc", "Kick", "Snare", "Hihat", "Clap", "Acid", "Pad", "Drone", "Glitch"]   # index 1 was "Chords" until GEN Follow (saved as the number, so old files are unaffected)
ROWS = [0x14E, 0x14F, 0x150, 0x151, 0x152, 0x153, 0x154, 0x155, 0x156, 0x157, 0x158, 0x159, 0x15A, 0x15B, 0x15F, 0x160]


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


def set_val(seq, slot, param, v):
    e.call(e.sym["seqmod_set"], seq, slot, param, v)
    return r0()


def set_ratio(seq, n, d, slot=0):                # 0c.6: per pattern slot; these lanes play slot 0
    return set_val(seq, slot, P_N, n) and set_val(seq, slot, P_D, d)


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
check("out-of-range ratio clamped to 1 .. 16 (0:3 -> 1:3 = 720, 17:1 -> 16:1 = 15)",
      set_ratio(SEQ_A, 0, 3) and ticks(SEQ_A, 240) == 720 and set_ratio(SEQ_A, 17, 1) and ticks(SEQ_A, 240) == 15)
set_ratio(SEQ_A, 1, 1)
# 0c.6: per pattern slot. The ratio used is the PLAYING slot's (seq + 0xc20 -> seq + 0x320 + slot x 0x48)
SEQ_S = 0x24067000
set_ratio(SEQ_S, 5, 4, slot=1)
e.w32(SEQ_S + 0xC20, SEQ_S + 0x320)
check("ratio on pattern slot 1, slot 0 playing: stock (240)", ticks(SEQ_S, 240) == 240)
e.w32(SEQ_S + 0xC20, SEQ_S + 0x320 + 0x48)
check("... slot 1 playing: 5:4 (192)", ticks(SEQ_S, 240) == 192, ticks(SEQ_S, 240))
set_ratio(SEQ_S, 3, 2, slot=0)
e.w32(SEQ_S + 0xC20, SEQ_S + 0x320)
check("... slot 0 with its own 3:2 (160), slot 1 keeps 5:4", ticks(SEQ_S, 240) == 160 and (
      e.w32(SEQ_S + 0xC20, SEQ_S + 0x368) or ticks(SEQ_S, 240) == 192))
set_val(SEQ_S, 1, P_PGM, 7)
set_ratio(SEQ_S, 1, 1, slot=1)
check("an entry at 1:1 with a program is kept (slot 1 still found)", ticks(SEQ_S, 240) == 240 and set_val(SEQ_S, 1, P_PGM, 0))
set_ratio(SEQ_S, 1, 1, slot=0)
e.w32(SEQ_S + 0xC20, 0)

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
    check(f"{name} Seq tab: Duty, Quant, Launch, Realign, Step Mode, {tail:#x}, end (Ratio moved to the pattern tabs)",
          ids == (0x49, 0x46, P_L, P_R, 0x88, tail, 0, 0, 0), [hex(i) for i in ids])
ids = struct.unpack("<8H", at(0x080EEE98, 16))
check("pattern tabs A - D: Step Len, Ratio N, Ratio D, Step Count, Direction, PGM, Bank, end",
      ids == (0x85, P_N, P_D, P_COUNT, P_DIR, P_PGM, P_BANK, 0), [hex(i) for i in ids])
ARP = [(0x16D, 1, "arp", 0), (0x195, 13, "arptype", 0), (0x196, 14, "arpspd", 10), (0x13D, 3, "arpoct", 0),
       (0x1F1, 127, "arpgate", 64), (0x179, 7, "arpratch", 0), (0x17D, 10, "arpchance", 10)]   # SEQ 0n: id, max, xml, default
regs.clear()
lists.clear()
e.call(e.sym["seqmod_register"], 0x24050000)
check("registered: Ratio N / D 1..16 (labels swapped, seqfix 0dfd41f), PGM 0..128, Bank 0..128, the ratio marker 0..1, the Event editor's REP: 1..8",
      [r[:5] for r in regs] == [(P_N, 1, "Ratio D:", 1, 16), (P_D, 1, "Ratio N:", 1, 16),   # labels swapped by seqfix 0dfd41f; params unchanged
                                (P_PGM, 1, "PGM:", 0, 128),
                                (P_BANK, 1, "Bank:", 0, 128), (P_RFMT, 1, "RFmt:", 0, 1), (P_MSEQ, 1, "Master Seq:", 1, 16),
                                (0x193, 1, "REP:", 1, 8)] + [(p, 1, "Arp:", 0, m) for p, m, _x, _d in ARP]
      + [(0x17A, 1, "drum", 0, 3), (0x19A, 1, "drum", 0, 0xFFFFFFF), (0x19C, 1, "drum", 0, 0xFFFFFFF)],                  # batch 7: Drum mode's flag, 1 Drum, 2 Euclid Pads (drum.h P_DRUM)
      regs)
check("xml names", [e.cstr(r[5]) for r in regs] == ["rationum", "ratioden", "pgm", "bank", "ratiopat", "mastseq", "ratchetui"]
      + [x for _p, _m, x, _d in ARP] + ["drum", "drumlen", "drumlenb"])
check("registered: Launch: Bar / Step / Cycle / Continue (launchmode), Realign: Off .. 16 bars (realign)",
      lists == [(P_L, "Launch:", ["Bar", "Step", "Cycle", "Continue"], "launchmode"),
                (P_R, "Realign:", ["Off", "1 bar", "2 bars", "4 bars", "8 bars", "16 bars"], "realign"),
                (P_DIR, "Direction:", ["Forward", "Reverse", "Ping-Pong", "Random"], "direction"),
                (P_ROLE, "Role:", ROLES, "role"), (P_MPAT, "Master Pat:", ["A", "B", "C", "D"], "mastpat"),
                (P_CIRCLE, "Circle:", ["Off", "4th", "5th"], "circle")]
      + [(r, f"Seq {i + 1}:", ROLES, f"mmrow{i + 1}") for i, r in enumerate(ROWS)], lists)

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
check("defaults: stock's 0x7a = 0, then Ratio 1:1, Launch Bar, Realign Off, PGM / Bank none, Forward, marker 0, no role, master Seq 1 A, circle Off",
      e.r16(s0 + 0xA) == 23 and [get(s0, p) for p in (0x7A, P_N, P_D, P_L, P_R, P_PGM, P_BANK, P_DIR, P_RFMT, P_ROLE,
                                                      P_MSEQ, P_MPAT, P_CIRCLE)]
      == [0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0])
check("defaults (SEQ 0n): the arp Off, Up, 1/16, no octaves, gate 64, no ratchets, chance 100 %",
      [get(s0, p) for p, _m, _x, _d in ARP] == [d for _p, _m, _x, d in ARP], [get(s0, p) for p, _m, _x, _d in ARP])
# SEQ 0n.1: the arp is per sequence, so only pattern A's store holds it (a project saves 7 x 3 fewer attributes a
# sequence); a store the app's sequence grid does not hold (as STORE0 above) keeps them all
SEQ_ST = 0x24021C88 + 1 * 0x370 + 2 * 0xB0       # Seq row 1, col 2 (FUN_08097ce8: + pattern x 0x2c)
keep = bytes(e.uc.mem_read(SEQ_ST, 4 * 0x2C))
counts = []
for k in range(4):
    st = SEQ_ST + k * 0x2C
    e.uc.mem_write(st, bytes(0x2C))
    e.w32(st + 4, ITEMS + 0x2000 + k * 0x400)
    e.uc.mem_write(st + 0xA, struct.pack("<HH", 0, 64))
    e.call(e.sym["seqmod_defaults"], st, 0x7A, 0)
    counts.append(e.r16(st + 0xA))
check("pattern A's store gets the arp's 7 and Drum's flag (23 entries), B - D's only the 15 others", counts == [23, 15, 15, 15], counts)
check("... pattern A's arp defaults as above", [get(SEQ_ST, p) for p, _m, _x, _d in ARP] == [d for _p, _m, _x, d in ARP])
e.uc.mem_write(SEQ_ST, keep)

# ---- the engine thunk: entered by the b.w at 0x0805ed64 with r2 = param, r5 = seq, the value at [sp + 0x28] ----
check("engine loop @0x0805ed64 branches to seqmod_msg_thunk (+ nop)",
      at(0x0805ED64, 6) == bw(0x0805ED64, e.sym["seqmod_msg_thunk"]) + b"\x00\xbf")


def msg(seq, param, value, slot=0, layer=0):
    sp = STACK - 0x100
    e.uc.mem_write(sp + 0x28, struct.pack("<iH", value, layer))
    e.uc.reg_write(UC_ARM_REG_R3, slot)           # the slot the loop's search found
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
msg(SEQ_S, P_N, 3, slot=1, layer=1)
msg(SEQ_S, P_D, 2, slot=1, layer=1)
e.w32(SEQ_S + 0xC20, SEQ_S + 0x368)
check("0c.6: a Ratio message for pattern B (slot 1) sets slot 1's ratio: 3:2 = 160 while it plays",
      ticks(SEQ_S, 240) == 160, ticks(SEQ_S, 240))
e.w32(SEQ_S + 0xC20, SEQ_S + 0x320)
check("... and not slot 0's", ticks(SEQ_S, 240) == 240)
msg(SEQ_S, P_N, 1, slot=1, layer=1)
msg(SEQ_S, P_D, 1, slot=1, layer=1)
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
    """the ratio n:d on the pattern being edited (0c.6), 1:1 on the others"""
    make_store(0, [(0x85, 10), (P_COUNT, counts[0]), (P_LAYER, editing), (P_N, n if editing == 0 else 1),
                   (P_D, d if editing == 0 else 1), (P_RFMT, 0)])
    for k in (1, 2, 3):
        make_store(k, [(0x85, 10), (P_COUNT, counts[k]), (P_LAYER, 0), (P_N, n if k == editing else 1),
                       (P_D, d if k == editing else 1), (P_RFMT, 0)])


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
check("0c.6: a Ratio N edit goes to the pattern being edited (3, layer 2), as Step Len does", (lay, val) == (2, 5))
check("Ratio N 5 (D 1) on pattern 3: only its Step Count re-snaps, 13 -> 10", counts() == [16, 16, 10, 3], counts())
check("... sent to the engine for that layer only: (engine, cell 0x10203, 0x86, 10, 0, 2)",
      sent == [(0x2400A9C0, 0x10203, P_COUNT, 10, 0, 2)], [tuple(hex(x) for x in s) for s in sent])
check("... and the cell is marked per pattern (P_RFMT = 1 in pattern A's store)", get(STORE0, P_RFMT) == 1)
layout(6, 1, [16, 16, 16, 16], 0)
ui(P_D, 4)
check("Ratio D 4 with N 6 (3:2) on pattern 1: its count snaps to 15, the others stay", counts() == [15, 16, 16, 16], counts())
layout(4, 1, [16, 13, 16, 16], 0)
ui(P_D, 4)
check("Ratio D 4 with N 4 (4:4): no snapping, nothing sent", counts() == [16, 13, 16, 16] and not sent)
layout(5, 4, [16, 16, 16, 16], 1)
check("Step Count 13 (down from 16) on pattern 2 snaps to pattern 2's own 5:4: 10", ui(P_COUNT, 13) == (1, 10))
layout(1, 1, [16, 16, 16, 16], 3)
check("PGM / Bank / Direction edits: the pattern being edited (4), value as given",
      (ui(P_PGM, 12), ui(P_BANK, 3), ui(P_DIR, 2)) == ((3, 12), (3, 3), (3, 2)))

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
from unicorn.arm_const import UC_ARM_REG_R3, UC_ARM_REG_R4, UC_ARM_REG_R6, UC_ARM_REG_R8, UC_ARM_REG_IP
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
check("Role, Master Seq / Pat, Circle edits: the matrix's pattern (none made ready yet: A), not the one being edited",
      [ui(p, v) for p, v in ((P_ROLE, 4), (P_MSEQ, 9), (P_MPAT, 3), (P_CIRCLE, 2))] == [(0, 4), (0, 9), (0, 3), (0, 2)])
SPB = BLOCK + 0x56800 + 0x42110                 # seqpage.c's block: magic, the matrix's pattern at + 5821 (SEQ 0k)
e.w32(SPB, 0x53514730)
e.uc.mem_write(SPB + 5821, bytes([1]))
check("... the matrix showing B: they go to pattern B's store (layer 1), although pattern 3 is being edited",
      [ui(p, v) for p, v in ((P_ROLE, 4), (P_MSEQ, 9), (P_MPAT, 3), (P_CIRCLE, 2))] == [(1, 4), (1, 9), (1, 3), (1, 2)])
check("... Launch still layer 0", ui(P_L, 2) == (0, 2))
check("the arp's settings (SEQ 0n): one per sequence, layer 0 (pattern A's store) whatever is edited or shown",
      [ui(p, 3) for p, _m, _x, _d in ARP] == [(0, 3)] * len(ARP))
e.uc.mem_write(SPB, bytes(0x2000))


def lane_arp(seq):                               # the lane record's arp[7] (seqmod.h: + 44 in a 56-byte lane, the lanes from + 776)
    for i in range(32):
        if e.r32(BLOCK + 0x56800 + 0x3E110 + 776 + 56 * i) == seq:
            return list(e.uc.mem_read(BLOCK + 0x56800 + 0x3E110 + 776 + 56 * i + 44, 7))
    return None


SEQ_A = 0x24067000
msg(SEQ_A, 0x195, 5)
check("arp message: a new lane gets the strip's defaults, then the type set (Off, 5, 1/16, 0, 64, 0, 100 %)",
      lane_arp(SEQ_A) == [0, 5, 10, 0, 64, 0, 10], lane_arp(SEQ_A))
for (p, _m, _x, _d), v in zip(ARP, (1, 13, 3, 2, 100, 7, 4)):
    msg(SEQ_A, p, v)
check("arp messages: every setting lands in its own byte", lane_arp(SEQ_A) == [1, 13, 3, 2, 100, 7, 4], lane_arp(SEQ_A))
msg(SEQ_A, 0x195, 40)
msg(SEQ_A, 0x13D, -1)
check("out of range: the default (type Up, no octaves)", lane_arp(SEQ_A)[1] == 0 and lane_arp(SEQ_A)[3] == 0, lane_arp(SEQ_A))
msg(SEQ_A, 0x16D, 0, layer=2)
check("an arp message for pattern C's store is not the sequence's: ignored (arp still On)", lane_arp(SEQ_A)[0] == 1)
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


shown = {"m": None}


def enter(idx, t, count, ctx=0, seq=None):
    e.w32(STACK, count)                          # the 5th argument: e.call starts with sp = STACK
    e.w32(STACK + 4, ctx)                        # the 6th (0c.6): the player's engine context
    e.call(e.sym["seqmod_step_enter"], seq or SEQ_E, idx, t & 0xFFFFFFFF, t >> 32)
    k, shown["m"] = r0() & 0xFFFF, r0() >> 16       # 0c.7: the step to play | the step the cursor shows << 16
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
check("0c.7: Forward, the cursor shows the player's own step", shown["m"] == 5, shown)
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
check("0c.7 thunk: ip = 0x5e000000 | the step the cursor shows (5, Forward)",
      e.uc.reg_read(UC_ARM_REG_IP) == 0x5E000005, hex(e.uc.reg_read(UC_ARM_REG_IP)))

# ---- SEQ 0c.6: PGM / Bank as a pattern starts (seqcore_step_enter with the player's engine context) ----
posted = []
e.stub(0x0804F504, lambda: posted.append((e.arg(0), struct.unpack("<6I", bytes(e.uc.mem_read(e.arg(1), 24))))))
CTX, Q = 0x24050000, 0x24050000 + 0x15238
base["ticks"] = 240
lane(SEQ_E, 1, 1, 4, -1)
notes([0, 960, 1920, 2880])                      # steps 0 .. 3
e.uc.mem_write(SEQ_E + 0x44, b"\x01")           # MIDI Out on
e.uc.mem_write(SEQ_E + 0x68, b"\x01\x03")       # port 1, channel 4 (3)
set_val(SEQ_E, 0, P_PGM, 5)
set_val(SEQ_E, 0, P_BANK, 2)
posted.clear()
enter(0, 0, 4, CTX)
check("a start with PGM 5 / Bank 2: CC 0 = bank 1 (value 1 << 7, stock's CC 0x53) then the program 4 (0x55)",
      posted == [(Q, (0x53, 0, 1, 3, 0, 1 << 7)), (Q, (0x55, 0, 1, 3, 4, 0))], posted)
posted.clear()
for i, t in ((1, 240), (2, 480), (3, 720), (0, 960), (1, 1200)):
    enter(i, t, 4, CTX)
check("the steps after it and the loop coming round: nothing more", not posted, posted)
enter(0, 0, 4, CTX)
check("a restart (time back to 0): sent again", len(posted) == 2, posted)
posted.clear()
enter(1, 240, 4, CTX)
enter(0, 240 * 40, 4, CTX)
check("a gap of more than two steps (stopped, launched again): sent again", len(posted) == 2, posted)
posted.clear()
e.w32(SEQ_E + 0xC20, SEQ_E + 0x368)              # pattern B (slot 1): no program there
enter(1, 240 * 41, 4, CTX)
check("pattern B starts, no program on it: nothing", not posted, posted)
e.w32(SEQ_E + 0xC20, PAT_E)
enter(2, 240 * 42, 4, CTX)
check("... back to A: a start again, sent", len(posted) == 2, posted)
posted.clear()
set_val(SEQ_E, 0, P_BANK, 0)
enter(0, 0, 4, CTX)
check("Bank none: only the program", [m[1][0] for m in posted] == [0x55], posted)
posted.clear()
e.uc.mem_write(SEQ_E + 0x44, b"\x00")
enter(0, 240 * 100, 4, CTX)
enter(0, 0, 4, CTX)
check("MIDI Out off: nothing", not posted, posted)
e.uc.mem_write(SEQ_E + 0x44, b"\x01")
enter(0, 240 * 100, 4, 0)
check("no engine context: nothing (and no fault)", not posted)
set_val(SEQ_E, 0, P_PGM, 0)
del e.stubs[0x0804F504]

# the program change itself: the dispatcher's table entry for 0x55, and its case run on a real builder
check("MIDI dispatcher table entry 0x55 (@0x0804d040) -> seqmod_pgm_case",
      struct.unpack("<I", at(0x0804D040, 4))[0] == e.sym["seqmod_pgm_case"] | 1)
BUF, OWN = 0x24051000, 0x24052000
sends = []
e.stub(0x08044A0E, lambda: sends.append((e.arg(0), bytes(e.uc.mem_read(e.arg(1), 5)), e.arg(2), e.arg(3))))
from unicorn.arm_const import UC_ARM_REG_R8


def dispatch(entry, words):
    e.uc.mem_write(BUF, bytes(8))
    e.uc.mem_write(OWN + 0x68B, b"\x11\x00\x22")
    sp = STACK - 0x200
    e.uc.mem_write(sp + 0x48, struct.pack("<6I", *words))
    for reg, v in ((UC_ARM_REG_SP, sp), (UC_ARM_REG_R8, BUF), (UC_ARM_REG_R7, OWN)):
        e.uc.reg_write(reg, v)
    sends.clear()
    e.uc.emu_start(entry | 1, 0x0804D008, count=100_000)
    return e.uc.reg_read(UC_ARM_REG_PC), list(sends), e.uc.reg_read(UC_ARM_REG_SP) == sp


pc, out, sp_ok = dispatch(e.sym["seqmod_pgm_case"], (0x55, 0, 1, 5, 9, 0))
check("pgm case: C5 09 (2 bytes) to the MIDI port 0x24002e88 with the dispatcher's flags, then on to 0x0804d008",
      pc == 0x0804D008 and sp_ok and out == [(0x24002E88, bytes([0xC5, 9, 0, 0, 2]), 0x11, 0x22)], (hex(pc), out))
pc, out, sp_ok = dispatch(0x0804CFCC, (0x53, 0, 1, 5, 0, 2 << 7))
check("stock's CC case with what the bank sends (controller 0, value 2 << 7): B5 00 02",
      pc == 0x0804D008 and out and out[0][1][:3] == bytes([0xB5, 0, 2]) and out[0][1][4] == 3, (hex(pc), out))
del e.stubs[0x08044A0E]

# ---- SEQ 0c.6: Direction (the mapped step's notes; the player's own index goes on forward) ----
lane(SEQ_E, 1, 1, 4, -1)
notes([0, 960, 1920, 2880])
set_val(SEQ_E, 0, P_DIR, 1)


def mapped(idx, t, cursor=True):
    k, b0, n = enter(idx, t, 4)
    if cursor:                                   # 0c.7: the cursor shows the step whose notes play
        assert shown["m"] == (t - b0) // 240, (shown, t, b0)
    return k, (t - b0) // 240, n


enter(3, 0, 4)                                   # a start
check("Reverse: index 0 plays step 3's notes (loop start t - 3 steps, pointer 3), the index stays 0",
      mapped(0, 3840) == (0, 3, 3), mapped(0, 3840))
check("Reverse: index 1 -> step 2, index 3 -> step 0", (mapped(1, 4080), mapped(3, 4560)) == ((1, 2, 2), (3, 0, 0)))
set_val(SEQ_E, 0, P_DIR, 2)
enter(0, 0, 4)                                   # a restart: the walk starts again
walk = [mapped(i % 4, 240 * i)[1] for i in range(1, 9)]
check("Ping-Pong over 4 steps: 0 1 2 3 2 1 0 1 2 (no step twice at the ends)", [0] + walk == [0, 1, 2, 3, 2, 1, 0, 1, 2],
      [0] + walk)
set_val(SEQ_E, 0, P_DIR, 3)
rand = [mapped(i % 4, 240 * (20 + i))[1] for i in range(24)]
check("Random: every step one of 0 .. 3, and not always the same", all(0 <= m < 4 for m in rand) and len(set(rand)) > 1,
      rand)
set_val(SEQ_E, 0, P_DIR, 0)
check("0g: back to Forward, its first step is laid at its own index (loop start t - 1 step, notes from step 1 on)",
      enter(1, 240 * 50, 4) == (1, 240 * 49, 1), enter(1, 240 * 50, 4))
e.w32(PAT_E + 0x14, 0)
check("back to Forward: the next, a plain step, is not re-laid", enter(2, 240 * 51, 4)[0] == 2 and e.r32(PAT_E + 0x14) == 0)
check("... and the cursor shows the player's step again", shown["m"] == 2, shown)

# ---- SEQ 0g: the SEQS page's holds (P_HOLD from the app, kept per lane, never in the ratio entries) ----
base["ticks"] = 240
lane(SEQ_E, 1, 1, 4, -1)
msg(SEQ_E, P_HOLD, 1)
check("Double held: the step is half as long (240 -> 120)", ticks(SEQ_E, 240) == 120, ticks(SEQ_E, 240))
msg(SEQ_E, P_HOLD, 2)
check("Half held: twice as long (480)", ticks(SEQ_E, 240) == 480, ticks(SEQ_E, 240))
msg(SEQ_E, P_HOLD, 3)
check("both held: as it was (240)", ticks(SEQ_E, 240) == 240)
set_ratio(SEQ_E, 3, 4)
msg(SEQ_E, P_HOLD, 1)
check("Double on 3:4 (320): 6:4 = 160", ticks(SEQ_E, 240) == 160, ticks(SEQ_E, 240))
msg(SEQ_E, P_HOLD, 0)
check("let go: 3:4 again, exactly (320)", ticks(SEQ_E, 240) == 320, ticks(SEQ_E, 240))
set_ratio(SEQ_E, 1, 1)
lane(SEQ_E, 1, 1, 4, -1)
enter(0, 0, 4)
enter(1, 240, 4)
msg(SEQ_E, P_HOLD, 1)
enter(2, 480, 4)
for i, t in ((3, 600), (0, 720), (1, 840)):      # three steps at x2: 120 apart, the lane ahead of the bar
    enter(i, t, 4)
msg(SEQ_E, P_HOLD, 0)
k, b0, n = enter(2, 960, 4)
check("Double let go while running: the next step goes back in phase (960 / 240 = step 4 -> 0 of 4)",
      k == 0 and b0 == 960, (k, b0, n))
check("... once: the step after is a plain one", enter(1, 1200, 4)[0] == 1)
msg(SEQ_E, P_HOLD, 1)
msg(SEQ_E, P_HOLD, 0)
k, b0, n = enter(3, 240 * 400, 4)
check("let go on a stopped lane (no step for a long time): no jump, the step is the player's own", k == 3, (k, b0, n))
lane(SEQ_E, 1, 1, 4, -1)
enter(0, 0, 4)
msg(SEQ_E, P_HOLD, 4)
rand = [enter(i % 4, 240 * (1 + i), 4) and shown["m"] for i in range(24)]
check("Random held: the cursor goes anywhere (Direction Random), and the player's index goes on as its own",
      len(set(rand)) > 1 and all(0 <= m < 4 for m in rand), rand)
msg(SEQ_E, P_HOLD, 0)
check("Random let go: Forward again, the step laid at its own index", enter(1, 240 * 25, 4) == (1, 240 * 24, 1)
      and shown["m"] == 1, (enter(1, 240 * 25, 4), shown))
check("a hold never touches the ratio entries (Ratio / PGM / Direction): none for this lane",
      all(e.r32(0xC0000000 + 0x56800 + 0x3E110 + 4 + 12 * i) != SEQ_E for i in range(64)))

# ---- SEQ 0c.7: the step's own call (FUN_0805cda0: seq + 0x20 and the cursor message) gets the shown step ----
check("step call @0x0805dddc -> seqmod_play_thunk", at(0x0805DDDC, 4) == bl(0x0805DDDC, e.sym["seqmod_play_thunk"]))
got = []


def fake_step():
    sp_ = e.uc.reg_read(UC_ARM_REG_SP)
    got.append((e.arg(0), e.arg(1), e.arg(2), e.arg(3), e.r32(sp_), sp_ % 8))
    e.w32(e.arg(0) + 0x20, e.arg(2))             # as stock: the step into seq + 0x20


e.stub(0x0805CDA0, fake_step)


def step_call(k, ip):
    got.clear()
    e.w32(STACK, 0xC0FFEE)                       # the 5th argument, as the player stores it at [sp]
    e.uc.reg_write(UC_ARM_REG_IP, ip)
    e.call(e.sym["seqmod_play_thunk"], SEQ_E, 0x1111, k, 0x3333)
    return got, e.r32(SEQ_E + 0x20)


g, c = step_call(1, 0x5E000002)
check("tagged: the step call gets step 2 (and seq, r1, r3, the 5th argument as they came, sp 8-aligned); "
      "seq + 0x20 back to the player's 1 after it", g == [(SEQ_E, 0x1111, 2, 0x3333, 0xC0FFEE, 0)] and c == 1, (g, c))
g, c = step_call(7, 0x12345678)
check("no tag: as stock (step 7)", g == [(SEQ_E, 0x1111, 7, 0x3333, 0xC0FFEE, 0)] and c == 7, (g, c))
del e.stubs[0x0805CDA0]

# ---- SEQ 0c.6: a project from before keeps its ratio on every pattern (seqmod_migrate, at the upload's start) ----
check("upload loop @0x0809cc84 calls seqmod_load_thunk", at(0x0809CC84, 4) == bl(0x0809CC84, e.sym["seqmod_load_thunk"]))
APPC = 0x24020088 + 0x1C00


def cell_stores(r, c, ratios, mark):
    s0 = APPC + r * 0x370 + c * 0xB0
    for k, (n, d) in enumerate(ratios):
        items = 0x24053000 + (r * 5 + c) * 0x200 + k * 0x80
        e.uc.mem_write(s0 + k * 0x2C, bytes(0x2C))
        e.w32(s0 + k * 0x2C + 4, items)
        ent = [(P_N, n), (P_D, d), (P_RFMT, mark if k == 0 else 0)]
        e.uc.mem_write(s0 + k * 0x2C + 0xA, struct.pack("<HH", len(ent), 64))
        for i, (p_, v) in enumerate(ent):
            e.uc.mem_write(items + 8 * i, struct.pack("<HHi", p_, 0, v))
    return s0


old = cell_stores(0, 0, [(5, 4), (1, 1), (1, 1), (1, 1)], 0)
new = cell_stores(1, 2, [(3, 2), (1, 1), (1, 1), (1, 1)], 1)
plain = cell_stores(2, 1, [(1, 1)] * 4, 0)
e.uc.reg_write(UC_ARM_REG_R10, 0x1234)
e.call(e.sym["seqmod_load_thunk"])
check("load thunk: sl = 0 after it (the instruction it replaced)", e.uc.reg_read(UC_ARM_REG_R10) == 0)
check("an old project's 5:4 on A is copied to B - D, and the cell marked",
      [(get(old + k * 0x2C, P_N), get(old + k * 0x2C, P_D)) for k in range(4)] == [(5, 4)] * 4 and get(old, P_RFMT) == 1)
check("a cell already per pattern (marked): B - D left at 1:1",
      [(get(new + k * 0x2C, P_N), get(new + k * 0x2C, P_D)) for k in range(4)] == [(3, 2)] + [(1, 1)] * 3)
check("a 1:1 cell: nothing copied, marked", get(plain + 0x2C, P_N) == 1 and get(plain, P_RFMT) == 1)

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
check("bank 2 not live: a step keeps its index", enter(5, 1200, 7)[0] == 5 and shown["m"] == 5, shown)
check("bank 2 not live: nothing in seqcore was called", called == [], called)
for f in ("snap_time", "pattern_time", "launch_time", "step_enter"):
    del e.stubs[e.sym[f"seqcore_{f}"] & ~1]
e.meter_up()
check("bank 2 live again: the snap is back (958 -> 960)", grid(SEQ_E, 240, 137, 958) == 960)
msg(SEQ_E, P_L, 0)

# ---- ratchets (ratchet.c in bank 2; seqmod.c's wrappers and the three thunks in bank 1) ----
STATE = BLOCK + 0x56800 + 0x3E110
HITS_USED = STATE + 776 + 32 * 56               # hits_used: after the magic, ratio[64] x 12, last[32] x 56 (SEQ 0n: + the arp's 7)
HITS = HITS_USED + 8                             # hit[32] x 24 bytes (seqmod.h), 8-aligned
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
check("hits_used = 3", e.r32(HITS_USED) == 3)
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
check("... and it is gone from the pending list (2 left, hits_used 2)", len(hits()) == 2 and e.r32(HITS_USED) == 2)
played.clear()
tick(SEQ_R, 10250)
check("block to 10250: the note still sounding (off at 10240) is cut first, then the hit at 10240 plays",
      cut == [(0xABC, 7, 3, 0x55)] and played == [(0xABC, 90, 240, 3, 0x55)], (cut, played))
check("... the table holds the new hit's note-off only", offs(SEQ_R) == [(1, 3, 0xABC, 10360)], offs(SEQ_R))
played.clear()
tick(SEQ_R, 10360 + 481)
check("a hit left more than 480 ticks behind (the transport stopped): dropped, not played", played == [] and hits() == [])
check("hits_used back to 0", e.r32(HITS_USED) == 0)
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

# ---- SEQ 0n, the arp's playback (arp.c in bank 2; the note-on gate seqmod_arp_noteon_thunk in bank 1) ----
ARPS = BLOCK + 0x56800 + 0x46110
check("arp_note / arp_tick in bank 2", e.sym["arp_note"] >= 0x08100000 and e.sym["arp_tick"] >= 0x08100000)
check("the Step Len beats the arp's SPD reads (0x080eca6c): 1/16 = 0.25, 8 bars = 32, 1/64 = 0.0625",
      [round(struct.unpack("<f", bytes(e.uc.mem_read(0x080ECA6C + 4 * i, 4)))[0], 4) for i in (10, 0, 14)] == [0.25, 32, 0.0625])
check("note-on @0x0805d3ce calls seqmod_arp_noteon_thunk",
      at(0x0805D3CE, 4) == bl(0x0805D3CE, e.sym["seqmod_arp_noteon_thunk"]))
SEQ_ARP = 0x24068000
e.uc.mem_write(ARPS, bytes(0x1800))
lane(SEQ_ARP, 1, 1, 16, 0)
duty(SEQ_ARP, 1.0)


def arp_set(on=1, typ=0, spd=10, oct_=0, gate=64, ratch=0, chance=10):
    for p_, v in zip((0x16D, 0x195, 0x196, 0x13D, 0x1F1, 0x179, 0x17D), (on, typ, spd, oct_, gate, ratch, chance)):
        msg(SEQ_ARP, p_, v)


def arp_reset():
    e.uc.mem_write(ARPS, bytes(0x1800))
    e.uc.mem_write(SEQ_ARP + 0x70, bytes(0x204))
    e.uc.mem_write(HITS - 8, bytes(8 + 24 * 32))
    played.clear()
    cut.clear()


def hold(voices, on=10080, length=1920, vel=90, chan=3):
    for v in voices:
        frame(0, length, on=on, chan=chan, vel=vel)
        e.call(e.sym["seqmod_ratchet_note"], SEQ_ARP, v, FRAME)


def atick(limit, a3=7, a5=0x55):
    e.uc.mem_write(STACK, struct.pack("<iI", a3, a5) + struct.pack("<q", limit))
    e.call(e.sym["arp_tick"], STATE, ARPS, SEQ_ARP, CLOCK, count=20_000_000)


def run_voices(typ, voices, steps, oct_=0, order=None):
    arp_reset()
    arp_set(typ=typ, oct_=oct_)
    hold(order or voices, length=240 * steps + 10)
    out = []
    for j in range(steps):
        atick(10080 + 240 * j + 1)
        out.append([p[0] for p in played])
        played.clear()
    return out


def noteon_gate(seq):
    played.clear()
    e.uc.mem_write(STACK, struct.pack("<II", 3, 0x55))
    e.call(e.sym["seqmod_arp_noteon_thunk"], seq, 60, 90, 12)
    return list(played)


arp_reset()
arp_set(on=0)
check("arp off: the note player's note-on goes on to stock's (all its arguments)", noteon_gate(SEQ_ARP) == [(60, 90, 12, 3, 0x55)])
arp_set(on=1)
check("arp on: no note-on (the arp holds the note)", noteon_gate(SEQ_ARP) == [])
hold([60, 64, 67])
check("three notes at 10080 (1920 long): held by the run, no ratchet hits booked",
      e.r32(ARPS + 4) == 1 and e.r8(ARPS + 8 + 5) == 3 and e.r32(HITS_USED) == 0, (e.r32(ARPS + 4), e.r8(ARPS + 13)))
atick(10050)
check("a block ending before the grid point: nothing yet", played == [])
atick(10100)
check("the block to 10100: Up's first, 60, at sample 80 (velocity 90, chan 3)", played == [(60, 90, 80, 3, 0x55)], played)
check("... its note-off booked: GTE 64 of a 240 step = 120 ticks (10200)", offs(SEQ_ARP) == [(1, 3, 60, 10200)], offs(SEQ_ARP))
played.clear()
atick(10080 + 240 * 4 + 1)
check("the next blocks: 64, 67, 60, 64 (a step every 240)", [p[0] for p in played] == [64, 67, 60, 64]
      and [p[2] for p in played] == [320, 560, 800, 1040], played)
played.clear()
atick(12001)
check("to 12001: the notes end at 12000, the last steps 67 60 64 (11760 the last before)",
      [p[0] for p in played] == [67, 60, 64] and played[-1][2] == 1760, played)
atick(12300)
check("... nothing held: the run is freed", e.r32(ARPS + 4) == 0 and e.r32(ARPS + 8) == 0)

check("Up, OCT 1: 60 64 67 72 76 79 60", run_voices(0, [60, 64, 67], 7, oct_=1) == [[v] for v in (60, 64, 67, 72, 76, 79, 60)])
check("3 Up: 1-2-3, 2-3-1, 3-1-2", run_voices(1, [60, 64, 67], 9) == [[v] for v in (60, 64, 67, 64, 67, 60, 67, 60, 64)])
check("Down: 67 64 60 67", run_voices(2, [60, 64, 67], 4) == [[v] for v in (67, 64, 60, 67)])
check("3 Down: 67 64 60, 64 60 67", run_voices(3, [60, 64, 67], 6) == [[v] for v in (67, 64, 60, 64, 60, 67)])
check("Up/Dn, the ends repeat: 60 64 67 67 64 60 60", run_voices(4, [60, 64, 67], 7) == [[v] for v in (60, 64, 67, 67, 64, 60, 60)])
r = run_voices(5, [60, 64, 67], 12)
check("Random: one held note a step", all(len(x) == 1 and x[0] in (60, 64, 67) for x in r) and len({x[0] for x in r}) > 1, r)
check("Played: in the order they came (67, 60, 64)", run_voices(6, [60, 64, 67], 4, order=[67, 60, 64]) == [[v] for v in (67, 60, 64, 67)])
check("Dn/Up: 67 64 60 60 64 67 67", run_voices(7, [60, 64, 67], 7) == [[v] for v in (67, 64, 60, 60, 64, 67, 67)])
check("Conv: 60 71 64 67", run_voices(8, [60, 64, 67, 71], 4) == [[v] for v in (60, 71, 64, 67)])
check("Diverg: from the middle out, 67 64 71 60", run_voices(9, [60, 64, 67, 71], 4) == [[v] for v in (67, 64, 71, 60)])
check("Thumb: 60 64 60 67 60 71 60", run_voices(10, [60, 64, 67, 71], 7) == [[v] for v in (60, 64, 60, 67, 60, 71, 60)])
check("Pinky: 60 71 64 71 67 71 60", run_voices(11, [60, 64, 67, 71], 7) == [[v] for v in (60, 71, 64, 71, 67, 71, 60)])
r = [x[0] for x in run_voices(12, [60, 64, 67, 71], 16)]
order = [60, 64, 67, 71]
check("Walk: starts low, then a step up or down each time", r[0] == 60 and all(abs(order.index(a) - order.index(b)) == 1
                                                                                for a, b in zip(r, r[1:])), r)
check("Chord, OCT 1: all held, then an octave up", run_voices(13, [60, 64, 67], 3, oct_=1) == [[60, 64, 67], [72, 76, 79], [60, 64, 67]])

arp_reset()
arp_set(ratch=1, chance=10)
hold([60])
atick(10100)
check("Ratch 2 hits, Chance 100 %: the step's note at 60 ticks, a second hit booked at 10200",
      played == [(60, 90, 80, 3, 0x55)] and offs(SEQ_ARP) == [(1, 3, 60, 10140)]
      and hits() == [(SEQ_ARP, 60, 10200, 60, 3, 90)], (played, offs(SEQ_ARP), hits()))
arp_reset()
arp_set(ratch=1, chance=0)
hold([60])
atick(10100)
check("... Chance 0: no second hit", hits() == [] and len(played) == 1)

arp_reset()
arp_set()
hold([60, 64, 67], on=7680 - 240, length=2000)
for j in range(3):
    atick(7680 - 240 + 240 * j + 1)
check("the 2-bar line (7680): the run starts again (60, then 60 64)", [p[0] for p in played] == [60, 60, 64], played)
arp_reset()
arp_set()
hold([60, 64], on=10080)
atick(10080 + 7680 * 2)
check("the clock far past the run (stopped, started elsewhere): freed, nothing played late",
      played == [] and e.r32(ARPS + 4) == 0, played)
arp_reset()
arp_set(spd=11)                                  # 1/16T? the next Step Len after 1/16
abase = round(struct.unpack("<f", bytes(e.uc.mem_read(0x080ECA6C + 44, 4)))[0] * 960)
set_ratio(SEQ_ARP, 3, 2)
hold([60], on=10080, length=4000)
k0 = (2 * 10080 * 3 + abase * 2) // (2 * abase * 2)
tk = [(2 * k * abase * 2 + 3) // 6 for k in range(k0, k0 + 4)]
for t in tk:
    atick(t + 1)
check(f"SPD 11 ({abase} ticks) at Ratio 3:2: steps {abase} x 2/3 apart, each grid point rounded once",
      [p[2] for p in played] == [t - 10000 for t in tk], (abase, tk, played))
set_ratio(SEQ_ARP, 1, 1)
arp_reset()
arp_set()
hold([60])
arp_set(on=0)
atick(10100)
check("the arp switched off: the run goes, nothing played", played == [] and e.r32(ARPS + 4) == 0)

# ---- SEQ 0n stage B: live keys on the Keys screen ----
# SEQ 0n.1: the keys are taken in chord.c's Keys note hooks (app task: where the Keys page calls the engine's note-on
# FUN_0804c61c / note-off FUN_0804c5d4, as note repeat takes its pads), and the arp's notes go into the engine's
# inbox (FUN_080518dc) as the Keys page's own 0x42 / 0x43. 0n took them in the router's pad post (0x0804f884 /
# 0x0804fa44), which a Keys key never reached on the unit: the arp never ran. These tests press keys through
# chord_note_on / chord_note_off, the functions the Keys page's own call sites (0x080a0aa2, 0x0809b78c) reach.
LIVE = ARPS + 4360                               # struct arp_live: behind magic, used, run[8] x 544 (test_layout: 0x1108)
L_RUN = LIVE + 552                               # its arp_run: after arp[7], n, d, clocked, pad, engine, now, s_first, ev[32]
ENGINE, BUFS, KMSG = 0x24074000, 0x24075000, 0x24076800
APPP = 0x24020088                                # what the Keys page passes as the note-on's first argument
SCREEN = 0x24020088 + 0x8CA4
check("0n.1: the router's pad posts are stock's again (@0x0804f884, @0x0804fa44: no arp hooks there)",
      at(0x0804F884, 4) == bl(0x0804F884, 0x0805F32C) and at(0x0804FA44, 4) == bl(0x0804FA44, 0x0805F32C))
check("the Keys page's note-on / note-off calls go to chord.c (@0x080a0aa2, @0x0809b78c), the arp's door",
      at(0x080A0AA2, 4) == bl(0x080A0AA2, e.sym["chord_note_on"]) and at(0x0809B78C, 4) == bl(0x0809B78C, e.sym["chord_note_off"]))
check("the live arp in bank 2", e.sym["arp_keys_note"] >= 0x08100000 and e.sym["arp_live_tick"] >= 0x08100000)
pads = []                                        # the arp's notes: (engine, cmd, offset, pad, note, vel, one, a5)
e.stub(0x080518DC, lambda: pads.append((e.arg(0), *struct.unpack("<B3xIIIIHH", bytes(e.uc.mem_read(e.arg(1), 24)))[:1],
                                        *struct.unpack("<IIIIHH", bytes(e.uc.mem_read(e.arg(1) + 4, 20))))))
stock = []                                       # what still went to the engine the stock way
e.stub(0x0804C61C, lambda: stock.append((2, e.arg(2))))
e.stub(0x0804C5D4, lambda: stock.append((3, e.arg(2))))
clk = {"s": 100000}


def live(on=1, typ=0, spd=10, oct_=0, gate=64, ratch=0, chance=10, n=1, d=1):
    e.uc.mem_write(LIVE, bytes([on, typ, spd, oct_, gate, ratch, chance, n, d]))


def eng(playing=0, bpm=120.0):
    e.uc.mem_write(ENGINE, struct.pack("<q", clk["s"]))
    e.uc.mem_write(ENGINE + 0x18, struct.pack("<f", bpm))
    e.uc.mem_write(ENGINE + 0x38, bytes([playing]))
    e.uc.mem_write(ENGINE + 0x2C68, bytes([0]))


def block(playing=0):                            # one 128-frame block: duck_block's call
    eng(playing)
    e.w32(BUFS + 0xB * 4, 128)
    e.call(e.sym["seqmod_arp_live"], ENGINE, BUFS, count=20_000_000)
    clk["s"] += 128


def key(note, on=True, vel=100, pad=0x0102):     # a Keys key, as the Keys page's call site passes it
    stock.clear()
    e.call(e.sym["chord_note_on" if on else "chord_note_off"], APPP, pad, note, vel, 7, count=20_000_000)
    return list(stock)


def run_blocks(count, playing=0):
    out = []
    for _ in range(count):
        s0 = clk["s"] + 128
        n0 = len(pads)
        block(playing)
        out += [(m[1], m[4], s0 + m[2]) for m in pads[n0:]]   # (cmd, note, sample)
    return out


e.uc.mem_write(ARPS, bytes(0x1800))
e.uc.mem_write(SCREEN, bytes([0x2B]))
live(on=0)
block()
check("arp off: a Keys key goes to the engine the stock way", key(60) == [(2, 60)] and pads == [])
check("... and its key-up", key(60, on=False) == [(3, 60)])
live()
block()
check("arp on, the Keys grid up: the key is the arp's (nothing to the engine at once)", key(60) == [])
first = clk["s"] + 128                           # the next block's first sample: the arp's first step
ev = run_blocks(1)
check("... the next audio block: the first step, the key's note at the block's start, into the engine's inbox (0x42)",
      ev == [(0x42, 60, first)], ev)
check("... the message is the Keys page's own: pad, velocity, 1, the 5th argument; to the engine the block runs",
      pads[-1][0] == ENGINE and pads[-1][3:] == (0x0102, 60, 100, 1, 7), pads[-1])
check("a second key: the arp's too (queued for the audio block)", key(64) == [] and e.r8(L_RUN + 5) == 1)
pads.clear()
ev = run_blocks(150)                             # 150 x 128 = 19200 samples: 120 BPM, 1/16 = 6000 samples a step
ons = [(n, t) for c, n, t in ev if c == 0x42]
offs_ = [(n, t) for c, n, t in ev if c == 0x43]
check("transport stopped: Up from the first press, a step every 6000 samples (120 BPM, 1/16): 60 64 60 64",
      [n for n, _ in ons] == [64, 60, 64] and [t - first for _, t in ons] == [6000, 12000, 18000], (ons, first))
check("... each note off GTE 64/127 of the step later (~3000)", [n for n, _ in offs_][:3] == [60, 64, 60]
      and all(2900 <= t2 - t1 <= 3100 for (_, t1), (_, t2) in zip([(60, first)] + ons, offs_)), offs_)
check("the arp's notes go to the key's pad", pads and all(m[0] == ENGINE and m[3] == 0x0102 for m in pads), pads)
check("key 60 let go: its key-up is the arp's too (nothing to the engine)", key(60, on=False) == [])
ev = run_blocks(100)
check("... then 64 alone", [n for c, n, _ in ev if c == 0x42] and all(n == 64 for c, n, _ in ev if c == 0x42), ev)
key(64, on=False)
ev = run_blocks(100)
check("every key up: the arp stops, its last note-off out", [x for x in ev if x[0] == 0x42] == []
      and e.r8(L_RUN + 4) == 0 and e.r8(L_RUN + 5) == 0, ev)
check("a key-up the arp never took goes the stock way", key(61, on=False) == [(3, 61)])
e.uc.mem_write(SCREEN, bytes([0x02]))
check("another screen (Pads): keys are stock's even with the arp on", key(60) == [(2, 60)])
check("... and so is that key's key-up after the Keys page is back", (e.uc.mem_write(SCREEN, bytes([0x2B])), key(60, on=False))[1] == [(3, 60)])
e.uc.mem_write(SCREEN, bytes([0x31]))
first = clk["s"] + 128
check("the Keys piano: the arp's too", key(67) == [] and [x for x in run_blocks(1) if x[0] == 0x42] == [(0x42, 67, first)])
live(on=0)
ev = run_blocks(2)
check("the arp switched off while a key is held: everything stops", e.r8(L_RUN + 4) == 0 and e.r8(L_RUN + 5) == 0)
check("... the held key's key-up is still the arp's (its note-on never went)", key(67, on=False) == [])

# playing: the grid is the sequencer's (stubbed: 25 samples a tick, so 1/16 = 240 ticks = 6000 samples)
e.stub(0x08069C94, lambda: e.uc.mem_write(e.arg(0), struct.pack("<q", (e.arg(2) | (e.arg(3) << 32)) // 25)))
e.stub(0x08069E84, lambda: e.uc.mem_write(e.arg(0), struct.pack("<q", struct.unpack("<q", bytes(e.uc.mem_read(e.arg(2), 8)))[0] * 25)))
e.uc.mem_write(ARPS, bytes(0x1800))
e.w32(ARPS, 0x41525033)                          # the magic kept ("ARP3", 0n.3): else the next call clears the settings below
clk["s"] = 6000 * 40 + 1000                      # 1000 samples past a grid point
live(typ=13, oct_=1)
e.uc.mem_write(SCREEN, bytes([0x2B]))
block(1)
key(60)
key(64)
ev = run_blocks(110, playing=1)
ons = [(n, t) for c, n, t in ev if c == 0x42]
check("transport playing, pressed just after a 1/16 line: Chord OCT 1 at once (60+64), then 72+76 on the grid",
      [n for n, _ in ons][:4] == [60, 64, 72, 76] and ons[0][1] == ons[1][1] < 246000
      and all(t % 6000 == 0 for _, t in ons[2:]) and ons[2][1] == 246000, ons)
live(on=0)
run_blocks(2, playing=1)
for a_ in (0x080518DC, 0x0804C61C, 0x0804C5D4, 0x08069C94, 0x08069E84):
    del e.stubs[a_]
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
# SEQ 0n.3: with replace on (the live arp holds notes), the entry goes on to arp_tick -> arp_replace even with no run
# and no ratchet pending (0n.2's early return would have skipped it)
import arpoffs  # noqa: E402
AO = arpoffs.offsets()
ARPST = BLOCK + 0x56800 + 0x46110
reps = []
e.stub(e.sym["arp_replace"], lambda: reps.append(e.arg(1)))
e.w32(ARPST, 0x41525033)                          # "ARP3": arp_state() keeps it
e.w32(ARPST + 4, 0)                               # no run
e.uc.mem_write(ARPST + AO["live.replace"], bytes([1]))
for reg, v in ((UC_ARM_REG_R0, SEQ_R), (UC_ARM_REG_R1, CLOCK), (UC_ARM_REG_R2, 7), (UC_ARM_REG_R3, 9),
               (UC_ARM_REG_SP, sp), (UC_ARM_REG_LR, 0x0805D9A9)):
    e.uc.reg_write(reg, v)
e.uc.emu_start(e.sym["seqmod_ratchet_tick_thunk"] | 1, 0x0805D1DC, count=200_000_000)
check("0n.3: replace on, no run, no ratchet: the player's entry still reaches arp_replace for the sequence",
      reps == [SEQ_R], reps)
reps.clear()
e.uc.mem_write(ARPST + AO["live.replace"], bytes([0]))
for reg, v in ((UC_ARM_REG_R0, SEQ_R), (UC_ARM_REG_R1, CLOCK), (UC_ARM_REG_R2, 7), (UC_ARM_REG_R3, 9),
               (UC_ARM_REG_SP, sp), (UC_ARM_REG_LR, 0x0805D9A9)):
    e.uc.reg_write(reg, v)
e.uc.emu_start(e.sym["seqmod_ratchet_tick_thunk"] | 1, 0x0805D1DC, count=200_000_000)
check("... replace off: not called", reps == [], reps)
del e.stubs[e.sym["arp_replace"]]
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
