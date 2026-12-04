"""SEQ 0n.3: replace while recording with the live arp (arp.c arp_replace), under Unicorn.

On the unit (0n.2) the live arp's notes recorded into the sequence, as the user wants, but on a short loop the last
pass's notes played again under the new ones. Now, while the live arp holds notes, a RECORDING sequence's notes that
come due in a block are skipped (the play index moves past them, so they do not sound) and queued for the GUI task
to delete in the app (keystrip2.c replace_deletes, checked in test_keystrip.py).

Real code: arp_replace (bank 2). Built by hand: the engine's sequence object (record flags + 0x51 / + 0x5f, cell code
+ 0x18, playing pattern + 0xc20) and its pattern's note list (as test_seqfix.py builds it).
NOT checked here: the unit's recorder flags' meaning beyond FUN_0805c810's test of them, and the app's delete.
"""
import struct
import sys

import arpoffs
from emu import Emu

IMG = "out/solo+slice+duck+chord+cond+filter+cpu+od+comp+seqfix+seqmod+fx2+munchi+master+fault+cave/BLACKBOX.bin"
e = Emu(IMG, "out/cave.elf")
O = arpoffs.offsets()
A, SEQ, HANDLES, POOLOBJ, POOL = 0x24050000, 0x24040000, 0x24044000, 0x24045000, 0x24046000
PAT = SEQ + 0x320 + 2 * 0x48                     # pattern C's slot
LIST = PAT + 0xC
fails = 0


def check(label, cond, detail=""):
    global fails
    print(("PASS " if cond else "FAIL ") + label + (f"  [{detail}]" if not cond else ""))
    fails += not cond


def build(starts, index, recording=True, base=0):
    e.uc.mem_write(SEQ, bytes(0x1000))
    e.uc.mem_write(POOL, bytes(0x18 * 64))
    for i, st in enumerate(starts):
        e.uc.mem_write(POOL + 0x18 * i, struct.pack("<BBHIII", 1, 0, 0, st, 480, 100 + i) + bytes(8))
        e.uc.mem_write(HANDLES + 2 * i, struct.pack("<H", i))
    e.uc.mem_write(LIST, struct.pack("<IIIII", HANDLES, len(starts), index, 0, POOLOBJ))
    e.uc.mem_write(POOLOBJ, struct.pack("<IIHH", POOL, len(starts), len(starts), 64))
    e.uc.mem_write(PAT + 0x38, struct.pack("<q", base))
    e.uc.mem_write(PAT + 0x40, struct.pack("<H", 2))
    e.w32(SEQ + 0xC20, PAT)
    e.w32(SEQ + 0x18, (1 << 16) | (1 << 8) | 2)  # the engine's code for sequence 0x112 (row 1, column 2)
    e.uc.mem_write(SEQ + 0x51, bytes([1 if recording else 0]))
    e.uc.mem_write(SEQ + 0x5F, bytes([1 if recording else 0]))


def reset_arp(keys=0x112):
    e.uc.mem_write(A, bytes(O["size"]))
    e.uc.mem_write(A + O["live.replace"], bytes([1]))
    e.uc.mem_write(A + O["live.keys_cell"], struct.pack("<H", keys))


def block(now):
    e.call("arp_replace", A, SEQ, now & 0xFFFFFFFF, (now >> 32) & 0xFFFFFFFF)


def queued():
    w, r = e.r8(A + O["live.del_w"]), e.r8(A + O["live.del_r"])
    out = []
    for i in range(r, w):
        cell, pat, _, nid = struct.unpack("<HBBI", bytes(e.uc.mem_read(A + O["live.del"] + 8 * (i % 32), 8)))
        out.append((cell, pat, nid))
    return out


index = lambda: e.r32(LIST + 8)

check("arp_replace is in bank 2", e.sym["arp_replace"] >= 0x08100000)
check("the arp's state still fits its 0x2000", O["size"] <= 0x2000, O["size"])

# a recording sequence, notes every 480 ticks; the first block only starts the window
build([0, 480, 960, 1440, 1920], 0)
reset_arp()
block(10)
check("the first block: nothing skipped, nothing queued (the window starts)", index() == 0 and queued() == [])
e.w32(LIST + 8, 1)                                # the player played the note at 0 in that block
block(1000)
check("the next block (10 .. 1000): the old notes at 480 and 960 skipped (index past them) and queued for delete",
      index() == 3 and queued() == [(0x112, 2, 101), (0x112, 2, 102)], (index(), queued()))
block(1400)
check("a block with nothing due: nothing more", index() == 3 and len(queued()) == 2, (index(), queued()))
block(1500)
check("1400 .. 1500: the note at 1440", index() == 4 and queued()[-1] == (0x112, 2, 103), (index(), queued()))

# a note just recorded behind the window (added at 1450 after the playhead passed): stock's, not deleted
build([0, 480, 1450, 1920], 2)
reset_arp()
block(1500)
block(1600)
check("a note behind the window (just recorded on this pass): left to stock, not queued", index() == 2 and queued() == [],
      (index(), queued()))

# the loop went round: the window starts again from the loop's start
build([0, 480, 960], 3, base=0)
reset_arp()
block(1400)
e.uc.mem_write(PAT + 0x38, struct.pack("<q", 1920))   # the player's wrap: the new pass's loop start
e.w32(LIST + 8, 0)
block(1920 + 600)
check("after the wrap: the window from the loop's start, the notes at 0 and 480 skipped",
      index() == 2 and [q[2] for q in queued()] == [100, 101], (index(), queued()))

# not recording: stock
build([0, 480, 960], 1, recording=False)
reset_arp()
block(10)
block(1000)
check("the sequence not recording: nothing skipped, nothing queued", index() == 1 and queued() == [], (index(), queued()))

# another sequence recording (not the one on Keys): stock
build([0, 480, 960], 1)
reset_arp(keys=0x113)
block(10)
block(1000)
check("a recording sequence that is not the Keys one: nothing skipped, nothing queued", index() == 1 and queued() == [],
      (index(), queued()))

# the queue full: the rest are left to play
build(list(range(0, 480 * 40, 480)), 0)
reset_arp()
block(0)
block(480 * 40)
check("the queue holds 32: the 33rd and on are left to play (deleted on a later pass)",
      len(queued()) == 32 and index() == 32, (len(queued()), index()))

print()
print(f"{fails} failure(s)")
sys.exit(1 if fails else 0)
