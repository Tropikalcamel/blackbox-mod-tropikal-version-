#!/usr/bin/env python3
"""Regression (PITCH 0e, 2026-12-17): every stock `bl 0x0805F6B8` (pitch ratio, r0 = note - root) must be patched.

Bug: Granular and MIDI single-sample pads were untuned because 0x08065472 / 0x080657FE still called stock.
Scans the stock image for Thumb-2 BL to the ratio function and checks each site is a patch target in patches/seqmod.py.
"""
import os, re, struct, unittest

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)))
BASE, TARGET = 0x08040000, 0x0805F6B8

def bl_target(pc, h1, h2):
    if (h1 & 0xF800) != 0xF000 or (h2 & 0xD000) != 0xD000:
        return None
    s = (h1 >> 10) & 1
    j1, j2 = (h2 >> 13) & 1, (h2 >> 11) & 1
    i1, i2 = 1 ^ (j1 ^ s), 1 ^ (j2 ^ s)
    off = (s << 24) | (i1 << 23) | (i2 << 22) | ((h1 & 0x3FF) << 12) | ((h2 & 0x7FF) << 1)
    if s:
        off -= 1 << 25
    return pc + 4 + off

class RatioSites(unittest.TestCase):
    def test_all_patched(self):
        fw = open(os.path.join(ROOT, "firmware", "BLACKBOX-3.1.9.bin"), "rb").read()
        sites = []
        for o in range(0, len(fw) - 4, 2):
            h1, h2 = struct.unpack_from("<HH", fw, o)
            if bl_target(BASE + o, h1, h2) == TARGET:
                sites.append(BASE + o)
        self.assertEqual(sites, [0x0805864C, 0x0805892A, 0x08065472, 0x080657FE])
        src = open(os.path.join(ROOT, "patches", "seqmod.py")).read()
        patched = {int(a, 16) for a in re.findall(r"\(\s*(0x[0-9A-Fa-f]{8}),\s*bl\(\1,\s*0x0805F6B8\)", src)}
        missing = [hex(a) for a in sites if a not in patched]
        self.assertFalse(missing, f"stock ratio calls not patched: {missing}")

if __name__ == "__main__":
    unittest.main()
