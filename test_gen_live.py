"""GEN live playback (GEN 1e): src/genlive.c in bank 2 and its hooks in bank 1, under Unicorn.

Real code: gen_tick, gen_replace, gen_live_scan, gen_eval, ratchet_play (bank 2), seqmod_msg (the ratio),
seqmod_ratchet_tick (its early-out and the window it hands over), seqmod_arp_on, seqmod_ratchet_on_thunk.
Stubbed (recorded): the stock note-on 0x0805cef4, note-off 0x0805d070, t2off 0x08069c64, off2t 0x08069c44, s2t
0x08069c94 (identity: Groove Stock), the step length 0x0805cac0 (240), the voice map 0x0806e960 (identity).
NOT run: the stock caller that cuts a block into segments (its contiguity is read from the disassembly, see
HANDOFF-GEN-live.md; the windows here are fed the way it feeds them: each one starts where the last ended), the unit's
sound, the engine's off-table flush on stop / pattern change.

Proved here: the notes of a pass do not depend on how the pass is cut into windows (no gap, no repeat); they are the
notes gen_eval gives (pitch, velocity, tick on the ratio grid, the chance roll); the bar comes from the transport; gate
(Duty) and ratchets; one entry per pattern slot; LIVE off, the Automation bank and a stretched sequence are silent;
Replace; the note-off booking skip in the thunk; a full hit table loses hits and nothing else.
"""
import random
import struct
import sys

import arpoffs
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R5, UC_ARM_REG_R9, UC_ARM_REG_SP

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
GEN_A = BLOCK + 0x56800 + 0x44110 + 0x1800                       # gen.h GEN_OFFSET
GEN_BCD = BLOCK + ((0x56800 + 0x37800 + 0x1000 - 0x874) & ~7)     # gen.h GEN2_OFFSET
e.uc.mem_write(STATE, bytes(0x1000))
e.uc.mem_write(ARP, bytes(0x2000))
e.uc.mem_write(BLOCK + 0x56800 + 0x37800, bytes(0x1000))
SEQ, CLOCK, WIN, XOUT, PARAMS = 0x24066000, 0x24073000, 0x24074000, 0x24075000, 0x24076000
HITS = STATE + 776 + 32 * 56 + 8                                  # seqmod.h: hits_used, then hit[32] x 24 bytes
HITS_USED = HITS - 8
P_N, P_D = 0x166, 0x16B
UNIT = 240
O = arpoffs.offsets()
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


# ---- the firmware, stubbed and recorded ----
played = []                                                       # (voice, velocity, tick) of each note-on
last_t = {"t": 0}


played_chan = []                                                  # the channel of each note-on (the 5th argument, on the stack)


def on_note():
    played.append((e.arg(1), e.arg(2), last_t["t"]))
    from unicorn.arm_const import UC_ARM_REG_SP
    played_chan.append(struct.unpack("<I", bytes(e.uc.mem_read(e.uc.reg_read(UC_ARM_REG_SP), 4)))[0] & 0xFFFF)


def on_t2off():
    last_t["t"] = struct.unpack("<q", bytes(e.uc.mem_read(e.arg(1), 8)))[0]
    e.ret(0)


def on_s2t():
    e.uc.mem_write(e.arg(0), struct.pack("<q", (e.arg(2) | e.arg(3) << 32) if e.arg(3) < 0x80000000 else
                                         (e.arg(2) | e.arg(3) << 32) - (1 << 64)))
    e.ret()


e.stub(0x0805CAC0, lambda: e.uc.mem_write(e.arg(0), struct.pack("<q", UNIT)))
e.stub(0x0806E960, lambda: e.ret(e.arg(1)))
e.stub(0x0805CEF4, on_note)
e.stub(0x0805D070, lambda: None)
e.stub(0x08069C64, on_t2off)
e.stub(0x08069C44, lambda: e.uc.mem_write(e.arg(0), struct.pack("<q", last_t["t"])))
e.stub(0x08069C94, on_s2t)


# ---- the knobs of one cell, as gen.h lays them out, and their gen_params ----
def knobs(used=5, dum=(500, 0, 0, 0, 0x44554D31), tak=(300, 200, 0, 500, 0x54414B31), grid_=0, clap=0, cpl=0, grp=0, dyn=0,
          notes=(36, 38, 39)):
    return dict(used=used, dum=dum, tak=tak, grid=grid_, clap=clap, cpl=cpl, grp=grp, dyn=dyn, notes=notes)


def pack_knobs(k):
    return (struct.pack("<HHhHI", *k["dum"]) + struct.pack("<HHhHI", *k["tak"]) + struct.pack("<HH", k["grid"], k["clap"])
            + bytes([k["cpl"] | k["grp"] << 4, k["dyn"], k["used"], 0, 0, *k["notes"]]))


def pack_params(k, meter, length):
    return (struct.pack("<HHhHI", *k["dum"]) + struct.pack("<HHhHI", *k["tak"]) + struct.pack("<HH", k["grid"], k["clap"])
            + bytes([k["cpl"], k["dyn"], meter, k["grp"], length, 0, 0, 0]))


def put(slot, row, col, k):
    """the entry of pattern `slot`, cell row / col"""
    e.call("gen_entry", BLOCK, 0)                                  # both tables' magic words first
    e.call("gen_entry", BLOCK, 20)
    i = slot * 20 + row * 5 + col
    at = GEN_A + 4 + 36 * i if i < 20 else GEN_BCD + 4 + 36 * (i - 20)
    e.uc.mem_write(at, pack_knobs(k))


def pattern(slot=0, code=0x102, steps=16, duty=1.0, base=0, step_mode=1):
    """the engine's sequence object: its cell code (row 1, col 2), the pattern slot it plays, step count, Duty, pass start"""
    e.uc.mem_write(SEQ, bytes(0xD00))
    p = SEQ + 0x320 + slot * 0x48
    e.w32(SEQ + 0x18, code)
    e.w32(SEQ + 0xC20, p)
    e.uc.mem_write(SEQ + 0x5E, bytes([step_mode]))                 # Step Mode (param 0x88; on is stock's default)
    e.w32(p + 4, steps)
    e.uc.mem_write(p + 8, struct.pack("<f", duty))
    e.uc.mem_write(p + 0x38, struct.pack("<q", base))


def ratio(n, d, slot=0):
    e.call(e.sym["seqmod_msg"], SEQ, P_N, n, slot)
    e.call(e.sym["seqmod_msg"], SEQ, P_D, d, slot)


def reset():
    played.clear()
    played_chan.clear()
    e.uc.mem_write(SEQ + 0x70, bytes(0x204))
    e.uc.mem_write(HITS_USED, bytes(8 + 24 * 32))


def tick(lo, hi, a3=0, a5=0x55):
    e.uc.mem_write(WIN, struct.pack("<qq", lo, hi))
    e.w32(STACK, a3)
    e.w32(STACK + 4, a5)
    e.w32(STACK + 8, WIN)
    e.call(e.sym["gen_tick"], STATE, BLOCK, SEQ, CLOCK, count=60_000_000)


def hit_table():
    out = []
    for i in range(32):
        s_, voice, t, gate, chan, vel = struct.unpack("<IIqiHH", bytes(e.uc.mem_read(HITS + 24 * i, 24)))
        if s_:
            out.append((t, voice, vel, gate))
    return sorted(out)


def run(windows):
    reset()
    for lo, hi in windows:
        tick(lo, hi)
    return sorted((t, v, vel) for (v, vel, t) in played), hit_table()


def grid(k, n, d):
    return (2 * k * UNIT * d + n) // (2 * n)


def pass_of(len_, n, d, base=0):
    return [(base, base + grid(len_, n, d))]


def xor32(s):
    s &= 0xFFFFFFFF
    s ^= (s << 13) & 0xFFFFFFFF
    s ^= s >> 17
    s ^= (s << 5) & 0xFFFFFFFF
    return s


def expected(k, meter, length, bar, n, d, base, duty=1.0):
    """bake()'s reading of gen_eval's output plus gen_tick's roll: [(tick, pitch, vel, gate ticks, ratchet)] sorted"""
    e.uc.mem_write(PARAMS, pack_params(k, meter, length))
    e.call("gen_eval", PARAMS, bar, XOUT)
    o = bytes(e.uc.mem_read(XOUT, 0x402))
    lanes = (o[0:0x180], o[0x180:0x300])
    clap, clap_prob = o[0x300:0x340], o[0x340:0x380]
    seeds = (k["dum"][4], k["tak"][4], k["dum"][4])
    out = []
    for st in range(length):
        for lane in range(3):
            gate, rat = 1, 0
            if lane == 2:
                if not clap[st]:
                    continue
                vel, prob = 100, clap_prob[st]
            else:
                w, hits, orn, g, pr, rt = (lanes[lane][i * 64 + st] for i in range(6))
                if hits:
                    vel, prob, gate, rat = 70 + w * 57 // 255, pr, g or 1, rt if rt > 1 else 0
                elif orn:
                    vel, prob = orn, pr
                else:
                    continue
            if prob < 100:
                h = xor32(seeds[lane] ^ ((bar * 0x9E3779B9) & 0xFFFFFFFF) ^ (((st + 1) * 0x85EBCA6B) & 0xFFFFFFFF)
                          ^ ((lane * 0xC2B2AE35) & 0xFFFFFFFF))
                if h % 100 >= prob:
                    continue
            whole = grid(st + gate, n, d) - grid(st, n, d)
            out.append((base + grid(st, n, d), k["notes"][lane], max(1, min(127, vel)), int(whole * duty + 0.5), min(rat, 8)))
    return sorted(out)


check("gen_tick / gen_replace / gen_live_scan are in bank 2",
      all(e.sym[f] >= 0x08100000 for f in ("gen_tick", "gen_replace", "gen_live_scan", "gen_entry")))
check("the hooks stay in bank 1", all(e.sym[f] < 0x08100000 for f in ("seqmod_ratchet_note", "seqmod_ratchet_on_thunk", "seqmod_arp_on")))

# ---- one GEN, 1:1, 16 steps, pattern A of cell (1, 2) ----
K = knobs()
put(0, 1, 2, K)
pattern()
ratio(1, 1)
exp0 = expected(K, 8, 16, 0, 1, 1, 0)
check("the test has something to play (gen_eval gives hits, with a ratchet among them or not)", len(exp0) >= 4, len(exp0))
notes, hits = run(pass_of(16, 1, 1))
check("one window over the pass: the notes are gen_eval's through bake's mapping (tick, pitch, velocity)",
      notes == [(t, p, v) for (t, p, v, _g, _r) in exp0], (notes[:4], exp0[:4]))
want_hits = sum(r - 1 for (_t, _p, _v, _g, r) in exp0 if r > 1)
check("... and every ratchet's other hits are in the hit table (as many as fit)", len(hits) == min(32, want_hits),
      (len(hits), want_hits))
check("hits_used counts them", e.r32(HITS_USED) == len(hits))

rnd = random.Random(7)
for trial in range(6):
    cuts = sorted(rnd.sample(range(1, 3840), 25))
    got = run(list(zip([0] + cuts, cuts + [3840])))
    check(f"the pass cut into 26 windows (trial {trial}): the same notes and hits as one window", got == (notes, hits))
n2, _ = run([(0, 3840), (0, 3840)])
check("a window played twice plays twice: no state of its own", len(n2) == 2 * len(notes), (len(n2), len(notes)))
check("a window past the pass's end plays nothing", run([(3840, 7680)])[0] == [])
check("an empty or backward window plays nothing", run([(100, 100), (500, 400)])[0] == [])

# ---- gate (Duty) and ratchets, step by step ----
for duty in (1.0, 0.5):
    pattern(duty=duty)
    expd = expected(K, 8, 16, 0, 1, 1, 0, duty)
    bad = []
    reset()
    for st in range(16):
        lo, hi = grid(st, 1, 1), grid(st + 1, 1, 1)
        before = len(played)
        tick(lo, hi)
        for (v, vel, t) in played[before:]:
            off = [struct.unpack("<BxHIq", bytes(e.uc.mem_read(SEQ + 0x70 + 16 * i, 16))) for i in range(e.r32(SEQ + 0x270))]
            mine = [x for x in off if x[2] == v]
            want = [x for x in expd if x[0] == t and x[1] == v][0]
            gate = want[3] // want[4] if want[4] > 1 else want[3]
            if not mine or mine[-1][3] != t + max(1, gate):
                bad.append((st, v, mine[-1][3] - t if mine else None, max(1, gate)))
    check(f"Duty {duty}: each note's off is booked at on + gate x unit x Duty (ratchets: / count)", not bad, bad[:3])
pattern()
ratio(7, 4)
pattern(steps=14)
expr = expected(K, 7, 14, 0, 7, 4, 0)
bad = []
reset()
for st in range(14):
    lo, hi = grid(st, 7, 4), grid(st + 1, 7, 4)
    before = len(played)
    tick(lo, hi)
    for (v, vel, t) in played[before:]:
        off = [struct.unpack("<BxHIq", bytes(e.uc.mem_read(SEQ + 0x70 + 16 * i, 16))) for i in range(e.r32(SEQ + 0x270))]
        mine = [x for x in off if x[2] == v]
        want = [x for x in expr if x[0] == t and x[1] == v][0]
        gate = want[3] // want[4] if want[4] > 1 else want[3]
        if not mine or mine[-1][3] != t + max(1, gate):
            bad.append((st, v, mine[-1][3] - t if mine else None, max(1, gate)))
check("Ratio 7:4: a gate of g steps is g steps of the ratio grid, not g x 240", not bad, bad[:3])
ratio(1, 1)
pattern()

# ---- who plays: the pattern slot, the bank, LIVE ----
put(0, 1, 2, knobs(used=1))
check("used = 1 (data, not live): silent", run(pass_of(16, 1, 1))[0] == [])
put(0, 1, 2, K)
pattern(slot=2)
check("pattern C playing, no knobs there: silent", run(pass_of(16, 1, 1))[0] == [])
put(2, 1, 2, knobs(notes=(50, 52, 54)))
n6, _ = run(pass_of(16, 1, 1))
check("pattern C's own knobs: its notes, pitches 50 / 52 / 54 only", len(n6) > 0 and {v for (_t, v, _x) in n6} <= {50, 52, 54}, n6[:3])
pattern(slot=3, code=0x404)
check("a cell code of row 4 is no cell: silent", run(pass_of(16, 1, 1))[0] == [])
put(3, 3, 4, knobs(notes=(60, 62, 64)))
pattern(slot=3, code=0x304)
n7, _ = run(pass_of(16, 1, 1))
check("pattern D of cell (3, 4) is entry 79, the last one: its pitches 60 / 62 / 64", len(n7) > 0 and {v for (_t, v, _x) in n7} <= {60, 62, 64}, n7[:3])
pattern(code=0x20102)
check("cell code type 2 (the Automation bank): silent", run(pass_of(16, 1, 1))[0] == [])
for mode in (0, 1):
    pattern(step_mode=mode)
    nm, hm = run(pass_of(16, 1, 1))
    check(f"Step Mode {'on' if mode else 'off'} (seq + 0x5e = {mode}): the same notes (GEN 1e was silent with it on)",
          nm == [(t, p, v) for (t, p, v, _g, _r) in exp0] and len(nm) > 0, (len(nm), len(exp0)))
    ratio(7, 4)
    pattern(step_mode=mode, steps=14)
    nr, _ = run(pass_of(14, 7, 4))
    check(f"... and at 7:4 (Step Mode {mode})", nr == [(t, p, v) for (t, p, v, _g, _r) in expected(K, 7, 14, 0, 7, 4, 0)] and len(nr) > 0)
    ratio(1, 1)
pattern()

# ---- Replace, the thunk, the early-out ----
e.call("gen_replace", STATE, BLOCK, SEQ)
check("gen_replace: a live GEN = 1", e.uc.reg_read(UC_ARM_REG_R0) == 1)
e.call(e.sym["seqmod_arp_on"], SEQ)
check("seqmod_arp_on: 1 (the sequence's own note is not sounded)", e.uc.reg_read(UC_ARM_REG_R0) == 1)
put(0, 1, 2, knobs(used=1))
e.call("gen_replace", STATE, BLOCK, SEQ)
check("gen_replace: GEN not live = 0", e.uc.reg_read(UC_ARM_REG_R0) == 0)
e.call(e.sym["seqmod_arp_on"], SEQ)
check("seqmod_arp_on: 0 when GEN is not live and the arp is off", e.uc.reg_read(UC_ARM_REG_R0) == 0)
put(0, 1, 2, K)

# GD 1a (drum + live GEN merge): a sequence switched to DRUM is silent for GEN
e.w32(SEQ + 0x18, 0x10102)                                       # a stock sequence is cell type 1 (drum_is); the others here use 0
e.call(e.sym["seqmod_msg"], SEQ, 0x17A, 1, 0)                    # P_DRUM on (as the engine gets it)
e.call("gen_replace", STATE, BLOCK, SEQ)
check("Drum sequence: gen_replace = 0 (its own pads sound, GEN does not take them)", e.uc.reg_read(UC_ARM_REG_R0) == 0)
reset()
tick(0, 3840)
check("Drum sequence: gen_tick plays nothing", played == [], played[:3])
e.call(e.sym["seqmod_msg"], SEQ, 0x17A, 0, 0)                    # back to PADS
e.call("gen_replace", STATE, BLOCK, SEQ)
check("... back on PADS: gen_replace = 1 again", e.uc.reg_read(UC_ARM_REG_R0) == 1)
e.w32(SEQ + 0x18, 0x102)
reset()


def thunk(stop):
    e.uc.reg_write(UC_ARM_REG_SP, STACK - 0x100)
    e.uc.mem_write(STACK - 0x100, bytes(0x80))
    e.uc.reg_write(UC_ARM_REG_R0, STACK - 0x100 + 0x28)               # stock's r0: where the note-on time goes (the stub writes it)
    e.uc.reg_write(UC_ARM_REG_R5, SEQ)
    e.uc.reg_write(UC_ARM_REG_R9, 0x24)
    e.uc.reg_write(UC_ARM_REG_LR, 0x0805D40F)
    e.uc.emu_start(e.sym["seqmod_ratchet_on_thunk"] | 1, stop, count=2_000_000)
    return e.uc.reg_read(UC_ARM_REG_PC)


check("the thunk after a live GEN's skipped note goes on at 0x0805d45a, past the player's note-off booking",
      thunk(0x0805D45A) == 0x0805D45A)
put(0, 1, 2, knobs(used=1))
check("... and for a plain note back at 0x0805d40e: stock books its off", thunk(0x0805D40E) == 0x0805D40E)
put(0, 1, 2, K)

e.call(e.sym["gen_live_scan"], ARP, BLOCK)
check("gen_live_scan: a live GEN sets arp.gen_live", e.r8(ARP + O["gen_live"]) == 1)
for slot, row, col in ((0, 1, 2), (2, 1, 2), (3, 3, 4)):
    put(slot, row, col, knobs(used=1))                          # none of the cells live now
e.call(e.sym["gen_live_scan"], ARP, BLOCK)
check("... and none live clears it", e.r8(ARP + O["gen_live"]) == 0)
put(3, 3, 4, K)
e.call(e.sym["gen_live_scan"], ARP, BLOCK)
check("... pattern D of the last cell (the last of the 80 entries) is scanned too", e.r8(ARP + O["gen_live"]) == 1)
put(3, 3, 4, knobs(used=1))
put(0, 1, 2, K)

# seqmod_ratchet_tick: the window it hands over is [clock + a3, clock + a3 + a4) in straight ticks
pattern(base=0)
reset()
e.uc.mem_write(CLOCK, struct.pack("<q", 100))
e.call("arp_state", BLOCK)                                       # the arp block's magic, as the hook finds it
e.uc.mem_write(ARP + O["gen_live"], bytes([1]))
e.w32(STACK, 0x55)
e.call(e.sym["seqmod_ratchet_tick"], SEQ, CLOCK, 20, 3840, count=60_000_000)
got = sorted((t, v, vel) for (v, vel, t) in played)
want = [(t, p, v) for (t, p, v, _g, _r) in exp0 if 120 <= t < 120 + 3840]
check("seqmod_ratchet_tick: a window of 3840 from clock 100 + 20 gives the notes of the steps inside it", got == want, (got[:3], want[:3]))
reset()
e.uc.mem_write(ARP + O["gen_live"], bytes([0]))
e.call(e.sym["seqmod_ratchet_tick"], SEQ, CLOCK, 20, 3840, count=60_000_000)
check("arp.gen_live = 0 and nothing else to do: the early-out, nothing plays", played == [])

# ---- bar from the transport ----
KD = knobs(dyn=100)
put(0, 1, 2, KD)
exp_b0 = expected(KD, 8, 16, 0, 1, 1, 0)
exp_b5 = expected(KD, 8, 16, 5, 1, 1, 5 * 3840)
check("Dyn 100: bar 5 is not bar 0 (else the test below shows nothing)",
      [(p, v) for (_t, p, v, _g, _r) in exp_b0] != [(p, v) for (_t, p, v, _g, _r) in exp_b5])
for base, bar in ((5 * 3840, 5), (5 * 3840 + 700, 5), (3840, 1), (0, 0)):
    pattern(base=base)
    got, _ = run(pass_of(16, 1, 1, base))
    want = [(t, p, v) for (t, p, v, _g, _r) in expected(KD, 8, 16, bar, 1, 1, base)]
    check(f"a pass that starts at tick {base}: bar {bar} (rounded to the nearest pass)", got == want, (got[:2], want[:2]))
put(0, 1, 2, K)
pattern()

# ---- the ratio grid ----
for n_, d_, len_ in ((7, 4, 14), (3, 2, 15)):
    ratio(n_, d_)
    pattern(steps=len_)
    got, hh = run(pass_of(len_, n_, d_))
    want = [(t, p, v) for (t, p, v, _g, _r) in expected(K, n_, len_, 0, n_, d_, 0)]
    check(f"Ratio {n_}:{d_}, {len_} steps: notes on round(k x {UNIT} x {d_}/{n_}), gen_eval's with meter {n_}", got == want, (got[:3], want[:3]))
    ws = [(0, 100)] + [(a, a + 137) for a in range(100, grid(len_, n_, d_), 137)]
    ws[-1] = (ws[-1][0], grid(len_, n_, d_))
    check("... cut every 137 ticks: the same", run(ws) == (got, hh))
ratio(1, 1)
pattern()

# ---- the hit table full: ratchet hits are lost, notes are not ----
KR = knobs(tak=(900, 1000, 0, 1000, 0x54414B31))
put(0, 1, 2, KR)
reset()
for i in range(32):
    e.uc.mem_write(HITS + 24 * i, struct.pack("<IIqiHH", 1, 0, 0, 1, 0, 1))
e.w32(HITS_USED, 32)
before = len(played)
tick(0, 3840)
check("hit table full: the pass still plays its notes", len(played) - before > 0)
check("... and the table is still 32 entries of the old kind", all(e.r32(HITS + 24 * i) == 1 for i in range(32)))
put(0, 1, 2, K)

# ---- PITCH 3: PADS output (gen.h GEN_PSET_PADS): each lane plays its own pad, chan 0x100 | pad ----
PSET_A = BLOCK + ((0x56800 + 0x44110 + 0x1800 + 0x2D4 + 7) & ~7)
PS7 = PSET_A + 7 * 16                                              # cell (1, 2), pattern A = entry 7
pattern()
ratio(1, 1)
K2 = knobs(clap=1000)
put(0, 1, 2, K2)
notes, _ = run(pass_of(16, 1, 1))
check("pads off: every note-on has chan 0x100", len(played_chan) > 0 and set(played_chan) == {0x100}, set(played_chan))
e.uc.mem_write(PS7, bytes([0x20, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 | 3 << 4, 5]))   # PADS; Dum pad 2, Tak pad 4, Clap pad 6
np_, _ = run(pass_of(16, 1, 1))
by = {36: 0x101, 38: 0x103, 39: 0x105}
check("pads on: the same notes at the same ticks as with pads off", np_ == notes, (np_[:3], notes[:3]))
check("... each lane on its pad: Dum 0x101, Tak 0x103, Clap 0x105",
      len(played_chan) == len(played) and all(by[v] == c for (v, _vel, _t), c in zip(played, played_chan)),
      list(zip([p[0] for p in played], played_chan))[:4])
check("... and all three lanes sound", {c for c in played_chan} == {0x101, 0x103, 0x105}, set(played_chan))
check("... ratchet hits keep the lane's pad", all(struct.unpack("<IIqiHH", bytes(e.uc.mem_read(HITS + 24 * i, 24)))[4] in (0x101, 0x103, 0x105)
      for i in range(32) if e.r32(HITS + 24 * i)))
e.uc.mem_write(PS7, bytes([0x21, 60, 30, 50, 0, 0, 0, 50, 0, 0, 0, 0, 7, 0, 0]) + b"")   # pitch on + PADS, pads 1, 1, 1
e.uc.mem_write(PS7 + 13, bytes([0, 0]))
npp, _ = run(pass_of(16, 1, 1))
tak = [v for (v, _vel, _t), c in zip(played, played_chan) if c == 0x100 and v not in (36, 39)]
dum = {v for (v, _vel, _t), c in zip(played, played_chan) if v in (36, 39)}
check("pads + pitch on, all lanes on pad 1: every note-on is chan 0x100", len(played_chan) > 0 and set(played_chan) == {0x100}, set(played_chan))
check("... Dum and Clap stay plain hits (36 and 39 only); Tak is pitched around its note (38)",
      dum <= {36, 39} and len(set(tak)) > 1 and all(20 <= v <= 60 for v in tak), (sorted(dum), sorted(set(tak))))
e.uc.mem_write(PS7, bytes(16))
put(0, 1, 2, K)

# ---- PIT 3d: CHANCE, one chance for the whole GEN (gen_pset.thin = 100 - chance), pitch off here ----
put(0, 1, 2, K2)
pattern()
BARS = [(b * 3840, (b + 1) * 3840) for b in range(8)]


def chance(c, bar):
    e.uc.mem_write(PS7, bytes(15) + bytes([100 - c]))
    pattern(base=bar * 3840)
    return set(run([BARS[bar]])[0])


full = [chance(100, b) for b in range(8)]
check("CHANCE 100: every bar plays, as without it", all(full) and full[0] == set(notes), (len(full[0]), len(notes)))
got = {c: [chance(c, b) for b in range(8)] for c in (75, 50, 25, 0)}
n_all = sum(map(len, full))
share = {c: round(100 * sum(map(len, v)) / n_all) for c, v in got.items()}
check("... 75 / 50 / 25: about that share of the hits is left", all(abs(share[c] - c) <= 15 for c in (75, 50, 25)), share)
check("... 0: silence", share[0] == 0, share)
check("... turning it down only takes hits away, none come or move",
      all(got[25][b] <= got[50][b] <= got[75][b] <= full[b] for b in range(8)))
check("... other hits are left out in other bars", len({frozenset(t - b * 3840 for t, _v, _x in got[50][b]) for b in range(8)}) > 3)
check("... Dum, Tak and Clap all lose some", {v for b in range(8) for _t, v, _x in full[b] - got[50][b]} == {36, 38, 39})
e.uc.mem_write(PS7, bytes(16))
put(0, 1, 2, K)

# ---- PIT 3f: pads 1 .. 16 ----
put(0, 1, 2, K2)
pattern()
e.uc.mem_write(PS7, bytes([0x20] + [0] * 12 + [8 | 15 << 4, 11, 0]))          # Dum pad 9, Tak pad 16, Clap pad 12
run(pass_of(16, 1, 1))
check("pads over 8: Dum 9, Tak 16, Clap 12", {p[0]: c for p, c in zip(played, played_chan)} == {36: 0x108, 38: 0x10F, 39: 0x10B}, set(played_chan))
e.uc.mem_write(PS7, bytes(16))
put(0, 1, 2, K)

# ---- save / load of the live bits is in test_gen_save.py ----
print(f"{fails} failure(s)")
sys.exit(1 if fails else 0)
