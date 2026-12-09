"""The Mixer's strip (Solo | Mute | Outs | Cue, src/mix2.c mix2_tick + shorten(), SEQ 0o) under Unicorn: draw order,
the shortened cells, the Outs page's Out 4 text.

Real firmware runs for: the boot's data copy, the parameter registry (FUN_0808c158), stock's Mixer view built by its
own constructor (FUN_080b5f98, at GUI + 0x1000 as the GUI's constructor puts it), the title bar (FUN_080ab614),
stock's widget, button, label (FUN_080c3b98) and draw code, its set-mode; this build's bank 2 (out/bank2.bin) with
master.c's SDRAM block mapped, so ours runs as on the unit: meter_view_tick -> solo_tick -> mix2_tick (the first tick
builds the strip, brings its buttons to the front, shortens the cells), solo_set_mode, solo_msg.
Stubbed: b2_live (1; 0 for the stock reference run: no strip, stock's 54 px cells), stock's Mixer tick (FUN_080b6600:
reads the engine), stock's settings lookup / set for our ids only (Phones Out, out4pads), a pad's Output (param 0x95)
from a table, messages up (FUN_080aed14), set-screen (FUN_0809eaec, recorded), the Mixer's notification handler
(FUN_080b5c70, the app's pad refresh), the rect fill (FUN_08041c68: drawn into an 8-bit buffer here, as preview.py).
NOT from the app: the pad names and level texts are written into the cells' labels here (the app's refresh, msg 0x67,
reads pad records that are not built in the emulator). As preview/0o/mixer_preview.py, which this borrows its setup from.
"""
import struct
import sys

from emu import Emu

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+fx2+munchi+master+fault+cave/BLACKBOX.bin"
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


DATA_SRC, DATA_LEN = 0x080F1D80, 0xF8
SDRAM = 0xC0000000
GUI = 0x24100000
VIEW = GUI + 0x1000                                       # the Mixer view (stock's lives in the GUI object)
TITLEBAR = GUI + 0x280 + 0x3C
HEAP, HEAP_END = 0x24060000, 0x24078000
MIXS = SDRAM + 0x56800 + 0x48110                          # mix.h MIX_OFFSET: struct mix_state
BTN = [MIXS + 0x888 + k * 0xB4 for k in range(4)]         # the strip's buttons: Solo, Mute, Outs, Cue (ids 0x804..)
SOLO, MUTE, OUTS, CUE = 0x804, 0x805, 0x806, 0x807
MIX_SETTINGS, MIX_CELL = 0x24020088 + 0x8C90, 0x24020088 + 0x3038
P_PHONES, P_OUT4 = 0x13F, 0x13E
CELL0, CELL_SIZE = 0x3AC, 0x1A0
BG, NAME, LEVEL, THIRD = 0x40, 0x74, 0xCC, 0x124          # a cell's widgets, by the offset of their rects
TEXT = 0x31 - 4                                           # a label's text, from its rect (label + 0x31; the title's too)
NAMES = ["KICK", "SNARE", "HAT", "OHAT", "CLAP", "TOM", "RIM", "PERC",
         "BASS", "LEAD", "PAD", "CHORD", "VOX", "FX", "LOOP", "BREAK"]
W, H = 320, 240
CANVAS, CTX, BUF = 0x70000000, 0x70000100, 0x70001000
STR, FLAGS, MSGBUF = 0x7001F000, 0x7001F100, 0x7001F300
img = open(IMG, "rb").read()
word = lambda a: struct.unpack_from("<I", img, a - 0x08040000)[0]


def cell(i):
    return VIEW + CELL0 + i * CELL_SIZE


class Mixer:
    """stock's Mixer view in a fresh emulator; live: b2_live's answer (0: stock's, no strip)"""

    def __init__(self, live):
        self.e = e = Emu(IMG, "out/cave.elf")
        e.uc.mem_write(0x24000000, img[DATA_SRC - 0x08040000: DATA_SRC - 0x08040000 + DATA_LEN])
        for a in (0x38800000, 0x58024000):
            e.uc.mem_map(a, 0x1000)
        e.uc.mem_map(SDRAM, 0xA0000)
        e.w32(0x38800F70, SDRAM)                           # master_block(): base + check word (master.c)
        e.w32(0x38800F74, SDRAM ^ 0x5052534D)
        e.uc.mem_write(0x08100000, open("out/bank2.bin", "rb").read())   # this build's bank 2
        e.uc.mem_map(GUI, 0x80000)
        e.w32(0x2400008C, HEAP)
        e.w32(0x24000088, HEAP_END)
        e.call(0x0808C158, word(0x08097820), count=200_000_000)   # the parameter registry
        e.stub(e.sym["b2_live"] & ~1, value=live)
        e.call(0x080B5F98, VIEW, count=200_000_000)        # stock's Mixer view constructor
        e.call(0x080AB614, TITLEBAR, count=50_000_000)     # the title bar
        e.uc.mem_write(TITLEBAR + 0x13C + 0x31, b"Mixer\0")
        self.settings, self.output, self.screens = {}, {}, []

        def setting_get():
            if e.arg(0) in (MIX_SETTINGS, MIX_CELL):
                e.ret(self.settings.get((e.arg(0), e.arg(1)), 0))

        def setting_set():
            if e.arg(0) in (MIX_SETTINGS, MIX_CELL):
                self.settings[(e.arg(0), e.arg(1))] = e.arg(2)
                e.ret()

        def param_get():
            if e.arg(2) == 0x95:
                e.w32(e.arg(3), self.output.get(e.r32(e.arg(1) + 4) & 0xFFFF, 0))
                e.ret(1)

        e.stubs[0x08093E9C] = setting_get
        e.stubs[0x08093ECC] = setting_set
        e.stubs[0x08099504] = param_get
        e.stub(0x080AED14)                                 # messages to the app
        e.stub(0x080B6600)                                 # stock's Mixer tick: reads the engine, not built here
        e.stub(0x0809EAEC, lambda: self.screens.append(e.arg(1)))   # stock's set-screen: recorded
        e.stub(0x080B5C70)                                 # the Mixer's notifications (the app's pad refresh)
        e.uc.mem_map(0x70000000, 0x20000)
        e.uc.mem_write(CANVAS, struct.pack("<IHHBB", BUF, W, H, 5, 1) + bytes(6))
        e.uc.mem_write(CTX, bytes([1, 1, 0, 0]) + struct.pack("<I", CANVAS))
        e.stub(0x08041C68, self.fill)
        for i in range(16):                                # pads: names and level texts (the app's refresh)
            c = cell(i)
            e.uc.mem_write(c + 0x188, b"\x01\x01")         # content; not muted
            e.uc.mem_write(c + 0x30, b"\x00")              # not hidden
            for off, s in ((0x70, NAMES[i]), (0xC8, "0.0")):
                e.uc.mem_write(STR, (s + "\0").encode())
                e.call(0x080C3B98, c + off, STR)
        self.show(0)                                       # the first show and tick: the strip built, cells shortened

    def fill(self):
        e = self.e
        c, r, cv = e.arg(1) & 0xFF, e.arg(2), e.arg(3)
        w, h, x, y = struct.unpack("<4H", e.uc.mem_read(r + 4, 8))
        buf, cw, ch = struct.unpack("<IHH", e.uc.mem_read(cv, 8))
        top = ch - y - h
        x0, x1 = max(x, 0), min(x + w, cw)
        for row in range(max(top, 0), min(top + h, ch)):
            if x1 > x0:
                e.uc.mem_write(buf + row * cw + x0, bytes([c]) * (x1 - x0))

    def draw(self, w):
        fn = self.e.r32((self.e.r32(w) & 0xFFFFFFFF) + 4) & 0xFFFFFFFF
        self.e.call(fn & ~1, w, CTX, count=200_000_000)

    def screen(self):
        """the Mixer page as the unit draws it: a full pass, the overlay pass, the title; palette indices, rows top down"""
        e = self.e
        e.uc.mem_write(BUF, bytes(W * H))
        self.draw(VIEW)
        e.uc.mem_write(CTX, bytes([0, 1]))
        self.draw(VIEW)
        e.uc.mem_write(CTX, bytes([1, 1]))
        self.draw(TITLEBAR)
        return bytes(e.uc.mem_read(BUF, W * H))

    def alone(self, w):
        """one widget drawn by itself on a blank buffer"""
        self.e.uc.mem_write(BUF, bytes(W * H))
        self.draw(w)
        return bytes(self.e.uc.mem_read(BUF, W * H))

    def tick(self):
        fn = self.e.r32((self.e.r32(VIEW) & 0xFFFFFFFF) + 0) & 0xFFFFFFFF
        self.e.call(fn & ~1, VIEW, FLAGS, count=200_000_000)

    def show(self, mute_mode):
        self.e.call("solo_set_mode", VIEW, mute_mode, count=50_000_000)
        self.tick()

    def strip(self, bid):
        """a strip button pressed then released (type 1, 2; id at + 0xc); a screen change shown"""
        self.screens.clear()
        for kind in (1, 2):
            self.e.uc.mem_write(MSGBUF, struct.pack("<H", kind) + bytes(10) + struct.pack("<H", bid) + bytes(18))
            self.e.call("solo_msg", VIEW, MSGBUF, count=50_000_000)
        if self.screens:
            self.show(int(self.screens[-1] == 0x2F))
        else:
            self.tick()

    def children(self):
        """the view's child list: head at view + 0x1c, next at child + 0x24"""
        out, c = [], self.e.r32(VIEW + 0x1C) & 0xFFFFFFFF
        while c and len(out) < 200:
            out.append(c)
            c = self.e.r32(c + 0x24) & 0xFFFFFFFF
        return out

    def rect(self, a):
        return struct.unpack("<4i", self.e.uc.mem_read(a, 16))

    def text(self, rect_at):
        return self.e.cstr(rect_at + TEXT)


stock, m = Mixer(0), Mixer(1)
e = m.e

# ---- 1. draw order: the strip's buttons over stock's side panels ----
PANELS = [(288, 1, 30, 109), (288, 111, 30, 109), (1, 111, 30, 109), (1, 1, 30, 109)]
kids = m.children()
panels = [c for c in kids if m.rect(c + 4) in PANELS]
check("the strip's four buttons are in the view's child list (built by the first tick)",
      all(b in kids for b in BTN), [hex(b) for b in BTN if b not in kids])
check("... the buttons: Solo | Mute | Outs | Cue, 80 x 32 each along the bottom",
      [m.rect(b + 4) for b in BTN] == [(80 * k, 0, 80, 32) for k in range(4)], [m.rect(b + 4) for b in BTN])
check("stock's four side panels found by their rects", len(panels) == 4, [m.rect(c + 4) for c in kids])
# Which end of the list is drawn last is found here, not assumed: every child's draw function (vtable word 1) is hooked
# and the children's order of drawing recorded through a real draw of the page.
drawn = []
for f in {(e.r32((e.r32(c) & 0xFFFFFFFF) + 4) & 0xFFFFFFFF) & ~1 for c in kids}:
    e.stubs[f] = lambda: drawn.append(e.arg(0)) if e.arg(0) in kids else None
m.screen()
first_pass = drawn[:len(kids)]                             # the full pass (the overlay pass repeats it)
check("the full pass draws every child once, in the list's order from view + 0x1c (the tail last, on top)",
      first_pass == kids, [kids.index(c) if c in kids else hex(c) for c in first_pass])
order = [first_pass.index(c) for c in BTN + panels] if all(c in first_pass for c in BTN + panels) else None
check("every strip button is drawn after every side panel (stock's panels no longer cover the strip's ends)",
      order is not None and min(order[:4]) > max(order[4:]), order)
for f in list(e.stubs):
    if f in {(e.r32((e.r32(c) & 0xFFFFFFFF) + 4) & 0xFFFFFFFF) & ~1 for c in kids}:
        del e.stubs[f]

# The picture: every pixel of the Solo button's corner (x 0..31, the strip's 32 rows at the bottom; stock's bottom-left
# panel spans x 1..30, y 1..109 from the bottom, so it would cover this corner if drawn after) is what the button
# draws by itself there. Comparing against the button's own drawing, not a colour, holds for any theme and label; the
# corner must hold more than one colour (the label's "S"), so the comparison is not of two plain fills.
full = m.screen()
solo = m.alone(BTN[0])
corner = lambda px: [px[y * W + x] for y in range(H - 32, H) for x in range(32)]
diff = [(x, y) for y in range(H - 32, H) for x in range(32) if full[y * W + x] != solo[y * W + x]]
check("the Solo button's corner (x 0..31, bottom 32 rows) holds its label: more than one colour drawn there",
      len(set(corner(solo))) > 1, set(corner(solo)))
check("... and the Mixer page shows that corner as the button draws it (no side panel over it)",
      not diff, f"{len(diff)} pixels differ, first {diff[:4]}")
cue = m.alone(BTN[3])
diff = [(x, y) for y in range(H - 32, H) for x in range(W - 32, W) if full[y * W + x] != cue[y * W + x]]
check("... the Cue button's corner (x 288..319) likewise (the bottom-right panel)", not diff,
      f"{len(diff)} pixels differ, first {diff[:4]}")

# ---- 2. the cells: 46 high, rows at y 33 + 47 k, the labels where stock has them from the cell's bottom ----
off = lambda mx, i, k: mx.rect(cell(i) + k)[1] - mx.rect(cell(i) + 4)[1]
check("stock's reference run (b2_live 0): no strip, stock's 54 px cells at y 1 + 55 k",
      all(b not in stock.children() for b in BTN)
      and all(stock.rect(cell(i) + 4)[1::2] == (1 + 55 * (i // 4), 54) for i in range(16)),
      [stock.rect(cell(i) + 4) for i in range(16)])
print("     stock's offsets from the cell's bottom (y, h): bg", (off(stock, 0, BG), stock.rect(cell(0) + BG)[3]),
      "name", (off(stock, 0, NAME), stock.rect(cell(0) + NAME)[3]),
      "level", (off(stock, 0, LEVEL), stock.rect(cell(0) + LEVEL)[3]),
      "third", (off(stock, 0, THIRD), stock.rect(cell(0) + THIRD)[3]))
bad = {}
DROP = {NAME: 2, LEVEL: 0, THIRD: 0}                       # the name 2 below stock's (Roi, 2026-12-09): 27 .. 43
for i in range(16):
    cx, cy, cw, ch = m.rect(cell(i) + 4)
    sx, sy, sw, sh = stock.rect(cell(i) + 4)
    if (ch, cy, cx, cw) != (46, 33 + 47 * (i // 4), sx, sw):
        bad.setdefault("cell", []).append((i, (cx, cy, cw, ch)))
    bx, by, bw, bh = m.rect(cell(i) + BG)
    if bh != 46 or by != cy:
        bad.setdefault("background", []).append((i, (bx, by, bw, bh)))
    lx, ly, lw, lh = m.rect(cell(i) + LEVEL)
    if ly - cy < 11 or ly + lh > cy + ch:
        bad.setdefault("level", []).append((i, ly - cy, ly + lh - cy))
    nx, ny, nw, nh = m.rect(cell(i) + NAME)
    if ny < ly + lh - 1 or ny + nh > cy + ch - 2:          # boxes may share 1 row (the letters don't reach it: below)
        bad.setdefault("name", []).append((i, ny - cy, ny + nh - cy))
    for k in (NAME, LEVEL, THIRD):
        if off(m, i, k) != off(stock, i, k) - DROP[k] or m.rect(cell(i) + k)[3] != stock.rect(cell(i) + k)[3]:
            bad.setdefault("offsets", []).append((i, hex(k), off(m, i, k), off(stock, i, k)))
check("every cell 46 high at y 33 + 47 row, x and width as stock's", "cell" not in bad, bad.get("cell"))
check("every cell's background 46 high, at the cell's bottom", "background" not in bad, bad.get("background"))
check("every level label 11 or more above the cell's bottom (clear of the pan bar, 1..10) and inside its top",
      "level" not in bad, bad.get("level"))
check("every name label above its level label (the boxes share at most 1 row) and 2 or more below the cell's top",
      "name" not in bad, bad.get("name"))
check("the level and third labels keep stock's offsets from the cell's bottom, the name 2 lower; stock's heights",
      "offsets" not in bad, bad.get("offsets"))

# the letters as drawn (the full Mixer page): in every cell the name's inked rows and the level's are 2 or more apart,
# and the name's top row is 2 or more under the cell's top edge (at stock's offset it touched it: preview 2026-12-09).
# Measured left of the meter column (x + 3 .. x + w - 10); rows counted up from the cell's bottom.
px = m.screen()
ink = {}
for i in range(16):
    cx, cy, cw, ch = m.rect(cell(i) + 4)
    bg = px[(H - 1 - (cy + ch // 2)) * W + cx + 2]
    rows = [o for o in range(12, ch - 1)
            if any(px[(H - 1 - (cy + o)) * W + xx] != bg for xx in range(cx + 3, cx + cw - 10))]
    lvl = [o for o in rows if o < 28]
    nam = [o for o in rows if o >= 27 and o not in lvl]
    ink[i] = (lvl[0], lvl[-1], nam[0], nam[-1]) if lvl and nam else rows
check("drawn: in every cell the name's letters are 2+ rows above the level's and 2+ rows under the top edge",
      all(len(v) == 4 and v[2] - v[1] >= 3 and ch - 1 - v[3] >= 3 for v in ink.values()), ink)

# ---- the Outs page, Phones Out = Out 4: the pad on Out 4 says so ----
pid = lambda i: 0x100 | (i // 4) << 4 | (i % 4)
for i, v in enumerate([0, 1, 2, 3, 4, 5, 6, 7, 8, 0, 1, 2, 0, 1, 2, 0]):
    m.output[pid(i)] = v
m.settings[(MIX_SETTINGS, P_PHONES)] = 0
m.strip(OUTS)
on_master = m.text(cell(9) + LEVEL)
check("Outs page: the level labels show the Output (pad 9 on Master; not the level text '0.0')",
      on_master not in ("", "0.0") and m.text(cell(1) + LEVEL) != on_master,
      (on_master, m.text(cell(1) + LEVEL)))
m.settings[(MIX_SETTINGS, P_PHONES)] = 2                   # Phones Out = Out 4
m.settings[(MIX_CELL, P_OUT4)] = 1 << 9                    # the project's mask: pad 9 on Out 4
m.tick()
check("... Phones Out = Out 4, pad 9 in the out4 mask: its level label reads Out4",
      m.text(cell(9) + LEVEL) == "Out4", m.text(cell(9) + LEVEL))
check("... the other pads keep their Output (pad 0 as before)", m.text(cell(0) + LEVEL) == on_master,
      (m.text(cell(0) + LEVEL), on_master))
check("... and the name labels are untouched", [m.text(cell(i) + NAME) for i in range(16)] == NAMES,
      [m.text(cell(i) + NAME) for i in range(16)])

print()
print(f"{fails} failure(s)")
sys.exit(1 if fails else 0)
