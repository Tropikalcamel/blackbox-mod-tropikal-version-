"""The LXR pad's tabs and knobs, through stock's real pad screen.

The bug this guards: stock's pad screen (PadView) treats only pages 0, 2 and 3 as knob pages; 1 and 4 are lists
(0x080b886c the selected param, 0x080b8898 the visibility, 0x080b91cc the knob notes, 0x080b929a). LXR pads once had their
LFO knobs on page 1, where the unit's knobs did nothing. The tests of that time passed: they stubbed the stock code
that did it. So here the view is stock's own object, built by its constructor, and everything goes in through its vtable as
on the unit: knob turns and parameter-change notes (slot 13), taps (a real hit test, slot 10, then the button's own press
and release), the per-frame tick (slot 0). The hooked entry points run too, not the _b2 functions: master_alloc gives
master_block() its memory, meter_up() and the matching out/bank2.bin make b2_live() say yes.
Edits make the round trip: what leaves the view (0x6e) goes to the app's set handler (chop_set, the BL @0x080a1be6 that the app's
dispatcher makes), which writes the pad's real settings store and queues its 0x66, which goes back to the view.
What leaves the view as 0x12e (page wanted) is answered with stock's open, 0x080b87b4, as the GUI does @0x0808ba38.

Stubs, all outside the screen (nothing in the view, its widgets or its handlers):
  0x0806aa80  the delay line allocation master_alloc's hook replaced and still makes: there is no delay here
  0x0804c59c  app -> audio engine, one parameter: there is no engine object
  0x0804c9d8  the engine's play position of a voice (the header's play button asks each tick): "not playing"
  0x080b5758  the app -> views queue: kept in a list, and the test delivers it (no GUI task runs here)
Recorded, not replaced: 0x080aed14 (post to the parent).
Not real: the acceleration clock (0x2402eee0) moves 1 s a turn, so counts are taken at face value. The LXR state
block is placed by hand (LST): on the unit dynmem.c takes it from the heap over many audio blocks.
The last two checks bring the old bug back (emulator only) and must see it.

    python3 test_lxr_tabs.py
"""
import os
import struct
import sys

os.chdir(os.path.dirname(os.path.abspath(__file__)))
os.environ["BANK2_NEW"] = "1"                 # the payload this build linked: the code under test is in it
from unicorn import UC_HOOK_CODE  # noqa: E402
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R3  # noqa: E402

from emu import STACK, Emu  # noqa: E402

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
APP, GUI, APP_PADS = 0x24020088, 0x24100000, 0x24020088 + 0x1840
VIEW = GUI + 0x732D8
LIST, GRID, BAR0, BAR1 = VIEW + 0xD50, VIEW + 0xA5E8, VIEW + 0xF6D0, VIEW + 0xFA48
KNOB0, KNOB_SZ = GRID + 0x40, 0x3D0
VT = 0x080F1284
MSG, REF, FLAGS, PT, OUT = 0x2407E000, 0x2407E100, 0x2407E200, 0x2407E300, 0x2407E310
TAG, REF_TAG = 0x080CFBA4, 0x080EAF38
LST = 0xC3000000
KNOB_PAGES = (0, 2, 3)
P_INS = 0x1B6
LXR_PAD, SAMPLE_PAD = 0x00, 0x01              # cells: row << 4 | col
LABELS = ["Main", "Pos", "LFO", "FX", "Conf", "LXR"]
MAIN, POS, LFO, FX, CONF, LXR = range(6)
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  [{detail}]"))
    fails += 0 if ok else 1


# ---- the unit, as far as the pad screen needs it ----
e = Emu(IMG, "out/cave.elf")
uc = e.uc
img = open(IMG, "rb").read()


def word(a):
    return struct.unpack_from("<I", img, a - 0x08040000)[0]


def r0():
    return uc.reg_read(UC_ARM_REG_R0)


uc.mem_write(0x24000000, img[0x080F1D80 - 0x08040000:][:0xF8])        # the boot's data copy
for base in (0x38800000, 0x58024000, 0x50003000):
    uc.mem_map(base, 0x1000)
uc.mem_map(0xC0000000, 0x4000000)
uc.mem_map(GUI, 0x100000)
e.w32(0x2400008C, 0xC0000000)
e.w32(0x24000088, 0xC4000000)
e.stub(0x0806AA80)
e.stub(0x0804C59C)
e.stub(0x0804C9D8, lambda: uc.mem_write(e.arg(0), struct.pack("<iii", 0, 0, -100)))
queue, posts = [], []                         # app -> views; (sender, type, cell, w3, w4, w5) of every post to a parent
e.stub(0x080B5758, lambda: queue.append(bytes(uc.mem_read(e.arg(1), 24))))
unpack = lambda m: struct.unpack("<H6xH2xIiI", m)
uc.hook_add(UC_HOOK_CODE, lambda *_: posts.append((e.arg(0),) + unpack(bytes(uc.mem_read(e.arg(1), 24)))),
            begin=0x080AED14, end=0x080AED14)
e.call("master_alloc", 0x24070000, 128)
e.meter_up()
e.call(word(0x080CAB64), count=50_000_000)                            # the scale table
e.call(0x0808C158, word(0x08097820), count=200_000_000)               # the parameter registry
for n in range(2):                                                    # pads 1 and 2: stock's pad defaults, sample mode
    pad = APP_PADS + n * 0x30
    e.call(0x08090298, pad, count=200_000_000)
    e.w32(MSG, 3)                                                     # cell type 3: a pad
    e.call(0x08094A1C, pad, MSG, count=50_000_000)
    e.call(0x0804604A, pad + 0x18)
e.call(0x080B8C0C, VIEW, count=200_000_000)
e.call("master_block")
MEM = r0()
e.call("b2_live")
check("master_block() and b2_live() succeed: the hooked entry points run", MEM and r0() == 1, (hex(MEM), r0()))
STATE = MEM + 0x56800 + 0x37700                                       # dyn_state (dyn.h)
ENV2 = MEM + 0x56800 + 0x4A810
UI_LXR_TAB = ENV2 + 0x1C + 16 * 12 + 16 * 32 * 20 + 5 * 0x2C0 + 2     # env2_state.ui_lxr_tab
e.w32(STATE + 0x80, LST)
e.call("lxr_init", LST, count=5_000_000)
uc.mem_write(STATE + 0x90, bytes([1]) + bytes(15))                    # pad 1 is an LXR Drum 1, the others are not


# ---- what the unit does to the view ----
clock = [1000]
page_of = {}                                  # the mutation at the end: another page than the one asked for
cell_now = [LXR_PAD]


def tick():
    e.call(word(VT), VIEW, FLAGS, count=20_000_000)


def note(kind, cell=0, w3=0, w4=0):
    uc.mem_write(MSG, struct.pack("<HHIHHIiI", kind, 0, TAG, cell, 0, w3 & 0xFFFFFFFF, w4, 0))
    e.call(word(VT + 0x34), VIEW, MSG, count=200_000_000)


def message(widget, kind, w3=0):
    uc.mem_write(MSG, struct.pack("<HHIHHIiI", kind, 0, TAG, 0, 0, w3, 0, 0))
    e.call(e.r32(e.r32(widget) + 0x30), widget, MSG, count=200_000_000)
    return r0()


def open_view(cell, page):
    cell_now[0] = cell
    uc.mem_write(REF, struct.pack("<IHH", REF_TAG, cell, 0))
    e.call(0x080B87B4, VIEW, REF, page_of.get(page, page), count=200_000_000)
    note(0x66, cell)
    tick()


def app_set(cell, param, value, extra=0):
    uc.mem_write(REF, struct.pack("<IHH", REF_TAG, cell, 0))
    e.w32(STACK, extra)
    e.call("chop_set", APP, REF, param, value, count=50_000_000)


def left_view():
    return [p[1:] for p in posts if p[0] == VIEW]


def pump():
    """The app and the GUI: act on what left the view, deliver what the app queued, one frame."""
    sent = left_view()
    posts.clear()
    for kind, cell, w3, w4, w5 in sent:
        if kind == 0x6E:
            app_set(cell, w3, w4, w5)
        elif kind == 0x12E:
            open_view(cell, w3)
    for m in queue[:]:
        kind, cell, w3, w4, _ = unpack(m)
        note(kind, cell, w3, w4)
    queue.clear()
    tick()
    posts.clear()


def hit(x, y):
    """Stock's touch hit test (vtable + 0x28), y up. The widget found, or 0."""
    uc.mem_write(PT, struct.pack("<ii", x, y))
    e.w32(OUT, 0)
    e.call(word(VT + 0x28), VIEW, PT, OUT)
    return e.r32(OUT) & 0xFFFFFFFF if r0() else 0


def tap(x, y):
    """Finger down and up at a point. -> what left the view on each."""
    w = hit(x, y)
    if not w:
        return None, None
    posts.clear()
    vt = e.r32(w)
    e.call(e.r32(vt + 0x10), w, 0, count=200_000_000)                 # press: posts type 1
    down = left_view()
    posts.clear()
    e.call(e.r32(vt + 0x18), w, 0, count=200_000_000)                 # release: type 2
    up = left_view()
    pump_from(up)
    return down, up


def pump_from(up):
    posts[:] = [(VIEW,) + p for p in up]
    pump()


def tab(i):
    return VIEW + 0x104F8 + i * 0xA0


def rect(w):
    return tuple(e.r32(w + 4 + 4 * k) for k in range(4))


def hidden(w):
    return e.r8(w + 0x30)


def tap_tab(i):
    x, y, w, h = rect(tab(i))
    return tap(x + w // 2, y + h // 2)


def lit():
    return [i for i in range(6) if e.r8(tab(i) + 0x96)]


def flag():
    return e.r8(UI_LXR_TAB)


def page_now():
    return e.r32(VIEW + 0xF6CC)


def knob(i):
    return KNOB0 + i * KNOB_SZ


def shown():
    """The parameters of the knobs on screen, by place (0..3 left block, 4..7 right)."""
    return {i: e.r16(knob(i) + 0x94) for i in range(8) if not hidden(knob(i))}


def grid_up():
    return not hidden(GRID) and hidden(LIST) == 1


def stored(param):
    pad = APP_PADS + cell_now[0] * 0x30
    e.call("lxr_param_idx", param)
    if r0() < 0x80000000:
        e.call("lxr_get_param_b2", MEM, LST, cell_now[0], param)
    else:
        e.call(0x08093E9C, pad, param)
    return struct.unpack("<i", struct.pack("<I", r0()))[0]


def expected_place(phys, block):
    """0x080a86a0: a physical knob (0 TL, 1 BL, 2 TR, 3 BR) turns the same place in the selected block of four
    (grid + 0x3c); over a gap in the right column it takes the knob on its left."""
    i = block * 4 + phys
    if hidden(knob(i)) and phys > 1:
        i -= 2
    return None if hidden(knob(i)) else i


def turn(phys):
    """One turn, no app answer yet. -> (place it should act on, value before, 0x6e edits the knob sent, out of the view)"""
    i = expected_place(phys, e.r32(GRID + 0x3C))
    k = knob(phys if i is None else i)
    counts = -800 if e.r32(k + 0x84) * 2 >= e.r32(k + 0x88) else 800  # away from the nearer end: it always can move
    before = None if i is None else stored(e.r16(k + 0x94))
    clock[0] += 1000
    e.w32(word(0x080A9670), clock[0])
    posts.clear()
    note(0x32, cell_now[0], phys, counts)
    edits = [p[3:5] for p in posts if p[1] == 0x6E and p[0] != VIEW and p[0] != GRID]
    return i, before, edits, [p[2:4] for p in left_view() if p[0] == 0x6E]


def turn_ok(phys, lxr, errs, when):
    before_shown = shown()
    i, before, edits, out = turn(phys)
    if i is None:
        if edits or out:
            errs.append(f"{when}: knob {phys} has no parameter but sent {edits or out}")
        return None
    param = before_shown[i]
    if len(edits) != 1 or edits[0][0] != param or edits[0][1] == before:
        errs.append(f"{when}: knob {phys} (param {param:#x} = {before}) sent {edits}")
        return None
    if lxr:                                                           # ours: straight into the LXR state, not to the app
        if out or stored(param) != edits[0][1]:
            errs.append(f"{when}: {param:#x} -> {edits[0][1]}, LXR state {stored(param)}, app got {out}")
    elif out != edits:
        errs.append(f"{when}: {param:#x} -> {edits}, the app got {out}")
    pump()
    if stored(param) != edits[0][1]:
        errs.append(f"{when}: {param:#x} -> {edits[0][1]}, stored {stored(param)}")
    return param


def knob_page(lxr=False, prep=lambda: None):
    """Every physical knob in every block, on the page that is open: a turn, a second one, one after a 0x66 note and
    one after message 0x14e. -> (errors, the parameters that were edited)"""
    errs, moved = [], set()
    if not grid_up():
        errs.append(f"page {page_now()}: grid hidden {hidden(GRID)}, list hidden {hidden(LIST)}")
    ids = shown()
    for block in range(2):
        places = [i for i in ids if i // 4 == block]
        if not places:
            continue
        for phys in range(4):
            for when in ("first turn", "second turn", "after 0x66", "after 0x14e"):
                prep()
                message(knob(places[0]), 0x169)                       # a tap on a knob selects its block
                if e.r32(GRID + 0x3C) != block:
                    errs.append(f"block {block} not selected")
                if when == "after 0x66":
                    note(0x66, cell_now[0])
                    tick()
                elif when == "after 0x14e":
                    message(VIEW, 0x14E)
                p = turn_ok(phys, lxr, errs, f"block {block}, {when}")
                if p is not None:
                    moved.add(p)
                if not grid_up():
                    errs.append(f"block {block}, {when}: the grid went away")
    if shown() != ids:
        errs.append(f"the knobs changed: {shown()} was {ids}")
    return errs, moved


def layout(want):
    """-> what is wrong with the tab bar when it should show these tabs"""
    errs = []
    if hidden(BAR1) or not hidden(BAR0):
        errs.append("bar 1 is not the bar shown")
    vis = [i for i in range(6) if not hidden(tab(i))]
    names = [e.cstr(tab(i) + 0x65) for i in vis]
    if vis != want or names != [LABELS[i] for i in want]:
        errs.append(f"tabs {vis} {names}")
    end = 0
    for i in vis:                                                     # stock leaves a 1 px line right of each tab
        x, y, w, h = rect(tab(i))
        if x != end or w < 40 or (y, h) != (0, 38):
            errs.append(f"tab {i} at {(x, y, w, h)}, the last ended at {end}")
        end = x + w + 1
    if end != 320:
        errs.append(f"the tabs end at {end}")
    if [e.r32(tab(i) + 0x14) for i in range(6)] != list(range(0x12F, 0x135)):
        errs.append("ids")
    return errs


# ---- 1. the tab bar ----
STOCK_TABS, LXR_TABS = [MAIN, POS, LFO, FX, CONF], [MAIN, LFO, FX, CONF, LXR]      # LXR 0k: Pos hidden
posts.clear()
stock_rects = [rect(tab(i)) for i in range(5)]                        # as stock's constructor placed them
check("stock's five tabs are 64 px each", [r[0] for r in stock_rects] == [0, 64, 128, 192, 256], stock_rects)
open_view(SAMPLE_PAD, 0)
check("sample pad at boot: five tabs, the sixth hidden", not layout(STOCK_TABS) and hidden(tab(LXR)), layout(STOCK_TABS))
for go in range(2):
    open_view(LXR_PAD, 0)
    check(f"LXR pad ({go + 1}): Main LFO FX Conf LXR fill 320 px, no Pos", not layout(LXR_TABS), layout(LXR_TABS))
    open_view(SAMPLE_PAD, 0)
    check(f"back on a sample pad ({go + 1}): five tabs on stock's own rects",
          not layout(STOCK_TABS) and hidden(tab(LXR)) and [rect(tab(i)) for i in range(5)] == stock_rects,
          (layout(STOCK_TABS), [rect(tab(i)) for i in range(5)]))

# ---- 5. touch ----
open_view(LXR_PAD, 0)
x, y, w, h = rect(tab(LXR))
check("a touch at the middle of the LXR tab finds its button", hit(x + w // 2, y + h // 2) == tab(LXR),
      hex(hit(x + w // 2, y + h // 2)))
check("so do the other four, and nothing finds Pos", [hit(rect(tab(i))[0] + 20, 19) for i in LXR_TABS] == [tab(i) for i in LXR_TABS])
open_view(SAMPLE_PAD, 0)
check("a sample pad has no sixth tab to touch: Conf is there", hit(x + w // 2, 19) == tab(CONF), hex(hit(x + w // 2, 19)))

# ---- 4. tab taps ----
open_view(LXR_PAD, 0)
check("page 0: only Main is lit", lit() == [MAIN], lit())
down, up = tap_tab(LXR)
check("LXR from page 0: the press posts nothing", down == [], down)
check("... the release posts 0x12e with page 3 and sets the flag",
      up == [(0x12E, LXR_PAD, 3, 0, 0)] and flag() == 1, (up, flag()))
check("... and page 3 opens with only LXR lit", page_now() == 3 and lit() == [LXR], (page_now(), lit()))
lxr_ids = shown()
for go in range(2):
    _, fx_up = tap_tab(FX)
    fx_ids = shown()
    check(f"FX while on LXR ({go + 1}): flag off, the FX knobs, FX lit",
          flag() == 0 and page_now() == 3 and lit() == [FX] and fx_ids.get(0) == P_INS, (flag(), lit(), fx_ids))
    down, up = tap_tab(LXR)
    check(f"... with no page post ({go + 1}): the page is already open", not [p for p in fx_up if p[0] == 0x12E], fx_up)
    check(f"LXR while on FX ({go + 1}): no page post, the LXR knobs, LXR lit",
          down == [] and not [p for p in up if p[0] == 0x12E] and flag() == 1 and page_now() == 3 and lit() == [LXR] and
          shown() == lxr_ids != fx_ids, (down, up, flag(), lit(), shown()))
for i, page in ((MAIN, 0), (LFO, 2), (CONF, 4)):             # FX: above
    if not flag():
        tap_tab(LXR)
    was = (flag(), lit())
    down, up = tap_tab(i)
    check(f"{LABELS[i]} from LXR: clears the flag, posts its own page {page}, only it is lit",
          was == (1, [LXR]) and (0x12E, LXR_PAD, page, 0, 0) in up and flag() == 0 and page_now() == page and
          lit() == [i], (was, up, flag(), page_now(), lit()))
tap_tab(LXR)
open_view(SAMPLE_PAD, 3)
check("LXR tab open, then a sample pad: its FX page, only FX lit", lit() == [FX] and shown().get(0) == P_INS, (lit(), shown()))
open_view(LXR_PAD, 3)
check("... and the LXR pad again: one tab lit, matching its knobs",
      lit() == [LXR if flag() else FX] and shown() == (lxr_ids if flag() else fx_ids), (flag(), lit(), shown()))
note(0x66, LXR_PAD)
tick()
check("a parameter-change note leaves one tab lit", len(lit()) == 1, lit())

# ---- Pos: on a sample pad it works, an LXR pad never stays there ----
open_view(SAMPLE_PAD, 0)
tap_tab(POS)
check("a sample pad still opens Pos: page 1, the list up, Pos lit",
      page_now() == 1 and not grid_up() and lit() == [POS], (page_now(), grid_up(), lit()))
open_view(LXR_PAD, 0)
main_ids = shown()
_, main_moved = knob_page()                                           # Main opened directly. Gain 4 and Cutoff 0xc8 rest in a centre
check("Main opened directly: at least seven of its knobs edit",        # detent (stock, the same on a sample pad)
      len(main_moved) >= 7, [hex(m) for m in main_moved])
for was_flag in (0, 1):                                               # the LXR tab was the last one used, or not
    tap_tab(LXR if was_flag else FX)
    open_view(SAMPLE_PAD, 1)
    open_view(LXR_PAD, 1)
    check(f"an LXR pad opened on Pos (LXR tab used before: {was_flag}) shows Main: knobs up, only Main lit",
          page_now() == 0 and grid_up() and lit() == [MAIN] and shown() == main_ids, (page_now(), grid_up(), lit(), shown()))
    _, moved = knob_page()
    check("... and its knobs edit the same as on Main opened directly", moved == main_moved, [hex(m) for m in moved ^ main_moved])
open_view(SAMPLE_PAD, 1)
uc.mem_write(STATE + 0x90, bytes([1, 1]) + bytes(14))                 # the pad on screen turns into an LXR pad
tick()
check("a pad on Pos that becomes an LXR pad goes to Main", page_now() == 0 and lit() == [MAIN] and not layout(LXR_TABS),
      (page_now(), lit(), layout(LXR_TABS)))
uc.mem_write(STATE + 0x90, bytes([1]) + bytes(15))
tick()
check("... and back to a sample pad: stock's five tabs, Main lit", lit() == [MAIN] and not layout(STOCK_TABS),
      (lit(), layout(STOCK_TABS)))
open_view(LXR_PAD, 0)

# ---- 2 + 3. the knobs ----
tap_tab(LFO)
check("LFO tab: page 2, the grid up, LFO 1 and LFO 2 on the knobs",
      page_now() == 2 and grid_up() and shown() == {0: 8, 1: 9, 2: 0xB, 4: 0x1A9, 5: 0x1AA, 6: 0x1AB, 7: 0x1AC}, shown())
errs, moved = knob_page()
check("LFO tab: every knob edits its parameter, also after 0x66, 0x14e and a second turn", not errs, errs[:4])
check("... among them LFO 1 Waveform, Rate and Depth, and LFO 2's four",
      moved == {8, 9, 0xB, 0x1A9, 0x1AA, 0x1AB, 0x1AC}, [hex(m) for m in moved])


def ins(kind):
    def prep():                                                       # the Type knob changes the page: put it back
        if stored(P_INS) != kind:
            app_set(cell_now[0], P_INS, kind)
            pump()
    return prep


tap_tab(FX)
ins(0)()
errs, moved = knob_page(prep=ins(0))
check("FX tab, no insert: the Type knob works, the empty places send nothing", not errs and moved == {P_INS}, errs[:4])
ins(1)()
check("FX tab, Phaser: eight knobs", len(shown()) == 8, shown())
errs, moved = knob_page(prep=ins(1))
check("FX tab, Phaser: every knob edits its parameter, also after 0x66, 0x14e and a second turn",
      not errs and moved == set(shown().values()), (errs[:4], [hex(m) for m in moved]))

tap_tab(LXR)
check("LXR tab: the grid up, Drum 1's eight knobs", grid_up() and len(shown()) == 8, shown())
errs, moved = knob_page(lxr=True)
check("LXR tab: every knob edits the LXR state, also after 0x66, 0x14e and a second turn",
      not errs and moved == set(shown().values()), (errs[:4], [hex(m) for m in moved]))
tap(249, 201)                                                         # "..."
tap(280, 169)                                                         # Page 2
ids2 = shown()
check("LXR tab, Page 2 by its own buttons: eight other knobs", len(ids2) == 8 and not set(ids2.values()) & moved, ids2)
errs, moved = knob_page(lxr=True)
check("LXR tab, Page 2: every knob edits the LXR state", not errs and moved == set(ids2.values()),
      (errs[:4], [hex(m) for m in moved]))
P_AMT = 0x186


def pamt(value, counts=0):
    """P.AMT set to value, then perhaps one turn -> (stored, the text under the knob, needle, its range)"""
    app_set(cell_now[0], P_AMT, value)
    pump()
    note(0x66, cell_now[0])
    message(VIEW, 0x14E)
    tick()
    message(knob(0), 0x169)
    if counts:
        clock[0] += 1000
        e.w32(word(0x080A9670), clock[0])
        posts.clear()
        note(0x32, cell_now[0], 0, counts)
        pump()
        tick()
    k = knob(0)
    text = [t.decode() for t in bytes(uc.mem_read(k + 0xA0, 0x100)).split(b"\0") if t[:1] in (b"+", b"-")]
    return stored(P_AMT), text[:1], e.r32(k + 0x84), e.r32(k + 0x88)


got = [pamt(v) for v in (-1000, 0, 300, 1000, 1500, 2000)]
check("P.AMT: to 1.00 what it was, on to 2.00; the needle grows all the way (stock's +-100 % knob stops at 1000)",
      [g[0] for g in got] == [-1000, 0, 300, 1000, 1500, 2000] and [g[1] for g in got] == [["-1.00"], ["+0.00"], ["+0.30"], ["+1.00"], ["+1.50"], ["+2.00"]]
      and all(a[2] < b[2] < b[3] for a, b in zip(got, got[1:])), got)
ends = [pamt(1900, 30000)[0], pamt(-900, -30000)[0], pamt(1000, 300)[0] > 1000]
check("P.AMT: the knob turns past 1.00 and stops at the ends", ends == [2000, -1000, True], ends)
tap(200, 169)                                                         # Page 1 again
tap(249, 201)

# ---- 6. the rule, whatever the tabs are ----
bad = []
for i in LXR_TABS:
    tap_tab(i)
    knobs = i in (MAIN, LFO, FX, LXR)
    if grid_up() != knobs or (page_now() in KNOB_PAGES) != knobs:
        bad.append((LABELS[i], page_now(), grid_up()))
check("every LXR tab with knobs sits on a stock knob page (0, 2, 3), the lists on 1 and 4", not bad, bad)

# ---- the test bites: the old bug, made in emulator memory and registers only ----
# On the sample pad (an LXR pad now leaves page 1 by itself): LFO opens stock's page 1, and our page builder puts the LFO's list there (env2_pages_b2's page argument 1 -> 2).
page_of[2] = 1
uc.hook_add(UC_HOOK_CODE, lambda *_: uc.reg_read(UC_ARM_REG_R3) == 1 and uc.reg_write(UC_ARM_REG_R3, 2),
            begin=e.sym["env2_pages_b2"], end=e.sym["env2_pages_b2"])
open_view(SAMPLE_PAD, 0)
tap_tab(LFO)
right_list = shown().get(1) == 9 and shown().get(4) == 0x1A9
errs, moved = knob_page()
check("the LFO list on page 1 (the old bug) is caught: grid down, dead knobs",
      right_list and page_now() == 1 and not grid_up() and not moved and len(errs) > 8, (right_list, page_now(), moved, errs[:3]))
tap_tab(LFO)
uc.mem_write(GRID + 0x30, b"\0")                                      # as LXR 0h tried: the grid forced up
uc.mem_write(LIST + 0x30, b"\1")
dead = [turn(k)[2] for k in range(4)]
check("... and forcing the grid visible there does not wake them", dead == [[]] * 4, dead)

print("ALL PASS" if not fails else f"{fails} FAILED")
sys.exit(1 if fails else 0)
