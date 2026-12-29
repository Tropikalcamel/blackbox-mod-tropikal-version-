"""The drum rack and sequences (LXR 1e, 2026-12-29).

Part 1, the engine: the real router (0x08050464) and the real recorder (0x0805c810, its note end 0x0805c970) with a Keys scale that
leaves out some of the slots' keys: a rack note is recorded on its own key, another pad's note goes onto the scale as in stock. Of the
player only its call (0x0805d2a4) is run.
Part 2, the screens (as test_rackflow.py: the GUI's root object, touches, two layers): recording on, a slot pressed on Keys turns an
empty sequence into a Keys sequence that plays the rack; the piano roll then opens on the eight slots, numbered 1 to 8, and Fold still
gives Off and Notes.
Stand-ins: the queues between engine and app, the undo copy, the storage. NOT run: the clock, the pairing of note starts and ends.

    python3 test_rackseq.py [folder for pictures]
"""
import os
import struct
import sys

PICDIR = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else None
HERE = os.path.dirname(os.path.abspath(__file__))
os.chdir(HERE)
sys.argv = sys.argv[:1] + ([PICDIR] if PICDIR else [])
_s = open("test_rackflow.py", encoding="utf-8").read()
_a, _b, _c = (_s.index(t) for t in ('touch(120, 80)\ncheck("one press selects slot 2', "# ---- Keys: only the slots", 'keys_button()\npicture("7-keys")'))
exec(compile(_s[:_a] + 'CELL, PADQ = 0x12, 6\nfiles[:] = [f"S{i}.wav" for i in range(8)]\nload_all("\\\\KIT", 1)\nframe(n=60)\n' + _s[_b:_c],
             "test_rackflow.py", "exec"))
u16 = lambda a: struct.unpack("<H", uc.mem_read(a, 2))[0]


def hook(at, f):
    uc.hook_add(UC_HOOK_CODE, lambda *a: f(), None, at, at)


# ---- 1. the engine ----
ROUTER, BUS, Q, SEQ, SCALE, RAM = 0x70180000, 0x70190000, 0x70191000, 0x701A0000, 0x701B0000, [0x701C0000]
feed, sent, timed = [], [], []
real = {a: e.stubs.pop(a, None) for a in (0x0805F2C8, 0x0804F4D4, 0x0805F460, 0x0805F32C, 0x0804F504, 0x0805F4B4, 0x0804436C, 0x08069C38)}


def msg(cmd, pad, a, b, c=0, d=0):
    return struct.pack("<BxxxIIIIHH", cmd, 0, pad, a, b, c, d)


def _read():
    i, out = e.arg(1), e.arg(2)
    if i < len(feed):
        uc.mem_write(out, feed[i])
    e.ret(int(i < len(feed)))


def _alloc():
    RAM[0] += 0x1000
    e.ret(RAM[0])


e.stub(0x0805F2C8, lambda: e.ret(Q))
e.stub(0x0804F4D4, _read)
e.stub(0x0805F460, lambda: (sent.append(struct.unpack("<BxxxIIIIHH", uc.mem_read(e.arg(1), 24))), e.ret(0)))
e.stub(0x0805F32C)
e.stub(0x0804F504)
e.stub(0x0805F4B4, lambda: (timed.append(bytes(uc.mem_read(e.arg(1), 0x18))), e.ret(0)))
e.stub(0x0804436C, _alloc)
e.stub(0x08069C38)
e.w32(BUS, BUS + 0x100)
for i in range(16):
    e.w32(0x240150F0 + 4 * i, (i // 4) << 8 | i % 4)        # the engine's table of pads (0x08051010)
e.call(0x0804F578, ROUTER, count=5_000_000)


def route(m):
    feed[:] = [m]
    sent.clear()
    e.call(0x08050464, ROUTER, BUS, count=5_000_000)
    return [s for s in sent if s[0] in (2, 3)]


SEQ1 = 0x10000
for pad, p, v in ((0x400, 0xAF, SEQ1), (SEQ1, 0xB7, 1), (SEQ1, 0xB9, 6)):
    route(msg(0x39, pad, p, v))
KEYNOTES = [36, 38, 40, 41, 43, 45, 47, 48]
got = [route(msg(0x42, 0x102, n, 100, 1)) for n in KEYNOTES]
check("the eight slots go to the sequence that plays the rack", [(m[0][3], m[0][5]) for m in got if m] == [(n, 0x106) for n in KEYNOTES], got)
check("another pad's notes do not", not route(msg(0x42, 0x101, 38, 100, 1)))

e.w32(SEQ + 0xC20, SEQ + 0x320)
uc.mem_write(SEQ + 0x51, b"\1")
uc.mem_write(SEQ + 0x5F, b"\1")
e.w32(SEQ + 0x320 + 0x24, SCALE)
uc.mem_write(SCALE, bytes([5, 1, 3, 6, 8, 10]) + bytes(10) + struct.pack("<I", 5))      # five notes, none on most white keys


def record(at, cmd, note, chan):
    uc.mem_write(SCRATCH_MSG, msg(cmd, SEQ1, note, 100, chan))
    timed.clear()
    e.call(at, SEQ, SCRATCH_MSG, BUS, 0, count=2_000_000)
    return struct.unpack_from("<H", timed[0], 0x10)[0]


SCRATCH_MSG = BUS + 0x200
stock = []
for n in KEYNOTES:
    e.call(0x0806E960, SEQ + 0x320 + 0x24, n)
    stock.append(e.arg(0))
check("the test's scale moves the slots' keys", stock != KEYNOTES, stock)
check("recorded: each slot on its own key", [record(0x0805C810, 2, n, 0x106) for n in KEYNOTES] == KEYNOTES)
check("... and its end", [record(0x0805C970, 3, n, 0x106) for n in KEYNOTES] == KEYNOTES)
check("another pad's note: onto the scale, as stock", [record(0x0805C810, 2, n, 0x105) for n in KEYNOTES] == stock
      and [record(0x0805C970, 3, n, 0x105) for n in KEYNOTES] == stock)


def played(chan):                                             # the player's own call, its pad code on the stack
    out = []
    for n in KEYNOTES:
        sp = 0x701D0000
        uc.mem_write(sp, bytes(0x100))
        uc.mem_write(sp + 0x32, struct.pack("<H", chan))
        uc.reg_write(UC_ARM_REG_SP, sp)
        uc.reg_write(UC_ARM_REG_R0, SEQ + 0x320 + 0x24)
        uc.reg_write(UC_ARM_REG_R1, n)
        uc.emu_start(0x0805D2A4 | 1, 0x0805D2A8, count=100_000)
        out.append(e.arg(0))
    return out


check("played: each slot, another pad on the scale", played(0x106) == KEYNOTES and played(0x105) == stock and played(0) == stock)
for a, s in real.items():
    e.stubs.pop(a, None)
    if s:
        e.stubs[a] = s

# ---- 2. the screens ----
def store(pattern=0):
    uc.mem_write(REF, struct.pack("<IHH", REF_TAG, 0x100, 0))
    e.call(0x08097CE8, APP, REF, pattern)
    return e.arg(0)


def get(p):
    e.call(0x08093E9C, store(), p)
    return e.arg(0)


keep = bytes(uc.mem_read(APP, 0x10000))                     # the app's own constructor, for its sequences only
e.call(0x080973A8, APP, count=400_000_000)
seqs = bytes(uc.mem_read(APP + 0x1C00, 0xDC0))
uc.mem_write(APP, keep)
uc.mem_write(APP + 0x1C00, seqs)
uc.mem_write(MSG, b"\x47")
for i in range(4):
    e.call(0x08094A1C, store(i), MSG, count=5_000_000)
for i in range(16):
    uc.mem_write(0x2402EE60 + i * 8, struct.pack("<IHH", REF_TAG, (i // 4) << 4 | i % 4, 0))
e.call(0x080C0400)                                          # the roll view's own table of pads (a startup step)
uc.mem_write(APP + 0x1C, struct.pack("<H", 0x100))          # sequence 1 is the current one
e.stub(0x08098254)                                          # the undo copy
notes_on = []
hook(0x0804C61C, lambda: notes_on.append((e.arg(1), e.arg(2), e.r32(uc.reg_read(UC_ARM_REG_SP)))))
keys_button()
uc.mem_write(MSG, struct.pack("<HHIHHIiI", 0, 0, TAG, 0, 0, 1, 0, 0))
e.call(0x0809AC60, APP, MSG, count=400_000_000)              # the record key
frame(n=4)
check("an empty Pads sequence, recording", get(0xB7) == 0 and e.r8(APP + 0x8CC1) == 1)
e.w32(store() + 0x1C, 1)
touch(120, 140)
check("stock: a Pads sequence that has notes stays one, so the slot is not recorded", get(0xB7) == 0)
e.w32(store() + 0x1C, 0)
notes_on.clear()
touch(120, 140)
check("a slot pressed on Keys: a Keys sequence that plays the rack", (get(0xB7), get(0xB9)) == (1, 6), (get(0xB7), get(0xB9)))
check("... and the slot plays", notes_on == [(0x102, 38, 0)], notes_on)

EVENTS = [(0, 36), (2, 40), (4, 38), (6, 41), (8, 36), (10, 45), (12, 38), (14, 47), (15, 48)]


def _event():                                                # the sequence's events, as test_pianofold.py feeds them
    i = e.arg(1)
    if i < len(EVENTS):
        step, n = EVENTS[i]
        uc.mem_write(e.arg(2), struct.pack("<BBHIIIHH", 1, 0, 0x106, step * 960, 960, 100 + i, n, 100))
    e.ret(int(i < len(EVENTS)))


e.stub(0x0806381C, _event)
e.stub(0x08063814)
e.stub(0x08097D48)
whole = bytes(uc.mem_read(ROOT, 0x100000))
at = whole.index(struct.pack("<I", 0x080F1658))
ROLLV = ROOT + at
R = ROLLV + 0x38


def refresh(flag=0):
    uc.mem_write(MSG, struct.pack("<HHIHHiii", 0x66, 0, TAG, u16(ROLLV + 0xB494), 0, flag, 0, 0))
    e.call(0x080C130C, ROLLV, MSG, count=100_000_000)


def rows():
    out = []
    for i in range(e.r32(R + 0xA040)):
        e.call(0x080BABF6, R, i)
        out.append(e.arg(0))
    return out


uc.mem_write(ROLLV + 0xB494, struct.pack("<H", 0x100))
e.call(0x080AB4FC, STAGE, ROLLV, count=100_000_000)
frame(n=2)
refresh(1)
frame(n=4)
picture("8-roll")
check("the roll shows the rack's eight slots and nothing else", sorted(rows()) == KEYNOTES, rows())
fold = lambda: (e.r8(R + 0xB2B4), e.r8(R + 0xB2B5))
e.call("pf_set", R, 0, count=50_000_000)
refresh()
frame(n=3)
check("Fold Off: all keys, and it stays so", fold() == (0, 4) and len(rows()) > 8, (fold(), len(rows())))
picture("9-roll-off")
e.call("pf_set", R, 1, count=50_000_000)
check("Fold Notes: the keys in use", sorted(rows()) == [36, 38, 40, 41, 45, 47, 48], rows())
refresh()
check("... and it stays", fold() == (1, 0), fold())
e.call("pf_set", R, 2, count=50_000_000)
check("Fold Scale: the slots again", sorted(rows()) == KEYNOTES and fold() == (1, 2), (rows(), fold()))
uc.mem_write(REF, struct.pack("<IHH", REF_TAG, 0x100, 0))
e.call(0x08093ECC, store(), 0xB9, 5)                         # the sequence plays another pad now
refresh()
check("another play pad: the slots go", fold() == (0, 0), fold())
e.call(0x08093ECC, store(), 0xB9, 6)
refresh()
check("the rack again: the slots are back", sorted(rows()) == KEYNOTES and fold() == (1, 2), (rows(), fold()))

print(f"{fails} failed" if fails else "all passed")
sys.exit(1 if fails else 0)
