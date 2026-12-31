"""Emulator regression tests for the 3-row 8x12 Pad Mod popup (padmod.c / padmod2.c)."""
import struct
from pathlib import Path
import unicorn.arm_const as ac
from emu import Emu

BIN = Path("out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin")
ELF = Path("out/cave.elf")
B2  = Path("out/bank2.bin")

APP  = 0x24020088
MEM  = 0xC0900000
VIEW = 0xC0A00000
PADMOD_OFF = 0x56800 + 0x43E00
KEYS_OFF   = 0x56800 + 0x44110


def test_unit_logic():
    e = Emu(str(BIN), str(ELF), align_check=True)
    e.uc.mem_map(0xC0800000, 0x400000)
    e.uc.mem_write(0x08100000, B2.read_bytes())

    now = [1000]
    def set_r0(v): e.uc.reg_write(ac.UC_ARM_REG_R0, v & 0xFFFFFFFF)

    e.stub(0x08088D20, lambda: set_r0(now[0]))
    e.uc.mem_write(APP + 0x8CC6, b"\x01")     # stock: the selected setting can be modulated
    e.stub(0x080B886C, lambda: set_r0(0x02))  # selected_param = 2 (Level)

    # Simulated 3 mod slots: slot 0 = LFO (4) +450, slot 1 = VEL (0xd) +200, slot 2 = None (0) 0
    slots = {0: (450, 4), 1: (200, 0xD), 2: (0, 0)}
    def mod_read():
        slot = e.arg(3)
        out = e.r32(e.uc.reg_read(ac.UC_ARM_REG_SP))
        amt, src = slots.get(slot, (0, 0))
        e.uc.mem_write(out, struct.pack("<iHHhH", amt, src, 2, slot, 0))
        set_r0(1 if src else 0)
    e.stub(0x0809A518, mod_read)

    posted = []
    def post():
        m = e.arg(1)
        mtype = struct.unpack("<H", e.uc.mem_read(m, 2))[0]
        cell  = struct.unpack("<H", e.uc.mem_read(m + 8, 2))[0]
        w6    = struct.unpack("<I", e.uc.mem_read(m + 12, 4))[0]
        w8    = struct.unpack("<I", e.uc.mem_read(m + 16, 4))[0]
        # Stock APP 0x71 (@0x0809a5f0): high 16 bits = field_id ('R'/'S'), low 16 bits = signed val
        val = struct.unpack("<h", struct.pack("<H", w8 & 0xFFFF))[0]
        posted.append((mtype, cell, w6 >> 16, w6 & 0xFFFF, w8 >> 16, val))
        set_r0(0)
    e.stub(0x080AED14, post)

    labels = {}
    e.stub(0x080BD2E4, lambda: None)
    e.stub(0x080BD5B8, lambda: None)
    e.stub(0x080BD24C, lambda: None)
    e.stub(0x080AEC44, lambda: None)
    e.stub(0x080AEC90, lambda: None)
    e.stub(0x080A3E00, lambda: None)
    def set_lbl():
        labels[e.arg(0)] = e.cstr(e.arg(1))
    e.stub(0x080A3DEC, set_lbl)

    # Regression test (SONG 0l1): poison uninitialized ks->view with 0xDEADBEEF while ks->magic == 0
    e.uc.mem_write(MEM + KEYS_OFF, struct.pack("<II", 0, 0xDEADBEEF))
    removed_parents = []
    e.stub(0x080AEC62, lambda: removed_parents.append(e.arg(0)))

    e.uc.mem_write(APP + 0x14, struct.pack("<H", 0x0100))

    # 1. Tick PadView so seen = 1000; INFO opens popup
    e.call("padmod2_tick", MEM, VIEW)
    e.call("padmod2_key", MEM, 0x0C)
    assert e.uc.reg_read(ac.UC_ARM_REG_R0) == 1
    e.call("padmod2_tick", MEM, VIEW)
    assert 0xDEADBEEF not in removed_parents, f"fw_remove called on uninit ks->view ({removed_parents})"
    assert e.uc.mem_read(MEM + PADMOD_OFF + 8, 1)[0] == 1, "popup did not open on INFO"

    vals = list(labels.values())
    assert "1: LFO      +45%" in vals, f"missing slot 1 label: {vals}"
    assert "2: VEL      +20%" in vals, f"missing slot 2 label: {vals}"
    assert "3: None       0%" in vals, f"missing slot 3 label: {vals}"

    # 2. Knobs arrive via padmod2_note (vtable[13], msg[6]=knob, msg[8]=counts) and return 0 (consumed)
    msg_buf = 0xC0B00000
    # Knob 2 (TR) +400 counts -> selects slot 1 (row 2)
    e.uc.mem_write(msg_buf, struct.pack("<HHHHHHhHh", 0x32, 0, 0, 0, 0, 0, 2, 0, 400))
    e.call("padmod2_note", MEM, VIEW, msg_buf)
    assert e.uc.reg_read(ac.UC_ARM_REG_R0) == 0, "TR knob not consumed by padmod2_note"
    assert e.uc.mem_read(MEM + PADMOD_OFF + 9, 1)[0] == 1, "TR knob did not select slot 1"

    # Knob 1 (BL) +400 counts -> increments Source on slot 1 from VEL(1) to KEY(2)
    e.uc.mem_write(msg_buf, struct.pack("<HHHHHHhHh", 0x32, 0, 0, 0, 0, 0, 1, 0, 400))
    e.call("padmod2_note", MEM, VIEW, msg_buf)
    assert posted[-1] == (0x71, 0x0100, 2, 1, 0x53, 2), f"bad BL source msg: {posted[-1]}"

    # Knob 3 (BR) +100 counts -> increments Amount on slot 1 from 200 to 210 (+21%)
    e.uc.mem_write(msg_buf, struct.pack("<HHHHHHhHh", 0x32, 0, 0, 0, 0, 0, 3, 0, 100))
    e.call("padmod2_note", MEM, VIEW, msg_buf)
    assert posted[-1] == (0x71, 0x0100, 2, 1, 0x52, 210), f"bad BR amount msg: {posted[-1]}"

    # 3. 0xd4 (PadView::note screen leave) closes popup cleanly
    e.uc.mem_write(msg_buf, struct.pack("<8H", 0xD4, 0, 0, 0, 0, 0, 0, 0))
    e.call("padmod2_note", MEM, VIEW, msg_buf)
    assert e.uc.mem_read(MEM + PADMOD_OFF + 8, 1)[0] == 0, "popup did not close on 0xd4"

    # 4. Reopen and close via second INFO
    e.call("padmod2_key", MEM, 0x8C)
    assert e.uc.reg_read(ac.UC_ARM_REG_R0) == 0, "0x8c must return 0 when closed"
    e.call("padmod2_key", MEM, 0x0C)
    e.call("padmod2_tick", MEM, VIEW)
    assert e.uc.mem_read(MEM + PADMOD_OFF + 8, 1)[0] == 1
    e.call("padmod2_key", MEM, 0x8C)
    assert e.uc.reg_read(ac.UC_ARM_REG_R0) == 1, "0x8c must return 1 when open"
    e.call("padmod2_tick", MEM, VIEW)
    assert e.uc.mem_read(MEM + PADMOD_OFF + 8, 1)[0] == 0, "popup did not close on 0x8c while open"
    e.call("padmod2_key", MEM, 0x0C)
    e.call("padmod2_tick", MEM, VIEW)
    assert e.uc.mem_read(MEM + PADMOD_OFF + 8, 1)[0] == 1
    e.call("padmod2_key", MEM, 0x0C)
    assert e.uc.reg_read(ac.UC_ARM_REG_R0) == 1
    e.call("padmod2_tick", MEM, VIEW)
    assert e.uc.mem_read(MEM + PADMOD_OFF + 8, 1)[0] == 0, "popup did not close on second INFO"


def test_real_gui_roundtrip():
    """Full PadView + KeysView + Menu::msg + APP 0x71 regression (Keys cycle, row tap, commit)."""
    e = Emu(str(BIN), str(ELF), align_check=True)
    uc = e.uc
    img = BIN.read_bytes()
    word = lambda a: struct.unpack_from("<I", img, a - 0x08040000)[0]

    data = img[0x080F1D80 - 0x08040000 : 0x080F1D80 - 0x08040000 + 0xF8]
    uc.mem_write(0x24000000, data)
    uc.mem_map(0x38800000, 0x1000)
    uc.mem_map(0x58024000, 0x1000)
    uc.mem_map(0x50003000, 0x1000)
    uc.mem_map(0xC0000000, 0x4000000)
    uc.mem_map(0x24100000, 0x100000)
    uc.mem_map(0x70000000, 0x40000)
    uc.mem_write(0x08100000, B2.read_bytes())

    uc.mem_write(0x2400008C, struct.pack("<I", 0xC0000000))
    uc.mem_write(0x24000088, struct.pack("<I", 0xC4000000))
    e.stub(0x0806AA80)
    e.call("master_alloc", 0x24070000, 128)
    e.meter_up()

    GUI = 0x24100000
    PADVIEW = GUI + 0x732D8
    KEYSVIEW = GUI + 0x6EBE8
    uc.mem_write(0x24002E6C, struct.pack("<I", GUI))
    uc.mem_write(0x2401F1A4, struct.pack("<I", 1000))
    e.stub(0x08088D20, lambda: uc.reg_write(ac.UC_ARM_REG_R0, 1000))
    e.stub(0x0804C9D8, lambda: uc.mem_write(e.arg(0), struct.pack("<iii", 0, 0, -100)))
    e.stub(0x0804C6D4)
    e.stub(0x080B5758)

    CANVAS, CTX, BUF = 0x70000000, 0x70000100, 0x70001000
    uc.mem_write(CANVAS, struct.pack("<IHHBB", BUF, 320, 240, 5, 1) + bytes(6))
    uc.mem_write(CTX, bytes([1, 1, 0, 0]) + struct.pack("<I", CANVAS))
    e.stub(0x08041C68)

    e.call(word(0x080CAB64), count=50_000_000)
    REG_CTX = struct.unpack_from("<I", img, 0x08097820 - 0x08040000)[0]
    e.call(0x0808C158, REG_CTX, count=200_000_000)

    PAD0 = APP + 0x1840
    e.call(0x08090298, PAD0, count=200_000_000)
    uc.mem_write(0x24071000, struct.pack("<I", 0x16))
    e.call(0x08094A1C, PAD0, 0x24071000)
    e.call(0x0804604A, PAD0 + 0x18)
    uc.mem_write(PAD0 + 0x10, struct.pack("<II", 0x2407B000, 0))

    e.call(0x080AE1A0, KEYSVIEW, count=200_000_000)
    e.call(0x080AD978, KEYSVIEW, count=200_000_000)
    e.call(0x080B8C0C, PADVIEW, count=200_000_000)
    uc.mem_write(APP + 0x14, struct.pack("<H", 0x0000))
    uc.mem_write(APP + 0x8CC6, b"\x01")
    uc.mem_write(APP + 0x8CA4, b"\x18")
    uc.mem_write(PADVIEW + 0xD814, struct.pack("<H", 0x0000))
    uc.mem_write(PADVIEW + 0xF6CC, struct.pack("<i", 0))

    KTICK = word(0x080F0978)
    KDRAW = word(0x080F0978 + 4)
    PTICK = word(0x080F1284)
    PNOTE = word(0x080F1284 + 13 * 4)
    PM  = 0xC0000000 + (0x43E00 - 0x37700)
    KS  = 0xC0000000 + (0x44110 - 0x37700)
    BOX = KS + 0x2FC

    # Keys visit first (initializes KeyStrip widgets on KEYSVIEW)
    e.call(KTICK, KEYSVIEW, 0x2407F000, count=10_000_000)
    e.call(KDRAW, KEYSVIEW, CTX, count=20_000_000)

    # Open PadMod on PadView
    e.call(0x080B892C, PADVIEW, count=10_000_000)
    e.call(PTICK, PADVIEW, 0x2407F000, count=10_000_000)
    e.call("insert_info", APP, count=10_000_000)
    e.call(PTICK, PADVIEW, 0x2407F000, count=10_000_000)
    assert uc.mem_read(PM + 8, 1)[0] == 1
    assert struct.unpack("<I", uc.mem_read(KS, 4))[0] == 0x4B535431, "PadMod clobbered ks->magic"

    # Real Menu::msg -> fw_post row tap selects row 1 without hiding box
    MSG = 0x2407E000
    uc.mem_write(MSG, struct.pack("<8H", 2, 0, 0, 0, 0, 0, 0x821, 0))
    e.call(0x080AED15, BOX + 0x34 + 0xA0, MSG, count=10_000_000)
    assert uc.mem_read(BOX + 0x30, 1)[0] == 0, "Menu::msg hid popup on row tap"
    assert uc.mem_read(PM + 9, 1)[0] == 1, "row tap did not select row 1"

    # Real APP 0x71 commit round-trip: set slot 1 = ENV2 (idx 13), amt -25% (-250)
    posts = []
    e.stub(0x080AED14, lambda: posts.append(bytes(uc.mem_read(e.arg(1), 24))))
    uc.mem_write(MSG, struct.pack("<HHHHHHhHh", 0x32, 0, 0, 0, 0, 0, 1, 0, 13 * 400))
    e.call(PNOTE, PADVIEW, MSG, count=10_000_000)
    uc.mem_write(MSG, posts[-1])
    e.call(0x0809A5AD, APP, MSG, count=10_000_000)
    posts.clear()
    uc.mem_write(MSG, struct.pack("<HHHHHHhHh", 0x32, 0, 0, 0, 0, 0, 3, 0, -25 * 100))
    e.call(PNOTE, PADVIEW, MSG, count=10_000_000)
    uc.mem_write(MSG, posts[-1])
    e.call(0x0809A5AD, APP, MSG, count=10_000_000)

    # Close via 0xd4, reopen, verify read_slots matches real PAD0 mod array
    uc.mem_write(MSG, struct.pack("<8H", 0xD4, 0, 0, 0, 0, 0, 0, 0))
    e.call(PNOTE, PADVIEW, MSG, count=10_000_000)
    e.call("insert_info", APP, count=10_000_000)
    e.call(PTICK, PADVIEW, 0x2407F000, count=10_000_000)
    assert uc.mem_read(PM + 0x1C + 1, 1)[0] == 13
    assert struct.unpack("<h", uc.mem_read(PM + 0x20 + 2, 2))[0] == -250

    # Bug 2 regression: INFO closes popup even when APP_CAN_MOD=0 and selected knob is not modulatable
    uc.mem_write(APP + 0x8CC6, b"\x00")
    e.call("insert_info", APP, count=10_000_000)
    assert uc.reg_read(ac.UC_ARM_REG_R0) == 0, "insert_info must consume INFO while popup is open"
    e.call(PTICK, PADVIEW, 0x2407F000, count=10_000_000)
    assert uc.mem_read(PM + 8, 1)[0] == 0, "popup did not close on INFO when APP_CAN_MOD=0"
    uc.mem_write(APP + 0x8CC6, b"\x01")
    e.call("insert_info", APP, count=10_000_000)
    e.call(PTICK, PADVIEW, 0x2407F000, count=10_000_000)
    assert uc.mem_read(PM + 8, 1)[0] == 1

    # Return directly to Keys (while PadMod is still open!) -> no KEYSVIEW cycle, KDRAW returns
    e.call(KTICK, KEYSVIEW, 0x2407F000, count=10_000_000)
    e.call(KDRAW, KEYSVIEW, CTX, count=20_000_000)
    e.call(PTICK, PADVIEW, 0x2407F000, count=10_000_000)
    assert uc.mem_read(PM + 8, 1)[0] == 0, "PadMod did not auto-close when Keys reclaimed box"


def main():
    test_unit_logic()
    test_real_gui_roundtrip()
    print("ALL PADMOD TESTS PASSED")


if __name__ == "__main__":
    main()
