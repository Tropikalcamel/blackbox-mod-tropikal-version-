"""Stage 0c.1 sequence banks on the SEQS screen (src/seqbank.c) under Unicorn.

Real code: seqbank_pressed / draw / touch on the patched image. Stubbed: set_screen, the generic view draw, the fill,
the SEQS view's own touch handlers (all recorded).
NOT run: the GUI's re-show of the SEQS view, the colours and where the cells sit (a unit check).
"""
import struct
import sys

sys.path.insert(0, "patches")
from emu import Emu
from thumb import bl, word

e = Emu("out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin",
        "out/cave.elf")
e.uc.mem_map(0x38800000, 0x1000)
e.uc.mem_map(0xC0000000, 0x100000)
e.uc.mem_map(0x58024000, 0x1000)
BLOCK = 0xC0000000
e.w32(0x38800F70, BLOCK)
e.w32(0x38800F74, BLOCK ^ 0x5052534D)
e.uc.mem_write(BLOCK + 0x56800 + 0x3E110, bytes(0x1000))
APP, VIEW, DC, CANVAS = 0x24020088, 0x24050000, 0x24060000, 0x24061000
fails = 0
screens, draws, fills, downs, moves = [], [], [], [], []
e.stub(0x0809EAEC, lambda: screens.append(e.arg(1)))
e.stub(0x080AEAF8, lambda: draws.append(e.arg(0)))
e.stub(0x0808EA22, lambda: fills.append((struct.unpack("<iiii", bytes(e.uc.mem_read(e.arg(0), 16))), e.arg(1), e.arg(2))))
e.stub(0x080B4C2C, lambda: downs.append(e.arg(0)))
e.stub(0x080B4BA4, lambda: moves.append(e.arg(0)))


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


def at(a, n):
    return bytes(e.uc.mem_read(a, n))


def press(cur):
    e.uc.mem_write(APP + 0x8CA4, bytes([cur]))
    e.call("seqbank_pressed", APP, 0x2C, 0, 0)


def bank():
    fills.clear()
    e.uc.mem_write(DC, bytes([1, 1, 0, 0]) + struct.pack("<I", CANVAS))
    e.call("seqbank_draw", VIEW, DC)
    return fills


check("SEQS button @0x080a3292 calls seqbank_pressed", at(0x080A3292, 4) == bl(0x080A3292, e.sym["seqbank_pressed"]))
check("SEQS view vtable: draw, touch down, touch move are ours",
      at(0x080F0E94, 4) == word(e.sym["seqbank_draw"] | 1) and at(0x080F0EA0, 4) == word(e.sym["seqbank_touch_down"] | 1)
      and at(0x080F0EA4, 4) == word(e.sym["seqbank_touch_move"] | 1))
e.uc.mem_write(VIEW, bytes(0x2200))
for r in range(4):
    for c in range(4):
        e.uc.mem_write(VIEW + 0x34 + r * 0x680 + c * 0x1A0 + 4, struct.pack("<iiii", 10 + 70 * c, 40 + 50 * r, 66, 46))
check("first look: Internal, stock draw only", bank() == [] and draws == [VIEW])
press(0x02)
check("SEQS from Pads: the screen shows, the bank stays Internal", screens == [0x2C] and bank() == [])
press(0x2C)
check("SEQS again on SEQS: MIDI bank, the grid shows its MSeqs (no fill)", bank() == [])
e.call("seqbank_touch_down", VIEW, 0x1234, 0)
e.call("seqbank_touch_move", VIEW, 0x1234, 0)
check("MIDI bank: taps go to stock (it works on the MSeqs through the swap)", downs == [VIEW] and moves == [VIEW])
downs.clear(); moves.clear()
press(0x2C)
f = bank()
check("again: Automation, 16 cells filled red (12) on the canvas",
      len(f) == 16 and all(x[1] == 12 and x[2] == CANVAS for x in f) and f[0][0] == (10, 40, 66, 46)
      and f[15][0] == (220, 190, 66, 46), f[:2])
e.call("seqbank_touch_down", VIEW, 0x1234, 0)
check("Automation: taps do nothing", downs == [])
press(0x02)
check("from another screen: SEQS shows in the bank it was left in (Automation)", len(bank()) == 16)
press(0x2C)
check("again: back to Internal, no fill", bank() == [])
e.call("seqbank_touch_down", VIEW, 0x1234, 0)
e.call("seqbank_touch_move", VIEW, 0x1234, 0)
check("Internal: taps go to stock", downs == [VIEW] and moves == [VIEW])
press(0x2C)
e.uc.mem_write(DC, bytes([1, 0, 0, 0]) + struct.pack("<I", CANVAS))
fills.clear()
e.call("seqbank_draw", VIEW, DC)
check("a partial redraw (dc[1] = 0): no fill", fills == [])
# the header (snprintf stubbed: the format and number recorded)
titles = []
e.stub(0x080C89F4, lambda: titles.append((e.cstr(e.arg(2)), e.arg(3))))
check("header snprintfs @0x0809c0da (Seq %d) and @0x0809bd38 (a name) call seqbank_title",
      at(0x0809C0DA, 4) == bl(0x0809C0DA, e.sym["seqbank_title"]) and at(0x0809BD38, 4) == bl(0x0809BD38, e.sym["seqbank_title"]))
SEQ_FMT = 0x080CF2CC


def title(screen):
    titles.clear()
    e.uc.mem_write(APP + 0x8CA4, bytes([screen]))
    e.call("seqbank_title", 0x24062000, 0x18, SEQ_FMT, 4)
    return titles[0]


check("MIDI bank on SEQS: \"MSeq %d\" for the shown number", title(0x2C) == ("MSeq %d", 4), title(0x2C))
titles.clear()
e.uc.mem_write(APP + 0x8CA4, bytes([0x2C]))
e.uc.mem_write(0x24063000, b"Bassline\x00")
e.call("seqbank_title", 0x24062000, 0x18, 0x24063000, 0)
check("... a named MSeq keeps its name", titles == [("Bassline", 0)], titles)
press(0x2C)
check("Automation bank: \"AUTO\"", title(0x2C)[0] == "AUTO")
check("another screen: stock's \"Seq %d\"", title(0x02) == ("Seq %d", 4))
press(0x2C)
check("Internal bank: stock's \"Seq %d\"", title(0x2C) == ("Seq %d", 4))
press(0x2C)
e.w32(0x38800F74, 0)
press(0x2C)
check("no SDRAM block: Internal, as stock", bank() == [])

print(f"\n{fails} failure(s)")
sys.exit(1 if fails else 0)
