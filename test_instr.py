#!/usr/bin/env python3
"""Instrument files (instr.c, rack.c; LXR 1j) by touches on the real screens: "..." with Save and Load on a single pad's Waveform page
(sample, Slicer, multisample, LXR), the LXR name box, Instrument on an empty pad's load page, Save slot and Load slot on both kits.
A pad is filled with a value of its own for every setting, saved, loaded on another pad and compared setting by setting.
Stand-ins: as in test_rackkit.py; loading a sample ends at stock's request for it. Not covered: the SD card, the engine, sound.
    python3 test_instr.py [folder for the pictures]"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
_kit = open(os.path.join(HERE, "test_rackkit.py")).read()
exec(compile(_kit[_kit.index("SRC = open"):_kit.index("fill()\nfull")], "test_rackkit.py (setup)", "exec"))
_sk = open(os.path.join(HERE, "test_synkit.py")).read()
exec(compile(_sk[_sk.index("SK, SKS = "):_sk.index("# ---- made on the load page")], "test_synkit.py (setup)", "exec"))
from emu import STACK  # noqa: E402
INS = MEM + 0x56800 + 0x4F810
LXRV = MEM + 0x56800 + 0x37700 + 0x90
COPYB = APP + 0x8D78
e.stub(0x0804C408)
sp0 = uc.reg_read(UC_ARM_REG_SP) - 0x6000
u32 = lambda a: e.r32(a) & 0xFFFFFFFF
DI = "\\INSTRUMENTS\\"
asked2 = []
uc.hook_add(UC_HOOK_CODE, lambda *a: asked2.append((e.arg(1) & 0xFFFFFFFF, text(e.arg(2)))), None, 0x0804C310, 0x0804C310)


def store(q):
    return APP + 0x1840 + (q >> 2) * 0xF0 + (q & 3) * 0x30


def goto(q, scr=6):
    uc.mem_write(APP + 0x14, struct.pack("<H", (q >> 2) << 4 | q & 3))
    e.call(0x0809EAEC, APP, scr, 0, 0, count=400_000_000)
    frame(n=6)


def sets(a):
    p, n = u32(a + 4), e.r16(a + 0xA)
    return [struct.unpack("<Hxxi", uc.mem_read(p + 8 * i, 8)) for i in range(n)]


def mods(a):
    p, n = u32(a + 0x10), e.r16(a + 0x14)
    return [struct.unpack("<iHHh", uc.mem_read(p + 12 * i, 10)) for i in range(n)]


def slices(a):
    p, n = u32(a + 0x28), e.r32(a + 0x2C)
    return [e.r32(p + 4 * i) for i in range(n)]


def setv(a, i, v):
    e.call(0x08093ECC, a, i, v & 0xFFFFFFFF)


def getv(a, i):
    e.call(0x08093E9C, a, i)
    v = uc.reg_read(UC_ARM_REG_R0)
    return v - (1 << 32) if v >> 31 else v


def cstr(obj):
    e.call(0x080460BA, obj)
    return text(uc.reg_read(UC_ARM_REG_R0))


def pref(q):
    uc.mem_write(sp0, struct.pack("<IHH", TAG_REF, (q >> 2) << 4 | q & 3, 0))
    return sp0


TAG_REF = 0x080EAF38
TITLE = lambda a=0x1BA8: struct.unpack("<4i", uc.mem_read(WV + a + 4, 16))


def sample(q, path):                                         # stock's own "give this pad a sample"
    pref(q)
    uc.mem_write(sp0 + 0x40, path.encode() + b"\0")
    card.setdefault(path, b"RIFF")
    e.call(0x080A0AC8, APP, sp0 + 0x40, sp0, 0, count=400_000_000)


HID = lambda b: e.r8(b + 0x30)
MB = lambda k: RACK + MENU + 0xA0 * k
SB = lambda k: INS + 4 + 0xA0 * k
SSAVE, SLOAD = (80, 133), (240, 133)


def save(name=None, at=SAVE):
    if HID(MB(1)) and HID(MB(0)) == 0:
        touch(*DOTS)
    touch(*at)
    if name:
        uc.mem_write(KB + 0x31, name.encode() + b"\0")
    touch(*ENTER)
    settle(60)


def pick(name, wait=80):                                     # in the browser: the list arrives, the first file, Load
    files[:] = [name] if name else []
    e.w32(0x2401F7F4, len(files))
    uc.mem_write(MSG, struct.pack("<HHIHHIiI", 0x69, 0, TAG, 0, 0, 0, 0, 0))
    e.call(0x080B2E28, BR, MSG, count=400_000_000)
    frame(n=3)
    touch(*ENTER)
    settle(wait)


def load(name, at=LOADK):
    if HID(MB(1)) or (at == SLOAD and HID(SB(1))):
        touch(*DOTS)
    touch(*at)
    pick(name)


def src(name):                                               # a modulation source's code
    uc.mem_write(sp0, name.encode() + b"\0")
    e.call(0x0808E3F4, sp0)
    return uc.reg_read(UC_ARM_REG_R0)


e.call(0x0808E4E8, count=5_000_000)                           # stock's table of source names, made at boot
SRC_ = {}
for i in range(1, 0x60):
    e.call(0x0808E3D0, i)
    if uc.reg_read(UC_ARM_REG_R0):
        SRC_[i] = text(uc.reg_read(UC_ARM_REG_R0))
print("   ", SRC_)

for a_ in (0x2398, 0x1BC):                                   # the page's and the waveform's own lists of slices, made at boot
    e.call(0x08093C7C, WV + a_)

for q in range(16):                                          # pads and their kind, as the app's constructor leaves them
    e.w32(store(q), 0x080EEAFC)
uc.mem_write(APP + 0x8E08, bytes(576 * 0x28))                # the setup leaves something of its own there
for q in range(576):                                         # and stock's Copy buffer (0x0809a0f8)
    e.call(0x08093E6A, APP + 0x8E08 + 0x28 * q, 10)
    e.call(0x0804604A, APP + 0x8E08 + 0x28 * q + 0x10)
POOL = u32(0x2400008C)

# ---- 1. a sample pad ----
PA, PB = 2, 3                                                # pads 3 and 4
sample(PA, "\\KIT\\KICK 1.wav")
goto(PA)
check("a pad with a sample: '...' is there, closed", page() == WAVE and HID(MB(0)) == 0 and HID(MB(1)) and HID(SB(0)) and TITLE()[2] == 137,
      (hex(page()), HID(MB(0)), HID(MB(1)), TITLE()))
picture("i1-sample")
touch(*DOTS)
picture("i2-sample-menu")
check("open: Save and Load, nothing else", [HID(MB(k)) for k in range(5)] == [0, 0, 0, 1, 1] and HID(SB(0)) == HID(SB(1)) == 1, [HID(MB(k)) for k in range(5)])
skip = {0x47, 0x8B, 0xEA, 0xE8, 0xE9, 0x93}
was = sets(store(PA))
for i, (k, v) in enumerate(was):
    if k not in skip:
        setv(store(PA), k, (i * 7919 - 300000) if i % 3 else -i)
mp = u32(store(PA) + 0x10)
want_m = [(250 - 40 * i, s, d, i % 4) for i, (s, d) in enumerate([(1, 0x5C), (2, 0xC8), (3, 0x62), (0x8000 | 5 << 7 | 74, 0xC8), (4, 0x04)])]
for i, m in enumerate(want_m):
    uc.mem_write(mp + 12 * i, struct.pack("<iHHh", *m))
uc.mem_write(store(PA) + 0x14, struct.pack("<H", len(want_m)))
e.call(0x08093C7C, store(PA) + 0x28)
for i in range(128):
    e.call(0x08093CCA, store(PA) + 0x28, i * 1234567)
want_s = dict(sets(store(PA)))
touch(*SAVE)
check("Save: stock's keyboard with the sample's name", page() == KEYBOARD and text(KB + 0x31) == "KICK 1", (hex(page()), text(KB + 0x31)))
touch(*ENTER)
settle(60)
F1 = DI + "KICK 1.ins"
check("on the card, and it says so", page() == WAVE and F1 in card and "saved" in say(), (list(card)[-1:], say()))
picture("i3-saved")
lines = card.get(F1, b"").decode().split("\n")
check("a text file: head, kind, the sample's place", lines[:3] == ["BBINS 1", "type 3", "file \\KIT\\KICK 1.wav"], lines[:3])
check("every setting has a line", sum(l.startswith("set ") for l in lines) == len(want_s) and "set gaindb " + str(want_s[4]) in lines, (len(lines), len(want_s)))
print("    %d bytes, %d lines; %s" % (len(card[F1]), len(lines), [l for l in lines if l[:3] in ("mod", "sli")][:6]))
one = card[F1]
save()
check("the same name again: asked first, the file stays", card[F1] == one and "Exists" in say(), say())
save()
check("... and once more: written again, the same", card[F1] == one and "saved" in say(), say())

sample(PB, "\\KIT\\OTHER.wav")
goto(PB)
asked2.clear()
stock_before = bytes(uc.mem_read(store(PA), 0x30))
load("KICK 1.ins")
got = dict(sets(store(PB)))
check("Load on another pad: back on its page", page() == WAVE and "loaded" in say(), (hex(page()), say()))
check("every setting is there", got == want_s, {hex(k): (v, got.get(k)) for k, v in want_s.items() if got.get(k) != v})
check("... the modulation slots, a MIDI one too", mods(store(PB)) == want_m, (mods(store(PB)), want_m))
check("... the slices", slices(store(PB)) == [i * 1234567 for i in range(128)], slices(store(PB))[:5])
check("... and the sample was asked for", cstr(store(PB) + 0x18) == "\\KIT\\KICK 1.wav" and (3, "\\KIT\\KICK 1.wav") in asked2, (cstr(store(PB) + 0x18), asked2))
check("the browser opened in \\INSTRUMENTS for *.ins", asked[-1:] == ["\\INSTRUMENTS"] and text(APP + 0xE990) == "*.ins", (asked[-2:], text(APP + 0xE990)))
check("the project has changes", e.r8(APP + 0x8CC4) == 1)
check("the screen's number is as it was", e.r8(APP + 0x8CA4) == 6, e.r8(APP + 0x8CA4))
picture("i4-loaded")

# ---- 2. what cannot be loaded leaves the pad alone ----
keep = (sets(store(PB)), mods(store(PB)), cstr(store(PB) + 0x18))
card[DI + "gone.ins"] = one.replace(b"KICK 1.wav", b"NOT HERE.wav")
for name, data, say_ in (("gone.ins", None, "missing"), ("kit.ins", b"BBKIT 1 sample\nslot 1 0\n", "Not an instr"), ("nil.ins", b"", "Not an instr"),
                         ("bin.ins", b"\xff" * 5000, "Not an instr"), ("head.ins", b"BBINS 1\n", "Nothing in"), ("long.ins", b"BBINS 1\n" + b"x" * 5000, "Nothing in")):
    if data is not None:
        card[DI + name] = data
    load(name)
    check(name + ": refused, the pad stays", (sets(store(PB)), mods(store(PB)), cstr(store(PB) + 0x18)) == keep and say_ in say(), say())
picture("i5-refused")
card[DI + "PC.ins"] = b"BBINS 1\r\ntype 3\r\nfile \\KIT\\KICK 1.wav\r\nset nonsense 5\r\nset gaindb -4500\r\nset pitch x\r\nset assetrow 9\r\nhello\r\nset res 640"
load("PC.ins")
check("a file from a computer, with lines nobody knows: read all the same", getv(store(PB), 4) == -4500 and getv(store(PB), 0x11) == 640
      and getv(store(PB), 0x3F) == 1000, (getv(store(PB), 4), getv(store(PB), 0x11), say()))

# ---- 3. a Slicer: stock's own "..." with four entries, ours below ----
setv(store(PA), 0x8B, 2)
goto(PA)
check("Slicer: stock's '...' is used, not ours", HID(MB(0)) == 1 and HID(MB(1)) == 1, [HID(MB(k)) for k in range(5)])
touch(*DOTS)
picture("i6-slicer")
check("... it opens stock's row and ours", HID(MB(1)) == HID(MB(2)) == 0 and TITLE()[2] == 137, [HID(MB(k)) for k in range(3)])
touch(40, 133)
check("Save in the lower row", page() == KEYBOARD, hex(page()))
uc.mem_write(KB + 0x31, b"Cuts\0")
touch(*ENTER)
settle(60)
check("a Slicer pad saved", b"set cellmode 2\n" in card.get(DI + "Cuts.ins", b"") and card[DI + "Cuts.ins"].count(b"\nslice ") == 16, say())
setv(store(PA), 0x8B, 0)
goto(PA)
check("back to Sample: our '...' in stock's place", HID(MB(0)) == 0 and HID(MB(1)) == 1, [HID(MB(k)) for k in range(3)])

# ---- 4. an LXR pad ----
PC_, E_ = 0, 1
uc.mem_write(MSG, b"\x4c")                                    # empty pads as stock has them
for q in (PC_, E_, 4, 7):
    e.call(0x08094A1C, store(q), MSG)
goto(PC_, 4)
touch(268, 200)                                              # Synth, then LXR in its list
touch(250, 158)
frame(n=5)
check("an LXR pad", page() == WAVE and e.r8(LXRV + PC_) == 1, (hex(page()), e.r8(LXRV + PC_)))
picture("i7-lxr")
touch(*DOTS)
picture("i8-lxr-menu")
check("its '...' has Save and Load", [HID(MB(k)) for k in range(5)] == [0, 0, 0, 1, 1], [HID(MB(k)) for k in range(5)])
KN = [0x16F, 0x178, 0x17B, 0x184, 0x186, 0x188, 0x194, 0x19A, 0x13C, 0xEB, 0xEC, 0xED, 0xEE, 0xDE, 0xD1, 0xD4, 0xE0, 0x19C, 0x1B5, 0x9E, 0xC7]
kv = [3, 111, 222, 4, -333, 444, 555, 666, 777, 9, 888, 2, 123, 234, 61, 5, 2, 77, 345, 456, 567]


def knobs(q):                                                # model and 21 knobs, as the engine's settings answer them
    out = []
    for i in [0x17A] + KN:
        e.call("lxr_get_param_b2", MEM, e.r32(MEM + 0x56800 + 0x37780), q, i)
        v = uc.reg_read(UC_ARM_REG_R0)
        out.append(v - (1 << 32) if v >> 31 else v)
    return out


for i, v in zip([0x17A] + KN, [4] + kv):
    e.w32(STACK, v)
    e.call("lxr_set_param_b2", MEM, e.r32(MEM + 0x56800 + 0x37780), PC_, i)
frame(n=3)
check("(its knobs are set)", knobs(PC_) == [4] + kv, knobs(PC_))
for i, (k, v) in enumerate(sets(store(PC_))):
    if k not in skip:
        setv(store(PC_), k, 1000 - i * 13)
lx_s = dict(sets(store(PC_)))
uc.mem_write(u32(store(PC_) + 0x10), struct.pack("<iHHh", 77, 2, 0x5C, 0))
uc.mem_write(store(PC_) + 0x14, struct.pack("<H", 1))
touch(*SAVE)
check("the name offered is its model", text(KB + 0x31) == "Snare", text(KB + 0x31))
uc.mem_write(KB + 0x31, b"Clay\0")
touch(*ENTER)
settle(60)
L1 = DI + "Clay.ins"
body = card.get(L1, b"").decode().split("\n")
check("saved: no sample, the model and 21 knobs by name", body[:2] == ["BBINS 1", "type %d" % e.r8(store(PC_) + 8)] and "set lxrvoice 4" in body and sum(l.startswith("set lxr") for l in body) == 22
      and not any(l.startswith("file") for l in body), body[:3])
touch(*DOTS)
check("'...' while it says 'saved': the entries are back", HID(MB(1)) == 0 and say() == "", say())
touch(*DOTS)
check("'...' again closes it", HID(MB(1)) == 1 and HID(MB(0)) == 0)

goto(E_, 4)
touch(60, 200)
picture("i9-choices")
rows = [text(ROOT + LOAD + 0xB16C + 0x34 + 0xA0 * i + 0x65) for i in range(e.r32(ROOT + LOAD + 0xB16C + 0x12F4))]
check("the load page's list has Instrument as its fifth", rows[-1:] == ["Instrument"] and len(rows) == 5, rows)
touch(100, 22)
picture("i10-instr")
check("picked: the button says it", page() == LOAD and text(ROOT + LOAD + 0x82C + 0x65) == "Instr", (hex(page()), text(ROOT + LOAD + 0x82C + 0x65)))
touch(160, 200)
check("Load there: the browser", page() == BROWSER, hex(page()))
picture("i11-browser")
pick("Clay.ins")
check("an empty pad becomes the LXR pad", page() == WAVE and knobs(E_) == [4] + kv, (hex(page()), knobs(E_), say()))
check("... with its settings and modulation", dict(sets(store(E_))) == lx_s and mods(store(E_)) == [(77, 2, 0x5C, 0)] and e.r8(store(E_) + 8) == e.r8(store(PC_) + 8),
      ({hex(k): (v, dict(sets(store(E_))).get(k)) for k, v in lx_s.items() if dict(sets(store(E_))).get(k) != v}, mods(store(E_))))
picture("i12-lxr-loaded")
N1 = 4
goto(N1, 4)
touch(60, 200)
touch(100, 22)
touch(160, 200)
pick("gone.ins")
check("nothing to load: it says why ...", "missing" in say() and page() == WAVE, (hex(page()), say()))
picture("i13-missing")
ms[0] += 5000
frame(n=4)
check("... and goes back to the load page", page() == LOAD, hex(page()))

goto(E_)
touch(140, 200)                                              # the name box of an LXR pad
check("a tap on an LXR pad's name opens the instruments, not the samples", page() == BROWSER and asked[-1:] == ["\\INSTRUMENTS"], (hex(page()), asked[-1:]))
pick("KICK 1.ins")
check("a sample instrument on an LXR pad: the LXR sound is gone, the sample is there", e.r8(LXRV + E_) == 0 and dict(sets(store(E_))) == want_s
      and cstr(store(E_) + 0x18) == "\\KIT\\KICK 1.wav", (e.r8(LXRV + E_), cstr(store(E_) + 0x18), say()))
goto(PA)
load("Clay.ins")
check("an LXR instrument on a sample pad: no sample left", knobs(PA) == [4] + kv and cstr(store(PA) + 0x18) == "", (knobs(PA), cstr(store(PA) + 0x18), say()))

# ---- 5. the kits' slots ----
goto(PADQ)
fill()
goto(PADQ)
check("a sample kit: its menu is closed, no slot files yet", page() == WAVE and HID(MB(1)) == 1 and HID(SB(0)) == 1)
touch(*DOTS)
picture("i14-kit-menu")
check("its menu has the second row", [HID(MB(k)) for k in range(5)] == [0] * 5 and HID(SB(0)) == HID(SB(1)) == 0)
touch(*SL[2])
for n, v in (("level", -2500), ("pitch", 700), ("cut", -100), ("res", 222), ("a1", 11), ("r2", 899), ("choke", 3)):
    slot(2, n, v)
s2 = bytes(uc.mem_read(RACK + SLOTS + SLOT_SZ * 2, 30))
touch(*SSAVE)
check("Save slot: the sample's name", page() == KEYBOARD and text(KB + 0x31) == "S2 HIT", (hex(page()), text(KB + 0x31)))
touch(*ENTER)
settle(60)
sl = card.get(DI + "S2 HIT.ins", b"").decode().split("\n")
check("a slot's file", sl[:4] == ["BBINS 1", "type 3", "file \\KIT\\S2 HIT.wav", "set gaindb -2500"] and "choke 3" in sl, sl)
p0 = paths()
touch(*SL[5])
load("S2 HIT.ins", SLOAD)
settle(400)
check("Load slot: sample and settings, the other slots stay", paths() == p0[:5] + [p0[2]] + p0[6:] and slot(5, "level") == -2500 and slot(5, "pitch") == 700
      and slot(5, "r2") == 899 and slot(5, "choke") == 3 and "loaded" in say(), (paths(), slot(5, "level"), say()))
check("... FILTER and RES are the whole kit's: they stay", slot(5, "cut") == 0, slot(5, "cut"))
p1 = paths()
load("Clay.ins", SLOAD)
check("an LXR sound does not fit a sample slot", paths() == p1 and "Not a sample" in say(), say())
load("KICK 1.ins", SLOAD)
settle(400)
check("a pad's file goes into a slot", paths()[5] == "\\KIT\\KICK 1.wav", (paths(), say()))
length["\\KIT\\KICK 1.wav"] = 30
load("KICK 1.ins", SLOAD)
settle(400)
check("over 10 s: refused, as from the browser", paths()[5] is None and "Over 10 s" in say(), (paths()[5], say()))
del length["\\KIT\\KICK 1.wav"]
touch(*DOTS)
touch(*SSAVE)
check("an empty slot is not saved", "empty" in say() and page() == WAVE, say())
goto(PB)
load("S2 HIT.ins")
check("a slot's file goes on a pad", getv(store(PB), 4) == -2500 and getv(store(PB), 0x5C) == 700 and getv(store(PB), 0xC8) == -100 and cstr(store(PB) + 0x18) == "\\KIT\\S2 HIT.wav",
      (getv(store(PB), 4), cstr(store(PB) + 0x18), say()))

Q7 = 7
goto(Q7, 4)
touch(60, 200)
touch(100, 57)
touch(180, 200)
check("a Synth Kit", sk()["pad"] == Q7 and page() == WAVE, sk())
touch(*DOTS)
touch(*SL[3])
sk(3, "k4", 321)
sk(3, "level", -1234)
sk(3, "cut", 55)
sk(3, "choke", 2)
touch(*SSAVE)
check("Save slot offers the model", text(KB + 0x31) == "Snare", text(KB + 0x31))
uc.mem_write(KB + 0x31, b"Sn\0")
touch(*ENTER)
settle(60)
want3 = bytes(uc.mem_read(SK + 8 + SKS * 3, SKS))
touch(*SL[7])
load("Sn.ins", SLOAD)
check("Load slot: the same sound in slot 8, slot 4 as it was", bytes(uc.mem_read(SK + 8 + SKS * 7, SKS - 2)) == want3[:SKS - 2] == bytes(uc.mem_read(SK + 8 + SKS * 3, SKS - 2)), (models(), say()))
m0 = models()
load("KICK 1.ins", SLOAD)
check("a sample does not fit a Synth Kit slot", models() == m0 and "Not an LXR" in say(), say())
picture("i15-synkit")
load("Clay.ins", SLOAD)
check("an LXR pad's file goes into a slot", models()[7] == 4 and [sk(7, "k%d" % i) for i in range(21)] == kv, (models(), say()))
goto(N1)
goto(0, 6)
load("Sn.ins")
check("a Synth Kit slot's file goes on a pad", e.r8(LXRV) == 4 and knobs(0)[5] == 321 and getv(store(0), 4) == -1234, (knobs(0), getv(store(0), 4), say()))

# ---- 6. a multisample ----
X, Y = 8, 9
for q in (X, Y):
    e.call(0x08094A1C, store(q), MSG) if uc.mem_write(MSG, b"\x4c") is None else None
pref(X)
uc.mem_write(sp0 + 0x40, b"Piano\0")
e.call(0x080A0AC8, APP, sp0 + 0x40, sp0, 1, count=400_000_000)
for i in range(12):
    p = f"\\PIANO\\N{i}.wav"
    card[p] = b"RIFF"
    pref(X)
    uc.mem_write(sp0 + 0x40, p.encode() + b"\0")
    e.call(0x0809B3D8, APP, sp0 + 0x40, sp0, i, count=400_000_000)
row_of = lambda n: APP + 0x3078 + n * 0x28


def rows(q):
    out = []
    for n in range(576):
        a = row_of(n)
        if cstr(a + 0x10) and (getv(a, 0xE8), getv(a, 0xE9)) == (q >> 2, q & 3):
            out.append((cstr(a + 0x10), sorted((k, v) for k, v in sets(a) if k not in (0xE8, 0xE9))))
    return sorted(out)


mine = rows(X)
for n in range(576):
    if cstr(row_of(n) + 0x10) == "\\PIANO\\N3.wav":
        setv(row_of(n), 0xD0, 77)
mine = rows(X)
setv(store(X), 4, -700)
goto(X)
check("(a multisample of 12 files)", len(mine) == 12 and getv(store(X), 0xEA) == 1, (len(mine), getv(store(X), 0xEA)))
save("Piano")
mf = card.get(DI + "Piano.ins", b"").decode()
check("a multisample: every file with its own settings", mf.count("\nasset ") == 12 and "assetrow" not in mf, (mf.count("\nasset "), say()))
print("    %d bytes" % len(mf), mf[mf.index("asset "):][:230].split("\n"))
goto(PB)
others = rows(PADQ)
load("Piano.ins")
check("Load: the same files and settings on the other pad", rows(PB) == mine, (len(rows(PB)), say(), rows(PB)[:1], mine[:1]))
check("... and only there; its own level too", rows(X) == mine and rows(PADQ) == others and getv(store(PB), 4) == -700 and getv(store(PB), 0xEA) == 1)
card[DI + "nomulti.ins"] = mf[:mf.index("asset ")].encode()
load("nomulti.ins")
check("a multisample's file without its files: refused", rows(PB) == mine and "Nothing in" in say(), say())
save("Piano 2")
check("saved from there: the same file", sorted(card.get(DI + "Piano 2.ins", b"").split(b"\n")) == sorted(mf.encode().split(b"\n")), say())
check("its magic word is cleared at boot (SDRAM keeps the last session's)", all(" %s" % n in open(os.path.join(HERE, "src/master.c"), encoding="utf-8").read().split("uint32_t clear[] = {")[1].split("}")[0]
      for n in ("IN_OFFSET", "GOAT_KEEP_OFFSET")))
check("no memory was taken from stock's pool on the way", u32(0x2400008C) - POOL < 0x2000, u32(0x2400008C) - POOL)
print(f"{fails} failed" if fails else "all passed")
sys.exit(1 if fails else 0)
