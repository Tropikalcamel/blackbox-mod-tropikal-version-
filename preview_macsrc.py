"""The modulation screen with Macro 1 .. 8 as sources (duck.c's list, entries 16 .. 23): pictures from the BUILT image.

Stock's own modulation screen (constructor 0x080b7b1c, refresh 0x080b7878), drawn by stock's code; only the pad's three
modulation slots are stand-ins (FUN_0809a518). Writes out/preview-macros/source-*.png (2x).
    python3 preview_macsrc.py
"""
import struct

import preview_macros as pm
from preview_macros import e, rgb_of, save, W, H, BUF, TITLE, MSG

VIEW = 0x24130000                        # room of our own inside the preview's GUI area
CODES = {f"MAC{i + 1}": c for i, c in enumerate((0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x1E, 0x1F))}


def shot(name, slots, title="Modulation"):
    e.uc.mem_write(VIEW, bytes(0xA000))
    e.call(0x080B7B1C, VIEW, count=200_000_000)

    def slot():
        n, out = e.arg(3), e.r32(e.uc.reg_read(pm_sp()))
        src, amount = slots[n] if n < len(slots) else (0, 0)
        e.uc.mem_write(out, struct.pack("<iHHHH", amount, src, 0, 0, 0))
        e.ret(1)
    e.stubs[0x0809A518] = slot
    # pad 1, the knob: Cutoff
    e.uc.mem_write(VIEW + 0x9E4C, struct.pack("<HHH", 0, 0, 0xE))
    e.uc.mem_write(MSG, struct.pack("<HHIH", 0x66, 0, 0x080CFBA4, 0) + bytes(14))
    e.call(e.r32(e.r32(VIEW) + 0x34) & ~1, VIEW, MSG, count=200_000_000)
    e.uc.mem_write(TITLE + 0x13C + 0x31, title.encode() + b"\0")
    e.uc.mem_write(BUF, bytes(W * H))
    pm.draw(VIEW)
    pm.draw(TITLE)
    rgb, px = rgb_of("Blue LCD"), bytes(e.uc.mem_read(BUF, W * H))
    save(f"out/preview-macros/source-{name}.png", [[rgb[c] for c in px[y * W:(y + 1) * W]] for y in range(H)])


def pm_sp():
    from unicorn.arm_const import UC_ARM_REG_SP
    return UC_ARM_REG_SP


if __name__ == "__main__":
    shot("mac1-3", [(CODES["MAC1"], 1000), (CODES["MAC2"], 500), (CODES["MAC3"], -250)])
    shot("mac4-6", [(CODES["MAC4"], 1000), (CODES["MAC5"], 500), (CODES["MAC6"], -250)])
    shot("mac7-8", [(CODES["MAC7"], 1000), (CODES["MAC8"], 500), (0, 0)])
