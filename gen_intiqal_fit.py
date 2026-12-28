#!/usr/bin/env python3
"""gen_intiqal_fit.py: which Intiqal moves fit the home tuning -> src/gen_intiqal_fit.c (bank 2 data, build.sh BANK2_SRCS).

Roi, 2026-12-23: Intiqal only takes moves whose notes the home maqam's Allami tuning has. For every home maqam and root: one bit per
move, in the order gen_pitch.c's intiqal_pick counts them (tonic by tonic, the 81 maqamat of GEN_MAQAM_SLOTS, home on its own tonic
left out). A bit is set when every degree of the target, up and down, is within FIT cents of a key of the home table (measured from the
tonic). A home Allami has no table for is measured against the plain keys. Same rules as gen_pitch.c in Python; test_gen_intiqal.py holds
the result against the C code. Reads src/gen_keys.c, src/gen_keys.h, SCL/ALLAMI.BIN. Run again whenever one of them changes."""
import os
import re
import struct

FIT = 25                                              # cents: a comma (24) is still the same note in Allami's own tables
ROOT = os.path.dirname(os.path.abspath(__file__))
rd = lambda *p: open(os.path.join(ROOT, *p), encoding="utf-8").read()


def keys():
    """GEN_KEYS and GEN_MAQAM_SLOTS from gen_keys.c"""
    t = re.sub(r"/\*.*?\*/|//[^\n]*", "", rd("src", "gen_keys.c"), flags=re.S)
    slots = [int(x) for x in re.search(r"GEN_MAQAM_SLOTS\[[^\]]*\]\s*=\s*\{([^}]*)\}", t).group(1).split(",") if x.strip()]
    body = t[t.index("GEN_KEYS["):]
    body = body[body.index("{") + 1:]
    out, depth, cur = [], 0, ""
    for ch in body:
        depth += ch == "{"
        if depth:
            cur += ch
        if ch == "}":
            depth -= 1
            if depth < 0:
                break
            if depth == 0:
                out.append(cur)
                cur = ""
    S = []
    for r in out:
        arr = [[int(x, 0) for x in a.split(",") if x.strip()] for a in re.findall(r"\{([^{}]*)\}", r[1:-1])]
        head = [int(x, 0) for x in re.sub(r"\{[^{}]*\}", "", r[1:-1]).split(",") if x.strip()]
        S.append(dict(zip("n1 alen dlen fi th maqam qt blues mask".split(), head)) | dict(zip("aK dK aC dC".split(), arr)))
    return S, slots


S, SLOTS = keys()
raw = open(os.path.join(ROOT, "SCL", "ALLAMI.BIN"), "rb").read()


def table(sc, rk):
    o = struct.unpack_from("<H", raw, 8 + 2 * sc)[0]
    m = struct.unpack_from("<H", raw, o)[0] if o else 0
    return struct.unpack_from("<12h", raw, o + 2 + 24 * bin(m & ((1 << rk) - 1)).count("1")) if m >> rk & 1 else None


def ladder(a, ln, n1, per, d):
    o = 0
    while d >= ln:
        d, o = d - n1, o + per
    return a[d] + o


def cents(sc, d, desc, t):
    s, kr = S[sc], (t + 50) // 100
    if s["maqam"] and s["mask"] >> (kr % 12) & 1 and s["qt"] == (abs(t - kr * 100) >= 25):
        return t + (ladder(s["dC"], s["dlen"], s["n1"], 1200, d) if desc else ladder(s["aC"], s["alen"], s["n1"], 1200, d))
    return kr * 100 + 100 * (ladder(s["dK"], s["dlen"], s["n1"], 12, d) if desc else ladder(s["aK"], s["alen"], s["n1"], 12, d))


def home_tonic(sc, root):
    return root * 100 - (50 if S[sc]["qt"] else 0)


def tonics(sc, root):
    s, sh = S[sc], "nqhqnqhnqhnqhqnqhnqhnqhq"
    if not s["maqam"] or s["n1"] < 6:
        return []
    cls, r50 = (lambda a: sh[(a - 14) % 24]), (lambda c: (c + 25) // 50)
    st, b, T, sixth, nisf = [r50(c) for c in s["aC"][:s["alen"]]], home_tonic(sc, root) // 50, [], None, False
    if cls(b + st[0]) != "q":
        T.append(0)
    T += [s["aC"][i] for i in (3, 4) if cls(b + st[i]) != "q"]
    third = cls(b + st[2]) == "n"
    if third:
        T.append(s["aC"][2])
    else:
        for p in range(st[2], st[0] - 1, -1):
            if cls(b + p) == "h":
                if p - st[0] == 6 and p - st[1] == 2:
                    nisf = True
                    T.append(p * 50)
                break
    if not third and not nisf and cls(b + st[5]) == "n" and st[5] in (16, 17):
        T.append(s["aC"][5])
    if cls(b + st[5]) == "h":
        sixth = s["aC"][5]
        T.append(sixth)
    d5 = s["dC"][5]
    if d5 != s["aC"][5] and cls(b + r50(d5)) == "h" and d5 != sixth:
        T.append(d5)
    return T


def fits(sc, root):
    """the moves of this home, True where every note is in its tuning"""
    c, ton = table(sc, root), home_tonic(sc, root)
    at = lambda k: k * 100 + (c[k % 12] - (k % 12 - root) * 100 if c else 0)
    shift = at((ton + 50) // 100) - ton if c else 0
    pitches = [(at(k) - shift) % 1200 for k in range(12)]
    near = lambda x: min(min(abs(x % 1200 - p), 1200 - abs(x % 1200 - p)) for p in pitches) <= FIT
    out = []
    for T in tonics(sc, root):
        t = ton + (T - 1200 if T > 600 else T)
        for s in SLOTS:
            if T == 0 and s == sc:
                continue
            out.append(all(near(cents(s, d, desc, t)) for desc in (0, 1) for d in range(S[s]["n1"])))
    return out


def main():
    data, at, seen, none = bytearray(b"\0\0"), [], {}, 0  # offset 0: a home without a fitting move
    for sc in SLOTS:
        for root in range(12):
            f = fits(sc, root)
            if not any(f):
                at.append(0)
                none += 1
                continue
            b = struct.pack("<H", sum(f)) + bytes(sum(1 << k for k in range(8) if i + k < len(f) and f[i + k]) for i in range(0, len(f), 8))
            b = b + b"\0" * (len(b) & 1)
            if b not in seen:
                seen[b] = len(data)
                data += b
            at.append(seen[b])
    assert len(data) < 65536
    rows = lambda v, n, w: ",\n".join("    " + ", ".join(w % x for x in v[i:i + n]) for i in range(0, len(v), n))
    open(os.path.join(ROOT, "src", "gen_intiqal_fit.c"), "w", newline="\r\n").write(
        "/* generated by gen_intiqal_fit.py - do not edit. Which Intiqal moves have only notes of the home tuning (within %d cents).\n"
        "   gen_fit_at[maqam ordinal x 12 + root] = where its entry starts (0 = no move fits): a count (uint16), then one bit a move. */\n"
        "#include <stdint.h>\n"
        "const uint16_t gen_fit_at[%d] = {\n%s\n};\n"
        "const uint8_t gen_fit[%d] __attribute__((aligned(2))) = {\n%s\n};\n"
        % (FIT, len(at), rows(at, 16, "%d"), len(data), rows(data, 24, "%d")))
    print(f"{len(at)} homes, {none} without a move that fits, {len(data)} + {2 * len(at)} bytes")


if __name__ == "__main__":
    main()
