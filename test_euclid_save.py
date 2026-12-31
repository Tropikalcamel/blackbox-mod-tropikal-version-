"""The Euclid rings through a project save and load (src/euclidtab.c). Roi, 2026-12-31 (FEU 1f): "it does not save the Euclidean
tracks ... it just gets to 0".

Stock's real loader FUN_08096ad8 and the build's writer (savexml.c), the rig of test_follow_save.py: the data block at its real address,
b2_live / master_block stubbed, an SDRAM block of our own, full of garbage but for the words master.c clears at boot.
NOT run: the card, the page (test_euclidpage.py), the player (test_euclid_live.py, test_euclid_melodic.py).
"""
import re
import struct
import subprocess
import sys

PARTS = ("rings", "full", "bad", "left", "stock")
if len(sys.argv) < 2:                          # a save or a load of a whole project takes seconds here: the parts run side by side
    runs = [subprocess.Popen([sys.executable, __file__, p], stdout=subprocess.PIPE, text=True) for p in PARTS]
    outs = [p.communicate()[0] for p in runs]
    print("".join(outs), end="")
    bad = sum(o.count("FAIL ") for o in outs) + sum(p.returncode != 0 for p in runs)
    print("ALL PASS" if not bad else f"{bad} failed")
    sys.exit(1 if bad else 0)
PART = sys.argv[1]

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


MEM = 0xC0100000                              # master_block() for the test: below the heap's permanent side
SEQ0 = 0x24021C88                             # cell (row 0, col 0), pattern A

g, r = rig()
e = r.e
live = [1]
e.stubs[e.sym["b2_live"]] = lambda: e.ret(live[0])
e.stubs[e.sym["master_block"]] = lambda: e.ret(MEM)


def seq(row, col, sub=0):
    return SEQ0 + row * 0x370 + col * 0xB0 + sub * 0x2C


def idx(row, col, sub=0):
    return sub * 20 + row * 5 + col


TAB = MEM + 0x56800 + 0x3E110 + 0xD20          # euclidpage.h EUC_OFFSET: magic, spare, 16 x 40 B, pend, want
PG, PG_BYTES = MEM + 0x56800 + 0x3C800 + 0x160, 0xAC
MAGIC = 0x45554331
rd = lambda at, n: bytes(e.uc.mem_read(at, n))


def boot():
    """SDRAM as a power-on leaves it: garbage, the magics cleared (master.c)"""
    e.uc.mem_write(TAB, b"\xA7" * 728)
    e.uc.mem_write(PG, b"\xA7" * PG_BYTES)
    e.w32(TAB, 0)


def table():
    """{(row, col, pattern): (mode, lanes, k0)}"""
    if e.r32(TAB) & 0xFFFFFFFF != MAGIC:
        return None
    t = {}
    for i in range(16):
        b = rd(TAB + 8 + 40 * i, 40)
        if b[36] != 0xFF:
            k = b[36]
            assert (k // 5 % 4, k % 5, k // 20) not in t, "a cell twice"
            t[k // 5 % 4, k % 5, k // 20] = (b[37], b[:32], struct.unpack("<i", b[32:36])[0])
    return t


def put(cell, mode, lanes, k0=0):
    s = r.call(e.sym["euc_alloc"], TAB, idx(*cell))
    assert s
    e.uc.mem_write(s, lanes + struct.pack("<i", k0))
    e.uc.mem_write(s + 37, bytes([mode]))


def project(cells):
    """(row, col, sub, drum, extra): drum = the mode flag (P_DRUM), in pattern A's settings"""
    o = ['<?xml version="1.0" encoding="UTF-8"?>', "<document>", '<session version="2">']
    for row, col, sub, drum, extra in cells:
        o.append(f'<cell row="{row}" column="{col}" layer="1" seqsublayer="{sub}" type="noteseq"><params drum="{drum}"/>'
                 f'<sequence><seqevent step="0" type="note" strtks="0" pitch="36" lentks="240"/></sequence>{extra}</cell>')
    o += ["</session>", "</document>"]
    return "\n".join(o).encode()


def cell(xml, row, col, sub=0):
    m = re.search(rb'<cell row="%d" column="%d" layer="1" seqsublayer="%d"[^>]*>.*?</cell>' % (row, col, sub), xml, re.S)
    return m.group(0) if m else b""


save = lambda: r.save(e.sym["savexml"])[:2]
D = bytes([16, 0, 0, 0, 100, 100, 0])
DEFAULT = b"".join(D + bytes([0x30 | i]) for i in range(4))
PADS = bytes([16, 5, 3, 2, 100, 127, 0, 0x30, 100, 100, 99, 100, 0, 1, 36, 0x3F, 7, 0, 6, 0, 50, 90, 127, 0x32, 1, 1, 0, 1, 99, 64, 51, 0x33])
MELO = bytes([13, 7, 12, 100, 100, 93, 0, 0x30, 16, 4, 0, 0, 80, 1, 11, 0x60, 12, 3, 1, 40, 100, 127, 4, 0x00, 16, 0, 0, 0, 100, 100, 6, 0x30])

boot()
BASE = project([(0, 0, 0, 0, ""), (0, 0, 1, 0, ""), (1, 2, 0, 0, ""), (3, 4, 0, 0, ""), (3, 4, 3, 0, "")])
EUC = project([(0, 0, 0, 2, ""), (0, 0, 1, 0, ""), (1, 2, 0, 3, ""), (3, 4, 0, 3, ""), (3, 4, 3, 0, "")])
WANT = {(0, 0, 0): (1, PADS, 0), (0, 0, 1): (1, PADS[8:] + PADS[:8], 0), (1, 2, 0): (2, MELO, 0), (3, 4, 3): (2, MELO[8:] + MELO[:8], 0)}


def rings():
    """the project EUC with rings in four of its patterns, saved"""
    r.load(EUC)
    r.call(e.sym["euc_start"], TAB)
    for k, (m, lanes, _) in WANT.items():
        put(k, m, lanes, 77)                   # a Reset at pulse 77: run state, not for the file
    return save()


if PART == "rings":
    check("a project without Euclid loads and does not start the table", r.load(BASE) == 1 and table() is None)
    check("...and its save writes no <euc>", save()[0] == 1 and b"<euc" not in save()[1])

    r.load(EUC)
    r.call(e.sym["euc_start"], TAB)
    check("a project from FEU 1f (the mode, no rings) loads: no entry, the page shows its defaults", table() == {})
    res, xml = rings()
    check("the save writes one <euc> per pattern with rings, both modes", res == 1 and xml.count(b"<euc ") == 4, xml.count(b"<euc "))
    check("...inside its cell, after </sequence>", re.search(rb'</sequence>\s*<euc m="1" a0="[-0-9]+" b0="[-0-9]+" [^>]*b3="[-0-9]+"/>\s*</cell>$', cell(xml, 0, 0)) is not None, cell(xml, 0, 0)[-200:])

    r.load(BASE)
    check("a project without Euclid over it: the rings go", table() == {}, table())
    check("the saved project loads", r.load(xml) == 1)
    check("...with every ring back, all 8 values, both modes, patterns A, B and D; counting from the start", table() == WANT, table())
    check("...at power-on too (memory full of garbage, no page seen yet)", (boot(), r.load(xml), table())[2] == WANT, table())
    check("...then the page's own start leaves them alone", (r.call(e.sym["euc_start"], TAB), table())[1] == WANT)
    check("...no Reset is waiting", rd(TAB + 8 + 640, 64) == struct.pack("<i", -2 ** 31) * 16 and rd(TAB + 8 + 704, 16) == bytes(16))
    _no_env2 = lambda b: re.sub(rb'\s*<modsource [^>]*src="env2"[^>]*/>', b"", b)
    check("saving again writes the same file", _no_env2(save()[1]) == _no_env2(xml))
if PART == "full":
    # ---- a full table: 16 patterns, over 16 others ----
    def full(cols, mode, lanes):
        cs = [(row, c, sub) for row in range(4) for c in cols for sub in range(2)]
        return cs, project([(*c, 0 if c[2] else mode + 1, "") for c in cs]), {c: (mode, lanes, 0) for c in cs}

    files = []
    for cols, mode, lanes in (((0, 1), 1, PADS), ((3, 4), 2, MELO)):
        cs, p, want = full(cols, mode, lanes)
        r.load(BASE), r.load(p), r.call(e.sym["euc_start"], TAB)
        for c in cs:
            put(c, mode, lanes)
        files.append((save()[1], want))
    check("16 patterns are saved", [f.count(b"<euc ") for f, _ in files] == [16, 16])
    got = [(r.load(f), table() == want)[1] for f, want in (files[0], files[1], files[1])]
    check("16 patterns over 16 others, and over themselves: all come back", got == [True] * 3, got)
    half = project([(3, 0, 0, 0, "")])
    r.load(files[0][0]), r.load(half)
    check("a smaller project over a full one: nothing stays", table() == {}, table())
if PART == "bad":
    # ---- bad files ----
    two = lambda b: struct.unpack("<ii", b)
    A, B = two(PADS[:8])
    bad = [bytes([0]) + PADS[1:8], bytes([101]) + PADS[1:8], bytes([4, 5, 0, 0]) + PADS[4:8], bytes([4, 2, 4, 0]) + PADS[4:8], bytes([4, 2, 0, 3]) + PADS[4:8],
           PADS[:4] + bytes([101, 100, 0, 0x30]), PADS[:4] + bytes([100, 0, 0, 0x30]), PADS[:4] + bytes([100, 128, 0, 0x30]),
           PADS[:4] + bytes([100, 100, 128, 0x30]), PADS[:4] + bytes([100, 100, 0, 0x70]), PADS[:4] + bytes([100, 100, 0, 0xB0])]
    at = [(row, col, 0) for row in range(4) for col in range(5)][:len(bad)]
    bads = [two(b) for b in bad]
    r.load(project([(*c, 2, f'<euc m="1" a0="{a_}" b0="{b_}" a1="{A}" b1="{B}" a2="x" b2="{B}" a3="{A}"/>') for c, (a_, b_) in zip(at, bads)]))
    ok = [table().get(c) == (1, DEFAULT[:8] + PADS[:8] + DEFAULT[16:], 0) for c in at]
    check("a broken, half or missing lane is a default (silent) one, the good lane beside it stays", all(ok), ok)
    r.load(project([(0, 0, 0, 2, f'<euc m="3" a0="{A}" b0="{B}"/>'), (1, 2, 0, 2, f'<euc a0="{A}" b0="{B}"/>')]))
    check("an unknown or missing mode: no rings", table() == {}, table())
if PART == "left":
    r_, xml = rings()
    # ---- a sequence that left Euclid, a cleared cell, bank 2 off ----
    r.load(xml)
    fw_set = 0x08093ECC
    r.call(fw_set, seq(1, 2), 0x17A, 0)
    check("a sequence that has left Euclid is not saved with rings", (lambda x: x.count(b"<euc ") == 3 and b"<euc" not in cell(x, 1, 2))(save()[1]))
    r.load(xml)
    r.call(e.sym["seqmod_defaults"], seq(0, 0, 1), 0x7A, 0)
    check("a pattern put back to defaults (cleared, new project) drops its own rings only", table() == {k: v for k, v in WANT.items() if k != (0, 0, 1)}, table())
    r.load(xml)
    live[0] = 0
    x = save()[1]
    r.load(BASE)
    check("bank 2 not live: nothing is written, the table is not touched", b"<euc" not in x and table() == WANT)
    live[0] = 1
if PART == "stock":
    res, xml = rings()
    # ---- stock 3.1.9 ----
    gs, rs = rig("firmware/BLACKBOX-3.1.9.bin")
    check("stock 3.1.9 loads our project", rs.load(xml) == 1)
    res, sxml, _, _ = rs.save(0x08096754)
    check("...keeps the notes and drops <euc> when it saves", res == 1 and b"<euc" not in sxml and sxml.count(b"<seqevent") == xml.count(b"<seqevent"))
sys.exit(1 if fails else 0)
