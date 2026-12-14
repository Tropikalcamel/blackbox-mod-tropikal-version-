#!/usr/bin/env python3
"""Regression tests for Song screen bottom strip, double-tap Rename, overlay hiding,
Section INFO polyrhythm snapping (song2_sec_set / song2_sec_ticks), present BPM default
(song2_rows_fix), GUI_PTR address & scene title + N:D ticker + GUI BPM glide (song_title_fix)."""
import struct
from pathlib import Path
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_S0

from emu import Emu

ROOT = Path(__file__).resolve().parent
BIN = ROOT / "out" / "solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave" / "BLACKBOX.bin"
ELF = ROOT / "out" / "cave.elf"

MEM = 0xD0100000
VIEW = 0xD0200000
ROW = 0xD0220000
PT = 0xD0230000
MSG = 0xD0230100
INFO = 0xD0230200
BUF = 0xD0230400

SONG_OFF = 0x56800 + 0x41D10
INIT_MAGIC = 0x42504D31
STRIP_MAGIC = 0x534E4731


def zero(e, addr, size):
    e.uc.mem_write(addr, b"\x00" * size)


def w8(e, addr, v):
    e.uc.mem_write(addr, struct.pack("<B", v))


def w16(e, addr, v):
    e.uc.mem_write(addr, struct.pack("<H", v))


def w32(e, addr, v):
    e.uc.mem_write(addr, struct.pack("<I", v))


def r32(e, addr):
    return struct.unpack("<I", e.uc.mem_read(addr, 4))[0]


def make_emu():
    e = Emu(str(BIN), str(ELF))
    try:
        e.uc.mem_map(0xD0000000, 4 * 1024 * 1024)
    except Exception:
        pass
    zero(e, MEM, 0xA0000)
    zero(e, VIEW, 0x13000)
    zero(e, ROW, 0x800)
    zero(e, PT, 0x40)
    zero(e, MSG, 0x40)
    zero(e, INFO, 0x80)
    zero(e, BUF, 0x200)
    return e


def call_r0(e, target, *args):
    e.call(target, *args)
    return e.uc.reg_read(UC_ARM_REG_R0)


def test_sec_ticks(e):
    assert call_r0(e, "song2_sec_ticks", 4, 5, 0, 1) == 0
    assert call_r0(e, "song2_sec_ticks", 4, 5, 60, 1) == 72000
    assert call_r0(e, "song2_sec_ticks", 5, 4, 60, 1) == 46080
    assert call_r0(e, "song2_sec_ticks", 1, 1, 16, 2) == 30720
    print("PASS: song2_sec_ticks")


def call_bpm_step(e, mem, cur_bpm, target_bpm, glide_mode, n_frames):
    e.uc.reg_write(UC_ARM_REG_S0, struct.unpack("<I", struct.pack("<f", cur_bpm))[0])
    e.call("song2_bpm_step", mem, target_bpm, glide_mode, n_frames)
    raw = e.uc.reg_read(UC_ARM_REG_S0)
    return struct.unpack("<f", struct.pack("<I", raw))[0]


def test_bpm_step(e):
    zero(e, MEM + SONG_OFF, 0x400)
    out = call_bpm_step(e, MEM, 120.0, 0, 2, 128)
    assert abs(out - 120.0) < 0.01, f"expected 120.0, got {out}"
    out = call_bpm_step(e, MEM, 120.0, 145, 0, 128)
    assert abs(out - 145.0) < 0.01, f"expected 145.0, got {out}"
    zero(e, MEM + SONG_OFF, 0x400)
    mid = call_bpm_step(e, MEM, 120.0, 160, 2, 48000)
    assert abs(mid - 140.0) < 0.5, f"expected ~140.0 halfway, got {mid}"
    end = call_bpm_step(e, MEM, mid, 160, 2, 48000)
    assert abs(end - 160.0) < 0.01, f"expected 160.0 at end, got {end}"
    print("PASS: song2_bpm_step")


def test_strip_and_rename(e):
    zero(e, MEM + SONG_OFF, 0x400)
    dispatched = []
    now_ms = [1000]

    e.stub(0x080C3540, lambda: dispatched.append(struct.unpack("<H", e.uc.mem_read(e.uc.reg_read(UC_ARM_REG_R1) + 12, 2))[0]), value=0)
    e.stubs[e.sym["strip2_now"]] = lambda: e.ret(now_ms[0])
    e.stub(e.sym["strip2_label"], value=0)
    e.stub(e.sym["strip2_pressed"], value=0)
    e.stub(e.sym["strip2_hide_all"], value=0)

    w32(e, MEM + SONG_OFF + 0, INIT_MAGIC)
    w32(e, MEM + SONG_OFF + 4, STRIP_MAGIC)
    w32(e, MEM + SONG_OFF + 8, VIEW)        # s->view = VIEW

    def send_btn(btn_id):
        w16(e, MSG + 0, 2)
        w32(e, MSG + 12, btn_id)
        return call_r0(e, "song2_msg", MEM, VIEW, MSG)

    assert send_btn(0x810) == 0 and dispatched[-1] == 0x112
    assert send_btn(0x811) == 0 and dispatched[-1] == 0x10E
    now_ms[0] = 1600
    assert send_btn(0x811) == 0 and dispatched[-1] == 0x10F
    # Clear: short tap -> 0x110 (Clear); long press (>= 450ms) -> 0x111 (Delete)
    w16(e, MSG + 0, 1); w32(e, MSG + 12, 0x812); now_ms[0] = 1700
    call_r0(e, "song2_msg", MEM, VIEW, MSG)
    now_ms[0] = 1800
    assert send_btn(0x812) == 0 and dispatched[-1] == 0x110
    w16(e, MSG + 0, 1); w32(e, MSG + 12, 0x812); now_ms[0] = 2000
    call_r0(e, "song2_msg", MEM, VIEW, MSG)
    now_ms[0] = 2600
    assert send_btn(0x812) == 0 and dispatched[-1] == 0x111
    assert send_btn(0x813) == 0 and dispatched[-1] == 0x114

    # Overlay hiding: Edit (mode 1), Sequences (mode 2), Pads (mode 3) hide strip; normal (mode 0) shows strip
    for mode in (1, 2, 3):
        w8(e, VIEW + 0x12194, mode)
        e.call("song2_sync_vis", MEM, VIEW)
        assert e.uc.mem_read(MEM + SONG_OFF + 13, 1)[0] == 1, f"mode {mode} should hide strip"
    w8(e, VIEW + 0x12194, 0)
    e.call("song2_sync_vis", MEM, VIEW)
    assert e.uc.mem_read(MEM + SONG_OFF + 13, 1)[0] == 0

    dispatched.clear()
    w32(e, ROW + 0x7A0, 0)
    w32(e, PT + 0, 40)
    w32(e, PT + 4, 15)
    now_ms[0] = 3000
    e.call("song2_row_down", MEM, ROW, PT)
    assert dispatched == []
    now_ms[0] = 3250
    e.call("song2_row_down", MEM, ROW, PT)
    assert dispatched == [0x113], f"expected [0x113], got {dispatched}"

    dispatched.clear()
    w32(e, PT + 0, 180)
    now_ms[0] = 4000
    e.call("song2_row_down", MEM, ROW, PT)
    now_ms[0] = 4200
    e.call("song2_row_down", MEM, ROW, PT)
    assert dispatched == []
    print("PASS: song2_msg, overlay hiding & song2_row_down")


def test_sec_set_rows_and_title(e):
    # 1. song2_sec_set: Ratio D=6, N=8 -> unit=3; Duration 4 snaps to 6 on up-step, rebuilds timeline
    store = {0x166: 6, 0x16B: 8, 0x1F0: 3, 0x84: 132, 0xC1: 2, 0x1F3: 150, 0x1F2: 0}
    rebuilt = [0]
    sent = []

    e.stubs[0x08093E9C] = lambda: e.ret(store.get(e.uc.reg_read(UC_ARM_REG_R1), 0))
    def stub_set():
        store[e.uc.reg_read(UC_ARM_REG_R1)] = e.uc.reg_read(UC_ARM_REG_R2)
        e.ret(0)
    e.stubs[0x08093ECC] = stub_set
    e.stubs[0x0809C2C8] = lambda: (rebuilt.__setitem__(0, rebuilt[0] + 1), e.ret(0))
    e.stubs[0x0804C59C] = lambda: (sent.append((e.uc.reg_read(UC_ARM_REG_R1), e.uc.reg_read(UC_ARM_REG_R2), e.uc.reg_read(UC_ARM_REG_R3))), e.ret(0))

    e.call("song2_sec_set", 0xD0250000, 0x1F0, 4)
    assert store[0x1F0] == 6 and rebuilt[0] == 1, f"expected dur=6 rebuilt=1, got {store[0x1F0]} {rebuilt[0]}"

    # 2. song2_rows_fix: P_SEC_BPM (0x1f3) == 0 -> replaced with present BPM (132)
    w32(e, BUF + 0, 2)
    w16(e, BUF + 4, 0x1F0); w32(e, BUF + 12, 6)
    w16(e, BUF + 16, 0x1F3); w32(e, BUF + 24, 0)
    e.call("song2_rows_fix", 0x24020088, BUF)
    assert r32(e, BUF + 24) == 132, f"expected BPM row 132, got {r32(e, BUF + 24)}"

    # 3. song_title_fix regression: MUST read GUI_PTR at 0x24002e6c (NOT 0x240200b8!),
    #    must initialize from garbage SDRAM (word 0 cleared by master_alloc), and drive 0x10400/0x84 BPM.
    e.uc.mem_write(MEM + SONG_OFF, b"\xAA" * 0x400)
    w32(e, MEM + SONG_OFF, 0)   # master_alloc clears only word 0
    e.stubs[e.sym["master_block"]] = lambda: e.ret(MEM)
    e.stubs[e.sym["b2_live"]] = lambda: e.ret(1)
    e.stubs[0x0809B798] = lambda: e.ret(1)      # song mode on
    e.stubs[0x0804CA98] = lambda: e.ret(1)      # playing
    e.stubs[0x0804CA68] = lambda: (e.uc.mem_write(e.uc.reg_read(UC_ARM_REG_R0), struct.pack("<q", 960 * 8)), e.ret(0))

    # Put garbage at wrong address 0x240200b8 (must NOT be read!) and valid GUI ptr (0) at 0x24002e6c
    w32(e, 0x240200B8, 0xDEADBEEF)
    w32(e, 0x24002E6C, 0)
    w8(e, 0x24020088 + 0x8CA4, 0x2D)  # SCR_SONG
    w32(e, 0x24020088 + 0x20, 0)      # active section 0
    e.uc.mem_write(0x24020088 + 0xEAB0, struct.pack("<q", 0))

    e.call("song_title_fix", 0x24020088, INFO)
    # BPM 150 with glide Off must have been sent via 0x10400 / 0x84!
    assert (0x10400, 0x84, 150) in sent, f"expected BPM 150 sent via 0x10400/0x84, got {sent}"
    assert store[0x84] == 150
    # N:D ticker (D=6, N=8, rel=7680 ticks -> beats=7680*6/(960*8)=6 -> bar=1, beat=0)
    bar = r32(e, INFO + 0)
    beat = r32(e, INFO + 4)
    assert (bar, beat) == (1, 0), f"expected bar=1 beat=0, got {(bar, beat)}"
    print("PASS: song2_sec_set, song2_rows_fix, song_title_fix (GUI_PTR 0x24002e6c, ticker, BPM)")


def test_real_songview_hittest():
    """Regression test for SONG 0e Clear/Copy hit-test bug:
    ScrollContainer::hit_test checks hidden SectionRow mini-grids (x=120..221, y=-18..30),
    so strip buttons must be in front (strip_front) in mode 0 and hidden in modes 1/2/3."""
    e = Emu(str(BIN), str(ELF))
    img = (ROOT / "firmware" / "BLACKBOX-3.1.9.bin").read_bytes()
    DATA_SRC, DATA_LEN = 0x080F1D80, 0xF8
    e.uc.mem_write(0x24000000, img[DATA_SRC - 0x08040000: DATA_SRC - 0x08040000 + DATA_LEN])
    GUI, GMEM = 0x24100000, 0x24200000
    e.uc.mem_map(GUI, 0x90000)
    e.uc.mem_map(GMEM, 0x100000)
    w32(e, 0x2400008C, 0x24060000)
    w32(e, 0x24000088, 0x24078000)
    reg_tbl = struct.unpack_from("<I", img, 0x08097820 - 0x08040000)[0]
    e.uc.mem_map(0x38800000, 0x1000)
    e.stub(e.sym["bkp_enable"], value=0)
    e.call(0x0808C158, reg_tbl, count=200_000_000)
    sv = GUI + 0x59008

    now_ms = [1000]
    e.stubs[0x08088D20] = lambda: e.ret(now_ms[0])
    e.stub(0x08099504, value=0)
    e.stub(0x0809BB24, value=0)
    e.stub(0x08097884, value=0)
    posted = []
    def post_hook():
        m = e.uc.reg_read(UC_ARM_REG_R1)
        raw = bytes(e.uc.mem_read(m, 24))
        posted.append((struct.unpack_from("<H", raw, 0)[0], struct.unpack_from("<I", raw, 12)[0], raw))
        e.ret(0)
    e.stubs[0x080AED14] = post_hook

    e.call(0x080C2980, sv, count=200_000_000)
    w32(e, sv + 0x12184, 5)
    w32(e, sv + 0x12180, 1)
    e.call("song2_tick", GMEM, sv, count=200_000_000)

    pt, out_w, msg_buf = 0x24077000, 0x24077010, 0x24077100
    for expected_id, x in ((0x810, 40), (0x811, 120), (0x812, 200), (0x813, 280)):
        e.uc.mem_write(pt, struct.pack("<2i", x, 16))
        w32(e, out_w, 0)
        e.call(0x080AEB5E, sv, pt, out_w, count=50_000_000)
        hit = r32(e, out_w)
        assert hit and r32(e, hit + 0x14) == expected_id, (
            f"x={x}: expected widget id {expected_id:#x}, got hit={hit:#x} id={r32(e, hit + 0x14) if hit else 0:#x}"
        )

    # Full touch_down + touch_up on Clear (200, 16): short tap -> 0x110, long press -> 0x111
    def real_tap(x, y, hold_ms):
        e.uc.mem_write(pt, struct.pack("<2i", x, y))
        w32(e, out_w, 0)
        e.call(0x080AEB5E, sv, pt, out_w, count=50_000_000)
        w = r32(e, out_w)
        vt = r32(e, w)
        posted.clear()
        e.call(r32(e, vt + 0x10) & ~1, w, pt, 0, 0, count=50_000_000)
        e.uc.mem_write(msg_buf, posted[-1][2])
        posted.clear()
        e.call("song2_msg", GMEM, sv, msg_buf, count=50_000_000)
        now_ms[0] += hold_ms
        posted.clear()
        e.call(r32(e, vt + 0x18) & ~1, w, pt, 0, 0, count=50_000_000)
        e.uc.mem_write(msg_buf, posted[-1][2])
        posted.clear()
        e.call("song2_msg", GMEM, sv, msg_buf, count=50_000_000)
        return [(a, b) for a, b, _ in posted]

    assert real_tap(200, 16, 100) == [(0x110, 1)], "short tap Clear must send 0x110 for selected section"
    now_ms[0] += 500
    assert real_tap(200, 16, 600) == [(0x111, 1)], "long press Clear must send 0x111 (Delete) for selected section"

    # Overlays (mode 1 Edit, mode 2 Sequences, mode 3 Pads) must hide strip so it never blocks touches
    for mode in (1, 2, 3):
        e.call(0x080C3348, sv, mode, count=50_000_000)
        e.call("song2_sync_vis", GMEM, sv, count=50_000_000)
        e.uc.mem_write(pt, struct.pack("<2i", 200, 16))
        w32(e, out_w, 0)
        e.call(0x080AEB5E, sv, pt, out_w, count=50_000_000)
        hit = r32(e, out_w)
        hid = r32(e, hit + 0x14) if hit else 0
        assert not (0x810 <= hid <= 0x813), f"mode {mode} hit-test at (200,16) hit strip button {hid:#x}!"
    print("PASS: real SongView hit-test (all 4 buttons + short Clear / long Delete + mode 1/2/3 hiding)")

    # SONG 0g checks: Edit button hidden, top 4 header buttons widened across 320px,
    # centered small-font Section INFO popup via INFO/BACK keys + knob scroll/edit
    e.call(0x080C3348, sv, 0, count=50_000_000)
    e.call("song2_sync_vis", GMEM, sv, count=50_000_000)
    assert e.uc.mem_read(sv + 0x105DC + 0x30, 1)[0] == 1, "Edit header button must be hidden"
    assert struct.unpack("<4i", e.uc.mem_read(sv + 0x1049C + 4, 16)) == (0, 182, 79, 38)
    assert struct.unpack("<4i", e.uc.mem_read(sv + 0x1053C + 4, 16)) == (80, 182, 79, 38)
    assert struct.unpack("<4i", e.uc.mem_read(sv + 0x103FC + 4, 16)) == (160, 182, 79, 38)
    assert struct.unpack("<4i", e.uc.mem_read(sv + 0x1035C + 4, 16)) == (240, 182, 80, 38)

    box = sv + 0x10B18
    assert e.uc.mem_read(box + 0x30, 1)[0] == 1, "INFO popup must start hidden"
    for i in range(6):
        lvt = r32(e, box + 0x34 + i * 0xA0 + 0x34)
        assert lvt >= 0x08100000, f"popup row {i} label vtable must be in Bank 2 (8x12 font), got {lvt:#x}"
        draw_fn = r32(e, lvt + 4)
        assert draw_fn >= 0x08100000 and (draw_fn & 1) == 1, f"popup row {i} draw fn must be Thumb in Bank 2, got {draw_fn:#x}"

    # Set up store stub for section 1 & global clock (132 BPM, 5 scenes)
    sec_store = {0xC3: 2, 0x166: 6, 0x16B: 8, 0x1F0: 0, 0x1F3: 0, 0x1F2: 0, 0x84: 132, 0xC1: 5}
    e.stubs[0x08093E9C] = lambda: e.ret(sec_store.get(e.uc.reg_read(UC_ARM_REG_R1), 0))
    w8(e, 0x24020088 + 0x8CA4, 0x2D)   # APP_SCREEN = SCR_SONG
    w32(e, sv + 0x12180, 1)            # selected section = 1

    # BACK while popup closed must pass through to stock (returns 0)
    e.call("song2_tick", GMEM, sv, count=50_000_000)
    assert call_r0(e, "song2_key", GMEM, 0x07) == 0, "BACK must not be eaten when popup is closed"

    # INFO opens popup on next song2_tick
    assert call_r0(e, "song2_key", GMEM, 0x0C) == 1, "INFO on SCR_SONG must be consumed"
    e.call("song2_tick", GMEM, sv, count=50_000_000)
    assert e.uc.mem_read(box + 0x30, 1)[0] == 0, "INFO popup must open"
    lbl0 = e.uc.mem_read(box + 0x34 + 0x34 + 0x31, 20).split(b"\0")[0].decode()
    lbl3 = e.uc.mem_read(box + 0x34 + 3 * 0xA0 + 0x34 + 0x31, 20).split(b"\0")[0].decode()
    lbl4 = e.uc.mem_read(box + 0x34 + 4 * 0xA0 + 0x34 + 0x31, 20).split(b"\0")[0].decode()
    assert lbl0 == "Play Count:      2", f"unexpected row 0: {lbl0!r}"
    assert lbl3 == "Duration:     Auto", f"unexpected row 3: {lbl3!r}"
    assert lbl4 == "BPM:           132", f"unexpected row 4: {lbl4!r}"

    # Verify the compiled Bank 2 8x12 label renderer actually draws pixels via stock 0x0808f158!
    e.uc.mem_map(0x70000000, 0x20000)
    canvas, ctx, fbuf = 0x70000000, 0x70000100, 0x70001000
    e.uc.mem_write(canvas, struct.pack("<IHHBB", fbuf, 320, 240, 5, 1) + bytes(6))
    e.uc.mem_write(ctx, bytes([1, 1, 0, 0]) + struct.pack("<I", canvas))
    lbl0_ptr = box + 0x34 + 0x34
    draw0 = r32(e, r32(e, lbl0_ptr) + 4) & ~1
    e.call(draw0, lbl0_ptr, ctx, count=20_000_000)
    drawn = sum(1 for b in e.uc.mem_read(fbuf, 320 * 240) if b != 0)
    assert drawn > 100, f"8x12 popup_label_draw rendered too few pixels: {drawn}"

    # Top knob (knob 2, +400) moves selection from row 0 to row 1 (Ratio D)
    def send_knob(knob, delta):
        e.uc.mem_write(msg_buf, b"\x00" * 24)
        w16(e, msg_buf + 0, 0x32)
        e.uc.mem_write(msg_buf + 12, struct.pack("<h", knob))
        e.uc.mem_write(msg_buf + 16, struct.pack("<h", delta))
        return call_r0(e, "song2_note", GMEM, sv, msg_buf)

    assert send_knob(2, 400) == 0
    assert e.uc.mem_read(GMEM + SONG_OFF + 15, 1)[0] == 1, "top knob must select row 1 (Ratio D)"

    # Bottom knob (knob 3, +400) increments Ratio D (6 -> 7) and posts 0x6e for cell 0x201, param 0x166
    posted.clear()
    assert send_knob(3, 400) == 0
    assert posted and posted[-1][0] == 0x6E, f"expected 0x6e edit post, got {posted}"
    m_cell = struct.unpack_from("<H", posted[-1][2], 8)[0]
    m_param, m_val = struct.unpack_from("<II", posted[-1][2], 12)
    assert (m_cell, m_param, m_val) == (0x201, 0x166, 7), f"unexpected 0x6e: {(hex(m_cell), hex(m_param), m_val)}"

    # Tap row 3 (Duration, id 0x817) selects row 3; knob 3 (+300) steps Auto -> 7 (unit for D=7,N=8 is 7)
    e.uc.mem_write(msg_buf, b"\x00" * 24)
    w16(e, msg_buf + 0, 2); w32(e, msg_buf + 12, 0x817)
    assert call_r0(e, "song2_msg", GMEM, sv, msg_buf) == 0
    assert e.uc.mem_read(GMEM + SONG_OFF + 15, 1)[0] == 3
    posted.clear()
    assert send_knob(3, 300) == 0
    m_param, m_val = struct.unpack_from("<II", posted[-1][2], 12)
    assert (m_param, m_val) == (0x1F0, 7), f"expected Duration snapped to 7, got {(hex(m_param), m_val)}"

    # Tap row 4 (BPM, id 0x818); knob 3 (+150) steps from present BPM 132 -> 133
    w16(e, msg_buf + 0, 2); w32(e, msg_buf + 12, 0x818)
    assert call_r0(e, "song2_msg", GMEM, sv, msg_buf) == 0
    posted.clear()
    assert send_knob(3, 150) == 0
    m_param, m_val = struct.unpack_from("<II", posted[-1][2], 12)
    assert (m_param, m_val) == (0x1F3, 133), f"expected BPM 133, got {(hex(m_param), m_val)}"

    # BACK closes popup on next song2_tick
    assert call_r0(e, "song2_key", GMEM, 0x07) == 1, "BACK while popup open must be consumed"
    e.call("song2_tick", GMEM, sv, count=50_000_000)
    assert e.uc.mem_read(box + 0x30, 1)[0] == 1, "BACK must close INFO popup"
    print("PASS: SONG 0g header cleanup & centered Section INFO popup (INFO/BACK, knobs, row tap, 0x6e)")


def main():
    e = make_emu()
    test_sec_ticks(e)
    test_bpm_step(e)
    test_strip_and_rename(e)
    test_sec_set_rows_and_title(e)
    test_real_songview_hittest()
    print("ALL SONGSTRIP TESTS PASSED")


if __name__ == "__main__":
    main()
