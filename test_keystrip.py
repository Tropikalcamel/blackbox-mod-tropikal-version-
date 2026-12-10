"""The Keys screen's strip (src/keystrip.c + keystrip2.c, SEQ 0l) under Unicorn.

Real firmware runs for: the parameter registry (FUN_0808c158), stock's Keys view built by its own constructor
(FUN_080ae1a0) and refreshed (FUN_080ad978), its key grids' layout (FUN_080ad03e), its tick, message and notification
handlers through the patched vtable words, stock's button, menu, label, rect and hide functions; bank 2 (the strip's
code is there) as built; chord.c's shape and its root-label refresh; pianostrip.c's BACK hook (ps_key).
Stubbed (recorded): messages up (FUN_080aed14: the arp's settings, userscale), the app's key handler behind BACK, the root stepper.
The scale table is filled in by hand as test_chord.py does (the unit builds it at boot).
NOT run: the glass (preview.py --page keys draws it with stock's code), touches (which widget a tap reaches), the
arp's engine (not built yet: the settings are only kept and shown).
"""
import struct
import sys

from unicorn.arm_const import UC_ARM_REG_R0

from emu import Emu

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


DATA_SRC, DATA_LEN = 0x080F1D80, 0xF8
SDRAM, PRISM, KEY = 0xC0000000, 0x56800, 0x5052534D
KS = SDRAM + PRISM + 0x44110                             # struct keystrip
GUI = 0x24100000
VIEW = GUI + 0x6EBE8                                     # stock's Keys view
HEAP, HEAP_END, MSG = 0x24060000, 0x24078000, 0x24079000
TICKS, SCALES, CHORD = 0x2401F1A4, 0x24015A38, 0x2405FFA4
TAG = 0x080CFBA4
ID, ROW_ID, BOX_ID = 0x7FA, 0x7FE, 0x802

e = Emu(IMG, "out/cave.elf")
img = open(IMG, "rb").read()
word = lambda a: struct.unpack_from("<I", img, a - 0x08040000)[0]
e.uc.mem_write(0x24000000, img[DATA_SRC - 0x08040000: DATA_SRC - 0x08040000 + DATA_LEN])   # the boot's data copy
for a in (0x38800000, 0x58024000):
    e.uc.mem_map(a, 0x1000)
e.uc.mem_map(SDRAM, 0xB0000)
e.uc.mem_map(GUI, 0x80000)
e.w32(0x2400008C, HEAP)
e.w32(0x24000088, HEAP_END)
e.call(word(0x080CAB64), count=50_000_000)             # the scale table (24 x 0x1c: id, offsets, count, name),
                                                         # as the startup table builds it: stock's builder + RAST

e.call(0x0808C158, struct.unpack_from("<I", img, 0x08097820 - 0x08040000)[0], count=200_000_000)
SCALE = lambda i: 0x24015A38 + i * 0x1C
check("the startup table's scale builder is ours (scales_init): stock's, then RAST in the 24th slot",
      word(0x080CAB64) == e.sym["scales_init"] | 1)
check("slot 24: RAST, id 0x18, its 8 notes (2a.3: User moved last, Rast took its place)",
      e.r8(SCALE(23)) == 0x18 and bytes(e.uc.mem_read(SCALE(23) + 1, 8)) == bytes([0, 2, 4, 5, 7, 9, 10, 11])
      and e.r8(SCALE(23) + 0x10) == 8 and e.cstr(SCALE(23) + 0x14) == "RAST", e.cstr(SCALE(23) + 0x14))
check("Raga Bhairav renamed Hijaz Kar: HJKR, its notes kept (0 1 4 5 7 8 11)", e.cstr(SCALE(6) + 0x14) == "HJKR"
      and bytes(e.uc.mem_read(SCALE(6) + 1, 7)) == bytes([0, 1, 4, 5, 7, 8, 11]), e.cstr(SCALE(6) + 0x14))
e.call(0x0808E2A4, 0x89)
PARAM89 = (e.r32(0x2401F4FC) & 0xFFFFFFFF) + 0x89 * 0x1C
scale_list = [e.cstr(e.r32(e.r32(PARAM89 + 8) + 4 * i) & 0xFFFFFFFF) for i in range(33)]
check("the Scale setting lists 33 (stage 2a): ... Hijaz Kar ..., the maqamat at 23 .. 31, User last (Roi 2026-12-08)",
      e.uc.reg_read(UC_ARM_REG_R0) == 33 and scale_list[6] == "Hijaz Kar" and scale_list[32] == "User"
      and scale_list[23:32] == ["Rast", "Nahawand", "Bayati", "Bayati Shuri", "Saba", "Hijaz/PhrDom", "Nikriz",
                              "Huzam", "Suznak"]
      and scale_list[1] == "Major / Ajam" and scale_list[8] == "Gypsy/NawaAthar"
      and scale_list[18] == "Phrygian / Kurd" and scale_list[22] == "Locrian / Iraq"
      and scale_list[0] == "Chromatic", (e.uc.reg_read(UC_ARM_REG_R0), scale_list))
check("every scale name fits the Scale pop-up: 15 characters after \"Scale: \" (Roi, 2026-12-04)",
      all(len(n) <= 15 for n in scale_list), [n for n in scale_list if len(n) > 15])
e.call(0x080AE1A0, VIEW, count=200_000_000)
e.call(0x080AD978, VIEW, count=200_000_000)
e.uc.mem_write(VIEW + 0x4148, bytes([1]))               # keys view: knobs active (test_chord.py)

check("vtable words: the Keys view's tick, message handler, notifications are ours",
      (word(0x080F0978), word(0x080F09A8), word(0x080F09AC))
      == (e.sym["ks_tick"] | 1, e.sym["ks_msg"] | 1, e.sym["ks_note"] | 1))
TICK, VMSG, NOTE = word(0x080F0978), word(0x080F09A8), word(0x080F09AC)

posted, keys, steps = [], [], []
raw = []                                                 # whole messages: (type, tag, cell, param, value)
e.stub(0x080AED14, lambda: (posted.append(struct.unpack_from("<HxxIH", bytes(e.uc.mem_read(e.arg(1), 12)))),
                            raw.append(struct.unpack_from("<HxxIHxxii", bytes(e.uc.mem_read(e.arg(1), 20))))))
e.stub(0x080A2E60, lambda: keys.append(e.r16(e.arg(1))))
e.stub(0x080B0B74, lambda: steps.append(e.arg(1)))

rect = lambda w: struct.unpack("<4i", e.uc.mem_read(w + 4, 16))
hidden = lambda w: e.r8(w + 0x30) == 1
pressed = lambda w: e.r8(w + 0x96) == 1
GRIDS = (VIEW + 0x34, VIEW + 0xE30)


def kids(w):
    out, c = [], e.r32(w + 0x18) & 0xFFFFFFFF
    while c and len(out) < 200:
        out.append(c)
        c = e.r32(c + 0x20) & 0xFFFFFFFF
    return out


def tick(t):
    e.w32(TICKS, t)
    e.uc.mem_write(MSG + 0x100, bytes(8))
    e.call(TICK, VIEW, MSG + 0x100, count=50_000_000)


def msg(kind, id_, t):
    e.w32(TICKS, t)
    e.uc.mem_write(MSG, struct.pack("<HHIHHiii", kind, 0, TAG, 0, 0, id_, 0, 0))
    e.call(VMSG, VIEW, MSG, count=10_000_000)
    return e.uc.reg_read(UC_ARM_REG_R0)


def tap(b, t, held=0):
    msg(1, ID + b, t)
    msg(2, ID + b, t + held)


def knob(index, counts):
    e.uc.mem_write(MSG, struct.pack("<HHIIIi", 0x32, 0, TAG, 0, index, counts))
    e.call(NOTE, VIEW, MSG, count=10_000_000)


BACK, INFO = 0x07, 0x0C                                  # the app's key codes (the unit, SEQ 0l: 7 is BACK, 0x0c INFO)


def key(code):
    e.uc.mem_write(MSG, struct.pack("<HH", code, 0) + bytes(20))
    e.call(e.sym["ps_key"], 0x24020088, MSG, count=10_000_000)


def arp_menu(t):
    """ARP held: the arp strip (from the main strip), or back (from the arp strip)"""
    tap(0, t, held=600)


ITEMS = lambda: [KS + BOX + 0x34 + i * 0xA0 for i in range(4)]
rows = lambda: [e.cstr(w + 0x65) for w in ITEMS()]
lit = lambda: [i for i, w in enumerate(ITEMS()) if pressed(w)]

# ---- no block (or no bank 2): stock's Keys screen ----
before = [rect(g) for g in GRIDS]
tick(1000)
check("no SDRAM block: nothing built, the grids as stock made them", e.r32(KS) != 0x4B535431
      and [rect(g) for g in GRIDS] == before == [(0, 0, 320, 182)] * 2, before)

# ---- the block ----
e.w32(0x38800F70, SDRAM)
e.w32(0x38800F74, SDRAM ^ KEY)
e.w32(KS, 0)
tick(1100)
BTN = KS + 12 + 4 * 8                                    # magic, view, seen, 4 taps: the buttons 4-aligned after
BOX = 12 + 4 * 8 + 4 * 0xB4
fmt = lambda label, value: label + str(value).rjust(12 - len(label))   # a row: 12 characters
btn = lambda b: BTN + b * 0xB4
check("first frame: built", e.r32(KS) == 0x4B535431 and e.r32(KS + 4) & 0xFFFFFFFF == VIEW)
check("the buttons and the box are 4-aligned (stock writes rects with strd)", BTN % 4 == 0 and (KS + BOX) % 4 == 0)
check("four buttons along the bottom, 80 x 32, ids 0x7fa .. 0x7fd",
      [rect(btn(b)) for b in range(4)] == [(0, 0, 80, 32), (80, 0, 80, 32), (160, 0, 80, 32), (240, 0, 80, 32)]
      and [e.r32(btn(b) + 0x14) for b in range(4)] == [ID + b for b in range(4)], [rect(btn(b)) for b in range(4)])
check("labelled ARP / Latch / U Scale / Chords (2b: U Scale was Clear)", [e.cstr(btn(b) + 0x65) for b in range(4)] == ["ARP", "Latch", "UScale", "Chords"])
lab = lambda b: struct.unpack("<2i", e.uc.mem_read(btn(b) + 0x38, 8))
check("each label laid out inside its button", all(0 <= lab(b)[1] < 32 and 80 * b <= lab(b)[0] < 80 * b + 80 for b in range(4)),
      [lab(b) for b in range(4)])
check("both key grids above the strip: {0, 32, 320, 150}", [rect(g) for g in GRIDS] == [(0, 32, 320, 150)] * 2,
      [rect(g) for g in GRIDS])
keys_in = kids(GRIDS[0])
check("the keyboard laid out again inside it (every key at y 32 or above, none past 182)",
      keys_in and all(rect(k)[1] >= 32 and rect(k)[1] + rect(k)[3] <= 182 for k in keys_in),
      [rect(k) for k in keys_in[:4]])
check("the box: stock's menu, hidden, at the front (with the number box), centred over the keys as Fold's {78, 33, 164, 148}, id 0x802",
      hidden(KS + BOX) and KS + BOX in kids(VIEW)[:2] and rect(KS + BOX) == (78, 33, 164, 148)
      and e.r32(KS + BOX + 0x14) == BOX_ID, (rect(KS + BOX), hex(kids(VIEW)[0])))
check("the buttons at the end of the view's list (stock's pop-ups draw over them)",
      kids(VIEW)[-4:] == [btn(b) for b in range(4)])
tick(1200)
check("the next frame builds nothing again", kids(VIEW).count(btn(0)) == 1 and [rect(g) for g in GRIDS] == [(0, 32, 320, 150)] * 2)

# ---- ARP and Latch ----
r = msg(1, ID, 2000)
check("a button's press is ours (handled: 0)", r == 0)
msg(2, ID, 2100)
check("ARP tapped: on, lit", e.r8(KS + BOX + 0x1310 + 8 + 8 + 3) == 1 and pressed(btn(0)))
tap(0, 2600)
check("... tapped again: off", not pressed(btn(0)))
tap(1, 3000)
check("Latch tapped: lit", pressed(btn(1)))
tap(1, 3400)
check("... again: out", not pressed(btn(1)))

# ---- the arp strip (ARP held) and the scale on knob 3 ----
# Knobs as the user names them: knob 3 = index 3 bottom-right (KNOB_NUMBER), knob 4 = index 2 top-right (KNOB_LIST).
K3, K4 = 3, 2
ST = KS + BOX + 0x1310 + 16                              # after the box, acc[4], arp[8]: kind, top, sel, arp_on ..
mode = lambda: e.r8(ST + 10)
labels = lambda: [e.cstr(btn(b) + 0x65) for b in range(4)]
lit_btns = lambda: [b for b in range(4) if pressed(btn(b))]
raw.clear()
knob(K3, 400)
check("main strip, grid page, knob 3: the next scale, posted as stock's scale list does (0x6e, cell 0x233, 0x89, 1)",
      raw == [(0x6E, TAG, 0x233, 0x89, 1)], raw)
raw.clear()
knob(K3, -400 * 3)
check("... turned back past the first: nothing below 0 (stock reads 0 here)", raw == [], raw)
steps.clear()
knob(1, 400)
check("another knob: stock's (the root stepper)", len(steps) == 1, steps)
VAL = ST + 16                                            # the number box: after mode, param, number, 4-aligned
num = lambda: e.cstr(VAL + 0x65)
arp_menu(4000)
check("ARP held: the arp strip, ARP | GTE | OCT | SPD, the types listed over the keys, ARP lit",
      mode() == 1 and labels() == ["ARP", "GTE", "OCT", "SPD"] and not hidden(KS + BOX)
      and rows() == ["Up", "3 Up", "Down", "3 Down"] and lit() == [0] and lit_btns() == [0], (labels(), rows(), lit()))
check("(the number box: a stock button, id 0x803, hidden, in the middle {100, 87, 120, 40})",
      e.r32(VAL + 0x14) == 0x803 and hidden(VAL) and rect(VAL) == (100, 87, 120, 40), (hex(e.r32(VAL + 0x14)), rect(VAL)))
check("SEQ 0n.3: ... drawn in the background pass, as stock's menu rows (+ 0x97 / + 0x86 = 1: on the unit the piano's "
      "keys filled over it in that pass, GTE / OCT / SPD / Ratch / Chance / Length / Step under the black keys)",
      e.r8(VAL + 0x97) == 1 and e.r8(VAL + 0x86) == 1, (e.r8(VAL + 0x97), e.r8(VAL + 0x86)))
knob(K4, 400)
check("knob 4: the type moves and is taken as it turns (3 Up)", lit() == [1] and e.r8(KS + BOX + 0x1310 + 8) == 1,
      (lit(), e.r8(KS + BOX + 0x1310 + 8)))
tap(1, 4200)
check("GTE tapped: the list shuts, a number alone in the middle: 64, GTE lit",
      hidden(KS + BOX) and not hidden(VAL) and num() == "64" and lit_btns() == [1], (num(), lit_btns()))
knob(K3, 100 * 10)
check("knob 3 turns it, 100 counts a step: 74", num() == "74", num())
knob(K3, -100 * 200)
knob(K3, 100)
check("... down to 0, and back one at once: 1 (no backlog past the end)", num() == "1", num())
knob(K3, 100 * 300)
check("... up to 127, no further", num() == "127", num())
tap(2, 4400)
check("OCT tapped: its number, 0, OCT lit", num() == "0" and lit_btns() == [2], num())
knob(K3, 400 * 10)
check("knob 3: 0 .. 3", num() == "3", num())
tap(3, 4600)
check("SPD tapped: the sequencer's step, 1/16", num() == "1/16" and lit_btns() == [3], num())
knob(K3, 400)
check("knob 3: the next of the sequencer's Step Len values, 1/16T", num() == "1/16T", num())
knob(K3, -400 * 20)
check("... down to the first, 8 bars", num() == "8 bars", num())
tap(3, 4800)
check("SPD tapped again: the number shuts", hidden(VAL) and lit_btns() == [])
knob(K3, 400)
check("knob 3 with nothing up: the last number (SPD) opens and moves (4 bars)", not hidden(VAL) and num() == "4 bars"
      and lit_btns() == [3], num())
msg(2, 0x803, 5000)
check("the number tapped: it shuts", hidden(VAL) and lit_btns() == [])
knob(K4, 400)
check("knob 4 with the list shut: the types open on the one in use, and move (Down)", not hidden(KS + BOX)
      and lit_btns() == [0] and rows()[lit()[0]] == "Down" if lit() else False, (rows(), lit()))
msg(2, ROW_ID + 3, 5100)
check("a type tapped (3 Down): picked, the list shuts", hidden(KS + BOX) and e.r8(KS + BOX + 0x1310 + 8) == 3)
steps.clear()
knob(0, 800)
check("knobs 1 and 2 stay stock's on the arp strip (the root)", len(steps) == 1, steps)
tap(2, 5200)
arp_menu(6000)
check("ARP held again: the main strip back, the number shut, ARP off (unlit)",
      mode() == 0 and labels() == ["ARP", "Latch", "UScale", "Chords"] and hidden(VAL) and lit_btns() == [], labels())
arp_menu(6500)
check("the arp strip again: the type kept (3 Down lit)", rows()[lit()[0]] == "3 Down" if lit() else False, (rows(), lit()))

# ---- BACK ----
keys.clear()
tick(7000)
e.uc.mem_write(MSG, struct.pack("<HH", BACK, 0) + bytes(20))
e.call(e.sym["ps_key"], 0x24020088, MSG, count=10_000_000)
check("BACK with the list open on the Keys screen: not passed on", keys == [])
tick(7050)
check("... the next frame closes the list (the arp strip stays)", hidden(KS + BOX) and mode() == 1)
e.uc.mem_write(MSG, struct.pack("<HH", BACK, 0) + bytes(20))
e.call(e.sym["ps_key"], 0x24020088, MSG, count=10_000_000)
tick(7100)
check("BACK again: ours, the main strip back", keys == [] and mode() == 0 and labels()[1] == "Latch", (keys, mode()))
e.uc.mem_write(MSG, struct.pack("<HH", BACK, 0) + bytes(20))
e.call(e.sym["ps_key"], 0x24020088, MSG, count=10_000_000)
check("BACK on the main strip, nothing open: stock's", keys == [BACK], keys)
arp_menu(7200)
keys.clear()
e.w32(TICKS, 9000)
e.uc.mem_write(MSG, struct.pack("<HH", BACK, 0) + bytes(20))
e.call(e.sym["ps_key"], 0x24020088, MSG, count=10_000_000)
check("BACK with the list open but the Keys screen gone (no frame for 150 ms): stock's", keys == [BACK], keys)
arp_menu(9100)
check("(ARP held: back to the main strip)", mode() == 0)

# ---- INFO: the INFO strip, Ratch | Chance (the arp's ratchets; N : D are the sequence's own) ----

keys.clear()
tick(9200)
key(INFO)
check("INFO (key 0x0c) on the Keys screen: ours, not passed on (stock's INFO there is given up)", keys == [], keys)
tick(9250)
check("... the next frame: the INFO strip, Ratch | Chance | - | -, Ratch's number up (Off), Ratch lit",
      mode() == 2 and labels() == ["Ratch", "Chance", "", ""] and not hidden(VAL) and num() == "Off"
      and lit_btns() == [0], (labels(), num(), lit_btns()))
knob(K3, 400 * 2)
check("knob 3: Ratch Off, 2, 3", num() == "3", num())
knob(K3, 400 * 20)
check("... up to 8, no further", num() == "8", num())
tap(1, 9300)
check("Chance tapped: its number, 100%, Chance lit", num() == "100%" and lit_btns() == [1], (num(), lit_btns()))
knob(K3, -400 * 3)
check("knob 3: 70%", num() == "70%", num())
tap(2, 9350)
check("a blank button tapped: nothing", num() == "70%" and lit_btns() == [1] and mode() == 2, (num(), lit_btns()))
steps.clear()
knob(0, 400)
check("another knob on the INFO strip: stock's (the root stepper)", len(steps) == 1 and num() == "70%", steps)
tap(1, 9400)
check("Chance tapped again: the number shuts", hidden(VAL) and lit_btns() == [])
knob(K3, 400)
check("knob 3 with nothing up: the last number (Chance) opens and moves, 80%", not hidden(VAL) and num() == "80%"
      and lit_btns() == [1], num())
key(BACK)
tick(9450)
check("BACK: the number shuts, the INFO strip stays", hidden(VAL) and mode() == 2 and keys == [], (mode(), keys))
key(INFO)
tick(9500)
check("INFO again: the main strip back", mode() == 0 and labels()[1] == "Latch" and hidden(VAL), labels())
key(INFO)
tick(9550)
check("INFO once more: the last number (Chance) up, kept: 80%", mode() == 2 and num() == "80%" and lit_btns() == [1],
      (num(), lit_btns()))
tap(0, 9600)
check("Ratch tapped: kept, 8", num() == "8" and lit_btns() == [0], num())
key(BACK)
tick(9650)
key(BACK)
tick(9700)
check("BACK twice: the number, then the main strip", mode() == 0 and hidden(VAL) and keys == [], (mode(), keys))
e.w32(TICKS, 9900)
key(INFO)
check("INFO with the Keys screen gone (no frame for 150 ms): stock's", keys == [INFO], keys)

# ---- Chords ----
shape = lambda: e.r8(CHORD + 4)
tap(3, 10000, held=600)
check("Chords held: the box lists the shapes, Off lit, Chords lit", not hidden(KS + BOX) and rows()
      == ["Off", "Triad", "7th", "9th"] and lit() == [0] and pressed(btn(3)), (rows(), lit()))
knob(3, 400 * 2)
check("a knob turned: the shape chosen as it turns (7th), chord.c has it", shape() == 2 and lit() == [2], (shape(), lit()))
knob(0, 400 * 5)
check("... further: Add9, the list scrolled (Sus2 .. Add9)", shape() == 7 and rows() == ["Sus2", "Sus4", "6th", "Add9"]
      and lit() == [3], (shape(), rows(), lit()))
msg(2, ROW_ID + 0, 10500)
check("a shape tapped (Sus2): picked, the box closes, Chords stays lit (a shape is on)",
      hidden(KS + BOX) and shape() == 4 and pressed(btn(3)), shape())
tap(3, 11000, held=600)
check("opened again: the shape in use lit", rows()[lit()[0]] == "Sus2" if lit() else False, (rows(), lit()))
knob(0, -400 * 10)
msg(2, ROW_ID + 0, 11200)
tick(11300)
check("turned back to the top and Off tapped: Chords out", shape() == 0 and not pressed(btn(3)) and hidden(KS + BOX),
      shape())
e.w32(CHORD + 4, 3)                                      # the top-right knob stepped it (chord.c)
tick(11400)
check("a shape set elsewhere lights Chords on the next frame", pressed(btn(3)))
e.w32(CHORD + 4, 0)
tick(11500)

# ---- chord mode (Chords tapped): the grid's squares named as chords ----
# The app stands in for the scale (MAJ, stock's table index 1); stock lays its grid out in it (8 columns: I .. VII, I).
app = {0x89: 1}


def param_get():
    if e.r16(e.arg(1) + 4) == 0x233 and e.arg(2) in app:
        e.w32(e.arg(3), app[e.arg(2)])
        e.ret(1)


e.stubs[0x08099504] = param_get
e.call(0x080AD978, VIEW, count=200_000_000)
tick(11600)
G = VIEW + 0x34
cells = [G + 0x34 + i * 0x3C for i in range(52)]
in_grid = [c for c in cells if rect(c)[2] == 40 and 32 <= rect(c)[1] < 182]
grid_rows = [sorted([c for c in in_grid if rect(c)[1] == y], key=lambda c: rect(c)[0])
             for y in sorted({rect(c)[1] for c in in_grid})]
check("(stock's grid in MAJ: 4 rows of 8 squares, 40 wide)", [len(rw) for rw in grid_rows] == [8] * 4,
      [len(rw) for rw in grid_rows])
texts = []
DRAWN = (0x0808EE54, 0x0808F23C, 0x0808EA22, 0x0808E994, 0x080BA3FC)
e.stub(0x0808EE54, lambda: texts.append(("big", e.cstr(e.arg(0)))))
e.stub(0x0808F23C, lambda: texts.append(("small", e.cstr(e.arg(0)))))
e.stub(0x0808EA22)
e.stub(0x0808E994)
e.stub(0x080BA3FC, value=0)
CTX = MSG + 0x200
e.uc.mem_write(CTX, bytes([1, 0, 0, 0]) + struct.pack("<I", 0x24070000))


def drawn(c):
    texts.clear()
    e.call(e.sym["kc_draw"], c, CTX, count=5_000_000)
    return list(texts)


name = lambda c: [t for k_, t in drawn(c) if t and t[0] in "ABCDEFG"]
row_names = lambda i: [(name(c) or ["-"])[0] for c in grid_rows[i]]
check("chord mode off: the squares are stock's (the note label, no chord)",
      all(k_ == "small" for k_, t in drawn(grid_rows[0][0])) and drawn(grid_rows[0][0]) != [], drawn(grid_rows[0][0]))
steps.clear()
tap(3, 11700)
check("Chords tapped: chord mode, Chords lit, no box", pressed(btn(3)) and hidden(KS + BOX) and hidden(VAL))
first = [n_ % 12 for n_ in [e.r32(c + 0x38) for c in grid_rows[0]]]
NOTE_NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
K = NOTE_NAMES[first[0]]
want = lambda sfx: [NOTE_NAMES[n_] + x for n_, x in zip(first, sfx)]
check(f"row 1: the scale's triads, named in the middle ({K} major: I ii iii IV V vi vii o I)",
      row_names(0) == want(["", "m", "m", "", "", "m", "o", ""]), row_names(0))
check("row 2: the parallels (major <-> minor)", row_names(1) == want(["m", "", "", "m", "m", "", "", "m"]), row_names(1))
check("row 3: the 7ths", row_names(2) == want(["M7", "m7", "m7", "M7", "7", "m7", "m7b5", "M7"]), row_names(2))
check("row 4: the 7ths, voiced", row_names(3) == row_names(2), row_names(3))
roman = [[t for k_, t in drawn(c) if k_ == "small" and t and t[0] in "IVXiv"] for c in grid_rows[0]]
check("the bottom row also names the degree, where stock's note label was",
      [x[0] if x else "-" for x in roman] == ["I", "ii", "iii", "IV", "V", "vi", "viio", "I"], roman)
check("the top row names its voicing (Close)", ("small", "Cls") in drawn(grid_rows[3][0]), drawn(grid_rows[3][0]))
check("a name of 3 characters big, longer ones small (the square is 40 wide)",
      ("big", want(["M7"])[0]) in drawn(grid_rows[2][0]) and ("small", want([""] * 6 + ["m7b5"])[6]) in drawn(grid_rows[2][6]),
      (drawn(grid_rows[2][0]), drawn(grid_rows[2][6])))
knob(0, 400)
check("knob 1 (top-left): the inversion, shown in the middle box (1st inv); the root stays (not stock's)",
      not hidden(VAL) and num() == "1st inv" and steps == [], (num(), steps))
knob(0, 400 * 9)
check("... up to the 3rd, no further", num() == "3rd inv", num())
knob(1, 400 * 2)
check("knob 2 (bottom-left): row 4's voicing (Open), and its tag", num() == "Open"
      and ("small", "Opn") in drawn(grid_rows[3][0]), num())
tick(11800)
check("... the box stays a moment", not hidden(VAL))
tick(11700 + 1600)
check("... and shuts by itself (1.5 s)", hidden(VAL))
raw.clear()
knob(3, 400)
check("knob 3 still the scale in chord mode", raw == [(0x6E, TAG, 0x233, 0x89, 2)], raw)
tap(3, 13500)
check("Chords tapped again: chord mode off, stock's squares", not pressed(btn(3))
      and all(k_ == "small" for k_, t in drawn(grid_rows[0][0])), drawn(grid_rows[0][0]))
steps.clear()
knob(0, 400)
check("knob 1 with chord mode off: stock's (the root)", len(steps) == 1, steps)
for a in DRAWN + (0x08099504,):
    del e.stubs[a]
e.call(0x080AD978, VIEW, count=200_000_000)              # back to the emulator's own scale
tick(13600)

# ---- U Scale (SCL 2b, Roi 2026-12-08: the button that was Clear opens the User scale's editor) ----
# A global setting goes up as 0x6e on the global cell 0x40; the app's set (FUN_0809fa50) puts it in the settings
# store and, when the param is one of the store's, queues settings.tml's write (FUN_08090cbc). Read from disassembly.
def bl_to(at):
    """where the Thumb-2 BL at `at` goes"""
    h1, h2 = struct.unpack("<HH", bytes(e.uc.mem_read(at, 4)))
    s, j1, j2 = (h1 >> 10) & 1, (h2 >> 13) & 1, (h2 >> 11) & 1
    off = (s << 24) | ((1 - (j1 ^ s)) << 23) | ((1 - (j2 ^ s)) << 22) | ((h1 & 0x3FF) << 12) | ((h2 & 0x7FF) << 1)
    return at + 4 + (off - (1 << 25) if s else off)


check("stock: FUN_0809fa50 takes cell 0x40 as the global settings (0x0809fa98: bic r2, r3, #0x100; cmp r2, #0x40)",
      bytes(e.uc.mem_read(0x0809FA98, 6)) == bytes.fromhex("23f48072402a"))
check("the app's 0x6e call (0x080a1be6) is ChopShop's chop_set (slice.py)", bl_to(0x080A1BE6) == e.sym["chop_set"])
passed = []
e.stub(0x0809FA50, lambda: passed.append((e.arg(2), e.arg(3))), value=0)
e.call(e.sym["chop_set"], 0x24020088, MSG, 0x111, 0x5B3, 0, count=1_000_000)
del e.stubs[0x0809FA50]
check("... which hands userscale (0x111) to stock's set as it is", passed == [(0x111, 0x5B3)], passed)
check("stock: ... then writes settings.tml (its name the literal at 0x0809fdb0, FUN_08090cbc called at 0x0809fae6)",
      e.cstr(e.r32(0x0809FDB0) & 0xFFFFFFFF) == "settings.tml" and bytes(e.uc.mem_read(0x0809FAE6, 4)) == bytes.fromhex("f1f7e9f8"))
EDIT = KS + 0x4400                                       # keystrip.h KS_EDIT_GAP: 0x48510 - 0x44110
sq = lambda i: EDIT + i * 0xB4
BAR = sq(12)
NOTE_NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
sq_names = lambda: [e.cstr(sq(i) + 0x65) for i in range(12)]
sq_lit = lambda: sum(1 << i for i in range(12) if pressed(sq(i)))
userscale = {"v": 0}
e.stubs[0x08093E9C] = lambda: e.ret(userscale["v"]) if e.arg(1) == 0x111 else None
check("built hidden: 12 squares (ids 0x804 .. 0x80f) and the bar (0x810), none in the way of the keys",
      all(hidden(sq(i)) for i in range(13)) and [e.r32(sq(i) + 0x14) for i in range(13)] == list(range(0x804, 0x811)))
check("the strip says U Scale where Clear was", labels() == ["ARP", "Latch", "UScale", "Chords"], labels())
grids_before = [hidden(g) for g in GRIDS]
raw.clear()
tap(2, 12000)
check("U Scale tapped: the editor's strip Clear | Major | Minor | Done, nothing posted",
      labels() == ["Clear", "Major", "Minor", "Done"] and raw == [], (labels(), raw))
check("... the keys hidden, the 12 squares and the bar shown",
      all(hidden(g) for g in GRIDS) and not any(hidden(sq(i)) for i in range(13)), [hidden(g) for g in GRIDS])
check("... two rows of 6 inside the keys' space, the root's six on top, the bar above them",
      [rect(sq(i)) for i in (0, 5, 6, 11)] == [(6, 94, 48, 54), (266, 94, 48, 54), (6, 34, 48, 54), (266, 34, 48, 54)]
      and rect(BAR) == (4, 150, 312, 30), [rect(sq(i)) for i in (0, 5, 6, 11)] + [rect(BAR)])
r0 = NOTE_NAMES.index(sq_names()[0]) if sq_names()[0] in NOTE_NAMES else -1
check("... named from the root up, in semitones", r0 >= 0 and sq_names() == [NOTE_NAMES[(r0 + i) % 12] for i in range(12)],
      sq_names())
check("... the bar reads \"Edit User: tap a note\"", e.cstr(BAR + 0x65) == "Edit User: tap a note", e.cstr(BAR + 0x65))
check("... userscale never set (0): Major lit (0 2 4 5 7 9 11)", sq_lit() == 0xAB5, hex(sq_lit()))
msg(1, 0x805, 12100)
msg(2, 0x805, 12150)
check("a square tapped (one semitone up): in, posted as the global setting (0x6e, cell 0x40, userscale 0x111, 0xab7)",
      raw == [(0x6E, TAG, 0x40, 0x111, 0xAB7)] and sq_lit() == 0xAB7, (raw, hex(sq_lit())))
raw.clear()
msg(1, 0x805, 12200)
msg(2, 0x805, 12250)
check("... tapped again: out again (0xab5)", raw == [(0x6E, TAG, 0x40, 0x111, 0xAB5)] and sq_lit() == 0xAB5, (raw, hex(sq_lit())))
raw.clear()
msg(1, 0x804, 12300)
msg(2, 0x804, 12350)
check("the root's square: stays in, nothing posted", raw == [] and sq_lit() & 1, raw)
msg(1, 0x810, 12400)
msg(2, 0x810, 12450)
check("the bar tapped: nothing", raw == [] and sq_lit() == 0xAB5, raw)
tap(2, 12500)
check("Minor: 0 2 3 5 7 8 10 (0x5ad)", raw == [(0x6E, TAG, 0x40, 0x111, 0x5AD)] and sq_lit() == 0x5AD, (raw, hex(sq_lit())))
raw.clear()
tap(0, 12600)
check("Clear: the root alone (1)", raw == [(0x6E, TAG, 0x40, 0x111, 1)] and sq_lit() == 1, (raw, hex(sq_lit())))
raw.clear()
tap(1, 12700)
check("Major: 0xab5", raw == [(0x6E, TAG, 0x40, 0x111, 0xAB5)] and sq_lit() == 0xAB5, (raw, hex(sq_lit())))
raw.clear()
tick(12750)
key(INFO)
tick(12760)
check("INFO while editing: nothing (the editor stays)", labels() == ["Clear", "Major", "Minor", "Done"] and not hidden(sq(0)))
tap(3, 12800)
check("Done: the main strip back, the squares and bar hidden, the keys as they were, nothing posted",
      labels() == ["ARP", "Latch", "UScale", "Chords"] and all(hidden(sq(i)) for i in range(13))
      and [hidden(g) for g in GRIDS] == grids_before and raw == [], ([hidden(g) for g in GRIDS], grids_before, raw))
check("... the keyboard laid out again inside its space (the User scale may have other notes)",
      [rect(g) for g in GRIDS] == [(0, 32, 320, 150)] * 2 and kids(GRIDS[0])
      and all(rect(k)[1] >= 32 and rect(k)[1] + rect(k)[3] <= 182 for k in kids(GRIDS[0])))
userscale["v"] = 0x5B3                                   # set elsewhere (settings.tml): Hijaz's notes
tap(2, 12900, held=600)
check("U Scale held: the editor too, lit from the setting (0x5b3)", labels()[3] == "Done" and sq_lit() == 0x5B3, hex(sq_lit()))
tick(12950)
key(BACK)
tick(13000)
check("BACK: as Done", labels() == ["ARP", "Latch", "UScale", "Chords"] and all(hidden(sq(i)) for i in range(13))
      and [hidden(g) for g in GRIDS] == grids_before, labels())
userscale["v"] = 0x800                                   # the root's bit missing: put in, as scales2.c does
tap(2, 13100)
check("a setting without the root's bit: shown with the root in (0x801)", sq_lit() == 0x801, hex(sq_lit()))
tap(3, 13200)
e.uc.mem_write(VIEW + 0x4118 + 0x30, bytes([1]))
tap(2, 13300)
e.uc.mem_write(VIEW + 0x4118 + 0x30, bytes([0]))       # stock's scale list comes up
tick(13350)
check("stock's scale list opening closes the editor (keys back)", labels()[2] == "UScale" and hidden(sq(0))
      and [hidden(g) for g in GRIDS] == grids_before, labels())
e.uc.mem_write(VIEW + 0x4118 + 0x30, bytes([1]))
tick(13400)
del e.stubs[0x08093E9C]
e.uc.mem_write(VIEW + 0x1C30, struct.pack("<H", 0x112))   # the Keys sequence the next checks expect (was set by the Clear checks)

# ---- the pad overlay and SEQ mode (Blackbox 3's Keys page) ----
# The grid icon top left (+ 0x1fb0, a toggle, id 0x119) opens the pad overlay (+ 0x2080): pads 1 .. 16 and a SEQ
# button (id 0x104) that puts Keys in SEQ mode (+ 0x4554 = 1, setting 0x1e5); the icon is then a SEQ button (0x103).
PADS, ICON, SEQ_BTN = VIEW + 0x2080, VIEW + 0x1FB0, VIEW + 0x2C24


def icon(open_):
    e.uc.mem_write(ICON + 0x96, bytes([0 if open_ else 1]))   # the toggle's state as its touch leaves it
    msg(2, 0x119, 14000)


arp_menu(14000)
check("(the arp's box open)", not hidden(KS + BOX))
icon(True)
check("the grid icon: stock's pad overlay opens over the whole page, strip included",
      not hidden(PADS) and rect(PADS) == (0, 0, 320, 182) and kids(VIEW).index(PADS) < kids(VIEW).index(btn(0)),
      rect(PADS))
tick(14100)
check("... the next frame closes our box (it would draw over the overlay)", hidden(KS + BOX) and not pressed(btn(0)))
msg(2, 0x104, 14200)
icon(False)
tick(14300)
check("SEQ picked, the overlay closed: SEQ mode, the SEQ button where the icon was",
      e.r32(VIEW + 0x4554) == 1 and hidden(PADS) and hidden(ICON) and not hidden(SEQ_BTN))
check("... the strip and the grids as before", [rect(btn(b)) for b in range(4)]
      == [(0, 0, 80, 32), (80, 0, 80, 32), (160, 0, 80, 32), (240, 0, 80, 32)] and not any(hidden(btn(b)) for b in range(4))
      and [rect(g) for g in GRIDS] == [(0, 32, 320, 150)] * 2)
tap(0, 14400)
check("... and they work: the arp strip's list opens in SEQ mode", not hidden(KS + BOX))
arp_menu(14500)
tap(3, 14600, held=600)
e.uc.mem_write(VIEW + 0x2D64 + 0x30, bytes([0]))        # stock's root list shown
tick(14700)
check("the root list up: our chord box closes too", hidden(KS + BOX))
e.uc.mem_write(VIEW + 0x2D64 + 0x30, bytes([1]))

# ---- the piano (the first Keys page; KEYS again shows the grid): stock's own view, GUI + 0x57780 ----
PIANO = GUI + 0x57780
KB = PIANO + 0x3B4                                       # its keyboard: keys at + 0x34, 0x38 each, + 0x740 of them
e.call(0x080AF910, PIANO, count=200_000_000)
check("the piano's vtable words are ours too",
      (word(0x080F0C48), word(0x080F0C78), word(0x080F0C7C)) == (e.sym["pk_tick"] | 1, e.sym["pk_msg"] | 1, e.sym["pk_note"] | 1))
P_TICK, P_MSG, P_NOTE = word(0x080F0C48), word(0x080F0C78), word(0x080F0C7C)
pkeys = lambda: [KB + 0x34 + i * 0x38 for i in range(e.r32(KB + 0x740))]
stock_keys = [rect(k) for k in pkeys()]
check("(stock lays the piano's keys out 182 tall: white whole, black the top 91)",
      {r[3] for r in stock_keys} == {182, 91} and all(r[1] == (91 if r[3] == 91 else 0) for r in stock_keys), stock_keys[:3])


def ptick(t):
    e.w32(TICKS, t)
    e.uc.mem_write(MSG + 0x100, bytes(8))
    e.call(P_TICK, PIANO, MSG + 0x100, count=50_000_000)


def pmsg(kind, id_, t):
    e.w32(TICKS, t)
    e.uc.mem_write(MSG, struct.pack("<HHIHHiii", kind, 0, TAG, 0, 0, id_, 0, 0))
    e.call(P_MSG, PIANO, MSG, count=10_000_000)


def ptap(b, t, held=0):
    pmsg(1, ID + b, t)
    pmsg(2, ID + b, t + held)


def parp_menu(t):
    """ARP held on the piano"""
    ptap(0, t, held=600)


tap(0, 15000)                                            # the arp on, then the arp strip: carried over, list closed
arp_menu(15100)
ptick(16000)
check("the piano's first frame: the strip moves there (its children now, ours no more)",
      kids(PIANO)[-4:] == [btn(b) for b in range(4)] and set(kids(PIANO)[:2]) == {KS + BOX, VAL}
      and btn(0) not in kids(VIEW) and KS + BOX not in kids(VIEW) and e.r32(KS + 4) & 0xFFFFFFFF == PIANO)
check("... the list closed on the way, still the arp strip (one strip, one set of settings)",
      hidden(KS + BOX) and labels() == ["ARP", "GTE", "OCT", "SPD"] and [rect(btn(b)) for b in range(4)]
      == [(0, 0, 80, 32), (80, 0, 80, 32), (160, 0, 80, 32), (240, 0, 80, 32)])
fitted = [rect(k) for k in pkeys()]
check("... the keyboard above the strip, its keys fitted: white {32, 150}, black the top 75 {107, 75}",
      rect(KB) == (0, 32, 320, 150) and all((r[1], r[3]) in ((32, 150), (107, 75)) for r in fitted)
      and [r[0] for r in fitted] == [r[0] for r in stock_keys] and [r[2] for r in fitted] == [r[2] for r in stock_keys],
      fitted[:3])
e.call(0x080AF610, KB, e.r32(KB + 0x73C) + 12, count=50_000_000)   # >> : stock lays them out again, an octave up
check("(a scroll: stock lays them out 182 tall again)", any(rect(k)[3] == 182 for k in pkeys()))
ptick(16100)
check("... the next frame fits them again", all((rect(k)[1], rect(k)[3]) in ((32, 150), (107, 75)) for k in pkeys()))
parp_menu(16150)
check("ARP held there: the main strip, the arp still on (lit)", mode() == 0 and pressed(btn(0)))
raw.clear()
knob_p = lambda i, c: (e.uc.mem_write(MSG, struct.pack("<HHIIIi", 0x32, 0, TAG, 0, i, c)),
                       e.call(P_NOTE, PIANO, MSG, count=10_000_000))
knob_p(K3, 400)
check("knob 3 on the piano: stock's (no scale there)", raw == [], raw)
parp_menu(16200)
check("on the piano: the arp strip and its list", not hidden(KS + BOX) and mode() == 1)
e.uc.mem_write(PIANO + 0xCE0 + 0x30, bytes([0]))       # the piano's pad overlay up
ptick(16300)
check("... and closes under the piano's pad overlay", hidden(KS + BOX))
e.uc.mem_write(PIANO + 0xCE0 + 0x30, bytes([1]))
parp_menu(16350)
check("the editor's squares moved with the strip (the piano's children now)", sq(0) in kids(PIANO) and BAR in kids(PIANO)
      and sq(0) not in kids(VIEW))
kb_before = hidden(KB)
e.stubs[0x08093E9C] = lambda: e.ret(0xAB5) if e.arg(1) == 0x111 else None
ptap(2, 16400)
check("U Scale on the piano: the editor, the keyboard hidden", labels()[3] == "Done" and hidden(KB) and not hidden(sq(0))
      and sq_lit() == 0xAB5, (labels(), hidden(KB)))
ptap(3, 16450)
del e.stubs[0x08093E9C]
check("... Done: the keyboard back as it was, the squares hidden", hidden(KB) == kb_before and hidden(sq(0))
      and labels()[2] == "UScale")
ptap(3, 16500, held=600)
pmsg(2, ROW_ID + 1, 16600)
check("a chord picked on the piano: chord.c has it (no root button there to label)", shape() == 1, shape())
# SEQ 0n.3: knobs 1 and 2 on the piano are stock's again (0m .. 0n.2 set Length / Step Mode; removed, the user's call)
e.uc.mem_write(PIANO + 0x38, struct.pack("<H", 0x123))
raw.clear()
knob_p(0, 400 * 16)
knob_p(1, 400)
check("piano, knobs 1 and 2: stock's (nothing posted, no box)", raw == [] and hidden(VAL), (raw, hidden(VAL)))
e.w32(CHORD + 4, 0)
tick(17000)
check("KEYS again, the grid view's frame: the strip back there, the grids still above it",
      kids(VIEW)[-4:] == [btn(b) for b in range(4)] and set(kids(VIEW)[:2]) == {KS + BOX, VAL} and btn(0) not in kids(PIANO)
      and [rect(g) for g in GRIDS] == [(0, 32, 320, 150)] * 2)
arp_menu(17100)
check("... and works there", not hidden(KS + BOX))
tap(0, 17200)

# ---- SEQ 0m: what the unit showed on 0l ----
tap(1, 17210)                                            # GTE's number up (the list shut by the tap before)
tick(17220)
e.uc.mem_write(VAL + 0x31, bytes([0]))
tick(17230)
check("the number box is marked for drawing every frame it is up (the piano's black keys covered it on the unit)",
      e.r8(VAL + 0x31) == 1)
arp_menu(17300)                                          # ARP held: the main strip

# Latch: key-ups held back (keystrip.c, through chord.c's note hooks; app task)
played = []
e.stub(0x0804C61C, lambda: played.append(("on", e.arg(2))))
e.stub(0x0804C5D4, lambda: played.append(("off", e.arg(2))))
ENGINE, PAD = 0x24001000, 5
on = lambda n: e.call(e.sym["chord_note_on"], ENGINE, PAD, n, 0, 100)
off = lambda n: e.call(e.sym["chord_note_off"], ENGINE, PAD, n, 0, 100)
tap(1, 17400)
check("Latch on (lit)", pressed(btn(1)))
on(60), on(64), off(60), off(64)
check("Latch: the keys let go keep sounding (no note-offs)", played == [("on", 60), ("on", 64)], played)
played.clear()
on(67)
check("... the next press after every key is up: the latched ones go first, then the new one",
      played == [("off", 60), ("off", 64), ("on", 67)], played)
off(67)
played.clear()
posted.clear()
tap(1, 17500)
tick(17520)
check("Latch off: the held key's release goes to the app again, as a key cell sends it (0xfe)",
      [p[0] for p in posted].count(0xFE) == 1 and not pressed(btn(1)), posted)
off(67)
check("... and that release now lets it go", played == [("off", 67)], played)
played.clear()
on(62), off(62)
check("Latch off: plain notes", played == [("on", 62), ("off", 62)], played)
for a in (0x0804C61C, 0x0804C5D4):
    del e.stubs[a]

# Chord mode plays: a square pressed plays its whole chord through the engine note-on (each note then records on its
# own); 0l played only the square's own note
CELLS = [VIEW + 0x34 + 0x34 + i * 0x3C for i in range(52)]
g_rect = rect(VIEW + 0x34)


def where(c):
    r = rect(c)
    return (r[1] - g_rect[1]) // r[3], (r[0] - g_rect[0]) // r[2]


def square(row, col):
    return next(c for c in CELLS if rect(c)[2] > 0 and where(c) == (row, col))


SCALE_MIN = 3                                            # stock's list: Chromatic, Major, Major Pent, Minor ..
e.stubs[0x08099504] = lambda: (e.w32(e.arg(3), SCALE_MIN), e.ret(1))
e.call(0x080AD978, VIEW, count=200_000_000)             # the grid laid out in it, as the app's answer brings
tick(17600)                                              # the scale read
if not pressed(btn(3)):
    tap(3, 17650)                                        # chord mode on
knob(0, -400 * 8)                                        # inversion: root
knob(1, -400 * 8)                                        # voicing: close
played = []
e.stub(0x0804C61C, lambda: played.append(e.arg(2)))
e.stub(0x0804C5D4, lambda: None)
PRESS = word(0x080F0918)
check("the grid square's press (slot 4) is ours (kc_press)", PRESS == e.sym["kc_press"] | 1)


def press(row, col):
    c = square(row, col)
    note = e.r32(c + 0x38)
    e.call(PRESS, c, 0, 0, 0, count=10_000_000)
    played.clear()
    e.call(e.sym["chord_note_on"], 0x24001000, 5, note, 0, 100)
    e.call(e.sym["chord_note_off"], 0x24001000, 5, note, 0, 100)
    return note, sorted(played)


n, notes = press(0, 0)
check("minor, the bottom row's first square: its whole triad plays (i: root, b3, 5)", notes == [n, n + 3, n + 7], (n, notes))
n, notes = press(1, 0)
check("... the row above: the parallel, major (root, 3, 5)", notes == [n, n + 4, n + 7], (n, notes))
n, notes = press(2, 0)
check("... the 7th row: m7 (root, b3, 5, b7)", notes == [n, n + 3, n + 7, n + 10], (n, notes))
n, notes = press(0, 1)
check("... the bottom row's second square: ii o (root, b3, b5)", notes == [n, n + 3, n + 6], (n, notes))
n7, notes = press(0, 7)
check("the bottom row's last square (the octave): i again on its own note", notes == [n7, n7 + 3, n7 + 7], (n7, notes))
n, notes = press(1, 0)
check("... the same note pressed on the next row up: that row's chord (the press decides, not the note)",
      n == n7 and notes == [n, n + 4, n + 7], (n, n7, notes))
knob(0, 400)                                             # 1st inversion
n, notes = press(0, 0)
check("knob 1, 1st inversion: the root goes up an octave (b3, 5, 8va)", notes == [n + 3, n + 7, n + 12], (n, notes))
knob(0, -400)
tap(3, 17700)                                            # chord mode off
n, notes = press(0, 0)
check("chord mode off: the square's own note alone", notes == [n], notes)
for a in (0x0804C61C, 0x0804C5D4, 0x08099504):
    del e.stubs[a]

# ---- SEQ 0n: the arp's settings are the Keys sequence's (pattern A's store; the app posts an edit as 0x6e) ----
P_ON, P_TYPE, P_SPD, P_OCT, P_GATE, P_RATCH, P_CHANCE = 0x16D, 0x195, 0x196, 0x13D, 0x1F1, 0x179, 0x17D
STORE = lambda cell: 0x24021C88 + ((cell >> 4) & 0xF) * 0x370 + (cell & 0xF) * 0xB0
stores = {STORE(0x112): {P_ON: 1, P_TYPE: 5, P_SPD: 3, P_OCT: 2, P_GATE: 100, P_RATCH: 4, P_CHANCE: 7},
          STORE(0x113): {P_ON: 0, P_TYPE: 20, P_SPD: 15, P_OCT: 4, P_GATE: 128, P_RATCH: 8, P_CHANCE: 11}}


def store_get():
    if e.arg(0) in stores and e.arg(1) in stores[e.arg(0)]:
        e.ret(stores[e.arg(0)][e.arg(1)])


ARPS = KS + BOX + 0x1310 + 8                             # arp[ARP_ROWS]: type, SPD, OCT, GTE, Ratch, Chance, N, D
arp_now = lambda: ([e.r8(ARPS + i) for i in range(6)], e.r8(ARPS + 8 + 3))
if mode() == 1:
    arp_menu(20000)
e.stubs[0x08093E9C] = store_get
e.uc.mem_write(VIEW + 0x1C30, struct.pack("<H", 0x112))
tick(20100)
check("arp: the Keys sequence (0x112): its own arp loaded (on, 6th type, SPD 3, OCT 2, GTE 100, Ratch 4, 70 %)",
      arp_now() == ([5, 3, 2, 100, 4, 7], 1), arp_now())
e.uc.mem_write(VIEW + 0x1C30, struct.pack("<H", 0x113))
tick(20200)
check("... another (0x113), every value past its end: off, the defaults (Up, 1/16, 0, 64, Off, 100 %)",
      arp_now() == ([0, 10, 0, 64, 0, 10], 0), arp_now())
e.uc.mem_write(VIEW + 0x1C30, struct.pack("<H", 0x112))
tick(20300)
check("... and back: 0x112's again", arp_now() == ([5, 3, 2, 100, 4, 7], 1), arp_now())
raw.clear()
tap(0, 20400)
check("ARP tapped: off, posted to the Keys sequence (0x6e, 0x112, P_ARP_ON, 0)",
      raw == [(0x6E, TAG, 0x112, P_ON, 0)] and arp_now()[1] == 0, raw)
arp_menu(20500)
raw.clear()
tap(1, 21200)
knob(K3, 100)
check("GTE turned: posted (P_ARP_GATE, 101)", raw == [(0x6E, TAG, 0x112, P_GATE, 101)], raw)
raw.clear()
tap(2, 21300)
knob(K3, -400)
check("OCT turned: posted (P_ARP_OCT, 1)", raw == [(0x6E, TAG, 0x112, P_OCT, 1)], raw)
raw.clear()
tap(3, 21400)
knob(K3, 400)
check("SPD turned: posted (P_ARP_SPD, 4)", raw == [(0x6E, TAG, 0x112, P_SPD, 4)], raw)
tap(3, 21500)
raw.clear()
knob(K4, 400)
check("the type turned: posted (P_ARP_TYPE, 6)", raw == [(0x6E, TAG, 0x112, P_TYPE, 6)], raw)
msg(2, ROW_ID + 0, 21600)
check("a type tapped: posted, the one now in use", raw[1:] == [(0x6E, TAG, 0x112, P_TYPE, arp_now()[0][0])]
      and arp_now()[0][0] != 6, (raw, arp_now()))
e.uc.mem_write(VIEW + 0x1C30, struct.pack("<H", 0))
tick(21700)
raw.clear()
arp_menu(21800)
tap(0, 22500)
check("no sequence on Keys (cell 0): the arp toggles, nothing posted", raw == [], raw)
del e.stubs[0x08093E9C]

# ---- SEQ 0n.1: the arp plays on a pad's Keys too, and takes keys where Latch and chords meet them (chord.c) ----
LIVE = KS + 0x2000 + 4360                                # arp.c's state 0x2000 behind ours; its struct arp_live
KQ, KQ_W, KQ_R = LIVE + 1096, LIVE + 1288, LIVE + 1289   # the key queue: 16 x (pad, note, vel, on, _, a5, _)
SCREEN = 0x24020088 + 0x8CA4
e.uc.mem_write(SCREEN, bytes([0x2B]))
if mode() == 1:
    arp_menu(22600)
if arp_now()[1] == 0:
    tap(0, 22700)
tick(22800)
check("no sequence on Keys, ARP lit: the audio task's arp is on (0n forced it off unless Keys showed a sequence)",
      arp_now()[1] == 1 and e.r8(LIVE) == 1, (arp_now(), e.r8(LIVE)))
queued = lambda: [(e.r32(KQ + 12 * i + 4) & 0xFF, e.r8(KQ + 12 * i + 6)) for i in range(e.r8(KQ_R), e.r8(KQ_W))]
e.uc.mem_write(KQ_W, bytes([0, 0]))
played = []
e.stub(0x0804C61C, lambda: played.append(("on", e.arg(2))))
e.stub(0x0804C5D4, lambda: played.append(("off", e.arg(2))))
on = lambda n: e.call(e.sym["chord_note_on"], 0x24020088, 0x0102, n, 100, 0, count=20_000_000)
off = lambda n: e.call(e.sym["chord_note_off"], 0x24020088, 0x0102, n, 100, 0, count=20_000_000)
on(60), off(60)
check("ARP on, Latch off: a key press and release go to the arp, none to the engine",
      played == [] and queued() == [(60, 1), (60, 0)], (played, queued()))
e.uc.mem_write(KQ_W, bytes([0, 0]))
tap(1, 22900)
check("Latch on (lit)", pressed(btn(1)))
on(60), off(60)
check("ARP + Latch: the key let go stays with the arp (no key-up queued: it keeps arpeggiating)",
      played == [] and queued() == [(60, 1)], (played, queued()))
on(64)
check("... the next press after every key is up: the latched key's up, then the new key, both to the arp",
      played == [] and queued() == [(60, 1), (60, 0), (64, 1)], (played, queued()))
off(64)
tap(1, 23000)
tick(23020)
e.uc.mem_write(KQ_W, bytes([0, 0]))
tap(0, 23100)
tick(23120)
on(62), off(62)
check("ARP off: plain notes again", played == [("on", 62), ("off", 62)] and queued() == [], (played, queued()))

# SEQ 0n.2: Latch alone repeats the held keys (a sample does not hold like a synth): the arp engine, type Chord, at
# Latch's rate; long press Latch: the rates' list
LBOX = KS + BOX
setting = lambda: (e.r8(LIVE), list(bytes(e.uc.mem_read(LIVE + 1, 6))), e.r8(LIVE + 7), e.r8(LIVE + 8))
tap(1, 23200)
tick(23220)
check("Latch on, ARP off: the arp engine runs as Latch's repeat: Chord, 1/4 (Step Len 6), OCT 0, GTE 127, no ratchets, 1:1",
      setting() == (1, [13, 6, 0, 127, 0, 10], 1, 1), setting())
e.uc.mem_write(KQ_W, bytes([0, 0]))
played.clear()
on(60), off(60)
check("... a key pressed and let go: the arp's, held (it repeats), nothing to the engine",
      played == [] and queued() == [(60, 1)], (played, queued()))
on(64)
check("... the next press after every key is up: the latched one lets go, the new one repeats",
      played == [] and queued() == [(60, 1), (60, 0), (64, 1)], (played, queued()))
off(64)
tap(1, 23300, held=600)
check("Latch held: the rates' list, 1/4 lit; Latch stays lit", not hidden(LBOX) and rows() == ["1/4", "1/2", "1 bar", "2 bars"]
      and lit() == [0] and pressed(btn(1)), (rows(), lit()))
msg(2, ROW_ID + 2, 23400)
tick(23420)
check("1 bar tapped: picked, the list shut, the repeat at 1 bar (Step Len 3)", hidden(LBOX) and setting()[1][1] == 3,
      setting())
tap(1, 23500, held=600)
knob(K4, -400)
tick(23520)
check("the list again: knob 4 picks as it turns (1/2)", lit() == [1] and setting()[1][1] == 4, (lit(), setting()))
tap(1, 23600, held=600)
check("Latch held again: the list shut, Latch still on", hidden(LBOX) and pressed(btn(1)))
tap(0, 23700)
tick(23720)
check("ARP on with Latch: the arp's own settings again (not Chord / the Latch rate)",
      setting()[0] == 1 and setting()[1][:2] != [13, 4], setting())
tap(0, 23800)
tap(1, 23900)
tick(23920)
check("Latch off, ARP off: the arp engine off", setting()[0] == 0, setting())
for a in (0x0804C61C, 0x0804C5D4):
    del e.stubs[a]

# ---- SEQ 0n.3: replace while recording: the notes the audio task skipped are deleted in the app (0xdb) ----
import arpoffs  # noqa: E402
AO = arpoffs.offsets()
AST = KS - 0x44110 + 0x46110                             # the arp's state, 0x2000 behind the strip's
stores[STORE(0x112)][0xC0] = 2                           # Seq 0x112 edits pattern C
e.stubs[0x08093E9C] = store_get


def queue(*items):
    w = e.r8(AST + AO["live.del_w"])
    for cell, pat, nid in items:
        e.uc.mem_write(AST + AO["live.del"] + 8 * (w % 32), struct.pack("<HBBI", cell, pat, 0, nid))
        w = (w + 1) & 0xFF
    e.uc.mem_write(AST + AO["live.del_w"], bytes([w]))


raw.clear()
queue((0x112, 2, 101), (0x112, 2, 102))
tick(24000)
check("queued deletes: each posted as the piano roll's delete (0xdb, the cell, the note id)",
      raw == [(0xDB, TAG, 0x112, 101, 0), (0xDB, TAG, 0x112, 102, 0)] and e.r8(AST + AO["live.del_r"])
      == e.r8(AST + AO["live.del_w"]), raw)
raw.clear()
queue((0x112, 1, 103), (0x012, 2, 104))
tick(24100)
check("... not when the sequence edits another pattern now, nor for a pad's cell: skipped, the queue emptied",
      raw == [] and e.r8(AST + AO["live.del_r"]) == e.r8(AST + AO["live.del_w"]), raw)
raw.clear()
queue(*[(0x112, 2, 200 + i) for i in range(10)])
tick(24200)
n1 = len(raw)
tick(24300)
check("... eight a frame (the rest the next frame)", n1 == 8 and len(raw) == 10, (n1, len(raw)))
del e.stubs[0x08093E9C]

# Clear: stock's SEQS CLR clears only on the SEQS screen (app + 0x8ca4 == 0x2c); the Keys screens may too now
from unicorn.arm_const import UC_ARM_REG_CPSR  # noqa: E402
check("the CLR gate is ours (a bl to ks_clr_gate at 0x08098456)", img[0x08098456 - 0x08040000 + 4:0x08098456 - 0x08040000 + 10]
      == bytes.fromhex("00bf00bf00bf"))
SCREEN = 0x24020088 + 0x8CA4
gate = {}
for screen in (0x2C, 0x2B, 0x31, 0x2E):
    e.uc.mem_write(SCREEN, bytes([screen]))
    e.call(e.sym["ks_clr_gate"], 0x24020088)
    gate[screen] = bool(e.uc.reg_read(UC_ARM_REG_CPSR) & (1 << 30))
check("... clears on SEQS (0x2c), the Keys grid (0x2b) and the piano (0x31), nowhere else (the Mixer 0x2e)",
      gate == {0x2C: True, 0x2B: True, 0x31: True, 0x2E: False}, gate)

# ---- SCL 2c: the 106 scales on the real page: scales2.c's table and list, knob 3 through all of them ----
import csv  # noqa: E402

LIST = list(csv.DictReader(open("testdata/keys_scales.csv")))
e.stubs[0x08099504] = param_get
e.call("scales_poll", SDRAM, count=5_000_000)            # theme.c's call on the GUI task's first frame
tags106 = []
e.stub(0x080A3DEC, fn=lambda: tags106.append(e.cstr(e.arg(1) & 0xFFFFFFFF)))   # text set: the header's tag among them
app[0x89] = 0
e.call(0x080AD978, VIEW, count=200_000_000)
tick(30000)
shown = lambda: [c for c in kids(G) if cells[0] <= c <= cells[-1]]     # the squares in the grid now (the rest are stock's spares)
bad, t = [], 30100
for v in range(1, 106):
    raw.clear()
    tags106.clear()
    knob(3, 400)
    if raw != [(0x6E, TAG, 0x233, 0x89, v)]:
        bad.append((v, "posted", raw[:2]))
        break
    app[0x89] = v
    e.call(0x080AD978, VIEW, count=200_000_000)          # stock's refresh: the grid laid out in the scale
    tick(t)
    t += 100
    pcs = {e.r32(c + 0x38) % 12 for c in shown()}
    root = e.r32(cells[0] + 0x38) % 12
    if LIST[v]["notes"] and pcs != {(root + int(x)) % 12 for x in LIST[v]["notes"].split()}:
        bad.append((v, "grid", sorted(pcs), root, LIST[v]["notes"]))
    if LIST[v]["header"] not in tags106:
        bad.append((v, "header tag", tags106))
check("knob 3 walks all 106 scales one by one; the page lays each out, its header tag on top", not bad, bad[:3])
raw.clear()
knob(3, 400)
check("... and stops at the last, Zang Zanj S (105)", raw == [], raw)
app[0x89] = 40
knob(3, -400 * 60)                                       # past the start (the counts are 16 bits: 81 steps at most)
check("... turned far back: one post, Chromatic (0)", [r[4] for r in raw] == [0], raw)
del e.stubs[0x080A3DEC]


def chords_in(v):
    """chord mode's names on the bottom row in scale v"""
    app[0x89] = v
    e.call(0x080AD978, VIEW, count=200_000_000)
    tick(t + 100)
    e.stub(0x0808EE54, lambda: texts.append(("big", e.cstr(e.arg(0)))))
    e.stub(0x0808F23C, lambda: texts.append(("small", e.cstr(e.arg(0)))))
    e.stub(0x0808EA22)
    e.stub(0x0808E994)
    e.stub(0x080BA3FC, value=0)
    ys = min(rect(c)[1] for c in shown())
    low = sorted([c for c in shown() if rect(c)[1] == ys], key=lambda c: rect(c)[0])
    out = [(NOTE_NAMES[e.r32(c + 0x38) % 12], name(c)) for c in low]
    for a in DRAWN:
        del e.stubs[a]
    return out


tap(3, t)                                                # Chords tapped: chord mode on
got = chords_in(93)
check("chord mode in a new maqam (Segah S, 0 1 3 5 7 8 10): its own triads, i II III iv v-dim VI vii",
      [[c[0][len(n):]] if c else c for n, c in got][:7] == [["m"], [""], [""], ["m"], ["o"], [""], ["m"]], got)
got = chords_in(65)
check("chord mode in a 9-note maqam (Kuchek): the squares stay stock's (chord mode takes 3 .. 8 notes)",
      len(got) == 10 and all(c == [] or c[0] in [n + str(o) for o in range(-2, 10)] for n, c in got), got)
tap(3, t + 300)

print()
print(f"{fails} failure(s)")
sys.exit(1 if fails else 0)
