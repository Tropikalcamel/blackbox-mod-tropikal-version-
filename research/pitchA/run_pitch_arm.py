"""Run the ARM build of the pitch engine (pitch_arm.c + gen_pitch.c + gen_keys.c + the firmware's gen_engine.c)
under Unicorn, one golden vector at a time, and write the same lines pitch_check.c would print.

The PC has no host C compiler, so this replaces "gcc pitch_check.c" there. It also checks what the host build
cannot: the code compiled with bank 2's real flags (ARM GCC 15.2.1, -Os, -ffreestanding, no libc).

usage: python run_pitch_arm.py golden.json out.txt [s]      (s = stepped Evolve, v52)
Prints the deepest stack use seen over all vectors.
"""
import json, os, re, subprocess, sys
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_MODE_MCLASS
from unicorn.arm_const import UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_R0, UC_ARM_REG_PC

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, 'out'); os.makedirs(OUT, exist_ok=True)
SRC = os.path.normpath(os.path.join(HERE, '..', '..', 'src'))
CC = 'arm-none-eabi-gcc'
FLAGS = ['-mcpu=cortex-m7', '-mthumb', '-mfloat-abi=hard', '-mfpu=fpv5-d16', '-Os', '-ffreestanding', '-nostdlib',
         '-fno-builtin', '-Wall', '-Wextra', '-Werror', '-DGEN_PITCH_CENTS=0', '-I', SRC]

def build():
    objs = []
    for src in [os.path.join(HERE, 'pitch_arm.c'), os.path.join(SRC, 'gen_pitch.c'), os.path.join(SRC, 'gen_keys.c'),
                os.path.join(SRC, 'gen_engine.c')]:
        o = os.path.join(OUT, os.path.basename(src)[:-2] + '.o')
        subprocess.check_call([CC] + FLAGS + ['-fstack-usage', '-c', src, '-o', o])
        objs.append(o)
    elf = os.path.join(OUT, 'pitch_arm.elf')
    subprocess.check_call([CC] + FLAGS + ['-T', os.path.join(HERE, 'link_arm.ld'), '-o', elf] + objs + ['-lgcc'])
    for sec in ('.text', '.data'):
        subprocess.check_call(['arm-none-eabi-objcopy', '-O', 'binary', '-j', sec, elf, os.path.join(OUT, sec[1:] + '.bin')])
    syms = {}
    for line in subprocess.check_output(['arm-none-eabi-nm', elf]).decode().splitlines():
        p = line.split()
        if len(p) == 3: syms[p[2]] = int(p[0], 16)
    hdr = subprocess.check_output(['arm-none-eabi-objdump', '-h', elf]).decode()
    sec = {m.group(1): int(m.group(2), 16) for m in re.finditer(r'\s\d+\s+(\.\w+)\s+[0-9a-f]+\s+([0-9a-f]+)', hdr)}
    return syms, sec

def main():
    gold, outp = sys.argv[1], sys.argv[2]
    stepped = len(sys.argv) > 3 and sys.argv[3] == 's'
    syms, sec = build()
    vec = json.load(open(gold))['vec']
    mu = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
    mu.mem_map(0x08100000, 1 << 20); mu.mem_map(0x24000000, 512 << 10)
    mu.mem_write(0x08100000, open(os.path.join(OUT, 'text.bin'), 'rb').read())
    data = open(os.path.join(OUT, 'data.bin'), 'rb').read()
    if data: mu.mem_write(sec['.data'], data)
    STOP = 0x08100000 + (1 << 20) - 16            # return address: the harness stops there
    STACK_TOP, STACK_LEN = 0x24080000, 16 << 10
    base = b''.join  # noqa
    deepest = 0; lines = []
    for x in vec:
        p, P = x['p'], x['p']['pitch']
        v = [p['dum']['density'], p['dum']['spread'], p['dum']['rotation'], p['dum']['drive'], p['dum']['seed'] & 0xffffffff,
             p['tak']['density'], p['tak']['spread'], p['tak']['rotation'], p['tak']['life'], p['tak']['seed'] & 0xffffffff,
             p['grid'], p['clapMacro'], p['coupling'], p['dyn'], p['meter'], p['grouping'], p['seqLength'], p['bar'],
             P['stab'], P['evolve'], P['range'], P['grav'], P['wire'], P['orn'], P['intiqal'], P['scale'], P['root'],
             P['motif'], P['phrase'], P['follow'], P['rangemode'], P['gravdir'], P['evomode'], 1 if P['chordOn'] else 0,
             P['lock'], P['seed'] & 0xffffffff]
        mu.mem_write(syms['g_in'], b''.join((int(n) & 0xffffffff).to_bytes(4, 'little') for n in v))
        mu.mem_write(STACK_TOP - STACK_LEN, b'\xa5' * STACK_LEN)
        mu.reg_write(UC_ARM_REG_SP, STACK_TOP); mu.reg_write(UC_ARM_REG_LR, STOP | 1); mu.reg_write(UC_ARM_REG_R0, 1 if stepped else 0)
        mu.emu_start(syms['pc_run'] | 1, STOP)
        st = bytes(mu.mem_read(STACK_TOP - STACK_LEN, STACK_LEN))
        used = STACK_LEN - (len(st) - len(st.lstrip(b'\xa5')))
        deepest = max(deepest, used)
        n = mu.reg_read(UC_ARM_REG_R0)
        lines.append(bytes(mu.mem_read(syms['g_out'], n)).decode())
    open(outp, 'w', newline='\n').write('\n'.join(lines) + '\n')
    print(f'{len(vec)} vectors run, deepest stack {deepest} B (pc_run frame included)')

if __name__ == '__main__':
    main()
