#!/usr/bin/env python3
"""The drum rack's "..." menu and its kit files (rack.c), by touches on the real screens: Save (stock's keyboard), Load (stock's
browser, *.kit), Copy, Clear. The card is a dict here; the file functions' own code is stock's and not run.
    python3 test_rackkit.py [folder for the pictures]"""
import os
import struct
import sys

SRC = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "test_rackflow.py")).read()
exec(compile(SRC[:SRC.index('touch(120, 80)\ncheck("one press')], "test_rackflow.py (setup)", "exec"))

CELL, PADQ = 0x12, 6


def text(a):
    return bytes(uc.mem_read(a, 256)).split(b"\0")[0].decode("latin1")


card, fils, folders, broken = {}, {}, set(), [False]


def _open():
    p, mode = text(e.arg(1)), e.arg(2)
    if broken[0] or (not mode & 8 and p not in card) or (mode & 8 and p.rsplit("\\", 1)[0] not in folders):
        return e.ret(4)
    if mode & 8:
        card[p] = b""
    fils[e.arg(0)] = [p, 0, mode]
    e.ret(0)


def _read():
    f = fils[e.arg(0)]
    d = card[f[0]][f[1]:f[1] + e.arg(2)]
    uc.mem_write(e.arg(1), d)
    e.w32(e.arg(3), len(d))
    f[1] += len(d)
    e.ret(0)


def _write():
    f, d = fils[e.arg(0)], bytes(uc.mem_read(e.arg(1), e.arg(2)))
    assert f[2] & 2, "written to a file opened for reading"
    card[f[0]] = card[f[0]][:f[1]] + d + card[f[0]][f[1] + len(d):]
    f[1] += len(d)
    e.w32(e.arg(3), len(d))
    e.ret(0)


def _seek():
    fils[e.arg(0)][1] = e.arg(2) | e.arg(3) << 32
    e.ret(0)


e.stub(0x08086534, _open)
e.stub(0x08086866, _read)
e.stub(0x08086A06, _write)
e.stub(0x08086D96, _seek)
e.stub(0x08086D76, lambda: (fils.pop(e.arg(0)), e.ret(0)))


def _mkdir():
    p = text(e.arg(0))
    e.ret(8 if p in folders else 0)
    folders.add(p)


e.stub(0x08087558, _mkdir)

GUARD = uc.mem_read(RACK + 0xF70, 0x90)
STEP = frames


def frames(n=1, disk=1):                                     # + the disk task's look at a kit request, once a frame
    for _ in range(n):
        STEP(1, disk)
        e.call("rack_disk_b2", MEM, count=5_000_000)


MENU = BTN + 10 * 0xA0 + 16                                   # struct rack_state.menu
WAVE, BROWSER, KEYBOARD = 0xF4D0, 0x13CB8, 0x19DE8
BR, KB, WV = ROOT + BROWSER, ROOT + KEYBOARD, ROOT + WAVE
SL = [((40, 120, 200, 280)[i % 4], (80, 30)[i // 4]) for i in range(8)]
DOTS, SAVE, LOADK, COPY, CLEAR = (248, 200), (40, 165), (120, 165), (200, 165), (280, 165)
ENTER = (290, 200)
files[:] = [f"S{i} HIT.wav" for i in range(8)]
card.update({"\\KIT\\" + f: b"RIFF" for f in files})


def fill(l=None):
    files[:] = l or [f"S{i} HIT.wav" for i in range(8)]
    load_all("\\KIT", 1)
    settle(600)


def paths():
    return [opened.get(s) for s in sids()]


def settle(n=40):                                            # the rack's and the disk's turns, until nothing is left to do
    for _ in range(n):
        frames(1)
        if not e.r8(RACK + MENU + 5 * 0xA0 + 2) and not st("job"):              # .kit
            break
    else:
        check("the kit's work ends", n <= 20, n)
    frame(n=3)


fill()
full, was = names(), paths()
check("eight samples in", len(set(was)) == 8 and None not in was, was)
check("a rack shows no entries before '...' is touched", page() == WAVE)
TITLE = lambda a=0x1BA8: struct.unpack("<4i", uc.mem_read(WV + a + 4, 16))   # the name box, + 0x34 its text
check("the name box ends where '...' starts, its text too", TITLE() == (87, 182, 137, 38) and TITLE(0x1BDC)[0] + TITLE(0x1BDC)[2] <= 225
      and not e.r8(WV + 0x1BA8 + 0x30), (TITLE(), TITLE(0x1BDC)))
picture("m1-closed")
touch(*DOTS)
picture("m2-open")
notes.clear()
touch(*SL[5])
check("the slots work while the menu is open", st("sel") == 5 and [n[2] for n in notes if n[0] == "on"] == [45], (st("sel"), notes))

# ---- Save ----
for i in range(8):
    slot(i, "level", -1000 * i)
    slot(i, "pitch", 500 * i - 2000)
    slot(i, "a1", 10 * i)
    slot(i, "r2", 900 - i)
    slot(i, "choke", i % 5)
    slot(i, "cut", -300)
    slot(i, "res", 650)
want = [bytes(uc.mem_read(RACK + SLOTS + SLOT_SZ * i, 30)) for i in range(8)]
touch(*SAVE)
check("Save opens stock's keyboard with a name on it", page() == KEYBOARD and text(KB + 0x31) == "KIT 1", (hex(page()), text(KB + 0x31)))
picture("m3-name")
uc.mem_write(KB + 0x31, b"Dub Kit\0")
touch(*ENTER)
settle()
K = "\\KITS\\Dub Kit.kit"
check("Enter: back on the slots, the kit is on the card", page() == WAVE and K in card, (hex(page()), list(card)[-2:]))
picture("m4-saved")
lines = card.get(K, b"").decode().split("\n")
check("its first line says what it is", lines[0] == "BBKIT 1 sample", lines[:1])
check("one line a slot, each with its sample's place", len(lines) == 10 and lines[-1] == ""
      and [l.split(" ", 15)[-1] for l in lines[1:9]] == was, lines)
check("a slot's settings are in it", lines[4].split()[:15] == ["slot", "4", "-3000", "-500", "-300", "650", "30"] + lines[4].split()[7:13] + ["897", "3"], lines[4])
print("\n".join("    " + l for l in lines[:3]))
one = card[K]

touch(*SAVE)
check("the name is offered again", text(KB + 0x31) == "Dub Kit")
slot(0, "level", -7000)
touch(*ENTER)
settle()
check("the same name: the file is left alone, and it says so", card[K] == one and "Exists" in say(), say())
touch(*SAVE)
touch(*ENTER)
settle()
check("... saved once more: replaced", card[K] != one and b"slot 1 -7000 " in card[K] and card[K].count(b"\n") == 9, card[K][:60])
card[K] = one
touch(*SAVE)
uc.mem_write(KB + 0x31, b"A/B:C.kit\0")
touch(*ENTER)
settle()
check("signs a file name cannot have become _", "\\KITS\\A_B_C_kit.kit" in card, list(card)[-1])
del card["\\KITS\\A_B_C_kit.kit"]
n = dict(card)
touch(*SAVE)
e.call(0x0809EAEC, APP, 6, 0, 0, count=400_000_000)
settle()
check("the keyboard left without Enter: nothing saved", card == n and page() == WAVE)
broken[0] = True
touch(*SAVE)
uc.mem_write(KB + 0x31, b"Bad\0")
touch(*ENTER)
settle()
check("a card that does not write: it says so", "Not saved" in say(), say())
broken[0] = False
long = "\\KIT\\" + "x" * 230 + ".wav"
card[long] = b"RIFF"

# ---- Clear ----
touch(*SL[2])
touch(*CLEAR)
check("Clear asks first", names() == full and "again" in say(), (names(), say()))
picture("m5-clear")
touch(*CLEAR)
settle(4)
check("the second tap empties the selected slot, only that one", names() == full[:2] + ["3"] + full[3:] and slot(2, "pitch") == 0, names())
touch(*CLEAR)
check("... and an empty slot says it is empty", "empty" in say(), say())

# ---- Copy ----
touch(*SL[4])
touch(*COPY)
check("Copy asks for the slot", "copy to" in say(), say())
picture("m6-copy")
notes.clear()
touch(*SL[2])
settle()
check("the slot tapped next has the sample and the settings", paths()[2] == was[4] and paths()[4] == was[4] and sids()[2] != sids()[4]
      and uc.mem_read(RACK + SLOTS + SLOT_SZ * 2, 30) == uc.mem_read(RACK + SLOTS + SLOT_SZ * 4, 30) and st("sel") == 2, (paths(), names()))
check("... the others are as they were", [p for i, p in enumerate(paths()) if i != 2] == [p for i, p in enumerate(was) if i != 2])
touch(*COPY)
touch(*COPY)
before = paths()
touch(*SL[6])
check("Copy twice calls it off", paths() == before and st("sel") == 6)

# ---- Load ----
uc.mem_write(BR + 0xACA, b"\\MY SAMPLES\0")
asked.clear()


def kits(l):
    if e.r8(RACK + MENU + 0x30 + 0xA0 * 2):                  # the entries are hidden
        touch(*DOTS)
    touch(*LOADK)
    files[:] = l
    e.w32(0x2401F7F4, len(l))
    uc.mem_write(MSG, struct.pack("<HHIHHIiI", 0x69, 0, TAG, 0, 0, 0, 0, 0))
    e.call(0x080B2E28, BR, MSG, count=400_000_000)
    frame(n=3)


played = []
uc.hook_add(UC_HOOK_CODE, lambda *a: played.append(text(e.arg(2))), None, 0x0804C310, 0x0804C310)
for i in range(8):
    slot(i, "level", 0)
    slot(i, "choke", 0)
touch(*SL[7])
kits(["Dub Kit.kit"])
check("Load opens the browser in \\KITS, for *.kit", page() == BROWSER and asked[-1:] == ["\\KITS"] and text(APP + 0xE990) == "*.kit",
      (hex(page()), asked, text(APP + 0xE990)))
played.clear()
frame(n=90)
check("a kit under the cursor is not played as a sample", played == [], played)
picture("m7-browser")
touch(*ENTER)
settle(620)
check("the kit is in: samples, names", page() == WAVE and paths() == was and names() == full, (hex(page()), paths(), say()))
check("... and settings", [bytes(uc.mem_read(RACK + SLOTS + SLOT_SZ * i, 30)) for i in range(8)] == want)
check("it says so", "Kit loaded" in say(), say())
picture("m8-loaded")
check("the browser is back in the folder of samples", text(BR + 0xACA) == "\\MY SAMPLES", text(BR + 0xACA))

del card[was[1]]
length[was[5]] = 30
kits(["Dub Kit.kit"])
touch(*ENTER)
settle(700)
check("a sample that is gone, and one over 10 s: their slots stay empty, the rest is right",
      [p for i, p in enumerate(paths()) if i not in (1, 5)] == [p for i, p in enumerate(was) if i not in (1, 5)]
      and paths()[1] is None and paths()[5] is None and say().startswith("2 "), (paths(), say()))
card[was[1]] = b"RIFF"
del length[was[5]]

keep = paths()
for bad in (b"BBKIT 1 lxr\nkick 1 2 3\n", b"", b"\xff" * 3000, b"BBKIT 1 samplex\n"):
    card["\\KITS\\X.kit"] = bad
    kits(["X.kit"])
    touch(*ENTER)
    settle(20)
    check("not a sample kit: refused, the rack stays", paths() == keep and "Not a sample kit" in say(), (bad[:12], say()))
kits([])
e.call(0x0809EAEC, APP, 6, 0, 0, count=400_000_000)
settle(10)
check("the browser left without a kit: the rack and the samples' folder stay", paths() == keep and text(BR + 0xACA) == "\\MY SAMPLES")

# ---- a kit as someone writes it on a computer: CR LF, no last newline, long paths, a line of a later version ----
card["\\KITS\\PC.kit"] = ("BBKIT 1 sample\r\nnote hello\r\nslot 2 -500 0 0 500 0 0 1000 200 0 0 1000 200 1 " + long + "\r\n"
                          "slot 8 99999999 0 0 500 0 0 1000 200 0 0 1000 200 9 \\KIT\\S3 HIT.wav").encode()
kits(["PC.kit"])
touch(*ENTER)
settle(620)
check("read all the same, numbers held to their range", paths() == [None, long] + [None] * 5 + ["\\KIT\\S3 HIT.wav"]
      and slot(7, "level") == 12000 and slot(7, "choke") == 4 and slot(1, "level") == -500, (paths(), say()))
fill()
for i in range(8):
    card["\\D" + "y" * 200 + f"\\{i}.wav"] = b"RIFF"
deep = ["\\D" + "y" * 200 + f"\\{i}.wav" for i in range(8)]
card["\\KITS\\Deep.kit"] = ("BBKIT 1 sample\n" + "".join(f"slot {i + 1} 0 0 0 500 0 0 1000 200 0 0 1000 200 0 {p}\n" for i, p in enumerate(deep))).encode()
kits(["Deep.kit"])
touch(*ENTER)
settle(620)
check("eight long paths load", paths() == deep, say())
touch(*SAVE)
uc.mem_write(KB + 0x31, b"Deep 2\0")
touch(*ENTER)
settle(20)
check("... and save, more than one buffer", card.get("\\KITS\\Deep 2.kit") == card["\\KITS\\Deep.kit"], (card.get("\\KITS\\Deep 2.kit") or b"")[-300:])

# ---- a file of the project's own folder is kept as ".\\name": the kit needs the whole path ----
row = next(n for n in range(576) if e.r32(APP + 0x3078 + n * 0x28 + 0x20) == sids()[0])
for obj, s in ((APP + 0x3078 + row * 0x28 + 0x10, b".\\REC 1.wav\0"), (0x2401F508 + 0x394, b"MY SONG\0")):
    e.call(0x080460BA, obj)
    uc.mem_write(uc.reg_read(UC_ARM_REG_R0), s)
touch(*SAVE)
uc.mem_write(KB + 0x31, b"Own\0")
touch(*ENTER)
settle(20)
first = card.get("\\KITS\\Own.kit", b"").decode().split("\n")[1:2]
check("a sample recorded in the project: its whole path is saved", first and first[0].endswith("Presets\\MY SONG\\REC 1.wav"), first)

# ---- no card: the disk task does not look ----
real = frames
frames = STEP
touch(*SAVE)
touch(*ENTER)
settle(20)
check("no card yet: it waits", say() != "No card", say())
ms[0] += 9000
frame(n=3)
check("... and says so after 8 s", say() == "No card", say())
frames = real
settle(5)

# ---- the menu leaves with the rack ----
touch(*DOTS)
shut = seen()
uc.mem_write(RACK + 4, b"\xff")
frame(n=4)
hid = [e.r8(RACK + MENU + 0xA0 * k + 0x30) for k in range(5)]
check("a pad that is not the rack: its menu is closed, only the '...' of a single pad is left (LXR 1j)", hid == [0, 1, 1, 1, 1] and TITLE()[2] == 137, (hid, TITLE()))
uc.mem_write(e.r32(APP + 0x1840 + 0xF0 + 0x60 + 0x18) & 0xFFFFFFFF, b"\0")
frame(n=4)
hid = [e.r8(RACK + MENU + 0xA0 * k + 0x30) for k in range(5)]
check("an empty pad: no menu left, the name box is wide again", hid == [1] * 5 and TITLE()[2] == 185, (hid, TITLE()))
check("the rack's memory: nothing after it was written", uc.mem_read(RACK + 0xF70, 0x90) == GUARD)
print(f"{fails} failed" if fails else "all passed")
sys.exit(1 if fails else 0)
