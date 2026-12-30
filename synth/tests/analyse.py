# SPDX-License-Identifier: AGPL-3.0-only
"""Measures every factory preset, since we cannot listen to them all each time something changes.
analyse.py <Lab program> <bank> <work folder> [preset id]
Prints level, peak of a chord, brightness, length, width, tuning error and CPU, and draws spectrograms."""
import sys, os, subprocess, re
import numpy as np
from scipy.signal import lfilter, spectrogram
from PIL import Image, ImageDraw

lab, bank, out = sys.argv[1:4]; only = sys.argv[4] if len(sys.argv) > 4 else 'all'
os.makedirs(out, exist_ok=True)
FS = 48000
text = open(bank, encoding='utf-8').read()
P = [(m[1], m[2], m[3]) for m in re.finditer(r'^id (\S+)\nname (.+)\ncategory (.+)$', text, re.M) if only in ('all', m[1])]
NOTE = {'Bass': 36, 'Trommer': 60, 'Klokker': 72, 'Pluck': 60}


def run(notes, seconds, hold, extra=()):
    r = subprocess.run([lab, bank, out, str(seconds), str(hold), notes, only, *extra], capture_output=True, text=True, check=True)
    return dict(re.findall(r'(\S+) cpu ([\d.]+)%', r.stdout))


def load(i, n): return np.fromfile(f'{out}/{i}_{n}.f32', np.float32).reshape(-1, 2).astype(np.float64)


def kweight(x):
    # ITU-R BS.1770, coefficients for 48 kHz.
    x = lfilter([1.53512485958697, -2.69169618940638, 1.19839281085285], [1, -1.69065929318241, .73248077421585], x, axis=0)
    return lfilter([1, -2, 1], [1, -1.99004745483398, .99007225036621], x, axis=0)


def loudness(a, window=.4):
    k = kweight(a); n = int(window * FS); e = np.cumsum(np.vstack([[0, 0], k ** 2]), axis=0); w = (e[n:] - e[:-n]).sum(1) / n
    return -.691 + 10 * np.log10(w.max() + 1e-12)


def pitch_error(a, f0):
    n = 1 << 17; x = a[int(.15 * FS):int(.15 * FS) + n // 2].mean(1); x = x * np.hanning(len(x)); s = np.abs(np.fft.rfft(x, n)); f = np.fft.rfftfreq(n, 1 / FS)
    best = None
    for h in (1, 2, .5, 4):
        m = (f > f0 * h * .94) & (f < f0 * h * 1.06)
        if m.any() and s[m].max() > s.max() * .05:
            k = np.flatnonzero(m)[s[m].argmax()]; c = 1200 * np.log2(f[k] / (f0 * h))
            best = c if best is None or abs(c) < abs(best) else best
    return best


for n in sorted(set(NOTE.values()) | {60}): run(str(n), 5, 1.5)
notes = {i: NOTE.get(c, 60) for i, _, c in P}
single = {i: load(i, notes[i]) for i, _, _ in P}
cpu = {}; chord = {}
for root in sorted({*notes.values()}):
    c = run(','.join(str(root + d) for d in (0, 3, 7, 12)), 5, 1.5)
    for i, _, _ in P:
        if notes[i] == root: chord[i] = load(i, root); cpu[i] = float(c[i])
print(f'{"id":16}{"LUFS":>7}{"chordpk":>8}{"bright":>7}{"T-20":>6}{"end":>6}{"width":>6}{"cents":>7}{"cpu%":>6}')
rows, feats = [], []
for i, name, cat in P:
    a = single[i]; n = notes[i]; f0 = 440 * 2 ** ((n - 69) / 12); L = loudness(a)
    env = np.sqrt(np.convolve((a ** 2).sum(1), np.ones(960) / 960, 'same')); top = env.argmax(); after = np.flatnonzero(env[top:] < env[top] * .1)
    t20 = after[0] / FS if len(after) else 9.9
    s = np.abs(np.fft.rfft(a[top // 2:top // 2 + FS // 2].mean(1))) ** 2; f = np.fft.rfftfreq(FS // 2, 1 / FS)
    bright = np.exp((np.log(np.maximum(f[1:], 20)) * s[1:]).sum() / max(s[1:].sum(), 1e-20))
    m, d = a.mean(1), (a[:, 0] - a[:, 1]) / 2; width = np.sqrt((d ** 2).sum() / max((m ** 2).sum(), 1e-20))
    c = pitch_error(a, f0); pk = 20 * np.log10(np.abs(chord[i]).max() + 1e-9); end = 20 * np.log10(np.abs(a[-4800:]).max() + 1e-9)
    print(f'{i:16}{L:7.1f}{pk:8.1f}{bright:7.0f}{t20:6.2f}{end:6.0f}{width:6.2f}{"" if c is None else f"{c:.1f}":>7}{cpu[i]:6.1f}')
    rows.append((i, a))
    b = np.array([np.log10(s[(f >= f0 * 2 ** (k / 2)) & (f < f0 * 2 ** (k / 2 + .5))].sum() / max(s.sum(), 1e-20) + 1e-5) for k in range(-4, 14)])
    q = np.interp(np.linspace(0, 3, 24), np.arange(len(env)) / FS, 20 * np.log10(env / env.max() + 1e-3)) / 20
    feats.append(np.concatenate([b, q * 1.2, [width * 2]]))
W, H = 250, 150; cols = 8; sheet = Image.new('RGB', (cols * W, (len(rows) + cols - 1) // cols * (H + 14))); d = ImageDraw.Draw(sheet)
for k, (i, a) in enumerate(rows):
    f, t, s = spectrogram(a.mean(1)[:int(3 * FS)], FS, 'hann', 2048, 1536); s = 10 * np.log10(s + 1e-12); y = np.geomspace(30, 20000, H)[::-1]
    g = np.array([s[np.searchsorted(f, v).clip(0, len(f) - 1)] for v in y]); g = ((g - s.max() + 80) / 80).clip(0, 1) ** 1.3
    im = np.stack([g ** .6, g ** 1.4, .25 * g + .15 * (1 - g)], -1); im = Image.fromarray((im * 255).astype(np.uint8)).resize((W - 4, H))
    x, yy = k % cols * W, k // cols * (H + 14); sheet.paste(im, (x, yy + 13)); d.text((x + 2, yy + 1), i, fill='white')
sheet.save(f'{out}/spectrograms.png')
F = np.array(feats)
if len(F) > 1:
    D = ((F[:, None] - F[None]) ** 2).sum(-1) ** .5; print('closest pairs:'); o = [(D[a, b], P[a][0], P[b][0]) for a in range(len(P)) for b in range(a)]
    for v, a, b in sorted(o)[:8]: print(f'  {v:.2f} {a} {b}')
