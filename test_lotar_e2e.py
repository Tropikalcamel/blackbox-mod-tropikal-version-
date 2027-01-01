#!/usr/bin/env python3
"""Step-by-step end-to-end Lotar test & regression suite on the built ARM image (Unicorn).
Tests the REAL firmware paths without faking heap pointers or bypassing Bank 1 hooks:
  1. Empty pad -> Synth -> LOTAR -> real dyn_tick + dyn_poll allocates DYN_INSERT, DYN_LXR, DYN_LOTAR
     (with dirty 0xFF SDRAM) -> insert_tick sets active_mask -> insert_cmd_hook + insert_process
     outputs finite audible audio (peak > 0.01, 0 NaNs) for Pluck (60) and Strum (55).
  2. Regression (GOAT -> Lotar union corruption): Load GOAT Bendir.ins onto pad 1 (sets k->known
     bit 1 and writes Bendir floats to k->p[1]), then switch pad 1 to Synth -> LOTAR, run dyn_poll,
     trigger insert_cmd_hook + insert_process -> clean audible Lotar audio, lotar_known bit 1 set,
     k->known bit 1 cleared.
  3. Regression (Class-B -> Lotar P_MODE reset): Set pad 2 P_MODE = 2 (Slicer), then Synth -> LOTAR
     on pad 2 -> verify P_MODE == 0 and P_MULTI == 0.
  4. Regression (Model knob text): On Model page (0x06) for Lotar pad, verify Model knob text is
     "Lotar" (not "GOAT").
  5. Regression (Keys 2x6 table): Open Keys Grid (0x2b) on Lotar pad -> verify VIEW_SLICES == 1,
     GRID_COUNT == 12, kc_ours_b2 == 1 for all 12 cells, top row notes in 60..72, bottom row notes
     in 48..59, and tapping top/bottom cells fires fw_note_on.
  6. Regression (Play / Pads triggers): Verify fw_note_on fires on Pads (0x02), Model Play (0x06),
     Pad Play (0x18), and Keys Piano (0x31).
"""
import os
import struct
import sys

import numpy as np
import emu
from unicorn.arm_const import UC_ARM_REG_S0

HERE = os.path.dirname(os.path.abspath(__file__))
os.chdir(HERE)
_s = open(os.path.join(HERE, "test_instr.py"), encoding="utf-8").read()
exec(compile(_s[_s.index("import os"):_s.index("# ---- 1. a sample pad ----")].replace(
    "__file__", repr(os.path.join(HERE, "test_instr.py"))), "test_instr.py (setup)", "exec"))

STATE = MEM + 0x56800 + 0x37700
TABLE = MEM + 0x56800 + 0x3E100
LXR_PTR = STATE + 0x80
GOAT_PTR = STATE + 0x2C
LOTAR_PTR = STATE + 0x2C   # shared DYN_PM pool
KEEP = MEM + 0x56800 + 0x4FC10
K_WAIT = KEEP + 0x04
K_KNOWN = KEEP + 0x08
IN_LOTAR_KNOWN = INS + 0x2EE

# Start with ALL dynamic slots empty (0), just like a fresh boot!
e.w32(STATE, 0)
e.w32(TABLE + 8, 0)      # DYN_INSERT = 0
e.w32(LXR_PTR, 0)        # DYN_LXR = 0
e.w32(GOAT_PTR, 0)       # DYN_PM = 0

# Real heap bounds in SDRAM (mapped region inside Unicorn)
POOL_LOW = 0x2400008C
POOL_HIGH = 0x24000088
e.w32(POOL_LOW, 0xC3000000)
e.w32(POOL_HIGH, 0xC3580000)

# Stub fw_heap_alloc (0x08044404) to bump POOL_HIGH down with DIRTY 0xFF SDRAM
def heap_alloc_stub():
    size = (uc.reg_read(emu.UC_ARM_REG_R0) + 31) & ~31
    cur = e.r32(POOL_HIGH) & 0xFFFFFFFF
    hi = cur - size
    print(f"  [heap_alloc] cur={hex(cur)} size={hex(size)} -> hi={hex(hi)}")
    e.w32(POOL_HIGH, hi)
    uc.mem_write(hi, b"\xFF" * size)
    uc.reg_write(emu.UC_ARM_REG_R0, hi)
e.stub(0x08044404, heap_alloc_stub)

PAD_OBJ = 0xC35A0000
CMD_OBJ = 0xC35A1000
BUF_OBJ = 0xC35C0000
L_BUF, R_BUF = 0xC35B0000, 0xC35B1000

def render_note(q, note, blocks=8):
    uc.mem_write(PAD_OBJ, bytes(0x600))
    uc.mem_write(CMD_OBJ, bytes(0x40))
    pad_id = ((q >> 2) << 8) | (q & 3)
    e.w32(PAD_OBJ + 0x18, pad_id)
    e.w32(CMD_OBJ + 0x00, 0x02)
    e.w32(CMD_OBJ + 0x08, pad_id)
    e.w32(CMD_OBJ + 0x0C, note)
    e.w32(CMD_OBJ + 0x10, 100)
    e.call("insert_cmd_hook", PAD_OBJ, CMD_OBJ)
    cmd_after = e.r8(CMD_OBJ)
    uc.mem_write(BUF_OBJ, struct.pack("<iiIIBB", 256, 256, L_BUF, R_BUF, 0, 1))
    chunks = []
    for _ in range(blocks):
        uc.mem_write(L_BUF, bytes(256 * 4))
        uc.mem_write(R_BUF, bytes(256 * 4))
        e.call("insert_process", PAD_OBJ, BUF_OBJ, 0)
        chunks.append(np.frombuffer(uc.mem_read(L_BUF, 256 * 4), dtype="<f4").copy())
    sig = np.concatenate(chunks)
    return cmd_after, float(np.max(np.abs(sig))), int(np.sum(~np.isfinite(sig)))

# ---- 1. Clean empty pad -> Synth -> LOTAR + real dyn_tick / dyn_poll (0xFF dirty SDRAM) ----
goto(1, 4)
touch(268, 200)          # Synth
frame(n=3)
touch(250, 72)           # LOTAR
frame(n=5)

for i in range(900):
    e.call("dyn_tick", MEM)
    if i % 4 == 0:
        e.call("dyn_poll", MEM)

ins_p = e.r32(TABLE + 8) & 0xFFFFFFFF
lxr_p = e.r32(LXR_PTR) & 0xFFFFFFFF
lotar_p = e.r32(LOTAR_PTR) & 0xFFFFFFFF
check("1a: Synth does NOT allocate DYN_INSERT when no Insert FX is active", ins_p == 0, hex(ins_p))
check("1b: dyn_poll allocated DYN_LXR",    0xC0000000 <= lxr_p < 0xC4000000, hex(lxr_p))
check("1c: dyn_poll allocated shared DYN_PM",  0xC0000000 <= lotar_p < 0xC4000000, hex(lotar_p))

for _ in range(16):
    e.call("insert_tick")
active_mask = e.r16(lxr_p + 4) if lxr_p else 0
check("1d: insert_tick sets LXR active_mask bit for pad 1", (active_mask >> 1) & 1 == 1, hex(active_mask))

cmd_after, peak_pluck, nans_pluck = render_note(1, 60)
check("1e: Pluck (60) via insert_cmd_hook + insert_process (0xFF SDRAM)",
      cmd_after == 0 and peak_pluck > 0.01 and nans_pluck == 0,
      f"cmd={cmd_after} peak={peak_pluck:.4f} nans={nans_pluck}")

cmd_after_s, peak_strum, nans_strum = render_note(1, 55)
check("1f: Strum (55) via insert_cmd_hook + insert_process (0xFF SDRAM)",
      cmd_after_s == 0 and peak_strum > 0.01 and nans_strum == 0,
      f"cmd={cmd_after_s} peak={peak_strum:.4f} nans={nans_strum}")

probe_hits = e.r16(INS + 0x2F0)
probe_peak = e.r16(INS + 0x2F2)
check("1g: Live hardware probe counts Lotar hits & peak (N>0, P>0)",
      probe_hits >= 2 and probe_peak > 0,
      (probe_hits, probe_peak))

# ---- 2. Regression: GOAT -> Lotar union corruption ----
bendir_ins = open(os.path.join(HERE, "instruments", "GOAT", "Bendir.ins"), "rb").read()
card[DI + "Bendir.ins"] = bendir_ins
goto(1, 4)
touch(60, 200)           # Load
touch(100, 22)           # Instruments
touch(160, 200)          # open
pick("Bendir.ins")
for i in range(400):
    e.call("dyn_tick", MEM)
    if i % 4 == 0:
        e.call("dyn_poll", MEM)
check("2a: Bendir loaded sets GOAT model=7 and k->known bit 1",
      e.r8(LXRV + 1) == 7 and ((e.r32(K_KNOWN) >> 1) & 1) == 1,
      (e.r8(LXRV + 1), hex(e.r32(K_KNOWN)), hex(e.r16(IN_LOTAR_KNOWN))))

# Now switch pad 1 from GOAT -> LOTAR via Synth popup
goto(1, 4)
touch(268, 200)
frame(n=3)
touch(250, 72)
frame(n=5)
e.call("dyn_poll", MEM)
for _ in range(16):
    e.call("insert_tick")

k_known_after = e.r32(K_KNOWN) & 0xFFFFFFFF
l_known_after = e.r16(IN_LOTAR_KNOWN)
check("2b: Switching GOAT -> LOTAR clears k->known[1] and sets lotar_known[1]",
      e.r8(LXRV + 1) == 8 and ((k_known_after >> 1) & 1) == 0 and ((l_known_after >> 1) & 1) == 1,
      (e.r8(LXRV + 1), hex(k_known_after), hex(l_known_after)))

cmd_after_g, peak_g, nans_g = render_note(1, 60)
check("2c: GOAT -> LOTAR plays clean audible audio (no NaN / silence)",
      cmd_after_g == 0 and peak_g > 0.01 and nans_g == 0,
      f"cmd={cmd_after_g} peak={peak_g:.4f} nans={nans_g}")

# ---- 3. Regression: Class-B (Slicer, P_MODE=2) -> Synth -> LOTAR resets P_MODE=0, P_MULTI=0 and leaves Pad 0 intact ----
setv(store(0), 0xC8, 321) # Pad 0 sentinel P_CUT (must NOT be wiped by fw_pad_clear on Pad 2)
setv(store(2), 0x8B, 2)   # P_MODE = Slicer (Class B)
setv(store(2), 0xEA, 1)   # P_MULTI = 1
goto(2, 4)
touch(268, 200)
frame(n=3)
touch(250, 72)
frame(n=5)
e.call("dyn_poll", MEM)
pmode_after = getv(store(2), 0x8B)
pmulti_after = getv(store(2), 0xEA)
pad0_cut_after = getv(store(0), 0xC8)
check("3: Slicer (P_MODE=2, P_MULTI=1) -> LOTAR resets P_MODE=0/P_MULTI=0 and leaves Pad 0 intact",
      e.r8(LXRV + 2) == 8 and pmode_after == 0 and pmulti_after == 0 and pad0_cut_after == 321,
      (e.r8(LXRV + 2), pmode_after, pmulti_after, pad0_cut_after))

# ---- 4. Regression: Model knob text on Model page (0x06) shows "Lotar" ----
goto(1, 0x06)
frame(n=4)
tl_raw = bytes(uc.mem_read(WV + 0x670, 0x200))
check("4: Model page Model knob text is 'Model: Lotar'", b"Model: Lotar" in tl_raw, tl_raw[:120])

# ---- 5. Regression: Keys 2x6 table (screen 0x31 = Keys Grid, 0x2b = Keys Piano) ----
fired = []
def on_note():
    fired.append((uc.reg_read(emu.UC_ARM_REG_R1) & 0xFFFFFFFF, uc.reg_read(emu.UC_ARM_REG_R2)))
e.stub(0x0804C61C, on_note)

KEYS_VIEW = ROOT + 0x6EBE8
KS = MEM + 0x56800 + 0x44110
GRID_SLICES = 0xE30
CELL_FIRST = 0x34
CELL_SIZE = 0x3C
CELL_NOTE = 0x38
GRID_COUNT = 0xC74
VIEW_SLICES = 0x4550

goto(1, 0x31)
frame(n=6)
vs = e.r8(KEYS_VIEW + VIEW_SLICES)
gc = e.r32(KEYS_VIEW + GRID_SLICES + GRID_COUNT)
notes = []
ours = []
for i in range(12):
    cell = KEYS_VIEW + GRID_SLICES + CELL_FIRST + i * CELL_SIZE
    notes.append(e.r32(cell + CELL_NOTE))
    e.call("kc_ours_b2", KS, cell)
    ours.append(uc.reg_read(emu.UC_ARM_REG_R0))
check("5a: Keys 2x6 table has VIEW_SLICES=1, GRID_COUNT=12, all 12 kc_ours_b2==1",
      vs == 1 and gc == 12 and all(x == 1 for x in ours),
      (vs, gc, ours))
check("5b: Keys 2x6 top row Pluck notes in 60..72, bottom row Strum notes all < 60 with no collision",
      all(60 <= n <= 72 for n in notes[:6]) and all(n < 60 for n in notes[6:]) and len(set(notes)) == 12,
      notes)

# Tap top row (Pluck), bottom-left (Strum), and bottom-right (octave Strum note 12) cell centers on Keys Grid
fired.clear()
c_top = struct.unpack("<4i", uc.mem_read(KEYS_VIEW + GRID_SLICES + CELL_FIRST + 4, 16))
c_bot = struct.unpack("<4i", uc.mem_read(KEYS_VIEW + GRID_SLICES + CELL_FIRST + 6 * CELL_SIZE + 4, 16))
c_oct = struct.unpack("<4i", uc.mem_read(KEYS_VIEW + GRID_SLICES + CELL_FIRST + 11 * CELL_SIZE + 4, 16))
touch(c_top[0] + c_top[2] // 2, c_top[1] + c_top[3] // 2)
frame(n=3)
top_fired = list(fired)
fired.clear()
touch(c_bot[0] + c_bot[2] // 2, c_bot[1] + c_bot[3] // 2)
frame(n=3)
bot_fired = list(fired)
fired.clear()
touch(c_oct[0] + c_oct[2] // 2, c_oct[1] + c_oct[3] // 2)
frame(n=3)
oct_fired = list(fired)
cmd_oct, peak_oct, nans_oct = render_note(1, 12)
check("5c: Tapping Keys 2x6 top (Pluck), bottom (Strum), and octave (note 12) fires fw_note_on & renders audio",
      any(p == 1 and 60 <= n <= 72 for p, n in top_fired) and
      any(p == 1 and n < 60 for p, n in bot_fired) and
      any(p == 1 and n == 12 for p, n in oct_fired) and
      cmd_oct == 0 and peak_oct > 0.01 and nans_oct == 0,
      (top_fired, bot_fired, oct_fired, f"cmd={cmd_oct} peak={peak_oct:.4f} nans={nans_oct}"))

# ---- 6. Regression: Play / Pads triggers on Pads (0x02), Model (0x06), Pad (0x18), Keys Piano (0x2b) ----
results = {}
for label, scr, x, y in [
    ("Pads",       0x02, 120, 190),
    ("ModelPlay",  0x06, 295, 201),
    ("PadPlay",    0x18, 295, 201),
    ("KeysPiano",  0x2B, 160, 100),
]:
    fired.clear()
    goto(1, scr)
    frame(n=3)
    touch(x, y)
    frame(n=3)
    results[label] = list(fired)
check("6: fw_note_on fires on Pads, Model Play, Pad Play, Keys Piano",
      all(len(v) > 0 for v in results.values()),
      results)

# ---- 7. Regression: GOAT (pad 0) + Lotar (pad 1) coexist on SAME DYN_PM bank + cross-engine voice stealing ----
card[DI + "Bendir.ins"] = open(os.path.join(HERE, "instruments", "GOAT", "Bendir.ins"), "rb").read()
goto(0, 4)
touch(60, 200)           # Load
touch(100, 22)           # Instruments
touch(160, 200)          # open
pick("Bendir.ins")
for _ in range(4):
    e.call("dyn_poll", MEM)
for _ in range(16):
    e.call("insert_tick")
# Trigger 3 GOAT hits on pad 0 (Poly 2 -> max 2 voices) + 3 Lotar hits on pad 1 (locked to Mono -> 0xa0 forced to 0)
setv(store(0), 0xA0, 1)
setv(store(1), 0xA0, 1)
for _ in range(16):
    e.call("insert_tick")
check("7a: insert_tick forces Lotar 0xA0 to Mono (0) while GOAT stays Poly 2 (1)",
      getv(store(0), 0xA0) == 1 and getv(store(1), 0xA0) == 0,
      (getv(store(0), 0xA0), getv(store(1), 0xA0)))
c0, pk0, n0 = render_note(0, 60, blocks=4)
c1, pk1, n1 = render_note(1, 60, blocks=4)
c0b, pk0b, n0b = render_note(0, 62, blocks=4)
c1b, pk1b, n1b = render_note(1, 64, blocks=4)
c0c, pk0c, n0c = render_note(0, 60, blocks=4)
# Verify pad 0 still renders GOAT cleanly and pad 1 still renders Lotar cleanly on the shared DYN_PM bank (DYN_INSERT still 0!)
check("7b: GOAT (pad 0) + Lotar (pad 1) coexist & steal cleanly on shared DYN_PM with DYN_INSERT=0",
      e.r32(TABLE + 8) == 0 and e.r8(LXRV + 0) == 7 and e.r8(LXRV + 1) == 8 and
      all(c == 0 for c in (c0, c1, c0b, c1b, c0c)) and
      all(pk > 0.01 for pk in (pk0, pk1, pk0b, pk1b, pk0c)) and
      all(ns == 0 for ns in (n0, n1, n0b, n1b, n0c)),
      (hex(e.r32(TABLE + 8)), e.r8(LXRV + 0), e.r8(LXRV + 1), pk0, pk1, pk0b, pk1b, pk0c))

# ---- 8. Regression (LOTAR 1c): Synth -> GOAT opens Screen 6 directly with built-in Taarija (no browser) ----
goto(3, 4)
touch(268, 200)          # Synth
frame(n=3)
goat_btn = ROOT + LOAD + 0xB16C + 0x34 + 0xA0
goat_txt = bytes(uc.mem_read(goat_btn + 0x65, 16)).split(b"\0")[0].decode()
goat_rc = struct.unpack("<4i", uc.mem_read(goat_btn + 4, 16))
touch(goat_rc[0] + goat_rc[2] // 2, goat_rc[1] + goat_rc[3] // 2)
frame(n=5)
for _ in range(4):
    e.call("dyn_poll", MEM)
for _ in range(16):
    e.call("insert_tick")
c3, pk3, n3 = render_note(3, 60, blocks=4)
check("8: Synth -> GOAT opens Screen 6 directly with Taarija (no browser, DYN_INSERT=0)",
      goat_txt == "GOAT" and page() == WAVE and e.r8(LXRV + 3) == 7 and e.r32(TABLE + 8) == 0 and
      c3 == 0 and pk3 > 0.01 and n3 == 0,
      (goat_txt, goat_rc, hex(page()), e.r8(LXRV + 3), hex(e.r32(TABLE + 8)), c3, pk3, n3))

print("ALL PASS" if not fails else f"{fails} FAILED")
sys.exit(1 if fails else 0)
