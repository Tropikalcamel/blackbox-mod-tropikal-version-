"""The drum rack (rack.c, 2026-12-29): one pad, eight one-shot samples. Runs the built image in the emulator.

Stock code that runs for real: the Mode list's setter, "make this pad a multisample" (0x080a0ac8), the app's side of a sample
load (0x0809b3d8), the settings store, the Waveform view and the pad screen with their buttons and messages.
Stand-ins: the engine's sample loader (a table of ids here), the browser's file list, the clock, whether a file is open and how
long it is, voices and the pad object (plain memory at the offsets of bbmod-rack/TRACE-multisample.md).
Not covered: how it sounds, the SD card and its timing, the voice start as a whole, CPU time.

    python3 test_rack.py
"""
import os
import struct
import sys

os.chdir(os.path.dirname(os.path.abspath(__file__)))
_src = open("test_lxr_tabs.py", encoding="utf-8").read()
_end = _src.find("\n# ---- 1. the tab bar ----")
if _end < 0:
    sys.exit("FAIL test_lxr_tabs.py has no '1. the tab bar' section: the shared setup cannot be found")
exec(compile(_src[:_end], "test_lxr_tabs.py", "exec"))      # check, e, uc, app_set, open_view, tap, MEM, VIEW, APP ...
from unicorn import UC_HOOK_CODE  # noqa: E402
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_SP  # noqa: E402

RACK = e.sym["RACK_BASE"] if "RACK_BASE" in e.sym else MEM + 0x56800 + 0x4E010
ENG, ENTRIES, ZONES = 0x2400A9C0, 0xC3810000, 0xC3800000
WV = GUI + 0xF4D0                                            # the Waveform view
NOID, NONE = 0xFFFF, 0xFF
PADQ, CELL = 1, 1                                            # pad 2
POS_RACK = 8

# ---- struct rack_state (rack.h) ----
A = dict(magic=0, pad=4, sel=5, all=6, job=7, slot=8, skipped=9, say_until=56)
SAY, SLOTS = 60, 92
SLOT_SZ = 32
SIDS = SLOTS + 8 * SLOT_SZ
ASSETS = SIDS + 32
INFO = ASSETS + 16
NAMES = INFO + 96 + 4
DIR = NAMES + 96
BTN = DIR + 256
FIELD = dict(level=(0, "i"), pitch=(4, "i"), cut=(8, "h"), res=(10, "h"), a1=(12, "h"), d1=(14, "h"), s1=(16, "h"), r1=(18, "h"),
             a2=(20, "h"), d2=(22, "h"), s2=(24, "h"), r2=(26, "h"), choke=(28, "h"))


def st(name):
    return e.r32(RACK + A[name]) if name in ("magic", "say_until") else e.r8(RACK + A[name])


def slot(i, name, value=None):
    off, f = FIELD[name]
    a = RACK + SLOTS + i * SLOT_SZ + off
    if value is not None:
        uc.mem_write(a, struct.pack("<" + f, value))
    return struct.unpack("<" + f, uc.mem_read(a, struct.calcsize(f)))[0]


def text(a):
    return bytes(uc.mem_read(a, 64)).split(b"\0")[0].decode("latin1")


def names():
    return [text(RACK + NAMES + 12 * i) for i in range(8)]


def sids():
    return [e.r32(RACK + SIDS + 4 * i) for i in range(8)]


def say():
    return text(RACK + SAY) if st("say_until") else ""


# ---- what the emulator does not have ----
ms = [5000]
e.stub(0x08088D20, lambda: e.ret(ms[0]))
notes = []
e.stub(0x0804C61C, lambda: notes.append(("on", e.arg(1), e.arg(2), e.arg(3), e.r32(uc.reg_read(UC_ARM_REG_SP)))))
e.stub(0x0804C5D4, lambda: notes.append(("off", e.arg(1), e.arg(2))))
e.stub(0x08051738)                                           # messages to the engine
uc.mem_map(0x90000000, 0x100000)
e.w32(0x24014434, 0x90080000)                                # the engine's sample objects, for the waveform picture: none
_next = [0x90000000]


def _string(*_):                                             # a string's storage, on first use
    r = uc.reg_read(UC_ARM_REG_R0)
    if e.r32(r) == 0:
        e.w32(r, _next[0])
        _next[0] += 0x100


for a in (0x080460BA, 0x08046070):
    uc.hook_add(UC_HOOK_CODE, _string, None, a, a)
e.w32(ENG + 0xA684, ZONES)
opened = {}                                                  # sample id -> path, as the engine was told
length = {}                                                  # path -> seconds; "bad" = never opens
state = {}                                                   # sample id -> the path that is open now


def _load():
    i = next(k for k in range(576) if k not in opened)
    opened[i] = text(e.arg(2))
    e.w32(e.r32(uc.reg_read(UC_ARM_REG_SP) + 4), i)
    e.ret(1)


def _zone():
    i, lo = e.arg(1), e.arg(2)
    z = bytearray(0x14)
    struct.pack_into("<Ihhh", z, 0, PADQ >> 2 << 8 | PADQ & 3, 0, 0, 0)
    struct.pack_into("<h", z, 8, lo)
    z[0x12] = 1
    uc.mem_write(ZONES + i * 0x14, bytes(z))


def _zone_del():
    uc.mem_write(ZONES + e.arg(1) * 0x14, bytes(0x14))


e.stub(0x0804C310, _load)
e.stub(0x08070DB0, lambda: opened.pop(e.arg(1), None))
e.stub(0x0804BB94, _zone_del)
e.stub(0x0804C4D0, _zone)
for i in range(576):
    e.w32(ENTRIES + i * 0x34 + 0x24, i)


def _file(entry):
    return state.get((entry - ENTRIES) // 0x34)


RATE = 44100
e.stub(0x0806371C, lambda: e.ret(1 if _file(e.arg(0)) else 0))
e.stub(0x080636F0, lambda: e.ret(int(length.get(_file(e.arg(0)), 1) * RATE)))
e.stub(0x0806377C, lambda: e.ret(RATE))
files = []


def _row():
    i = e.arg(1)
    if i < len(files):
        uc.mem_write(e.arg(2), files[i].encode() + b"\0")
    e.ret(1 if i < len(files) else 0)


e.stub(0x0804290C, _row)
asked = []                                                   # folders whose list was asked for
e.stub(0x08097B98, lambda: asked.append(text(e.arg(0))))
for n in range(576):                                         # the app's sample table, as at power on
    a = APP + 0x3078 + n * 0x28
    e.call(0x08093E30, a)
    e.w32(MSG, 1)
    e.call(0x08094A1C, a, MSG, count=5_000_000)
    e.w32(a + 0x10, 0)
    e.call(0x0804604A, a + 0x10)
    e.w32(a + 0x20, NOID)
for n in range(2, 16):                                       # pads 3 to 16
    c = APP_PADS + (n >> 2) * 0xF0 + (n & 3) * 0x30
    e.call(0x08093E30, c)
    e.w32(c + 0x18, 0)
    e.w32(MSG, 3)
    e.call(0x08094A1C, c, MSG, count=50_000_000)
    e.call(0x0804604A, c + 0x18)
EOBJ = 0x90090000                                            # the engine, as far as the audio tick reads it
e.w32(EOBJ + 0x2C74, ZONES)
e.w32(EOBJ + 0x2C78, ENTRIES)
TABLE = EOBJ + 0x2C74


def ref(cell):
    uc.mem_write(REF, struct.pack("<IHH", REF_TAG, cell, 0))
    return REF


def setting(cell, p):
    c = APP_PADS + (cell >> 4) * 0xF0 + (cell & 15) * 0x30
    e.call(0x08093E9C, c, p)
    v = r0()
    return v - (1 << 32) if v >> 31 else v


def frames(n=1, disk=1):
    """GUI frames of 16 ms with 6 audio blocks each. The disk task closes a file at once and opens the new one a frame later (disk = 0: not at all)."""
    for _ in range(n):
        ms[0] += 16
        for _ in range(6):
            e.call("rack_audio_tick", MEM, EOBJ)
        e.call("rack_poll", MEM, count=50_000_000)
        if disk:
            for i in list(state):
                if state[i] != opened.get(i):
                    del state[i]                             # the old file is closed first
            for i, p in opened.items():
                if state.get(i) != p and length.get(p) != "bad" and seen_at.setdefault((i, p), ms[0]) != ms[0]:
                    state[i] = p
        for k in [k for k in seen_at if opened.get(k[0]) != k[1]]:
            del seen_at[k]


seen_at = {}


def load(path, multi=0):
    uc.mem_write(0x24062000, path.encode() + b"\0")
    e.call("rack_load", APP, 0x24062000, ref(CELL), multi, count=200_000_000)


CHILD = 0x24063000                                           # the browser: +0x6e8 its cursor, +0xaca its folder


def load_all(folder, cursor):
    e.w32(CHILD + 0x6E8, cursor)
    uc.mem_write(CHILD + 0xACA, folder.encode() + bytes(256 - len(folder)))
    e.call("rack_load", APP, CHILD + 0xACA, ref(CELL), 1, count=200_000_000)


def note_plays(n, pad_obj):
    """-> the sample id a note picks, None = silent, 'stock' = not ours"""
    uc.mem_write(VOICE, bytes(0x400))
    stock.clear()
    e.w32(STACK, pad_obj)
    e.w32(STACK + 4, VOICE + 0xC)
    e.call("rack_zone_c", TABLE, e.r32(pad_obj + 0x18), n, 100, pad_obj, VOICE + 0xC)
    if stock:
        return "stock"
    return ((e.r32(VOICE + 0xC) & 0xFFFFFFFF) - ENTRIES) // 0x34 if r0() else None


stock = []
e.stub(0x08055054, lambda: (stock.append(1), e.ret(0)))
PADOBJ, VOICE = 0x90091000, 0x90092000
e.w32(PADOBJ + 0x18, PADQ >> 2 << 8 | PADQ & 3)
uc.mem_write(PADOBJ + 0x574, b"\1")
e.w32(PADOBJ + 0x100, 0x7FFFFFFF)
if __name__ != "__main__":
    raise SystemExit

# ---- 1. the pad ----
e.call("rack_poll", MEM)
check("no rack in a new project", st("magic") == 0x4B434152 and st("pad") == NONE)
app_set(CELL, 0x8B, POS_RACK)
check("Drum makes the pad a rack: an empty stock multisample, 8 voices",
      (st("pad"), setting(CELL, 0xEA), setting(CELL, 0x8B), setting(CELL, 0xA0)) == (PADQ, 1, 0, 4),
      (st("pad"), setting(CELL, 0xEA), setting(CELL, 0x8B), setting(CELL, 0xA0)))
app_set(0x12, 0x8B, POS_RACK)
check("a second rack is refused and the first one's pad is named", st("pad") == PADQ and setting(0x12, 0xEA) == 0
      and say() == "The rack is on pad 2", (st("pad"), setting(0x12, 0xEA), say()))

load("\\K\\KICK.WAV")
frames(8)
check("a file goes into the selected slot", names()[0] == "1 KICK" and sids()[0] == 0 and st("job") == 0, (names(), sids()))
e.w32(RACK + A["say_until"], 0)
length["\\K\\LONG.WAV"] = 11
uc.mem_write(RACK + A["sel"], b"\1")
load("\\K\\LONG.WAV")
frames(8)
check("a file over 10 s is refused, and said", names()[1] == "2" and sids()[1] == NOID and "10 s" in say() and len(opened) == 1,
      (names(), say(), opened))
length["\\K\\TEN.WAV"] = 10
load("\\K\\TEN.WAV")
frames(8)
check("a file of 10 s is taken", names()[1] == "2 TEN", names())
load("\\K\\LONG.WAV")
frames(3, disk=0)
check("while the slot's old file is still open, its length is not taken for the new one's", st("job") == 3, st("job"))
frames(8)
check("... then the long one is refused and the slot is empty", sids()[1] == NOID, sids())

# the disk task writes the rate before the length: until then stock answers "ready" and 0x10000000 frames
reading = [1]
e.stub(0x080636F0, lambda: e.ret(0x10000000 if reading[0] else int(length.get(_file(e.arg(0)), 1) * RATE)))
uc.mem_write(RACK + A["sel"], b"\2")
load("\\K\\SLOW.WAV")
frames(100)
check("a file whose header is still being read is waited for, not refused as too long", st("job") == 3 and sids()[2] != NOID,
      (st("job"), say(), sids()))
reading[0] = 0
frames(8)
check("... and stays once its length is known", st("job") == 0 and names()[2] == "3 SLOW" and not say().startswith("Over"), (names(), say()))
uc.mem_write(RACK + A["sel"], b"\1")
load("\\K\\HAT_-CLOSED 01.WAV")
frames(8)
check("a long name is cut to what a button shows: number and four letters", names()[1] == "2 HATC", names())

kit = ["readme.txt"] + [f"A{i:02d}.wav" for i in range(12)]
for n in ("A02", "A05"):
    length[f"\\KIT\\{n}.wav"] = 20
length["\\KIT\\A06.wav"] = "bad"
files[:] = kit
load_all("\\KIT", 1)
frames(700)
want = want_names = ["1 A00", "2 A01", "3 A03", "4 A04", "5 A07", "6 A08", "7 A09", "8 A10"]
check("Load All inside a folder: the first eight .wav in the list's order; two over 10 s and one unreadable left out",
      names() == want and st("job") == 0 and len(opened) == 8 and st("skipped") == 3, (names(), st("job"), st("skipped"), opened))
check("... and it says how many were left out", say().startswith("3 skipped"), say())

files[:] = ["..", "\\SUB", "\\SUB2"]
load_all("\\KIT", 1)
check("Load All on a folder opens it and waits for its list", asked == ["\\KIT\\SUB"] and st("job") == 1 and not opened,
      (asked, st("job"), opened))
files[:] = ["B1.wav", "B2.wav"]
e.w32(0x2401F7F4, 2)
frames(80)
check("... and fills the slots from it, the others stay empty", names() == ["1 B1", "2 B2", "3", "4", "5", "6", "7", "8"]
      and opened == {0: "\\KIT\\SUB\\B1.wav", 1: "\\KIT\\SUB\\B2.wav"}, (names(), opened))
files[:] = ["\\TOP"]
load_all("", 0)
check("Load All on a folder in the card's root", asked[-1] == "\\TOP", asked)
e.w32(0x2401F7F4, 0)
frames(700)
check("an empty folder ends the job", st("job") == 0 and say() == "No samples in this folder", (st("job"), say()))
files[:] = kit
load_all("\\KIT", 1)
frames(700)

WHITE = (36, 38, 40, 41, 43, 45, 47, 48)                    # C2 D2 E2 F2 G2 A2 B2 C3
got = [note_plays(n, PADOBJ) for n in WHITE]
check("the white keys from C2 play slots 1 to 8", got == sids(), (got, sids()))
check("the pad itself (note 60) plays slot 1", note_plays(60, PADOBJ) == sids()[0])
check("other notes are silent, the black keys too", [note_plays(n, PADOBJ) for n in (0, 35, 37, 39, 42, 44, 46, 49, 59, 61, 127)] == [None] * 11)
e.w32(PADOBJ + 0x18, 0x102)
check("another pad's notes stay stock's", note_plays(38, PADOBJ) == "stock")
e.w32(PADOBJ + 0x18, PADQ)

# ---- 2. the Waveform screen ----


def wave(kind, cell=CELL):
    uc.mem_write(MSG, struct.pack("<HHIHHIiI", kind, 0, TAG, cell, 0, 0, 0, 0))
    e.call(e.r32(e.r32(WV) + 0x34), WV, MSG, count=400_000_000)


def wtick():
    for m in queue[:]:
        if struct.unpack_from("<H", m)[0] == 0x66:
            uc.mem_write(MSG, m)
            e.call(e.r32(e.r32(WV) + 0x34), WV, MSG, count=400_000_000)
    queue.clear()
    e.call("sel_view_tick", WV, FLAGS, count=50_000_000)


def wopen(cell):
    e.call(0x080A51B8, WV, ref(cell), count=50_000_000)
    queue.clear()
    wave(0x66, cell)
    wtick()


def btn(i):
    return RACK + BTN + 0xA0 * i


def finger(i, up=True, down=True):
    w = btn(i)
    if down:
        e.call(e.r32(e.r32(w) + 0x10), w, 0, count=200_000_000)
    if up:
        e.call(e.r32(e.r32(w) + 0x18), w, 0, count=200_000_000)
    wtick()


e.call(0x080A5B90, WV, count=400_000_000)
uc.mem_write(RACK + A["sel"], b"\0")
GUARD = bytes(uc.mem_read(RACK + 0xF70, 0x90))
wopen(0x11)
KN = (0x670, 0xC30, 0x950, 0xF10)
check("another pad's Waveform screen has no slot buttons", e.r32(RACK + BTN) == 0 or all(hidden(btn(i)) for i in range(8)))
wopen(CELL)
check("the rack's Waveform screen shows eight buttons and none of stock's four knobs",
      [hidden(btn(i)) for i in range(8)] == [0] * 8 and [hidden(WV + k) for k in KN] == [1] * 4,
      ([hidden(btn(i)) for i in range(8)], [hidden(WV + k) for k in KN]))
R = [rect(btn(i)) for i in range(8)]
check("the buttons: two rows of four, inside the screen, none over another",
      all(x >= 0 and y >= 0 and x + w <= 320 and y + h <= 240 for x, y, w, h in R)
      and [r[0] for r in R[:4]] == [r[0] for r in R[4:]] and R[0][1] >= R[4][1] + R[4][3]
      and all(R[k][0] + R[k][2] <= R[k + 1][0] for k in (0, 1, 2)), R)
check("... no gap where stock draws the play line (x 159, 160)", all(any(x <= p < x + w for x, _, w, _ in R[:4]) for p in (159, 160)), R)
check("... slot 1 is lit", [e.r8(btn(i) + 0x96) for i in range(8)] == [1] + [0] * 7, [e.r8(btn(i) + 0x96) for i in range(8)])


def whit(x, y):                                              # stock's own hit test on this view
    uc.mem_write(PT, struct.pack("<ii", x, y))
    e.w32(OUT, 0)
    e.call(e.r32(e.r32(WV) + 0x28), WV, PT, OUT)
    return e.r32(OUT) & 0xFFFFFFFF if r0() else 0


mid = [whit(x + w // 2, y + h // 2) for x, y, w, h in R]
check("a touch on each button reaches it", mid == [btn(i) for i in range(8)], [hex(m) for m in mid])
e.call(0x080BD24C, WV + 0x23FC, 0, count=50_000_000)         # the Mode list opens
mid = [whit(x + w // 2, y + h // 2) for x, y, w, h in R]
check("... and not while the Mode list is open over them", not set(mid) & {btn(i) for i in range(8)}, [hex(m) for m in mid])
e.call(0x080BD24C, WV + 0x23FC, 1, count=50_000_000)
notes.clear()
finger(2, up=False)
check("a press plays the slot's note and selects it", notes == [("on", PADQ, 40, 100, 0)] and st("sel") == 2
      and [e.r8(btn(i) + 0x96) for i in range(8)] == [0, 0, 1, 0, 0, 0, 0, 0], (notes, st("sel")))
posts.clear()
finger(2, down=False)
opens = lambda: [p for p in posts if p[0] == WV and p[1] == 0x11]
check("letting go ends the note, a single tap opens nothing", notes[1:] == [("off", PADQ, 40)] and not opens(), (notes, opens()))
ms[0] += 100
finger(2)
check("a second quick tap opens nothing either (LXR 1f: Roi taps to hear)", not opens(), posts[-4:])
finger(2, up=False)
ms[0] += 499
finger(2, down=False)
check("a hold of 499 ms opens nothing", not opens(), posts[-4:])
finger(2, up=False)
ms[0] += 500
check("nothing opens while the finger is still down", not opens(), posts[-4:])
finger(2, down=False)
check("a hold of 500 ms opens the browser for this pad, on letting go", len(opens()) == 1 and opens()[0][2] == CELL, posts[-4:])
posts.clear()
finger(2, up=False)
ms[0] += 600
finger(3, down=False)
check("let go on another slot: nothing opens", not opens(), posts[-4:])
finger(3)
check("a quick tap selects slot 4", not opens() and st("sel") == 3)
e.call(0x0809A778, APP, ref(CELL))
check("the picture is the selected slot's sample", e.r32(r0()) == sids()[3], (e.r32(r0()), sids()))
wopen(0x11)
check("back on another pad: buttons gone, stock's knobs back", all(hidden(btn(i)) for i in range(8))
      and not any(hidden(WV + k) for k in KN[:2]), [hidden(WV + k) for k in KN])
wopen(CELL)

# ---- 3. the slot's settings ----
P = dict(level=0x04, pitch=0x5C, cut=0xC8, res=0x11, a1=0x3C, d1=0x3E, s1=0x3F, r1=0x40)
pad_before = {k: setting(CELL, p) for k, p in P.items()}
uc.mem_write(RACK + A["sel"], b"\0")


def shown():
    """the knob list of the page that is open: {setting id: value}"""
    n = e.r32(LSTA)
    return n


open_view(CELL, MAIN)
S0 = ENV2 + 0x1C + 16 * 12 + 16 * 32 * 20                    # the pad screen's own buttons ("...", Sync, Loop, Env)
nx, pv = btn(9), btn(8)
check("the pad screen shows < and > around the slot's name", not hidden(nx) and not hidden(pv)
      and text(VIEW + 0xAD0 + 0x35)[:6] == "1 A00" or b"1 A00\0" in bytes(uc.mem_read(VIEW + 0xAD0, 0x100)),
      bytes(uc.mem_read(VIEW + 0xAD0, 0x100)))
knob_ids = [struct.unpack("<H", uc.mem_read(VIEW + 0xA5E8 + 0x40 + 0x3D0 * k + 0x94, 2))[0] for k in range(4)]
check("the knobs lie as on every pad: LEVEL FILTER PITCH RES", knob_ids == [0x04, 0xC8, 0x5C, 0x11], [hex(k) for k in knob_ids])
played = []
ph = uc.hook_add(UC_HOOK_CODE, lambda *a: played.append(e.arg(2)), None, 0x0804C61C, 0x0804C61C)
uc.mem_write(RACK + A["sel"], b"\2")
tap(296, 201)
check("the play button plays the selected slot, once", played == [40] and st("sel") == 2, (played, st("sel")))
uc.hook_del(ph)
uc.mem_write(RACK + A["sel"], b"\0")
for want in (1, 2):
    x, y, w, h = rect(nx)
    tap(x + w // 2, y + h // 2)
    tick()
check("> steps to the next slot", st("sel") == 2, st("sel"))
x, y, w, h = rect(pv)
for _ in range(3):
    tap(x + w // 2, y + h // 2)
tick()
check("< steps back, round to slot 8", st("sel") == 7, st("sel"))
uc.mem_write(RACK + A["sel"], b"\1")
for name, v in (("level", -6000), ("pitch", 3000), ("cut", -300), ("res", 700), ("a1", 10), ("d1", 20), ("s1", 30), ("r1", 40)):
    app_set(CELL, P[name], v)
got = {k: slot(1, k) for k in P}
check("a knob on Main sets the selected slot", got == dict(level=-6000, pitch=3000, cut=-300, res=700, a1=10, d1=20, s1=30, r1=40), got)
check("... not the other slots", all(slot(i, "pitch") == 0 and slot(i, "level") == 0 for i in (0, 2, 7)))
check("FILTER and RES are the whole rack's", all((slot(i, "cut"), slot(i, "res")) == (-300, 700) for i in range(8)))
check("... and not the pad's own setting", {k: setting(CELL, p) for k, p in P.items()} == pad_before)

E_ = lambda i: ENTRIES + sids()[i] * 0x34
f = lambda a: struct.unpack("<f", uc.mem_read(a, 4))[0]
uc.mem_write(VOICE, bytes(0x400))
e.w32(VOICE + 4, PADQ)
e.w32(VOICE + 0xC, E_(1))
e.call("rack_note_b2", MEM, VOICE)
check("a voice gets its slot's filter and envelope, and its file's own rate",
      [round(f(VOICE + o), 3) for o in (0x2F4, 0x330, 0x36C, 0x374, 0x380, 0x37C)] == [-.3, .7, .01, .02, .03, .04]
      and abs(f(VOICE + 0x18) - RATE / 48000) < 1e-6, [f(VOICE + o) for o in (0x2F4, 0x330, 0x36C, 0x374, 0x380, 0x37C, 0x18)])

# LXR 1d on the unit: FILTER did nothing. Stock's voice start copies the pad's sources: the voice reads the PAD's value.
PADCUT = 0x90092800
uc.mem_write(PADCUT, bytes(0x100))
for block, idle in ((0x2F0, 0.0), (0x32C, 0.0)):
    m = VOICE + block + 8
    uc.mem_write(m, bytes(0x34))
    uc.mem_write(m, struct.pack("<If", PADCUT, 1.0))         # source 1: the pad's own block, value 0
    uc.mem_write(m + 8, struct.pack("<If", PADCUT + 0x40, 0.5))      # source 2: an LFO at 0.2, half as much
    uc.mem_write(m + 0x20, bytes([0, 1, 0, 0]))
    uc.mem_write(m + 0x24, struct.pack("<Iff", 2, -1.0, 1.0))
uc.mem_write(PADCUT + 0x44, struct.pack("<f", 0.2))


def heard(block):
    e.call(0x0806FB30, VOICE + block + 8)
    return round(f(VOICE + block + 8 + 0x30), 3)


check("stock alone: the filter hears the pad, not the rack", (heard(0x2F0), heard(0x32C)) == (0.1, 0.1), (heard(0x2F0), heard(0x32C)))
e.call("rack_note_b2", MEM, VOICE)
check("the filter hears the rack's FILTER and RES, the LFO on top", (heard(0x2F0), heard(0x32C)) == (-0.2, 0.8), (heard(0x2F0), heard(0x32C)))

voices = [0x90093000 + 0x400 * i for i in range(3)]


def choke_run():
    """slots 1, 3, 4 sound; slot 2 starts -> the slots that are cut"""
    cut.clear()
    for v, i in zip(voices, (0, 2, 3)):
        uc.mem_write(v, bytes(0x400))
        uc.mem_write(v, b"\1")
        e.w32(v + 4, PADQ)
        e.w32(v + 0xC, E_(i))
    e.w32(PADOBJ + 0x6C, 3)
    for k, v in enumerate(voices):
        e.w32(PADOBJ + 0x2C + 4 * k, v)
    note_plays(38, PADOBJ)
    return [(0, 2, 3)[voices.index(a - 0x28)] for a in cut]


cut = []
e.stub(0x0806A698, lambda: cut.append(e.arg(0)))
check("Choke off: nothing is cut", choke_run() == [])
for i, c in ((0, 1), (1, 1), (2, 2), (3, 1)):
    slot(i, "choke", c)
check("Choke: a slot cuts the slots with its own number, not the others", choke_run() == [0, 3], cut)
slot(1, "choke", 0)

# ---- the "..." strip: Choke in place of Sync and Loop ----


def strip(i):
    x, y, w, h = rect(S0 + i * 0x2C0)
    tap(x + w // 2, y + h // 2)
    tick()


uc.mem_write(RACK + A["sel"], b"\5")
open_view(CELL, MAIN)
if hidden(S0 + 0x2C0):
    strip(0)
check("the strip: one Choke button, no Loop, Env 2 stays", [hidden(S0 + i * 0x2C0) for i in (1, 2, 3)] == [0, 1, 0],
      [hidden(S0 + i * 0x2C0) for i in range(5)])
seen = [slot(5, "choke")]
for _ in range(5):
    strip(1)
    seen.append(slot(5, "choke"))
check("each tap steps Off, 1, 2, 3, 4, Off", seen == [0, 1, 2, 3, 4, 0], seen)

# ---- the project file: what rack_save_xml writes is what rack_load_xml reads ----
tree, open_now = [], []                                      # elements: [name, {attribute: value}, children]


def _open():
    el = [text(e.arg(1)), {}, []]
    (open_now[-1][2] if open_now else tree).append(el)
    open_now.append(el)


def _print():
    k, v = text(e.arg(1)).strip().split("=")
    k = text(e.arg(2)) if k == "%s" else k
    v = e.arg(3) if text(e.arg(1)).strip().startswith("%s") else e.arg(2)
    open_now[-1][1][k] = v - (1 << 32) if v >> 31 else v


nodes = {}


def node(el):
    if el is None:
        return 0
    nodes[id(el) & 0xFFFFFFF | 0x10000000] = el
    return id(el) & 0xFFFFFFF | 0x10000000


def _first():
    el = nodes[e.arg(0)]
    e.ret(node(next((c for c in el[2] if c[0] == text(e.arg(1))), None)))


def _nextel():
    el = nodes[e.arg(0)]
    up = next(p for p in list(nodes.values()) if any(c is el for c in p[2]))
    k = next(i for i, c in enumerate(up[2]) if c is el)
    e.ret(node(next((c for c in up[2][k + 1:] if c[0] == text(e.arg(1))), None)))


attrs = {}


def _attr():
    el, k = nodes[e.arg(0)], text(e.arg(1))
    if k not in el[1]:
        return e.ret(0)
    h = 0x20000000 + len(attrs) + 1
    attrs[h] = el[1][k]
    e.ret(h)


def _qint():
    e.w32(e.arg(1), attrs[e.arg(0)])
    e.ret(0)


for a, fn in ((0x0804B810, _open), (0x0804B1C4, _print), (0x0804B30C, lambda: open_now.pop()), (0x08049EA4, _first),
              (0x08049F10, _nextel), (0x0804A4C4, _attr), (0x0804A03C, _qint)):
    e.stub(a, fn)
for i in range(8):
    for k, name in enumerate(FIELD):
        slot(i, name, {"level": -1000 * i, "pitch": 1000 * i - 4000, "cut": 100 * i - 400, "choke": i % 5}.get(name, 10 * i + k))
saved = {(i, n): slot(i, n) for i in range(8) for n in FIELD}
e.call("rack_save_xml", 0x1234, MEM, count=20_000_000)
check("save: one <rack> with the pad and eight <rslot>", len(tree) == 1 and tree[0][0] == "rack" and tree[0][1] == {"p": PADQ}
      and [c[0] for c in tree[0][2]] == ["rslot"] * 8 and not open_now, tree)
session = ["session", {}, [["other", {}, []]] + tree]
for i in range(8):
    for name in FIELD:
        slot(i, name, 0)
files_before = sids()
e.call("rack_load_xml", node(session), MEM, count=20_000_000)
check("load: the pad and every slot's settings are back", st("pad") == PADQ
      and {(i, n): slot(i, n) for i in range(8) for n in FIELD} == saved, [(k, v, slot(*k)) for k, v in saved.items() if slot(*k) != v][:5])
frames(40)
check("... and the slots find their files again in the project's sample table", sids() == files_before and names() == want_names, (sids(), names()))
cellp = APP_PADS + CELL * 0x30
for late, kept in ((300, True), (1200, False)):
    e.call("rack_load_xml", node(session), MEM, count=20_000_000)
    e.call(0x08093ECC, cellp, 0xEA, 0)                       # the pad is not a multisample yet
    for _ in range(late):
        e.call("rack_poll", MEM, count=50_000_000)
    e.call(0x08093ECC, cellp, 0xEA, 1)
    check(f"load: the pad arrives {late / 60:.0f} s later: the rack is {'kept' if kept else 'given up'}", (st("pad") == PADQ) == kept, st("pad"))
tree[0][2][0][1].update(level=999999, cutoff=-5000, choke=9, dec=-7)
tree[0][2][1][1].update(n=44)
e.call("rack_load_xml", node(session), MEM, count=20_000_000)
check("load: values out of range are limited, an unknown slot is ignored",
      (slot(0, "level"), slot(0, "cut"), slot(0, "choke"), slot(0, "d1")) == (12000, -1000, 4, 0), [slot(0, n) for n in FIELD])
tree[0][1]["p"] = 77
e.call("rack_load_xml", node(session), MEM, count=20_000_000)
check("load: a pad number that does not exist = no rack", st("pad") == NONE)
e.call("rack_load_xml", node(["session", {}, []]), MEM, count=20_000_000)
check("load: a project without <rack> has none (nothing left from the project before)", st("pad") == NONE and slot(3, "pitch") == 0)
tree[0][1]["p"] = PADQ
e.call("rack_load_xml", node(session), MEM, count=20_000_000)
frames(40)

# ---- leaving ----
app_set(CELL, 0x8B, 0)
check("another mode: no rack, its samples are gone", st("pad") == NONE and not any(s != NOID for s in sids()), (st("pad"), sids()))
check("the buttons' room was enough (nothing after them was written)", bytes(uc.mem_read(RACK + 0xF70, 0x90)) == GUARD)

# ---- the Mode list: every entry on the screen (LXR 1a had nine: it opened scrolled to the third column, no Slicer) ----
wopen(0x12)
e.call(0x080BD24C, WV + 0x23FC, 0, count=50_000_000)
wtick()
seen = {}
for i in range(e.r32(WV + 0x23FC + 0x12F4)):
    x, y, w, h = rect(WV + 0x23FC + 0x34 + 0xA0 * i)
    seen[text(WV + 0x23FC + 0x34 + 0xA0 * i + 0x65)] = 0 <= x and x + w <= 320 and 0 <= y and y + h <= 240
check("the Mode list opens with all its entries on the screen, Slicer too, and without Drum and LXR",
      len(seen) == 7 and all(seen.values()) and "Slicer" in seen and "Drum" not in seen and "LXR" not in seen, seen)
e.call(0x080BD24C, WV + 0x23FC, 1, count=50_000_000)

# ---- the empty pad's load page: 1x, Multi, Drum ----
LV = 0x60400000
uc.mem_map(LV, 0x10000)
ECELL, EQ = 0x12, 6                                          # an empty pad: row 1, column 2
e.call(0x080BEAAC, LV, count=400_000_000)
EL, CHOICE = LV + 0xB16C, LV + 0x82C
up, screens = [], []
e.stub(0x0809EAEC, lambda: (screens.append(e.arg(1)), e.ret()))
_post = e.stubs.get(0x080AED14)
if _post:
    del e.stubs[0x080AED14]                                  # the real one: a list's choice reaches the page through it


def lpage(cell):
    uc.mem_write(LV + 0xA1C, bytes(uc.mem_read(ref(cell), 8)))
    uc.mem_write(LV + 0xB058, b"\0")
    e.call(0x080A3DEC, CHOICE, N1X, count=20_000_000)
    ltick()


def ltick():
    e.call("rack_load_tick", MEM, LV, count=50_000_000)


def lpress(w):
    for v in (0x10, 0x18):
        e.call(e.r32(e.r32(w) + v), w, 0, count=200_000_000)
    ltick()


def lmsg(id_):                                               # a button's message, as the page's handler gets it
    uc.mem_write(MSG, struct.pack("<HHIHHIiI", 2, 0, TAG, 0, 0, id_, 0, 0))
    e.call("lxr_load_msg", LV, MSG, count=400_000_000)
    ltick()


def entries():
    return [text(EL + 0x34 + 0xA0 * i + 0x65) for i in range(e.r32(EL + 0x12F4))]


N1X = 0x24065000
uc.mem_write(N1X, b"1x\0")
lpage(ECELL)
check("the load page starts with 1x and its list closed", text(CHOICE + 0x65) == "1x" and e.r8(EL + 0x30) == 1, text(CHOICE + 0x65))
lmsg(0xE6)
three = entries()
check("the list next to Load: stock's two, Drum, Synth Kit and Instrument, 1x lit", e.r8(EL + 0x30) == 0 and len(three) == 5 and three[2:] == ["Drum", "Synth Kit", "Instrument"]
      and [e.r8(EL + 0x34 + 0xA0 * i + 0x96) for i in range(5)] == [1, 0, 0, 0, 0], (three, e.r8(EL + 0x30)))
lpress(EL + 0x34 + 0xA0 * 2)
check("a tap on Drum: the button says Drum, the pad is not touched yet",
      text(CHOICE + 0x65) == "Drum" and st("pad") == NONE and setting(ECELL, 0xEA) == 0, (text(CHOICE + 0x65), st("pad")))
e.call(0x080A3DEC, CHOICE, N1X, count=20_000_000)
ltick()
check("... and still after stock's refresh wrote 1x", text(CHOICE + 0x65) == "Drum", text(CHOICE + 0x65))
uc.mem_write(MSG, struct.pack("<HHIHHIiI", 0xD3, 0, TAG, ECELL, 0, 0, 0, 0))      # what the app's screen 4 sends after "1x"
e.call(e.r32(e.r32(LV) + 0x34), LV, MSG, count=400_000_000)
ltick()
check("... the page shown again closes the list and keeps Drum", e.r8(EL + 0x30) == 1 and e.r8(CHOICE + 0x96) == 0
      and text(CHOICE + 0x65) == "Drum", (e.r8(EL + 0x30), e.r8(CHOICE + 0x96), text(CHOICE + 0x65)))
lmsg(0xE6)
check("... and Drum is lit when the list opens again", [e.r8(EL + 0x34 + 0xA0 * i + 0x96) for i in range(3)] == [0, 0, 1])
screens.clear()
lmsg(0x5E)
check("Load then makes the rack and shows the slots (screen 6), no file browser",
      st("pad") == EQ and setting(ECELL, 0xEA) == 1 and set(screens) == {6}, (st("pad"), setting(ECELL, 0xEA), screens))
frames(5)
check("... eight empty slots", names() == [str(i + 1) for i in range(8)] and all(s == NOID for s in sids()), (names(), sids()))

lpage(0x20)
uc.mem_write(EL + 0x30, b"\1")
lmsg(0xE6)
check("another empty pad: the list says where the one rack is", entries()[2] == "Drum pad 7", entries())
lpress(EL + 0x34 + 0xA0 * 2)
screens.clear()
check("... and picking it changes nothing", text(CHOICE + 0x65) == "1x" and st("pad") == EQ, (text(CHOICE + 0x65), st("pad")))
app_set(ECELL, 0x8B, 0)
lpage(0x20)
uc.mem_write(EL + 0x30, b"\1")
lmsg(0xE6)
lpress(EL + 0x34 + 0xA0 * 2)
lpage(0x21)
check("Drum picked for one pad is not kept for the next", text(CHOICE + 0x65) == "1x" and st("pad") == NONE, text(CHOICE + 0x65))
uc.mem_write(EL + 0x30, b"\1")
lmsg(0xE6)
lpress(EL + 0x34 + 0xA0 * 2)
lpress(EL + 0x34)
uc.mem_write(EL + 0x30, b"\1")
lmsg(0xE6)
lpress(EL + 0x34)
check("1x picked after Drum: 1x again, Load is stock's", e.r32(RACK + BTN + 0xA0 * 10) & 0xFFFF == 0)
check("the rack's memory: nothing after it was written", bytes(uc.mem_read(RACK + 0xF70, 0x90)) == GUARD)
print(f"{fails} failed" if fails else "all passed")
sys.exit(1 if fails else 0)
