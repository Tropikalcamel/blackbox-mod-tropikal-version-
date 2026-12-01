"""The built images themselves, before they reach a card: what the SD installer accepts and whether they are fresh.

Lessons this holds:
- The installer says "unable to verify" (yet installs) for an image whose size is 31 mod 32: 0b (0xBF1BF), the long
  0c.3 build (0xBFC1F), 0c.8 and 0c.9 (0xBE5FF). patch.py pads such an image; this checks it did.
- The installer keeps the last 1 KB of bank 1: an image must end by 0x080FFC00 (0c.3: 20 bytes past it failed).
- The version name field holds 8 characters: "SEQ 0c.10" showed as "SEQ 0c.1".
- build.sh does not patch the images: suites run on a stale image unless patch.py ran after it. Each image must
  carry this build's cave byte for byte, and BBEXTRA.BIN must be this build's bank 2.
"""
import glob
import os
import re
import sys

BASE, STOCK_END, LIMIT = 0x08040000, 0x080F1E78, 0x080FFC00
fails = 0


def check(label, cond, detail=""):
    global fails
    print(("PASS " if cond else "FAIL ") + label + (f"  [{detail}]" if not cond else ""))
    fails += not cond


cave = open("out/cave.bin", "rb").read()
images = sorted(glob.glob("out/*+cave/BLACKBOX.bin"))
check("both images are built (plain and sequencer)", len(images) == 2 and any("seqmod" in i for i in images), images)

for path in images:
    name = "seq image" if "seqmod" in path else "plain image"
    data = open(path, "rb").read()
    size = len(data)
    check(f"{name}: size {size:#x} is not 31 mod 32 (the installer's verify fails on those)", size % 32 != 31, size % 32)
    check(f"{name}: ends at {BASE + size:#010x}, by {LIMIT:#010x} (the installer keeps the last 1 KB)",
          BASE + size <= LIMIT)
    off = STOCK_END - BASE
    check(f"{name}: carries this build's cave byte for byte (patch.py ran after build.sh)",
          data[off:off + len(cave)] == cave and size - off - len(cave) in (0, 4), size - off - len(cave))
    tail = data[off + len(cave):]
    check(f"{name}: anything after the cave is only the verify pad (erased flash)", tail in (b"", b"\xff" * 4), tail.hex())

src = open("src/cpu.c", encoding="utf-8").read()
m = re.search(r'^#else\s*\n#define SEQ_NAME "([^"]*)"', src, re.M) or re.findall(r'^#define SEQ_NAME "([^"]*)"', src, re.M)
name = m.group(1) if hasattr(m, "group") else m[-1]
check(f"version name {name!r} fits the 8-character field", len(name) <= 8, len(name))
seq = [i for i in images if "seqmod" in i]
if seq:
    check(f"the sequencer image carries {name!r} as a whole string", (name.encode() + b"\0") in open(seq[0], "rb").read())

b2, extra = "out/bank2.bin", "out/BBEXTRA.BIN"
check("BBEXTRA.BIN is this build's bank 2 (what a release ships)",
      os.path.exists(extra) and open(extra, "rb").read() == open(b2, "rb").read())

print(f"\n{fails} failure(s)")
sys.exit(1 if fails else 0)
