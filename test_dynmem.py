"""The mod's heap blocks (src/dynmem.c, src/dyn.h, SEQ 0m.4) under Unicorn.

Real firmware runs for: the sample heap's allocate (FUN_08044404) and free (FUN_08044470), on a 64 MB pool.
Stubbed: the settings read (FUN_08093e9c: Master FX and each pad's Insert / Input / Stretch from a table here), and
PresetMgr's RequestPresetLoad (FUN_08090b78, recorded) behind master_thunk.S's dyn_request_thunk.
NOT checked here: the five call sites (patches/master.py, test_image), that the unit's loads really go through them,
the audio task's timing on the unit.
"""
import struct
import sys

from emu import Emu

e = Emu("out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin", "out/cave.elf")
e.uc.mem_map(0xC0000000, 0x4000000)            # the SDRAM pool
e.uc.mem_map(0x38800000, 0x1000)               # backup SRAM
e.uc.mem_map(0x58024000, 0x1000)               # RCC / PWR

ORIGIN, FIRST, END = 0x56800, 0x56800 + 0x37700, 0x56800 + 0x53410
STATE, TABLE = 0x56800 + 0x37700, 0x56800 + 0x3E100
LXR_PTR, LXR_VOICE, PM_PTR = STATE + 0x80, STATE + 0x90, STATE + 0x2C
STRETCH, PRISM, INSERT, RTA, LXR, PM = range(6)
SIZES = [0x58000, 0x56800, 0x21800, 0x10000, 0x8400, 0x44000]
RESERVE = 0x40000
POOL_LOW, POOL_HIGH, HEAP_HEAD = 0x2400008C, 0x24000088, 0x24002E7C
LOAD_PATH = 0x2401F508 + 0x390
PATHBUF = 0x24070000
BOOT_COUNT, MARK, FAILS = 0x38800FD8 + 8, 0x38800F68, 0x38800F6C
SETTINGS, APP_PADS = 0x24020088 + 0x8C90, 0x24020088 + 0x1840
P_MFX, P_INS, P_INS_IN, P_STRETCH, P_MODE, P_CHOP = 0x1DB, 0x1B6, 0x1C7, 0x14C, 0x8B, 0x14D

failures = 0


def u32(a):
    return e.r32(a) & 0xFFFFFFFF


def r0():
    return e.uc.reg_read(__import__("unicorn").arm_const.UC_ARM_REG_R0)


def check(label, cond, detail=""):
    global failures
    print(("PASS " if cond else "FAIL ") + label + (f"  [{detail}]" if not cond else ""))
    failures += not cond


settings = {}
e.stub(0x08093E9C, lambda: e.ret(settings.get((e.arg(0), e.arg(1)), 0)))
e.stub(0x08093ECC, lambda: settings.__setitem__((e.arg(0), e.arg(1)), e.arg(2)))
requests = []
e.stub(0x08090B78, lambda: requests.append((e.arg(0), e.arg(1))))

PERM = 0xC0100000
MEM = PERM - FIRST


def audio_runs_frames(uc, access, addr, size, value, user):
    """...and the GUI task its frames"""
    uc.mem_write(MEM + STATE + 0x28, struct.pack("<I", (u32(MEM + STATE + 0x28) + 1) & 0xFFFFFFFF))


def audio_runs(uc, access, addr, size, value, user):
    """dyn_release waits for the audio task to finish two blocks: here every read of the count is a block run"""
    uc.mem_write(MEM + STATE + 4, struct.pack("<I", (u32(MEM + STATE + 4) + 1) & 0xFFFFFFFF))


def release():
    from unicorn import UC_HOOK_MEM_READ
    _who[0] = "release"
    h = e.uc.hook_add(UC_HOOK_MEM_READ, audio_runs, begin=MEM + STATE + 4, end=MEM + STATE + 7)
    h2 = e.uc.hook_add(UC_HOOK_MEM_READ, audio_runs_frames, begin=MEM + STATE + 0x28, end=MEM + STATE + 0x2B)
    try:
        e.call("dyn_request_thunk", 0x2401F508, PATHBUF, count=5_000_000)
    finally:
        e.uc.hook_del(h)
        e.uc.hook_del(h2)
        _who[0] = "?"


def boot(boots=7):
    """master_alloc's result, as at a boot: the permanent block, an empty heap, the table and state cleared"""
    e.uc.mem_write(PERM, bytes(END - FIRST))
    e.w32(0x38800F70, MEM)
    e.w32(0x38800F74, MEM ^ 0x5052534D)
    e.w32(POOL_LOW, PERM + (END - FIRST))
    e.w32(POOL_HIGH, 0xC4000000)
    e.w32(HEAP_HEAD, 0)
    e.w32(BOOT_COUNT, boots)
    e.w32(MARK, 0)
    e.w32(FAILS, 0)
    e.w32(LOAD_PATH, PATHBUF)
    e.uc.mem_write(PATHBUF, bytes(0x100))
    e.w32(MEM + LXR_PTR, 0)
    e.uc.mem_write(MEM + LXR_VOICE, bytes(16))
    e.w32(MEM + PM_PTR, 0)
    settings.clear()


def table():
    return [u32(MEM + TABLE + 4 * i) for i in range(4)]


def all_slots():
    return table() + [u32(MEM + LXR_PTR), u32(MEM + PM_PTR)]


heap_calls = []                                   # (who, primask) for every heap allocate / free


def heap_seen(who):
    def run(uc, addr, size, user):
        heap_calls.append((who[0], e.primask))
    return run


from unicorn import UC_HOOK_CODE
_who = ["?"]
e.uc.hook_add(UC_HOOK_CODE, heap_seen(_who), begin=0x08044404, end=0x08044405)
e.uc.hook_add(UC_HOOK_CODE, heap_seen(_who), begin=0x08044470, end=0x08044471)


def ticks(n, frames=True):
    """n audio blocks (dyn_tick), a GUI frame (dyn_poll) after each unless frames=False"""
    for _ in range(n):
        _who[0] = "audio"
        e.call("dyn_tick", MEM)
        if frames:
            _who[0] = "gui"
            e.call("dyn_poll", MEM)
        _who[0] = "?"


def loading(on):
    e.uc.mem_write(PATHBUF, b"/Presets/06 DISCOKIT\0" if on else b"\0")


def free_bytes():
    return u32(POOL_HIGH) - u32(POOL_LOW)


# ---- nothing needed: nothing taken ----
boot()
ticks(600)
check("nothing set: nothing taken from the heap", table() == [0, 0, 0, 0] and u32(POOL_HIGH) == 0xC4000000, [hex(x) for x in table()])
check("the permanent block matches DYN_END (0x53410 - 0x37700 = 0x1bd10)", END - FIRST == 0x1BD10, hex(END - FIRST))

# ---- Master FX = Prism: taken once the heap has been still ~1 s ----
boot()
settings[(SETTINGS, P_MFX)] = 2
ticks(150)
check("Prism: not before the heap has been still for ~1 s", table()[PRISM] == 0)
ticks(300)
t = table()
check("Prism: then taken from the sample heap", 0xC0000000 <= t[PRISM] < 0xC4000000 and u32(POOL_HIGH) <= 0xC4000000 - SIZES[PRISM], [hex(x) for x in t])
check("... the block's first word cleared (its owner starts clean)", u32(t[PRISM]) == 0 if t[PRISM] else False)
check("... dyn_block(DYN_PRISM) hands it to master.c", e.call("dyn_block", PRISM) is not None and r0() == t[PRISM])
ticks(600)
check("... taken once (no second block)", table()[PRISM] == t[PRISM] and u32(POOL_HIGH) == t[PRISM] - 0x10, (hex(u32(POOL_HIGH)), hex(t[PRISM])))

boot()
settings[(SETTINGS, P_MFX)] = 2
heap_calls.clear()
ticks(900, frames=False)
check("the audio task asks only: with no GUI frames, nothing is taken however long",
      table()[PRISM] == 0 and not heap_calls and u32(MEM + STATE + 0x24) == PRISM + 1, (heap_calls, u32(MEM + STATE + 0x24)))
ticks(1)
check("...the next GUI frame takes it", table()[PRISM] != 0 and heap_calls and heap_calls[0][0] == "gui")
check("...with interrupts off while the heap's edge moves (no task can come in half way)", all(p == 1 for _, p in heap_calls), heap_calls)
check("...and back on after", e.primask == 0)
e.w32(MEM + STATE + 0x24, PRISM + 1)               # a stale ask: the block is held already
heap_calls.clear()
e.call("dyn_poll", MEM)
check("a stale ask (the slot already held): nothing taken, the ask dropped", not heap_calls and u32(MEM + STATE + 0x24) == 0)

# Tape borrows the same block
boot()
settings[(SETTINGS, P_MFX)] = 3
ticks(450)
check("Tape: takes Prism's block too", table()[PRISM] != 0)

# ---- a pad's Insert, Input, Stretch ----
boot()
settings[(APP_PADS + 1 * 0xF0 + 2 * 0x30, P_INS)] = 1        # pad row 1, column 2: Phaser
ticks(700)
check("a pad's Insert on: the insert bank is taken", table()[INSERT] != 0 and table()[PRISM] == 0, [hex(x) for x in table()])
boot()
settings[(APP_PADS + 3 * 0xF0 + 3 * 0x30, P_INS_IN)] = 3     # the last pad carries the live input
ticks(700)
check("a pad's Input on: the insert bank is taken", table()[INSERT] != 0)
boot()
settings[(APP_PADS + 0, P_STRETCH)] = 2
ticks(700)
check("a pad's Stretch not Stock: the stretch area is taken", table()[STRETCH] != 0 and table()[INSERT] == 0)

# ---- a screen asks (DYN_WANT): the analyser ----
boot()
e.w32(MEM + STATE, 0x314E5944)                                # state up
e.w32(MEM + STATE + 8, 1 << RTA)                              # want: the EQ screen drew without its memory
ticks(450)
check("the EQ screen asked: the analyser's block is taken", table()[RTA] != 0)

# ---- everything at once: one block a second, in slot order ----
boot()
settings[(SETTINGS, P_MFX)] = 2
settings[(APP_PADS, P_INS)] = 1
settings[(APP_PADS, P_STRETCH)] = 1
ticks(300)
n1 = sum(1 for x in table() if x)
ticks(200)
n2 = sum(1 for x in table() if x)
ticks(500)
check("three needs: taken one at a time, ~1 s apart", n1 == 1 and n2 == 2 and all(table()[i] for i in (STRETCH, PRISM, INSERT)), (n1, n2, [hex(x) for x in table()]))

# ---- never while a preset loads ----
boot()
settings[(SETTINGS, P_MFX)] = 2
loading(True)
ticks(800)
check("a preset load running: nothing taken, however long", table()[PRISM] == 0)
loading(False)
ticks(450)
check("... the load done (and the heap still): taken", table()[PRISM] != 0)

# ---- no room: bypassed, Tools says NoMem ----
boot()
settings[(SETTINGS, P_MFX)] = 2
e.w32(POOL_HIGH, u32(POOL_LOW) + SIZES[PRISM] + RESERVE - 1)   # just under the block + 256 KB
e.w32(HEAP_HEAD, 0)
ticks(700)
e.call("dyn_note", MEM)
note = r0()
check("not enough room (block + 256 KB): not taken, the heap untouched", table()[PRISM] == 0 and free_bytes() == SIZES[PRISM] + RESERVE - 1)
check("... and dyn_note says 'M' (Tools: NoMem)", note == ord("M"), note)

# ---- the release before a load ----
boot()
settings[(SETTINGS, P_MFX)] = 2
settings[(APP_PADS, P_STRETCH)] = 1
ticks(900)
before = table()
check("(set up: Prism and stretch held)", before[PRISM] and before[STRETCH], [hex(x) for x in before])
requests.clear()
heap_calls.clear()
release()
check("a load request: the request still goes to PresetMgr, with its arguments", requests == [(0x2401F508, PATHBUF)], requests)
check("... the frees with interrupts off, from the request's own task", heap_calls and all(w == "release" and p == 1 for w, p in heap_calls[-2:]), heap_calls[-2:])
check("... every block handed back first: the table empty, the heap's edge back at the top", table() == [0, 0, 0, 0] and u32(POOL_HIGH) == 0xC4000000, (hex(u32(POOL_HIGH)), [hex(x) for x in table()]))
mark = u32(MARK)
check("... the safety net's mark: a load started on this boot", mark == 0x4C440000 | 7, hex(mark))
loading(True)
ticks(10)
loading(False)
ticks(1)
check("the load finished: the mark and the count cleared", u32(MARK) == 0 and u32(FAILS) == 0, (hex(u32(MARK)), hex(u32(FAILS))))
ticks(300)
check("... nothing taken again for ~2 s after the release", table()[PRISM] == 0)
ticks(600)
check("... Option M1: Master FX reset to Off on load (PRISM=0), Stretch taken again",
      settings.get((SETTINGS, P_MFX)) == 0 and table()[PRISM] == 0 and table()[STRETCH] != 0,
      (settings.get((SETTINGS, P_MFX)), [hex(x) for x in table()]))

requests.clear()
loading(True)
release()
check("a request while a load runs (stock rejects it as stacked): passed on, nothing handed back", requests and table()[STRETCH] != 0)
loading(False)

# ---- the safety net ----
def boot_request(boots, mark, fails):
    boot(boots)
    e.w32(MARK, mark)
    e.w32(FAILS, fails)
    requests.clear()
    release()
    return bool(requests)

check("a boot after a load that finished: its load goes ahead", boot_request(8, 0, 0) and u32(FAILS) == 0x46410000)
check("one boot died loading: the next boot still loads (count 1)", boot_request(9, 0x4C440008, 0x46410000) and u32(FAILS) == 0x46410001, hex(u32(FAILS)))
check("a second boot died loading: the next boot's load is skipped", not boot_request(10, 0x4C440009, 0x46410001), requests)
e.call("dyn_note", MEM)
check("... Tools says Skip ('S')", r0() == ord("S"))
check("... and no mark is left for the skipped load", u32(MARK) == 0)
check("after a skip, the boot after still skips (the count stays until a load finishes)", not boot_request(11, 0, 0x46410002))
boot(12)
e.w32(MARK, 0x4C44000B)
e.w32(FAILS, 0x46410002)
ticks(6001)                                       # past ~30 s: this request is the user's own pick
requests.clear()
release()
check("a request later than ~30 s after boot (the user picked a project) is never skipped", requests == [(0x2401F508, PATHBUF)], requests)

# ---- regression 1: stretch_bank() no longer grabs DYN_STRETCH (352 KB) unconditionally ----
boot()
e.call("stretch_bank")
ticks(600)
check("regression: stretch_bank() on empty/Synth pad does NOT request DYN_STRETCH",
      all_slots()[STRETCH] == 0 and u32(MEM + STATE + 8) == 0, (hex(all_slots()[STRETCH]), hex(u32(MEM + STATE + 8))))

# ---- regression 2: realistic 1,900 KB hardware pool fits ALL 6 slots simultaneously (zero NoMem) ----
boot()
e.w32(POOL_HIGH, u32(POOL_LOW) + 1900 * 1024)
settings[(SETTINGS, P_MFX)] = 2                               # Prism 346 KB
settings[(APP_PADS + 0, P_STRETCH)] = 1                       # Stretch 352 KB
settings[(APP_PADS + 0x30, P_INS)] = 1                        # Insert 134 KB
e.uc.mem_write(MEM + LXR_VOICE, bytes([1, 7, 8]) + bytes(13)) # LXR 33 KB + shared PM (GOAT+Lotar) 272 KB
e.w32(MEM + STATE, 0x314E5944)
e.w32(MEM + STATE + 8, 1 << RTA)                              # RTA 64 KB
ticks(2400)
e.call("dyn_note", MEM)
note_all = r0()
check("regression: realistic 1900 KB pool fits Prism+Stretch+Insert+RTA+LXR+PM with zero NoMem",
      all(all_slots()) and note_all == 0 and u32(MEM + STATE + 0x0C) == 0,
      ([hex(x) for x in all_slots()], note_all, hex(u32(MEM + STATE + 0x0C)), free_bytes() // 1024))

# ---- regression 3: Synth (LXR+GOAT+Lotar) does NOT allocate DYN_INSERT when no Insert FX is active ----
boot()
e.uc.mem_write(MEM + LXR_VOICE, bytes([1, 7, 8]) + bytes(13))
ticks(900)
s3 = all_slots()
check("regression: LXR+GOAT+Lotar allocate DYN_LXR + DYN_PM only (DYN_INSERT=0, DYN_STRETCH=0)",
      s3[STRETCH] == 0 and s3[INSERT] == 0 and s3[LXR] != 0 and s3[PM] != 0,
      [hex(x) for x in s3])

# ---- regression 4: dyn_release clears pad_needs and scan (no stale bleed across project loads) ----
boot()
settings[(SETTINGS, P_MFX)] = 2
settings[(APP_PADS + 0, P_STRETCH)] = 1
ticks(200)
release()
check("regression: dyn_release clears pad_needs and scan",
      u32(MEM + STATE + 0x20) == 0 and (u32(MEM + STATE + 0x1C) >> 24) == 0,
      (hex(u32(MEM + STATE + 0x20)), hex(u32(MEM + STATE + 0x1C))))

# ---- regression 5: LIFO-edge auto-free returns unneeded slot to POOL_HIGH ----
boot()
e.uc.mem_write(MEM + LXR_VOICE, bytes([7]) + bytes(15))
ticks(900)
held_pm = all_slots()[PM]
hi_held = u32(POOL_HIGH)
check("(set up: DYN_PM held at LIFO edge)", held_pm != 0 and u32(held_pm - 12) == 0, hex(held_pm))
e.uc.mem_write(MEM + LXR_VOICE, bytes(16))                    # pad cleared: DYN_PM no longer needed
ticks(1200)
check("regression: unneeded LIFO-edge slot is auto-freed and POOL_HIGH moves back up",
      all_slots()[PM] == 0 and u32(POOL_HIGH) > hi_held,
      (hex(all_slots()[PM]), hex(hi_held), hex(u32(POOL_HIGH))))

print(f"\n{failures} failure(s)")
sys.exit(1 if failures else 0)
