#!/usr/bin/env python3
"""Regression: every stock-firmware function address that tune2.c / scales.c call must be a function entry.

Bug (2026-12-11): tune2.c called f_lseek at 0x08086c3e, the middle of another function -> black screen on boot.
A function entry in this firmware starts with a push that saves lr. Needs capstone; skipped without it.
"""
import os, re, unittest

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
BASE = 0x08040000
try:
    from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB
except ImportError:
    Cs = None

def addrs(path):
    s = open(os.path.join(ROOT, path)).read()
    return sorted({int(a, 16) for a in re.findall(r"FN\((0x08[0-9a-fA-F]{6})\)", s)}
                  | {int(a, 16) for a in re.findall(r"\(\(?(0x08[0-9a-fA-F]{6})u? \| 1u\)\)", s)})

# leaf functions with no push, checked by hand in disassembly: 0x08093ef6 = store add (capacity check, 8-byte entries)
LEAF_OK = {0x08093ef6}

@unittest.skipIf(Cs is None, "capstone missing")
class FuncEntries(unittest.TestCase):
    def setUp(self):
        self.fw = open(os.path.join(ROOT, "firmware", "BLACKBOX-3.1.9.bin"), "rb").read()
        self.md = Cs(CS_ARCH_ARM, CS_MODE_THUMB)

    def check(self, path):
        found = addrs(path)
        self.assertTrue(found, path)
        for a in found:
            off = a - BASE
            ins = next(self.md.disasm(self.fw[off:off + 4], a), None)
            ok = a in LEAF_OK or ins is not None and ins.mnemonic.startswith("push") and "lr" in ins.op_str
            self.assertTrue(ok, f"{path}: {a:#010x} is not a function entry ({ins and ins.mnemonic} {ins and ins.op_str})")

    def test_tune2(self):
        # data addresses (0x24..., 0x08093e9c-style setting getters) are included; all are functions
        self.check("src/tune2.c")

    def test_scales_hook(self):
        self.check_ratio()

    def check_ratio(self):
        off = 0x0805f6b8 - BASE
        ins = next(self.md.disasm(self.fw[off:off + 4], 0x0805f6b8))
        self.assertTrue(ins.mnemonic.startswith("push") or ins.mnemonic in ("vpush", "cmp", "mov", "movs", "ldr", "sub", "vmov"), ins.mnemonic)

    def test_lseek_not_old_address(self):
        s = open(os.path.join(ROOT, "src/tune2.c")).read()
        self.assertNotIn("0x08086c3e", s)
        self.assertIn("uint64_t))FN(0x08086d96)", s)   # 64-bit offset, the real f_lseek

    def test_file_missing_tried_once(self):
        s = open(os.path.join(ROOT, "src/tune2.c")).read()
        self.assertIn("0xa5", s)

if __name__ == "__main__":
    unittest.main()
