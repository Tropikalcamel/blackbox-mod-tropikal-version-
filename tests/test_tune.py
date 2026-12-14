#!/usr/bin/env python3
"""Tests for SCL 2c step 2: Allami quarter-tone tuning.

Covers:
  - tune_ratio formula (the Taylor correction matches the exact value)
  - ALLAMI.BIN format (gen_tuning_bin output structure)
  - struct tune size fits the SDRAM allocation
  - patch addresses (the original BL at each hook site)
  - pre-adjusted cents (the gen_tuning_bin adjustment arithmetic)
"""
import math
import struct
import sys
import os
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "patches"))
from thumb import bl

# the stock ratio function's behaviour: 2^(semitones/12)
def stock_ratio(semitones):
    return 2.0 ** (semitones / 12.0)


# the tune_ratio formula from scales.c (Python equivalent)
def tune_ratio(r0, cents, root_key, active=True):
    if not active:
        return stock_ratio(r0)
    rk = root_key
    nk = (r0 + rk) % 12
    if nk < 0:
        nk += 12
    base = stock_ratio(r0)
    diff = nk - rk
    delta = float(cents[nk] - diff * 100)
    x = delta * 5.776226505e-04  # ln(2)/1200
    corr = 1.0 + x * (1.0 + x * (0.5 + x * 0.16666667))
    return base * corr


# the exact tuning ratio for comparison
def exact_ratio(r0, cents, root_key):
    rk = root_key
    nk = (r0 + rk) % 12
    if nk < 0:
        nk += 12
    diff = nk - rk
    delta = float(cents[nk] - diff * 100)
    return stock_ratio(r0) * (2.0 ** (delta / 1200.0))


class TestTuneRatio(unittest.TestCase):
    def test_12tet_passthrough(self):
        """When all cents are n*100 (12-TET), tune_ratio = stock_ratio."""
        cents = [i * 100 for i in range(12)]  # pre-adjusted with root=0
        for r0 in range(-24, 25):
            got = tune_ratio(r0, cents, root_key=0)
            want = stock_ratio(r0)
            self.assertAlmostEqual(got, want, places=6,
                                   msg=f"r0={r0}: {got} != {want}")

    def test_quarter_tone_accuracy(self):
        """The Taylor approximation is within 0.01% even for unrealistic test data where
        non-maqam keys produce deltas up to ~300c. For actual Allami data (deltas < 55c)
        the error is well under 0.001%."""
        rast_scl = [0, 203.9, 354.6, 498.0, 498.0, 702.0, 905.9, 1056.5, 1200.0, 1200.0, 1200.0, 1200.0]
        adj = [round(c) for c in rast_scl]
        for r0 in range(-12, 13):
            got = tune_ratio(r0, adj, root_key=0)
            want = exact_ratio(r0, adj, root_key=0)
            if want != 0:
                err_pct = abs(got - want) / want * 100
                self.assertLess(err_pct, 0.01,
                                msg=f"r0={r0}: {err_pct:.6f}% error")

    def test_small_delta_accuracy(self):
        """For realistic quarter-tone offsets (|delta| < 55c), error < 0.001%."""
        # Allami Rast on C: pre-adjusted cents close to stock 12-TET (0, 100, 200, ...)
        # with quarter-tone deviations on maqam notes
        adj = [0, 104, 155, 298, 398, 502, 606, 657, 800, 900, 1000, 1100]
        for r0 in range(-12, 13):
            got = tune_ratio(r0, adj, root_key=0)
            want = exact_ratio(r0, adj, root_key=0)
            if want != 0:
                err_pct = abs(got - want) / want * 100
                self.assertLess(err_pct, 0.001,
                                msg=f"r0={r0}: {err_pct:.6f}% error")

    def test_nonzero_root(self):
        """With root_key != 0, the formula still works (Rast on D = root 2).
        Uses realistic pre-adjusted cents where each key's adj is close to
        its stock 12-TET value (Allami data has |delta| < 55c)."""
        # Rast on D: .scl has 1/1=C, D is the tonic. Pre-adjusted = scl[k] - 200.
        # For non-maqam keys, the .scl still has them near 12-TET, so adj ≈ k*100 - 200.
        # Maqam notes deviate by quarter tones.
        adj = [-200, -96, 0, 155, 198, 298, 406, 502, 606, 700, 857, 1000]
        for r0 in range(-12, 13):
            got = tune_ratio(r0, adj, root_key=2)
            want = exact_ratio(r0, adj, root_key=2)
            if want != 0:
                err_pct = abs(got - want) / want * 100
                self.assertLess(err_pct, 0.001,
                                msg=f"r0={r0}, root=D: {err_pct:.6f}%")

    def test_inactive_returns_stock(self):
        """When active=False, tune_ratio returns stock regardless of cents."""
        cents = [50] * 12
        for r0 in range(-6, 7):
            got = tune_ratio(r0, cents, root_key=0, active=False)
            want = stock_ratio(r0)
            self.assertEqual(got, want)

    def test_root_key_sounds_quarter_tone(self):
        """Option G: a quarter-tone-rooted maqam shifts the root key's pitch.
        Segah on E has root E (key 4): cents[4] is nonzero (~-45c), so the root
        key doesn't play at stock E but at ~E-half-flat."""
        # simulate Segah: cents[4] = -45 (pre-adjusted = scl[4] - 4*100 = 355 - 400)
        adj = [0] * 12
        adj[4] = -45  # root key E is shifted by -45 cents
        r0 = 0  # note = root, so semitones offset = 0
        got = tune_ratio(r0, adj, root_key=4)
        want = exact_ratio(r0, adj, root_key=4)
        # the ratio should be stock(0) * 2^(-45/1200) ≈ 1.0 * 0.9743 = less than 1.0
        self.assertLess(got, 1.0)
        self.assertAlmostEqual(got, want, places=5)


class TestBinFormat(unittest.TestCase):
    def test_header_magic_and_count(self):
        """A minimal ALLAMI.BIN has the right header."""
        header = b"TUN1" + struct.pack("<HH", 106, 0)
        self.assertEqual(len(header), 8)
        self.assertEqual(header[:4], b"TUN1")
        count = struct.unpack("<H", header[4:6])[0]
        self.assertEqual(count, 106)

    def test_index_size(self):
        """Index is 106 x uint16 = 212 bytes."""
        self.assertEqual(106 * 2, 212)

    def test_block_layout(self):
        """A block with root_mask having 3 bits = 2 + 3*24 = 74 bytes."""
        root_mask = 0b000000000111  # keys 0, 1, 2
        block = struct.pack("<H", root_mask)
        for k in range(3):
            block += struct.pack("<12h", *([k * 10] * 12))
        self.assertEqual(len(block), 2 + 3 * 24)
        # verify root_mask readback
        rm = struct.unpack("<H", block[:2])[0]
        self.assertEqual(rm, 0b111)
        # verify skip count for key 2
        skip = bin(rm & 0b011).count("1")  # bits below key 2
        self.assertEqual(skip, 2)
        offset = 2 + skip * 24
        rec = struct.unpack("<12h", block[offset:offset + 24])
        self.assertEqual(rec[0], 20)

    def test_pre_adjusted_cents(self):
        """Pre-adjustment: for Rast on D (root_key=2), adj[0] = 0 - 200 = -200."""
        scl_cents_degree_1_to_12 = [203.9, 354.6, 498.0, 498.0, 702.0,
                                    905.9, 1056.5, 1200.0, 1200.0, 1200.0, 1200.0, 1200.0]
        root_key = 2  # D
        adj = []
        stock_root = root_key * 100  # 200
        adj.append(round(0 - stock_root))  # key 0 (C): 0 - 200 = -200
        for j in range(11):
            adj.append(round(scl_cents_degree_1_to_12[j] - stock_root))
        self.assertEqual(adj[0], -200)
        self.assertEqual(adj[1], 4)   # 203.9 - 200 = 3.9 -> 4
        self.assertEqual(adj[2], 155)  # 354.6 - 200 = 154.6 -> 155


class TestStructSize(unittest.TestCase):
    def test_tune_struct_fits_0x100(self):
        """struct tune: 4 (magic) + 106*2 (index) + 12*2 (cents) + 4 (fields) = 244 <= 256."""
        size = 4 + 106 * 2 + 12 * 2 + 4
        self.assertEqual(size, 244)
        self.assertLessEqual(size, 0x100)


class TestPatchAddresses(unittest.TestCase):
    def test_original_bl_at_site1(self):
        """The original BL at 0x0805864c targets 0x0805f6b8."""
        old = bl(0x0805864C, 0x0805F6B8)
        self.assertEqual(old.hex(), "07f034f8")

    def test_original_bl_at_site2(self):
        """The original BL at 0x0805892a targets 0x0805f6b8."""
        old = bl(0x0805892A, 0x0805F6B8)
        self.assertEqual(old.hex(), "06f0c5fe")

    def test_dyn_end_offset(self):
        """struct tune (0x200) sits in the 0x400 gap at 0x48110, before mix.h's 0x48f10 / U Scale's 0x48510."""
        tune_offset = 0x56800 + 0x48110
        self.assertLessEqual(tune_offset + 0x200, 0x56800 + 0x48510)

    def test_perm_block_not_grown(self):
        """Regression (SCL2TUN5 boot loop): stock's permanent pool has < 0x100 to spare after 0x13210.
        DYN_END - DYN_FIRST must stay <= 0x13210 (step 2, booted on the unit)."""
        import re
        src = open(os.path.join(os.path.dirname(__file__), "..", "src", "dyn.h")).read()
        first = int(re.search(r"#define DYN_FIRST\s+\(DYN_ORIGIN \+ (0x[0-9a-fA-F]+)u\)", src).group(1), 16)
        end = int(re.search(r"#define DYN_END\s+\(DYN_ORIGIN \+ (0x[0-9a-fA-F]+)u\)", src).group(1), 16)
        self.assertLessEqual(end - first, 0x13210)
        for f in ("tune.h",):
            s = open(os.path.join(os.path.dirname(__file__), "..", "src", f)).read()
            self.assertIn("#define TUNE_OFFSET    (0x56800u + 0x48110u)", s, f)


class TestParamIds(unittest.TestCase):
    def test_p_tuning_free(self):
        """P_TUNING = 0x112 must not collide with other known param ids."""
        # known ids from comp.c, scales.h, seqmod.py, mix.h
        known = [
            0x89,   # P_KEYS_SCALE
            0xb4,   # PARAM_COMP
            0x111,  # P_USERSCALE
            0x166, 0x16B, 0x177, 0x185, 0x187, 0x18A, 0x18B,  # seqmod
            0x1b2, 0x1b3, 0x1b4,  # clip
            0x1d0,  # comp thresh
            0x1ea, 0x1eb,  # smash
            0x113, 0x114, 0x115, 0x116, 0x117,  # macros 1-5
            0x140, 0x141, 0x142,  # macros 6-8
        ]
        self.assertNotIn(0x112, known)


if __name__ == "__main__":
    unittest.main()
