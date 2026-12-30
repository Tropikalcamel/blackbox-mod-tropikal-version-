#!/usr/bin/env python3
"""Regression: bank 1 (the cave) must not call into bank 2 except from known-guarded callers.

Bug (2026-12-11, SCL 2TUN.2): comp.c's registration hook called tune_register / tune_defaults, which were in bank 2
(tune2.c), at boot while bank 2 is not live -> black screen. Every bank 1 -> bank 2 reference must sit in a caller that
is guarded (b2_live() / b2_present(), or only reached once bank 2 is up). A new one fails here until it is reviewed
and added to ALLOW with the reason.

Needs a build (out/cave.elf) and arm-none-eabi-objdump / nm on PATH (shim/env.sh). Direct BL/B.W and 32-bit words
(literal pool entries, function-pointer tables) in the cave that point into bank 2 are both counted.
"""
import os, re, shutil, struct, subprocess, unittest

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
ELF = os.path.join(ROOT, "out", "cave.elf")
B2_LO, B2_HI = 0x08100000, 0x081E0000


# reason -> bank 1 callers. Each reason was checked by reading the caller (2026-12-11).
_G = {
 "b2_live() in the function itself": """chop_pages chop_set clip_stage comp_process cpu_tools filter_process fx2_core insert_process od_process
    pad_machine ratchet_knob rta_graph_draw rta_tap sel_accel sel_bind_beats sel_bind_bpm sel_bind_end sel_bind_start
    sel_forward sel_knob_text sel_tempo_tick sel_view_tick sel_wave sel_zoom seqmod_arp_keys seqmod_arp_live
    solo_mix_pressed solo_msg solo_mute_fill solo_note solo_set_mode solo_touch_down solo_touch_move
    stretch_read stretch_tick theme_compose repeat_tick
    pf_build pf_tap pf_tick pf_follow pf_refresh pf_pitch pf_menu_add pf_view_msg
    env2_note_on_a env2_voice_start env2_voice_release env2_voice_tick env2_block_tick env2_ui_tick env2_ui_msg
    padmod_key padmod_tick padmod_msg padmod_note mode_list_populate""",
 "b2_live() in the helper that makes the pointer or state it needs (live() / live_state() / block() / mix_live() / "
 "mix_block() / chop_bank() / stretch_bank()); no pointer, no call": """chop_forget chop_poll chop_request chop_retempo
    chop_roll_text kc_draw kc_press ks_chord_notes message tick mix_phones_l mix_phones_r mix_tap seqmod_launch_time
    seqmod_pattern_time seqmod_snap_time seqmod_step_enter seqmod_ratchet_note seqmod_ratchet_tick seqmod_arp_on solo_dots solo_tick
    sp_list_cell sp_list_msg sp_list_note sp_msg sp_note sp_rows sp_tabs sp_tick sp_title""",
 "the filter machine: pad_machine() is b2_live()-gated and its result gates every filt_read": """read_hq read_normal clip_read""",
 "Master FX: each of vhs / tapescam / prism returns first without b2_live() or without dyn_block memory": "master_fx",
 "Munchi: munchi.cpp:493 returns first for the bank-2 algorithms unless b2_live()": "munchi_process",
 "asm thunk: bl b2_live, cbz, then dyn_release": "dyn_request_thunk",
 "LFO move (lfo.c): lfo_tick returns first without b2_live() (reviewed 2026-12-17)": "lfo_tick",
 "glide: b2_live() in the stand-in itself, which tail-calls glide2_*; the else path clears the slide": "glide_pre glide_start",
 "lfo: b2_live() in the stand-in itself (lfo.c -> lfo2.c)": "lfo_tick",
 "the boot splash asks b2_present() before it draws the bank-2 image": "splash_draw",
 "b2_ok is the pairing check itself: it reads the bank 2 header (data, not a call)": "b2_ok",
 "b2_live() in the function itself, reviewed 2026-12-17 (duck's macro_feed call; the Song section/tuning stand-ins; tune_disk_step "
 "also needs B2_LOOKED and the card found; master_block() before b2_live() only reads memory)": """duck_block song_sec_ticks song_sec_set
    song_rows_fix song_title_fix tune_ratio tune_disk_step tune_open_browser tune_fb_load""",
 "b2_live() in the file's live() helper (macropage.c): no pointer, no call, stock path otherwise (reviewed 2026-12-17)":
    "mp_fx mp_tick mp_note mp_back",
 "b2_live() in the mem pointer (songstrip.c): mem = b2_live() ? master_block() : 0, bank 2 only called if mem (reviewed 2026-12-17)":
    "song_tick song_msg song_note song_key song_row_down",
 "b2_live() directly before env2_mod_sum_b2 call in insert_tick (insert.c) (reviewed 2026-12-21)":
    "insert_tick",
 "b2_live() directly before macro_save_xml_b2 (savexml.c) and macro_load_xml_b2 (macro.c) (reviewed 2026-12-22)":
    "savexml macro_xml_load_hook",
 "GEN page (pianostrip.c): b2_live() && gen_*_b2(...) in each stand-in": "ps_key ps_note",
 "batch 7: b2_live() directly before the call (pianoslice.c); pf_view_msg is listed above": "pianoslice_children",
 "pianostrip.c ps_tick: `mem && b2_live()` before ps_tick_b2 (the strip is built in bank 2; not live = stock page, no strip) (reviewed 2026-12-22)":
    "ps_tick",
 "GEN (seqmod.c): `if (b2_live()) gen_*(master_block(), ...)` in the stand-in itself; gen.c returns first on mem == 0 "
 "(reviewed 2026-12-18)": "seqmod_gen_load seqmod_gen_save seqmod_defaults",
 "MUT (seqmod.c): `m && b2_live() ? mut_pitch(m, pitch) : pitch` in the stand-in itself (reviewed 2026-12-22)":
    "seqmod_mut_pitch",
}
ALLOW = {c: why for why, names in _G.items() for c in names.split()}


def tool(n):
    return shutil.which(n)

def run(*a):
    return subprocess.run(a, capture_output=True, text=True, check=True).stdout

def symbols():
    """[(addr, name)] sorted, thumb bit stripped; split into bank 1 and bank 2 lists"""
    out = []
    for l in run("arm-none-eabi-nm", "-n", "--defined-only", ELF).splitlines():
        p = l.split()
        if len(p) == 3 and p[1] in "tTrRdD":
            out.append((int(p[0], 16) & ~1, p[2]))
    return out

def find(syms, a):
    best = None
    for s, n in syms:
        if s <= a:
            best = (s, n)
        else:
            break
    return best

def refs():
    """[(caller, callee, kind, at)] for every bank 1 reference into bank 2"""
    syms = symbols()
    b1 = [x for x in syms if x[0] < B2_LO]
    b2 = [x for x in syms if B2_LO <= x[0] < B2_HI]
    found = []
    # direct branches
    dis = run("arm-none-eabi-objdump", "-d", "-j", ".cave", ELF)
    for m in re.finditer(r"^\s*([0-9a-f]+):\s+(?:[0-9a-f]{4} ){1,2}\s*(bl|blx|b\.w|b)\s+([0-9a-f]+) <", dis, re.M):
        at, ins, tgt = int(m.group(1), 16), m.group(2), int(m.group(3), 16)
        if B2_LO <= tgt < B2_HI:
            found.append((find(b1, at)[1], find(b2, tgt)[1], ins, at))
    # 32-bit words: literal-pool loads (ldr rX, [pc, #n] @ addr) and read-only data symbols (pointer tables)
    sec = run("arm-none-eabi-objdump", "-h", ELF)
    size, vma = (int(x, 16) for x in re.search(r"\.cave\s+([0-9a-f]+)\s+([0-9a-f]+)", sec).groups())
    blob = open(os.path.join(ROOT, "out", "cave.bin"), "rb").read()
    hi = B2_LO + int(re.search(r"\.bank2\s+([0-9a-f]+)", sec).group(1), 16) + 0x10   # the real extent of bank 2's image
    def word(a):
        return struct.unpack_from("<I", blob, a - vma)[0]
    def hit(at, a):
        if vma <= a <= vma + len(blob) - 4:
            v = word(a)
            if B2_LO <= (v & ~1) < hi:
                found.append((find(b1, at)[1], find(b2, v & ~1)[1], "word", at))
    for m in re.finditer(r"^\s*([0-9a-f]+):\s+[0-9a-f ]+\s+ldr(?:\.w)?\s+\w+, \[pc, #-?\d+\]\s+@ \(?([0-9a-f]+)", dis, re.M):
        hit(int(m.group(1), 16), int(m.group(2), 16))
    for l in run("arm-none-eabi-nm", "-n", "-S", "--defined-only", ELF).splitlines():
        p = l.split()
        if len(p) == 4 and p[2] in "rRdD" and vma <= int(p[0], 16) < vma + len(blob):
            for a in range(int(p[0], 16), int(p[0], 16) + int(p[1], 16) - 3, 4):
                hit(a, a)
    return found

@unittest.skipUnless(os.path.exists(ELF) and tool("arm-none-eabi-objdump"), "needs a build and the ARM toolchain")
class Bank1CallsBank2(unittest.TestCase):
    def test_only_guarded(self):
        bad = sorted({(c, e, k) for c, e, k, at in refs() if c not in ALLOW})
        self.assertFalse(bad, "bank 1 -> bank 2 with no guard on record:\n" +
                         "\n".join(f"  {c} -> {e} ({k})" for c, e, k in bad))

if __name__ == "__main__":
    import sys
    if "--list" in sys.argv:
        for c, e, k, at in sorted(set(refs())):
            print(f"{at:#010x} {k:5} {c} -> {e}")
    else:
        unittest.main()
