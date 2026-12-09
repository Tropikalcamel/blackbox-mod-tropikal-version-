"""The Cue page's audio (SEQ 0o: src/mix.h, mix2.c, meter.c's mix_tap / mix_phones_*, meter_thunk.S) under Unicorn.

Real firmware runs for: fxout.c's fxret_mix, mix2_out_set, mix2_pages, meter_add (the thunk), mix_tap, meter_peak, mix2_tap, stock's bus add FUN_0804da6c (copy into an
empty bus, add otherwise), mix_phones_l / _r, mix2_phones, insert_on, against the patched image and bank 2.
Stubbed: the Headphone gain FUN_0805fd14 (recorded: what the buffer holds when stock scales it).
Checked: Out 4: both Output lists get Out 4 ("Out4" pads, "Out 4" FX) while Phones Out is Out 4 and lose it after; a Phones Out change clears
the Out 4 mask and any FX return on Out 4; mix2_out_set stores Out1 + the mask bit; the pad page shows Out 4; an Out 4
pad skips its bus and reaches the phones with an FX return set to Out 4; with Phones Out not Out 4, a project's Out 4
pad and return play on Out 1.
Also: Phones Out (Tools > Main, 0x13f) decides: Master and Out 4 leave everything stock, Cue puts the cues in force
at the next block's end; a cued pad's buffer lands in the cue bus and still goes to its own bus; an un-cued one does not; two cued
pads add; the phones hear only the cue bus while a pad is cued (silence when the cued pads are silent), stock's mix
when none is; a mono pad reaches both phones channels; the bus is emptied after the right channel; insert_on gives a
cued pad its own buffer off the Mixer; nothing happens without the mix state or without bank 2; the two phones hooks
and the meter hooks are in the image.
Also (0o.2): the phones hooks sit on the render's Headphone gain (0x08053afa / 0x08053b0a), read from stock's code:
their s0 is engine + 0x28d64, which the engine's Headphone (0xba) case sets; 0o.1's sites (0x0804ceea / 0x0804cef8)
carry the calibration gain instead, so Cue / Out 4 ignored the Headphone volume on the unit.
NOT run: the engine's block on the unit (that the buffers really carry the phones L / R, read from the disassembly and
JOEBOX 1's USB recordings), how it sounds (Roi's ear), the CPU on the unit.
"""
import struct
import sys

from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R4, UC_ARM_REG_S0

from emu import Emu

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+fx2+munchi+master+fault+cave/BLACKBOX.bin"
e = Emu(IMG, "out/cave.elf")
fw = open(IMG, "rb").read()
e.uc.mem_map(0x38800000, 0x1000)
e.uc.mem_map(0x58024000, 0x1000)
e.uc.mem_map(0xC0000000, 0xB0000)
BLOCK = 0xC0000000
MIX = BLOCK + 0x56800 + 0x48f10                        # mix.h MIX_OFFSET: dyn.h's permanent block, after the U Scale editor
CB = MIX + 12                                          # mix_state.cue_bus (after magic, cue, flags, cue_live)
STORE, ARR = 0x24020088 + 0x8C90, 0x24066000          # the global settings store, our entries
MASTER, CUE, OUT4 = 0, 1, 2
N = 128
PAD, BUS, PBUF, PL, PR, BL, BR, HL, HR = (0x24060000, 0x24061000, 0x24062000, 0x24063000, 0x24063400, 0x24064000,
                                          0x24064400, 0x24065000, 0x24065400)
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


e.w32(0x38800F70, BLOCK)
e.w32(0x38800F74, BLOCK ^ 0x5052534D)
e.uc.mem_write(MIX, b"\xa5" * 0x40)                     # garbage, as after a boot

# the mix state as mix2_set_mode leaves it on the first Mixer show (the GUI side is test_solo.py's)
e.uc.mem_write(0x2405FF60, bytes(16))
e.uc.mem_map(0x24100000, 0x10000)
e.stub(0x080B5E44)                                     # stock's set-mode
e.call("solo_set_mode", 0x24100000, 0, count=10_000_000)
check("mix state set up: magic, nothing cued, nothing in force, the cue bus empty", e.r32(MIX) == 0x4D495831
      and e.r16(MIX + 4) == 0 and e.r16(MIX + 8) == 0 and e.r8(CB + 16) == 1, hex(e.r32(MIX)))


def floats(a, n=N):
    return list(struct.unpack(f"<{n}f", bytes(e.uc.mem_read(a, 4 * n))))


def put(a, vals):
    e.uc.mem_write(a, struct.pack(f"<{len(vals)}f", *vals))


def phones_out(v):
    """Tools > Main "Phones Out:" (0x13f), in a settings store of one entry, read by stock's lookup FUN_08093e9c"""
    e.uc.mem_write(ARR, struct.pack("<HHi", 0x13F, 0, v))
    e.w32(STORE + 4, ARR)
    e.uc.mem_write(STORE + 10, struct.pack("<H", 1))


def cue(mask):
    """set the cue mask; one block's end (the phones' right channel) puts it in force, as on the unit"""
    e.uc.mem_write(MIX + 4, struct.pack("<H", mask))
    phones([0.0] * N, [0.0] * N)


def pad(col, row, l, r=None, bank=0):
    """a pad (+0x18 its id) and its post-fader buffer {n0, n, L, R, silent, stereo}"""
    e.w32(PAD + 0x18, col | row << 8 | bank << 16)
    put(PL, l)
    if r is not None:
        put(PR, r)
    e.uc.mem_write(PBUF, struct.pack("<iiIIBB", N, N, PL, PR, 0, r is not None) + bytes(2))


def stock_bus():
    """Out 1's bus, empty"""
    put(BL, [0.0] * N)
    put(BR, [0.0] * N)
    e.uc.mem_write(BUS, struct.pack("<iiIIBB", N, 0, BL, BR, 1, 0) + bytes(2))


adds = []
real_add = None


def tap():
    """meter_add as the engine reaches it: r0 = the bus, r1 = the buffer, r4 = the pad"""
    e.uc.reg_write(UC_ARM_REG_R4, PAD)
    e.call("meter_add", BUS, PBUF, count=10_000_000)


gains = []


def gain_rec():
    buf, n = e.arg(0), e.arg(1)
    gains.append((buf, floats(buf, n), struct.unpack("<f", struct.pack("<I", e.uc.reg_read(UC_ARM_REG_S0) & 0xFFFFFFFF))[0]))


e.stub(0x0805FD14, gain_rec)


def phones(l_in, r_in, g=0.5):
    put(HL, l_in)
    put(HR, r_in)
    gains.clear()
    e.uc.reg_write(UC_ARM_REG_S0, struct.unpack("<I", struct.pack("<f", g))[0])
    e.call("mix_phones_l", HL, N, count=10_000_000)
    e.uc.reg_write(UC_ARM_REG_S0, struct.unpack("<I", struct.pack("<f", g))[0])
    e.call("mix_phones_r", HR, N, count=10_000_000)
    return gains[0][1], gains[1][1], gains[0][2]


phones_out(CUE)
ramp = [i / N for i in range(N)]
neg = [-i / N for i in range(N)]
main_l, main_r = [0.25] * N, [-0.25] * N

# ---- nothing cued: stock ----
stock_bus()
pad(0, 0, ramp)
tap()
check("nothing cued: the pad goes into its bus as stock", floats(BL) == ramp and e.r8(BUS + 16) == 0)
check("nothing cued: the cue bus stays empty", e.r8(CB + 16) == 1)
l, r, g = phones(main_l, main_r)
check("nothing cued: the phones keep stock's mix, the Headphone gain still applied", l == main_l and r == main_r
      and abs(g - 0.5) < 1e-6)

# ---- pad 0 cued ----
cue(0x0001)
stock_bus()
pad(0, 0, ramp, neg)
tap()
check("cued: the pad still goes into its own bus", floats(BL) == ramp and floats(BR) == neg)
check("cued: and into the cue bus (stereo)", e.r8(CB + 16) == 0 and e.r8(CB + 17) == 1
      and floats(CB + 20) == ramp, (e.r8(CB + 16), e.r8(CB + 17)))
pad(1, 0, [1.0] * N, [1.0] * N)                          # pad 1 not cued
tap()
check("an un-cued pad is not in the cue bus", floats(CB + 20) == ramp)
l, r, g = phones(main_l, main_r)
check("phones: only the cue bus, before the Headphone gain", l == ramp and r == neg and abs(g - 0.5) < 1e-6,
      (l[:3], r[:3]))
check("the cue bus is empty after the right channel", e.r8(CB + 16) == 1 and e.r32(CB + 4) == 0)
l, r, g = phones(main_l, main_r)
check("a pad cued but silent this block: the phones are silent, not the main mix", l == [0.0] * N and r == [0.0] * N)

# ---- a cued pad that is also muted stays silent in the phones (Roi 2026-12-09) ----
# Stock's mute zeroes the pad's voices before the bus add, so its buffer reaches the tap marked silent.
# The tap must not add a silent buffer to the cue bus, so a muted+cued pad is silent in the phones.
cue(0x0001)
stock_bus()
pad(0, 0, ramp, neg)
e.uc.mem_write(PBUF + 16, bytes([1]))                    # silent flag set, as stock's mute delivers it
tap()
check("muted+cued: a silent (muted) buffer is not added to the cue bus", e.r8(CB + 16) == 1)
l, r, g = phones(main_l, main_r)
check("muted+cued: the phones are silent, not the main mix", l == [0.0] * N and r == [0.0] * N)

# ---- two cued pads add; a mono pad reaches both sides ----
cue(0x0021)                                              # pads 0 and 5 (row 1, col 1)
stock_bus()
pad(0, 0, ramp)                                          # mono
tap()
pad(1, 1, [0.5] * N, [0.25] * N)
tap()
l, r, g = phones(main_l, main_r)
check("two cued pads add: mono pad on both sides + the stereo pad",
      all(abs(l[i] - (ramp[i] + 0.5)) < 1e-6 and abs(r[i] - (ramp[i] + 0.25)) < 1e-6 for i in range(N)), (l[:3], r[:3]))

# ---- pads that are not ours: another bank, a 5th column ----
cue(0xFFFF)
pad(0, 0, ramp, bank=1)
tap()
pad(4, 0, ramp)
tap()
check("a pad of another bank or column 4 is not cued", e.r8(CB + 16) == 1)
phones(main_l, main_r)

# ---- Phones Out = Master / Out 4: cues change nothing ----
for name, v in (("Master", MASTER),):
    phones_out(v)
    cue(0x0001)
    check(f"Phones Out {name}: a cue is not in force", e.r16(MIX + 8) == 0 and e.r16(MIX + 4) == 1)
    stock_bus()
    pad(0, 0, ramp, neg)
    tap()
    check(f"Phones Out {name}: the pad into its bus only, the cue bus stays empty", floats(BL) == ramp and e.r8(CB + 16) == 1)
    e.w32(PAD + 0x18, 0)
    e.call("insert_on", PAD, count=10_000_000)
    check(f"Phones Out {name}: insert_on gives the cued pad no own buffer", e.uc.reg_read(UC_ARM_REG_R0) == 0)
    l, r, g = phones(main_l, main_r)
    check(f"Phones Out {name}: the phones keep stock's mix", l == main_l and r == main_r and abs(g - 0.5) < 1e-6)

# ---- back to Cue: the next block's end puts the cues in force ----
phones_out(CUE)
check("Phones Out back to Cue: not before the block ends", e.r16(MIX + 8) == 0)
phones(main_l, main_r)
check("Phones Out back to Cue: in force after it", e.r16(MIX + 8) == 1)
stock_bus()
pad(0, 0, ramp, neg)
tap()
l, r, g = phones(main_l, main_r)
check("Phones Out back to Cue: the phones hear the cued pad", l == ramp and r == neg)

# ---- Out 4 ----
REG, NAMES95, NAMES148 = 0x24067000, 0x24068000, 0x24068100
GCELL, FXC = 0x24020088 + 0x3038, 0x24020088 + 0x2FC0         # the project's global cell; the delay / reverb cells
GARR, FXARR = 0x24068200, 0x24068300
u32 = lambda a: e.r32(a) & 0xFFFFFFFF
e.w32(0x2401F4FC, REG)                                         # the registry: 28 bytes an id
e.w32(REG + 0x95 * 28 + 8, NAMES95)
e.w32(REG + 0x95 * 28 + 0xC, 9)
e.w32(REG + 0x148 * 28 + 8, NAMES148)
e.w32(REG + 0x148 * 28 + 0xC, 3)
for i in range(9):
    e.w32(NAMES95 + 4 * i, 0x080CC468)
for i in range(3):
    e.w32(NAMES148 + 4 * i, 0x080CC468)


def store(at, arr, rows):
    e.uc.mem_write(arr, b"".join(struct.pack("<HHi", i, 0, v) for i, v in rows))
    e.w32(at + 4, arr)
    e.uc.mem_write(at + 10, struct.pack("<H", len(rows)))


def get(at, pid):
    arr, n = e.r32(at + 4), e.r16(at + 10)
    for k in range(n):
        if e.r16(arr + 8 * k) == pid:
            return struct.unpack("<i", bytes(e.uc.mem_read(arr + 8 * k + 4, 4)))[0]


store(GCELL, GARR, [(0x84, 120), (0x13E, 0)])
store(FXC, FXARR, [(0x148, 3)])                                # the delay's return: Out 4 (from an earlier session)
store(FXC + 0x18, FXARR + 0x40, [(0x148, 0)])
cue(0)
phones_out(OUT4)
phones(main_l, main_r)
check("Phones Out Out 4: the pad Output list gets Out 4 (10), the FX Output list too (4)",
      e.r32(REG + 0x95 * 28 + 0xC) == 10 and e.r32(REG + 0x148 * 28 + 0xC) == 4
      and e.cstr(u32(u32(REG + 0x95 * 28 + 8) + 36)) == "Out4" and e.cstr(u32(u32(REG + 0x148 * 28 + 8) + 12)) == "Out 4"
      and u32(u32(REG + 0x95 * 28 + 8)) == 0x080CC468)
check("Phones Out Out 4: a change from Cue clears the earlier Out 4 settings (the delay's return back to Out 1)",
      get(FXC, 0x148) == 0 and get(GCELL, 0x13E) == 0)
stock_bus()
pad(0, 0, ramp, neg)
tap()
l, r, g = phones(main_l, main_r)
check("Out 4, no pad on it: the pad plays on its bus, the phones are silent", floats(BL) == ramp and l == [0.0] * N
      and r == [0.0] * N and abs(g - 0.5) < 1e-6)

REF = 0x24068400
e.w32(REF, 0x080EAF38)


def out_set(row, col, value):
    e.uc.mem_write(REF + 4, struct.pack("<H", row << 4 | col))
    e.call("mix2_out_set", REF, value, count=1_000_000)
    return e.uc.reg_read(UC_ARM_REG_R0)


v = out_set(0, 0, 9)
check("pad Output set to Out 4: stock stores Out1, the project mask gets the pad", v == 0 and get(GCELL, 0x13E) == 1, (v, get(GCELL, 0x13E)))
v = out_set(1, 1, 9)
check("a second pad: the mask holds both", v == 0 and get(GCELL, 0x13E) == 0x21)
v = out_set(1, 1, 2)
check("set back to Out3: stock stores it, the pad leaves the mask", v == 2 and get(GCELL, 0x13E) == 1)
v = out_set(4, 0, 9)
check("not a pad (row 4): untouched", v == 9 and get(GCELL, 0x13E) == 1)

LIST = 0x24068500


def rows(ids):
    e.w32(LIST, len(ids))
    for k, (i, val) in enumerate(ids):
        e.uc.mem_write(LIST + 4 + 12 * k, struct.pack("<HHHHi", i, 0, 0, 0, val))


def row_vals():
    return [struct.unpack("<Hxxxxxxi", bytes(e.uc.mem_read(LIST + 4 + 12 * k, 12)))[:2] for k in range(e.r32(LIST))]


rows([(0x93, 1), (0x95, 0), (0x62, 5)])
e.uc.mem_write(REF + 4, struct.pack("<H", 0))
e.call("mix2_pages", REF, LIST, count=1_000_000)
check("the pad page: an Out 4 pad's Output row shows position 9 (Out 4), the other rows as they were",
      row_vals() == [(0x93, 1), (0x95, 9), (0x62, 5)], row_vals())
rows([(0x95, 0)])
e.uc.mem_write(REF + 4, struct.pack("<H", 1))
e.call("mix2_pages", REF, LIST, count=1_000_000)
check("the pad page: a pad not on Out 4 shows its stored Output", row_vals() == [(0x95, 0)])

phones(main_l, main_r)                                         # the block end puts the mask in force
check("the mask in force from the next block: pad 0 needs its own buffer", e.r16(MIX + 8) == 1)
e.w32(PAD + 0x18, 0)
e.call("insert_on", PAD, count=10_000_000)
check("insert_on: yes for the Out 4 pad", e.uc.reg_read(UC_ARM_REG_R0) == 1)
stock_bus()
pad(0, 0, ramp, neg)
tap()
check("the Out 4 pad does not reach its own bus (Out 1 stays empty)", e.r8(BUS + 16) == 1 and floats(BL) == [0.0] * N)
pad(1, 0, [1.0] * N, [1.0] * N)
tap()
check("a pad not on Out 4 still goes to its bus", floats(BL) == [1.0] * N)
RET = 0x24068600
RL, RR = 0x24069000, 0x24069400
put(RL, [0.125] * N)
put(RR, [0.25] * N)
e.uc.mem_write(RET, struct.pack("<iiIIBB", N, N, RL, RR, 0, 1) + bytes(2))
store(FXC, FXARR, [(0x148, 3)])
e.call("fxret_mix", BUS, RET, 0, 0, count=1_000_000)           # the delay's return, Output = Out 4
l, r, g = phones(main_l, main_r)
check("phones: the Out 4 pad plus the delay return set to Out 4, nothing of the main mix",
      all(abs(l[i] - (ramp[i] + 0.125)) < 1e-6 and abs(r[i] - (neg[i] + 0.25)) < 1e-6 for i in range(N)), (l[:3], r[:3]))
check("the Out 4 bus is empty after the right channel", e.r8(MIX + 12 + 20 + 1024 + 4 + 16) == 1)   # cue bus, 2 x MIX_FRAMES (128) floats, cue_live / out4_live

phones_out(MASTER)
phones(main_l, main_r)
check("Phones Out back to Master: both lists as stock had them", e.r32(REG + 0x95 * 28 + 0xC) == 9
      and e.r32(REG + 0x95 * 28 + 8) == NAMES95 and e.r32(REG + 0x148 * 28 + 0xC) == 3 and e.r32(REG + 0x148 * 28 + 8) == NAMES148)
check("... and nothing stays on Out 4: the mask cleared, the delay's return back to Out 1",
      get(GCELL, 0x13E) == 0 and get(FXC, 0x148) == 0)
store(FXC, FXARR, [(0x148, 3)])                               # a project loaded with a return on Out 4
e.call("fxret_mix", BUS, RET, 0, 0, count=1_000_000)
check("Master: an FX return still set to Out 4 plays on Out 1", floats(BL)[:2] != [1.0, 1.0] and abs(floats(BL)[0] - 1.125) < 1e-6,
      floats(BL)[:2])
store(GCELL, GARR, [(0x84, 120), (0x13E, 1)])                 # a project loaded with an Out 4 pad
phones(main_l, main_r)
stock_bus()
pad(0, 0, ramp, neg)
tap()
l, r, g = phones(main_l, main_r)
check("Master: a project's Out 4 pad plays on its bus (Out 1), the phones are stock's", floats(BL) == ramp and l == main_l)
store(GCELL, GARR, [(0x84, 120), (0x13E, 0)])
phones_out(CUE)
phones(main_l, main_r)

# ---- insert_on: a cued pad gets its own buffer, off the Mixer too ----
cue(0x0001)
e.w32(PAD + 0x18, 0)
e.call("insert_on", PAD, count=10_000_000)
on0 = e.uc.reg_read(UC_ARM_REG_R0)
e.w32(PAD + 0x18, 1)
e.call("insert_on", PAD, count=10_000_000)
on1 = e.uc.reg_read(UC_ARM_REG_R0)
check("insert_on: yes for the cued pad, no for another (Mixer not showing, no insert)", on0 == 1 and on1 == 0, (on0, on1))

# ---- without the mix state: stock ----
e.w32(MIX, 0)
cue(0x0001)
stock_bus()
pad(0, 0, ramp)
tap()
l, r, g = phones(main_l, main_r)
check("no mix state: the pad into its bus only, the phones stock's", floats(BL) == ramp and l == main_l and r == main_r)
e.w32(MIX, 0x4D495831)

# ---- without bank 2 (b2_live no) ----
e.uc.mem_write(0x2405FFD0, bytes(4))                     # the load meter not up: b2_live() says not yet
stock_bus()
pad(0, 0, ramp)
tap()
l, r, g = phones(main_l, main_r)
check("no bank 2: the pad into its bus only, the phones stock's", floats(BL) == ramp and l == main_l and r == main_r)
e.meter_up()

# ---- the hooks in the image ----
sys.path.insert(0, "patches")
sys.argv = ["x"]
import solo  # noqa: E402
want = {0x08053AFA: "mix_phones_l", 0x08053B0A: "mix_phones_r"}
ok = all(fw[a - 0x08040000: a - 0x08040000 + len(new)] == new for a, old, new in solo.PATCHES if a in want)
check("the phones hooks @0x08053afa / 0x08053b0a are in the image", ok and sum(a in want for a, _, _ in solo.PATCHES) == 2)

# where the Headphone volume is (0o.2, Roi on the unit: the phones' volume did nothing on Cue / Out 4), from stock's code
stock = open("firmware/BLACKBOX-3.1.9.bin", "rb").read()
h16 = lambda a: struct.unpack_from("<H", stock, a - 0x08040000)[0]
w32 = lambda a: struct.unpack_from("<I", stock, a - 0x08040000)[0]
check("stock: the engine's global-setting switch sends Headphone (0xba = 0xb4 + 6) to the case @0x080523e2",
      h16(0x080522E6) == 0x3BB4 and w32(0x080522F4 + 6 * 4) == 0x080523E3, hex(w32(0x080522F4 + 24)))
check("...which keeps its gain at engine + 0x28d64 (the literal @0x080524c8; Out 1..3 Vol at + 0x28d68 ..)",
      h16(0x080523F6) == 0x4B34 and w32(0x080524C8) == 0x28D64 and w32(0x080524C4) == 0x28D68)
check("stock: the render loads that gain (addw r6, r5, #0xd64; vldr s0, [r6]) for both calls we hook",
      stock[0x08053AEE - 0x08040000: 0x08053AF2 - 0x08040000] == bytes.fromhex("05f66456")
      and h16(0x08053AF6) == 0xED96 and h16(0x08053AFE) == 0xED96
      and stock[0x08053AFA - 0x08040000: 0x08053AFE - 0x08040000] == bytes.fromhex("0cf00bf9"))   # bl FUN_0805fd14
check("stock: 0o.1's sites (0x0804ceea / 0x0804cef8) take s0 from engine + 0x9014, the calibration FUN_0804c1a4 copies",
      h16(0x0804CEDE) == 0xED94 and h16(0x0804C1B4) == 0xF249)
check("this image leaves 0o.1's sites stock (the calibration gain is stock's again)",
      fw[0x0804CEEA - 0x08040000: 0x0804CEEE - 0x08040000] == stock[0x0804CEEA - 0x08040000: 0x0804CEEE - 0x08040000]
      and fw[0x0804CEF8 - 0x08040000: 0x0804CEFC - 0x08040000] == stock[0x0804CEF8 - 0x08040000: 0x0804CEFC - 0x08040000])

print(f"\n{fails} failure(s)")
sys.exit(1 if fails else 0)
