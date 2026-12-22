"""GEN live playback through the REAL entry path (GEN 1f), under Unicorn.

test_gen_live.py feeds gen_tick its windows. This one runs stock's own sequence caller FUN_0805d8c4 and the stock note
player FUN_0805d1d8 (entered through the patched b.w to seqmod_ratchet_tick_thunk), block after block, on a fake
sequence object laid out as stock's: an empty roll, Step Mode on (seq + 0x5e = 1, stock's default), playing flags set,
the knobs of its cell in the GEN table with LIVE set, the duck block's per-block call (seqmod_arp_live) first. It
proves the chain the unit runs: gen_live_scan -> arp.gen_live -> the early-out is passed -> the window -> gen_tick ->
ratchet_play -> stock's note-on, and that the notes are the engine's.
Stubbed (recorded): the stock note-on 0x0805cef4, the note-off 0x0805d070, t2off / off2t / s2t (a tick is a sample),
the step length 0x0805cac0 (240), the voice map 0x0806e960. Real: the caller, the player, the event list reader.
NOT run: the caller's step-boundary handling (the next boundary is set far away: one segment a block), transport.
"""
import struct
import sys

import arpoffs
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP, UC_ARM_REG_LR

from emu import RET, STACK, Emu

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
GEN_A = BLOCK + 0x56800 + 0x3E110 + 0x1000 - 0x2D4
e.uc.mem_write(STATE, bytes(0x1000))
e.uc.mem_write(ARP, bytes(0x2000))
e.uc.mem_write(BLOCK + 0x56800 + 0x37800, bytes(0x1000))
SEQ, CLOCK, OBJ, ENGINE, BUFS, XOUT, PARAMS = 0x24066000, 0x24073000, 0x24074000, 0x24075000, 0x24076000, 0x24077000, 0x24078000
UNIT, FRAMES = 240, 512
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


played, last = [], {"t": 0}


def on_note():
    played.append((e.arg(1), e.arg(2), last["t"]))


def on_t2off():
    last["t"] = struct.unpack("<q", bytes(e.uc.mem_read(e.arg(1), 8)))[0]
    e.ret(0)


def on_s2t():
    v = e.arg(2) | e.arg(3) << 32
    e.uc.mem_write(e.arg(0), struct.pack("<q", v - (1 << 64) if v >> 63 else v))
    e.ret()


e.stub(0x0805CAC0, lambda: e.uc.mem_write(e.arg(0), struct.pack("<q", UNIT)))
e.stub(0x0806E960, lambda: e.ret(e.arg(1)))
e.stub(0x0805CEF4, on_note)
e.stub(0x0805D070, lambda: None)
e.stub(0x08069C64, on_t2off)
e.stub(0x08069C44, lambda: e.uc.mem_write(e.arg(0), struct.pack("<q", last["t"])))
e.stub(0x08069C94, on_s2t)
e.stub(0x0806FBD8, lambda: None)                                # the modulation read (s0 stays what the caller set)


def knobs_bytes(used, dum=(500, 0, 0, 0, 0x44554D31), tak=(300, 200, 0, 500, 0x54414B31), notes=(36, 38, 39)):
    return (struct.pack("<HHhHI", *dum) + struct.pack("<HHhHI", *tak) + struct.pack("<HH", 0, 0)
            + bytes([0, 0, used, 0, 0, *notes]))


def put(used, idx=1 * 5 + 2):
    e.call("gen_entry", BLOCK, 0)
    e.call("gen_entry", BLOCK, 20)
    e.uc.mem_write(GEN_A + 4 + 36 * idx, knobs_bytes(used))


def sequence(step_mode=1, steps=16):
    e.uc.mem_write(SEQ, bytes(0xD00))
    p = SEQ + 0x320
    e.w32(SEQ + 0x18, 0x102)                                   # the engine's cell code: row 1, col 2
    e.w32(SEQ + 0xC20, p)                                      # the playing pattern: slot A
    e.uc.mem_write(SEQ + 0x5E, bytes([step_mode]))
    e.uc.mem_write(SEQ + 0x58, bytes([1]))                     # the flags the caller tests before it calls the player
    e.uc.mem_write(SEQ + 0x30, bytes([1]))
    e.w32(p + 4, steps)
    e.uc.mem_write(p + 8, struct.pack("<f", 1.0))
    e.uc.mem_write(p + 0x38, struct.pack("<q", 0))             # the pass starts at tick 0
    e.uc.mem_write(SEQ + 0x28, struct.pack("<q", 0x7FF00000))  # the next step boundary: far away (its low word is what the caller subtracts)
    e.uc.mem_write(SEQ + 0x20, struct.pack("<i", 0))           # the step counter


def block(t0):
    """one audio block as the engine does it: the duck block's call, then stock's sequence caller on the sequence"""
    e.uc.mem_write(CLOCK, struct.pack("<q", t0))
    e.uc.mem_write(BUFS + 0x2C, struct.pack("<I", 0))          # bufs[0xb]: frames 0 (no live-keys work)
    e.call(e.sym["seqmod_arp_live"], ENGINE, BUFS)
    e.uc.mem_write(OBJ, struct.pack("<II", 0, FRAMES))         # FUN_0804d8e8's answer: [obj + 4] frames
    e.w32(STACK, 0x55)                                         # unused slots the caller reads from its own frame
    e.uc.reg_write(UC_ARM_REG_SP, STACK)
    e.call(0x0805D8C4, SEQ, CLOCK, 0x55, OBJ, count=80_000_000)


def run_blocks(n):
    played.clear()
    for i in range(n):
        block(i * FRAMES)
    return sorted(played, key=lambda x: (x[2], x[0]))


def xor32(s):
    s &= 0xFFFFFFFF
    s ^= (s << 13) & 0xFFFFFFFF
    s ^= s >> 17
    s ^= (s << 5) & 0xFFFFFFFF
    return s


def expected(k_dum, k_tak, notes, length, bar):
    e.uc.mem_write(PARAMS, struct.pack("<HHhHI", *k_dum) + struct.pack("<HHhHI", *k_tak) + struct.pack("<HH", 0, 0)
                   + bytes([0, 0, 8, 0, length, 0, 0, 0]))
    e.call("gen_eval", PARAMS, bar, XOUT)
    o = bytes(e.uc.mem_read(XOUT, 0x402))
    out = []
    for st in range(length):
        for lane in range(3):
            if lane == 2:
                if not o[0x300 + st]:
                    continue
                vel, prob, seed = 100, o[0x340 + st], k_dum[4]
            else:
                b = lane * 0x180
                w, hits, orn, g, pr = (o[b + i * 64 + st] for i in range(5))
                seed = (k_dum if lane == 0 else k_tak)[4]
                if hits:
                    vel, prob = 70 + w * 57 // 255, pr
                elif orn:
                    vel, prob = orn, pr
                else:
                    continue
            if prob < 100:
                h = xor32(seed ^ ((bar * 0x9E3779B9) & 0xFFFFFFFF) ^ (((st + 1) * 0x85EBCA6B) & 0xFFFFFFFF)
                          ^ ((lane * 0xC2B2AE35) & 0xFFFFFFFF))
                if h % 100 >= prob:
                    continue
            out.append((notes[lane], max(1, min(127, vel)), st * UNIT))
    return sorted(out, key=lambda x: (x[2], x[0]))


DUM, TAK = (500, 0, 0, 0, 0x44554D31), (300, 200, 0, 500, 0x54414B31)
want = expected(DUM, TAK, (36, 38, 39), 16, 0)
check("the engine gives hits for this knob set (the test is not empty)", len(want) >= 4, len(want))

# a freshly loaded sequence: knobs in the table with LIVE (as gen_load makes them), Step Mode on, an empty roll
sequence(step_mode=1)
put(used=1 | 4)
got = run_blocks(8)                                              # 8 x 512 = 4096 samples: one 16-step pass (3840) and a little more
got = [x for x in got if x[2] < 3840]
check("LIVE on, Step Mode on, through the stock caller and player: GEN's notes play, the engine's own (pitch, velocity, tick)",
      got == want and len(got) > 0, (got[:4], want[:4]))

sequence(step_mode=0)
put(used=1 | 4)
got0 = [x for x in run_blocks(8) if x[2] < 3840]
check("... and with Step Mode off", got0 == want, (got0[:3], want[:3]))

# not on GEN: a sequence that never opened GEN, an old project's GEN (used = 1, no live), a cell of another bank
sequence(step_mode=1)
put(used=0)
check("a sequence with no GEN (entry unused): nothing from GEN, the roll plays as before", run_blocks(8) == [])
put(used=1)
check("a GEN that is not live (used = 1, as an old project loads it): nothing", run_blocks(8) == [])
put(used=1 | 4)
e.uc.mem_write(SEQ + 0x18, struct.pack("<I", 0x20102))
check("the Automation bank's cell: nothing", run_blocks(8) == [])
e.uc.mem_write(SEQ + 0x18, struct.pack("<I", 0x102))

# the roll's own notes: replace and the booking skip are the note-on / ratchet hooks (test_gen_live.py); here, BACK
put(used=1 | 4)
check("LIVE on again: plays", len(run_blocks(8)) > 0)
put(used=1)
check("LIVE ended (BACK to the roll clears the bit): the sequence is silent from GEN, the roll's notes are the player's own",
      run_blocks(8) == [])

# the roll's own note (pitch 60 at tick 0): LIVE on = stock's note-on is skipped and no note-off is booked; off = it plays
POOL, HANDLES, POOLOBJ = 0x24079000, 0x2407A000, 0x2407B000


def roll_note():
    sequence(step_mode=1)
    p = SEQ + 0x320
    e.uc.mem_write(SEQ + 0x43, bytes([1]))                      # the player books note-offs (its flag at +0x43)
    e.uc.mem_write(POOL, struct.pack("<BBHIIIHHHH", 1, 0, 0x100, 0, 4000, 5, 60, 100, 0, 0))
    e.uc.mem_write(HANDLES, struct.pack("<H", 0))
    e.uc.mem_write(POOLOBJ, struct.pack("<IIHH", POOL, 1, 1, 64))
    e.uc.mem_write(p + 0xC, struct.pack("<IIIII", HANDLES, 1, 0, 0, POOLOBJ))


def off_voices():
    """every voice the sequence's note-off table has held this run (its raw entries: an expired one is only marked free)"""
    return [v for i in range(32) for v in [struct.unpack("<BxHIq", bytes(e.uc.mem_read(SEQ + 0x70 + 16 * i, 16)))[2]] if v]


GEN_PITCH = {36, 38, 39}


def ROLL(got):
    return any(x[0] not in GEN_PITCH for x in got)


def ROLL_OFF():
    return any(v not in GEN_PITCH for v in off_voices())


roll_note()
put(used=1)
got = run_blocks(2)
check("GEN not live: the roll's own note (pitch 60, the player maps it) plays through the real player, and its note-off is booked",
      ROLL(got) and ROLL_OFF(), (got[:3], off_voices()))
roll_note()
put(used=1 | 4)
got = run_blocks(2)
check("GEN live: the roll's note is skipped (Replace), no note-off is booked for it, GEN's notes play",
      not ROLL(got) and not ROLL_OFF() and len(got) > 0, (got[:4], off_voices()))

print(f"{fails} failure(s)")
sys.exit(1 if fails else 0)
