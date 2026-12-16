"""Macro 1 .. 8: their parameter ids (src/macro.h) and their registration (src/macro.c), 2026-12-09.

Why: the registry has ONE entry per id, so an id shared with stock or with one of ours turns one control into the
other (the 3.3.n-q Theme / insert clash, see test_param_ids.py). That suite runs every registration hook in a built
image; this one runs without build.sh:
  - the 8 ids are the agreed ones (Roi 2026-12-09: 0x113 .. 0x117, 0x140 .. 0x142), all different, below 500;
  - none is an id stock 3.1.9 registers (research/stock_param_ids.txt);
  - none equals a parameter id another file of ours defines (#define P_* / PARAM_* and the role-row tables);
  - comp_register calls macro_register, and macro.c is not a bank 2 file (registration runs before bank 2 may);
  - macro_register itself, compiled alone (build.sh's flags) into a temp folder, linked at the cave's start, run in
    the emulator over the stock image: it registers exactly the 8, each once, as TYPE_PCT 0 .. 1000 with the agreed
    labels and xml names, in order. Stubbed: stock's fw_register_num (0x0808c12c), recorded.
  - macro_defaults, chained from SEQ 0o's mix_cell_defaults (patches/solo.py: bl @0x08094500, the song cell's last
    default): in the BUILT seqmod image, stock's real cell defaults FUN_08093f20 run for a song cell (type 31) fill the
    store with stock's 7 entries, unchanged and in order, then the Out 4 mask, then Macro 1 .. 8 = 0 (then 24 of the
    store's 64, with the A / B snapshots); another cell type (30, 78) gets exactly what stock gives it. Skipped (FAIL) without out/ built.
Needs arm-none-eabi-gcc (the build shell, shim/env.sh) and firmware/BLACKBOX-3.1.9.bin; without them that part fails.
"""
import glob
import os
import re
import subprocess
import sys
import tempfile

from unicorn.arm_const import UC_ARM_REG_SP

fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


IDS = [0x113, 0x114, 0x115, 0x116, 0x117, 0x140, 0x141, 0x142]
LABELS = [f"Macro {i}:" for i in range(1, 9)]
XML = [f"macro{i}" for i in range(1, 9)]
AB = [0x102, 0x103, 0x104, 0x105, 0x107, 0x10B, 0x10C, 0x12C]          # R2b: the A / B snapshots, one entry per macro
AB_MAX = 10011001
BOTH = [i for pair in zip(IDS, AB) for i in pair]
TYPE_PCT = 8

# ---- the ids ----
src = open("src/macro.h").read()
ids = {n: int(v, 16) for n, v in re.findall(r"#define\s+(P_MACRO\d)\s+(0x[0-9a-fA-F]+)", src)}
want = {f"P_MACRO{i + 1}": v for i, v in enumerate(IDS)}
check("macro.h defines Macro 1 .. 8 on the agreed ids", ids == want, {k: hex(v) for k, v in ids.items()})
check("MACROS is 8", re.search(r"#define\s+MACROS\s+8\b", src) is not None)
check("range 0 .. 1000, default 0",
      re.search(r"#define\s+MACRO_MIN\s+0\b", src) and re.search(r"#define\s+MACRO_MAX\s+1000\b", src)
      and re.search(r"#define\s+MACRO_DEF\s+0\b", src))
ab = [int(x, 16) for x in re.search(r"#define\s+MACRO_AB_IDS\s+(.*)", src).group(1).split(",")]
check("macro.h's snapshot ids are the agreed ones", ab == AB, [hex(v) for v in ab])
vals = list(ids.values()) + ab
check("16 different ids", len(set(vals)) == 16, [hex(v) for v in vals])
check("every id below the registry's 500 slots", all(v < 500 for v in vals))

stock = {int(x, 16) for x in open("research/stock_param_ids.txt").read().splitlines() if x and not x.startswith("#")}
check("none is an id stock 3.1.9 registers", not (set(vals) & stock), sorted(hex(v) for v in set(vals) & stock))
check("stock list sanity: its neighbours are there (0x110, 0x118) - the list was read", {0x110, 0x118} <= stock)

ours = {}
for f in glob.glob("src/**/*.c", recursive=True) + glob.glob("src/**/*.h", recursive=True) + glob.glob("src/**/*.cpp", recursive=True):
    if os.path.basename(f) in ("macro.h", "macro.c"):
        continue
    text = open(f, encoding="utf-8", errors="replace").read()
    for name, v in re.findall(r"#define\s+((?:P|PARAM)_\w+)\s+\(?\s*(0x[0-9a-fA-F]+)\b", text):
        ours.setdefault(int(v, 16), []).append(f"{f}:{name}")
    for m in re.finditer(r"role_rows\[16\]\s*=\s*\{([^}]*)\}", text):
        for v in re.findall(r"0x[0-9a-fA-F]+", m.group(1)):
            ours.setdefault(int(v, 16), []).append(f"{f}:role_rows")
check("the scan found our known ids (P_USERSCALE 0x111, PARAM_THEME 0x144, role row 0x14e)",
      all(k in ours for k in (0x111, 0x144, 0x14e)))
clash = {hex(v): ours[v] for v in vals if v in ours}
check("none equals a parameter id another file of ours defines", not clash, clash)

# ---- where the registration runs ----
comp = open("src/comp.c").read()
body = comp[comp.find("void comp_register("):]
body = body[:body.find("\n}\n")]
check("comp_register calls macro_register", re.search(r"^\s*macro_register\(table\);", body, re.M) is not None)
b2 = re.search(r'^BANK2_SRCS="([^"]*)"', open("build.sh").read(), re.M).group(1).split()
check("the song cell's last default (0x08094500) is solo.py's mix_cell_defaults, and only that",
      '(0x08094500, bl(0x08094500, 0x08093EF6), bl(0x08094500, sym["mix_cell_defaults"]))' in open("patches/solo.py").read()
      and "0x08094500" not in open("patches/comp.py").read())
mcd = comp[comp.find("void mix_cell_defaults("):]
mcd = mcd[:mcd.find("\n}\n")]
check("mix_cell_defaults adds the Out 4 mask, then calls macro_defaults(store)",
      re.search(r"MIX_PARAM_OUT4, 0\);\s*macro_defaults\(store\);", mcd) is not None, mcd)
check("macro.c is not a bank 2 file (registration runs at boot, before b2_live); macro2.c is", "macro" not in b2 and "macro2" in b2, b2)

# ---- macro_register, run ----
CAVE = 0x080F1E78
FLAGS = ["-mcpu=cortex-m7", "-mthumb", "-mfloat-abi=hard", "-mfpu=fpv5-d16", "-Os", "-ffreestanding", "-nostdlib",
         "-fno-builtin", "-Wall", "-Wextra", "-Werror"]
with tempfile.TemporaryDirectory() as tmp:
    obj, elf, raw, img = (os.path.join(tmp, n) for n in ("macro.o", "macro.elf", "macro.bin", "image.bin"))
    try:
        subprocess.run(["arm-none-eabi-gcc", *FLAGS, "-c", "-o", obj, "src/macro.c"], check=True)
        subprocess.run(["arm-none-eabi-ld", "-Ttext", hex(CAVE), "-e", "macro_register", "-o", elf, obj], check=True)
        subprocess.run(["arm-none-eabi-objcopy", "-O", "binary", elf, raw], check=True)
        built = True
    except (OSError, subprocess.CalledProcessError) as x:
        built = False
        check("macro.c compiles alone (arm-none-eabi-gcc in PATH: source shim/env.sh)", False, x)
    if built:
        from emu import BASE, Emu
        fw = bytearray(open("firmware/BLACKBOX-3.1.9.bin", "rb").read())
        code = open(raw, "rb").read()
        at = CAVE - BASE
        fw[len(fw):] = b"\xff" * max(0, at + len(code) - len(fw))
        fw[at:at + len(code)] = code
        size = len(code)
        open(img, "wb").write(fw)
        e = Emu(img, elf)
        got = []

        def reg():
            sp = e.uc.reg_read(UC_ARM_REG_SP)
            got.append((e.arg(1), e.arg(2), e.cstr(e.arg(3)), e.r32(sp) if e.r32(sp) < 0x80000000 else e.r32(sp) - (1 << 32),
                        e.r32(sp + 4), e.cstr(e.r32(sp + 8)), e.arg(0)))
        e.stub(0x0808C12C, reg)
        TABLE = 0x24060000
        e.call("macro_register", TABLE)
        check("registers 16 parameters", len(got) == 16, len(got))
        check("the agreed ids, in order, each once", [g[0] for g in got] == BOTH, [hex(g[0]) for g in got])
        check("all TYPE_PCT; values 0 .. 1000, snapshots 0 .. 10011001", all(g[1] == TYPE_PCT and g[3] == 0 and g[4] == (1000, AB_MAX)[k % 2] for k, g in enumerate(got)),
              [(g[1], g[3], g[4]) for g in got])
        check("labels Macro 1: .. Macro 8:", [g[2] for g in got][::2] == LABELS, [g[2] for g in got])
        check("xml names macro1 .. macro8, macroab1 .. macroab8", [g[5] for g in got] == [n for i in range(1, 9) for n in (f"macro{i}", f"macroab{i}")], [g[5] for g in got])
        check("into the table it was given", all(g[6] == TABLE for g in got))
        added = []
        e.stub(0x08093EF6, lambda: added.append((e.arg(0), e.arg(1), e.arg(2))))
        e.call("macro_defaults", 0x24061000)
        check("macro_defaults adds Macro 1 .. 8 and their snapshots = 0 to the store it was given, in order",
              added == [(0x24061000, i, 0) for i in BOTH], [(hex(a), hex(i), v) for a, i, v in added])
        check(f"code + tables {size} bytes (bank 1; budget 448)", size <= 448, size)
        print(f"     macro.c in bank 1: {size} bytes (compiled alone, GCC as in PATH)")

# ---- the song cell's defaults in the built image (stock FUN_08093f20 -> mix_cell_defaults -> macro_defaults) ----
BUILT = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
STOCK = "firmware/BLACKBOX-3.1.9.bin"
if not os.path.exists(BUILT):
    check("built seqmod image present (run build.sh)", False, BUILT)
else:
    from emu import Emu

    def defaults(image, cell_type):
        """stock's cell defaults for one cell type: [(id, value)] as the store holds them, and its type byte"""
        d = Emu(image, "out/cave.elf")
        d.uc.mem_map(0x38800000, 0x1000)
        d.uc.mem_map(0x58024000, 0x1000)
        ST, ENT, TY = 0x24060000, 0x24061000, 0x24062000
        d.uc.mem_write(ST, bytes(16))
        d.w32(ST + 4, ENT)                                    # entries there already: FUN_08093e6a only clears them
        d.uc.mem_write(ST + 0xC, (64).to_bytes(2, "little"))
        d.uc.mem_write(ENT, bytes([0xAA]) * 64 * 8)
        d.uc.mem_write(TY, bytes([cell_type]))
        d.call(0x08093F20, ST, TY)
        n = d.r16(ST + 0xA)
        return [(d.r16(ENT + 8 * k), d.r32(ENT + 8 * k + 4)) for k in range(n)], d.r8(ST + 8)

    stock_song, _ = defaults(STOCK, 31)
    song, ty = defaults(BUILT, 31)
    check("stock's song cell: its 7 defaults (globtempo 0x84 = 120 .. keyroot 0x8a = 3)",
          stock_song == [(0x84, 120), (0xBF, 0), (0xC1, 1), (0xC2, 1), (0xD7, 50), (0x89, 1), (0x8A, 3)], stock_song)
    check("built: stock's 7 first and unchanged, then Out 4 (0x13e) = 0, then Macro 1 .. 8 = 0",
          song == stock_song + [(0x13E, 0)] + [(i, 0) for i in BOTH], [(hex(i), v) for i, v in song])
    check("24 entries, within the cell store's 64", len(song) == 24, len(song))
    check("the store still typed as a song cell (31)", ty == 31, ty)
    check("cell type 30: the same defaults as stock", defaults(BUILT, 30) == defaults(STOCK, 30))
    # Cell type 78 is the Song section's cell: songstrip.c's song_sec_defaults adds Ratio D / N = 1, Duration 0 (Auto),
    # BPM 0 (Off), BPM Glide 0 (merge with seqmod-song, SONG 0f); nothing of the macros' (stock's own entry first).
    sec, sty = defaults(BUILT, 78)
    stock_sec, _ = defaults(STOCK, 78)
    check("cell type 78: stock's defaults first and unchanged, then the Song section's five (not the macros')",
          sec == stock_sec + [(0x166, 1), (0x16B, 1), (0x1F0, 0), (0x1F3, 0), (0x1F2, 0)] and sty == 78, [(hex(i), v) for i, v in sec])


print(f"{fails} failed")
sys.exit(1 if fails else 0)
