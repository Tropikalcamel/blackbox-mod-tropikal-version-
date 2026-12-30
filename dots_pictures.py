# preview.py --page dots: the three-dots menu on the note editor (FOL 1e), a Keys sequence and then a Drum one. Run with BANK2_NEW=1.
# Real: the roll view and its header, the "..." menu (stock's EDIT menu, our rows), FOLLOW's rows, Event, CLR. Stand-ins: the app's stores
# (the drum rig's setting stub: SEQP), the follow block's bytes written here, the Event bar's note.
import struct
V = VIEW
APPB = 0x24020088
FB = 0xC0000000 + 0x56800 + 0x437E0
def back():                                               # BACK: the app's key handler (bank 1 ps_key), as the unit sends it
    e.uc.mem_write(g["MSG"], struct.pack("<H", 7) + bytes(30))
    e.call(e.sym["ps_key"], APPB, g["MSG"], count=50_000_000)
def knob(k, detents):                                     # a detent is 400 counts
    e.uc.mem_write(g["MSG"], struct.pack("<HHIIIi", 0x32, 0, 0x080CFBA4, 0, k, 400 * detents) + bytes(8))
    e.call(e.sym["ps_note"], V, g["MSG"], count=50_000_000)
SEQP[0xB7] = 1                                            # KEYS
SEQP[0x163] = 2                                           # the stored role of the sequence: Bass
e.call("follow_get", 0xC0000000)
e.uc.mem_write(FB + 96, bytes([40]))                      # Independence 40, cell 0 (Seq 1, pattern A); Link stays None
refresh()
frame(30010)
shot("preview/dots-1-closed.png", theme)
g["tap"](0x27, 30100)                                     # "..."
frame(30110)
shot("preview/dots-2-menu.png", theme)
g["tap"](0x2A, 30200)                                     # FOLLOW: the menu stays, as a title and three rows, Role lit
frame(30250)
shot("preview/dots-4-follow.png", theme)
g["tap"](0x2A, 30300)                                     # the Independence row (the menu's third row now): lit
knob(0, 1)
frame(30350)
shot("preview/dots-4b-follow-indep-lit.png", theme)
print("indep now", e.uc.mem_read(FB + 96, 1)[0])
back()
frame(30400)
frame(30450)
g["tap"](0x27, 30500)
frame(30550)
g["tap"](0x29, 30600)                                     # EVENT: on, the menu closes
e.call(0x080AB004, V + 0x10D30, PL + 0x18 * 5, count=50_000_000)   # stock's Event bar bound to a note (as the mut page does)
frame(30650)
shot("preview/dots-3a-event-on-closed.png", theme)
g["tap"](0x27, 30700)
frame(30750)
shot("preview/dots-3-event-on.png", theme)
back()
frame(30800)
frame(30850)
g["tap"](0x27, 30900)
frame(30950)
g["tap"](0x29, 31000)                                     # Event off again
frame(31050)
# a Drum sequence
SEQP[0xB7] = 0
SEQP[0x17A] = 1
refresh()
frame(31100)
frame(31150)
g["tap"](0x27, 31200)
frame(31250)
shot("preview/dots-5-drum-menu.png", theme)
g["tap"](0x28, 31300)                                     # CLR
frame(31350)
shot("preview/dots-5b-drum-clr.png", theme)
