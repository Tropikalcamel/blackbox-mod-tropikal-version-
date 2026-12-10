"""Stage 2a (src/scales.h): the scale table grows from stock's 24 slots to 106 in SDRAM (33 up to SCL 2b), and stock's three searches
of the table are rewritten in place to read it (patches/seqmod.py).

Runs, in the patched sequencer image: stock's builder + scales_init (the startup table), the Scale setting's list,
stock's rewritten FUN_0806e8e0 / FUN_0806e930 and the Scale notification's search at 0x080ada1e (from there to
0x080ada46), and scales2.c's scales_poll (bank 2) against a stubbed settings read.
SCL 2c: also the Scale setting's list in the real registry, swapped from bank 1's 33 names to the 106 of
keys_scales.inc, held against testdata/keys_scales.csv (the names Roi approved and the notes from Allami's files).
NOT run: the unit; master_alloc clearing the magic at boot (only its clear list is read, from master.c); the Keys
page drawing the new names (see the emulator pictures); how long names fit the Scale row.
"""
import csv
import re
import struct
import sys

from unicorn import UC_HOOK_MEM_WRITE
from unicorn.arm_const import UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_SP

from emu import STACK, Emu

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


DATA_SRC, DATA_LEN = 0x080F1D80, 0xF8
SDRAM, KEY = 0xC0000000, 0x5052534D
TABLE = SDRAM + 0x56800 + 0x49c10                        # struct scales: magic, user, spare, then 106 x 0x1c
SLOT = lambda i: TABLE + 8 + i * 0x1C
STOCK = lambda i: 0x24015A38 + i * 0x1C
OUT = 0x24079000
N = 106
LIST = list(csv.DictReader(open("testdata/keys_scales.csv")))

e = Emu(IMG, "out/cave.elf")
img = open(IMG, "rb").read()
word = lambda a: struct.unpack_from("<I", img, a - 0x08040000)[0]
e.uc.mem_write(0x24000000, img[DATA_SRC - 0x08040000: DATA_SRC - 0x08040000 + DATA_LEN])
for a in (0x38800000, 0x58024000):
    e.uc.mem_map(a, 0x1000)
e.uc.mem_map(SDRAM, 0xB0000)
e.w32(0x38800F70, SDRAM)                                 # master.c's PRISM_MEM / PRISM_CHECK: master_block() = SDRAM
e.w32(0x38800F74, SDRAM ^ KEY)
e.w32(0x2400008C, 0x24060000)
e.w32(0x24000088, 0x24078000)
e.call(word(0x080CAB64), count=50_000_000)              # stock's builder + scales_init

REG = word(0x08097820)
e.call(0x0808C158, REG, count=200_000_000)               # the setting registry, as the app's init builds it
PARAM = (e.r32(0x2401F4FC) & 0xFFFFFFFF) + 0x89 * 0x1C
count = lambda: e.r32(PARAM + 0xC)
names = lambda: [e.cstr(e.r32((e.r32(PARAM + 8) & 0xFFFFFFFF) + 4 * i) & 0xFFFFFFFF) for i in range(count())]
NAMES = [r["name"] for r in LIST]
check("bank 1's list, what shows without bank 2: 33 names, the same as the first 33 of the 106", names() == NAMES[:33], names())

setting = {0x111: 0}
e.stub(0x08093E9C, value=None, fn=lambda: e.uc.reg_write(UC_ARM_REG_R0, setting.get(e.arg(1), 0)))
# stub() returns with value=None: R0 as the fn left it


def find(id_):
    e.call(0x0806E930, OUT, id_)
    return e.r32(OUT) & 0xFFFFFFFF


def notes(at):
    return list(e.uc.mem_read(at + 1, e.r8(at + 0x10)))


# the patches
check("the Scale setting's count is 33 (movs r3, #0x21 at 0x0808ceb4)", img[0x0808CEB4 - 0x08040000] == 0x21)
for at in (0x0806E8E0, 0x0806E930, 0x080ADA1E):
    check(f"{at:#x}: rewritten (no longer the stock loop over 0x18 slots)",
          b"\x18\x2b" not in img[at - 0x08040000: at - 0x08040000 + 0x28] and b"\x18\x29" not in img[at - 0x08040000: at - 0x08040000 + 0x28])

# before scales2.c has built the copy: stock's table, stock's fallback
check("no copy yet: id 3 is stock's slot 2 (Major Pent)", find(3) == STOCK(2), hex(find(3)))
check("no copy yet: id 25 (Nahawand) is not there, slot 0 (Chromatic) as stock answers", find(25) == STOCK(0), hex(find(25)))
check("no copy yet: id 24 is stock's 24th slot, scales_init's Rast (2a.3: was User)", find(24) == STOCK(23)
      and notes(STOCK(23)) == [0, 2, 4, 5, 7, 9, 10, 11] and e.cstr(STOCK(23) + 0x14) == "RAST", notes(STOCK(23)))

# scales_poll builds it
e.call("scales_poll", 0, count=5_000_000)
check("no memory: nothing built, the list stays at 33", count() == 33)
order = []                                               # the table's magic, the list's names, its count: as written
SPY = {TABLE: "magic", PARAM + 8: "names", PARAM + 0xC: "count"}
spy = e.uc.hook_add(UC_HOOK_MEM_WRITE, lambda _u, _a, at, _s, _v, _d: order.append(SPY[at]) if at in SPY else None)
e.call("scales_poll", SDRAM, count=5_000_000)
e.uc.hook_del(spy)
check("built in a safe order: the table, then the names, then the count", order == ["magic", "names", "count"], order)
check("the Scale setting lists the 106 names Roi approved, in the saved order", names() == NAMES, names())
check("no name twice, at most 15 characters in the pop-up (13 + \" D\" for the tuned names to come)",
      len(set(NAMES)) == N and max(map(len, NAMES)) <= 15 and max(len(n) for n in NAMES[33:]) <= 13, max(NAMES, key=len))
before = bytes(e.uc.mem_read(TABLE, 8 + N * 0x1C)), e.r32(PARAM + 8), count()
e.call("scales_poll", SDRAM, count=5_000_000)
check("the next frame changes nothing", before == (bytes(e.uc.mem_read(TABLE, 8 + N * 0x1C)), e.r32(PARAM + 8), count()))
e.w32(PARAM + 0xC, 23)
e.call("scales_poll", SDRAM, count=5_000_000)
check("a list that is not bank 1's 33 (an image without the sequencer) is left alone", count() == 23)
e.w32(PARAM + 0xC, N)
check("built: magic SCL1", e.r32(TABLE) == 0x314C4353, hex(e.r32(TABLE)))
check("slots 0 .. 22: stock's bytes (Hijaz Kar's tag included)",
      all(bytes(e.uc.mem_read(SLOT(i), 0x1C)) == bytes(e.uc.mem_read(STOCK(i), 0x1C)) for i in range(23)))
check("ids 1 .. 106 in order", [e.r8(SLOT(i)) for i in range(N)] == list(range(1, N + 1)))
check("the table ends inside its 0xc00 bytes, nothing written past it", SLOT(N) <= TABLE + 0xC00 and not any(e.uc.mem_read(SLOT(N), 0x40)))
check("User (slot 32; Roi 2026-12-08): Major while the setting is 0", notes(SLOT(32)) == [0, 2, 4, 5, 7, 9, 11] and e.cstr(SLOT(32) + 0x14) == "USER")
MAQAM = [("RAST", [0, 2, 4, 5, 7, 9, 10, 11]), ("NAHW", [0, 2, 3, 5, 7, 8, 10, 11]), ("BAYT", [0, 2, 3, 5, 7, 8, 9, 10]),
         ("BSHR", [0, 2, 3, 5, 6, 9, 10]), ("SABA", [0, 2, 3, 4, 7, 8, 10]), ("HJAZ", [0, 1, 4, 5, 7, 8, 10]),
         ("NKRZ", [0, 2, 3, 6, 7, 9, 10]), ("HUZM", [0, 1, 3, 4, 7, 8, 10]), ("SUZN", [0, 2, 4, 5, 7, 8, 11])]
got = [(e.cstr(SLOT(23 + k) + 0x14), notes(SLOT(23 + k))) for k in range(9)]
check("slots 23 .. 31: the maqamat as Roi listed them (plan doc 2a)", got == MAQAM, got)
check("unused offsets past each count are 0", all(e.r8(SLOT(23 + k) + 1 + len(m[1])) == 0 for k, m in enumerate(MAQAM)))

new = [(e.cstr(SLOT(i) + 0x14), notes(SLOT(i))) for i in range(33, N)]
want = [(r["header"], [int(x) for x in r["notes"].split()]) for r in LIST[33:]]
check("slots 33 .. 105: Allami's maqamat, each its header tag and its notes", new == want, [x for x in zip(new, want) if x[0] != x[1]][:3])
check("... every one starts on its tonic, rises, and stays inside the octave",
      all(n[0] == 0 and n == sorted(set(n)) and n[-1] < 12 and 7 <= len(n) <= 10 for _, n in new))
check("... unused offsets and the byte after the tag are 0", all(not any(e.uc.mem_read(SLOT(i) + 1 + len(notes(SLOT(i))), 12 - len(notes(SLOT(i)))))
      and e.r8(SLOT(i) + 0x18) == 0 for i in range(33, N)))
# the 18 maqamat on a half-flat tonic: NOT every interval rounded up (Segah would be 0 2 4 6 7 9 11)
by = {r["name"]: n for r, (_, n) in zip(LIST[33:], new)}
check("Segah E F G A B (B flat) C D: 0 1 3 5 6 7 8 10; Iraq B C D E F G A: 0 1 3 5 6 8 10",
      by["Segah"] == [0, 1, 3, 5, 6, 7, 8, 10] and by["Iraq"] == [0, 1, 3, 5, 6, 8, 10], (by["Segah"], by["Iraq"]))
tags = [e.cstr(SLOT(i) + 0x14) for i in range(N)]
check("106 header tags, none twice, at most 4 letters", len(set(tags)) == N and all(1 <= len(t) <= 4 for t in tags), tags)

# stock's searches now read the copy
check("FUN_0806e930: id 25 is Nahawand in the copy", find(25) == SLOT(24), hex(find(25)))
check("FUN_0806e930: id 32 is Suznak", find(32) == SLOT(31))
check("FUN_0806e930: id 33 is User", find(33) == SLOT(32) and e.cstr(SLOT(32) + 0x14) == "USER")
check("FUN_0806e930: ids 34 and 106 are the first and the last new maqam", (find(34), find(106)) == (SLOT(33), SLOT(105)))
check("FUN_0806e930: id 107 (none) answers slot 0 of the copy", find(107) == SLOT(0))
e.w32(OUT + 4, 0)
e.call(0x0806E8E0, OUT)
check("FUN_0806e8e0: id 1 (Chromatic) of the copy, then 0x50000", (e.r32(OUT) & 0xFFFFFFFF, e.r32(OUT + 4)) == (SLOT(0), 0x50000))


def notify(id_):
    """the Scale notification's search, run from 0x080ada1e to 0x080ada46: what goes to the tag widget"""
    seen = []
    e.stub(0x080A3DEC, fn=lambda: seen.append((e.arg(0) & 0xFFFFFFFF, e.arg(1) & 0xFFFFFFFF)))
    e.uc.reg_write(UC_ARM_REG_SP, STACK)
    e.uc.reg_write(UC_ARM_REG_R4, 0x24070000)
    e.uc.reg_write(UC_ARM_REG_R5, id_)
    e.uc.emu_start(0x080ADA1E | 1, 0x080ADA46, count=200_000)
    return e.uc.reg_read(UC_ARM_REG_PC), seen


pc, seen = notify(28)
check("notification, id 28: Saba's tag to the widget at r4 + 0x4074, then on at 0x080ada46",
      pc == 0x080ADA46 and seen == [(0x24070000 + 0x4074, SLOT(27) + 0x14)] and e.cstr(seen[0][1]) == "SABA", (hex(pc), seen))
pc, seen = notify(106)
check("notification, id 106: the last tag, ZANG", pc == 0x080ADA46 and len(seen) == 1 and e.cstr(seen[0][1]) == "ZANG", seen)
pc, seen = notify(107)
check("notification, id 107 (none): no tag update, on at 0x080ada46 (stock skips it the same way)", pc == 0x080ADA46 and seen == [])

# the User slot follows the setting
for mask, want in ((0x5B3, [0, 1, 4, 5, 7, 8, 10]), (0x0FE, [0, 1, 2, 3, 4, 5, 6, 7]), (0xFFF, list(range(12))),
                   (0x081, [0, 7]), (0, [0, 2, 4, 5, 7, 9, 11])):
    setting[0x111] = mask
    e.call("scales_poll", SDRAM, count=5_000_000)
    check(f"User follows userscale {mask:#05x} (tonic always in, 0 = Major)", notes(SLOT(32)) == want
          and all(e.r8(SLOT(32) + 1 + i) == 0 for i in range(len(want), 12)), notes(SLOT(32)))
check("the new slots are untouched by the User updates", new == [(e.cstr(SLOT(i) + 0x14), notes(SLOT(i))) for i in range(33, N)])
check("the copy's other slots are untouched by the User updates", got == [(e.cstr(SLOT(23 + k) + 0x14), notes(SLOT(23 + k))) for k in range(9)])

# without the copy again (a boot before the first frame): back to stock
e.w32(TABLE, 0)
check("magic cleared: id 25 answers stock's slot 0 again", find(25) == STOCK(0))
check("master_alloc clears the table's magic at boot (its clear list holds 0x56800 + 0x49c10)",
      "0x56800u + 0x49c10u" in open("src/master.c").read())
check("build.sh: a change to keys_scales.inc changes bank 2's id (the card loader rewrites it)",
      re.search(r"B2_ID=.*src/keys_scales\.inc", open("build.sh", encoding="utf-8").read()) is not None)

print(f"{fails} failed")
sys.exit(1 if fails else 0)
