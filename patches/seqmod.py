"""Sequencer mod, stage 0b: Ratio N:D per sequence (see src/seqmod.c). Apply together with `cave` and `comp` (whose
registration hook registers Ratio N / D)."""
import os
import struct

from thumb import ROOT, bl, bw, symbols

sym = symbols(os.path.join(ROOT, "out", "cave.elf"))

STEP_TICKS = 0x0805CAC0                    # stock: a sequence's step length in ticks (Step Len x 960, whole ticks)
PLAYER_CALLS = (0x0805D464, 0x0805D95E, 0x0805E02A, 0x0805E3BE, 0x0805E51A)
STORE_ADD, SETTING = 0x08093EF6, 0x08093E9C
P_RATIO_N, P_RATIO_D, P_LAUNCH, P_REALIGN = 0x166, 0x16B, 0x177, 0x185

PATCHES = [(at, bl(at, STEP_TICKS), bl(at, sym["seqmod_step_ticks"])) for at in PLAYER_CALLS]

# Sequence settings rows: stock's two lists, in place (36 slots each; only 0x08098f96 and 0x0809983a read them).
# Normal: Duty Cycle, Quant Size, Step Mode, MIDI Out. MIDI: Duty Cycle, Quant Size, Step Mode, MIDI Channel.
# Ours go after Quant Size.
for at, tail in ((0x080EEF28, 0x6B), (0x080EEEE0, 0x7A)):
    PATCHES.append((at, struct.pack("<9H", 0x49, 0x46, 0x88, tail, 0, 0, 0, 0, 0),
                    struct.pack("<9H", 0x49, 0x46, P_LAUNCH, P_REALIGN, P_RATIO_N, P_RATIO_D, 0x88, tail, 0)))

PATCHES += [
    # the sequence cell's last default, "0x7a = 0": ours follow it
    (0x08094426, bl(0x08094426, STORE_ADD), bl(0x08094426, sym["seqmod_defaults"])),
    # the engine's sequence object: the param messages it drops (cmp r2, #0x49; bne.w 0x0805e5c8) come to us first
    (0x0805ED64, bytes.fromhex("492a7ff42fac"), bw(0x0805ED64, sym["seqmod_msg_thunk"]) + bytes.fromhex("00bf")),
    # the app's set handler, sequence branch: the layer a param goes to (and the value, for Step Count)
    (0x0809FE48, bl(0x0809FE48, SETTING), bl(0x0809FE48, sym["seqmod_layer_thunk"])),
    # stage 0c, the player (FUN_0805d8c4): a due step goes on the exact ratio grid instead of the multiples of the
    # rounded step (ldrd sl, r1, [sp, #0x50] -> b.w seqmod_grid_thunk, which comes back at 0x0805dd00)
    (0x0805DC9C, bytes.fromhex("dde914a1"), bw(0x0805DC9C, sym["seqmod_grid_thunk"])),
    # stage 0c, the lane's own cycle: after its last step stock pushes the next start up to a multiple of Quant Size
    # (ldr.w r7, [fp, #0xcb0] .. 0x0805de4a), so a lane shorter than Quant waits there with its cursor parked. Every
    # lane now loops on its own length (Step Count x its step): straight on to the store at 0x0805de4c, whose inputs
    # ([sp + 0x20], r4: the end of the last step) are already set.
    (0x0805DDFE, bytes.fromhex("dbf8b07c"), bw(0x0805DDFE, 0x0805DE4C)),
    # stage 0d, a pattern change while playing (FUN_0805e364): starts at the lane's own loop end, not at the next
    # multiple of Quant Size on the master clock (ldr.w r2, [r7, #0xcb0] -> b.w seqmod_pchange_thunk)
    (0x0805E494, bytes.fromhex("d7f8b02c"), bw(0x0805E494, sym["seqmod_pchange_thunk"])),
    # stage 0b, launch modes: a launch while playing (FUN_0805c6f0) starts at the time the lane's Launch row picks
    # (Bar = stock's next multiple of Quant Size; Step; Cycle) (ldr.w r2, [r4, #0xcb0] -> b.w seqmod_launch_thunk)
    (0x0805C74A, bytes.fromhex("d4f8b02c"), bw(0x0805C74A, sym["seqmod_launch_thunk"])),
    # stage 0b, every step just before it plays (ldr r3, [sp, #0xc]; mov r2, r4 -> b.w seqmod_enter_thunk): the exact
    # loop start at every wrap, Launch Continue (enter mid-pattern) and Realign (back to step 1 on an n-bar line)
    (0x0805DDD0, bytes.fromhex("039b2246"), bw(0x0805DDD0, sym["seqmod_enter_thunk"])),
]
