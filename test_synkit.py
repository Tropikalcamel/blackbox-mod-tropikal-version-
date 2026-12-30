#!/usr/bin/env python3
"""The Synth Kit (synkit.c, rack.c; LXR 1g) by touches on the real screens: made on an empty pad's load page, eight slots, long tap
for the list of drum types, < > and play, the slot's own knobs, Choke, "..." menu with its kit files, Keys, project file, and next to
the sample rack. Then its sound: the image's own note and render functions, block by block.
Stand-ins: as in test_rackkit.py. Not covered: CPU time, the SD card, how it sounds to an ear.
    python3 test_synkit.py [folder for the pictures]"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
_kit = open(os.path.join(HERE, "test_rackkit.py")).read()
exec(compile(_kit[_kit.index("SRC = open"):_kit.index("def fill(l=None)")], "test_rackkit.py (setup)", "exec"))
_kits = _kit[_kit.index("def kits(l):"):_kit.index("played = []")]
exec(compile(_kits, "test_rackkit.py (kits)", "exec"))
_set = _kit[_kit.index("def settle("):_kit.index("fill()\nfull")]
exec(compile(_set, "test_rackkit.py (settle)", "exec"))
TYPES = ROOT + WAVE + 0x23FC                                 # the page's list, stock's Mode list
SK, SKS = RACK + 0x1000, 76
WHITE = [36, 38, 40, 41, 43, 45, 47, 48]
P = dict(level=0, pitch=4, cut=8, res=10, a1=12, d1=14, s1=16, r1=18, a2=20, choke=28)


def sk(i=None, name=None, value=None):
    if i is None:
        return dict(pad=e.r8(SK + 4), sel=e.r8(SK + 5), types=e.r8(SK + 7))
    a = SK + 8 + SKS * i
    if name == "model":
        return e.r8(a)
    if name[0] == "k":
        a, f = a + 2 + 2 * int(name[1:]), "<h"
    else:
        a, f = a + 44 + P[name], "<i" if name in ("level", "pitch") else "<h"
    if value is not None:
        uc.mem_write(a, struct.pack(f, value))
    return struct.unpack(f, uc.mem_read(a, struct.calcsize(f)))[0]


def models():
    return [sk(i, "model") for i in range(8)]


def labels():
    return [text(RACK + BTN + 0xA0 * i + 0x65) for i in range(8)]


def on():
    return [n[2] for n in notes if n[0] == "on"]


# ---- made on the load page, next to the sample rack on pad 7 ----
SKG = bytes(uc.mem_read(SK + 0x2D8, 0x128))
LXRV = MEM + 0x56800 + 0x37700 + 0x90
SCELL, SQ = 0x13, 7                                          # pad 8
gone = []
e.stub(0x0804C408, lambda: gone.append(text(e.arg(1))))      # leaving an empty pad's load page: the disk task deletes its recording
uc.mem_write(APP + 0x14, struct.pack("<H", SCELL))
e.call(0x0809EAEC, APP, 4, 0, 0, count=400_000_000)
frame(n=2)
check("an empty pad opens the load page", page() == LOAD and sk()["pad"] == NONE, (hex(page()), sk()))
touch(60, 200)
picture("s1-choice")
touch(100, 57)
picture("s2-picked")
check("Synth Kit picked: still the load page, nothing made yet", page() == LOAD and sk()["pad"] == NONE, (hex(page()), sk()))
touch(180, 200)
picture("s3-slots")
check("Load: the pad is the Synth Kit, on the slots' page; the sample rack stays on pad 7", page() == WAVE and sk()["pad"] == SQ
      and st("pad") == 6, (hex(page()), sk(), st("pad")))
check("the six types in slots 1 to 6", models() == [1, 2, 3, 4, 5, 6, 0, 0], models())
check("... and their names on the buttons", labels() == ["1 DRM1", "2 DRM2", "3 DRM3", "4 SNAR", "5 CYMB", "6 HHAT", "7", "8"], labels())
check("they can be SEEN, slot 1 lit", slot_colours() == [5] + [1] * 7, slot_colours())
frame(n=40)
check("... and still two seconds later", slot_colours() == [5] + [1] * 7 and sk()["pad"] == SQ, (slot_colours(), sk()))

# ---- the pad picker (the grid icon): pads 1 to 8 are where the slots are (LXR 1h drew the slots over them, and they took the taps) ----
def hidden_slots():
    return [e.r8(RACK + BTN + 0xA0 * i + 0x30) for i in range(8)]


PICKER = ROOT + WAVE + 0x3B20 + 0x30
touch(20, 200)
picture("s3b-picker")
px = seen()
check("the grid icon opens the pad picker, the slots make room", e.r8(PICKER) == 0 and hidden_slots() == [1] * 8, (e.r8(PICKER), hidden_slots()))
check("... and nothing of them is drawn right of it", len({px[(H - y) * W + x] for y in range(4, 108) for x in range(168, 316)}) <= 2,
      {px[(H - y) * W + x] for y in range(4, 108) for x in range(168, 316)})
touch(20, 200)
check("the icon again: the slots are back as they were", e.r8(PICKER) == 1 and hidden_slots() == [0] * 8 and slot_colours() == [5] + [1] * 7, slot_colours())
touch(20, 200)
notes.clear()
touch(84, 96)                                                # pad 7, the sample rack
frame(n=4)
picture("s3c-pad7")
check("a tap on pad 7 goes to pad 7, no slot is played or picked", e.r16(APP + 0x14) == 0x12 and not set(on()) & set(WHITE) and sk()["sel"] == 0, (hex(e.r16(APP + 0x14)), on(), sk()))
check("the sample rack's slots are there", page() == WAVE and hidden_slots() == [0] * 8, (hex(page()), hidden_slots()))
touch(20, 200)
picture("s3d-picker7")
check("on the sample rack the slots make room too", e.r8(PICKER) == 0 and hidden_slots() == [1] * 8, hidden_slots())
touch(118, 96)                                               # pad 8, the Synth Kit
frame(n=4)
check("back on the Synth Kit", e.r16(APP + 0x14) == SCELL and page() == WAVE and hidden_slots() == [0] * 8 and labels()[0] == "1 DRM1", (hex(e.r16(APP + 0x14)), labels()))

touch(20, 200)
touch(118, 60)                                               # pad 4, empty: still the load page, as stock
frame(n=4)
check("an empty pad picked there still opens its load page", e.r16(APP + 0x14) == 0x03 and page() != WAVE, (hex(e.r16(APP + 0x14)), hex(page())))
touch(20, 200)
touch(118, 96)
frame(n=4)
check("and from the load page back to the Synth Kit", e.r16(APP + 0x14) == SCELL and page() == WAVE and labels()[0] == "1 DRM1", (hex(e.r16(APP + 0x14)), hex(page()), labels()))

# ---- tap, long tap, the list of types ----
notes.clear()
for xy in SL:
    touch(*xy)
check("a tap plays the slot, and only that", on() == WHITE and [n[1] for n in notes if n[0] == "on"] == [0x103] * 8
      and page() == WAVE and not sk()["types"] and models() == [1, 2, 3, 4, 5, 6, 0, 0], (notes, sk()))
touch(*SL[6])
touch(*SL[6])
check("a double tap does nothing more", page() == WAVE and not sk()["types"] and sk()["sel"] == 6, sk())
hold(*SL[6])
check("a hold over 500 ms opens the list of the six types", page() == WAVE and sk()["types"] == 1 and e.r8(TYPES + 0x30) == 0, sk())
got = [text(TYPES + 0x34 + 0xA0 * i + 0x65) for i in range(e.r32(TYPES + 0x12F4))]
print("    list:", got)
picture("s4-types")
check("... with the slot's own type lit", [e.r8(TYPES + 0x34 + 0xA0 * i + 0x96) for i in range(6)] == [0] * 6, "an empty slot: none")
notes.clear()
touch(246, 115)
check("a pick: the slot is that type, the list is gone, the pad is still the Synth Kit", models() == [1, 2, 3, 4, 5, 6, 6, 0] and not sk()["types"]
      and e.r8(TYPES + 0x30) == 1 and labels()[6] == "7 HHAT" and sk()["pad"] == SQ and page() == WAVE and on() == [], (models(), sk(), labels(), notes))
picture("s5-type")
hold(*SL[1])
check("on a full slot its type is lit", [e.r8(TYPES + 0x34 + 0xA0 * i + 0x96) for i in range(6)] == [0, 1, 0, 0, 0, 0])
frame(n=60)
check("the list stays until something is touched", sk()["types"] == 1 and e.r8(TYPES + 0x30) == 0)
sk(1, "k4", 321)
touch(102, 26)
check("another type for a full slot: its knobs stay", models()[1] == 4 and sk(1, "k4") == 321, (models(), sk(1, "k4")))
hold(*SL[1])
touch(62, 200)
check("the header closes the list again, the slot is as it was", not sk()["types"] and e.r8(TYPES + 0x30) == 1 and models()[1] == 4, sk())

# ---- the pad's own page: name, < >, play, the slot's knobs ----
PV = ROOT + 0x732D8


def screen(n, wait=6):
    e.call(0x0809EAEC, APP, n, 0, 0, count=400_000_000)
    frame(n=wait)


def on_pad():
    """the header with the name and the play button is up, not the blank one of a pad without a sample"""
    return page() == 0x732D8 and e.r8(PV + 0x34 + 0x30) == 0 and e.r8(PV + 0x3AC + 0x30) == 1, text(PV + 0xAD0 + 0x65)


touch(*SL[0])
screen(24)
picture("s6-main")
check("Main: the slot's name between < and >, and the play button", on_pad() == (True, "1 DRM1"), on_pad())
notes.clear()
touch(212, 200)
check("> goes to slot 2 and plays it", sk()["sel"] == 1 and on() == [38] and on_pad()[1] == "2 SNAR", (sk(), notes, on_pad()))
touch(100, 200)
touch(100, 200)
check("< goes back, and round to slot 8", sk()["sel"] == 7 and on() == [38, 36, 48] and on_pad()[1] == "8", (sk(), notes))
touch(212, 200)
notes.clear()
touch(300, 200)
check("play plays the selected slot", on() == [36] and sk()["sel"] == 0, notes)
touch(290, 15)
touch(212, 200)
check("the same on the LXR tab", page() == 0x732D8 and sk()["sel"] == 1 and on() == [36, 38], (hex(page()), sk(), notes))
picture("s7-lxr")
for i, cut in ((0, -500), (3, 400)):
    uc.mem_write(SK + 5, bytes([i]))
    app_set(SCELL, 0xC8, cut)
    app_set(SCELL, 0x11, 700 + i)
    app_set(SCELL, 0x5C, 1000 * (i + 1))
    app_set(SCELL, 0xED, i + 1)
    app_set(SCELL, 0xC7, 900 - i)
got = [(sk(i, "cut"), sk(i, "res"), sk(i, "pitch"), sk(i, "k11"), sk(i, "k20")) for i in (0, 1, 3)]
check("FILTER, RES, PITCH and the LXR knobs are the selected slot's own", got == [(-500, 700, 1000, 1, 900), (0, 500, 0, 6, 320), (400, 703, 4000, 4, 897)], got)
screen(24)
picture("s7b-main4")
grid = bytes(uc.mem_read(PV + 0xA5E8, 0x40 + 8 * 0x3D0))
check("... and Main shows them", b"40.0%\0" in grid and b"70.3%\0" in grid and b"+4.00\0" in grid, [t for t in grid.split(b"\0") if b"%" in t])
check("nothing of it on the sample rack", [slot(i, "cut") for i in range(8)] == [0] * 8)

# ---- the "..." menu ----
screen(6)
touch(*DOTS)
picture("s8-menu")
want = bytes(uc.mem_read(SK + 8, SKS * 8))
touch(*SAVE)
check("Save opens stock's keyboard with a name on it", page() == KEYBOARD and text(KB + 0x31) == "KIT 1", (hex(page()), text(KB + 0x31)))
uc.mem_write(KB + 0x31, b"Synth 1\0")
touch(*ENTER)
settle()
K = "\\KITS\\Synth 1.kit"
kit = card.get(K, b"").decode()
check("the kit is on the card, marked as a synth kit", page() == WAVE and kit.startswith("BBKIT 1 synth\n") and kit.count("\nslot ") == 8, (hex(page()), kit[:80]))
print("    " + "\n    ".join(kit.split("\n")[:3]))
touch(*SL[2])
touch(*CLEAR)
check("Clear asks first", models()[2] == 3 and "again" in say(), (models(), say()))
touch(*CLEAR)
settle(4)
check("the second tap empties that slot only", models() == [1, 4, 0, 4, 5, 6, 6, 0], models())
touch(*SL[3])
touch(*COPY)
touch(*SL[7])
settle(4)
check("Copy: type, knobs and settings", uc.mem_read(SK + 8 + SKS * 7, SKS) == uc.mem_read(SK + 8 + SKS * 3, SKS) and models()[7] == 4, models())
for bad in (b"BBKIT 1 sample\nslot 1 0 0 0 500 0 0 1000 200 0 0 1000 200 0 -\n", b""):
    card["\\KITS\\X.kit"] = bad
    keep = models()
    kits(["X.kit"])
    touch(*ENTER)
    settle(20)
    check("not a synth kit: refused, the slots stay", models() == keep and "Not a synth kit" in say(), (models(), say()))
kits(["Synth 1.kit"])
touch(*ENTER)
settle(40)
check("Load: the slots as they were saved, slot 8 empty again", page() == WAVE and bytes(uc.mem_read(SK + 8, SKS * 7)) == want[:SKS * 7] and models()[7] == 0 and "loaded" in say(),
      (hex(page()), models(), say()))
card["\\KITS\\Odd.kit"] = b"BBKIT 1 synth\r\nslot 2 99999999 0 0 500 0 0 1000 200 0 0 1000 200 9 3 -7\r\nslot 9 1\r\nslot 4 0 0 0 500 0 0 1000 200 0 0 1000 200 0 12"
kits(["Odd.kit"])
touch(*ENTER)
settle(40)
check("numbers out of range are limited, a type that does not exist is left out", models()[1] == 3 and models()[0] == 0 and models()[3] == 0
      and sk(1, "level") == 12000 and sk(1, "choke") == 4 and sk(1, "k0") == 0, (models(), sk(1, "level"), sk(1, "k0")))
kits(["Synth 1.kit"])
touch(*ENTER)
settle(40)
if e.r8(RACK + MENU + 0x30 + 0xA0) == 0:
    touch(*DOTS)

# ---- Keys ----
exec(compile(SRC[SRC.index('KEYS, SLICES = '):SRC.index("keys_button()\npicture")], "test_rackflow.py (keys)", "exec"))
keys_button()
picture("s9-keys")
check("Keys shows the eight slots on the white keys", page() == KEYS and e.r32(ROOT + SLICES + 0xC70) == 8 and tiles() == WHITE, (hex(page()), tiles()))
notes.clear()
for i in range(8):
    touch((40, 120, 200, 280)[i % 4], (140, 60)[i // 4])
check("each square plays its slot", on() == WHITE and {n[1] for n in notes} == {0x103}, notes)

# ---- one per project ----
uc.mem_write(APP + 0x14, struct.pack("<H", 0x20))
screen(4)
touch(60, 200)
picture("s10-second")
EL = next(ROOT + LOAD + o for o in range(0, 0xC4C0, 4) if text(ROOT + LOAD + o + 0x34 + 0xA0 * 3 + 0x65).startswith("Synth pad"))
check("another pad's load page names the pad that has the Synth Kit", text(EL + 0x34 + 0xA0 * 3 + 0x65) == "Synth pad 8" and text(EL + 0x34 + 0xA0 * 2 + 0x65) == "Drum pad 7")
touch(100, 57)
check("... and picking it makes no second one", sk()["pad"] == SQ and e.r8(LXRV + 8) == 0 and page() == LOAD, (sk(), hex(page())))

# ---- the project file ----
_x = open("test_rack.py").read()
exec(compile(_x[_x.index("tree, open_now = "):_x.index("for i in range(8):\n    for k, name in enumerate(FIELD)")], "test_rack.py (xml)", "exec"))
sk(4, "k19", 0)
sk(7, "a1", 77)
want = bytes(uc.mem_read(SK + 8, SKS * 8))
e.call("sk_save_xml", 0x1234, MEM, count=20_000_000)
check("save: one <synkit> with its pad and a <sslot> for each full slot", len(tree) == 1 and tree[0][0] == "synkit" and tree[0][1] == {"p": SQ}
      and [c[1]["n"] for c in tree[0][2]] == [0, 1, 2, 3, 4, 5, 6] and len(tree[0][2][0][1]) == 2 + 13 + 21, tree)
session = ["session", {}, [["lxr", {}, []]] + tree]
e.call("sk_load_xml", node(["session", {}, []]), MEM, count=20_000_000)
check("load: a project without one has none", sk()["pad"] == NONE and models() == [0] * 8)
e.call("sk_load_xml", node(session), MEM, count=20_000_000)
now = bytes(uc.mem_read(SK + 8, SKS * 8))
check("load: pad, types, knobs and settings are back", sk()["pad"] == SQ and now[:SKS * 7] == want[:SKS * 7] and e.r8(LXRV + SQ) == 1, (sk(), models()))
tree[0][2][0][1].update(k0=999, level=-999999, v=9)
tree[0][2][1][1].update(k0=999, choke=99)
e.call("sk_load_xml", node(session), MEM, count=20_000_000)
check("load: values out of range are limited, a type that does not exist leaves the slot empty", models()[0] == 0 and sk(1, "k0") == 5 and sk(1, "choke") == 4,
      (models(), sk(1, "k0"), sk(1, "choke")))
uc.mem_write(LXRV + SQ, b"\0")
frame(n=2)
check("the pad cleared: no Synth Kit any more, the sample rack stays", sk()["pad"] == NONE and st("pad") == 6, (sk(), st("pad")))
check("the memory behind both kits was not written", uc.mem_read(RACK + 0xF70, 0x90) == GUARD and bytes(uc.mem_read(SK + 0x2D8, 0x128)) == SKG)
print(f"{fails} failed" if fails else "all passed")
sys.exit(1 if fails else 0)
