"""LFO 1 on a pad without a sample, which is what an LXR pad is.

The bug this guards: stock builds a pad's settings store (0x08094a1c) from the cell type. Type 3, a pad with a sample, has
the LFO 1 settings 8..0xd; type 0x4c, a pad without one, had none of them, and stock's setter 0x08093ecc drops a setting
the store does not have. So on an LXR pad every LFO 1 knob went back to 0, while LFO 2 and 3 (0x1a9..0x1b0) worked.
lfo1_defaults (lxr_fx.c, from the hook @0x0809423c) adds them. test_lxr_tabs.py did not see it: its pads are type 3.

The unit is test_lxr_tabs.py's own: everything in that file up to its first check section runs here (the stock view, the
app's set handler, the knob turns; its stubs are listed there). Pad 1 is then rebuilt as type 0x4c.
Stock's own 3.1.9 image, in a second emulator, says what a type 3 store held before the mod.
Not covered: the audio engine's calls (lxr_block_update_b2 is called here with the pad's store, as the engine does), and
the sample load and removal around the type change 0x0809d308.
The last checks take the six settings out of the store (emulator only) and must see the old bug.

    python3 test_lxr_nosample.py
"""
import os
import struct
import sys

os.chdir(os.path.dirname(os.path.abspath(__file__)))
_src = open("test_lxr_tabs.py", encoding="utf-8").read()
_end = _src.find("\n# ---- 1. the tab bar ----")
if _end < 0:
    sys.exit("FAIL test_lxr_tabs.py has no '1. the tab bar' section: the shared setup cannot be found")
exec(compile(_src[:_end], "test_lxr_tabs.py", "exec"))                # check, e, uc, open_view, app_set, turn, knob_page ...
from unicorn.arm_const import UC_ARM_REG_S0  # noqa: E402

SAMPLE, EMPTY = 3, 0x4C                       # cell types: a pad with a sample, a pad without
WAVE, RATE, BEAT_RATE, DEPTH, SYNC, TRIG = LFO1 = (8, 9, 0xA, 0xB, 0xC, 0xD)
NEW, NEW_STOCK = 0xC3800000, 0x24070000       # a cell of our own: this build's, stock's
SCRATCH = APP + 0x8DA8                        # the app's copy of the old cell in a type change
PAD = APP_PADS + LXR_PAD * 0x30


# ---- stores ----
def entries(em, cell):
    p = em.r32(cell + 4) & 0xFFFFFFFF
    return [(em.r16(p + 8 * i), em.r32(p + 8 * i + 4)) for i in range(em.r16(cell + 0xA))]


def build(em, cell, kind, msg=MSG):
    em.w32(msg, kind)
    em.call(0x08094A1C, cell, msg, count=50_000_000)


def fresh(em, cell, kind):
    em.uc.mem_write(cell, bytes(0x300))
    em.call(0x08090298, cell, count=200_000_000)                      # the constructor (16 cells)
    build(em, cell, kind)
    return entries(em, cell)


def lfo1_errors(got, want):
    """-> what is wrong with the LFO 1 settings of a store, against the values of another"""
    want = dict(want)
    return [f"{p:#x}: {[v for i, v in got if i == p]}, wanted one {want.get(p)}" for p in LFO1
            if [v for i, v in got if i == p] != [want.get(p)]]


def twice(got):
    ids = [i for i, _ in got]
    return [hex(i) for i in sorted(set(ids)) if ids.count(i) > 1]


old = Emu("firmware/BLACKBOX-3.1.9.bin", "out/cave.elf")              # the elf only names symbols: none is called in it
old.uc.mem_write(0x24000000, bytes(open("firmware/BLACKBOX-3.1.9.bin", "rb").read()[0x080F1D80 - 0x08040000:][:0xF8]))
old.uc.mem_map(0xC0000000, 0x4000000)
old.w32(0x2400008C, 0xC0000000)
old.w32(0x24000088, 0xC4000000)
stock3, stock4c = (fresh(old, NEW_STOCK, k) for k in (SAMPLE, EMPTY))
check("stock 3.1.9: type 3 has the six LFO 1 settings, type 0x4c has none (the ground of the bug)",
      all(p in dict(stock3) for p in LFO1) and not set(LFO1) & set(dict(stock4c)), (stock3, stock4c))

cap = {}
new = {}
for kind in (SAMPLE, EMPTY):
    new[kind] = fresh(e, NEW, kind)
    cap[kind] = e.r16(NEW + 0xC)
check("type 0x4c: each of 8..0xd once, with stock's type 3 defaults", not lfo1_errors(new[EMPTY], stock3),
      lfo1_errors(new[EMPTY], stock3))
check("... and the same as this build's type 3", not lfo1_errors(new[EMPTY], new[SAMPLE]), lfo1_errors(new[EMPTY], new[SAMPLE]))
# the store's add drops what does not fit, without a word: a full store may have lost something
check("both types fit: fewer entries than the capacity", all(0 < len(new[k]) < cap[k] for k in cap),
      {hex(k): (len(new[k]), cap[k]) for k in cap})
check("no setting is there twice, in either type", not twice(new[SAMPLE]) and not twice(new[EMPTY]),
      (twice(new[SAMPLE]), twice(new[EMPTY])))
for kind, was in ((SAMPLE, stock3), (EMPTY, stock4c)):
    diff = [(hex(p), v, dict(new[kind]).get(p)) for p, v in was if dict(new[kind]).get(p) != v]
    check(f"type {kind:#x}: every setting stock gives it has stock's value", not diff, diff)
build(e, NEW, EMPTY)
check("a second build of the same cell gives the same store", entries(e, NEW) == new[EMPTY], entries(e, NEW))

# ---- the pad: LXR Drum 1 on a cell without a sample ----
build(e, PAD, EMPTY)
check("pad 1 is an LXR pad on a type 0x4c store", e.r8(STATE + 0x90) == 1 and entries(e, PAD) == new[EMPTY],
      (e.r8(STATE + 0x90), entries(e, PAD)))

REG = e.r32(word(0x0808C0D4)) & 0xFFFFFFFF                            # the parameter registry: 28 bytes an id


def top(p):
    """The highest value of a parameter: a switch (4), a list (5) or a number."""
    kind = e.r8(REG + 28 * p + 2)
    return 1 if kind == 4 else e.r32(REG + 28 * p + 12) - 1 if kind == 5 else e.r32(REG + 28 * p + 20)


TOP = {p: top(p) for p in LFO1}
check("the registry has the ranges: 9 waves, 15 beat rates, 0..1000, two switches",
      TOP == {WAVE: 8, RATE: 1000, BEAT_RATE: 14, DEPTH: 1000, SYNC: 1, TRIG: 1}, TOP)


def wrong(want, when):
    """The settings and the knobs on screen that do not have the values set."""
    errs = [f"{when}: {p:#x} = {stored(p)}, set {v}" for p, v in want.items() if stored(p) != v]
    ids = shown()
    if ids.get(1) != (BEAT_RATE if want[SYNC] else RATE):
        errs.append(f"{when}: the Rate knob is {ids.get(1)}, Beat Sync set {want[SYNC]}")
    for i, p in ids.items():
        if p in want:                                                 # a number's knob has 10 steps of play at each end
            off = abs(e.r32(knob(i) + 0x84) - want[p])
            if off > (20 if p in (RATE, DEPTH) else 0):
                errs.append(f"{when}: knob {p:#x} shows {e.r32(knob(i) + 0x84)}, set {want[p]}")
    return errs


def hold_errors():
    """All six set through the app's handler, several values each. -> what did not hold"""
    errs = []
    mid = {WAVE: 3, RATE: 333, BEAT_RATE: 5, DEPTH: 777, SYNC: 1, TRIG: 0}
    for want in (TOP, dict.fromkeys(LFO1, 0), mid, {p: max(v - 1, 0) for p, v in TOP.items()}, dict.fromkeys(LFO1, 1)):
        tap_tab(LFO)
        for p, v in want.items():
            app_set(LXR_PAD, p, v)
            if stored(p) != v:
                errs.append(f"set {p:#x} to {v}: {stored(p)}")
        told = [unpack(m)[0] for m in queue]
        pump()                                                        # the app's own 0x66 goes to the view
        if 0x66 not in told:
            errs.append(f"the app sent no 0x66: {told}")
        errs += wrong(want, "after the app's 0x66")
        note(0x66, LXR_PAD)
        tick()
        errs += wrong(want, "after another 0x66")
        tap_tab(MAIN)
        tap_tab(LFO)
        errs += wrong(want, "after Main and back")
        open_view(SAMPLE_PAD, 0)
        open_view(LXR_PAD, 2)
        errs += wrong(want, "after the other pad and back")
    return errs


LFO2 = {4: 0x1A9, 5: 0x1AA, 6: 0x1AB, 7: 0x1AC}


def turn_errors():
    """The LFO tab's knobs, really turned, with Beat Sync off and on. -> (errors, the parameters that moved)"""
    errs, moved = [], set()
    for sync, rate in ((0, RATE), (1, BEAT_RATE)):
        tap_tab(LFO)
        app_set(LXR_PAD, SYNC, sync)
        pump()
        if shown() != {0: WAVE, 1: rate, 2: DEPTH, **LFO2}:
            errs.append(f"Beat Sync {sync}: the knobs are {shown()}")
        bad, got = knob_page()
        errs += [f"Beat Sync {sync}: {x}" for x in bad]
        moved |= got
    return errs, moved


KNOBS = {WAVE, RATE, BEAT_RATE, DEPTH, *LFO2.values()}
open_view(LXR_PAD, 0)
tap_tab(LFO)
check("LFO tab: page 2, the grid up", page_now() == 2 and grid_up() and lit() == [LFO], (page_now(), lit()))
errs = wrong({p: v for p, v in new[SAMPLE] if p in LFO1}, "at first")
check("... its knobs show the defaults", not errs, errs)
errs = hold_errors()
check("all six settings hold: min, max and between, after 0x66, another tab and another pad", not errs, (len(errs), errs[:4]))
errs, moved = turn_errors()
check("every knob of the LFO tab holds what it was turned to, Beat Sync off and on", not errs, (len(errs), errs[:4]))
check("... among them LFO 1's Waveform, both Rates and Depth", moved == KNOBS, [hex(p) for p in sorted(moved)])
check("... and the store has no more entries than before", [p for p, _ in entries(e, PAD)] == [p for p, _ in new[EMPTY]])


# ---- LFO 1 as a modulation source ----
def source():
    e.call("lxr_mod_src_b2", MEM, LXR_PAD, 4)
    return struct.unpack("<f", struct.pack("<I", uc.reg_read(UC_ARM_REG_S0)))[0]


def run_lfo(blocks=750):
    """The source after each audio block of 128: 750 are 2 s."""
    out = []
    for _ in range(blocks):
        e.w32(STACK, PAD)
        e.w32(STACK + 4, 128)
        e.call("lxr_block_update_b2", MEM, LST, LXR_PAD, 0)
        out.append(source())
    return out


def lfo1(**kw):
    for name, v in kw.items():
        app_set(LXR_PAD, globals()[name], v)
    queue.clear()


def cycles(x):
    """A saw falls once a cycle."""
    return sum(b < a - 0.5 * max(map(abs, x)) for a, b in zip(x, x[1:]))


def note_on():
    e.w32(STACK, 100)
    e.call("lxr_note_mod_b2", LST, LXR_PAD, PAD, 60)


lfo1(WAVE=0, RATE=0, DEPTH=1000, SYNC=0, TRIG=0)
slow = run_lfo()
lfo1(RATE=500)
mid = run_lfo()
lfo1(RATE=1000)
fast = run_lfo()
n = [cycles(x) for x in (slow, mid, fast)]
check("source 4 moves, faster as Rate goes up: 0.1, 1.1 and 12.8 Hz over 2 s",
      len(set(slow)) > 100 and n[0] <= 1 and 2 <= n[1] <= 3 and 24 <= n[2] <= 27, n)
check("... over the full range at full Depth", min(fast) < -0.9 and 0.9 < max(fast) <= 1.0, (min(fast), max(fast)))
lfo1(DEPTH=500)
x = run_lfo()
check("... half of it at half Depth", -0.5 <= min(x) < -0.45 and 0.45 < max(x) <= 0.5, (min(x), max(x)))
lfo1(DEPTH=0)
x = run_lfo()
check("... and is 0 at Depth 0", not any(x), (min(x), max(x)))
lfo1(DEPTH=1000, SYNC=1, BEAT_RATE=6)
one = cycles(run_lfo())
lfo1(BEAT_RATE=8)
half = cycles(run_lfo())
check("Beat Sync: one beat is 4 cycles in 2 s at 120 BPM, half a beat 8", 3 <= one <= 5 and 7 <= half <= 9, (one, half))
lfo1(SYNC=0, RATE=0)
jumps = {}
for trig in (0, 1):
    lfo1(TRIG=trig)
    while not -0.5 < run_lfo(1)[0] < 0.9:                             # well away from the saw's start
        run_lfo(100)
    before = source()
    note_on()
    jumps[trig] = (before, run_lfo(1)[0])
check("Trig: a note starts the saw again, without it the saw goes on",
      abs(jumps[0][1] - jumps[0][0]) < 0.01 and jumps[1][1] < -0.99, jumps)
lfo1(WAVE=6, RATE=1000)
x = run_lfo()
check("Waveform: a square has two values", {round(v, 3) for v in x} == {-1.0, 1.0}, sorted({round(v, 3) for v in x})[:6])

# ---- a sample loaded, a sample removed ----
e.call(0x08093E30, SCRATCH)                                           # the app's scratch cell: its constructor @0x080975ae
e.call(0x08046018, SCRATCH + 0x18)
e.call(0x08093C76, SCRATCH + 0x28)
e.call(0x08093C7C, SCRATCH + 0x28)                                    # and its init @0x0809a13a
e.call(0x0804604A, SCRATCH + 0x18)
e.call(0x08046034, SCRATCH + 0x18)
build(e, SCRATCH, EMPTY)
check("the app's scratch cell holds the larger store in a type change", e.r16(SCRATCH + 0xC) >= max(map(len, new.values())),
      e.r16(SCRATCH + 0xC))


def change(kind):
    e.call(0x0809D308, APP, kind, PAD, count=50_000_000)


want = {WAVE: 5, RATE: 612, BEAT_RATE: 9, DEPTH: 341, SYNC: 0, TRIG: 1}
others = {0x1A9: 7, 0x1AA: 12, 0x1AB: 2, 0x1AC: 450}
open_view(LXR_PAD, 2)
for p, v in {**want, **others}.items():
    app_set(LXR_PAD, p, v)
pump()
for kind, what in ((SAMPLE, "a sample loaded: 0x4c to 3"), (EMPTY, "removed: 3 to 0x4c")):
    change(kind)
    note(0x66, LXR_PAD)
    tick()
    errs = wrong(want, what) + [f"{p:#x} = {stored(p)}, set {v}" for p, v in others.items() if stored(p) != v]
    now = entries(e, PAD)
    check(f"{what}: LFO 1's six and LFO 2's four keep their values", not errs, errs)
    check("... the store is that type's own, nothing twice",
          sorted(i for i, _ in now) == sorted(i for i, _ in new[kind]) and not twice(now), (len(now), twice(now)))
errs = hold_errors()
check("... and all six settings still hold on the pad after it", not errs, (len(errs), errs[:4]))

# ---- the test bites: the old store, made in emulator memory only ----
build(e, PAD, EMPTY)
left = [x for x in entries(e, PAD) if x[0] not in LFO1]
at = e.r32(PAD + 4) & 0xFFFFFFFF
uc.mem_write(at, b"".join(struct.pack("<HHi", p, 0, v) for p, v in left))
uc.mem_write(PAD + 0xA, struct.pack("<H", len(left)))
check("a store without 8..0xd (the old bug) is caught: all six are missing", len(lfo1_errors(entries(e, PAD), stock3)) == 6)
open_view(LXR_PAD, 0)
errs = hold_errors()
check("... no LFO 1 setting holds: each one reads 0 after a set to its top",
      all(f"set {p:#x} to {TOP[p]}: 0" in errs for p in LFO1), errs[:4])
tap_tab(LFO)
errs, moved = turn_errors()
check("... LFO 1's knobs snap back when turned, LFO 2's still work",
      all(any(f"(param {p:#x} " in x or f": {p:#x} -> " in x for x in errs) for p in (WAVE, RATE, DEPTH)) and
      not any(f"{p:#x}" in x for p in LFO2.values() for x in errs), errs[:4])
lfo1(WAVE=0, RATE=1000, DEPTH=1000)
x = run_lfo()
check("... and the source stays at 0", not any(x), (min(x), max(x)))
change(SAMPLE)
check("... a set value is lost by a sample load as well", stored(RATE) != 1000, stored(RATE))

print("ALL PASS" if not fails else f"{fails} FAILED")
sys.exit(1 if fails else 0)
