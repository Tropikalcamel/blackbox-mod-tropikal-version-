#!/usr/bin/env python3
"""GOAT's drums: goat_presets.json (made from the emulator page v39) -> instruments/GOAT/<name>.ins and src/goat_def.inc
(Taarija, what a pad plays before a file was loaded). Run after a change of goat_presets.json.
Roi, 2026-12-30: no filter on all 22 (flt 0). The gate's numbers stay in the files for flt 1:
the 18 drums made with the emulator's diode filter, which GOAT does not have, have Gate decay 3 s: of 42 gate settings (0.35 .. 3 s by
Colour) the longest is nearest to the page's sound for 17 of them (2026-12-30, spectrum over time)."""
import json
import os
import re
import struct

HERE = os.path.dirname(os.path.abspath(__file__))
H = open(os.path.join(HERE, "src/goat.h")).read()


def fields(name):
    return [s.strip() for s in re.search(r"struct %s \{\s*float ([^;]*);" % name, H).group(1).split(",")]


DK, SK = fields("goat_drum"), fields("goat_stroke")


def num(v):
    f = struct.unpack("<f", struct.pack("<f", v))[0]
    for d in range(1, 10):                                   # the shortest text that is the same number again
        t = "%.*g" % (d, f)
        if struct.pack("<f", float(t)) == struct.pack("<f", f):
            break
    t = "%.9f" % float(t)
    return t.rstrip("0").rstrip(".") or "0"


def lines(p):
    out = ["BBINS 1", "type 76", "set polymode 0", "set lxrvoice 7"]
    out += ["goat %s %s" % (k, num(p["d"][k])) for k in DK]
    out += ["goat %s %s" % (k, " ".join(num(s[k]) for s in p["s"])) for k in SK]
    out += ["goat pulse%d %s" % (k + 1, n) for k, n in enumerate(p.get("pulse", [])) if n]
    return "\r\n".join(out) + "\r\n"


if __name__ == "__main__":
    P = json.load(open(os.path.join(HERE, "goat_presets.json")))
    to = os.path.join(HERE, "instruments/GOAT")
    os.makedirs(to, exist_ok=True)
    for name, p in P.items():
        open(os.path.join(to, name + ".ins"), "w", newline="").write(lines(p))
    t = P["Taarija"]
    v = [t["d"][k] for k in DK] + [s[k] for s in t["s"] for k in SK]
    c = [num(x) for x in v]
    c = [x + ("f" if "." in x else ".0f") for x in c]
    with open(os.path.join(HERE, "src/goat_def.inc"), "w", newline="\n") as f:
        f.write("/* made by gen_goat_ins.py from goat_presets.json: Taarija in struct goat_patch's order */\n")
        for i in range(0, len(c), 12):
            f.write(", ".join(c[i:i + 12]) + ",\n")
    print(len(P), "files")
