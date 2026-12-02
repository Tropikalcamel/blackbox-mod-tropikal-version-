"""Screen preview (SEQ 0k): stock's own drawing code, run in the emulator, writes the screen to a PNG.

    python3 preview.py [theme] [--font NAME]     theme: Stock (default), Midnight, "Blue LCD", "Amber VFD"
    python3 preview.py [theme] --compare-fonts [--with FONT.txt ...]   every font in host/fonts beside stock's

Writes preview/matrix-*.png (2x size): the Mode Matrix on Main, its A - D pop-up open, and Follow on pattern C.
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

# stock's real list view as the Mode Matrix, as test_seqpage.py builds it (up to its pattern-button checks)
src = open("test_seqpage.py", encoding="utf-8").read()
cut = src.index('press()\ncheck("pattern button tapped')
g = {"__name__": "preview"}
with contextlib.redirect_stdout(io.StringIO()):
    exec(compile(src[:cut], "test_seqpage.py", "exec"), g)
if g.get("fails"):
    sys.exit(f"test_seqpage.py's setup failed ({g['fails']} check(s)): no preview")
e, VIEW, GUI = g["e"], g["VIEW"], g["GUI"]
img = open(g["IMG"], "rb").read()
data = img[DATA_SRC - 0x08040000: DATA_SRC - 0x08040000 + DATA_LEN]

# the title bar's update (every frame) copies the page's title in: here straight from sp_title's INFO
TITLE = GUI + 0x280 + 0x3C + 0x13C
e.uc.mem_write(TITLE + 0x31, e.cstr(g["INFO"] + 8).encode() + bytes(1))

# the parameter registry, as the app's init builds it (FUN_0808c158, bl @0x08097814, seqmod_register inside)
REG_CTX = struct.unpack_from("<I", img, 0x08097820 - 0x08040000)[0]
e.call(0x0808C158, REG_CTX, count=200_000_000)
del e.stubs[0x080A5038]                          # the test's row recorder: stock's real rows from here on
g["note"](0x66, cell=0x100)

W, H = 320, 240
e.uc.mem_map(0x70000000, 0x20000)                 # the picture: memory of its own, clear of the heap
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


def screen(theme="Stock"):
    """the list view and the title bar, drawn by stock's code: H rows of W RGB triples"""
    e.uc.mem_write(BUF, bytes(W * H))
    draw(VIEW)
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


def shot(path, theme="Stock", scale=2):
    save(path, screen(theme), scale)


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
    compare = "--compare-fonts" in args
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
    shot(f"preview/matrix-main-{tag}.png", theme)
    g["press"]()
    shot(f"preview/matrix-popup-{tag}.png", theme)
    g["pick"](2)
    g["tap"](1)
    shot(f"preview/matrix-follow-C-{tag}.png", theme)
