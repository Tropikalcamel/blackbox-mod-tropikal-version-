"""Macro snapshots A / B, the instant switch and the parked morph (src/macro2.c; nothing calls the morph yet).

Runs the BUILT seqmod image's own bank 2 code with stock's real song cell routines (FUN_08093e9c / FUN_08093ecc) on a
real store of 24 entries. Checked: Grab takes the 8 knobs and changes nothing; picking a snapshot never jumps (the
largest step in any block is the straight line's), lands exactly, in the Trns time at the song's tempo; Trns 0 still
glides; a new pick starts from where the knobs are; a knob turned by hand leaves the morph; a preset load
(dyn_release's macro_stop) stops it; the other song cell entries are never touched; no memory = feed only.
"""
import re
import struct
import sys

from emu import Emu

BUILT = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


ENGINE, MEM, STORE, ENTRIES = 0x70000000, 0xC0000000, 0x240230C0, 0x2407C000
STATE, BPM = MEM + 0x56800 + 0x49B10, MEM + 0x56800 + 0x37800 + 4
IDS = [0x113, 0x114, 0x115, 0x116, 0x117, 0x140, 0x141, 0x142]
AB = [0x102, 0x103, 0x104, 0x105, 0x107, 0x10B, 0x10C, 0x12C]
OTHER = [0x9, 0xA, 0xB, 0xC, 0xD, 0xE, 0xF, 0x13E]
OBJS = [int(x, 16) for x in re.search(r"#define\s+MACRO_SRC_OBJS\s+(.*)", open("src/macro.h").read()).group(1).split(",")]
BLOCK = 128
e = Emu(BUILT, "out/cave.elf")
e.uc.mem_map(ENGINE, 0x20000)
e.uc.mem_map(MEM, 0x100000)


def fresh(vals, bpm=120.0):
    e.uc.mem_write(STATE, b"\xa5" * 0x100)                     # as power-on leaves the SDRAM; master_alloc clears the magic
    e.w32(STATE, 0)
    e.uc.mem_write(BPM, struct.pack("<f", bpm))
    ents = [(i, 7000 + i) for i in OTHER] + list(zip(IDS, vals)) + [(i, 0) for i in AB]
    e.uc.mem_write(ENTRIES, b"".join(struct.pack("<HHi", i, 0, v) for i, v in ents))
    e.w32(STORE + 4, ENTRIES)
    e.uc.mem_write(STORE + 0xA, struct.pack("<HH", len(ents), 64))


def cell():
    return [struct.unpack("<HHi", bytes(e.uc.mem_read(ENTRIES + k * 8, 8)))[2] for k in range(24)]


def knobs():
    return cell()[8:16]


def turn(i, v):
    e.w32(ENTRIES + (8 + i) * 8 + 4, v)


def src():
    return [struct.unpack("<f", bytes(e.uc.mem_read(ENGINE + o + 4, 4)))[0] for o in OBJS]


def feed(mem=MEM, n=BLOCK):
    e.call("macro_feed", ENGINE, mem, n)


# s0 is the float argument (hard float)
def morph(which, beats):
    from unicorn.arm_const import UC_ARM_REG_S0
    e.uc.reg_write(UC_ARM_REG_S0, struct.unpack("<I", struct.pack("<f", beats))[0])
    e.call("macro_morph", MEM, which)


def run_to_end(limit=100000):
    """-> (blocks until the morph ends, the largest source step in one block)"""
    prev, big = src(), 0.0
    for n in range(1, limit):
        feed()
        now = src()
        big, prev = max(big, max(abs(a - b) for a, b in zip(now, prev))), now
        if not e.uc.mem_read(STATE + 12, 1)[0]:
            return n, big
    return None, big


A, B = [0, 100, 200, 300, 400, 500, 600, 1000], [1000, 900, 200, 0, 401, 333, 0, 1]
fresh(A)
feed()
e.call("macro_grab", MEM, 0)
check("Grab A changes no knob and no other song cell entry", cell()[:16] == [7000 + i for i in OTHER] + A, cell())
check("...and stores them as value + 1 in the A half", cell()[16:] == [a + 1 for a in A], cell()[16:])
for i, v in enumerate(B):
    turn(i, v)
e.call("macro_grab", MEM, 1)
feed()
for _ in range(20):
    feed()
check("no morph until one is asked for: the knobs stay", knobs() == B, knobs())

beats, bpm = 2.0, 120.0
blocks = beats * 60 / bpm * 48000 / BLOCK
morph(0, beats)
check("picking A changes nothing by itself (the glide starts on the next audio block)", knobs() == B, knobs())
n, big = run_to_end()
check(f"B -> A over 2 beats at 120 BPM: {blocks:.0f} blocks", n is not None and abs(n - blocks) <= 1, n)
check("no jump: the largest source step in a block is the straight line's", big <= 1.0 / blocks * 1.05, (big, 1 / blocks))
check("lands exactly on A", knobs() == A and all(abs(s - a / 1000) < 1e-6 for s, a in zip(src(), A)), (knobs(), src()))
check("the other song cell entries were never touched", cell()[:8] == [7000 + i for i in OTHER], cell()[:8])

fresh(A, bpm=60.0)
e.call("macro_grab", MEM, 0)
for i, v in enumerate(B):
    turn(i, v)
feed()
morph(0, 1.0)
n, _ = run_to_end()
check("the time follows the tempo: 1 beat at 60 BPM = 375 blocks", n is not None and abs(n - 375) <= 1, n)

for i, v in enumerate(B):
    turn(i, v)
feed()
morph(0, 0.0)
n, big = run_to_end()
check("Trns 0 still glides (1/4 beat at 60 BPM, 94 blocks)", n is not None and abs(n - 93.75) <= 1 and big < 0.012, (n, big))

# a new pick half way
fresh(A)
e.call("macro_grab", MEM, 0)
for i, v in enumerate(B):
    turn(i, v)
e.call("macro_grab", MEM, 1)
feed()
morph(0, 2.0)
for _ in range(187):
    feed()
mid, before = knobs(), src()
morph(1, 2.0)
feed()
check("picking B half way to A starts from where the knobs are", all(abs(a - b) < 0.005 for a, b in zip(src(), before))
      and 400 < mid[0] < 600, (mid, before, src()))
n, _ = run_to_end()
check("...and lands exactly on B", knobs() == B, knobs())

# the instant switch (stage 1)
for w, want in ((0, A), (1, B), (0, A)):
    e.call("macro_recall", MEM, w)
    feed()
    check(f"switch to {'AB'[w]}: the 8 knobs and sources are there on the next block",
          knobs() == want and all(abs(s - v / 1000) < 1e-6 for s, v in zip(src(), want)), knobs())
morph(1, 2.0)
for _ in range(50):
    feed()
e.call("macro_recall", MEM, 0)
for _ in range(400):
    feed()
check("a switch ends a running morph", knobs() == A, knobs())
fresh(B)
e.call("macro_recall", MEM, 0)
e.call("macro_recall", MEM, 1)
check("a snapshot never grabbed leaves the knobs alone", knobs() == B, knobs())
e.call("macro_grab", MEM, 1)
e.call("macro_recall", MEM, 0)
check("...A too, after only B was grabbed", knobs() == B and cell()[16:] == [(b + 1) * 10000 for b in B], cell()[16:])
fresh(A)
e.call("macro_grab", MEM, 0)
for i, v in enumerate(B):
    turn(i, v)
e.call("macro_grab", MEM, 1)
feed()

# a knob turned by hand
morph(0, 2.0)
for _ in range(100):
    feed()
turn(1, 777)
n, _ = run_to_end()
check("a knob turned during the morph keeps its value, the other 7 reach A", knobs() == [A[0], 777] + A[2:], knobs())

# a preset load
for i, v in enumerate(B):
    turn(i, v)
feed()
morph(0, 2.0)
for _ in range(50):
    feed()
e.uc.mem_write(STATE + 8, bytes(e.uc.mem_read(STATE + 4, 4)))     # macro_stop, as inlined in dyn_release (checked below)
e.uc.mem_write(STATE + 12, b"\0")
new = [5, 5, 5, 5, 5, 5, 5, 5]
for i, v in enumerate(new):
    turn(i, v)
for _ in range(400):
    feed()
check("after a preset load the new project's values stay", knobs() == new, knobs())
dyn = open("src/dynmem.c", encoding="utf-8").read()
body = dyn[dyn.index("int dyn_release("):]
check("dyn_release stops the morph before every accepted load, after the 'already loading' return",
      0 < body.index("if (loading())") < body.index("macro_stop(mem);") < body.index("s->requests++"))

# no SDRAM
fresh(B)
feed(mem=0)
check("no memory: the macros still feed, nothing else happens", all(abs(s - b / 1000) < 1e-6 for s, b in zip(src(), B)) and knobs() == B)
check("the state fits its 0x100 and the block's end moved with it",
      "#define DYN_END       (DYN_ORIGIN + 0x4a810u)" in open("src/dyn.h").read() and "0x56800u + 0x49b10u}" in open("src/master.c", encoding="utf-8").read())
print(f"{fails} failed")
sys.exit(1 if fails else 0)
