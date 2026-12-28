"""PIT 3c: Intiqal only moves to maqamat whose notes the home tuning has (gen_intiqal_fit.py -> src/gen_intiqal_fit.c).

1. The table is the script's for today's scales and Allami data, and its numbering is gen_pitch.c's (gen_intiqal_count, every home).
2. The engine itself, run through gen_pitch_run as the player does: every moved note lands within a comma of a key the home tuning has.
Not covered: how the moves sound.
"""
import random
import re
import struct
import sys

import gen_intiqal_fit as F

TSRC = open("test_gen_tune.py", encoding="utf-8").read()
exec(compile(TSRC[:TSRC.index("# ---- every scale on every root")], "rig", "exec"))
exec(compile(TSRC[TSRC.index("def key_for("):TSRC.index("off, micro, moved")], "rig2", "exec"))

t = open("src/gen_intiqal_fit.c", encoding="utf-8").read()
nums = [[int(x) for x in b.split(",") if x.strip()] for b in re.findall(r"= \{([^}]*)\}", t)]
AT, DATA = nums
P = 0x24076400
bad_n, bad_b, total, kept = [], [], 0, 0
for j, sc in enumerate(F.SLOTS):
    for root in range(12):
        f = F.fits(sc, root)
        e.uc.mem_write(P, struct.pack("<6HhBBBBBBBBBb", 0, 0, 0, 0, 0, 0, 0, 0, sc, root, 0, 0, 0, 0, 0, 0, 0))
        e.call("gen_intiqal_count", P)
        n = e.uc.reg_read(UC_ARM_REG_R0)
        if n != len(f):
            bad_n.append((sc, root, n, len(f)))
        at = AT[j * 12 + root]
        got = [bool(DATA[at + 2 + (i >> 3)] >> (i & 7) & 1) for i in range(len(f))] if at else [False] * len(f)
        if got != f or (at and DATA[at] | DATA[at + 1] << 8 != sum(f)):
            bad_b.append((sc, root))
        e.call("gen_intiqal_fit", sc, root)
        if e.uc.reg_read(UC_ARM_REG_R0) != e.sym["gen_fit"] + at:
            bad_b.append((sc, root, "lookup"))
        total += len(f)
        kept += sum(f)
check("the engine counts the same moves as the script, 81 maqamat x 12 roots", not bad_n, bad_n[:5])
check("src/gen_intiqal_fit.c is up to date (else run gen_intiqal_fit.py)", not bad_b, bad_b[:5])
print(f"     {kept} of {total} moves fit ({100 * kept // total} %)")

# ---- the engine's own notes ----
XO, PP, GP = g["XOUT"], g["XOUT"] + 0x500, 0x24075C00 + 0x700
PS7 = BLOCK + ((0x56800 + 0x44110 + 0x1800 + 0x2D4 + 7) & ~7) + 7 * 16
rnd, notes, moved, far, homes = random.Random(5), 0, 0, [], set()
for trial in range(400):
    sc, root, seed = rnd.choice(F.SLOTS), rnd.randrange(12), rnd.getrandbits(31)
    k = g["knobs"](clap=1000, tak=(900, 200, 0, 500, seed), dum=(700, 0, 0, 0, seed ^ 0x55))
    g["put"](0, 1, 2, k)
    at = g["GEN_A"] + 4 + 36 * 7
    e.uc.mem_write(at + 31, bytes([sc, (root + 3) % 12]))
    e.uc.mem_write(PS7, bytes([1, 60, 0, 60, 0, 0, 100, 50, 0, 2 << 2, 0, 0, 0, 0, 0]))       # Intiqal 100, Phrase Call&echo, Evolve 0
    e.uc.mem_write(GP, g["pack_params"](k, 8, 32))
    e.call("gen_eval", GP, 0, XO)
    for i, v in enumerate((0, XO, PP, 0)):
        e.w32(g["STACK"] + 4 * i, v)
    e.call("gen_pitch_run", BLOCK, 7, at, GP, count=20_000_000)
    b = bytes(e.uc.mem_read(PP, 0x500))
    tak, msc, mt = struct.unpack("64b", b[:64]), struct.unpack("64b", b[256:320]), struct.unpack("<64h", b[384:512])
    e.call("gen_home_tonic", sc, root)
    tonic = s32(e.uc.reg_read(UC_ARM_REG_R0))
    e.call("tune_pad_mark", BLOCK, 5, sc, root)
    first = cents(sc, 0, 0, tonic)                    # (a home Allami has no table for sits on plain keys, its tonic too)
    shift = ratio(60 + key_for(sc, root, tonic, first), 5) - 6000 - first
    for st in range(32):
        if tak[st] == -128:
            continue
        notes += 1
        if msc[st] < 0:
            continue
        moved += 1
        homes.add((sc, root))
        want = cents(msc[st], tak[st], 0, tonic + mt[st])
        err = abs(ratio(60 + key_for(sc, root, tonic, want), 5) - 6000 - want - shift)
        if err > F.FIT + 1:
            far.append((sc, root, msc[st], mt[st], tak[st], round(err)))
check(f"400 GENs with Intiqal at 100: {moved} of {notes} notes moved, on {len(homes)} homes", moved > 1000 and len(homes) > 150)
check("... and every moved note is within a comma of its pitch in the HOME tuning (PIT 3b: 1 in 4 was over 30 cents off)", not far, (len(far), far[:6]))
print(f"{fails} failed" if fails else "all passed")
sys.exit(1 if fails else 0)
