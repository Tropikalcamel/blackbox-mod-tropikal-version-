"""The GEN rhythm engine (src/gen_engine.c, bank 2) on ARM against the reference (tests/gen_golden, 2026-12-18).

tests/gen_golden/golden.json = 400 vectors from the emulator engine v28 (gen_engine_v28.js, golden_gen.js: every
meter 2..16, lengths 8..64, all couplings, grid / clap / drive / life edges). Each vector's params go into SDRAM as
struct gen_params, the build's gen_eval runs in the emulator from out/cave.elf, and every output array is compared:
both lanes' weight / hits / orn / gate / prob / ratchet, clap, and the cells. Also: gen_eval calls nothing outside
bank 2 and stock (no cave memset / memcpy), and its stack depth is reported.
"""
import json
import os
import struct
import sys

from unicorn.arm_const import UC_ARM_REG_PC, UC_ARM_REG_LR, UC_ARM_REG_SP

from emu import Emu, RET, STACK, ARGS

IMAGE = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
GOLD = os.path.join("tests", "gen_golden", "golden.json")
GOLD51 = os.path.join("tests", "gen_golden", "golden_v51.json")   # golden_gen_v51.js on gen_engine_v51.js
P, O = 0xC0000000, 0xC0001000
L_W, L_H, L_O, L_G, L_P, L_R = (i * 64 for i in range(6))
TAK, CLAP, CLAP_PROB, CELLS, NCELLS = 0x180, 0x300, 0x340, 0x380, 0x400   # clap_prob at 0x340 (v51 Call & Answer)
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


e = Emu(IMAGE, "out/cave.elf")
e.uc.mem_map(0xC0000000, 0x100000)
EVAL = e.sym["gen_eval"]
CAVE_LO, CAVE_HI = 0x080F1E78, 0x08100000
outside = []


def hook_block(uc, addr, size, _):
    if CAVE_LO <= addr < CAVE_HI:
        outside.append(addr)


from unicorn import UC_HOOK_BLOCK
e.uc.hook_add(UC_HOOK_BLOCK, hook_block)


def params(p):
    d, t = p["dum"], p["tak"]
    return struct.pack("<HHhHI HHhHI HH BBBBB3x",
                       d["density"], d["spread"], d["rotation"], d["drive"], d["seed"] & 0xFFFFFFFF,
                       t["density"], t["spread"], t["rotation"], t["life"], t["seed"] & 0xFFFFFFFF,
                       p["grid"], p["clapMacro"], p["coupling"], p["dyn"], p["meter"], p["grouping"], p["seqLength"])


def run(vec):
    e.uc.mem_write(P, params(vec["p"]))
    e.uc.mem_write(O, b"\xEE" * 0x404)
    e.uc.mem_write(STACK - 0x1000, b"\xA5" * 0x1000)
    for i, v in enumerate((P, vec["p"]["bar"], O)):
        e.uc.reg_write(ARGS[i], v)
    e.uc.reg_write(UC_ARM_REG_SP, STACK)
    e.uc.reg_write(UC_ARM_REG_LR, RET | 1)
    e.uc.emu_start(EVAL | 1, RET, count=50_000_000)
    assert e.uc.reg_read(UC_ARM_REG_PC) == RET
    paint = bytes(e.uc.mem_read(STACK - 0x1000, 0x1000))
    return bytes(e.uc.mem_read(O, 0x404)), 0x1000 - next(i for i, b in enumerate(paint) if b != 0xA5)


assert len(params({"dum": {"density": 0, "spread": 0, "rotation": 0, "drive": 0, "seed": 0},
                   "tak": {"density": 0, "spread": 0, "rotation": 0, "life": 0, "seed": 0},
                   "grid": 0, "clapMacro": 0, "coupling": 0, "dyn": 0, "meter": 0, "grouping": 0, "seqLength": 0})) == 36

def compare(path):
    gold = json.load(open(path))
    bad, deepest = [], 0
    for k, v in enumerate(gold):
        out, used = run(v)
        deepest = max(deepest, used)
        n = v["p"]["seqLength"]
        want = []
        for lane in ("dum", "tak"):
            want += [v[lane][f] for f in ("w", "h", "o", "g", "p", "r")]
        got = []
        for base in (0, TAK):
            got += [list(out[base + off: base + off + n]) for off in (L_W, L_H, L_O, L_G, L_P, L_R)]
        want.append(v["clap"])
        got.append(list(out[CLAP: CLAP + n]))
        want.append(v.get("cp", [100] * n))
        got.append(list(out[CLAP_PROB: CLAP_PROB + n]))
        nc = out[NCELLS]
        want.append(v["cells"])
        got.append(list(struct.unpack_from(f"<{nc}h", out, CELLS)))
        if got != want:
            names = [f"{l}.{f}" for l in ("dum", "tak") for f in "whogpr"] + ["clap", "clap_prob", "cells"]
            first = next(i for i in range(len(want)) if got[i] != want[i])
            bad.append((k, v["p"]["coupling"], names[first], got[first][:16], want[first][:16]))
    return gold, bad, deepest


gold, bad, deepest = compare(GOLD)
check(f"gen_eval on ARM matches the reference engine v28 on all {len(gold)} golden vectors "
      f"(every array, both lanes, clap, cells)", not bad, bad[:3])
gold51, bad51, deep51 = compare(GOLD51)
deepest = max(deepest, deep51)
check(f"v51 (Call & Answer, coupling 6, and the other six again): all {len(gold51)} vectors match, clap chance too",
      not bad51, bad51[:3])
check("gen_eval runs nothing in bank 1's cave (no memset / memcpy there)", not outside,
      [hex(a) for a in sorted(set(outside))[:5]])
check(f"gen_eval's stack at its deepest: {deepest} bytes (budget 1024)", deepest <= 1024, deepest)
print(f"{fails} failed")
sys.exit(1 if fails else 0)
