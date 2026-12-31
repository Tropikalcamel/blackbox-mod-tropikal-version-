"""GEN page (src/genpage2.c, bank 2; stand-ins in src/pianostrip.c) under Unicorn, on test_pianostrip.py's rig.

Real firmware runs for: the roll view (its constructor), its tick, its message handler (EDIT = id 0x27), the view's
child list, stock's widget constructor and add-child. Ours runs whole: ps_tick -> gen_tick_b2, ps_msg -> gen_open_b2,
ps_note -> gen_note_b2, ps_key -> gen_back_b2, the engine (gen_eval) on a value change.
Stand-ins: the app's cell params (pattern A, Step Count 16, Ratio 1:1), the drawing primitives (test_pianostrip's stubs).
Run with BANK2_NEW=1 after build.sh (check.sh does both).
"""
import contextlib
import io
import struct
import sys
from unicorn.arm_const import UC_ARM_REG_R0 as UC_R0, UC_ARM_REG_SP as UC_SP

src = open("test_pianostrip.py", encoding="utf-8").read()
g = {"__name__": "genpage"}
with contextlib.redirect_stdout(io.StringIO()):
    exec(compile(src[:src.index('check("a later frame does not build again"')], "test_pianostrip.py", "exec"), g)
e, V, MSG, TICKS = g["e"], g["V"], g["MSG"], g["TICKS"]
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


if g["fails"]:
    check("the piano strip rig came up", False, g["fails"])
    sys.exit(1)

SDRAM = 0xC0000000
PG = SDRAM + 0x56800 + 0x3F110 + 0x2940          # struct gen_page
GEN = SDRAM + 0x56800 + 0x44110 + 0x1800  # struct gen_block
CELL0 = GEN + 4                                   # cell 0's gen_knobs (36 bytes)
OPEN, SHOWN, ROW = PG + 72, PG + 73, PG + 74
WIDGET = PG + 4
PARAMS = {0xC0: 0, 0x86: 16, 0x166: 1, 0x16B: 1}
e.stub(0x08093E9C, lambda: e.ret(PARAMS.get(e.arg(1), 0)))


def seq(ident):
    e.uc.mem_write(V + 0xB490, struct.pack("<IHH", 0, ident, 0))


def frame(t):
    e.w32(TICKS, t)
    g["tick"]()


def knob(k, steps, t):
    e.uc.mem_write(MSG, struct.pack("<HHIIIi", 0x32, 0, 0x080CFBA4, 0, k, steps * 400) + bytes(8))
    e.call(e.sym["ps_note"], V, MSG, count=50_000_000)
    r = e.uc.reg_read(UC_R0)
    frame(t)
    return r


def key(code, t):
    e.w32(TICKS, t)
    g["keys"].clear()
    e.uc.mem_write(MSG, struct.pack("<HH", code, 0) + bytes(20))
    e.call(e.sym["ps_key"], 0x24020088, MSG, count=10_000_000)
    return list(g["keys"])


def kids():
    out, c = [], e.r32(V + 24) & 0xFFFFFFFF
    while c and len(out) < 200:
        out.append(c)
        c = e.r32(c + 32) & 0xFFFFFFFF
    return out


def label_at_literal():
    return e.r32(0x080C0880) & 0xFFFFFFFF


KEYS = {0x89: 23, 0x8A: 3}                        # the project's Keys scale (slot 23) and root (C)


def keys_get():
    if e.r32(e.arg(1) + 4) == 0x233 and e.arg(2) in KEYS:
        e.w32(e.arg(3), KEYS[e.arg(2)])
        e.ret(1)


e.stubs[0x08099504] = keys_get
seq(0x00)
frame(30000)
check("the label literal points at GEN", e.cstr(label_at_literal()) == "GEN", hex(label_at_literal()))
check("first frame: the page widget is a child of the roll view, hidden",
      WIDGET in kids() and e.r8(WIDGET + 0x30) == 1 and e.r8(SHOWN) == 0)
before = [c for c in kids() if c != WIDGET and not e.r8(c + 0x30)]
g["tap"](0x27, 30100)                                  # FOL 1e: "..." opens the menu, its first row is GEN
g["tap"](0x28, 30110)
check("GEN tapped: the page asks to open", e.r8(OPEN) == 1)
check("GEN tapped: stock's EDIT menu stays shut", e.r8(V + 0xBC10 + 0x30) == 1)
frame(30150)
check("next frame: the page shows, every other child hidden",
      e.r8(SHOWN) == 1 and e.r8(WIDGET + 0x30) == 0 and all(e.r8(c + 0x30) == 1 for c in before))
check("the cell got GEN defaults (used = data + LIVE: a sequence on GEN plays it, GEN 1g)", e.r8(CELL0 + 30) == 5, e.r8(CELL0 + 30))
check("...in the project's Keys scale and root (its own from here on)", (e.r8(CELL0 + 31), e.r8(CELL0 + 32)) == (23, 3),
      (e.r8(CELL0 + 31), e.r8(CELL0 + 32)))
dens0 = e.r16(CELL0)
r = knob(0, 25, 30200)
check("knob 1 on the Dum row: Dum Dens + 25 x 10, taken (0 to stock)", e.r16(CELL0) == min(dens0 + 250, 1000) and r == 0,
      (dens0, e.r16(CELL0)))
e.uc.mem_write(ROW, bytes([1]))
rot = struct.unpack("<h", e.uc.mem_read(CELL0 + 12 + 4, 2))[0]
knob(2, -40, 30250)
check("knob 3 on the Tak row: Tak Rot, clamped at -32",
      struct.unpack("<h", e.uc.mem_read(CELL0 + 12 + 4, 2))[0] == -32, rot)
e.uc.mem_write(MSG, struct.pack("<HHIIIi", 0x32, 0, 0x080CFBA4, 0, 1, 100) + bytes(8))
e.call(e.sym["ps_note"], V, MSG, count=50_000_000)
sprd = e.r16(CELL0 + 12 + 2)
e.call(e.sym["ps_note"], V, MSG, count=50_000_000)
e.call(e.sym["ps_note"], V, MSG, count=50_000_000)
e.call(e.sym["ps_note"], V, MSG, count=50_000_000)
check("a quarter detent four times = one step (counts kept)", e.r16(CELL0 + 12 + 2) == sprd + 10, (sprd, e.r16(CELL0 + 12 + 2)))
lanes = bytes(e.uc.mem_read(PG + 0x6C, 3 * 64))
check("the grid summary has Dum hits in the 16 steps, none past them",
      any(b & 1 for b in lanes[:16]) and not any(lanes[16:64]))

# ---- SETUP tab and BAKE (the stock lists stand in: fake pools; the engine / list / post calls are recorded) ----
PARAMS[0x88] = 1                                   # plain 960 ticks a step (stock's global setting nonzero)
TAB, BAKE_TO, MODE, REQ, SID, BAKED = PG + 0x12C, PG + 0x12D, PG + 0x12E, PG + 0x130, PG + 0x132, PG + 0x134
DN, TN, CN = CELL0 + 33, CELL0 + 34, CELL0 + 35
APPM = 0x24020088
calls = {"add": [], "del": [], "post": []}
cells = []
for L in range(4):
    refb = MSG + 0x80
    e.uc.mem_write(refb, struct.pack("<IHH", 0, 0x00, 0))
    e.call(0x08097CE8, APPM, refb, L, count=2_000_000)
    cells.append(e.uc.reg_read(UC_R0))
POOL = lambda L: 0x24070000 + L * 0x1800
HAND = lambda L: 0x24074000 + L * 0x400
PPTR = lambda L: 0x24077000 + L * 4
for L in range(4):
    e.w32(PPTR(L), POOL(L))
    lst = cells[L] + 0x18
    e.uc.mem_write(lst, struct.pack("<IIIII", HAND(L), 0, 0, 0, PPTR(L)))
nxt = [0, 0, 0, 0]


def which(lst):
    return [i for i in range(4) if cells[i] + 0x18 == lst][0]


def st_insert():
    lst, ev = e.arg(0), e.arg(1)
    L = which(lst)
    n = e.r32(lst + 4)
    e.uc.mem_write(POOL(L) + nxt[L] * 0x18, bytes(e.uc.mem_read(ev, 0x18)))
    e.uc.mem_write(HAND(L) + n * 2, struct.pack("<H", nxt[L]))
    nxt[L] += 1
    e.w32(lst + 4, n + 1)


def st_remove():
    lst, ident = e.arg(0), e.arg(1)
    L = which(lst)
    n = e.r32(lst + 4)
    hs = list(struct.unpack(f"<{n}H", bytes(e.uc.mem_read(HAND(L), n * 2))))
    for i, h in enumerate(hs):
        if e.r32(POOL(L) + h * 0x18 + 12) == ident:
            del hs[i]
            break
    e.uc.mem_write(HAND(L), struct.pack(f"<{len(hs)}H", *hs))
    e.w32(lst + 4, len(hs))


def evs(L):
    n = e.r32(cells[L] + 0x18 + 4)
    out = []
    for h in struct.unpack(f"<{n}H", bytes(e.uc.mem_read(HAND(L), n * 2))):
        t_, cond, chan, start, length, ident, pitch, vel, rat, sl = struct.unpack("<BBHIIIHHHH", bytes(e.uc.mem_read(POOL(L) + h * 0x18, 0x18)))
        out.append(dict(type=t_, cond=cond, chan=chan, start=start, length=length, id=ident, pitch=pitch, vel=vel, ratchet=rat))
    return out


def add_ev(L, **k):
    ev = struct.pack("<BBHIIIHHHH", k.get("type", 1), 0, 0x100, k.get("start", 0), 960, k["id"], k.get("pitch", 60), 100, 0, 0)
    e.uc.mem_write(0x24077800, ev)
    e.stub_args = None
    lst = cells[L] + 0x18
    n = e.r32(lst + 4)
    e.uc.mem_write(POOL(L) + nxt[L] * 0x18, ev)
    e.uc.mem_write(HAND(L) + n * 2, struct.pack("<H", nxt[L]))
    nxt[L] += 1
    e.w32(lst + 4, n + 1)


e.stub(0x08063B28, st_insert)
e.stub(0x08063C08, st_remove)
e.stub(0x0804C798, lambda: calls["add"].append((e.arg(1), e.r32(e.uc.reg_read(UC_SP)), e.r32(e.arg(2) + 12))))
e.stub(0x0804C7E8, lambda: calls["del"].append((e.arg(1), e.arg(2), e.arg(3))))
e.stub(0x080B5758, lambda: calls["post"].append(e.r16(e.arg(1))))
e.w32(APPM + 0xE808, 1000)                          # the UI's note id counter
add_ev(0, id=5, pitch=60, start=0)
add_ev(0, id=6, pitch=61, start=960)
add_ev(0, id=7, type=2)                             # an automation event: stays

def touch(x, y, t):
    w = PG + 4
    e.uc.mem_write(MSG + 0x40, struct.pack("<ii", x, y))
    e.call(e.r32(e.r32(w) + 16) & ~1, w, MSG + 0x40, count=50_000_000)
    frame(t)

touch(280, 10, 30252)
check("SETUP tapped: the tab is 3", e.r8(TAB) == 3)
check("the three bake notes start at C2 / D2 / D#2 (36 / 38 / 39), saved with the knobs",
      (e.r8(DN), e.r8(TN), e.r8(CN)) == (36, 38, 39), (e.r8(DN), e.r8(TN), e.r8(CN)))
knob(0, 200, 30254)
check("note knob: clamped at 127", e.r8(DN) == 127, e.r8(DN))
knob(0, -3, 30256)
check("...and turns down one a detent", e.r8(DN) == 124, e.r8(DN))
e.uc.mem_write(DN, bytes([36]))
dseed = e.r32(CELL0 + 8)
e.uc.mem_write(ROW, bytes([1]))
knob(0, 5, 30258)
check("seeds row: Dum seed moves one a detent", e.r32(CELL0 + 8) == dseed + 5 and e.r8(DN) == 36, (dseed, e.r32(CELL0 + 8)))
e.uc.mem_write(CELL0 + 8, struct.pack("<I", dseed))
lanes = bytes(e.uc.mem_read(PG + 0x6C, 3 * 64))
frame(30260)
hits = sum(1 for L in range(3) for b in lanes[L * 64:L * 64 + 16] if b & 1)
touch(80, 40, 30262)                                 # BAKE (Replace, to the edited pattern A)
frame(30264)
ev = evs(0)
notes = [x for x in ev if x["type"] == 1]
check("Replace: the old notes (ids 5, 6) are gone from the pattern and the engine; the automation event stays",
      all(x["id"] not in (5, 6) for x in notes) and any(x["type"] == 2 and x["id"] == 7 for x in ev)
      and sorted(c[1] for c in calls["del"]) == [5, 6], (calls["del"], [x["id"] for x in ev]))
check("...BAKE wrote at least the hits the grid shows, and told the engine each", len(notes) >= hits > 0 and len(calls["add"]) == len(notes),
      (len(notes), hits, len(calls["add"])))
check("...its box says how many", e.r16(BAKED) == len(notes))
ids = [x["id"] for x in notes]
check("ids are unique, from the UI counter, which moved on", len(set(ids)) == len(ids) and min(ids) == 1000
      and e.r32(APPM + 0xE808) == 1000 + len(notes), (ids[:5], e.r32(APPM + 0xE808)))
check("pitches only the three bake notes; starts on the step grid inside the length; velocity 1..127",
      all(x["pitch"] in (36, 38, 39) for x in notes) and all(x["start"] % 960 == 0 and x["start"] < 16 * 960 for x in notes)
      and all(1 <= x["vel"] <= 127 for x in notes), [(x["pitch"], x["start"], x["vel"]) for x in notes[:4]])
_fw = open("firmware/BLACKBOX-3.1.9.bin", "rb").read()
_mask, _want = struct.unpack_from("<II", _fw, 0x080C00AC - 0x08040000)       # the roll's own filter (FUN_080bfeec, literals)
check("the roll's note filter is the one traced (mask 0x010000ff, want 0x01000001)", (_mask, _want) == (0x010000FF, 0x01000001), (hex(_mask), hex(_want)))
check("every baked note passes the roll's own filter (stock notes have chan 256; chan 0 made them invisible, 2026-12-22)",
      all((struct.unpack("<I", struct.pack("<BBH", 1, x["cond"], x["chan"]))[0] & _mask) == _want for x in notes), [x["chan"] for x in notes[:4]])
check("PLAY (cond) is 0 (always) or a chance 1..99", all(x["cond"] <= 99 for x in notes))
check("the app is told (refresh posted)", 0x66 in calls["post"])
check("no note twice (pitch + start)", len({(x["pitch"], x["start"]) for x in notes}) == len(notes))
first = len(notes)
touch(240, 178, 30266)                               # Mode: Merge
check("Mode tapped: Merge", e.r8(MODE) == 1)
calls["add"].clear()
touch(80, 40, 30268)
frame(30270)
check("Merge on the same hits adds nothing (stock's add would have toggled them off)",
      len(evs(0)) == len(ev) and not calls["add"], (len(evs(0)), len(ev), len(calls["add"])))
# PIT 3d: CHANCE goes into each baked note's PLAY value, so the baked pattern keeps rolling
PS0 = SDRAM + ((0x56800 + 0x44110 + 0x1800 + 0x2D4 + 7) & ~7)
_play = {(x["pitch"], x["start"]): x["cond"] or 100 for x in notes}
e.w32(cells[0] + 0x18 + 4, 0)                        # an empty pattern for this
_hand = bytes(e.uc.mem_read(HAND(0), 256))
e.uc.mem_write(PS0 + 15, bytes([50]))                # CHANCE 50
touch(80, 40, 302681)
frame(302682)
_b = [x for x in evs(0) if x["type"] == 1]
check("CHANCE 50, BAKE: the same notes, each with half its PLAY chance",
      len(_b) == first and all(x["cond"] == max(1, _play[(x["pitch"], x["start"])] // 2) for x in _b), [(x["pitch"], x["start"], x["cond"]) for x in _b[:4]])
e.w32(cells[0] + 0x18 + 4, 0)
e.uc.mem_write(PS0 + 15, bytes([100]))               # CHANCE 0
touch(80, 40, 302683)
frame(302684)
check("... CHANCE 0: BAKE writes nothing", [x for x in evs(0) if x["type"] == 1] == [])
e.uc.mem_write(PS0 + 15, b"\0")


def bake_with(ps, t):
    e.w32(cells[0] + 0x18 + 4, 0)
    e.uc.mem_write(PS0, bytes(ps))
    touch(80, 40, t)
    frame(t + 1)
    return sorted((x for x in evs(0) if x["type"] == 1), key=lambda x: (x["start"], x["pitch"]))


# PIT 3e: LENGTH and the trills in Bake
_l = bake_with([0x00] * 11 + [20 << 4 & 0xF0] + [0] * 4, 302685)
check("LENGTH, BAKE: Tak has only ghost hits here, they stay short", all(x["length"] == 960 for x in _l if x["pitch"] == 38), [x["length"] for x in _l if x["pitch"] == 38][:4])
_cell = bytes(e.uc.mem_read(CELL0, 36))


def tak_mains(cell):
    """the steps of Tak's own hits (its soft ghost hits are not among them), from the engine itself"""
    P_, O_ = 0x24077A00, 0x24077A80
    keep = bytes(e.uc.mem_read(P_, 0x500))
    e.uc.mem_write(P_, cell[:28] + bytes([cell[28] & 15, cell[29], 8, cell[28] >> 4, 16, 0, 0, 0]))
    e.call(e.sym["gen_eval"], P_, 0, O_, count=20_000_000)
    hits = bytes(e.uc.mem_read(O_ + 0x180 + 64, 16))
    e.uc.mem_write(P_, keep)
    return [st for st in range(16) if hits[st]]


_len, _trill, _t0 = [], [], 302700
for seed in range(1, 9):
    c = _cell[:12] + struct.pack("<HHhHI", 420, 200, 0, 350, seed * 7919) + _cell[24:]      # Tak with hits of its own
    e.uc.mem_write(CELL0, c)
    m = tak_mains(c)
    a = bake_with([0] * 11 + [10 << 4] + [0] * 4, _t0)          # LENGTH 50, pitch off
    for x in a:
        if x["pitch"] == 38 and x["start"] // 960 in m and x["ratchet"] < 2:
            st = x["start"] // 960
            _len.append((x["length"] // 960, next(i for i in range(1, 17) if (st + i) % 16 in m)))
    n_ = bake_with([1, 60, 0, 50, 0, 0, 0, 50] + [0] * 8, _t0 + 2)           # pitch on
    t_ = bake_with([1, 60, 0, 50, 0, 100, 0, 50] + [0] * 8, _t0 + 4)         # ... ORNAMENT 100
    twice = len({(x["pitch"], x["start"], x["chan"]) for x in t_}) != len(t_)
    _trill.append((len(t_) - len(n_), sum(x["ratchet"] == 3 for x in t_) - sum(x["ratchet"] == 3 for x in n_), twice or any(x["start"] % 960 or x["start"] >= 16 * 960 for x in t_)))
    _t0 += 6
check("LENGTH 50, BAKE: each Tak note as long as it is to Tak's next one", len(_len) > 15 and max(b for _a, b in _len) >= 3 and all(a == b for a, b in _len), _len)
check("ORNAMENT 100, BAKE: trills as a note a step; all on a step, none twice",
      sum(t[0] > 0 for t in _trill) >= 5 and not any(t[2] for t in _trill), _trill)
_kinds = {}
for i, grid_ in enumerate((200, 600, 900)):          # REP: the ratchets' kind goes into the notes, as the live player has it (genrep.c)
    for seed in range(1, 9):
        e.uc.mem_write(CELL0, struct.pack("<HHhHI", 400, 200, 0, 1000, seed * 7919) + struct.pack("<HHhHI", 350, 200, 0, 1000, seed * 104729)
                       + struct.pack("<H", grid_) + _cell[26:])
        _kinds.setdefault(grid_, []).extend((x["ratchet"] & 15, x["ratchet"] >> 4 & 3, x["length"] // 960) for x in bake_with([0] * 16, _t0) if x["ratchet"])
        _t0 += 2
check("BAKE, Grid 20: ratchets of 2 and 3, Straight, a step long", {k[:2] for k in _kinds[200]} == {(2, 0), (3, 0)}, _kinds[200][:6])
check("BAKE, Grid 60: 8-hit bounces, 3 or 4 steps long", {k for k in _kinds[600] if k[1]} and {k for k in _kinds[600] if k[1]} <= {(8, 3, 3), (8, 3, 4)}, _kinds[600][:6])
check("BAKE, Grid 90: triplets", len(_kinds[900]) > 5 and all(k[1] == 1 for k in _kinds[900]), _kinds[900][:6])
e.uc.mem_write(PS0, bytes(16))
e.uc.mem_write(CELL0, _cell)
e.uc.mem_write(HAND(0), _hand)
e.w32(cells[0] + 0x18 + 4, len(ev))                  # the pattern as it was
# PITCH 3: PADS output: Bake writes each lane's notes on its own pad (chan 0x100 | pad), pitches unchanged
PS0 = SDRAM + ((0x56800 + 0x44110 + 0x1800 + 0x2D4 + 7) & ~7)          # cell 0's gen_pset (16 bytes)
before_ids = {x["id"] for x in evs(0)}
e.uc.mem_write(PS0, bytes([0x20, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 | 3 << 4, 5]))   # PADS: Dum pad 2, Tak pad 4, Clap pad 6
calls["add"].clear()
touch(80, 22, 30271)                                 # BAKE, the short bar of the 3-pads layout
frame(30272)
new = [x for x in evs(0) if x["type"] == 1 and x["id"] not in before_ids]
check("pads on, Merge: BAKE adds each lane's notes again on its own pad (the old chan 0x100 ones do not block them)",
      len(new) == first and len(calls["add"]) == first, (len(new), first, len(calls["add"])))
check("... Dum on chan 0x101, Tak 0x103, Clap 0x105, the pitches still 36 / 38 / 39",
      all({36: 0x101, 38: 0x103, 39: 0x105}[x["pitch"]] == x["chan"] for x in new), [(x["pitch"], x["chan"]) for x in new[:4]])
check("... the roll's own filter still passes them (high byte 1)",
      all((struct.unpack("<I", struct.pack("<BBH", 1, x["cond"], x["chan"]))[0] & _mask) == _want for x in new))
e.uc.mem_write(PS0, bytes(16))
_n = e.r32(cells[0] + 0x18 + 4)                      # take our test notes out again: the checks below count pattern A's
_hs = [h for h in struct.unpack(f"<{_n}H", bytes(e.uc.mem_read(HAND(0), _n * 2)))
       if e.r32(POOL(0) + h * 0x18 + 12) in before_ids]
e.uc.mem_write(HAND(0), struct.pack(f"<{len(_hs)}H", *_hs))
e.w32(cells[0] + 0x18 + 4, len(_hs))
touch(40, 178, 30272)                                # Bake to: B
check("Bake to tapped: pattern B", e.r8(BAKE_TO) == 1)
touch(80, 40, 30274)
frame(30276)
check("BAKE to B: pattern B got the notes, pattern A stayed", len([x for x in evs(1) if x["type"] == 1]) == first and len(evs(0)) == len(ev))
touch(40, 10, 30278)                                 # RHY tab again
check("RHY tapped: the tab is 0", e.r8(TAB) == 0)
# (times only go forward: a frame earlier than the last one reads as 'away' and shuts the page)
# touch faders (Roi 2026-12-22: only DYN took a finger). Row 0 = DUM DENS at ROW_Y(0)=93; x = col*80+4 .. +72 is the track
def move(x, y, t):
    w = PG + 4
    e.uc.mem_write(MSG + 0x40, struct.pack("<ii", x, y))
    e.call(e.r32(e.r32(w) + 20) & ~1, w, MSG + 0x40, count=50_000_000)
    frame(t)

def lift(t):
    w = PG + 4
    e.call(e.r32(e.r32(w) + 24) & ~1, w, count=50_000_000)
    frame(t)

dens_before = e.r16(CELL0)
touch(72, 103, 30279)                                # right end of DUM DENS
check("touch: the right end of a fader sets its top value", e.r16(CELL0) == 1000, e.r16(CELL0))
move(38, 103, 30280)
check("touch: a drag follows the finger (middle = 500)", abs(e.r16(CELL0) - 500) <= 10, e.r16(CELL0))
move(-20, 103, 30281)
check("touch: past the left end it stops at 0", e.r16(CELL0) == 0, e.r16(CELL0))
lift(30282)
move(72, 103, 30283)
check("touch: after the finger is up a move does nothing", e.r16(CELL0) == 0, e.r16(CELL0))
touch(4 + 34, 67, 30284)                             # row 1 (TAK DENS), middle
lift(30285)
check("touch: another row's fader takes the finger too", abs(e.r16(CELL0 + 12) - 500) <= 10, e.r16(CELL0 + 12))
e.uc.mem_write(CELL0, struct.pack("<H", dens_before))
touch(280, 10, 30289)                                # SETUP
touch(72, 124, 30290)                                # DUM NOTE track right end
lift(30291)
check("touch: SETUP note fader, right end = 127", e.r8(DN) == 127, e.r8(DN))
touch(4, 124, 30292)
lift(30293)
check("touch: SETUP note fader, left end = 0", e.r8(DN) == 0, e.r8(DN))
e.uc.mem_write(DN, bytes([36]))
touch(40, 10, 30294)                                 # RHY tab again
# the N:D pop-up (mock gen-popup-nd-v2): tap the button, knob 1 = N, knob 2 = D, live into the sequence's store and the engine
nd = {"set": [], "send": []}
e.stub(0x08093ECC, lambda: nd["set"].append((e.arg(1), e.arg(2))))
e.stub(0x0804C59C, lambda: nd["send"].append((e.arg(2), e.arg(3))))
touch(280, 31, 30295)                                # the N : D button (row 2, right)
knob(0, 1, 30296)
check("N:D pop-up: knob 1 steps N (0x166) up one, in the store and to the engine",
      (0x166, 2) in nd["set"] and (0x166, 2) in nd["send"] and (0x192, 1) in nd["set"], nd)
knob(1, 1, 30297)
check("...knob 2 steps D (0x16b)", (0x16B, 2) in nd["set"] and (0x16B, 2) in nd["send"], nd)
touch(280, 31, 30298)                                # a tap shuts it
knob(0, 1, 30299)
check("...a tap shuts the pop-up (knobs go back to the row)", len([c for c in nd["set"] if c[0] == 0x166]) == 1, nd)
check("BACK: taken from stock, the page asks to close", key(0x07, 30300) == [] and e.r8(OPEN) == 0)
check("BACK ends live playback (LIVE bit clear, data bit kept): the roll's own notes sound again", e.r8(CELL0 + 30) == 1, e.r8(CELL0 + 30))
frame(30320)
check("next frame: the page hidden, the roll's children back",
      e.r8(SHOWN) == 0 and e.r8(WIDGET + 0x30) == 1 and all(e.r8(c + 0x30) == 0 for c in before))
rectw = lambda w: struct.unpack("<4i", bytes(e.uc.mem_read(w + 4, 16)))
check("BACK from GEN: the header is the \"...\" header again (FOL 1e): EDIT 216 / 62 wide reading \"...\", Event hidden, the mode button 137 wide, nothing left lit",
      rectw(V + 0xB8BC) == (216, 182, 62, 38) and rectw(V + 0xE230) == (78, 182, 137, 38) and e.r8(V + 0xB81C + 0x30) == 1
      and bytes(e.uc.mem_read(V + 0xB8BC + 0x65, 3)) == b"..." and e.r8(V + 0xB8BC + 0x96) == 0 and e.r8(V + 0xBC10 + 0x30) == 1)
check("BACK with the page shut goes to stock", key(0x07, 30400) == [0x07])
knob(0, 5, 30450)
check("knobs with the page shut go to stock (value unchanged)", e.r16(CELL0) == min(dens0 + 250, 1000))
# a Pads roll (row 4+): stock's EDIT
seq(0x50)
frame(30500)
g["tap"](0x27, 30600)
g["tap"](0x28, 30610)
check("not a sequence cell: GEN does not open (stock's EDIT)", e.r8(OPEN) == 0)
seq(0x00)
frame(30700)
# the page left open while the roll is left: THAT sequence comes back on GEN (Roi 2026-12-22: several GENs at once)
g["tap"](0x27, 30800)
g["tap"](0x28, 30801)
frame(30802)
# ---- PITCH 3: the PIT / PIT2 tabs and the 3-pads hint, through the page's own touch and knob code ----
PS_ = lambda: bytes(e.uc.mem_read(PS0, 16))
e.uc.mem_write(PS0, bytes(16))
touch(120, 10, 30804)
check("PIT tab, first look: the knobs start at Stab 60, Evolve 30, Range 50, Lock 50 (all zero = one flat note), pitch still off",
      e.r8(TAB) == 1 and PS_()[1:4] == bytes([60, 30, 50]) and PS_()[7] == 50 and PS_()[0] == 0x40, PS_().hex())
touch(280, 75, 30806)
check("...PITCH tapped: on", PS_()[0] & 1 == 1)
touch(4, 110, 30808)
check("...a finger at the left end of Stability: 0", PS_()[1] == 0, PS_()[1])
check("...LOCK 50, CHANCE 100 (nothing taken away)", PS_()[7] == 50 and PS_()[15] == 0, PS_().hex())
touch(84 + 34, 40, 308081)
check("...a finger half way up CHANCE: 50", PS_()[15] == 50 and PS_()[7] == 50, (PS_()[15], PS_()[7]))
knob(1, 3, 308082)
check("...its knob: + 5 a detent, 65", PS_()[15] == 35, PS_()[15])
knob(1, 40, 308083)
check("...and stops at 100", PS_()[15] == 0, PS_()[15])
LEN_ = lambda: PS_()[11] >> 4 | (PS_()[0] >> 7) << 4
_f, _o = PS_()[0], PS_()[11]
touch(164 + 34, 40, 308084)
check("...a finger half way up LENGTH: 50, nothing else in those bytes moves", LEN_() == 10 and PS_()[0] == _f and PS_()[11] & 15 == _o & 15, PS_().hex())
knob(2, 7, 308085)
check("...its knob: 85", LEN_() == 17 and PS_()[0] & 0x7F == _f, LEN_())
knob(2, 9, 308086)
check("...stops at 100", LEN_() == 20)
knob(2, -30, 308087)
check("...and at 0", LEN_() == 0 and PS_()[0] == _f and PS_()[11] == _o, PS_().hex())
touch(4, 110, 308088)
touch(120, 10, 30810)
check("...the tab again does not put the start values back", PS_()[1] == 0, PS_()[1])
touch(200, 10, 30812)
dirs = []
for i in range(4):
    dirs.append(PS_()[0] >> 3 & 3)
    touch(200, 110, 30814 + i)
check("PIT2: Direction starts Off; taps go Up, Down, Off", dirs == [0, 1, 2, 0], dirs)
rng = []
for i in range(6):
    rng.append((PS_()[9] >> 4 & 3, PS_()[14] >> 4))
    touch(120, 110, 30818)
check("...Range mode taps: Width, Split, Leap, Arch, Jumps, Width; the Clap pad beside it stays", rng == [(0, 0), (1, 0), (2, 0), (3, 0), (3, 1), (0, 0)] and PS_()[14] & 15 == 0, rng)
octs = []
for i in range(8):
    touch(280, 75, 30820 + i)
    v = PS_()[10] & 15
    octs.append(v - 16 if v > 7 else v)
check("...Dum octave taps: +1 +2 +3, then -3 up to +1", octs == [1, 2, 3, -3, -2, -1, 0, 1], octs)
check("...the Tak octave in the same byte is untouched", PS_()[10] >> 4 == 0)
SEQ_MODE = TAB + 5
for i, val in enumerate((0, 1, 2, 0)):
    PARAMS[0xB7] = val
    frame(30830 + i)
    check(f"sequence mode {val} (PADS / KEYS / MIDI): the page knows it, for the needs-PADS hint", e.r8(SEQ_MODE) == val, e.r8(SEQ_MODE))
# PIT 3f: 3 pads: pads 1 .. 16, and the message when the sequence is not in PADS mode
FLASH_ = PG + 13 * 4 + 4 + 4 + 4 + 4 + 4 + 5 + 6            # gen_page.flash
e.uc.mem_write(PS0, bytes(16))
touch(280, 10, 30834)
touch(200, 95, 30835)                                # OUTPUT: 3 pads, in PADS mode
PAD_ = lambda: (PS_()[13] & 15, PS_()[13] >> 4, PS_()[14] & 15)
check("OUTPUT: 3 pads, pads 1 2 3, no message in PADS mode", PS_()[0] & 0x20 and PAD_() == (0, 1, 2) and e.r8(FLASH_) == 0, (PS_().hex(), e.r8(FLASH_)))
touch(4 + 68, 130, 30836)
check("...a finger at the right end: pad 16", PAD_() == (15, 1, 2), PAD_())
knob(1, 20, 30837)
knob(2, 6, 30838)
check("...the knobs: pad 16 at most, pad 9", PAD_() == (15, 15, 8), PAD_())
touch(200, 60, 30839)                                # OUTPUT back to 1 pad (the seeds row sits lower now)
PARAMS[0xB7] = 1                                     # KEYS
frame(30840)
touch(200, 95, 30841)
check("...a KEYS sequence: the message comes up", PS_()[0] & 0x20 and e.r8(FLASH_) == 4, e.r8(FLASH_))
PARAMS[0xB7] = 0
e.uc.mem_write(PS0, bytes(16))
touch(40, 10, 30842)
frame(30850)
check("GEN open on sequence 0x00", e.r8(SHOWN) == 1)
frame(32000)                                         # a gap: the roll was left and entered again
check("back on the roll after a while: the sequence left on GEN is on GEN again", e.r8(SHOWN) == 1 and e.r8(OPEN) == 1)
frame(36090)
key(0x07, 36100)                                     # BACK: the roll, GEN closed
frame(36200)
frame(38000)
check("left on the roll (GEN closed): it opens on the roll next time", e.r8(SHOWN) == 0 and e.r8(OPEN) == 0)
print(f"{fails} failed" if fails else "all passed")
sys.exit(1 if fails else 0)
