"""LXR 1k3: the bank 2 write must not be starved of the watchdog, and Tools says why a write died.

The unit showed "!+2p" with 1k and 1k2: the unit reset inside the loader's flash write, twice. Two causes are closed here:
 H1  b2_present (the splash asks it on every frame) read bank 2 while the loader was erasing it. On the chip a read of a
     bank under erase holds the whole core until the erase ends (0.87 s); the window watchdog gives up after about 0.3 s.
 H2  the loader refreshed only stamp A of the watchdog supervisor's two stamps (0x2400a584); stamp B (0x2400a588) is the
     other task's, which is waiting on this one's file command for the whole write.
And the readout: after "!+2p" the reason (F W w B S ?), the phase (v 0-5 P H) and for F / W the PC.
Runs the loader as built in test_b2load.py's model of the card and the flash controller (its first half is reused as is).
"""
import struct

src = open("test_b2load.py").read()
exec(compile(src.split("# ---------------------------------------------------------------- the hook")[0], "test_b2load.py(head)", "exec"))
e.stub(e.sym["master_title"], value=0)
tools_labels = []
e.stub(0x080A3DEC, lambda: tools_labels.append((e.arg(0), e.cstr(e.arg(1)))))
uc.mem_write(0x24063000, b"12.3 GB\0")


def readout():
    """The Tools load readout itself (the middle label of the bar)."""
    tools_labels.clear()
    e.call("cpu_tools", 0x24062174, 0x24063000)
    return dict(tools_labels).get(0x24062174 - 0xA0, "")


WDG_GUI = 0x2400A588
WHY, PHASE = 0x388003D8, 0x388003DC
FAULT_REC, WDG_REC, BOOT_RSR = 0x38800F78, 0x38800FB8, 0x38800FDC
FAULT_MAGIC, WDG_MAGIC = 0x31544C46, 0x31474457
NOW = 0x1234
KEY = struct.unpack_from('<I', payload, 4)[0] ^ struct.unpack_from('<I', payload, 12)[0] ^ 0x54524934   # b2load.c's tries_key

if not WRITES:
    print("this build does not write bank 2: nothing to test")
    raise SystemExit(0)

# ---------------------------------------------------------------- H1: nobody reads bank 2 while the loader owns it
other = bytearray(payload)
struct.pack_into("<I", other, 12, struct.unpack_from("<I", payload, 12)[0] ^ 0x55)       # same id, wrong sum: b2_ok reads it all

seen = []
rd = uc.hook_add(UC_HOOK_MEM_READ, lambda *_a: seen.append(_a[2]), begin=B2, end=B2 + LIMIT - 1)


def present():
    seen.clear()
    mark_writes = []
    h = uc.hook_add(UC_HOOK_MEM_WRITE, lambda _u, _a, _ad, _s, v, _x: mark_writes.append(v & 0xFFFFFFFF), begin=MARK, end=MARK + 3)
    e.call("b2_present", count=400_000_000)
    uc.hook_del(h)
    return uc.reg_read(UC_ARM_REG_R0), list(seen), mark_writes


fresh(bank=bytes(other), chk=UNPAIRED | LOOKED, mark=0)
r, reads_, marks = present()
check("H1: once the loader has looked at an unpaired bank 2, b2_present does not read it (the splash asks every frame)",
      r == 0 and not reads_, (r, len(reads_)))
check("H1: ...and it leaves no mark of its own behind", NAME_MARK not in marks and word(MARK) == 0, (marks, hex(word(MARK))))
fresh(bank=bytes(other), chk=UNPAIRED, mark=0)
r, reads_, marks = present()
check("H1: before the loader has looked it still asks, as the lists need (reads bank 2 under the NAMING mark)",
      reads_ and marks[:1] == [NAME_MARK], (len(reads_), marks))
fresh(bank=payload, chk=PAIRED | LOOKED, mark=0)
r, reads_, marks = present()
check("H1: a paired bank 2 is answered as before", r == 1 and reads_, (r, len(reads_)))

# the splash call that was already inside its read when the loader began: the loader waits it out (bounded) before it erases
fresh(bank=b"", claim=True, mark=NAME_MARK)
first_erase = []
ev = uc.hook_add(UC_HOOK_MEM_WRITE, lambda _u, _a, ad, _s, v, _x: first_erase.append(word(MARK)) if ad == CR2 and v & SER and v & START
                 and not first_erase else None, begin=CR2, end=CR2 + 3)
t = {"n": 0}


def clear_mark(_u, _a, _ad, _s, _v, _x):                 # the screen task finishes its read a little way into the wait
    t["n"] += 1
    if t["n"] == 2000:
        uc.mem_write(MARK, struct.pack("<I", 0))


mh = uc.hook_add(UC_HOOK_MEM_READ, clear_mark, begin=MARK, end=MARK + 3)
poll()
uc.hook_del(mh)
uc.hook_del(ev)
check("H1: a b2_present that is mid-read when the loader starts is out (mark down) before the first erase",
      first_erase == [0] and flash.erased and not flash.bad, (first_erase, flash.erased))
fresh(bank=b"", claim=True, mark=NAME_MARK)
poll()
check("H1: a NAMING mark that never goes down does not hold the loader for ever (bounded wait, then it goes on)",
      flash.erased != [], flash.erased)
uc.hook_del(rd)

# ---------------------------------------------------------------- H2: both stamps are fresh at every erase and through the write
fresh(bank=b"", claim=True)
uc.mem_write(WDG_GUI, struct.pack("<I", 0))
at_erase = []
sh = uc.hook_add(UC_HOOK_MEM_WRITE, lambda _u, _a, ad, _s, v, _x: at_erase.append((word(WDG_DISK), word(WDG_GUI)))
                 if v & SER and v & START else None, begin=CR2, end=CR2 + 3)
ok = poll()
uc.hook_del(sh)
check("H2: both watchdog stamps hold the supervisor's counter at EVERY sector erase",
      ok and len(at_erase) == len(SPAN) and all(a == (NOW, NOW) for a in at_erase), at_erase)
check("H2: ...and at the end of the write", (word(WDG_DISK), word(WDG_GUI)) == (NOW, NOW), (word(WDG_DISK), word(WDG_GUI)))
fresh()
uc.mem_write(WDG_GUI, struct.pack("<I", 0))
poll()
check("H2: the stamps are touched only by the loader's own work: a paired boot's look at the file refreshes them once, nothing else",
      word(WDG_GUI) in (0, NOW), hex(word(WDG_GUI)))

# ---------------------------------------------------------------- LXR 1k4: nothing else runs while a sector is erased
# 1k3 on the unit: "!+2pw0" = the watchdog with no record in the FIRST erase: the core was held (a task or an interrupt read bank 2).
# Interrupts are masked for the whole erase and the loader feeds the dog itself, so nothing else can.
from unicorn import UC_ERR_OK
WWDG_CR = 0x50003000
try:
    uc.mem_map(0x50003000, 0x1000)
except Exception:
    pass                                              # already mapped by the head of test_b2load.py


def erase_run(initial_primask=0, erase_error=None, busy_polls=4):
    """One write with the controller BUSY for a few polls of each erase (the model finishes an erase at once otherwise). Returns what
    was seen at every erase: PRIMASK at START, the dog writes while the controller was busy, bank 2 reads while the erase ran."""
    fresh(bank=b"", claim=True)
    flash.erase_error = erase_error
    e.primask = initial_primask
    log, st = [], {"in": None, "polls": 0}

    def cr2(_u, _a, ad, _s, v, _x):
        if v & SER and v & START:
            st["in"] = {"primask": e.primask, "dog": [], "reads": 0, "n": (v >> 8) & 7}
            log.append(st["in"])
            st["polls"] = 0
            uc.mem_write(SR2, struct.pack("<I", flash.sr | 1))               # BSY up
        elif st["in"] is not None and v == 0x30:
            st["in"]["after_clear_primask"] = e.primask
            st["in"] = None

    def dog(_u, _a, ad, _s, v, _x):
        if st["in"] is not None:
            st["in"]["dog"].append(v & 0xFFFFFFFF)
            st["polls"] += 1
            if st["polls"] >= busy_polls:
                uc.mem_write(SR2, struct.pack("<I", flash.sr))               # the erase ends
    def rd(_u, _a, ad, _s, _v, _x):
        if st["in"] is not None:
            st["in"]["reads"] += 1

    def sr(_u, _a, ad, _s, _v, _x):                  # a loader that does not feed the dog still sees the erase end, after 60 polls
        if st["in"] is not None:
            st["polls"] += 0
            st["srr"] = st.get("srr", 0) + 1
            if st["srr"] >= 60:
                st["srr"] = 0
                uc.mem_write(SR2, struct.pack("<I", flash.sr))
    after = []                                                                # PRIMASK at the stamp the loader makes right after each erase
    hs = [uc.hook_add(UC_HOOK_MEM_WRITE, lambda *_a: after.append(e.primask) if st["in"] is None and flash.erased else None,
                      begin=WDG_DISK, end=WDG_DISK + 3), uc.hook_add(UC_HOOK_MEM_WRITE, cr2, begin=CR2, end=CR2 + 3), uc.hook_add(UC_HOOK_MEM_WRITE, dog, begin=WWDG_CR, end=WWDG_CR + 3),
          uc.hook_add(UC_HOOK_MEM_READ, rd, begin=B2, end=B2 + LIMIT - 1),
          uc.hook_add(UC_HOOK_MEM_READ, sr, begin=SR2, end=SR2 + 3)]
    ok = poll()
    for h in hs:
        uc.hook_del(h)
    return ok, log, after


ok, log, after = erase_run()
check("1k4: interrupts are masked (PRIMASK 1) when EVERY sector erase starts", ok and len(log) == len(SPAN) and all(x["primask"] == 1 for x in log),
      [x["primask"] for x in log])
check("1k4: the loader feeds the window watchdog (0xff) at least 3 times while each erase is busy",
      all(len(x["dog"]) >= 3 and set(x["dog"]) == {0xFF} for x in log), [x["dog"] for x in log])
check("1k4: no read of bank 2 happens while an erase runs", all(x["reads"] == 0 for x in log), [x["reads"] for x in log])
check("1k4: PRIMASK is back to 0 right after each erase (the loader's stamp that follows it)", len(after) >= len(SPAN) and set(after[:len(SPAN)]) == {0}, after)
ok, log, after = erase_run(initial_primask=1)
check("1k4: ...and to 1 when it was 1 before (it restores what it saved, it does not just clear)", set(after[:len(SPAN)]) == {1}, after)
ok, log, after = erase_run(erase_error=0)
check("1k4: an erase that reports an error: the write is given up ('r'), PRIMASK restored to 0, no later erase",
      not ok and after[:1] == [0] and word(DIAG) == ord("r") and len(log) == 1, (ok, after, hex(word(DIAG)), len(log)))

# ---------------------------------------------------------------- a normal write still restarts once and pairs
fresh(bank=b"", claim=True)
again = poll()
check("a normal write still erases, programs, reads back and asks for ONE restart", again and flash.erased == SPAN and bank2() == payload
      and not flash.bad and word(DIAG) == 0 and word(PHASE) == ord("H"), (again, flash.erased, hex(word(DIAG)), hex(word(PHASE))))
fresh(bank=payload, tries=(word(TRIES_ID), 1), claim=True)
poll()
check("...and the boot after finds it paired and has nothing to say", state() & 3 == PAIRED and not readout().startswith("!"), readout())

# ---------------------------------------------------------------- the phase letter says how far it got
for what, stop, want in (("the erase of sector 0", lambda: flash.erased == [0], "0"), ("the third erase", lambda: len(flash.erased) == 3, "2"),
                         ("the first words", lambda: len(flash.words) >= 100, "P")):
    fresh(bank=b"", claim=True)
    cut = uc.hook_add(UC_HOOK_MEM_WRITE, lambda *_a, stop=stop: uc.emu_stop() if stop() else None, begin=CR2, end=B2 + LIMIT - 1)
    uc.emu_start(e.sym["b2_load_poll"] | 1, 0x0807FFF0, count=2_000_000_000)
    uc.hook_del(cut)
    check(f"phase: a reset during {what} leaves '{want}'", word(PHASE) == ord(want) and word(DIAG) == ord("p"), (hex(word(PHASE)), hex(word(DIAG))))
fresh(bank=b"", claim=True)
flash.word_error = 0
cut = uc.hook_add(UC_HOOK_MEM_WRITE, lambda *_a: uc.emu_stop() if len(flash.words) >= 3000 else None, begin=B2, end=B2 + LIMIT - 1)
uc.emu_start(e.sym["b2_load_poll"] | 1, 0x0807FFF0, count=2_000_000_000)
uc.hook_del(cut)


# ---------------------------------------------------------------- the reason text, from the records the reset left
shots = []
RSR_WWDG, RSR_POR, RSR_BOR, RSR_SFT = 1 << 28, 1 << 23, 1 << 21, 1 << 24
for what, kw, want in (("a fault record: F + its PC", dict(phase="P", fault=0x080A1234), "FP"),
                       ("a watchdog record: W + its PC", dict(phase="1", wdg=0x0808A37C), "W1"),
                       ("the dog with no record: w (the core was frozen)", dict(phase="0", rsr=RSR_WWDG), "w0"),
                       ("a power-on reset: B", dict(phase="2", rsr=RSR_POR), "B2"),
                       ("a brown-out: B", dict(phase="H", rsr=RSR_BOR), "BH"),
                       ("a software reset with no record: S", dict(phase="P", rsr=RSR_SFT), "SP"),
                       ("nothing to go on: ?", dict(phase="v", rsr=0), "?v")):
    fresh(bank=b"", file=None, claim=True, tries=(0xA5A5A5A5, 0xA5A5A5A5))
    uc.mem_write(DIAG, struct.pack("<I", ord("p")))
    uc.mem_write(PHASE, struct.pack("<I", ord(kw["phase"])))
    uc.mem_write(WHY, struct.pack("<I", 0))
    uc.mem_write(BOOT_RSR, struct.pack("<I", kw.get("rsr", 0)))
    uc.mem_write(FAULT_REC, struct.pack("<2I", FAULT_MAGIC, kw["fault"]) if "fault" in kw else bytes(8))
    uc.mem_write(WDG_REC, struct.pack("<2I", WDG_MAGIC, kw["wdg"]) if "wdg" in kw else bytes(8))
    poll()
    uc.mem_write(TRIES_N, struct.pack("<I", 2))
    uc.mem_write(TRIES_ID, struct.pack("<I", KEY))
    text = readout()
    pc = {"F": "1234", "W": "A37C"}.get(want[0], "")
    shots.append(text)
    check(f"reason: {what}", text.startswith("!") and "p" + want + pc in text.replace("+2", "+2"), text)

# the reason outlives a power cycle: the next boot's RSR must not overwrite it
fresh(bank=b"", file=None, claim=True)
uc.mem_write(DIAG, struct.pack("<I", ord("p")))
uc.mem_write(PHASE, struct.pack("<I", ord("1")))
uc.mem_write(WHY, struct.pack("<I", 0))
uc.mem_write(BOOT_RSR, struct.pack("<I", RSR_WWDG))
uc.mem_write(FAULT_REC, bytes(8))
uc.mem_write(WDG_REC, bytes(8))
poll()
kept = word(WHY)
fresh(bank=b"", file=None, claim=True)
uc.mem_write(DIAG, struct.pack("<I", ord("p")))
uc.mem_write(WHY, struct.pack("<I", kept))
uc.mem_write(BOOT_RSR, struct.pack("<I", RSR_POR))
poll()
check("reason: kept across a later power-on boot (not replaced by that boot's reset cause)", word(WHY) == kept and chr(word(WHY) >> 24) == "w",
      hex(word(WHY)))
# a new write attempt wipes it and the records, so what is shown later belongs to that write
fresh(bank=b"", claim=True, tries=(0xA5A5A5A5, 0xA5A5A5A5))
uc.mem_write(WHY, struct.pack("<I", kept))
uc.mem_write(FAULT_REC, struct.pack("<2I", FAULT_MAGIC, 0x08001234))
uc.mem_write(WDG_REC, struct.pack("<2I", WDG_MAGIC, 0x08005678))
cut = uc.hook_add(UC_HOOK_MEM_WRITE, lambda *_a: uc.emu_stop() if flash.erased else None, begin=CR2, end=CR2 + 3)
uc.emu_start(e.sym["b2_load_poll"] | 1, 0x0807FFF0, count=2_000_000_000)
uc.hook_del(cut)
check("reason: a new attempt clears the old reason and both records before it erases",
      word(WHY) == 0 and word(FAULT_REC) == 0 and word(WDG_REC) == 0 and word(DIAG) == ord("p"),
      (hex(word(WHY)), hex(word(FAULT_REC)), hex(word(WDG_REC))))

# the 1j2 letters are still what they were when nothing died
fresh(bank=b"", claim=True)
flash.word_error = 1024
poll()
check("1j2: a word that will not program is still 'w' and carries no reason", readout()[:5] == "!+1w " and word(WHY) == 0, readout())

import json
json.dump(shots, open("out/tools_texts.json", "w"))      # test_b2fix_png.py draws these
print(f"\n{fails} failure(s)")
raise SystemExit(1 if fails else 0)
