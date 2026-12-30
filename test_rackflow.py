"""The drum rack as it is used (2026-12-29): empty pad, 1x > Drum, Load, the eight slots, long tap, browser, Load, sample in the slot.
Runs the built image: the GUI's own root object, its message queue, real touches and its two layers (a fixed one below, a moving one
above that covers it), so a page that opens somewhere else, or a button hidden under the waveform, fails here.
Then a single file over a full rack, and the rack on Keys. LXR 1b on the unit: the slots were there, but the waveform's background lay over them. test_rack.py drew both layers as one.
Stand-ins: as in test_rack.py, plus the recorder, the count of free samples and the browser's folder.
Not covered: the SD card and its timing, the engine, sound.

    python3 test_rackflow.py [folder for pictures]
"""
import os
import struct
import sys

PICS = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else None
os.chdir(os.path.dirname(os.path.abspath(__file__)))
_src = open("test_rack.py", encoding="utf-8").read()
_end = _src.index("# ---- 1. the pad ----")
exec(compile(_src[:_end].replace('if __name__ != "__main__":\n    raise SystemExit\n', ""), "test_rack.py", "exec"))

W, H = 320, 240
ROOT, STAGE = 0x70010000, 0x70010000 + 0x280
CV, CTX, FIXED, MOVING = 0x70000000, 0x70000100, 0x70200000, 0x70220000
EV, SCRATCH_PAD = 0x24068000, APP + 0x8DA8
uc.mem_map(0x70000000, 0x300000)
uc.mem_write(CV, struct.pack("<IHHBB", FIXED, W, H, 5, 1) + bytes(6))
uc.mem_write(CTX, bytes(4) + struct.pack("<I", CV))
for a in (0x080AED14, 0x080B5758):                            # the real way up to the parent and into the queue
    e.stubs.pop(a, None)


def _fill():                                                 # the DMA2D's filled rectangle
    c, r, cv = e.arg(1) & 0xFF, e.arg(2), e.arg(3)
    w, h, x, y = struct.unpack("<4H", uc.mem_read(r + 4, 8))
    buf, cw, ch = struct.unpack("<IHH", uc.mem_read(cv, 8))
    top, x0, x1 = ch - y - h, max(x, 0), min(x + w, cw)
    for row in range(max(top, 0), min(top + h, ch)):
        if x1 > x0:
            uc.mem_write(buf + row * cw + x0, bytes([c]) * (x1 - x0))


e.stub(0x08041C68, _fill)
e.stub(0x08073B78, lambda: e.ret(0))
e.stub(0x0804C40C)                                           # the recorder
e.stub(0x0804CA8C, lambda: e.ret(500))                       # free samples
e.stub(0x0807B354)                                           # a button light (GPIO)
e.call(0x08090298, SCRATCH_PAD, count=200_000_000)           # the app's spare pad: a pad's settings go through it on 1x / Multi
e.w32(MSG, 3)
e.call(0x08094A1C, SCRATCH_PAD, MSG, count=50_000_000)
e.call(0x0804604A, SCRATCH_PAD + 0x18)
e.call(0x0808BE4C, ROOT, count=2_000_000_000)                # the GUI's root object with all its pages
e.call(0x0808B464, ROOT, count=2_000_000_000)


def page():
    return e.r32(STAGE + 0x34) - ROOT


def frame(at=None, n=1):
    """n turns of the GUI task: touch, messages, tick, and each layer only if it asks for it"""
    for _ in range(n):
        uc.mem_write(EV, bytes(0x40))
        if at:
            uc.mem_write(EV, struct.pack("<hhhhB", 1, 0, at[0], at[1], 7))
        e.call(0x0808B654, ROOT, EV, count=2_000_000_000)
        uc.mem_write(FLAGS, bytes(4))
        e.call(0x080AB57E, STAGE, FLAGS, count=400_000_000)
        want = bytes(uc.mem_read(FLAGS, 2))
        for on, buf, layers in ((want[0], FIXED, b"\1\0"), (want[1], MOVING, b"\0\1")):
            if on:
                uc.mem_write(buf, bytes(W * H))
                uc.mem_write(CV, struct.pack("<I", buf))
                uc.mem_write(CTX, layers)
                e.call(0x080AB5B8, STAGE, CTX, count=400_000_000)
        frames(1)


def touch(x, y):
    frame((x, y), 3)
    frame(n=4)


def hold(x, y, t=600):
    """a long tap: the finger rests t ms, frame by frame, as the panel reports it"""
    frame((x, y), t // 16 + 1)
    frame(n=4)


def seen():
    """what the eye gets: the moving layer, and the fixed one where it is colour 0 (the only see-through one)"""
    low, top = bytes(uc.mem_read(FIXED, W * H)), bytes(uc.mem_read(MOVING, W * H))
    return bytes(t or l for l, t in zip(low, top))


def picture(name):
    if not PICS:
        return
    import re
    from PIL import Image
    pal = next([int(x, 16) for x in re.findall(r"0x([0-9a-f]{8})u", b)]
               for n, b in re.findall(r"/\* (\w[\w ]*) \*/\s*\{([^}]*)\}", open("src/theme_palettes.inc").read()) if n == "Blue LCD")
    pal[0] = pal[2]
    im = Image.new("RGB", (W, H))
    im.putdata([tuple(struct.pack(">I", pal[c] if c < len(pal) else 0xFFFF00FF)[1:]) for c in seen()])
    im.resize((2 * W, 2 * H), Image.NEAREST).save(os.path.join(PICS, name + ".png"))


def slot_colours():
    """the colour just inside each slot button's top left corner"""
    px = seen()
    return [px[(H - (56 - i // 4 * 54) - 46) * W + (4, 84, 166, 246)[i % 4]] for i in range(8)]


LOAD, WAVE, BROWSER = 0x3010, 0xF4D0, 0x13CB8
uc.mem_write(APP + 0x14, struct.pack("<H", 0x12))            # pad 7
e.call(0x0809EAEC, APP, 4, 0, 0, count=400_000_000)
frame(n=2)
check("an empty pad opens the load page", page() == LOAD, hex(page()))
touch(60, 200)
picture("1-choice")
touch(100, 75)
picture("2-drum")
check("Drum picked: still the load page, no rack yet", page() == LOAD and st("pad") == NONE, (hex(page()), st("pad")))
touch(160, 200)
picture("3-slots")
check("Load: the pad is the rack and the slots' page is open", page() == WAVE and st("pad") == 6, (hex(page()), st("pad")))
check("the eight slots can be SEEN, slot 1 lit", slot_colours() == [5] + [1] * 7, slot_colours())
frame(n=130)
check("... and still two seconds later", slot_colours() == [5] + [1] * 7 and st("pad") == 6, (slot_colours(), st("pad")))

touch(120, 80)
check("one press selects slot 2 and stays", page() == WAVE and st("sel") == 1 and slot_colours()[:2] == [1, 5], (hex(page()), slot_colours()))
touch(120, 80)
check("a second quick press does NOT open the browser (LXR 1f: long tap, not double tap)", page() == WAVE and st("sel") == 1, (hex(page()), st("sel")))
hold(120, 80, 300)
check("nor does a hold of about 0.35 s", page() == WAVE, hex(page()))
hold(120, 80)
check("a hold over 500 ms opens the browser", page() == BROWSER and e.r8(APP + 0x8CA4) == 8, (hex(page()), e.r8(APP + 0x8CA4)))
BR = ROOT + BROWSER
uc.mem_write(BR + 0xACA, b"\\KIT\0")
files[:] = ["KICK.wav", "SNARE.wav"]
e.w32(0x2401F7F4, 2)
uc.mem_write(MSG, struct.pack("<HHIHHIiI", 0x69, 0, TAG, 0, 0, 0, 0, 0))     # "the folder's list has arrived"
e.call(0x080B2E28, BR, MSG, count=400_000_000)
frame(n=3)
picture("4-browser")
touch(288, 200)
frame(n=8)
picture("5-loaded")
check("Load: back on the slots, the file in slot 2", page() == WAVE and names()[1] == "2 KICK" and list(opened.values()) == ["\\KIT\\KICK.wav"],
      (hex(page()), names(), opened))
check("the slots are seen again", slot_colours() == [1, 5] + [1] * 6, slot_colours())
frame(n=130)
check("the sample stays", names()[1] == "2 KICK" and st("job") == 0, (names(), say()))

# LXR 1c on the unit: one sample loaded over a full rack emptied the other slots and was silent. The browser's own preview empties
# the pad it was opened for a moment after the cursor stops (0x080a1612 / 0x080a11d8), and leaving it reloads the pad.
def browser(slot, l):
    hold((40, 120, 200, 280)[slot % 4], (80, 30)[slot // 4])
    check(f"the browser is open for slot {slot + 1}", page() == BROWSER and st("sel") == slot, (hex(page()), st("sel")))
    uc.mem_write(BR + 0xACA, b"\\KIT\0")
    files[:] = l
    e.w32(0x2401F7F4, len(l))
    uc.mem_write(MSG, struct.pack("<HHIHHIiI", 0x69, 0, TAG, 0, 0, 0, 0, 0))
    e.call(0x080B2E28, BR, MSG, count=400_000_000)
    frame(n=3)


CELL, PADQ = 0x12, 6
emptied, auditions = [], []
uc.hook_add(UC_HOOK_CODE, lambda *a: emptied.append(e.arg(1)), None, 0x0804C3A8, 0x0804C3A8)
uc.hook_add(UC_HOOK_CODE, lambda *a: auditions.append(e.arg(1)), None, 0x0804C310, 0x0804C310)
FN = [f"S{i}.wav" for i in range(8)]
files[:] = FN
load_all("\\KIT", 1)
frame(n=60)
full = names()
check("Load All: eight slots", full == [f"{i + 1} S{i}" for i in range(8)], full)
before = sids()
browser(3, ["NEW.wav", "TOM.wav"])
emptied.clear()
auditions.clear()
frame(n=90)                                                  # the cursor rests on a file: stock previews it
check("the browser plays the file under the cursor on its own pad (0x401)", 0x401 in auditions, [hex(a) for a in auditions])
check("... and leaves the rack's samples alone", 0x102 not in emptied and 0x102 not in auditions and names() == full and sids() == before,
      ([hex(a) for a in emptied], names()))
touch(288, 200)
frame(n=130)
check("one sample loaded: in its slot, the other seven stay", names() == full[:3] + ["4 NEW"] + full[4:]
      and [s for i, s in enumerate(sids()) if i != 3] == [s for i, s in enumerate(before) if i != 3]
      and opened.get(sids()[3]) == "\\KIT\\NEW.wav" and "Drum Rack" not in opened.values(), (names(), sids(), opened))
uc.mem_write(REF, struct.pack("<IHH", REF_TAG, 0x12, 0))
e.call(0x0809A778, APP, REF)
check("the waveform shows that sample", e.r32(uc.reg_read(UC_ARM_REG_R0)) == sids()[3])
picture("6-single")
kept = names()
browser(5, ["NEW.wav", "TOM.wav"])
frame(n=90)
e.call(0x0809EAEC, APP, 6, 0, 0, count=400_000_000)          # back without a load
frame(n=8)
check("the browser left without a load: every slot stays", names() == kept and page() == WAVE, (hex(page()), names()))

heard = []
hh = uc.hook_add(UC_HOOK_CODE, lambda *a: heard.append(e.arg(2)), None, 0x0804C61C, 0x0804C61C)
at = st("sel")
touch(296, 200)
check("the play button plays the selected slot", heard == [(36, 38, 40, 41, 43, 45, 47, 48)[at]], (heard, at))
uc.hook_del(hh)

# ---- Keys: only the slots, on the white keys from C2 ----
WHITE = [36, 38, 40, 41, 43, 45, 47, 48]
KEYS, SLICES = 0x6EBE8, 0x6EBE8 + 0xE30


def tiles():
    return [e.r32(ROOT + SLICES + 0x34 + i * 0x3C + 0x38) for i in range(8)]


def keys_button():
    uc.mem_write(MSG, struct.pack("<HHIHHIiI", 0xF9, 0, TAG, 0, 0, 1, 0, 0))    # the mode button KEYS
    e.call(0x080A2E60, APP, MSG, count=400_000_000)
    frame(n=6)


keys_button()
picture("7-keys")
check("Keys shows the slot grid, not the scale's", page() == KEYS and e.r8(ROOT + KEYS + 0x64) == 1 and e.r8(ROOT + SLICES + 0x30) == 0
      and e.r32(ROOT + SLICES + 0xC70) == 8, (hex(page()), e.r32(ROOT + SLICES + 0xC70)))
label = lambda: b"DRUM\0" in bytes(uc.mem_read(ROOT + KEYS + 0x2CC4 + 0x34, 0x60))
check("the header button says DRUM, not SLICE", label() and b"SLICE" not in bytes(uc.mem_read(ROOT + KEYS + 0x2CC4 + 0x34, 0x60)))
check("eight squares on the white keys from C2", tiles() == WHITE, tiles())
notes.clear()
for i in range(8):
    touch((40, 120, 200, 280)[i % 4], (140, 60)[i // 4])
on = [n for n in notes if n[0] == "on"]
check("each square plays its slot", [n[2] for n in on] == WHITE and all(n[1] == 0x102 and n[4] == 0 for n in on)
      and [n[2] for n in notes if n[0] == "off"] == WHITE, notes)
check("... and stays where it was", tiles() == WHITE and page() == KEYS)
keys_button()
check("KEYS again: still the slots, no piano", page() == KEYS and tiles() == WHITE and e.r8(APP + 0x8CA4) == 0x31 and label(), (hex(page()), label()))
uc.mem_write(RACK + 4, b"\xff")                               # the same pad, no rack: stock's piano, then its scale grid
keys_button()
check("a pad that is not the rack: KEYS opens the piano first", page() == 0x57780, hex(page()))
keys_button()
check("... then the scale grid", page() == KEYS and e.r8(ROOT + KEYS + 0x64) == 0 and e.r8(ROOT + SLICES + 0x30) == 1
      and e.r8(ROOT + KEYS + 0x4550) == 0, hex(page()))
print(f"{fails} failed" if fails else "all passed")
sys.exit(1 if fails else 0)
