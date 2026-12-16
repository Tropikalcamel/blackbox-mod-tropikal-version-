"""Static check: no two parameter ids of ours are equal, across all headers (macro.h, tune.h, scales.h, mix.h, ...).
Written 2026-12-15 after the macros / SONG merge: macro.h's A/B snapshot ids ended in 0x112, which tune.h already
uses as P_TUNING (two registrations on one id: the later wins, one feature breaks). Each branch was clean alone.
Runs without the emulator."""
import glob
import re
import sys

ours = {}
for f in sorted(glob.glob("src/*.h")):
    s = open(f, errors="ignore").read()
    for m in re.finditer(r'#define\s+(P_[A-Z0-9_]+|PARAM_[A-Z0-9_]+)\s+(0x[0-9a-fA-F]+)\b', s):
        ours.setdefault(int(m.group(2), 16), []).append(f + ":" + m.group(1))
    m = re.search(r'#define\s+MACRO_AB_IDS\s+([^\n/]+)', s)
    if m:
        for i, v in enumerate(x.strip() for x in m.group(1).split(",")):
            ours.setdefault(int(v, 16), []).append("%s:MACRO_AB[%d]" % (f, i))
fails = 0
for i, names in sorted(ours.items()):
    if len(names) > 1:
        print("FAIL id 0x%x used twice: %s" % (i, names)); fails += 1
print("%d ids of ours, %d collisions" % (len(ours), fails))
sys.exit(1 if fails else 0)
