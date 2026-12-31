"""Piano roll strip (src/pianostrip.c, SEQ 0c.8) under Unicorn.

Real firmware runs for: the piano roll view built by its own constructor (FUN_080c04dc), stock's button and menu
constructors, rect and label setters and menu adds, the view's child list, the roll's per-frame tick (through the
view's vtable, with pianofold.c's pf_tick and our ps_tick), the bottom-16 px shrink FUN_080c0480 (both halves), and
the view's message handler (pf_view_msg -> ps_msg -> stock's FUN_080c0a40 for the EDIT actions).
Stubbed (recorded): messages to the parent / app (FUN_080aed14: what each action asks the app for), stock's Clear Sel
on the roll (FUN_080ba9ec), pf_set (pianofold.c: what Fold asks for), the drawing primitives, the sequence's events.
NOT run: the glass (how the strip and menus look, where the menus open, real touch timing), the app doing the edits.
"""
import struct
from unicorn.arm_const import UC_ARM_REG_R0
import sys

from emu import Emu

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+fx2+munchi+master+fault+cave/BLACKBOX.bin"
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


V, R = 0x24040000, 0x24040038
HEAP, HEAP_END, MSG, DC = 0x24060000, 0x24078000, 0x24079000, 0x2407A200
SDRAM, PRISM, KEY = 0xC0000000, 0x56800, 0x5052534D
STRIP = SDRAM + PRISM + 0x3F110
TICKS = 0x2401F1A4
BTN, MENU = STRIP + 28, STRIP + 28 + 4 * 0xB4
COPIED, FOLD = STRIP + 24, STRIP + 25
ID = 0x7E2                                            # Fold, Copy, Clear, Double; 0x7e6.. Off Notes Scale Sel Seq

e = Emu(IMG, "out/cave.elf")
for a in (0x38800000, 0x58024000):
    e.uc.mem_map(a, 0x1000)
e.uc.mem_map(SDRAM, 0xB0000)
posted, cleared, folds = [], [], []
full = []
e.stub(0x080AED14, lambda: (posted.append(e.r16(e.arg(1))), full.append(bytes(e.uc.mem_read(e.arg(1), 0x18)))))
for a in (0x0806381C, 0x08063814, 0x08097D48, 0x0808EA22, 0x0808E994, 0x0808EA7E, 0x0808F23C, 0x080AEAF8):
    e.stub(a, value=0)
e.stub(0x080996B0, value=1)
e.stub(0x080BA9EC, lambda: cleared.append(e.arg(0)))
e.stub(e.sym["pf_set_b2"] & ~1, lambda: folds.append((e.arg(0), e.arg(1))))
roll_touch, keys = [], []
for a, name in ((0x080BA630, "down"), (0x080BB570, "move"), (0x080BC580, "up")):
    e.stub(a, lambda name=name: roll_touch.append(name), value=0)
e.stub(0x080A2E60, lambda: keys.append(e.r16(e.arg(1))))
e.uc.mem_write(V, b"\xa5" * 0x13000)
e.w32(0x2400008C, HEAP)
e.w32(0x24000088, HEAP_END)
e.call(0x080C04DC, V, count=50_000_000)
img = open(IMG, "rb").read()
TICK = struct.unpack_from("<I", img, 0x080F13DC - 0x08040000)[0]
VMSG = struct.unpack_from("<I", img, 0x080F1688 - 0x08040000)[0]
rect = lambda a: struct.unpack("<4i", e.uc.mem_read(a + 4, 16))


def tick():
    e.uc.mem_write(DC, bytes(8))
    e.call(TICK, R, DC)


def msg(kind, ident, t=None):
    if t is not None:
        e.w32(TICKS, t)
    e.uc.mem_write(MSG, struct.pack("<HHIHHiii", kind, 0, 0x080CFBA4, 0, 0, ident, 0, 0))
    posted.clear()
    e.call(VMSG, V, MSG, count=5_000_000)
    return list(posted)


def tap(ident, t, held=50):
    msg(1, ident, t)
    return msg(2, ident, t + held)


check("before the block: the roll is stock's 320 x 182", rect(R) == (0, 0, 320, 182), rect(R))
tick()
check("no SDRAM block yet: no strip built, the roll untouched", e.r32(STRIP) != 0x50535432 and rect(R)[3] == 182)
e.w32(0x38800F70, SDRAM)                              # master.c's PRISM_MEM / PRISM_CHECK
e.w32(0x38800F74, SDRAM ^ KEY)
e.w32(STRIP, 0)                                       # as master_alloc leaves it
tick()
check("first frame: the strip is built for this view", e.r32(STRIP) == 0x50535432 and e.r32(STRIP + 4) == V)
check("the roll gives its bottom 32 px: 32 .. 182", rect(R) == (0, 32, 320, 150), rect(R))
check("four buttons along the bottom, 80 x 32 each, ids 0x7e2 .. 0x7e5",
      [rect(BTN + i * 0xB4) for i in range(4)] == [(80 * i, 0, 80, 32) for i in range(4)]
      and [e.r32(BTN + i * 0xB4 + 0x14) for i in range(4)] == [ID + i for i in range(4)])
kids, c = [], e.r32(V + 24) & 0xFFFFFFFF
while c and len(kids) < 200:
    kids.append(c)
    c = e.r32(c + 32) & 0xFFFFFFFF
check("the buttons are the view's children, under everything stock put there (the end of the list)",
      kids[-4:] == [BTN + i * 0xB4 for i in range(4)], [hex(k) for k in kids[-6:]])
check("REP's pop-up (mutui.h rep_pop) and both menus at the front (over the roll, header and panels), hidden",
      kids[:3] == [STRIP + 0x2B40 + 0x7C, MENU + 0x1310, MENU] and e.r8(kids[0] + 0x30) == 1 and e.r8(MENU + 0x30) == 1 and e.r8(MENU + 0x1310 + 0x30) == 1,
      [hex(k) for k in kids[:3]])
check("Fold menu: 3 items, Clear menu: 2", e.r32(MENU + 0x12F4) == 3 and e.r32(MENU + 0x1310 + 0x12F4) == 2)
check("the boxes: 88 wide, centred over the roll above the strip (Fold 116, 51 .. 163; Clear 116, 69 .. 145)",
      rect(MENU) == (116, 51, 88, 112) and rect(MENU + 0x1310) == (116, 69, 88, 76), (rect(MENU), rect(MENU + 0x1310)))
items = [rect(MENU + 0x34 + i * 0xA0) for i in range(3)]
check("Fold's items laid out by stock inside its box, one column, top to bottom (Off on top)",
      all(116 <= x and x + w <= 204 and 51 <= y and y + h <= 163 for x, y, w, h in items)
      and items[0][1] > items[1][1] > items[2][1] and items[0][2] == 80, items)
tick()
check("a later frame does not build again", rect(R) == (0, 32, 320, 150))
e.call(0x080C0480, V, 1)
check("the bottom-16 px shrink on: the strip above that band (16 .. 48), the roll 48 .. 182",
      rect(R) == (0, 48, 320, 134) and rect(BTN) == (0, 16, 80, 32), (rect(R), rect(BTN)))
e.call(0x080C0480, V, 0)
check("... and off: strip 0 .. 32, roll 32 .. 182", rect(R) == (0, 32, 320, 150) and rect(BTN)[1] == 0)

# Copy / Cut / Paste
check("Copy: Copy Seq (0x29) to the app", 0x29 in tap(ID + 1, 1000) and e.r8(COPIED) == 1)
check("a second tap 200 ms later: Cut Seq (0x28), still Paste", 0x28 in tap(ID + 1, 1200) and e.r8(COPIED) == 1)
check("a tap a second later: Paste Seq (0x2a), back to Copy", 0x2A in tap(ID + 1, 2300) and e.r8(COPIED) == 0)
check("Copy again after that: copies", 0x29 in tap(ID + 1, 4000))
tap(ID + 1, 5000)
# Double / Import
check("Double tapped: Double (0x186)", 0x186 in tap(ID + 3, 7000, held=120))
check("Double held 600 ms: Import (0x12)", 0x12 in tap(ID + 3, 8000, held=600))
check("a press alone sends nothing", msg(1, ID + 3, 9000) == [])
# Clear menu
tap(ID + 2, 10000)
check("Clear: its menu opens, the button down", e.r8(MENU + 0x1310 + 0x30) == 0 and e.r8(BTN + 2 * 0xB4 + 0x96) == 1)
out = tap(0x7EA, 10500)
check("... Seq: Clear Seq (0x25), the menu closed, the button up",
      0x25 in out and e.r8(MENU + 0x1310 + 0x30) == 1 and e.r8(BTN + 2 * 0xB4 + 0x96) == 0, out)
tap(ID + 2, 11000)
tap(0x7E9, 11500)
check("Clear -> Sel: stock's Clear Sel on the roll", cleared == [R], cleared)
tap(ID + 2, 12000)
tap(ID + 2, 12500)
check("Clear tapped twice: the menu closes again", e.r8(MENU + 0x1310 + 0x30) == 1)
# Fold menu
tap(ID, 13000)
check("Fold: its menu opens", e.r8(MENU + 0x30) == 0 and e.r8(BTN + 0x96) == 1)
tap(ID + 2, 13200)
check("Clear while Fold's is open: Fold's closes, Clear's opens", e.r8(MENU + 0x30) == 1 and e.r8(MENU + 0x1310 + 0x30) == 0)
tap(ID, 13400)
for i, mode in ((0x7E7, 1), (0x7E8, 2), (0x7E6, 0)):
    folds.clear()
    tap(ID, 14000)
    tap(i, 14100)
    check(f"Fold -> item {i - 0x7E6}: pf_set(roll, {mode}), menu closed", folds == [(R, mode)] and e.r8(MENU + 0x30) == 1,
          folds)
tap(ID, 15000)
msg(2, 0x27, 15100)
check("EDIT opened: the strip's menus close", e.r8(MENU + 0x30) == 1 and e.r8(BTN + 0x96) == 0)
msg(2, 0x28, 15110)                                    # FOL 1e: "..." (EDIT) opens a menu; its first row is GEN
# GEN 1d: EDIT reads GEN and opens the GEN page (genpage2.c), not stock's menu; BACK closes the page (gen_back_b2).
GEN_OPEN = SDRAM + PRISM + 0x3F110 + 0x2940 + 72     # struct gen_page.open (genpage.h)
check("the GEN row of the \"...\" menu opened the GEN page (GEN 1d, FOL 1e)", e.r8(GEN_OPEN) == 1, e.r8(GEN_OPEN))
e.uc.mem_write(GEN_OPEN, b"\x00")                      # the page closed again, as BACK does: the rest is the strip's
e.uc.mem_write(R + 0xB2B4, b"\x01\x01")
tick()
check("the fold set elsewhere (key strip): the Fold label follows (its state 2)", e.r8(FOLD) == 2)
e.uc.mem_write(R + 0xB2B4, b"\x00\x00")
tick()
check("... and off again", e.r8(FOLD) == 0)


def touch(slot, t):
    e.w32(TICKS, t)
    vt = e.r32(0x080F13DC + 4 * slot) & 0xFFFFFFFF
    e.uc.mem_write(DC, struct.pack("<2i", 100, 100))
    e.call(vt, R, DC, 0, 0)


roll_touch.clear()
touch(4, 17000); touch(5, 17010); touch(6, 17020)
check("no box open: the roll gets its touch (down, move, up)", roll_touch == ["down", "move", "up"], roll_touch)
tap(ID + 2, 18000)
roll_touch.clear()
touch(4, 18500); touch(5, 18510); touch(6, 18520)
check("a box open: a touch on the roll closes it and the roll gets none of it",
      roll_touch == [] and e.r8(MENU + 0x1310 + 0x30) == 1, roll_touch)
touch(4, 19000); touch(6, 19010)
check("the next touch is the roll's again", roll_touch == ["down", "up"], roll_touch)


BACK, INFO = 0x07, 0x0C                               # the app's key codes (the unit, SEQ 0l: 7 is BACK)


def key(kind, t):
    e.w32(TICKS, t)
    e.uc.mem_write(MSG, struct.pack("<HH", kind, 0) + bytes(20))
    keys.clear()
    e.call(e.sym["ps_key"], 0x24020088, MSG)
    return list(keys)


e.w32(TICKS, 20000)
tick()
tap(ID, 20010)
check("BACK with Fold's box open on the page: stock's BACK does not run (stays on the page)", key(BACK, 20050) == [])
e.w32(TICKS, 20060)
tick()
check("... the next frame closes the box", e.r8(MENU + 0x30) == 1 and e.r8(BTN + 0x96) == 0)
check("BACK with nothing open: stock's", key(BACK, 20070) == [BACK])
tap(ID, 20100)
check("BACK with a box open but the page not on screen for a while: stock's", key(BACK, 21000) == [BACK])
check("other keys (INFO): stock's", key(INFO, 21010) == [INFO])
e.w32(TICKS, 21020)
tick()
check("back on the page after a while: a box left open is closed", e.r8(MENU + 0x30) == 1)
msg(2, 0x27, 21030)
check("BACK with EDIT's menu open: stays on the page, and the next frame closes it",
      key(BACK, 21040) == [] and (e.w32(TICKS, 21050) or tick() or e.r8(V + 0xBC10 + 0x30) == 1))
check("a message that is not the strip's goes on to stock", msg(1, 0x7F, 16000) is not None)

# --- SEQ 0f: Clear double tap = one Undo (stock's, as the main page's UNDO) ---
e.uc.mem_write(V + 0xB494, b"\x05\x01")                  # sequence 6 (index 5)
full.clear()
out1 = tap(ID + 2, 30000)
check("Clear tapped once: its box opens, no Undo", e.r8(MENU + 0x1310 + 0x30) == 0 and 0x11E not in out1, out1)
full.clear()
out2 = tap(ID + 2, 30250)
undo = [m for m in full if struct.unpack_from("<H", m)[0] == 0x11E]
check("a second tap 250 ms later: the box closes and one UNDO (0x11e) goes up",
      e.r8(MENU + 0x1310 + 0x30) == 1 and out2.count(0x11E) == 1 and e.r8(BTN + 2 * 0xB4 + 0x96) == 0, out2)
check("... as the main page posts it: + 4 the click target, + 8 the sequence | 0x100, the rest 0",
      bool(undo) and struct.unpack_from("<HHIHHIII", undo[0]) == (0x11E, 0, 0x080CFBA4, 0x105, 0, 0, 0, 0),
      undo[0].hex() if undo else None)
out3 = tap(ID + 2, 30450)
check("a third tap right after: not a second Undo, the box opens again",
      0x11E not in out3 and e.r8(MENU + 0x1310 + 0x30) == 0, out3)
tap(ID + 2, 31500)
check("two taps a second apart: open, close, no Undo", e.r8(MENU + 0x1310 + 0x30) == 1 and 0x11E not in posted)
check("Copy's double tap still cuts after the kit rebuild", 0x29 in tap(ID + 1, 32000) and 0x28 in tap(ID + 1, 32200))
tap(ID + 1, 33500)

# --- the title bar is stock's (0f's roll-only double tap was too thin to tap twice: removed) ---
vt_hit = struct.unpack_from("<I", img, 0x080F0764 - 0x08040000)[0]
check("the screen root's hit test is stock's", vt_hit == 0x080AB5F3, hex(vt_hit))
EVBTN = V + 0xB81C
e.uc.mem_write(EVBTN + 0x96, b"\x01")                 # the Event bar on
e.call(0x080C0480, V, 1)
check("Event on: the strip above the 16 px band, the roll 48 .. 182", rect(R) == (0, 48, 320, 134), rect(R))
e.uc.mem_write(EVBTN + 0x96, b"\x00")
e.call(0x080C0480, V, 0)
check("Event off: the roll 32 .. 182 over the strip", rect(R) == (0, 32, 320, 150), rect(R))

print(f"\n{fails} failure(s)")
sys.exit(1 if fails else 0)
