# SPDX-License-Identifier: AGPL-3.0-only
"""Building blocks for the pictures: geometry, materials, light and camera. Used by the scripts beside it.

100 px at 100 % is one unit. The camera has no perspective and leans TILT degrees, so that you see the
front of knobs and keys, while a part looks the same wherever it stands. px(x, y) turns a position in the
window into a position on the panel (z = 0)."""
import bpy, bmesh, math, os, random
from mathutils import Vector, Matrix, noise

W, H, S = 1080, 700, 100.0
TILT = math.radians(18)
CT, ST = math.cos(TILT), math.sin(TILT)
GEN = os.environ.get('SURR_GEN', '/home/claude/synth-work/gen')
EXT = os.environ.get('SURR_EXT', '/home/claude/synth-work/tex/npm/aframe-enviropacks/package/asset')


def px(x, y, z=0.0):
    return Vector(((x - W / 2) / S, (H / 2 - y) / S / CT, z))


def srgb(h):
    h = h.lstrip('#'); c = [int(h[i:i + 2], 16) / 255 for i in (0, 2, 4)]
    return tuple((v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4) for v in c) + (1,)


# ---------------------------------------------------------------- scene

def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    s = bpy.context.scene
    s.render.engine = 'CYCLES'; s.cycles.device = 'CPU'
    s.render.threads_mode = 'FIXED'; s.render.threads = int(os.environ.get('SURR_THREADS', '2'))
    s.cycles.use_adaptive_sampling = True; s.cycles.adaptive_threshold = .015
    s.cycles.use_denoising = True; s.cycles.denoiser = 'OPENIMAGEDENOISE'
    s.cycles.max_bounces = 5; s.cycles.diffuse_bounces = 2; s.cycles.glossy_bounces = 3; s.cycles.transmission_bounces = 4
    s.cycles.caustics_reflective = s.cycles.caustics_refractive = False
    s.cycles.sample_clamp_indirect = 6
    s.view_settings.view_transform = 'AgX'; s.view_settings.look = 'AgX - Medium High Contrast'
    s.view_settings.exposure = -.18
    s.render.image_settings.file_format = 'PNG'; s.render.image_settings.color_mode = 'RGB'
    s.render.film_transparent = False
    s.render.use_persistent_data = True
    return s


def camera(scene, scale=2.0, crop=None):
    """crop = (x, y, w, h) in window pixels at 100 %. The rest of the picture is not rendered."""
    x, y, w, h = crop or (0, 0, W, H)
    cam = bpy.data.cameras.new('cam'); o = bpy.data.objects.new('cam', cam); scene.collection.objects.link(o)
    cam.type = 'ORTHO'; cam.ortho_scale = max(w, h) / S; cam.sensor_fit = 'AUTO'
    c = px(x + w / 2, y + h / 2)
    d = Vector((0, -ST, CT)) * 20
    o.location = c + d; o.rotation_euler = (TILT, 0, 0)
    cam.clip_end = 100
    scene.camera = o
    scene.render.resolution_x = round(w * scale); scene.render.resolution_y = round(h * scale); scene.render.resolution_percentage = 100
    return o


def light(scene, hdri=None, strength=.55, rot=0.0):
    w = bpy.data.worlds.new('w'); scene.world = w; w.use_nodes = True
    nt = w.node_tree; bg = nt.nodes['Background']; bg.inputs['Strength'].default_value = strength
    if hdri:
        env = nt.nodes.new('ShaderNodeTexEnvironment'); env.image = bpy.data.images.load(hdri)
        mp = nt.nodes.new('ShaderNodeMapping'); tc = nt.nodes.new('ShaderNodeTexCoord'); mp.inputs['Rotation'].default_value = (0, 0, rot)
        # Take most of the colour out: the light in a photo studio is close to neutral.
        hs = nt.nodes.new('ShaderNodeHueSaturation'); hs.inputs['Saturation'].default_value = .35
        nt.links.new(tc.outputs['Generated'], mp.inputs[0]); nt.links.new(mp.outputs[0], env.inputs[0])
        nt.links.new(env.outputs[0], hs.inputs['Color']); nt.links.new(hs.outputs[0], bg.inputs[0])
    def area(name, loc, target, size, power, col=(1, 1, 1), shape='RECTANGLE', size_y=None):
        l = bpy.data.lights.new(name, 'AREA'); l.energy = power; l.size = size; l.color = col; l.shape = shape
        if shape == 'RECTANGLE': l.size_y = size_y or size
        o = bpy.data.objects.new(name, l); scene.collection.objects.link(o)
        o.location = loc; o.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler()
        return o
    area('key', (-6.5, 7.0, 8.0), (-.6, .3, 0), 2.6, 980, (1.0, .945, .87), size_y=2.0)
    area('fill', (8.5, -3.5, 7.5), (0, 0, 0), 5.0, 70, (.80, .89, 1.0))
    area('rim', (3.5, 9.0, 3.0), (.5, 1, 0), 6.0, 190, (1.0, .97, .93), size_y=.7)


def render(scene, path, samples=96):
    scene.cycles.samples = samples; scene.render.filepath = path
    bpy.ops.render.render(write_still=True)


# ---------------------------------------------------------------- geometry

def add(name, verts, faces, mat=None, smooth=35, uvs=None):
    me = bpy.data.meshes.new(name); me.from_pydata([tuple(v) for v in verts], [], faces); me.validate(); me.update()
    if uvs:
        uv = me.uv_layers.new(name='uv')
        for l in me.loops: uv.data[l.index].uv = uvs[l.vertex_index]
    o = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(o)
    if mat: me.materials.append(mat)
    if smooth is not None: shade(o, smooth)
    return o


def shade(o, angle=35):
    me = o.data
    for p in me.polygons: p.use_smooth = True
    bm = bmesh.new(); bm.from_mesh(me)
    lim = math.radians(angle)
    for e in bm.edges: e.smooth = not (len(e.link_faces) == 2 and e.calc_face_angle(0) > lim)
    bm.to_mesh(me); bm.free()


def outline(x0, y0, x1, y1, r, inset=0.0, seg=10):
    """Rounded rectangle in world units, anticlockwise. r: one radius or (top left, top right, bottom right, bottom left)."""
    if not isinstance(r, (tuple, list)): r = (r,) * 4
    tl, tr, br, bl = r; pts = []
    for cx, cy, rr, a0 in ((x1 - tr, y1 - tr, tr, 0), (x0 + tl, y1 - tl, tl, 90), (x0 + bl, y0 + bl, bl, 180), (x1 - br, y0 + br, br, 270)):
        q = max(rr - inset, 1e-4)
        for i in range(seg + 1):
            a = math.radians(a0 + 90 * i / seg); pts.append((cx + q * math.cos(a), cy + q * math.sin(a)))
    return pts


def loft(name, rings, mat, cap_top=True, cap_bottom=False, smooth=35):
    """rings: list of (points, z)."""
    v, f = [], []; n = len(rings[0][0])
    for pts, z in rings: v += [(p[0], p[1], z) if len(p) == 2 else p for p in pts]
    for k in range(len(rings) - 1):
        for i in range(n):
            j = (i + 1) % n; f.append((k * n + i, k * n + j, (k + 1) * n + j, (k + 1) * n + i))
    if cap_top: f.append(tuple(range((len(rings) - 1) * n, len(rings) * n)))
    if cap_bottom: f.append(tuple(reversed(range(n))))
    return add(name, v, f, mat, smooth)


def slab(name, box, z0, z1, r, bevel, mat, seg=6, bottom=True, cseg=10):
    """box in window pixels (x0, y0, x1, y1)."""
    a, b = px(box[0], box[3]), px(box[2], box[1])
    rings = [(outline(a.x, a.y, b.x, b.y, r, 0, cseg), z0)]
    for i in range(seg + 1):
        t = math.pi / 2 * i / seg
        rings.append((outline(a.x, a.y, b.x, b.y, r, bevel * (1 - math.cos(t)), cseg), z1 - bevel * (1 - math.sin(t))))
    return loft(name, rings, mat, True, bottom)


def prism(name, pts, z0, z1, mat=None):
    return loft(name, [(pts, z0), (pts, z1)], mat, True, True)


def cut(o, cutters):
    """Boolean difference, one cutter object at a time or many joined."""
    if not isinstance(cutters, (list, tuple)): cutters = [cutters]
    for c in cutters:
        m = o.modifiers.new('b', 'BOOLEAN'); m.operation = 'DIFFERENCE'; m.object = c; m.solver = 'EXACT'
    dg = bpy.context.evaluated_depsgraph_get(); me = bpy.data.meshes.new_from_object(o.evaluated_get(dg))
    o.modifiers.clear(); o.data = me
    for c in cutters: bpy.data.objects.remove(c)
    shade(o, 35)


def join(objs):
    bm = bmesh.new()
    for o in objs:
        me = o.data.copy(); me.transform(o.matrix_world); bm.from_mesh(me)
    me = bpy.data.meshes.new('joined'); bm.to_mesh(me); bm.free()
    for o in objs: bpy.data.objects.remove(o)
    o = bpy.data.objects.new('joined', me); bpy.context.scene.collection.objects.link(o)
    return o


def lathe(name, profile, mat, seg=96, wobble=None, at=(0, 0, 0), smooth=35, closed=False):
    """profile: list of (radius, z) from the bottom to the middle of the top. wobble(angle, radius, z) changes the radius."""
    v, f = [], []
    prof = [p for p in profile if p[0] > 1e-5]; n = len(prof)
    for r, z in prof:
        for i in range(seg):
            a = 2 * math.pi * i / seg; q = wobble(a, r, z) if wobble else r
            v.append((q * math.cos(a), q * math.sin(a), z))
    for k in range(n - 1):
        for i in range(seg):
            j = (i + 1) % seg; f.append((k * seg + i, k * seg + j, (k + 1) * seg + j, (k + 1) * seg + i))
    f.append(tuple((n - 1) * seg + i for i in range(seg)))
    if closed: f.append(tuple(reversed(range(seg))))
    o = add(name, v, f, mat, smooth); o.location = at
    return o


def arc(cx, cz, r, a0, a1, n=6):
    return [(cx + r * math.cos(math.radians(a0 + (a1 - a0) * i / n)), cz + r * math.sin(math.radians(a0 + (a1 - a0) * i / n))) for i in range(n + 1)]


def tube(name, pts, radius, mat, res=8):
    cu = bpy.data.curves.new(name, 'CURVE'); cu.dimensions = '3D'; cu.bevel_depth = radius; cu.bevel_resolution = 5; cu.resolution_u = res
    sp = cu.splines.new('BEZIER'); sp.bezier_points.add(len(pts) - 1)
    for b, p in zip(sp.bezier_points, pts):
        b.co = p; b.handle_left_type = b.handle_right_type = 'AUTO'
    o = bpy.data.objects.new(name, cu); bpy.context.scene.collection.objects.link(o); cu.materials.append(mat)
    cu.use_fill_caps = True
    return o


def tape(name, cx, cy, length, width, angle, mat, z=.012, seed=0, torn=(1, 1), lift=.012, bubbles=0.0, bend=None, thick=.006, uvscale=None):
    """A strip of tape, centre and size in window pixels. torn: how ragged each end is (0 = cut with scissors)."""
    r = random.Random(seed); c = px(cx, cy); L, Wd = length / S, width / S
    nu, nv = max(24, int(L * 40)), max(10, int(Wd * 36))
    ends = []
    for side in range(2):
        prof = [0.0] * (nv + 1)
        if torn[side]:
            v = 0
            for j in range(nv + 1):
                v = v * .55 + r.uniform(-1, 1) * .5; prof[j] = v * .028 * torn[side]
            slope = r.uniform(-.05, .05) * torn[side]
            prof = [p + slope * (j / nv - .5) for j, p in enumerate(prof)]
        ends.append(prof)
    ca, sa = math.cos(math.radians(angle)), math.sin(math.radians(angle)); off = r.random() * 100
    V, F, UV = [], [], []
    us = uvscale or 4.0
    for i in range(nu + 1):
        t = i / nu
        for j in range(nv + 1):
            s = j / nv
            x0 = -L / 2 + ends[0][j]; x1 = L / 2 + ends[1][j]; x = x0 + (x1 - x0) * t; y = (s - .5) * Wd
            y += .004 * noise.noise(Vector((x * 6, s * 2, off)))
            h = z + .004 * noise.noise(Vector((x * 5, y * 5, off + 3)))
            e = min(t, 1 - t) * L; h += lift * max(0, 1 - e / .10) ** 2 * (.6 + .8 * noise.noise(Vector((s * 3, off, t * 2))) ** 2 + .2)
            if bubbles: h += bubbles * max(0, noise.noise(Vector((x * 2.2, y * 9, off + 9))) - .18)
            p = Vector((x * ca - y * sa, x * sa + y * ca, h))
            p.x += c.x; p.y += c.y
            if bend: p = bend(p)
            V.append(p); UV.append((y / us + r.random() * 0 + (seed * .37) % 1, x / us + (seed * .61) % 1))
    for i in range(nu):
        for j in range(nv): a = i * (nv + 1) + j; F.append((a, a + nv + 1, a + nv + 2, a + 1))
    o = add(name, V, F, mat, None, UV)
    for p in o.data.polygons: p.use_smooth = True
    m = o.modifiers.new('t', 'SOLIDIFY'); m.thickness = thick; m.offset = 1
    return o


def screw(at, mat, r=.085, h=.045, turn=20, slot=False, z=0.0):
    prof = [(r, 0), (r, .4 * h)] + [(r * math.cos(a), .4 * h + .6 * h * math.sin(a)) for a in [i * math.pi / 2 / 8 for i in range(1, 9)]][:-1]
    o = lathe('screw', prof, mat, 40)
    w = r * .22; l = r * .72; d = h * .1
    boxes = []
    for k in range(1 if slot else 2):
        ll = r * 1.4 if slot else l
        b = prism('c', [(-ll, -w / 2), (ll, -w / 2), (ll, w / 2), (-ll, w / 2)], d, h * 2)
        b.rotation_euler = (0, 0, math.pi / 2 * k); boxes.append(b)
    bpy.context.view_layer.update()
    for b in boxes: cut(o, b)
    o.location = (at.x, at.y, z); o.rotation_euler = (0, 0, math.radians(turn))
    return o


# ---------------------------------------------------------------- materials

class Mat:
    def __init__(self, name):
        self.m = bpy.data.materials.new(name); self.m.use_nodes = True
        self.nt = self.m.node_tree; self.n = self.nt.nodes; self.l = self.nt.links
        self.p = self.n['Principled BSDF']; self.co = None

    def coord(self, kind='Object'):
        if self.co is None: self.co = self.n.new('ShaderNodeTexCoord')
        return self.co.outputs[kind]

    def img(self, path, scale=1.0, rot=0.0, loc=(0, 0, 0), data=True, uv=False, box=True):
        t = self.n.new('ShaderNodeTexImage'); t.image = bpy.data.images.load(path, check_existing=True)
        if data: t.image.colorspace_settings.name = 'Non-Color'
        mp = self.n.new('ShaderNodeMapping'); s = scale if isinstance(scale, (tuple, list)) else (scale,) * 3
        mp.inputs['Scale'].default_value = s; mp.inputs['Rotation'].default_value = (0, 0, rot); mp.inputs['Location'].default_value = loc
        self.l.new(self.coord('UV' if uv else 'Object'), mp.inputs[0]); self.l.new(mp.outputs[0], t.inputs[0])
        if box and not uv: t.projection = 'BOX'; t.projection_blend = .25
        return t.outputs[0]

    def math(self, op, a, b=0.0, c=None, clamp=False):
        n = self.n.new('ShaderNodeMath'); n.operation = op; n.use_clamp = clamp
        for i, v in enumerate((a, b, c)):
            if v is None: continue
            if isinstance(v, (int, float)): n.inputs[i].default_value = v
            else: self.l.new(v, n.inputs[i])
        return n.outputs[0]

    def mix(self, a, b, f, mode='MIX'):
        n = self.n.new('ShaderNodeMix'); n.data_type = 'RGBA'; n.blend_type = mode; n.clamp_factor = True
        for s, v in ((n.inputs[0], f), (n.inputs[6], a), (n.inputs[7], b)):
            if isinstance(v, (int, float)): s.default_value = v
            elif isinstance(v, tuple): s.default_value = v
            else: self.l.new(v, s)
        return n.outputs[2]

    def noise(self, scale, detail=4, rough=.5):
        n = self.n.new('ShaderNodeTexNoise'); n.inputs['Scale'].default_value = scale; n.inputs['Detail'].default_value = detail; n.inputs['Roughness'].default_value = rough
        self.l.new(self.coord(), n.inputs['Vector']); return n.outputs[0]

    def set(self, **k):
        for key, v in k.items():
            s = self.p.inputs[key.replace('_', ' ')]
            if isinstance(v, (int, float, tuple)): s.default_value = v
            else: self.l.new(v, s)
        return self

    def bump(self, h, strength=.2, dist=.02, normal=None):
        b = self.n.new('ShaderNodeBump'); b.inputs['Strength'].default_value = strength; b.inputs['Distance'].default_value = dist
        self.l.new(h, b.inputs['Height'])
        if normal is not None: self.l.new(normal, b.inputs['Normal'])
        return b.outputs[0]

    def stripe(self, base, s):
        """A painted line from the middle outwards, with the slightly uneven edge that a brush leaves."""
        x = self.n.new('ShaderNodeSeparateXYZ'); self.l.new(self.coord(), x.inputs[0]); wob = self.math('MULTIPLY', self.math('SUBTRACT', self.noise(22, 2), .5), .012)
        side = self.math('ABSOLUTE', self.math('ADD', x.outputs[1], wob)); inside = self.math('LESS_THAN', side, s[2] / 2)
        k = self.math('MULTIPLY', inside, self.math('MULTIPLY', self.math('GREATER_THAN', x.outputs[0], s[0]), self.math('LESS_THAN', x.outputs[0], s[1])))
        return self.mix(base, srgb(s[3]), self.math('MULTIPLY', k, .96)), k

    def bevel(self, radius=.015, samples=2):
        b = self.n.new('ShaderNodeBevel'); b.samples = samples; b.inputs['Radius'].default_value = radius
        return b.outputs[0]


def plastic(name, col, rough=.32, wear=.5, coat=.0, bevel=.018, scale=.19, loc=(0, 0, 0), sss=.06, spec=.5, smudge=1.0, scratch=1.0, peel=1.0, grime=.5, stripe=None):
    """Moulded plastic that has been in use: fingerprints and grease in the gloss, hairline scratches, faded edges."""
    m = Mat(name); c = srgb(col) if isinstance(col, str) else col
    sc = m.img(f'{GEN}/scratches.png', scale, .3, loc)
    sm = m.img(f'{GEN}/smudges.png', scale * .9, .9, (loc[0] + .3, loc[1] + .7, loc[2]))
    ro = m.img(f'{EXT}/Metal035_2K-JPG/Metal035_2K_Roughness.jpg', scale * .6, .2, loc)
    du = m.img(f'{GEN}/dust.png', scale * 1.3, 1.1, loc)
    big = m.noise(.9, 3)
    nb = m.bevel(bevel)
    # Where the rounded normal differs from the flat one, there is an edge.
    geo = m.n.new('ShaderNodeNewGeometry'); dot = m.n.new('ShaderNodeVectorMath'); dot.operation = 'DOT_PRODUCT'
    m.l.new(geo.outputs['Normal'], dot.inputs[0]); m.l.new(nb, dot.inputs[1])
    edge = m.math('MULTIPLY', m.math('SUBTRACT', 1.0, dot.outputs['Value']), 5.0, clamp=True)
    edge = m.math('MULTIPLY', edge, m.math('MULTIPLY', m.noise(14, 5, .7), 1.5), clamp=True)
    base = m.mix(tuple(v * .86 for v in c[:3]) + (1,), tuple(min(1, v * 1.10) for v in c[:3]) + (1,), big)
    pale = tuple(v * .45 + .42 for v in c[:3]) + (1,)
    base = m.mix(base, pale, m.math('MULTIPLY', edge, wear * .8))
    base = m.mix(base, pale, m.math('MULTIPLY', sc, .30 * wear * scratch))
    ao = m.n.new('ShaderNodeAmbientOcclusion'); ao.samples = 1; ao.inputs['Distance'].default_value = .16
    dirt = m.math('MULTIPLY', m.math('SUBTRACT', 1.0, ao.outputs['AO']), grime, clamp=True)
    base = m.mix(base, tuple(v * .28 for v in c[:3]) + (1,), dirt)
    if stripe: base, _ = m.stripe(base, stripe)
    base = m.mix(base, (.55, .53, .48, 1), m.math('MULTIPLY', du, .28))
    r = m.math('ADD', rough, m.math('MULTIPLY', m.math('SUBTRACT', sm, .25), .30 * smudge))
    r = m.math('ADD', r, m.math('MULTIPLY', m.math('SUBTRACT', ro, .22), .55 * smudge))
    r = m.math('ADD', r, m.math('MULTIPLY', sc, .25 * scratch), clamp=True)
    h = m.math('SUBTRACT', m.math('MULTIPLY', m.noise(24, 2), .55 * peel), m.math('MULTIPLY', sc, .5 * scratch))
    h = m.math('ADD', h, m.math('MULTIPLY', du, .35))
    m.set(Base_Color=base, Roughness=r, Normal=m.bump(h, .16, .012, nb), Subsurface_Weight=sss, Subsurface_Scale=.05, Specular_IOR_Level=spec, Coat_Weight=coat, Coat_Roughness=.12)
    return m.m


def metal(name, col='#c8c8c4', rough=.3, brushed=True, scale=.5, bevel=.008, stripe=None, full=1.0):
    m = Mat(name); a = m.img(f'{EXT}/Metal009_2K-JPG/Metal009_2K_Roughness.jpg', scale); s = m.img(f'{GEN}/scratches.png', .5)
    r = m.math('ADD', rough, m.math('MULTIPLY', m.math('SUBTRACT', a, .45), .5 if brushed else .15)); r = m.math('ADD', r, m.math('MULTIPLY', s, .2), clamp=True)
    c = m.mix(srgb(col), tuple(v * .72 for v in srgb(col)[:3]) + (1,), m.noise(3, 5))
    if stripe:
        c, mask = m.stripe(c, stripe); full = m.math('SUBTRACT', full, mask, clamp=True); r = m.math('ADD', r, m.math('MULTIPLY', mask, .3), clamp=True)
    m.set(Base_Color=c, Metallic=full, Roughness=r, Normal=m.bump(m.math('SUBTRACT', a, s), .12 if brushed else .05, .01, m.bevel(bevel)))
    return m.m


def rubber(name, col='#1b1b1c', rough=.62, stripe=None):
    m = Mat(name); n = m.noise(40, 4); s = m.img(f'{GEN}/smudges.png', .4); d = m.img(f'{GEN}/dust.png', .5)
    c = m.mix(srgb(col), tuple(v + .05 for v in srgb(col)[:3]) + (1,), m.math('MULTIPLY', s, .6)); c = m.mix(c, (.5, .48, .44, 1), m.math('MULTIPLY', d, .4))
    if stripe: c, _ = m.stripe(c, stripe)
    m.set(Base_Color=c, Roughness=m.math('ADD', rough, m.math('MULTIPLY', s, .15)), Normal=m.bump(n, .12, .01, m.bevel(.02)))
    return m.m


def wood(name, tex='Wood027', tint=(1, 1, 1), scale=.3, rot=0.0, rough=.45, bright=1.0, gamma=1.0, coat=0.0, loc=(0, 0, 0), stripe=None):
    m = Mat(name); p = f'{EXT}/{tex}_2K-JPG/{tex}_2K_'
    c = m.img(p + 'Color.jpg', scale, rot, loc, data=False)
    g = m.n.new('ShaderNodeGamma'); g.inputs[1].default_value = gamma; m.l.new(c, g.inputs[0])
    c = m.mix(g.outputs[0], tuple(t * bright for t in tint) + (1,), 1.0, 'MULTIPLY')
    r = m.img(p + 'Roughness.jpg', scale, rot, loc); s = m.img(f'{GEN}/scratches.png', .3)
    c = m.mix(c, (.75, .62, .45, 1), m.math('MULTIPLY', s, .10))
    if stripe: c, _ = m.stripe(c, stripe)
    m.set(Base_Color=c, Roughness=m.math('ADD', m.math('MULTIPLY', r, .6), rough - .3, clamp=True), Coat_Weight=coat, Coat_Roughness=.2,
          Normal=m.bump(m.math('SUBTRACT', r, s), .15, .015, m.bevel(.02)))
    return m.m


def masking(name, tint=(1, 1, 1), scale=1.0):
    m = Mat(name); b = m.img(f'{GEN}/masking_bump.png', 1.0 * scale, math.pi / 2, uv=True); c = m.img(f'{GEN}/masking_col.png', 1.0 * scale, math.pi / 2, data=False, uv=True)
    c = m.mix(c, tint + (1,), 1.0, 'MULTIPLY'); s = m.img(f'{GEN}/smudges.png', .35); c = m.mix(c, (.36, .30, .20, 1), m.math('MULTIPLY', s, .16))
    m.set(Base_Color=c, Roughness=.78, Specular_IOR_Level=.3, Normal=m.bump(b, .55, .014), Subsurface_Weight=.12, Subsurface_Scale=.02)
    return m.m


def washi(name, pattern, scale=1.0, alpha=.93, rot=0.0):
    m = Mat(name); c = m.img(f'{GEN}/{pattern}.png', scale, rot, data=False, uv=True); f = m.img(f'{GEN}/washi_fibre.png', scale * .8, uv=True)
    m.set(Base_Color=c, Roughness=.62, Specular_IOR_Level=.25, Normal=m.bump(f, .3, .008), Alpha=m.math('ADD', alpha - .05, m.math('MULTIPLY', f, .15), clamp=True))
    return m.m


def packing(name, col='#8a5a2c'):
    """Brown packing tape: glossy film with light coming through, stretched lines and air under it."""
    m = Mat(name); n = m.noise(5, 5, .65); st = m.img(f'{GEN}/masking_bump.png', (.25, 1.2, 1), 0, uv=True); s = m.img(f'{GEN}/scratches.png', .4)
    c = m.mix(srgb(col), tuple(v * 1.45 for v in srgb(col)[:3]) + (1,), n)
    m.set(Base_Color=c, Roughness=m.math('ADD', .14, m.math('MULTIPLY', st, .16)), Normal=m.bump(m.math('ADD', m.math('MULTIPLY', st, .35), n), .25, .025),
          Alpha=.86, Coat_Weight=.5, Coat_Roughness=.08)
    return m.m


def gaffer(name, col='#2b2d30'):
    m = Mat(name); w = m.img(f'{GEN}/weave_bump.png', 1.6, uv=True); s = m.img(f'{GEN}/smudges.png', .35); d = m.img(f'{GEN}/dust.png', .6)
    c = m.mix(tuple(v * .55 for v in srgb(col)[:3]) + (1,), tuple(v * 1.5 for v in srgb(col)[:3]) + (1,), w); c = m.mix(c, (.30, .29, .27, 1), m.math('MULTIPLY', s, .22)); c = m.mix(c, (.6, .58, .5, 1), m.math('MULTIPLY', d, .5))
    m.set(Base_Color=c, Roughness=.55, Normal=m.bump(w, .5, .012))
    return m.m


def flat(name, col, rough=.5, emit=0.0, **k):
    m = Mat(name); c = srgb(col); m.set(Base_Color=c, Roughness=rough, **k)
    if emit: m.set(Emission_Color=c, Emission_Strength=emit)
    return m.m


def sheet(name, col, bump, scale, rough=.75, metalmap=None, strength=.3, rot=0.0, loc=(0, 0, 0)):
    """A flat material made of a colour map and a height map from textures.py."""
    m = Mat(name); c = m.img(f'{GEN}/{col}', scale, rot, loc, data=False); b = m.img(f'{GEN}/{bump}', scale, rot, loc); s = m.img(f'{GEN}/smudges.png', .22)
    c = m.mix(c, (.05, .045, .04, 1), m.math('MULTIPLY', s, .18)); r = m.math('ADD', rough - .08, m.math('MULTIPLY', s, .2))
    if metalmap:
        k = m.img(f'{GEN}/{metalmap}', scale, rot, loc); m.set(Metallic=k); r = m.math('SUBTRACT', r, m.math('MULTIPLY', k, .25))
    m.set(Base_Color=c, Roughness=r, Normal=m.bump(b, strength, .02, m.bevel(.01)))
    return m.m
