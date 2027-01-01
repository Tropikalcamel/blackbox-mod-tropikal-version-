#!/usr/bin/env python3
"""GOAT by touches on the real screens: a drum's file loaded on an empty pad, an LXR pad and a sample pad, saved, loaded again; its
heap block comes later than the file; not for a kit's slot; Model reaches GOAT and leaves it, the other three knobs go and come back;
the project file keeps the model.
The pulses: every kind of wave file read as the disk task reads it, the browser from the Exc page, files that are missing or wrong,
their names in the instrument and the project file. Not covered: the SD card, sound (test_goat.py).
    python3 test_goatins.py [folder for the pictures]"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
_s = open(os.path.join(HERE, "test_instr.py")).read()
exec(compile(_s[_s.index("import os"):_s.index("# ---- 1. a sample pad ----")].replace("__file__", repr(os.path.join(HERE, "test_instr.py"))), "test_instr.py (setup)", "exec"))
from gen_goat_ins import DK, SK as SK_  # noqa: E402
import glob  # noqa: E402
import json  # noqa: E402
import math  # noqa: E402
import subprocess  # noqa: E402
import tempfile  # noqa: E402
P = json.load(open(os.path.join(HERE, "goat_presets.json")))
STATE = MEM + 0x56800 + 0x37700
GP, GB = STATE + 0x2C, 0xC3400000
e.w32(STATE, 0x314E5944)                                     # dyn_state is set up (dynmem.c does it at the first block)
PSZ = 4 * (len(DK) + 4 * len(SK_))                            # the numbers; then the four pulses' names
FSZ = PSZ + 4 * 64
PADSZ = FSZ + 4 + 4 + 1 + 7 + 16 + 16                         # 764 B (= sizeof(union pm_pad))
LN = open(os.path.join(HERE, "instruments/GOAT/Bendir.ins")).read().count("\ngoat ")
names_of = lambda q: [bytes(uc.mem_read(GB + 16 + PADSZ * q + PSZ + 64 * k, 64)).split(b"\0")[0].decode() for k in range(4)]
KNOBS = [0x670, 0xC30, 0x950, 0xF10]
patch = lambda p: b"".join(struct.pack("<f", v) for v in [p["d"][k] for k in DK] + [s[k] for s in p["s"] for k in SK_])
pad = lambda q: bytes(uc.mem_read(GB + 16 + PADSZ * q, PSZ))
shown = lambda: [HID(WV + k) for k in KNOBS]
model = lambda q: e.r8(LXRV + q)
FILES = {n: open(os.path.join(HERE, "instruments/GOAT", n + ".ins"), "rb").read() for n in P}
card.update({DI + n + ".ins": b for n, b in FILES.items()})
uc.mem_write(MSG, b"\x4c")
for q in range(4):
    e.call(0x08094A1C, store(q), MSG)

# ---- 1. an empty pad, before the block is there ----
goto(1, 4)
touch(60, 200)
touch(100, 22)
touch(160, 200)
pick("Bendir.ins")
check("an empty pad becomes a GOAT pad", page() == WAVE and model(1) == 7 and "loaded" in say(), (hex(page()), model(1), say()))
check("no block yet: the drum waits", e.r32(GP) == 0)
frame(n=30)
settle(60)
picture("g1-model")
check("only the Model knob is left", shown() == [0, 1, 1, 1], shown())


def lines_():                                                # the resonator picture: the row with the most line in it, by colour
    px = seen()
    return max(((r.count(11), r.count(24), r.count(15)) for r in (px[W * y:W * (y + 1)] for y in range(H)) if r.count(11) < 150))


bend = lines_()
check("Model page: the drum's tones as lines, skin, wall and strings", bend[0] >= 30 and bend[1] >= 2 and bend[2] >= 2, bend)
save("Early")
check("saved while it waits: Bendir, not Taarija", card.get(DI + "Early.ins", b"").decode().split("\n")[-LN:] == FILES["Bendir"].decode().replace("\r", "").split("\n")[-LN:],
      card.get(DI + "Early.ins", b"")[-300:])
uc.mem_write(GB, b"\xa5" * 0x44000)
e.w32(GB, 0)
e.w32(GP, GB)
e.call("dyn_poll", MEM)                                      # the GUI task's frame (theme.c); this file's frame() is the screen only
check("the block comes: the drum is in it", pad(1) == patch(P["Bendir"]))
frame(n=3)
check("... and the picture is the same as while it waited", lines_() == bend, (lines_(), bend))

# ---- 1b. the pad screen: tabs, Poly Mode on Conf by the knobs ----
PV = ROOT + 0x732D8
clock = [1000]


def turn(knob, counts, q=1):
    clock[0] += 1000
    e.w32(e.r32(0x080A9670), clock[0])
    uc.mem_write(MSG, struct.pack("<HHIHHIiI", 0x32, 0, TAG, (q >> 2) << 4 | q & 3, 0, knob, counts, 0))
    e.call(e.r32(e.r32(PV) + 0x34), PV, MSG, count=200_000_000)
    frame(n=2)


def conf(q=1):                                               # the Conf tab's rows, as they read
    raw = bytes(uc.mem_read(PV + 0xD50, 0x9000))
    return [m.decode() for m in __import__("re").findall(rb"[A-Z][A-Za-z ]+: [A-Za-z0-9 .%\-]+", raw)]


goto(1, 0x18)
picture("p1-main")
ids = [e.r16(PV + 0xA5E8 + 0x40 + k * 0x3D0 + 0x94) for k in range(8) if not e.r8(PV + 0xA5E8 + 0x40 + k * 0x3D0 + 0x30)]
check("Main: LEVEL of the pad, seven of the drum, no FILTER and RES, no envelope, no Pitch", len(ids) == 8 and ids[0] == 4 and not set(ids) & {0xC8, 0x11, 0x3C, 0x3E, 0x3F, 0x40}, [hex(i) for i in ids])
touch(224, 19)
frame(n=3)
check("Conf has Poly Mode, Mono", "Poly Mode: Mono" in conf(), conf())
for _ in range(16):                                          # the left knob: down to the Poly Mode row
    turn(0, 200)
PM = [getv(store(1), 0xA0)]
picture("p2-conf")
for _ in range(14):
    turn(1, 600)
    PM.append(getv(store(1), 0xA0))
picture("p3-conf")
check("the knob on it: Mono, Poly 2, and no further", sorted(set(PM)) == [0, 1] and PM[-1] == 1 and "Poly Mode: Poly 2" in conf(), (PM, conf()))
turn(1, -600)
turn(1, -600)
check("... and back at once", getv(store(1), 0xA0) == 0 and "Poly Mode: Mono" in conf(), (getv(store(1), 0xA0), conf()))
touch(288, 19)
frame(n=3)
picture("p4-goat")
NAMES = {}
KN = lambda k: PV + 0xA5E8 + 0x40 + k * 0x3D0
read = lambda a: bytes(uc.mem_read(a, 16)).split(b"\0")[0].decode()
names = lambda: [read(KN(k) + 0x1F8 + 0x31) for k in range(8) if not e.r8(KN(k) + 0x30)]
fl_ = lambda b: struct.unpack(f"<{PSZ // 4}f", b)
moved = lambda a, b: [([*DK] + [f"{k}{i}" for i in range(4) for k in SK_])[i] for i, (u, w) in enumerate(zip(struct.unpack(f"<{PSZ // 4}f", a), struct.unpack(f"<{PSZ // 4}f", b))) if u != w]
was_ = pad(1)
for i, x in ((0, 26), (1, 75), (2, 125), (5, 184), (3, 241), (4, 293)):      # the six pages; the lit block's knob 0 turned on each
    touch(x, 169)
    frame(n=3)
    NAMES[i] = names()
    picture(f"p{4 + i}-goat")
check("GOAT tab: six pages of eight knobs, the pad's FILTER and RES at Tone's end", [len(NAMES[i]) for i in range(6)] == [8] * 6 and NAMES[2][6:] == ["FILTER", "RES"] and len({n for v in NAMES.values() for n in v}) == 47, NAMES)
check("looking at them changes nothing", pad(1) == was_, moved(was_, pad(1)))
touch(241, 169)
frame(n=3)
steps_ = []
for _ in range(60):
    turn(0, 800)
    steps_.append(read(KN(0) + 0xA0 + 0x31))
st_ = read(KN(0) + 0xA0 + 0x31)
turn(1, 400)
got = moved(was_, pad(1))
check("Hit: STROKE picks a stroke, the next knob is that stroke's", st_ == "Hit 4" and [x for i, x in enumerate(steps_) if x != steps_[i - 1]][-3:] == ["Tak", "Ka", "Hit 4"] and len(got) == 1 and got[0].endswith("3"), (steps_, got, NAMES[3]))
touch(32, 169)
frame(n=3)
now = pad(1)
turn(0, 400)
check("Skin: the first knob is Tilt", moved(now, pad(1)) == ["tilt"], moved(now, pad(1)))
touch(30, 19)
frame(n=3)
now = pad(1)
turn(2, 400)
check("Main: Tune", moved(now, pad(1)) == ["tune"] and e.r8(APP + 0x8CC4) == 1, (moved(now, pad(1)), e.r8(APP + 0x8CC4)))
for page_ in range(7):                                       # every knob: what is set is what it shows
    for k in range(8):
        e.call("goat_knob_name", page_, k)
        if not uc.reg_read(UC_ARM_REG_R0) or (page_, k) in ((3, 0), (4, 0)):
            continue
        for v in (0, 1, 500, 999, 1000):
            e.w32(STACK, 1)                                  # the fifth and sixth: stroke, value
            e.w32(STACK + 4, v)
            e.call("goat_knob_set", MEM, 1, page_, k)
            e.call("goat_knob_get", GB + 16 + PADSZ, page_, k, 1)
            r = uc.reg_read(UC_ARM_REG_R0)
            few = {(4, 1): 3, (4, 5): 4, (2, 4): 1}.get((page_, k))      # EXCITER, HAND, FOLD TYPE: one of a few
            NAMES.setdefault("off", []).extend([(page_, k, v, r)] if abs(r - v) > (500 // few + 1 if few else 1) else [])
check("every knob reads back what it was set to", not NAMES.get("off"), NAMES.get("off", [])[:6])
uc.mem_write(GB + 16 + PADSZ, was_)                          # the Bendir again

# ---- 1b1. the pad's FILTER and RES on the Tone page ----
goto(1, 0x18)
touch(288, 19)
frame(n=3)
touch(125, 169)
frame(n=3)
touch(290, 120)                                              # the right block
frame(n=3)
fr_ = [getv(store(1), 0xC8), getv(store(1), 0x11)]
now = pad(1)
turn(2, 900)
turn(3, 900)
fr2 = [getv(store(1), 0xC8), getv(store(1), 0x11)]
check("Tone: FILTER and RES set the pad's own, the drum stays", all(b > a for a, b in zip(fr_, fr2)) and pad(1) == now, (fr_, fr2, moved(now, pad(1))))
picture("p6b-filter")
e.call("padmod_key", 0x0C)
frame(n=4)
on_ = e.r8(MEM + 0x56800 + 0x43E00 + 8)
turn(1, 1200)
turn(3, 900)
e.call("padmod_key", 0x0C)
frame(n=4)
on_ = on_, e.r8(MEM + 0x56800 + 0x43E00 + 8)
s_ = store(1)
rt_ = [struct.unpack("<iHHh", uc.mem_read((e.r32(s_ + 0x10) & 0xFFFFFFFF) + 12 * i, 10)) for i in range(e.r16(s_ + 0x14))]
check("... and INFO there routes an LFO to the one selected", on_ == (1, 0) and [r_[2] for r_ in rt_ if r_[1] == 4] == [0x11], (on_, rt_))
for i_, v in ((0xC8, fr_[0]), (0x11, fr_[1])):
    e.call(0x08093ECC, s_, i_, v & 0xFFFFFFFF)
uc.mem_write(s_ + 0x14, bytes(2))                            # no routes again
touch(40, 120)                                               # the left block
frame(n=3)

# ---- 1b2. the Pitch page and the mod matrix ----
def shown_(page_, k):                                        # a knob's text
    e.w32(STACK, sp0 - 0x400)
    e.w32(STACK + 4, 12)
    e.call("goat_knob_text", GB + 16 + PADSZ, page_, k, 0)
    return read(sp0 - 0x400)


def key(k):
    e.call("padmod_key", k)
    r_ = uc.reg_read(UC_ARM_REG_R0)
    frame(n=4)
    return r_


def routes(q=1):
    s_ = store(q)
    return [struct.unpack("<iHHh", uc.mem_read((e.r32(s_ + 0x10) & 0xFFFFFFFF) + 12 * i, 10)) for i in range(e.r16(s_ + 0x14))]


goto(1, 0x18)
touch(288, 19)
frame(n=3)
touch(184, 169)
frame(n=3)
decay_ = fl_(pad(1))[1]
check("Pitch: ENV TIME starts at a quarter of DECAY, no drop on the Bendir", [shown_(5, k) for k in (1, 2, 5)] == ["0.0st", "%dms" % round(250 * decay_), "-12.0"] and shown_(5, 3) == "0%", ([shown_(5, k) for k in range(8)], decay_))
turn(1, 3000)
OPEN = lambda: e.r8(MEM + 0x56800 + 0x43E00 + 8)
uc.mem_write(APP + 0x14, b"\x01\0")
asked = []
for tab_, x, k in ((288, 125, 0), (288, 125, 1), (288, 125, 2), (288, 184, 0), (288, 184, 1), (288, 184, 2), (288, 184, 3), (288, 241, 0), (288, 241, 1), (288, 241, 2)):
    touch(tab_, 19)
    frame(n=2)
    touch(x, 169)
    frame(n=2)
    turn(k, 200)                                             # it is the selected knob now
    r_ = key(0x0C)
    asked.append((names()[k], r_, OPEN()))
    if OPEN():
        key(0x0C)
        asked[-1] += (OPEN(),)
check("INFO opens the modulation of a knob that is a target, and of no other", asked == [(n, 1, 1, 0) if n in ("FM", "TUNE", "PITCH ENV", "POSITION", "HARD") else (n, 0, 0) for n, *_ in asked], asked)
tgt_ = []
for k in range(8):
    e.call("goat_target", 5, k)
    tgt_.append(uc.reg_read(UC_ARM_REG_R0))
check("Pitch page: TUNE, PITCH ENV, SUB and DECAY are targets", tgt_ == [0xD1, 0x186, 0, 0, 0xEE, 0, 0, 0x188], tgt_)
touch(184, 169)
frame(n=3)
turn(1, 200)
key(0x0C)
turn(1, 1200)                                                # its source: LFO
turn(3, 900)
picture("g9-mod")
key(0x0C)
check("a source and an amount: a route to PITCH ENV's number (lxrpamt)", [r_ for r_ in routes() if r_[2] == 0x186] == [(90, 4, 0x186, 0)], routes())
uc.mem_write(GB + 16 + PADSZ, was_)
goto(1, 0x18)
touch(30, 19)
frame(n=3)

# ---- 1c. the gate on Main; Reset; the project file ----
val = lambda k: read(KN(k) + 0xA0 + 0x31)
NM = names()
gate = NM.index("LPG")
lpd = lambda: (struct.unpack_from("<f", pad(1), 4 * [*DK].index("flt"))[0], struct.unpack_from("<f", pad(1), 4 * [*DK].index("lpd"))[0])
goto(1, 0x18)
touch(30, 19)
frame(n=3)
check("Main: LPG is Off as the files have it", NM == ["LEVEL", "LPG", "TUNE", "DECAY", "MIX FOLD", "SYMMETRY", "SIZE", "STRINGS"] and val(gate) == "Off" and lpd()[0] == 0, (NM, val(gate), lpd()))
KP = MEM + 0x56800 + 0x4FC10
W_, K_ = KP + 4, KP + 8
KPAD = lambda q: bytes(uc.mem_read(KP + 12 + FSZ * q, PSZ))
check("the file's drum is kept as loaded", KPAD(1) == patch(P["Bendir"]) and e.r32(K_) == 2 and e.r32(W_) == 0, (e.r32(K_), e.r32(W_)))


def knob(k, v):
    e.w32(STACK, 0)
    e.w32(STACK + 4, v)
    e.call("goat_knob_set", MEM, 1, 6, k)
    frame(n=2)


knob(2, 500)
t5 = val(gate)
check("LPG at the middle: the gate is on, 390 ms", lpd()[0] == 1 and t5 == "387ms", (lpd(), t5))
knob(2, 1000)
touch(40, 70)                                                # the left block, and the knob LPG by hand
turned = []
for i in range(4):
    b_ = pad(1)
    turn(i, -900)
    turned.append(moved(b_, pad(1)))
    if "flt" in turned[-1]:
        break
picture("p8-gate")
check("LPG turned by hand from Off: the gate is on", lpd()[0] == 1 and val(gate) != "Off", (turned, val(gate), lpd()))
knob(2, 500)
knob(2, 1000)
check("... and Off at the right end, the time stays", val(gate) == "Off" and lpd()[0] == 0 and abs(lpd()[1] - .387) < .001, (val(gate), lpd()))
knob(2, 300)
turn(2, 400)
edited = pad(1)

tree, open_now, nodes, attrs = [], [], {}, {}


def _open():
    el = [read(e.arg(1)), {}, []]
    (open_now[-1][2] if open_now else tree).append(el)
    open_now.append(el)


def _print():
    f = read(e.arg(1)).strip()
    if f.startswith("p="):
        open_now[-1][1].update(p=e.arg(2), v=e.arg(3))
        return
    if f.startswith("pulse%d"):
        open_now[-1][1]["pulse"] = e.arg(2)
        return
    if f == '"':
        return
    k, v = (read(e.arg(2)), e.arg(3)) if f.startswith("%s") else ("k%d" % e.arg(2), e.arg(3))
    open_now[-1][1][k] = v - (1 << 32) if v >> 31 else v


def node(el):
    if el is None:
        return 0
    nodes[id(el) & 0xFFFFFFF | 0x10000000] = el
    return id(el) & 0xFFFFFFF | 0x10000000


def _next():
    el = nodes[e.arg(0)]
    up = next(p for p in list(nodes.values()) if any(c is el for c in p[2]))
    e.ret(node(next((c for c in up[2][[c is el for c in up[2]].index(True) + 1:] if c[0] == read(e.arg(1))), None)))


def _attr():
    el, k = nodes[e.arg(0)], read(e.arg(1))
    h = 0x20000000 + len(attrs) + 1
    attrs[h] = el[1].get(k)
    e.ret(h if k in el[1] else 0)


XML = ((0x0804B810, _open), (0x0804B1C4, _print), (0x0804B30C, lambda: open_now.pop()),
       (0x08049EA4, lambda: e.ret(node(next((c for c in nodes[e.arg(0)][2] if c[0] == read(e.arg(1))), None)))),
       (0x08049F10, _next), (0x0804A4C4, _attr), (0x0804A03C, lambda: (e.w32(e.arg(1), attrs[e.arg(0)]), e.ret(0))))
def _prints():
    open_now[-1][1]["pulse%d" % open_now[-1][1].pop("pulse")] = cstr_(e.arg(1))


def _attrs():
    el, k = nodes[e.arg(0)], read(e.arg(1))
    if k in el[1]:
        uc.mem_write(sp0 - 0x400, el[1][k] + b"\0")
    e.ret(sp0 - 0x400 if k in el[1] else 0)


cstr_ = lambda a: bytes(uc.mem_read(a, 300)).split(b"\0")[0]
NAME_ = "\\MY\\Tak & \"ka\" <1>.wav".encode()                    # stock's writer escapes these
XML += ((0x0804B6E8, _prints), (0x0804A66C, _attrs))
was_stub = {a: e.stubs.get(a) for a, _ in XML}
for a, fn in XML:
    e.stub(a, fn)
fl = lambda b: struct.unpack(f"<{PSZ // 4}f", b)
near = lambda a, b: all(abs(x - y) <= max(1e-4 if x > 1000 else 1e-6, abs(x) * 2e-7) for x, y in zip(fl(a), fl(b)))
uc.mem_write(LXRV + 5, bytes([7]))
uc.mem_write(GB + 16 + PADSZ * 5, patch(P["Round clay"]) + bytes(256) + struct.pack("<I", 0x54414F47))
uc.mem_write(GB + 16 + PADSZ * 5 + PSZ + 64, NAME_)
e.call("goat_give", MEM, 5, GB + 16 + PADSZ * 5)
e.call("lxr_save_xml_b2", 0x1234, MEM, 0, count=50_000_000)
LX = next(t for t in tree if t[0] == "lxr")
lp = {c[1].get("p"): c for c in LX[2] if c[1]["v"] == 7}
check("the project file: a <goat> in each GOAT pad's <lpad>, 114 numbers and the names", sorted(lp) == [1, 5] and [c[2][0][0] for c in lp.values()] == ["goat"] * 2
      and [len(lp[q][2][0][1]) for q in (1, 5)] == [PSZ // 4, PSZ // 4 + 1] and lp[5][2][0][1]["pulse2"] == NAME_ and lp[1][2][0][1]["tune"] == round(fl(edited)[0] * 1e6), ([t[0] for t in tree], LX[2][0][1], list(lp), [(len(c[1]), [x[0] for x in c[2]]) for c in LX[2]]))
uc.mem_write(LXRV, bytes(16))                                # the project is opened: the block is gone, comes a second later
e.call("goat_forget", MEM)
e.w32(GP, 0)
uc.mem_write(GB, b"\xa5" * 0x4000)
e.w32(GB, 0)
doc = ["", {}, [["document", {}, [["session", {}, tree]]]]]
nodes[0x10] = doc
e.call("lxr_load_xml_b2", 0x10, MEM, count=50_000_000)
check("opened: both pads are GOAT, both drums wait", (model(1), model(5), e.r32(W_)) == (7, 7, 0x22) and near(KPAD(1), edited) and near(KPAD(5), patch(P["Round clay"])), (model(1), model(5), hex(e.r32(W_))))
e.w32(GP, GB)
e.call("dyn_poll", MEM)
check("the block comes: each pad has its own drum, as it was turned", near(pad(1), edited) and near(pad(5), patch(P["Round clay"])) and e.r32(W_) == 0 and names_of(5) == ["", NAME_.decode(), "", ""] and names_of(1) == [""] * 4, (moved(edited, pad(1)), hex(e.r32(W_))))
lp[1][2].clear()                                             # a project of GOAT 1a2
lp[5][2][0][1].update(tune=2_000_000_000, decay=-5)
e.call("goat_forget", MEM)
e.call("lxr_load_xml_b2", 0x10, MEM, count=50_000_000)
e.call("dyn_poll", MEM)
check("a project without the drum gets the Taarija; numbers out of range are held", pad(1) == patch(P["Taarija"]) and fl(pad(5))[:2] == (700.0, struct.unpack("<f", struct.pack("<f", .05))[0]), fl(pad(5))[:2])
for a, fn in was_stub.items():
    if fn:
        e.stub(a, fn)
    else:
        e.stubs.pop(a, None)
uc.mem_write(LXRV + 5, bytes([0]))
goto(1)
load("Bendir.ins")
goto(1, 0x18)
touch(30, 19)
frame(n=3)
turn(2, 400)
now = pad(1)
goto(1)
touch(248, 200)                                              # "..."
frame(n=3)
picture("m1-menu")
touch(200, 165)
frame(n=3)
picture("m2-reset")
check("Reset asks once", now != patch(P["Bendir"]) and pad(1) == now and "Tap Reset again" in say(), (say(),))
touch(200, 165)
frame(n=3)
check("Reset again: the drum as it was loaded", pad(1) == patch(P["Bendir"]) and "as it was loaded" in say(), (moved(pad(1), patch(P["Bendir"])), say()))
frame(n=30)

LIST_ = lambda: e.r8(ROOT + 0x3010 + 0xB16C + 0x30)            # 1 = hidden

# ---- 2. over an LXR and a sample pad; two pads two drums; save and load ----
goto(2, 4)
touch(268, 200)                                              # Synth: a list asks which one
frame(n=3)
picture("s1-synth")
ask_ = [(page(), model(2), LIST_())]
touch(268, 200)                                              # again: it closes
frame(n=3)
ask_ += [(page(), model(2), LIST_())]
touch(75, 200)                                               # 1x: its own list, not ours
frame(n=3)
touch(100, 159)
frame(n=3)
ask_ += [(page(), model(2), LIST_())]
check("Synth asks LXR or GOAT, a second tap closes it, 1x keeps its own list", ask_ == [(4, 0, 0), (4, 0, 1), (4, 0, 1)] or ask_ == [(0x3010, 0, 0), (0x3010, 0, 1), (0x3010, 0, 1)], ask_)
touch(268, 200)
frame(n=3)
touch(250, 115)                                              # GOAT: opens Screen 6 directly with Taarija default
frame(n=5)
check("GOAT opens Screen 6 directly with built-in Taarija",
      page() == WAVE and model(2) == 7 and pad(2) == patch(P["Taarija"]),
      (hex(page()), model(2), moved(pad(2), patch(P["Taarija"]))))
load("Fold kick.ins")
frame(n=3)
check("... and Load from Screen 6 ... menu replaces it", page() == WAVE and model(2) == 7 and pad(2) != pad(1), (hex(page()), model(2)))
goto(2, 4)
touch(268, 200)
frame(n=3)
touch(250, 158)                                              # LXR
frame(n=5)
check("(an LXR pad)", 1 <= model(2) <= 6 and shown() == [0] * 4, (model(2), shown()))
load("Naqqara.ins")
frame(n=3)
check("on an LXR pad", model(2) == 7 and pad(2) == patch(P["Naqqara"]) and shown() == [0, 1, 1, 1], (model(2), shown()))
check("the other pad keeps its drum", pad(1) == patch(P["Bendir"]))
sample(3, "\\KIT\\KICK 1.wav")
goto(3)
load("Tbel.ins")
frame(n=3)
check("on a sample pad: no sample left", model(3) == 7 and pad(3) == patch(P["Tbel"]) and cstr(store(3) + 0x18) == "", (model(3), cstr(store(3) + 0x18)))
setv(store(3), 0xA0, 1)
save("Mine")
mine = card.get(DI + "Mine.ins", b"").decode()
check("saved: model, Poly Mode, its numbers, no LXR knobs", "set lxrvoice 7\n" in mine and "set polymode 1\n" in mine and mine.count("\ngoat ") == LN and "lxrwave" not in mine, mine[:200])
goto(2)
load("Mine.ins")
frame(n=3)
check("loaded on another pad: the same drum and Poly Mode", pad(2) == patch(P["Tbel"]) and getv(store(2), 0xA0) == 1)
load("Taarija.ins")
frame(n=3)
check("a drum's own file is Mono", getv(store(2), 0xA0) == 0 and pad(2) == patch(P["Taarija"]))

# ---- 2b. the pulses: files read, the browser on the Exc page ----
def mapped(expr):                                       # a place in struct goat_bank: the compiler's own layout
    src_ = "#include <stdint.h>\n#include \"pm.h\"\n#include \"instr.h\"\n#include \"rack.h\"\nconst uint32_t at[] = {%s};" % ", ".join(expr)
    t = tempfile.mkdtemp()
    open(t + "/o.c", "w").write(src_)
    subprocess.run(["arm-none-eabi-gcc", "-mcpu=cortex-m7", "-mfpu=fpv5-d16", "-mfloat-abi=hard", "-I", os.path.join(HERE, "src"), "-c", t + "/o.c", "-o", t + "/o.o"], check=True)
    subprocess.run(["arm-none-eabi-objcopy", "-O", "binary", "-j", ".rodata", t + "/o.o", t + "/o.bin"], check=True)
    return struct.unpack("<%dI" % len(expr), open(t + "/o.bin", "rb").read())


B_ = lambda f: "__builtin_offsetof(struct pm_bank, %s)" % f
PICK, FILE, PCM, SUM, FSTEP, BANK_SIZE, PAD_KIND = mapped([B_("pick"), B_("file"), B_("pcm"), B_("sum"), "sizeof(struct goat_file)", "sizeof(struct pm_bank)", B_("pad_kind")])
WAVS = {os.path.basename(p): open(p, "rb").read() for p in glob.glob(os.path.join(HERE, "instruments/GOAT/*.wav"))}
for n in {n for p in P.values() for n in p.get("pulse", [""]) if n} - set(WAVS):      # the pulses are not in the repository: another sound in their place
    v = [int(20000 * math.sin(i * i / (900 + 50 * len(n) + ord(n[0]))) * math.exp(-i / 700)) for i in range(4800)]
    WAVS[n] = b"RIFF" + struct.pack("<I", 9636) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, 48000, 96000, 2, 16) + b"data" + struct.pack("<I", 9600) + struct.pack("<4800h", *v)


def disk(n=60):                                              # n frames of the GUI task, the disk task between them
    for _ in range(n):
        e.call("dyn_poll", MEM, count=20_000_000)
        e.call("tune_disk_poll", MEM, count=20_000_000)


def heard(q, k):                                             # what a stroke would play: state, rate, samples
    e.call("goat_pulse_state", MEM, q, k)
    now_, i = uc.reg_read(UC_ARM_REG_R0), e.r8(GB + PICK + 4 * q + k)
    if not i:
        return now_, 0, []
    at, n, rate = struct.unpack("<IIf", uc.mem_read(GB + FILE + FSTEP * (i - 1) + 64, 12))
    return now_, rate, list(struct.unpack("<%dh" % n, uc.mem_read(GB + PCM + 2 * at, 2 * n)))


def pulse(q, k, path):
    uc.mem_write(sp0, path.encode() + b"\0")
    e.call("goat_pulse_set", MEM, q, k, sp0)
    return uc.reg_read(UC_ARM_REG_R0)


READY, BAD, FULL = 2, 3, 4
card.update({DI + n: b for n, b in WAVS.items()})
goto(1)
load("Sample drum.ins")
check("the drum's file names its pulses", names_of(1) == P["Sample drum"]["pulse"], names_of(1))
disk()
own = lambda n: list(struct.unpack("<%dh" % ((len(WAVS[n]) - 44) // 2), WAVS[n][44:]))[:struct.unpack_from("<I", WAVS[n], 24)[0] // 10]      # 100 ms
check("they are read, each file once", [heard(1, k)[2] == own(n) for k, n in enumerate(P["Sample drum"]["pulse"])] == [True] * 4
      and e.r8(GB + PICK + 4) == e.r8(GB + PICK + 7), [(heard(1, k)[:2], len(heard(1, k)[2])) for k in range(4)])
measured = lambda: [e.r32(GB + SUM + 16 * (4 + k) + 12) for k in range(4)]
first_ = measured()
uc.mem_write(GB + 16 + PADSZ + 4 * (len(DK) + SK_.index("xln")), struct.pack("<f", .02))       # LENGTH turned
disk(3)
now_ = measured()
check("each stroke's energy is worked out before it is played, and again after its LENGTH was turned", all(first_) and now_[0] not in (0, first_[0]) and now_[1:] == first_[1:], (first_, now_))

wave = [int(30000 * math.sin(i / 3) * math.exp(-i / 900)) for i in range(6000)]


def wav(bits=16, ch=1, rate=44100, tag=1, ext=0, extra=b"", n=6000, cut=0, size=None):
    one = {8: lambda v: bytes([(v >> 8) + 128]), 16: lambda v: struct.pack("<h", v), 24: lambda v: struct.pack("<i", v << 8)[:3],
           32: lambda v: struct.pack("<f", v / 32768) if tag == 3 else struct.pack("<i", v << 16)}[bits]
    d = b"".join(one(wave[i]) + one(0) * (ch - 1) for i in range(n))
    fmt = struct.pack("<HHIIHH", 0xFFFE if ext else tag, ch, rate, rate * ch * bits // 8, ch * bits // 8, bits)
    if ext:
        fmt += struct.pack("<HHIH", 22, bits, 0, tag) + bytes(14)
    b = b"WAVE" + b"fmt " + struct.pack("<I", len(fmt)) + fmt + extra + b"data" + struct.pack("<I", size if size is not None else len(d)) + d
    return b"RIFF" + struct.pack("<I", len(b)) + b[:len(b) - cut]


KINDS = {"16 bit": (wav(), 0), "8 bit": (wav(8), 256), "24 bit": (wav(24), 0), "32 bit": (wav(32), 1), "float": (wav(32, tag=3), 1),
         "extensible 24": (wav(24, ext=1), 0), "stereo, one side": (wav(ch=2), None), "long LIST first": (wav(extra=b"LIST" + struct.pack("<I", 5001) + bytes(5002)), 0),
         "48 kHz": (wav(rate=48000), 0), "header says too much": (wav(n=1000, size=9_000_000), 0), "cut off": (wav(n=2000, cut=2000), 0)}
bad_ = {}
for n, (b, near_) in KINDS.items():
    card["\\MY\\" + n + ".wav"] = b
    pulse(1, 2, "\\MY\\" + n + ".wav")
    disk(24)
    is_, rate, got_ = heard(1, 2)
    want_n = {"48 kHz": 4800, "header says too much": 1000, "cut off": 1000}.get(n, 4410)
    want_ = [w / 2 for w in wave[:want_n]] if near_ is None else wave[:want_n]
    if is_ != READY or len(got_) != want_n or max(abs(a - b) for a, b in zip(got_, want_)) > (near_ or 1) or rate != (48000 if n == "48 kHz" else 44100):
        bad_[n] = (is_, rate, len(got_))
check("every kind of wave file: the first 100 ms, as they are", not bad_, bad_)
WRONG = {"no wave": b"hello" * 20, "empty": b"", "no data": wav()[:36], "12 bit": wav().replace(struct.pack("<HH", 2, 16), struct.pack("<HH", 2, 12), 1), "3 samples": wav(n=3),
         "endless chunk": wav(extra=b"JUNK" + b"\xff" * 4)}
bad_ = {}
for n, b in WRONG.items():
    card["\\MY\\" + n + ".wav"] = b
    pulse(1, 2, "\\MY\\" + n + ".wav")
    disk(45)
    if heard(1, 2) != (BAD, 0, []):
        bad_[n] = heard(1, 2)[:2]
pulse(1, 2, "Not there.wav")
disk(5)
check("no wave file, or none there: nothing is played, the others stay", not bad_ and heard(1, 2)[0] == BAD and heard(1, 0)[2] == own("Tap.wav"), (bad_, heard(1, 2)[:2]))
card[DI + "Not there.wav"] = wav(n=500)
pulse(1, 2, "Not there.wav")
disk(5)
check("picked again once it is there", heard(1, 2)[2] == wave[:500])
card["\\MY\\192.wav"] = wav(rate=192000, n=6000)
for i in range(20):
    card["\\MY\\big%d.wav" % i] = wav(n=4410)
for q in (2, 3, 5, 7):
    uc.mem_write(LXRV + q, bytes([7]))
    uc.mem_write(GB + 16 + PADSZ * q, patch(P["Taarija"]) + bytes(256) + struct.pack("<I", 0x54414F47))
    uc.mem_write(GB + PAD_KIND + q, bytes([7]))
    for k in range(4):
        pulse(q, k, "\\MY\\big%d.wav" % ("2357".index(str(q)) * 4 + k))
disk(200)
sts = [heard(q, k)[0] for q in (2, 3, 5, 7) for k in range(4)]
check("more than there is room for: the last ones say so, no other is hurt", READY in sts and FULL in sts and heard(1, 0)[2] == own("Tap.wav") and heard(2, 0)[2] == wave[:4410], sts)
uc.mem_write(LXRV + 2, bytes([0]))
uc.mem_write(LXRV + 3, bytes([0]))
lost = [(q, k) for q in (5, 7) for k in range(4) if heard(q, k)[0] == FULL]
for q, k in lost:
    pulse(q, k, names_of(q)[k])
disk(100)
check("pads that let go make room", len(lost) > 0 and all(heard(q, k)[2] == wave[:4410] for q in (5, 7) for k in range(4)), (lost, [heard(q, k)[0] for q in (5, 7) for k in range(4)]))
uc.mem_write(LXRV + 2, bytes([7]))
uc.mem_write(LXRV + 3, bytes([7]))
uc.mem_write(LXRV + 5, bytes([0]))
uc.mem_write(LXRV + 7, bytes([0]))
pulse(1, 3, "Click.wav")
e.call("dyn_poll", MEM)
e.w32(GP, 0)                                                 # the block goes while a file is being read
e.call("tune_disk_poll", MEM)
e.call("dyn_poll", MEM)
uc.mem_write(GB, b"\xa5" * BANK_SIZE)
e.w32(GB, 0)
e.call("dyn_poll", MEM)
check("no block: nothing is written into what was there", bytes(uc.mem_read(GB + 4, 400)) == b"\xa5" * 400)
e.w32(GP, GB)
load("Sample drum.ins")
disk()
check("... and with the new one they are read again", heard(1, 1)[2] == own("Click.wav"), heard(1, 1)[:2])

goto(1, 0x18)
touch(288, 19)
touch(288, 169)
touch(60, 70)
frame(n=3)
RKKIT, LOADB = mapped(["__builtin_offsetof(struct rack_state, kit)", "__builtin_offsetof(struct in_state, load)"])
shows = lambda t: t.encode() + b"\0" in bytes(uc.mem_read(INS, 0x400))
for _ in range(60):
    turn(0, -800)
    if read(KN(0) + 0xA0 + 0x31) == "Dum":
        break
frame(n=3)
picture("e1-exc")
kinds, hands = [], []
for lst, n_, d_ in ((kinds, 1, -800), (kinds, 1, 800), (hands, 1, 800), (hands, 1, -800)):   # the right block's second is HAND
    if lst is hands and d_ > 0:
        touch(200, 70)
    for _ in range(45):
        turn(n_, d_)
        lst.append(read(KN(n_ + 4 * (lst is hands)) + 0xA0 + 0x31))
runs = lambda v: [x for i, x in enumerate(v) if not i or x != v[i - 1]]
check("EXCITER and HAND by slow turns: every one is reached, up and down", runs(kinds) == ["Sample", "Burst", "Contact", "Pulse", "Contact", "Burst", "Sample"]
      and len(set(hands)) == 5 and len(runs(hands)) == 9, (runs(kinds), runs(hands)))
touch(60, 70)
check("Exc: the stroke's file by its name", shows("Tap"), bytes(uc.mem_read(INS, 0x400))[-0x100:])
e.w32(APP + 0x8CC4, 0)
card[DI + "My own pulse with a long name.wav"] = wav(n=700)


def import_(name):
    touch(180, 200)
    frame(n=3)
    was = page(), text(APP + 0xE990), asked[-1:]
    pick(name, 0)
    disk(10)
    frame(n=3)
    return was


def browsed(n_):                                             # a picture of the browser with files in it
    touch(180, 200)
    files[:] = n_
    e.w32(0x2401F7F4, len(files))
    uc.mem_write(MSG, struct.pack("<HHIHHIiI", 0x69, 0, TAG, 0, 0, 0, 0, 0))
    e.call(0x080B2E28, BR, MSG, count=400_000_000)
    frame(n=3)
    picture("e2-browser")
    goto(1, 0x1B)
    settle(20)


browsed(sorted(WAVS))
br = import_("My own pulse with a long name.wav")
check("a tap opens the browser in \\INSTRUMENTS, for *.wav", br == (BROWSER, "*.wav", ["\\INSTRUMENTS"]), br)
picture("e3-own")
check("Load: back on the Exc page, the stroke has the file, exciter Sample", page() == 0x732D8 and names_of(1)[0] == "My own pulse with a long name.wav" and heard(1, 0)[2] == wave[:700]
      and e.r8(APP + 0x8CC4) == 1 and shows("My own ..g name"), (hex(page()), names_of(1), heard(1, 0)[:2], e.r8(APP + 0x8CC4)))
uc.mem_write(GB + 16 + PADSZ + 4 * (len(DK) + SK_.index("xc")), struct.pack("<f", 0))
frame(n=2)
check("another exciter: Load pulse", shows("Load pulse"))
save_ = names_of(1)
import_("My own notes.txt")
check("no wave file picked: said, nothing changed", page() == 0x732D8 and shows("WAV files only") and names_of(1) == save_, (hex(page()), names_of(1)))
ms[0] += 5000
frame(n=2)
check("... for a while", shows("Load pulse"))
card[DI + "x" * 80 + ".wav"] = wav(n=700)
import_("x" * 80 + ".wav")
check("a name that is too long: said, nothing changed", page() == 0x732D8 and shows("Name too long") and names_of(1) == save_, names_of(1))
ms[0] += 5000
frame(n=2)
touch(180, 200)
frame(n=3)
e.call(0x0809EAEC, APP, 6, 0, 0, count=400_000_000)          # the browser's back arrow
frame(n=3)
settle(20)
check("left by its back arrow: the Exc page again", page() == 0x732D8 and names_of(1) == save_ and e.r8(RACK + RKKIT) == 0, hex(page()))
touch(241, 169)
frame(n=3)
picture("e4-hit")
check("the Hit page has the pad's name again, no file button", e.r8(INS + LOADB + 0x30) == 1)
touch(30, 19)
frame(n=3)
picture("e5-main")
goto(1)
save("Own drum")
text_ = card.get(DI + "Own drum.ins", b"").decode()
check("the instrument file has the names", "\ngoat pulse1 My own pulse with a long name.wav\n" in text_ and "\ngoat pulse4 Tap.wav\n" in text_, text_[-300:])
load("Bendir.ins")
check("a drum without pulses: no names stay", names_of(1) == [""] * 4, names_of(1))
load("Own drum.ins")
disk(20)
check("loaded again: its pulses too", heard(1, 0)[2] == wave[:700] and heard(1, 1)[2] == own("Click.wav"), heard(1, 0)[:2])
for q in (1, 2, 3, 5, 7):
    uc.mem_write(LXRV + q, bytes([7 if q < 4 else 0]))
goto(3)
load("Tbel.ins")
goto(1)
load("Bendir.ins")
goto(2)
load("Taarija.ins")
frame(n=3)

# ---- 3. the Model knob ----
SETM = lambda q, v: (e.w32(STACK, v), e.call("lxr_set_param_b2", MEM, e.r32(MEM + 0x56800 + 0x37780), q, 0x17A))
SETM(2, 6)
frame(n=3)
picture("g2-hihat")
check("Model to HiHat: the knobs are back", model(2) == 6 and shown() == [0] * 4, (model(2), shown()))
SETM(2, 99)
frame(n=3)
check("the last model is Lotar", model(2) == 8 and shown() == [0, 1, 1, 1], (model(2), shown()))
load("KICK 1.ins") if DI + "KICK 1.ins" in card else None
goto(5, 4)
frame(n=3)

# ---- 4. not for a kit's slot ----
goto(PADQ)
fill()
goto(PADQ)
p0 = paths()
check("(a sample kit shows no knobs)", shown() == [1] * 4, shown())
load("Taarija.ins", SLOAD)
check("a sample kit's slot refuses it", paths() == p0 and "own pad" in say(), say())
goto(2)
check("back on the GOAT pad", shown() == [0, 1, 1, 1], shown())

# ---- 5. a project load takes the drums away, and nothing is left waiting ----
card[DI + "x.ins"] = FILES["Khishba"]
e.w32(GP, 0)
load("x.ins")
uc.mem_write(LXRV, bytes(16))
e.call("dyn_poll", MEM)
SETM(2, 7)
e.w32(GP, GB)
uc.mem_write(GB + 16 + PADSZ * 2, b"\0" * PSZ)
e.call("dyn_poll", MEM)
check("a pad that was cleared gets no late drum", pad(2) == b"\0" * PSZ)
print(f"{fails} failed" if fails else "all passed")
sys.exit(1 if fails else 0)
