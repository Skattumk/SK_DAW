# SPDX-License-Identifier: AGPL-3.0-only
"""Makes our own texture maps: scratches, fingerprints, dust, tape, cardboard, circuit board, paper.
Usage: python3 textures.py <output folder>"""
import sys, os, math
import numpy as np, cv2
from PIL import Image, ImageDraw

OUT = sys.argv[1]
os.makedirs(OUT, exist_ok=True)
N = 2048


def rng(seed): return np.random.default_rng(seed)


def fnoise(n, beta, seed, aspect=(1.0, 1.0)):
    """Tileable 1/f^beta noise, 0..1. aspect stretches it along x or y."""
    r = rng(seed)
    f = np.fft.rfft2(r.standard_normal((n, n)))
    fy = np.fft.fftfreq(n)[:, None] * n * aspect[1]
    fx = np.fft.rfftfreq(n)[None, :] * n * aspect[0]
    k = np.sqrt(fx * fx + fy * fy); k[0, 0] = 1
    a = np.fft.irfft2(f / k ** beta, s=(n, n))
    a -= a.mean(); a /= a.std() * 5
    return np.clip(a + 0.5, 0, 1)


def save(name, a):
    if a.dtype != np.uint8: a = (np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8)
    Image.fromarray(a).save(os.path.join(OUT, name))
    print(name, a.shape)


def scratches():
    r = rng(3)
    a = np.zeros((N * 2, N * 2), np.float32)
    def line(x, y, ang, length, bend, w, s):
        t = np.linspace(-.5, .5, 24)
        px = x + np.cos(ang) * t * length - np.sin(ang) * bend * (t * t) * length
        py = y + np.sin(ang) * t * length + np.cos(ang) * bend * (t * t) * length
        fade = s
        pts = np.stack([px, py], 1).round().astype(np.int32)
        m = np.zeros_like(a)
        x0, y0 = np.maximum(pts.min(0) - 4, 0); x1, y1 = np.minimum(pts.max(0) + 5, N * 2)
        if x1 <= x0 or y1 <= y0: return
        sub = np.zeros((y1 - y0, x1 - x0), np.uint8)
        cv2.polylines(sub, [pts - [x0, y0]], False, 255, w, cv2.LINE_AA)
        # A scratch comes and goes along its length.
        g = cv2.resize(r.random((max(2, sub.shape[0] // 60 + 2), max(2, sub.shape[1] // 60 + 2))).astype(np.float32), (sub.shape[1], sub.shape[0]), interpolation=cv2.INTER_CUBIC)
        a[y0:y1, x0:x1] = np.maximum(a[y0:y1, x0:x1], sub / 255 * fade * np.clip(g * 1.4, .15, 1))
    for _ in range(2600):      # hairlines from being wiped with something dirty
        line(r.random() * N * 2, r.random() * N * 2, r.normal(0.35, 0.8), r.gamma(2, 130), r.normal(0, .25), 1, r.random() ** 2 * .55 + .05)
    for _ in range(90):        # deeper ones
        line(r.random() * N * 2, r.random() * N * 2, r.random() * 6.3, r.gamma(2, 120), r.normal(0, .3), int(r.integers(2, 4)), r.random() * .5 + .45)
    for _ in range(16):        # places where it was dragged over something
        x, y, ang = r.random() * N * 2, r.random() * N * 2, r.random() * 6.3
        for _ in range(26):
            line(x + r.normal(0, 60), y + r.normal(0, 60), ang + r.normal(0, .06), r.gamma(3, 60), .05, 1, r.random() * .6 + .2)
    save('scratches.png', cv2.resize(a, (N, N), interpolation=cv2.INTER_AREA))


def fingerprint(size, seed):
    r = rng(seed)
    y, x = np.mgrid[0:size, 0:size].astype(np.float32) / size - .5
    n1 = cv2.resize(r.standard_normal((6, 6)).astype(np.float32), (size, size), interpolation=cv2.INTER_CUBIC)
    n2 = cv2.resize(r.standard_normal((40, 40)).astype(np.float32), (size, size), interpolation=cv2.INTER_CUBIC)
    # Loops round a core, flattening towards the bottom.
    yy = y + .10
    rad = np.sqrt((x * 1.25) ** 2 + (np.where(yy < 0, yy, yy * .55)) ** 2) + n1 * .012
    ridges = .5 + .5 * np.sin((rad + n1 * .02 * (1 + 2 * y)) * 2 * np.pi * 24)
    ridges = np.clip((ridges - .32) * 2.6, 0, 1) * np.clip(1.0 + n2 * .55, 0, 1)
    edge = 1 - np.sqrt((x / .36) ** 2 + (y / .47) ** 2)
    mask = np.clip(edge * 4 + n1 * .25, 0, 1)
    press = np.clip(.75 + n1 * .3, .15, 1)
    return ridges * mask * press


def smudges():
    r = rng(9)
    a = np.clip((fnoise(N, 1.5, 1) - .5) * 1.6 + .22, 0, 1) * .55          # greasy patches
    a += np.clip((fnoise(N, 1.2, 2, (.25, 1.0)) - .56) * 3, 0, 1) * .35       # wiped streaks
    for i in range(15):
        s = int(r.integers(250, 330))
        f = fingerprint(s, 100 + i)
        m = cv2.getRotationMatrix2D((s / 2, s / 2), r.random() * 360, 1)
        f = cv2.warpAffine(f, m, (s, s))
        x, y = r.integers(0, N - s, 2)
        a[y:y + s, x:x + s] = np.maximum(a[y:y + s, x:x + s], f * (r.random() * .35 + .18) + a[y:y + s, x:x + s] * .6)
    save('smudges.png', a)


def dust():
    r = rng(21)
    a = np.zeros((N, N), np.uint8)
    for _ in range(2600):
        cv2.circle(a, tuple(int(v) for v in r.integers(0, N, 2)), int(r.random() < .12), int(r.integers(60, 255)), -1, cv2.LINE_AA)
    for _ in range(90):          # fibres
        p = r.random(2) * N; ang = r.random() * 6.3; pts = [p]
        for _ in range(14):
            ang += r.normal(0, .35); pts.append(pts[-1] + np.array([math.cos(ang), math.sin(ang)]) * r.uniform(2, 6))
        cv2.polylines(a, [np.array(pts).round().astype(np.int32)], False, int(r.integers(70, 200)), 1, cv2.LINE_AA)
    save('dust.png', a)


def masking_tape():
    # Crepe: irregular ridges across the tape (the tape runs along x).
    a = fnoise(N, .55, 31, (1.0, .10)) * .6 + fnoise(N, .9, 32, (1.0, .35)) * .4
    fine = rng(33).random((N, N)).astype(np.float32); fine = cv2.GaussianBlur(fine, (0, 0), .8)
    b = np.clip((a - .5) * 2.2 + .5, 0, 1) * .85 + (fine - fine.min()) / np.ptp(fine) * .15
    save('masking_bump.png', b)
    t = b[..., None]
    col = np.array([.90, .82, .62]) * (1 - .20 * (1 - t)) + (fnoise(N, 1.4, 34)[..., None] - .5) * .10
    save('masking_col.png', col)


def weave():
    y, x = np.mgrid[0:N, 0:N].astype(np.float32)
    p = 16.0
    wob = (cv2.resize(rng(41).standard_normal((64, 64)).astype(np.float32), (N, N), interpolation=cv2.INTER_CUBIC)) * 1.2
    u, v = (x + wob) / p, (y - wob) / p
    chk = (np.floor(u) + np.floor(v)) % 2
    h = np.where(chk > .5, np.sin(np.pi * (u % 1)) ** .6 * (.75 + .25 * np.sin(np.pi * (v % 1))), np.sin(np.pi * (v % 1)) ** .6 * (.75 + .25 * np.sin(np.pi * (u % 1))))
    save('weave_bump.png', np.clip(h * .85 + fnoise(N, .4, 42) * .15, 0, 1))


def washi():
    fib = np.zeros((N, N), np.uint8); r = rng(51)
    for _ in range(5200):
        p = r.random(2) * N; ang = r.random() * 6.3; pts = [p]
        for _ in range(8):
            ang += r.normal(0, .18); pts.append(pts[-1] + np.array([math.cos(ang), math.sin(ang)]) * r.uniform(8, 22))
        cv2.polylines(fib, [np.array(pts).round().astype(np.int32)], False, int(r.integers(30, 150)), 1, cv2.LINE_AA)
    fib = cv2.GaussianBlur(fib, (0, 0), .7).astype(np.float32) / 255
    save('washi_fibre.png', fib)
    def pattern(name, base, draw):
        im = Image.new('RGB', (N, N), base); draw(ImageDraw.Draw(im))
        a = np.asarray(im.resize((N, N))).astype(np.float32) / 255
        save(name, a * (1 - .10 * fib[..., None]) + .05 * fib[..., None])
    def dots(d):
        s = 128
        for j in range(N // s * 2):
            for i in range(N // s + 1):
                x, y = i * s + (s // 2 if j % 2 else 0), j * s / 2 + s / 4
                d.ellipse([x - 19, y - 19, x + 19, y + 19], fill=(250, 244, 230))
    pattern('washi_dots.png', (214, 74, 56), dots)
    def stripes(d):
        s = 128
        for i in range(-N // s, 2 * N // s):
            x = i * s; d.polygon([(x, 0), (x + 58, 0), (x + 58 + N, N), (x + N, N)], fill=(247, 240, 222))
    pattern('washi_stripes.png', (236, 172, 48), stripes)
    def tri(d):
        s = 128; c = [(38, 110, 120), (244, 238, 222), (230, 120, 92)]
        for j in range(N // s):
            for i in range(N // s):
                x, y = i * s, j * s; k = (i * 7 + j * 5) % 3
                d.polygon([(x + 18, y + s - 18), (x + s - 18, y + s - 18), (x + s / 2, y + 18)], fill=c[k])
    pattern('washi_triangles.png', (150, 200, 190), tri)


def cardboard():
    y, x = np.mgrid[0:N, 0:N].astype(np.float32)
    flute = .5 + .5 * np.sin(y / N * 2 * np.pi * 64 + fnoise(N, 1.6, 61) * 2)
    fib = fnoise(N, .7, 62, (.35, 1.0)); big = fnoise(N, 1.6, 63)
    r = rng(64); sp = np.zeros((N, N), np.uint8)
    for _ in range(3200):
        p = r.random(2) * N; ang = r.normal(0, .8); L = r.uniform(4, 16)
        q = p + np.array([math.cos(ang), math.sin(ang)]) * L
        cv2.line(sp, tuple(p.astype(int).tolist()), tuple(q.astype(int).tolist()), int(r.integers(40, 160)), 1, cv2.LINE_AA)
    sp = sp.astype(np.float32) / 255
    base = np.array([.66, .49, .32])
    v = 1 + (flute - .5) * .055 + (fib - .5) * .20 + (big - .5) * .20
    col = base * v[..., None]
    col = col * (1 - sp[..., None] * .22)
    save('cardboard_col.png', col)
    save('cardboard_bump.png', flute * .55 + fib * .45)


def perfboard():
    s = 64; n = N // s
    a = np.zeros((N, N, 3), np.float32); a[:] = (.62, .42, .20)
    a *= (.85 + .3 * fnoise(N, .9, 71, (1.0, .3)))[..., None]
    hole = np.zeros((N, N), np.uint8); ring = np.zeros((N, N), np.uint8)
    for j in range(n):
        for i in range(n):
            c = (i * s + s // 2, j * s + s // 2)
            cv2.circle(ring, c, 21, 255, -1, cv2.LINE_AA); cv2.circle(hole, c, 9, 255, -1, cv2.LINE_AA)
    ringf, holef = (m.astype(np.float32)[..., None] / 255 for m in (ring, hole))
    copper = np.array([.80, .47, .27]) * (.8 + .4 * fnoise(N, 1.0, 72))[..., None]
    a = a * (1 - ringf) + copper * ringf
    a = a * (1 - holef) + .02 * holef
    save('perf_col.png', a)
    save('perf_metal.png', (ringf * (1 - holef))[..., 0])
    save('perf_bump.png', (.5 + .5 * ringf - holef)[..., 0])


def pcb():
    r = rng(81); S = 2
    im = Image.new('L', (N * S, N * S), 0); d = ImageDraw.Draw(im)
    pads = Image.new('L', (N * S, N * S), 0); dp = ImageDraw.Draw(pads)
    g = 64 * S; n = N * S // g; used = set()
    dirs = [(1, 0), (0, 1), (-1, 0), (0, -1), (1, 1), (-1, 1), (1, -1), (-1, -1)]
    for _ in range(520):
        x, y = int(r.integers(1, n - 1)), int(r.integers(1, n - 1)); di = int(r.integers(0, 8)); pts = [(x, y)]
        if (x, y) in used: continue
        for _ in range(int(r.integers(4, 26))):
            if r.random() < .22: di = (di + int(r.integers(-1, 2))) % 8
            nx, ny = x + dirs[di][0], y + dirs[di][1]
            if not (0 < nx < n - 1 and 0 < ny < n - 1) or (nx, ny) in used: break
            x, y = nx, ny; pts.append((x, y))
        if len(pts) < 3: continue
        used.update(pts)
        w = int(r.choice([10, 14, 20])) * S
        P = [(a * g + g // 2, b * g + g // 2) for a, b in pts]
        d.line(P, fill=255, width=w, joint='curve')
        for q in (P[0], P[-1]):
            dp.ellipse([q[0] - 19 * S, q[1] - 19 * S, q[0] + 19 * S, q[1] + 19 * S], fill=255)
            dp.ellipse([q[0] - 8 * S, q[1] - 8 * S, q[0] + 8 * S, q[1] + 8 * S], fill=40)
    t = np.asarray(im.resize((N, N), Image.LANCZOS)).astype(np.float32)[..., None] / 255
    p = np.asarray(pads.resize((N, N), Image.LANCZOS)).astype(np.float32)[..., None] / 255
    base = np.array([.045, .20, .13]); tr = np.array([.09, .33, .20]); sol = np.array([.62, .62, .60])
    a = base * (1 - t) + tr * t
    a = np.where(p > .5, sol, np.where(p > .1, .03, a))
    save('pcb_col.png', a * (.92 + .16 * fnoise(N, 1.2, 82))[..., None])
    save('pcb_bump.png', np.clip(t * .5 + p * .5, 0, 1)[..., 0])
    save('pcb_metal.png', (p > .5).astype(np.float32)[..., 0])


def paper():
    fib = fnoise(N, .8, 91); big = fnoise(N, 1.7, 92)
    a = np.ones((N, N, 3), np.float32) * np.array([.955, .945, .905])
    a *= (1 + (fib - .5) * .035 + (big - .5) * .05)[..., None]
    save('paper_col.png', a)
    # Creases from having been folded and carried in a pocket.
    y, x = np.mgrid[0:N, 0:N].astype(np.float32) / N
    h = np.minimum(np.abs(x - .5), .02) / .02 * .5 + np.minimum(np.abs(y - .5), .02) / .02 * .5
    save('paper_bump.png', np.clip(h * .6 + big * .4, 0, 1))


for f in (scratches, smudges, dust, masking_tape, weave, washi, cardboard, perfboard, pcb, paper): f()
