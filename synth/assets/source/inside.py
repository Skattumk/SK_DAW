# SPDX-License-Identifier: AGPL-3.0-only
"""Under the lid: three trays, and the small parts that stand on them. Run through bake.py."""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from kit import *
import front
from layout import PAGES, TOP_LCD, TABS, LID2

OPCOL = ['#b8372a', '#dca023', '#2f5cb0', '#d9789a']          # 1 red, 2 yellow, 3 blue, 4 pink


def materials():
    M = front.materials()
    M['alu'] = metal('plate_alu', '#cfd2d2', .42, True, .22, bevel=.02, full=.35)
    M['card'] = sheet('card', 'cardboard_col.png', 'cardboard_bump.png', .24, .85, strength=.35)
    M['pcb'] = sheet('pcb', 'pcb_col.png', 'pcb_bump.png', .26, .42, 'pcb_metal.png', .4)
    M['perf'] = sheet('perf', 'perf_col.png', 'perf_bump.png', .30, .6, 'perf_metal.png', .4)
    M['tin_red'] = plastic('tin_red', '#a83a2c', .30, .7, coat=.35, scale=.24, loc=(.2, .5, 0), grime=.6)
    M['tin_blue'] = plastic('tin_blue', '#3f6fa8', .32, .7, coat=.3, scale=.24, loc=(.4, .1, 0), grime=.6)
    M['tin_green'] = plastic('tin_green', '#6f9156', .32, .7, coat=.3, scale=.24, loc=(.6, .3, 0), grime=.6)
    M['tin_yellow'] = plastic('tin_yellow', '#d3a03a', .32, .7, coat=.3, scale=.24, loc=(.1, .8, 0), grime=.6)
    M['op'] = [plastic(f'op{i}', c, .26, .5, coat=.4, scale=.3, loc=(.17 * i, .29 * i, 0), grime=.6) for i, c in enumerate(OPCOL)]
    for n, c in (('wire_red', '#a81c14'), ('wire_black', '#17181a'), ('wire_yellow', '#c99a14'), ('wire_blue', '#1f4c9a'), ('wire_green', '#2c7a3c'), ('wire_white', '#c9c4b6')): M[n] = flat(n, c, .32)
    return M


def frame(M, box, wide=5, h=.045, z=0.0):
    """A small display in a black frame. The program draws the dots."""
    x0, y0, x1, y1 = box
    f = slab('frame', (x0 - wide, y0 - wide, x1 + wide, y1 + wide), z - .02, z + h, .05, .018, M['bezel'], seg=4, cseg=6)
    cut(f, slab('c', box, z - .01, z + .5, .02, .001, None))
    add('lcd', [px(x0 - 2, y0 - 2, z + .004), px(x1 + 2, y0 - 2, z + .004), px(x1 + 2, y1 + 2, z + .004), px(x0 - 2, y1 + 2, z + .004)], [(3, 2, 1, 0)], M['lcd'], None)


def plate(M, mat, box, r=.07, holes=()):
    m = {'cream': 'cream', 'alu': 'alu', 'card': 'card', 'teal': 'teal', 'red': 'tin_red', 'blue': 'tin_blue', 'green': 'tin_green', 'yellow': 'tin_yellow'}[mat]
    tin = m.startswith('tin'); bevel = .055 if tin else (.008 if mat in ('card', 'alu') else .035)
    o = slab('plate', box, -.30 if tin else -.10, 0.0, .16 if tin else r, bevel, M[m], seg=5)
    for h in holes: cut(o, h)
    x0, y0, x1, y1 = box; rr = random.Random(int(x0 * 7 + y0)); e = 11 if not tin else 13
    for k, (x, y) in enumerate(((x0 + e, y0 + e), (x1 - e, y0 + e), (x0 + e, y1 - e), (x1 - e, y1 - e))):
        # One screw is always missing or wrong.
        if rr.random() < .12: continue
        screw(px(x, y), M['brass' if rr.random() < .25 else 'steel'], r=.055, h=.03, turn=rr.uniform(0, 90), slot=rr.random() < .25)
    return o


def case(M):
    o = slab('case', (14, 12, 1066, 688), -.72, -.02, .42, .06, M['teal'])
    cut(o, slab('c', (24, 21, 1056, 680), -.55, .5, .33, .001, None))
    add('floor', [px(20, 18, -.50), px(1060, 18, -.50), px(1060, 684, -.50), px(20, 684, -.50)], [(3, 2, 1, 0)], M['pcb'], None)


def wires(M, seed, paths):
    r = random.Random(seed); cols = ['wire_red', 'wire_black', 'wire_yellow', 'wire_blue', 'wire_green', 'wire_white']
    for k, (a, b, n) in enumerate(paths):
        for i in range(n):
            pts = []
            for t in range(6):
                x = a[0] + (b[0] - a[0]) * t / 5 + r.uniform(-3, 3); y = a[1] + (b[1] - a[1]) * t / 5 + r.uniform(-3, 3); pts.append(px(x, y, -.22 + .10 * math.sin(math.pi * t / 5) + r.uniform(-.05, .05)))
            tube('w', pts, .017, M[cols[(k * 2 + i + seed) % 6]], 6)


def key_row(M, boxes, mats, down, z=.10):
    for (x0, y0, x1, y1), m in zip(boxes, mats): slab('key', (x0 + 1.5, y0, x1 - 1.5, y1), -.2, .012 if down else z, .06, .035, m, seg=5, cseg=6)


def lid(M, down=False):
    p = px(*LID2); k = .72; z = -.05 if down else 0
    lathe('ring', [(r * k, h * k) for r, h in [(.46, 0), (.46, .06), (.445, .085), (.38, .10), (.355, .085), (.35, -.2)]], M['black'], 96, at=p)
    prof = [(.335, -.2), (.335, .13)] + arc(.285, .13, .05, 0, 80, 6)[1:] + [(.20, .195), (.02, .205)]
    lathe('cap', [(r * k, h * k + z) for r, h in prof], M['orange'], 96, at=p)


def tray(M, name, down=False):
    """down: every button of the tray is pressed, to cut the pressed ones out from."""
    P = PAGES[name]; front.table(M); case(M)
    t0, t2 = TABS[0], TABS[2]; well = slab('c', (t0[0] - 3, t0[1] - 3, t2[2] + 3, t2[3] + 3), -.35, .5, .05, .001, None)
    plate(M, 'teal', (26, 16, 1054, 82), .22, [well]); add('wellfloor', [px(t0[0] - 6, t0[1] - 6, -.09), px(t2[2] + 6, t0[1] - 6, -.09), px(t2[2] + 6, t2[3] + 6, -.09), px(t0[0] - 6, t2[3] + 6, -.09)], [(3, 2, 1, 0)], M['dark'], None)
    frame(M, TOP_LCD, 6); key_row(M, TABS, [M['cream2']] * 3, down); lid(M, down)
    tape('title', 134, 50, 176, 36, -1.2, M['mask'], z=.012, seed=71, lift=.016)
    wires(M, len(name), {'klosser': [((300, 92), (330, 80), 3), ((696, 90), (696, 684), 4), ((700, 476), (1062, 476), 4), ((880, 78), (900, 96), 3)],
                         'form': [((22, 382), (690, 382), 5), ((696, 90), (696, 684), 4), ((420, 78), (440, 96), 3)],
                         'ledninger': [((507, 90), (507, 684), 5), ((690, 90), (690, 352), 3), ((872, 90), (872, 352), 3), ((510, 356), (1060, 356), 5), ((510, 531), (1060, 531), 4)]}[name])
    for mat, *box in P['plates']:
        holes = []
        if 'sliders' in P and mat == 'cream':
            s = P['sliders']
            holes = [join([slab('c', (s['x0'] + i * s['pitch'] - 2.5, s['top'] - 6, s['x0'] + i * s['pitch'] + 2.5, s['bottom'] + 6), -.30, .5, .024, .001, None, seg=1, cseg=4) for i in range(16)])]
            add('slotfloor', [px(40, 160, -.09), px(500, 160, -.09), px(500, 304, -.09), px(40, 304, -.09)], [(3, 2, 1, 0)], M['dark'], None)
        plate(M, mat, tuple(box), holes=holes)
    for _, *box in P['lcds']: frame(M, box, 6)
    for _, *box, _ in P['tiles']: frame(M, box, 4, .035)
    if 'slots' in P:
        s = P['slots']
        for i in range(s['n']):
            y = s['y0'] + i * s['dy']
            for a, b in (s['src'], s['dst']): frame(M, (a, y - 13, b, y + 13), 4, .035)
    for i, (x, y, w, h, a, _, _) in enumerate(P['tapes']): tape('t', x, y, w, h, a, M['mask'], z=.010, seed=80 + i + len(name) * 9, lift=.014)
    if name == 'klosser':
        key_row(M, P['blocks'], M['op'], down, .15); key_row(M, P['modes'], [M['cream2']] * 2, down, .08)
        m = P['matrix']
        for i in range(4):
            for x, y in ((m['x0'] + i * m['dx'], 153), (728, m['y0'] + i * m['dy'])):
                lathe('chip', [(.115, 0), (.115, .035)] + arc(.10, .035, .015, 0, 90, 4) + [(.02, .05)], M['op'][i], 40, at=px(x, y))
        tape('ut', m['x0'] + 4 * m['dx'], 153, 44, 24, 1.5, M['mask'], z=.010, seed=93, lift=.01)
    # A bit of what holds it together.
    if name == 'form': tape('g', 696, 382, 74, 26, 90, M['washi1'], z=.03, seed=95, torn=(.4, .4), lift=.0, uvscale=2.2)
    if name == 'klosser': tape('g', 1050, 476, 60, 24, 90, M['gaff'], z=.03, seed=96, lift=.0)
    if name == 'ledninger': tape('g', 507, 226, 52, 24, 0, M['brown'], z=.03, seed=97, lift=.0, bubbles=.03)


# ---------------------------------------------------------------- small parts, on nothing but their shadow

def ground():
    o = add('ground', [(-9, -9, 0), (9, -9, 0), (9, 9, 0), (-9, 9, 0)], [(0, 1, 2, 3)], flat('g', '#b0a893', .8), None); o.is_shadow_catcher = True
    bpy.context.scene.render.film_transparent = True; bpy.context.scene.render.image_settings.color_mode = 'RGBA'


def small_knob(col, large=False, dark=False):
    k = 1.5 if large else 1.0; line = '#efe9d8' if dark or col not in ('#dca023', '#d9789a') else '#1a1816'
    m = plastic('small', col, .28, .5, coat=.3, scale=.35, loc=(.3, .3, 0), grime=.5, stripe=(.02 * k, .4, .034 * (1.25 if large else 1), line))
    w = lambda a, r, z: r - (.012 * k * (.5 + .5 * math.cos((18 if not large else 24) * a)) if r > .165 * k and .02 < z < .17 * k else 0)
    return lathe('k', [(r * k, z * k) for r, z in [(.200, 0), (.200, .018), (.190, .028), (.182, .155)] + arc(.160, .158, .022, 0, 90, 5) + [(.140, .180), (.135, .172), (.02, .172)]], m, 180, w, smooth=50)


def slider_cap(i):
    m = plastic('cap', OPCOL[i], .26, .5, coat=.4, scale=.4, loc=(.2, .2 * i, 0), grime=.4); w = flat('line', '#efe9d8' if i in (0, 2) else '#1a1816', .5)
    c = (540, 350); o = slab('cap', (c[0] - 11, c[1] - 8, c[0] + 11, c[1] + 8), .0, .15, .035, .03, m, seg=5, cseg=6)
    slab('line', (c[0] - 9.5, c[1] - 1.3, c[0] + 9.5, c[1] + 1.3), .10, .1525, .004, .001, w)


def toggle(on):
    st = metal('tg', '#c9c9c6', .22, False); nut = metal('nut', '#a9a9a6', .35, True, .9)
    lathe('nut', [(.115, 0), (.115, .045), (.105, .055), (.075, .055), (.072, .08), (.05, .085)], nut, 6, smooth=20)
    lathe('collar', [(.075, .04), (.075, .10), (.065, .115), (.03, .11)], st, 40)
    b = lathe('bat', [(.026, 0), (.032, .10), (.046, .24), (.050, .28)] + arc(0, .28, .050, 0, 85, 6)[1:], st, 32); b.location = (0, 0, .06); b.rotation_euler = (math.radians(-38 if on else 38), 0, 0)


def paper(w, h, first, step, col='paper_col.png', yellow=False, curl=.05):
    """Ruled paper, or a sticky note. first and step: where the lines are, in pixels from the top."""
    m = Mat('paper'); c = m.img(f'{GEN}/{col}', .19, data=False); b = m.img(f'{GEN}/paper_bump.png', .115, loc=(.52, .5, 0))
    if yellow: c = m.mix(c, srgb('#f2d768'), 1.0, 'MULTIPLY')
    else:
        x = m.n.new('ShaderNodeSeparateXYZ'); m.l.new(m.coord('UV'), x.inputs[0])
        f = m.math('FRACT', m.math('DIVIDE', m.math('SUBTRACT', x.outputs[1], first), step)); below = m.math('GREATER_THAN', x.outputs[1], first - 2)
        rule = m.math('MULTIPLY', m.math('LESS_THAN', f, 1.1 / step), below); c = m.mix(c, srgb('#7fa3bd'), m.math('MULTIPLY', rule, .55))
        edge = m.math('LESS_THAN', m.math('ABSOLUTE', m.math('SUBTRACT', x.outputs[0], 172)), .6); c = m.mix(c, srgb('#c9695c'), m.math('MULTIPLY', edge, .55))
    m.set(Base_Color=c, Roughness=.85, Specular_IOR_Level=.2, Normal=m.bump(b, .5, .05), Subsurface_Weight=.1, Subsurface_Scale=.02)
    nx, ny = 60, 44; V, F, UV = [], [], []
    for j in range(ny + 1):
        for i in range(nx + 1):
            u, v = i / nx, j / ny; x, y = u * w, v * h; p = px(540 - w / 2 + x, 350 - h / 2 + y)
            d = min(1 - u, u) * w; e = (1 - v) * h
            z = .02 + .02 * noise.noise(Vector((u * 2.2, v * 2.2, 3))) + curl * max(0, 1 - math.hypot(d, e) / 130) ** 2 * (1.6 if u > .5 else .7) + (curl * 1.4 * max(0, 1 - e / 90) ** 2 if yellow else 0)
            V.append((p.x, p.y, max(z, .004))); UV.append((x, y))
    for j in range(ny):
        for i in range(nx): a = j * (nx + 1) + i; F.append((a, a + nx + 1, a + nx + 2, a + 1))
    o = add('sheet', V, F, m.m, None, UV)
    for q in o.data.polygons: q.use_smooth = True
