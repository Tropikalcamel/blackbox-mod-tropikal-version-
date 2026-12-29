"""PIT 3f: Range modes 4 Arch and 5 Jumps: the melody really climbs (gen_pitch.c), measured over many GENs through gen_pitch_run.

Modes 1 to 3 are held to the emulator by test_gen_pitch.py. NOT covered: how it sounds (Roi picked both from sound files, docs/sounds/range).
"""
import statistics as S
import struct
import sys

T = open("test_gen_orn.py", encoding="utf-8").read().replace("\r\n", "\n")
exec(compile(T[:T.index("# ---- LENGTH ----")], "rig", "exec"))
rh = open("src/repeat.h", encoding="utf-8").read()
SLOTS = BLOCK + 0x56800 + 0x3C800 + 0x800 - 1152
assert "(0x56800u + 0x3c800u)" in rh


def bars(seed, mode, rng, stab=60, evo=30, nb=8, scale=RAST, phrase=2):
    """Tak's degrees, one list a bar"""
    k = g["knobs"](clap=0, tak=(600, 300, 0, 350, seed * 7919), dum=(200, 0, 0, 0, seed ^ 0x77))
    p = bytes([1, stab, evo, rng, 0, 0, 0, 50, 0, phrase << 2 | min(mode, 3) << 4, 0, 0, 0, 0, 0x10 if mode == 4 else 0, 0])
    e.uc.mem_write(SLOTS, bytes(1152))
    out = []
    for bar in range(nb):
        _x, po, _n = engine(k, p, bar)
        out.append([x for x in struct.unpack("16b", po[:16]) if x != -128])
    return out


flat = lambda b: [x for y in b for x in y]
SEEDS = range(1, 13)
high = {(m, r): S.mean(max(flat(bars(s, m, r))) for s in SEEDS) for m in (0, 3, 4) for r in (0, 50, 100)}
print("     highest degree, mean of 12 GENs over 8 bars (7 = an octave):", {f"mode {m + 1} range {r}": round(v, 1) for (m, r), v in high.items()})
check("Arch: Range decides how high it climbs, an octave or more at 100", high[3, 100] >= 7 and high[3, 0] + 2 < high[3, 50] < high[3, 100] - 1.5, high)
check("Jumps: an octave up at 100", high[4, 100] >= 7 and high[4, 0] < 3, high)
check("... Range 0: both stay home, as mode 1", high[3, 0] == high[4, 0] == high[0, 0], high)
mid = [S.mean(S.mean(bars(s, 3, 100, evo=0)[b]) for s in SEEDS) for b in range(8)]
check("Arch: up and home again every 4 bars", max(mid[1:3]) > mid[0] + 1.5 and max(mid[1:3]) > mid[3] + 1 and max(mid[5:7]) > mid[4] + 1.5, [round(x, 1) for x in mid])
vary = {st: S.mean(len(set(flat(bars(s, 3, 100, stab=st)))) for s in SEEDS) for st in (10, 95)}
check("Arch: Stability is heard: fewer different notes at 95 than at 10", vary[10] >= vary[95] + 1.5, vary)
check("same seed, same melody", bars(3, 3, 100) == bars(3, 3, 100) and bars(3, 4, 100) == bars(3, 4, 100) and bars(3, 3, 100) != bars(4, 3, 100))
worst = []
for sc in range(0, 106, 3):
    for m in (3, 4):
        g["put"](0, 1, 2, g["knobs"](clap=900, tak=(900, 300, 0, 700, sc * 77 + 5), dum=(700, 0, 0, 0, 5)))
        e.uc.mem_write(PS7, bytes([1, 20, 60, 100, 60, 100, 100, 50, 0, 2 << 2 | 3 << 4, 0x33, 3, 0, 0, 0x10 if m == 4 else 0, 0]))
        r = play(g["knobs"](clap=900, tak=(900, 300, 0, 700, sc * 77 + 5), dum=(700, 0, 0, 0, 5)),
                 bytes([1, 20, 60, 100, 60, 100, 100, 50, 0, 2 << 2 | 3 << 4, 0x33, 3, 0, 0, 0x10 if m == 4 else 0, 0]), nbars=2, scale=sc)
        worst += [v for _t, v, _x in r[0] if not 0 <= v <= 127]
check("every third scale, all knobs and octaves up: keys stay 0 .. 127", not worst, worst[:5])
print(f"{fails} failed" if fails else "all passed")
sys.exit(1 if fails else 0)
