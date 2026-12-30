# SPDX-License-Identifier: AGPL-3.0-only
"""Renders every picture the program uses. See README.md beside this for how to run it.
bake.py <work folder> <job> [samples]   renders one job to the work folder
bake.py <work folder> pack <img folder> makes the files in assets/img from the renders"""
import sys, os, math, glob
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from layout import *

S = 2.0
FRAMES = 64
TURN = 135                                      # degrees to each side
KNOB_BOX = (118, 132)                           # what is cut out round a large knob on the front
def knob_crop(i): x, y = (KNOB_X[i], KNOB_Y) if i < 6 else VOLUME; w, h = KNOB_BOX if i < 6 else (84, 94); return (x - w / 2, y - h * .56, w, h)
KEY_CROP = (69, 474, 942, 194)
BTN_CROP = (270, 214, 522, 54); LID_CROP = (936, 72, 100, 104); LAMP_CROP = (896, 32, 60, 52)
TAB_CROP = (620, 20, 324, 60); LID2_CROP = (962, 8, 76, 80); BLOCK_CROP = (28, 92, 662, 62); MODE_CROP = (878, 92, 172, 46)
SMALL = {'m': (54, 60), 'l': (80, 88)}


def jobs():
    j = ['front', 'keys-a', 'keys-b', 'keys-c', 'buttons', 'lid', 'lamp'] + [f'macro{i}' for i in range(7)]
    j += [f'tray-{p}' for p in PAGES] + [f'pressed-{p}' for p in PAGES] + [f'knob-{c}-{z}' for c, z in (('dark', 'm'), ('dark', 'l'), ('0', 'm'), ('1', 'm'), ('2', 'm'), ('3', 'm'))]
    return j + [f'cap{i}' for i in range(4)] + ['toggle0', 'toggle1', 'paper', 'note', 'tag']


def run(work, job, samples):
    from kit import reset, camera, light, render, px, tape, EXT
    import bpy, front, inside
    os.makedirs(work, exist_ok=True); s = reset(); out = f'{work}/{job}.png'
    def go(crop, path=out, n=samples): camera(s, S, crop); light(s, f'{EXT}/hdris/colorful_studio_1k.hdr', .30, 1.2) if s.world is None else None; render(s, path, n)
    kind, _, arg = job.partition('-')
    if job == 'front': M = front.materials(); front.build(M); go(None)
    elif kind == 'keys':
        M = front.materials(); front.table(M); front.shell(M); front.keys(M, arg); go(KEY_CROP)
    elif job in ('buttons', 'lid'):
        M = front.materials(); front.build(M, 'plate'); front.buttons(M, True); front.lid_button(M, True); go(BTN_CROP if job == 'buttons' else LID_CROP)
    elif job == 'lamp': M = front.materials(); front.build(M, 'plate'); front.lamp(M, True); go(LAMP_CROP)
    elif kind.startswith('macro'):
        i = int(kind[5:]); M = front.materials(); front.build(M, 'plate')
        parts = front.volume_knob(M) if i == 6 else front.knob(M, i); at = px(*VOLUME) if i == 6 else px(KNOB_X[i], KNOB_Y)
        front.place(parts, at, -TURN); base = [o.rotation_euler.z for o in parts]; camera(s, S, knob_crop(i)); light(s, f'{EXT}/hdris/colorful_studio_1k.hdr', .30, 1.2)
        for f in range(FRAMES):
            if os.path.exists(f'{work}/{job}/{f:02d}.png'): continue        # goes on where it was stopped
            for o, b in zip(parts, base): o.rotation_euler.z = b - math.radians(2 * TURN * f / (FRAMES - 1))
            render(s, f'{work}/{job}/{f:02d}.png', samples)
    elif kind in ('tray', 'pressed'):
        M = inside.materials(); inside.tray(M, arg, kind == 'pressed')
        if kind == 'tray': go(None)
        else:
            crops = {'tabs': TAB_CROP, 'lid2': LID2_CROP} if arg == 'klosser' else {}
            if arg == 'klosser': crops |= {'blocks': BLOCK_CROP, 'modes': MODE_CROP}
            for n, c in crops.items(): go(c, f'{work}/pressed-{n}.png')
    else:
        inside.ground()
        if kind == 'knob':
            c, z = arg.split('-'); o = inside.small_knob('#232427' if c == 'dark' else inside.OPCOL[int(c)], z == 'l', c == 'dark'); w, h = SMALL[z]
            camera(s, S, (540 - w / 2, 350 - h * .56, w, h)); light(s, f'{EXT}/hdris/colorful_studio_1k.hdr', .30, 1.2)
            for f in range(FRAMES): o.rotation_euler.z = math.radians(90 + TURN - 2 * TURN * f / (FRAMES - 1)); render(s, f'{work}/{job}/{f:02d}.png', samples)
        elif kind.startswith('cap'): inside.slider_cap(int(kind[3:])); go((522, 334, 36, 32))
        elif kind.startswith('toggle'): inside.toggle(kind == 'toggle1'); go((518, 318, 44, 56))
        elif kind == 'paper': inside.paper(880, 616, 74, 28); [tape('t', x, 45, 104, 34, a, inside.masking('m'), z=.05, seed=q, lift=.02) for x, a, q in ((150, -28, 5), (930, 24, 6))]; go((90, 20, 900, 660))
        elif kind == 'note': inside.paper(380, 250, 0, 28, yellow=True, curl=.08); tape('t', 540, 228, 92, 30, -3, inside.masking('m'), z=.05, seed=8, lift=.02); go((334, 204, 412, 292))
        elif kind == 'tag': tape('t', 540, 350, 124, 28, 0, inside.masking('m'), z=.012, seed=14, lift=.03); go((472, 328, 136, 44))


def pack(work, img):
    import numpy as np, cv2
    os.makedirs(img, exist_ok=True)
    def read(n): a = cv2.imread(f'{work}/{n}.png', cv2.IMREAD_UNCHANGED); assert a is not None, n; return a
    def jpg(n, a, q): cv2.imwrite(f'{img}/{n}.jpg', a[..., :3], [cv2.IMWRITE_JPEG_QUALITY, q, cv2.IMWRITE_JPEG_OPTIMIZE, 1, cv2.IMWRITE_JPEG_PROGRESSIVE, 0])
    def cutout(n, frames, q):
        """Colour as JPEG and transparency as PNG. The colour is spread outside the shape, so that JPEG has no edge to blur."""
        col, alpha = [], []
        for a in frames:
            al = a[..., 3].astype(np.float32); hh, ww = al.shape; yy, xx = np.mgrid[0:hh, 0:ww]
            # The faint shadow that reaches the edge of the picture must fade out before it, or you see the edge.
            rim = np.concatenate([al[0], al[-1], al[:, 0], al[:, -1]]); rim = rim[rim < 200]; base = np.percentile(rim, 60) if len(rim) else 0
            near = np.minimum(np.minimum(xx, ww - 1 - xx), np.minimum(yy, hh - 1 - yy)) / (min(hh, ww) * .10)
            soft = np.clip((al - base) / (255 - base), 0, 1) * 255 * np.clip(near, 0, 1); al = np.where(al > 235, al, soft); al = al.clip(0, 255).astype(np.uint8); k = al.astype(np.float32)[..., None] / 255; c = a[..., :3].astype(np.float32)
            solid = (al > 250).astype(np.float32)[..., None]; blur = c * solid; wgt = solid.copy()
            for s in (2, 6, 18, 60): g = cv2.GaussianBlur(c * solid, (0, 0), s); w = cv2.GaussianBlur(solid[..., 0], (0, 0), s)[..., None]; fill = g / np.maximum(w, 1e-4); blur = np.where(wgt > .02, blur, fill * (w > .002)); wgt = np.maximum(wgt, (w > .002) * 1.0)
            col.append(np.where(k > .05, c, blur) if solid.max() else c); alpha.append(al)
        jpg(n, np.concatenate(col, 0).clip(0, 255).astype(np.uint8), q)
        al = alpha if any((x != alpha[0]).mean() > .08 for x in alpha) else [alpha[0]]
        cv2.imwrite(f'{img}/{n}_alpha.png', np.concatenate(al, 0), [cv2.IMWRITE_PNG_COMPRESSION, 9])
    for n, q in (('front', 94), *((f'tray-{p}', 93) for p in PAGES)): jpg(n.replace('-', '_'), read(n), q)
    for n in ('keys-a', 'keys-b', 'keys-c', 'buttons', 'lid', 'lamp', 'pressed-tabs', 'pressed-lid2', 'pressed-blocks', 'pressed-modes'): jpg(n.replace('-', '_'), read(n), 93)
    whole = read('front')[..., :3].astype(np.float32)
    for i in range(7):
        # The shadow changes a little as a knob turns. Let each frame melt into the front along its edge.
        x, y, w, h = (round(v * S) for v in knob_crop(i)); under = whole[y:y + h, x:x + w]; yy, xx = np.mgrid[0:h, 0:w]
        k = np.clip(np.minimum(np.minimum(xx, w - 1 - xx), np.minimum(yy, h - 1 - yy)) / 12, 0, 1)[..., None]; k = k * k * (3 - 2 * k)
        jpg(f'macro{i}', np.concatenate([(under * (1 - k) + read(f'macro{i}/{f:02d}')[..., :3] * k + .5).astype(np.uint8) for f in range(FRAMES)], 0), 88)
    for n in ('knob-dark-m', 'knob-dark-l', 'knob-0-m', 'knob-1-m', 'knob-2-m', 'knob-3-m'): cutout(n.replace('-', '_'), [read(f'{n}/{f:02d}') for f in range(FRAMES)], 90)
    for n in ('cap0', 'cap1', 'cap2', 'cap3', 'toggle0', 'toggle1', 'paper', 'note', 'tag'): cutout(n, [read(n)], 92)
    print(sum(os.path.getsize(f) for f in glob.glob(img + '/*')) / 1e6, 'MB')


if __name__ == '__main__':
    work, job = sys.argv[1:3]
    if job == 'pack': pack(work, sys.argv[3])
    elif job == 'list': print('\n'.join(jobs()))
    else: run(work, job, int(sys.argv[3]) if len(sys.argv) > 3 else 64)
