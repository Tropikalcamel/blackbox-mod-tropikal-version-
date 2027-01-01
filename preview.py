"""Screen preview (SEQ 0k): stock's own drawing code, run in the emulator, writes the screen to a PNG.

    python3 preview.py [theme] [--font NAME] [--page keys]    theme: Stock (default), Midnight, "Blue LCD", "Amber VFD"
    python3 preview.py [theme] --compare-fonts [--with FONT.txt ...]   every font in host/fonts beside stock's

Writes preview/matrix-*.png (2x size): the Mode Matrix on Main, its A - D pop-up open, and Follow on pattern C.
--page dots writes preview/dots-*.png: the note editor's "..." menu (Keys, then a Drum sequence), see dots_pictures.py.
--page keys writes preview/keys-*.png instead: the Keys screen with its strip (SEQ 0l), a scale turned on knob 3, the INFO strip, the
  arp strip with its type list and its GTE and SPD numbers (and GTE's on the piano, drawn in the unit's two passes), the chord box,
  stock's pad overlay over it, SEQ mode, and the piano (the first Keys page) with the strip and its arp box.
--compare-fonts writes preview/fonts-matrix-<theme>.png (a row per font: Main | Follow) and fonts-sheet-<theme>.png.

How it draws (firmware 3.1.9, seqmod image):
  - The boot's data copy (0x080f1d80 -> 0x24000000, 0xf8 bytes) is done when the emulator starts: it holds the 34-colour
    palette and the font record at 0x240000d0 {0x080ecdc4, 6 x 8}. Text is that 6 x 8 font drawn 2 x 2 (12 x 16 a
    character), pixel by pixel (FUN_0808f524); without the copy every text measures 0 wide and labels lay out empty.
  - A widget draws through its vtable slot 1 (+4) with a context {u8 1, u8 1, -, canvas*}; a container draws its
    children from the tail (+0x1c, prev +0x24) to the head, hidden ones (+0x30) skipped, so the head is drawn last.
  - The canvas is stock's: {buf, u16 w, u16 h, u8 format 5 (8-bit palette index), u8 rotation 1 (rows flipped)}.
  - Rect fills go to the display's DMA2D fill (0x08041c68): done here in Python. Text needs no DMA2D.
  - Colour 0 is see-through: it shows the layer clear under it, palette 2 (theme.c's theme_clear).
  - The parameter registry is built as the app's init builds it (FUN_0808c158), so the rows are stock's real rows.
The Mode Matrix itself is set up as test_seqpage.py sets up stock's real list view (its first part is run here).
"""
import contextlib
import io
import os
import re
import struct
import sys
import zlib

os.chdir(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, ".")
import emu  # noqa: E402

DATA_SRC, DATA_LEN = 0x080F1D80, 0xF8
_init = emu.Emu.__init__


def _boot_init(self, image, *a, **k):
    """as the boot does before main: the data copy (palette, font record ..) into 0x24000000"""
    _init(self, image, *a, **k)
    raw = open(image, "rb").read()
    self.uc.mem_write(0x24000000, raw[DATA_SRC - 0x08040000: DATA_SRC - 0x08040000 + DATA_LEN])


emu.Emu.__init__ = _boot_init

PAGE = sys.argv[sys.argv.index("--page") + 1] if "--page" in sys.argv else "matrix"
if PAGE not in ("keys", "roll", "gen", "drum", "euclid", "mut", "matrix", "follow", "dots", "auto", "padmod"):
    sys.exit("--page keys | roll | gen | drum | euclid | mut | auto | padmod")


def setup(test, cut):
    """a test's own setup of a page (stock's real view, ours on it), run up to its first check of what a tap does"""
    src = open(test, encoding="utf-8").read()
    if PAGE in ("drum", "euclid", "mut", "dots"):          # the mode list's hooks are in the sequencer build only
        src = src.replace("+seqfix+fx2+", "+seqfix+seqmod+fx2+")
    gl = {"__name__": "preview"}
    with contextlib.redirect_stdout(io.StringIO()):
        exec(compile(src[:src.index(cut)], test, "exec"), gl)
    if gl.get("fails"):
        sys.exit(f"{test}'s setup failed ({gl['fails']} check(s)): no preview")
    return gl


if PAGE == "padmod":
    # The pad parameter pop-up over stock's real PadView, with AUT 1b's fourth row. test_padmod.py's gui_rig builds
    # the view, the registry and the pop-up; only the drawing is added here.
    sys.argv = [sys.argv[0]]                          # the rig reads none of our flags
    import test_padmod                                # noqa: E402
    R = test_padmod.gui_rig()
    e, VIEW, GUI = R["e"], R["PADVIEW"], R["GUI"]
    img = R["img"]
    TITLE_TEXT = "Pad 1"
elif PAGE == "keys":
    # stock's Keys view with the strip on it, as test_keystrip.py builds it (registry, view, refresh, first frame)
    g = setup("test_keystrip.py", "# ---- ARP and Latch ----")
    e, VIEW, GUI = g["e"], g["VIEW"], g["GUI"]
    img = open(g["IMG"], "rb").read()
    e.call(0x080AB614, GUI + 0x280 + 0x3C, count=50_000_000)     # the root's title bar, built by its own constructor
    TITLE_TEXT = "Keys"
elif PAGE in ("roll", "gen", "drum", "euclid", "mut", "dots", "auto"):
    # stock's piano roll view with the strip on it, as test_pianostrip.py builds it (constructor, first frame)
    g = setup("test_pianostrip.py", 'check("a later frame does not build again"')
    e, VIEW, GUI = g["e"], g["V"], 0x24100000
    img = open(g["IMG"], "rb").read()
    for a in (0x0808EA22, 0x0808E994, 0x0808EA7E, 0x0808F23C, 0x080AEAF8):
        e.stubs.pop(a, None)                     # the test's drawing stubs: stock draws from here on
    e.uc.mem_map(GUI, 0x80000)
    e.call(0x080AB614, GUI + 0x280 + 0x3C, count=50_000_000)     # the root's title bar
    TITLE_TEXT = "Seq 1"
else:
    # stock's real list view as the Mode Matrix, as test_seqpage.py builds it (up to its pattern-button checks)
    g = setup("test_seqpage.py", 'press()\ncheck("pattern button tapped')
    e, VIEW, GUI = g["e"], g["VIEW"], g["GUI"]
    img = open(g["IMG"], "rb").read()
    TITLE_TEXT = e.cstr(g["INFO"] + 8)
data = img[DATA_SRC - 0x08040000: DATA_SRC - 0x08040000 + DATA_LEN]

# the title bar's update (every frame) copies the page's title in: here straight from the page's
TITLE = GUI + 0x280 + 0x3C + 0x13C
if PAGE != "padmod":
    e.uc.mem_write(TITLE + 0x31, TITLE_TEXT.encode() + bytes(1))

if PAGE in ("matrix", "follow"):
    # the parameter registry, as the app's init builds it (FUN_0808c158, bl @0x08097814, seqmod_register inside)
    REG_CTX = struct.unpack_from("<I", img, 0x08097820 - 0x08040000)[0]
    e.call(0x0808C158, REG_CTX, count=200_000_000)
    del e.stubs[0x080A5038]                      # the test's row recorder: stock's real rows from here on
    g["note"](0x66, cell=0x100)

W, H = 320, 240
if PAGE != "padmod":                              # the rig already mapped it
    e.uc.mem_map(0x70000000, 0x20000)             # the picture: memory of its own, clear of the heap
CANVAS, CTX, BUF = 0x70000000, 0x70000100, 0x70001000
e.uc.mem_write(CANVAS, struct.pack("<IHHBB", BUF, W, H, 5, 1) + bytes(6))
e.uc.mem_write(CTX, bytes([1, 1, 0, 0]) + struct.pack("<I", CANVAS))


def fill():
    """the display's rect fill (DMA2D register-to-memory), 0x08041c68(display, colour, rect, canvas): rect w + 4,
    h + 6, x + 8, y + 0xa (y up); the canvas's rows flipped; an 8-bit canvas takes the colour's low byte"""
    c, r, cv = e.arg(1) & 0xFF, e.arg(2), e.arg(3)
    w, h, x, y = struct.unpack("<4H", e.uc.mem_read(r + 4, 8))
    buf, cw, ch = struct.unpack("<IHH", e.uc.mem_read(cv, 8))
    top = ch - y - h
    x0, x1 = max(x, 0), min(x + w, cw)
    for row in range(max(top, 0), min(top + h, ch)):
        if x1 > x0:
            e.uc.mem_write(buf + row * cw + x0, bytes([c]) * (x1 - x0))


e.stub(0x08041C68, fill)


def draw(w):
    fn = e.r32((e.r32(w) & 0xFFFFFFFF) + 4) & 0xFFFFFFFF
    e.call(fn & ~1, w, CTX, count=200_000_000)


THEMES = {"Stock": [struct.unpack_from("<I", data, 4 * i)[0] for i in range(34)]}
for name, body in re.findall(r"/\* (\w[\w ]*) \*/\s*\{([^}]*)\}", open("src/theme_palettes.inc", encoding="utf-8").read()):
    THEMES[name] = [int(x, 16) for x in re.findall(r"0x([0-9a-f]{8})u", body)]


def chunk(kind, body):
    return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)


def colours(theme):
    pal = list(THEMES[theme])
    pal[0] = pal[2]                               # see-through: the layer clear under it
    return [struct.pack(">I", pal[c] if c < len(pal) else 0xFFFF00FF)[1:] for c in range(256)]


def screen(theme="Stock", passes=False):
    """the list view and the title bar, drawn by stock's code: H rows of W RGB triples. passes: as the unit's GUI task
    draws a frame where only a background mark was set (a widget's + 0x32, or'd into ctx[1] by its tick: the piano's
    keys every frame): a whole draw, then one with ctx {0, 1} over it, without clearing"""
    e.uc.mem_write(BUF, bytes(W * H))
    draw(VIEW)
    if passes:
        e.uc.mem_write(CTX, bytes([0, 1]))
        draw(VIEW)
        e.uc.mem_write(CTX, bytes([1, 1]))
    if PAGE != "padmod":                            # that rig builds no root title bar
        draw(GUI + 0x280 + 0x3C)
    rgb, px = colours(theme), bytes(e.uc.mem_read(BUF, W * H))
    return [[rgb[c] for c in px[y * W:(y + 1) * W]] for y in range(H)]


def save(path, pixels, scale=2):
    """pixels: rows of RGB triples (bytes of 3)"""
    h, w = len(pixels), len(pixels[0])
    rows = []
    for line in pixels:
        raw = bytes(1) + b"".join(p * scale for p in line)
        rows.extend([raw] * scale)
    png = (bytes([0x89]) + b"PNG" + bytes([13, 10, 26, 10])
           + chunk(b"IHDR", struct.pack(">IIBBBBB", w * scale, h * scale, 8, 2, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(b"".join(rows))) + chunk(b"IEND", b""))
    open(path, "wb").write(png)
    print("wrote", path)


def shot(path, theme="Stock", scale=2, passes=False):
    save(path, screen(theme, passes), scale)


# ---- fonts: host/fonts/*.txt, swapped in through the font record (0x240000d0 {table, 6, 8}, in RAM) ----
sys.path.insert(0, "host/fonts")
import fontfile  # noqa: E402

STOCK_FONT = fontfile.stock_table(img)
FONT_RAM = 0x7001C000                             # a font's table in the emulator (in the picture's memory)


def use_font(name):
    """'stock' or a host/fonts name; the same 6 x 8, so nothing is laid out again"""
    if name == "stock":
        e.w32(0x240000D0, fontfile.FONT_ADDR)
        return STOCK_FONT
    table = fontfile.load(name if name.endswith(".txt") else fontfile.path_of(name), STOCK_FONT)
    e.uc.mem_write(FONT_RAM, table)
    e.w32(0x240000D0, FONT_RAM)
    return table


def sheet(table, theme):
    """the 96 glyphs as the big text draws them (2 x 2), 16 a row, in the theme's text (3) on its background (2)"""
    rgb = colours(theme)
    bg, fg = rgb[2], rgb[3]
    cw, ch, pad = 16, 22, 6
    w, h = 16 * cw + 2 * pad, 6 * ch + 2 * pad
    px = [[bg] * w for _ in range(h)]
    for i in range(96):
        gx, gy = pad + (i % 16) * cw + 2, pad + (i // 16) * ch + 3
        for r in range(8):
            bits = table[i * 8 + r]
            for col in range(6):
                if bits & (0x80 >> col):
                    for dy in range(2):
                        for dx in range(2):
                            px[gy + r * 2 + dy][gx + col * 2 + dx] = fg
    return px


def stack(blocks, gap=6, horizontal=False, fill=bytes(3)):
    """pictures (rows of RGB) side by side or one under the other, gap pixels apart"""
    if horizontal:
        h = max(len(b) for b in blocks)
        out = [[] for _ in range(h)]
        for k, b in enumerate(blocks):
            for y in range(h):
                out[y] += (b[y] if y < len(b) else [fill] * len(b[0])) + ([fill] * gap if k < len(blocks) - 1 else [])
        return out
    w = max(len(b[0]) for b in blocks)
    out = []
    for k, b in enumerate(blocks):
        out += [row + [fill] * (w - len(row)) for row in b]
        if k < len(blocks) - 1:
            out += [[fill] * w for _ in range(gap)]
    return out


def compare_fonts(theme, fonts):
    """one picture: a row per font (Main | Follow); another: their glyph sheets"""
    tag = theme.replace(" ", "").lower()
    mains = []
    for f in fonts:
        use_font(f)
        mains.append(screen(theme))
    g["tap"](1)
    rows = []
    for f, main in zip(fonts, mains):
        use_font(f)
        rows.append(stack([main, screen(theme)], horizontal=True))
    g["tap"](0)
    use_font("stock")
    save(f"preview/fonts-matrix-{tag}.png", stack(rows, gap=10))
    save(f"preview/fonts-sheet-{tag}.png", stack([sheet(use_font(f), theme) for f in fonts], gap=10), scale=2)
    use_font("stock")


if __name__ == "__main__":
    args = sys.argv[1:]
    font = "stock"
    if "--font" in args:
        i = args.index("--font")
        font = args[i + 1]
        del args[i:i + 2]
    if "--page" in args:
        del args[args.index("--page"):args.index("--page") + 2]
    compare = "--compare-fonts" in args
    if compare and PAGE != "matrix":
        sys.exit("--compare-fonts draws the Mode Matrix: leave out --page")
    args = [a for a in args if a != "--compare-fonts"]
    extra = []                                    # --with FILE.txt: a font kept outside host/fonts (one not ours)
    while "--with" in args:
        i = args.index("--with")
        extra.append(os.path.abspath(args[i + 1]) if not os.path.isabs(args[i + 1]) else args[i + 1])
        del args[i:i + 2]
    theme = args[0] if args else "Stock"
    if theme not in THEMES:
        sys.exit(f"themes: {', '.join(THEMES)}")
    if font != "stock" and not font.endswith(".txt") and font not in fontfile.names():
        sys.exit(f"fonts: stock, {', '.join(fontfile.names())}, or a .txt path")
    os.makedirs("preview", exist_ok=True)
    if compare:
        compare_fonts(theme, ["stock"] + fontfile.names() + extra)
        sys.exit(0)
    use_font(font)
    tag = theme.replace(" ", "").lower() + ("" if font == "stock" else "-" + font)
    if PAGE == "padmod":
        # The pop-up as it stands when INFO is pressed on a pad parameter: three modulation rows and, since AUT 1b,
        # "Automate". Then the same after a real tap on that row, which is what the row says afterwards.
        BOX, PTICK = R["BOX"], R["PTICK"]
        def pm_frame():
            e.call(PTICK, VIEW, 0x2407F000, count=20_000_000)
            e.uc.mem_write(BOX + 0x32, bytes([1]))
            draw(VIEW)
        pm_frame()
        shot(f"preview/padmod-rows-{tag}.png", theme)
        MSG = 0x2407E000
        e.uc.mem_write(MSG, struct.pack("<8H", 2, 0, 0, 0, 0, 0, 0x823, 0))
        e.call(0x080AED15, BOX + 0x34 + 0xA0 * 3, MSG, count=20_000_000)   # a real tap on the Automate row
        pm_frame()
        shot(f"preview/padmod-automate-{tag}.png", theme)
        e.uc.mem_write(BOX + 0x34 + 0xA0 * 3 + 0x65, b"Row 1 added\0")   # the row as it reads with a sequence open
        pm_frame()
        shot(f"preview/padmod-added-{tag}.png", theme)
        sys.exit(0)
    if PAGE in ("drum", "euclid", "dots", "auto"):
        # The drum view (drumpage2.c, bank 2: run with BANK2_NEW=1) on sequence 1. Real: the roll view, its header, its
        # mode button and list (stock's refresh and pop-up, through our hooks), the registry with the 4th name, the
        # drawing. Stand-ins: the app's stores (PARAMS, by cell), the pads' names, the pattern's notes.
        REG_CTX = struct.unpack_from("<I", img, 0x08097820 - 0x08040000)[0]
        e.call(0x0808C158, REG_CTX, count=200_000_000)
        APPB, SEQC, PADC = 0x24020088, 0x24021C88, 0x24020088 + 0x1840
        PADS = [("Kick.wav", 0, 0), ("Snare.wav", 0, 0), ("Clap.wav", -1500, 0), ("HatClosed.wav", -3000, 0),
                ("HatOpen.wav", -4500, 0), ("Rim.wav", 0, 0), ("TomLow.wav", 0, -2000), ("Cowbell.wav", -6000, 1500)]
        SEQP = {0xB7: 0, 0x17A: 0, 0xC0: 0, 0x86: 16, 0x85: 10, 0x88: 0, 0x166: 1, 0x16B: 1}
        pads, SLICER = {}, {}
        def cell():                                           # FUN_08097ce8: sequences only
            rid, layer = e.r16(e.arg(1) + 4), e.arg(2)
            e.ret(SEQC + (rid >> 4 & 15) * 0x370 + (rid & 15) * 0xB0 + layer * 0x2C)
        def padcell():                                        # FUN_08098d0c: pads only
            rid = e.r16(e.arg(1) + 4)
            a = APPB + 0x1840 + (rid >> 4 & 15) * 0xF0 + (rid & 15) * 0x30
            pads[a] = (rid >> 4 & 15) * 4 + (rid & 15)
            e.ret(a)
        e.stub(0x08098D0C); e.stubs[0x08098D0C] = padcell
        def setting():
            a, p = e.arg(0), e.arg(1)
            if a in pads:
                n, lev, pit = PADS[pads[a] % 8]
                return e.ret({0x8B: SLICER.get(pads[a], 0), 0xD0: 60, 0x04: lev, 0x5C: pit}.get(p, 0) & 0xFFFFFFFF)
            e.ret(SEQP.get(p, 0))
        def name():
            e.uc.mem_write(e.arg(2), PADS[e.r16(e.arg(1) + 4) & 15 | (e.r16(e.arg(1) + 4) >> 4 & 15) * 4][0].encode() + bytes(1))
            e.ret(1)
        e.stub(0x08097CE8); e.stubs[0x08097CE8] = cell
        e.stub(0x08093E9C); e.stubs[0x08093E9C] = setting
        e.stub(0x0809AD74); e.stubs[0x0809AD74] = name
        e.stubs.pop(0x080996B0, None)                         # stock's header info, with our mode read in it
        LANES = [(0, 4, 8, 10, 12), (4, 12), (4, 12, 15), tuple(range(0, 16, 2)), (6, 14), (3, 7, 11), (9, 10), (2, 5, 13)]
        ev = sorted((s * 240, i) for i, l in enumerate(LANES) for s in l)
        HAND, PO, PL = 0x2407B000, 0x2407B200, 0x2407B400
        for j, (st, i) in enumerate(ev):
            e.uc.mem_write(PL + 0x18 * j, struct.pack("<BBHIIIHHHH", 1, 0, 0x100 | i, st, 240, j, 0, 100, 0, 0))
            e.uc.mem_write(HAND + 2 * j, struct.pack("<H", j))
        e.w32(PO, PL)
        e.uc.mem_write(SEQC + 0x18, struct.pack("<5I", HAND, len(ev), 0, 0, PO))
        e.uc.mem_write(VIEW + 0xB490, struct.pack("<IHH", 0x080CFBA4, 0x100, 0))
        def frame(t):
            e.w32(g["TICKS"], t)
            g["tick"]()
        def refresh():                                        # stock's 0x66, as the set handler posts it
            e.uc.mem_write(g["MSG"], struct.pack("<HHIHHiii", 0x66, 0, 0x080CFBA4, 0x100, 0, 1, 0, 0))
            e.call(struct.unpack_from("<I", img, 0x080F168C - 0x08040000)[0], VIEW, g["MSG"], count=50_000_000)
        refresh()
        if PAGE == "auto":
            # The Automate screens (AUT 1a, autopage2.c): the table of a pattern's rows, then one curve.
            SD = g["SDRAM"]
            POOL, PTR, PGA = 0xC2000000, SD + 0x56800 + 0x37730, SD + 0x56800 + 0x43E00 + 0x40
            e.uc.mem_map(POOL, 0x10000)
            e.uc.mem_write(0x2400008C, struct.pack("<I", 0x24100000))
            e.uc.mem_write(0x24000088, struct.pack("<I", 0x26000000))
            e.stub(0x08044404, lambda: None, value=POOL)
            frame(30000)
            e.call(e.sym["auto_page_open"], SD, VIEW, count=50_000_000)
            KEY = e.r16(PGA + 68)
            frame(30010)
            shot(f"preview/auto-open-{tag}.png", theme)     # as it opens: the rubato row alone
            for kind, target in ((1, 0), (2, 0x4C), (3, 0), (2, 0x1C7)):   # rubato, Cutoff, Macro 1, a send
                e.call(e.sym["auto_alloc"], POOL, KEY, kind, target, count=50_000_000)
            rows, pts = POOL + 8, POOL + 8 + 32 * 16
            import math
            for i in range(4):                                # something to look at in every row
                slot = e.r8(rows + i * 16 + 11)
                for n in range(64 * 8):
                    x = n / (64 * 8)
                    if i == 0:
                        v = 128 + 110 * math.sin(2 * math.pi * x)
                    elif i == 1:
                        v = 128 + 120 * math.sin(4 * math.pi * x) * (1 - x)
                    elif i == 2:
                        v = 255 * ((n // 32) % 4) / 3
                    else:
                        v = 255 * (x * 3 % 1.0)
                    e.uc.mem_write(pts + slot * 512 + n, bytes([max(0, min(255, int(v)))]))
            e.uc.mem_write(rows + 1 * 16 + 5, bytes([0]))     # row 1 Draw
            e.uc.mem_write(rows + 2 * 16 + 5, bytes([1]))     # row 2 Step
            e.uc.mem_write(PGA + 60, bytes([0])); e.uc.mem_write(PGA + 61, bytes([0])); e.uc.mem_write(PGA + 62, bytes([0])); e.uc.mem_write(PGA + 63, bytes([0]))   # sum = 0: draw again
            frame(30020)
            LIVE = pts + 32 * 512                              # the ticker (AUT 1c): the pattern plays: the rows read step 12, rubato has the notes at 9
            e.uc.mem_write(LIVE, struct.pack("<IHBBBBBBBBH", 0x24060000, KEY, 32, 11, 128, 2, 0, 0, 8, 128, 0))
            frame(30022)
            shot(f"preview/auto-table-{tag}.png", theme)
            e.uc.mem_write(PGA + 71, bytes([1]))                                 # the lit row
            e.uc.mem_write(PGA + 72, bytes([1])); e.uc.mem_write(PGA + 70, bytes([2]))              # Open row 1: the curve screen
            e.uc.mem_write(PGA + 60, bytes([0])); e.uc.mem_write(PGA + 61, bytes([0])); e.uc.mem_write(PGA + 62, bytes([0])); e.uc.mem_write(PGA + 63, bytes([0]))
            frame(30040)
            shot(f"preview/auto-curve-{tag}.png", theme)
            e.uc.mem_write(PGA + 72, bytes([0])); e.uc.mem_write(PGA + 74, bytes([5]))              # row 0, the rubato curve, step 6 lit
            e.uc.mem_write(PGA + 60, bytes([0])); e.uc.mem_write(PGA + 61, bytes([0])); e.uc.mem_write(PGA + 62, bytes([0])); e.uc.mem_write(PGA + 63, bytes([0]))
            frame(30060)
            shot(f"preview/auto-rubato-{tag}.png", theme)
            # the picker (AUT 1b). Stock's page builder FUN_08098D40 is handed the Sample pad's own tables
            # (0x080EFAB0 + page * 0x48, trace 9) out of the image itself, so the names are the real ones.
            def page_rows():
                lst, page = e.arg(2), e.arg(3)
                base = 0x080EFAB0 + page * 0x48
                ids = []
                for i in range(40):
                    v = e.r16(base + 2 * i)
                    if not v:
                        break
                    ids.append(v)
                e.uc.mem_write(lst, struct.pack("<I", len(ids)))
                for i, pid in enumerate(ids):
                    e.uc.mem_write(lst + 4 + 12 * i, struct.pack("<4HI", pid, 0, 0, 0, 0))
                e.ret(1)
            e.stub(0x08098D40, page_rows)
            e.uc.mem_write(VIEW + 0xB49C, struct.pack("<H", 0x11))      # the roll is on pad 6 (row 1, column 1)
            for grp, nm in ((0, "main"), (6, "macros")):
                e.uc.mem_write(PGA + 70, bytes([3])); e.uc.mem_write(PGA + 79, bytes([grp])); e.uc.mem_write(PGA + 80, bytes([0]))
                e.uc.mem_write(PGA + 60, bytes([0])); e.uc.mem_write(PGA + 61, bytes([0])); e.uc.mem_write(PGA + 62, bytes([0])); e.uc.mem_write(PGA + 63, bytes([0]))
                frame(30080)
                shot(f"preview/auto-pick-{nm}-{tag}.png", theme)
            # a target another sequence already has, and a table of eight rows scrolled to the last
            e.uc.mem_write(PGA + 96, b"taken by a seq\0")
            e.uc.mem_write(PGA + 70, bytes([3])); e.uc.mem_write(PGA + 79, bytes([6])); e.uc.mem_write(PGA + 80, bytes([2]))
            e.uc.mem_write(PGA + 60, bytes([0])); e.uc.mem_write(PGA + 61, bytes([0])); e.uc.mem_write(PGA + 62, bytes([0])); e.uc.mem_write(PGA + 63, bytes([0]))
            frame(30100)
            shot(f"preview/auto-pick-taken-{tag}.png", theme)
            for t2 in (0x30, 0x31, 0x32):
                e.call(e.sym["auto_alloc"], POOL, KEY, 2, t2, count=50_000_000)
            e.uc.mem_write(PGA + 70, bytes([1])); e.uc.mem_write(PGA + 71, bytes([6]))
            e.uc.mem_write(PGA + 60, bytes([0])); e.uc.mem_write(PGA + 61, bytes([0])); e.uc.mem_write(PGA + 62, bytes([0])); e.uc.mem_write(PGA + 63, bytes([0]))
            frame(30120)
            shot(f"preview/auto-table-scrolled-{tag}.png", theme)
        if PAGE == "euclid":
            # The Euclid Pads view (euclidpage2.c, bank 2), sequence 1: P_DRUM = 2. Rings, cubes, value rows, ticker.
            # (a) lanes 16/4 rot 0, 12/5 rot 2, 7/3 rot 0, 32/13 rot 4, lane 4 picked, ticker at k = 21; (b) lane 1
            # picked; (c) lane 4 at 100 pulses, 37 hits.
            frame(29990)
            g["tap"](0xE6, 30000)                             # the mode button: stock's list, with its 5th name
            frame(30010)
            shot(f"preview/euclid-modelist-frame-{tag}.png", theme)
            if not os.environ.get("ML_NOMOCK"):                     # a six-row mock, for the size check only (stock's fill, then ours)
                NAMES = ["PADS", "KEYS", "MIDI", "DRUM", "EUCLID PADS", "MELODIC"]
                ptrs = 0x70018000
                for i, nm in enumerate(NAMES):
                    e.uc.mem_write(ptrs + 0x40 + 16 * i, nm.encode() + bytes(1))
                    e.w32(ptrs + 4 * i, ptrs + 0x40 + 16 * i)
                e.call(0x080BD398, VIEW + 0xE2D0, ptrs, 6, count=50_000_000)
                e.call(e.sym["mode_list_fit"], VIEW + 0xE2D0, 6, count=50_000_000)
                e.uc.mem_write(VIEW + 0xE2D0 + 0x34 + 0xA0 * 5 + 0x65, b"MELODIC\0")
                g["tick"]()
                shot(f"preview/euclid-modelist-frame-mock6-{tag}.png", theme)
            g["tap"](0xE6, 30020)
            SEQP[0x17A] = 2
            refresh()                                             # the header reads EUCLID
            EB = 0xC0000000 + 0x56800 + 0x3E110 + 0xD20
            PGE = 0xC0000000 + 0x56800 + 0x3C800 + 0x160
            def lanes(spec):
                for i, (n, h, r) in enumerate(spec):
                    e.uc.mem_write(EB + 8 + 8 * i, bytes([n, h, r, 0, 100, 100, 0, 0x30 | i]))
            def ticker(k, beat):
                e.w32(PGE + 0x64, k)
                e.w32(PGE + 0x60, beat)
            A = [(16, 4, 0), (12, 5, 2), (7, 3, 0), (32, 13, 4)]
            frame(30000)
            lanes(A)
            e.uc.mem_write(PGE + 0x41, bytes([3]))                # lane 4 picked
            ticker(21, 1)
            frame(30100)
            ticker(21, 2)
            frame(30110)
            shot(f"preview/euclid-a-lane4-{tag}.png", theme, passes=True)
            if os.environ.get("AFTER_GEN"):                       # a sequence left on GEN, then this one by the SEQS page (FEU 1d)
                SEQP[0xB7], SEQP[0x17A] = 1, 0
                refresh()
                frame(31000)
                g["tap"](0x27, 31010)
                g["tap"](0x28, 31020)
                frame(31030)
                SEQP[0xB7], SEQP[0x17A] = 0, 2
                refresh()
                frame(33000)
                frame(33040)
                shot(f"preview/euclid-h-after-gen-{tag}.png", theme, passes=True)
                sys.exit(0)
            e.uc.mem_write(PGE + 0x41, bytes([0]))                # lane 1 picked
            frame(30120)
            ticker(21, 3)
            frame(30130)
            shot(f"preview/euclid-b-lane1-{tag}.png", theme, passes=True)
            for d, nm in ((0, "fwd"), (1, "rev"), (2, "ping"), (3, "rand")):    # Direction: the same moment, each way
                e.uc.mem_write(PGE + 0x51, bytes([d]))
                ticker(21, 10 + d)
                frame(30132 + d)
                shot(f"preview/euclid-g-dir-{nm}-{tag}.png", theme, passes=True)
            e.uc.mem_write(PGE + 0x51, bytes([0]))
            lanes([A[0], A[1], A[2], (100, 37, 0)])
            e.uc.mem_write(PGE + 0x41, bytes([3]))
            ticker(21, 4)
            frame(30140)
            ticker(21, 5)
            frame(30150)
            shot(f"preview/euclid-c-100-37-{tag}.png", theme, passes=True)
            e.uc.mem_write(PGE + 0x42, bytes([1]))                # the second value row lit
            frame(30160)
            shot(f"preview/euclid-d-row2-{tag}.png", theme, passes=True)
            SEQP[0xB7], SEQP[0x17A] = 1, 3                        # melodic: KEYS + P_DRUM = 3
            refresh()
            old_get = e.stubs.get(0x08099504)                      # the Keys scale: stock's slot 1 = Major, root D (0 = A)
            def song_get():
                e.w32(e.arg(3), {0x89: 1, 0x8A: 5}.get(e.arg(2), 0))
                e.ret(1)
            e.stub(0x08099504); e.stubs[0x08099504] = song_get
            e.uc.mem_write(0x24015A38 + 0x1C, bytes([2, 0, 2, 4, 5, 7, 9, 11]) + bytes(8) + struct.pack("<I", 7) + b"MAJ\0")   # slot 1: Major
            frame(30170)                                          # the entry turns over: its own defaults
            lanes_m = [(16, 5, 0, 0, 100, 96, 0, 0x20), (12, 5, 2, 0, 100, 100, 2, 0x30), (7, 3, 0, 25, 80, 88, 4, 0x30), (32, 13, 4, 0, 100, 70, 6, 0x40)]
            for i, l_ in enumerate(lanes_m):
                e.uc.mem_write(EB + 8 + 8 * i, bytes(l_))
            e.uc.mem_write(PGE + 0x41, bytes([2, 0]))             # lane 3 picked, the first row
            ticker(21, 30)
            frame(30172)
            ticker(21, 31)
            frame(30174)
            shot(f"preview/euclid-m1-{tag}.png", theme, passes=True)
            e.uc.mem_write(PGE + 0x42, bytes([1]))
            frame(30176)
            shot(f"preview/euclid-m2-{tag}.png", theme, passes=True)
            st6 = 0x24020088 + 0x1840 + 0xF0 + 0x30                # a Slicer with 16 slices on the Play Pad: SLICE, not the scale's notes
            old_set = e.stubs[0x08093E9C]
            e.stubs[0x08093E9C] = lambda: e.ret({0x8B: 2, 0xB9: 5}[e.arg(1)]) if e.arg(1) in (0x8B, 0xB9) else old_set()
            n_was = e.r32(st6 + 0x2C)
            e.w32(st6 + 0x2C, 16)
            frame(30177)
            frame(30178)
            shot(f"preview/euclid-m4-slicer-{tag}.png", theme, passes=True)
            e.stubs[0x08093E9C] = old_set
            e.w32(st6 + 0x2C, n_was)
            frame(30179)
            g["tap"](0xE6, 30180)                                 # the mode list: six rows, MELODIC marked
            frame(30182)
            shot(f"preview/euclid-m3-modelist-{tag}.png", theme)
            g["tap"](0xE6, 30190)
            SEQP[0xB7], SEQP[0x17A] = 0, 2
            refresh()
            frame(30195)
            g["tap"](0x27, 30200)                                 # "...": RESET, FOLLOW, AUTO
            frame(30210)
            shot(f"preview/euclid-e-menu-{tag}.png", theme, passes=True)
            g["tap"](0x2A, 30300)                                 # FOLLOW
            frame(30310)
            shot(f"preview/euclid-f-follow-{tag}.png", theme, passes=True)
            sys.exit(0)
        frame(30000)
        if PAGE == "dots":                                    # the three-dots menu (FOL 1e): its pictures are dots_pictures.py's
            exec(open(os.environ.get("DOTS", "dots_pictures.py")).read())
            sys.exit(0)
        shot(f"preview/drum-1-pads-{tag}.png", theme)
        g["tap"](0xE6, 30100)                                 # the mode button: stock's list, with DRUM
        frame(30200)
        shot(f"preview/drum-2-list-{tag}.png", theme)
        g["tap"](0xE6, 30300)
        SEQP[0x17A] = 1                                       # DRUM picked (drum_mode_set: test_drum.py)
        refresh()
        frame(30400)
        shot(f"preview/drum-3-view-{tag}.png", theme)
        g["tap"](0xE6, 30500)
        frame(30600)
        shot(f"preview/drum-4-view-list-{tag}.png", theme)
        g["tap"](0xE6, 30700)
        PG0 = 0xC0000000 + ((0x56800 + 0x37800 + 0x1000 - (4 + 60 * 36)) & ~7) - 0x100 + 8
        e.uc.mem_write(PG0 + 13 * 4 + 12 + 64 + 8 + 1, bytes([0, 0, 4]))     # pad 1, step 5
        g["tap"](0xCC, 30710)                                 # Event: stock's button, stock's bar
        frame(30720)
        shot(f"preview/drum-7-event-{tag}.png", theme)
        if os.environ.get("REP"):                             # REP's readout and pop-up on the Drum page (repui2.c)
            for i in range(0, 0x18 * len(ev), 0x18):
                if e.r16(PL + i + 2) == 0x100 and e.r32(PL + i + 4) == 4 * 240:
                    e.uc.mem_write(PL + i + 0x14, struct.pack("<H", 0x54))   # 4, Triplet, Fade
            frame(30722)
            frame(30724)
            shot(f"preview/drum-rep-{tag}.png", theme, passes=True)
            e.uc.mem_write(0x2407B800, struct.pack("<iii", 100, 8, 0))
            e.call(0x080AEB5E, VIEW, 0x2407B800, 0x2407B808, count=50_000_000)      # stock's hit test
            w = e.r32(0x2407B808) & 0xFFFFFFFF
            e.call(e.r32((e.r32(w) & 0xFFFFFFFF) + 16) & ~1, w, 0x2407B800, count=50_000_000)
            frame(30726)
            frame(30728)
            shot(f"preview/drum-rep-pop-{tag}.png", theme, passes=True)
            sys.exit(0)
        e.uc.mem_write(PG0 + 13 * 4 + 12 + 64 + 8 + 1, bytes([0, 0, 5]))     # step 6: empty
        frame(30730)
        shot(f"preview/drum-8-event-empty-{tag}.png", theme)
        g["tap"](0xCC, 30740)
        frame(30750)
        PG = 0xC0000000 + ((0x56800 + 0x37800 + 0x1000 - (4 + 60 * 36)) & ~7) - 0x100 + 8          # struct drum_state.page
        e.uc.mem_write(PG + 13 * 4 + 12 + 64 + 8 + 1, bytes([3, 0, 6]))      # lane 4, page 1, step 7
        frame(30800)
        shot(f"preview/drum-5-hat-{tag}.png", theme)
        SEQP[0x19A], SEQP[0x19C] = 5 | 7 << 7 | 12 << 14, 10 << 7 | 3 << 21       # lengths of their own: pads 1, 2, 3, 6, 8
        e.uc.mem_write(PG + 13 * 4 + 12 + 64 + 8 + 1, bytes([0, 0, 2]))
        frame(30850)
        shot(f"preview/drum-9-lengths-{tag}.png", theme)
        GB = 0xC0000000 + ((0x56800 + 0x37800 + 0x1000 - (4 + 60 * 36)) & ~7) - 0x100 + 8
        off = lambda n: GB + g_off[n]
        g_off = dict(zip(("beat", "now", "lit", "lit_ms"), map(int, os.environ.get("DRUM_OFFS", "168,172,161,176").split(","))))
        for i, k in enumerate((16 * 5 + 4, 16 * 5 + 2)):      # the time marker on a note, then on an empty step
            e.w32(off("beat"), i + 1)
            e.w32(off("now"), k if i else 80 + 4)
            e.uc.mem_write(off("lit"), bytes([2 * i]))
            e.w32(off("lit_ms"), 30860 + i)
            frame(30860 + i)
            shot(f"preview/drum-10-time{i + 1}-{tag}.png", theme)
        g["tap"](0x27, 30900)                                 # CLR: its box
        frame(30910)
        shot(f"preview/drum-13-clr-{tag}.png", theme)
        g["tap"](0x27, 30920)
        frame(30930)
        # a Slicer pad: the lane's slice, then one step's in Event
        e.w32(off("now"), 0)
        e.uc.mem_write(off("lit"), bytes([1]))
        SLICER[1] = 2
        e.w32(APPB + 0x1840 + 0x30 + 0x2C, 16)
        PADS[1] = ("Amen.wav", 0, 0)
        ids = [j for j, (st, i) in enumerate(ev) if i == 1]
        for j in ids:
            e.uc.mem_write(PL + 0x18 * j + 0x10, struct.pack("<H", 36 + 4))
        e.uc.mem_write(PG + 13 * 4 + 12 + 64 + 8 + 1, bytes([1, 0, 4]))
        e.w32(off("lit_ms"), 31100)
        frame(31100)
        shot(f"preview/drum-11-slice-{tag}.png", theme)
        SEQP[0x19A] = SEQP[0x19C] = 0
        g["tap"](0xCC, 32000)
        e.uc.mem_write(PL + 0x18 * ids[1] + 0x10, struct.pack("<H", 36 + 11))
        e.uc.mem_write(PG + 13 * 4 + 12 + 64 + 8 + 1, bytes([1, 0, 12]))
        frame(32100)
        shot(f"preview/drum-12-slice-step-{tag}.png", theme)
        g["tap"](0xCC, 32200)
        frame(32300)
        SEQP[0x86] = 24
        e.uc.mem_write(PG + 13 * 4 + 12 + 64 + 8 + 1, bytes([0, 1, 17]))
        frame(30900)
        shot(f"preview/drum-6-page2-{tag}.png", theme)
        sys.exit(0)
    if PAGE == "gen":
        # GEN page (genpage2.c, bank 2: run with BANK2_NEW=1): the roll shows sequence 1 (cell 0x00, row 0 col 0);
        # the app's cell params stand in: pattern A edited, Step Count 16, Ratio 1:1
        PARAMS = {0xC0: 0, 0x86: 16, 0x166: 1, 0x16B: 1}
        e.stub(0x08093E9C, lambda: e.ret(PARAMS.get(e.arg(1), 0)))
        e.uc.mem_write(VIEW + 0xB490, struct.pack("<IHH", 0, 0x00, 0))
        def frame(t):
            e.w32(g["TICKS"], t)
            g["tick"]()
        def knob(k, steps, t):                                # {0x32, tag, 0, knob, counts}, 400 counts a detent
            e.uc.mem_write(g["MSG"], struct.pack("<HHIIIi", 0x32, 0, 0x080CFBA4, 0, k, steps * 400) + bytes(8))
            e.call(e.sym["ps_note"], VIEW, g["MSG"], count=50_000_000)
            frame(t)
        PG = 0xC0000000 + 0x56800 + 0x3F110 + 0x2940         # struct gen_page; .row at + 74
        frame(30000)
        g["tap"](0x27, 30100)                                 # GEN (stock's EDIT): the page opens
        frame(30200)
        shot(f"preview/gen-rhy-default-{tag}.png", theme)
        if os.environ.get("SETUP"):                           # the SETUP tab (genpage2.c draw_setup)
            def touch(x, y, t):
                w = PG + 4
                e.uc.mem_write(g["MSG"] + 0x40, struct.pack("<ii", x, y))
                e.call(e.r32(e.r32(w) + 16) & ~1, w, g["MSG"] + 0x40, count=50_000_000)
                frame(t)
            touch(280, 10, 30300)                             # the SETUP tab
            shot(f"preview/gen-setup-default-{tag}.png", theme)
            knob(0, 7, 30400)                                 # Dum note C2 -> G2
            knob(1, -1, 30410)
            touch(40, 120, 30420)                             # the note row picked
            knob(2, 3, 30430)                                 # Tak note on
            knob(1, 2, 30440)
            touch(40, 100, 30450)                             # the seeds row
            knob(0, 5, 30460)
            touch(40, 178, 30470)                             # Bake to: B
            touch(240, 178, 30480)                            # Mode: Merge
            touch(40, 120, 30490)
            shot(f"preview/gen-setup-edited-{tag}.png", theme)
            for ad in (0x08063B28, 0x08063C08, 0x0804C798, 0x0804C7E8, 0x080B5758):
                e.stub(ad)                                    # the roll's lists stand in: no-ops
            e.w32(0x24020088 + 0xE808, 1000)
            touch(80, 40, 30495)                              # BAKE: the box says how many
            shot(f"preview/gen-setup-baked-{tag}.png", theme)
            sys.exit(0)
        if os.environ.get("PADS"):                            # the SETUP tab with the OUTPUT option (genpage2.c draw_setup)
            def touch(x, y, t):
                w = PG + 4
                e.uc.mem_write(g["MSG"] + 0x40, struct.pack("<ii", x, y))
                e.call(e.r32(e.r32(w) + 16) & ~1, w, g["MSG"] + 0x40, count=50_000_000)
                frame(t)
            touch(280, 10, 30300)                             # SETUP, output 1 pad
            shot(f"preview/gen-setup-1pad-{tag}.png", theme)
            touch(200, 95, 30310)                             # OUTPUT: 3 pads
            touch(6, 130, 30320)                              # the pad row picked (finger at the track start: pad 1)
            knob(1, 0, 30322)
            knob(1, 1, 30330)                                 # Tak pad 2
            knob(2, 9, 30332)                                 # Clp pad 12
            touch(6, 95, 30350)                               # the note row picked
            knob(0, 12, 30360)                                # Dum note C-1 -> C0 .. as a Slicer slice
            shot(f"preview/gen-setup-3pads-{tag}.png", theme)
            PARAMS[0xB7] = 1                                  # a KEYS sequence
            touch(200, 60, 30380)                             # OUTPUT: 1 pad, and 3 pads again: the message
            touch(200, 95, 30390)
            shot(f"preview/gen-setup-3pads-keys-message-{tag}.png", theme)
            for t in range(30490, 33600, 100):
                frame(t)
            shot(f"preview/gen-setup-3pads-keys-{tag}.png", theme)
            sys.exit(0)
        if os.environ.get("PIT"):                             # the PIT and PIT2 tabs (genpage2.c draw_pit, draw_pit2)
            def touch(x, y, t):
                w = PG + 4
                e.uc.mem_write(g["MSG"] + 0x40, struct.pack("<ii", x, y))
                e.call(e.r32(e.r32(w) + 16) & ~1, w, g["MSG"] + 0x40, count=50_000_000)
                frame(t)
            touch(120, 10, 30300)                             # the PIT tab
            shot(f"preview/gen-pit-default-{tag}.png", theme)
            knob(0, 11, 30400)                                # Stability 0 -> 55
            knob(1, 4, 30410)
            knob(3, -6, 30420)                                # Gravity -30
            touch(6, 75, 30430)                               # row 1 picked (finger at the track start: Wire 0)
            knob(0, 6, 30440)                                 # Wire 30
            knob(1, 5, 30450)
            touch(280, 75, 30455)                             # PITCH On
            touch(6, 40, 30456)                               # row 2: LOCK 0
            knob(0, 14, 30457)                                # LOCK 70
            touch(84 + 44, 40, 30458)                         # CHANCE by finger, 65
            touch(164 + 34, 40, 30459)                        # LENGTH 50
            shot(f"preview/gen-pit-edited-{tag}.png", theme)
            touch(200, 10, 30500)                             # the PIT2 tab
            shot(f"preview/gen-pit2-default-{tag}.png", theme)
            touch(280, 70, 30510)                             # Dum octave: tap = +1
            touch(280, 70, 30520)
            touch(280, 70, 30525)                             # +3
            touch(200, 40, 30530)                             # row 2 picked
            knob(2, -2, 30540)                                # Tak octave -2
            knob(3, 1, 30550)                                 # Clap octave +1
            touch(40, 75, 30560)
            knob(0, 1, 30570)                                 # Phrase next
            touch(120, 75, 30575)                            # Chords on
            touch(40, 110, 30580)
            knob(2, 2, 30585)                                 # Direction Up
            knob(3, 1, 30590)                                 # Motif next
            for t in (30591, 30592, 30593):                   # Range mode: 4 Arch
                touch(120, 110, t)
            shot(f"preview/gen-pit2-edited-{tag}.png", theme)
            sys.exit(0)
        knob(0, 25, 30300)                                    # Dum Dens 50 -> 75
        knob(3, 30, 30400)                                    # Dum Drive 50 -> 80
        shot(f"preview/gen-rhy-dum-{tag}.png", theme)
        e.uc.mem_write(PG + 74, bytes([1]))                   # the Tak row picked (a tap on it, set here)
        knob(0, -20, 30500)                                   # Tak Dens down
        knob(2, 3, 30600)                                     # Tak Rot +3
        shot(f"preview/gen-rhy-tak-{tag}.png", theme)
        def touch(x, y, t):                                   # the page widget's own down (vtable slot 4), y up
            w = PG + 4
            e.uc.mem_write(g["MSG"] + 0x40, struct.pack("<ii", x, y))
            e.call(e.r32(e.r32(w) + 16) & ~1, w, g["MSG"] + 0x40, count=50_000_000)
            frame(t)
        touch(40, 205, 30700)                                 # Cpl tapped: the Coupling pop-up
        shot(f"preview/gen-rhy-cpl-popup-{tag}.png", theme)
        knob(1, 6, 30750)                                     # knob 2: down to Call & Answer
        shot(f"preview/gen-rhy-cpl-callanswer-{tag}.png", theme)
        touch(10, 10, 30800)                                  # a tap outside: shut
        touch(200, 50, 30900)                                 # Grouping tapped: its pop-up
        shot(f"preview/gen-rhy-grp-popup-{tag}.png", theme)
        knob(1, 1, 30950)                                     # knob 2: Alt 1
        shot(f"preview/gen-rhy-grp-alt1-{tag}.png", theme)
        key_back = lambda: e.call(e.sym["ps_key"], 0x24020088, g["MSG"], count=10_000_000)
        e.uc.mem_write(g["MSG"], struct.pack("<HH", 7, 0) + bytes(20))
        key_back()                                            # BACK: the pop-up shuts, the page stays
        frame(31000)
        shot(f"preview/gen-rhy-grp-closed-{tag}.png", theme)
        PARAMS[0x86] = 32                                     # Step Count 32: every step on screen, cells half as wide
        frame(31100)
        shot(f"preview/gen-rhy-32steps-{tag}.png", theme)
        e.call(struct.unpack_from("<I", img, 0x080CAB64 - 0x08040000)[0], count=50_000_000)   # stock's scale table
        e.call("scales_init", count=5_000_000)                # bank 1: the names and tags on stock's (HJKR, RAST ..)
        e.call("scales_poll", 0xC0000000, count=5_000_000)    # then ours (106 slots), as the GUI task builds it
        touch(200, 205, 31120)                                # the top row tapped: it takes the knobs
        knob(1, 10, 31125)                                    # knob 2: DYN 0 -> 50
        knob(2, 1, 31130)                                     # knob 3: the next scale
        knob(3, 3, 31135)                                     # knob 4: root A -> C
        knob(2, 5, 31137)                                     # knob 3: on to Hijaz Kar (slot 6): its box
        PARAMS[0x86] = 16
        frame(31138)
        shot(f"preview/gen-rhy-scalebox-{tag}.png", theme)
        knob(3, 1, 31139)                                     # knob 4: the root, its box
        shot(f"preview/gen-rhy-rootbox-{tag}.png", theme)
        frame(31140)
        frame(31200)
        frame(31300 + 1600)                                   # 1.5 s on: the box gone
        shot(f"preview/gen-rhy-toprow-{tag}.png", theme)
        PARAMS[0x86] = 24                                     # 24: the 32 view, 8 dark slots
        frame(31150)
        shot(f"preview/gen-rhy-24steps-{tag}.png", theme)
        PARAMS[0x86] = 48                                     # 48: the 64 view
        frame(31170)
        shot(f"preview/gen-rhy-48steps-{tag}.png", theme)
        PARAMS[0x86] = 64
        frame(31200)
        shot(f"preview/gen-rhy-64steps-{tag}.png", theme)
        sys.exit(0)
    if PAGE == "mut":
        # MUT on the Event bar (mutui2.c; run with BANK2_NEW=1): stock's bar and readouts, bound to a note of ours. Its list
        # and the edited layer stand in; taps go to stock's target search, knobs through the view's hook.
        REG_CTX = struct.unpack_from("<I", img, 0x08097820 - 0x08040000)[0]
        e.call(0x0808C158, REG_CTX, count=200_000_000)
        SCR, CELL, PANEL = 0x70018000, 0x70019000, VIEW + 0x10D30
        e.stub(0x08097CE8, lambda: e.ret(CELL))
        e.stub(0x08093E9C, lambda: e.ret({0xC0: 0, 0x86: 16, 0x166: 1, 0x16B: 1}.get(e.arg(1), 0)))
        for a in (0x0804C798, 0x080B5758):
            e.stub(a)
        e.uc.mem_write(SCR, struct.pack("<BBHIIIHHHH", 1, 50, 0x100, 0, 960, 7, 60, 100, 4, 0))
        e.uc.mem_write(SCR + 0x40, struct.pack("<I", SCR) + bytes(12))
        e.uc.mem_write(CELL + 0x18, struct.pack("<5I", SCR + 0x44, 1, 0, 0, SCR + 0x40))
        e.uc.mem_write(VIEW + 0xB490, struct.pack("<IHH", 0, 0x00, 0))
        t = [30000]
        def frame():
            t[0] += 100                                        # over 150 ms is a page left: its boxes shut
            e.w32(g["TICKS"], t[0])
            g["tick"]()
        def tap(x, y):
            e.uc.mem_write(SCR + 0x80, struct.pack("<3i", x, y, 0))
            e.call(0x080AEB5E, VIEW, SCR + 0x80, SCR + 0x88, count=50_000_000)
            w = e.r32(SCR + 0x88) & 0xFFFFFFFF
            e.call(e.r32((e.r32(w) & 0xFFFFFFFF) + 16) & ~1, w, SCR + 0x80, count=50_000_000)
            frame()
        def knob(k, steps):
            e.uc.mem_write(g["MSG"], struct.pack("<HHIIIi", 0x32, 0, 0x080CFBA4, 0, k, steps * 400) + bytes(8))
            e.call(e.sym["ps_note"], VIEW, g["MSG"], count=50_000_000)
            frame()
        frame()
        e.uc.mem_write(VIEW + 0xB81C + 0x96, b"\x01")          # the Event button down, the bar shown
        e.uc.mem_write(VIEW + 0xB8B2, b"\x01")
        e.call(0x080C0480, VIEW, 1)
        e.call(0x080AB004, PANEL, SCR, count=50_000_000)
        frame()
        shot(f"preview/mut-1-off-{tag}.png", theme)
        tap(170, 8)
        knob(3, 3)
        knob(2, -2)
        shot(f"preview/mut-2-box-{tag}.png", theme)
        if os.environ.get("WORDS"):                           # a drawing only: the box with words, in the 8 x 12 font
            BOX = 0xC0000000 + 0x56800 + 0x3F110 + 28 + 4 * 0xB4 + 0x1310
            for i, s in enumerate((b"Pitch +3", b"Chance 40%")):
                e.uc.mem_write(SCR + 0x100, s + bytes(1))
                e.call("strip2_label", BOX + 0x34 + 0xA0 * i, SCR + 0x100)
            e.call("strip2_box_8x12", BOX, 2)
            shot(f"preview/mut-2-words-{tag}.png", theme)
            sys.exit(0)
        tap(170, 8)
        shot(f"preview/mut-3-set-{tag}.png", theme)
        # REP's pop-up (repui2.c): a tap on REP, then on its cells
        shot(f"preview/rep-0-shut-{tag}.png", theme)
        tap(100, 8)
        shot(f"preview/rep-1-open-{tag}.png", theme)
        tap(130, 155), tap(160, 120)
        shot(f"preview/rep-2-triplet-fade-{tag}.png", theme)
        tap(190, 155), tap(250, 120), knob(2, 4)
        shot(f"preview/rep-3-dotted-8-rise-{tag}.png", theme)
        tap(260, 155), tap(60, 120)
        shot(f"preview/rep-4-bounce-8-{tag}.png", theme)
        tap(100, 8)
        shot(f"preview/rep-5-shut-again-{tag}.png", theme)
        tap(170, 8)
        knob(3, -15)
        knob(2, 12)
        shot(f"preview/mut-4-widest-{tag}.png", theme)
        sys.exit(0)
    if PAGE == "roll":
        e.w32(g["TICKS"], 30000)
        g["tick"]()
        shot(f"preview/roll-strip-{tag}.png", theme)
        sys.exit(0)
    elif PAGE == "keys":
        shot(f"preview/keys-strip-{tag}.png", theme)
        # knob 3 turns the scale: the page posts 0x6e (cell 0x233, param 0x89); the app is not running here, so this
        # stands in for it: keeps the value, answers stock's param get with it, and the page refreshes as on the unit
        app = {}

        def post():
            kind, cell, par, val = struct.unpack_from("<H6xH2xIi", bytes(e.uc.mem_read(e.arg(1), 20)))
            if kind == 0x6E and cell == 0x233:
                app[par] = val

        def param_get():
            ctx, par, out = e.arg(1), e.arg(2), e.arg(3)
            if e.r16(ctx + 4) == 0x233 and par in app:
                e.w32(out, app[par])
                e.ret(1)

        e.stub(0x080AED14, post)
        e.stubs[0x08099504] = param_get
        g["knob"](3, 400 * 3)                              # knob 3 (bottom-right): 3 scales on
        e.call(0x080AD978, VIEW, count=200_000_000)        # the refresh the app's answer brings
        shot(f"preview/keys-scale-{tag}.png", theme)
        g["tap"](0, 20000, held=600)                        # ARP held: the arp strip, the type's list
        shot(f"preview/keys-arp-{tag}.png", theme)
        g["knob"](2, 400 * 2)                               # knob 4 (top-right): two types down, taken as it turns
        shot(f"preview/keys-arp-k4-{tag}.png", theme)
        g["tap"](1, 20500)                                  # GTE: its number in the middle
        g["knob"](3, 100 * 36)                              # knob 3 (bottom-right): 64 -> 100
        shot(f"preview/keys-arp-gte-{tag}.png", theme)
        g["tap"](3, 20700)                                  # SPD: the sequencer's Step Len values
        shot(f"preview/keys-arp-spd-{tag}.png", theme)
        g["tap"](0, 21000, held=600)                        # ARP held again: the main strip
        def key(code):                                      # a front key, through pianostrip.c's hook (app task)
            e.uc.mem_write(g["MSG"], struct.pack("<HH", code, 0) + bytes(20))
            e.call(e.sym["ps_key"], 0x24020088, g["MSG"], count=10_000_000)

        g["tick"](21050)                                    # a frame: the page counts as on screen for 150 ms
        key(0x0C)                                           # INFO (0x0c; 7 is BACK): the INFO strip, Ratch's number up
        g["tick"](21100)
        g["knob"](3, 400 * 2)                               # knob 3: Ratch Off -> 3
        shot(f"preview/keys-info-ratch-{tag}.png", theme)
        g["tap"](1, 21200)                                  # Chance: 100% -> 70% on knob 3
        g["knob"](3, -400 * 3)
        shot(f"preview/keys-info-chance-{tag}.png", theme)
        key(0x0C)                                           # INFO again: the main strip
        g["tick"](21300)
        g["tap"](1, 21400, held=600)                        # Latch held (0n.2): its repeat rates' list
        shot(f"preview/keys-latch-rate-{tag}.png", theme)
        g["msg"](2, g["ROW_ID"] + 2, 21500)                 # 1 bar picked: the list shuts
        g["tap"](1, 21600)                                  # Latch tapped: on (lit)
        g["tick"](21650)
        shot(f"preview/keys-latch-on-{tag}.png", theme)
        g["tap"](1, 21700)                                  # off again, as the shots after this were made
        g["tap"](3, 22000, held=600)                        # Chords held: the shapes' box
        shot(f"preview/keys-chords-{tag}.png", theme)
        g["tap"](3, 23000)
        g["tap"](3, 23100)                                  # Chords tapped: chord mode, the squares named (MIN)
        g["tick"](23150)
        shot(f"preview/keys-chordmode-min-{tag}.png", theme)
        g["knob"](3, -400 * 2)                              # knob 3: the scale back to MAJ
        e.call(0x080AD978, VIEW, count=200_000_000)
        g["tick"](23200)
        shot(f"preview/keys-chordmode-maj-{tag}.png", theme)
        g["knob"](0, 400)                                   # knob 1: the inversion, a moment in the middle box
        shot(f"preview/keys-chordmode-inv-{tag}.png", theme)
        g["knob"](1, 400 * 3)                               # knob 2: row 4's voicing (Spread), its tag on the top row
        shot(f"preview/keys-chordmode-voicing-{tag}.png", theme)
        g["tick"](23200 + 1600)                             # the box shuts by itself
        e.call("scales_poll", g["KS"] - 0x56800 - 0x44110, count=5_000_000)   # 2a.3: User lives only in the 33-slot copy
        g["knob"](3, 400 * 31)                              # knob 3 from MAJ to USER, the last (2a.3)
        e.call(0x080AD978, VIEW, count=200_000_000)
        g["tick"](24900)
        shot(f"preview/keys-chordmode-user-{tag}.png", theme)
        g["knob"](3, -400 * 26)                             # back to Hijaz Kar (was Raga Bhairav)
        e.call(0x080AD978, VIEW, count=200_000_000)
        g["tick"](24920)
        shot(f"preview/keys-chordmode-hjkr-{tag}.png", theme)
        g["msg"](1, 0xE7, 24940)                            # the scale button: stock's scale list
        g["msg"](2, 0xE7, 24960)
        g["tick"](24980)
        shot(f"preview/keys-scalelist-{tag}.png", theme)
        e.uc.mem_write(VIEW + 0x4118 + 0x30, bytes([1]))     # the list shut again
        g["tick"](24990)
        g["tap"](3, 25000)                                  # chord mode off
        # stage 2a: the 33-slot table (scales2.c builds it on the GUI task's first frame; here by hand), the Scale
        # pop-up and the header's tag for a few of the new names, then back to Hijaz Kar for the shots below
        e.call("scales_poll", g["KS"] - 0x56800 - 0x44110, count=5_000_000)
        t = 25100
        for steps, name in ((17, "rast"), (5, "hijaz"), (-10, "phrygian"), (8, "bayatishuri"), (5, "suznak")):
            g["knob"](3, 400 * steps)
            e.call(0x080AD978, VIEW, count=200_000_000)
            g["msg"](1, 0xE7, t)
            g["msg"](2, 0xE7, t + 20)
            g["tick"](t + 40)
            shot(f"preview/keys-2a-{name}-{tag}.png", theme)
            e.uc.mem_write(VIEW + 0x4118 + 0x30, bytes([1]))
            g["tick"](t + 60)
            t += 100
        g["knob"](3, -400 * 25)                             # Suznak (31) back to Hijaz Kar (6)
        e.call(0x080AD978, VIEW, count=200_000_000)
        g["tick"](t)
        # SCL 2b: the U Scale editor (the strip's third button, was Clear)
        shot(f"preview/keys-uscale-strip-{tag}.png", theme)
        g["tap"](2, t + 100)                                # U Scale: the editor, Major (userscale never set)
        g["tick"](t + 120)
        shot(f"preview/keys-uscale-open-{tag}.png", theme)
        g["msg"](1, 0x805, t + 200)                         # the square one semitone above the root: in
        g["msg"](2, 0x805, t + 220)
        g["msg"](1, 0x808, t + 240)                         # four up (the major third): out
        g["msg"](2, 0x808, t + 260)
        g["tick"](t + 280)
        shot(f"preview/keys-uscale-edited-{tag}.png", theme)
        g["tap"](2, t + 300)                                # Minor
        g["tick"](t + 320)
        shot(f"preview/keys-uscale-minor-{tag}.png", theme)
        g["tap"](3, t + 400)                                # Done: the keys back
        g["tick"](t + 420)
        shot(f"preview/keys-uscale-done-{tag}.png", theme)
        t += 500
        g["knob"](3, -400 * 3)                              # MIN again (from Hijaz Kar), as the shots after this were made
        e.call(0x080AD978, VIEW, count=200_000_000)
        e.uc.mem_write(VIEW + 0x1FB0 + 0x96, bytes([0]))     # the grid icon top left (a toggle): the pad overlay
        g["msg"](2, 0x119, 24000)
        shot(f"preview/keys-pads-{tag}.png", theme)
        g["msg"](2, 0x104, 25000)                           # its SEQ button: SEQ mode
        e.uc.mem_write(VIEW + 0x1FB0 + 0x96, bytes([1]))
        g["msg"](2, 0x119, 26000)
        g["tick"](26100)
        shot(f"preview/keys-seq-{tag}.png", theme)
        PIANO, PIANO_VT = GUI + 0x57780, 0x080F0C48         # Keys' first page: stock's piano, a view of its own
        e.call(0x080AF910, PIANO, count=200_000_000)
        vt = lambda slot: struct.unpack_from("<I", img, PIANO_VT + 4 * slot - 0x08040000)[0] & ~1
        MSG, TICKS = g["MSG"], g["TICKS"]

        def piano(slot, t, kind=0, id_=0):
            e.w32(TICKS, t)
            e.uc.mem_write(MSG, struct.pack("<HHIHHiii", kind, 0, g["TAG"], 0, 0, id_, 0, 0))
            e.call(vt(slot), PIANO, MSG, count=50_000_000)

        piano(0, 27000)                                     # its first frame: the strip moves over
        VIEW = PIANO
        shot(f"preview/keys-piano-{tag}.png", theme)
        piano(12, 27100, 1, g["ID"])                        # ARP held: the arp strip
        piano(12, 27700, 2, g["ID"])
        shot(f"preview/keys-piano-arp-{tag}.png", theme)
        piano(12, 27800, 1, g["ID"])                        # ARP tapped: its list shut, the arp strip stays
        piano(12, 27850, 2, g["ID"])
        # SEQ 0n.3: GTE's number box on the piano, drawn as the unit draws a frame (whole, then the background pass):
        # 0l .. 0n.2's box drew only in the whole pass, and the piano's keys filled over it in the background pass
        piano(12, 28100, 1, g["ID"] + 1)                    # GTE tapped: its number in the middle
        piano(12, 28150, 2, g["ID"] + 1)
        piano(0, 28200)
        shot(f"preview/keys-piano-gte-{tag}.png", theme, passes=True)
        if "--check" in sys.argv:                           # test_keydraw.py: the box's own colour still fills it
            px = screen(theme, passes=True)
            vx, vy, vw, vh = struct.unpack_from("<4i", bytes(e.uc.mem_read(g["KS"] + g["BOX"] + 0x1310 + 32 + 4, 16)))
            top = H - vy - vh
            inside = [px[y][x] for y in range(top + 3, top + vh - 3) for x in (vx + 3, vx + vw - 4)]
            box = px[top + 2][vx + vw // 2]
            bad = sum(1 for c in inside if c != box)
            print(f"GTE box edges: {len(inside) - bad} of {len(inside)} in the box's colour")
            sys.exit(1 if bad else 0)
        sys.exit(0)
    if PAGE == "follow":
        # GEN Follow, the Mode Matrix's four tabs (seqpage2.c): preview/follow/<tab>-<theme>.png, and sheet.png (the pictures at native
        # size, two columns, captioned, 16 colours or fewer). The values the new rows hold are RAM only: set here as a knob sets them
        # (msg 0x3c / 0x3d up through the list's handler), then the tab tapped again to redraw. "Stabs" is a stored role (index 1):
        # the setting read (FUN_08093e9c) is stubbed to give Seq 1 .. 5 roles 1 .. 5, as test_seqpage.py does.
        os.makedirs("preview/follow", exist_ok=True)
        out = lambda n: f"preview/follow/{n}-{tag}.png"
        caps = []
        def cap(n, caption):
            shot(out(n), theme)
            caps.append((caption, screen(theme)))
        turn = lambda param, v, kind=0x3C: (e.uc.mem_write(g["MSG"], struct.pack("<HHIHHiii", kind, 0, 0x080CFBA4, 0, 0, v, param, 0)),
                                           e.call(g["LMSG"], g["VIEW"], g["MSG"], count=50_000_000))
        ROWS = [0x14E, 0x14F, 0x150, 0x151, 0x152, 0x153, 0x154, 0x155, 0x156, 0x157, 0x158, 0x159, 0x15A, 0x15B, 0x15F, 0x160]
        scroll = lambda k: [g["note"](0x32, 0, 400) for _ in range(k)]
        cap("main", "Main")
        g["tap"](1)
        cap("follow", "Follow")
        def role():                                   # seq n's store (app + 0x1c00 + row * 0x370 + col * 0xb0): role n + 1 for Seq 1 .. 5
            a = e.arg(0) - 0x24020088 - 0x1C00
            seq = (a // 0x370) * 4 + (a % 0x370) // 0xB0
            e.uc.reg_write(UC_ARM_REG_R0, seq + 1 if e.arg(1) == 0x163 and seq < 5 else 0)
        from unicorn.arm_const import UC_ARM_REG_R0
        e.stub(0x08093E9C, role)
        g["tap"](1)
        cap("follow-stabs", "Follow, stored roles (Seq 1 Stabs)")
        e.stubs.pop(0x08093E9C, None)
        for i, r in enumerate((13, 14, 15, 16, 17, 18, 19, 20)):      # Shadow .. Ghost, Drums on Seq 1 .. 8
            turn(ROWS[i], r)
        g["tap"](1)
        cap("follow-newroles", "Follow, new roles")
        g["tap"](2)
        for i, v in ((1, 1), (2, 1), (3, 2), (9, 16)):                # Seq 2 -> Seq 1, ...
            turn(ROWS[i], v)
        g["tap"](2)
        cap("link", "Link")
        g["tap"](3)
        for i, v in ((0, 0), (1, 40), (2, 100), (3, 75)):
            turn(ROWS[i], v, 0x3D)
        g["tap"](3)
        cap("indep", "Indep")
        g["tap"](1)
        scroll(7)
        cap("follow-scrolled", "Follow, scrolled")
        g["tap"](0)
        scroll(4)
        cap("main-scrolled", "Main, scrolled")
        # the contact sheet
        order = ["Main", "Main, scrolled", "Follow", "Follow, stored roles (Seq 1 Stabs)", "Follow, new roles", "Follow, scrolled", "Link", "Indep"]
        bg, fg = colours(theme)[2], colours(theme)[3]
        def caption(text):
            band = [[bg] * W for _ in range(12)]
            for k, ch in enumerate(text):
                for r in range(8):
                    bits = STOCK_FONT[(ord(ch) - 32) * 8 + r]
                    for c in range(6):
                        if bits & (0x80 >> c) and 4 + k * 6 + c < W:
                            band[2 + r][4 + k * 6 + c] = fg
            return band
        cells = [caption(t) + dict(caps)[t] for t in order]
        rows2 = [stack(cells[k:k + 2], gap=4, horizontal=True, fill=bytes([0, 0, 0])) for k in range(0, 8, 2)]
        pic = stack(rows2, gap=4, fill=bytes([0, 0, 0]))
        pal = sorted({px for row in pic for px in row})
        if len(pal) > 16:
            sys.exit(f"the sheet has {len(pal)} colours: more than 16")
        idx = {c: n for n, c in enumerate(pal)}
        h, w = len(pic), len(pic[0])
        best = None
        for filt in (0, 1):                           # none / Sub
            raw = b""
            for row in pic:
                v = bytes(idx[px] for px in row)
                raw += bytes([filt]) + (v if filt == 0 else bytes([v[0]]) + bytes((v[k] - v[k - 1]) & 255 for k in range(1, len(v))))
            z = zlib.compress(raw, 9)
            best = z if best is None or len(z) < len(best) else best
        png = (bytes([0x89]) + b"PNG" + bytes([13, 10, 26, 10])
               + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 3, 0, 0, 0))
               + chunk(b"PLTE", b"".join(pal)) + chunk(b"IDAT", best) + chunk(b"IEND", b""))
        open("preview/follow/sheet.png", "wb").write(png)
        print("wrote preview/follow/sheet.png", w, "x", h, len(png), "bytes,", len(pal), "colours")
        sys.exit(0)
    shot(f"preview/matrix-main-{tag}.png", theme)
    g["press"]()
    shot(f"preview/matrix-popup-{tag}.png", theme)
    g["pick"](2)
    g["tap"](1)
    shot(f"preview/matrix-follow-C-{tag}.png", theme)
