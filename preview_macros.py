"""Macros page mock-up (2026-12-09): pictures only, no firmware code. Writes preview/macros-*.png (2x).

Roi's agreed design (project thread, cloud mocks macros-v6-*): the Macros page is a full page of its own, next in the
FX key's cycle after EQ (0x37 -> 0x30 -> EQ 0x36 -> Macros -> 0x37; Roi 2026-12-09, "B2": none of the EQ shows,
BACK closes). Its look is stock's pad page 0, drawn here by stock's own code in the emulator (pad view ctor
0x080b8c0c, opened on page 0), with:
  - the eight knob labels renamed MACRO 1 .. 8 (left group 1 - 4, right 5 - 8), values "0.0%";
  - Macro 7 (stock's Sustain place, which has no mod boxes) given copied mod boxes, as the cloud mock;
Roi 2026-12-09: the cloud images are the design reference; this script stopped at step 1 (labels only).
  - the header: grid cube / waveform / play dropped; an A/B button left (x 0..61), "MACROS" centred in a name bar;
  - the strip GrabA | GrabB | Morph | Trns along the bottom (y 200..239, 80 px each);
and the pop-ups: the A/B list, the Trns number box ("2 bar"), the mod pop-up (Source / Amount, 3 slots, 1.25x font).
Everything after stock's pad page is painted here in Python, from the brief's rectangles and the Blue LCD colours:
it shows the design, it is NOT the page's code (that is written next, in bank 2, and gets its own real-code shots).

    python3 preview_macros.py
"""
import os
import struct
import sys
import zlib

os.chdir(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, ".")
from emu import Emu  # noqa: E402

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
DATA_SRC, DATA_LEN = 0x080F1D80, 0xF8
GUI = 0x24100000
VIEW = GUI + 0x732D8                     # stock's pad view
TITLE = GUI + 0x280 + 0x3C               # the root's title bar
HEAP, HEAP_END = 0x24060000, 0x24078000
STORE, ARR, REF = 0x2407A000, 0x2407A100, 0x2407B000
W, H = 320, 240

e = Emu(IMG, "out/cave.elf")
img = open(IMG, "rb").read()
data = img[DATA_SRC - 0x08040000: DATA_SRC - 0x08040000 + DATA_LEN]
e.uc.mem_write(0x24000000, data)                          # the boot's data copy: palette, font record
for a in (0x38800000, 0x58024000):
    e.uc.mem_map(a, 0x1000)
e.uc.mem_map(0xC0000000, 0xA0000)
e.uc.mem_map(GUI, 0xA0000)
e.w32(0x2400008C, HEAP)
e.w32(0x24000088, HEAP_END)
word = lambda a: struct.unpack_from("<I", img, a - 0x08040000)[0]
e.call(word(0x080CAB64), count=50_000_000)               # the scale table, as the startup table builds it
e.call(0x0808C158, word(0x08097820), count=200_000_000)  # the parameter registry (macro_register inside)

# a pad cell's settings: every value 0 (the knobs' own centre for bipolar ones)
e.uc.mem_write(STORE, bytes(16))
e.w32(STORE + 4, ARR)
e.uc.mem_write(STORE + 0xC, struct.pack("<H", 64))
e.stub(0x08098D0C, value=STORE)                           # the cell's store
e.stub(0x08093E9C, value=0)                               # a setting's value
CELL = 0x00                                               # pad 1 (row << 4 | col; 0x1rc is a sequence)
e.uc.mem_write(REF, struct.pack("<IHH", 0x080EAF38, CELL, 0))

e.call(0x080B8C0C, VIEW, count=200_000_000)               # the pad view, by its constructor
# the cell the open copies from (FUN_0809a830: entries, count, mod list, name string + 0x18, slices + 0x28): the
# view's own copy, as its constructor left it (empty, its strings valid), with the store's entries pointed at ARR
NAME = 0x2407B100                                         # the pad's name: a 0x100 char buffer, empty
e.uc.mem_write(STORE, bytes(e.uc.mem_read(VIEW + 0xD810, 0x30)))
e.w32(STORE + 4, ARR)
e.uc.mem_write(STORE + 0xA, struct.pack("<HH", 0, 64))
e.uc.mem_write(STORE + 8, bytes([3]))                     # a pad cell (cell type 3: stock's defaults FUN_08093f20)
e.uc.mem_write(STORE + 0x10, bytes(8))                     # no mod list (pointer, count)
e.uc.mem_write(NAME, b"\\Kick.wav".ljust(0x100, b"\x00"))   # a sample pad (an empty name opens as a MIDI pad)
e.w32(STORE + 0x18, NAME)
e.uc.mem_write(STORE + 0x28, bytes(8))                     # no slices
e.call(0x080B87B4, VIEW, REF, 0, count=200_000_000)       # opened on page 0
MSG = 0x2407C000
e.uc.mem_write(MSG, struct.pack("<HHIH", 0x66, 0, 0x080CFBA4, CELL) + bytes(6))
e.call(e.r32(e.r32(VIEW) + 0x34) & ~1, VIEW, MSG, count=200_000_000)   # "the cell's settings changed": refresh
# the eight labels -> MACRO 1 .. 8 (brief order), their values -> 0.0%
for k, off in enumerate((0xA851, 0xAFF1, 0xAC21, 0xB3C1, 0xB791, 0xBB61, 0xBF31, 0xC301)):
    e.uc.mem_write(VIEW + off, f"MACRO {k + 1}".encode() + bytes(1))
    e.uc.mem_write(VIEW + off - 0x158, b"0.0%" + bytes(1))
e.call(0x080AB614, TITLE, count=50_000_000)
e.uc.mem_write(TITLE + 0x13C + 0x31, b"Macros\0")

# ---- drawing (as preview.py) ----
e.uc.mem_map(0x70000000, 0x20000)
CANVAS, CTX, BUF = 0x70000000, 0x70000100, 0x70001000
e.uc.mem_write(CANVAS, struct.pack("<IHHBB", BUF, W, H, 5, 1) + bytes(6))
e.uc.mem_write(CTX, bytes([1, 1, 0, 0]) + struct.pack("<I", CANVAS))


def dma_fill():
    c, r, cv = e.arg(1) & 0xFF, e.arg(2), e.arg(3)
    w, h, x, y = struct.unpack("<4H", e.uc.mem_read(r + 4, 8))
    buf, cw, ch = struct.unpack("<IHH", e.uc.mem_read(cv, 8))
    top = ch - y - h
    x0, x1 = max(x, 0), min(x + w, cw)
    for row in range(max(top, 0), min(top + h, ch)):
        if x1 > x0:
            e.uc.mem_write(buf + row * cw + x0, bytes([c]) * (x1 - x0))


e.stub(0x08041C68, dma_fill)


def draw(w):
    e.call(e.r32(e.r32(w) + 4) & ~1, w, CTX, count=200_000_000)


import re  # noqa: E402

THEMES = {}
for name, body in re.findall(r"/\* (\w[\w ]*) \*/\s*\{([^}]*)\}", open("src/theme_palettes.inc", encoding="utf-8").read()):
    THEMES[name] = [int(x, 16) for x in re.findall(r"0x([0-9a-f]{8})u", body)]


def rgb_of(theme):
    pal = list(THEMES[theme])
    pal[0] = pal[2]
    return [tuple(struct.pack(">I", pal[c] if c < len(pal) else 0xFFFF00FF)[1:]) for c in range(256)]


def screen(theme="Blue LCD"):
    e.uc.mem_write(BUF, bytes(W * H))
    draw(VIEW)
    draw(TITLE)
    rgb, px = rgb_of(theme), bytes(e.uc.mem_read(BUF, W * H))
    return [[rgb[c] for c in px[y * W:(y + 1) * W]] for y in range(H)]


def chunk(kind, body):
    return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)


def save(path, px, scale=2):
    rows = []
    for line in px:
        raw = bytes(1) + b"".join(bytes(p) * scale for p in line)
        rows.extend([raw] * scale)
    h, w = len(px), len(px[0])
    png = (bytes([0x89]) + b"PNG" + bytes([13, 10, 26, 10])
           + chunk(b"IHDR", struct.pack(">IIBBBBB", w * scale, h * scale, 8, 2, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(b"".join(rows))) + chunk(b"IEND", b""))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, "wb").write(png)
    print("wrote", path)


if __name__ == "__main__":
    save("out/preview-macros/macros-step1-labels.png", screen())
