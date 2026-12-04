"""SEQ 0n.3 guard: the Keys number box stays over the piano's keys as the unit draws a frame.

The unit's GUI draws a frame in two passes, ctx {front, background}: a widget's tick ors its + 0x31 / + 0x32 marks
into them. The piano's keys fill in the background pass; a stock button draws there only with + 0x97 set (as stock's
menu makes its rows). 0l .. 0n.2's number box (GTE / OCT / SPD, Ratch / Chance, Length / Step) drew only in the front
pass, so on the unit the black keys covered it. preview.py --check draws GTE's box on the piano as the unit does (a
whole draw, then the background pass over it) and fails unless the box's edges keep the box's colour.
"""
import os
import subprocess
import sys

os.chdir(os.path.dirname(os.path.abspath(__file__)))
r = subprocess.run([sys.executable, "preview.py", "Blue LCD", "--page", "keys", "--check"], capture_output=True,
                   text=True)
line = [x for x in r.stdout.splitlines() if x.startswith("GTE box")]
ok = r.returncode == 0 and line
print(("PASS " if ok else "FAIL ") + "the GTE box on the piano survives the background pass: " + (line[0] if line else
      (r.stdout + r.stderr)[-2000:]))
print(f"\n{0 if ok else 1} failure(s)")
sys.exit(0 if ok else 1)
