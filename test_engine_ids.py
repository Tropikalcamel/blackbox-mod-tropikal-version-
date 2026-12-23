"""The numbers of our pad settings, as the audio engine reads them.

The bug this guards: every pad setting is posted to the audio engine (0x0804c59c: engine, cell, id, value), when it is set
(0x0809fa50, from chop_set) and for each entry of a store when a project loads (0x0809cdd0). The engine acts on some ids
whichever pad they come from, and stock never registers all of those as settings: 0xaf is "the pad live MIDI and Keys
play" (engine + 0x29c). The LXR drive's Model was 0xaf, so choosing Tube (0) on any pad sent MIDI notes to pad 1.

What is real here: the defaults code, chop_set and the setter, the post 0x0804c59c with its queue, the engine's whole
message handler 0x08050464 (its message lists in our memory), the dispatch code of both pad classes, insert_tick_b2, the
stock pad screen and the preset loader 0x08096ad8. The unit is test_lxr_tabs.py's: that file up to its first check section
runs here (its stubs are listed there); the loader's is test_savexml.py's Rig.
Not covered: the pad classes' handlers past their dispatch, the engine object as the boot makes it (here it is zeroed), and
the app's walk over the store at 0x0809cdd0 (its ids are the store's, which are checked).

    python3 test_engine_ids.py
"""
import os
import struct
import sys

os.chdir(os.path.dirname(os.path.abspath(__file__)))
_src = open("test_lxr_tabs.py", encoding="utf-8").read()
_end = _src.find("\n# ---- 1. the tab bar ----")
if _end < 0:
    sys.exit("FAIL test_lxr_tabs.py has no '1. the tab bar' section: the shared setup cannot be found")
exec(compile(_src[:_end], "test_lxr_tabs.py", "exec"))                # check, e, uc, open_view, app_set, tap_tab, shown ...
from unicorn.arm_const import UC_ARM_REG_R2, UC_ARM_REG_SP  # noqa: E402

SAMPLE, EMPTY = 3, 0x4C                       # cell types: a pad with a sample, a pad without
MODEL, DRIVE, COLOUR, TONE, OUTPUT, WAVE, FREQ, MIX = 0xA9, 0xB0, 0xB1, 0xB2, 0xB3, 0xAA, 0xA5, 0x1BE    # lxr_fx.h
MIDI_PAD = 0xAF                               # stock's: the pad live MIDI and Keys play
ACTS = (0xAF, 0xC5, 0xC6, 0xE0, 0xEC, 0x10B, 0x10C)                   # the engine acts on these, stock registers none
NEW, NEW_STOCK = 0xC3800000, 0x24070000       # a cell of our own: this build's, stock's
ENGINE, BUS, FRAME, BANK = 0xC3900000, 0xC3A00000, 0x2407D000, 0xC3B00000
hexes = lambda ids: [hex(i) for i in sorted(ids)]


# ---- stores ----
def entries(em, cell):
    p = em.r32(cell + 4) & 0xFFFFFFFF
    return [(em.r16(p + 8 * i), em.r32(p + 8 * i + 4)) for i in range(em.r16(cell + 0xA))]


def build(em, cell, kind, msg=MSG):
    em.w32(msg, kind)
    em.call(0x08094A1C, cell, msg, count=50_000_000)


def routes(em, cell):
    """The modulation routes of a cell: (destination, source, slot, amount)."""
    at = em.r32(cell + 0x10) & 0xFFFFFFFF
    got = [struct.unpack("<iHHh", em.uc.mem_read(at + 12 * k, 10)) for k in range(em.r16(cell + 0x14))]
    return sorted((dest, src, slot, amount) for amount, src, dest, slot in got)


def ids_of(em, cell, kind):
    em.uc.mem_write(cell, bytes(0x300))
    em.call(0x08090298, cell, count=200_000_000)                      # the constructor (16 cells)
    build(em, cell, kind)
    return {i for i, _ in entries(em, cell)}


STOCK = open("firmware/BLACKBOX-3.1.9.bin", "rb").read()
old = Emu("firmware/BLACKBOX-3.1.9.bin", "out/cave.elf")              # the elf only names symbols: none is called in it
old.uc.mem_write(0x24000000, STOCK[0x080F1D80 - 0x08040000:][:0xF8])
old.uc.mem_map(0xC0000000, 0x4000000)
old.w32(0x2400008C, 0xC0000000)
old.w32(0x24000088, 0xC4000000)
stock, ours = ({k: ids_of(em, at, k) for k in (SAMPLE, EMPTY)} for em, at in ((old, NEW_STOCK), (e, NEW)))
added = {k: ours[k] - stock[k] for k in ours}
# LFO 1's six: stock's own ids, which stock gives to type 3 only and lfo1_defaults to type 0x4c as well
LFO1 = set(range(8, 0xE))
check("type 0x4c gets LFO 1's six from type 3, every other id we add is not in stock's pad stores",
      added[EMPTY] & (stock[SAMPLE] | stock[EMPTY]) == LFO1 and not added[SAMPLE] & (stock[SAMPLE] | stock[EMPTY]),
      hexes(added[EMPTY] & stock[SAMPLE]))
mine = (added[SAMPLE] | added[EMPTY]) - LFO1
check("the drive's and the ring modulator's seven are among them, and 0xaf, 0xc5, 0xc6 are not",
      {MODEL, DRIVE, COLOUR, TONE, OUTPUT, WAVE, FREQ} <= mine and not mine & set(ACTS), hexes(mine))


# ---- 1. where each id goes: the three dispatches, run as code ----
class Dispatch:
    """Enters a handler at the test of the id and stops at the first instruction outside the dispatch itself."""

    def __init__(self, start, end, noop, setup, more=()):
        self.start, self.noop, self.setup, self.hit = start, noop, setup, 0
        self.inside = ((start, end),) + more
        self.on = False
        uc.hook_add(UC_HOOK_CODE, self.step, begin=start & ~0xFFFF, end=(start | 0xFFFF))

    def step(self, _uc, at, _size, _user):
        if self.on and not any(a <= at < b for a, b in self.inside):
            self.hit, self.on = at, False
            uc.emu_stop()

    def __call__(self, i):
        uc.mem_write(FRAME, bytes(0x80))
        uc.reg_write(UC_ARM_REG_SP, FRAME)
        self.setup(i)
        self.hit, self.on = 0, True
        uc.emu_start(self.start | 1, RET_AT, count=100)
        self.on = False
        return self.hit

    def acts(self, i):
        return self(i) != self.noop


def class_b_message(i):
    uc.reg_write(UC_ARM_REG_SP, FRAME + 0x60)                         # it pushes
    uc.reg_write(UC_ARM_REG_R2, FRAME)
    e.w32(FRAME + 0xC, i)


RET_AT = 0x08040000
tables = {
    "engine": Dispatch(0x08050830, 0x08050844, 0x080505F2, lambda i: e.w32(FRAME + 36, i)),
    "pad class A": Dispatch(0x0805A14A, 0x0805A16C, 0x080596F8, lambda i: e.w32(FRAME + 0x44, i),
                            more=((0x0805B708, 0x0805B720),)),
    "pad class B": Dispatch(0x08067648, 0x08067682, 0x080678B4, class_b_message, more=((0x080678B8, 0x080678C8),)),
}
acts = {name: {i for i in range(500) if d.acts(i)} for name, d in tables.items()}
check("the engine acts on the seven ids stock never registers", set(ACTS) <= acts["engine"], hexes(acts["engine"]))
# word tables, read the plain way
eng = {i for i in range(0x6A, 0x10D) if word(0x08050844 + 4 * (i - 0x6A)) & ~1 != 0x080505F2}
cla = {i for i in range(2, 0xFB) if word(0x0805A16C + 4 * (i - 2)) & ~1 != 0x080596F8} | \
      {i for i in range(0x15F, 0x18A) if word(0x0805B720 + 4 * (i - 0x15F)) & ~1 != 0x080596F8}
check("... and running the dispatch agrees with its tables, engine and class A",
      eng == acts["engine"] and cla == acts["pad class A"],
      (hexes(eng ^ acts["engine"]), hexes(cla ^ acts["pad class A"])))
check("both pad classes act on LFO 1's Rate and on many more of stock's settings",
      all(9 in acts[n] and len(acts[n] & stock[SAMPLE]) > 30 for n in ("pad class A", "pad class B")),
      {n: len(acts[n] & stock[SAMPLE]) for n in acts})
for name in tables:
    check(f"{name}: does nothing for each of the {len(mine)} ids we add to a pad's store", not mine & acts[name],
          hexes(mine & acts[name]))


# ---- 2. the engine's real handler ----
posted, ring = [], []                         # calls of 0x0804c59c: (cell, id, value, w1, w2); what it queued, 24 bytes each
e.stub(0x0804C59C, lambda: posted.append((e.arg(1), e.arg(2) & 0xFFFF, struct.unpack("<i", struct.pack("<I", e.arg(3)))[0],
                                          e.r32(uc.reg_read(UC_ARM_REG_SP)), e.r32(uc.reg_read(UC_ARM_REG_SP) + 4))))
e.stub(0x08051738, lambda: ring.append(bytes(uc.mem_read(e.arg(1), 24))))
OTHER_PAD, MARK = 0x101, 0x203               # engine ids, column | row << 8: who posts, and the MIDI pad before it


def message_of(cell, i, value, w1=0, w2=0):
    """The message stock's own 0x0804c59c builds (its stub above is lifted for the call)."""
    keep = e.stubs.pop(0x0804C59C)
    ring.clear()
    e.w32(STACK, w1)
    e.w32(STACK + 4, w2)
    e.call(0x0804C59C, 0x24070000, cell, i, value)
    e.stubs[0x0804C59C] = keep
    return ring[0]


def engine_after(*message):
    """One message through 0x08050464, on a zeroed engine. -> (the MIDI pad after it, offsets it changed, passed on)"""
    msg = message_of(*message)
    uc.mem_write(ENGINE, bytes(0x4000))
    uc.mem_write(BUS, bytes(0x604 * 30))
    uc.mem_write(ENGINE + 0x8000, bytes(0x1000))
    e.w32(BUS, ENGINE + 0x8000)                                       # the object its first word points to: zeroed
    e.w32(ENGINE + 0x18, 0x400)                                       # the engine's own id: the bus's first list
    e.w32(ENGINE + 0x29C, MARK)
    was = bytes(uc.mem_read(ENGINE, 0x4000))
    uc.mem_write(BUS + 4, msg)
    e.w32(BUS + 4 + 0x600, 1)
    e.call(0x08050464, ENGINE, BUS, count=5_000_000)
    now = bytes(uc.mem_read(ENGINE, 0x4000))
    row, col = message[0] >> 8 & 0xFF, message[0] & 0xFF
    to_pad = BUS + 4 + 0x604 * (row + 4 * col + 2)                    # 0x0805f32c: each pad's own list
    return (e.r32(ENGINE + 0x29C), [hex(k) for k in range(0x4000) if was[k] != now[k]],
            e.r32(to_pad + 0x600) == 1 and bytes(uc.mem_read(to_pad, 24)) == msg)


got = {v: engine_after(OTHER_PAD, MIDI_PAD, v)[0] for v in (0, 1, 2)}
check("the engine's handler: id 0xaf from another pad does change the MIDI pad (the old Model did this)",
      MARK not in got.values() and len(set(got.values())) == 3, got)
for v, name in enumerate(("Tube", "Fold", "Clip")):
    midi, diff, on = engine_after(OTHER_PAD, MODEL, v)
    check(f"... Model {name} from another pad leaves it alone, and the message goes on to that pad",
          midi == MARK and not diff and on, (hex(midi), diff, on))
bad = {hex(i): r[1:] for i in sorted(mine) for v in (0, 1, 1000) for r in [engine_after(OTHER_PAD, i, v)] if r[1] or not r[2]}
check(f"none of the {len(mine)} ids we add changes a byte of the engine, at 0, 1 and 1000", not bad, bad)

# ---- 3. what an LXR pad posts ----
build(e, APP_PADS, EMPTY)                     # pad 1: LXR Drum 1, without a sample; pad 2: a sample
VOICE = 0x17A
lxr = [VOICE]
for i in range(500):
    e.call("lxr_param_idx", i)
    if r0() < 0x80000000:
        lxr.append(i)
check("lxr_param_idx knows FM2 Wave (0xe0), Snap (0xec) and the rest: 20 ids", len(lxr) == 21 and {0xE0, 0xEC} <= set(lxr), hexes(lxr))
print("     (the synth's own ids an engine or pad handler would act on:",
      ", ".join(f"{i:#x} {'/'.join(n for n in acts if i in acts[n])}" for i in sorted(lxr) if any(i in a for a in acts.values())) + ")")
check("no store has a synth id, so a project load does not post them", not set(lxr) & (ours[SAMPLE] | ours[EMPTY]),
      hexes(set(lxr) & (ours[SAMPLE] | ours[EMPTY])))
cell_now[0] = LXR_PAD
for cell, what in ((LXR_PAD, "an LXR pad"), (SAMPLE_PAD, "a sample pad")):
    posted.clear()
    for i in lxr:
        for v in (0, 1, 5):
            if (cell, i) != (LXR_PAD, VOICE) or v:                    # Off would make it a sample pad
                app_set(cell, i, v)
    check(f"chop_set of each synth id on {what} posts nothing to the engine", not posted, [tuple(map(hex, p)) for p in posted[:4]])
app_set(SAMPLE_PAD, VOICE, 0)
app_set(LXR_PAD, VOICE, 1)
app_set(LXR_PAD, 0xE0, 3)
app_set(LXR_PAD, 0xEC, 400)
check("... and the value does land in the synth", (stored(0xE0), stored(0xEC)) == (3, 400), (stored(0xE0), stored(0xEC)))
queue.clear()
for cell, what in ((LXR_PAD, "an LXR pad"), (SAMPLE_PAD, "a sample pad")):
    cell_now[0] = cell
    for i, tops, name in ((MODEL, (1, 2, 0), "Model"), (WAVE, (4, 0), "Wave"), (FREQ, (1000, 0, 300), "Freq")):
        errs = []
        for v in tops:
            posted.clear()
            app_set(cell, i, v)
            if [p[1:3] for p in posted] != [(i, v)] or stored(i) != v:
                errs.append((v, stored(i), [tuple(map(hex, p)) for p in posted]))
            errs += [f"value {v}: engine changed at {r[1]}" for p in posted for r in [engine_after(*p)] if r[1]]
        check(f"{name} on {what}: one post, as {i:#x}, stored, and the engine's handler ignores it", not errs, errs)
queue.clear()

# ---- 4. the effects with the new numbers ----
SET_AT, SET_SIZE = BANK + 8, 76               # struct ins_bank: magic, scan, ins_set[16]


def ins_set(pad_no):
    """insert_tick_b2 for all pads. -> (type, model), (rate, depth, manual, fb, spread, mix) of one"""
    e.w32(BANK + 4, 0)
    for _ in range(16):
        e.call("insert_tick_b2", BANK, MEM, LST, count=5_000_000)
    at = SET_AT + pad_no * SET_SIZE
    return tuple(uc.mem_read(at, 2)), tuple(round(v, 3) for v in struct.unpack("<6f", uc.mem_read(at + 4, 24)))


INS = 0x1B6
uc.mem_write(BANK, bytes(0x22000))
for cell, no, what in ((LXR_PAD, 0, "an LXR pad"), (SAMPLE_PAD, 1, "a sample pad")):
    errs = []
    app_set(cell, INS, 5)
    for i, v in ((DRIVE, 410), (COLOUR, 520), (TONE, 630), (OUTPUT, 740), (MIX, 850)):
        app_set(cell, i, v)
    for v in (0, 1, 2):
        app_set(cell, MODEL, v)
        kind, knobs = ins_set(no)
        if kind != (5, v) or (*knobs[:4], knobs[5]) != (0.41, 0.52, 0.63, 0.74, 0.85):
            errs.append((v, kind, knobs))
    check(f"Drive on {what}: Tube, Fold and Clip, Drive, Colour, Tone, Output and Mix reach the effect", not errs, errs)
    errs = []
    app_set(cell, INS, 6)
    for v, freq in ((0, 0), (1, 1000), (2, 333), (3, 1), (4, 640)):
        app_set(cell, WAVE, v)
        app_set(cell, FREQ, freq)
        kind, knobs = ins_set(no)
        if kind != (6, v) or (knobs[0], knobs[5]) != (freq / 1000, 0.85):
            errs.append((v, freq, kind, knobs))
    check(f"Ring Mod on {what}: the five waves, Freq and Mix reach the effect", not errs, errs)
queue.clear()

REG = e.r32(word(0x0808C0D4)) & 0xFFFFFFFF                            # the parameter registry: 28 bytes an id
label = lambda i: e.cstr(e.r32(REG + 28 * i + 4) & 0xFFFFFFFF)
PAGES = {5: ([MODEL, DRIVE, COLOUR, TONE, OUTPUT, MIX], ["Model:", "Drive:", "Colour:", "Tone:", "Output:", "Mix:"]),
         6: ([WAVE, FREQ, MIX], ["Wave:", "Freq:", "Mix:"])}
for cell, what in ((LXR_PAD, "an LXR pad"), (SAMPLE_PAD, "a sample pad")):
    for kind, (ids, names) in PAGES.items():
        open_view(cell, 0)
        app_set(cell, INS, kind)
        pump()
        tap_tab(FX)
        ids_now = [i for _, i in sorted(shown().items())]
        check(f"the FX tab of {what}, type {kind}: Insert, then {' '.join(names)}",
              ids_now == [INS, *ids] and [label(i) for i in ids] == names, (hexes(ids_now), [label(i) for i in ids_now]))

        def prep():                                                   # the Type knob changes the page: put it back
            if stored(INS) != kind:
                app_set(cell, INS, kind)
                pump()
        posted.clear()
        errs, moved = knob_page(prep=prep)
        out = {p[1] for p in posted}
        check("... every knob, really turned, edits its setting", not errs and moved == {INS, *ids}, (errs[:4], hexes(moved)))
        check("... and posts its own id, none the engine acts on", set(ids) <= out and not out & acts["engine"], hexes(out))

# ---- 5. projects: settings are kept by name ----
_sav = open("test_savexml.py", encoding="utf-8").read()
_end = _sav.find("# ---------------------------------------------------------------------------------------------- a heavy project")
assert _end > 0, "test_savexml.py has no 'a heavy project' section: its Rig cannot be found"
sav = {"__name__": "rig"}
exec(compile(_sav[:_end], "test_savexml.py", "exec"), sav)
sav["IMAGE"] = IMG
rig = sav["Rig"](heap=0x2000000)
p, DATA, TEXT = rig.e, sav["DATA"], 0x24031000
NAMES = {"insldmodel": MODEL, "inslddrive": DRIVE, "insldcolor": COLOUR, "insldtone": TONE, "insldout": OUTPUT,
         "insrmwave": WAVE, "insrmfreq": FREQ}
errs = []
for name, i in NAMES.items():
    at = rig.call(0x0808E33C, i)                                      # id -> name, the writer's
    p.uc.mem_write(TEXT, name.encode() + b"\0")
    back = rig.call(0x0808E368, TEXT)                                 # name -> id, the loader's for a route's destination
    if not at or p.cstr(at) != name or back != i:
        errs.append((name, hex(i), at and p.cstr(at), hex(back)))
check("the xml names of the seven settings and their new numbers find each other", not errs, errs)
check("the old numbers 0xaf, 0xc5, 0xc6 have no name of ours", not [i for i in (0xAF, 0xC5, 0xC6) if (at := rig.call(0x0808E33C, i))
      and p.cstr(at) in NAMES])

CUTOFF, ENV2 = 0xC8, 2                       # env2_defaults gives a pad a route from Env 2 to Cutoff, amount 0
VALUES = {"insfx": 5, "insldmodel": 2, "inslddrive": 611, "insldcolor": 222, "insldtone": 333, "insldout": 444, "insrmwave": 3,
          "insrmfreq": 777}
ATTRS = " ".join(f'{k}="{v}"' for k, v in VALUES.items())
CELL = ('<cell row="{r}" column="{c}" layer="0" filename="{f}" type="{t}"><params gaindb="-300" {a}/>'
        '<modsource dest="insrmfreq" src="lfo1" slot="0" amount="321"/><modsource dest="inslddrive" src="velocity" slot="1" amount="-55"/></cell>')
XML = ('<?xml version="1.0" encoding="UTF-8"?>\n<document><session version="2">' +
       CELL.format(r=0, c=1, f="\\Kits\\Kick.wav", t="sample", a=ATTRS) + CELL.format(r=1, c=2, f="", t="samtempl", a=ATTRS) +
       "</session></document>").encode()
check("a project as the last build wrote it (the same names) loads", rig.load(XML) == 1)
for row, col, kind in ((0, 1, "a sample pad"), (1, 2, "a pad without a sample")):
    pad = DATA + row * 0xF0 + col * 0x30
    got = entries(p, pad)
    want = {INS: 5, **{i: VALUES[n] for n, i in NAMES.items()}}
    errs = [(hex(i), v, [x for j, x in got if j == i]) for i, v in want.items() if [x for j, x in got if j == i] != [v]]
    check(f"... {kind} ({len(got)} settings) has its drive and ring mod settings, each once, under the new numbers",
          not errs and not {i for i, _ in got} & {0xAF, 0xC5, 0xC6}, errs)
    got_routes = routes(p, pad)
    from_file = [r for r in got_routes if (r[0], r[1], r[3]) != (CUTOFF, ENV2, 0)]
    check("... and its routes to insrmfreq (LFO 1) and inslddrive (velocity), and no others but env2.c's Cutoff ones at 0",
          from_file == sorted([(DRIVE, 13, 1, -55), (FREQ, 4, 0, 321)]), got_routes)
    # what 0x0809cdd0 does with it: every setting of ours to the engine
    bad = [hex(i) for i, v in got if i in mine for r in [engine_after(col | row << 8, i, v)] if r[1]]
    check("... posted to the engine one by one, ours change nothing there", not bad, bad)
code, text, _, _ = rig.save(rig.e.sym["savexml"])
check("saved again, both pads have the same names and values", code == 1 and
      all(text.count(f'{k}="{v}"'.encode()) == 2 for k, v in VALUES.items()) and text.count(b'dest="insrmfreq"') == 2,
      (code, [k for k, v in VALUES.items() if text.count(f'{k}="{v}"'.encode()) != 2]))

print("ALL PASS" if not fails else f"{fails} FAILED")
sys.exit(1 if fails else 0)
