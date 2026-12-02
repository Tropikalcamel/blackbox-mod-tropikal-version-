"""The 6 x 8 font files (host/fonts/*.txt) as stock's glyph table: 96 glyphs (0x20 .. 0x7f), 8 bytes each, a byte a
row top first, bit 7 the leftmost column (FUN_0808ed4c reads them so; the record at 0x240000d0 says 6 x 8)."""
import os

FONT_ADDR = 0x080ECDC4                            # stock's table in flash
GLYPHS, ROWS, COLS = 96, 8, 6


def stock_table(image_bytes):
    o = FONT_ADDR - 0x08040000
    return image_bytes[o:o + GLYPHS * ROWS]


def load(path, stock):
    """the file's glyphs over stock's (and over its @base font's)"""
    table = bytearray(stock)
    for line in open(path, encoding="utf-8"):
        line = line.strip()
        if not line or line.startswith(";"):
            continue
        if line.startswith("@base "):
            table[:] = load(os.path.join(os.path.dirname(path), line.split(None, 1)[1]), stock)
            continue
        code, *rows = line.split()
        c = int(code, 16)
        if not 0x20 <= c <= 0x7F or len(rows) != ROWS or any(len(r) > COLS or set(r) - set("#.") for r in rows):
            raise ValueError(f"{path}: bad glyph line: {line}")
        for r, bits in enumerate(rows):
            table[(c - 0x20) * ROWS + r] = sum(0x80 >> i for i, ch in enumerate(bits) if ch == "#")
    return bytes(table)


def names():
    here = os.path.dirname(os.path.abspath(__file__))
    return sorted(f[:-4] for f in os.listdir(here) if f.endswith(".txt"))


def path_of(name):
    return os.path.join(os.path.dirname(os.path.abspath(__file__)), name + ".txt")
