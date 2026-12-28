"""GEN knobs through a project save and load (src/gen.c, 2026-12-18).

Stock's real loader FUN_08096ad8 (through the patched call at 0x08096db4 -> seqmod_gen_load_thunk) and the build's
writer (savexml.c), on the built seqmod image, the data block at its real address. b2_live / master_block are stubbed
(bank 2 live, an SDRAM block of our own). Checked: a cell with GEN knobs saves one <gen> tag inside its cell, after
</sequence>; the saved project loads them back exactly; cells without GEN write nothing; another project without
<gen> clears them (cells sit at fixed addresses); out-of-range values fall back; with bank 2 not live nothing is read
or written; patterns B-D and song sections never get GEN; stock 3.1.9 loads our file with the same events.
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


MEM = 0xC0100000                              # master_block() for the test: below the heap's permanent side
GEN_OFFSET = 0x56800 + 0x44110 + 0x1800
BLK = MEM + GEN_OFFSET
BLK2 = MEM + ((0x56800 + 0x37800 + 0x1000 - (4 + 60 * 36)) & ~7)   # patterns B-D (gen.h GEN2_OFFSET)
SEQ0 = 0x24021C88                             # cell (row 0, col 0), pattern A
FIELDS = "dd ds dr dp dx td ts tr tp tx gr cm cp dy gp sc rt dn tn cn".split()

g, r = rig()
e = r.e
live = [1]


def b2_live():
    e.ret(live[0])


def master_block():
    e.ret(MEM)


e.stubs[e.sym["b2_live"]] = b2_live
e.stubs[e.sym["master_block"]] = master_block


def seq(row, col, sub=0):
    return SEQ0 + row * 0x370 + col * 0xB0 + sub * 0x2C


def get(row, col, sub=0):
    return r.call(e.sym["gen_get"], MEM, seq(row, col, sub))


def entry_at(row, col, sub=0):
    i = row * 5 + col
    return BLK + 4 + i * 36 if sub == 0 else BLK2 + 4 + ((sub - 1) * 20 + i) * 36


def knobs(row, col, sub=0):
    """-> dict of the 15 saved fields, or None if the cell's entry is unused"""
    at = entry_at(row, col, sub)
    b = bytes(e.uc.mem_read(at, 36))
    if not b[30]:
        return None
    import struct
    v = struct.unpack_from("<HHhHIHHhHIHH", b)          # cp|gp<<4 at 28, dy 29, used 30, sc 31, rt 32, dn tn cn 33-35
    v += (b[28] & 15, b[29], b[28] >> 4, b[31], b[32], b[33], b[34], b[35])
    return dict(zip(FIELDS, v))


def poke(row, col, vals, sub=0):
    import struct
    at = get(row, col, sub)
    cp, dy, gp, sc, rt, dn, tn, cn = vals[12:]
    e.uc.mem_write(at, struct.pack("<HHhHIHHhHIHHBBBBBBBB", *vals[:12], cp | gp << 4, dy, 1, sc, rt, dn, tn, cn))


def project(cells):
    """A small project: noteseq cells (row, col, sub) each with two notes, plus a section."""
    o = ['<?xml version="1.0" encoding="UTF-8"?>', "<document>", '<session version="2">']
    for row, col, sub, extra in cells:
        o.append(f'<cell row="{row}" column="{col}" layer="1" seqsublayer="{sub}" type="noteseq"><params/>'
                 f'<sequence><seqevent step="0" type="note" strtks="0" pitch="36" lentks="240"/>'
                 f'<seqevent step="4" type="note" strtks="3840" pitch="38" lentks="240"/></sequence>{extra}</cell>')
    o.append('<cell row="0" column="0" layer="2" seqsublayer="0" type="section"><params/><sequence/>'
             '<gen dd="900"/></cell>')
    o += ["</session>", "</document>"]
    return "\n".join(o).encode()


BASE = project([(0, 0, 0, ""), (2, 3, 0, ""), (1, 1, 1, "")])
check("a project without GEN loads", r.load(BASE) == 1)
check("...and no cell has GEN knobs", all(knobs(rr, c) is None for rr in range(4) for c in range(5)))
res, xml, _, _ = r.save(e.sym["savexml"])
check("...and its save writes no <gen> tag", res == 1 and b"<gen" not in xml)

V00 = (812, 345, -7, 999, 0xDEADBEEF, 120, 1000, 63, 0, 1, 1000, 1000, 5, 100, 2, 77, 11, 0, 127, 64)
V23 = (0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
poke(0, 0, V00)
poke(2, 3, V23)
check("gen_get on pattern B / D gives their own entries in the LFO block tail",
      get(1, 1, 1) == entry_at(1, 1, 1) and get(3, 4, 3) == entry_at(3, 4, 3), (hex(get(1, 1, 1)), hex(entry_at(1, 1, 1))))
check("...and the last one ends within 8 bytes of the block end (8-aligned start)", entry_at(3, 4, 3) + 36 <= MEM + 0x56800 + 0x37800 + 0x1000 and entry_at(3, 4, 3) + 36 > MEM + 0x56800 + 0x37800 + 0x1000 - 8)
check("gen_get between pattern stores gives nothing", r.call(e.sym["gen_get"], MEM, seq(1, 1) + 0x10) == 0)
r.call(e.sym["seqmod_defaults"], seq(3, 4, 3), 0x7a, 0)
V11B = (100, 200, 3, 400, 7, 500, 600, -4, 700, 9, 800, 900, 1, 50, 1, 30, 4, 36, 38, 39)
poke(1, 1, V11B, 1)
check("gen_get on a song section gives nothing", r.call(e.sym["gen_get"], MEM, 0x240218C8 + 0x1180) == 0)
check("gen_get outside the cells gives nothing", r.call(e.sym["gen_get"], MEM, seq(4, 0)) == 0
      and r.call(e.sym["gen_get"], MEM, seq(0, 0) - 0xB0) == 0)
res, xml, _, _ = r.save(e.sym["savexml"])
tags = re.findall(rb"<gen [^>]*/>", xml)
check("the save writes exactly three <gen> tags (A, A, pattern B)", res == 1 and len(tags) == 3, tags)
c11 = re.search(rb'<cell row="1" column="1" layer="1" seqsublayer="1"[^>]*>.*?</cell>', xml, re.S)
check("pattern B's tag sits in its own cell (seqsublayer 1)", c11 is not None and b"<gen " in c11.group(0))
c00 = re.search(rb'<cell row="0" column="0" layer="1" seqsublayer="0"[^>]*>.*?</cell>', xml, re.S)
check("cell (0, 0)'s tag sits inside its cell, after </sequence>",
      c00 is not None and re.search(rb"</sequence>\s*<gen [^>]*/>\s*</cell>$", c00.group(0)) is not None,
      c00.group(0)[-300:] if c00 else xml[:300])
check("...and carries every value (seed as signed 32-bit)",
      c00 is not None and all(f' {k}="{v}"'.encode() in c00.group(0) for k, v in
                              zip(FIELDS, V00[:4] + (0xDEADBEEF - (1 << 32),) + V00[5:])), c00.group(0)[-300:] if c00 else "")

check("a project without GEN loads over it", r.load(BASE) == 1)
check("...and clears the old knobs (cells sit at fixed addresses)", knobs(0, 0) is None and knobs(2, 3) is None
      and knobs(1, 1, 1) is None,
      (knobs(0, 0), knobs(2, 3)))
check("the saved project loads", r.load(xml) == 1)
check("cell (0, 0)'s knobs come back exactly", knobs(0, 0) == dict(zip(FIELDS, V00)), knobs(0, 0))
check("cell (2, 3)'s all-zero knobs come back (used, not defaults)", knobs(2, 3) == dict(zip(FIELDS, V23)), knobs(2, 3))
check("pattern B's knobs come back exactly", knobs(1, 1, 1) == dict(zip(FIELDS, V11B)), knobs(1, 1, 1))
check("no other cell got knobs (the section's <gen> is ignored)",
      [(rr, c, s) for s in range(4) for rr in range(4) for c in range(5) if knobs(rr, c, s) is not None]
      == [(0, 0, 0), (2, 3, 0), (1, 1, 1)])
r.call(e.sym["seqmod_defaults"], seq(2, 3), 0x7a, 0)
check("stock resetting a cell to defaults (new project, cell cleared) drops its GEN knobs only",
      knobs(2, 3) is None and knobs(0, 0) == dict(zip(FIELDS, V00)), (knobs(2, 3), knobs(0, 0)))
check("the saved project loads again", r.load(xml) == 1 and knobs(2, 3) == dict(zip(FIELDS, V23)))
res2, xml2, _, _ = r.save(e.sym["savexml"])
# Env 2 (SONG 0l2+): a load makes the Env 2 slot-1 rows in this rig, so a second save has extra <modsource src="env2"> lines
# that are not GEN's. Compared without them (noted in the handoff: found while merging GEN 1d, not GEN's).
_no_env2 = lambda b: re.sub(rb'\s*<modsource [^>]*src="env2"[^>]*/>', b"", b)
check("saving again writes the same file (Env 2 modsource rows aside)", res2 == 1 and _no_env2(xml2) == _no_env2(xml))

# GEN 1e: the live bits (gen_knobs.used bits 2 and 3) are saved as lv and come back; a cell without them writes no lv
e.uc.mem_write(entry_at(0, 0) + 30, bytes([1 | 1 << 2]))
e.uc.mem_write(entry_at(2, 3) + 30, bytes([1 | 3 << 2]))
res_lv, xml_lv, _, _ = r.save(e.sym["savexml"])
lv00 = re.search(rb'<cell row="0" column="0" layer="1" seqsublayer="0"[^>]*>.*?</cell>', xml_lv, re.S)
lv23 = re.search(rb'<cell row="2" column="3" layer="1" seqsublayer="0"[^>]*>.*?</cell>', xml_lv, re.S)
lv11 = re.search(rb'<cell row="1" column="1" layer="1" seqsublayer="1"[^>]*>.*?</cell>', xml_lv, re.S)
check("GEN live: LIVE writes lv=\"1\", LIVE + REPLACE lv=\"3\", a cell with neither writes no lv",
      res_lv == 1 and b' lv="1"' in lv00.group(0) and b' lv="3"' in lv23.group(0) and b" lv=" not in lv11.group(0))
check("GEN live: the project loads and the live bits come back (used = 5 and 13), the data bit set after them",
      r.load(xml_lv) == 1 and bytes(e.uc.mem_read(entry_at(0, 0) + 30, 1)) == bytes([5])
      and bytes(e.uc.mem_read(entry_at(2, 3) + 30, 1)) == bytes([13])
      and bytes(e.uc.mem_read(entry_at(1, 1, 1) + 30, 1)) == bytes([1]))
check("GEN live: an old project (no lv) loads with live off",
      r.load(xml) == 1 and bytes(e.uc.mem_read(entry_at(0, 0) + 30, 1)) == bytes([1]))
check("GEN live: lv out of range is live off", r.load(project([(0, 0, 0, '<gen dd="5" lv="7"/>')])) == 1
      and bytes(e.uc.mem_read(entry_at(0, 0) + 30, 1)) == bytes([1]))

# PITCH 3: the pitch / pads settings (struct gen_pset, 16 bytes a cell) ride in the same <gen> tag as p0 .. pf
PSET = MEM + ((GEN_OFFSET + 0x2D4 + 7) & ~7)
PS = bytes([5 | 0x20, 55, 20, 60, 30, 25, 10, 70, 0xE2, 0x95, 0x31, 0x02, 17, 0x31, 0x02, 35])   # flags (on, pads), grav -30, ..., oct, pseed, pads
PS_B = bytes(range(1, 17))
r.load(xml)
e.uc.mem_write(PSET + (2 * 5 + 3) * 16, PS)
e.uc.mem_write(PSET + 4 * 16, b"\0" * 16)
res, xmlp, _, _ = r.save(e.sym["savexml"])
c23 = re.search(rb'<cell row="2" column="3" layer="1" seqsublayer="0"[^>]*>.*?</cell>', xmlp, re.S)
check("PITCH 3: a cell with pitch settings writes p0 .. pf in its <gen> tag",
      res == 1 and c23 is not None and all(f' p{k:x}="{PS[k]}"'.encode() in c23.group(0) for k in range(16)),
      c23.group(0)[-300:] if c23 else "")
c00 = re.search(rb'<cell row="0" column="0" layer="1" seqsublayer="0"[^>]*>.*?</cell>', xmlp, re.S)
check("...a cell with all-zero settings writes none (stock-sized file)", c00 is not None and b" p0=" not in c00.group(0))
e.uc.mem_write(PSET + (2 * 5 + 3) * 16, b"\0" * 16)
check("...the file loads again", r.load(xmlp) == 1)
check("...and the settings come back exactly", bytes(e.uc.mem_read(PSET + (2 * 5 + 3) * 16, 16)) == PS,
      bytes(e.uc.mem_read(PSET + (2 * 5 + 3) * 16, 16)).hex())
check("...an old file (a <gen> without p0 ..) loads them off", r.load(xml) == 1
      and bytes(e.uc.mem_read(PSET + (2 * 5 + 3) * 16, 16)) == bytes(16))
e.uc.mem_write(PSET + 0, PS_B)
check("...a project without <gen> clears a cell's settings", r.load(BASE) == 1 and bytes(e.uc.mem_read(PSET, 16)) == bytes(16))
r.load(xml)
e.uc.mem_write(PSET + 0, PS_B)
r.call(e.sym["seqmod_defaults"], seq(0, 0), 0x7a, 0)
check("...stock resetting the cell drops its settings", bytes(e.uc.mem_read(PSET, 16)) == bytes(16))

BAD = project([(0, 0, 0, '<gen dd="5000" ds="-1" dr="99" cp="7" dy="101" gp="3" cm="1001" gr="1001" tp="x" sc="106" rt="12"/>')])
check("a project with out-of-range GEN values loads", r.load(BAD) == 1)
k = knobs(0, 0)
check("...each bad value falls back to its default",
      k is not None and (k["dd"], k["ds"], k["dr"], k["cp"], k["dy"], k["gp"], k["cm"], k["gr"], k["tp"], k["sc"], k["rt"])
      == (500, 0, 0, 0, 0, 0, 0, 0, 500, 0, 0), k)

live[0] = 0
check("bank 2 not live: the saved project loads", r.load(xml) == 1)
check("...and GEN memory is not touched", knobs(0, 0) == k, knobs(0, 0))
res, xml3, _, _ = r.save(e.sym["savexml"])
check("...and the save writes no <gen> tag", res == 1 and b"<gen" not in xml3)
live[0] = 1

gs, rs = rig("firmware/BLACKBOX-3.1.9.bin")
check("stock 3.1.9 loads our project", rs.load(xml) == 1)
res, sxml, _, _ = rs.save(0x08096754)
check("...keeps the same events, and drops the <gen> tags when it saves",
      res == 1 and b"<gen" not in sxml and sxml.count(b"<seqevent") == xml.count(b"<seqevent"),
      (sxml.count(b"<seqevent"), xml.count(b"<seqevent")))
print(f"{fails} failed")
sys.exit(1 if fails else 0)
