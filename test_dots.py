"""The three-dots menu on the note editor (FOL 1e: src/pianostrip2.c, with genpage2.c's knob hook), under Unicorn.

Real firmware runs for: the piano roll view built by its own constructor (FUN_080c04dc), its header row, stock's button and menu
constructors, rect / label / hide setters, the view's child list, stock's target search for a touch (FUN_080aeb5e) and the buttons'
own touch handlers (so a tap on a menu row is stock's press and release, not a message made up here), the view's message handler
(pf_view_msg -> ps_msg_b2 -> stock's FUN_080c0a40: the Event toggle at 0x080c1122), the roll's per-frame tick, the knob
notification (ps_note -> gen_note_b2 -> dots_knob), our code in bank 2 (BANK2_NEW=1).
Stubbed (recorded): messages to the app (FUN_080aed14: what a setting asks the app for; a stored role is written into the stand-in
store as the app's handler would), the app's cell lookup and setting read (stand-ins keyed by store address), the drawing primitives.
NOT run: the glass (this is where the rows are, not how they look: preview.py --page dots draws them), the real app applying the posted
setting, GEN's own page (test_genpage.py runs it; here the GEN row only has to ask it to open).
Checked: the header (the mode button widened, "..." 62 wide, Event hidden, no relayout later); the menu's four rows, their ids and
labels, the five stock items hidden and not reachable by touch; touch hit-testing of "..." and every row through stock's target search;
GEN row (the page asks to open; a Pads roll: nothing), EVENT row (stock's toggle, lit while on, off again from the menu), AUTO (grey,
inert); a Drum sequence (CLR first); FOLLOW (title, the three values of this sequence and pattern A .. D, Role lit first, a tap lights a
row, one step a detent, the limits, Role through the matrix's order with stored roles posted to the app and new ones in the block,
Independence / Link marking the project changed, Link skipping itself); no knob reaches the roll or the Event bar with the menu open;
BACK, a tap outside and leaving the page close it; a late release does nothing; the three values survive a project save and load.
"""
import os
import re
import struct
import sys

os.environ["BANK2_NEW"] = "1"

src = open("test_pianostrip.py", encoding="utf-8").read()
G = {"__name__": "dots"}
exec(compile(src[:src.index('check("before the block: the roll is stock\'s 320 x 182"')], "test_pianostrip.py", "exec"), G)
e, check, V, R, MSG, SDRAM, PRISM, KEY, STRIP = G["e"], G["check"], G["V"], G["R"], G["MSG"], G["SDRAM"], G["PRISM"], G["KEY"], G["STRIP"]
msg, tick, rect, posted, full, keys = G["msg"], G["tick"], G["rect"], G["posted"], G["full"], G["keys"]
roll_touch, VMSG, TICK, img = G["roll_touch"], G["VMSG"], G["TICK"], G["img"]
TICKS = 0x2401F1A4
APPB = 0x24020088
SEQC = 0x24021C88
FB = SDRAM + PRISM + 0x437E0
LINK, INDEP, ROLE = FB + 16, FB + 96, FB + 176
MENU = V + 0xBC10
GEN_OPEN = SDRAM + PRISM + 0x3F110 + 0x2940 + 72            # struct gen_page.open (genpage.h)
EDIT, MODE, EVENTB, GRID2 = V + 0xB8BC, V + 0xE230, V + 0xB81C, V + 0xBA10
VNOTE = struct.unpack_from("<I", img, 0x080F168C - 0x08040000)[0]
e.stub(0x080B5758)                                           # the app's queue
reached = []
e.stub(0x080C130C, lambda: reached.append(e.r16(e.arg(1))), value=1)      # stock's roll notification (FUN_080c130c): the roll's and the Event bar's knobs
e.uc.mem_map(0x70018000, 0x1000)

# the app's stand-ins: a store per (seq, layer), its role, the edited layer of every cell
ROLES, LAYER, APPLIED = {}, {"v": 0}, []


def store_of(rid, layer):
    return SEQC + (rid >> 4 & 15) * 0x370 + (rid & 15) * 0xB0 + layer * 0x2C


e.stub(0x08097CE8, lambda: e.ret(store_of(e.r16(e.arg(1) + 4), e.arg(2))))
e.stub(0x08093E9C, lambda: e.ret(ROLES.get(e.arg(0), 0) if e.arg(1) == 0x163 else LAYER["v"] if e.arg(1) == 0xC0 else 0))


PENDING = []


def app_post():
    """FUN_080aed14(widget, msg): a button's click goes up to its parent, the roll view (queued: delivered after the touch returns); a
    message the view itself posts goes to the app, whose set handler would write a 0x6e setting into the cell's edited pattern"""
    m = bytes(e.uc.mem_read(e.arg(1), 0x18))
    typ = struct.unpack_from("<H", m)[0]
    if e.arg(0) != V and typ in (1, 2):
        PENDING.append(m)
        return
    posted.append(typ)
    full.append(m)
    if typ == 0x6E:
        cell, param, value = struct.unpack_from("<H", m, 8)[0], struct.unpack_from("<I", m, 0xC)[0], struct.unpack_from("<i", m, 0x10)[0]
        APPLIED.append((cell, param, value))
        if param == 0x163:
            ROLES[store_of(cell & 0xFF, LAYER["v"])] = value


e.stub(0x080AED14, app_post)

e.w32(0x38800F70, SDRAM)
e.w32(0x38800F74, SDRAM ^ KEY)
e.w32(STRIP, 0)
e.uc.mem_write(V + 0xB490, struct.pack("<IHH", 0x080CFBA4, 0x100, 0))        # Seq 1
e.call("follow_get", SDRAM)                                   # the follow block, started


def frame(t):
    e.w32(TICKS, t)
    tick()


def touch(x, y, t=None):
    """a finger down and up at (x, y): stock's target search, then the found widget's own down and up handlers (vtable slots 4 and 6)"""
    if t is not None:
        e.w32(TICKS, t)
    e.uc.mem_write(0x70018080, struct.pack("<3i", x, y, 0))
    e.uc.mem_write(0x70018088, bytes(4))
    e.call(0x080AEB5E, V, 0x70018080, 0x70018088, count=50_000_000)
    w = e.r32(0x70018088) & 0xFFFFFFFF
    if not w:
        return 0
    vt = e.r32(w) & 0xFFFFFFFF
    for slot in (4, 6):
        e.call(e.r32(vt + 4 * slot) & ~1, w, 0x70018080, count=50_000_000)
        while PENDING:                                       # the click the widget posted goes up to the view's handler
            e.uc.mem_write(0x70018100, PENDING.pop(0))
            e.call(VMSG, V, 0x70018100, count=50_000_000)
    return w


def knob(k, detents, t=None):
    if t is not None:
        e.w32(TICKS, t)
    e.uc.mem_write(MSG, struct.pack("<HHIIIi", 0x32, 0, 0x080CFBA4, 0, k, int(400 * detents)) + bytes(8))
    roll_touch.clear()
    e.call(VNOTE, V, MSG, count=50_000_000)


text = lambda w: bytes(e.uc.mem_read(w + 0x65, 32)).split(b"\0")[0].decode()
hidden = lambda w: e.r8(w + 0x30)
lit = lambda w: e.r8(w + 0x96)
item = lambda i: MENU + 0x34 + 0xA0 * i
menu_open = lambda: e.r8(MENU + 0x30) == 0
colour = lambda w: e.r8(w + 0x34 + 0x53)
posts = lambda: [struct.unpack_from("<Hxxxx", m)[0] for m in full]


def centre(w):
    x, y, ww, h = rect(w)
    return x + ww // 2, y + h // 2


def reset_state():
    for a in (LINK, INDEP, ROLE):
        e.uc.mem_write(a, bytes(80))
    ROLES.clear()
    LAYER["v"] = 0
    APPLIED.clear()
    full.clear()
    posted.clear()


T = [30000]


def now(dt=20):
    T[0] += dt
    return T[0]


frame(now())
frame(now())

# ---------------------------------------------------------------- the header
check("first frame: the strip is built (the dots go on with it)", e.r32(STRIP) == 0x50535432)
check("\"...\": the EDIT button is 62 wide, against the right grid (x 216 .. 277)", rect(EDIT) == (216, 182, 62, 38), rect(EDIT))
check("... and reads \"...\"", text(EDIT) == "...", text(EDIT))
check("the mode button keeps its place and gets the room that is left: x 78, 137 wide", rect(MODE) == (78, 182, 137, 38), rect(MODE))
check("the Event button is hidden (stock's, still there for its toggle)", hidden(EVENTB) == 1)
check("the right grid and the first two header widgets are where stock put them",
      rect(GRID2) == (279, 182, 38, 38) and rect(V + 0xB95C) == (0, 182, 38, 38) and rect(V + 0xBAC4) == (39, 182, 38, 38),
      (rect(GRID2), rect(V + 0xB95C), rect(V + 0xBAC4)))
for k in range(30):
    frame(now(10))
check("no relayout by stock: 30 more frames, the same rects", rect(EDIT) == (216, 182, 62, 38) and rect(MODE) == (78, 182, 137, 38) and hidden(EVENTB) == 1)
check("the menu is shut and its rows are GEN, EVENT, FOLLOW, AUTO, ids 0x28 0x29 0x2a 0x25",
      not menu_open() and [text(item(i)) for i in range(4)] == ["GEN", "EVENT", "FOLLOW", "AUTO"]
      and [e.r32(item(i) + 0x14) for i in range(4)] == [0x28, 0x29, 0x2A, 0x25], [text(item(i)) for i in range(4)])
check("the other five stock items (Import, Clear Sel, the folds, Double) are hidden",
      all(hidden(item(i)) == 1 for i in range(4, 9)) and all(hidden(item(i)) == 0 for i in range(4)))
check("rows: 116 x 31, right edge under \"...\" (x 162 .. 277), 35 apart from y 147 down",
      [rect(item(i)) for i in range(4)] == [(162, 147 - 35 * i, 116, 31) for i in range(4)], [rect(item(i)) for i in range(4)])
check("AUTO is grey (label colour 9), the others normal (3)", [colour(item(i)) for i in range(4)] == [3, 3, 3, 9], [colour(item(i)) for i in range(4)])
check("the Fold, Copy, Clear and Double strip buttons are still there", all(hidden(G["BTN"] + 0xB4 * i) == 0 for i in range(4)))

# ---------------------------------------------------------------- touch: "..." and the rows through stock's target search
w = touch(*centre(EDIT), now())
check("a touch on \"...\": stock's target search finds the EDIT button and its menu opens", w == EDIT and menu_open(), (hex(w), menu_open()))
frame(now())
w = touch(220, 160, now())
check("a touch on the first row finds that row (id 0x28)", w == item(0), hex(w))
check("... the GEN row asks the GEN page to open (gen_page.open), the menu shuts, stock's Cut never ran",
      e.r8(GEN_OPEN) == 1 and not menu_open() and 0x56 not in posts(), (e.r8(GEN_OPEN), menu_open()))
e.uc.mem_write(GEN_OPEN, b"\x00")
# GEN's own page is not on in this rig: the page asked, that is all. BACK from it is genpage2's (test_genpage.py)

# ---------------------------------------------------------------- EVENT: stock's toggle, lit while on
touch(*centre(EDIT), now())
frame(now())
check("the menu reopens", menu_open())
touch(220, 125, now())
frame(now())
check("the EVENT row: stock's toggle ran (Event is on), the menu shut", e.r8(V + 0xB8B2) == 1 and not menu_open(), (e.r8(V + 0xB8B2), menu_open()))
check("... the roll gave 16 px to the Event bar (stock's FUN_080c0480: 134 high above the strip)", rect(V + 0x38)[3] == 134, rect(V + 0x38))
touch(*centre(EDIT), now())
frame(now())
check("with Event on the EVENT row is lit", lit(item(1)) == 1 and lit(item(0)) == 0, (lit(item(1)), lit(item(0))))
touch(220, 125, now())
frame(now())
check("the EVENT row again: Event is off (the menu is the toggle), the row is not lit", e.r8(V + 0xB8B2) == 0 and not menu_open(), e.r8(V + 0xB8B2))
touch(*centre(EDIT), now())
frame(now())
check("... and EVENT is not lit when it is reopened", lit(item(1)) == 0)

# ---------------------------------------------------------------- AUTO: inert
touch(220, 55, now())
frame(now())
check("AUTO: nothing happens (the menu stays open, no message, no page)", menu_open() and not full and e.r8(V + 0xB8B2) == 0, full)

# ---------------------------------------------------------------- the stock items are not reachable, and a late release does nothing
for (x, y) in ((100, 160), (230, 60), (20, 20)):
    w = touch(x, y, now())
    check(f"a touch at ({x}, {y}) reaches no hidden stock item (Cut ... Fold)", w not in [item(i) for i in range(4, 9)], hex(w))
frame(now())
e.uc.mem_write(MSG, struct.pack("<H", 7) + bytes(30))         # BACK: the menu shuts (the release of a finger that was on a row comes late)
e.call(e.sym["ps_key"], APPB, MSG, count=50_000_000)
frame(now())
for ident in (0x28, 0x29, 0x2A, 0x25):
    full.clear()
    r = msg(2, ident, now())
    check(f"a late release of row id {ident:#x} (menu shut) does nothing: no stock action, no message", not full and not r and e.r8(V + 0xB8B2) == 0 and not menu_open() and e.r8(GEN_OPEN) == 0, (full, r))
    frame(now())
for ident in (0x28, 0x29, 0x2A, 0x25):
    full.clear()
    r = msg(1, ident, now())
    check(f"a press of row id {ident:#x} is taken too (never on to stock)", not full and not r)
    frame(now())

# ---------------------------------------------------------------- BACK, a tap outside, leaving the page
BACK = 7
touch(*centre(EDIT), now())
frame(now())
check("menu open", menu_open())
keys.clear()
e.uc.mem_write(MSG, struct.pack("<H", BACK) + bytes(30))
e.call(e.sym["ps_key"], APPB, MSG, count=50_000_000)
frame(now())
check("BACK with the menu open: the app's key handler is not called (the page stays), the next frame shuts it", not keys and not menu_open(), (keys, menu_open()))
touch(*centre(EDIT), now())
frame(now())
touch(20, 20, now())                                         # outside the rows: the menu's own surface
frame(now())
check("a tap outside the rows shuts the menu", not menu_open())
touch(*centre(EDIT), now())
frame(now())
frame(now(400))                                              # the page was left and entered again (a frame after a gap)
check("leaving the page with the menu open: it is shut when the page is back", not menu_open() and lit(EDIT) == 0, (menu_open(), lit(EDIT)))

# ---------------------------------------------------------------- knobs
touch(*centre(EDIT), now())
frame(now())
roll_touch.clear()
reached.clear()
knob(0, 3, now())
knob(3, -2, now())
check("menu open (not FOLLOW): every knob is taken: none reaches stock's roll / Event bar handler, the roll's own handlers, or the app",
      not reached and not roll_touch and not full, (reached, roll_touch, full))
e.uc.mem_write(MSG, struct.pack("<H", 7) + bytes(30))
e.call(e.sym["ps_key"], APPB, MSG, count=50_000_000)
frame(now())
for kn in range(4):
    knob(kn, 1, now())
check("menu shut: the four knobs reach stock's roll / Event bar handler again (the menu does not eat them)", len(reached) == 4, reached)

# ---------------------------------------------------------------- FOLLOW
reset_state()
LAYER["v"] = 0
ROLES[store_of(0x00, 0)] = 2                                 # Seq 1, pattern A: stored role Bass
e.uc.mem_write(INDEP, bytes([40]))
touch(*centre(EDIT), now())
frame(now())
w = touch(220, 90, now())                                    # FOLLOW
frame(now())
check("FOLLOW: the menu stays open, a title and the three values", menu_open() and text(item(0)) == "FOLLOW" and
      [text(item(i)) for i in (1, 2, 3)] == ["Role: Bass", "Independence: 40", "Link: None"], [text(item(i)) for i in range(4)])
check("... the rows are 212 wide, centred (x 54), the fourth has a normal label colour",
      [rect(item(i)) for i in range(4)] == [(54, 147 - 35 * i, 212, 31) for i in range(4)] and colour(item(3)) == 3)
check("... Role is lit, the title and the others are not", [lit(item(i)) for i in range(4)] == [0, 1, 0, 0], [lit(item(i)) for i in range(4)])
roll_touch.clear()
knob(2, 1, now())
frame(now())
check("a knob in FOLLOW (any of the four): Role +1 (Bass -> Melody), posted to the app as stored role 3, the block's role stays 0",
      APPLIED == [(0x100, 0x163, 3)] and e.r8(ROLE) == 0 and text(item(1)) == "Role: Melody" and not roll_touch, (APPLIED, text(item(1))))
knob(0, 4, now())
frame(now())
check("... four detents more: Perc, Kick, Snare, Hihat (a stored role: one post with the value it ends on)", text(item(1)) == "Role: Hihat" and [a[2] for a in APPLIED] == [3, 7], (text(item(1)), APPLIED))
knob(1, 6, now())
frame(now())
check("... six more: Clap 8, Acid 9, Pad 10, Drone 11, Glitch 12, Shadow 13: the last is the block's own (13), the stored one set to 0",
      text(item(1)) == "Role: Shadow" and e.r8(ROLE) == 13 and APPLIED[-1][2] == 0 and [a[2] for a in APPLIED] == [3, 7, 0], (text(item(1)), e.r8(ROLE), APPLIED))
n = len(APPLIED)
knob(3, 2, now())
frame(now())
check("... Harmony 14, Counter 15: only the block changes (no post; the stored role is 0 already)", e.r8(ROLE) == 15 and len(APPLIED) == n and text(item(1)) == "Role: Counter", (e.r8(ROLE), len(APPLIED)))
knob(0, 50, now())
frame(now())
check("... and up to the end, Drums 20, no wrap", e.r8(ROLE) == 20 and text(item(1)) == "Role: Drums", (e.r8(ROLE), text(item(1))))
knob(0, 1, now())
check("... one more detent at the end changes nothing", e.r8(ROLE) == 20)
knob(0, -7, now())
frame(now())
check("... back 7 from Drums: Shadow 13 (the block's), nothing posted", e.r8(ROLE) == 13 and text(item(1)) == "Role: Shadow" and len(APPLIED) == n)
knob(0, -13, now())
frame(now())
check("... down 13 more: None 0 (the block's role 0, the app told role 0 last)", e.r8(ROLE) == 0 and text(item(1)) == "Role: None" and APPLIED[-1][2] == 0, (e.r8(ROLE), APPLIED[-1]))
knob(0, -3, now())
check("... and not below None", e.r8(ROLE) == 0 and text(item(1)) == "Role: None")
# the stored role the app wrote is what the next frame reads (as the Mode Matrix would)
ROLES[store_of(0x00, 0)] = 9
frame(now())
check("a role set by the app (Acid) shows at once", text(item(1)) == "Role: Acid")
# a tap lights a row
touch(220, 55, now())                                        # the fourth row: Link
frame(now())
check("a tap on the Link row lights it (the rows do not step on a tap)", [lit(item(i)) for i in range(4)] == [0, 0, 0, 1] and text(item(3)) == "Link: None", [lit(item(i)) for i in range(4)])
touch(220, 90, now())                                        # the third row: Independence
frame(now())
check("a tap on the Independence row lights it", [lit(item(i)) for i in range(4)] == [0, 0, 1, 0] and e.r8(INDEP) == 40)
touch(220, 160, now())
frame(now())
check("a tap on the title lights nothing new", [lit(item(i)) for i in range(4)] == [0, 0, 1, 0])
# Independence
G["e"].uc.mem_write(APPB + 0x8CC4, b"\x00")
m0 = len(APPLIED)
knob(0, 1, now())
frame(now())
check("Independence: one a detent (40 -> 41), the project is marked changed, nothing posted to the app",
      e.r8(INDEP) == 41 and text(item(2)) == "Independence: 41" and e.r8(APPB + 0x8CC4) == 1 and len(APPLIED) == m0, (e.r8(INDEP), e.r8(APPB + 0x8CC4), len(APPLIED), m0))
knob(0, 80, now())
check("... clamped at 100, no wrap", e.r8(INDEP) == 100)
frame(now())
check("... and the label shows 100 in full", text(item(2)) == "Independence: 100", text(item(2)))
knob(2, -150, now())
check("... clamped at 0, no wrap", e.r8(INDEP) == 0)
knob(1, 0.25, now())
knob(1, 0.25, now())
knob(1, 0.25, now())
check("... three quarter detents are not a step", e.r8(INDEP) == 0)
knob(1, 0.25, now())
check("... the fourth makes one", e.r8(INDEP) == 1)
# Link
touch(220, 55, now())
frame(now())
e.uc.mem_write(APPB + 0x8CC4, b"\x00")
knob(0, 1, now())
frame(now())
check("Link: None -> Seq 2 (Seq 1 is itself: skipped), the project is marked changed", e.r8(LINK) == 2 and text(item(3)) == "Link: Seq 2" and e.r8(APPB + 0x8CC4) == 1, (e.r8(LINK), text(item(3))))
knob(0, 100, now())
check("... up to Seq 16, no wrap", e.r8(LINK) == 16)
knob(0, -1, now())
check("... down one: Seq 15", e.r8(LINK) == 15)
knob(0, -100, now())
check("... down to None (Seq 2 -> None passes Seq 1, itself, once), no wrap", e.r8(LINK) == 0)
knob(0, -1, now())
check("... and not below None", e.r8(LINK) == 0)
e.uc.mem_write(LINK, bytes([0]))
# leaving the box: BACK
e.uc.mem_write(MSG, struct.pack("<H", BACK) + bytes(30))
e.call(e.sym["ps_key"], APPB, MSG, count=50_000_000)
frame(now())
check("BACK in FOLLOW: the menu shuts, the four rows are GEN, EVENT, FOLLOW, AUTO again", not menu_open() and [text(item(i)) for i in range(4)] == ["GEN", "EVENT", "FOLLOW", "AUTO"]
      and colour(item(3)) == 9 and rect(item(0)) == (162, 147, 116, 31), [text(item(i)) for i in range(4)])
touch(*centre(EDIT), now())
frame(now())
touch(220, 90, now())
frame(now())
check("FOLLOW reopened: Role is lit again, no knob counts left over", [lit(item(i)) for i in range(4)] == [0, 1, 0, 0])
# a tap outside shuts FOLLOW too
touch(10, 10, now())
frame(now())
check("a tap outside the rows shuts FOLLOW; the four rows are back", not menu_open() and text(item(0)) == "GEN" and text(item(1)) == "EVENT")

# ---------------------------------------------------------------- the pattern being edited: B .. D
for layer in (1, 2, 3):
    reset_state()
    LAYER["v"] = layer
    n = layer * 20                                           # follow_index(Seq 1, layer)
    ROLES[store_of(0x00, layer)] = 2
    e.uc.mem_write(INDEP + n, bytes([10 * layer]))
    e.uc.mem_write(LINK + n, bytes([layer + 4]))
    touch(*centre(EDIT), now())
    frame(now())
    touch(220, 90, now())
    frame(now())
    check(f"pattern {'ABCD'[layer]}: FOLLOW shows that pattern's three values",
          [text(item(i)) for i in (1, 2, 3)] == ["Role: Bass", f"Independence: {10 * layer}", f"Link: Seq {layer + 4}"], [text(item(i)) for i in range(4)])
    knob(0, 1, now())
    frame(now())
    check(f"... a knob on Role goes to that pattern: the post is for Seq 1's edited pattern, pattern A's cell is untouched",
          APPLIED == [(0x100, 0x163, 3)] and ROLES.get(store_of(0x00, 0), 0) == 0 and ROLES[store_of(0x00, layer)] == 3, (APPLIED, ROLES))
    touch(220, 90, now())
    knob(0, 5, now())
    check(f"... Independence goes into that pattern's byte only", e.r8(INDEP + n) == 10 * layer + 5 and e.r8(INDEP) == 0, (e.r8(INDEP + n), e.r8(INDEP)))
    touch(10, 10, now())
    frame(now())

# ---------------------------------------------------------------- another sequence: Link skips itself there too
reset_state()
e.uc.mem_write(V + 0xB490, struct.pack("<IHH", 0x080CFBA4, 0x100 | 0x12, 0))      # row 1, col 2 = Seq 7
frame(now())
touch(*centre(EDIT), now())
frame(now())
touch(220, 90, now())
frame(now())
touch(220, 55, now())
frame(now())
i7 = 1 * 5 + 2
for k in range(6):
    knob(0, 1, now())
frame(now())
check("Seq 7: Link goes None, 1 .. 6 and then over itself to 8 (not 7)", e.r8(LINK + i7) == 6, e.r8(LINK + i7))
knob(0, 1, now())
check("... and the next detent skips Seq 7: 8", e.r8(LINK + i7) == 8, e.r8(LINK + i7))
knob(0, -1, now())
check("... back down it skips again: 6", e.r8(LINK + i7) == 6)
touch(10, 10, now())
frame(now())
e.uc.mem_write(V + 0xB490, struct.pack("<IHH", 0x080CFBA4, 0x100, 0))

# ---------------------------------------------------------------- a Pads roll or Automation: nothing to follow
reset_state()
e.uc.mem_write(V + 0xB490, struct.pack("<IHH", 0x080CFBA4, 0x100 | 0x50, 0))      # row 5: not a sequence
frame(now())
touch(*centre(EDIT), now())
frame(now())
touch(220, 160, now())
check("a Pads roll (not a sequence cell): the GEN row asks the GEN page for nothing", e.r8(GEN_OPEN) == 0 and not full)
touch(*centre(EDIT), now())
frame(now())
touch(220, 90, now())
frame(now())
knob(0, 3, now())
check("... FOLLOW there: the knobs change nothing, no message, no crash", not full and e.r8(LINK) == 0 and e.r8(INDEP) == 0)
touch(10, 10, now())
frame(now())
e.uc.mem_write(V + 0xB490, struct.pack("<IHH", 0x080CFBA4, 0x100, 0))

# ---------------------------------------------------------------- the Mode Matrix agrees, both ways, for the pattern being edited (A .. D)
import contextlib
import io
mfm = open("test_follow_menu.py", encoding="utf-8").read()
M = {"__name__": "matrix"}
with contextlib.redirect_stdout(io.StringIO()):
    exec(compile(mfm[:mfm.index("# the matrix opens on Main")], "test_follow_menu.py", "exec"), M)
    exec(compile("""e.stub(0x080A5038, lambda: rows.append((e.arg(1), e.arg(2))))
gl["open_list"](True)
gl["note"](0xD4)
rows.clear()
gl["note"](0x66, cell=0x100)""", "matrix open", "exec"), M)
me, mrows, mtap, mturn, mstored, mpost = M["e"], M["rows"], M["tap"], M["turn"], M["stored"], M["post_of"]
MROWS, MFB, MOFF, midx, mposted = M["ROWS"], M["FB"], M["OFF"], M["idx"], M["posted"]
SP_, PAT_AT_ = M["SP"], M["PAT_AT"]
mtap(1)
ALLROLES = M["names"](MROWS[0])                              # the matrix's 21 role names, in its order
mtap(0)


def matrix_shows(seq, pat):
    """(role index, link, indep) the Mode Matrix rows show for Seq seq + 1's pattern pat"""
    me.uc.mem_write(SP_ + PAT_AT_, bytes([pat]))
    out = []
    for tab in (1, 2, 3):
        mrows.clear()
        mtap(tab)
        out.append(dict(mrows).get(MROWS[seq]))
    mrows.clear()
    mtap(0)
    return tuple(out)


def menu_shows(seq, pat):
    """(role index, link, indep) the FOLLOW box reads for the cell"""
    e.uc.mem_write(V + 0xB490, struct.pack("<IHH", 0x080CFBA4, 0x100 | (seq // 4) << 4 | seq % 4, 0))
    LAYER["v"] = pat
    frame(now())
    touch(*centre(EDIT), now())
    frame(now())
    touch(220, 90, now())
    frame(now())
    role, ind, link = (text(item(i)) for i in (1, 2, 3))
    touch(10, 10, now())
    frame(now())
    return (ALLROLES.index(role[6:]), 0 if link == "Link: None" else int(link[10:]), int(ind[14:]))


def menu_edit(seq, pat, role_to, indep_to, link_to):
    """FOLLOW on that cell, the knobs: Role to role_to, Independence to indep_to, Link to link_to (from what they show)"""
    e.uc.mem_write(V + 0xB490, struct.pack("<IHH", 0x080CFBA4, 0x100 | (seq // 4) << 4 | seq % 4, 0))
    LAYER["v"] = pat
    frame(now())
    touch(*centre(EDIT), now())
    frame(now())
    touch(220, 90, now())
    frame(now())
    cur = ALLROLES.index(text(item(1))[6:])
    knob(0, role_to - cur, now())
    frame(now())
    touch(220, 90, now())
    frame(now())
    knob(0, indep_to - int(text(item(2))[14:]), now())
    frame(now())
    touch(220, 55, now())
    frame(now())
    cur = 0 if text(item(3)) == "Link: None" else int(text(item(3))[10:])
    me_ = seq + 1
    dets = link_to - cur - (1 if cur < me_ <= link_to else -1 if cur > me_ >= link_to else 0)       # Link skips the sequence itself
    knob(0, dets, now())
    frame(now())
    touch(10, 10, now())
    frame(now())


def carry_to_matrix(seq, pat):
    """what the roll left for that cell (the app's stored role, the block's bytes) put into the matrix's emulator"""
    i = pat * 20 + (seq // 4) * 5 + seq % 4
    mstored[(seq, pat)] = ROLES.get(store_of(seq // 4 << 4 | seq % 4, pat), 0)
    for what, base in (("role", ROLE), ("link", LINK), ("indep", INDEP)):
        me.uc.mem_write(MFB + MOFF[what] + midx(seq, pat), bytes([e.r8(base + i)]))


def carry_to_menu(seq, pat):
    i = pat * 20 + (seq // 4) * 5 + seq % 4
    ROLES[store_of(seq // 4 << 4 | seq % 4, pat)] = mstored.get((seq, pat), 0)
    for what, base in (("role", ROLE), ("link", LINK), ("indep", INDEP)):
        e.uc.mem_write(base + i, bytes([me.r8(MFB + MOFF[what] + midx(seq, pat))]))


for pat, seq, role_to, indep_to, link_to in ((0, 3, 5, 63, 9), (1, 5, 15, 7, 12), (2, 7, 19, 100, 2), (3, 9, 12, 0, 16)):
    reset_state()
    menu_edit(seq, pat, role_to, indep_to, link_to)
    carry_to_matrix(seq, pat)
    got_m, got_menu = matrix_shows(seq, pat), (role_to, link_to, indep_to)
    check(f"menu -> matrix, Seq {seq + 1} pattern {'ABCD'[pat]}: the matrix rows show what the menu set (role {role_to}, link {link_to}, indep {indep_to})",
          got_m == got_menu, (got_m, got_menu))
    check(f"... and the menu itself reads the same back", menu_shows(seq, pat) == got_menu, (menu_shows(seq, pat), got_menu))
    check(f"... the other three patterns of that sequence are untouched (all default)",
          all(matrix_shows(seq, o) == (0, 0, 0) for o in range(4) if o != pat), [matrix_shows(seq, o) for o in range(4)])

# the matrix -> the menu: a role on Follow (stored 4, then a new 16), a Link, an Indep, in a pattern
for pat, seq, role_to, indep_to, link_to in ((1, 4, 4, 55, 1), (2, 6, 16, 12, 15)):
    reset_state()
    me.uc.mem_write(SP_ + PAT_AT_, bytes([pat]))
    mstored[(seq, pat)] = 0
    mtap(1)
    mturn(MROWS[seq], role_to)
    posts_m = [mpost(k) for k in range(len(mposted))]
    if posts_m:
        mstored[(seq, pat)] = posts_m[-1][2]
    mtap(2)
    mturn(MROWS[seq], link_to)
    mtap(3)
    mturn(MROWS[seq], indep_to, 0x3D)
    mtap(0)
    carry_to_menu(seq, pat)
    check(f"matrix -> menu, Seq {seq + 1} pattern {'ABCD'[pat]}: the FOLLOW box reads what the matrix set (role {role_to}, link {link_to}, indep {indep_to})",
          menu_shows(seq, pat) == (role_to, link_to, indep_to), (menu_shows(seq, pat), (role_to, link_to, indep_to)))

# ---------------------------------------------------------------- save and load: the three values as the menu left them
reset_state()
e.uc.mem_write(INDEP + 20 * 2, bytes([73]))
e.uc.mem_write(LINK + 20 * 2, bytes([11]))
e.uc.mem_write(ROLE + 20 * 2, bytes([17]))
menu_vals = (e.r8(LINK + 40), e.r8(INDEP + 40), e.r8(ROLE + 40))
fsrc = open("test_follow_save.py", encoding="utf-8").read()
F = {"__name__": "fsave"}
exec(compile(fsrc[:fsrc.index("ALL = [")], "test_follow_save.py", "exec"), F)
F["r"].load(F["project"]([(0, 0, 2, "")]))
F["put"](0, 0, 2, menu_vals[0], menu_vals[1], menu_vals[2])
want = F["vals"](0, 0, 2)
F["BASE"] = F["project"]([(0, 0, 2, "")])
res, xml, _, _ = F["r"].save(F["e"].sym["savexml"])
tag = re.findall(rb"<follow [^>]*/>", xml)
check("save: the values the menu left in pattern C of Seq 1 are written (lk, in, ro)", res == 1 and tag == [b'<follow lk="11" in="73" ro="17"/>'], tag)
F["put"](0, 0, 2, 0, 0, 0)
check("... cleared, then the saved file loads: the three values are back", F["r"].load(xml) == 1 and F["vals"](0, 0, 2) == want, (F["vals"](0, 0, 2), want))

print("%d failed" % fails if (fails := G["fails"]) else "all passed")
sys.exit(1 if fails else 0)
