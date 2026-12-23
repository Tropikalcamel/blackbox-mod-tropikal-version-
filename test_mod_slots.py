"""A pad's twelve modulation routes, and the one of them that is ours.

The bug this guards: a cell holds 12 routes and stock's setter 0x08094a98 drops the 13th. env2_defaults gives every pad one
(Env 2 to Cutoff, amount 0), and a project load runs a pad's defaults twice (0x08095986), so each loaded pad had two and a
pad with 12 routes of its own came back with 10. Now env2_defaults adds the route only where Env 2 is on no Cutoff slot, and
mod_set_full (env2.c, from the hook @0x08094b4c) lets a new route take the place of the default one when all 12 are in use.

What is real here: the setter, the defaults, the preset loader 0x08096ad8 and our writer (test_savexml.py's Rig), the cell
type change 0x0809d308. Stock's own 3.1.9 image, in another emulator, says what the setter did before the mod.
Not covered: the screens that edit routes, and the audio engine reading a table while the setter writes it.
The last checks put stock's instructions back at the hook (emulator only) and must see the bug.

    python3 test_mod_slots.py
"""
import os
import random
import struct
import sys

os.chdir(os.path.dirname(os.path.abspath(__file__)))
os.environ["BANK2_NEW"] = "1"                 # the payload this build linked: the code under test goes with it
from unicorn import UC_HOOK_CODE  # noqa: E402
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R4,  # noqa: E402
                               UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7, UC_ARM_REG_R8, UC_ARM_REG_R9, UC_ARM_REG_R10,
                               UC_ARM_REG_R11, UC_ARM_REG_SP)

from emu import RET, STACK, Emu  # noqa: E402

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
SETTER, HOOK, STOCK_CODE = 0x08094A98, 0x08094B4C, bytes.fromhex("0b2800d9")
CUTOFF, ENV2, FULL = 0xC8, 2, 12
SAMPLE, EMPTY = 3, 0x4C                       # cell types: a pad with a sample, a pad without
APP = 0x24020088
DEFAULT = (CUTOFF, ENV2, 0, 0)                # a route here: (destination, source, slot, amount)
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  [{detail}]"))
    fails += 0 if ok else 1


def pack(r):
    dest, src, slot, amount = r
    return struct.pack("<iHHh", amount, src, dest, slot)


def is_default(r):
    return r[0] == CUTOFF and r[1] == ENV2 and r[3] == 0


# ---- the setter by itself ----
CELL, TABLE, REC = 0x24074000, 0x24074100, 0x24075000
GUARD = 48                                    # bytes watched before and after the twelve
KEEP = {UC_ARM_REG_R4: 0x44440004, UC_ARM_REG_R5: 0x55550005, UC_ARM_REG_R6: 0x66660006, UC_ARM_REG_R7: 0x77770007,
        UC_ARM_REG_R8: 0x88880008, UC_ARM_REG_R9: 0x99990009, UC_ARM_REG_R10: 0xAAAA000A, UC_ARM_REG_R11: 0xBBBB000B}
broken = []                                   # calls that did not keep the caller's registers


def fill(em, rs):
    em.uc.mem_write(TABLE - GUARD, b"\xA5" * (GUARD * 2 + 12 * FULL))
    for k, r in enumerate(rs):
        em.uc.mem_write(TABLE + 12 * k, pack(r))
    em.uc.mem_write(CELL, bytes(0x30))
    em.w32(CELL + 0x10, TABLE)
    em.uc.mem_write(CELL + 0x14, struct.pack("<H", len(rs)))


def put(em, r):
    """One route through the setter. -> (count, the table with its surroundings)"""
    em.uc.mem_write(REC, pack(r) + b"\xEE\xEE")
    for reg, v in KEEP.items():
        em.uc.reg_write(reg, v)
    em.uc.reg_write(UC_ARM_REG_R0, CELL)
    em.uc.reg_write(UC_ARM_REG_R1, REC)
    em.uc.reg_write(UC_ARM_REG_SP, STACK)
    em.uc.reg_write(UC_ARM_REG_LR, RET | 1)
    em.uc.emu_start(SETTER | 1, RET, count=2000)
    if em.uc.reg_read(UC_ARM_REG_PC) != RET or em.uc.reg_read(UC_ARM_REG_SP) != STACK or \
            any(em.uc.reg_read(reg) != v for reg, v in KEEP.items()):
        broken.append(r)
    return state(em)


def state(em):
    return em.r16(CELL + 0x14), bytes(em.uc.mem_read(TABLE - GUARD, GUARD * 2 + 12 * FULL))


def listed(st):
    out = []
    for k in range(st[0]):
        amount, src, dest, slot = struct.unpack_from("<iHHh", st[1], GUARD + 12 * k)
        out.append((dest, src, slot, amount))
    return out


e = Emu(IMG, "out/cave.elf")                                          # both with the alignment check on
old = Emu("firmware/BLACKBOX-3.1.9.bin", "out/cave.elf")              # the elf only names symbols: none is called in it
check("the image has the hook, stock had cmp r0, #11 / bls there",
      bytes(e.uc.mem_read(HOOK, 4)) != STOCK_CODE == bytes(old.uc.mem_read(HOOK, 4)))
own = [(4 + k // 3, 4 + k % 2, k % 3, 100 + k) for k in range(13)]    # thirteen routes, none to Cutoff


def both(rs, r):
    fill(e, rs)
    fill(old, rs)
    return put(e, r), put(old, r)


bad = []
for n in range(FULL):
    a, b = both(own[:n], own[12])
    if a != b or listed(a) != own[:n] + [own[12]]:
        bad.append((n, listed(a)))
check("append with 0 to 11 routes there: as stock, byte for byte", not bad, bad[:2])
bad = []
for full in (own[:12], own[:11] + [DEFAULT], [DEFAULT] + own[:11]):
    for k in range(FULL):
        dest, _, slot, _ = full[k]
        for r in ((dest, 9, slot, -777), (dest, 0, slot, 0)):         # a new source and amount; source 0 takes it out
            a, b = both(full, r)
            want = full[:k] + ([r] if r[1] else []) + full[k + 1:]
            if a != b or listed(a) != want:
                bad.append((k, r, listed(a)))
    a, b = both(full, (300, 0, 0, 0))
    if a != b or listed(a) != full:
        bad.append(("nothing to take out", listed(a)))
check("all 12 in use, update in place and removal: as stock, whether or not the default is among them", not bad, bad[:2])
near = [(CUTOFF, ENV2, 0, 1), (CUTOFF, ENV2, 1, -1), (CUTOFF, ENV2, 2, 0x10000), (CUTOFF, 3, 0, 0), (CUTOFF + 1, ENV2, 0, 0),
        (CUTOFF, 0x8002, 1, 0), (CUTOFF + 0x100, ENV2, 0, 0), (ENV2, CUTOFF, 0, 0), (CUTOFF, 0x102, 0, 0)]
bad = []
for r in [own[11]] + near:
    for k in (0, 5, 11):
        full = own[:k] + [r] + own[k:11]
        fill(e, full)
        was = state(e)
        a, b = both(full, own[12])
        if not a == b == was:
            bad.append((r, k, listed(a)))
check("a 13th with no default there is dropped, not a byte changed; a route that only resembles the default stays", not bad, bad[:2])
bad = []
for slot in range(3):
    for k in range(FULL):
        full = own[:k] + [(CUTOFF, ENV2, slot, 0)] + own[k:11]
        a, b = both(full, own[12])
        want = own[:k] + [own[12]] + own[k:11]
        if listed(a) != want or a[1][:GUARD] != b"\xA5" * GUARD or a[1][-GUARD:] != b"\xA5" * GUARD or listed(b) != full:
            bad.append((slot, k, listed(a)))
check("a 13th with the default there takes its place, in every position and slot (stock dropped it)", not bad, bad[:2])
rng = random.Random(1)
bad, replaced = [], 0
for _ in range(60):
    model = []
    fill(e, [])
    fill(old, [])
    same = True                                                       # until our setter does what stock's does not
    for _ in range(40):
        r = (rng.choice((CUTOFF, 4, 17, 92, 98, 420)), rng.choice((0, ENV2, ENV2, 4, 13)), rng.randrange(3), rng.choice((0, 0, 250, -1000)))
        a, b = put(e, r), put(old, r)
        at = [k for k, m in enumerate(model) if (m[0], m[2]) == (r[0], r[2])]
        ours = [k for k, m in enumerate(model) if is_default(m)]
        if at:
            model[at[0]:at[0] + 1] = [r] if r[1] else []
        elif r[1] and len(model) < FULL:
            model.append(r)
        elif r[1] and ours:
            model[ours[0]] = r
            same, replaced = False, replaced + 1
        if listed(a) != model or (same and a != b):
            bad.append((r, listed(a), model))
check("2400 random changes: the routes are what they should be, and stock's until a default is replaced",
      not bad and replaced > 5, (replaced, bad[:1]))
fill(e, own[:3])
e.w32(CELL + 0x10, 0)
check("a store without a route table is left alone", put(e, own[5])[0] == 3)
check("r4 to r11 and sp are the caller's again after every call", not broken, broken[:3])


# ---- the defaults by themselves ----
def after_defaults(rs):
    """env2_defaults on a cell that has these routes; its settings go nowhere (a store of capacity 0)."""
    fill(e, rs)
    e.call("env2_defaults", CELL)
    return listed(state(e))


bad = []
for rs, more in (([], [DEFAULT]), ([DEFAULT], []), (own[:11], [DEFAULT]), (own[:12], []),
                 ([(CUTOFF, 4, 0, 5)], [(CUTOFF, ENV2, 1, 0)]), ([(CUTOFF, 4, 0, 5), (CUTOFF, 4, 1, 5)], [(CUTOFF, ENV2, 2, 0)]),
                 ([(CUTOFF, 4, k, 5) for k in range(3)], []), *(([(CUTOFF, ENV2, k, 400)], []) for k in range(3)),
                 ([(CUTOFF, ENV2, 2, 0)], [])):
    if after_defaults(rs) != rs + more:
        bad.append((rs, after_defaults(rs)))
check("env2_defaults adds its route once, on the first free Cutoff slot, and never next to an Env 2 that is there", not bad, bad)

# ---- projects, through the real loader ----
_sav = open("test_savexml.py", encoding="utf-8").read()
_end = _sav.find("# ---------------------------------------------------------------------------------------------- a heavy project")
if _end < 0:
    sys.exit("FAIL test_savexml.py has no 'a heavy project' section: its Rig cannot be found")
sav = {"__name__": "rig"}
exec(compile(_sav[:_end], "test_savexml.py", "exec"), sav)
sav["IMAGE"] = IMG
sav["Emu"] = lambda image, elf: Emu(image, elf, align_check=False)    # for speed: what the setter needs is watched below
rig = sav["Rig"](heap=0x2000000)
p, DATA, TEXT = rig.e, sav["DATA"], 0x24031000
p.stubs.pop(sav["STAMP"])                    # the Rig's watchdog record: slow, and not looked at here
unaligned, sets = [], [0]


def watch(uc, *_):
    sets[0] += 1
    cell, rec = uc.reg_read(UC_ARM_REG_R0), uc.reg_read(UC_ARM_REG_R1)
    if (rec | p.r32(cell + 0x10) & 0xFFFFFFFF) & 3:
        unaligned.append((hex(cell), hex(rec)))


p.uc.hook_add(UC_HOOK_CODE, watch, begin=SETTER, end=SETTER)


def code_of(fn, name):
    p.uc.mem_write(TEXT, name.encode() + b"\0")
    return rig.call(fn, TEXT) & 0xFFFF


NAMES = ("gaindb", "panpos", "pitch", "res", "dualfilcutoff", "samstart", "lforate")
SOURCES = ("lfo1", "velocity", "key", "env2")
DEST = {n: code_of(0x0808E368, n) for n in NAMES}
SRC = {n: code_of(0x0808E3F4, n) for n in SOURCES}
check("the names in the file: Cutoff is 0xc8, Env 2 is source 2, the others are all different",
      DEST["dualfilcutoff"] == CUTOFF and SRC["env2"] == ENV2 and len(set(DEST.values()) - {0}) == len(NAMES) and
      len(set(SRC.values()) - {0}) == len(SOURCES), (DEST, SRC))
CUT = "dualfilcutoff"
MINE = [(NAMES[k // 3], SOURCES[k % 3], k % 3, 111 * k - 500) for k in range(12)]             # gaindb .. res, slots 0..2
CUTS = [(CUT, s, k, 300 + k) for k, s in enumerate(("lfo1", "velocity", "key"))]
ZERO = [(CUT, "env2", k, 0) for k in range(2)]
# name: (the routes in the file, how many zero Env 2 -> Cutoff routes the pad has after a load; None: not looked at)
CASES = {
    "12 of its own": (MINE, 0),
    "12 of its own, Cutoff slots 0..2 among them": (CUTS + MINE[:9], 0),
    "12 of its own, the Cutoff ones last": (MINE[:9] + CUTS, 0),
    "11 of its own": (MINE[:11], 1),
    "11 of its own and the default last": (MINE[:11] + ZERO[:1], 1),
    "none": ([], 1),
    "the doubled default of an old file and 10 of its own": (ZERO + MINE[:10], None),
    "Env 2 to Cutoff slot 0 at 40 %": ([(CUT, "env2", 0, 400)], 0),
    # the default is made before the file is read, so it is in slot 0 already: accepted, at 0 it does nothing and it gives
    # way when the pad is full (LXR 0k and before did the same). It must stay at one through every save and load
    "Env 2 to Cutoff slot 1 at 40 %": ([(CUT, "env2", 1, 400)], 1),
    "Env 2 to Cutoff slot 2 at -40 % and 11 more": ([(CUT, "env2", 2, -400)] + MINE[:11], 0),
}
KINDS = (("sample", "\\Kits\\Kick.wav", "a sample pad"), ("samtempl", "", "a pad without a sample"))
at = {}
for n, (name, k) in enumerate((name, k) for k in range(2) for name in CASES):
    at[name, k] = (n // 5, n % 5)


def source_xml(rs):
    return "".join(f'<modsource dest="{d}" src="{s}" slot="{k}" amount="{a}"/>' for d, s, k, a in rs)


OTHER = [(d, s, k, a + 7) for d, s, k, a in MINE]                     # a sequence's and an effect's twelve
HEAD, TAIL = '<?xml version="1.0" encoding="UTF-8"?>\n<document><session version="2">', "</session></document>"
xml = []
for (name, k), (row, col) in at.items():
    kind, wav, _ = KINDS[k]
    xml.append(f'<cell row="{row}" column="{col}" layer="0" filename="{wav}" type="{kind}"><params gaindb="-300"/>'
               f"{source_xml(CASES[name][0])}</cell>")
xml.append(f'<cell row="0" column="0" layer="1" seqsublayer="0" name="S" type="noteseq"><params/>{source_xml(OTHER)}<sequence></sequence></cell>')
xml.append(f'<cell row="0" layer="3" type="delay"><params/>{source_xml(OTHER)}</cell>')
XML = (HEAD + "".join(xml) + TAIL).encode()


def coded(rs):
    return sorted((DEST[d], SRC[s], k, a) for d, s, k, a in rs)


def routes(cell):
    ptr = p.r32(cell + 0x10) & 0xFFFFFFFF
    got = [struct.unpack("<iHHh", bytes(p.uc.mem_read(ptr + 12 * k, 10))) for k in range(p.r16(cell + 0x14))]
    return [(dest, src, slot, amount) for amount, src, dest, slot in got]


def pad_at(row, col):
    return DATA + row * 0xF0 + col * 0x30


def lost(name, k):
    """What of a case is not as it should be on its pad: (routes of its own missing or changed, zero defaults)."""
    got = routes(pad_at(*at[name, k]))
    want = coded(r for r in CASES[name][0] if r not in ZERO)
    mine = sorted(r for r in got if not is_default(r))
    zeros = [r for r in got if is_default(r)]
    n = CASES[name][1]
    return ([] if mine == want else [f"has {len(mine)} of {len(want)}", sorted(set(want) - set(mine)), "extra", sorted(set(mine) - set(want))]), \
        ([] if n is None or len(zeros) == n else [f"{len(zeros)} zero defaults, not {n}", zeros])


results, others = {}, []
file = XML
for turn in ("loaded", "saved and loaded", "saved and loaded twice"):
    if turn != "loaded":
        was = file
        code, file, _, _ = rig.save(p.sym["savexml"])
        assert code == 1 and file.count(b"<modsource") > 150
        if file == was:                                               # the same file again: it loads as it just did
            break
    assert rig.load(file) == 1
    for key in at:
        a, b = lost(*key)
        results.setdefault(key, ([], []))
        if a:
            results[key][0].append((turn, a))
        if b:
            results[key][1].append((turn, b))
    for what, cell in (("the sequence", DATA + 0x3C0), ("the delay", DATA + 0x1780)):
        if sorted(routes(cell)) != coded(OTHER):
            others.append((turn, what, routes(cell)))
for (name, k), (a, b) in results.items():
    check(f"{KINDS[k][2]}, {name}: every route of its own is there, loaded and after two saves", not a, a[:1])
    if CASES[name][1] is not None:
        check(f"... and {'one default' if CASES[name][1] else 'no zero Env 2 route to Cutoff beside them'}", not b, b[:1])
check("a sequence and an effect keep their twelve too", not others, others[:1])
check("the loader hands the setter aligned routes and tables (ldrd / strd fault on others)", not unaligned and sets[0] > 500,
      (sets[0], unaligned[:3]))

# ---- a sample loaded, a sample removed ----
SCRATCH = APP + 0x8DA8                        # the app's copy of the old cell
p.uc.mem_write(SCRATCH, bytes(0x30))
rig.call(0x08093E30, SCRATCH)                                         # its constructor @0x080975ae
rig.call(0x08046018, SCRATCH + 0x18)
rig.call(0x08093C76, SCRATCH + 0x28)
rig.call(0x08093C7C, SCRATCH + 0x28)                                  # and its init @0x0809a13a
rig.call(0x0804604A, SCRATCH + 0x18)
rig.call(0x08046034, SCRATCH + 0x18)
p.w32(TEXT, EMPTY)
rig.call(0x08094A1C, SCRATCH, TEXT)
for name in ("12 of its own", "12 of its own, Cutoff slots 0..2 among them", "11 of its own", "none",
             "Env 2 to Cutoff slot 0 at 40 %"):
    bad = []
    for k, kinds in ((0, (EMPTY, SAMPLE)), (1, (SAMPLE, EMPTY))):
        for kind in kinds:
            rig.call(0x0809D308, APP, kind, pad_at(*at[name, k]))
            a, b = lost(name, k)
            if a or b:
                bad.append((KINDS[k][2], hex(kind), a, b))
    check(f"the cell type changed there and back, {name}: as before", not bad, bad[:2])

# ---- the test bites: stock's two instructions back at the hook, in emulator memory only ----
p.uc.mem_write(HOOK, STOCK_CODE)
p.uc.ctl_remove_cache(HOOK & ~0xFFF, (HOOK & ~0xFFF) + 0x1000)
TWELVE = "12 of its own"
few = [xml[list(at).index((TWELVE, k))] for k in range(2)]
assert rig.load((HEAD + "".join(few) + TAIL).encode()) == 1
got = [lost(TWELVE, k)[0] for k in range(2)]
check("without the hook a pad with twelve of its own loses one on a load, on both kinds of pad",
      all(g[:1] == ["has 11 of 12"] for g in got), got)

print("ALL PASS" if not fails else f"{fails} FAILED")
sys.exit(1 if fails else 0)
