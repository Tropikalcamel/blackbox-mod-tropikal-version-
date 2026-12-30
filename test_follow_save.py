"""GEN Follow's settings through a project save and load (src/follow.c, entered from gen.c's gen_save / gen_load / gen_drop).

Stock's real loader FUN_08096ad8 (through the patched call at 0x08096db4 -> seqmod_gen_load_thunk) and the build's
writer (savexml.c), on the built seqmod image, the data block at its real address. b2_live / master_block are stubbed
(bank 2 live, an SDRAM block of our own). Checked: a cell with Follow values saves one <follow> element inside its cell,
after <gen> (or after </sequence> without GEN data), only the attributes that are not default, gd / ca / an in Seq 1's
cells only, no element when everything is default; the saved project loads back exactly (all four patterns); a project
without <follow> clears the old values (cells sit at fixed addresses); out-of-range values fall back; a cell cleared by
stock drops its values; with bank 2 not live nothing is read or written; an old file's role 1 is still the number 1
and the name for it is Stabs; stock 3.1.9 loads our file with the same events.
Same rig as test_gen_save.py.
"""
import re
import struct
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


MEM = 0xC0100000                              # master_block() for the test: below the heap's permanent side
FB = MEM + 0x56800 + 0x437E0                  # follow.h's block (FOLLOW_OFFSET)
LINK, INDEP, ROLE, GUIDE, CALL, ANCHOR = FB + 16, FB + 96, FB + 176, FB + 256, FB + 260, FB + 264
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


def get(row, col, sub=0):
    return r.call(e.sym["gen_get"], MEM, seq(row, col, sub))


def rd(at, n=1):
    return bytes(e.uc.mem_read(at, n))


def vals(row, col, sub=0):
    """-> (link, indep, role) of the cell, and (guide, call, anchor) of its pattern when it is Seq 1's"""
    i = idx(row, col, sub)
    v = (rd(LINK + i)[0], rd(INDEP + i)[0], rd(ROLE + i)[0])
    return v + ((rd(GUIDE + sub)[0], rd(CALL + sub)[0], rd(ANCHOR + sub)[0]) if i % 20 == 0 else ())


def put(row, col, sub=0, link=0, indep=0, role=0, guide=None, call=None, anchor=None):
    i = idx(row, col, sub)
    e.uc.mem_write(LINK + i, bytes([link]))
    e.uc.mem_write(INDEP + i, bytes([indep]))
    e.uc.mem_write(ROLE + i, bytes([role]))
    if guide is not None:
        e.uc.mem_write(GUIDE + sub, bytes([guide]))
        e.uc.mem_write(CALL + sub, bytes([call]))
        e.uc.mem_write(ANCHOR + sub, bytes([anchor]))


def data():
    return rd(FB + 16, 256)                    # every saved value (the label snapshot in front of it is run time)


def project(cells):
    """noteseq cells (row, col, sub, extra) each with two notes, plus a section"""
    o = ['<?xml version="1.0" encoding="UTF-8"?>', "<document>", '<session version="2">']
    for row, col, sub, extra in cells:
        o.append(f'<cell row="{row}" column="{col}" layer="1" seqsublayer="{sub}" type="noteseq"><params/>'
                 f'<sequence><seqevent step="0" type="note" strtks="0" pitch="36" lentks="240"/>'
                 f'<seqevent step="4" type="note" strtks="3840" pitch="38" lentks="240"/></sequence>{extra}</cell>')
    o.append('<cell row="0" column="0" layer="2" seqsublayer="0" type="section"><params/><sequence/>'
             '<follow lk="3" gd="2"/></cell>')
    o += ["</session>", "</document>"]
    return "\n".join(o).encode()


def cell(xml, row, col, sub=0):
    m = re.search(rb'<cell row="%d" column="%d" layer="1" seqsublayer="%d"[^>]*>.*?</cell>' % (row, col, sub), xml, re.S)
    return m.group(0) if m else b""


ALL = [(0, 0, 0, ""), (0, 0, 1, ""), (0, 0, 2, ""), (0, 0, 3, ""), (1, 2, 0, ""), (2, 3, 0, ""), (3, 4, 2, ""), (1, 1, 1, "")]
BASE = project(ALL)
check("a project without Follow loads", r.load(BASE) == 1)
check("...the block was started (magic 'FOL2') and everything is default", rd(FB, 4) == b"2LOF" and data() == bytes(256), rd(FB, 8))
res, xml, _, _ = r.save(e.sym["savexml"])
check("...and its save writes no <follow> element", res == 1 and b"<follow" not in xml)
check("...the section cell's <follow> in the project is ignored (only sequence cells have Follow)", data() == bytes(256))

# ---- every kind of value, every pattern ----
put(0, 0, 0, 5, 33, 14, 2, 1, 7)
put(0, 0, 1, 0, 0, 0, 1, 0, 16)          # pattern B: only the pattern's values (Seq 1's cell)
put(0, 0, 2, 16, 100, 19, 0, 1, 0)       # pattern C: everything, the highest values
put(0, 0, 3, 0, 0, 0, 0, 0, 0)           # pattern D: all default
put(1, 2, 0, 0, 0, 15)                   # a role only
put(2, 3, 0, 1, 0, 0)                    # a link only
put(3, 4, 2, 0, 77, 13)                  # pattern C of the 5th column: Indep and the lowest new role
put(1, 1, 1, 2, 3, 18)
SAVED = {k: vals(*k) for k in [(0, 0, 0), (0, 0, 1), (0, 0, 2), (0, 0, 3), (1, 2, 0), (2, 3, 0), (3, 4, 2), (1, 1, 1)]}
FILE_DATA = data()
res, xml, _, _ = r.save(e.sym["savexml"])
tags = re.findall(rb"<follow [^>]*/>", xml)
check("the save writes one <follow> per cell with a value (seven of the eight; pattern D is all default; the section none)",
      res == 1 and len(tags) == 7, tags)
c = cell(xml, 0, 0, 0)
check("cell (0, 0) pattern A: every attribute, inside the cell after </sequence>",
      re.search(rb'</sequence>\s*<follow lk="5" in="33" ro="14" gd="2" ca="1" an="7"/>\s*</cell>$', c) is not None, c[-200:])
check("pattern B: only gd and an (a zero value is not written)",
      re.search(rb'</sequence>\s*<follow gd="1" an="16"/>\s*</cell>$', cell(xml, 0, 0, 1)) is not None, cell(xml, 0, 0, 1)[-120:])
check("pattern C: the highest values (16, 100, 19, Guide 0 not written, Call 1)",
      re.search(rb'<follow lk="16" in="100" ro="19" ca="1"/>', cell(xml, 0, 0, 2)) is not None, cell(xml, 0, 0, 2)[-120:])
check("pattern D, all default: no element", b"<follow" not in cell(xml, 0, 0, 3))
check("a cell that is not Seq 1's writes no gd / ca / an (they are the pattern's, in Seq 1's cell)",
      re.search(rb'<follow ro="15"/>', cell(xml, 1, 2)) is not None and all(b" " + k + b"=" not in b"".join(re.findall(rb"<follow [^>]*/>", cell(xml, 1, 2) + cell(xml, 2, 3) + cell(xml, 1, 1, 1) + cell(xml, 3, 4, 2))) for k in (b"gd", b"ca", b"an")))
check("a role without GEN data: <follow> right after </sequence>, no <gen>", re.search(rb"</sequence>\s*<follow ro=\"15\"/>\s*</cell>$", cell(xml, 1, 2)) is not None and b"<gen" not in cell(xml, 1, 2))
check("a link only / an Indep and role only", b'<follow lk="1"/>' in cell(xml, 2, 3) and b'<follow in="77" ro="13"/>' in cell(xml, 3, 4, 2))

# ---- load back ----
check("a project without Follow loads over it", r.load(BASE) == 1)
check("...and clears every value (cells sit at fixed addresses)", data() == bytes(256), data().hex())
check("the saved project loads", r.load(xml) == 1)
check("...and every value comes back exactly, all four patterns", {k: vals(*k) for k in SAVED} == SAVED, {k: vals(*k) for k in SAVED})
check("...the whole block is byte for byte as it was (nothing leaked into other cells)", data() == FILE_DATA)
res2, xml2, _, _ = r.save(e.sym["savexml"])
_no_env2 = lambda b: re.sub(rb'\s*<modsource [^>]*src="env2"[^>]*/>', b"", b)       # as test_gen_save.py: Env 2's rows are not ours
check("saving again writes the same file", res2 == 1 and _no_env2(xml2) == _no_env2(xml))

# ---- GEN and Follow alone and together ----
GEN_ONLY = project([(0, 0, 0, '<gen dd="900"/>'), (1, 2, 0, '<follow ro="14"/>'), (2, 3, 0, '<gen dd="100"/><follow lk="4"/>')])
check("GEN without follow, follow without GEN, both: the project loads", r.load(GEN_ONLY) == 1)
check("...each cell has what its element says (GEN without follow: follow default)",
      vals(0, 0) == (0, 0, 0, 0, 0, 0) and vals(1, 2) == (0, 0, 14) and vals(2, 3) == (4, 0, 0), (vals(0, 0), vals(1, 2), vals(2, 3)))
check("...and GEN's knobs are as before (cell (0, 0) 900, cell (2, 3) 100, none on the follow-only cell)",
      struct.unpack_from("<H", rd(MEM + 0x56800 + 0x44110 + 0x1800 + 4, 2))[0] == 900
      and rd(MEM + 0x56800 + 0x44110 + 0x1800 + 4 + (1 * 5 + 2) * 36 + 30, 1) == b"\0"
      and struct.unpack_from("<H", rd(MEM + 0x56800 + 0x44110 + 0x1800 + 4 + (2 * 5 + 3) * 36, 2))[0] == 100)
res, xml3, _, _ = r.save(e.sym["savexml"])
c00, c12, c23 = cell(xml3, 0, 0), cell(xml3, 1, 2), cell(xml3, 2, 3)
check("...the save: GEN alone has no <follow>, follow alone has no <gen>, both: <gen> first, <follow> after it",
      b"<follow" not in c00 and b"<gen" in c00 and b"<gen" not in c12 and b'<follow ro="14"/>' in c12
      and re.search(rb'<gen [^>]*/>\s*<follow lk="4"/>\s*</cell>$', c23) is not None, (c00[-90:], c12[-60:], c23[-120:]))
r.load(xml)                                                      # all values on again
r.load(GEN_ONLY)
check("a GEN-only project loaded over a full one clears the follow values it has no element for",
      vals(0, 0, 1) == (0, 0, 0, 0, 0, 0) and vals(0, 0, 2) == (0, 0, 0, 0, 0, 0) and vals(1, 1, 1) == (0, 0, 0), data().hex()[:80])

# ---- bad values ----
BAD = project([(0, 0, 0, '<follow lk="17" in="101" ro="5" gd="3" ca="2" an="17"/>'),
               (1, 2, 0, '<follow lk="x" in="-1" ro="21"/>'),
               (2, 3, 0, '<follow lk="4" in="999" ro="12" gd="1"/>'),
               (3, 3, 0, '<follow lk="16" in="100" ro="13"/>'),
               (0, 0, 1, '<follow gd="2" ca="1" an="16"/>')])
check("a project with out-of-range Follow values loads", r.load(BAD) == 1)
check("...each bad value is its default (ro 1 .. 12 and 21, lk 17, in 101, gd 3, ca 2, an 17, a letter, a minus)",
      vals(0, 0) == (0, 0, 0, 0, 0, 0) and vals(1, 2) == (0, 0, 0), (vals(0, 0), vals(1, 2)))
check("...the good ones in the same element stay (lk 4 with in 999 bad; lk 16, in 100, ro 13; gd on Seq 1's pattern B)",
      vals(2, 3) == (4, 0, 0) and vals(3, 3) == (16, 100, 13) and vals(0, 0, 1) == (0, 0, 0, 2, 1, 16), (vals(2, 3), vals(3, 3), vals(0, 0, 1)))
check("...gd on a cell that is not Seq 1's is ignored (the pattern's own comes from Seq 1's cell)",
      r.load(project([(1, 2, 0, '<follow gd="2" ca="1" an="9"/>')])) == 1 and data() == bytes(256))

# ---- role 20 (Drums, FOL 1b) ----
check("a project with ro=\"20\" (Drums) loads it, ro=\"21\" is default", r.load(project([(0, 0, 0, '<follow ro="20"/>'), (1, 2, 0, '<follow ro="21"/>')])) == 1
      and vals(0, 0)[2] == 20 and vals(1, 2)[2] == 0, (vals(0, 0), vals(1, 2)))
res, xmld, _, _ = r.save(e.sym["savexml"])
check("...and it saves ro=\"20\" again", b'<follow ro="20"/>' in cell(xmld, 0, 0), cell(xmld, 0, 0)[-120:])

# ---- stock clears a cell ----
r.load(xml)
before = data()
r.call(e.sym["seqmod_defaults"], seq(2, 3), 0x7A, 0)
check("stock resetting a cell to defaults (cell cleared, new project) drops its values only",
      vals(2, 3) == (0, 0, 0) and vals(0, 0) == SAVED[(0, 0, 0)] and vals(1, 2) == SAVED[(1, 2, 0)], (vals(2, 3), vals(0, 0)))
r.call(e.sym["seqmod_defaults"], seq(0, 0, 1), 0x7A, 0)
check("...Seq 1's pattern B store: its pattern's Guide / Call / Anchor and its own values go, pattern A's stay",
      vals(0, 0, 1) == (0, 0, 0, 0, 0, 0) and vals(0, 0, 0) == SAVED[(0, 0, 0)] and vals(0, 0, 2) == SAVED[(0, 0, 2)])
check("...a reset of a cell without GEN data (it has none) still clears Follow", vals(1, 1, 1) == SAVED[(1, 1, 1)]
      and r.call(e.sym["seqmod_defaults"], seq(1, 1, 1), 0x7A, 0) is not None and vals(1, 1, 1) == (0, 0, 0))
check("...the saved project loads again", r.load(xml) == 1 and data() == before)

# ---- bank 2 not live ----
live[0] = 0
r.load(BASE)
check("bank 2 not live: a project loads and the Follow block is not touched", data() == before)
res, xml4, _, _ = r.save(e.sym["savexml"])
check("...the save writes no <follow> (and no <gen>)", res == 1 and b"<follow" not in xml4 and b"<gen" not in xml4)
live[0] = 1

# ---- the stored role: an old file's role 1 and its name ----
OLD = project([(0, 0, 0, "")]).replace(b'<params/>', b'<params role="1"/>', 1)
check("an old project file with role=\"1\" loads", r.load(OLD) == 1)
res, xml5, _, _ = r.save(e.sym["savexml"])
check("...and saves it as the number 1 (the file holds numbers, not names)", b' role="1"' in cell(xml5, 0, 0), cell(xml5, 0, 0)[:200])
names = [e.cstr(e.r32(e.sym["seqmod_role_names"] + 4 * k)) for k in range(13)]
check("...the stored role names: 13, number 1 is now 'Stabs' (was 'Chords'), the rest as before",
      names == ["None", "Stabs", "Bass", "Melody", "Perc", "Kick", "Snare", "Hihat", "Clap", "Acid", "Pad", "Drone", "Glitch"], names)

# ---- stock 3.1.9 ----
gs, rs = rig("firmware/BLACKBOX-3.1.9.bin")
check("stock 3.1.9 loads our project", rs.load(xml) == 1)
res, sxml, _, _ = rs.save(0x08096754)
check("...keeps the same events, and drops the <follow> elements when it saves",
      res == 1 and b"<follow" not in sxml and sxml.count(b"<seqevent") == xml.count(b"<seqevent"),
      (sxml.count(b"<seqevent"), xml.count(b"<seqevent")))
print(f"{fails} failed")
sys.exit(1 if fails else 0)
