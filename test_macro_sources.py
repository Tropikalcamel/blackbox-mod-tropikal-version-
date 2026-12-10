"""Macro 1 .. 8 as modulation sources (Roi 2026-12-09, M1; src/macro.h), 2026-12-09.

Why: the first plan (S1, codes mod1 .. mod8) would have taken Duck's EXP1 / EXP2 / PUMP / LINR (mod1 .. mod4), and the
source objects' addresses are not evenly spaced. This runs stock's own code for every macro code instead of
trusting a table typed by hand:
  - the picker (param 0x53, duck.c's list): 24 entries, MAC1 .. MAC8 last with macro.h's codes, no code twice,
    Duck's four and the stock entries where they were; the three count patches say 24;
  - the preset names: stock's code -> name (FUN_0808e3d0, after its table builder FUN_0808e4e8) gives "mod5" ..
    "mod10", "macrox", "macroy" - names stock 3.1.9 loads and saves too;
  - the engine's global slot handler FUN_080519e0, run in the STOCK image: codes 0x13 .. 0x18 attach (FUN_0804e890)
    the objects macro.h names, Duck's codes keep theirs, and 0x1e / 0x1f are dropped (stock: nothing attached);
  - the same handler in the BUILT image (thunk @0x08051a86): 0x1e / 0x1f now attach MACRO_X_OBJ / MACRO_Y_OBJ, every
    other code exactly as stock, and the patch site held stock's pair;
  - macro_feed (macro2.c, compiled alone, fw_setting stubbed per id): writes value / 1000 to object + 4 for all 8,
    clamps out-of-range values, touches nothing else; duck.c calls it only when b2_live().
Needs out/ built and re-patched (check.sh does both) and arm-none-eabi-gcc in PATH (shim/env.sh).
"""
import os
import re
import struct
import subprocess
import sys
import tempfile

from unicorn.arm_const import UC_ARM_REG_R0

from emu import BASE, Emu

fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


STOCK = "firmware/BLACKBOX-3.1.9.bin"
BUILT = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
ELF = "out/cave.elf"
hdr = open("src/macro.h").read()
CODES = [int(x, 16) for x in re.search(r"#define\s+MACRO_SRC_CODES\s+(.*)", hdr).group(1).split(",")]
OBJS = [int(x, 16) for x in re.search(r"#define\s+MACRO_SRC_OBJS\s+(.*)", hdr).group(1).split(",")]
check("macro.h: 8 codes mod5 .. mod10, macrox, macroy", CODES == [0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x1E, 0x1F], CODES)
check("macro.h: 8 different objects", len(set(OBJS)) == 8, OBJS)

# ---- the picker ----
e = Emu(BUILT, ELF)
img = open(BUILT, "rb").read()


def words(addr, n, fmt):
    return list(struct.unpack_from(f"<{n}{fmt}", img, addr - BASE))


names = [e.cstr(p) for p in words(e.sym["duck_source_names"], 24, "I")]
codes = words(e.sym["duck_source_codes"], 24, "H")
check("picker entries 16 .. 23 are MAC1 .. MAC8", names[16:] == [f"MAC{i}" for i in range(1, 9)], names)
check("their codes are macro.h's, in order", codes[16:] == CODES, [hex(c) for c in codes])
check("Duck's four keep mod4 .. mod1 at 12 .. 15", codes[12:16] == [0x12, 0x11, 0x10, 0xF] and
      names[12:16] == ["EXP1", "EXP2", "PUMP", "LINR"], (names[12:16], codes[12:16]))
check("no code twice in the list", len(set(codes)) == 24, [hex(c) for c in codes])
check("the stock entries first, as before", names[:2] == ["none", "VEL"] and codes[:2] == [0, 0xD])
for site, want, what in ((0x0808CB3E, "18210091", "registration count 24"), (0x080B67CC, "182b", "knob page loop 24"),
                         (0x080B7994, "1820", "modulation screen loop 24")):
    got = img[site - BASE:site - BASE + len(want) // 2].hex()
    check(f"{what} (@{site:#x})", got == want, got)
check("duck.c's arrays are 24 long", re.search(r"duck_source_names\[24\]", open("src/duck.c").read()) and
      re.search(r"duck_source_codes\[24\]", open("src/duck.c").read()))

# ---- the preset names ----
s = Emu(STOCK, ELF)
s.call(0x0808E4E8, count=5_000_000)
xml = []
for c in CODES:
    s.call(0x0808E3D0, c)
    xml.append(s.cstr(s.arg(0)))
check("stock names the codes mod5 .. mod10, macrox, macroy",
      xml == ["mod5", "mod6", "mod7", "mod8", "mod9", "mod10", "macrox", "macroy"], xml)

# ---- the engine's global slot handler ----
ENGINE, MSG = 0x70000000, 0x70100000


def attach(image, elf, code):
    """FUN_080519e0 for one slot message; what it attaches: ('obj', offset) / ('none',) / ('other', fn)"""
    d = Emu(image, elf)
    d.uc.mem_map(ENGINE, 0x110000)
    got = []
    d.stub(0x0804E890, lambda: got.append(("obj", d.arg(1) - ENGINE)))
    d.stub(0x0804E724, lambda: got.append(("none",)))
    d.stub(0x0804E7FC, lambda: got.append(("other", 0x0804E7FC)))
    d.stub(0x0804E7AC, lambda: got.append(("other", 0x0804E7AC)))
    d.uc.mem_write(MSG, bytes(0x20))
    d.w32(MSG + 8, 3)                                         # the pad
    d.uc.mem_write(MSG + 0xC, struct.pack("<H", 0x11))        # a destination
    d.uc.mem_write(MSG + 0x10, struct.pack("<H", 1))          # slot 1
    d.uc.mem_write(MSG + 0x14, struct.pack("<Hh", code, 500))
    d.call(0x080519E0, ENGINE, MSG, count=1_000_000)
    return got


for code, obj in zip(CODES[:6], OBJS[:6]):
    got = attach(STOCK, ELF, code)
    check(f"stock: code {code:#x} attaches engine + {obj:#x}", got == [("obj", obj)], got)
for code, obj in zip((0xF, 0x10, 0x11, 0x12), (0xD72C, 0xD6C8, 0xD664, 0xD600)):
    check(f"stock: Duck's code {code:#x} -> engine + {obj:#x} (duck.c value_off - 4)", attach(STOCK, ELF, code) == [("obj", obj)])
for code in (0x1E, 0x1F):
    got = attach(STOCK, ELF, code)
    check(f"stock: code {code:#x} attaches nothing (dropped)", all(g[0] == "none" for g in got) and got, got)
used = set()
for code in list(range(0xF, 0x19)):
    used |= {g[1] for g in attach(STOCK, ELF, code) if g[0] == "obj"}
check("MACRO_X_OBJ / MACRO_Y_OBJ are used by no stock code 0xf .. 0x18", not ({OBJS[6], OBJS[7]} & used),
      sorted(hex(u) for u in used))

stock_img = open(STOCK, "rb").read()
check("the patch site held stock's pair (lsls r3, r2, #16; bpl)", stock_img[0x08051A86 - BASE:0x08051A8A - BASE].hex() == "130418d5")
for code, obj in zip(CODES, OBJS):
    got = attach(BUILT, ELF, code)
    check(f"built: Macro {CODES.index(code) + 1} (code {code:#x}) attaches engine + {obj:#x}", got == [("obj", obj)], got)
for code in (0, 0xD, 0xF, 0x12, 0x19, 0x1D, 0x8000 | 0x105):
    a, b = attach(STOCK, ELF, code), attach(BUILT, ELF, code)
    check(f"built: code {code:#x} attaches as stock does", a == b, (a, b))

# ---- macro_feed ----
FLAGS = ["-mcpu=cortex-m7", "-mthumb", "-mfloat-abi=hard", "-mfpu=fpv5-d16", "-Os", "-ffreestanding", "-nostdlib",
         "-fno-builtin", "-Wall", "-Wextra", "-Werror", "-Isrc"]
AT = 0x080F1E78
with tempfile.TemporaryDirectory() as tmp:
    o, elf, raw, image = (os.path.join(tmp, n) for n in ("m.o", "m.elf", "m.bin", "i.bin"))
    try:
        subprocess.run(["arm-none-eabi-gcc", *FLAGS, "-c", "-o", o, "src/macro2.c"], check=True)
        subprocess.run(["arm-none-eabi-ld", "-Ttext", hex(AT), "-e", "macro_feed", "-o", elf, o], check=True)
        subprocess.run(["arm-none-eabi-objcopy", "-O", "binary", elf, raw], check=True)
        ok = True
    except (OSError, subprocess.CalledProcessError) as x:
        ok = False
        check("macro2.c compiles alone", False, x)
    if ok:
        fw = bytearray(stock_img)
        code = open(raw, "rb").read()
        fw[len(fw):] = b"\xff" * max(0, AT - BASE + len(code) - len(fw))
        fw[AT - BASE:AT - BASE + len(code)] = code
        open(image, "wb").write(fw)
        d = Emu(image, elf)
        d.uc.mem_map(ENGINE, 0x20000)
        d.uc.mem_write(ENGINE, b"\x5a" * 0x20000)
        ids = [0x113, 0x114, 0x115, 0x116, 0x117, 0x140, 0x141, 0x142]
        vals = {0x113: 0, 0x114: 250, 0x115: 500, 0x116: 1000, 0x117: 1234, 0x140: -7, 0x141: 1, 0x142: 999}
        asked = []

        def setting():
            asked.append((d.arg(0), d.arg(1)))
            d.uc.reg_write(UC_ARM_REG_R0, vals.get(d.arg(1), 0) & 0xFFFFFFFF)
        d.stub(0x08093E9C, setting)
        d.call("macro_feed", ENGINE, 0, 128)
        check("reads the 8 macros from the song cell (MIX_CELL 0x240230c0)",
              asked == [(0x240230C0, i) for i in ids], [(hex(a), hex(i)) for a, i in asked])
        want = [min(max(vals[i], 0), 1000) / 1000 for i in ids]
        got = [struct.unpack("<f", bytes(d.uc.mem_read(ENGINE + obj + 4, 4)))[0] for obj in OBJS]
        check("writes value / 1000 (clamped 0 .. 1) at object + 4, Macro 1 .. 8",
              all(abs(g - w) < 1e-6 for g, w in zip(got, want)), list(zip(got, want)))
        after = bytes(d.uc.mem_read(ENGINE, 0x20000))
        touched = [k for k in range(0, 0x20000, 4) if after[k:k + 4] != b"\x5a" * 4]
        check("touches nothing else in the engine", touched == [obj + 4 for obj in sorted(OBJS)], [hex(t) for t in touched])
        check(f"macro2.c {len(code)} bytes (bank 2)", len(code) < 1024, len(code))   # ~350 of it the parked morph
duck = open("src/duck.c").read()
check("duck.c's audio tick calls macro_feed(engine, master_block(), step) only when b2_live()",
      re.search(r"if \(b2_live\(\)\)\s*macro_feed\(engine, master_block\(\), step\);", duck) is not None)

print(f"{fails} failed")
sys.exit(1 if fails else 0)
