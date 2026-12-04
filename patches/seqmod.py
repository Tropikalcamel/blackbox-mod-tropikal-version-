"""Sequencer mod, stage 0b: Ratio N:D per sequence (see src/seqmod.c). Apply together with `cave` and `comp` (whose
registration hook registers Ratio N / D)."""
import os
import struct

from thumb import ROOT, bl, bw, symbols, word

sym = symbols(os.path.join(ROOT, "out", "cave.elf"))

STEP_TICKS = 0x0805CAC0                    # stock: a sequence's step length in ticks (Step Len x 960, whole ticks)
PLAYER_CALLS = (0x0805D464, 0x0805D95E, 0x0805E02A, 0x0805E3BE, 0x0805E51A)
STORE_ADD, SETTING = 0x08093EF6, 0x08093E9C
P_RATIO_N, P_RATIO_D, P_LAUNCH, P_REALIGN, P_PGM, P_BANK, P_DIR = 0x166, 0x16B, 0x177, 0x185, 0x187, 0x18A, 0x18B

PATCHES = [(at, bl(at, STEP_TICKS), bl(at, sym["seqmod_step_ticks"])) for at in PLAYER_CALLS]

# Sequence settings rows: stock's two lists, in place (36 slots each; only 0x08098f96 and 0x0809983a read them).
# Normal: Duty Cycle, Quant Size, Step Mode, MIDI Out. MIDI: Duty Cycle, Quant Size, Step Mode, MIDI Channel.
# Ours go after Quant Size: Launch and Realign (0c.6: Ratio N / D moved to the pattern tabs).
for at, tail in ((0x080EEF28, 0x6B), (0x080EEEE0, 0x7A)):
    PATCHES.append((at, struct.pack("<9H", 0x49, 0x46, 0x88, tail, 0, 0, 0, 0, 0),
                    struct.pack("<9H", 0x49, 0x46, P_LAUNCH, P_REALIGN, 0x88, tail, 0, 0, 0)))
# The pattern tabs (A - D: tabs 1 - 4 of the sequence page, all one list, each reading its own pattern's store; read at
# 0x08098f4a and 0x0809980c): stock Step Len, Step Count. 0c.6: Step Len, Ratio N, Ratio D, Step Count, Direction,
# PGM, Bank (7 rows; a page holds 8).
PATCHES.append((0x080EEE98, struct.pack("<8H", 0x85, 0x86, 0, 0, 0, 0, 0, 0),
                struct.pack("<8H", 0x85, P_RATIO_N, P_RATIO_D, 0x86, P_DIR, P_PGM, P_BANK, 0)))
# PGM (0c.6): the MIDI dispatcher's jump table entry for message type 0x55 (unused: 0x0804d009, the skip) -> ours
PATCHES.append((0x0804D040, struct.pack("<I", 0x0804D009), struct.pack("<I", sym["seqmod_pgm_case"] | 1)))
# ... and a loaded project's ratio onto every pattern (seqmod_migrate), before stock uploads it: mov.w sl, #0
PATCHES.append((0x0809CC84, bytes.fromhex("4ff0000a"), bl(0x0809CC84, sym["seqmod_load_thunk"])))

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
    # 0c.7, the step's own call (bl FUN_0805cda0): the cursor shows the step whose notes play (Direction), and the
    # player's counter (seq + 0x20) stays its own
    (0x0805DDDC, bl(0x0805DDDC, 0x0805CDA0), bl(0x0805DDDC, sym["seqmod_play_thunk"])),
]

# Ratchets (src/ratchet.c in bank 2, called through seqmod.c only when bank 2 is live)
PATCHES += [
    # the note player's entry (FUN_0805d1d8): push.w {r4 - r11, lr} -> b.w seqmod_ratchet_tick_thunk (due hits first)
    (0x0805D1D8, bytes.fromhex("2de9f04f"), bw(0x0805D1D8, sym["seqmod_ratchet_tick_thunk"])),
    # just after a note-on, when its time is known: the note's other hits are booked
    (0x0805D40A, bl(0x0805D40A, 0x08069C44), bl(0x0805D40A, sym["seqmod_ratchet_on_thunk"])),
    # SEQ 0n, the arp: an arp-on sequence's note-on is skipped (the arp holds the note and plays it, src/arp.c)
    (0x0805D3CE, bl(0x0805D3CE, 0x0805CEF4), bl(0x0805D3CE, sym["seqmod_arp_noteon_thunk"])),
    # (SEQ 0n's live-key hooks on the router @0x0804F884 / 0x0804FA44 are gone in 0n.1: a Keys key never went that
    # way on the unit. The arp takes keys in chord.c's Keys note hooks now.)
    # the project loader adding an event: a note's "ratchet" attribute into the event's +0x14
    (0x08095CB6, bl(0x08095CB6, 0x08063B28), bl(0x08095CB6, sym["seqmod_ratchet_load_thunk"])),
]

# Ratchet readout in the Event editor (src/ratchetui.c): the panel's empty third readout shows the note's count
PATCHES += [
    # binding a note: after VEL (bl 0x080b1084 @0x080ab01a), RATCH too
    (0x080AB01A, bl(0x080AB01A, 0x080B1084), bl(0x080AB01A, sym["ratchet_show_thunk"])),
    # no note: the PLAY readout's clear (bl 0x080b04c8 @0x080ab044) clears RATCH as well
    (0x080AB044, bl(0x080AB044, 0x080B04C8), bl(0x080AB044, sym["ratchet_clear"])),
]
PATCHES += [
    # the panel's layout: the RATCHET readout in the middle of the bottom row, not its right half
    (0x080AAB6E, bl(0x080AAB6E, 0x080AFEB2), bl(0x080AAB6E, sym["ratchet_place"])),
]

# SEQ 0g, the SEQS page (src/seqpage.c): a third side menu (All / Double / Half / Random) on the bottom-right knob
PATCHES += [
    (0x080F0E90, word(0x080B55F5), word(sym["sp_tick"] | 1)),        # the page's tick (slot 0): build, keep in step
    (0x080F0EC0, word(0x080B4DED), word(sym["sp_msg"] | 1)),         # its message handler (slot 12): our buttons
    (0x080F0EC4, word(0x080B5285), word(sym["sp_note"] | 1)),        # its notifications (slot 13): the knob
]
# SEQ 0l, the Keys screen's strip (src/keystrip.c, its bank 2 half keystrip2.c): ARP | Latch | Clear | Chords and a box
PATCHES += [
    (0x080F0978, word(0x080AE54D), word(sym["ks_tick"] | 1)),        # the Keys view's tick (slot 0): build, grids
    (0x080F09A8, word(0x080ADAAD), word(sym["ks_msg"] | 1)),         # its message handler (slot 12): our buttons
    (0x080F09AC, word(0x080ADF4D), word(sym["ks_note"] | 1)),        # its notifications (slot 13): knobs, box open
    (0x080F0C48, word(0x080AEB45), word(sym["pk_tick"] | 1)),        # the piano (the first Keys page, vtable 0x080f0c48): tick
    (0x080F0C78, word(0x080AFAE1), word(sym["pk_msg"] | 1)),         # its messages
    (0x080F0C7C, word(0x080AFD8D), word(sym["pk_note"] | 1)),
    (0x080F090C, word(0x080AD709), word(sym["kc_draw"] | 1)),
    (0x080F0918, word(0x080AD689), word(sym["kc_press"] | 1)),    # the Keys grid's square: press (chord mode plays)     # the Keys grid's square: draw (chord mode)
    # the USER scale (keystrip.c scales_init): the scale table's builder in the startup table, the Scale setting's
    # count (movs r3, #0x17 -> #0x18) and its names
    (0x080CAB64, word(0x0806E9DD), word(sym["scales_init"] | 1)),
    # SEQS CLR's screen gate: the Keys screens may clear too (keystrip.c ks_clr_gate; Z set = clear)
    (0x08098456, bytes.fromhex("00f5004393f8a43c2c2b"), bl(0x08098456, sym["ks_clr_gate"]) + bytes.fromhex("00bf00bf00bf")),
    (0x0808CEB4, bytes([0x17, 0x23]), bytes([0x18, 0x23])),
    (0x0808D080, word(0x080EC894), word(sym["scale_names"])),        # its notifications
]
# ... and the Mode Matrix: SEQS on the SEQS page opens stock's settings list as the 16 sequences' roles
PATCHES += [
    (0x080A3292, bl(0x080A3292, 0x0809EAEC), bl(0x080A3292, sym["sp_seqs"])),          # the SEQS button
    (0x0808BB44, bl(0x0808BB44, 0x080A7230), bl(0x0808BB44, sym["sp_list_cell"])),     # the list given its cell
    (0x080A7314, bl(0x080A7314, 0x08098D40), bl(0x080A7314, sym["sp_rows"])),          # its rows
    (0x080F00B4, word(0x080A7469), word(sym["sp_list_msg"] | 1)),                     # its row edits, tab taps
    (0x080AB7B2, bl(0x080AB7B2, 0x0809BBF8), bl(0x080AB7B2, sym["sp_title"])),          # the title bar's text
    # SEQ 0j: the pads' template, Main / Follow tabs (tapped); the knobs stay stock's, the title names the last
    (0x080A7344, bl(0x080A7344, 0x080996B0), bl(0x080A7344, sym["sp_tabs"])),          # the tabs' labels
    (0x080F00B8, word(0x080A789D), word(sym["sp_list_note"] | 1)),                    # its notifications: shown, knob
]
