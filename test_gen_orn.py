"""PIT 3e: LENGTH, Ornament's trills and grace notes, Tak's ghost hits on the melody (genlive.c, genpitchplay.c).

The real live player and the ratchet table's player run step by step over several bars; this test plays stock's part of ending the notes (the
table at seq + 0x70), so every note has a start and an end. Stubbed: stock's note-on and clock. Bake's half is in test_genpage.py.
NOT covered: how it sounds, a real voice, the pad's own release and Glide.
ORN_DUMP=file.json writes the notes of the last part, for research/pitchA/previews/live_wav.py.
"""
import json
import os
import struct
import sys

from unicorn.arm_const import UC_ARM_REG_R0

TSRC = open("test_gen_live.py", encoding="utf-8").read()
g = {"__name__": "rig"}
exec(compile(TSRC[:TSRC.index('check("gen_tick / gen_replace / gen_live_scan are in bank 2"')], "rig", "exec"), g)
e, BLOCK, SEQ, STATE, UNIT, HITS = g["e"], g["BLOCK"], g["SEQ"], g["STATE"], g["UNIT"], g["HITS"]
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


PERSEC = int(UNIT * 6.4)                               # 96 BPM
last = g["last_t"]
e.stub(0x08069C44, lambda: e.uc.mem_write(e.arg(0), struct.pack("<q", last["t"] + e.arg(2) * PERSEC // 48000)))
PS7 = BLOCK + ((0x56800 + 0x44110 + 0x1800 + 0x2D4 + 7) & ~7) + 7 * 16
OFFS, OFFS_N = SEQ + 0x70, SEQ + 0x270
RAST, ROOT_D = 23, 5


def pset(orn=0, length=0, on=1, stab=60, rng=50, chance=100, phrase=2, oct_=0):
    n = length // 5
    return bytes([on | (n >> 4) << 7, stab, 0, rng, 0, orn, 0, 50, 0, phrase << 2, oct_, (n & 15) << 4, 0, 0, 0, 100 - chance])


def play(k, ps, nbars=4, length=16, scale=RAST, root=ROOT_D):
    """[(start, end, key, velocity)] over nbars, and the most notes held / waiting in the hit table at once"""
    g["put"](0, 1, 2, k)
    e.uc.mem_write(g["GEN_A"] + 4 + 36 * 7 + 31, bytes([scale, root]))
    e.uc.mem_write(PS7, ps)
    g["reset"]()
    g["pattern"](steps=length)
    g["ratio"](1, 1)
    e.uc.mem_write(SEQ + 0x59, b"\1")
    pass_, out, held, most, waiting = UNIT * length, [], [], 0, 0
    pat = SEQ + 0x320
    for step in range(nbars * length + 1):
        lo, hi, bar = step * UNIT, (step + 1) * UNIT, step // length
        if step < nbars * length:
            e.uc.mem_write(pat + 0x38, struct.pack("<q", bar * pass_))
        for part in range(4):                          # stock's blocks are shorter than a step
            a, b = lo + part * UNIT // 4, lo + (part + 1) * UNIT // 4
            if step < nbars * length:
                g["tick"](a, b)
            e.w32(g["STACK"], 0x55)
            e.w32(g["STACK"] + 4, 0)
            e.uc.mem_write(g["STACK"] + 8, struct.pack("<q", b))
            e.call(e.sym["ratchet_tick"], STATE, SEQ, g["CLOCK"], 0, count=4_000_000)
            n = e.r32(OFFS_N)
            tab = [struct.unpack("<BBHIq", bytes(e.uc.mem_read(OFFS + 16 * i, 16))) for i in range(min(n, 32))]
            most = max(most, n)
            waiting = max(waiting, e.r32(g["HITS_USED"]))
            keep = [x for x in tab if x[4] > b]
            out += [(x[3], x[4]) for x in tab if x[4] <= b]
            for i, x in enumerate(keep):
                e.uc.mem_write(OFFS + 16 * i, struct.pack("<BBHIq", *x))
            e.w32(OFFS_N, len(keep))
            held = keep
    return sorted((t, v, vel) for v, vel, t in g["played"]), sorted(out), most, waiting, held


def engine(k, ps, bar=0, length=16):
    """what the engine made of this bar: gen_out and gen_pitch_out as bytes"""
    XO, PP, GP = g["XOUT"], g["XOUT"] + 0x500, 0x24076300
    g["put"](0, 1, 2, k)
    at = g["GEN_A"] + 4 + 36 * 7
    e.uc.mem_write(at + 31, bytes([RAST, ROOT_D]))
    e.uc.mem_write(PS7, ps)
    e.uc.mem_write(GP, g["pack_params"](k, 8, length))
    e.call("gen_eval", GP, bar, XO)
    for i, v in enumerate((bar, XO, PP, 0)):
        e.w32(g["STACK"] + 4 * i, v)
    e.call("gen_pitch_run", BLOCK, 7, at, GP, count=20_000_000)
    pk = e.uc.reg_read(UC_ARM_REG_R0)

    def note(lane, st):
        e.w32(g["STACK"], pk)
        e.call("gen_pitch_midi", at, PP, lane, st, count=200000)
        v = e.uc.reg_read(UC_ARM_REG_R0)
        return v - (1 << 32) if v >> 31 else v
    return bytes(e.uc.mem_read(XO, 0x402)), bytes(e.uc.mem_read(PP, 0x480)), note


# ---- LENGTH ----
K = g["knobs"](clap=0, tak=(330, 300, 0, 350, 45 * 7919), dum=(1, 0, 0, 0, 5))
L_ = lambda length=0: pset(length=length, stab=15, rng=70)   # a melody that moves
base = play(K, L_())
on0 = base[0]
check("the test has notes", len(on0) >= 8, len(on0))


def spans(r):
    """(start, length, key): a note ends where its end was booked, or where the same key is struck again (stock cuts it there)"""
    ends = {}
    for v, t in r[1] + [(x[3], x[4]) for x in r[4]]:
        ends.setdefault(v, []).append(t)
    out = []
    for i, (t, v, _) in enumerate(r[0]):
        again = next((q for q, w, _x in r[0][i + 1:] if w == v), 1 << 60)
        end = min([q for q in ends.get(v, []) if q > t] + [again])
        out.append((t, end - t, v))
    return out


xo, _po, _n = engine(K, L_())
tak_hits = [st for st in range(16) if xo[0x180 + 64 + st]]
starts = {st * UNIT + b * 16 * UNIT for b in range(4) for st in tak_hits} & {t for t, _v, _x in on0}   # (its own chance leaves some out)


def main(r):
    """Tak's notes; one struck again on its own key by a ghost hit goes on (stock cuts it there and the ghost holds on)"""
    sp, out = spans(r), []
    for i, (t, n, v) in enumerate(sp):
        if t not in starts:
            continue
        for q, m, w in sp[i + 1:]:
            if q in starts:
                break
            if w == v and q == t + n:
                n += m
        out.append((t, n, v))
    return out


last_ = {max(t for t in starts if t // (16 * UNIT) == b) for b in {t // (16 * UNIT) for t in starts}}   # it looks for the next bar's first hit: chance may leave that out
half, full = main(play(K, L_(25))), main(play(K, L_(50)))
now = [x for x in spans(base) if x[0] in starts]
nexts = sorted(starts) + [64 * UNIT + tak_hits[0] * UNIT]
gap = {a: b - a for a, b in zip(nexts, nexts[1:])}
check("LENGTH 0: Tak's length is LIFE's, as before (here a step, with long gaps after it)", max(gap.values()) >= 3 * UNIT and all(n[1] <= UNIT + 1 for n in now), now[:4])
check("LENGTH 50: every note lasts until Tak's next one", len({n[2] for n in full}) >= 3 and all(abs(n[1] - max(gap[n[0]], m[1])) <= 1 for n, m in zip(full, now) if n[0] not in last_), [(n, gap[n[0]]) for n in full][:5])
mid = [abs(h[1] - (n[1] + f[1]) / 2) <= 1.5 for h, n, f in zip(half, now, full)]
check("LENGTH 25: half way there (or a ghost hit on the same key carried it further)",
      all(n[1] <= h[1] <= f[1] + 1 for h, n, f in zip(half, now, full)) and sum(mid) >= len(mid) // 2, (sum(mid), len(mid), list(zip(half, now, full))[:3]))
r55 = main(play(K, L_(55)))
check("LENGTH 55: a little over the next note (what a pad's Legato and Glide need)", all(gap[n[0]] <= n[1] <= gap[n[0]] + UNIT for n in r55 if n[0] not in last_) and sum(n[1] > gap[n[0]] for n in r55) >= len(r55) * 2 // 3, r55[:5])
drone = play(K, L_(100))
check("LENGTH 100: notes lie over each other for a whole pass, a drone", drone[2] >= 3 and max(n[1] for n in main(drone)) >= 15 * UNIT, (drone[2], max(n[1] for n in main(drone))))
check("... LENGTH changes no start, key or velocity", all(play(K, L_(v))[0] == on0 for v in (25, 50, 100)))
busy = g["knobs"](clap=1000, tak=(1000, 500, 0, 900, 77), dum=(1000, 500, 0, 900, 78))
for ln in (16, 64):
    r = play(busy, pset(orn=100, length=100), length=ln, nbars=3)
    check(f"the busiest GEN, {ln} steps, LENGTH and ORNAMENT 100: never more than the 32 notes stock can end ({r[2]}), no note without an end",
          r[2] < 32 and max(n[1] for n in spans(r)) <= ln * UNIT + 1 and r[3] <= 32, (r[2], r[3], len(r[0]), len(r[1]), len(r[4])))
off = play(K, pset(on=0, length=50))
check("PITCH Off: LENGTH works too", max(n[1] for n in main(off)) >= 3 * UNIT)

# ---- ghost hits and grace notes ----
KO = g["knobs"](clap=350, tak=(560, 350, 0, 900, 2 * 7919), dum=(420, 150, 0, 200, 2 * 7919 ^ 0x77), dyn=60)
for orn in (0, 100):
    ps = pset(orn=orn)
    xo, po, note = engine(KO, ps)
    hit, ghost = xo[0x180 + 64:0x180 + 80], xo[0x180 + 128:0x180 + 144]
    gd, tfl, tak = struct.unpack("16b", po[192:208]), po[832:848], struct.unpack("16b", po[:16])
    r = play(KO, ps, nbars=1)
    bad, n_gr, n_gh = [], 0, 0
    for st in range(16):
        if hit[st] or not ghost[st]:
            continue
        nx = next((st + i) % 16 for i in range(1, 17) if hit[(st + i) % 16])
        want = note(1, nx) - (12 if tfl[nx] & 4 else 0)
        got = [v for t, v, vel in r[0] if t == st * UNIT and vel == ghost[st]]
        if not got:
            continue                                   # its own chance left it out
        n_gh += 1
        n_gr += gd[st] != -99
        low = 1 <= want - got[0] <= 3 if gd[st] != -99 else got[0] == want
        if not low:
            bad.append((st, nx, want, got, gd[st]))
    check(f"ORNAMENT {orn}: Tak's ghost hits are on the melody: " + ("grace notes, a scale step under the next note" if orn else "the next note, softly (it was the plain TAK NOTE)"),
          n_gh >= 3 and not bad and (n_gr > 0) == (orn > 0), (n_gh, n_gr, bad[:4]))

# ---- trills ----
KT = g["knobs"](clap=0, tak=(330, 200, 0, 350, 45 * 7919), dum=(1, 0, 0, 0, 5))
shapes, wrong, seen = [], [], 0
r = play(KT, pset(orn=100), nbars=16)
for bar in range(16):
    xo, po, note = engine(KT, pset(orn=100), bar)
    hit, tfl = xo[0x180 + 64:0x180 + 80], po[832:848]
    hs = [st for st in range(16) if hit[st]]
    for i, st in enumerate(hs):
        if not tfl[st] & 2 or xo[0x180 + 5 * 64 + st] > 1:
            continue
        nx = hs[i + 1] if i + 1 < len(hs) else 16 + hs[0]
        a, b = (bar * 16 + st) * UNIT, (bar * 16 + nx) * UNIT
        home, up = note(1, st), note(3, st)
        gh = xo[0x180 + 128:0x180 + 144]
        inside = [(t - a, v, vel) for t, v, vel in r[0] if a <= t < b and v in (home, up)
                  and not (t > a and t % UNIT == 0 and vel == gh[t // UNIT % 16])]
        if not inside:
            continue                                   # its own chance left the note out
        seq_ = [v for _t, v, _x in inside]
        seen += 1
        if len(seq_) < 3 or len(seq_) > 10 or seq_ != [up if j & 1 else home for j in range(len(seq_))] or not 1 <= up - home <= 3:
            wrong.append((bar, st, nx, home, up, inside[:5]))
        shapes.append(tuple(t for t, _v, _x in inside))
check(f"{seen} trills: 3 to 10 strokes, home and a scale step up in turn, all before Tak's next note", seen >= 10 and not wrong, wrong[:2])
firsts = sorted(s[1] / UNIT for s in shapes if len(s) > 1)
spread = sorted(s[-1] / UNIT for s in shapes)
check("... from quick and straight to slow and free, hardly two alike", firsts[0] < 0.6 and firsts[-1] > 1.0 and len(set(shapes)) > seen * 0.7, (firsts, len(set(shapes))))
print("     second stroke after (steps):", [round(x, 2) for x in firsts], " last stroke:", [round(x, 1) for x in spread])
check("... ORNAMENT 0: none", len(play(KT, pset(), nbars=4)[0]) < len(play(KT, pset(orn=100), nbars=4)[0]))
again = play(KT, pset(orn=100), nbars=4)[0]
check("... the same seed and bar give the same trill", again == play(KT, pset(orn=100), nbars=4)[0])

if os.environ.get("ORN_DUMP"):
    out = {}
    KD = g["knobs"](clap=0, tak=(420, 250, 0, 600, 31 * 7919), dum=(150, 0, 0, 0, 5))
    for name, k, ps in (("ornament-70", KD, pset(orn=70, length=0, stab=35, rng=60)), ("ornament-70-length-50", KD, pset(orn=70, length=50, stab=35, rng=60)),
                        ("length-100-drone", KT, pset(length=100, stab=15, rng=70))):
        q = play(k, ps, nbars=8)
        out[name] = [(t / PERSEC, d / PERSEC, v, vel) for (t, d, v), (_t, _v, vel) in zip(spans(q), q[0])]
    json.dump(out, open(os.environ["ORN_DUMP"], "w"))
print(f"{fails} failed" if fails else "all passed")
sys.exit(1 if fails else 0)
