"""GEN Follow, the Mode Matrix's new menus (seqpage2.c): Main Guide / Call+Answer / Anchor, Follow's 20 roles, Link, Indep.

Real firmware runs for: stock's list view and registry (FUN_0808c158, as the app's init), our hooks on it, a knob's
row messages. Checked:
  - no new setting ids: Main's three rows are the last three role-row ids (Seq 14 .. 16's), the other registry entries are never touched;
  - the 16 role-row entries (all 28 bytes: type, label, names, count, range, xml name) as each tab sets them, and put back
    when the tab changes and when the matrix is left (the Main reuses' labels too);
  - the values live in follow.h's block (per pattern A .. D as the matrix shows), nothing is posted up for them;
  - a stored role (0 .. 12) still goes up as Seq n's P_ROLE and clears the new-role byte; a new role (13 .. 19) is kept in the
    block and sets the stored role to 0 (only when it is not already 0);
  - the saved role names are the old numbers with "Stabs" for 1 (seqmod.c).
Set up as test_seqpage.py sets up the list (its first part is run).
"""
import struct
import sys

src = open("test_seqpage.py", encoding="utf-8").read()
gl = {"__name__": "follow_menu"}
import contextlib
import io
with contextlib.redirect_stdout(io.StringIO()):
    exec(compile(src[:src.index('press()\ncheck("pattern button tapped')], "test_seqpage.py", "exec"), gl)
if gl.get("fails"):
    sys.exit("test_seqpage.py's setup failed")
e, VIEW, MSG, LMSG, posted, rows, tap, note = (gl[k] for k in ("e", "VIEW", "MSG", "LMSG", "posted", "rows", "tap", "note"))
SP, PAT_AT = gl["SP"], gl["PAT_AT"]
img = open(gl["IMG"], "rb").read()
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


REG_CTX = struct.unpack_from("<I", img, 0x08097820 - 0x08040000)[0]
e.stubs.pop(0x080A5038, None)
e.stub(0x080A5038, lambda: None)
e.call(0x0808C158, REG_CTX, count=200_000_000)       # stock's registry, seqmod_register inside
REG = e.r32(0x2401F4FC)
raw = lambda i: bytes(e.uc.mem_read(REG + i * 28, 28))
ROWS = [0x14E, 0x14F, 0x150, 0x151, 0x152, 0x153, 0x154, 0x155, 0x156, 0x157, 0x158, 0x159, 0x15A, 0x15B, 0x15F, 0x160]
GUIDE, CALL, ANCHOR = ROWS[13], ROWS[14], ROWS[15]
P_ROLE = 0x163
W = lambda i, k: struct.unpack_from("<I", raw(i), 4 * k)[0]      # word k of entry i: 0 id|type, 1 label, 2 names, 3 count, 4 / 5 range, 6 xml
names = lambda i: [e.cstr(e.r32(W(i, 2) + 4 * k)) for k in range(W(i, 3))]
label = lambda i: e.cstr(W(i, 1))
orig = {i: raw(i) for i in ROWS}
ow = lambda i, k: struct.unpack_from("<I", orig[i], 4 * k)[0]
role_names = names(P_ROLE)
check("stored roles: P_ROLE's list is 13 names, 'Stabs' second (seqmod.c; the file holds the number)",
      len(role_names) == 13 and role_names[1] == "Stabs", role_names)
check("the role rows start as seqmod_register made them: lists of 13, labels Seq 1: .. Seq 16:",
      all((W(i, 0) >> 16) & 255 == 5 and W(i, 3) == 13 and label(i) == f"Seq {n + 1}:" for n, i in enumerate(ROWS)), [raw(i).hex() for i in ROWS[:1]])
before = {i: raw(i) for i in range(0x1F4) if i not in ROWS}

FB = SP + 0x16D0                                     # follow.h's block, right behind struct seqpage
OFF = {"magic": 0, "link": 16, "indep": 96, "role": 176, "guide": 256, "call": 260, "anchor": 264}
fb = lambda what, n=0: e.r8(FB + OFF[what] + n)
idx = lambda seq, pat=0: pat * 20 + (seq // 4) * 5 + seq % 4


def same_as_stock(i, skip=()):
    """entry i as seqmod_register made it, except the words in skip"""
    return all(W(i, k) == ow(i, k) for k in range(7) if k not in skip)


def turn(param, value, kind=0x3C):
    if kind == 0x56:                                  # an edit: param at + 0xc, value at + 0x10 (a turn has them the other way)
        e.uc.mem_write(MSG, struct.pack("<HHIHHiii", kind, 0, 0x080CFBA4, 0, 0, param, value, 0))
    else:
        e.uc.mem_write(MSG, struct.pack("<HHIHHiii", kind, 0, 0x080CFBA4, 0, 0, value, param, 0))
    posted.clear()
    e.call(LMSG, VIEW, MSG, count=50_000_000)
    return len(posted)


def post_of(k=0):
    return struct.unpack_from("<HxxIHxxiii", posted[k])[2:5]    # cell, param, value


# stock's setting read (FUN_08093e9c) answers from this table: the stored role P_ROLE of (sequence, pattern), else 0
stored = {}
seq_of, pat_of = gl["seq_of"], gl["pat_of"]
from unicorn.arm_const import UC_ARM_REG_R0
e.stub(0x08093E9C, lambda: e.uc.reg_write(UC_ARM_REG_R0, stored.get((seq_of(e.arg(0)), pat_of(e.arg(0))), 0) if e.arg(1) == P_ROLE else 0))

# the matrix opens on Main
e.stub(0x080A5038, lambda: rows.append((e.arg(1), e.arg(2))))
gl["open_list"](True)
gl["note"](0xD4)
rows.clear()
gl["note"](0x66, cell=0x100)
check("the block starts clean (magic set, nothing on)", e.r32(FB) == 0x464F4C32 and all(e.r8(FB + 16 + k) == 0 for k in range(240 + 12)))
check("Main: Guide (3), Call+Answer (2), Anchor (17) are Seq 14 .. 16's ids as lists, with their own labels",
      [((W(i, 0) >> 16) & 255, W(i, 3), label(i)) for i in (GUIDE, CALL, ANCHOR)]
      == [(5, 3, "Guide:"), (5, 2, "Call+Answer:"), (5, 17, "Anchor:")], [raw(i).hex() for i in (GUIDE, CALL, ANCHOR)])
check("... Anchor: Off, Pad 1 .. Pad 16; Guide: Scale, Master, Maqam; Call+Answer: Off, On",
      names(ANCHOR)[0] == "Off" and names(ANCHOR)[16] == "Pad 16" and names(GUIDE) == ["Scale", "Master", "Maqam"]
      and names(CALL) == ["Off", "On"], names(ANCHOR))
check("... their xml names and ids stay (mmrow14 .. 16)", all(same_as_stock(i, skip=(1, 2, 3)) for i in (GUIDE, CALL, ANCHOR)))
check("Main: the other 13 role rows are untouched", all(raw(i) == orig[i] for i in ROWS[:13]))
check("Main's rows in order: Guide, Master Seq, Master Pat, Circle, Call+Answer, Anchor",
      [r[0] for r in rows] == [GUIDE, 0x181, 0x182, 0x183, CALL, ANCHOR], rows)
check("a new Main row turned (Guide -> Maqam, 0x3c): kept in the block, nothing goes up", turn(GUIDE, 2) == 0 and fb("guide", 0) == 2, posted)
check("... Call+Answer On, Anchor Pad 5: the same", turn(CALL, 1) == 0 and turn(ANCHOR, 5) == 0
      and (fb("call", 0), fb("anchor", 0)) == (1, 5))
check("... a typed value (0x56) the same, and clamped (Anchor 99 -> 16)", turn(ANCHOR, 99, 0x56) == 0 and fb("anchor", 0) == 16)
turn(ANCHOR, 5)
check("... and not into pattern B's", (fb("guide", 1), fb("call", 1), fb("anchor", 1)) == (0, 0, 0))
rows.clear()
gl["note"](0x66, cell=0x100)
check("... redrawn with those values", rows[0] == (GUIDE, 2) and rows[-2] == (CALL, 1) and rows[-1] == (ANCHOR, 5), rows)
check("... Master Seq (stored, Seq 1's) still goes up as before (0x6e)", turn(0x181, 4) == 1)

e.uc.mem_write(SP + PAT_AT, bytes([1]))              # the matrix shows pattern B
rows.clear()
tap(0)
check("pattern B on Main: its own values (all off), A's kept", rows[0] == (GUIDE, 0) and rows[-2] == (CALL, 0) and rows[-1] == (ANCHOR, 0)
      and (fb("guide", 0), fb("anchor", 0)) == (2, 5), rows)
turn(GUIDE, 1)
turn(ANCHOR, 9)
check("... a value turned there is pattern B's", (fb("guide", 1), fb("anchor", 1), fb("guide", 0), fb("anchor", 0)) == (1, 9, 2, 5))
e.uc.mem_write(SP + PAT_AT, bytes([0]))
rows.clear()
tap(0)

stored[(0, 0)] = 1
tap(1)
check("Follow: the 16 role ids list 21 names (Stabs second), Shadow .. Ghost and Drums at the end",
      all(W(i, 3) == 21 and names(i)[1] == "Stabs" and names(i)[13:] == ["Shadow", "Harmony", "Counter", "Fill", "Ostinato", "Sub", "Ghost", "Drums"]
          for i in ROWS), [names(i) for i in ROWS[:1]])
check("... the first 13 as stored, same order (indexes did not move)", names(ROWS[0])[:13] == role_names)
check("... the type, range words, xml names and the Seq n labels (Seq 14 .. 16 too) as stock's: only names and count changed",
      all(same_as_stock(i, skip=(2, 3)) for i in ROWS), [raw(i).hex() for i in ROWS[13:]])
check("... P_ROLE's own entry untouched (13, Stabs)", names(P_ROLE) == role_names)
check("... a stored role shows as it is (Seq 1: 1 = Stabs), the others None", (ROWS[0], 1) in rows and (ROWS[1], 0) in rows and len(rows) == 16, rows)
stored[(3, 0)] = 2                                     # Seq 4 (pattern A) has the stored role 2
n = turn(ROWS[3], 17)
check("a new role turned on Follow (Seq 4 -> Ostinato, 17): kept in the block (pattern A, Seq 4)", fb("role", idx(3)) == 17 and fb("role", idx(3, 1)) == 0)
check("... Seq 4 had a stored role, so P_ROLE is set to 0 (one 0x6e, cell 0x103)", n == 1 and post_of() == (0x103, P_ROLE, 0), posted)
rows.clear()
gl["note"](0x66, cell=0x100)
check("... redrawn as Ostinato", (ROWS[3], 17) in rows, rows)
stored[(3, 0)] = 0                                     # no stored role
check("a new role on a sequence that has no stored role: nothing posted", turn(ROWS[3], 18) == 0 and fb("role", idx(3)) == 18)
stored[(3, 0)] = 2
n = turn(ROWS[3], 5)
check("... a stored role (Kick, 5) goes up as Seq 4's P_ROLE (0x6e, cell 0x103) and the new-role byte is cleared",
      n == 1 and post_of() == (0x103, P_ROLE, 5) and fb("role", idx(3)) == 0, posted)
check("the new last role (Drums, 20 on Seq 3): kept in the block as 20", (turn(ROWS[2], 20) == 0 or True) and fb("role", idx(2)) == 20)
turn(ROWS[2], 0)
check("... a typed new role (0x56, 15 on Seq 6): kept, and goes up as an edit (kind 0x56) setting P_ROLE 0",
      (stored.__setitem__((5, 0), 7) or turn(ROWS[5], 15, 0x56)) == 1 and fb("role", idx(5)) == 15 and struct.unpack_from("<H", posted[0])[0] == 0x56, posted)
turn(ROWS[5], 0)
check("... a stored role 0 (None) clears it", fb("role", idx(5)) == 0)
e.uc.mem_write(SP + PAT_AT, bytes([2]))              # pattern C
turn(ROWS[1], 14)
check("a new role on pattern C is pattern C's (Seq 2)", fb("role", idx(1, 2)) == 14 and fb("role", idx(1, 0)) == 0)
rows.clear()
tap(1)
check("... the rows of pattern C show it, pattern A's Seq 2 does not",
      (ROWS[1], 14) in rows, rows)
e.uc.mem_write(SP + PAT_AT, bytes([0]))
rows.clear()
tap(1)
check("... and pattern A's does not", (ROWS[1], 14) not in rows)
turn(ROWS[3], 17)                                       # for the leaving check below: a role is in the block

tap(2)
check("Link: the 16 ids list 17 names, None then Seq 1 .. Seq 16, labels back to Seq n:",
      all(W(i, 3) == 17 and names(i)[0] == "None" and names(i)[16] == "Seq 16" for i in ROWS)
      and all(same_as_stock(i, skip=(2, 3)) for i in ROWS))
check("... a Link turned: kept (Seq 2 -> Seq 1), nothing up", turn(ROWS[1], 1) == 0 and fb("link", idx(1)) == 1)
turn(ROWS[15], 16)
check("... a Link in Seq 16's row, which Main shows as Anchor: Seq 16's", fb("link", idx(15)) == 16 and fb("anchor", 0) == 5)
tap(3)
check("Indep: the ids become numbers, 0 .. 100 (type 1, no names, count 0), labels Seq n:",
      all((W(i, 0) >> 16) & 255 == 1 and W(i, 2) == 0 and W(i, 3) == 0 and W(i, 4) == 0 and W(i, 5) == 100 for i in ROWS)
      and all(same_as_stock(i, skip=(0, 2, 3, 4, 5)) for i in ROWS), [raw(i).hex() for i in ROWS[13:14]])
check("... an Indep turned (0x3d): kept, nothing up; Seq 15's (the Call+Answer id on Main) is Seq 15's",
      turn(ROWS[2], 60, 0x3D) == 0 and turn(ROWS[14], 33, 0x3D) == 0 and fb("indep", idx(2)) == 60 and fb("indep", idx(14)) == 33
      and fb("call", 0) == 1)
check("... a typed value (0x56) is clamped, 250 -> 100", turn(ROWS[2], 250, 0x56) == 0 and fb("indep", idx(2)) == 100)
turn(ROWS[2], 60, 0x3D)
rows.clear()
tap(3)
check("... the Indep rows show it", (ROWS[2], 60) in rows and (ROWS[0], 0) in rows and (ROWS[14], 33) in rows, rows)
rows.clear()
tap(2)
check("Link again: its value kept (Seq 2 -> Seq 1) and the ids lists once more",
      (ROWS[1], 1) in rows and (W(ROWS[0], 0) >> 16) & 255 == 5 and W(ROWS[0], 3) == 17, rows)
rows.clear()
tap(0)
check("Main again: the three labels are Guide: / Call+Answer: / Anchor:, and the Main values kept (Maqam, On, Pad 5)",
      [label(i) for i in (GUIDE, CALL, ANCHOR)] == ["Guide:", "Call+Answer:", "Anchor:"]
      and rows[0] == (GUIDE, 2) and rows[-2] == (CALL, 1) and rows[-1] == (ANCHOR, 5), rows)

# leaving: a stock list opens (matrix off) -> the role rows are as seqmod_register made them, byte for byte
gl["open_list"](False)
check("the matrix left: all 16 role rows are byte for byte as seqmod_register made them (labels too)",
      all(raw(i) == orig[i] for i in ROWS), [i for i in ROWS if raw(i) != orig[i]])
after = {i: raw(i) for i in before}
check("every other registry entry is as stock and seqmod left it", before == after, [hex(i) for i in before if before[i] != after[i]][:8])
check("the values stayed in the block after leaving", fb("guide", 0) == 2 and fb("link", idx(1)) == 1 and fb("indep", idx(2)) == 60)
print(f"{fails} failure(s)")
sys.exit(1 if fails else 0)
