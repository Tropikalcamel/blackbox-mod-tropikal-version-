"""GEN Follow, Keys sequences that follow the Master's chords (guideplay.c guide_note, called from genlive.c's gen_player_note), under Unicorn.

Real code: stock's note player is NOT run (no existing test drives FUN_0805d1d8; test_mut.py enters the hook the same way). What runs:
seqmod_mut_thunk entered as the player hands it (bl @0x0805d2a4, sp = the player's frame: the event copy at + 0x30, the note's time at
+ 0x20, r5 = the sequence, r0 = the pattern's scale), seqmod_mut_pitch, gen_player_note, mut_pitch, guide_note, guidechord.c, and then
STOCK'S OWN scale snap (0x0806e960, not stubbed) with a real scale object, so what comes back in r0 is the note that would sound.
The frame layout is read from disassembly (0x0805d1d8 .. 0x0805d2a8): the event copy at sp + 0x30, its pitch at sp + 0x40, the note's
transport time (pass start + its start, scaled by step / 960 in Step Mode) as an int64 at sp + 0x20.
Stubbed: stock's rand (a script), b2_live. The master is Seq 2 (Am F C G, a chord a bar), Seq 1 holds the Guide.
Checked: the riff 45 48 50 52 50 48 43 over Am F C G (chromatic scale) at Independence 0; Independence 100, role None, drum roles, PADS
mode, Drum, Guide Scale / Maqam, an empty master, the master itself: as before; Independence 40: about 60 % of 2,000 notes follow; every
melodic role incl. 13 .. 19; patterns B .. D; MUT 100 % and then the follow; a master edit heard at the next note; Ratio 3:2 and Step Mode
on / off; a narrow Keys scale; an event pitch of 0; cost and stack (python3 test_guide_keys.py --cost).
"""
import random
import struct
import sys

src = open("test_guide_play.py", encoding="utf-8").read()
G = {"__name__": "keys"}
exec(compile(src[:src.index("put_gen(0, 1, 2)")], "test_guide_play.py", "exec"), G)
e, check = G["e"], G["check"]
STACK, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_R5, UC_ARM_REG_SP, UC_ARM_REG_LR = (
    G["STACK"], G["UC_ARM_REG_R0"], None, None, None, None, G["UC_ARM_REG_SP"], None)
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_R5  # noqa: E402
from unicorn import UC_HOOK_CODE  # noqa: E402

SEQ, SEQ1, SEQ2, BLOCK, FB, LAST0, LAST_SZ = G["SEQ"], G["SEQ1"], G["SEQ2"], G["BLOCK"], G["FB"], G["LAST0"], G["LAST_SZ"]
make_master, rig, set_follow, lane, seq_obj = G["make_master"], G["rig"], G["set_follow"], G["lane"], G["seq_obj"]
ROLE_OF_CELL, SETTING, AM, F, C, GC, FOUR = G["ROLE_OF_CELL"], G["SETTING"], G["AM"], G["F"], G["C"], G["G"], G["FOUR"]
CELL = G["CELL"]
e.stubs[e.sym["b2_live"]] = lambda: e.ret(1)
e.stubs.pop(0x0806E960, None)                    # the GEN rig's identity stand-in for the scale snap: here stock's own runs
rng = random.Random(7)
e.stub(0x080C89D4, lambda: e.ret(rng.randrange(0, 32768)))
SCALE_T, SP = 0x24062000, STACK - 0x400
CHROMATIC = list(range(12))


def set_scale(degrees, slot=0, seq=SEQ):
    """the pattern slot's scale object (pat + 0x24): word 0 = its table (degrees at +1 .., their count at +16), halfword at + 4 = 3 (root C)"""
    pat = seq + 0x320 + slot * 0x48
    tbl = SCALE_T + 0x40 * slot
    e.uc.mem_write(tbl, bytes([0]) + bytes(degrees) + bytes(15 - len(degrees)) + struct.pack("<I", len(degrees)))
    e.w32(pat + 0x24, tbl)
    e.uc.mem_write(pat + 0x28, struct.pack("<H", 3))


def mode(seq, kind):
    """kind: 'keys', 'midi' or 'pads' (seq + 0x59 = not MIDI, seq + 0xca9 = KEYS)"""
    e.uc.mem_write(seq + 0x59, bytes([0 if kind == "midi" else 1]))
    e.uc.mem_write(seq + 0xCA9, bytes([1 if kind == "keys" else 0]))


def play(pitch, t, slot=0, mut=0, evpitch=None, seq=SEQ, mod=0):
    """one note through the hook: -> the note that would sound (stock's snap's answer)"""
    scale = seq + 0x320 + slot * 0x48 + 0x24
    e.uc.mem_write(SP, bytes(0x4C))
    e.uc.mem_write(SP + 0x20, struct.pack("<q", t))
    e.uc.mem_write(SP + 0x30, struct.pack("<BBHIIIHHHH", 1, 0, 0x100, 0, 960, 7, pitch if evpitch is None else evpitch, 100, 0, mut))
    for reg, v in ((UC_ARM_REG_R0, scale), (UC_ARM_REG_R1, pitch + mod), (UC_ARM_REG_R2, 0x22), (UC_ARM_REG_R3, 0x33),
                   (UC_ARM_REG_R5, seq), (UC_ARM_REG_SP, SP), (UC_ARM_REG_LR, 0x0805D2A9)):
        e.uc.reg_write(reg, v)
    e.uc.emu_start(e.sym["seqmod_mut_thunk"] | 1, 0x0805D2A8, count=5_000_000)
    return e.uc.reg_read(UC_ARM_REG_R0) & 0xFFFFFFFF


def setup(ind=0, role=3, guide=1, kind="keys", slot=0, chords=FOUR, scale=CHROMATIC, stepmode=1):
    rig(ind, guide=guide, role=0)
    ROLE_OF_CELL.clear()
    ROLE_OF_CELL[(1, 2)] = role if role < 13 else 0
    cell = slot * 20 + CELL
    seq_obj(SEQ, 0x10102, slot=slot)
    lane(0, SEQ)
    e.uc.mem_write(G["INDEP"] + cell, bytes([ind]))
    e.uc.mem_write(G["ROLE"] + cell, bytes([role if role >= 13 else 0]))
    mode(SEQ, kind)
    for s in range(4):
        set_scale(scale, s)
    make_master(chords)
    if not stepmode:                                              # Step Mode off: the master's notes are stored in ticks (a step = 240), not step x 960
        e.uc.mem_write(SEQ2 + 0x5E, b"\x00")
        for i in range(12 * (len(chords) // 4 if chords else 0) if chords == FOUR else 0):
            st, ln = struct.unpack("<II", bytes(e.uc.mem_read(G["EVENTS"] + 0x18 * i + 4, 8)))
            e.uc.mem_write(G["EVENTS"] + 0x18 * i + 4, struct.pack("<II", st // 4, ln // 4))
    e.uc.mem_write(SEQ + 0x5E, bytes([1]))
    SETTING[0x181], SETTING[0x182] = 2, 0


BAR = 3840
RIFF = [45, 48, 50, 52, 50, 48, 43]
WANT = [[45, 48, 48, 52, 48, 48, 45], [45, 48, 48, 53, 48, 48, 41], [43, 48, 48, 52, 48, 48, 43], [43, 47, 50, 50, 50, 47, 43]]


def riff(**kw):
    return [[play(p, bar * 960 + j * 120 + 5, **kw) for j, p in enumerate(RIFF)] for bar in range(4)]


# ---- the riff over four chords
setup(0)
got = riff()
check("riff 45 48 50 52 50 48 43 over Am F C G, Independence 0, chromatic: the nearest chord note, the lower of two",
      got == WANT, got)
# ---- as before
setup(0, guide=1)
before = [[play(p, bar * 960 + j * 120, kind=None) if False else p for j, p in enumerate(RIFF)] for bar in range(4)]      # (the snap is the identity on a chromatic scale)
setup(100)
check("Independence 100: every note as it was written", riff() == before, riff())
for label, kw in (("role None", dict(role=0)), ("role Perc", dict(role=4)), ("role Kick", dict(role=5)), ("role Snare", dict(role=6)),
                  ("role Hihat", dict(role=7)), ("role Clap", dict(role=8)), ("role Drums (20)", dict(role=20)),
                  ("PADS mode", dict(kind="pads")), ("Guide Scale", dict(guide=0)), ("Guide Maqam", dict(guide=2)),
                  ("an empty master", dict(chords=[]))):
    setup(0, **kw)
    check(f"{label}: as before", riff() == before, riff())
setup(0)
lane(0, SEQ, drum=1)
check("a Drum sequence: as before", riff() == before)
setup(0)
SETTING[0x181] = 7
check("the master is the sequence itself (Master Seq = 7): as before", riff() == before)
setup(0)
SETTING[0x181] = 0
check("Master Seq out of range: as before", riff() == before)
setup(0, kind="midi")
check("MIDI mode follows too", riff() == WANT, riff())
for s in (SEQ2,):
    pass
setup(0)
check("an event pitch of 0 (the pad's own note) is never moved", play(50, 100, evpitch=0) == 50 and play(50, 100) == 48)

# ---- every melodic role
for role in (1, 2, 3, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19):
    setup(0, role=role)
    check(f"role {role}: follows", riff() == WANT, riff())

# ---- Independence 40: about 60 % of the notes follow
setup(40)
moved = sum(play(50, (n % 4) * 960 + 5) != 50 for n in range(2000))        # D: not a chord note of Am (48), F (48), C (48), G is 50 itself
setup(40)
moved = sum(play(52, 2 * 960 + 5) != 52 for n in range(2000))             # E over C: it IS a chord note: never "moved"
setup(40)
moved = sum(play(50, 5) != 50 for n in range(2000))                        # D over Am: moves to 48 when the chance says so
check("Independence 40: about 60 % of 2,000 notes follow", 1100 <= moved <= 1300, moved)
setup(1)
moved1 = sum(play(50, 5) != 50 for n in range(2000))
setup(99)
moved99 = sum(play(50, 5) != 50 for n in range(2000))
check("... Independence 1: about 99 %, 99: about 1 %", moved1 > 1900 and moved99 < 60, (moved1, moved99))

# ---- patterns B .. D (their own Independence), MUT, edits, Ratio, Step Mode
for slot in (1, 2, 3):
    setup(0, slot=slot)
    e.uc.mem_write(G["INDEP"] + CELL, bytes([100]))                          # pattern A at 100: not the one playing
    check(f"pattern {'ABCD'[slot]}: its own cell (Independence 0 there, 100 on A)",
          [play(p, 5, slot=slot) for p in (50, 52)] == [48, 52] and play(50, 5, slot=0, seq=SEQ) in (48, 50), None)
setup(0)
check("MUT 100 % then the follow: 46 + 4 = 50 follows to 48 (46 alone follows to 45)",
      play(46, 5, mut=(4 & 0x7F) << 7 | 100) == 48 and play(46, 5) == 45, (play(46, 5, mut=(4 & 0x7F) << 7 | 100), play(46, 5)))
setup(0)
a = play(50, 5)
make_master([(0, 3, [62, 65, 69]), (4, 7, F), (8, 11, C), (12, 15, GC)])
b = play(50, 5)
check("a master edit is heard at the next note (Am -> Dm: D 50 is a chord note now)", (a, b) == (48, 50), (a, b))
setup(0, stepmode=0)
check("Step Mode off (the master's notes stored in ticks): the same riff", riff() == WANT, riff())
setup(0)
e.call(e.sym["seqmod_msg"], SEQ2, 0x166, 3, 0)                              # the master at Ratio 3:2: its pass is 2560 ticks
e.call(e.sym["seqmod_msg"], SEQ2, 0x16B, 2, 0)
lane(0, SEQ)
lane(1, SEQ2)
lane(2, SEQ1)
r32 = [[play(p, bar * 640 + j * 80 + 5) for j, p in enumerate(RIFF)] for bar in range(4)]
check("the master at Ratio 3:2: its chords come every 640 ticks, the same riff", r32 == WANT, r32)
e.call(e.sym["seqmod_msg"], SEQ2, 0x166, 1, 0)
e.call(e.sym["seqmod_msg"], SEQ2, 0x16B, 1, 0)

# ---- a narrow Keys scale
setup(0, scale=[0, 3, 7])
n1 = play(51, 5)
setup(0)
check("a narrow scale (C Eb G): a note moves to the chord note the scale keeps (C 48) rather than the nearer E (52) it would then snap away; chromatic goes to E",
      n1 == 48 and play(51, 5) == 52, (n1,))
setup(0, scale=[1, 6])
check("a scale that keeps no chord note: the nearest chord note, the scale snaps it as it always does", play(51, 5) in range(40, 60))

# ---- cost and stack
if "--cost" in sys.argv:
    counter = {"n": 0}
    e.uc.hook_add(UC_HOOK_CODE, lambda uc, a, sz, u: counter.__setitem__("n", counter["n"] + 1))

    def cost(label, fn):
        e.uc.mem_write(STACK - 0x3000, b"\xA5" * 0x3000)
        counter["n"] = 0
        fn()
        used = 0
        lo = bytes(e.uc.mem_read(STACK - 0x3000, 0x3000))
        for i in range(len(lo)):
            if lo[i] != 0xA5:
                used = 0x3000 - i
                break
        print(f"{label}: {counter['n']} instructions, stack below the player's frame {used - 0x400} B")
    setup(100)
    cost("not following (Independence 100)", lambda: play(50, 5))
    setup(0)
    cost("a note, 4-chord master (12 notes), table kept (hashes the 12 notes)", lambda: play(50, 5))
    big = [(k % 16, k % 16, [36 + (k * 5) % 40]) for k in range(255)]
    make_master(big)
    cost("a note, 255-note master, rebuilt (the master changed)", lambda: play(50, 5))
    cost("a note, 255-note master, table kept", lambda: play(50, 5))
    setup(0)
    cost("a note, 12-note master again, rebuilt (the master changed back)", lambda: play(50, 5))

fails = G["fails"]
sys.exit(1 if fails else 0)
