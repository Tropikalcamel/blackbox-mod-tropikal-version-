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

# Batch 7, Drum mode (src/drum.h): a 4th name in the mode list (param 0xb7, registered @0x0808d364), the set handler's
# read of the old mode, the piano roll header's read of the shown one
PATCHES += [
    (0x0808D358, bytes.fromhex("0322"), bytes.fromhex("0522")),                       # movs r2, #3 -> #5 (names: + DRUM, EUCLID)
    (0x0808D4B4, word(0x080EC634), word(sym["drum_mode_names"])),
    (0x0809FEBC, bl(0x0809FEBC, SETTING), bl(0x0809FEBC, sym["drum_mode_thunk"])),
    (0x0809986C, bl(0x0809986C, SETTING), bl(0x0809986C, sym["drum_mode_get"])),
    (0x080C0CA6, bl(0x080C0CA6, 0x080BD398), bl(0x080C0CA6, sym["mode_list_populate"])),   # the mode list: stock's fill, then laid out again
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
    (0x0808CEB4, bytes([0x17, 0x23]), bytes([0x21, 0x23])),        # stage 2a: 33 (was 24 with User)
    (0x0808D080, word(0x080EC894), word(sym["scale_names"])),        # its notifications
]

# Stage 2a (src/scales.h): the scale table grows to 33 slots in SDRAM, whose address is only known at run time, so
# stock's three searches of its 24-slot table are rewritten in place to call scales.c. Each keeps its own fallback:
# FUN_0806e8e0 (id 1) and FUN_0806e930 (any id) answer slot 0 when the id is missing (scale_entry); the Scale
# setting's notification skips its name update (scale_find, 0). Their literal words (0x0806e910, 0x0806e95c,
# 0x080adaa4, 0x080adaa8) are left as they were and are no longer read. The table's builder (0x0806e9e6) still builds
# stock's 24, which scales2.c copies.
NOP = bytes.fromhex("00bf")


def _site(at, old_hex, parts, size):
    new = b""
    for p in parts:
        new += bl(at + len(new), sym[p]) if isinstance(p, str) else p
    assert len(new) <= size and (size - len(new)) % 2 == 0, (hex(at), len(new))
    return (at, bytes.fromhex(old_hex), new + NOP * ((size - len(new)) // 2))


PATCHES += [
    # FUN_0806e8e0(out): out[0] = the entry of id 1, out[1] = 0x50000
    _site(0x0806E8E0, "dff82cc000236246c0f800c002e00133182b08d011781c320129f8d1c3ebc3030ceb830303604ff4a02343607047",
          [bytes.fromhex("10b5" "0446" "0120"), "scale_entry",                    # push {r4, lr}; mov r4, r0; movs r0, #1
           bytes.fromhex("2060" "4ff4a023" "6360" "10bd")], 0x2E),               # str r0, [r4]; mov.w r3, #0x50000; str r3, [r4, #4]; pop
    # FUN_0806e930(out, id): out[0] = the entry of id (chord.c calls it too)
    _site(0x0806E930, "00b5dff828e000237246c0f800e002e00133182b09d092f800c01c328c45f7d1c3ebc3030eeb8303036000bd",
          [bytes.fromhex("10b5" "0446" "0846"), "scale_entry",                    # push {r4, lr}; mov r4, r0; mov r0, r1
           bytes.fromhex("2060" "10bd")], 0x2C),                                  # str r0, [r4]; pop {r4, pc}
]
# the Scale setting's notification (FUN_080ad9c4's case 0x89): r5 = the value + 1; the entry's tag (+ 0x14) goes to
# the widget at r4 + 0x4074 (bl 0x080a3dec), then on at 0x080ada46 either way
_ada = bytes.fromhex("2846")                                                      # mov r0, r5
_ada += bl(0x080ADA20, sym["scale_find"])
_ada += bytes.fromhex("78b1")                                                     # cbz r0, 0x080ada46
_ada += bytes.fromhex("00f11401" "44f27400" "2044")                               # add.w r1, r0, #0x14; movw r0, #0x4074; add r0, r4
_ada += bl(0x080ADA30, 0x080A3DEC)
_ada += bytes.fromhex("07e0")                                                     # b 0x080ada46
assert len(_ada) == 0x18
PATCHES.append((0x080ADA1E, bytes.fromhex("214b00211a78aa4204d001311c331829f8d109e0c1ebc1011c4b03eb810144f274002044f6f7d3f9"),
                _ada + NOP * 8))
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

# SCL 2c step 2: Allami quarter-tone tuning (tune.h, scales.c tune_ratio, tune2.c).
# The two ratio call sites call FUN_0805f6b8(r0) where r0 = note - root (signed semitones).
# Redirect to tune_ratio, which calls stock when tuning is off and applies the Allami correction otherwise.
PATCHES += [
    # Glide (glide.c): the same two sites first set the new voice's slide, then go on into tune_ratio
    (0x0805864C, bl(0x0805864C, 0x0805F6B8), bl(0x0805864C, sym["glide_retune_thunk"])),
    (0x0805892A, bl(0x0805892A, 0x0805F6B8), bl(0x0805892A, sym["glide_start_thunk"])),
    # ... and the reader's 2^x every block (looping and one-shot paths): + the slide's offset
    (0x080570B2, bl(0x080570B2, 0x0805F728), bl(0x080570B2, sym["glide_rate_thunk"])),
    (0x0805743A, bl(0x0805743A, 0x0805F728), bl(0x0805743A, sym["glide_rate_thunk"])),
    # PITCH 0e: second engine (Granular, MIDI single-sample) ratio calls, r0 = note - voice+0xb7c (0 -> 60)
    (0x08065472, bl(0x08065472, 0x0805F6B8), bl(0x08065472, sym["tune_ratio"])),
    (0x080657FE, bl(0x080657FE, 0x0805F6B8), bl(0x080657FE, sym["tune_ratio"])),
    # SCL File Browser (Screen 8, *.scl): skip WAV audition and intercept Load
    (0x080B3E0A, bl(0x080B3E0A, 0x080A1560), bl(0x080B3E0A, sym["tune_fb_audition"])),
    (0x080B3E26, bl(0x080B3E26, 0x080A1560), bl(0x080B3E26, sym["tune_fb_audition"])),
    (0x080B33E8, bl(0x080B33E8, 0x080A0AC8), bl(0x080B33E8, sym["tune_fb_load"])),
    (0x080B340A, bl(0x080B340A, 0x080A0AC8), bl(0x080B340A, sym["tune_fb_load"])),
]

# Song screen bottom strip (Add | Copy/Paste | Delete | Grab), double-tap name Rename,
# and Section INFO rows (Play Count, Ratio D, Ratio N, Duration, BPM, BPM Glide).
PATCHES += [
    (0x080EEC02, bytes(10), struct.pack("<5H", 0x166, 0x16B, 0x1F0, 0x1F3, 0x1F2)),    # Section INFO row table
    (0x0809450C, bl(0x0809450C, 0x08093EF6), bl(0x0809450C, sym["song_sec_defaults"])),
    (0x080F1758, word(0x080C26FD), word(sym["song_tick"] | 1)),
    (0x080F1788, word(0x080C3541), word(sym["song_msg"] | 1)),
    (0x080F178C, word(0x080C3861), word(sym["song_note"] | 1)),
    (0x080F1728, word(0x080C21B1), word(sym["song_row_down"] | 1)),
    (0x0809C3F4, bl(0x0809C3F4, 0x0809B980), bl(0x0809C3F4, sym["song_sec_ticks"])),
    (0x0809BB72, bl(0x0809BB72, 0x0809B980), bl(0x0809BB72, sym["song_sec_ticks"])),
    (0x0809FDE8, bl(0x0809FDE8, 0x08093ECC), bl(0x0809FDE8, sym["song_sec_set"])),
    (0x0809FDFA, bl(0x0809FDFA, 0x0804C59C), bl(0x0809FDFA, sym["song_sec_send"])),
]

# GEN (src/gen.c): the project loader's call to the sequence cell loader FUN_08095bfc (r0 = <cell>, r1 = the cell's
# pattern store A .. D) comes through seqmod_gen_load_thunk, which runs it, then reads the cell's <gen> child. The other
# call (0x08096f92) loads song sections (+0x1180): no GEN there, left as stock.
PATCHES += [
    (0x08096DB4, bl(0x08096DB4, 0x08095BFC), bl(0x08096DB4, sym["seqmod_gen_load_thunk"])),
]

# Glide rows on the pad Conf tab, right after Poly Mode (0xa0): patches/filter.py's lists, two more slots each
# (zero in stock, ids in glide.h). Applied after `filter`, so `old` is filter.py's final.
P_GLIDE, P_GLIDETIME = 0x16C, 0x16E
_GL = (P_GLIDE, P_GLIDETIME)
_SAMPLE = (0xDB, 0xF1, 0x1B6, 0x1C7, 0x93, 0x95, 0x62, 0xA0, 0xC4, 0x6A, 0xD0, 0xF5)
_SAMPLE_GL = (0xDB, 0xF1, 0x1B6, 0x1C7, 0x93, 0x95, 0x62, 0xA0, *_GL, 0xC4, 0x6A, 0xD0, 0xF5)
_MULTI = (0xDB, 0xF1, 0x1B6, 0x1C7, 0x93, 0x95, 0x62, 0xA0, 0xF5, 0xC4, 0x6A)
_MULTI_GL = (0xDB, 0xF1, 0x1B6, 0x1C7, 0x93, 0x95, 0x62, 0xA0, *_GL, 0xF5, 0xC4, 0x6A)
PATCHES += [
    (0x080EFD38, struct.pack("<14H", *_SAMPLE, 0, 0), struct.pack("<14H", *_SAMPLE_GL)),      # Sample
    (0x080EF4C8, struct.pack("<14H", *_SAMPLE, 0, 0), struct.pack("<14H", *_SAMPLE_GL)),      # Sample, empty-pad copy
    (0x080EFBD0, struct.pack("<13H", *_MULTI, 0, 0), struct.pack("<13H", *_MULTI_GL)),        # Multisample
]
