"""Shared registry check: a build may only use setting ids and hook sites that registry/ids.csv and registry/hooks.csv
list for its line (LXR or GEN). Written 2026-12-29.

    python3 test_registry.py [--line GEN] [--root WORKTREE] [--reg REGISTRY_DIR]
The line comes from registry/line.txt (LXR or GEN) when --line is not given, so check.sh can run it plain.

Fails when: the build registers an id that is not in ids.csv for its line; an id has another xml name than the list says;
an id is in the 'never' list (unless the list already records it for this line); a hook site in patch_targets.txt is not in
hooks.csv for this line, or points to another function.
Real code run: the five registration hooks in out/cave.elf. Every stock function returns at once (no stock image needed).
NOT checked: ids used without being registered, byte edits of stock (patches/*.py), SDRAM (test_layout.py), sound, screens.
Needs: unicorn. Reads out/cave.elf and patch_targets.txt, writes nothing.
"""
import argparse
import csv
import os
import struct
import sys

from unicorn import UC_ARCH_ARM, UC_HOOK_CODE, UC_MODE_MCLASS, UC_MODE_THUMB, Uc, UcError
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP,
                               UC_CPU_ARM_CORTEX_M7)

HERE = os.path.dirname(os.path.abspath(__file__))
REPLACED = {0xB4, 0x10E, 0xF1, 0x197, 0x198}            # stock's own ids, registered by our hooks on purpose
REG_LIST, REG_NUM, REG_3 = 0x0808C0D8, 0x0808C12C, 0x0808C102


def elf(path):
    d = open(path, "rb").read()
    phoff, shoff = struct.unpack_from("<2I", d, 28)
    phn, shes, shn = struct.unpack_from("<H", d, 44)[0], *struct.unpack_from("<2H", d, 46)
    seg, sym = [], {}
    for i in range(phn):
        t, off, va, _pa, fsz = struct.unpack_from("<5I", d, phoff + 32 * i)
        if t == 1 and fsz:
            seg.append((va, d[off:off + fsz]))
    sh = [struct.unpack_from("<10I", d, shoff + shes * i) for i in range(shn)]
    for s in sh:
        if s[1] == 2:
            st = sh[s[6]][4]
            for k in range(s[4], s[4] + s[5], 16):
                n, v = struct.unpack_from("<2I", d, k)
                sym[d[st + n:d.index(b"\0", st + n)].decode()] = v
    return seg, sym


def registered(path):
    """{id: xml name} the build registers."""
    seg, sym = elf(path)
    uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
    uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M7)
    uc.mem_map(0x08000000, 0x400000)
    uc.mem_write(0x08040000, b"\x70\x47" * (0xB1000 // 2))         # bx lr: stock is not here
    for va, b in seg:
        uc.mem_write(va, b)
    for a, n in ((0x20000000, 0x20000), (0x24000000, 0x80000), (0x30000000, 0x50000), (0x38000000, 0x10000), (0x38800000, 0x1000),
                 (0x40000000, 0x10000000), (0x58000000, 0x100000), (0xC0000000, 0x4000000), (0xE0000000, 0x100000)):
        uc.mem_map(a, n)
    uc.mem_write(0xE000ED88, struct.pack("<I", 0xF << 20))
    for k in ("b2_live", "b2_present"):
        uc.mem_write(sym[k] & ~1, b"\x01\x20\x70\x47")             # bank 2 is there
    out = {}

    def text(a):
        try:
            return bytes(uc.mem_read(a, 40)).split(b"\0")[0].decode("latin1")
        except UcError:
            return "?"

    def hook(u, at, _size, _user):
        if at in (REG_LIST, REG_NUM, REG_3):
            st = struct.unpack("<3I", u.mem_read(u.reg_read(UC_ARM_REG_SP), 12))
            out[u.reg_read(UC_ARM_REG_R1)] = text(st[1]) if at == REG_LIST else text(st[2]) if at == REG_NUM else ""

    uc.hook_add(UC_HOOK_CODE, hook, begin=0x0808C000, end=0x0808C200)
    T, N, X, SP = 0x24060000, 0x24061000, 0x24062000, 0x20018000
    uc.mem_write(X, b"x\0")
    uc.mem_write(N, struct.pack("<4I", X, X, X, X))
    for name, regs, stack in (("comp_register", (T, 0xB4, 1, X), (0, 1, X)), ("cond_register", (T, 0x10E, X, N), (4, X)),
                              ("interp_register", (T, 0xF1, X, N), (4, X)), ("munchi_register", (T, 0x197, X, N), (4, X)),
                              ("fx2_register", (T, 0x198, X, N), (4, X))):
        uc.mem_write(SP, struct.pack(f"<{len(stack)}I", *stack))
        for r, v in zip((UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3), regs):
            uc.reg_write(r, v)
        uc.reg_write(UC_ARM_REG_SP, SP)
        uc.reg_write(UC_ARM_REG_LR, 0x08000001)
        uc.emu_start(sym[name] | 1, 0x08000000, count=5_000_000)
        if uc.reg_read(UC_ARM_REG_SP) != SP:
            sys.exit(f"FAIL {name} did not return")
    return {i: n for i, n in out.items() if i not in REPLACED}


def hooks(path):
    out = {}
    for ln in open(path, encoding="utf-8"):
        p = ln.split()
        if len(p) == 4 and p[0] in ("normal", "seqmod"):
            out[int(p[1], 16)] = p[3]
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--line", choices=("LXR", "GEN"))
    ap.add_argument("--root", default=HERE)
    ap.add_argument("--reg", default=os.path.join(HERE, "registry"))
    a = ap.parse_args()
    if not os.path.isdir(a.reg):
        a.reg = HERE
    if not a.line:
        try:
            a.line = open(os.path.join(a.reg, "line.txt"), encoding="utf-8").read().strip()
        except OSError:
            a.line = ""
        if a.line not in ("LXR", "GEN"):
            sys.exit("FAIL registry/line.txt must say LXR or GEN")
    rows = {int(r["id"], 16): r for r in csv.DictReader(open(os.path.join(a.reg, "ids.csv"), encoding="utf-8"))}
    sites = {int(r["site"], 16): r for r in csv.DictReader(open(os.path.join(a.reg, "hooks.csv"), encoding="utf-8"))}
    fails = 0

    def check(name, bad):
        nonlocal fails
        print(("FAIL " if bad else "PASS ") + name + (f"  {bad}" if bad else ""))
        fails += bool(bad)

    ids = registered(os.path.join(a.root, "out", "cave.elf"))
    check("the build registered something (more than 100 ids)", [] if len(ids) > 100 else [len(ids)])
    listed = {i for i, r in rows.items() if r[a.line]}
    check(f"all {len(ids)} ids are listed for {a.line}", [f"{i:#x} {n}" for i, n in sorted(ids.items()) if i not in listed])
    check("each id has the xml name in the list",
          [f"{i:#x} {n}, list: {rows[i][a.line]}" for i, n in sorted(ids.items()) if i in listed and rows[i][a.line] != n])
    hk = hooks(os.path.join(a.root, "patch_targets.txt"))
    check("patch_targets.txt was read (more than 100 sites)", [] if len(hk) > 100 else [len(hk)])
    check(f"all {len(hk)} hook sites are listed for {a.line} with the same function",
          [f"{s:#010x} {f}, list: {sites.get(s, {}).get(a.line, '')!r}" for s, f in sorted(hk.items())
           if sites.get(s, {}).get(a.line) != f])
    print("ALL PASS" if not fails else f"{fails} FAILED")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
