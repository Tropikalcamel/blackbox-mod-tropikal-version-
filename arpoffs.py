"""struct arp_state's field offsets (seqmod.h), as the ARM compiler lays them out: for the tests that write the arp's
live state by hand (test_arprec.py, test_keystrip.py). Compiles a few offsetof()s and reads them back."""
import os
import struct
import subprocess

FIELDS = ["live.del", "live.del_w", "live.del_r", "live.replace", "live.rep_has", "live.rep_seq", "live.rep_prev",
          "live.run.n", "live.arp", "live.keys_cell", "gen_live", "gen_scratch"]


def offsets():
    os.makedirs("out", exist_ok=True)
    src, obj, raw = "out/arpoffs.c", "out/arpoffs.o", "out/arpoffs.bin"
    with open(src, "w") as f:
        f.write('#include <stddef.h>\n#include "seqmod.h"\nconst unsigned arp_offs[] = {\n')
        f.write(",\n".join(f"    offsetof(struct arp_state, {x})" for x in FIELDS))
        f.write(",\n    sizeof(struct arp_state)};\n")
    subprocess.run(["arm-none-eabi-gcc", "-mcpu=cortex-m7", "-mthumb", "-Isrc", "-c", src, "-o", obj], check=True)
    subprocess.run(["arm-none-eabi-objcopy", "-O", "binary", "-j", ".rodata", obj, raw], check=True)
    data = open(raw, "rb").read()
    vals = struct.unpack_from(f"<{len(FIELDS) + 1}I", data)
    out = dict(zip(FIELDS, vals))
    out["size"] = vals[-1]
    return out
