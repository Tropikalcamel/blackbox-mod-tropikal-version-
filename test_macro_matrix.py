"""Macro Matrix regression tests (UI popup, 4-knob editing, FX1/FX2 send mod, SEQ MIDI CC out, preset-load reset).

Run on the built seqmod image:
    python test_macro_matrix.py
"""
import struct
import sys

from emu import Emu

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


SDRAM = 0xC0000000
GUI = 0x24100000
VIEW, TITLE, ROOT = GUI + 0x8DE50, GUI + 0x280 + 0x3C, GUI + 0x280
APP, CELL, ENTRIES = 0x24020088, 0x240230C0, 0x2407C000
APP_PADS = APP + 0x1840
SEQ_STORES = 0x24021C88
ENGINE = 0x24038000
MACRO_MAT_OFFSET = 0x56800 + 0x43F00
IDS = [0x113, 0x114, 0x115, 0x116, 0x117, 0x140, 0x141, 0x142]
AB = [0x102, 0x103, 0x104, 0x105, 0x107, 0x10B, 0x10C, 0x12C]
DC, MSG = 0x70000100, 0x70000300

img = open(IMG, "rb").read()
word = lambda a: struct.unpack_from("<I", img, a - 0x08040000)[0]

e = Emu(IMG, "out/cave.elf")
e.uc.mem_write(0x24000000, img[0x080F1D80 - 0x08040000: 0x080F1E78 - 0x08040000])
for a in (0x38800000, 0x58024000):
    e.uc.mem_map(a, 0x1000)
e.uc.mem_map(SDRAM, 0xB0000)
e.w32(0x38800F70, SDRAM)
e.w32(0x38800F74, SDRAM ^ 0x5052534D)
e.uc.mem_map(GUI, 0xA0000)
e.w32(0x2400008C, 0x24060000)
e.w32(0x24000088, 0x24078000)
e.w32(0x24002E6C, GUI)
e.uc.mem_map(0x70000000, 0x40000)
e.call(0x0808C158, word(0x08097820), count=200_000_000)
e.stub(e.sym["b2_live"] & ~1, value=1)

now = [1000]
e.stubs[0x08088D20] = lambda: e.ret(now[0])
e.stub(0x080AED14)
e.stub(0x0809EAEC)
e.stub(0x080A2E60)

midi_msgs = []
def fake_midi_post():
    q, m = e.arg(0), e.arg(1)
    midi_msgs.append((q, struct.unpack("<6I", bytes(e.uc.mem_read(m, 24)))))
    e.ret()
e.stubs[0x0804F504] = fake_midi_post

e.call(0x080AA290, VIEW, count=200_000_000)
e.call(0x080AB614, TITLE, count=50_000_000)
e.w32(ROOT + 0x34, VIEW)
e.uc.mem_write(APP + 0x8CA4, b"\x36")

# Song cell with Macros 1..8
ents = [(0x84, 120)] + [x for i, j in zip(IDS, AB) for x in ((i, 0), (j, 0))]
e.uc.mem_write(ENTRIES, b"".join(struct.pack("<HHi", i, 0, v) for i, v in ents))
e.w32(CELL + 4, ENTRIES)
e.uc.mem_write(CELL + 0xA, struct.pack("<HH", len(ents), 64))

# Pad 3 (row 0, col 2) store with base fx1send=200 (0.2), fx2send=100 (0.1)
PAD3_ENTS = 0x2407D000
PAD3_STORE = APP_PADS + 0 * 0xF0 + 2 * 0x30
e.uc.mem_write(PAD3_ENTS, struct.pack("<HHiHHi", 0xD9, 0, 200, 0xDA, 0, 100))
e.w32(PAD3_STORE + 4, PAD3_ENTS)
e.uc.mem_write(PAD3_STORE + 0xA, struct.pack("<HH", 2, 16))

# SEQ 1 (row 0, col 0) store with MIDI Out ch = 3 (param 0x7a = midiseqcellchan = 3 -> channel index 2)
SEQ1_ENTS = 0x2407D100
SEQ1_STORE = SEQ_STORES
e.uc.mem_write(SEQ1_ENTS, struct.pack("<HHi", 0x7A, 0, 3))
e.w32(SEQ1_STORE + 4, SEQ1_ENTS)
e.uc.mem_write(SEQ1_STORE + 0xA, struct.pack("<HH", 1, 16))

def vt(obj, slot):
    return e.r32((e.r32(obj) & 0xFFFFFFFF) + slot * 4) & 0xFFFFFFFE

def tick(ms=16):
    now[0] += ms
    e.uc.mem_write(DC, bytes(8))
    e.call(vt(VIEW, 0), VIEW, DC, count=20_000_000)

def knob(k, counts):
    e.uc.mem_write(MSG, struct.pack("<6HHhhh", 0x32, 0, 0, 0, 0, 0, k, 0, counts, 0))
    e.call(vt(VIEW, 13), VIEW, MSG, count=20_000_000)

def set_macro(idx, val):
    e.w32(ENTRIES + (1 + idx * 2) * 8 + 4, val)

MM = SDRAM + MACRO_MAT_OFFSET

def read_slot(mac, slot):
    off = MM + 4 + (mac * 8 + slot) * 4
    dst, num, amt = struct.unpack("<BBh", bytes(e.uc.mem_read(off, 4)))
    return dst, num, amt

def read_open():
    # open is at offset 4 + 256 + 128 + 64 + 4 = 456
    return e.uc.mem_read(MM + 456, 4)

# 1. Open Macros page, then press INFO -> Matrix popup opens
tick()
e.call("mp_fx", APP, 0x37, 0, 0)
tick()
check("INFO opens Macro Matrix popup", e.call("mp_back", 0x0C) == [] and read_open()[0] == 1)

# 2. Edit Slot 0 of Macro 1: DST = SEQ 1 (1), NUM = CC 74, AMT = +100% (1000)
knob(1, 400)          # DST: 0 -> 1 (SEQ 1)
knob(2, 150 * 74)     # NUM: 0 -> 74
knob(3, 100 * 100)    # AMT: 0 -> +1000
check("Knob edit SEQ 1 CC 74 +100%", read_slot(0, 0) == (1, 74, 1000), read_slot(0, 0))

# Verify CC AMT is unipolar positive (cannot go below 0)
knob(3, -100 * 150)
check("SEQ CC AMT clamps at 0% (unipolar)", read_slot(0, 0)[2] == 0, read_slot(0, 0))
knob(3, 100 * 100)    # back to +1000

# 3. Edit Slot 1 of Macro 1: DST = FX1 (17), NUM = PAD 3 (idx 2), AMT = +80% (800)
knob(0, 400)          # Slot 0 -> 1
knob(1, 400 * 17)     # DST: 0 -> 17 (FX1)
knob(2, 400 * 2)      # NUM: 0 -> 2 (PAD 3)
knob(3, 100 * 80)     # AMT: 0 -> +800
check("Knob edit FX1 PAD 3 +80%", read_slot(0, 1) == (17, 2, 800), read_slot(0, 1))

# Verify FX1 AMT can go negative (bipolar)
knob(3, -100 * 120)   # 800 - 1200 = -400
check("FX1 AMT allows negative (-40%)", read_slot(0, 1)[2] == -400, read_slot(0, 1))
knob(3, 100 * 120)    # back to +800

# 4. Run macro_cc_flush_b2 with Macro 1 = 50% (500)
MIDI_Q = 0x2405EB50
set_macro(0, 500)
midi_msgs.clear()
e.call("macro_cc_flush_b2", SDRAM, MIDI_Q)
check("SEQ 1 sends MSG_CC 0x53 to midi_q ch=2 cc=74 val=64<<7",
      len(midi_msgs) == 1 and midi_msgs[0] == (MIDI_Q, (0x53, 0, 0, 2, 74, 64 << 7)), midi_msgs)

# Calling macro_cc_flush_b2 again at same value -> deduped (no extra MIDI CC)
midi_msgs.clear()
e.call("macro_cc_flush_b2", SDRAM, MIDI_Q)
check("SEQ 1 MIDI CC deduped when unchanged", len(midi_msgs) == 0, midi_msgs)

# Move Macro 1 to 100% -> CC 127
set_macro(0, 1000)
e.call("macro_cc_flush_b2", SDRAM, MIDI_Q)
check("SEQ 1 sends CC 127 at Macro 100%",
      len(midi_msgs) == 1 and midi_msgs[0] == (MIDI_Q, (0x53, 0, 0, 2, 74, 127 << 7)), midi_msgs)

# 5. FX1 pad send modulation: Class A (pad + 0x558) and Class B (pad + 0xb84)
# Macro 1 = 50% -> fx_mod[0][2] = 0.5 * 0.8 = 0.4; base1 = 0.2 -> eff = 0.6
set_macro(0, 500)
e.call("macro_feed", ENGINE, SDRAM, 128)
PAD_OBJ = 0x70010000
e.uc.mem_write(PAD_OBJ, bytes(0xC00))
e.w32(PAD_OBJ + 0x18, 2)  # col=2, row=0 -> pad index 2 (PAD 3)
e.call("macro_fx_apply_b2", SDRAM, PAD_OBJ, 2, 0)  # Class A
v1_a = struct.unpack("<f", bytes(e.uc.mem_read(PAD_OBJ + 0x558, 4)))[0]
check("Class A FX1 send = 0.2 + 0.4 = 0.6", abs(v1_a - 0.6) < 1e-4, v1_a)

e.call("macro_fx_apply_b2", SDRAM, PAD_OBJ, 2, 1)  # Class B
v1_b = struct.unpack("<f", bytes(e.uc.mem_read(PAD_OBJ + 0xB84, 4)))[0]
check("Class B FX1 send = 0.2 + 0.4 = 0.6", abs(v1_b - 0.6) < 1e-4, v1_b)

# Clear FX1 slot -> restores base send 0.2 on next apply
knob(1, -400 * 17)    # DST -> Off
e.call("macro_feed", ENGINE, SDRAM, 128)
e.call("macro_fx_apply_b2", SDRAM, PAD_OBJ, 2, 0)
v1_restored = struct.unpack("<f", bytes(e.uc.mem_read(PAD_OBJ + 0x558, 4)))[0]
check("Clearing FX1 slot restores base send 0.2", abs(v1_restored - 0.2) < 1e-4, v1_restored)

# 6. Test REAL (unstubbed) fw_midi_post (0x0804f504) with live SDRAM seq object
del e.stubs[0x0804F504]
REAL_Q = 0x70014000
e.uc.mem_write(REAL_Q, bytes(0x610))
# Put a fake live seq object in SDRAM (0xC00A0000) into seqmod_state_t.last[0].seq
SM = SDRAM + 0x56800 + 0x3E110
LIVE_SEQ = SDRAM + 0xA0000
e.uc.mem_write(LIVE_SEQ, bytes(0x80))
e.w32(LIVE_SEQ + 0x18, 0)          # row=0, col=0 (SEQ 1)
e.uc.mem_write(LIVE_SEQ + 0x44, b"\x01")  # SEQ_MIDI_ON = 1
e.uc.mem_write(LIVE_SEQ + 0x68, b"\x01")  # SEQ_MIDI_PORT = 1
e.uc.mem_write(LIVE_SEQ + 0x69, b"\x05")  # SEQ_MIDI_CHAN = 5 (Ch 6)
e.w32(SM, 1)                       # sm->magic != 0
# Find offset of last[0].seq in seqmod_state_t? Use store fallback if not matched, or test real queue write:
set_macro(0, 750)                  # 75% -> CC 95
e.call("macro_cc_flush_b2", SDRAM, REAL_Q)
q_cnt = e.r32(REAL_Q + 0x600)
q_msg = struct.unpack("<6I", bytes(e.uc.mem_read(REAL_Q, 24)))
check("Real fw_midi_post writes MSG_CC to queue (cnt=1, type=0x53, cc=74, val=95<<7)",
      q_cnt == 1 and q_msg[0] == 0x53 and q_msg[4] == 74 and q_msg[5] == (95 << 7), (q_cnt, q_msg))

# 7. INFO again closes popup
e.call("mp_back", 0x0C)
check("Second INFO closes Macro Matrix popup", read_open()[0] == 0)

print(f"{fails} failed")
sys.exit(fails)
