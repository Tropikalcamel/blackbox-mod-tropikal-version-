"""live_wav.py notes.json outdir: the notes test_gen_orn.py's ORN_DUMP wrote (start s, length s, key, velocity) as piano-like WAVs. Needs numpy, scipy."""
import json, sys
import numpy as np
from scipy.io import wavfile
SR = 48000
P = [(1, 1), (2, .55), (3, .32), (4, .2), (5, .12), (6, .08), (7, .05)]
def cents(k):
    d = (k - 62) % 12
    return (k - 60) * 100 + {4: -50, 11: -50}.get(d, 0)
out = {}
for name, notes in json.load(open(sys.argv[1])).items():
    buf = np.zeros(int((max(t for t, *_ in notes) + 4) * SR))
    for t, dur, key, vel in notes:
        dur = min(dur, 4.0); f = 261.6256 * 2 ** (cents(key) / 1200); n = int((dur + .25) * SR); tt = np.arange(n) / SR; x = np.zeros(n)
        for k, a in P:
            x += a * (vel / 127) ** (.35 * (k - 1)) * np.sin(2 * np.pi * f * k * tt * (1 + .0004 * k * k) ** .5) * np.exp(-tt * (.9 + .55 * k) * (f / 262) ** .4)
        x *= np.minimum(1, tt / .004) * np.where(tt > dur, np.exp(-(tt - dur) / .045), 1) * (vel / 127) ** 1.4 * .8
        i = int((t + .05) * SR); j = min(len(buf), i + n); buf[i:j] += x[:j - i]
    out[name] = buf
pk = max(np.abs(b).max() for b in out.values())
for name, b in out.items():
    wavfile.write(f"{sys.argv[2]}/live-{name}.wav", SR, np.int16(np.tanh(b / pk * 1.2) / np.tanh(1.2) * .89 * 32767)); print(name, "%.1f s" % (len(b) / SR))
