"""PIT 3b: a GEN's own Allami tuning per pad, whatever scale Keys has (tune2.c marks, genlive.c gen_tune_note).

Real code runs for: gen_pitch_cents (GEN's exact pitch), Allami's table in bank 2, tune_pad_mark, tune2_ratio, gen_tune_note, gen_tick, ratchet_tick,
stock's player hook (seqmod_mut_thunk), tune_ratio_b and the glide thunks. Stubbed: stock's note-on, time and ratio functions, the 1 ms ticks (RAM).
NOT run: a voice on the unit; whether the note-on is handled within the mark's 20 ms there.
"""
import math
import struct
import sys

from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_S0

SRC = open("test_gen_live.py", encoding="utf-8").read()
g = {"__name__": "rig"}
exec(compile(SRC[:SRC.index('check("gen_tick / gen_replace / gen_live_scan are in bank 2"')], "rig", "exec"), g)
e, BLOCK, SEQ, STATE = g["e"], g["BLOCK"], g["SEQ"], g["STATE"]
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


def s32(v):
    return v - (1 << 32) if v & 0x80000000 else v


def f32(v):
    return struct.unpack("<I", struct.pack("<f", v))[0]


TICKS, TUNE = 0x2401F1A4, BLOCK + 0x56800 + 0x48110
hdr = open("src/tune.h", encoding="utf-8").read()
# struct tune's layout (asserted below by what the code itself writes)
O_CENTS, O_ACTIVE = 4 + 212, 4 + 212 + 24 + 144 + 12
MAGIC = 0x314E5554
stock = lambda: e.uc.reg_write(UC_ARM_REG_S0, f32(2.0 ** (s32(e.arg(0)) / 12.0)))
e.stub(0x0805F6B8, stock)
e.stub(e.sym["b2_live"], lambda: e.ret(1))
e.stub(e.sym["master_block"], lambda: e.ret(BLOCK))

e.uc.mem_write(TUNE, bytes(0x400))
e.w32(TUNE, MAGIC)
e.uc.mem_write(TUNE + O_ACTIVE + 7, bytes([0]))
WANT = O_ACTIVE + 7                                   # want_mode; then want_scale, want_root, req_scl, index_state
e.uc.mem_write(TUNE + O_ACTIVE + 4, b"\xff\xff")        # scale_id, root_key: nothing loaded


def keys(scale, root):
    """Keys on this scale and root, Tuning = Allami, as the GUI and disk tasks leave it"""
    e.uc.mem_write(TUNE + O_ACTIVE + 2, b"\1")            # tuning_on
    e.uc.mem_write(TUNE + WANT, bytes([1, scale, root]))
    e.call("tune_disk_poll", BLOCK)


ENG = 0x24077000


def engine(pad):
    e.w32(ENG + pad * 0x40 + 0x18, 1 << 16 | (pad >> 2) << 8 | (pad & 3))
    return ENG + pad * 0x40


def ratio(note, pad=None):
    """the note's pitch in cents above C (note 60 = 6000), as tune2_ratio makes it on a pad rooted at 60"""
    e.call("tune2_ratio", BLOCK, (note - 60) & 0xFFFFFFFF, note, engine(pad) if pad is not None else 0)
    return 6000 + 1200 * math.log2(struct.unpack("<f", struct.pack("<I", e.uc.reg_read(UC_ARM_REG_S0)))[0])


def cents(sc, deg, desc, tonic):
    e.call("gen_pitch_cents", sc, deg & 0xFFFFFFFF, desc, tonic & 0xFFFFFFFF)
    return s32(e.uc.reg_read(UC_ARM_REG_R0))


e.w32(TICKS, 1000)
keys(0, 0)
check("Tuning on, Allami's index read (the layout this test pokes is the code's)", e.r8(TUNE + O_ACTIVE + 11) == 1, e.r8(TUNE + O_ACTIVE + 11))

# ---- every scale on every root: a marked pad plays GEN's own intervals, through GEN's own key choice ----
def key_for(sc, root, tonic, want):
    e.w32(g["STACK"], ((want + 50) // 100) & 0xFFFFFFFF)
    e.call("tune_key", sc, root, tonic & 0xFFFFFFFF, want & 0xFFFFFFFF)
    return s32(e.uc.reg_read(UC_ARM_REG_R0))


e.call("tune_key", 0, 0, 0, 0)
off, micro, moved = [], 0, 0
for sc in range(106):
    for root in range(12):
        e.call("gen_home_tonic", sc, root)
        tonic = s32(e.uc.reg_read(UC_ARM_REG_R0))
        e.call("tune_pad_mark", BLOCK, 5, sc, root)
        home, bent = None, False
        for desc in (0, 1):
            for deg in range(7):
                want = cents(sc, deg, desc, tonic)
                key = key_for(sc, root, tonic, want)
                moved += key != (want + 50) // 100
                got = ratio(60 + key, 5) - 6000
                home = got - want if home is None else home       # the tonic: Allami moves some by a few cents
                bent |= abs(got - 100 * key) > 20
                if abs(got - want - home) > 5:
                    off.append((sc, root, desc, deg, want, key, round(got - want - home)))
        micro += bent
# Allami's own table gives some notes another size on some roots, a comma (24 cents) lower: Keys plays them so too.
# (Awsh and Besendidah on G# have notes two keys away from the rounded one: PIT 3b looked one key far and missed them.)
comma = {o[:2] for o in off if abs(o[6]) <= 24}
far = {o[:2] for o in off if abs(o[6]) > 24}
check("GEN's notes on a marked pad: every interval within 5 cents of GEN's own pitch, 106 scales x 12 roots, up and down; "
      "or a comma off, in 44 pairs, as in Allami's own table", not far and len(comma) <= 44, (len(comma), far))
check("... quarter tones are really among them, and rounding alone would have missed some keys", micro > 100 and moved > 200, (micro, moved))

# ---- who gets GEN's tuning: only a marked pad, only for a moment, only with Allami ----
RAST = 23                                             # a scale with quarter tones on C, by what the table does to it below
for RAST in range(1, 106):
    e.call("tune_pad_mark", BLOCK, 5, RAST, 0)
    if abs(ratio(64, 5) - 6350) < 8 and abs(ratio(67, 5) - 6700) < 8:
        break
keys(0, 0)
e.w32(TICKS, 5000)
e.call("tune_pad_mark", BLOCK, 5, RAST, 0)
check("Keys on a plain scale, pad 6 marked by a GEN on a maqam: E sounds a quarter tone low there", abs(ratio(64, 5) - 6350) < 8, ratio(64, 5))
check("... every other pad stays on Keys", all(abs(ratio(64, q) - 6400) < 1 for q in range(16) if q != 5))
check("... and a call without a pad object too", abs(ratio(64) - 6400) < 1)
e.w32(TICKS, 5020)
check("... still at 20 ms", abs(ratio(64, 5) - 6350) < 8)
e.w32(TICKS, 5021)
check("... gone after it: a pad played by hand is on Keys again", abs(ratio(64, 5) - 6400) < 1, ratio(64, 5))
e.w32(TICKS, 0xFFFFFFFA)
e.call("tune_pad_mark", BLOCK, 5, RAST, 0)
e.w32(TICKS, 4)
check("... the tick counter wrapping round does no harm", abs(ratio(64, 5) - 6350) < 8)
e.w32(TICKS, 9000)
keys(RAST, 0)
e.call("tune_pad_mark", BLOCK, 5, 0, 0)
check("the other way round: Keys on the maqam, a GEN on a plain scale plays plain keys on its pad",
      abs(ratio(64, 5) - 6400) < 1 and abs(ratio(64, 6) - 6350) < 8, (ratio(64, 5), ratio(64, 6)))
e.call("tune_pad_mark", BLOCK, 5, RAST, 0)
e.uc.mem_write(TUNE + O_ACTIVE + 2, b"\0")
check("Tuning Off: plain keys everywhere", abs(ratio(64, 5) - 6400) < 1)
keys(0, 0)
e.uc.mem_write(TUNE + WANT, b"\2")
check("Tuning on a .scl file: the mark is not used", abs(ratio(64, 5) - 6400) < 1)
keys(0, 0)

# ---- which notes mark which pad (gen_tune_note), from the live player, the ratchets and stock's player ----
sz = 4 + 212 + 24 + 144 + 12 + 20 + 24 + 128 + 256     # struct tune up to gp_ms (the first check below fails if this moves)
GP_SCALE = TUNE + sz + 64
PS7 = BLOCK + ((0x56800 + 0x44110 + 0x1800 + 0x2D4 + 7) & ~7) + 7 * 16


def marks():
    b = bytes(e.uc.mem_read(GP_SCALE, 32))
    return {i: (b[i] - 1, b[16 + i]) for i in range(16) if b[i]}


def clear():
    e.uc.mem_write(GP_SCALE, bytes(32))


clear()
e.call("tune_pad_mark", BLOCK, 9, 40, 3)
check("the marks sit where this test reads them", marks() == {9: (40, 3)}, marks())


def setup(flags, pads=(1, 3, 5), keys_mode=0, play_pad=11, midi=0, used=5, scale=RAST, root=5):
    k = g["knobs"](used=used, clap=1000)
    g["put"](0, 1, 2, k)
    at = g["GEN_A"] + 4 + 36 * 7
    e.uc.mem_write(at + 31, bytes([scale, root]))      # gen_knobs.scale, .root (0 = A)
    g["pattern"]()
    g["ratio"](1, 1)
    e.uc.mem_write(SEQ + 0x59, bytes([0 if midi else 1]))
    e.uc.mem_write(SEQ + 0xCA9, bytes([keys_mode]))
    e.w32(SEQ + 0xCAC, play_pad)
    e.uc.mem_write(PS7, bytes([flags, 60, 0, 50, 0, 0, 0, 50, 0, 0, 0, 0, 0, pads[0] | pads[1] << 4, pads[2]]))
    clear()


ON, PADS = 1, 0x20
live = lambda: (g["run"](g["pass_of"](16, 1, 1)), marks())[1]
WANTM = (RAST, 2)                                     # root 5 = D (0 = A), 2 from C
setup(ON, keys_mode=1)
check("live, 1 pad, KEYS: the Play Pad is marked with the GEN's scale and root", live() == {11: WANTM}, marks())
setup(ON)
check("live, 1 pad, PADS: pad 1, where stock sends the note", live() == {0: WANTM}, marks())
setup(ON | PADS)
check("live, 3 pads: only the Tak pad", live() == {3: WANTM}, marks())
setup(PADS)
check("live, pitch off: nobody is marked", live() == {}, marks())
setup(ON, midi=1)
check("live, a MIDI sequence: nobody", live() == {}, marks())


def stock_note(chan, pitch=62):
    """stock's player at its scale snap, through the hook: r5 = the sequence, the event's copy at sp + 0x30"""
    from unicorn.arm_const import UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_R1
    sp = 0x24078000
    e.uc.mem_write(sp, bytes(0x50))
    e.uc.mem_write(sp + 0x30, struct.pack("<BBHIIIHHHH", 1, 0, chan, 0, 960, 7, pitch, 100, 0, 0))
    e.uc.reg_write(UC_ARM_REG_SP, sp)
    e.uc.reg_write(UC_ARM_REG_R0, 0)
    e.uc.reg_write(UC_ARM_REG_R1, pitch)
    e.uc.reg_write(UC_ARM_REG_R5, SEQ)
    e.uc.reg_write(UC_ARM_REG_LR, 0x24079001)
    e.uc.emu_start(e.sym["seqmod_mut_thunk"] | 1, 0x24079000, count=200000)
    return e.uc.reg_read(UC_ARM_REG_R0), e.uc.reg_read(UC_ARM_REG_R5), e.uc.reg_read(UC_ARM_REG_SP) - sp


setup(ON | PADS, used=1)
r = stock_note(0x103)
check("a baked note (LIVE off) on the Tak pad marks it through stock's player; pitch, r5 and the stack are untouched",
      marks() == {3: WANTM} and r == (62, SEQ, 0), (marks(), r))
clear()
stock_note(0x101)
check("... a baked Dum note on its own pad marks nothing", marks() == {}, marks())
setup(ON, used=0)
stock_note(0x100)
check("... a sequence without GEN marks nothing", marks() == {}, marks())
setup(ON | PADS)
g["reset"]()
HITS = g["HITS"]
e.uc.mem_write(HITS, struct.pack("<IIqiHH", SEQ, 62, 100, 50, 0x103, 100))
e.w32(g["HITS_USED"], 1)
e.w32(g["STACK"], 0x55)
e.w32(g["STACK"] + 4, 0)
e.uc.mem_write(g["STACK"] + 8, struct.pack("<q", 200))
e.call(e.sym["ratchet_tick"], STATE, SEQ, g["CLOCK"], 0, count=2_000_000)
check("a ratchet's later hit marks its pad again", len(g["played"]) == 1 and marks() == {3: WANTM}, (g["played"], marks()))

# ---- the four ratio calls hand over the pad's engine object (r4) ----
got = []
e.stub(e.sym["tune_ratio"], lambda: (got.append((s32(e.arg(0)), e.arg(1), e.arg(3))), e.ret(0))[0])
e.stub(e.sym["glide_start"], lambda: e.ret(0))
from unicorn.arm_const import UC_ARM_REG_R7
for name, note_reg in (("tune_ratio_b", None), ("glide_retune_thunk", None), ("glide_start_thunk", UC_ARM_REG_R7)):
    e.uc.reg_write(UC_ARM_REG_R4, 0x24077140)
    if note_reg:
        e.uc.reg_write(note_reg, 67)
    e.call(e.sym[name], 7, 0xAAAA, 0xBBBB, 67)
    check(f"{name}: r0 = 7, the engine object from r4, the note 67", got[-1:] == [(7, 0x24077140, 67)], got[-1:])
print(f"{fails} failed" if fails else "all passed")
sys.exit(1 if fails else 0)
