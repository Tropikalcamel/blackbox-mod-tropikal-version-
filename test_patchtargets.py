"""Where every patch in the image goes: each patched branch or pointer into our code, checked against the symbols.

Why: SEQ 0m.4 on the unit, notes did not play. Bank 2 has a static seq_set of its own; patches/thumb.py's symbols()
kept whichever one nm listed last, and once bank 2 grew that was the static, so the note-seq vtable's add / update
pointed into bank 2. Every suite passed: they call functions by name, never through the patched image.

Static, no emulator. For both images check.sh patches (normal and seqmod), every site where the image differs from
stock 3.1.9 below the cave is decoded as a bl / b.w and as a 32-bit word; those that land in the cave or bank 2 are:
  1. exactly at a function's (or object's) first byte, and where a global has that name, the global (rule 0m.4);
  2. the same name as patch_targets.txt records for that site, and no site added or gone: a hook that moves or
     changes is a deliberate edit of that list (python3 test_patchtargets.py --update, then read the diff).
NOT checked: patches that write data or code other than a branch or a pointer (the stock bytes each patch verifies
cover what they replace), what the targets do (the other suites), stock code's own calls.
"""
import bisect
import os
import struct
import subprocess
import sys

os.chdir(os.path.dirname(os.path.abspath(__file__)))
BASE, CAVE, END = 0x08040000, 0x080F1E78, 0x08140000
STOCK = "firmware/BLACKBOX-3.1.9.bin"
IMAGES = {"normal": "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+fx2+munchi+master+fault+cave/BLACKBOX.bin",
          "seqmod": "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"}
LIST = "patch_targets.txt"
fails = 0


def check(label, cond, detail=""):
    global fails
    print(("PASS " if cond else "FAIL ") + label + (f"  [{detail}]" if not cond else ""))
    fails += not cond


rows = []
for line in subprocess.run(["arm-none-eabi-nm", "out/cave.elf"], capture_output=True, text=True, check=True).stdout.splitlines():
    f = line.split()
    if len(f) == 3 and f[1] in "tTdDrRbB":
        rows.append((int(f[0], 16), f[1], f[2]))
rows.sort()
starts = [r[0] for r in rows]
glob = {n: a for a, k, n in rows if k.isupper()}


def at(addr):
    """the symbols starting exactly at addr (Thumb bit dropped), or the one it falls inside, as (exact, name)"""
    addr &= ~1
    i = bisect.bisect_right(starts, addr) - 1
    if i < 0:
        return False, None
    here = [r for r in rows if r[0] == addr]
    if here:
        g = [r for r in here if r[1].isupper()]
        return True, (g or here)[0]
    a, k, n = rows[i]
    return False, (a, k, f"{n}+{addr - a:#x}")


def bl_target(d, a):
    o = a - BASE
    h1, h2 = struct.unpack_from("<HH", d, o)
    if (h1 & 0xF800) != 0xF000 or (h2 & 0xD000) not in (0xD000, 0x9000, 0xC000):
        return None
    s, j1, j2 = (h1 >> 10) & 1, (h2 >> 13) & 1, (h2 >> 11) & 1
    off = (s << 24) | ((1 - (j1 ^ s)) << 23) | ((1 - (j2 ^ s)) << 22) | ((h1 & 0x3FF) << 12) | ((h2 & 0x7FF) << 1)
    return a + 4 + (off - (1 << 25) if s else off)


stock = open(STOCK, "rb").read()
found = {}                                            # "image site" -> name
for label, path in IMAGES.items():
    d = open(path, "rb").read()
    done = set()
    for o in range(0, CAVE - BASE, 2):
        if d[o:o + 4] == stock[o:o + 4]:
            continue
        a = BASE + o
        for site, kind, target in [(s, "bl", bl_target(d, s)) for s in (a - 2, a)] + \
                                  [(s, "word", struct.unpack_from("<I", d, s - BASE)[0]) for s in {a & ~3, (a - 2) & ~3}]:
            if site in done or target is None or not (CAVE <= target < END):
                continue
            if kind == "word" and d[site - BASE:site - BASE + 4] == stock[site - BASE:site - BASE + 4]:
                continue
            if kind == "bl" and bl_target(stock, site) == target:
                continue
            done.add(site)
            exact, sym = at(target)
            name = sym[2] if sym else "?"
            ok = exact and sym is not None and (sym[2] not in glob or glob[sym[2]] == target & ~1)
            if not ok:
                why = ("not a symbol's first byte" if not exact else
                       f"a static, where the global {name} is at {glob.get(name, 0):#x}")
                check(f"{label} {kind} at {site:#x} -> {target:#x} ({name}): {why}", False)
            found[f"{label} {site:#010x} {kind}"] = name
check(f"every patched branch / pointer into our code is a symbol's start, the global where one has the name "
      f"({len(found)} sites in {len(IMAGES)} images)", fails == 0)

text = "".join(f"{k} {v}\n" for k, v in sorted(found.items()))
if "--update" in sys.argv:
    open(LIST, "w", newline="\n").write(
        "# test_patchtargets.py: every patched branch / pointer into our code, per image: site kind target.\n"
        "# Regenerate with --update only for a hook moved or changed on purpose, and read the diff.\n" + text)
    print(f"wrote {LIST}: {len(found)} sites")
    sys.exit(0)
want = {}
for line in open(LIST):
    if line.strip() and not line.startswith("#"):
        img, site, kind, name = line.split()
        want[f"{img} {site} {kind}"] = name
changed = [f"{k}: {want[k]} -> {found[k]}" for k in sorted(set(want) & set(found)) if want[k] != found[k]]
added = [f"{k} {found[k]}" for k in sorted(set(found) - set(want))]
gone = [f"{k} {want[k]}" for k in sorted(set(want) - set(found))]
check(f"every site calls what {LIST} records ({len(want)} sites)", not changed, "; ".join(changed[:10]))
check(f"no patched site added beyond {LIST}", not added, "; ".join(added[:10]))
check(f"no site in {LIST} gone from the image", not gone, "; ".join(gone[:10]))

print(f"\n{fails} failure(s)")
sys.exit(1 if fails else 0)
