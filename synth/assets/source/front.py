# SPDX-License-Identifier: AGPL-3.0-only
"""The front of the toy. Usage: python3 front.py <what> <output> [samples] [scale]
what: all, plate (without what moves), keys-up, keys-a, keys-b, keys-c, buttons-down, knob<n>-<frame> ..."""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from kit import *

from layout import KNOB_X, KNOB_Y, KEYS, DISPLAY, BUTTONS, SPEAKER, VOLUME, LID, LED

KEYCOL = ['#b8402e', '#cc7030', '#d6a233', '#6a8c45', '#3b8a97', '#33508f', '#74508c']
BLACK_AFTER = [0, 1, 3, 4, 5]


def shell(M):
    up = slab('upper', (14, 12, 1066, 466), -.72, 0.0, (.42, .42, .13, .13), .11, M['teal'])
    lo = slab('lower', (14, 469, 1066, 674), -.72, .03, (.10, .10, .42, .42), .09, M['cream'])
    # The display hole was cut by hand.
    r = random.Random(4); x0, y0, x1, y1 = DISPLAY; pts = []
    def side(ax, ay, bx, by, n):
        for i in range(n):
            t = i / n; j = r.uniform(-1.1, 1.1) if 0 < i else 0
            nx, ny = (by - ay), -(bx - ax); q = math.hypot(nx, ny); pts.append(px(ax + (bx - ax) * t + nx / q * j, ay + (by - ay) * t + ny / q * j).to_2d())
    c = 7
    side(x0 + c, y1, x1 - c, y1, 46); side(x1, y1 - c, x1, y0 + c, 16); side(x1 - c, y0, x0 + c, y0, 46); side(x0, y0 + c, x0, y1 - c, 16)
    cut(up, prism('c', [tuple(p) for p in pts], -.6, .5))
    sx, sy, sr = SPEAKER; p = px(sx, sy)
    ring = lathe('c', [(sr / S + .02, -.35), (sr / S + .02, .5)], None, 96, at=p, closed=True); bpy.context.view_layer.update(); cut(up, ring)
    b0, b1 = BUTTONS[0], BUTTONS[-1]
    cut(up, slab('c', (b0[0] - 4, b0[1] - 3, b1[2] + 4, b1[3] + 4), -.45, .5, .06, .001, None))
    h = px(834, 36); cut(up, lathe_cut(h, .062))
    k = KEYS
    cut(lo, slab('c', (k['x0'] - 3, k['top'] - 4, k['x0'] + 15 * k['pitch'] + 1, k['bottom'] + 2), -.55, .5, .05, .001, None))
    floor = add('floor', [px(30, 480, -.5), px(1050, 480, -.5), px(1050, 668, -.5), px(30, 668, -.5)], [(3, 2, 1, 0)], M['dark'], None)
    floor2 = add('floor2', [px(30, 20, -.40), px(1050, 20, -.40), px(1050, 460, -.40), px(30, 460, -.40)], [(3, 2, 1, 0)], M['dark'], None)
    return up, lo


def lathe_cut(p, r):
    o = lathe('c', [(r, -.3), (r, .5)], None, 32, at=(p.x, p.y, 0), closed=True); bpy.context.view_layer.update(); return o


def crack(up):
    r = random.Random(8); pts = []; p = Vector((8, 316)); d = Vector((1, .34)).normalized()
    for i in range(16):
        pts.append(p.copy()); p = p + d * 6.2 + Vector((r.uniform(-1.5, 1.5), r.uniform(-4.0, 4.0)))
    w = [1.5 * (1 - i / 15) + .25 for i in range(16)]
    ring = [px(q.x, q.y - k).to_2d() for q, k in zip(pts, w)] + [px(q.x, q.y + k).to_2d() for q, k in reversed(list(zip(pts, w)))]
    cut(up, prism('c', [tuple(q) for q in reversed(ring)], -.07, .5))


def table(M):
    add('table', [px(-300, -300, -.72), px(W + 300, -300, -.72), px(W + 300, H + 300, -.72), px(-300, H + 300, -.72)], [(3, 2, 1, 0)], M['table'], None)


def speaker(M):
    sx, sy, sr = SPEAKER; p = px(sx, sy); R = sr / S
    prof = [(R, -.12), (R, .035)] + [(R - .05 + .05 * math.cos(a), .035 + .05 * math.sin(a)) for a in [i * math.pi / 2 / 5 for i in range(1, 6)]] + [(R - .13, .085), (R - .17, .05), (R - .45, .075), (.02, .085)]
    g = lathe('grille', prof, M['cream2'], 120, at=p, closed=True)
    holes = []
    for k in range(1, 7):
        n = k * 6
        for i in range(n):
            a = 2 * math.pi * i / n + k * .26; q = .112 * k
            holes.append(lathe('h', [(.036, -.3), (.036, .3)], None, 20, at=(p.x + q * math.cos(a), p.y + q * math.sin(a), 0), closed=True))
    holes.append(lathe('h', [(.036, -.3), (.036, .3)], None, 20, at=(p.x, p.y, 0), closed=True))
    bpy.context.view_layer.update(); cut(g, join(holes))
    for a, sl in ((40, False), (138, True), (222, False), (318, False)):
        q = R + .10
        screw(Vector((p.x + q * math.cos(math.radians(a)), p.y + q * math.sin(math.radians(a)), 0)), M['steel'] if a != 138 else M['brass'], turn=a * 1.7, slot=sl)


def display(M):
    x0, y0, x1, y1 = DISPLAY
    bz = slab('bezel', (x0 - 20, y0 - 20, x1 + 20, y1 + 20), -.40, -.16, .05, .01, M['bezel'])
    cut(bz, slab('c', (x0 + 13, y0 + 12, x1 - 13, y1 - 12), -.30, .5, .05, .001, None))
    add('lcd', [px(x0 + 5, y0 + 5, -.20), px(x1 - 5, y0 + 5, -.20), px(x1 - 5, y1 - 5, -.20), px(x0 + 5, y1 - 5, -.20)], [(3, 2, 1, 0)], M['lcd'], None)


def decor(M):
    # The corner that cracked, and what holds it together.
    tape('brown1', 176, 40, 150, 44, 78, M['brown'], z=.016, seed=3, torn=(.3, .3), lift=.0, bubbles=.06, bend=over_edge)
    tape('brown2', 168, 26, 128, 40, 8, M['brown'], z=.030, seed=5, torn=(1, 1), lift=.0, bubbles=.05, bend=over_edge)
    tape('brown3', 47, 330, 88, 38, 84, M['brown'], z=.016, seed=9, torn=(1, 1), lift=.0, bubbles=.05)
    # The name.
    tape('name', 150, 250, 204, 50, 2.4, M['mask'], z=.012, seed=11, torn=(1, 1), lift=.02)
    # Labels under the knobs.
    for i, x in enumerate(KNOB_X):
        r = random.Random(i * 7 + 1)
        tape(f'lab{i}', x, 437, 124 if i != 5 else 134, 31, r.uniform(-1.8, 1.8), M['mask'], z=.010, seed=20 + i, torn=(1, 1), lift=.014)
    tape('labvol', VOLUME[0], 204, 92, 28, -1.4, M['mask'], z=.010, seed=41, lift=.014)
    tape('lablid', LID[0], 204, 92, 28, 1.6, M['mask'], z=.010, seed=43, lift=.014)
    tape('note', 926, 246, 238, 30, -1.1, M['mask'], z=.010, seed=47, lift=.016)
    # Holding the display, and the seam in the case.
    tape('d1', 272, 36, 58, 25, -42, M['gaff'], z=.012, seed=51, lift=.01)
    tape('d2', 790, 36, 58, 25, 41, M['gaff'], z=.012, seed=52, lift=.01)
    tape('w1', 1038, 470, 34, 118, 0, M['washi1'], z=.045, seed=61, torn=(.4, .4), lift=.004, uvscale=2.2, bend=over_edge)
    tape('w2', 34, 474, 32, 112, 0, M['washi2'], z=.045, seed=63, torn=(.4, .4), lift=.004, uvscale=2.2, bend=over_edge)
    screw(px(1040, 38), M['steel'], turn=12); screw(px(1040, 444), M['steel'], turn=55)
    screw(px(40, 444), M['brass'], turn=100, slot=True); screw(px(44, 648), M['steel'], turn=30, z=.03); screw(px(1036, 648), M['steel'], turn=75, z=.03)
    # The lamp, in its hole with too much hot glue.
    p = px(*LED)
    lathe('glue', [(.17, -.01), (.165, .02), (.14, .045), (.10, .05)], M['glue'], 40, wobble=lambda a, r, z: r * (1 + .10 * math.sin(3 * a + 1) + .06 * math.sin(5 * a)), at=p)


def over_edge(p):
    """Lets tape follow the rounded edge of the case instead of sticking out into the air."""
    x1, y1 = px(1066, 0).x, px(0, 12).y; x0 = px(14, 0).x; r = .42; b = .11
    dx = max(x0 + r - p.x, p.x - (x1 - r), 0); dy = max(p.y - (y1 - r), 0); 
    d = r - math.hypot(dx, dy) if dx > 0 and dy > 0 else min(p.x - x0, x1 - p.x, y1 - p.y)
    if d >= b: return p
    # Walk along the quarter circle of the bevel, then straight down.
    a = (b - d) / b
    ang = min(a * 1.0, math.pi / 2); down = b * (1 - math.cos(ang)) + max(0, a - math.pi / 2) * b
    out = b * math.sin(ang); n = Vector((0, 0))
    if dx > 0 and dy > 0:
        cx = x0 + r if p.x < 0 else x1 - r; cy = y1 - r; v = Vector((p.x - cx, p.y - cy)).normalized(); q = Vector((cx, cy)) + v * (r - b + out)
    else:
        q = Vector((p.x, p.y)); m = min(p.x - x0, x1 - p.x, y1 - p.y)
        if m == p.x - x0: q.x = x0 + b - out
        elif m == x1 - p.x: q.x = x1 - b + out
        else: q.y = y1 - b + out
    off = p.z
    return Vector((q.x + 0, q.y + 0, off - down))


def wires(M):
    # A pair of wires from a drilled hole to the lamp.
    a, b = px(884, 40), px(*LED); h = px(834, 36)
    for k, m in ((0, 'wire_red'), (1, 'wire_black')):
        o = (k - .5) * .05
        tube('wire', [(h.x, h.y + o, -.2), (h.x + .03, h.y + o, .03), (a.x - .25, a.y + .06 + o * 1.4, .05 + k * .02), (a.x + .05, a.y - .03 + o * 1.2, .04 + k * .02), (b.x - .10, b.y + .05 + o, .035), (b.x - .02, b.y + o * .6, .01)], .021, M[m])


def lamp(M, on=False):
    p = px(*LED); prof = [(.075, 0), (.075, .10)] + [(.075 * math.cos(a), .10 + .075 * math.sin(a)) for a in [i * math.pi / 2 / 8 for i in range(1, 8)]]
    lathe('led', prof, M['led_on' if on else 'led_off'], 40, at=p)


def buttons(M, down=False):
    for i, (x0, y0, x1, y1) in enumerate(BUTTONS):
        z = .02 if down else .13
        o = slab(f'btn{i}', (x0 + 2, y0 + (0 if not down else 0), x1 - 2, y1), -.3, z, .07, .045, M['red'] if i == 4 else M['cream2'], seg=6)


# ---- the six knobs. They were found in six different places.

def slab_local(pts, z0, z1, mat): return prism('part', pts, z0, z1, mat)


def knob(M, n):
    """Returns the parts that turn. Built round the origin, pointing along +x. The pointer is paint in the
    material (stripe), so it follows the shape and stops where the knob stops."""
    if n == 0:     # chunky knob with eight waves, from a play kitchen
        w = lambda a, r, z: r - (.050 * (.5 + .5 * math.cos(8 * a + math.pi)) ** 3 if r > .36 and z < .40 else 0)
        return [lathe('k', [(.49, 0)] + [(.49, .05), (.485, .30)] + arc(.425, .32, .06, 0, 85, 6) + [(.34, .385), (.32, .35), (.02, .345)], M['red_knob'], 160, w)]
    if n == 1:     # screw cap from a bottle
        w = lambda a, r, z: r + (.012 * (1 if math.sin(60 * a) > 0 else -1) if .455 < r and .04 < z < .33 else 0)
        return [lathe('k', [(.485, 0), (.485, .05), (.47, .055), (.47, .32)] + arc(.40, .325, .07, 0, 88, 6) + [(.36, .395), (.345, .385), (.02, .385)], M['yellow_knob'], 360, w, smooth=50)]
    if n == 2:     # turned wood
        return [lathe('k', [(.44, 0), (.46, .02), (.485, .08), (.49, .16), (.47, .26), (.43, .34)] + arc(.33, .33, .08, 45, 90, 4) + [(.27, .40), (.26, .385), (.02, .38)], M['wood_knob'], 120)]
    if n == 3:     # wheel from a toy car
        w = lambda a, r, z: r + (.012 * math.copysign(1, math.sin(28 * a)) if r > .46 and .05 < z < .30 else 0)
        t = lathe('k', [(.44, 0), (.475, .03), (.49, .08), (.49, .27), (.475, .32), (.44, .35), (.36, .355), (.335, .33), (.33, .20), (.02, .20)], M['rubber_knob'], 336, w, smooth=50)
        hub = lathe('k', [(.33, .1), (.33, .325), (.315, .34), (.29, .34), (.275, .32), (.16, .315), (.15, .335), (.13, .35), (.02, .355)], M['blue_knob'], 96, closed=True)
        holes = [lathe('h', [(.036, .2), (.036, .5)], None, 24, at=(.217 * math.cos(a), .217 * math.sin(a), 0), closed=True) for a in [math.pi / 5 * (2 * i + 1) for i in range(5)]]
        bpy.context.view_layer.update(); cut(hub, holes)
        return [t, hub]
    if n == 4:     # from a radio nobody misses
        w = lambda a, r, z: r - (.010 * (.5 + .5 * math.cos(72 * a)) if r > .44 and .05 < z < .33 else 0)
        o = lathe('k', [(.49, 0), (.49, .035), (.465, .04), (.46, .33)] + arc(.43, .335, .03, 0, 90, 4) + [(.37, .365), (.36, .355), (.35, .355)], M['bone_knob'], 288, w, smooth=50)
        c = lathe('k', [(.355, .3), (.355, .37), (.345, .378), (.02, .372)], M['alu_knob'], 96)
        return [o, c]
    if n == 5:     # grip knob from a control panel
        o = lathe('k', [(.49, 0), (.49, .05), (.47, .07), (.40, .09), (.02, .09)], M['black'], 96)
        q = lambda d: outline(-.33, -.115, .47, .115, .085, d, 6)
        return [o, loft('k', [(q(0), .05), (q(0), .36), (q(.012), .392), (q(.035), .40)], M['black_knob'], True, False)]


def volume_knob(M):
    w = lambda a, r, z: r - (.012 * (.5 + .5 * math.cos(36 * a)) if r > .28 and .04 < z < .30 else 0)
    return [lathe('k', [(.34, 0), (.34, .03), (.315, .045), (.305, .30)] + arc(.275, .305, .03, 0, 90, 4) + [(.24, .335), (.235, .325), (.02, .325)], M['black_vol'], 216, w, smooth=50)]


def place(parts, at, turn, z=0.0):
    """turn: 0 is straight up, 135 is fully to the right."""
    for o in parts:
        o.rotation_euler = (0, 0, o.rotation_euler.z + math.radians(90 - turn)); o.location = (at.x, at.y, z)


def lid_button(M, down=False):
    p = px(*LID); z = -.07 if down else 0
    lathe('ring', [(.46, 0), (.46, .06), (.445, .085), (.38, .10), (.355, .085), (.35, -.2)], M['black'], 96, at=p)
    prof = [(.335, -.2), (.335, .13)] + arc(.285, .13, .05, 0, 80, 6)[1:] + [(.20, .195), (.02, .205)]
    lathe('cap', [(r, h + z) for r, h in prof], M['orange'], 96, at=p)


def keys(M, state='up'):
    """state: up, a (every other white one down), b (the rest), c (black ones down)."""
    k = KEYS; n = 0
    for i in range(15):
        x0 = k['x0'] + i * k['pitch'] + 1.5; down = (state == 'a' and i % 2 == 0) or (state == 'b' and i % 2 == 1)
        dz = -.13 if down else 0
        box = (x0, k['top'], x0 + k['w'], k['bottom'] - 9)
        o = slab(f'w{i}', box, -.5, .16 + dz, .055, .035, M['keys'][i % 7] if i < 14 else M['woodkey'], seg=5, cseg=6)
    for i in range(14):
        if i % 7 not in BLACK_AFTER: continue
        xc = k['x0'] + (i + 1) * k['pitch']; dz = -.11 if state == 'c' else 0
        a, b = px(xc - k['black_w'] / 2, k['top'] + k['black_h']), px(xc + k['black_w'] / 2, k['top'] + 9)
        top = lambda d, tz: [(q[0], q[1] + (0 if q[1] > (a.y + b.y) / 2 else 0)) for q in outline(a.x, a.y, b.x, b.y, .05, d, 6)]
        rings = [(top(0, 0), -.4), (top(0, 0), .20 + dz), (top(.012, 0), .30 + dz), (top(.028, 0), .335 + dz), (top(.05, 0), .345 + dz)]
        loft(f'b{i}', rings, M['blackkey'], True, False)


def materials():
    M = {}
    M['teal'] = plastic('teal', '#1b6f78', .30, .55, coat=.25, loc=(.2, .1, 0), grime=.6)
    M['cream'] = plastic('cream', '#d3c09a', .34, .5, coat=.2, loc=(.5, .3, 0), grime=.75)
    M['cream2'] = plastic('cream2', '#d9c8a4', .33, .45, coat=.2, loc=(.8, .1, 0), grime=.7)
    M['red'] = plastic('red', '#c03a26', .26, .5, coat=.4, scale=.3, grime=.6)
    M['black'] = plastic('black', '#191a1c', .36, .35, coat=.1, scale=.3, loc=(.3, .8, 0), grime=.3)
    # The knobs, each with its own painted line: (from, to, width, colour).
    M['red_knob'] = plastic('red_knob', '#c03a26', .26, .5, coat=.4, scale=.3, grime=.6, stripe=(.05, .60, .075, '#efe9d8'))
    M['yellow_knob'] = plastic('yellow_knob', '#e2a81e', .30, .5, coat=.25, scale=.3, loc=(.4, .2, 0), grime=.6, stripe=(.05, .60, .07, '#1a1816'))
    M['wood_knob'] = wood('wood_knob', 'Wood027', (1.0, .80, .58), .5, .3, .36, 1.9, .50, coat=.35, stripe=(.05, .60, .07, '#efe9d8'))
    M['rubber_knob'] = rubber('rubber_knob', stripe=(.30, .60, .07, '#efe9d8')); M['blue_knob'] = plastic('blue_knob', '#2c5bb0', .26, .5, coat=.4, scale=.3, loc=(.1, .6, 0), grime=.6, stripe=(.08, .60, .07, '#efe9d8'))
    M['bone_knob'] = plastic('bone_knob', '#d9cbaa', .30, .5, coat=.35, scale=.3, loc=(.7, .6, 0), grime=.8, stripe=(.30, .60, .06, '#a82418')); M['alu_knob'] = metal('alu_knob', '#d4d6d6', .34, True, .9, stripe=(.10, .60, .06, '#a82418'), full=.40)
    M['black_knob'] = plastic('black_knob', '#191a1c', .36, .35, coat=.1, scale=.3, loc=(.3, .8, 0), grime=.3, stripe=(-.12, .60, .055, '#efe9d8'))
    M['black_vol'] = plastic('black_vol', '#191a1c', .36, .35, coat=.1, scale=.3, loc=(.1, .5, 0), grime=.3, stripe=(.05, .60, .05, '#efe9d8'))
    M['orange'] = plastic('orange', '#e0701a', .20, .3, coat=.6, scale=.3, loc=(.6, .8, 0), grime=.5, sss=.2)
    M['blackkey'] = plastic('blackkey', '#26282b', .30, .4, coat=.3, scale=.25, loc=(.15, .35, 0), grime=.3)
    M['keys'] = [plastic(f'key{i}', c, .27, .5, coat=.35, scale=.21, loc=(.13 * i, .31 * i, 0), grime=.65) for i, c in enumerate(KEYCOL)]
    M['white'] = plastic('white', '#ece6d6', .45, .3, scale=.4, smudge=.4, grime=.3); M['ink'] = flat('ink', '#141414', .55)
    M['steel'] = metal('steel', '#b9b9b6', .32, True, .8); M['brass'] = metal('brass', '#c79a4a', .30, True, .8)
    M['woodkey'] = wood('woodkey', 'Wood027', (1.0, .84, .62), .42, math.pi / 2, .40, 2.2, .46, coat=.15, loc=(.3, .1, 0))
    M['table'] = wood('table', 'Wood027', (1, .95, .9), .115, 0, .42, .9, .92, coat=.12, loc=(.1, .2, 0))
    M['mask'] = masking('mask'); M['brown'] = packing('brown'); M['gaff'] = gaffer('gaff')
    M['washi1'] = washi('washi1', 'washi_dots'); M['washi2'] = washi('washi2', 'washi_stripes')
    M['dark'] = flat('dark', '#0c0d0e', .8); M['bezel'] = plastic('bezel', '#1b1c1e', .42, .3, bevel=.01, scale=.3)
    M['lcd'] = flat('lcd', '#a9b58a', .34, Specular_IOR_Level=.4)
    M['glue'] = flat('glue', '#e9e2cc', .22, Subsurface_Weight=.6, Subsurface_Scale=.05, Transmission_Weight=.25)
    M['wire_red'] = flat('wr', '#a81c14', .35); M['wire_black'] = flat('wb', '#17181a', .4)
    M['led_off'] = flat('led_off', '#7d120c', .12, Subsurface_Weight=.3, Subsurface_Scale=.04, Coat_Weight=.8); M['led_on'] = flat('led_on', '#ff1a08', .12, 2.6)
    return M


def build(M, what='all'):
    table(M); up, _ = shell(M); crack(up); speaker(M); wires(M); display(M); decor(M)
    if what == 'plate': return
    lamp(M); buttons(M); keys(M); lid_button(M)
    for i, x in enumerate(KNOB_X): place(knob(M, i), px(x, KNOB_Y), 0)
    place(volume_knob(M), px(*VOLUME), 0)


if __name__ == '__main__':
    what, out = sys.argv[1], sys.argv[2]; n = int(sys.argv[3]) if len(sys.argv) > 3 else 64; sc = float(sys.argv[4]) if len(sys.argv) > 4 else 1.0
    s = reset(); M = materials(); build(M, what); camera(s, sc); light(s, f'{EXT}/hdris/colorful_studio_1k.hdr', .30, 1.2)
    render(s, out, n)
