"""The macros and their snapshots A / B through a project save and load (R2b, 2026-12-10).

Stock's real loader FUN_08096ad8 and the build's writer (savexml.c), on the built seqmod image, with the data block at
its real address so the bank 2 code finds its song cell (mix.h MIX_CELL). Checked: grab, save, load: every value and
both snapshots come back; an old project loads with them at 0 / never grabbed; stock 3.1.9 loads our file and keeps
tempo and swing, and drops the macro names when it saves.
"""
import re
import sys

cut = open("test_savexml.py", encoding="utf-8").read().split("# " + "-" * 94 + " a heavy project")
assert len(cut) == 2, "test_savexml.py: the rig's end marker moved"
SRC = cut[0].replace("seqfix+fx2", "seqfix+seqmod+fx2").replace("DATA, FIL, PATH, BUF = 0x24038000,", "DATA, FIL, PATH, BUF = 0x240218C8,")
assert "seqfix+seqmod" in SRC and "0x240218C8" in SRC


def rig(image=None):
    g = {"__name__": "rig"}
    s = SRC if image is None else re.sub(r'IMAGE = ".*"', f'IMAGE = "{image}"', SRC)
    exec(compile(s, "rig", "exec"), g)
    return g, g["Rig"]()


fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


IDS = [0x113, 0x114, 0x115, 0x116, 0x117, 0x140, 0x141, 0x142]
CELL = 0x240230C0
OLD = (b'<?xml version="1.0" encoding="UTF-8"?>\n<document><session version="2">'
       b'<cell type="song"><params globtempo="1234" swing="57"/></cell></session></document>')
A, B = [0, 100, 200, 300, 400, 500, 600, 1000], [1000, 900, 200, 0, 401, 333, 0, 1]
g, r = rig()
e = r.e


def entries(e):
    at, n = e.r32(CELL + 4) & 0xFFFFFFFF, e.r16(CELL + 0xA)
    return {e.r16(at + 8 * k): (at + 8 * k + 4, e.r32(at + 8 * k + 4)) for k in range(n)}


def knobs():
    t = entries(e)
    return [t[i][1] if i in t else None for i in IDS]


def turn(vals):
    t = entries(e)
    for i, v in zip(IDS, vals):
        e.w32(t[i][0], v)


check("an old project (no macros in it) loads", r.load(OLD) == 1)
check("...with the 8 macros at 0", knobs() == [0] * 8, knobs())
turn(B)
r.call(e.sym["macro_recall"], 0, 0)
check("...and its snapshots never grabbed: A leaves the knobs alone", knobs() == B, knobs())
turn(A)
r.call(e.sym["macro_grab"], 0, 0)
turn(B)
r.call(e.sym["macro_grab"], 0, 1)
NOW = [5, 15, 25, 35, 45, 55, 65, 75]
turn(NOW)
res, xml, _, _ = r.save(e.sym["savexml"])
song = re.search(rb'<cell [^>]*type="song"[^>]*>.*?<params[^>]*>', xml, re.S)
check("the save writes macro1 .. 8 and macroab1 .. 8 in the song cell", res == 1 and song is not None and all(
    f'macro{i + 1}="{v}"'.encode() in song.group(0) and f'macroab{i + 1}="{(b + 1) * 10000 + a + 1}"'.encode() in song.group(0)
    for i, (v, a, b) in enumerate(zip(NOW, A, B))), song.group(0) if song else xml[:400])

check("another project loads over it", r.load(OLD) == 1 and knobs() == [0] * 8, knobs())
turn(NOW)
r.call(e.sym["macro_recall"], 0, 1)
check("...and does not keep the old project's snapshots", knobs() == NOW, knobs())
check("the saved project loads", r.load(xml) == 1)
check("the knobs come back as they stood", knobs() == NOW, knobs())
r.call(e.sym["macro_recall"], 0, 0)
check("A comes back", knobs() == A, knobs())
r.call(e.sym["macro_recall"], 0, 1)
check("B comes back", knobs() == B, knobs())
check("tempo and swing are untouched", {k: v[1] for k, v in entries(e).items()}.get(0x84) == 1234)

gs, rs = rig("firmware/BLACKBOX-3.1.9.bin")
check("stock 3.1.9 loads our project", rs.load(xml) == 1)
t = entries(rs.e)
check("...with its tempo, and without entries of ours", t.get(0x84, (0, 0))[1] == 1234 and not set(t) & set(IDS), {hex(k) for k in t})
res, sxml, _, _ = rs.save(0x08096754)
check("...and saves it without the macro names (a save on stock loses the macros)", res == 1 and b"globtempo" in sxml and b"macro" not in sxml)
print(f"{fails} failed")
sys.exit(1 if fails else 0)
