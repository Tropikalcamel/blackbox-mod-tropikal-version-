"""GEN rhythm followers (FOL 1b): src/followplay.c and its hooks in genlive.c, under Unicorn, on the built seqmod image.

Real code: gen_tick (followplay_apply / _record / _idle inside), gen_eval, the follow block and its slots. Stubbed and recorded as
test_gen_live.py does: the stock note-on, note-off, t2off, off2t, s2t, the step length (240), the voice map; the setting read
(0x08093e9c) answers the stored role of a sequence from a table here.
A Python model of the rules (the host prototype's tables, written again here) says what the follower must play, from gen_eval's own
output for the follower, the leader's rhythm and the role; the C must give the same steps.
Checked: unlinked output identical to before (every role with Link None; a self link; a role that is not a follower; a leader that is
stopped, muted or has no live GEN data; a ninth leader); each role Kick / Snare / Hihat / Clap / Perc / Drums at Independence 0, 50, 100
against a drum leader and a GEN leader; the kit with Pitch on (Tak exactly as before) and off; 16 steps against 12, and 3:2; what a leader
stores is what it plays (and the next bar one bar ahead); a loop of two followers does not hang; a pattern change; the cost per call.
"""
import struct
import sys

import arpoffs
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0

from emu import STACK, Emu

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
e = Emu(IMG, "out/cave.elf")
e.uc.mem_map(0x38800000, 0x1000)
e.uc.mem_map(0xC0000000, 0x100000)
e.uc.mem_map(0x58024000, 0x1000)
e.uc.mem_map(0x58020000, 0x1000)
BLOCK = 0xC0000000
e.w32(0x38800F70, BLOCK)
e.w32(0x38800F74, BLOCK ^ 0x5052534D)
STATE = BLOCK + 0x56800 + 0x3E110
ARP = BLOCK + 0x56800 + 0x46110
GEN_A = BLOCK + 0x56800 + 0x44110 + 0x1800
GEN_BCD = BLOCK + ((0x56800 + 0x37800 + 0x1000 - 0x874) & ~7)
PSET = BLOCK + ((0x56800 + 0x44110 + 0x1800 + 0x2D4 + 7) & ~7)
FB = BLOCK + 0x56800 + 0x437E0
LINK, INDEP, ROLE, SLOT = FB + 16, FB + 96, FB + 176, FB + 272
e.uc.mem_write(STATE, bytes(0x1000))
e.uc.mem_write(ARP, bytes(0x2000))
e.uc.mem_write(FB, bytes(0x400))
e.uc.mem_write(BLOCK + 0x56800 + 0x37800, bytes(0x1000))
SEQ, SEQ2, CLOCK, WIN = 0x24066000, 0x24067000, 0x24073000, 0x24074000
EVENTS, POOLPTR, HANDLES = 0x24068000, 0x24069000, 0x2406A000
LAST0, LAST_SZ = STATE + 776, 56
UNIT = 240
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


played, cur_t = [], {"t": 0}
stored_role = {}                                                     # seq object address -> its stored role (P_ROLE)


def on_note():
    played.append((e.arg(1), e.arg(2), cur_t["t"]))


def on_t2off():
    cur_t["t"] = struct.unpack("<q", bytes(e.uc.mem_read(e.arg(1), 8)))[0]
    e.ret(0)


def on_s2t():
    e.uc.mem_write(e.arg(0), struct.pack("<q", (e.arg(2) | e.arg(3) << 32) if e.arg(3) < 0x80000000 else (e.arg(2) | e.arg(3) << 32) - (1 << 64)))
    e.ret()


e.stub(0x0805CAC0, lambda: e.uc.mem_write(e.arg(0), struct.pack("<q", UNIT)))
e.stub(0x0806E960, lambda: e.ret(e.arg(1)))
e.stub(0x0805CEF4, on_note)
e.stub(0x0805D070, lambda: None)
e.stub(0x08069C64, on_t2off)
e.stub(0x08069C44, lambda: e.uc.mem_write(e.arg(0), struct.pack("<q", cur_t["t"])))
e.stub(0x08069C94, on_s2t)
ROLE_OF_CELL = {}                                                    # (row, col) -> stored role
e.stub(0x08093E9C, lambda: e.uc.reg_write(UC_ARM_REG_R0, ROLE_OF_CELL.get(((e.arg(0) - 0x24021C88) // 0x370, ((e.arg(0) - 0x24021C88) % 0x370) // 0xB0), 0) if e.arg(1) == 0x163 else 0))


def pack_knobs(used, dum, tak, notes=(36, 38, 39)):
    return (struct.pack("<HHhHI", *dum) + struct.pack("<HHhHI", *tak) + struct.pack("<HH", 0, 0) + bytes([0, 0, used, 0, 0, *notes]))


def put_gen(slot, row, col, used=5, dum=(500, 0, 0, 0, 0x44554D31), tak=(300, 200, 0, 500, 0x54414B31)):
    e.call("gen_entry", BLOCK, 0)
    e.call("gen_entry", BLOCK, 20)
    i = slot * 20 + row * 5 + col
    e.uc.mem_write(GEN_A + 4 + 36 * i if i < 20 else GEN_BCD + 4 + 36 * (i - 20), pack_knobs(used, dum, tak))


def seq_obj(addr, code, slot=0, steps=16, base=0, on=1, lane=True):
    e.uc.mem_write(addr, bytes(0xD00))
    p = addr + 0x320 + slot * 0x48
    e.w32(addr + 0x18, code)
    e.w32(addr + 0xC20, p)
    e.uc.mem_write(addr + 0x5E, b"\x01")
    e.uc.mem_write(addr + 0x58, bytes([on]))
    e.w32(p + 4, steps)
    e.uc.mem_write(p + 8, struct.pack("<f", 1.0))
    e.uc.mem_write(p + 0x38, struct.pack("<q", base))
    return p


def lane(i, addr, drum=0):
    at = LAST0 + LAST_SZ * i
    e.w32(at, addr)
    e.uc.mem_write(at + 42, bytes([drum]))


def set_follow(cell, link=0, indep=0, role=0):
    e.uc.mem_write(LINK + cell, bytes([link]))
    e.uc.mem_write(INDEP + cell, bytes([indep]))
    e.uc.mem_write(ROLE + cell, bytes([role]))


def set_role(role_no, link=2, indep=0, cell=None):
    """a follower: Link, Independence; roles 4 .. 8 are the stored P_ROLE (the setting stub), 20 (Drums) is the block's"""
    cell = CELL if cell is None else cell
    ROLE_OF_CELL[(cell // 5, cell % 5)] = role_no if role_no < 13 else 0
    set_follow(cell, link, indep, role_no if role_no >= 13 else 0)


def clear_slots():
    e.uc.mem_write(SLOT, bytes(512))


def tick(addr, lo, hi):
    e.uc.mem_write(WIN, struct.pack("<qq", lo, hi))
    e.w32(STACK, 0)
    e.w32(STACK + 4, 0x55)
    e.w32(STACK + 8, WIN)
    e.call(e.sym["gen_tick"], STATE, BLOCK, addr, CLOCK, count=60_000_000)


def grid(k, n=1, d=1):
    return (2 * k * UNIT * d + n) // (2 * n)


def bar_steps(addr, len_, n=1, d=1, bar=0, extra=()):
    """play one bar of a sequence one step at a time, with idle windows between (as the audio block does); -> notes [(t, voice, vel)]"""
    played.clear()
    base = bar * grid(len_, n, d)
    e.uc.mem_write(struct.unpack("<I", bytes(e.uc.mem_read(addr + 0xC20, 4)))[0] + 0x38, struct.pack("<q", base))
    for st in range(len_):
        lo, hi = base + grid(st, n, d), base + grid(st + 1, n, d)
        tick(addr, lo, lo + 1)                                   # the step falls in this window
        for x in range(1, 4):
            tick(addr, lo + x * (hi - lo) // 4, lo + x * (hi - lo) // 4 + 1)    # idle windows: no step due
    return sorted((t, v, vel) for (v, vel, t) in played)


def lane_steps(notes, base, len_, n=1, d=1, pitches=(36, 38, 39)):
    out = [set(), set(), set()]
    for t, v, _vel in notes:
        if v in pitches:
            lo = pitches.index(v)
            for s in range(len_):
                if base + grid(s, n, d) == t:
                    out[lo].add(s)
    return out


# ---------------------------------------------------------------- the model (the host prototype's rules, written again)
def xor32(s):
    s &= 0xFFFFFFFF
    s ^= (s << 13) & 0xFFFFFFFF
    s ^= s >> 17
    s ^= (s << 5) & 0xFFFFFFFF
    return s


RANGE = {"kick": (2, 4, 2, 7), "snare": (1, 3, 1, 6), "hat": (6, 10, 4, 14), "clap": (1, 2, 1, 5), "perc": (3, 6, 2, 10), "percdum": (1, 4, 1, 4), "percclap": (1, 2, 1, 2)}


def rule(kind, s, len_, head, ci, nc, D, T, O=frozenset()):
    nx, pv = (s + 1) % len_, (s + len_ - 1) % len_
    h, d, t, hn, last = s in head, s in D, s in T, nx in head, ci[s] == nc - 1
    if kind == "kick":
        return (255 if d else 170 if h else 10 if t else 25), (230 if hn else 150 if d else 170 if (not h and not t) else 60)
    if kind == "snare":
        return ((8 if d else (255 if ci[s] & 1 else 120) if h else 200 if t else 40),
                (25 if d else 110 if h else 130 if t else 220 if (pv in D or nx in D) else 170))
    if kind == "hat":
        a = 90 if s & 1 else 150 if d else 255
        return (a // 2 if (s in O and not d) else a), (70 if h else 200 if s & 1 else 255)
    if kind == "clap":
        return ((255 if h and last else 200 if h and ci[s] & 1 else 90 if hn and last else 5 if d else 15),
                (40 if d else 120 if (t or h) else 210))
    a = 5 if d else 30 if t else 120 if pv in D else 235
    return (a // 2 if (s in O and not d) else a), (90 if d else 140 if t else 220)


def cdiv(a, b):                                                      # C's truncating division
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b >= 0) else -q


def choose(kind, len_, head, ci, nc, D, T, O, own, weight, seed, bar, ind, taken=frozenset()):
    if not own:
        return set(), set()
    lo0, hi0, lo1, hi1 = RANGE[kind]
    lo, hi = lo0 + cdiv((lo1 - lo0) * ind, 100), hi0 + cdiv((hi1 - hi0) * ind, 100)
    c16 = min(max((len(own) * 16 + len_ // 2) // len_, lo), hi)
    N = min(max((c16 * len_ + 8) // 16, 1), len_)
    score = []
    for s in range(len_):
        a, b = rule(kind, s, len_, head, ci, nc, D, T, O)
        fit = a + cdiv((b - a) * ind, 100)
        fit = 255 - cdiv((255 - fit) * (100 - ind * 6 // 10), 100)
        own0 = 255 if s in own else 60 + (weight[s] if weight else 0) // 4
        ow = 255 - cdiv((255 - own0) * (10 + 45 * ind // 100), 100)
        x = (s + bar * (ind // 25) * 64) & 0xFFFFFFFF
        h = xor32(seed ^ ((x * 0x9E3779B9) & 0xFFFFFFFF)) % (1 + ind * 400)
        score.append(ow * fit * 16 + h)
    out = set()
    for _ in range(N):
        best, bi = -1, -1
        for s in range(len_):
            if s not in out and s not in taken and score[s] > best:
                best, bi = score[s], s
        if bi < 0:
            break
        out.add(bi)
    soft = {s for s in out if kind.startswith("perc") and (s in D or (s + 1) % len_ in D or (s + len_ - 1) % len_ in D)}
    return out, soft


def eval_follower(dum, tak, len_, bar, meter=8):
    """gen_eval's output for the follower's own knobs -> dict of what the model needs"""
    PARAMS, XOUT = 0x24076000, 0x24075000
    e.uc.mem_write(PARAMS, struct.pack("<HHhHI", *dum) + struct.pack("<HHhHI", *tak) + struct.pack("<HH", 0, 0) + bytes([0, 0, meter, 0, len_, 0, 0, 0]))
    e.call("gen_eval", PARAMS, bar, XOUT)
    o = bytes(e.uc.mem_read(XOUT, 0x402))
    nc = o[0x400]
    cells = struct.unpack_from("<64h", o, 0x380)[:nc]
    head, ci, pos = set(), [nc - 1] * len_, 0
    for i, c in enumerate(cells):
        if pos < len_:
            head.add(pos)
        for s in range(pos, min(pos + c, len_)):
            ci[s] = i
        pos += c
    lanes = [o[0:0x180], o[0x180:0x300]]
    return dict(o=o, nc=nc, head=head, ci=ci, hits=[{s for s in range(len_) if lanes[i][64 + s]} for i in range(2)],
                orn=[[lanes[i][128 + s] for s in range(64)] for i in range(2)], prob=[[lanes[i][256 + s] for s in range(64)] for i in range(2)],
                clap_prob=list(o[0x340:0x380]),
                weight=[list(lanes[i][0:64]) for i in range(2)], clap={s for s in range(len_) if o[0x300 + s]})


def roll(seed, bar, st, lane_i, prob):
    if prob >= 100:
        return True
    h = xor32(seed ^ ((bar * 0x9E3779B9) & 0xFFFFFFFF) ^ (((st + 1) * 0x85EBCA6B) & 0xFFFFFFFF) ^ ((lane_i * 0xC2B2AE35) & 0xFFFFFFFF))
    return h % 100 < prob


def model_played(role, ind, ev, len_, bar, D, T, dum, tak, pitched=False, O=frozenset()):
    """-> [steps Dum, Tak, Clap] that sound (hits after the roll, and ghost hits after theirs); None = lane as before (pitched Tak)"""
    new, _soft = model_steps(role, ind, ev, len_, bar, D, T, dum, tak, pitched, O)
    seeds = (dum[4], tak[4], dum[4])
    out = []
    for lane_i in range(3):
        if new[lane_i] is None:
            out.append(None)
            continue
        got = set()
        for st in range(len_):
            if lane_i == 2:
                if st in new[2]:
                    p = ev["clap_prob"][st] if st in ev["clap"] else 100
                    if roll(seeds[2], bar, st, 2, p):
                        got.add(st)
                continue
            if st in new[lane_i]:
                p = ev["prob"][lane_i][st]
                if st not in ev["hits"][lane_i] and not p:
                    p = 100
                if roll(seeds[lane_i], bar, st, lane_i, p):
                    got.add(st)
            elif ev["orn"][lane_i][st]:
                if role == "perc" and any(new[i] and st in new[i] for i in range(3)):
                    continue                                    # Perc: no ghost hit on another voice's hit
                if PLAN[role][lane_i] is None:
                    continue                                    # a silent voice has no ghost hits either
                if roll(seeds[lane_i], bar, st, lane_i, ev["prob"][lane_i][st]):
                    got.add(st)
        out.append(got)
    return out


PLAN = {"kick": ("kick", None, None), "snare": (None, "snare", None), "hat": (None, "hat", None), "perc": ("percdum", "perc", "percclap"),
        "clap": (None, None, "clap"), "drums": ("kick", "snare", "clap")}
ROLE_NO = {"perc": 4, "kick": 5, "snare": 6, "hat": 7, "clap": 8, "drums": 20}


def model_steps(role, ind, ev, len_, bar, D, T, dum, tak, pitched=False, O=frozenset()):
    """-> [hit steps of Dum, Tak, Clap] a follower must play before the chance rolls (None = lane not touched)"""
    plan = list(PLAN[role])
    out = [set(), set(), set()]
    seeds = (dum[4], tak[4], dum[4] ^ 0xC1A90000)
    own = [ev["hits"][0], ev["hits"][1], ev["clap"]]
    soft, taken = set(), set()
    for lane_i in (1, 0, 2):                                        # Perc: Tak first, then Dum, then Clap, no step twice
        if plan[lane_i] is None:
            out[lane_i] = None if (lane_i == 1 and pitched) else set()
            continue
        if lane_i == 1 and pitched:
            out[1] = None
            taken = own[1] if role == "perc" else set()
            continue
        out[lane_i], sf = choose(plan[lane_i], len_, ev["head"], ev["ci"], ev["nc"], D, T, O, own[lane_i],
                                 ev["weight"][lane_i] if lane_i < 2 else None, seeds[lane_i], 0 if role == "perc" else bar, ind, taken)
        if role == "perc":
            taken = taken | out[lane_i]
        soft |= sf
    return out, soft


# ---------------------------------------------------------------- unlinked output is as before
DUM, TAK = (500, 0, 0, 0, 0x44554D31), (300, 200, 0, 500, 0x54414B31)
put_gen(0, 1, 2)                                                    # the follower: cell (1, 2), pattern A: sequence 7
seq_obj(SEQ, 0x102)
lane(0, SEQ)
CELL = 1 * 5 + 2
golden = bar_steps(SEQ, 16)
check("the follower GEN plays something on its own (the golden output)", len(golden) >= 4, len(golden))
for role in ("kick", "snare", "hat", "perc", "clap", "drums"):
    set_role(ROLE_NO[role], 0, 60)
    check(f"Link None, role {role}: output as before", bar_steps(SEQ, 16) == golden)
set_follow(CELL, 7, 60, 20)
check("a link to itself (Seq 7): output as before", bar_steps(SEQ, 16) == golden)
set_follow(CELL, 2, 60, 2)
ROLE_OF_CELL[(1, 2)] = 2
check("a role that is not a follower (Bass): output as before", bar_steps(SEQ, 16) == golden)
ROLE_OF_CELL[(1, 2)] = 0
set_follow(CELL, 2, 60, 13)
check("role Shadow (new, not a follower yet): output as before", bar_steps(SEQ, 16) == golden)

# ---------------------------------------------------------------- a drum leader: Seq 2 = row 0, col 1, pads 1 .. 8 events
KICKS, SNARES = (0, 4, 8, 12), (4, 12)


def drum_leader(kick=KICKS, snare=SNARES, steps=16, code=0x10001, addr=SEQ2, idx=1, others=()):
    """others = [(pad 0 .. 7, steps)]: hats, clap, percussion"""
    p = seq_obj(addr, code, steps=steps)
    ev = []
    for pad, sts in ((0, kick), (1, snare), *others):
        for st in sts:
            ev.append((pad, st))
    for i, (pad, st) in enumerate(ev):
        e.uc.mem_write(EVENTS + 0x18 * i, struct.pack("<BBHIIIHHHH", 1, 0, 0x100 + pad, st * 960, 240, i, 0, 100, 0, 0))
        e.uc.mem_write(HANDLES + 2 * i, struct.pack("<H", i))
    e.w32(POOLPTR, EVENTS)
    e.w32(p + 0xC, HANDLES)
    e.w32(p + 0xC + 4, len(ev))
    e.w32(p + 0xC + 16, POOLPTR)
    lane(idx, addr, drum=1)
    return p


drum_leader()
ev0 = eval_follower(DUM, TAK, 16, 0)
D0, T0 = set(KICKS), set(SNARES)
for role in ("kick", "snare", "hat", "perc", "clap", "drums"):
    for ind in (0, 50, 100):
        clear_slots()
        set_role(ROLE_NO[role], 2, ind)
        got = lane_steps(bar_steps(SEQ, 16), 0, 16)
        want = model_played(role, ind, ev0, 16, 0, D0, T0, DUM, TAK)
        check(f"drum leader, role {role}, Independence {ind}: exactly the model's steps (hits and ghost hits, after the chance)", got == want, (got, want))
        if ind == 0 and role in ("kick", "drums"):
            check("... locked, the kick follows the leader's kick (steps 0 4 8 12)", got[0] == {0, 4, 8, 12}, got[0])
        if role in ("kick", "snare", "hat", "clap"):
            others = [i for i in range(3) if PLAN[role][i] is None]
            check(f"... the voices role {role} does not use are silent", all(not got[i] for i in others), got)

# ---------------------------------------------------------------- kit, Pitch on
e.call("gen_pset", BLOCK, 0)
set_role(20, 0, 50)
e.uc.mem_write(PSET + 16 * (0 * 20 + CELL), bytes([0x21, 50, 0, 100, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]))   # pitch on, 3 pads (Dum and Clap plain)
set_role(20, 0, 50)
clear_slots()
pitched_notes = bar_steps(SEQ, 16)
set_role(20, 2, 50)
got_notes = bar_steps(SEQ, 16)
tak_gold = sorted(x for x in pitched_notes if x[1] not in (36, 39))
tak_got = sorted(x for x in got_notes if x[1] not in (36, 39))
check("kit with Pitch on: Tak (the melody) is exactly as before, note for note", tak_got == tak_gold and len(tak_got) > 0, (tak_got[:3], tak_gold[:3]))
g2 = lane_steps(got_notes, 0, 16)
want = model_played("drums", 50, ev0, 16, 0, D0, T0, DUM, TAK, pitched=True)
check("... Dum and Clap are exactly the model's steps", g2[0] == want[0] and g2[2] == want[2] and want[1] is None, (g2, want))
check("... and they moved (Dum is not what it played before)", lane_steps(pitched_notes, 0, 16)[0] != g2[0])
e.uc.mem_write(PSET + 16 * (0 * 20 + CELL), bytes(16))

# ---------------------------------------------------------------- a GEN leader, one bar ahead
put_gen(0, 0, 1, dum=(700, 0, 0, 0, 0x11112222), tak=(400, 300, 0, 500, 0x33334444))       # leader: cell (0, 1) = Seq 2
seq_obj(SEQ2, 0x10001)
lane(1, SEQ2, drum=0)
clear_slots()
set_role(20, 2, 0)
ROLE_OF_CELL[(0, 1)] = 0
bar_steps(SEQ, 16)                                                    # the follower's first bar: creates the slot, works the leader's bar out once
slot = [struct.unpack("<BBBB", bytes(e.uc.mem_read(SLOT + 64 * i, 4))) for i in range(8)]
check("the follower asked for a slot for Seq 2 (seq1 = 2), pattern A", any(s[0] == 2 and s[1] == 0 for s in slot), slot)
lead_notes = bar_steps(SEQ2, 16)
lead_masks = lane_steps(lead_notes, 0, 16)
LDUM, LTAK = (700, 0, 0, 0, 0x11112222), (400, 300, 0, 500, 0x33334444)
lev = eval_follower(LDUM, LTAK, 16, 0)
main_played = [{st for st in lev["hits"][i] if roll((LDUM, LTAK)[i][4], 0, st, i, lev["prob"][i][st])} for i in (0, 1)]
stored = []
for i in range(8):
    if e.uc.mem_read(SLOT + 64 * i, 1)[0] == 2:
        for b in range(2):
            raw = bytes(e.uc.mem_read(SLOT + 64 * i + 4 + 28 * b, 28))
            bar1, *h = struct.unpack("<7I", raw)
            stored.append((bar1, [h[0] | h[1] << 32, h[2] | h[3] << 32, h[4] | h[5] << 32]))
setm = lambda m: {s for s in range(16) if m >> s & 1}
cur = [x for x in stored if x[0] == 1]
check("what the leader stores for this bar is what it plays: its hits after the chance (Dum equals the notes it played)",
      len(cur) == 1 and setm(cur[0][1][0]) == main_played[0] == lead_masks[0] and setm(cur[0][1][1]) == main_played[1]
      and setm(cur[0][1][1]) <= lead_masks[1], (cur, main_played, lead_masks))
nxt = [x for x in stored if x[0] == 2]
check("the leader has worked out its next bar in the idle calls of the second half", len(nxt) == 1, stored)
leader_next = nxt[0][1] if nxt else [0, 0, 0]
played_next = bar_steps(SEQ2, 16, bar=1)
mn = lane_steps(played_next, grid(16), 16)
lev1 = eval_follower(LDUM, LTAK, 16, 1)
main1 = [{st for st in lev1["hits"][i] if roll((LDUM, LTAK)[i][4], 1, st, i, lev1["prob"][i][st])} for i in (0, 1)]
check("... and the next bar, played, is what was stored (Pitch off, the leader follows nobody)",
      [setm(m) for m in leader_next[:2]] == main1 and main1[0] == mn[0] and main1[1] <= mn[1], ([setm(m) for m in leader_next], main1, mn))
for role in ("kick", "snare", "hat", "perc", "clap", "drums"):
    for ind in (0, 100):
        set_role(ROLE_NO[role], 2, ind)
        clear_slots()
        bar_steps(SEQ, 16)                                           # the warm-up bar: creates the slot, the first step is unlinked
        bar_steps(SEQ2, 16, bar=0)
        got = lane_steps(bar_steps(SEQ, 16), 0, 16)
        want = model_played(role, ind, ev0, 16, 0, main_played[0], main_played[1], DUM, TAK)
        check(f"GEN leader, role {role}, Independence {ind}: exactly the model's steps (kick = leader's Dum, snare = its Tak)", got == want, (got, want))

# ---------------------------------------------------------------- a loop, a ninth leader, a stopped leader
set_follow(CELL, 2, 30, 20)
set_follow(1, 7, 30, 20)                                              # Seq 2 follows Seq 7 and Seq 7 follows Seq 2
put_gen(0, 0, 1)
clear_slots()
try:
    for _ in range(2):
        bar_steps(SEQ, 16)
        bar_steps(SEQ2, 16)
    check("a loop (Seq 7 follows Seq 2, Seq 2 follows Seq 7) neither hangs nor recurses", True)
except Exception as ex:                                               # an emulator timeout
    check("a loop (Seq 7 follows Seq 2, Seq 2 follows Seq 7) neither hangs nor recurses", False, ex)
set_follow(1, 0, 0, 0)
set_follow(CELL, 2, 100, 20)
seq_obj(SEQ2, 0x10001)
lane(1, SEQ2)
for i, no in enumerate(range(3, 11)):                                 # eight slots taken, each leader linked from somewhere
    e.uc.mem_write(SLOT + 64 * i, bytes([no, 0, 16, 0]))
    e.uc.mem_write(LINK + 40 + i, bytes([no]))
check("a ninth leader (eight slots taken and linked): the follower plays as before", bar_steps(SEQ, 16) == golden)
clear_slots()
for i in range(8):
    e.uc.mem_write(LINK + 40 + i, b"\0")
seq_obj(SEQ2, 0x10001, on=0)
check("the leader muted: the follower plays as before", bar_steps(SEQ, 16) == golden)
seq_obj(SEQ2, 0x10001)
e.w32(SEQ2 + 0xC20, 0)
check("the leader stopped (no playing pattern): the follower plays as before", bar_steps(SEQ, 16) == golden)
seq_obj(SEQ2, 0x10001)
put_gen(0, 0, 1, used=1)
check("the leader's GEN not live: the follower plays as before", bar_steps(SEQ, 16) == golden)
put_gen(0, 0, 1, used=0)
check("the leader without GEN data: the follower plays as before", bar_steps(SEQ, 16) == golden)
put_gen(0, 0, 1)
lane(1, 0)
check("a leader that has not run (no lane record): the follower plays as before", bar_steps(SEQ, 16) == golden)
lane(1, SEQ2)

# ---------------------------------------------------------------- 16 steps against 12, 3:2, pattern change
drum_leader()
ev12 = eval_follower(DUM, TAK, 12, 0)
seq_obj(SEQ, 0x102, steps=12)
clear_slots()
set_follow(CELL, 2, 0, 20)
got = lane_steps(bar_steps(SEQ, 12), 0, 12)
# the follower's step j at tick 240 j; the leader's step k at 240 k: the nearest within half a step is k = j, kick at 0 4 8, snare 4 12 (12 is out of the bar)
D12, T12 = {0, 4, 8}, {4}
want = model_played("drums", 0, ev12, 12, 0, D12, T12, DUM, TAK)
check("a 12-step follower against a 16-step drum leader: the leader's hits in the bar only (kick 0 4 8, snare 4)", got == want, (got, want))
seq_obj(SEQ, 0x102, steps=16)
drum_leader()
e.call(e.sym["seqmod_msg"], SEQ, 0x166, 3, 0)
e.call(e.sym["seqmod_msg"], SEQ, 0x16B, 2, 0)
lane(0, SEQ)                                                           # (the ratio message cleared the lane records of this rig)
lane(1, SEQ2, drum=1)
ev_ = eval_follower(DUM, TAK, 16, 0, meter=3)                      # the engine reads meter from the ratio numerator (3)
clear_slots()
got = lane_steps(bar_steps(SEQ, 16, 3, 2), 0, 16, 3, 2)
D32 = {j for j in range(16) if any(abs(grid(k) - grid(j, 3, 2)) * 2 <= grid(j + 1, 3, 2) - grid(j, 3, 2) for k in KICKS)}
T32 = {j for j in range(16) if any(abs(grid(k) - grid(j, 3, 2)) * 2 <= grid(j + 1, 3, 2) - grid(j, 3, 2) for k in SNARES)}
want = model_played("drums", 0, ev_, 16, 0, D32, T32, DUM, TAK)
check("3:2 follower against a 1:1 drum leader: mapped by time (the kick steps are those within half a step)", got == want and len(D32) > 0, (got, want, D32))
e.call(e.sym["seqmod_msg"], SEQ, 0x166, 1, 0)
e.call(e.sym["seqmod_msg"], SEQ, 0x16B, 1, 0)

# ---------------------------------------------------------------- the whole drum map: D = pad 1, T = pads 2 and 5, O = pads 3 4 6 7 8
HATS, CLAPS, PERCS = (2, 6, 10, 14), (4, 12), (3, 7, 11, 15)
seq_obj(SEQ, 0x102, steps=16)
lane(0, SEQ)
drum_leader(others=[(2, HATS), (4, CLAPS), (5, PERCS), (3, (0, 8)), (7, (1,))])
Dm, Tm, Om = set(KICKS), set(SNARES) | set(CLAPS), set(HATS) | set(PERCS) | {0, 8, 1}
for role in ("hat", "perc", "kick", "snare", "clap", "drums"):
    for ind in (0, 100):
        clear_slots()
        set_role(ROLE_NO[role], 2, ind)
        got = lane_steps(bar_steps(SEQ, 16), 0, 16)
        want = model_played(role, ind, ev0, 16, 0, Dm, Tm, DUM, TAK, O=Om)
        check(f"drum leader with all pads, role {role}, Independence {ind}: the model's steps (T = snare and clap, O = the rest)", got == want, (got, want))
differs = [(r_, i_) for r_ in ("hat", "perc") for i_ in (0, 25, 50, 75, 100)
           if model_played(r_, i_, ev0, 16, 0, Dm, Tm, DUM, TAK, O=Om) != model_played(r_, i_, ev0, 16, 0, Dm, Tm, DUM, TAK, O=set())]
check("... the O rule changes the model's hat or perc steps somewhere (so the test would see it missing)", len(differs) > 0, differs)
drum_leader()

# ---------------------------------------------------------------- Perc is the whole GEN (FEU 1e; found on the unit 2026-12-31)
DUM_ONLY = (0, 200, 0, 0, 0x54414B31)                                # Tak without a hit and without ghost hits
put_gen(0, 1, 2, tak=DUM_ONLY)
for ind in (0, 100):
    clear_slots()
    set_role(ROLE_NO["perc"], 2, ind)
    got = lane_steps(bar_steps(SEQ, 16), 0, 16)
    check(f"Perc on a GEN with Dum hits only, Independence {ind}: Dum plays (it was silent)", len(got[0]) >= 1 and not got[1] and not got[2], got)
FULL = (500, 200, 0, 0, 0x54414B31)
put_gen(0, 1, 2, tak=FULL)
for cl in (0, 1000):
    e.uc.mem_write(GEN_A + 4 + 36 * CELL + 26, struct.pack("<H", cl))   # the Clap knob
    for ind in (0, 25, 50, 75, 100):
        clear_slots()
        set_role(ROLE_NO["perc"], 2, ind)
        got = lane_steps(bar_steps(SEQ, 16), 0, 16)
        check(f"Perc, Clap knob {cl}, Independence {ind}: Dum and Tak sound{', Clap too' if cl else ''}, no step twice",
              got[0] and got[1] and bool(got[2]) == bool(cl) and not (got[0] & got[1] or got[0] & got[2] or got[1] & got[2]), got)
        if not ind:
            check("... locked: nothing on the leader's kick", not (got[0] | got[1] | got[2]) & set(KICKS), got)
put_gen(0, 1, 2)

# ---------------------------------------------------------------- chains: 3 follows 2 follows 1 (Seq 1 = SEQ3, Seq 2 = SEQ2, the follower Seq 7 = SEQ)
SEQ3 = 0x24065000


def slot_entries(no):
    out = {}
    for i in range(8):
        if e.uc.mem_read(SLOT + 64 * i, 1)[0] == no:
            for b in range(2):
                bar1, *h = struct.unpack("<7I", bytes(e.uc.mem_read(SLOT + 64 * i + 4 + 28 * b, 28)))
                if bar1:
                    out[bar1 - 1] = tuple(h)
    return out


def chain(first_is_drum, order, bars=5):
    """Seq 1 (drum or GEN) <- Seq 2 (Drums, GEN) <- Seq 7 (Drums, GEN). -> (mismatches of Seq 2's stored next bar against what it played, bars checked)"""
    put_gen(0, 0, 0, dum=(650, 0, 0, 0, 0xA1A2A3A4), tak=(350, 250, 0, 400, 0xB1B2B3B4))
    put_gen(0, 0, 1, dum=(700, 0, 0, 0, 0x11112222), tak=(400, 300, 0, 500, 0x33334444))
    put_gen(0, 1, 2)
    set_follow(0, 0, 0, 0)
    set_role(20, 1, 60, cell=1)                    # Seq 2 follows Seq 1
    set_role(20, 2, 60, cell=CELL)                 # Seq 7 follows Seq 2
    clear_slots()
    if first_is_drum:
        drum_leader(code=0x10000, addr=SEQ3, idx=2, kick=(0, 3, 8, 11), snare=(4, 12))
    else:
        seq_obj(SEQ3, 0x10000)
        lane(2, SEQ3)
    seq_obj(SEQ2, 0x10001)
    lane(1, SEQ2)
    seq_obj(SEQ, 0x102)
    lane(0, SEQ)
    objs = {"1": SEQ3, "2": SEQ2, "7": SEQ}
    pref, bad = {}, []
    for bar in range(bars + 1):
        base = bar * grid(16)
        for a_ in objs.values():
            e.uc.mem_write(struct.unpack("<I", bytes(e.uc.mem_read(a_ + 0xC20, 4)))[0] + 0x38, struct.pack("<q", base))
        for st in range(16):
            lo, hi = base + grid(st), base + grid(st + 1)
            for key in order:
                tick(objs[key], lo, lo + 1)
            for x in range(1, 4):
                for key in order:
                    tick(objs[key], lo + x * (hi - lo) // 4, lo + x * (hi - lo) // 4 + 1)
            if st == 0 and bar > 0:
                pass
        # at the end of the bar: what Seq 2 had stored for the next bar, before it plays it
        ent = slot_entries(2)
        if bar + 1 in ent:
            pref[bar + 1] = ent[bar + 1]
        if bar in ent and bar in pref and bar >= 1:
            if pref[bar] != ent[bar]:
                bad.append((bar, pref[bar], ent[bar]))
    return bad, len([b for b in pref if b >= 1])


for first in (True, False):
    for order in (("1", "2", "7"), ("7", "2", "1")):
        bad, n_ = chain(first, order)
        check(f"chain 7 -> 2 -> 1 (Seq 1 a {'drum sequence' if first else 'GEN'}, call order {'/'.join(order)}): Seq 2's stored next bar is what it plays, "
              f"{n_} bars", not bad and n_ >= 3, bad[:2])
drum_leader()

# ---------------------------------------------------------------- the first bar: the follower plays unlinked until the leader's bar is stored
seq_obj(SEQ, 0x102)
lane(0, SEQ)
put_gen(0, 0, 1)
seq_obj(SEQ2, 0x10001)
lane(1, SEQ2)
clear_slots()
set_role(20, 2, 100)
first_bar = bar_steps(SEQ, 16)
set_role(20, 0, 100)
base_notes = bar_steps(SEQ, 16)
check("the first bar with a GEN leader that has not played yet: step 0 is unlinked, the rest follows once the idle call has stored the leader's bar",
      [x for x in first_bar if x[0] < grid(1)] == [x for x in base_notes if x[0] < grid(1)] and first_bar != base_notes, (first_bar[:3], base_notes[:3]))

# ---------------------------------------------------------------- cost and stack, with the most expensive golden vectors
if "--cost" not in sys.argv:                                  # the counts take ~10 minutes: python3 test_follow_play.py --cost
    print(f"{fails} failed")
    sys.exit(1 if fails else 0)
import json
import os
counter = {"n": 0}
h = e.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: counter.__setitem__("n", counter["n"] + 1))
GP = 0x24076000
GO = 0x24075000
worst = {}
for fn in ("golden.json", "golden_v51.json"):
    for vec in json.load(open(os.path.join("tests", "gen_golden", fn))):
        p = vec["p"]
        ln = p["seqLength"]
        if ln not in (16, 32, 64):
            continue
        dd, tt = p["dum"], p["tak"]
        e.uc.mem_write(GP, struct.pack("<HHhHI HHhHI HH BBBBB3x", dd["density"], dd["spread"], dd["rotation"], dd["drive"], dd["seed"] & 0xFFFFFFFF,
                                       tt["density"], tt["spread"], tt["rotation"], tt["life"], tt["seed"] & 0xFFFFFFFF,
                                       p["grid"], p["clapMacro"], p["coupling"], p["dyn"], p["meter"], p["grouping"], ln))
        counter["n"] = 0
        e.call("gen_eval", GP, vec.get("bar", 0) if isinstance(vec.get("bar", 0), int) else 0, GO, count=80_000_000)
        if counter["n"] > worst.get(ln, (0,))[0]:
            worst[ln] = (counter["n"], p)


def lowest_sp():
    lo = e.uc.mem_read(STACK - 0x3000, 0x3000)
    for i in range(len(lo)):
        if lo[i] != 0xA5:
            return STACK - (STACK - 0x3000 + i)
    return 0


def measure(addr, lo, hi):
    e.uc.mem_write(STACK - 0x3000, b"\xA5" * 0x3000)
    counter["n"] = 0
    tick(addr, lo, hi)
    return counter["n"], lowest_sp()


def knobs_of(p):
    return dict(used=5, dum=(p["dum"]["density"], p["dum"]["spread"], p["dum"]["rotation"], p["dum"]["drive"], p["dum"]["seed"] & 0xFFFFFFFF),
                tak=(p["tak"]["density"], p["tak"]["spread"], p["tak"]["rotation"], p["tak"]["life"], p["tak"]["seed"] & 0xFFFFFFFF),
                grid=p["grid"], clap=p["clapMacro"], cpl=p["coupling"], dyn=p["dyn"], grp=p["grouping"])


def put_full(slot, row, col, k):
    e.call("gen_entry", BLOCK, 0)
    e.call("gen_entry", BLOCK, 20)
    i = slot * 20 + row * 5 + col
    raw = (struct.pack("<HHhHI", *k["dum"]) + struct.pack("<HHhHI", *k["tak"]) + struct.pack("<HH", k["grid"], k["clap"])
           + bytes([k["cpl"] | k["grp"] << 4, k["dyn"], k["used"], 0, 0, 36, 38, 39]))
    e.uc.mem_write(GEN_A + 4 + 36 * i, raw)


def setup(len_, p, leader):
    meter = p["meter"]
    for a_, code in ((SEQ, 0x102), (SEQ2, 0x10001)):
        seq_obj(a_, code, steps=len_)
        e.call(e.sym["seqmod_msg"], a_, 0x166, meter, 0)
        e.call(e.sym["seqmod_msg"], a_, 0x16B, meter, 0)
    lane(0, SEQ)
    lane(1, SEQ2, drum=1 if leader == "drum" else 0)
    put_full(0, 1, 2, knobs_of(p))
    put_full(0, 0, 1, knobs_of(p))
    if leader == "drum":
        drum_leader(steps=len_, kick=tuple(range(0, len_, 4)), snare=tuple(range(4, len_, 8)))
        lane(0, SEQ)
        lane(1, SEQ2, drum=1)
    clear_slots()
    set_role(20 if leader else 0, 2 if leader else 0, 50)


def unit_of(len_, meter):
    return (2 * 240 * meter + meter) // (2 * meter)               # n = d = meter: one step is 240 ticks


print("     the most expensive golden vector per length (gen_eval alone):", {k: v[0] for k, v in sorted(worst.items())})
print("     instructions / lowest stack bytes (below the call's own arguments) of one gen_tick call, worst vector as both leader and follower")
for len_ in (16, 32, 64):
    cost_g, p = worst[len_]
    res = {}
    for name, leader in (("unlinked", None), ("drum leader", "drum"), ("GEN leader", "gen")):
        setup(len_, p, leader)
        worst_call, worst_sp = 0, 0
        for bar in (0, 1):
            for st in range(len_):
                lo = bar * grid(len_) + grid(st)
                if leader == "gen":
                    tick(SEQ2, lo, lo + 1)                 # the leader plays too, as it does (stores its hits)
                n_, sp = measure(SEQ, lo, lo + 1)
                worst_call, worst_sp = max(worst_call, n_), max(worst_sp, sp)
                if leader == "gen":
                    for x in (1, 2, 3):
                        measure(SEQ, lo + x * 40, lo + x * 40 + 1)
        res[name] = (worst_call, worst_sp)
    setup(len_, p, "gen")
    first, first_sp = measure(SEQ, 0, 1)                   # the first step: the leader's bar is not stored
    idle_f = idle_l = 0
    sp_f = sp_l = 0
    for x in range(1, 12):                                 # idle calls of the follower: works the leader's bar out
        n_, sp = measure(SEQ, x, x + 1)
        if n_ > idle_f:
            idle_f, sp_f = n_, sp
    for st in range(len_):                                 # the leader plays its bar, then its idle calls in the second half
        tick(SEQ2, grid(st), grid(st) + 1)
    for st in range(len_):
        for x in range(1, 4):
            n_, sp = measure(SEQ2, grid(st) + x, grid(st) + x + 1)
            if n_ > idle_l:
                idle_l, sp_l = n_, sp
    print(f"     {len_:2d} steps (gen_eval alone {cost_g:7d}): unlinked {res['unlinked'][0]:7d} / {res['unlinked'][1]:5d} B, drum leader {res['drum leader'][0]:7d} / {res['drum leader'][1]:5d} B, "
          f"GEN leader {res['GEN leader'][0]:7d} / {res['GEN leader'][1]:5d} B, first step {first:7d} / {first_sp:5d} B, "
          f"follower's idle (works the leader's bar out) {idle_f:7d} / {sp_f:5d} B, leader's idle (next bar) {idle_l:7d} / {sp_l:5d} B")
# Pitch on
e.call("gen_pset", BLOCK, 0)
setup(64, worst[64][1], "gen")
e.uc.mem_write(PSET + 16 * (0 * 20 + CELL), bytes([0x21, 80, 40, 100, 50, 30, 20, 0, 0, 0, 0, 0, 0, 0, 0, 0]))
for st in range(64):
    tick(SEQ2, grid(st), grid(st) + 1)
wc, wsp = 0, 0
for st in range(64):
    n_, sp = measure(SEQ, grid(st), grid(st) + 1)
    wc, wsp = max(wc, n_), max(wsp, sp)
print(f"     64 steps, Pitch on (3 pads), GEN leader: worst call {wc} / {wsp} B")
e.uc.mem_write(PSET + 16 * (0 * 20 + CELL), bytes(16))
e.uc.hook_del(h)
print(f"{fails} failed")
sys.exit(1 if fails else 0)
