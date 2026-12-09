"""Run the patched image's solo code under Unicorn against a fake mixer view.

SEQ 0o: the Mixer's Solo moved to bank 2 (mix2.c) behind solo.c's stand-ins, and MIX goes Mixer -> Solo -> Mute ->
Outs -> Cue -> Mixer (Mute skipped under a solo set), with the strip Solo | Mute | Outs | Cue and knob 4 on Outs. Bank 2 (out/bank2.bin) and the SDRAM block are loaded so b2_live() says yes; the
last sections check the Cue page, the Mixer's cue dots, and stock's Mixer when bank 2 is not live.

Real firmware runs for: cell set-unmuted (0x080a4f10), view set-mode (0x080b5e44), cell set-mode.
Stubbed and recorded: post msg, hit-test, set-screen, fill, outline, original touch handlers.
"""
import struct
import subprocess
import sys

from unicorn import UC_ARCH_ARM, UC_HOOK_CODE, UC_MODE_THUMB, Uc
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP

BASE = 0x08040000
IMG = open("out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+fx2+munchi+master+fault+cave/BLACKBOX.bin", "rb").read()
SYM = {l.split()[2]: int(l.split()[0], 16) for l in subprocess.run(
    ["arm-none-eabi-nm", "out/cave.elf"], capture_output=True, text=True).stdout.splitlines()}

VIEW, APP, PT, STACK, RET = 0x24070000, 0x24060000, 0x24078000, 0x2407F000, 0x0807FFF0
STATE = 0x2405FF60

uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
uc.mem_map(0x08000000, 0x200000)
uc.mem_write(BASE, IMG)
uc.mem_map(0x24000000, 0x80000)
uc.mem_map(0x38800000, 0x1000)                    # backup SRAM + RCC: note repeat's state lookup (repeat.c, 3.3.w)
uc.mem_map(0x58024000, 0x1000)
uc.mem_write(RET, b"\x00\xbf\x00\xbf")
uc.mem_write(STATE, b"\xa5" * 64)  # uninitialised RAM: ensure() must cope
# bank 2: the payload this build linked. b2_live() (cpu.c: the pairing check, test_b2load.py / test_cpu.py) is stubbed
# below with B2_LIVE, so the stand-ins can be run both ways.
uc.mem_write(0x08100000, open("out/bank2.bin", "rb").read())
from unicorn.arm_const import UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC
uc.reg_write(UC_ARM_REG_C1_C0_2, 0xF << 20)            # FPU on (bank 2's code may use it)
uc.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
# master.c's SDRAM block (mix_state at MIX_OFFSET), its address in backup SRAM; not zeroed, as after a boot
SDRAM, MIX = 0xC0000000, 0xC0000000 + 0x56800 + 0x48f10    # mix.h MIX_OFFSET (SEQ 0o on SCL 2b)
uc.mem_map(SDRAM, 0xB0000)
uc.mem_write(MIX, b"\xa5" * 16)
uc.mem_write(0x38800F70, struct.pack("<II", SDRAM, SDRAM ^ 0x5052534D))

calls = []


def cell(i):
    return VIEW + 0x3AC + i * 0x1A0


def REC(i):
    return 0x24020088 + 0x8A88 + (i // 4) * 0x78 + (i % 4) * 0x18 + 0xD


def rd8(a):
    return uc.mem_read(a, 1)[0]


def rd32(a):
    return struct.unpack("<I", uc.mem_read(a, 4))[0]


def ret(value=None):
    if value is not None:
        uc.reg_write(UC_ARM_REG_R0, value)
    uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))


def stub(addr, fn):
    STUBS[addr] = fn


STUBS = {}


def mirror():
    """What the app's msg 0x44 handler does: muted flag into the pad record."""
    m = uc.reg_read(UC_ARM_REG_R1)
    pad = struct.unpack("<H", uc.mem_read(m + 8, 2))[0]
    uc.mem_write(REC((pad >> 4 & 0xF) * 4 + (pad & 0xF)), bytes([rd32(m + 12) == 0]))


stub(0x080AED14, lambda: (calls.append(("post", *struct.unpack("<HHIHHIII", uc.mem_read(uc.reg_read(UC_ARM_REG_R1), 24))[0::2][:1],
                                         struct.unpack("<H", uc.mem_read(uc.reg_read(UC_ARM_REG_R1) + 8, 2))[0],
                                         rd32(uc.reg_read(UC_ARM_REG_R1) + 12))), mirror(), ret()))
stub(0x080B5E78, lambda: (uc.mem_write(uc.reg_read(UC_ARM_REG_R2), struct.pack("<I", cell(rd32(uc.reg_read(UC_ARM_REG_R1))))), ret(1)))
stub(0x0809EAEC, lambda: (calls.append(("screen", uc.reg_read(UC_ARM_REG_R1))), ret()))
stub(0x0808EA22, lambda: (calls.append(("fill", uc.reg_read(UC_ARM_REG_R1))), ret()))
stub(0x0808E994, lambda: (calls.append(("outline", uc.reg_read(UC_ARM_REG_R1))), ret()))
stub(0x0808E994, lambda: (calls.append(("outline", uc.reg_read(UC_ARM_REG_R1))), ret()))
stub(0x080B5F44, lambda: (calls.append(("orig_down",)), ret()))
stub(0x080B5EBC, lambda: (calls.append(("orig_move",)), ret()))
B2_LIVE = [1]
stub(SYM["b2_live"], lambda: ret(B2_LIVE[0]))


def on_code(uc, addr, size, _):
    if addr in STUBS:
        STUBS[addr]()


uc.hook_add(UC_HOOK_CODE, on_code)


def call(name_or_addr, *args):
    addr = SYM[name_or_addr] if isinstance(name_or_addr, str) else name_or_addr
    for reg, v in zip((UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3), args):
        uc.reg_write(reg, v)
    uc.reg_write(UC_ARM_REG_SP, STACK)
    uc.reg_write(UC_ARM_REG_LR, RET | 1)
    calls.clear()
    uc.emu_start(addr | 1, RET, count=200000)
    return list(calls)


def set_screen(s):
    uc.mem_write(APP + 0x8CA4, bytes([s]))


def unmuted():
    return [rd8(cell(i) + 0x189) for i in range(16)]


def touch(i):
    uc.mem_write(PT, struct.pack("<I", i))
    return call("solo_touch_down", VIEW, PT, 0)


fails = 0


def check(label, cond, detail=""):
    global fails
    print(("PASS " if cond else "FAIL ") + label + (f"  [{detail}]" if not cond else ""))
    fails += not cond


# fake view: 16 cells, pad id = row<<4|col, all unmuted, no parent for post()
for i in range(16):
    uc.mem_write(cell(i) + 0x38, struct.pack("<H", (i // 4) << 4 | (i % 4)))
    uc.mem_write(cell(i) + 0x189, b"\x01")
uc.mem_write(VIEW + 0x2C, b"\0\0\0\0")

# ---------------- the Mixer's pages (SEQ 0o, mix2.c) ----------------
# MIX goes Mixer -> Solo -> Mute -> Outs -> Cue -> Mixer (Roi, 2026-12-04, the strip's order). Mute is skipped while a
# solo set is alive (the mutes are the solo's then). The page asked for is kept in mix_state.want and taken by the next
# set-mode, so a re-show of screen 0x2f stays on the page it was on.
MIX_SETTINGS, MIX_CELL, APP_FX = 0x24020088 + 0x8C90, 0x24020088 + 0x3038, 0x24020088 + 0x2FC0
P_PHONES, P_OUT4, P_OUTBUS = 0x13F, 0x13E, 0x95
OUR_STORES = (MIX_SETTINGS, MIX_CELL, APP_FX, APP_FX + 0x18)
SETTINGS = {}                                          # (store, param) -> value: stock's settings lookup / set, ours only
OUTPUT = {}                                            # pad (0x100 | row << 4 | col) -> its Output as the app stores it
M_CUE_ACT, M_OUTS_ACT, M_WANT, M_UI_VIEW, M_OUTS_SEL = 6, 0x884, 0x887, 0x880, 0xB58
VIEW_SEL = 0x1E08
MSGBUF, REF = 0x2407C000, 0x2407C100


def setting_get():
    if uc.reg_read(UC_ARM_REG_R0) in OUR_STORES:
        ret(SETTINGS.get((uc.reg_read(UC_ARM_REG_R0), uc.reg_read(UC_ARM_REG_R1)), 0))


def setting_set():
    if uc.reg_read(UC_ARM_REG_R0) in OUR_STORES:
        p, v = uc.reg_read(UC_ARM_REG_R1), uc.reg_read(UC_ARM_REG_R2)
        SETTINGS[(uc.reg_read(UC_ARM_REG_R0), p)] = v
        calls.append(("set", p, v))
        ret()


def param_get():                                       # FUN_08099504(app, ctx, param, &out): a pad's Output
    if uc.reg_read(UC_ARM_REG_R2) == P_OUTBUS:
        uc.mem_write(uc.reg_read(UC_ARM_REG_R3), struct.pack("<I", OUTPUT.get(rd32(uc.reg_read(UC_ARM_REG_R1) + 4), 0)))
        ret(1)


stub(0x08093E9C, setting_get)
stub(0x08093ECC, setting_set)
stub(0x08099504, param_get)
stub(0x080B5A4C, lambda: (calls.append(("orig_msg",)), ret(0)))
stub(0x080B5C70, lambda: (calls.append(("orig_note",)), ret(0)))


def post():
    """stock's post: a mute (0x44) is mirrored into the pad record as the app does; a setting (0x6e) is recorded"""
    m = uc.reg_read(UC_ARM_REG_R1)
    kind = struct.unpack("<H", uc.mem_read(m, 2))[0]
    if kind == 0x6E:
        calls.append(("edit", rd32(m + 8), rd32(m + 12), rd32(m + 16)))
    else:
        calls.append(("post", kind, struct.unpack("<H", uc.mem_read(m + 8, 2))[0], rd32(m + 12)))
        mirror()
    ret()


stub(0x080AED14, post)


def page():
    if not rd8(VIEW + 0x1E40):
        return "Mixer"
    if rd8(MIX + M_CUE_ACT):
        return "Cue"
    if rd8(MIX + M_OUTS_ACT):
        return "Outs"
    return "Solo" if rd8(STATE + 4) else "Mute"


def mix():
    """MIX pressed on the current screen; the GUI then shows the screen asked for (set-mode on it)"""
    scr = rd8(APP + 0x8CA4)
    c = call("solo_mix_pressed", APP, 0x2E if scr == 0x2F else 0x2F, 0, 0)
    to = [x[1] for x in c if x[0] == "screen"]
    if to:
        set_screen(to[-1])
        call("solo_set_mode", VIEW, int(to[-1] == 0x2F))
    return to


def mixer():
    """back to the Mixer page"""
    set_screen(0x2E)
    call("solo_set_mode", VIEW, 0)


def go(name):
    mixer()
    for _ in range(5):
        if page() == name:
            return
        mix()
    raise AssertionError(f"page {name} not reached (on {page()})")


def solo_mask():
    return struct.unpack("<H", uc.mem_read(STATE + 12, 2))[0]


def cue_mask():
    return struct.unpack("<H", uc.mem_read(MIX + 4, 2))[0]


# ---- the mix state comes up on the first show, then the order with no solo set
set_screen(0x2E)
call("solo_set_mode", VIEW, 0)
check("mix state set up on the first show: magic, nothing cued, no page asked", rd32(MIX) == 0x4D495831 and cue_mask() == 0
      and rd8(MIX + 6) == 0 and rd8(MIX + 7) == 0 and rd8(MIX + M_WANT) == 0, hex(rd32(MIX)))
seen = [page()]
for _ in range(5):
    to = mix()
    seen.append((page(), to))
check("MIX: Mixer -> Solo -> Mute -> Outs -> Cue -> Mixer (screens 0x2f x 4, then 0x2e)",
      seen == ["Mixer", ("Solo", [0x2F]), ("Mute", [0x2F]), ("Outs", [0x2F]), ("Cue", [0x2F]), ("Mixer", [0x2E])], seen)
check("view mute flag set by real set-mode (on Mute)", (go("Mute"), rd8(VIEW + 0x1E40))[1] == 1)
check("Mute with no solo set: plain Mute, a tap reaches the original handler", rd8(STATE + 4) == 0 and touch(3) == [("orig_down",)])
for name in ("Solo", "Mute", "Outs", "Cue"):
    go(name)
    call("solo_set_mode", VIEW, 1)                     # a re-show: same screen, mute mode, nothing asked
    check(f"a re-show of the {name} page stays {name} (preview 12-04: Cue fell back to Mute)", page() == name, page())
set_screen(0x02)
check("MIX from another screen (Pads) goes to the Mixer", call("solo_mix_pressed", APP, 0x2E, 0, 0) == [("screen", 0x2E)])

# ---- Solo
go("Solo")
check("Solo mode active", rd8(STATE + 4) == 1)
uc.mem_write(cell(5) + 0x189, b"\x00")                  # pad 5 muted beforehand
c = touch(2)
posts = [x for x in c if x[0] == "post"]
check("solo pad 2: 14 mute posts (pad 5 already muted, pad 2 stays)", len(posts) == 14 and all(p[3] == 0 for p in posts), posts)
check("solo pad 2: posts carry msg 0x44", posts and all(p[1] == 0x44 for p in posts))
check("solo pad 2: only pad 2 audible", unmuted() == [1 if i == 2 else 0 for i in range(16)], unmuted())
check("touch in Solo never reaches the original handler", not any(x[0].startswith("orig") for x in c))
c = touch(7)
check("add pad 7: one unmute post for pad id 0x13", [x for x in c if x[0] == "post"] == [("post", 0x44, 0x13, 1)], c)
check("pads 2 and 7 audible", unmuted() == [1 if i in (2, 7) else 0 for i in range(16)])
c = call("solo_mute_fill", cell(7) + 4, 0xB, 0)
check("soloed pad fill is dark yellow + 2 yellow outlines", c == [("fill", 0x1C), ("outline", 0x14), ("outline", 0x14)], c)
c = call("solo_mute_fill", cell(0) + 4, 0xC, 0)
check("muted pad stays red with yellow outline", c == [("fill", 0xC), ("outline", 0x14), ("outline", 0x14)], c)
c = call("solo_mute_fill", 0x24050000 + 4, 0xB, 0)
check("cells of other views untouched", c == [("fill", 0xB)], c)
check("move in Solo is swallowed", call("solo_touch_move", VIEW, PT, 0) == [])
touch(2)
check("unsolo pad 2: only pad 7 audible", unmuted() == [1 if i == 7 else 0 for i in range(16)])
touch(7)
check("clear last solo restores previous mutes (only pad 5 muted)", unmuted() == [0 if i == 5 else 1 for i in range(16)])

# a non-soloed pad that will not stay muted (an empty pad, or a hand edit) must NOT break the set: the 3.1.d report
touch(9)
uc.mem_write(cell(0) + 0x189, b"\x01")                  # pad 0 reads unmuted although the solo muted it
c = call("solo_mute_fill", cell(9) + 4, 0xB, 0)
check("a stray unmuted pad: pad 9 still drawn as soloed", c[0] == ("fill", 0x1C), c)
touch(9)
check("un-solo pad 9 restores the state from before the solo (only pad 5 muted), not 'everything muted'",
      unmuted() == [0 if i == 5 else 1 for i in range(16)])
# the 3.1.l report: a soloed pad that merely READS muted at the next tap must not drop the set
touch(9)
uc.mem_write(cell(9) + 0x189, b"\x00")
touch(9)
check("un-solo after a soloed pad read muted: still restores the state from before the solo (only pad 5 muted)",
      unmuted() == [0 if i == 5 else 1 for i in range(16)])
touch(9)
touch(9)
check("solo and un-solo again afterwards: back to only pad 5 muted", unmuted() == [0 if i == 5 else 1 for i in range(16)])

# with a solo set alive the Mute page is always Solo, however it is reached (the 3.1.n report), and MIX skips Mute
touch(9)                                                 # solo pad 9: everything else muted
to = mix()
check("MIX on Solo with a set alive skips Mute: Outs (Mute is the solo's now)", page() == "Outs" and to == [0x2F], (page(), to))
check("...and the solo's mutes stand on Outs", solo_mask() == 1 << 9 and unmuted() == [1 if i == 9 else 0 for i in range(16)])
mixer()
call("solo_set_mode", VIEW, 1)                           # MIX / INFO / BACK into the mute screen, nothing asked
check("the mute screen with a solo set alive comes up as Solo", page() == "Solo")
check("Mixer -> MIX with a set alive: Solo", (mixer(), mix(), page())[2] == "Solo")
c = touch(9)
check("the tap there un-solos (never reaches the original handler)", not any(x[0].startswith("orig") for x in c))
check("and restores the state from before the solo (only pad 5 muted)", unmuted() == [0 if i == 5 else 1 for i in range(16)])
check("restore posts to all 16 pads, whatever the cells read", len([x for x in c if x[0] == "post"]) == 16, c)
# stale cells at un-solo: every cell reads unmuted while the engine still has the solo's mutes
touch(9)
for i in range(16):
    uc.mem_write(cell(i) + 0x189, b"\x01")
c = touch(9)
posts = [x for x in c if x[0] == "post"]
check("un-solo with stale cells still posts unmute for every pad but 5",
      sorted((x[2], x[3]) for x in posts) == sorted(((i // 4) << 4 | (i % 4), 0 if i == 5 else 1) for i in range(16)))
check("cells end at only pad 5 muted", unmuted() == [0 if i == 5 else 1 for i in range(16)])
# no set alive: the Mute page is plain Mute again and taps are hand edits
mixer()
call("solo_set_mode", VIEW, 1)
check("no solo set: the mute screen comes up as plain Mute", page() == "Mute")
check("hand tap in Mute mode reaches the original handler", touch(9) == [("orig_down",)])
# INFO from Solo (set-mode 0 without MIX), then INFO back into the mute screen: Mute, not Solo
go("Solo")
call("solo_set_mode", VIEW, 0)
call("solo_set_mode", VIEW, 1)
check("INFO path lands in Mute, not Solo", page() == "Mute")

# a set left over from before a preset load / warm restart: RAM keeps the mask, the app's pad records are all unmuted
go("Solo")
touch(4)
for i in range(16):
    uc.mem_write(cell(i) + 0x189, b"\x01")
    uc.mem_write(REC(i), b"\0")
mixer()
call("solo_set_mode", VIEW, 1)
check("stale set (nothing muted outside it) is forgotten: plain Mute", page() == "Mute" and solo_mask() == 0)
go("Solo")
touch(7)
touch(7)
check("solo / un-solo after a stale set: everything unmuted, no leftover pad", unmuted() == [1] * 16)
touch(7)                                                 # a live set (app records show the others muted) is kept
for i in range(16):
    uc.mem_write(REC(i), bytes([0 if i == 7 else 1]))
mixer()
call("solo_set_mode", VIEW, 1)
check("live set is kept and the screen is Solo", page() == "Solo" and solo_mask() == 1 << 7)
touch(7)
for i in range(16):
    uc.mem_write(REC(i), b"\0")
mixer()
check("Solo disarmed on the Mixer", rd8(STATE + 4) == 0)
check("move on the Mixer reaches the original handler", call("solo_touch_move", VIEW, PT, 0) == [("orig_move",)])
c = call("solo_mute_fill", cell(0) + 4, 0xB, 0)
check("no outline outside Solo", c == [("fill", 0xB)], c)

# ---- Cue
for i in range(16):
    uc.mem_write(cell(i) + 0x189, b"\x01")
    uc.mem_write(REC(i), b"\0")
uc.mem_write(STATE + 12, b"\0\0\0\0")
go("Cue")
check("on the Cue page: Cue active, Solo not", rd8(MIX + M_CUE_ACT) == 1 and rd8(STATE + 4) == 0)
before = unmuted()
c = touch(3)
check("a tap cues the pad, posts nothing, stock's handler not reached", cue_mask() == 0x0008
      and not [x for x in c if x[0] in ("post", "orig_down")], (hex(cue_mask()), c))
touch(3)
check("a second tap un-cues it", cue_mask() == 0)
touch(0)
touch(9)
check("several pads cued: 0 and 9", cue_mask() == 0x0201, hex(cue_mask()))
check("cueing changes no mute", unmuted() == before)
c = call("solo_mute_fill", cell(0) + 4, 0xB, 0)
check("Cue page: a cued pad fills blue (5), no solo outline", c == [("fill", 5)], c)
c = call("solo_mute_fill", cell(1) + 4, 0xC, 0)
check("Cue page: an un-cued pad fills grey (9), muted or not", c == [("fill", 9)], c)
check("move on the Cue page is swallowed", call("solo_touch_move", VIEW, PT, 0) == [])
check("MIX on Cue goes to the Mixer (0x2e)", mix() == [0x2E] and page() == "Mixer")
check("Mixer: Cue page off, the cues kept", rd8(MIX + M_CUE_ACT) == 0 and cue_mask() == 0x0201)
check("Mixer: a tap reaches stock's handler", touch(5) == [("orig_down",)])

# the dots: a 4 x 4 fill at the cell's top-right for each cued pad with content (y goes up: the top is y + h)
rects = []
rings = []
stub(0x0808EA22, lambda: (rects.append((struct.unpack("<4i", uc.mem_read(uc.reg_read(UC_ARM_REG_R0), 16)),
                                        uc.reg_read(UC_ARM_REG_R1))), ret()))
stub(0x0808E994, lambda: (rings.append((struct.unpack("<4i", uc.mem_read(uc.reg_read(UC_ARM_REG_R0), 16)),
                                        uc.reg_read(UC_ARM_REG_R1))), ret()))   # the dot's ring (fw_outline)
for i in range(16):
    uc.mem_write(cell(i) + 4, struct.pack("<4i", 32 + (i % 4) * 64, (i // 4) * 55, 64, 55))
    uc.mem_write(cell(i) + 0x188, b"\x01")
    uc.mem_write(cell(i) + 0x30, b"\0")
    uc.mem_write(cell(i) + 0xA1, b"P%d\0" % i)            # the name label's text: a loaded pad
uc.mem_write(cell(9) + 0xA1, b"\0")                    # pad 9 is empty (no name): no dot
uc.mem_write(cell(0) + 0x188, b"\0")                   # pad 0 on a mono out (Out1L): stock clears + 0x188; still dotted
call("solo_dots", VIEW, 0x24051000)
check("dots: one, on pad 0 (on a mono out: + 0x188 clear), at x + 56, 2 px under the top, 4 x 4, white (style C)",
      rects == [((32 + 56, 55 - 2 - 4, 4, 4), 3)], rects)
check("dots: a 1 px navy ring (6 x 6) around the dot so it reads on light-blue / Out4 cells (Roi, style C)",
      rings == [((32 + 56 - 1, 55 - 2 - 4 - 1, 4 + 2, 4 + 2), 1)], rings)
rects.clear()
rings.clear()
uc.mem_write(VIEW + 0x1E40, b"\x01")
call("solo_dots", VIEW, 0x24051000)
check("dots: on the Mute / Solo pages too (Roi, 12-04), white dot + navy ring",
      rects == [((32 + 56, 55 - 2 - 4, 4, 4), 3)] and rings == [((32 + 56 - 1, 55 - 2 - 4 - 1, 6, 6), 1)],
      (rects, rings))
uc.mem_write(VIEW + 0x1E40, b"\x00")
rects.clear()
go("Cue")
call("solo_dots", VIEW, 0x24051000)
check("back on the Cue page, cues as left; no dots there (its cells are blue)", cue_mask() == 0x0201 and rects == [], rects)
stub(0x0808EA22, lambda: (calls.append(("fill", uc.reg_read(UC_ARM_REG_R1))), ret()))
stub(0x0808E994, lambda: (calls.append(("outline", uc.reg_read(UC_ARM_REG_R1))), ret()))   # outlines back to calls
uc.mem_write(cell(9) + 0xA1, b"P9\0")
uc.mem_write(cell(0) + 0x188, b"\x01")

# a solo set alive: Mixer -> Solo -> Outs -> Cue -> Mixer, and the solo's mutes stand on the Cue page
go("Solo")
touch(6)
held = unmuted()
check("Solo -> Outs -> Cue with a set alive", (mix(), page())[1] == "Outs" and (mix(), page())[1] == "Cue" and rd8(STATE + 4) == 0)
touch(1)
check("cueing under a solo leaves the solo's mutes and set", unmuted() == held and solo_mask() == 0x40)
check("Cue -> Mixer -> Solo again while the set lives", (mix(), page())[1] == "Mixer" and (mix(), page())[1] == "Solo")
touch(6)                                                 # un-solo: mutes back
check("un-solo there: nothing muted", unmuted() == [1] * 16 and solo_mask() == 0)
mixer()

# ---- Outs (0o.3, Roi on the unit): a tap selects the pad as on the Mixer (0x63 to the app); knobs 1 and 4 (index 0,
# 2: the Mixer's level knobs) step the selected pad's Output, stopping at the ends; a pad on a mono out (stock clears
# its + 0x188) works as any other
ORDER = [0, 1, 2, 3, 4, 5, 6, 7, 8]                     # Out1, Out2, Out3, Out1L .. Out3R
ORDER4 = [0, 1, 2, 9, 3, 4, 5, 6, 7, 8]                 # ... with Out 4 after Out3 while Phones Out is Out 4
for i in range(16):
    uc.mem_write(cell(i) + 0x188, b"\x01")
    uc.mem_write(cell(i) + 0x30, b"\0")
    OUTPUT[(i // 4) << 4 | (i % 4)] = 0


def pid(i):
    """the pad as the Mixer's cells name it (cell + 0x38: row << 4 | col) and its mute posts send it; 0x100 | .. would be
    the pad's sequence (0o.1 posted that: the Outs page changed nothing on the unit, Roi 2026-12-09)"""
    return (i // 4) << 4 | (i % 4)


def app_takes(c):
    """what the app does with each 0x6e: the Output row's set goes through chop_set_b2 -> mix2_out_set (Out 4: the
    mask; stock stores what it returns)"""
    for x in [x for x in c if x[0] == "edit"]:
        uc.mem_write(REF, struct.pack("<HHH", 0, 0, x[1] & 0xFF))
        call("mix2_out_set", REF, x[3])
        OUTPUT[x[1]] = uc.reg_read(UC_ARM_REG_R0)


def tap(i):
    """a tap; the app sends a 0x63 back to the views, which sets stock's selection (view + 0x1e08, 0x080b5d16)"""
    c = touch(i)
    app_takes(c)
    for x in c:
        if x[0] == "post" and x[1] == 0x63:
            uc.mem_write(VIEW + VIEW_SEL, struct.pack("<H", x[2]))
    return [x for x in c if x[0] in ("edit", "orig_down", "post")]


def knob(index, counts):
    uc.mem_write(MSGBUF, struct.pack("<H", 0x32) + bytes(10) + struct.pack("<h", index) + bytes(2) + struct.pack("<h", counts) + bytes(14))
    c = call("solo_note", VIEW, MSGBUF)
    app_takes(c)
    return [x for x in c if x[0] in ("edit", "orig_note")]


def out4_mask():
    return SETTINGS.get((MIX_CELL, P_OUT4), 0)


SETTINGS[(MIX_SETTINGS, P_PHONES)] = 0                   # Phones Out = Master
uc.mem_write(VIEW + VIEW_SEL, struct.pack("<H", 0x11))  # stock's selected pad: row 1, col 1 = cell 5
go("Outs")
check("on Outs: Outs active, Solo and Cue not; stock's selected pad is selected (cell 5)",
      rd8(MIX + M_OUTS_ACT) == 1 and rd8(STATE + 4) == 0 and rd8(MIX + M_CUE_ACT) == 0 and rd8(MIX + M_OUTS_SEL) == 5, rd8(MIX + M_OUTS_SEL))
c = call("solo_mute_fill", cell(5) + 4, 0xB, 0)
check("Outs fill: grey, the selected pad outlined twice in yellow", c == [("fill", 9), ("outline", 0x14), ("outline", 0x14)], c)
c = call("solo_mute_fill", cell(4) + 4, 0xC, 0)
check("Outs fill: another pad grey, no outline", c == [("fill", 9)], c)
OUTPUT[pid(2)] = 0
c = tap(2)
check("tap on pad 2: selects it as the Mixer does - one 0x63 post with the pad (0x02); no Output change, no mute",
      c == [("post", 0x63, 0x02, 0)] and OUTPUT[pid(2)] == 0, c)
check("...and pad 2 is now the selected one (outlined)", rd8(MIX + M_OUTS_SEL) == 2)
c = tap(2)
check("a second tap on it: selected again, still no Output change (0o.2 stepped it)", c == [("post", 0x63, 0x02, 0)] and OUTPUT[pid(2)] == 0, c)
check("move on Outs is swallowed", call("solo_touch_move", VIEW, PT, 0) == [])
uc.mem_write(cell(3) + 0x188, b"\0")                   # pad 3 on Out1L: stock clears + 0x188 (no pan bar)
OUTPUT[pid(3)] = 3
c = tap(3)
check("a pad on a mono out (+ 0x188 clear: 0o.2 took it as empty) is selected too", c == [("post", 0x63, 0x03, 0)] and rd8(MIX + M_OUTS_SEL) == 3, c)
c = knob(0, 400)
check("...and knob 1 steps its Output: Out1L -> Out1R (4)", c == [("edit", pid(3), P_OUTBUS, 4)] and OUTPUT[pid(3)] == 4, c)
uc.mem_write(cell(3) + 0x188, b"\x01")
uc.mem_write(cell(9) + 0xA1, b"\0")
c = tap(9)
check("a tap on an empty pad (no name): nothing posted, selection kept", c == [] and rd8(MIX + M_OUTS_SEL) == 3, c)
uc.mem_write(cell(9) + 0xA1, b"P9\0")
tap(2)

# knob 4 (index 2): the selected pad (2), a step a 400 counts, no wrap
OUTPUT[pid(2)] = 0
c = knob(2, 200)
check("knob 4, 200 counts: not a step yet, nothing posted, taken (not stock's)", c == [], c)
c = knob(2, 200)
check("...200 more: one step, Out1 -> Out2", c == [("edit", pid(2), P_OUTBUS, 1)], c)
SETTINGS[(MIX_SETTINGS, P_PHONES)] = 2                   # Phones Out = Out 4
OUTPUT[pid(2)] = 2
c = knob(2, 400)
check("knob 4 from Out3 with Phones Out = Out 4: Out 4 (9) and the mask bit", c == [("edit", pid(2), P_OUTBUS, 9)] and out4_mask() == 1 << 2, c)
c = knob(2, 4000)
check("knob 4, ten steps from Out 4: stops at Out3R (8), one post", c == [("edit", pid(2), P_OUTBUS, 8)] and out4_mask() == 0, c)
c = knob(2, 400)
check("knob 4 at the end (Out3R): nothing posted", c == [], c)
c = knob(2, -4000)
check("knob 4, ten steps back: stops at Out1 (0)", c == [("edit", pid(2), P_OUTBUS, 0)], c)
c = knob(2, -400)
check("knob 4 at Out1, back again: nothing posted", c == [], c)
OUTPUT[pid(2)] = 0
c = knob(0, 400)
check("knob 1 (index 0) on Outs steps the Output too: Out1 -> Out2", c == [("edit", pid(2), P_OUTBUS, 1)], c)
c = knob(1, 400) + knob(3, 400)
check("the pan knobs (index 1, 3) on Outs go to stock", c == [("orig_note",), ("orig_note",)], c)
SETTINGS[(MIX_SETTINGS, P_PHONES)] = 2
OUTPUT[pid(2)] = 2
knob(0, 400)
c = call("solo_mute_fill", cell(2) + 4, 0xB, 0)
check("Phones Out = Out 4: knob 1 from Out3 puts pad 2 on Out 4 (the mask bit); it fills blue on Outs",
      out4_mask() == 1 << 2 and c[0] == ("fill", 5), (hex(out4_mask()), c))
knob(0, 400)
check("...one more: Out 4 -> Out1L, stored 3, the mask bit cleared", OUTPUT[pid(2)] == 3 and out4_mask() == 0, (OUTPUT[pid(2)], hex(out4_mask())))
SETTINGS[(MIX_SETTINGS, P_PHONES)] = 0
OUTPUT[pid(2)] = 2
c = knob(2, 400)
check("knob 4 with Phones Out = Master skips Out 4: Out3 -> Out1L", c == [("edit", pid(2), P_OUTBUS, 3)], c)
mixer()
c = knob(2, 400)
check("knob 4 on the Mixer (not Outs) goes to stock", c == [("orig_note",)], c)
check("Mixer after Outs: Outs off", rd8(MIX + M_OUTS_ACT) == 0)

# ---- the strip under the Mixer: Solo | Mute | Outs | Cue (ids 0x804 .. 0x807). Its widgets are built by mix2_tick
# (stock's buttons; the preview shows them); here the view is marked as built and the buttons' messages are sent.
uc.mem_write(MIX + M_UI_VIEW, struct.pack("<I", VIEW))


def press(bid, kind=1):
    uc.mem_write(MSGBUF, struct.pack("<H", kind) + bytes(10) + struct.pack("<H", bid) + bytes(18))
    c = call("solo_msg", VIEW, MSGBUF)
    to = [x[1] for x in c if x[0] == "screen"]
    if to:                                               # the GUI shows the screen asked for
        set_screen(to[-1])
        call("solo_set_mode", VIEW, int(to[-1] == 0x2F))
    return c


c = press(0x804)
check("strip on the Mixer: Solo -> screen 0x2f, the Solo page", c == [("screen", 0x2F)] and page() == "Solo", (c, page()))
res = []
for bid, name in ((0x805, "Mute"), (0x806, "Outs"), (0x807, "Cue"), (0x804, "Solo")):
    c = press(bid)
    res.append((page(), c))
check("strip on a mute-screen page: Mute, Outs, Cue, Solo each switch in place (no set-screen)",
      res == [("Mute", []), ("Outs", []), ("Cue", []), ("Solo", [])], res)
c = press(0x804)
check("the lit button (Solo on Solo) goes back to the Mixer (0x2e)", c == [("screen", 0x2E)] and page() == "Mixer", (c, page()))
c = press(0x807)
check("strip on the Mixer: Cue -> 0x2f, the Cue page", c == [("screen", 0x2F)] and page() == "Cue", (c, page()))
c = press(0x807, kind=2)
check("a release (type 2) is taken and does nothing", c == [] and page() == "Cue", c)
c = press(0x808)
check("another id (0x808) goes to stock's handler", c == [("orig_msg",)], c)
c = press(0x807)
check("Cue lit: back to the Mixer", page() == "Mixer", page())
press(0x804)
touch(3)                                                 # solo pad 3: a set alive
c = press(0x805)
check("under a solo set the Mute button is Solo's: lit, so back to the Mixer", page() == "Mixer", (c, page()))
check("...and Mute from the Mixer under the set is the Solo page", (press(0x805), page())[1] == "Solo")
touch(3)
check("un-solo: nothing muted", unmuted() == [1] * 16 and solo_mask() == 0)
uc.mem_write(MIX + M_UI_VIEW, struct.pack("<I", 0x24050000))
c = press(0x804)
check("a strip id on a view the strip was not built on goes to stock's handler", c == [("orig_msg",)], c)
mixer()
SETTINGS.clear()

# bank 2 not live (no matching BBEXTRA.BIN): stock's Mixer, no Solo, no Cue, no dots
B2_LIVE[0] = 0
check("no bank 2: MIX passes stock's screen through", call("solo_mix_pressed", APP, 0x2F, 0, 0) == [("screen", 0x2F)])
set_screen(0x2F)
check("no bank 2: MIX on Mute passes stock's choice (Mixer)", call("solo_mix_pressed", APP, 0x2E, 0, 0) == [("screen", 0x2E)])
call("solo_set_mode", VIEW, 1)
check("no bank 2: a tap on Mute reaches stock's handler", touch(2) == [("orig_down",)])
check("no bank 2: fills pass through", call("solo_mute_fill", cell(0) + 4, 0xB, 0) == [("fill", 0xB)])
check("no bank 2: no dots", call("solo_dots", VIEW, 0x24051000) == [])
B2_LIVE[0] = 1
call("solo_set_mode", VIEW, 0)

# ---------------- Pads screen: MUTE / SOLO on a third knob position ----------------
PADS, SLIDER, BUTTONS, PVT, MSG = 0x24040000, 0x24048000, 0x24049000, 0x2404A000, 0x2404B000
HIDE = 0x0807FF00                                       # a fake set-hidden method for both panels
uc.mem_write(HIDE, b"\x70\x47")                         # bx lr
stub(HIDE, lambda: (calls.append(("hide", uc.reg_read(UC_ARM_REG_R0), uc.reg_read(UC_ARM_REG_R1))), ret()))
stub(0x080A3DEC, lambda: (calls.append(("label", uc.reg_read(UC_ARM_REG_R0) - BUTTONS, bytes(uc.mem_read(uc.reg_read(UC_ARM_REG_R1), 8)).split(b"\0")[0].decode())), ret()))
stub(0x080B3E84, lambda: (calls.append(("stock_child",)), ret(1)))
stub(0x080B4134, lambda: (calls.append(("stock_msg",)), ret()))
lit = {}
stub(0x080A3E00, lambda: (lit.__setitem__(uc.reg_read(UC_ARM_REG_R0) - BUTTONS, uc.reg_read(UC_ARM_REG_R1)), ret()))
uc.mem_write(PVT + 0x2C, struct.pack("<I", HIDE | 1))
uc.mem_write(SLIDER, struct.pack("<I", PVT))
uc.mem_write(BUTTONS, struct.pack("<I", PVT))
uc.mem_write(PADS + 0x2B58, struct.pack("<II", SLIDER, BUTTONS))
ROWS = (0x214, 0x174, 0xD4, 0x34)                       # the panel's buttons, top to bottom


def knob(pos):
    uc.mem_write(PADS + 0x2B6C, struct.pack("<I", pos))
    c = call("pads_panels_thunk")
    return c


def r6_call(pos):
    from unicorn.arm_const import UC_ARM_REG_R6
    uc.reg_write(UC_ARM_REG_R6, PADS)
    return knob(pos)


def ids():
    return [rd32(BUTTONS + o + 0x14) for o in ROWS]


check("the column stepper has three positions", IMG[0x080B4704 - BASE:0x080B4706 - BASE] == bytes.fromhex("0321"))
c = r6_call(2)
check("knob position 2: buttons read MUTE, SOLO, RPT and the repeat division (1/16), top to bottom", [x[2] for x in c if x[0] == "label"] == ["MUTE", "SOLO", "RPT", "1/16"] and [x[1] for x in c if x[0] == "label"] == list(ROWS), c)
check("...with our ids (RPT 0x1f3, division 0x1f4), the slider hidden and the button panel shown", ids() == [0x1F1, 0x1F2, 0x1F3, 0x1F4] and [x for x in c if x[0] == "hide"] == [("hide", SLIDER, 1), ("hide", BUTTONS, 0)], (ids(), c))
check("...and the position recorded as shown", rd32(PADS + 0x2B78) == 2)
c = r6_call(1)
check("position 1: the clipboard buttons are back (CLR, PSTE, COPY, CUT with the stock ids)", [x[2] for x in c if x[0] == "label"] == ["CLR", "PSTE", "COPY", "CUT"] and ids() == [0x25, 0x2A, 0x29, 0x28], (c, ids()))
c = r6_call(0)
check("position 0: Velocity slider shown, buttons hidden, nothing relabelled", c == [("hide", SLIDER, 0), ("hide", BUTTONS, 1)], c)
check("...and no button left lit (MUTE, SOLO, and RPT since 3.3.w)", lit == {0x214: 0, 0x174: 0, 0xD4: 0}, lit)

# start clean: nothing muted, no solo set, mixer view known
for i in range(16):
    uc.mem_write(REC(i), b"\0")
    uc.mem_write(cell(i) + 0x189, b"\x01")
uc.mem_write(STATE + 12, b"\0\0\0\0")


def select(i):
    uc.mem_write(PADS + 0x20B8, struct.pack("<H", (i // 4) << 4 | (i % 4)))


def button(bid, kind=2):
    uc.mem_write(MSG, struct.pack("<H", kind) + bytes(10) + struct.pack("<H", bid) + bytes(18))
    c = call("pads_child_msg", PADS, MSG)
    return uc.reg_read(UC_ARM_REG_R0), c


def recs():
    return [rd8(REC(i)) for i in range(16)]


def pad_cell(i):
    return rd8(PADS + 0x34 + (i // 4) * 0x820 + (i % 4) * 0x1A0 + 0x189)


def lights():
    return lit.get(0x214), lit.get(0x174)


uc.mem_write(PADS + 0x2B6C, struct.pack("<I", 2))       # the column is on MUTE / SOLO for the rest
select(6)
r, c = button(0x1F1)
check("MUTE with pad 7 selected: one mute message for pad id 0x12, handled here", r == 0 and c == [("post", 0x44, 0x12, 0)], (r, c))
check("...the Pads cell and the Mixer cell both read muted, and the MUTE button lights", pad_cell(6) == 0 and unmuted()[6] == 0 and lights() == (1, 0), lights())
r, c = button(0x1F1)
check("MUTE again: unmuted, light off", c == [("post", 0x44, 0x12, 1)] and recs() == [0] * 16 and pad_cell(6) == 1 and unmuted()[6] == 1 and lights() == (0, 0), c)
r, c = button(0x1F1)
r, c = button(0x1F1)
check("two more presses in a row (before the app has caught up is the same code path): mute then unmute", c == [("post", 0x44, 0x12, 1)] and recs() == [0] * 16)
r, c = button(0x1F1, kind=1)
check("the press itself (before the click) is swallowed without acting", r == 0 and c == [])
r, c = button(0x1F3)
check("RPT (was a blank button) is handled here and posts nothing to the app", r == 0 and c == [])
r, c = button(0x1F4)
check("the division button (0x1f4): handled here, its label rewritten (the harness has the SDRAM block since SEQ 0o:"
      " 1/16 -> 1/16T)", r == 0 and c == [("label", 0x34, "1/16T")], (r, c))
r, c = button(0x28)
check("clipboard buttons go to the stock handler untouched", c == [("stock_child",)] and r == 1, (r, c))

select(9)
button(0x1F1)                                           # pad 10 muted by hand before any solo
select(2)
r, c = button(0x1F2)
check("SOLO with pad 3 selected: every other pad muted (14 messages, pad 10 already was)", len(c) == 14 and all(x[3] == 0 for x in c) and recs() == [0 if i == 2 else 1 for i in range(16)], c)
check("...the solo set is the Mixer's own (same mask), its cells follow, the SOLO button lights", struct.unpack("<H", uc.mem_read(STATE + 12, 2))[0] == 1 << 2 and unmuted() == [1 if i == 2 else 0 for i in range(16)] and lights() == (0, 1), lights())
select(5)
uc.mem_write(MSG, struct.pack("<H", 0x63) + bytes(30))
c = call("pads_msg", PADS, MSG)
check("selecting another pad (msg 0x63): stock handler runs, then the lights follow the new pad (muted by the solo, not soloed)", c == [("stock_msg",)] and lights() == (1, 0), (c, lights()))
r, c = button(0x1F2)
check("SOLO on a second pad adds it", c == [("post", 0x44, 0x11, 1)] and recs() == [0 if i in (2, 5) else 1 for i in range(16)] and lights() == (0, 1), c)
call("solo_set_mode", VIEW, 1)
check("the Mixer's Mute screen now comes up as Solo with those two pads", rd8(STATE + 4) == 1)
c = call("solo_mute_fill", cell(5) + 4, 0xB, 0)
check("...drawn as soloed", c[0] == ("fill", 0x1C))
touch(5)                                                # un-solo one on the Mixer
call("solo_set_mode", VIEW, 0)
for i in range(16):                                     # the Pads cells have not heard about that
    uc.mem_write(PADS + 0x34 + (i // 4) * 0x820 + (i % 4) * 0x1A0 + 0x189, b"\x01")
uc.mem_write(MSG, struct.pack("<H", 0x67) + bytes(30))
call("pads_msg", PADS, MSG)
check("coming back to the Pads screen (msg 0x67): its cells' mute flags are brought in line with the app", [pad_cell(i) for i in range(16)] == [1 if i == 2 else 0 for i in range(16)])
select(2)
r, c = button(0x1F2)                                    # and the other on the Pads screen
check("un-solo the last pad from the Pads screen: back to only pad 10 muted, on both screens", recs() == [1 if i == 9 else 0 for i in range(16)] and unmuted() == [0 if i == 9 else 1 for i in range(16)] and pad_cell(9) == 0 and pad_cell(2) == 1 and lights() == (0, 0), recs())

# MUTE while a solo is on: the solo ends, then the selected pad toggles (3.1.u ignored the press)
select(2)
button(0x1F2)                                           # solo pad 3 again
select(7)
r, c = button(0x1F1)
check("MUTE with a solo on: the solo ends (pads back to only pad 10 muted) and the selected pad is muted", recs() == [1 if i in (7, 9) else 0 for i in range(16)] and struct.unpack("<H", uc.mem_read(STATE + 12, 2))[0] == 0 and lights() == (1, 0), (recs(), lights()))
r, c = button(0x1F1)
check("MUTE again: only pad 10 muted", recs() == [1 if i == 9 else 0 for i in range(16)])
select(9)
button(0x1F1)
check("...and pad 10 unmuted by hand: nothing muted", recs() == [0] * 16)
uc.mem_write(PADS + 0x2B6C, struct.pack("<I", 1))
uc.mem_write(MSG, struct.pack("<H", 0x63) + bytes(30))
lit.clear()
c = call("pads_msg", PADS, MSG)
check("on the clipboard position a pad selection touches no lights", c == [("stock_msg",)] and lit == {})
uc.mem_write(PADS + 0x2B6C, struct.pack("<I", 2))
select(0x44 // 1)                                       # garbage selection (row 4): nothing happens
uc.mem_write(PADS + 0x20B8, struct.pack("<H", 0x40))
r, c = button(0x1F1)
check("no pad selected (the id of a non-pad cell): nothing happens", r == 0 and c == [])
uc.mem_write(PADS + 0x20B8, struct.pack("<H", 0x04))    # column 4: the FX column
r, c = button(0x1F2)
check("a selection in the fifth column: nothing happens", r == 0 and c == [])

print(f"\n{fails} failure(s)")
sys.exit(1 if fails else 0)
