"""The automation layer on a boot with leftover SDRAM (AUT 1b.1).

Why: AUT 1b restarted for ever on the unit (2026-12-31). The SDRAM is not cleared at power-on or by a reset, and the
pool's address (AUTO_PTR_OFFSET, struct dyn_state's tail) was in nobody's clear list, so the first audio block read
an address out of leftover bytes. The emulator's memory starts as zeros, so no other test saw it. This one fills the
permanent block with junk first, as the unit does.
Real firmware runs for: our master_alloc, auto_play_tick, auto_cc_flush, auto_grid_for, auto_page_tick's own guard
(auto_page_up), auto_pool_get, auto_pool_start, and all of duck_block's own work.
Stubbed: stock's block process, the settings read (all 0), the delay's line, the permanent allocator, the heap allocator.
NOT run: the unit; stock's start-up.
"""
import re
import struct
import sys

from emu import Emu

e = Emu("out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin", "out/cave.elf")
e.uc.mem_map(0xC0000000, 0x4000000)
for at in (0x38800000, 0x58024000, 0x50003000):
    e.uc.mem_map(at, 0x1000)
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  [{detail}]"))
    fails += not ok


def number(path, name):
    m = re.search(r"#define\s+%s\s+\(?(0x[0-9a-fA-F]+)u(?:\s*\+\s*(0x[0-9a-fA-F]+)u)?" % name, open(path, encoding="utf-8").read())
    return int(m.group(1), 16) + int(m.group(2) or "0", 16)


FIRST, END = 0x56800 + 0x37700, 0x56800 + int(re.search(r"DYN_END\s+\(DYN_ORIGIN \+ (0x[0-9a-f]+)u", open("src/dyn.h").read()).group(1), 16)
PTR = number("src/auto.h", "AUTO_PTR_OFFSET")
PERM = 0xC0100000
MEM = PERM - FIRST
e.stub(0x0806AA80, lambda: None)
e.stub(0x0804436C, lambda: None, value=PERM)


def boot(junk):
    """power on with every word of the permanent block set to junk, then the once-a-boot hook"""
    e.uc.mem_write(PERM, struct.pack("<I", junk) * ((END - FIRST) // 4))
    e.call("master_alloc", 0x24076000, 192000)
    e.meter_up()


def runs(fn, *args):
    try:
        e.call(fn, *args, count=2_000_000)
        return ""
    except Exception as x:                       # an unmapped read here is the fault that restarts the unit
        return str(x) or type(x).__name__


SEQ = 0x24060000
for junk in (0xA5A5A5A5, 0xFFFFFFFF, 0xDEADBEEF, 0xC1234560, 0xC3FFFFFC, 0x00000001):
    boot(junk)
    check(f"junk {junk:#010x}: the pool's address is 0 after the boot hook", e.r32(MEM + PTR) == 0, hex(e.r32(MEM + PTR) & 0xFFFFFFFF))
    for fn, args in (("auto_play_tick", (0x24040000, MEM)), ("auto_cc_flush", (MEM, 0x24070000)),
                     ("auto_grid_for", (MEM, SEQ, 960, 0))):
        bad = runs(fn, *args)
        check(f"junk {junk:#010x}: {fn} comes back on the first block", not bad, bad)
    bad = runs("auto_page_up", MEM)
    check(f"junk {junk:#010x}: no Automate screen is up", not bad and e.uc.reg_read(__import__("unicorn").arm_const.UC_ARM_REG_R0) == 0, bad)

# the whole audio hook, as the unit runs it: bank 2 live, settings all 0, every permanent byte junk before the boot
ENGINE = 0x2400A9C0
ran = []
e.stubs[0x08093E9C] = lambda: e.ret(0)                                  # every setting reads 0
e.stub(0x08053164, lambda: ran.append(1), value=0x1234)                 # stock's own block process
for junk in (0xA5A5A5A5, 0xDEADBEEF, 0xFFFFFFFF):
    boot(junk)
    ran.clear()
    bad = ""
    for n in range(20):
        e.w32(ENGINE, 1000 + 256 * n)
        bad = bad or runs("duck_block", ENGINE, 0x24070000, 0x24070800)
    e.call("b2_live")
    live2 = e.uc.reg_read(__import__("unicorn").arm_const.UC_ARM_REG_R0)
    check(f"junk {junk:#010x}: 20 audio blocks run from a cold boot with bank 2 live", not bad and len(ran) == 20 and live2 == 1, (bad, len(ran), live2))

# even with a bad address in the slot (something wrote over it) the audio task must not follow it
for junk in (0xDEADBEEF, 0x00000004, 0xC1234561, 0xC3FFFFFC, 0xC2000000):
    boot(0)
    e.w32(MEM + PTR, junk)
    for fn, args in (("auto_play_tick", (0x24040000, MEM)), ("auto_cc_flush", (MEM, 0x24070000))):
        bad = runs(fn, *args)
        check(f"a bad address {junk:#010x} in the slot: {fn} leaves it alone", not bad, bad)

# the heap block itself is leftover memory too, and the audio task may run the moment its address is visible
BLOCK = 0xC2000000
seen = []
e.stub(0x08044404, lambda: None, value=BLOCK)
boot(0xA5A5A5A5)
size = 0x4800
e.uc.mem_write(BLOCK, b"\xa5" * size)
e.w32(0x2400008C, 0xC0200000)
e.w32(0x24000088, 0xC3000000)


def shown(uc, access, addr, n, value, user):
    seen.append(struct.unpack("<IH", bytes(uc.mem_read(BLOCK, 6))))


from unicorn import UC_HOOK_MEM_WRITE
h = e.uc.hook_add(UC_HOOK_MEM_WRITE, shown, begin=MEM + PTR, end=MEM + PTR + 3)
e.call("auto_pool_get", MEM, 1, count=2_000_000)
e.uc.hook_del(h)
check("a new pool: its address is in the slot", e.r32(MEM + PTR) & 0xFFFFFFFF == BLOCK)
check("... and it was started before the address was put there", seen == [(0x41555431, 0)], seen)
ROWS, ROW_B, PTS_B = 32, 16, 32 * 512
live = bytes(e.uc.mem_read(BLOCK + 8 + ROWS * ROW_B + PTS_B, 8 * 12))
check("... with no lane playing and no rubato table", live == bytes(96) and
      not any(bytes(e.uc.mem_read(BLOCK + 8 + ROWS * ROW_B + PTS_B + 96, 4 * 276))), live[:24].hex())

print(f"{fails} failures")
sys.exit(1 if fails else 0)
