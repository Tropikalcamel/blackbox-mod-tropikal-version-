"""Static layout check: stock objects in our memory sit where stock's own code can touch them (no hardware, no emulator).

Why: SEQ 0g boot-looped with a UsageFault, CFSR 0x01000000 (UNALIGNED). seqpage.c's struct held four stock buttons
(strip_btn, storage stock's button constructor fills in) 41 bytes in; stock writes a button's rect with strd, which
faults on an address that is not a multiple of 4. No test ran that path on an unaligned block, and the emulator does
not trap it. This looks at the compiled layout instead, so a badly placed object fails here even in code no test runs.

How: every src/*.c compiled with build.sh's own CFLAGS plus -g into a temp dir (filter.c again with SLICE_DIAG=1 and
prof.c with CPU_PROF=1, the debug-only SDRAM blocks), the DWARF read with arm-none-eabi-objdump --dwarf=info (no
pyelftools in the venv), the offset macros with gcc -E -dM. Never writes into out/.
Checks:
  1. every struct member that is storage for a stock object - a strip_btn, a byte array of 0x20 bytes or more, or one
     of the audited members in STOCK_MEMBERS - is at a multiple of 4 within its outermost struct, and an array of
     them has a stride that is a multiple of 4. A struct holding one is a "holder".
  2. every SDRAM sub-block in master.c's block (`mem + X_OFFSET`, every file) is at a multiple of 8 and of its
     struct's alignment, lies inside the permanent block DYN_FIRST .. DYN_END (dyn.h, SEQ 0m.4), and overlaps no other
     (by sizeof); master.c's boot-time clears (its clear[] list) hit block starts or the table's words.
  3. every struct at a fixed address ((struct x *)0x...) is at a multiple of its alignment (of 8 for a holder).
  4. no `*(T *)(p + CONST)` in src/ has a CONST that is not a multiple of T's size (up to 4), p's element size counted.
NOT checked: the alignment stock's allocator gives the block (FUN_0804436c rounds every size up to 16, so 16 while the
pool starts aligned), stack buffers (gcc's ARM LOCAL_ALIGNMENT word-aligns local arrays and structs), C++ (munchi).

python3 test_layout.py [--src DIR]   (DIR: a copy of src/ to check instead, e.g. to prove a check still bites)
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor

T0 = time.time()
ROOT = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(ROOT, "src")
if "--src" in sys.argv:
    SRC = os.path.abspath(sys.argv[sys.argv.index("--src") + 1])
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


# The audit (2026-12-02): members that hold a stock object, (struct, member, what). Each must exist and be 4-aligned.
STOCK_MEMBERS = [("seqpage", "seqpage", "btn", "4 stock buttons"),
                 ("pianostrip", "strip", "btn", "4 stock buttons"),
                 ("pianostrip", "strip", "menu", "2 stock menus"),
                 ("b2load", "src", "file", "a FatFs FIL that f_open fills")]
# SDRAM sub-blocks that are not a struct cast: macro -> size expression (in macros)
PLAIN_REGIONS = {"PS_OFFSET": "40",                  # filter_dsp.c: 20 pads x 2 bytes
                 "XF_OFFSET": "2 * XF_FRAMES * 4",   # filter.h: 2 x XF_FRAMES floats
                 "DYN_TABLE_OFFSET": "4 * 4",
                 "GEN_PSET_OFFSET": "GEN_PSET_BYTES",
                 "AUTO_PTR_OFFSET": "4"}            # auto.h: the automation pool's address (AUT 1a)   # gen.h: the pitch settings, 80 x 10 B (gen.c)        # dyn.h: the heap blocks' table, one word per slot (DYN_SLOTS)
# a file that only uses an offset another file owns (the struct is checked there): (file, macro)
KNOWN_USES = {("env2_dsp", "LFO_OFFSET"), ("genpitchplay", "ARP_OFFSET"), ("genlive", "SEQMOD_OFFSET"),
              ("autoplay", "SEQMOD_OFFSET")}   # genlive: the state seqmod.c owns, for drum_is; genpitchplay: the probe words (arp.c / seqmod.h own struct arp_state)
# debug-only blocks that exclude each other (prof.c #errors on both)
EXCLUSIVE = {frozenset({"SD_OFFSET", "PROF_OFFSET"}), frozenset({"SD_OFFSET", "REP_MORE_OFFSET"})}   # SLICE_DIAG: a debug build from before the longer ratchet list
VARIANTS = {"filter": ["-DSLICE_DIAG=1"], "prof": ["-DCPU_PROF=1"]}


# ---- build.sh's CFLAGS ----
build = open(os.path.join(ROOT, "build.sh"), encoding="utf-8").read()
m = re.search(r'^CFLAGS="([^"]*)"', build, re.M)
CFLAGS = m.group(1).replace("$B2_ID", "0x0").replace("${B2LOAD_WRITE:-1}", "1").split()
check("build.sh's CFLAGS found", "-mcpu=cortex-m7" in CFLAGS and "-Os" in CFLAGS, str(CFLAGS))
GCC, OBJDUMP = "arm-none-eabi-gcc", "arm-none-eabi-objdump"

tmp = tempfile.mkdtemp(prefix="test_layout_")
cfiles = sorted(f[:-2] for f in os.listdir(SRC) if f.endswith(".c"))
jobs = [(b, b, []) for b in cfiles] + [(b + "_dbg", b, fl) for b, fl in VARIANTS.items() if b in cfiles]


def compile_one(job):
    obj, base, extra = job
    out = os.path.join(tmp, obj + ".o")
    r = subprocess.run([GCC, *CFLAGS, *extra, "-g", "-c", "-o", out, os.path.join(SRC, base + ".c")],
                       capture_output=True, text=True)
    if r.returncode:
        return obj, None, r.stderr.strip().splitlines()[:3]
    d = subprocess.run([OBJDUMP, "--dwarf=info", out], capture_output=True, text=True)
    return obj, d.stdout, None


def macros_of(base, extra=()):
    r = subprocess.run([GCC, *CFLAGS, *extra, "-E", "-dM", os.path.join(SRC, base + ".c")], capture_output=True, text=True)
    defs = {}
    for line in r.stdout.splitlines():
        mm = re.match(r"#define (\w+) (.*)$", line)
        if mm:
            defs[mm.group(1)] = mm.group(2)
    return defs


def evaluate(expr, defs, depth=0):
    """an integer expression over object-like macros, or None"""
    if depth > 20:
        return None
    e = re.sub(r"\b(0x[0-9a-fA-F]+|\d+)[uUlL]+\b", r"\1", expr)
    e = re.sub(r"\(\s*(?:u?int\d+_t|unsigned|int)\s*\)", "", e)
    names = set(re.findall(r"\b[A-Za-z_]\w*\b", e))
    for n in names:
        if n not in defs:
            return None
        v = evaluate(defs[n], defs, depth + 1)
        if v is None:
            return None
        e = re.sub(r"\b%s\b" % n, str(v), e)
    try:
        return int(eval(e.replace("/", "//"), {"__builtins__": {}}))
    except Exception:
        return None


# ---- DWARF ----
DIE = re.compile(r"^\s*<(\d+)><([0-9a-f]+)>: Abbrev Number: (\d+)(?: \((\w+)\))?")
ATTR = re.compile(r"^\s*<[0-9a-f]+>\s+(DW_AT_\w+)\s*:\s*(.*)$")


def parse_dwarf(text):
    dies, stack = {}, []
    cur = None
    for line in text.splitlines():
        mm = DIE.match(line)
        if mm:
            level, off, abbrev, tag = int(mm.group(1)), int(mm.group(2), 16), int(mm.group(3)), mm.group(4)
            del stack[level:]
            if abbrev == 0:
                cur = None
                continue
            cur = {"tag": tag, "off": off, "kids": [], "at": {}}
            dies[off] = cur
            if stack:
                stack[-1]["kids"].append(cur)
            stack.append(cur)
            continue
        ma = ATTR.match(line)
        if ma and cur is not None:
            name, val = ma.group(1), ma.group(2).strip()
            if name == "DW_AT_name":
                val = val.split("): ", 1)[1] if val.startswith("(indirect") else val
            cur["at"][name] = val
    return dies


def num(v):
    mm = re.search(r"(?:DW_OP_plus_uconst: )?(0x[0-9a-f]+|\d+)\)?$", v) if v else None
    return int(mm.group(1), 0) if mm else None


class Types:
    def __init__(self, dies):
        self.d = dies

    def ref(self, die):
        v = die["at"].get("DW_AT_type")
        return self.d.get(int(v.strip("<>"), 16)) if v else None

    def strip(self, t):
        """follow typedef / const / volatile; the typedef names on the way"""
        names = []
        while t is not None and t["tag"] in ("DW_TAG_typedef", "DW_TAG_const_type", "DW_TAG_volatile_type"):
            if t["tag"] == "DW_TAG_typedef":
                names.append(t["at"].get("DW_AT_name"))
            t = self.ref(t)
        return t, names

    def dims(self, arr):
        out = []
        for k in arr["kids"]:
            if k["tag"] == "DW_TAG_subrange_type":
                c = num(k["at"].get("DW_AT_count"))
                ub = num(k["at"].get("DW_AT_upper_bound"))
                out.append(c if c is not None else (ub + 1 if ub is not None else 0))
        return out

    def size(self, t):
        if t is None:
            return 0
        s = num(t["at"].get("DW_AT_byte_size"))
        if t["tag"] in ("DW_TAG_typedef", "DW_TAG_const_type", "DW_TAG_volatile_type"):
            return self.size(self.ref(t))
        if t["tag"] == "DW_TAG_pointer_type":
            return 4
        if t["tag"] == "DW_TAG_array_type":
            n = 1
            for x in self.dims(t):
                n *= x
            return n * self.size(self.ref(t))
        return s or 0

    def align(self, t):
        if t is None:
            return 1
        a = num(t["at"].get("DW_AT_alignment"))
        if a:
            return a
        tag = t["tag"]
        if tag in ("DW_TAG_typedef", "DW_TAG_const_type", "DW_TAG_volatile_type", "DW_TAG_array_type"):
            return self.align(self.ref(t))
        if tag == "DW_TAG_pointer_type":
            return 4
        if tag in ("DW_TAG_structure_type", "DW_TAG_union_type"):
            return max([self.align(self.ref(k)) for k in t["kids"] if k["tag"] == "DW_TAG_member"] or [1])
        return min(self.size(t) or 1, 8)

    def elem(self, t):
        """(innermost element type, stride of the first index, typedef names met, is an array, dims)"""
        st, names = self.strip(t)
        dims = []
        while st is not None and st["tag"] == "DW_TAG_array_type":
            dims += self.dims(st)
            st, n2 = self.strip(self.ref(st))
            names += n2
        if not dims:
            return st, self.size(t), names, False, dims
        return st, self.size(t) // max(dims[0], 1), names, True, dims


def stock_members(T, struct, base=0, path=""):
    """(path, offset, stride, why) for each stock-object member, through nested structs"""
    out = []
    for k in struct["kids"]:
        if k["tag"] != "DW_TAG_member":
            continue
        name = k["at"].get("DW_AT_name", "?")
        off = base + (num(k["at"].get("DW_AT_data_member_location")) or 0)
        t = T.ref(k)
        el, stride, names, is_arr, dims = T.elem(t)
        full = path + name
        why = None
        if "strip_btn" in names or "strip_menu" in names:
            why = "strip_btn" if "strip_btn" in names else "strip_menu"
        elif is_arr and el is not None and el["tag"] == "DW_TAG_base_type" and T.size(el) == 1 and T.size(t) >= 0x20:
            why = "byte array " + "".join(f"[{d:#x}]" for d in dims)
        if why:
            # a stride only for an array OF objects (two or more dims): one strip_btn / strip_menu / byte array is
            # itself a byte array, its "stride" 1 (SEQ 0k's single pat_btn and pat_box)
            out.append((full, off, stride if is_arr and len(dims) > 1 else None, why))
        if el is not None and el["tag"] in ("DW_TAG_structure_type", "DW_TAG_union_type"):
            inner = stock_members(T, el, off, full + ("[0]." if is_arr else "."))
            out += inner
            if is_arr and inner:
                out.append((full, off, stride, "array of structs holding stock objects"))
    return out


# ---- compile ----
with ThreadPoolExecutor(max(4, os.cpu_count() or 4)) as ex:
    results = list(ex.map(compile_one, jobs))
cus = {}
for obj, text, err in results:
    check(f"{obj}.c compiles with build.sh's CFLAGS + -g", err is None, " / ".join(err or []))
    if text is not None:
        cus[obj] = Types(parse_dwarf(text))
print(f"     ({len(cus)} objects compiled and read in {time.time() - T0:.1f} s)")


def struct_in(obj, name):
    T = cus.get(obj)
    if T:
        for die in T.d.values():
            if die["tag"] == "DW_TAG_structure_type" and die["at"].get("DW_AT_name") == name and die["kids"]:
                return T, die
    return None, None


def struct_anywhere(name, prefer=()):
    for obj in list(prefer) + sorted(cus):
        T, s = struct_in(obj, name)
        if s:
            return obj, T, s
    return None, None, None


# ---- 1. stock objects inside our structs ----
holders, seen = set(), set()
for obj in sorted(cus):
    T = cus[obj]
    for die in T.d.values():
        if die["tag"] != "DW_TAG_structure_type" or not die["kids"]:
            continue
        sname = die["at"].get("DW_AT_name", "<anon>")
        for full, off, stride, why in stock_members(T, die):
            key = (sname, full, off, stride)
            holders.add(sname)
            if key in seen:
                continue
            seen.add(key)
            check(f"struct {sname}.{full} ({why}, {obj}.c) at offset {off} is a multiple of 4", off % 4 == 0,
                  f"offset {off} = {off:#x}: stock's strd / ldm on it would fault (UNALIGNED)")
            if stride is not None:
                check(f"struct {sname}.{full} array stride {stride:#x} is a multiple of 4", stride % 4 == 0)
for cfile, sname, member, what in STOCK_MEMBERS:
    T, s = struct_in(cfile, sname)
    off = None
    if s:
        for k in s["kids"]:
            if k["tag"] == "DW_TAG_member" and k["at"].get("DW_AT_name") == member:
                off = num(k["at"].get("DW_AT_data_member_location")) or 0
    check(f"audited stock object {sname}.{member} ({what}, {cfile}.c) exists and is at a multiple of 4",
          off is not None and off % 4 == 0, f"offset {off}" if off is not None else "member not found: audit stale")
    holders.add(sname)

# ---- 2. SDRAM sub-blocks of master.c's block ----
mdefs = macros_of("master")
PRISM, TOTAL = evaluate("DYN_FIRST", mdefs), evaluate("DYN_END", mdefs)    # PRISM: the permanent block's first byte
check("master.c: dyn.h's DYN_FIRST and DYN_END evaluate", PRISM is not None and TOTAL is not None)
TOTAL = TOTAL or 0
PLACE = re.compile(r"\(\s*((?:volatile\s+|const\s+)*)struct\s+(\w+)\s*\*\s*\)\s*\(\s*\w+\s*\+\s*([A-Z_][A-Z0-9_]*_OFFSET)\s*\)")
USE = re.compile(r"\b(?:mem|m)\s*\+\s*([A-Z_][A-Z0-9_]*_OFFSET)\b")
regions = {}                                          # macro -> (offset, size, what, file)
for base in cfiles:
    text = open(os.path.join(SRC, base + ".c"), encoding="utf-8", errors="replace").read()
    text = text.replace("(arp_state_t *)(", "(struct arp_state *)(")          # seqmod.h's typedef of struct arp_state (genlive.c, GEN 1g)
    uses = set(USE.findall(text))
    if not uses:
        continue
    obj = base + "_dbg" if base in VARIANTS else base
    defs = macros_of(base, VARIANTS.get(base, ()))
    structs = {mm.group(3): mm.group(2) for mm in PLACE.finditer(text)}
    for mac in sorted(uses):
        off = evaluate(mac, defs)
        if off is None:
            check(f"{base}.c: {mac} evaluates", False)
            continue
        if mac in structs:
            T, s = struct_in(obj, structs[mac]) if obj in cus else struct_in(base, structs[mac])
            if s is None:
                check(f"{base}.c: struct {structs[mac]} ({mac}) found in the DWARF", False)
                continue
            size, align, what = T.size(s), T.align(s), f"struct {structs[mac]}"
        elif mac in PLAIN_REGIONS:
            size, align, what = evaluate(PLAIN_REGIONS[mac], defs), 4, "plain"
        elif (base, mac) in KNOWN_USES:
            continue
        else:
            check(f"{base}.c: {mac} is a struct cast or in PLAIN_REGIONS (its size known)", False)
            continue
        if mac in regions and regions[mac][:2] != (off, size):
            check(f"{mac} the same in {regions[mac][3]} and {base}.c", False, f"{regions[mac][:2]} vs {(off, size)}")
        regions[mac] = (off, size, what, base + ".c", align)

# blocks that are not cast through `mem + X_OFFSET`: the U Scale editor (keystrip2.c) and glide's table (inside the Mixer's)
_kd = macros_of("keystrip")
_o, _T, _s = struct_anywhere("ks_edit")
_off = evaluate("KS_EDIT_OFFSET", _kd)
if _s is not None and _off is not None:
    regions["KS_EDIT_OFFSET"] = (_off, _T.size(_s), "struct ks_edit", "keystrip2.c", _T.align(_s))
else:
    check("struct ks_edit / KS_EDIT_OFFSET found", False)
_gb = next((b for b in cfiles if "GLIDE_OFFSET(" in open(os.path.join(SRC, b + ".c"), encoding="utf-8", errors="replace").read()), None)
if _gb:
    _gd = macros_of(_gb)
    _o, _T, _s = struct_anywhere("glide_tab", [_gb])
    _off = evaluate("MIX_OFFSET + GLIDE_AT", _gd)
    if _s is not None and _off is not None:
        regions["GLIDE_TAB"] = (_off, _T.size(_s), "struct glide_tab", _gb + ".c", _T.align(_s))
    else:
        check("struct glide_tab / GLIDE_AT found", False)

for mac, (off, size, what, f, align) in sorted(regions.items(), key=lambda kv: kv[1][0]):
    need = max(8, align)
    check(f"SDRAM {mac} ({what}, {f}) at {off:#x} - PRISM {off - (PRISM or 0):#x} - is a multiple of {need}",
          off % need == 0, f"{off:#x} % {need} = {off % need}")
    check(f"SDRAM {mac} ({what}, {size:#x} bytes) inside the permanent block {PRISM or 0:#x} .. {TOTAL:#x}", off >= (PRISM or 0)
          and off + size <= TOTAL, f"{off:#x} .. {off + size:#x}")
items = sorted(regions.items(), key=lambda kv: kv[1][0])
overlaps = []
for i, (a, ra) in enumerate(items):
    for b, rb in items[i + 1:]:
        if frozenset({a, b}) in EXCLUSIVE:
            continue
        if ra[0] < rb[0] + rb[1] and rb[0] < ra[0] + ra[1]:
            overlaps.append(f"{a} {ra[0]:#x}+{ra[1]:#x} / {b} {rb[0]:#x}+{rb[1]:#x}")
check(f"SDRAM sub-blocks ({len(items)}) do not overlap", not overlaps, "; ".join(overlaps))

# ---- 2b. the permanent block's slot table (SDRAM-map.md): DYN_END pinned, every struct inside its slot, free space ----
# (slot start relative to DYN_FIRST, slot bytes, name, the regions that live in it). Change a row, DYN_END or the pin
# only together with SDRAM-map.md. SD_OFFSET / PROF_OFFSET are debug-only: they must fit their slot, they use no release bytes.
PINNED_DYN_PERM = 0x16910          # DYN_END - DYN_FIRST; stock's pool is one bump allocator (SDRAM-map.md section 1)
FREE_FLOOR = 2048                  # fail when less than this is left unused in the whole area
DEBUG_ONLY = {"SD_OFFSET", "PROF_OFFSET"}
SLOTS = [(0x0, 0x100, "dyn_state", ["DYN_STATE_OFFSET", "AUTO_PTR_OFFSET"]),
         (0x100, 0x1000, "lfo + drum + gen2", ["LFO_OFFSET", "DRUM_OFFSET", "GEN2_OFFSET"]),
         (0x1100, 0x4000, "S950 + hold + meter", ["S9_OFFSET", "HS_OFFSET", "PS_OFFSET", "METER_OFFSET", "SD_OFFSET", "PROF_OFFSET", "REP_MORE_OFFSET"]),
         (0x5100, 0x800, "repeat", ["REPEAT_OFFSET", "EUC_PG_OFFSET", "GEN_EVO_OFFSET"]),
         (0x5900, 0x100, "clipper", ["CLIP_OFFSET"]),
         (0x5a00, 0x1000, "filter crossfade", ["XF_OFFSET"]),
         (0x6a00, 0x10, "heap table", ["DYN_TABLE_OFFSET"]),
         (0x6a10, 0x1000, "seqmod", ["SEQMOD_OFFSET", "EUC_OFFSET"]),
         (0x7a10, 0x2c00, "pianostrip", ["STRIP_OFFSET", "GEN_PAGE_OFFSET", "MUT_UI_OFFSET"]),
         (0xa610, 0x400, "songstrip", ["SONGSTRIP_OFFSET"]),
         (0xaa10, 0x16d0, "seqpage", ["SEQPAGE_OFFSET"]),
         (0xc0e0, 0x3a0, "follow (ends 0x43b80)", ["FOLLOW_OFFSET"]),
         (0xc480, 0x590, "padmod + the Automate page + macro matrix", ["PADMOD_OFFSET", "AUTO_PG_OFFSET", "MACRO_MAT_OFFSET"]),
         (0xca10, 0x2000, "keystrip + gen", ["KEYS_OFFSET", "GEN_OFFSET", "GEN_PSET_OFFSET"]),
         (0xea10, 0x2000, "arp", ["ARP_OFFSET"]),
         (0x10a10, 0x400, "tune", ["TUNE_OFFSET"]),
         (0x10e10, 0xa00, "U Scale editor", ["KS_EDIT_OFFSET"]),
         (0x11810, 0xc00, "mixer + glide", ["MIX_OFFSET", "GLIDE_TAB"]),
         (0x12410, 0x100, "macros", ["MACRO_OFFSET"]),
         (0x12510, 0xc00, "scales", ["SCALES_OFFSET"]),
         (0x13110, 0x3800, "env2", ["ENV2_OFFSET"])]
_perm = (TOTAL - PRISM) if PRISM is not None else None
check(f"DYN_END - DYN_FIRST is the pinned {PINNED_DYN_PERM:#x} (stock's pool has no spare to give: move it only with SDRAM-map.md)",
      _perm == PINNED_DYN_PERM, f"{_perm:#x}" if _perm is not None else "does not evaluate")
_pos, _bad = 0, []
for st, sz, nm, _m in SLOTS:
    if st != _pos:
        _bad.append(f"{nm} starts at {st:#x}, expected {_pos:#x}")
    _pos = st + sz
check("slot table tiles DYN_FIRST .. DYN_END without a gap or overlap", not _bad and _pos == PINNED_DYN_PERM,
      "; ".join(_bad) + f" end {_pos:#x}")
_listed = {m for _, _, _, ms in SLOTS for m in ms}
check("every SDRAM region is in the slot table", set(regions) <= _listed, str(sorted(set(regions) - _listed)))
check("every slot-table region exists", _listed <= set(regions), str(sorted(_listed - set(regions))))
_tot_used = 0
print("     slot                                    size   used   free")
for st, sz, nm, ms in SLOTS:
    used = 0
    for m in ms:
        if m not in regions:
            continue
        o, s = regions[m][0] - (PRISM or 0), regions[m][1]
        check(f"slot '{nm}': {m} ({s:#x} B) lies inside {st:#x} + {sz:#x}", st <= o and o + s <= st + sz,
              f"{o:#x} .. {o + s:#x}")
        if m not in DEBUG_ONLY:
            used += s
    check(f"slot '{nm}': its blocks ({used:#x} B) fit {sz:#x}", used <= sz, f"{used:#x} > {sz:#x}")
    _tot_used += used
    print(f"     {nm:34s} {sz:6d} {used:6d} {sz - used:6d}")
_free = PINNED_DYN_PERM - _tot_used
print(f"     {'TOTAL':34s} {PINNED_DYN_PERM:6d} {_tot_used:6d} {_free:6d}   (release; SD / PROF debug blocks not counted)")
check(f"at least {FREE_FLOOR} B of the permanent area unused ({_free} left)", _free >= FREE_FLOOR)
mtext = open(os.path.join(SRC, "master.c"), encoding="utf-8", errors="replace").read()
starts = {r[0] for r in regions.values()}
table = regions.get("DYN_TABLE_OFFSET", (None, 0))
cm = re.search(r"static const uint32_t clear\[\] = \{([^}]*)\}", mtext)
check("master.c: master_alloc's clear[] list found", cm is not None)
for expr in [x.strip() for x in (cm.group(1).split(",") if cm else []) if x.strip()]:
    v = evaluate(expr.replace("0x56800u + ", "DYN_ORIGIN + "), mdefs)
    ok = v is not None and v % 4 == 0 and (v in starts or (table[0] is not None and table[0] <= v < table[0] + table[1]))
    check(f"master.c clears a block's first word at {expr}", ok,
          f"{v:#x} is not a sub-block's start" if v is not None else "does not evaluate")

# ---- 3. structs at fixed addresses ----
FIXED = re.compile(r"\(\s*(?:volatile\s+|const\s+)*struct\s+(\w+)\s*\*\s*\)\s*(0x[0-9a-fA-F]+)u?\b")
for f in sorted(os.listdir(SRC)):
    if not f.endswith((".c", ".h")):
        continue
    for ln, line in enumerate(open(os.path.join(SRC, f), encoding="utf-8", errors="replace"), 1):
        for mm in FIXED.finditer(line):
            name, addr = mm.group(1), int(mm.group(2), 16)
            obj, T, s = struct_anywhere(name, [f[:-2]] if f.endswith(".c") else [])
            if s is None:
                check(f"{f}:{ln}: struct {name} at {addr:#x} found in the DWARF", False)
                continue
            need = max(T.align(s), 8 if name in holders else 1)
            check(f"{f}:{ln}: struct {name} at {addr:#010x} is a multiple of {need}", addr % need == 0)

# ---- 4. constant-offset word casts in the source ----
ELEM = {"8": 1, "16": 2, "32": 4, "64": 8}
CAST = re.compile(r"\*\s*\(\s*(?:const\s+|volatile\s+)*(u?int(?:16|32|64)_t|float|double|struct rect|unsigned|int|"
                  r"[\w ]+?\s*\*)\s*(?:const\s+|volatile\s+)*\*\s*\)\s*\(\s*(?:\(\s*(?:const\s+)?u?int8_t\s*\*\s*\)\s*)?([A-Za-z_]\w*)\s*\+\s*([^()]+?)\s*\)")
TSIZE = {"uint16_t": 2, "int16_t": 2, "uint64_t": 8, "int64_t": 8, "double": 8}
bad, casts = [], 0
for f in sorted(os.listdir(SRC)):
    if not f.endswith((".c", ".h")):
        continue
    text = open(os.path.join(SRC, f), encoding="utf-8", errors="replace").read()
    defs = None
    for ln, line in enumerate(text.splitlines(), 1):
        for mm in CAST.finditer(line):
            t, base, expr = mm.group(1).strip(), mm.group(2), mm.group(3)
            if defs is None:
                defs = macros_of(f[:-2]) if f.endswith(".c") else {}
            off = evaluate(expr, defs)
            if off is None:
                continue
            casts += 1
            decl = None                                   # the base's element size: the nearest declaration above
            for dm in re.finditer(r"\b(?:u?int(8|16|32|64)_t|(char)|(float))\s+(?:const\s+)?\*?\s*(?:const\s+)?%s\s*[\[;=,)]"
                                  % re.escape(base), "\n".join(text.splitlines()[:ln])):
                decl = dm
            scale = 1 if decl is None else (ELEM[decl.group(1)] if decl.group(1) else 1 if decl.group(2) else 4)
            size = min(TSIZE.get(t, 4), 4)
            if (off * scale) % size:
                bad.append(f"{f}:{ln} {t} at {base} + {expr.strip()} = byte {off * scale:#x}")
check(f"no word / halfword cast at a constant offset ({casts} of them) that is not a multiple of its size", not bad, "; ".join(bad))

shutil.rmtree(tmp, ignore_errors=True)
print(f"     ({time.time() - T0:.1f} s)")
print(f"{fails} failure(s)")
sys.exit(fails)
