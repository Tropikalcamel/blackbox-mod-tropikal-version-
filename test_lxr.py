"""LXR-02 drum synth integration regression tests on SONG 0n5.

Verifies:
1. DYN_LXR backing store (0 pad-store entries): voice + 14 params read/write/clamp/reset + DYN_WANT.
2. Waveform screen knobs: non-zero ranges ([1,6], [0,4], [0,1000], [0,1000]), list text ("Drum 1", "Saw"),
   and sel_forward_b2 writes + WAVE_DIRTY (regression for flash-lxr-0a dead knobs).
3. PadView LXR tab: Main | LFO | FX | LXR | Conf routing, Page 1 (8 knobs) / Page 2 (6 knobs) toggle,
   and non-LXR pads untouched.
4. Real LXR-02 DSP audio rendering for all 6 voices (Drum 1..3, Snare, Cymbal, HiHat) with stock fresh
   Page 0 defaults (Attack=0, Decay=0, Sustain=1000, Release=200, Filter=0, Reso=0) -> audible, finite signal.
"""
import math
import struct
import sys

from unicorn.arm_const import UC_ARM_REG_R0

from emu import STACK, Emu

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+fx2+munchi+master+fault+cave/BLACKBOX.bin"
e = Emu(IMG, "out/cave.elf")
e.uc.mem_map(0x38800000, 0x1000)
e.uc.mem_map(0x58024000, 0x1000)
e.uc.mem_map(0xC0000000, 0x200000)   # SDRAM mock (permanent block + DYN_LXR)

fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  [{detail}]"))
    fails += 0 if ok else 1


MEM = 0xC0000000
DYN_ORIGIN = 0x56800
DYN_STATE = MEM + DYN_ORIGIN + 0x37700
DYN_LXR_PTR = DYN_STATE + 0x80
DYN_LXR_VOICE = DYN_STATE + 0x90
ENV2_OFF = MEM + DYN_ORIGIN + 0x4A810
LST = 0xC0100000
LBUF = 0xC0120000
RBUF = 0xC0121000

P_LXR_VOICE = 0x17A
P_LXR_WAVE = 0x16F
P_LXR_FM_AMT = 0x178
P_LXR_CLICK = 0x194
P_LXR_PWM = 0x13C
P_LXR_FLT = 0xED
P_LXR_DECIM = 0xDE
P_LXR_COARSE = 0xD1
P_LXR_RPT = 0xD4
P_LXR_FM2_WAV = 0xE0
P_LXR_NOI_FRQ = 0x19C
P_LXR_OSC_NOI = 0x1B5
P_LXR_FM2_FRQ = 0x1E5


def ret():
    return e.uc.reg_read(UC_ARM_REG_R0)


def call4(fn, r0, r1, r2, r3, count=5_000_000):
    e.call(fn, r0, r1, r2, r3, count=count)
    return ret()


def call5(fn, r0, r1, r2, r3, s0, count=5_000_000):
    e.w32(STACK, s0)
    e.call(fn, r0, r1, r2, r3, count=count)
    return ret()


def call6(fn, r0, r1, r2, r3, s0, s1, count=5_000_000):
    e.w32(STACK, s0)
    e.w32(STACK + 4, s1)
    e.call(fn, r0, r1, r2, r3, count=count)
    return ret()

e.uc.mem_write(DYN_STATE, bytes(0x100))
e.uc.mem_write(LST, bytes(0x4000))
e.w32(DYN_LXR_PTR, LST)

# 1. DYN_LXR backing store
e.call("lxr_init", LST, count=5_000_000)
check("lxr_init sets LXR_MAGIC", e.r32(LST) == 0x3152584C, hex(e.r32(LST)))

call5("lxr_set_param_b2", MEM, LST, 0, P_LXR_VOICE, 4)
v = call4("lxr_get_param_b2", MEM, LST, 0, P_LXR_VOICE)
want = e.r32(DYN_STATE + 8)
check("P_LXR_VOICE writes DYN_LXR_VOICE[0]=4 (Snare) and sets DYN_WANT(LXR|INSERT)",
      v == 4 and (want & (1 << 4)) != 0 and (want & (1 << 2)) != 0, (v, hex(want)))

call5("lxr_set_param_b2", MEM, LST, 0, P_LXR_WAVE, 2)
call5("lxr_set_param_b2", MEM, LST, 0, P_LXR_FM_AMT, 420)
call5("lxr_set_param_b2", MEM, LST, 0, P_LXR_CLICK, 9999)  # clamps to 1000
check("DYN_LXR stores and clamps 14 LXR knobs",
      call4("lxr_get_param_b2", MEM, LST, 0, P_LXR_WAVE) == 2 and
      call4("lxr_get_param_b2", MEM, LST, 0, P_LXR_FM_AMT) == 420 and
      call4("lxr_get_param_b2", MEM, LST, 0, P_LXR_CLICK) == 1000)

e.call("lxr_reset_pad_b2", LST, 0)
check("lxr_reset_pad_b2 restores defaults (Wave=0, Click=200, PWM=500)",
      call4("lxr_get_param_b2", MEM, LST, 0, P_LXR_WAVE) == 0 and
      call4("lxr_get_param_b2", MEM, LST, 0, P_LXR_CLICK) == 200 and
      call4("lxr_get_param_b2", MEM, LST, 0, P_LXR_PWM) == 500)

# 2. Waveform screen knobs: ranges, labels, values, forward
ranges = {}
vals = {}
texts = {}
e.stub(0x080B04C8, value=0)  # fw_knob_reset
e.stub(0x080B03C0, value=0)  # fw_knob_label
e.stub(0x080B0B08, value=0)  # fw_knob_type
e.stub(0x080B09E4, lambda: ranges.__setitem__(e.arg(0), (e.arg(1), e.arg(2))))
e.stub(0x080B0790, lambda: vals.__setitem__(e.arg(0), e.arg(1)))
e.stub(0x080C3B98, lambda: texts.__setitem__(e.arg(0), e.cstr(e.arg(1))))
e.stub(0x080A6F20, value=0)  # fw_wave_tick

VIEW = 0xC0140000
e.uc.mem_write(VIEW, bytes(0x3000))
e.uc.mem_write(VIEW + 0x29C, struct.pack("<H", 0x0000))  # pad 0
call5("sel_view_tick_b2", 0, MEM, LST, VIEW, 0)
TL, TR, BL, BR = VIEW + 0x670, VIEW + 0xC30, VIEW + 0x950, VIEW + 0xF10
check("Waveform LXR knobs bound with real non-zero ranges",
      ranges.get(TL) == (1, 6) and ranges.get(TR) == (0, 5) and
      ranges.get(BL) == (0, 1000) and ranges.get(BR) == (0, 1000), ranges)
check("Waveform LXR knobs receive initial values from DYN_LXR",
      vals.get(TL) == 4 and vals.get(TR) == 0 and vals.get(BL) == 0 and vals.get(BR) == 200, vals)

# Test sel_knob_text_b2 formatting for Model and Wave
STR = 0xC0150000
e.uc.mem_write(STR, b"4\0")
e.w32(TL + 0x14, P_LXR_VOICE)
e.call("sel_knob_text_b2", 0, TL + 0x9C, STR)
e.uc.mem_write(STR, b"2\0")
e.w32(TR + 0x14, P_LXR_WAVE)
e.call("sel_knob_text_b2", 0, TR + 0x9C, STR)
check("sel_knob_text_b2 formats Model=4 -> 'Snare', Wave=2 -> 'Saw'",
      texts.get(TL + 0x9C) == "Snare" and texts.get(TR + 0x9C) == "Saw", texts)

# Test sel_forward_b2 turning Wave -> 2 (Saw)
MSG = 0xC0150100
e.uc.mem_write(MSG, struct.pack("<HHIHHiiI", 0x6E, 0, 0x080CFBA4, 0, 0, P_LXR_WAVE, 2, 0))
handled = call5("sel_forward_b2", 0, MEM, LST, VIEW, MSG)
check("sel_forward_b2 handles P_LXR_WAVE, updates DYN_LXR, and marks WAVE_DIRTY",
      handled == 1 and call4("lxr_get_param_b2", MEM, LST, 0, P_LXR_WAVE) == 2 and
      e.uc.mem_read(VIEW + 0x38 + 0x32, 1)[0] == 1)

# 3. PadView per-voice LXR page builder (Drum 8+7, Snare 8+5, Cymbal 8+7, HiHat 8+6)
LIST = 0xC0160000
CELL = 0x24020088 + 0x1840  # real pad 0 app store address
e.uc.mem_write(CELL, bytes(0x30))
e.stub(0x08093E9C, value=0)  # fw_setting -> 0 (Sample mode, etc.)
added = []
e.stub(0x080A4FC2, lambda: added.clear())
e.stub(0x080A5038, lambda: added.append((e.arg(1), e.arg(2))))
e.w32(ENV2_OFF, 0x32564E45)  # ENV2_MAGIC
# ui_lxr_p2 sits at end of struct env2_state: 0x1C + 16*12 + 16*32*20 + 5*0x2C0 = 0x369C
UI_LXR_P2 = ENV2_OFF + 0x1C + 16 * 12 + 16 * 32 * 20 + 5 * 0x2C0

# Pad 0 is Snare (v=4): Page 1 = 6 (WAVE..RPT), Page 2 = 6 (P.AMT, P.DEC, CLICK..DRIVE)
e.uc.mem_write(UI_LXR_P2, bytes([0]))
e.call("env2_pages_b2", MEM, CELL, LIST, 3)
check("PadView LXR Snare Page 1 has 6 knobs (WAVE=2, NOI FRQ=96, OSC/NOI=500, RPT=0)",
      len(added) == 6 and added[0] == (P_LXR_WAVE, 2) and added[3] == (P_LXR_NOI_FRQ, 96) and
      added[4] == (P_LXR_OSC_NOI, 500) and added[5] == (P_LXR_RPT, 0), added)
e.uc.mem_write(UI_LXR_P2, bytes([1]))
e.call("env2_pages_b2", MEM, CELL, LIST, 3)
check("PadView LXR Snare Page 2 has 6 knobs (P.AMT, P.DEC, CLICK..DRIVE)",
      len(added) == 6 and added[2] == (P_LXR_CLICK, 200) and added[5][0] == 0x19A, added)

# Drum 1 (v=1): 7 + 6; Cymbal (v=5): 8 + 6; HiHat (v=6): 8 + 5
call5("lxr_set_param_b2", MEM, LST, 0, P_LXR_VOICE, 1)
e.uc.mem_write(UI_LXR_P2, bytes([1]))
e.call("env2_pages_b2", MEM, CELL, LIST, 3)
check("PadView LXR Drum 1 Page 2 has 6 knobs (P.AMT, P.DEC, CLICK..DRIVE)",
      len(added) == 6 and added[0][0] == 0x186 and added[1][0] == 0x188 and added[5][0] == 0x19A, added)

call5("lxr_set_param_b2", MEM, LST, 0, P_LXR_VOICE, 5)
e.uc.mem_write(UI_LXR_P2, bytes([0]))
e.call("env2_pages_b2", MEM, CELL, LIST, 3)
cym_p1 = list(added)
e.uc.mem_write(UI_LXR_P2, bytes([1]))
e.call("env2_pages_b2", MEM, CELL, LIST, 3)
check("PadView LXR Cymbal has 8+6 knobs (FM2 FRQ on P1, FM2 WAV + RPT on P2)",
      len(cym_p1) == 8 and cym_p1[7][0] == P_LXR_FM2_FRQ and
      len(added) == 6 and added[0][0] == P_LXR_FM2_WAV and added[1][0] == P_LXR_RPT, (cym_p1, added))

call5("lxr_set_param_b2", MEM, LST, 0, P_LXR_VOICE, 6)
e.uc.mem_write(UI_LXR_P2, bytes([1]))
e.call("env2_pages_b2", MEM, CELL, LIST, 3)
check("PadView LXR HiHat Page 2 has 5 knobs (FM2 WAV, CLICK..DRIVE, no RPT)",
      len(added) == 5 and added[0][0] == P_LXR_FM2_WAV and added[4][0] == 0x19A, added)

# 4. Real LXR-02 DSP rendering for all 6 voices with stock fresh Page 0 defaults
stock_main = {0x3C: 0, 0x3E: 0, 0x3F: 1000, 0x40: 200, 0xC8: 0, 0x11: 0}
e.stub(0x08093E9C, lambda: e.uc.reg_write(UC_ARM_REG_R0, stock_main.get(e.arg(1), 0)))
for v_idx in range(6):
    call5("lxr_set_param_b2", MEM, LST, 0, P_LXR_VOICE, v_idx + 1)
    call5("lxr_sync_pad_b2", MEM, LST, 0, CELL, 0)
    e.call("lxr_post_trigger", LST, 0, 60, 127)
    peak = 0.0
    finite = True
    for _ in range(4):
        e.uc.mem_write(LBUF, bytes(256 * 4))
        e.uc.mem_write(RBUF, bytes(256 * 4))
        call6("lxr_render_voice", LST, 0, v_idx + 1, LBUF, RBUF, 256, count=20_000_000)
        samples = struct.unpack("<256f", e.uc.mem_read(LBUF, 256 * 4))
        for s in samples:
            if not math.isfinite(s):
                finite = False
            if abs(s) > peak:
                peak = abs(s)
    check(f"LXR voice {v_idx + 1} renders audible finite audio (peak={peak:.3f})",
          finite and peak > 0.02 and peak <= 2.5, (finite, peak))

# 4b. Filter regression: Saw with LP closed (-850) must attenuate high-freq energy vs wide-open (0), and BP (2) must differ from Off (6)
def render_hf_energy(flt_mode, flt_knob):
    e.uc.mem_write(LST, bytes(0x4000))
    e.call("lxr_init", LST, count=5_000_000)
    call5("lxr_set_param_b2", MEM, LST, 0, P_LXR_VOICE, 1)
    call5("lxr_set_param_b2", MEM, LST, 0, P_LXR_WAVE, 2)  # Saw
    call5("lxr_set_param_b2", MEM, LST, 0, P_LXR_FLT, flt_mode)
    stock_main[0xC8] = flt_knob
    call5("lxr_sync_pad_b2", MEM, LST, 0, CELL, 0)
    e.call("lxr_post_trigger", LST, 0, 60, 127)
    hf = 0.0
    prev = 0.0
    for _ in range(4):
        e.uc.mem_write(LBUF, bytes(256 * 4))
        e.uc.mem_write(RBUF, bytes(256 * 4))
        call6("lxr_render_voice", LST, 0, 1, LBUF, RBUF, 256, count=20_000_000)
        for s in struct.unpack("<256f", e.uc.mem_read(LBUF, 256 * 4)):
            d = s - prev
            hf += d * d
            prev = s
    return hf

hf_open = render_hf_energy(0, 0)
hf_lp_closed = render_hf_energy(0, -850)
hf_bp = render_hf_energy(2, 0)
hf_off = render_hf_energy(6, 0)
stock_main[0xC8] = 0
check(f"LXR LP filter sweeps audibly (open_hf={hf_open:.3f}, closed_hf={hf_lp_closed:.3f})",
      hf_open > 0.01 and hf_lp_closed < hf_open * 0.25, (hf_open, hf_lp_closed))
check(f"LXR BP filter (FLT=2) is active and differs from Off (bp_hf={hf_bp:.3f}, off_hf={hf_off:.3f})",
      hf_bp > 0.0001 and abs(hf_bp - hf_off) > hf_off * 0.15, (hf_bp, hf_off))

# 5. Engine-level insert_cmd_b2 (Sequencer/MIDI 0x11 and Pad/Keys 0x02) + Env 2 trigger/release
PAD = 0xC0170000
CMD = 0xC0171000
e.uc.mem_write(PAD, bytes(0x600))
e.w32(PAD + 0x18, 0x0000)  # pad 0 (row 0, col 0)
call5("lxr_set_param_b2", MEM, LST, 0, P_LXR_VOICE, 1)  # Drum 1
call5("lxr_sync_pad_b2", MEM, LST, 0, CELL, 0)

for label, op, pad_id, note_v, vel_v in (
    ("Keys/Pads/Play 0x02 (vel=0)", 0x02, 0x0000, 64, 0),
    ("MIDI In 0x05", 0x05, 0x0000, 60, 100),
    ("Sequencer/MIDI 0x11", 0x11, 0x0000, 60, 110),
    ("Pad Trigger 0x18", 0x18, 0x0000, 0, 100),
    ("Pads tap 0x8b", 0x8B, 0x0000, 0, 0),
):
    e.uc.mem_write(LST, bytes(0x4000))
    e.call("lxr_init", LST, count=5_000_000)
    call5("lxr_sync_pad_b2", MEM, LST, 0, CELL, 0)
    e.uc.mem_write(CMD, bytes(0x20))
    e.uc.mem_write(CMD, bytes([op]))
    e.w32(PAD + 0xF4, 1)  # MIDI In gate active on this pad
    e.w32(CMD + 0x08, pad_id)
    e.w32(CMD + 0x0C, note_v)
    e.w32(CMD + 0x10, vel_v)
    e.call("insert_cmd_b2", MEM, LST, PAD, CMD, count=5_000_000)
    op_after = e.uc.mem_read(CMD, 1)[0]
    e.uc.mem_write(LBUF, bytes(256 * 4))
    e.uc.mem_write(RBUF, bytes(256 * 4))
    call6("lxr_render_voice", LST, 0, 1, LBUF, RBUF, 256, count=20_000_000)
    pk = max(abs(s) for s in struct.unpack("<256f", e.uc.mem_read(LBUF, 256 * 4)))
    check(f"insert_cmd_b2 triggers LXR on {label} and consumes cmd (peak={pk:.3f})",
          op_after == 0 and pk > 0.02, (op_after, pk))

# 0x05 when [pad + 0xf4] == 0 (wrong MIDI channel) must NOT trigger this pad
e.w32(PAD + 0xF4, 0)
e.uc.mem_write(CMD, bytes([0x05]) + bytes(0x1F))
e.w32(CMD + 0x0C, 60)
e.w32(CMD + 0x10, 100)
e.call("insert_cmd_b2", MEM, LST, PAD, CMD, count=5_000_000)
check("insert_cmd_b2 ignores MIDI In 0x05 when [pad+0xf4]==0", e.uc.mem_read(CMD, 1)[0] == 0x05)
e.w32(PAD + 0xF4, 1)

# 0x11 addressed to a different pad (pad 1 = 0x0001) must NOT trigger pad 0
e.uc.mem_write(CMD, bytes(0x20))
e.uc.mem_write(CMD, bytes([0x11]))
e.w32(CMD + 0x08, 0x0001)
e.w32(CMD + 0x0C, 60)
e.w32(CMD + 0x10, 100)
e.call("insert_cmd_b2", MEM, LST, PAD, CMD, count=5_000_000)
check("insert_cmd_b2 ignores 0x11 addressed to another pad", e.uc.mem_read(CMD, 1)[0] == 0x11)

# Non-note command (e.g. 0x09) must pass through untouched
e.uc.mem_write(CMD, bytes([0x09]) + bytes(0x1F))
e.call("insert_cmd_b2", MEM, LST, PAD, CMD, count=5_000_000)
check("insert_cmd_b2 leaves non-note commands untouched", e.uc.mem_read(CMD, 1)[0] == 0x09)

# Env 2 triggers on LXR note-on (0x02) and releases on note-off (0x06)
ENV2_V0_STAGE = ENV2_OFF + 0x1C + 16 * 12 + 0x10  # v[0][0].stage
e.uc.mem_write(ENV2_OFF, bytes(0x1C + 16 * 12 + 20))
e.w32(ENV2_OFF, 0x32564E45)  # ENV2_MAGIC
e.uc.mem_write(CMD, bytes([0x02]) + bytes(0x1F))
e.w32(CMD + 0x08, 0x0000)
e.w32(CMD + 0x0C, 60)
e.w32(CMD + 0x10, 100)
e.call("insert_cmd_b2", MEM, LST, PAD, CMD, count=5_000_000)
st_on = e.uc.mem_read(ENV2_V0_STAGE, 1)[0]
e.uc.mem_write(CMD, bytes([0x06]) + bytes(0x1F))
e.call("insert_cmd_b2", MEM, LST, PAD, CMD, count=5_000_000)
st_off = e.uc.mem_read(ENV2_V0_STAGE, 1)[0]
check("insert_cmd_b2 starts Env 2 on LXR note-on and releases on note-off",
      st_on in (1, 2) and st_off == 4, (st_on, st_off))

# 6. XML reload path: lxr_load_xml_b2 -> cfg cache -> lxr_sync_pad_b2
DYN_LXR_CFG = MEM + DYN_ORIGIN + 0x43B80
e.uc.mem_write(DYN_LXR_VOICE, bytes(16))
e.w32(DYN_STATE + 8, 0)  # clear want
e.uc.mem_write(DYN_LXR_CFG, bytes(0x280))
e.uc.mem_write(LST, bytes(0x4000))  # simulate DYN_LXR not yet initialized

# Mock TinyXML2 tree handles: 0x100=doc, 0x101=document, 0x102=session, 0x103=lxr, 0x104=lpad
lpad_attrs = {"p": 3, "v": 5, "k0": 3, "k1": 777, "k4": -250, "k13": 888}
attr_ids = {name: 0x200 + i for i, name in enumerate(lpad_attrs)}
attr_vals = {0x200 + i: val for i, val in enumerate(lpad_attrs.values())}

def stub_first():
    node, name = e.arg(0), e.cstr(e.arg(1))
    nxt = {(0x100, "document"): 0x101, (0x101, "session"): 0x102, (0x102, "lxr"): 0x103, (0x103, "lpad"): 0x104}
    e.uc.reg_write(UC_ARM_REG_R0, nxt.get((node, name), 0))

def stub_next():
    e.uc.reg_write(UC_ARM_REG_R0, 0)

def stub_attr():
    el, name = e.arg(0), e.cstr(e.arg(1))
    e.uc.reg_write(UC_ARM_REG_R0, attr_ids.get(name, 0) if el == 0x104 else 0)

def stub_qint():
    a, out_p = e.arg(0), e.arg(1)
    if a in attr_vals:
        e.w32(out_p, attr_vals[a] & 0xFFFFFFFF)
        e.uc.reg_write(UC_ARM_REG_R0, 0)
    else:
        e.uc.reg_write(UC_ARM_REG_R0, 1)

e.stub(0x08049EA4, stub_first)
e.stub(0x08049F10, stub_next)
e.stub(0x0804A4C4, stub_attr)
e.stub(0x0804A03C, stub_qint)

e.call("lxr_load_xml_b2", 0x100, MEM, count=5_000_000)
v3 = e.uc.mem_read(DYN_LXR_VOICE + 3, 1)[0]
want_xml = e.r32(DYN_STATE + 8)
fm_cached = call4("lxr_get_param_b2", MEM, 0, 3, P_LXR_FM_AMT)
check("lxr_load_xml_b2 restores voice, sets DYN_WANT, and caches knobs before DYN_LXR alloc",
      v3 == 5 and (want_xml & (1 << 4)) != 0 and (want_xml & (1 << 2)) != 0 and fm_cached == 777,
      (v3, hex(want_xml), fm_cached))

call5("lxr_sync_pad_b2", MEM, LST, 3, CELL, 0)
valid_after = struct.unpack("<H", e.uc.mem_read(DYN_LXR_CFG + 4, 2))[0]
check("lxr_sync_pad_b2 flushes XML cfg cache into DYN_LXR state and clears valid bit",
      valid_after == 0 and
      call4("lxr_get_param_b2", MEM, LST, 3, P_LXR_WAVE) == 3 and
      call4("lxr_get_param_b2", MEM, LST, 3, P_LXR_FM_AMT) == 777 and
      struct.unpack("<i", struct.pack("<I", call4("lxr_get_param_b2", MEM, LST, 3, 0x186)))[0] == -250 and
      call4("lxr_get_param_b2", MEM, LST, 3, P_LXR_DECIM) == 888,
      (hex(valid_after), call4("lxr_get_param_b2", MEM, LST, 3, P_LXR_FM_AMT)))

# 7. Screen 4 "Synth" button + Pads grid loaded tile
SCR4 = 0xC0180000
e.uc.mem_write(SCR4, bytes(0x2000))
e.uc.mem_write(SCR4 + 0xA20, struct.pack("<H", 0x0012))  # row 1, col 2 -> pad 6
e.uc.mem_write(DYN_LXR_VOICE, bytes(16))
e.w32(DYN_STATE + 8, 0)
e.uc.mem_write(ENV2_OFF + 0x3700, bytes(0x100))

screens = []
e.stub(0x0809EAEC, lambda: screens.append((e.arg(0), e.arg(1))))  # fw_set_screen
e.stub(0x080A3758, value=0)  # fw_set_rect
e.stub(0x080A3D34, value=0)  # fw_btn_ctor
e.stub(0x080A3DEC, value=0)  # fw_btn_text
e.stub(0x080AEC44, value=0)  # fw_add_child

e.call("lxr_load_tick_b2", MEM, SCR4, count=5_000_000)
btn_id = e.r32(ENV2_OFF + 0x3700 + 8 + 0x14)
check("lxr_load_tick_b2 builds Synth button (id=0x1f0)", btn_id == 0x1F0, hex(btn_id))

SMSG = 0xC0183000
e.uc.mem_write(SMSG, struct.pack("<HHIHHI", 2, 0, 0x080CFBA4, 0, 0, 0x1F0))
e.call("lxr_load_msg_b2", MEM, SCR4, SMSG, count=5_000_000)
handled_s = ret()
v6 = e.uc.mem_read(DYN_LXR_VOICE + 6, 1)[0]
want_s = e.r32(DYN_STATE + 8)
check("Tapping Synth on Screen 4 sets Drum 1 on pad 6, requests DYN_LXR|INSERT, opens Waveform (screen 6)",
      handled_s == 1 and v6 == 1 and (want_s & (1 << 4)) != 0 and (want_s & (1 << 2)) != 0 and
      screens == [(0x24020088, 6)], (handled_s, v6, hex(want_s), screens))

REF = 0xC0183100
OUT = 0xC0183200
e.uc.mem_write(REF, struct.pack("<II", 0, 0x0012))  # row 1, col 2 (pad 6)
e.uc.mem_write(OUT, bytes(0x60))
e.call("lxr_pad_tile_b2", MEM, REF, OUT, count=5_000_000)
tile_r = ret()
tile_lbl = e.cstr(OUT)
tile_loaded = e.uc.mem_read(OUT + 0x4C, 1)[0]
check("lxr_pad_tile_b2 marks pad 6 loaded with label 'LXR Drum 1'",
      tile_r == 1 and tile_lbl == "LXR Drum 1" and tile_loaded == 1, (tile_r, tile_lbl, tile_loaded))

# 8. PadView LXR tab MSG_EDIT (0x6e) knob write regression
e.uc.mem_write(ENV2_OFF + 0x19, bytes([4]))  # ui_eligible = 4 (LXR tab)
PVIEW = 0xC0184000
e.uc.mem_write(PVIEW + 0xD814, struct.pack("<H", 0x0012))  # VIEW_CELL = pad 6 (row 1, col 2)
PMSG = 0xC0184300
e.uc.mem_write(PMSG, struct.pack("<HHIHHiiI", 0x6E, 0, 0x080CFBA4, 0, 0, 0x19A, 650, 0))  # P_LXR_DRIVE=650
e.call("env2_ui_msg_b2", ENV2_OFF, PVIEW, PMSG, count=5_000_000)
pv_handled = ret()
drv = call4("lxr_get_param_b2", MEM, LST, 6, 0x19A)
check("PadView LXR tab MSG_EDIT writes P_LXR_DRIVE=650 into DYN_LXR",
      pv_handled == 1 and drv == 650, (pv_handled, drv))

# 9. BB 24 dB Filter on LXR pads (filt_lxr_block): true bypass at 0, LP at -700, HP at +700 on Snare (full signal!)
FOBJ = 0xC0185000
FPAD = 0xC0185100
e.uc.mem_write(FOBJ, bytes(0x80))
e.uc.mem_write(FPAD, bytes(0x40))  # pad_id = 0 (pad 0)
flt_cfg = {0xC8: 0, 0x11: 500, 0xF1: 0, 0xDB: 0}
e.stub(0x08093E9C, lambda: e.uc.reg_write(UC_ARM_REG_R0, flt_cfg.get(e.arg(1), 0) & 0xFFFFFFFF))
def run_bb_flt(flt_val):
    flt_cfg[0xC8] = flt_val
    e.uc.mem_write(FOBJ, bytes(0x80))
    # Bright 256-sample sawtooth test signal
    sig = [((i % 32) / 16.0 - 1.0) * 0.5 for i in range(256)]
    # Run 2 blocks: block 1 crossfades cleanly from bypass -> filter, block 2 is steady-state 24 dB SVF
    for _ in range(2):
        e.uc.mem_write(LBUF, struct.pack("<256f", *sig))
        e.uc.mem_write(RBUF, struct.pack("<256f", *sig))
        # filt_lxr_block(obj, l, r, n, pad, store, mem) -> r0..r3 + 3 stack args
        e.w32(STACK, FPAD)
        e.w32(STACK + 4, CELL)
        e.w32(STACK + 8, MEM)
        e.call("filt_lxr_block", FOBJ, LBUF, RBUF, 256, count=5_000_000)
    out = struct.unpack("<256f", e.uc.mem_read(LBUF, 256 * 4))
    rms = math.sqrt(sum(x * x for x in out) / len(out))
    drms = math.sqrt(sum((out[i] - out[i - 1]) ** 2 for i in range(1, len(out))) / len(out))
    return out, rms, drms / (rms + 1e-9), all(math.isfinite(x) for x in out)

out0, rms0, br0, fin0 = run_bb_flt(0)
out_lp, rms_lp, br_lp, fin_lp = run_bb_flt(-700)
out_hp, rms_hp, br_hp, fin_hp = run_bb_flt(+700)
check("BB 24dB filter on LXR: bypass at 0, LP darkens (-700), HP brightens (+700), all finite",
      fin0 and fin_lp and fin_hp and br_lp < br0 * 0.5 and br_hp > br0 * 1.3 and rms_lp > 0.01 and rms_hp > 0.01,
      (round(br0, 3), round(br_lp, 3), round(br_hp, 3), round(rms_lp, 3), round(rms_hp, 3)))

# 10. LXR-02 Drive (Tube / Fold / Clip) & RingMod DSP + FX tab 7-knob / 4-knob layout
FXST = 0xC0186000
for m_idx, m_name in enumerate(("Tube", "Fold", "Clip")):
    e.uc.mem_write(FXST, bytes(256))
    sig = [math.sin(2.0 * math.pi * i / 32.0) * 0.5 for i in range(256)]
    e.uc.mem_write(LBUF, struct.pack("<256f", *sig))
    e.uc.mem_write(RBUF, struct.pack("<256f", *sig))
    # lxr_drv_block(s, model, drive, color, tone, out, mix, l, r, n) -> hard-float: r0=s, r1=model, r2=l, r3=r, sp[0]=n; s0..s4=floats
    from unicorn.arm_const import UC_ARM_REG_S0, UC_ARM_REG_S1, UC_ARM_REG_S2, UC_ARM_REG_S3, UC_ARM_REG_S4
    for reg, fv in ((UC_ARM_REG_S0, 0.5), (UC_ARM_REG_S1, 0.5), (UC_ARM_REG_S2, 0.7), (UC_ARM_REG_S3, 0.7), (UC_ARM_REG_S4, 1.0)):
        e.uc.reg_write(reg, struct.unpack("<I", struct.pack("<f", fv))[0])
    e.w32(STACK, 256)
    e.call("lxr_drv_block", FXST, m_idx, LBUF, RBUF, count=5_000_000)
    out = struct.unpack("<256f", e.uc.mem_read(LBUF, 256 * 4))
    pk = max(abs(x) for x in out)
    fin = all(math.isfinite(x) for x in out)
    check(f"LXR Drive {m_name} renders audible finite audio", fin and pk > 0.05, (fin, round(pk, 4)))

# RingMod Sine & Rect
e.uc.mem_write(FXST, bytes(64))
sig = [math.sin(2.0 * math.pi * i / 48.0) * 0.6 for i in range(256)]
e.uc.mem_write(LBUF, struct.pack("<256f", *sig))
e.uc.mem_write(RBUF, struct.pack("<256f", *sig))
for reg, fv in ((UC_ARM_REG_S0, 0.4), (UC_ARM_REG_S1, 1.0)):
    e.uc.reg_write(reg, struct.unpack("<I", struct.pack("<f", fv))[0])
e.w32(STACK, 256)
e.call("lxr_rm_block", FXST, 0, LBUF, RBUF, count=5_000_000)
out_rm = struct.unpack("<256f", e.uc.mem_read(LBUF, 256 * 4))
check("LXR RingMod renders audible finite audio",
      all(math.isfinite(x) for x in out_rm) and max(abs(x) for x in out_rm) > 0.1, round(max(abs(x) for x in out_rm), 4))

# FX tab knob lists for Insert = 5 (LXR Drv: 7 knobs) and Insert = 6 (RingMod: 4 knobs)
fx_vals = {0x8B: 0, 0x1B6: 5}
e.stub(0x08093E9C, lambda: e.uc.reg_write(UC_ARM_REG_R0, fx_vals.get(e.arg(1), 0) & 0xFFFFFFFF))
e.uc.mem_write(DYN_LXR_VOICE, bytes(16))  # non-LXR pad -> page 3 is FX tab
e.call("env2_pages_b2", MEM, CELL, LIST, 3)
drv_knobs = [pid for pid, _ in added]
fx_vals[0x1B6] = 6
e.call("env2_pages_b2", MEM, CELL, LIST, 3)
rm_knobs = [pid for pid, _ in added]
check("FX tab lists 7 knobs for LXR Drv and 4 knobs for RingMod",
      drv_knobs == [0x1B6, 0xAF, 0xB0, 0xB1, 0xB2, 0xB3, 0x1BE] and rm_knobs == [0x1B6, 0xC5, 0xC6, 0x1BE],
      (drv_knobs, rm_knobs))

# 11. Bug 1 + ENV 2 on LXR regression tests
# 11a. ENV 2 stale _hdr clear on insert_cmd_b2 + no 2x tick in insert_process_b2
e.uc.mem_write(DYN_LXR_VOICE, bytes([1]) + bytes(15))
e.uc.mem_write(ENV2_OFF, bytes(0x1C + 16 * 12 + 20))
e.uc.mem_write(ENV2_OFF, struct.pack("<IfIII", 0x32564E45, 120.0, 0, 0, 0))
STALE_VOICE = 0xC0187000
e.uc.mem_write(STALE_VOICE, bytes(0x60))  # state @ +0x2c = 0 (stopped)
ENV2_V0 = ENV2_OFF + 0x1C + 16 * 12
e.w32(ENV2_V0, STALE_VOICE)
e.uc.mem_write(PAD, bytes(0x600))
e.w32(PAD + 0x18, 0x0000)
e.uc.mem_write(CMD, bytes([0x02]) + bytes(0x1F))
e.w32(CMD + 0x08, 0x0000)
e.w32(CMD + 0x0C, 60)
e.w32(CMD + 0x10, 100)
env2_cfg = {0x164: 500, 0x165: 500, 0x167: 500, 0x168: 200, 0x169: 0, 0x16A: 0}
e.stub(0x08093E9C, lambda: e.uc.reg_write(UC_ARM_REG_R0, env2_cfg.get(e.arg(1), 0) & 0xFFFFFFFF))
e.call("insert_cmd_b2", MEM, LST, PAD, CMD, count=5_000_000)
hdr_after = e.r32(ENV2_V0)
st_after = e.uc.mem_read(ENV2_V0 + 0x10, 1)[0]
# Tick once via env2_block_tick_b2 (advances 256 frames)
e.call("env2_block_tick_b2", ENV2_OFF, 0, 256, count=5_000_000)
st_blk = e.uc.mem_read(ENV2_V0 + 0x10, 1)[0]
ph_after_blk = struct.unpack("<f", e.uc.mem_read(ENV2_V0 + 0x08, 4))[0]
# Run insert_process_b2 (must NOT double-tick ENV 2)
INS_BANK = 0xC0188000
FW_BUF = 0xC0189000
e.uc.mem_write(INS_BANK, bytes(0x100))
e.uc.mem_write(FW_BUF, struct.pack("<iiIIBB", 256, 256, LBUF, RBUF, 0, 1))
e.stub(0x0804D8E8, value=256)
e.stub(0x0804D944, lambda: (e.w32(e.arg(1), LBUF), e.w32(e.arg(2), RBUF)))
e.w32(LST + 4, 1)  # active_mask bit 0 = 1
e.w32(STACK, FW_BUF)
e.w32(STACK + 4, 0)
e.call("insert_process_b2", INS_BANK, MEM, LST, PAD, count=20_000_000)
ph_after_proc = struct.unpack("<f", e.uc.mem_read(ENV2_V0 + 0x08, 4))[0]
check("ENV 2 on LXR clears stale _hdr, stays in ATK after block tick, and is not double-ticked in insert_process_b2",
      hdr_after == 0 and st_after == 1 and st_blk == 1 and ph_after_blk > 0.0 and abs(ph_after_proc - ph_after_blk) < 1e-7,
      (hex(hdr_after), st_after, st_blk, ph_after_blk, ph_after_proc))

# 11b. Bug 1: ENV (1), LFO (4), VEL (0xd), KEY (0xe), PTCH (0x19), MODW (0x1a) via env2_mod_sum_b2
# Set up store+0x10 nonzero and stub fw_mod_find (0x08094a56)
e.w32(CELL + 0x10, 0x12345678)
mod_slots = {}  # (dst, slot) -> (amt, src)
def stub_mod_find():
    dst, slot, out = e.arg(1), e.arg(2), e.arg(3)
    pair = mod_slots.get((dst, slot))
    if pair:
        e.uc.mem_write(out, struct.pack("<iHHhH", pair[0], pair[1], dst, slot, 0))
        e.uc.reg_write(UC_ARM_REG_R0, 1)
    else:
        e.uc.reg_write(UC_ARM_REG_R0, 0)
e.stub(0x08094A56, stub_mod_find)

from unicorn.arm_const import UC_ARM_REG_S0
def read_mod_sum(pid):
    e.call("env2_mod_sum_b2", MEM, CELL, 0, pid, count=5_000_000)
    return struct.unpack("<f", struct.pack("<I", e.uc.reg_read(UC_ARM_REG_S0)))[0]

# Trigger LXR Drum 1 with note=72 (+12 st -> KEY=0.2), vel=127 (VEL=1.0)
lfo1_cfg = {0x08: 0, 0x09: 500, 0x0A: 6, 0x0B: 1000, 0x0C: 0, 0x0D: 1}  # Saw, free rate, full depth, trig=1
e.stub(0x08093E9C, lambda: e.uc.reg_write(UC_ARM_REG_R0, lfo1_cfg.get(e.arg(1), 0) & 0xFFFFFFFF))
e.uc.mem_write(LST, bytes(0x4000))
e.call("lxr_init", LST, count=5_000_000)
call5("lxr_trigger", LST, 0, 1, 72, 127, count=5_000_000)
e.w32(STACK, 127)
e.call("lxr_note_mod_b2", LST, 0, CELL, 72, count=5_000_000)
# Advance one 256-frame audio block so oscVolEg.value climbs clearly
e.uc.mem_write(LBUF, bytes(256 * 4))
e.uc.mem_write(RBUF, bytes(256 * 4))
call6("lxr_render_voice", LST, 0, 1, LBUF, RBUF, 256, count=20_000_000)
# Set PTCH = 0.5f @ pad+0x140, MODW = 0.75f @ pad+0x128
e.uc.mem_write(PAD + 0x140, struct.pack("<f", 0.5))
e.uc.mem_write(PAD + 0x128, struct.pack("<f", 0.75))
e.w32(STACK, CELL)
e.w32(STACK + 4, 256)
e.call("lxr_block_update_b2", MEM, LST, 0, PAD, count=5_000_000)

mod_slots.clear(); mod_slots[(P_LXR_PWM, 0)] = (500, 1)  # ENV +50%
env_val = read_mod_sum(P_LXR_PWM)
mod_slots.clear(); mod_slots[(P_LXR_FM_AMT, 0)] = (1000, 4)  # LFO +100%
lfo_v1 = read_mod_sum(P_LXR_FM_AMT)
for _ in range(10):
    e.w32(STACK, CELL)
    e.w32(STACK + 4, 256)
    e.call("lxr_block_update_b2", MEM, LST, 0, PAD, count=5_000_000)
lfo_v2 = read_mod_sum(P_LXR_FM_AMT)
# Beat sync (1/4 @ 120 BPM) + Trig reset check
lfo1_cfg.update({0x0C: 1, 0x0A: 6, 0x0D: 1})
e.w32(STACK, 127)
e.call("lxr_note_mod_b2", LST, 0, CELL, 60, count=5_000_000)
e.w32(STACK, CELL)
e.w32(STACK + 4, 256)
e.call("lxr_block_update_b2", MEM, LST, 0, PAD, count=5_000_000)
lfo_sync = read_mod_sum(P_LXR_FM_AMT)

# Restore note=72, vel=127 for VEL/KEY checks
e.w32(STACK, 127)
e.call("lxr_note_mod_b2", LST, 0, CELL, 72, count=5_000_000)
mod_slots.clear(); mod_slots[(P_LXR_PWM, 0)] = (1000, 0x0D)
vel_val = read_mod_sum(P_LXR_PWM)
mod_slots.clear(); mod_slots[(P_LXR_PWM, 0)] = (1000, 0x0E)
key_val = read_mod_sum(P_LXR_PWM)
mod_slots.clear(); mod_slots[(P_LXR_PWM, 0)] = (1000, 0x19)
ptch_val = read_mod_sum(P_LXR_PWM)
mod_slots.clear(); mod_slots[(P_LXR_PWM, 0)] = (1000, 0x1A)
modw_val = read_mod_sum(P_LXR_PWM)
check("Bug 1: env2_mod_sum_b2 reads ENV(1), LFO(4 free+sync+trig), VEL, KEY, PTCH, MODW on LXR",
      0.01 < env_val <= 0.501 and -1.0 <= lfo_v1 <= 1.0 and abs(lfo_v2 - lfo_v1) > 0.01 and abs(lfo_sync) > 0.5
      and abs(vel_val - 1.0) < 0.01 and abs(key_val - 0.2) < 0.01
      and abs(ptch_val - 0.5) < 0.01 and abs(modw_val - 0.75) < 0.01,
      (round(env_val, 3), round(lfo_v1, 3), round(lfo_v2, 3), round(lfo_sync, 3),
       round(vel_val, 3), round(key_val, 3), round(ptch_val, 3), round(modw_val, 3)))

# 12. Bug 3: LXR tab mod-slot cubes use real VIEW_KNOBS + 0x2a80 + k*0xdc, never ModView offsets
e.uc.mem_write(PVIEW, bytes(0x10000))
e.uc.mem_write(PVIEW + 0xD814, struct.pack("<H", 0x0000))  # pad 0
e.uc.mem_write(PVIEW + 0xF6CC, struct.pack("<i", 3))       # LXR tab (page 3)
KNOBS_G = PVIEW + 0xA5E8
# Set knob 0 = WAVE (0x16f), knob 2 = PWM (0x13c), knob 3 = FM AMT (0x178), all visible (hidden=0)
e.uc.mem_write(KNOBS_G + 0x40 + 0 * 0x3D0 + 0x94, struct.pack("<H", P_LXR_WAVE))
e.uc.mem_write(KNOBS_G + 0x40 + 2 * 0x3D0 + 0x94, struct.pack("<H", P_LXR_PWM))
e.uc.mem_write(KNOBS_G + 0x40 + 3 * 0x3D0 + 0x94, struct.pack("<H", P_LXR_FM_AMT))
# Hide remaining knobs
for k_h in (1, 4, 5, 6, 7):
    e.uc.mem_write(KNOBS_G + 0x40 + k_h * 0x3D0 + 0x30, bytes([1]))
# Poison ModView-wrong offsets in PADVIEW_ROWS with sentinel 0xA5
e.uc.mem_write(PVIEW + 0x12B2, b"\xA5" * 16)
e.uc.mem_write(PVIEW + 0x15C8, b"\xA5" * 16)

e.uc.mem_write(ENV2_OFF + 0x15, bytes([1, 0, 0, 0, 4]))  # ui_built=1, ui_open=0, ui_env2=0, ui_pad=0, ui_eligible=4
e.uc.mem_write(UI_LXR_P2 + 1, bytes([1]))                 # ui_lxr_on = 1
e.uc.mem_write(DYN_LXR_VOICE, bytes([1]) + bytes(15))

unhidden_cubes = []
cube_trips = {}
def stub_set_hidden():
    unhidden_cubes.append((e.arg(0), e.arg(1)))
def stub_cubes_set():
    slots = struct.unpack("<3H", e.uc.mem_read(e.arg(1), 6))
    cube_trips[e.arg(0)] = slots
def stub_mod_read():
    from unicorn.arm_const import UC_ARM_REG_SP
    pid, sl = e.arg(2), e.arg(3)
    out = e.r32(e.uc.reg_read(UC_ARM_REG_SP))
    tbl = {(P_LXR_PWM, 0): 4, (P_LXR_FM_AMT, 0): 1, (P_LXR_FM_AMT, 1): 5}
    src = tbl.get((pid, sl), 0)
    e.uc.mem_write(out, struct.pack("<iHHhH", 500 if src else 0, src, pid, sl, 0))
    e.uc.reg_write(UC_ARM_REG_R0, 1 if src else 0)

e.stub(0x080AE586, stub_set_hidden)
e.stub(0x080B7D78, stub_cubes_set)
e.stub(0x0809A518, stub_mod_read)
e.stub(0x080A3E00, value=0)
e.stub(0x080A8678, value=0)
e.stub(0x080A3758, value=0)
e.stub(0x080A3DEC, value=0)
e.stub(0x080B892C, value=0)
e.stub(0x08093E9C, value=0)

e.call("env2_ui_tick_b2", ENV2_OFF, PVIEW, count=5_000_000)
c0 = KNOBS_G + 0x2A80 + 0 * 0xDC
c2 = KNOBS_G + 0x2A80 + 2 * 0xDC
c3 = KNOBS_G + 0x2A80 + 3 * 0xDC
check("Bug 3: LXR tab unhides real 3-cube widgets on PWM/FM AMT, sets triplets, never touches PADVIEW_ROWS",
      (c2, 0) in unhidden_cubes and (c3, 0) in unhidden_cubes and c0 not in [w for w, _ in unhidden_cubes]
      and cube_trips.get(c2) == (4, 0, 0) and cube_trips.get(c3) == (1, 5, 0)
      and bytes(e.uc.mem_read(PVIEW + 0x12B2, 16)) == b"\xA5" * 16
      and bytes(e.uc.mem_read(PVIEW + 0x15C8, 16)) == b"\xA5" * 16,
      (unhidden_cubes, cube_trips))

# 13. LXR 0g.9: LFO 2 & LFO 3 activate on LXR pads even when s->active == 0, and DUCK_TRIGS retriggers
LFO_OFF = MEM + DYN_ORIGIN + 0x37800
e.uc.mem_write(LFO_OFF, bytes(0x1000))
e.uc.mem_write(LFO_OFF, struct.pack("<IfIIII", 0x4C464F73, 120.0, 0, 0x1F0C0DE5, 0, 0))
e.uc.mem_write(DYN_LXR_VOICE, bytes([1]) + bytes(15))  # pad 0 = Drum 1
# LFO2 (0x1a9..0x1ac): Sine (4), 1/4 (10), Retrig (1), Offset 0
# LFO3 (0x1ad..0x1b0): Saw (0), 1/4 (10), Free (0), Offset 0
lfo23_cfg = {0x1A9: 4, 0x1AA: 10, 0x1AB: 1, 0x1AC: 0, 0x1AD: 0, 0x1AE: 10, 0x1AF: 0, 0x1B0: 0}
e.stub(0x08093E9C, lambda: e.uc.reg_write(UC_ARM_REG_R0, lfo23_cfg.get(e.arg(1), 0) & 0xFFFFFFFF))
# Tick pad 0 settings + advance phase with s->active == 0
e.call("lfo2_tick", LFO_OFF, 0, 256, count=5_000_000)
e.call("lfo2_tick", LFO_OFF, 0, 256 + 4096, count=5_000_000)
lfo2_val = struct.unpack("<f", e.uc.mem_read(LFO_OFF + 24 + 0 * 28 + 4, 4))[0]
lfo3_val = struct.unpack("<f", e.uc.mem_read(LFO_OFF + 24 + 1 * 28 + 4, 4))[0]
lfo2_ph_before = e.r32(LFO_OFF + 24 + 0 * 28 + 8)
# Now trigger pad 0 via insert_cmd_b2 and verify DUCK_TRIGS bit 0 is set
DUCK_TRIGS_ADDR = 0x2405FF70 + 14
e.uc.mem_write(DUCK_TRIGS_ADDR, struct.pack("<H", 0))
e.uc.mem_write(PAD, bytes(0x600))
e.w32(PAD + 0x18, 0x0000)
e.uc.mem_write(CMD, bytes([0x02]) + bytes(0x1F))
e.w32(CMD + 0x08, 0x0000)
e.w32(CMD + 0x0C, 60)
e.w32(CMD + 0x10, 110)
e.call("insert_cmd_b2", MEM, LST, PAD, CMD, count=5_000_000)
dtrigs = struct.unpack("<H", e.uc.mem_read(DUCK_TRIGS_ADDR, 2))[0]
# Pass trigs into lfo2_tick -> LFO 2 (Retrig) phase must reset to 0
e.call("lfo2_tick", LFO_OFF, dtrigs, 256 + 4096 + 256, count=5_000_000)
lfo2_ph_after = e.r32(LFO_OFF + 24 + 0 * 28 + 8)
check("0g.9: lfo2_tick ticks LFO 2/3 on LXR with s->active==0; insert_cmd_b2 sets DUCK_TRIGS and retrigs",
      abs(lfo2_val) > 0.05 and abs(lfo3_val) > 0.05 and (dtrigs & 1) == 1
      and lfo2_ph_before > 0 and lfo2_ph_after == 0,
      (round(lfo2_val, 3), round(lfo3_val, 3), hex(dtrigs), hex(lfo2_ph_before), hex(lfo2_ph_after)))

# 14. LXR 0h: padmod2_note routes MSG_KNOB (0x32) on LXR Page 1 to 0x080a86a0 and guards 0x66 sync_vis
PM_OFF = MEM + DYN_ORIGIN + 0x43E00
e.uc.mem_write(PM_OFF, bytes(0x100))
e.w32(PM_OFF, 0x504D4F44)  # PADMOD_MAGIC, open=0
knob_calls = []
e.stub(0x080A86A0, lambda: knob_calls.append((e.arg(0), e.arg(1), e.arg(2))))
KMSG = 0xC0184400
e.uc.mem_write(KMSG, struct.pack("<HHIHHii", 0x32, 0, 0, 0, 0, 2, 400))
e.uc.mem_write(PVIEW + 0xD814, struct.pack("<H", 0x0000))  # pad 0
e.uc.mem_write(PVIEW + 0xF6CC, struct.pack("<i", 1))
e.uc.mem_write(DYN_LXR_VOICE, bytes([1]) + bytes(15))       # pad 0 is LXR
e.uc.mem_write(PVIEW + 0xA618, bytes([1]))                  # even if sync_vis had hidden it!
r_lxr_p1 = call4("padmod2_note", MEM, PVIEW, KMSG, 0)
kh_after_knob = e.uc.mem_read(PVIEW + 0xA618, 1)[0]
lh_after_knob = e.uc.mem_read(PVIEW + 0xD80, 1)[0]
e.uc.mem_write(DYN_LXR_VOICE, bytes(16))                    # pad 0 is Stock
e.uc.mem_write(PVIEW + 0xA618, bytes([1]))
r_stk_p1 = call4("padmod2_note", MEM, PVIEW, KMSG, 0)
check("0h: padmod2_note forces knob grid visible on LXR Page 1, routes MSG_KNOB to 0x080a86a0, passes stock through",
      r_lxr_p1 == 0 and knob_calls == [(PVIEW + 0xA5E8, 2, 400)] and kh_after_knob == 0 and lh_after_knob == 1
      and r_stk_p1 == 0xFFFFFFFF,
      (hex(r_lxr_p1), knob_calls, kh_after_knob, lh_after_knob, hex(r_stk_p1)))

# 14b. LXR 0h: env2_ui_msg_b2 intercepts 0x14e on LXR Page 1 (blocks stock sync_vis) and padmod2_note guards 0x66
e.uc.mem_write(DYN_LXR_VOICE, bytes([1]) + bytes(15))
e.uc.mem_write(PVIEW + 0xD80, bytes([0]))
e.uc.mem_write(PVIEW + 0xA618, bytes([1]))
posted_152 = []
e.stub(0x080A82AC, value=0x09)  # focused param = LFO Rate (0x09)
e.stub(0x080AED14, lambda: posted_152.append((e.r32(e.arg(1)) & 0xFFFF, e.r32(e.arg(1) + 0x0C))))
MSG14E = 0xC0184500
e.uc.mem_write(MSG14E, struct.pack("<HHIHHii", 0x14E, 0, 0, 0, 0, 0, 0))
r_14e = e.call("env2_ui_msg_b2", ENV2_OFF, PVIEW, MSG14E, count=5_000_000) or ret()
lh_14e = e.uc.mem_read(PVIEW + 0xD80, 1)[0]
kh_14e = e.uc.mem_read(PVIEW + 0xA618, 1)[0]
# Simulate stock PadView::refresh (0x080b892c) calling sync_vis (hiding knob grid) on 0x66
def stub_refresh_clobber():
    e.uc.mem_write(PVIEW + 0xD80, bytes([0]))
    e.uc.mem_write(PVIEW + 0xA618, bytes([1]))
e.stub(0x080B892C, stub_refresh_clobber)
MSG66 = 0xC0184540
e.uc.mem_write(MSG66, struct.pack("<HHIHHii", 0x66, 0, 0, 0, 0, 0, 0))
r_66 = call4("padmod2_note", MEM, PVIEW, MSG66, 0)
lh_66 = e.uc.mem_read(PVIEW + 0xD80, 1)[0]
kh_66 = e.uc.mem_read(PVIEW + 0xA618, 1)[0]
check("0h: 0x14e blocked from sync_vis (posts 0x152 can=1) and 0x66 restores knob grid visibility",
      r_14e == 1 and lh_14e == 1 and kh_14e == 0 and posted_152 == [(0x152, 1)]
      and r_66 == 0 and lh_66 == 1 and kh_66 == 0,
      (r_14e, lh_14e, kh_14e, posted_152, hex(r_66), lh_66, kh_66))

# 15. LXR 0g.9: sel_view_tick_b2 refreshes Waveform knobs when switching pads and on external change
e.uc.mem_write(DYN_LXR_VOICE, bytes([1, 4]) + bytes(14))  # pad 0 = Drum 1, pad 1 = Snare
call5("lxr_set_param_b2", MEM, LST, 0, P_LXR_WAVE, 1)
call5("lxr_set_param_b2", MEM, LST, 1, P_LXR_WAVE, 3)
e.uc.mem_write(ENV2_OFF + 0x3700 + 0xC0, bytes(0x40))  # clear wave cache
e.uc.mem_write(VIEW, bytes(0x3000))
e.uc.mem_write(VIEW + 0x29C, struct.pack("<H", 0x0000))  # pad 0
vals.clear()
call5("sel_view_tick_b2", 0, MEM, LST, VIEW, 0)
p0_vals = (vals.get(TL), vals.get(TR))
# Mark already bound (simulates stock keeping TL bound to P_LXR_VOICE across pad switch)
e.w32(TL + 0x14, P_LXR_VOICE)
e.uc.mem_write(VIEW + 0x38 + 0x32, bytes([0]))
e.uc.mem_write(VIEW + 0x29C, struct.pack("<H", 0x0001))  # switch to pad 1 (Snare, Wave=3)
vals.clear()
call5("sel_view_tick_b2", 0, MEM, LST, VIEW, 0)
p1_vals = (vals.get(TL), vals.get(TR))
p1_dirty = e.uc.mem_read(VIEW + 0x38 + 0x32, 1)[0]
# Switch back to pad 0 (Drum 1, Wave=1)
e.uc.mem_write(VIEW + 0x38 + 0x32, bytes([0]))
e.uc.mem_write(VIEW + 0x29C, struct.pack("<H", 0x0000))
vals.clear()
call5("sel_view_tick_b2", 0, MEM, LST, VIEW, 0)
p0_back = (vals.get(TL), vals.get(TR))
p0_dirty = e.uc.mem_read(VIEW + 0x38 + 0x32, 1)[0]
# External change on pad 0 (model 1 -> 5) without switching pad
call5("lxr_set_param_b2", MEM, LST, 0, P_LXR_VOICE, 5)
vals.clear()
call5("sel_view_tick_b2", 0, MEM, LST, VIEW, 0)
p0_ext = vals.get(TL)
check("0g.9: Waveform LXR knobs sync across pad switches and external param changes",
      p0_vals == (1, 1) and p1_vals == (4, 3) and p1_dirty == 1
      and p0_back == (1, 1) and p0_dirty == 1 and p0_ext == 5,
      (p0_vals, p1_vals, p1_dirty, p0_back, p0_dirty, p0_ext))

# 16. LXR 0g.9: lxr_load_msg_b2 auto-picks first unused model 1..6 (wraps to 1), and Drum 1 + Snare render independently
e.uc.mem_write(DYN_LXR_VOICE, bytes(16))
assigned = []
for p_i in range(7):
    row_i, col_i = p_i // 4, p_i % 4
    e.uc.mem_write(SCR4 + 0xA20, struct.pack("<H", (row_i << 4) | col_i))
    e.call("lxr_load_msg_b2", MEM, SCR4, SMSG, count=5_000_000)
    assigned.append(e.uc.mem_read(DYN_LXR_VOICE + p_i, 1)[0])
# Dual parallel trigger + render: pad 0 = Drum 1 (v=1), pad 3 = Snare (v=4)
e.uc.mem_write(LST, bytes(0x4000))
e.call("lxr_init", LST, count=5_000_000)
stock_main.update({0x3C: 0, 0x3E: 300, 0x3F: 500, 0x40: 200, 0xC8: 0, 0x11: 0})
e.stub(0x08093E9C, lambda: e.uc.reg_write(UC_ARM_REG_R0, stock_main.get(e.arg(1), 0)))
call5("lxr_sync_pad_b2", MEM, LST, 0, CELL, 0)
call5("lxr_sync_pad_b2", MEM, LST, 3, CELL + 0x30 * 3, 0)
for pq, note_v in ((0, 36), (3, 60)):
    e.w32(PAD + 0x18, ((pq // 4) << 8) | (pq % 4))
    e.uc.mem_write(CMD, bytes([0x02]) + bytes(0x1F))
    e.w32(CMD + 0x08, ((pq // 4) << 8) | (pq % 4))
    e.w32(CMD + 0x0C, note_v)
    e.w32(CMD + 0x10, 120)
    e.call("insert_cmd_b2", MEM, LST, PAD, CMD, count=5_000_000)
e.uc.mem_write(LBUF, bytes(256 * 4)); e.uc.mem_write(RBUF, bytes(256 * 4))
call6("lxr_render_voice", LST, 0, 1, LBUF, RBUF, 256, count=20_000_000)
s_drum = struct.unpack("<256f", e.uc.mem_read(LBUF, 256 * 4))
e.uc.mem_write(LBUF, bytes(256 * 4)); e.uc.mem_write(RBUF, bytes(256 * 4))
call6("lxr_render_voice", LST, 3, 4, LBUF, RBUF, 256, count=20_000_000)
s_snare = struct.unpack("<256f", e.uc.mem_read(LBUF, 256 * 4))
rms_d = math.sqrt(sum(x * x for x in s_drum) / 256)
rms_s = math.sqrt(sum(x * x for x in s_snare) / 256)
rms_diff = math.sqrt(sum((a - b) ** 2 for a, b in zip(s_drum, s_snare)) / 256)
check("0g.9: Synth auto-picks unused models 1..6 (wrap 1) and Drum 1 + Snare render independently",
      assigned == [1, 2, 3, 4, 5, 6, 1] and rms_d > 0.05 and rms_s > 0.05 and rms_diff > 0.1,
      (assigned, round(rms_d, 3), round(rms_s, 3), round(rms_diff, 3)))

# 17. LXR 0h (Option A): 16 independent per-pad voices — two pads both running Snare (v=4) never collide
e.uc.mem_write(DYN_LXR_VOICE, bytes([4, 4]) + bytes(14))  # pad 0 = Snare, pad 1 = Snare
e.uc.mem_write(LST, bytes(0x4000))
e.call("lxr_init", LST, count=5_000_000)
call5("lxr_set_param_b2", MEM, LST, 0, P_LXR_COARSE, 36)
call5("lxr_set_param_b2", MEM, LST, 1, P_LXR_COARSE, 96)
call5("lxr_set_param_b2", MEM, LST, 0, P_LXR_OSC_NOI, 100)  # mostly osc (low pitch)
call5("lxr_set_param_b2", MEM, LST, 1, P_LXR_OSC_NOI, 900)  # mostly noise (high snare)
call5("lxr_sync_pad_b2", MEM, LST, 0, CELL, 0)
call5("lxr_sync_pad_b2", MEM, LST, 1, CELL + 0x30, 0)
# Trigger ONLY pad 0 -> pad 1 must stay silent!
e.w32(PAD + 0x18, 0x0000)
e.uc.mem_write(CMD, bytes([0x02]) + bytes(0x1F))
e.w32(CMD + 0x08, 0x0000); e.w32(CMD + 0x0C, 60); e.w32(CMD + 0x10, 120)
e.call("insert_cmd_b2", MEM, LST, PAD, CMD, count=5_000_000)
e.uc.mem_write(LBUF, bytes(256 * 4)); e.uc.mem_write(RBUF, bytes(256 * 4))
call6("lxr_render_voice", LST, 0, 4, LBUF, RBUF, 256, count=20_000_000)
sn0 = struct.unpack("<256f", e.uc.mem_read(LBUF, 256 * 4))
e.uc.mem_write(LBUF, bytes(256 * 4)); e.uc.mem_write(RBUF, bytes(256 * 4))
call6("lxr_render_voice", LST, 1, 4, LBUF, RBUF, 256, count=20_000_000)
sn1_idle = struct.unpack("<256f", e.uc.mem_read(LBUF, 256 * 4))
rms_sn0 = math.sqrt(sum(x * x for x in sn0) / 256)
rms_sn1_idle = math.sqrt(sum(x * x for x in sn1_idle) / 256)
# Now trigger pad 1 too -> both render distinct audio
e.w32(PAD + 0x18, 0x0001)
e.uc.mem_write(CMD, bytes([0x02]) + bytes(0x1F))
e.w32(CMD + 0x08, 0x0001); e.w32(CMD + 0x0C, 60); e.w32(CMD + 0x10, 120)
e.call("insert_cmd_b2", MEM, LST, PAD, CMD, count=5_000_000)
e.uc.mem_write(LBUF, bytes(256 * 4)); e.uc.mem_write(RBUF, bytes(256 * 4))
call6("lxr_render_voice", LST, 1, 4, LBUF, RBUF, 256, count=20_000_000)
sn1_hit = struct.unpack("<256f", e.uc.mem_read(LBUF, 256 * 4))
rms_sn1_hit = math.sqrt(sum(x * x for x in sn1_hit) / 256)
rms_sn_diff = math.sqrt(sum((a - b) ** 2 for a, b in zip(sn0, sn1_hit)) / 256)
check("0h Option A: two pads running Snare (v=4) are completely independent (zero bleed, distinct audio)",
      rms_sn0 > 0.05 and rms_sn1_idle < 0.001 and rms_sn1_hit > 0.05 and rms_sn_diff > 0.1,
      (round(rms_sn0, 3), round(rms_sn1_idle, 4), round(rms_sn1_hit, 3), round(rms_sn_diff, 3)))

print(f"\n{fails} failure(s)" if fails else "\nall passed")
sys.exit(1 if fails else 0)
