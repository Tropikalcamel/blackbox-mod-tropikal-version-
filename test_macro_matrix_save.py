"""Macro Matrix preset.xml save/load round-trip regression tests (Option A).

Tests real savexml + real stock loader FUN_08096ad8 (with macro_xml_load_hook -> macro_load_xml_b2):
  - Save/load round-trip for SEQ CC and FX1/FX2 (positive and negative amounts)
  - cc_last reset to -1 and fx_dirty_mask preservation on reload
  - Loading an old preset without <macromatrix> clears previous slots
  - Command gating: cmd 0x15 (New Preset) does not leak <macromatrix>;
    cmd 0x20/0x21 (Save/Save As) emit <macromatrix>;
    cmd 0x23/0x24 (Pack/Clean) do not overwrite live matrix on load
  - Malformed / out-of-range <mslot> attributes are ignored or clamped
  - Stock 3.1.9 loads our saved preset.xml cleanly
"""
import re
import struct
import sys

cut = open("test_savexml.py", encoding="utf-8").read().split("# " + "-" * 94 + " a heavy project")
assert len(cut) == 2, "test_savexml.py: the rig's end marker moved"
SRC = (cut[0]
       .replace("seqfix+fx2", "seqfix+seqmod+fx2")
       .replace("DATA, FIL, PATH, BUF = 0x24038000,", "DATA, FIL, PATH, BUF = 0x240218C8,"))


def make_rig(image=None):
    g = {"__name__": "rig"}
    s = SRC if image is None else re.sub(r'IMAGE = ".*"', f'IMAGE = "{image}"', SRC)
    exec(compile(s, "rig", "exec"), g)
    return g, g["Rig"]()


fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


SDRAM = 0xC0800000  # above Rig.boot()'s DATA permanent cell stores (~0xC0000000..0xC0100000), below heap (0xC1000000+)
MACRO_MAT_OFFSET = 0x56800 + 0x43F00
MM = SDRAM + MACRO_MAT_OFFSET
PRESETMGR_CMD = 0x2401F508 + 0x14

OLD = (b'<?xml version="1.0" encoding="UTF-8"?>\n<document><session version="2">'
       b'<cell type="song"><params globtempo="1234" swing="57"/></cell></session></document>')

g, r = make_rig()
e = r.e
e.w32(0x38800F70, SDRAM)
e.w32(0x38800F74, SDRAM ^ 0x5052534D)
e.stub(e.sym["b2_live"] & ~1, value=1)


def set_cmd(c):
    e.uc.mem_write(PRESETMGR_CMD, bytes([c]))


def write_slot(mac, slot, dst, num, amt):
    e.uc.mem_write(MM + 4 + (mac * 8 + slot) * 4, struct.pack("<BBh", dst, num, amt))


def read_slot(mac, slot):
    return struct.unpack("<BBh", bytes(e.uc.mem_read(MM + 4 + (mac * 8 + slot) * 4, 4)))


def read_cc_last(mac, slot):
    # offset: 4 (magic) + 256 (slots) + 128 (fx_mod) = 388
    return struct.unpack("<b", bytes(e.uc.mem_read(MM + 388 + mac * 8 + slot, 1)))[0]


# 1. Load base preset, populate slots, save under cmd 0x20 (Save)
set_cmd(0x22)
# The load hook must be patched in at 0x08097028 (build 0n5 saved <macromatrix> but had no hook: nothing came back).
_hw = struct.unpack("<HH", bytes(e.uc.mem_read(0x08097028, 4)))
_s, _i = (_hw[0] >> 10) & 1, _hw[0] & 0x3FF
_j1, _j2, _i2 = (_hw[1] >> 13) & 1, (_hw[1] >> 11) & 1, _hw[1] & 0x7FF
_off = ((_s << 24) | ((~(_j1 ^ _s) & 1) << 23) | ((~(_j2 ^ _s) & 1) << 22) | (_i << 12) | (_i2 << 1))
_off -= (1 << 25) if _s else 0
_tgt = (0x08097028 + 4 + _off) & ~1
check("load hook: BL at 0x08097028 targets macro_xml_load_hook",
      (_hw[0] & 0xF800) == 0xF000 and (_hw[1] & 0xD000) == 0xD000 and _tgt == (e.sym["macro_xml_load_hook"] & ~1),
      f"halfwords {_hw[0]:#06x} {_hw[1]:#06x}, target {_tgt:#x}")
check("base preset loads", r.load(OLD) == 1)
e.w32(MM, 0x4D4D4154)
write_slot(0, 0, 1, 74, 1000)     # M1 S0: SEQ 1 CC 74 +100%
write_slot(0, 1, 17, 2, -400)     # M1 S1: FX1 PAD 3 -40%
write_slot(7, 7, 18, 15, 500)     # M8 S7: FX2 PAD 16 +50%
e.uc.mem_write(MM + 388, b"\x40") # stale cc_last[0][0] = 64

set_cmd(0x20)
res, xml, heap, _ = r.save(e.sym["savexml"])
check("cmd 0x20 (Save) emits <macromatrix> with 0 heap", res == 1 and heap == 0 and b"<macromatrix>" in xml)

set_cmd(0x21)
res_as, xml_as, _, _ = r.save(e.sym["savexml"])
check("cmd 0x21 (Save As) emits <macromatrix>", res_as == 1 and b"<macromatrix>" in xml_as)

# 2. cmd 0x15 (New Preset) must NOT leak live <macromatrix>
set_cmd(0x15)
res_new, xml_new, _, _ = r.save(e.sym["savexml"])
check("cmd 0x15 (New Preset) does NOT emit <macromatrix>", res_new == 1 and b"<macromatrix>" not in xml_new)

# 3. Clear SDRAM (simulating macro_stop) and reload under cmd 0x22 (Load Preset)
for i in range(8):
    for j in range(8):
        write_slot(i, j, 0, 0, 0)
set_cmd(0x22)
check("saved preset reloads under cmd 0x22", r.load(xml) == 1)
check("M1 S0 restored (SEQ 1 CC 74 +100%)", read_slot(0, 0) == (1, 74, 1000), read_slot(0, 0))
check("M1 S1 restored (FX1 PAD 3 -40%)", read_slot(0, 1) == (17, 2, -400), read_slot(0, 1))
check("M8 S7 restored (FX2 PAD 16 +50%)", read_slot(7, 7) == (18, 15, 500), read_slot(7, 7))
check("unused slot stays Off", read_slot(3, 4) == (0, 0, 0), read_slot(3, 4))
check("cc_last reset to -1 on reload", read_cc_last(0, 0) == -1, read_cc_last(0, 0))

# 4. cmd 0x23 (Pack) and cmd 0x24 (Clean) must NOT overwrite live matrix
for cmd, label in ((0x23, "Pack"), (0x24, "Clean")):
    set_cmd(cmd)
    check(f"cmd {cmd:#x} ({label}) loads OLD without clearing live matrix",
          r.load(OLD) == 1 and read_slot(0, 0) == (1, 74, 1000) and read_slot(7, 7) == (18, 15, 500),
          (read_slot(0, 0), read_slot(7, 7)))

# 5. Loading OLD under cmd 0x22 clears previous slots and marks active FX pads dirty
e.uc.mem_write(MM + 452, struct.pack("<HH", 0x0004, 0x0000))  # fx_active_mask = bit 2 (PAD 3), fx_dirty_mask = 0
set_cmd(0x22)
check("loading OLD preset under cmd 0x22 clears all slots",
      r.load(OLD) == 1 and read_slot(0, 0) == (0, 0, 0) and read_slot(0, 1) == (0, 0, 0) and read_slot(7, 7) == (0, 0, 0))
act, dirty = struct.unpack("<HH", bytes(e.uc.mem_read(MM + 452, 4)))
check("loading OLD preset moves fx_active_mask into fx_dirty_mask", act == 0 and dirty == 0x0004, (hex(act), hex(dirty)))

# 6. Clamping & malformed <mslot> handling
BAD = (b'<?xml version="1.0" encoding="UTF-8"?>\n<document><session version="2">'
       b'<cell type="song"><params globtempo="1200"/></cell>'
       b'<macromatrix>'
       b'<mslot m="0" s="0" d="1" n="200" a="-500"/>'   # SEQ CC: n->127, a->0
       b'<mslot m="0" s="1" d="17" n="99" a="-2500"/>'  # FX1: n->15, a->-1000
       b'<mslot m="9" s="0" d="1" n="1" a="500"/>'      # bad m: ignored
       b'<mslot m="0" s="2" d="99" n="1" a="500"/>'     # bad d: ignored
       b'<mslot m="0" s="3" d="1"/>'                    # missing n/a: ignored
       b'</macromatrix></session></document>')
set_cmd(0x22)
check("malformed/out-of-range XML loads cleanly", r.load(BAD) == 1)
check("SEQ CC num/amt clamped (127, 0)", read_slot(0, 0) == (1, 127, 0), read_slot(0, 0))
check("FX1 pad/amt clamped (15, -1000)", read_slot(0, 1) == (17, 15, -1000), read_slot(0, 1))
check("bad d and missing attrs ignored", read_slot(0, 2) == (0, 0, 0) and read_slot(0, 3) == (0, 0, 0))

# 7. Stock 3.1.9 loads our saved preset.xml cleanly
gs, rs = make_rig("firmware/BLACKBOX-3.1.9.bin")
check("stock 3.1.9 loads our preset.xml cleanly", rs.load(xml) == 1)
sres, sxml, _, _ = rs.save(0x08096754)
check("stock 3.1.9 re-saves cleanly without <macromatrix>", sres == 1 and b"macromatrix" not in sxml)

print(f"{fails} failed")
sys.exit(1 if fails else 0)
