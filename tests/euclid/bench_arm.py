"""Run the ARM build of the core under Unicorn: same answers as the host, and instructions per block."""
import subprocess, struct, ctypes, sys, random
from unicorn import *; from unicorn.arm_const import *
CC = sys.argv[1]
F = "-mcpu=cortex-m7 -mthumb -mfloat-abi=hard -mfpu=fpv5-d16 -Os -ffreestanding -fno-builtin".split()
subprocess.check_call([CC, *F, "-nostartfiles", "-Wl,-Ttext=0x10000,-u,euc_pulse", "-o", "b.elf", "bench.c", "euclid.c", "-lgcc"])
subprocess.check_call([CC.replace("gcc", "objcopy") if CC.endswith("gcc") and "/" not in CC else CC[:-3] + "objcopy", "-O", "binary", "b.elf", "b.bin"])
nm = subprocess.check_output([CC[:-3] + "nm", "b.elf"], text=True)
sym = {l.split()[2]: int(l.split()[0], 16) for l in nm.splitlines() if len(l.split()) == 3}
subprocess.check_call("gcc -O1 -shared -fPIC -o h.so bench.c euclid.c -nostartfiles".split())
H = ctypes.CDLL("./h.so"); H.bench_seq.argtypes = [ctypes.c_void_p, ctypes.c_int64, ctypes.c_int64, ctypes.c_int, ctypes.c_uint, ctypes.c_uint]
u = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS); u.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M7)
u.mem_map(0x0, 0x40000); u.mem_map(0x20000000, 0x10000); u.mem_write(0x10000, open("b.bin", "rb").read())
cnt = [0]
u.hook_add(UC_HOOK_CODE, lambda *a: cnt.__setitem__(0, cnt[0] + 1))
def run(seq, t0, t1, unit, n, d):
    u.mem_write(0x20000100, seq); sp = 0x20008000
    u.mem_write(sp, struct.pack("<qiII", t1, unit, n, d)[:20])
    u.reg_write(UC_ARM_REG_SP, sp); u.reg_write(UC_ARM_REG_LR, 0x30001)
    u.reg_write(UC_ARM_REG_R0, 0x20000100); u.reg_write(UC_ARM_REG_R2, t0 & 0xffffffff); u.reg_write(UC_ARM_REG_R3, (t0 >> 32) & 0xffffffff)
    cnt[0] = 0; u.emu_start(sym["bench_seq"] | 1, 0x30000); r = u.reg_read(UC_ARM_REG_R0)
    return r, cnt[0]
random.seed(1); idle = []; due = []; bad = 0
for i in range(3000):
    lanes = b""
    for _ in range(4):
        P = random.randint(1, 100); h = random.randint(1, P)
        lanes += bytes([P, h, random.randrange(P), random.randint(1, h), random.choice([50, 99]), random.randint(1, 127), 60, 0])
    seq = lanes + struct.pack("<iBBH", random.randint(0, 50), 0, 1, i)
    n, d = random.choice([(1, 1), (3, 2), (7, 4), (5, 4)]); unit = random.choice([60, 120, 240])
    t0 = random.randint(0, 4_000_000); t1 = t0 + 5         # 2.67 ms at 120 BPM = 5.1 ticks
    buf = ctypes.create_string_buffer(seq); h = H.bench_seq(buf, t0, t1, unit, n, d) & 0xffffffff
    r, c = run(seq, t0, t1, unit, n, d); bad += r != h
    (due if r else idle).append(c)
BLOCK = 128 / 48000 * 400e6
print("ARM vs host mismatches:", bad)
for name, v in (("no pulse due", idle), ("pulse due (4 lanes)", due)):
    print(f"{name}: avg {sum(v)/len(v):.0f}, max {max(v)} instructions, n={len(v)}")
for s in (1, 8, 16):
    print(f"{s} seqs: idle block {s*max(idle)*2/BLOCK*100:.2f} %, all due in one block {s*max(due)*2/BLOCK*100:.2f} % (2 cycles an instruction, 400 MHz)")
