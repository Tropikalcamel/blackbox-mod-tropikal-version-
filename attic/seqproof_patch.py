"""Stage 0c.2 proof (src/seqproof.c): a follower sequence node after Internal Seq 16. Only for SEQPROOF=1 builds,
applied after `seqmod`.
Superseded by the MIDI bank (seqmod.py patches the same builder site since 0c.2): kept for the record, it no longer
applies on top of `seqmod`."""
import os

from thumb import ROOT, bw, symbols

sym = symbols(os.path.join(ROOT, "out", "cave.elf"))

PATCHES = [
    # the graph builder, after the 16th Internal sequence node: ldr.w r5, [r3, #0x7cc] -> b.w seqproof_thunk
    (0x080529EC, bytes.fromhex("d3f8cc57"), bw(0x080529EC, sym["seqproof_thunk"])),
]
