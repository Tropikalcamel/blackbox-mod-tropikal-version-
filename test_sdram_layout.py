"""SDRAM layout: no two owners share a byte of the permanent block (dyn.h DYN_FIRST .. DYN_END).

Reads every owner's offset (and size) from the source's own #defines, evaluates them, and checks:
  - the top-level owners are disjoint and inside DYN_FIRST .. DYN_END;
  - each tail owner (GEN, GEN page, GEN patterns B-D, PadMod, macro matrix) sits inside its parent's block and
    overlaps no other tail owner;
  - the build-time _Static_asserts that keep each parent's struct out of its tail are still in the source.
2026-12-22: GEN's B-D table first sat on PadMod / the macro matrix in seqpage's tail; this is what catches that.
"""
import glob
import re
import sys

src = {}
for f in glob.glob("src/*.h") + glob.glob("src/*.c"):
    for m in re.finditer(r"^#define\s+(\w+)\s+(\(.*?\)|[0-9A-Fa-fx]+u?)\s*(?:/\*|$|//)", open(f, errors="replace").read(), re.M):
        src.setdefault(m.group(1), m.group(2))


def ev(expr, depth=0):
    if isinstance(expr, int):
        return expr
    e = re.sub(r"\b(0x[0-9A-Fa-f]+|\d+)[uU]?\b", r"\1", expr)
    for name in set(re.findall(r"[A-Za-z_]\w*", e)):
        if name in src and depth < 12:
            e = re.sub(r"\b%s\b" % name, "(%d)" % ev(src[name], depth + 1), e)
    return eval(e, {"__builtins__": {}})


def sym(n):
    return ev(src[n])


fails = 0


def check(ok, what):
    global fails
    print(("PASS " if ok else "FAIL ") + what)
    fails += not ok


# top-level owners: (name, offset, size)
TOP = [
    ("dyn_state", sym("DYN_STATE_OFFSET"), 0x100),
    ("lfo", sym("LFO_OFFSET"), 0x1000),
    ("s9", sym("S9_OFFSET"), 0x4000),
    ("repeat", sym("REPEAT_OFFSET"), 0x800),
    ("clip", sym("CLIP_OFFSET"), 0x100),
    ("xf", sym("XF_OFFSET"), 0x1000),
    ("dyn_table", sym("DYN_TABLE_OFFSET"), 0x10),
    ("seqmod", sym("SEQMOD_OFFSET"), sym("SEQMOD_BYTES")),
    ("strip", sym("STRIP_OFFSET"), 0x2c00),
    ("songstrip", sym("SONGSTRIP_OFFSET"), sym("SONGSTRIP_BYTES")),
    ("seqpage", sym("SEQPAGE_OFFSET"), 0x2000),
    ("keystrip", sym("KEYS_OFFSET"), 0x2000),
    ("arp", sym("ARP_OFFSET"), sym("ARP_BYTES")),
    ("tune", sym("TUNE_OFFSET"), sym("TUNE_BYTES")),
    ("ks_edit", sym("KS_EDIT_OFFSET"), 0xa00),
    ("mix", sym("MIX_OFFSET"), sym("MIX_BYTES")),
    ("macro", sym("MACRO_OFFSET"), sym("MACRO_BYTES")),
    ("scales", sym("SCALES_OFFSET"), 0xc00),
    ("env2", sym("ENV2_OFFSET"), 0x3800),
]
first, end = sym("DYN_FIRST"), sym("DYN_END")


def overlaps(a, b):
    return a[1] < b[1] + b[2] and b[1] < a[1] + a[2]


bad = [(a[0], b[0]) for i, a in enumerate(TOP) for b in TOP[i + 1:] if overlaps(a, b)]
check(not bad, "top-level owners are disjoint %s" % bad)
check(all(first <= o and o + s <= end for _, o, s in TOP), "top-level owners are inside DYN_FIRST .. DYN_END")
check(sym("DYN_END") == 0x56800 + 0x4e010, "DYN_END unchanged at 0x4e010 (growing it stopped a build booting, 2026-12-11)")

# tail owners: (name, offset, size, parent)
TAIL = [
    ("gen (pattern A)", sym("GEN_OFFSET"), sym("GEN_BYTES"), "keystrip"),
    ("gen pitch settings", sym("GEN_PSET_OFFSET"), sym("GEN_PSET_BYTES"), "keystrip"),
    ("gen page", sym("GEN_PAGE_OFFSET"), sym("GEN_PAGE_BYTES"), "strip"),
    ("gen (patterns B-D)", sym("GEN2_OFFSET"), sym("GEN2_BYTES"), "lfo"),
    ("drum lanes", sym("DRUM_OFFSET"), sym("DRUM_BYTES"), "lfo"),
    ("padmod", sym("PADMOD_OFFSET"), sym("PADMOD_BYTES"), "seqpage"),
    ("macro matrix", sym("MACRO_MAT_OFFSET"), sym("MACRO_MAT_BYTES"), "seqpage"),
    ("euclid table", sym("EUC_OFFSET"), 728, "seqmod"),
    ("euclid page", sym("EUC_PG_OFFSET"), 172, "repeat"),
    ("gen pitch evolve slots", sym("GEN_EVO_OFFSET"), sym("EVO_BYTES"), "repeat"),
]
top = {n: (n, o, s) for n, o, s in TOP}
for n, o, s, parent in TAIL:
    p = top[parent]
    check(p[1] <= o and o + s <= p[1] + p[2], "%s inside %s's block" % (n, parent))
bad = [(a[0], b[0]) for i, a in enumerate(TAIL) for b in TAIL[i + 1:] if overlaps(a, b)]
check(not bad, "tail owners share no byte %s" % bad)
# a tail owner must not sit on any top-level owner other than its parent (it is inside the parent, which is disjoint
# from the rest, but say it outright)
for n, o, s, parent in TAIL:
    hit = [t[0] for t in TOP if t[0] != parent and overlaps((n, o, s), t)]
    check(not hit, "%s touches no other top-level owner %s" % (n, hit))

# the parents' own structs must stay out of the tails: the asserts are in the source
text = {f: open(f, errors="replace").read() for f in ("src/keystrip.c", "src/lfo.h", "src/pianostrip.h", "src/seqpage.c", "src/padmod.h", "src/macro.h", "src/euclidpage.h", "src/repeat.h")}
check("GEN pattern A (gen.h GEN_OFFSET) takes the block's tail from 0x1800" in text["src/keystrip.c"], "keystrip vs GEN assert present")
check("GEN patterns B-D take the tail of the LFO block" in text["src/lfo.h"], "lfo_state vs GEN B-D assert present")
check("GEN page (genpage.h) has the part's tail" in text["src/pianostrip.h"], "strip vs GEN page assert present")
check("sizeof(struct seqpage) <= 0x2000" in text["src/seqpage.c"], "seqpage struct assert present")

check("seqmod's block tail" in text["src/euclidpage.h"] and "the table starts behind struct seqmod_state" in text["src/euclidpage.h"]
      and "the repeat block's free part below the Evolve slots" in text["src/euclidpage.h"] and "the page starts after note repeat's state" in text["src/euclidpage.h"],
      "Euclid: sizeof(euc_state) <= EUC_BYTES, sizeof(euc_page) <= EUC_PG_BYTES, seqmod_state <= 0xd20 and rpt_state <= 0x160 asserts present")
check(sym("EUC_OFFSET") == sym("SEQMOD_OFFSET") + 0xd20, "the Euclid table starts at seqmod + 0xd20 (master.c clears its magic there)")
check(sym("EUC_PG_OFFSET") == sym("REPEAT_OFFSET") + 0x160, "the Euclid page starts at REPEAT_OFFSET + 0x160")
check(sym("EUC_OFFSET") + 728 <= sym("SEQMOD_OFFSET") + sym("SEQMOD_BYTES") and sym("EUC_PG_OFFSET") + 172 <= sym("GEN_EVO_OFFSET"),
      "the table ends inside seqmod's block, the page ends below pitch's Evolve slots")
check("0x56800u + 0x3e110u + 0xd20u" in open("src/master.c").read(), "master.c clears the Euclid magic at boot")

# the unused room in seqpage's tail below PadMod: seqpage's measured struct (0x16d0, GCC 15.2.1)
check(sym("SEQPAGE_OFFSET") + 0x16d0 <= sym("PADMOD_OFFSET"), "seqpage struct (0x16d0) ends below PadMod")

print("\n%d failed" % fails)
sys.exit(1 if fails else 0)
