#!/usr/bin/env python3
"""Regression: a setting registered in comp_register must be on some page table (or be in HIDDEN_BY_NAME).

Bug (2026-12-11, SCL2TUN3): Tuning (0x112) was registered (settings.tml "tuning") but no Tools page row listed it,
so it never showed. Every page is a zero-terminated table of u16 setting ids in the flash page area; ids registered
by comp_register (the global settings and the mod's per-sequence / per-pad ones) must appear in it, except those
that are meant not to show, listed here with the reason. Real firmware + our cave under Unicorn (emu.py).
"""
import os
import struct
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
sys.path.insert(0, ROOT)
os.chdir(ROOT)

from unicorn.arm_const import UC_ARM_REG_SP

from emu import STACK, Emu

IMAGE = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+fx2+munchi+master+fault+cave/BLACKBOX.bin"
PAGES = (0x080EED18, 0x080F0400)      # Tools (4 tabs) .. the pad parameter pages' tables

# settings.tml key -> why it has no page row. Derived from the registrations in src/ (2026-12-11).
HIDDEN_BY_NAME = {
    "userscale": "the Keys page's U Scale editor sets it (scales.c)",
    "out4pads": "on no page: mix.h; the Mixer's Out 4 pad mask",
    "ratiopat": "RFmt: only saved and loaded (seqmod.c:252)",
    "ratchetui": "REP: a readout on the Event editor, not a row (seqmod.c:259)",
    "drum": "Drum mode's flag: the mode list shows it (drum.h P_DRUM)",
    "drumlen": "the drum view sets it: the lengths of pads 1-4 (drumpage2.c)",
    "drumlenb": "... and of pads 5-8",
}
# Not on a page TABLE because the screen that shows them builds its rows itself (knob pages, the SEQS page, the Keys
# strip, the piano roll / ChopShop screens). One regex per owner, each checked against that owner's source file.
OTHER_SCREENS = [
    (r"arp.*", "the Keys arp strip (keystrip2.c, seqmod.c:262)"),
    (r"ts(widen|age|speed|input|drive|color|wobble|noise|tone|output|comp)", "TAPESCAM knob page (master.c:211-216)"),
    (r"prism.*|mfx(wow|flutter|sat|fail|noise|hicut|locut)", "Master FX knob pages (master.c:188-207)"),
    (r"chopshop|choproll|choptempo|sel(start|end|beats)", "ChopShop / clip selection screens (chopmode.c, stretch.c)"),
    (r"mmrow\d+|role|mastseq|mastpat|circle", "the Mode Matrix page (seqmod.c:253-258)"),
    (r"rationum|ratioden|launchmode|realign|pgm|bank|direction", "the sequence settings page (seqmod.c:245-251)"),
    (r"ins.*", "the Insert knob pages (insert.c:95-113)"),
    (r"clipamount|clipshape|clipper|compthresh|smashdepth|smashtime", "the Compressor knob page (comp.c:106-120)"),
    (r"sec(dur|bpm|glide)", "the Song section INFO page (0x080eec00, patches/seqmod.py)"),
]
fails = 0


def check(label, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + label + ("" if ok else f"  [{detail}]"))
    fails += not ok


e = Emu(IMAGE, "out/cave.elf")
for a, n in ((0x38800000, 0x1000), (0x58024000, 0x1000), (0x50003000, 0x1000)):
    e.uc.mem_map(a, n)
reg = {}                                # id -> xml name
sp = lambda: e.uc.reg_read(UC_ARM_REG_SP)
e.stub(0x0808C0D8, lambda: reg.__setitem__(e.arg(1), e.cstr(e.r32(sp() + 4))))     # list: xml is stacked arg 1
e.stub(0x0808C12C, lambda: reg.__setitem__(e.arg(1), e.cstr(e.r32(sp() + 8))))     # num: xml is stacked arg 2
e.w32(STACK, 0)
e.w32(STACK + 4, 1000)
e.w32(STACK + 8, 0x080CC3F4)
e.call("comp_register", 0x24001000, 0xB4, 4, 0x080CC3E8)

lo, hi = PAGES
blob = bytes(e.uc.mem_read(lo, hi - lo))
listed = {v for (v,) in struct.iter_unpack("<H", blob) if v}

check("comp_register registered something (harness works)", len(reg) > 40, len(reg))
check("Tuning 0x112 is registered as 'tuning'", reg.get(0x112) == "tuning", reg.get(0x112))
import re
other = lambda n: any(re.fullmatch(r, n) for r, _ in OTHER_SCREENS)
missing = {i: n for i, n in reg.items() if i not in listed and n not in HIDDEN_BY_NAME and not other(n)}
check("every registered setting is on a page or in HIDDEN_BY_NAME", not missing,
      ", ".join(f"{i:#x} {n}" for i, n in sorted(missing.items())))
check("Tuning is listed", 0x112 in listed)
# the guard bites: with Tuning taken off the pages it would be reported
missing2 = {i for i, n in reg.items() if i not in (listed - {0x112}) and n not in HIDDEN_BY_NAME and not other(n)}
check("without its row, Tuning would fail this test", 0x112 in missing2, missing2)

SEQ_IMAGE = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
with open(SEQ_IMAGE, "rb") as f:
    f.seek(0x080EEC00 - 0x08040000)
    sec_rows = struct.unpack("<6H", f.read(12))
check("Song section INFO table lists Play Count, Ratio D, Ratio N, Duration, BPM, BPM Glide",
      sec_rows == (0x00C3, 0x0166, 0x016B, 0x01F0, 0x01F3, 0x01F2), [hex(x) for x in sec_rows])
sys.exit(1 if fails else 0)
