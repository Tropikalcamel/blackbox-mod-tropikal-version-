"""LXR 1k3: draws the Tools load readout texts (out/tools_texts.json, written by test_b2fix.py from the loader's real code) with stock's
own 6 x 8 glyph table at 2 x 2, as the unit draws a label, on the stock palette's bar colours. A strip, not the whole Tools screen."""
import json, struct, sys, zlib
sys.path.insert(0, "host/fonts")
import fontfile
img = open("firmware/BLACKBOX-3.1.9.bin", "rb").read()
table = fontfile.stock_table(img)
texts = json.load(open("out/tools_texts.json"))
texts = texts + [texts[0] + "100/100%+99", "!+2pFP1234 34/71%"]
S = 2
W = 12 * 30
H = (len(texts) * 22 + 6)
BG, FG, LINE = (20, 24, 32), (230, 230, 230), (70, 80, 100)
px = [[BG] * W for _ in range(H)]
for n, t in enumerate(texts):
    y0 = 4 + n * 22
    for i, ch in enumerate(t):
        g = (ord(ch) - 0x20) % 96
        for r in range(8):
            for c in range(6):
                if table[g * 8 + r] & (0x80 >> c):
                    for dy in range(2):
                        for dx in range(2):
                            px[y0 + r * 2 + dy][i * 12 + c * 2 + dx] = FG
    for x in range(W):
        px[y0 + 19][x] = LINE
def chunk(k, b): return struct.pack(">I", len(b)) + k + b + struct.pack(">I", zlib.crc32(k + b) & 0xFFFFFFFF)
sc = 2
rows = b"".join(bytes(1) + b"".join(bytes(p) * sc for p in line) * 1 for line in px for _ in range(sc))
png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W * sc, H * sc, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")
open(sys.argv[1], "wb").write(png); print("wrote", sys.argv[1], texts)
