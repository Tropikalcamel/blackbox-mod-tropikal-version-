"""Stage 0c.2 MIDI bank by bank swap (src/seqbank.c: seqbank_cell / rekey / nodes / hold and their thunks).

Real code: stock's fw_cell (FUN_08097ce8) patched, our thunks. Stubbed: the permanent allocator, the store reset /
list init / set type / list clear the MSeq cells are made with, the sequence constructor / init and the connect.
NOT run: stock screens working on the swapped cells, the engine playing an MSeq, MIDI out (unit checks).
"""
import struct
import sys

from unicorn.arm_const import UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, \
    UC_ARM_REG_R5, UC_ARM_REG_R7, UC_ARM_REG_R9, UC_ARM_REG_R10, UC_ARM_REG_SP, UC_ARM_REG_LR

sys.path.insert(0, "patches")
from emu import STACK, Emu
from thumb import bw

e = Emu("out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin",
        "out/cave.elf")
e.uc.mem_map(0x38800000, 0x1000)
e.uc.mem_map(0xC0000000, 0x100000)
e.uc.mem_map(0x58024000, 0x1000)
e.uc.mem_map(0x58020000, 0x1000)
BLOCK = 0xC0000000
e.w32(0x38800F70, BLOCK)
e.w32(0x38800F74, BLOCK ^ 0x5052534D)
e.uc.mem_write(BLOCK + 0x56800 + 0x3E110, bytes(0x1000))
APP, POOL, PERM = 0x24020088, 0x24030000, 0xC0080000
fails = 0
perm = {"next": PERM}
made = []


def alloc():
    a = perm["next"]
    perm["next"] += (e.arg(0) + 15) & ~15
    e.ret(a)


e.stub(0x0804436C, alloc)
e.stub(0x080949E4, lambda: made.append(("reset", e.arg(0))))
e.stub(0x08063AFC, lambda: made.append(("list", e.arg(0), e.arg(1), e.arg(2))))
e.stub(0x08094A1C, lambda: made.append(("type", e.arg(0), e.r8(e.arg(1)))))
e.stub(0x08063CC0, lambda: made.append(("clear", e.arg(0))))


def check(name, ok, detail=""):
    global fails
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {detail}"))
    fails += 0 if ok else 1


def at(a, n):
    return bytes(e.uc.mem_read(a, n))


def screen(s):
    e.uc.mem_write(APP + 0x8CA4, bytes([s]))


def press_to(bank):                                   # SEQS presses until the bank is `bank` (set_screen stubbed)
    e.stub(0x0809EAEC, lambda: None)
    screen(0x2C)
    for _ in range(3):
        if e.r8(BLOCK + 0x56800 + 0x3E110 + bank_off) == bank:
            return
        e.call("seqbank_pressed", APP, 0x2C, 0, 0)


REF = 0x24071000


def cell(id_, pattern=0):
    e.uc.mem_write(REF, struct.pack("<IHH", 0x080CFBA4, id_, 0))
    e.call(0x08097CE8, APP, REF, pattern)
    return e.uc.reg_read(UC_ARM_REG_R0)


# where the bank byte sits: hits_used at 2568, hit[32] x 24 from 2576 -> bank at 3344
bank_off = 2576 + 32 * 24
e.uc.mem_write(APP, bytes(0x9000))
e.w32(APP + 0x1C00 + 0x18 + 0x10, POOL)
stock00 = APP + 0x1C00
check("fw_cell @0x08097ce8 branches to seqbank_cell_thunk", at(0x08097CE8, 4) == bw(0x08097CE8, e.sym["seqbank_cell_thunk"]))
check("Internal bank: Seq 1 (id 0x100) is stock's cell, pattern 2 at +0x58", cell(0x100, 2) == stock00 + 0x58, hex(cell(0x100, 2)))
check("Internal bank: a pad (0x000) and row 2 col 3 (0x123) as stock",
      cell(0x000) == stock00 and cell(0x123) == stock00 + 2 * 0x370 + 3 * 0xB0)
press_to(1)
check("MIDI bank on SEQS: the bank byte is 1", e.r8(BLOCK + 0x56800 + 0x3E110 + bank_off) == 1)
made.clear()
m1 = cell(0x100, 0)
check("MIDI bank on SEQS: Seq 1's id gets an MSeq cell in the permanent pool", m1 >= PERM and m1 < PERM + 0x10000, hex(m1))
check("... the 16 cells made once, as the app constructor does: reset, list on the app's pool, type 0x47, clear, per "
      "pattern store", len(made) == 64 * 4 and made[:4] == [("reset", m1), ("list", m1 + 0x18, POOL, 0), ("type", m1, 0x47),
                                                         ("clear", m1 + 0x18)], made[:4])
made.clear()
check("... MSeq 6 (row 1, col 1), pattern 3: its own store", cell(0x111, 3) == m1 + 5 * 0xB0 + 3 * 0x2C and not made)
check("... a pad id and column 4 stay stock's", cell(0x011) == stock00 + 0x370 + 0xB0 and cell(0x104) == stock00 + 4 * 0xB0)
for s, name in ((0x02, "PADS"), (0x2E, "MIX"), (0x07, "PSET"), (0x25, "TOOLS")):
    screen(s)
    check(f"MIDI bank but on {name}: Seq 1 is stock's again (save, load, mixer never see the swap)", cell(0x100) == stock00)
screen(0x2B)
check("MIDI bank on KEYS (the piano roll): the MSeq", cell(0x100) == m1)
screen(0x02)
check("a layer-8 id (an MSeq's own, from its engine messages) is the MSeq on any screen", cell(0x800) == m1
      and cell(0x833) == m1 + 15 * 0xB0)

# re-addressing, through the queue thunks (stopped where they rejoin stock)
MSG = 0x24072000


def q(thunk, stop, off, key, scr):
    screen(scr)
    e.uc.mem_write(MSG, bytes(0x30))
    e.w32(MSG + off, key)
    e.uc.reg_write(UC_ARM_REG_SP, STACK - 0x100)
    e.uc.reg_write(UC_ARM_REG_R0, 0x24000000)
    e.uc.reg_write(UC_ARM_REG_R1, MSG)
    e.uc.reg_write(UC_ARM_REG_LR, 0x0804C5CF)
    e.uc.emu_start(e.sym[thunk] | 1, stop, count=100_000)
    return e.r32(MSG + off) & 0xFFFFFFFF, e.uc.reg_read(UC_ARM_REG_PC), e.uc.reg_read(UC_ARM_REG_R1)


check("queue posts patched (settings @0x08051738, notes @0x08051788)", at(0x08051738, 4) == bw(0x08051738, e.sym["seqbank_q1_thunk"])
      and at(0x08051788, 4) == bw(0x08051788, e.sym["seqbank_q2_thunk"]))
check("settings to Seq 6 (0x10101) while the MIDI bank is edited: to MSeq 6 (0x80101), on into stock with the message",
      q("seqbank_q1_thunk", 0x0805173E, 8, 0x10101, 0x2C) == (0x80101, 0x0805173E, MSG))
check("a note to Seq 1 (key at +0x1c) on KEYS: to MSeq 1", q("seqbank_q2_thunk", 0x0805178C, 0x1C, 0x10000, 0x2B)[:2] == (0x80000, 0x0805178C))
check("the same on PSET (no swap): untouched", q("seqbank_q1_thunk", 0x0805173E, 8, 0x10101, 0x07)[0] == 0x10101)
check("a pad key (layer 0) or column 4: untouched", q("seqbank_q1_thunk", 0x0805173E, 8, 0x00101, 0x2C)[0] == 0x00101
      and q("seqbank_q1_thunk", 0x0805173E, 8, 0x10400, 0x2C)[0] == 0x10400)
press_to(0)
check("Internal bank on SEQS: untouched", q("seqbank_q1_thunk", 0x0805173E, 8, 0x10101, 0x2C)[0] == 0x10101)
screen(0x2C)
check("Internal bank: Seq 1 is stock's", cell(0x100) == stock00)

# the 16 MSeq nodes after Internal Seq 16 (as the proof's follower)
COUNTER, LIST, TABLE, VT, INIT, SEQ16 = 0x24040000, 0x24041000, 0x24042000, 0x24050000, 0x24051111, 0x24060000
nodes = []
e.stub(0x0805C518, lambda: nodes.append(e.arg(0)))
e.stub(0x0805C674, lambda: None)
links = []
CONNECT = 0x24052001
e.uc.mem_write(CONNECT - 1, b"\x70\x47")
e.stub(CONNECT - 1, lambda: links.append((e.arg(0), e.arg(1))))
for a in (COUNTER, LIST, SEQ16):
    e.uc.mem_write(a, bytes(0x1000))
e.uc.mem_write(TABLE, bytes(0x14000))
e.w32(VT + 0x18, CONNECT)
e.w32(SEQ16, VT)
e.w32(LIST + 0xC08, SEQ16)
e.w32(LIST + 0xC0C, SEQ16)
e.w32(COUNTER + 0x8D0, 30)
e.w32(COUNTER + 0x7CC, 77)


def builder():
    sp = STACK - 0x200
    e.w32(sp, INIT)
    for reg, v in ((UC_ARM_REG_SP, sp), (UC_ARM_REG_R3, COUNTER), (UC_ARM_REG_R10, LIST), (UC_ARM_REG_R9, TABLE),
                   (UC_ARM_REG_R7, SEQ16)):
        e.uc.reg_write(reg, v)
    e.uc.emu_start(e.sym["seqbank_nodes_thunk"] | 1, 0x080529F0, count=2_000_000)
    return e.uc.reg_read(UC_ARM_REG_R7)


real_alloc = e.stubs[0x0804436C]


def node_alloc():
    if e.arg(0) == 0xCB8:
        for i in range(0, 0xCB8, 4):
            e.w32(perm["next"] + i, 0)
        e.w32(perm["next"], VT)
    real_alloc()


e.stubs[0x0804436C] = lambda: node_alloc()
check("builder @0x080529ec branches to seqbank_nodes_thunk", at(0x080529EC, 4) == bw(0x080529EC, e.sym["seqbank_nodes_thunk"]))
last = builder()
keys = [e.r32(n + 0x18) for n in nodes]
check("16 MSeq nodes of stock's sequence class, keyed 0x8_0000 | col << 8 | row (MSeq 1 .. 16)",
      len(nodes) == 16 and keys == [0x80000 | (i % 4) << 8 | i // 4 for i in range(16)], [hex(k) for k in keys])
check("... chained Seq 16 -> MSeq 1 -> .. -> MSeq 16, the builder going on from MSeq 16",
      links == [(SEQ16, nodes[0])] + [(nodes[i], nodes[i + 1]) for i in range(15)] and last == nodes[15])
check("... all routed (router count 30 -> 46), pad output off", e.r32(COUNTER + 0x8D0) == 46
      and all(e.r8(n + 0x59) == 0 for n in nodes))
check("... stock's key counter untouched", e.r32(COUNTER + 0x7CC) == 77)
links.clear()
before = list(nodes)
e.w32(COUNTER + 0x8D0, 30)
builder()
check("a rebuild (project load): the same 16 found again, none made, routed and chained again",
      nodes == before and len(links) == 16 and e.r32(COUNTER + 0x8D0) == 46)
e.uc.mem_write(nodes[3] + 0x59, b"\x01")
e.call("seqbank_hold", nodes[3])
check("hold: an MSeq's pad output back off", e.r8(nodes[3] + 0x59) == 0)
e.uc.mem_write(SEQ16 + 0x59, b"\x01")
e.call("seqbank_hold", SEQ16)
check("hold: an Internal sequence untouched", e.r8(SEQ16 + 0x59) == 1)

print(f"\n{fails} failure(s)")
sys.exit(1 if fails else 0)
