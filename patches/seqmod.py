"""Sequencer mod, stage 0b: Ratio N:D per sequence (see src/seqmod.c). Apply together with `cave`."""
import os

from thumb import ROOT, bl, symbols

sym = symbols(os.path.join(ROOT, "out", "cave.elf"))

STEP_TICKS = 0x0805CAC0                    # stock: a sequence's step length in ticks (Step Len x 960, whole ticks)
PLAYER_CALLS = (0x0805D464, 0x0805D95E, 0x0805E02A, 0x0805E3BE, 0x0805E51A)

PATCHES = [(at, bl(at, STEP_TICKS), bl(at, sym["seqmod_step_ticks"])) for at in PLAYER_CALLS]
