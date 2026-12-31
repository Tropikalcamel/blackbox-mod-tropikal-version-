"""REP on the Event bar, as pixels (Roi's photos of FEU 1f, 2026-12-31: "rep is doubled", step numbers through the pop-up).

The unit draws most frames whole and then once more with only the background mark set (ctx {0, 1}: the keys, the playhead);
stock's own REP readout and the roll's step numbers are drawn in that second pass too. FEU 1f's REP widgets stayed out
of it, so stock's came out over them. preview.py's rig, stock's real drawing code: the bar and the pop-up must look the
same after the second pass as after the first, at each step of preview.py --page mut.
"""
import sys

src = open("preview.py", encoding="utf-8").read()
cut = "\ndef shot("
assert src.count(cut) == 1 and "preview/rep-1-open" in src
fails = seen = 0


def compare(ns, path, theme="Stock", *_a, **_k):
    global fails, seen
    name = path.split("/")[-1].rsplit("-", 1)[0]
    if not name.startswith("rep-"):
        return
    whole, twice = ns["screen"](theme), ns["screen"](theme, True)
    # y down: the bar's REP (x 80 .. 125, the last 16 rows); the pop-up (24, 52, 272 x 126, y up)
    for what, (x, y, w, h), when in (("REP's readout", (80, 224, 46, 16), True), ("the pop-up", (24, 62, 272, 126), "shut" not in name)):
        if not when:
            continue
        bad = sum(whole[r][c] != twice[r][c] for r in range(y, y + h) for c in range(x, x + w))
        seen += 1
        fails += bad > 0
        print(("PASS " if not bad else "FAIL ") + f"{name}: {what} is not drawn over" + (f"  [{bad} pixels]" if bad else ""))


sys.argv = ["preview.py", "Stock", "--page", "mut"]
ns = {"__name__": "__main__", "__file__": "preview.py"}
ns["_compare"] = lambda *a, **k: compare(ns, *a, **k)
src = src.replace('if __name__ == "__main__":', "shot = _compare\nif True:", 1)
try:
    exec(compile(src, "preview.py", "exec"), ns)
except SystemExit as x:
    assert not x.code, x.code
assert seen == 10, seen
print("ALL PASS" if not fails else f"{fails} FAILED")
sys.exit(1 if fails else 0)
