"""Sequencer mod, stage 0b: Ratio N:D per sequence (see src/seqmod.c). Apply together with `cave` and `comp` (whose
registration hook registers Ratio N / D)."""
import os
import struct

from thumb import ROOT, bl, bw, symbols

sym = symbols(os.path.join(ROOT, "out", "cave.elf"))

STEP_TICKS = 0x0805CAC0                    # stock: a sequence's step length in ticks (Step Len x 960, whole ticks)
PLAYER_CALLS = (0x0805D464, 0x0805D95E, 0x0805E02A, 0x0805E3BE, 0x0805E51A)
STORE_ADD, SETTING = 0x08093EF6, 0x08093E9C
P_RATIO_N, P_RATIO_D = 0x166, 0x16B

PATCHES = [(at, bl(at, STEP_TICKS), bl(at, sym["seqmod_step_ticks"])) for at in PLAYER_CALLS]

# Sequence settings rows: stock's two lists, in place (36 slots each; only 0x08098f96 and 0x0809983a read them).
# Normal: Duty Cycle, Quant Size, Step Mode, MIDI Out. MIDI: Duty Cycle, Quant Size, Step Mode, MIDI Channel.
# Ours go after Quant Size.
for at, tail in ((0x080EEF28, 0x6B), (0x080EEEE0, 0x7A)):
    PATCHES.append((at, struct.pack("<6H", 0x49, 0x46, 0x88, tail, 0, 0),
                    struct.pack("<6H", 0x49, 0x46, P_RATIO_N, P_RATIO_D, 0x88, tail)))

PATCHES += [
    # the sequence cell's last default, "0x7a = 0": ours follow it
    (0x08094426, bl(0x08094426, STORE_ADD), bl(0x08094426, sym["seqmod_defaults"])),
    # the engine's sequence object: the param messages it drops (cmp r2, #0x49; bne.w 0x0805e5c8) come to us first
    (0x0805ED64, bytes.fromhex("492a7ff42fac"), bw(0x0805ED64, sym["seqmod_msg_thunk"]) + bytes.fromhex("00bf")),
    # the app's set handler, sequence branch: the layer a param goes to (and the value, for Step Count)
    (0x0809FE48, bl(0x0809FE48, SETTING), bl(0x0809FE48, sym["seqmod_layer_thunk"])),
]
