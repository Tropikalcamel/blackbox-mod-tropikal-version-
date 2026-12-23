"""The GEN pitch engine (src/gen_pitch.c + gen_keys.c, bank 2, stage 1: silent) against the v52 emulator.

research/pitchA/run_pitch_arm.py builds gen_pitch / gen_keys / gen_engine with bank 2's flags (ARM GCC, -Os, no libc),
runs every golden vector under Unicorn with stepped Evolve (bars 0..bar in order, one evo state), and
golden_check_file.js compares every output field with the emulator's. Golden: research/pitchA/golden/pitch-v52*.json
(800 vectors + 96 long-bar vectors, from golden_gen_v52*.js). Also checks the stack stays under the measured 1,560 B
(+ 64 B slack), so a change that grows it shows up before stage 2 puts it on the audio path.
"""
import os
import re
import subprocess
import sys

D = os.path.join("research", "pitchA")
fails = 0
for gold, out in (("pitch-v52.json", "v52.txt"), ("pitch-v52-longbars.json", "v52lb.txt")):
    g = os.path.join(D, "golden", gold); o = os.path.join(D, "out", out)
    r = subprocess.run([sys.executable, os.path.join(D, "run_pitch_arm.py"), g, o, "s"], capture_output=True, text=True)
    m = re.search(r"deepest stack (\d+) B", r.stdout)
    ok = r.returncode == 0 and m and int(m.group(1)) <= 1560 + 64
    print(("PASS " if ok else "FAIL ") + f"{gold} run, stack {m.group(1) if m else '?'} B" + ("" if ok else "\n" + r.stdout + r.stderr))
    fails += 0 if ok else 1
    c = subprocess.run(["node", os.path.join(D, "golden_check_file.js"), g, o], capture_output=True, text=True)
    last = c.stdout.strip().splitlines()[-1] if c.stdout.strip() else c.stderr
    print(("PASS " if c.returncode == 0 else "FAIL ") + f"{gold}: {last}")
    fails += 0 if c.returncode == 0 else 1
print(f"{fails} failures")
sys.exit(1 if fails else 0)
