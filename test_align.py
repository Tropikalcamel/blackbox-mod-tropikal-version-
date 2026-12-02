"""The emulator's alignment check (emu.py, after SEQ 0g's boot loop): it catches what the Cortex-M7 faults on.

SEQ 0g boot-looped on the unit with a UsageFault, CFSR 0x01000000 (UNALIGNED): seqpage.c's buttons sat 41 bytes into
its struct, and stock's rect setter (FUN_080a3758, which strip_place calls) stores a button's rect with a multiple
store. Unicorn lets that through, so every suite passed. Here real cave code is run against buffers placed on
purpose:
  strip_place  a button at an odd address must stop the run in stock's `stm` with the address named; 4-aligned, the
               rect is written and the button redrawn through its vtable, no fault.
  strip_down   a plain word store (`str`) at an unaligned RAM address is legal on the M7 (stock relies on it) and must
               pass; the same store to Device memory (peripheral space) must stop, naming the cave function.
And the Unicorn bug the check's memory hook brings and undoes (emu.py, _align_hook): a stub reached right after a
conditional store in an IT block must still be taken.
"""
import struct
import sys

from unicorn.arm_const import UC_ARM_REG_R0

from emu import AlignmentFault, Emu

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
fails = 0


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


FW_RECT_STM = 0x080A3762                              # stmia.w lr, {r0-r3}: the rect into button + 4
BUF, VTABLE, REDRAW = 0x24040000, 0x24041000, 0x24042000
DEVICE = 0x40010000                                   # peripheral space (Device memory on the M7)

e = Emu(IMG, "out/cave.elf")
e.uc.mem_map(DEVICE, 0x1000)
e.uc.mem_write(REDRAW, struct.pack("<H", 0x4770))    # the button's redraw (vtable + 0x3c): bx lr
e.w32(VTABLE + 0x3C, REDRAW | 1)
redraws = []
e.stub(REDRAW, lambda: redraws.append(e.arg(0)))


def place(btn):
    """strip_place(btn, 1, 0, 188) on a fake button at btn; the fault, or None."""
    e.uc.mem_write(BUF, bytes(0x100))
    e.uc.mem_write(btn, struct.pack("<I", VTABLE))
    redraws.clear()
    try:
        e.call("strip_place", btn, 1, 0, 188)
    except AlignmentFault as f:
        return f
    return None


def caught(name, fault, *needles):
    text = str(fault)
    check(name, fault is not None and all(n in text for n in needles), text or "no fault")


# --- the SEQ 0g bug: a button at an odd address
f = place(BUF + 0x29)                                 # seqpage.c's btn[4] sat at offset 41
caught("button at an odd address: stopped in stock's rect setter, at the store into button + 4", f,
       f"pc {FW_RECT_STM:08x}", "stock firmware", f"at {BUF + 0x29 + 4:08x}", "word-aligned", "writes")
caught("... the caller named: strip_place, in the cave", f, "strip_place+")
check("... and the redraw after it never ran", redraws == [], redraws)
f = place(BUF + 0x2A)
caught("button at a halfword address: stopped too (a multiple store needs a word address)", f,
       f"pc {FW_RECT_STM:08x}", f"at {BUF + 0x2A + 4:08x}")

# --- aligned, as strip.h's strip_btn now is
f = place(BUF + 0x28)
check("button 4-aligned: no fault", f is None, f)
check("... the rect written (x, y, w, h)", struct.unpack("<4i", e.uc.mem_read(BUF + 0x28 + 4, 16)) == (0, 188, 80, 32),
      struct.unpack("<4i", e.uc.mem_read(BUF + 0x28 + 4, 16)))
check("... and the button redrawn through its vtable", redraws == [BUF + 0x28], redraws)

# --- plain word stores: legal to Normal memory unaligned, not to Device memory
try:
    e.call("strip_down", BUF + 0x41, 0x12345678)
    f = None
except AlignmentFault as x:
    f = x
check("plain str to an unaligned RAM address: legal on the M7, no fault", f is None, f)
check("... and stored", struct.unpack("<I", e.uc.mem_read(BUF + 0x41, 4))[0] == 0x12345678)
try:
    e.call("strip_down", DEVICE + 2, 0x12345678)
    f = None
except AlignmentFault as x:
    f = x
caught("plain str to an unaligned Device address: stopped, in the cave's strip_down", f,
       "strip_down+", "(cave)", f"at {DEVICE + 2:08x}", "Device")
try:
    e.call("strip_down", DEVICE + 4, 7)
    f = None
except AlignmentFault as x:
    f = x
check("... aligned to Device memory: no fault", f is None and e.r32(DEVICE + 4) == 7, f)

# --- the run after a fault is a fresh one: the next call is not blamed for the last one's fault
f = place(BUF + 0x28)
check("a clean call after a fault: no fault carried over", f is None, f)

# --- the Unicorn bug the memory hook brings: a stub right after a conditional store in an IT block
STUBBED = 0x080B0528                                  # any stock function; stubbed here
CODE = 0x24043000
hits = []
e.stub(STUBBED, lambda: hits.append(1), value=0x55)
# push {r4, lr}; cmp r0, #0; it eq; streq r3, [r2]; blx r1; pop {r4, pc}
e.uc.mem_write(CODE, bytes.fromhex("10b5" "0028" "08bf" "1360" "8847" "10bd"))
try:
    e.call(CODE, 0, STUBBED | 1, BUF, 5)
    ok, detail = True, ""
except Exception as x:
    ok, detail = False, x
check("stub reached right after an IT-block store: taken, and returns", ok and hits == [1] and
      e.uc.reg_read(UC_ARM_REG_R0) == 0x55, (detail, hits))
check("... the store done", e.r32(BUF) == 5)

print(f"\n{fails} failure(s)" if fails else "\nall passed")
sys.exit(1 if fails else 0)
