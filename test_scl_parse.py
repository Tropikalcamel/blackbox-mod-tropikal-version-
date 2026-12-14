"""test_scl_parse.py - regression tests for the Scala (.scl) text parser in src/tune2.c (SCL 2c step 3).

Lives in the feature folder root (E:\\bbox mod\\BBox-seq-tune\\test_scl_parse.py) so check.sh picks it up with the
other test_*.py suites (it runs `$PY test_scl_parse.py`, no arguments, and reads the exit code).

How it works: parse_scl() and its log2_f() are cut out of src/tune2.c (between the "parse a .scl text buffer" and
"load a .scl file" comments) and built with the SAME compiler and flags as the firmware (arm-none-eabi-gcc with
build.sh's -mcpu=cortex-m7 -mfpu=fpv5-d16 -mfloat-abi=hard -Os ... -Wall -Wextra -Werror), linked at 0x10000 and run
under Unicorn with the FPU on, like emu.py. So it tests the real ARM float code. Needs env.sh's PATH
(arm-none-eabi-gcc/-nm/-objcopy) and unicorn (the other suites need both too). Without them it falls back to a host
gcc/cc/clang build; without that too it prints SKIP and exits 0. The first output line names the mode used.

Three bugs found 2026-12-13 (comparing tune2.c with the firmware trace) were fixed the same day; their cases are
marked "FIXED 2026-12-13" and must stay green.
Run alone (after env.sh):  python3 test_scl_parse.py -v      (or:  python3 test_scl_parse.py path/to/tune2.c)
Scala reference: https://www.huygens-fokker.org/scala/scl_format.html
"""
import math, os, shutil, subprocess, sys, tempfile, unittest

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = sys.argv.pop(1) if len(sys.argv) > 1 and sys.argv[1].endswith('.c') else os.path.join(HERE, 'src', 'tune2.c')
ARM_FLAGS = ['-mcpu=cortex-m7', '-mthumb', '-mfloat-abi=hard', '-mfpu=fpv5-d16', '-Os', '-ffreestanding', '-nostdlib',
             '-fno-builtin', '-Wall', '-Wextra', '-Werror']
TEXT, RAM, STOP = 0x00010000, 0x20000000, 0x00008000
try:
    from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB
    from unicorn.arm_const import (UC_CPU_ARM_MAX, UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC, UC_ARM_REG_R0, UC_ARM_REG_R1,
                                   UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP, UC_ARM_REG_LR)
    HAVE_UC = True
except ImportError:
    HAVE_UC = False
ARM = HAVE_UC and all(shutil.which(t) for t in ('arm-none-eabi-gcc', 'arm-none-eabi-nm', 'arm-none-eabi-objcopy'))
CC = None if ARM else next((c for c in ('gcc', 'cc', 'clang') if shutil.which(c)), None)
MODE = 'ARM gcc + Unicorn' if ARM else ('host ' + CC if CC else None)
HEAD = '#include <stdint.h>\n#define TUNE_MAX_NOTES 72\n#define TUNE_NAME_MAX 24\n'
ENTRY = ('int scl_entry(const char *b, unsigned n, int16_t *c, char *name)\n'
         '{ return parse_scl(b, n, c, name, TUNE_NAME_MAX); }\n')
HARNESS = ('#include <stdio.h>\nint main(void){\n'
           '  static char buf[4096]; size_t n=fread(buf,1,sizeof buf,stdin);\n'
           '  int16_t c[TUNE_MAX_NOTES]; char name[TUNE_NAME_MAX]={0};\n'
           '  int N=parse_scl(buf,(unsigned)n,c,name,TUNE_NAME_MAX);\n'
           '  printf("%d|%s",N,name); for(int i=0;i<N&&i<TUNE_MAX_NOTES;i++) printf("|%d",c[i]);\n'
           '  printf("\\n"); return 0;}\n')


def cut():
    """The parser section of tune2.c (log2_f + parse_scl), exactly as it is compiled into bank 2."""
    src = open(SRC).read()
    return src[src.index('/* parse a .scl text buffer'):src.index('/* load a .scl file')]


def build_arm():
    d = tempfile.mkdtemp(prefix='sclarm')
    open(d + '/p.c', 'w').write(HEAD + cut() + ENTRY)
    subprocess.check_call(['arm-none-eabi-gcc'] + ARM_FLAGS + ['-Wl,-Ttext=0x%x' % TEXT, '-Wl,-e,scl_entry',
                                                               '-o', d + '/p.elf', d + '/p.c', '-lgcc'])
    subprocess.check_call(['arm-none-eabi-objcopy', '-O', 'binary', '-j', '.text', d + '/p.elf', d + '/p.bin'])
    nm = subprocess.run(['arm-none-eabi-nm', d + '/p.elf'], capture_output=True, text=True, check=True).stdout
    entry = next(int(l.split()[0], 16) for l in nm.splitlines() if l.endswith(' scl_entry'))
    return open(d + '/p.bin', 'rb').read(), entry


def build_host():
    d = tempfile.mkdtemp(prefix='sclhost')
    open(d + '/p.c', 'w').write(HEAD + cut() + HARNESS)
    exe = d + '/p' + ('.exe' if os.name == 'nt' else '')
    subprocess.check_call([CC, '-O1', '-o', exe, d + '/p.c'])
    return exe


IMG = build_arm() if ARM else (build_host() if CC else None)


def parse(text):
    """Return (note_count, name, [cents]) for the given .scl text; note_count 0 = parse failed."""
    data = text.encode()
    if not ARM:
        out = subprocess.run([IMG], input=data, capture_output=True).stdout.decode().strip().split('|')
        return int(out[0]), out[1], [int(x) for x in out[2:]]
    code, entry = IMG
    uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
    uc.ctl_set_cpu_model(UC_CPU_ARM_MAX)            # FPv5 like the Cortex-M7, as emu.py
    uc.mem_map(0, 0x20000)
    uc.mem_map(RAM, 0x10000)
    uc.mem_write(TEXT, code)
    uc.mem_write(STOP, b'\x00\xbf\x00\xbf')
    uc.reg_write(UC_ARM_REG_C1_C0_2, 0xF << 20)     # FPU on
    uc.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
    buf, cents_at, name_at = RAM, RAM + 0x2000, RAM + 0x2200
    uc.mem_write(buf, data)
    uc.mem_write(name_at, b'\0' * 32)
    for r, v in ((UC_ARM_REG_R0, buf), (UC_ARM_REG_R1, len(data)), (UC_ARM_REG_R2, cents_at),
                 (UC_ARM_REG_R3, name_at), (UC_ARM_REG_SP, RAM + 0x10000), (UC_ARM_REG_LR, STOP | 1)):
        uc.reg_write(r, v)
    uc.emu_start(entry | 1, STOP, count=5_000_000)
    n = uc.reg_read(UC_ARM_REG_R0)
    n = n - (1 << 32) if n >= 1 << 31 else n
    name = bytes(uc.mem_read(name_at, 24)).split(b'\0')[0].decode()
    raw = bytes(uc.mem_read(cents_at, 2 * max(n, 0)))
    return n, name, [int.from_bytes(raw[2 * i:2 * i + 2], 'little', signed=True) for i in range(max(n, 0))]


def cents(n, d=1):
    return 1200 * math.log2(n / d)


@unittest.skipUnless(MODE, 'SKIP: no arm-none-eabi-gcc + unicorn, and no host C compiler on PATH')
class SclParse(unittest.TestCase):
    def test_decimal_cents(self):
        """Plain case: description, count, two decimal cent values; a '!' comment line before it is ignored."""
        self.assertEqual(parse('! x\nTest\n 2\n 100.0\n 1200.0\n'), (2, 'Test', [100, 1200]))

    def test_ratio_accuracy(self):
        """FIXED 2026-12-13 (was: cubic log2 approximation, 3/2 gave 721 instead of 702).
        Every common just ratio must come out within 1 cent of 1200*log2(n/d)."""
        for a, b in [(3, 2), (5, 4), (9, 8), (81, 80), (4, 3), (16, 15), (7, 4), (2, 1)]:
            _, _, c = parse('R\n 1\n %d/%d\n' % (a, b))
            self.assertLessEqual(abs(c[0] - cents(a, b)), 1, '%d/%d got %d want %.1f' % (a, b, c[0], cents(a, b)))

    def test_integer_is_ratio(self):
        """FIXED 2026-12-13. Per the Scala format a value without '.' is a ratio, so '2' = 2/1 = 1200 cents and '3' = 3/1.
        The old parser read them as 2 and 3 cents."""
        self.assertEqual(parse('I\n 2\n 3\n 2\n')[2], [round(cents(3)), 1200])

    def test_empty_description(self):
        """FIXED 2026-12-13. The description line may be empty. The old parser skipped the blank line, took the count line as the name
        and then failed. Expect N=2 and the cents read normally."""
        n, _, c = parse('\n 2\n 100.0\n 1200.0\n')
        self.assertEqual((n, c), (2, [100, 1200]))

    def test_comment_after_value(self):
        """Text after a value ('100.0 ! hello') is ignored."""
        self.assertEqual(parse('C\n 2\n 100.0 ! hello\n 1200.0\n')[2], [100, 1200])

    def test_crlf(self):
        """Windows line endings (files written on the PC)."""
        self.assertEqual(parse('C\r\n 2\r\n 100.0\r\n 1200.0\r\n')[::2], (2, [100, 1200]))

    def test_negative_cents(self):
        """A negative decimal cent value is kept."""
        self.assertEqual(parse('N\n 2\n -50.0\n 1200.0\n')[2], [-50, 1200])

    def test_truncated_file_fails(self):
        """Count says 3, only 2 values: parse must fail (N=0), not apply half a scale."""
        self.assertEqual(parse('T\n 3\n 100.0\n 200.0\n')[0], 0)

    def test_too_many_notes_fails(self):
        """More than TUNE_MAX_NOTES (72) notes: fail."""
        self.assertEqual(parse('T\n 73\n' + '100.0\n' * 73)[0], 0)

    def test_ratio_many(self):
        """Ratios across the range (incl. > 2/1 and 1/1) stay within 1 cent; 72-EDO-sized files parse."""
        for a, b in [(1, 1), (3, 1), (11, 8), (13, 8), (31, 16), (243, 128), (3, 2 * 2 * 2), (128, 125)]:
            if a < b:
                continue
            _, _, c = parse('R\n 1\n %d/%d\n' % (a, b))
            self.assertLessEqual(abs(c[0] - cents(a, b)), 1, '%d/%d got %d' % (a, b, c[0]))
        n, _, c = parse('E72\n 72\n' + ''.join(' %.5f\n' % (1200 * k / 72) for k in range(1, 73)))
        self.assertEqual(n, 72)
        self.assertEqual(c[-1], 1200)

    def test_blank_lines_between_pitches(self):
        """Blank lines after the description are skipped, also between pitch lines."""
        self.assertEqual(parse('B\n\n 2\n\n 100.0\n\n 2/1\n'), (2, 'B', [100, 1200]))

    def test_bad_lines_fail(self):
        """Garbage count, a negative ratio, a '/' with no denominator, or 0/1 must fail (N=0)."""
        for t in ('X\n abc\n 100.0\n', 'X\n 1\n -3/2\n', 'X\n 1\n 3/\n', 'X\n 1\n 0/1\n', 'X\n 0\n'):
            self.assertEqual(parse(t)[0], 0, repr(t))

    def test_long_description_cut(self):
        """Description longer than TUNE_NAME_MAX-1 (23) chars is cut, not overflowed."""
        n, name, _ = parse('A' * 60 + '\n 1\n 2/1\n')
        self.assertEqual((n, name), (1, 'A' * 23))

if __name__ == '__main__':
    print('mode: ' + MODE if MODE else 'SKIP: no arm-none-eabi-gcc + unicorn, and no host C compiler on PATH')
    unittest.main()
