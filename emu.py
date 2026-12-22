"""Unicorn harness for running the patched image's functions against fake objects."""
import bisect
import ctypes
import os
import struct
import subprocess
import zlib

from capstone import CS_ARCH_ARM, CS_MODE_MCLASS, CS_MODE_THUMB, Cs
from capstone import arm_const as cs_arm
from unicorn import UC_ARCH_ARM, UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UC_MEM_WRITE, UC_MODE_THUMB, Uc
from unicorn import arm_const
from unicorn.arm_const import UC_CPU_ARM_MAX
from unicorn.arm_const import (UC_ARM_REG_C1_C0_2, UC_ARM_REG_CPSR, UC_ARM_REG_FPEXC, UC_ARM_REG_LR, UC_ARM_REG_PC,
                               UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP)

BASE = 0x08040000
# The bank 2 payload the suites run against: the one programmed on the unit this tree is developed on, when there is
# a record of it here, so that an image is always tested against what it will really meet. Where there is no such
# record (the public repository has none) it is the payload this build has just linked, which is what a card
# install puts there.
DEPLOYED_BANK2 = "card-backup/BANK2-3.3.z-payload.bin"   # on the test unit since 3.3.z (10-21)
if not os.path.exists(DEPLOYED_BANK2):
    DEPLOYED_BANK2 = "out/bank2.bin"
STACK, RET = 0x2407F000, 0x0807FFF0
TRACE = open(os.environ["EMU_TRACE"], "a") if os.environ.get("EMU_TRACE") else None
TRACE_SKIP = {0xE0000000, 0x52002000, 0x58024000, 0x50003000}   # SCB / DWT, FLASH, RCC / PWR, WWDG registers
TRACE_MASK = ((STACK - 0x4000, STACK), (0x2405FFD0, 0x2405FFF4), (0x38800FE8, 0x38800FF0))
ARGS = (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)


class _Stubs(dict):
    """address -> handler; each address gets its own code hook (one hook on every instruction is ~50x slower)."""

    def __init__(self, uc):
        super().__init__()
        self.uc, self.hooked = uc, set()

    def __setitem__(self, addr, fn):
        if addr not in self.hooked:
            self.hooked.add(addr)
            self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, size, _: self[a]() if a in self else None, begin=addr, end=addr)
        super().__setitem__(addr, fn)


class AlignmentFault(Exception):
    """An access the Cortex-M7 would answer with a UsageFault (CFSR UNALIGNED, 0x01000000) and Unicorn lets through."""


# Instructions that need a word-aligned address on the M7 whatever the memory (ARMv7-M ARM A3.2.1): the multiples, the
# doublewords and the FP loads and stores. The exclusives need natural alignment. Plain LDR / STR / LDRH / STRH may be
# unaligned to Normal memory (stock relies on it); to Device and Strongly-ordered memory nothing may.
_WORD_OPS = {getattr(cs_arm, f"ARM_INS_{n}") for n in (
    "LDRD STRD LDM LDMDA LDMDB LDMIB STM STMDA STMDB STMIB PUSH POP "
    "VLDMIA VLDMDB VSTMIA VSTMDB VPUSH VPOP VLDR VSTR FLDMIAX FLDMDBX FSTMIAX FSTMDBX").split()}
_EXCL_OPS = {getattr(cs_arm, f"ARM_INS_{n}") for n in
             "LDREX LDREXH LDREXD STREX STREXH STREXD LDAEX LDAEXH LDAEXD STLEX STLEXH STLEXD".split()}
_PLAIN, _WORD, _EXCL = 0, 1, 2
_IT_BITS = 0x0600FC00                                 # CPSR IT[1:0] (26:25), IT[7:2] (15:10)
CAVE_END = 0x08100000                                 # bank 2 from here


class Emu:
    def __init__(self, image, elf, align_check=True):
        nm = [l.split() for l in subprocess.run(
            ["arm-none-eabi-nm", elf], capture_output=True, text=True, check=True).stdout.splitlines()]
        # a global wins over a static of the same name (bank 2 has its own static seq_set: which one nm listed last
        # decided before SEQ 0m.4, and test_seqfix called the wrong one once bank 2 grew)
        self.sym = {f[2]: int(f[0], 16) for f in nm if len(f) == 3 and f[1].islower()}
        self.sym.update({f[2]: int(f[0], 16) for f in nm if len(f) == 3 and not f[1].islower()})
        code = sorted((int(f[0], 16), f[2]) for f in nm if len(f) == 3 and f[1] in "tT" and int(f[0], 16) >= 0x08000000)
        self._code_at, self._code_name = [a for a, _ in code], [n for _, n in code]
        self.cave_start = code[0][0] if code else CAVE_END
        self.uc = uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        uc.ctl_set_cpu_model(UC_CPU_ARM_MAX)          # needs FPv5 (vfma, vsel) like the Cortex-M7
        uc.mem_map(0x08000000, 0x200000)
        uc.mem_write(BASE, open(image, "rb").read())
        # Flash bank 2 (0x08100000) holds the relocated leaf DSP. The hardware keeps it across bank 1 installs;
        # here it has to be loaded alongside the image or any call into it runs off into 0x00 bytes.
        # It loads the payload that is ON THE TEST UNIT, not the one this build just linked. They used to differ and
        # nothing noticed: every suite ran Confetti and Prism against a freshly linked bank 2 whose calls into the
        # cave were right, while the unit ran the 3.2.l payload whose calls were stale - which crashed it on every
        # build from 3.2.m to 3.2.r. build.sh now refuses a build where the two differ; BANK2_NEW=1 is the
        # deliberate exception, for a build that goes with a reprogrammed bank 2.
        b2 = "out/bank2.bin" if os.environ.get("BANK2_NEW") == "1" else DEPLOYED_BANK2
        try:
            uc.mem_write(0x08100000, open(b2, "rb").read())
        except FileNotFoundError:
            b2 = None
        uc.mem_map(0x24000000, 0x80000)
        uc.mem_map(0xE0000000, 0x100000)             # the core's own registers: SCB, NVIC, DWT, cache maintenance
        uc.mem_map(0x52002000, 0x1000)               # FLASH: b2_paired reads bank 2's ECC flags (0 = clean)
        uc.mem_write(RET, b"\x00\xbf\x00\xbf")
        # The load meter's state as the firmware has it by the time anything renders: cpu_wait sets it up at the audio
        # task's first wake, before the first block. b2_live() answers "not yet" without it, since b2chk lives there
        # (3.3.a), so a suite that ran Prism or an insert from a bare emulator would see them bypassed.
        self.meter_up()
        uc.reg_write(UC_ARM_REG_C1_C0_2, 0xF << 20)   # FPU on
        uc.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
        self.stubs, self.calls = _Stubs(uc), []
        self.primask = 0
        self._primask_ops(image)
        if b2:
            self._primask_ops(b2, 0x08100000)          # bank 2 too (SEQ 0m.4: dynmem.c's heap calls, interrupts off)
        # Alignment (SEQ 0g's boot loop): the M7 faults on what Unicorn lets through. On by default; align_check=False
        # only for a fault in stock code that is the test's own doing, and say so where it is used.
        self.align_check, self.align_fault = align_check, None
        if align_check:
            self._cs = Cs(CS_ARCH_ARM, CS_MODE_THUMB | CS_MODE_MCLASS)
            self._akind, self._akind_text = {}, {}
            self._align_hooks()
            start = uc.emu_start

            def emu_start(*a, **k):
                """Raises the fault itself, not whatever the run went on to hit before the stop took."""
                self.align_fault = None
                try:
                    start(*a, **k)
                except Exception:
                    if self.align_fault:
                        raise self.align_fault from None
                    raise
                if self.align_fault:
                    raise self.align_fault
            uc.emu_start = emu_start                   # suites that call uc.emu_start themselves get it too

    def where(self, pc):
        """What an address is: 'stock firmware', or 'name+0x12 (cave)' / '(bank 2)'."""
        if not 0x08000000 <= pc < 0x08200000:
            return "not flash"
        if pc < self.cave_start:
            return "stock firmware"
        i = bisect.bisect_right(self._code_at, pc) - 1
        name = f"{self._code_name[i]}+0x{pc - self._code_at[i]:x}" if i >= 0 else "?"
        return f"{name} ({'bank 2' if pc >= CAVE_END else 'cave'})"

    def _align_hooks(self):
        """A memory hook on every data access but the two that never meet the bug and are most of them: flash
        (constants and literal pools, laid out by the compiler, and Normal memory) and the top 16 KB of the stack the
        calls run on (sp is always word-aligned, locals are laid out by the compiler). Measured on test_master.py
        they are 54% (stack) and 19% (flash) of all accesses. The hook is a raw ctypes callback, not uc.hook_add's
        wrapper, and reads registers through uc_reg_read itself: the binding's own path costs ~3x as much per access.
        Bytes, halfwords at even addresses and words at word addresses leave after the IT fix-up below; the rest
        go to _align_slow.

        The IT fix-up undoes a Unicorn 2.1 bug that any memory hook brings: to give the hook an exact PC it restores
        the CPU state from the TB (cpu_restore_state), and inside an IT block that leaves the IT bits set in env,
        where nothing clears them once the block ends. The next TB is then translated as if still in the IT block:
        its instructions conditional, and no exit check after a code hook, so a stub's PC write is ignored and the
        stubbed function's own body runs (test_clipsel.py: `strge` / `strlt` just before a `bl` to a stub). The
        instructions left in the current block were translated with their conditions already, so clearing the bits
        here changes nothing for them; a TB that ends inside the block writes the right state back itself. Accesses
        outside the hooked ranges do not restore the state, so they need no fix-up."""
        from unicorn.unicorn_py3.unicorn import HOOK_MEM_ACCESS_CFUNC, uclib
        uch, rd, wr = self.uc._uch, uclib.uc_reg_read, uclib.uc_reg_write
        cpsr = ctypes.c_uint32()
        ref = ctypes.byref(cpsr)
        slow = self._align_slow

        def hook(_h, access, addr, size, _value, _user):
            rd(uch, UC_ARM_REG_CPSR, ref)
            if cpsr.value & _IT_BITS:
                cpsr.value &= ~_IT_BITS
                wr(uch, UC_ARM_REG_CPSR, ref)
            if addr & (3 if size > 2 else size - 1):    # unaligned: an odd halfword, a word off 4
                slow(access, addr, size)

        self._align_cb = HOOK_MEM_ACCESS_CFUNC(hook)  # kept: the C side holds only the pointer
        for begin, end in ((0, 0x07FFFFFF), (0x10000000, STACK - 0x4000 - 1), (STACK, 0xFFFFFFFF)):
            self.uc._Uc__do_hook_add(UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, self._align_cb, begin, end)

    def _align_slow(self, access, addr, size):
        """An unaligned halfword or word: what the instruction is (decoded once per PC), and whether the M7 faults."""
        try:
            self._align_judge(access, addr, size)
        except Exception as x:                         # a ctypes callback cannot raise: report it as the fault
            self.align_fault = self.align_fault or x
            self.uc.emu_stop()

    def _align_judge(self, access, addr, size):
        uc = self.uc
        pc = uc.reg_read(UC_ARM_REG_PC)
        kind = self._akind.get(pc)
        if kind is None:
            kind = self._akind[pc] = self._classify(pc)
        if kind == _WORD:
            why = "this instruction needs a word-aligned address"
        elif kind == _EXCL and addr % size:
            why = "an exclusive access needs natural alignment"
        elif (0x40000000 <= addr < 0x60000000 or addr >= 0xE0000000) and addr & (min(size, 4) - 1):
            why = "unaligned access to Device / Strongly-ordered memory"
        else:
            return                                     # plain LDR / STR / LDRH / STRH to Normal memory: legal
        if self.align_fault is None:
            lr = uc.reg_read(UC_ARM_REG_LR) & ~1
            self.align_fault = AlignmentFault(
                f"UNALIGNED (the M7 UsageFaults, CFSR 0x01000000): pc {pc:08x} [{self.where(pc)}] "
                f"`{self._akind_text[pc]}` {'writes' if access == UC_MEM_WRITE else 'reads'} {size} bytes at "
                f"{addr:08x}: {why}. lr {lr:08x} [{self.where(lr)}]{self._cave_caller(pc)}")
        uc.emu_stop()

    def _cave_caller(self, pc):
        """For a fault in stock code: the first cave return address on the stack, which is most often who passed
        the bad pointer in (a guess from the stack, said as one)."""
        if self.cave_start <= pc < CAVE_END:
            return ""
        sp = self.uc.reg_read(UC_ARM_REG_SP)
        for a in range(sp, min(sp + 0x100, STACK), 4):
            try:
                w = struct.unpack("<I", self.uc.mem_read(a, 4))[0]
            except Exception:
                break
            if w & 1 and self.cave_start <= w & ~1 < CAVE_END:
                return f"; cave return address on the stack at {a:08x}: {w & ~1:08x} [{self.where(w & ~1)}]"
        return ""

    def _classify(self, pc):
        insn = next(self._cs.disasm(bytes(self.uc.mem_read(pc, 4)), pc, 1), None)
        self._akind_text[pc] = f"{insn.mnemonic} {insn.op_str}" if insn else "(undecodable)"
        if insn is None:
            return _PLAIN
        return _WORD if insn.id in _WORD_OPS else _EXCL if insn.id in _EXCL_OPS else _PLAIN

    def _primask_ops(self, image, base=BASE):
        """The A-profile core here has no PRIMASK: `mrs rd, primask`, `cpsid i` and `msr primask, rn` (cpu.c's
        b2_step, rc4) are invalid instructions to it. Each one in the image runs here against a stand-in register.
        Keyed by address, so a match inside data or mid-instruction never fires."""
        regs = [getattr(arm_const, f"UC_ARM_REG_R{n}") for n in range(13)]
        img = open(image, "rb").read()
        for off in range(0, len(img) - 3, 2):
            a = base + off
            h0, h1 = struct.unpack_from("<HH", img, off)
            if h0 == 0xF3EF and h1 & 0xF0FF == 0x8010 and ((h1 >> 8) & 0xF) < 13:  # mrs rd, primask
                def op(a=a, rd=regs[(h1 >> 8) & 0xF]):
                    self.uc.reg_write(rd, self.primask)
                    self.uc.reg_write(UC_ARM_REG_PC, (a + 4) | 1)
            elif h0 & 0xFFF0 == 0xF380 and h1 == 0x8810 and (h0 & 0xF) < 13:  # msr primask, rn
                def op(a=a, rn=regs[h0 & 0xF]):
                    self.primask = self.uc.reg_read(rn) & 1
                    self.uc.reg_write(UC_ARM_REG_PC, (a + 4) | 1)
            elif h0 == 0xB672:                                         # cpsid i
                def op(a=a):
                    self.primask = 1
                    self.uc.reg_write(UC_ARM_REG_PC, (a + 2) | 1)
            else:
                continue
            self.stubs[a] = op

    def meter_up(self):
        """cpu_wait at the audio task's first wake after a boot: the meter's state, with b2chk in it, starts clean.
        Call it again after anything that runs master_alloc - that is a boot, and cpu_boot wipes this."""
        self.uc.mem_write(0x2405FFD0, struct.pack("<I", 0x43505534) + bytes(32))

    def arg(self, n):
        return self.uc.reg_read(ARGS[n])

    def ret(self, value=None):
        if value is not None:
            self.uc.reg_write(UC_ARM_REG_R0, value)
        self.uc.reg_write(UC_ARM_REG_PC, self.uc.reg_read(UC_ARM_REG_LR))

    def stub(self, addr, fn=None, value=None):
        """Replace the firmware function at addr; fn() may record into self.calls."""
        def run():
            if fn:
                fn()
            self.ret(value)
        self.stubs[addr] = run

    def call(self, target, *args, count=2_000_000):
        addr = self.sym[target] if isinstance(target, str) else target
        for reg, v in zip(ARGS, args):
            self.uc.reg_write(reg, v & 0xFFFFFFFF)
        self.uc.reg_write(UC_ARM_REG_SP, STACK)
        self.uc.reg_write(UC_ARM_REG_LR, RET | 1)
        self.calls.clear()
        self.uc.emu_start(addr | 1, RET, count=count)
        assert self.uc.reg_read(UC_ARM_REG_PC) == RET, f"did not return from {target}"
        if TRACE:
            self._trace(target, args)
        return list(self.calls)

    def _trace(self, target, args):
        """EMU_TRACE=file: after every call, one line with what was called and CRCs of the RAM it can see, per 64 KB.
        Two builds that should behave the same (3.3.y's bank reorganisation) are run through the same suite and the
        files compared: measure/trace_diff.py. Left out, as noise between two builds that do the same work: flash, the
        core's and the chip's registers, the stack below the caller's sp, the load meter's state (it holds the bank 2
        verdict, which a build asks for at different moments) and the delay's stack watermark (fault.c's SP_LOW)."""
        crcs = []
        for begin, end, _ in sorted(self.uc.mem_regions()):
            if begin >> 24 == 0x08 or begin in TRACE_SKIP:
                continue
            data = bytearray(self.uc.mem_read(begin, end - begin + 1))
            for lo, hi in TRACE_MASK:
                if begin <= lo and hi <= end + 1:
                    data[lo - begin:hi - begin] = bytes(hi - lo)
            for off in range(0, len(data), 0x10000):
                crcs.append(f"{begin + off:08x}:{zlib.crc32(data[off:off + 0x10000]):08x}")
        name = target if isinstance(target, str) else f"{target:08x}"
        TRACE.write(f"{name} {' '.join(f'{a & 0xFFFFFFFF:x}' for a in args)} | {' '.join(crcs)}\n")

    def r8(self, a):
        return self.uc.mem_read(a, 1)[0]

    def r16(self, a):
        return struct.unpack("<H", self.uc.mem_read(a, 2))[0]

    def r32(self, a):
        return struct.unpack("<i", self.uc.mem_read(a, 4))[0]

    def w32(self, a, v):
        self.uc.mem_write(a, struct.pack("<I", v & 0xFFFFFFFF))

    def cstr(self, a):
        return bytes(self.uc.mem_read(a, 32)).split(b"\0")[0].decode()
