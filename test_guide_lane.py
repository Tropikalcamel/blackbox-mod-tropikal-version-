"""GEN Follow, Master guide: is a sequence that never played in sm->last[] after a project load? (guideplay.c finds Seq 1 and the master there)

Real code: stock's upload of a cell to the engine (FUN_080985a0, what the project load runs for every cell and layer) on test_drumapp.py's
rig (the real loader, the app's data). Stubbed there: the engine's command send (recorded). Checked: after a project that holds only cell
(0, 0), the upload of Seq 1, Seq 2 and Seq 16, which the file never named, sends the arp's seven settings at their defaults: the messages
seqmod.c's seqmod_msg takes (seqmod_lane_in(..., 1) there puts the sequence in sm->last[]; test_guide_play.py runs that handler). The
cells that are not sequences (0x105, 0x10f) send none. NOT run: the engine's own message loop on a real object (source: 0x0805ed64).
"""
import struct
import sys

src = open("test_drumapp.py", encoding="utf-8").read()
i = src.index('check("a project loads"')
j = src.index("\n", i)
G = {"__name__": "lane"}
exec(compile(src[:j + 1], "test_drumapp.py", "exec"), G)
e, r, eng, REF, APP, fails = G["e"], G["r"], G["eng"], G["REF"], G["APP"], G["fails"]
ARP = {0x16D: "on", 0x195: "type", 0x196: "spd", 0x13D: "oct", 0x1F1: "gate", 0x179: "ratch", 0x17D: "chance"}
DEF = {"on": 0, "type": 0, "spd": 10, "oct": 0, "gate": 64, "ratch": 0, "chance": 10}
for label, cell in (("Seq 1", 0x100), ("Seq 2", 0x101), ("Seq 16", 0x113)):
    eng.clear()
    e.uc.mem_write(REF, struct.pack("<IHH", 0x080CFBA4, cell, 0))
    r.call(0x080985A0, APP, REF, 0)
    got = {ARP[x[2]]: x[3] for x in eng if x[0] == "param" and x[2] in ARP}
    ok = got == DEF
    print(("PASS " if ok else "FAIL ") + f"the upload of {label} (never named by the file) sends the arp's defaults to the engine" + ("" if ok else f"  [{got}]"))
    fails += not ok
for label, cell in (("an Automation cell (0x105)", 0x105), ("0x10f", 0x10F)):
    eng.clear()
    e.uc.mem_write(REF, struct.pack("<IHH", 0x080CFBA4, cell, 0))
    r.call(0x080985A0, APP, REF, 0)
    ok = not any(x[0] == "param" and x[2] in ARP for x in eng)
    print(("PASS " if ok else "FAIL ") + f"{label}: no arp message (not a sequence)")
    fails += not ok
sys.exit(1 if fails else 0)
