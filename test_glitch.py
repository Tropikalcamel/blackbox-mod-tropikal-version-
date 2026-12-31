"""Perc's and Glitch's repeats: genrep.c (GEN), followplay.c followplay_glitch (Keys, MIDI, Euclid), ratchet.c's longer list.

The rig is test_follow_play.py's (its docstring says what is real, what is stubbed): a drum leader, Seq 2, kick 0 4 8 12, snare 4 12,
and the follower at row 1, col 2. NOT run: the sound.
"""
import struct
import sys

src = open("test_follow_play.py", encoding="utf-8").read()
exec(compile(src[:src.index("# ---------------------------------------------------------------- Perc is the whole GEN")], "test_follow_play.py", "exec"))
from unicorn.arm_const import UC_ARM_REG_R1, UC_ARM_REG_SP
print("---- Perc and Glitch ----")
PARAMS, XOUT, HOW, FR = 0x24076000, 0x24075000, 0x24077000, 0x24078000
PERC, GLITCH = 1, 2
LEAD = sum(1 << s for s in (0, 4, 8, 12))


def reps(role, bar=0, ind=50, grid_=200, len_=16, keep=0, lead=LEAD, dyn=0, seed=0):
    """-> ([(lane, step, count, timing, shape, steps)], hits per lane, clap hits, the roll's steps)"""
    e.uc.mem_write(PARAMS, struct.pack("<HHhHI", *DUM[:4], DUM[4] + seed) + struct.pack("<HHhHI", *TAK[:4], TAK[4] + seed) + struct.pack("<HH", grid_, 0) + bytes([0, dyn, 8, 0, len_, 0, 0, 0]))
    e.call("gen_eval", PARAMS, bar, XOUT)
    e.call("gen_rep_marks", PARAMS, bar, XOUT)
    e.uc.mem_write(HOW, struct.pack("<BBBxxxxxQ", role, ind, keep, lead))
    e.w32(STACK, HOW)
    e.call("gen_reps", PARAMS, bar, XOUT, 0)
    roll_ = e.uc.reg_read(UC_ARM_REG_R0) | e.uc.reg_read(UC_ARM_REG_R1) << 32
    o = bytes(e.uc.mem_read(XOUT, 0x402))
    at = lambda l, i, s: o[l * 0x180 + 64 * i + s]
    r = [(l, s, at(l, 5, s) & 15, at(l, 5, s) >> 4 & 3, at(l, 5, s) >> 6, at(l, 3, s)) for l in range(2) for s in range(len_) if at(l, 1, s) and at(l, 5, s)]
    return r, [{s for s in range(len_) if at(l, 1, s)} for l in range(2)], {s for s in range(len_) if o[0x300 + s]}, roll_


# ---- GEN ----
none = [reps(0, b)[0] for b in range(8)]
same = [reps(PERC, b, 60) for b in (0, 1, 2)]
check("Perc: the same repeats in bars 1, 2 and 3", same[0][0] == same[1][0] == same[2][0], same)
check("Perc: some repeats at some seed", any(len(reps(PERC, 0, i)[0]) > len(none[0]) for i in (0, 50, 100)))
r3, h3, c3, roll3 = reps(PERC, 3)
check("Perc, bar 4: Dum rolls 4 on step 13, Tak 8 on step 15, both rising, nothing else on the last beat",
      [x for x in r3 if x[1] >= 12] == [(0, 12, 4, 0, 2, 2), (1, 14, 8, 0, 2, 2)] and {s for s in h3[0] | h3[1] | c3 if s >= 12} == {12, 14}
      and roll3 == (1 << 12 | 1 << 14), (r3, h3, roll3))
check("... every 4th bar, not between", [bool(reps(PERC, b)[3]) for b in range(8)] == [False, False, False, True] * 2)
r3k = reps(PERC, 3, keep=1)
tak0 = reps(0, 3)[1][1]
check("Perc with a pitched Tak: the melody keeps its hits, Dum rolls the whole beat", r3k[1][1] == tak0 and (0, 12, 8, 0, 2, 4) in r3k[0], r3k)
check("Perc, 32 steps (2 bars a pass): the roll closes every 2nd pass; 64: every pass", [bool(reps(PERC, b, len_=32)[3]) for b in range(4)] == [False, True] * 2
      and all(reps(PERC, b, len_=64)[3] == (1 << 60 | 1 << 62) for b in range(3)))
gl = [reps(GLITCH, b, 50) for b in range(24)]
pc = [reps(PERC, 0, 50, seed=i) for i in range(48)]
gs = [reps(GLITCH, 0, 50, seed=i) for i in range(48)]
n = lambda rs: sum(len([x for x in r[0]]) for r in rs)
check("Glitch: more repeats than Perc's, the loop changes from bar to bar, bounces among them", n(gs) > n(pc) * 1.2 and 8 < len({tuple(r[0]) for r in gl})
      and any(x[3] == 3 for r in gl for x in r[0]), (n(gs), n(pc)))
check("Glitch: more with Independence", n([reps(GLITCH, b, 100) for b in range(24)]) > n([reps(GLITCH, b, 0) for b in range(24)]))
bad = [(role, b, x) for role in (PERC, GLITCH) for ind in (0, 100) for g in (200, 600, 900) for b in range(16) for r in [reps(role, b, ind, g)] for x in r[0]
       if x[1] + x[5] > 16 or not r[3] >> x[1] & 1 and any(LEAD >> (x[1] + i) & 1 or x[1] + i in r[1][x[0]] for i in range(1, x[5]))]
check("no repeats run into the leader's next hit, the lane's own next hit or past the bar", not bad, bad[:3])
for role_no, name in ((4, "Perc"), (12, "Glitch")):            # through gen_tick
    clear_slots()
    e.uc.mem_write(STATE + 776 + 32 * 56, bytes(8 + 24 * 32))
    set_role(role_no, 2, 100)
    notes = [bar_steps(SEQ, 16, bar=b) for b in range(4)]
    check(f"{name} on a playing GEN: notes, and later hits booked", all(notes) and e.r32(STATE + 776 + 32 * 56) > 0, e.r32(STATE + 776 + 32 * 56))

# Dum: Tak has ghost hits and SPREAD, whose chances are drawn in every bar as before
def bars(role_no, count=4):
    clear_slots()
    set_role(role_no, 2, 50)
    return [[(t - 3840 * b, v) for t, v, _ in bar_steps(SEQ, 16, bar=b) if v == 36] for b in range(count)]


pb = bars(4)
check("Perc at Independence 50 on a playing GEN: Dum on the same steps in bars 1, 2 and 3, another bar 4", pb[0] == pb[1] == pb[2] != pb[3], pb)

# ---- Keys and Euclid: the draw ----
SPAN = 0x24079000
e.w32(SEQ + 0x18, 0x10102)                                     # an app sequence's code (kind 1), as guide_note wants it


def glitch(t, room=4, salt=0, seq=SEQ):
    e.uc.mem_write(STACK, struct.pack("<qiII", t, room, salt, SPAN))      # t is 64 bit: r3 is skipped, all of it on the stack
    e.call("followplay_glitch", BLOCK, STATE, seq)
    f = e.uc.reg_read(UC_ARM_REG_R0)
    return f, e.r32(SPAN) // 240 if f else 0


set_role(12, 2, 100)
steps = {t: glitch(240 * t) for t in range(16 * 16)}
lead = lambda t: t % 4 == 0
check("a hit on the leader's kick or snare stays plain", not any(steps[t][0] for t in steps if lead(t)))
free = [t for t in steps if not lead(t)]
share = sum(bool(steps[t][0]) for t in free) / len(free)
check("Independence 100: about 3 in 4 of the others repeat", 0.6 < share < 0.9, share)
check("... and end before the leader's next hit", all(t % 4 + steps[t][1] <= 4 for t in free if steps[t][0]))
check("a bounce where 3 steps are free", any(steps[t][0] >> 4 & 3 == 3 and steps[t][1] == 3 for t in free))
check("one step of room: one step of repeats", all(glitch(240 * t, 1)[1] <= 1 for t in range(1, 40)))
check("the same time gives the same draw (a chord repeats together), another lane another", [glitch(240 * t) for t in range(32)] == [steps[t] for t in range(32)]
      and [glitch(240 * t, 4, 1) for t in range(32)] != [steps[t] for t in range(32)])
keep = [bool(steps[t] == steps[t + 16]) for t in free if t + 16 in steps]
check("a Turing loop: from one bar to the next most places keep their repeats, some change", 0.68 < sum(keep) / len(keep) < 0.92, sum(keep) / len(keep))
bars_ = [tuple(steps[16 * b + s] for s in range(16)) for b in range(16)]
check("... and it wanders off: bar 16 is not bar 1", sum(a != b for a, b in zip(bars_[0], bars_[15])) >= 4)
far = [glitch(240 * (16 * b + 1))[0] for b in range(120)]
runs, last_ = [], 0
for i in range(1, 120):
    if far[i] != far[i - 1]:
        runs.append(i - last_)
        last_ = i
check("a place never freezes for good (120 bars)", len(runs) > 12 and max(runs) <= 30, (len(runs), max(runs or [0])))
set_role(12, 2, 0)
low = sum(bool(glitch(240 * t)[0]) for t in free) / len(free)
check("Independence 0: about 1 in 4", 0.15 < low < 0.35, low)
set_role(12, 0, 100)
check("no Link: nothing", not any(glitch(240 * t)[0] for t in range(64)))
set_role(4, 2, 100)
check("another role (Perc): nothing", not any(glitch(240 * t)[0] for t in range(64)))

# ---- Keys: the note player's frame ----
def note(t, len_=960, rep=0, vel=100):
    """a note of len_ (960 = a step) at tick t through gen_player_note and ratchet_note -> (first velocity, first gate, [(t, gate, vel)])"""
    e.uc.mem_write(HITS0 - 8, bytes(8 + 24 * 32))
    e.uc.mem_write(FR, bytes(0x60))
    e.uc.mem_write(FR + 0x30, struct.pack("<BBHIIIHHHH", 1, 0, 0x100, t * 4, len_, 9, 60, vel, rep, 0))
    e.uc.mem_write(FR + 0x08, struct.pack("<H", 0x100))
    e.uc.mem_write(FR + 0x10, struct.pack("<q", len_ // 4))
    e.uc.mem_write(FR + 0x20, struct.pack("<q", t))
    e.uc.mem_write(FR + 0x28, struct.pack("<q", t))
    e.call("gen_player_note", BLOCK, SEQ, FR, 60)
    first = e.r16(FR + 0x42)
    e.call("ratchet_note", STATE, SEQ, 60, FR)
    raw = bytes(e.uc.mem_read(HITS0, 24 * 32))
    hits = [struct.unpack("<IIqiHH", raw[i:i + 24]) for i in range(0, 768, 24)]
    return first, struct.unpack("<q", bytes(e.uc.mem_read(FR + 0x10, 8)))[0], [(h[2], h[3], h[5]) for h in hits if h[0]]


HITS0 = STATE + 776 + 32 * 56 + 8
put_gen(0, 1, 2, used=0)                                        # a Keys sequence: no GEN on it
set_role(12, 0, 100)
check("Keys, no Link: the note as it is", all(note(240 * t) == (100, 240, []) for t in range(16)))
set_role(12, 2, 100)
got = {t: note(240 * t, 960 * 2) for t in range(64)}
check("Keys, Glitch: repeats, none on the leader's hits", sum(bool(g[2]) for g in got.values()) > 20 and not any(got[t][2] for t in range(0, 64, 4)))
bad = [(t, g) for t, g in got.items() if g[2] and (max(a + b for a, b, _ in g[2]) > 240 * t + 480 or g[1] > g[2][0][0] - 240 * t + 1)]
check("... all inside the note", not bad, bad[:3])
long_ = {t: note(240 * t, 960 * 16) for t in range(1, 40)}
rep_ = {t: g for t, g in long_.items() if g[2]}
check("a long note: the repeats end before the leader's next hit, then the last one holds to the note's end at the note's velocity",
      len(rep_) > 10 and all(g[2][-1][0] < 240 * (t // 4 * 4 + 4) and g[2][-1][0] + g[2][-1][1] == 240 * t + 3840 and g[2][-1][2] == 100 and g[0] == 30
                             for t, g in rep_.items()), list(rep_.items())[:2])
own = [note(240 * t, 960, rep=3) for t in range(1, 30)]
check("a note with a REP of its own keeps it", all(len(g[2]) == 2 and g[0] == 100 for g in own), own[:2])

# ---- the longer list ----
MORE = BLOCK + 0x56800 + 0x38800 + 0x3A40
e.uc.mem_write(HITS0 - 8, bytes(8 + 24 * 32))
e.uc.mem_write(MORE, b"\xA5" * 0x5C0)                          # what a reset may leave behind the cleared magic
e.w32(MORE, 0)
for i in range(100):
    e.uc.mem_write(STACK, struct.pack("<IIqi", 90, 0, 1000 + i, 50))
    e.call("rep_put", STATE, SEQ, i, 0x100)
check("88 hits wait, the rest are lost", e.r32(HITS0 - 8) == 88, e.r32(HITS0 - 8))
check("the list stays inside its slot", bytes(e.uc.mem_read(MORE + 8 + 56 * 24, 0x5C0 - 8 - 56 * 24)) == b"\xA5" * (0x5C0 - 8 - 56 * 24))
e.stub(e.sym["ratchet_play"] & ~1, lambda: played.append(e.r32(e.uc.reg_read(UC_ARM_REG_SP))))
played.clear()
e.uc.mem_write(STACK, struct.pack("<IIq", 0, 0, 1050))
e.call("ratchet_tick", STATE, SEQ2, CLOCK, 0)
check("another sequence's tick takes none", not played and e.r32(HITS0 - 8) == 88)
e.uc.mem_write(STACK, struct.pack("<IIq", 0, 0, 1050))
e.call("ratchet_tick", STATE, SEQ, CLOCK, 0)
check("the 50 due ones play, from both parts of the list", played == list(range(50)) and e.r32(HITS0 - 8) == 38, (len(played), e.r32(HITS0 - 8)))
e.uc.mem_write(STACK, struct.pack("<IIq", 0, 0, 1200))
e.call("ratchet_tick", STATE, SEQ, CLOCK, 0)
check("... then the rest; the list is empty", played == list(range(88)) and e.r32(HITS0 - 8) == 0, len(played))

# ---- Euclid: euclid_tick, ratchet_play recorded ----
EB = STATE + 0xD20
notes_ = []


def on_play():
    sp = e.uc.reg_read(UC_ARM_REG_SP)
    notes_.append((struct.unpack("<q", bytes(e.uc.mem_read(sp + 16, 8)))[0], e.r32(sp), e.r32(sp + 8) & 0xFFFF, e.r32(sp + 24)))


e.stub(e.sym["ratchet_play"] & ~1, on_play)
e.uc.mem_write(EB, bytes(728))
e.w32(EB, 0x45554331)
for i in range(16):
    e.uc.mem_write(EB + 8 + 40 * i + 36, b"\xff")
at_ = EB + 8
ring = lambda pulses, hits, note_, pad: bytes([pulses, hits, 0, 0, 100, 100, note_, 0x30 | pad])
e.uc.mem_write(at_, ring(16, 5, 40, 0) + ring(16, 7, 41, 1) + ring(16, 0, 0, 2) + ring(16, 0, 0, 3) + struct.pack("<iBBH", 0, 7, 1, 0x1234))
for i in range(16):
    e.w32(EB + 648 + 4 * i, 0x80000000)


def euclid(link):
    set_role(12, link, 100)
    notes_.clear()
    booked = []
    for t in range(64):
        e.uc.mem_write(HITS0 - 8, bytes(8 + 24 * 32))
        e.uc.mem_write(WIN, struct.pack("<qq", 240 * t, 240 * t + 240))
        e.w32(STACK, 0)
        e.w32(STACK + 4, WIN)
        e.call("euclid_tick", STATE, SEQ, CLOCK, 0)
        raw = bytes(e.uc.mem_read(HITS0, 24 * 32))
        booked += [(h[1], h[2], h[3], t) for h in (struct.unpack("<IIqiHH", raw[i:i + 24]) for i in range(0, 768, 24)) if h[0]]
    return list(notes_), booked


plain, b0 = euclid(0)
on, b1 = euclid(2)
check("Euclid: the rings play, no repeats without a Link", len(plain) == 4 * 12 and not b0, (len(plain), len(b0)))
check("Euclid with Glitch: the same hits at the same times", [x[:2] for x in on] == [x[:2] for x in plain])
check("... and repeats, none started on the leader's hits", len(b1) > 40 and not any(x[3] % 4 == 0 for x in b1), len(b1))
hits_of = {v: [t for t, w, *_ in plain if w == v] for v in (40, 41)}
bad = [x for x in b1 if x[1] + x[2] > 240 * (x[3] // 4 * 4 + 4) or any(240 * x[3] < h < x[1] + x[2] for h in hits_of[x[0]])]
check("... over before the leader's next hit and the lane's own next one", not bad, bad[:3])
print(f"{fails} failed")
sys.exit(1 if fails else 0)
