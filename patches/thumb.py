"""Thumb-2 encoding helpers for patchsets."""
import os
import struct
import subprocess

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def bl(at, target):
    """BL from `at` to Thumb function `target` (bit 0 ignored)."""
    off = (target & ~1) - (at + 4)
    assert -(1 << 24) <= off < (1 << 24) and off % 2 == 0, f"BL out of range {at:#x}->{target:#x}"
    s = (off >> 24) & 1
    i1, i2 = (off >> 23) & 1, (off >> 22) & 1
    j1, j2 = (1 - i1) ^ s, (1 - i2) ^ s
    h1 = 0xF000 | (s << 10) | ((off >> 12) & 0x3FF)
    h2 = 0xD000 | (j1 << 13) | (j2 << 11) | ((off >> 1) & 0x7FF)
    return struct.pack("<HH", h1, h2)


def bw(at, target):
    """B.W (a tail call) from `at` to Thumb function `target`: BL's encoding with bit 14 of the second half clear."""
    h1, h2 = struct.unpack("<HH", bl(at, target))
    return struct.pack("<HH", h1, h2 & ~0x4000)


def word(v):
    return struct.pack("<I", v)


class _Symbols(dict):
    """name -> address. A global wins over statics of the same name; a name only statics share is refused.
    SEQ 0m.4 on the unit: notes did not play. bank 2 has its own static seq_set, nm listed it after the global one,
    and the plain dict kept the last: the note-seq vtable's add / update pointed into bank 2's static."""

    def __init__(self, glob, local):
        super().__init__(local)
        self._ambiguous = {n for n, a in local.items() if a is None}
        for n in self._ambiguous:
            del self[n]
        self.update(glob)
        self._ambiguous -= set(glob)

    def __getitem__(self, name):
        if name in self._ambiguous:
            raise KeyError(f"{name}: only statics of that name, in more than one file - which one is meant?")
        return super().__getitem__(name)


def symbols(elf):
    out = subprocess.run(["arm-none-eabi-nm", elf], capture_output=True, text=True, check=True).stdout
    glob, local = {}, {}
    for addr, kind, name in (l.split() for l in out.splitlines() if len(l.split()) == 3):
        if kind.isupper():
            glob[name] = int(addr, 16)
        else:
            local[name] = None if name in local else int(addr, 16)
    return _Symbols(glob, local)
