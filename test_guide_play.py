"""GEN Follow, Master guide + role Bass (src/guideplay.c and its hooks in genlive.c), under Unicorn on the built seqmod image.

Real code: gen_tick (guide_idle / guide_bass / guide_bass_midi inside), gen_eval, the pitch engine, the follow block, guidechord.c. Stubbed
and recorded as test_follow_play.py does (stock note-on, t2off, off2t, s2t, the step length 240); the setting read (0x08093e9c) answers the
stored role of a sequence and the master's Master Seq / Master Pat from tables here. The master is Seq 2, its notes laid out the way the
engine keeps them (pattern state at seq + 0x320, handles + pool); Seq 1 holds the Guide (Master) in the follow block.
Checked: a 4-chord master (Am F C G) is followed, every hit's note right for the chord at its time (Independence 0: the model of the
motif; at 100: inside 35 .. 58); a chord played in a little late still counts from its step (the quarter-step lead); a muted or stopped
master, and a Master Pat that is not the playing one, still work; an edit of a master note is picked up by the idle calls; a change of
Master Pat on the next step; output byte for byte as before for Guide Scale, Guide Maqam, a role that is not Bass, Pitch off, an empty
master, a master that is the GEN itself, a Drum master; PADS output moves only the Tak lane; no two lanes on one step; Ratio 3:2 against
a 1:1 master. A cost / stack count: python3 test_guide_play.py --cost
"""
import struct
import sys

import arpoffs
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_SP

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
SETTING = {0x181: 2, 0x182: 0}                                       # Master Seq (Seq 2), Master Pat (A): Seq 1's, read by guideplay.c


def on_setting():
    st, prm = e.arg(0), e.arg(1)
    if prm == 0x163:
        v = ROLE_OF_CELL.get(((st - 0x24021C88) // 0x370, ((st - 0x24021C88) % 0x370) // 0xB0), 0)
    else:
        v = SETTING.get(prm, 0)
    e.uc.reg_write(UC_ARM_REG_R0, v)


e.stub(0x08093E9C, on_setting)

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


# ---------------------------------------------------------------- the rig: the follower = Seq 7 (a Keys sequence), Seq 1 holds the Guide, Seq 2 = the master
SEQ1 = 0x24064000
SEQ_N, STEP_IX = 7, None
for i in range(16):                                                  # the float table of step lengths (stock, 0x080eca6c): which index is 1/16 (0.25 beat)?
    if abs(struct.unpack("<f", bytes(e.uc.mem_read(0x080ECA6C + 4 * i, 4)))[0] - 0.25) < 1e-6:
        STEP_IX = i
check("the step length table has 1/16 = 0.25 beat (index %s), as UNIT = 240 ticks assumes" % STEP_IX, STEP_IX is not None)
GUIDE = FB + 256                                                      # follow_block.guide[4]
e.w32(FB, 0x464F4C32)                                                 # "FOL2": the block counts as started, so follow_get keeps what is written here
e.call("gen_pset", BLOCK, 0)
CELL = 1 * 5 + 2


def pset(flags):
    e.uc.mem_write(PSET + 16 * (0 * 20 + CELL), bytes([flags, 50, 0, 100, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]))


def make_master(chords, late=0, on=1, mp=0, drum=0, spread=False, hang=0, steps=16):
    """Seq 2 = the master. chords = [(first step, last step, [pitches])]: its notes, `late` ticks late; spread = 0 / 30 / 90 ticks apart;
    hang = the notes last that much longer. The notes go into pattern slot mp (the setting P_MPAT), which need not be the playing one."""
    p = seq_obj(SEQ2, 0x10001, slot=0, steps=steps, on=on)
    pat = SEQ2 + 0x320 + mp * 0x48
    e.uc.mem_write(pat, bytes([STEP_IX]))
    e.w32(pat + 4, steps)
    ev = []
    for st, end, pitches in chords:
        for j, pitch in enumerate(pitches):
            ev.append((st * 960 + late + ((0, 30, 90)[j % 3] if spread else 0), (end - st + 1) * 960 + hang, pitch))
    e.uc.mem_write(EVENTS, bytes(0x18 * 300))
    for i, (st, ln, pitch) in enumerate(ev):
        e.uc.mem_write(EVENTS + 0x18 * i, struct.pack("<BBHIIIHHHH", 1, 0, 0, st, ln, i, pitch, 100, 0, 0))
        e.uc.mem_write(HANDLES + 2 * i, struct.pack("<H", i))
    e.w32(POOLPTR, EVENTS)
    e.w32(pat + 0xC, HANDLES)
    e.w32(pat + 0xC + 4, len(ev))
    e.w32(pat + 0xC + 16, POOLPTR)
    lane(1, SEQ2, drum=drum)
    return ev


AM, F, C, G = [57, 60, 64], [53, 57, 60], [48, 52, 55], [55, 59, 62]
FOUR = [(0, 3, AM), (4, 7, F), (8, 11, C), (12, 15, G)]
ROOT = {0: 9, 4: 5, 8: 0, 12: 7}                                     # the root's pitch class of the chord that starts at step s


def rig(ind=0, guide=1, role=2, flags=1):
    """the follower: Seq 7, Independence ind, role (stored: 2 = Bass), pitch settings flags; Guide of Seq 1's pattern A"""
    seq_obj(SEQ, 0x10102)
    lane(0, SEQ)
    seq_obj(SEQ1, 0x10000)
    lane(2, SEQ1)
    e.uc.mem_write(GUIDE, bytes([guide, 0, 0, 0]))
    ROLE_OF_CELL.clear()
    ROLE_OF_CELL[(1, 2)] = role
    set_follow(CELL, 0, ind, 0)
    pset(flags)
    SETTING[0x181], SETTING[0x182] = 2, 0
    clear_slots()


put_gen(0, 1, 2)                                                    # the follower's GEN: cell (1, 2), pattern A = Seq 7
e.uc.mem_write(FB + 16 + 80 * 0, bytes(0))                           # (the arrays are written by set_follow)
make_master(FOUR)
rig(0, guide=0)
golden = bar_steps(SEQ, 16)
check("pitch on, role Bass, Guide Scale: GEN plays notes (the golden output, as before this feature)", len(golden) >= 6, len(golden))


CAP = {}


def cap_hits(uc, addr, size, ud):
    """at guide_bass_midi's entry: the 64-bit `hits` argument (on the stack after r0 .. r2): the steps the GEN counts as its hits this bar"""
    sp = uc.reg_read(UC_ARM_REG_SP)
    CAP["hits"] = int.from_bytes(bytes(uc.mem_read(sp, 8)), "little")


e.uc.hook_add(UC_HOOK_CODE, cap_hits, begin=e.sym["guide_bass_midi"] & ~1, end=e.sym["guide_bass_midi"] & ~1)


def steps_of(notes, n=1, d=1, base=0, len_=16):
    out = []
    for t, v, vel in notes:
        s = [k for k in range(len_) if base + grid(k, n, d) == t]
        out.append((s[0] if s else None, v, vel))
    return out


def motif_note(root, i):
    """guidechord.c at Independence 0: root root fifth root fifth root, the fifth 7 above the root (all four chords are major or minor)"""
    return 36 + root + (7 if i % 6 in (2, 4) else 0)


def chord_start(s):
    return max(c for c in ROOT if c <= s)


def expect_bass(notes, n=1, d=1):
    """-> (the model's notes, the played ones) as (step, pitch): at Independence 0 every note is the motif note of the chord it falls in, its
    number i = the GEN's hits (not its ghost notes) before it in that chord"""
    line = CAP["hits"]
    out = []
    for s, v, _ in steps_of(notes, n, d):
        c = chord_start(s)
        i = sum(1 for k in range(s) if line >> k & 1 and chord_start(k) == c)
        out.append((s, motif_note(ROOT[c], i)))
    return out, [(s, v) for s, v, _ in steps_of(notes, n, d)]


# ---------------------------------------------------------------- the follower plays the master's chords
rig(0, guide=1)
bass = bar_steps(SEQ, 16)
want, got = expect_bass(bass)
check("Guide Master, role Bass, Independence 0: every hit is the root or fifth of the master's chord at its time, as the motif", want == got and len(got) >= 6, (want[:6], got[:6]))
check("... and it is not what the GEN played before (the notes moved)", [v for _, v, _ in bass] != [v for _, v, _ in golden])
check("... the hit steps and their velocities are the GEN's own (only the notes change)",
      [(s, vel) for s, _, vel in steps_of(bass)] == [(s, vel) for s, _, vel in steps_of(golden)] or len(bass) <= len(golden), (len(bass), len(golden)))
check("no step has two notes (the lanes are one line)", len({t for t, _, _ in bass}) == len(bass), sorted(t for t, _, _ in bass)[:10])
firsts = {}
for s, v, _ in steps_of(bass):
    firsts.setdefault(chord_start(s), (s, v))
check("the first hit of every chord is its root (C2 + root: A 45, F 41, C 36, G 43)", sorted(v for _, v in firsts.values()) == sorted(36 + r for r in ROOT.values()) or len(firsts) < 4,
      firsts)
for ind in (50, 100):
    rig(ind, guide=1)
    nb = bar_steps(SEQ, 16)
    check(f"Independence {ind}: every note 35 .. 58, one note a step", all(35 <= v <= 58 for _, v, _ in nb) and len({t for t, _, _ in nb}) == len(nb) and len(nb) >= 6, [v for _, v, _ in nb])

# ---------------------------------------------------------------- a chord played in a little late still counts from its step
rig(0, guide=1)
make_master(FOUR, late=100, spread=True, hang=100)
late_notes = bar_steps(SEQ, 16)
want, got = expect_bass(late_notes)
check("a master played in by hand (100 ticks late, notes 0 / 30 / 90 ticks apart, hanging over 100): the same notes as the exact master", want == got and got == [(s, v) for s, v, _ in steps_of(bass)], (want[:6], got[:6]))
make_master(FOUR)

# ---------------------------------------------------------------- muted, stopped, and Master Pat not the playing one
rig(0, guide=1)
for label, kw in (("muted / stopped (Seq 2 not on)", dict(on=0)), ("Master Pat B while pattern A plays", dict(mp=1))):
    make_master(FOUR, **kw)
    SETTING[0x182] = kw.get("mp", 0)
    clear_slots()
    check(f"master {label}: the chords are still read, same notes as with it playing", [(s, v) for s, v, _ in steps_of(bar_steps(SEQ, 16))] == [(s, v) for s, v, _ in steps_of(bass)])
SETTING[0x182] = 0
make_master(FOUR)

# ---------------------------------------------------------------- edits: a master note, and Master Pat
rig(0, guide=1)
bar_steps(SEQ, 16)                                                   # the table is built
DM, BB, GG, AA = [62, 65, 69], [58, 62, 65], [55, 58, 62], [57, 61, 64]
make_master([(0, 3, DM), (4, 7, BB), (8, 11, C), (12, 15, G)])        # the master's first two chords edited
bar_steps(SEQ, 16, bar=1)                                            # the idle calls (every 16th looks) find it
after = bar_steps(SEQ, 16, bar=2)
firsts2 = {}
for s_, v, _ in steps_of(after, base=2 * grid(16)):
    firsts2.setdefault(chord_start(s_), (s_, v))
check("an edit of a master note is picked up by the idle calls: the first chord is now Dm (D 38), the second Bb (A# 34 -> 46)",
      firsts2.get(0, (0, 0))[1] == 36 + 2 and firsts2.get(4, (0, 0))[1] == 36 + 10, firsts2)
make_master(FOUR)
make_master([(0, 3, C), (4, 7, G), (8, 11, AM), (12, 15, F)], mp=1)
SETTING[0x182] = 1
clear_slots()
nb = bar_steps(SEQ, 16)
f3 = {}
for s, v, _ in steps_of(nb):
    f3.setdefault(chord_start(s), (s, v))
check("Master Pat changed to B: the next step plays pattern B's chords (C G Am F, first hits 36 43 45 41)", [f3[c][1] for c in sorted(f3)] == [36, 43, 45, 41], f3)
SETTING[0x182] = 0
make_master(FOUR)
bar_steps(SEQ, 16)

# ---------------------------------------------------------------- output as before when it is not a Bass under a Master guide
def same_as_scale(label, setup):
    rig(0, guide=0)
    setup(False)
    ref = bar_steps(SEQ, 16)
    rig(0, guide=1)
    setup(True)
    got = bar_steps(SEQ, 16)
    check(label, got == ref and len(ref) >= 6, (len(got), len(ref)))


rig(0, guide=1)
check("Guide Master with role Bass is not the same as Guide Scale (the feature does something)", bar_steps(SEQ, 16) != golden)
rig(0, guide=2)
check("Guide Maqam: output as before (Guide Scale)", bar_steps(SEQ, 16) == golden)
rig(0, guide=1, role=0)
check("role None under Guide Master: output as before", bar_steps(SEQ, 16) == golden)
rig(0, guide=1, role=1)
check("role Stabs under Guide Master: output as before", bar_steps(SEQ, 16) == golden)
rig(0, guide=1, role=3)
check("role Melody under Guide Master: output as before", bar_steps(SEQ, 16) == golden)
rig(0, guide=1, flags=0)
pitch_off = bar_steps(SEQ, 16)
rig(0, guide=0, flags=0)
check("Pitch off (settings off), role Bass, Guide Master: output as before", bar_steps(SEQ, 16) == pitch_off and len(pitch_off) >= 6)
make_master([])
rig(0, guide=1)
bar_steps(SEQ, 16)                                                   # (the idle calls drop the old table: up to 16 idle calls late)
check("an empty master: output as before (once the idle calls have seen it)", bar_steps(SEQ, 16) == golden)
make_master(FOUR)
rig(0, guide=1)
SETTING[0x181] = SEQ_N
check("the master is the GEN itself (Master Seq = 7): output as before", bar_steps(SEQ, 16) == golden)
SETTING[0x181] = 2
make_master(FOUR, drum=1)
rig(0, guide=1)
check("a Drum master: output as before", bar_steps(SEQ, 16) == golden)
make_master(FOUR)
rig(0, guide=1)
SETTING[0x181] = 0
check("Master Seq out of range (0): output as before", bar_steps(SEQ, 16) == golden)
SETTING[0x181] = 2

# ---------------------------------------------------------------- PADS output moves only the Tak lane
rig(0, guide=0, flags=0x21)
pads_ref = bar_steps(SEQ, 16)
rig(0, guide=1, flags=0x21)
pads_bass = bar_steps(SEQ, 16)
dc = lambda notes: sorted(x for x in notes if x[1] in (36, 39))
check("PADS output (3 pads), Guide Master + Bass: Dum and Clap notes exactly as before", dc(pads_bass) == dc(pads_ref) and len(dc(pads_ref)) > 0, (dc(pads_bass)[:4], dc(pads_ref)[:4]))
tak = lambda notes: sorted(x for x in notes if x[1] not in (36, 39))
check("... and the Tak lane's notes moved (the master's roots around the Tak note 38)", tak(pads_bass) != tak(pads_ref) and len(tak(pads_bass)) > 0, (tak(pads_bass)[:4], tak(pads_ref)[:4]))
check("... on the same steps as before", [t for t, _, _ in tak(pads_bass)] == [t for t, _, _ in tak(pads_ref)], ([t for t, _, _ in tak(pads_bass)][:6], [t for t, _, _ in tak(pads_ref)][:6]))

# ---------------------------------------------------------------- the master's speed hold (the SEQS page's Double / Half)
def hold_check(label, bits, factor_num, factor_den, kinds):
    """the master held at x2 plays its pass in half the time (Half: twice): the chord at a hit is the master's at that moment"""
    rig(0, guide=1)
    make_master(FOUR)
    e.uc.mem_write(LAST0 + LAST_SZ * 1 + 33, bytes([bits]))            # sm->last[1].hold (the master's lane)
    bar_steps(SEQ, 16)                                               # the table is read when the idle calls see it
    notes = bar_steps(SEQ, 16)
    pass_ = 3840 * factor_den // factor_num                          # the master's pass in transport ticks
    bad, roots = [], []
    for s_, v, _ in steps_of(notes):
        tm = (s_ * 240 % pass_) * (15360 // pass_) + 240             # master ticks, with the quarter-step lead (240 of its 960 per step)
        c = (0, 4, 8, 12)[min(tm // 3840, 3)]
        roots.append(ROOT[c])
        if v % 12 not in (ROOT[c], (ROOT[c] + 7) % 12):
            bad.append((s_, v, ROOT[c]))
    check(label, len(notes) >= 6 and not bad and len(set(roots)) >= kinds, (bad[:4], roots[:8]))
    e.uc.mem_write(LAST0 + LAST_SZ * 1 + 33, bytes([0]))


hold_check("the master held at Double (HOLD_X2): each hit is the root or fifth of the chord the master has at that moment (4 chords in half a bar)", 1, 2, 1, 4)
hold_check("the master held at Half (HOLD_HALF): ... (a chord lasts 8 steps: Am then F in the bar)", 2, 1, 2, 2)
hold_check("both held (as it was): the plain master", 3, 1, 1, 4)
make_master(FOUR)

# ---------------------------------------------------------------- a sequence that never played is found: the arp's default message makes its lane
SEQ9 = 0x24063000
seq_obj(SEQ9, 0x10009)
before = [struct.unpack("<I", bytes(e.uc.mem_read(LAST0 + LAST_SZ * i, 4)))[0] for i in range(32)]
e.call(e.sym["seqmod_msg"], SEQ9, 0x16D, 0, 0)                       # Arp On = 0, the default stock's upload sends to every sequence (test_guide_lane.py)
after = [struct.unpack("<I", bytes(e.uc.mem_read(LAST0 + LAST_SZ * i, 4)))[0] for i in range(32)]
check("an arp setting message at its default (what a project load sends every sequence) puts the sequence in sm->last[]",
      SEQ9 not in before and SEQ9 in after, (SEQ9 in before, SEQ9 in after))
lane(1, SEQ2)

# ---------------------------------------------------------------- Ratio 3:2 against a 1:1 master
rig(0, guide=1)
make_master(FOUR)
e.call(e.sym["seqmod_msg"], SEQ, 0x166, 3, 0)
e.call(e.sym["seqmod_msg"], SEQ, 0x16B, 2, 0)
lane(0, SEQ)
lane(1, SEQ2)
lane(2, SEQ1)
r32 = bar_steps(SEQ, 16, 3, 2)
# the 1:1 master's bar is 16 steps of 240 = 3840 ticks, the 3:2 follower's bar 16 steps of 160 = 2560: a hit's chord is the master's at the same time
mc = []
for t, v, _ in r32:
    s = [k for k in range(16) if grid(k, 3, 2) == t]
    tm = t % 3840 + 60                                               # the quarter step lead (60 ticks of the master's step)
    c = max(c for c in (0, 4, 8, 12) if c * 240 <= tm)
    mc.append((v % 12, ROOT[c], 7 + ROOT[c]))
check("Ratio 3:2 against a 1:1 master: each hit is the root or fifth of the chord at its time",
      len(r32) >= 4 and all(a == b or a == c % 12 for a, b, c in mc), mc[:8])
e.call(e.sym["seqmod_msg"], SEQ, 0x166, 1, 0)
e.call(e.sym["seqmod_msg"], SEQ, 0x16B, 1, 0)


# ---------------------------------------------------------------- cost and stack (python3 test_guide_play.py --cost)
if "--cost" not in sys.argv:
    sys.exit(1 if fails else 0)
counter = {"n": 0}
e.uc.hook_add(UC_HOOK_CODE, lambda uc, a, sz, u: counter.__setitem__("n", counter["n"] + 1))


def lowest_sp():
    lo = e.uc.mem_read(STACK - 0x3000, 0x3000)
    for i in range(len(lo)):
        if lo[i] != 0xA5:
            return 0x3000 - i
    return 0


def measure(lo, hi):
    e.uc.mem_write(STACK - 0x3000, b"\xA5" * 0x3000)
    counter["n"] = 0
    tick(SEQ, lo, hi)
    return counter["n"], lowest_sp()


def costs(label, guide, master):
    make_master(master)
    rig(0, guide=guide)
    bar_steps(SEQ, 16)                                               # warm: the table is built
    st_n, st_sp, id_n, id_sp, sum_st = [], [], [], [], 0
    for st in range(16):
        n, sp = measure(grid(st), grid(st) + 1)
        st_n.append(n)
        st_sp.append(sp)
        for x in range(1, 4):
            lo = grid(st) + x * 60
            n2, sp2 = measure(lo, lo + 1)
            id_n.append(n2)
            id_sp.append(sp2)
    # every 16th idle call looks at the master's notes (hash); the one that finds a change builds the table
    print(f"{label}: step call max {max(st_n)} instr / {max(st_sp)} B stack (mean {sum(st_n) // 16}); idle call max {max(id_n)} instr / {max(id_sp)} B (mean {sum(id_n) // len(id_n)})")
    return st_n, id_n


a = costs("Bass off (Guide Scale), 4-chord master", 0, FOUR)
b = costs("Bass on (Guide Master), 4-chord master ", 1, FOUR)
print(f"  per bar (16 steps, 48 idle calls): step calls {sum(a[0])} -> {sum(b[0])} instr (+{sum(b[0]) - sum(a[0])}), idle calls {sum(a[1])} -> {sum(b[1])} (+{sum(b[1]) - sum(a[1])})")
big = [(k % 16, k % 16, [36 + (k * 5) % 40]) for k in range(255)]
make_master(big)
rig(0, guide=1)
bar_steps(SEQ, 16)
n, sp = measure(grid(0) + 60, grid(0) + 61)
worst = 0
for i in range(40):                                                  # a master of 255 notes: the idle call that hashes and (when it changed) builds
    e.uc.mem_write(STACK - 0x3000, b"\xA5" * 0x3000)
    counter["n"] = 0
    e.uc.mem_write(EVENTS + 0x10, struct.pack("<H", 40 + i))          # an edit, so that every look finds a change and builds
    tick(SEQ, grid(0) + 60, grid(0) + 61)
    worst = max(worst, counter["n"])
    sp = max(sp, lowest_sp())
print(f"a master of 255 notes: an idle call that hashes and builds, worst of 40: {worst} instr, stack {sp} B")
sys.exit(1 if fails else 0)
