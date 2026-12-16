"""The Macros page (src/macropage.c hooks, src/macropage2.c in bank 2), run in the BUILT seqmod image.

Stock's own EQ view is built by its constructor; the page is reached through the patched words and hooks, touches go
through stock's finder (FUN_080aeb5e), the song cell is a real store with stock's get / set, and the page is drawn on two
layers as the unit does (base, then overlay with colour 0 see-through). Checked: FX on EQ opens it and FX again goes
to 0x37; BACK; stock's widgets come back as they were; every dial at its place; the group a touch puts on the knobs;
each knob's macro; the limits; GrabA / GrabB, the A / B list and the switch; the crossfader blends A and B; without bank 2
everything is stock's.    python3 test_macropage.py --pictures   also writes out/preview-macros/page-*.png
"""
import os
import re
import struct
import sys
import zlib

from unicorn.arm_const import UC_ARM_REG_R0

from emu import Emu

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


SDRAM, GUI = 0xC0000000, 0x24100000
VIEW, TITLE, ROOT = GUI + 0x8DE50, GUI + 0x280 + 0x3C, GUI + 0x280
APP, CELL, ENTRIES = 0x24020088, 0x240230C0, 0x2407C000
IDS = [0x113, 0x114, 0x115, 0x116, 0x117, 0x140, 0x141, 0x142]
AB = [0x102, 0x103, 0x104, 0x105, 0x107, 0x10B, 0x10C, 0x12C]
W, H = 320, 240
CANVAS, DC, BASE_BUF, OVER_BUF, PT, MSG = 0x70000000, 0x70000100, 0x70001000, 0x70020000, 0x70000200, 0x70000300
img = open(IMG, "rb").read()
word = lambda a: struct.unpack_from("<I", img, a - 0x08040000)[0]


class Page:
    def __init__(self, live=1):
        self.e = e = Emu(IMG, "out/cave.elf")
        e.uc.mem_write(0x24000000, img[0x080F1D80 - 0x08040000: 0x080F1E78 - 0x08040000])
        for a in (0x38800000, 0x58024000):
            e.uc.mem_map(a, 0x1000)
        e.uc.mem_map(SDRAM, 0xB0000)
        e.uc.mem_write(SDRAM + 0x56800 + 0x49B10, b"\xa5" * 0x100)
        e.w32(SDRAM + 0x56800 + 0x49B10, 0)
        e.w32(0x38800F70, SDRAM)
        e.w32(0x38800F74, SDRAM ^ 0x5052534D)
        e.uc.mem_map(GUI, 0xA0000)
        e.w32(0x2400008C, 0x24060000)
        e.w32(0x24000088, 0x24078000)
        e.w32(0x24002E6C, GUI)
        e.uc.mem_map(0x70000000, 0x40000)
        e.call(0x0808C158, word(0x08097820), count=200_000_000)
        e.stub(e.sym["b2_live"] & ~1, value=live)
        self.now, self.screens, self.keys = 1000, [], []
        e.stub(0x08088D20, lambda: None)
        e.stubs[0x08088D20] = lambda: e.ret(self.now)
        e.stub(0x080AED14)                                 # messages to the app
        e.stub(0x0809EAEC, lambda: self.screens.append(e.arg(1)))
        e.stub(0x080A2E60, lambda: self.keys.append(e.r16(e.arg(1))))
        e.call(0x080AA290, VIEW, count=200_000_000)        # stock's EQ view
        e.call(0x080AB614, TITLE, count=50_000_000)
        e.w32(ROOT + 0x34, VIEW)                           # the page on screen
        e.uc.mem_write(APP + 0x8CA4, b"\x36")
        ents = [(0x84, 120)] + [x for i, j in zip(IDS, AB) for x in ((i, 0), (j, 0))]
        e.uc.mem_write(ENTRIES, b"".join(struct.pack("<HHi", i, 0, v) for i, v in ents))
        e.w32(CELL + 4, ENTRIES)
        e.uc.mem_write(CELL + 0xA, struct.pack("<HH", len(ents), 64))
        self.over = None

        def dma_fill():
            c, r, cv = e.arg(1) & 0xFF, e.arg(2), e.arg(3)
            w, h, x, y = struct.unpack("<4H", e.uc.mem_read(r + 4, 8))
            buf, cw, ch = struct.unpack("<IHH", e.uc.mem_read(cv, 8))
            for row in range(max(ch - y - h, 0), min(ch - y, ch)):
                x1 = min(x + w, cw)
                if x1 > x:
                    e.uc.mem_write(buf + row * cw + x, bytes([c]) * (x1 - x))
            e.ret()
        e.stubs[0x08041C68] = dma_fill
        self.tick()

    def vt(self, obj, slot):
        return self.e.r32((self.e.r32(obj) & 0xFFFFFFFF) + slot * 4) & 0xFFFFFFFE

    def tick(self, ms=16):
        """one frame: the view's tick, then the passes it asks for"""
        e = self.e
        self.now += ms
        e.uc.mem_write(DC, bytes(8))
        e.call(self.vt(VIEW, 0), VIEW, DC, count=20_000_000)
        return tuple(e.uc.mem_read(DC, 2))

    def draw(self):
        e = self.e
        out = []
        for n, buf in ((0, BASE_BUF), (1, OVER_BUF)):
            e.uc.mem_write(buf, bytes(W * H))
            e.uc.mem_write(CANVAS, struct.pack("<IHHBB", buf, W, H, 5, 1) + bytes(6))
            e.uc.mem_write(DC, bytes([n == 0, n == 1, 0, 0]) + struct.pack("<I", CANVAS))
            e.call(self.vt(VIEW, 1), VIEW, DC, count=200_000_000)
            e.call(self.vt(TITLE, 1), TITLE, DC, count=200_000_000)
            out.append(bytes(e.uc.mem_read(buf, W * H)))
        return out

    def key_fx(self):
        n = len(self.screens)
        self.e.call("mp_fx", APP, 0x37, 0, 0)
        return self.screens[n:]

    def key(self, k):
        n = len(self.keys)
        self.e.uc.mem_write(MSG, struct.pack("<8H", k, 0, 0, 0, 0, 0, 0, 0))
        self.e.call("ps_key", APP, MSG)
        return self.keys[n:]

    def title(self):
        """the title bar's text through the patched hook (sp_title, every frame); stock's own answer is "Master EQ" here"""
        e = self.e
        e.stubs[0x0809BBF8] = lambda: (e.uc.mem_write(e.arg(1) + 8, b"Master EQ\0"), e.ret(1))
        e.uc.mem_write(0x70000400, bytes(64))
        e.call("sp_title", APP, 0x70000400)   # the app as model: songstrip.c's song_title_fix reads its screen (a null model was fine before the merge)
        return e.cstr(0x70000408)

    def touch(self, x, y):
        """x, y as on the pictures at 1x (y down) -> 1 if our widget took it"""
        e = self.e
        e.uc.mem_write(PT, struct.pack("<3i", x, 239 - y, 0))
        e.call(self.vt(VIEW, 10), VIEW, PT, PT + 8)
        hit = e.r32(PT + 8) & 0xFFFFFFFF
        if hit == WIDGET:
            e.call(self.vt(hit, 4), hit, PT, 0, 0)
            e.call(self.vt(hit, 6), hit, PT, 0, 0)
        self.tick()
        return hit == WIDGET

    def knob(self, k, counts):
        self.e.uc.mem_write(MSG, struct.pack("<6HHhhh", 0x32, 0, 0, 0, 0, 0, k, 0, counts, 0))
        self.e.call(self.vt(VIEW, 13), VIEW, MSG, count=20_000_000)

    def vals(self, ids=IDS):
        t = {}
        for k in range(17):
            i, _, v = struct.unpack("<HHi", bytes(self.e.uc.mem_read(ENTRIES + k * 8, 8)))
            t[i] = v
        return [t[i] for i in ids]

    def set(self, vals):
        for k in range(8):
            self.e.w32(ENTRIES + (1 + 2 * k) * 8 + 4, vals[k])

    def hidden(self):
        out, c = [], self.e.r32(VIEW + 0x18) & 0xFFFFFFFF
        while c:
            if c != WIDGET:
                out.append(self.e.uc.mem_read(c + 0x30, 1)[0])
            c = self.e.r32(c + 0x20) & 0xFFFFFFFF
        return out


MACRO = SDRAM + 0x56800 + 0x49B10
# the widget's place in struct macro_state: found by its vtable pointer, at a multiple of 4 (stock writes rects with strd)
p = Page()
e = p.e
VT = e.sym["mp_vtable"] if "mp_vtable" in e.sym else None
spots = [a for a in range(MACRO, MACRO + 0x100, 4)
         if 0x08100000 <= (e.r32(a) & 0xFFFFFFFF) < 0x08140000 and struct.unpack("<2i", bytes(e.uc.mem_read(a + 12, 8))) == (320, 220)]
check("the widget is in the macro state, once, 320 x 220", len(spots) == 1, [hex(a) for a in spots])
WIDGET = spots[0]
before = p.hidden()
check("the EQ screen is stock's until FX: our widget hidden", e.uc.mem_read(WIDGET + 0x30, 1)[0] == 1 and not all(before), before)
eq = p.draw()
check("FX on the EQ screen opens the page, no screen change", p.key_fx() == [])
flags = p.tick()
check("...drawn on the next frame, stock's widgets hidden", flags[0] == 1 and all(p.hidden()), (flags, p.hidden()))
check("the title bar says Macros", p.title() == "Macros", p.title())
check("...and the still part only once", p.tick() == (0, 1), p.tick())

P = dict(A=[0, 100, 200, 300, 400, 500, 600, 1000], B=[1000, 900, 200, 0, 401, 333, 50, 1])
p.set(P["A"])
base, over = p.draw()
at = lambda b, x, y: b[y * W + x]
DIAL_X, DIAL_Y = [0, 80, 0, 80, 160, 240, 160, 240], [0, 0, 70, 70, 0, 0, 70, 70]
bits = img[0x080F05B4 - 0x08040000:][:96]
for i in range(8):
    want = [(26 + DIAL_X[i] + b, 76 + DIAL_Y[i] + r) for r in range(24) for b in range(28) if bits[r * 4 + b // 8] & (0x80 >> (b % 8))]
    if not all(at(base, x, y) == 15 for x, y in want):
        check(f"Macro {i + 1}: stock's dial at its place (1 2 | 5 6 over 3 4 | 7 8)", False)
        break
else:
    check("eight dials, stock's bitmap, 1 2 | 5 6 over 3 4 | 7 8", True)
check("the left group outlined", at(over, 0, 100) == 4 and at(over, 159, 100) == 4 and at(over, 161, 100) == 0)

p.set([500] * 8)
for right in (0, 1):
    check(f"a touch on {'56' if right else '12'} ({'right' if right else 'left'}) is ours", p.touch(200 if right else 40, 90))
    for k, m in enumerate((0, 2, 1, 3)):
        was = p.vals()
        p.knob(k, 120)
        now = p.vals()
        i = m + 4 * right
        check(f"knob index {k} turns Macro {i + 1} by 1.0 % and nothing else", now == was[:i] + [was[i] + 10] + was[i + 1:], now)
check("the right group outlined now", at(p.draw()[1], 161, 100) == 4)
p.knob(0, 30000)
p.knob(1, -30000)
check("values stop at 0 and 100 %", p.vals()[4] == 1000 and p.vals()[6] == 0, p.vals())
p.set([500] * 8)
for _ in range(12):
    p.knob(0, 5)
check("small turns add up (12 x 5 counts = 0.5 %)", p.vals()[4] == 505, p.vals())

p.set(P["A"])
check("GrabA takes the touch", p.touch(40, 220))
check("...stores A, the knobs stay", p.vals(AB) == [a + 1 for a in P["A"]] and p.vals() == P["A"], p.vals(AB))
p.set(P["B"])
p.touch(280, 220)
check("GrabB stores B, A kept", p.vals(AB) == [(b + 1) * 10000 + a + 1 for a, b in zip(P["A"], P["B"])], p.vals(AB))
was = (p.vals(), p.vals(AB))
p.touch(160, 220)
mid = p.vals()
check("crossfader blends A and B", all(min(a, b) <= m <= max(a, b) for a, b, m in zip(P["A"], P["B"], mid))
      and mid != P["A"] and mid != P["B"] and p.vals(AB) == was[1], (mid, P["A"], P["B"]))
p.touch(30, 40)
check("the header button alone changes nothing", p.vals() == mid, p.vals())
p.touch(30, 72)
req_a = struct.unpack("<I", bytes(e.uc.mem_read(MACRO + 4, 4)))[0]
seen_a = struct.unpack("<I", bytes(e.uc.mem_read(MACRO + 8, 4)))[0]
to_a = [struct.unpack("<h", bytes(e.uc.mem_read(MACRO + 24 + 2 * i, 2)))[0] for i in range(8)]
check("A in the list: morph started toward A", req_a != seen_a and to_a == P["A"], (req_a, seen_a, to_a))
for i, v in enumerate(P["A"]):
    p.e.w32(ENTRIES + (1 + 2 * i) * 8 + 4, v)
e.uc.mem_write(MACRO + 12, b"\x00")
e.w32(MACRO + 8, req_a)
p.touch(30, 40)
p.touch(30, 102)
req_b = struct.unpack("<I", bytes(e.uc.mem_read(MACRO + 4, 4)))[0]
seen_b = struct.unpack("<I", bytes(e.uc.mem_read(MACRO + 8, 4)))[0]
to_b = [struct.unpack("<h", bytes(e.uc.mem_read(MACRO + 24 + 2 * i, 2)))[0] for i in range(8)]
check("B in the list: morph started toward B", req_b != seen_b and to_b == P["B"], (req_b, seen_b, to_b))
for i, v in enumerate(P["B"]):
    p.e.w32(ENTRIES + (1 + 2 * i) * 8 + 4, v)
e.uc.mem_write(MACRO + 12, b"\x00")
e.w32(MACRO + 8, req_b)
p.touch(30, 40)
p.touch(200, 150)
check("a touch beside the list shuts it and does nothing else", p.vals() == P["B"])
p.touch(30, 40)
check("BACK with the list up shuts only the list", p.key(7) == [] and not p.tick()[0] and all(p.hidden()))
check("BACK again shuts the page: stock's widgets back as they were", p.key(7) == [] and p.tick() is not None and p.hidden() == before,
      (p.hidden(), before))
check("...the EQ screen draws as before, pixel for pixel", p.draw() == eq)
check("...and its title is stock's", p.title() == "Master EQ", p.title())
check("BACK on the EQ screen is stock's", p.key(7) == [7])
check("...and INFO always", p.key(0x0C) == [0x0C])

p.key_fx()
p.tick()
check("FX on the page goes on to stock's next screen (0x37)", p.key_fx() == [0x37])
e.uc.mem_write(APP + 0x8CA4, b"\x37")
check("FX on another screen is stock's", p.key_fx() == [0x37])
e.uc.mem_write(APP + 0x8CA4, b"\x36")
p.tick(400)
check("EQ again: the EQ screen first, not the page", p.hidden() == before and p.draw() == eq)

s = Page(live=0)
check("no bank 2: FX goes to 0x37 and nothing of ours is added", s.key_fx() == [0x37] and s.key(7) == [7]
      and (s.e.r32(MACRO) == 0) and s.tick()[1] == 1)

if "--pictures" in sys.argv:
    THEMES = {n: [int(x, 16) for x in re.findall(r"0x([0-9a-f]{8})u", b)] for n, b in re.findall(
        r"/\* (\w[\w ]*) \*/\s*\{([^}]*)\}", open("src/theme_palettes.inc", encoding="utf-8").read())}
    THEMES["Stock"] = list(struct.unpack("<34I", img[0x080F1D80 - 0x08040000:][:136]))

    def save(name, theme="Blue LCD"):
        e.uc.mem_write(TITLE + 0x13C + 0x31, p.title().encode() + b"\0")
        base, over = p.draw()
        pal = list(THEMES[theme])
        pal[0] = pal[2]
        rows = []
        for y in range(H):
            raw = bytes(1) + b"".join(struct.pack(">I", pal[over[y * W + x] or base[y * W + x]])[1:] * 2 for x in range(W))
            rows += [raw, raw]
        chunk = lambda k, b: struct.pack(">I", len(b)) + k + b + struct.pack(">I", zlib.crc32(k + b))
        os.makedirs("out/preview-macros", exist_ok=True)
        open(f"out/preview-macros/page-{name}.png", "wb").write(
            bytes([0x89]) + b"PNG" + bytes([13, 10, 26, 10]) + chunk(b"IHDR", struct.pack(">IIBBBBB", W * 2, H * 2, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(b"".join(rows))) + chunk(b"IEND", b""))
        print("wrote", f"out/preview-macros/page-{name}.png")
    p = Page()
    e = p.e
    p.key_fx()
    p.tick()
    save("1-open")
    p.set([250, 1000, 0, 613, 500, 80, 333, 905])
    p.touch(200, 90)
    p.touch(40, 220)
    save("2-right-group")
    p.set([800, 200, 500, 100, 900, 400, 700, 50])
    p.touch(280, 220)
    p.touch(160, 220)
    save("3-fader-mid")
    p.touch(30, 40)
    save("4-ab-list")
    p.touch(30, 72)
    save("5-stock-theme", "Stock")
print(f"{fails} failed")
sys.exit(1 if fails else 0)
