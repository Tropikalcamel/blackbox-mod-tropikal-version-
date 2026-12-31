"""Event editor ratchet knob and readout (src/ratchetui.c, ratchet_show_thunk) under Unicorn.

Real firmware runs for: the cell lookup (FUN_08097ce8), the layer read (FUN_08093e9c), the queue post (FUN_080b5758).
Stubbed: the engine's event command (FUN_0804c798: recorded), the stock note-length handler (recorded), the readout
bind / clear (FUN_080b1084 / FUN_080b04c8: recorded).
NOT run: the piano roll view, its encoder path (that the hooked call is the top-right knob, 400 counts a detent), the
view's reload on message 0x66 and the panel re-bind it makes, where the third readout sits on the screen.
"""
import struct
import sys

from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_SP

sys.path.insert(0, "patches")
from emu import STACK, Emu
from thumb import bl

e = Emu("out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin",
        "out/cave.elf")
e.uc.mem_map(0x38800000, 0x1000)
e.uc.mem_map(0x58024000, 0x1000)
e.call("b2_live", count=400_000_000)          # the knob's work is in bank 2 (0c.3): its first check scans it once

APP, VIEW = 0x24020088, 0x24008000              # VIEW + 0x12000 must stay clear of the meter / b2 state at 0x2405ffd0
ROLL, PANEL = VIEW + 0x38, VIEW + 0x10D30
HANDLES, POOLOBJ, POOL, PARAMS = 0x24040000, 0x24041000, 0x24042000, 0x24048000
ACC = 0x388006F0
SEQ_ID, ROW, COL, LAYER = 0x0112, 1, 2, 2
CELL0 = APP + ROW * 0x370 + COL * 0xB0 + 0x1C00
LIST = CELL0 + LAYER * 0x2C + 0x18
QUEUE = APP + 0x30
engine, length_calls, binds, clears = [], [], [], []
fails = 0


def check(label, cond, detail=""):
    global fails
    print(("PASS " if cond else "FAIL ") + label + (f"  [{detail}]" if not cond else ""))
    fails += not cond


def engine_event():
    ev = struct.unpack("<BBHIIIHHHH", bytes(e.uc.mem_read(e.arg(2), 0x18)))
    engine.append({"seq": e.arg(1), "id": ev[5], "ratchet": ev[8], "layer": e.r32(e.uc.reg_read(UC_ARM_REG_SP))})
    e.ret()


e.stubs[0x0804C798] = engine_event
e.stub(0x080BACD8, lambda: length_calls.append((e.arg(0), e.arg(1))))
e.stub(0x080B1084, lambda: binds.append((e.arg(0), e.arg(1), e.arg(2))))
e.stub(0x080B04C8, lambda: clears.append(e.arg(0)))


def build(ratchets, selected=101, event_mode=1):
    """Notes 100.. with these ratchet counts (+0x14), pool slots reversed so handle != position."""
    for lst in (engine, length_calls, binds, clears):
        lst.clear()
    e.uc.mem_write(APP, bytes(0x9000))
    e.uc.mem_write(VIEW, bytes(0x12000))
    n = len(ratchets)
    for i, r in enumerate(ratchets):
        slot = n - 1 - i
        e.uc.mem_write(POOL + 0x18 * slot, struct.pack("<BBHIIIHHHH", 1, 0, 0, 240 * i, 200, 100 + i, 36, 90, r, 0))
        e.uc.mem_write(HANDLES + 2 * i, struct.pack("<H", slot))
    e.uc.mem_write(LIST, struct.pack("<IIIII", HANDLES, n, 0, 0, POOLOBJ))
    e.uc.mem_write(POOLOBJ, struct.pack("<IIHH", POOL, n, n, 600))
    e.uc.mem_write(PARAMS, struct.pack("<HHI", 0xC0, 0, LAYER))
    e.uc.mem_write(CELL0 + 4, struct.pack("<IHH", PARAMS, 0, 1))
    e.uc.mem_write(VIEW + 0xB490, struct.pack("<IH", 0x080CFBA4, SEQ_ID))
    e.uc.mem_write(VIEW + 0xB8B2, bytes([event_mode]))
    e.w32(PANEL + 0xBF8, selected)
    e.uc.mem_write(ACC, struct.pack("<h", 0))


def ratchet(nid):
    for slot in range(e.r32(LIST + 4)):
        ev = struct.unpack("<BBHIIIHHHH", bytes(e.uc.mem_read(POOL + 0x18 * slot, 0x18)))
        if ev[5] == nid:
            return ev[8]


def turn(counts):
    e.call("ratchet_knob", ROLL, counts)


build([0, 0, 0])
e.uc.mem_write(VIEW + 0xB8B2, b"\x00")
turn(400)
check("Event off: the stock length handler gets the roll and the counts", length_calls == [(ROLL, 400)])
check("Event off: no ratchet changed, nothing sent", ratchet(101) == 0 and not engine)

build([0, 0, 0])
turn(399)
check("399 counts: no step yet", ratchet(101) == 0 and not engine)
turn(1)
check("the 400th count: the selected note (101) goes from 1 to 2 hits", ratchet(101) == 2, ratchet(101))
check("... only that note", ratchet(100) == 0 and ratchet(102) == 0)
check("... sent to the engine once: packed sequence id, its id, the count, the edited layer",
      engine == [{"seq": 0x010102, "id": 101, "ratchet": 2, "layer": LAYER}], engine)
q = struct.unpack("<HHIHHiii", bytes(e.uc.mem_read(QUEUE, 0x18)))
check("one refresh queued for this sequence (re-binds the panel)", e.r32(QUEUE + 0xC04) == 1 and q[0] == 0x66
      and q[3] == SEQ_ID, (e.r32(QUEUE + 0xC04), q))
check("preset marked changed", e.r8(APP + 0x8CC4) == 1)
check("Event on: the length handler is not called", not length_calls)
turn(400 * 10)
check("ten detents more: stops at 8", ratchet(101) == 8)
engine.clear()
turn(400)
check("at 8, further right: nothing sent", ratchet(101) == 8 and not engine)
turn(-400 * 7)
check("seven left: 1 hit, stored as 0 (so it is not saved)", ratchet(101) == 0, ratchet(101))
engine.clear()
turn(-400)
check("at 1, further left: nothing sent", not engine)
turn(150)
check("150 counts are kept for the next turn", e.r16(ACC) == 150)

build([0, 0, 0], selected=0)
turn(400)
check("no note selected: nothing", not engine and ratchet(101) == 0)
build([0, 0, 0], selected=777)
turn(400)
check("a selected id not in the list: nothing", not engine)
build([0, 0, 0])
e.uc.mem_write(VIEW + 0xB490, struct.pack("<IH", 0x080CFBA4, 0x0119))
turn(400)
check("not a sequence cell: nothing", not engine)

# the readout: the bind thunk, entered as the bl @0x080ab01a enters it (r0 - r2 = VEL's bind, r4 panel, r5 note)
EV = 0x24070000
check("bl @0x080ab01a goes to ratchet_show_thunk", bytes(e.uc.mem_read(0x080AB01A, 4)) == bl(0x080AB01A, e.sym["ratchet_show_thunk"]))
check("bl @0x080ab044 goes to ratchet_clear", bytes(e.uc.mem_read(0x080AB044, 4)) == bl(0x080AB044, e.sym["ratchet_clear"]))


def show(typ, r):
    binds.clear()
    e.uc.mem_write(EV, struct.pack("<BBHIIIHHHH", typ, 0, 0, 0, 200, 5, 36, 90, r, 0))
    e.uc.reg_write(UC_ARM_REG_SP, STACK - 0x100)
    for reg, v in ((UC_ARM_REG_R4, PANEL), (UC_ARM_REG_R5, EV), (UC_ARM_REG_LR, 0x080AB01F)):
        e.uc.reg_write(reg, v)
    from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2
    e.uc.reg_write(UC_ARM_REG_R0, 0x10D)
    e.uc.reg_write(UC_ARM_REG_R1, 90)
    e.uc.reg_write(UC_ARM_REG_R2, PANEL + 0x318)
    e.uc.emu_start(e.sym["ratchet_show_thunk"] | 1, 0x080AB01E, count=100_000)
    return (e.uc.reg_read(UC_ARM_REG_PC), e.uc.reg_read(UC_ARM_REG_R4), e.uc.reg_read(UC_ARM_REG_R5), list(binds))


pc, r4, r5, b = show(1, 4)
check("binding a note with ratchet 4: VEL as stock, then RATCH = 4 on the readout at +0x5f8",
      b == [(0x10D, 90, PANEL + 0x318), (0x193, 4, PANEL + 0x5F8)], b)
check("... back at 0x080ab01e with r4 / r5 kept", pc == 0x080AB01E and r4 == PANEL and r5 == EV)
check("a plain note (0): RATCH = 1", show(1, 0)[3][1] == (0x193, 1, PANEL + 0x5F8))
check("a stray count of 15: shown as 8", show(1, 15)[3][1] == (0x193, 8, PANEL + 0x5F8))
check("a timing over the count (4, Triplet, Fade): still 4", show(1, 4 | 1 << 4 | 1 << 6)[3][1] == (0x193, 4, PANEL + 0x5F8))
clears.clear()
e.call("ratchet_clear", PANEL + 0x8D8)
check("no note: PLAY and RATCH cleared", clears == [PANEL + 0x8D8, PANEL + 0x5F8], clears)

# placement: the layout's call for the readout at +0x5f8, rect {x, y, w, h} = (100, 200, 160, 40) on the stack
check("bl @0x080aab6e goes to ratchet_place", bytes(e.uc.mem_read(0x080AAB6E, 4)) == bl(0x080AAB6E, e.sym["ratchet_place"]))
placed = []
e.stub(0x080AFEB2, lambda: placed.append((e.arg(0), struct.unpack("<iiii", bytes(e.uc.mem_read(e.arg(1), 16))))))
RECT = 0x24071000
e.uc.mem_write(RECT, struct.pack("<iiii", 100 + 160, 200, 160, 40))   # as the layout hands it: x + w/2, the upper row's y
e.uc.mem_write(PANEL + 0x318 + 4, struct.pack("<iiii", 100, 157, 160, 40))  # VEL, placed before: its row's y = 157
e.uc.mem_write(PANEL + 0x5F8 + 0x32, b"\x03")                        # the layout's anchor for it: right
e.call("ratchet_place", PANEL + 0x5F8, RECT)
check("REP placed from 82 px before the bar's middle (260 - 82 = 178), on VEL's y (157), same w, h",
      placed == [(PANEL + 0x5F8, (178, 157, 160, 40))], placed)
check("... bottom-left like VEL (anchor 2), not right-aligned over PLAY", e.r8(PANEL + 0x5F8 + 0x32) == 2)
check("... and the rect given back as it came (PLAY's placement reads it next)",
      struct.unpack("<iiii", bytes(e.uc.mem_read(RECT, 16))) == (260, 200, 160, 40))

# The real thing, on the unit's own rect: stock's panel layout (FUN_080aaada, called at 0x080c0678 with
# {x, y, 320, 16}) and stock's readout placement (FUN_080afeb2), with ratchet_place in between. The stub above hid
# where REP lands: 0c.8 drew it above VEL / PLAY and 0c.9 below the 16-px bar (gone), both with that check passing.
# What is read: each readout's text rect at +0xf8 {x, y, w, h}, set by the placement for anchors 1 - 4.
del e.stubs[0x080AFEB2]
e.stub(0x080AEC44)                                   # child-list append: nothing to draw here
VEL_W, REP_W, PLAY_W = PANEL + 0x318, PANEL + 0x5F8, PANEL + 0x8D8
for bx, by in ((0, 0), (0, 166)):                    # the bar where the view puts it, and anywhere else
    e.uc.mem_write(PANEL, bytes(0xC00))
    e.uc.mem_write(RECT, struct.pack("<iiii", bx, by, 320, 16))
    e.call(0x080AAADA, PANEL, RECT)
    vel, rep, play = (struct.unpack("<iiii", bytes(e.uc.mem_read(w + 0xF8, 16))) for w in (VEL_W, REP_W, PLAY_W))
    at = f"bar at y {by}"
    check(f"{at}: REP's text on VEL's and PLAY's line", rep[1] == vel[1] == play[1], (vel, rep, play))
    check(f"{at}: ... and inside the 16-px bar, where the screen shows it", by <= rep[1] < by + 16, rep)
    check(f"{at}: ... between VEL (left) and PLAY (right), clear of MUT at 126 (mutui2.c)", vel[0] < rep[0] < bx + 160 < play[0] + play[2]
          and vel[0] + 9 * 6 <= rep[0] and rep[0] + 6 * 6 <= bx + 126, (vel, rep, play))
    check(f"{at}: ... REP bottom-left like VEL, the panel's rect untouched",
          e.r8(REP_W + 0x32) == 2 and struct.unpack("<iiii", bytes(e.uc.mem_read(RECT, 16))) == (bx, by, 320, 16))

print(f"\n{fails} failure(s)")
sys.exit(1 if fails else 0)
