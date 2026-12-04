"""Project "06 DISCOKIT" (the restart loop, SEQ 0m.1 .. 0m.4) through the firmware's own preset loader and writer.

Why: the heaviest real project the user has (20 pads, 1181 sequence events, 411 slices, two pads on Poly 6 / 8);
0m.3 restarted loading it (the SDRAM pool ran out, 0x0808a37c). Its preset.xml is in testdata/discokit (no samples).

Real firmware runs (test_savexml.py's rig, the seqmod image): the preset LOADER FUN_08096ad8 on DISCOKIT's preset.xml,
then the mod's writer (savexml) and stock's (FUN_08096754) each write the loaded project back.
Checked:
  - it loads (1), without reaching the out-of-memory spin, and the heap is all given back afterwards
  - every element the file has comes back the same number of times (seqevent, sequence, cell, slice, params, ...)
  - savexml writes exactly what stock's writer writes for it
  - the heap the parse takes at its deepest stays near what it took on 0m.5 (1,055,664 bytes; 25 % margin)
NOT checked: the samples (f_read of a .wav is not served, so the ~14 MB of audio and the voices' buffers are not
taken: the pool running out on the unit is not reproduced here - dynmem.c's own test covers handing memory back
before a load), playback, timing on the unit.
"""
import os
import re
import sys

os.chdir(os.path.dirname(os.path.abspath(__file__)))
IMAGE = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
PRESET = "testdata/discokit/preset.xml"
HEAP_0M5 = 1_055_664

src = open("test_savexml.py", encoding="utf-8").read()
src = src[:src.index("def calls_to(img, target):")]
src = re.sub(r'^IMAGE = ".*"$', f"IMAGE = {IMAGE!r}", src, count=1, flags=re.M)
rig = {"__name__": "rig", "__file__": "test_savexml.py"}
exec(compile(src, "test_savexml.py (rig)", "exec"), rig)
fails = 0


def check(label, cond, detail=""):
    global fails
    print(("PASS " if cond else "FAIL ") + label + (f"  [{detail}]" if not cond else ""))
    fails += not cond


xml = open(PRESET, "rb").read()
r = rig["Rig"](0x3000000)
e = r.e
top = e.r32(rig["TOP"]) & 0xFFFFFFFF
r.low = top
res = r.load(xml)
deep = top - r.low
check("DISCOKIT loads (the loader returns 1)", res == 1, res)
check("...without reaching the out-of-memory spin (0x0808a37c)", not r.crash)
check("...and gives every heap block back when done", e.r32(rig["TOP"]) & 0xFFFFFFFF == top, hex(e.r32(rig["TOP"]) & 0xFFFFFFFF))
check(f"...the parse's deepest heap use {deep:,} bytes stays within 25 % of 0m.5's {HEAP_0M5:,}",
      deep <= HEAP_0M5 * 1.25, deep)

res_m, mine, _, _ = r.save(e.sym["savexml"])
res_s, theirs, _, _ = r.save(rig["STOCK_WRITER"])
check("savexml writes it (1)", res_m == 1, res_m)
counts = lambda b: {t: b.count(b"<" + t + b" ") + b.count(b"<" + t + b">") + b.count(b"<" + t + b"/")
                    for t in set(re.findall(rb"<([a-z_]+)", xml))}
cin, cout = counts(xml), counts(mine)
lost = {t.decode(): (cin[t], cout[t]) for t in cin if cin[t] != cout[t]}
check(f"every element comes back as often as the file has it ({cin[b'seqevent']} seqevents, {cin[b'sequence']} "
      f"sequences, {cin[b'cell']} cells, {cin[b'slice']} slices)", not lost, lost)
check("savexml's file is byte for byte stock's writer's", mine == theirs, (len(mine), len(theirs)))

print(f"\n{fails} failure(s)")
sys.exit(1 if fails else 0)
