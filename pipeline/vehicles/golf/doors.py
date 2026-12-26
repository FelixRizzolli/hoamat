"""Doors, bonnet, tailgate and bumpers as meshes of their own, with what they hide when they are closed.

The seams run along the floor of the shut lines that panels.py pressed into the shell. split() deals the finished
objects out to the parts and cuts those that reach over a seam; build() adds inner sides, frames, engine bay and boot.
"""
import json
import math

import bpy
import numpy as np
from mathutils import Matrix, Vector

import panels
from cut import polygon_field, rounded
from sheet import Mesh
from util import box, revolve, round_profile, spline, sweep

SHUT = [(1.90, 0.660), (1.60, 0.672), (1.20, 0.692), (0.90, 0.706), (0.855, 0.708), (0.850, 0.690),
        (0.898, 0.450), (0.924, 0.20), (0.931, 0.0), (0.931, -0.5), (1.90, -0.5)]
SLOPE = (-1.714, 0.988, 0.674, 0.738)
BELT = 0.905


# ---- seams: negative inside the part; q are positions (x, y, z)
_door = polygon_field(rounded(panels.DOOR), lambda q: q[:, [0, 2]])
_shut = polygon_field(SHUT, lambda q: np.stack([q[:, 0], np.abs(q[:, 1])], 1))
_hatch = polygon_field(panels.mirror_outline(panels.HATCH), panels.HATCH_SLOPE)


def f_door(sign):
    return lambda q: np.maximum(_door(q), 0.42 - sign * q[:, 1])


def f_bonnet(q):
    return np.maximum.reduce([_shut(q), 0.7375 - q[:, 2]])


def f_boot(q):
    return np.maximum.reduce([_hatch(q), 0.735 - q[:, 2], q[:, 0] + 1.20])


CUTS = {'DoorFL': f_door(1), 'DoorFR': f_door(-1), 'Bonnet': f_bonnet, 'Boot': f_boot}


# ---- cutting finished objects
def read(obj):
    """Triangles with their own corners: points, normals, materials."""
    me = obj.data
    me.calc_loop_triangles()
    k = len(me.loop_triangles)
    v, n = np.empty(len(me.vertices) * 3), np.empty(len(me.loops) * 3, np.float32)
    f, l, q, m = np.empty(k * 3, int), np.empty(k * 3, int), np.empty(k, int), np.empty(len(me.polygons), int)
    me.vertices.foreach_get('co', v)
    me.corner_normals.foreach_get('vector', n)
    me.loop_triangles.foreach_get('vertices', f)
    me.loop_triangles.foreach_get('loops', l)
    me.loop_triangles.foreach_get('polygon_index', q)
    me.polygons.foreach_get('material_index', m)
    p, n = v.reshape(-1, 3)[f], n.reshape(-1, 3)[l].astype(float)
    key = np.round(np.concatenate([p * 1e6, n * 500], 1)).astype(np.int64)
    _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
    return p[first], n[first], inv.reshape(-1, 3), m[q]


def write(name, p, t, n, slots, mats, wind=True):
    """An object from triangles; with wind every face looks where its normals point."""
    fn = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
    ok = np.linalg.norm(fn, axis=1) > 1e-12
    t, fn, slots = t[ok], fn[ok], np.broadcast_to(slots, len(ok))[ok]
    back = ((fn * n[t].sum(1)).sum(1) < 0) & wind
    t = np.where(back[:, None], t[:, ::-1], t)
    used, inv = np.unique(t, return_inverse=True)
    p, n, t = p[used], n[used], inv.reshape(-1, 3)
    me = bpy.data.meshes.new(name)
    me.from_pydata(p.tolist(), [], t.tolist())
    keep, slots = np.unique(slots, return_inverse=True)
    for i in keep:
        me.materials.append(mats[i])
    me.polygons.foreach_set('material_index', slots.astype(np.int32))
    me.shade_smooth()
    me.normals_split_custom_set_from_vertices((n / np.maximum(np.linalg.norm(n, axis=1), 1e-9)[:, None]).tolist())
    me.update()
    obj = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(obj)
    return obj


def cut(obj, surface, names, hidden=None):
    """Cut an object along the seams of the named parts: {part or None: object}. hidden(points) = parts may do without them."""
    p, n, t, slot = read(obj)
    at = np.array([surface.nearest(q)[0][:] for q in p])       # the point of the smooth skin above it
    out = {}
    mats = list(obj.data.materials)
    for name in names:
        f = CUTS[name]
        v = f(at)
        v = np.where(np.abs(v) < 2e-4, 0, v)
        m, more, w = Mesh(p, t), [np.concatenate([n, at], 1)], [v]

        def mark(e):
            return v[e[:, 0]] * v[e[:, 1]] < 0

        def point(e):
            a, b = v[e[:, 0]], v[e[:, 1]]
            k = (a / (a - b))[:, None]
            more.append(more[0][e[:, 0]] * (1 - k) + more[0][e[:, 1]] * k)
            w.append(np.zeros(len(e)))
            return m.p[e[:, 0]] * (1 - k) + m.p[e[:, 1]] * k
        src = m._cut_edges(mark, point)
        if src is not None:
            slot = slot[src]
        q, w = np.concatenate(more), np.concatenate(w)[m.t]
        d = w[np.arange(len(w)), np.abs(w).argmax(1)]
        flat = d == 0
        if flat.any():
            d[flat] = f(q[:, 3:][m.t[flat]].mean(1))
        p, n, at, t = m.p, q[:, :3], q[:, 3:], m.t
        own = d < 0
        if hidden is not None:
            own &= ~hidden(p)[t].all(1)
        if own.any():
            out[name] = write(obj.name + name, p, t[own], n, slot[own], mats, False)
        t, slot = t[d >= 0], slot[d >= 0]
    out[None] = write(obj.name + 'Rest', p, t, n, slot, mats, False)
    bpy.data.objects.remove(obj)
    return out


PLATES = ('PlateFront', 'PlateRear', 'PlateBold', 'PlateLight')


def split(shell, liner, panes, solid, glass, badges, cabin, surface, tidy):
    """Deals everything out. Returns {mesh name: [objects]}."""
    for obj in (shell, liner, panes[0]):
        tidy(obj)
    out = {k: [] for k in ('Body', 'Glass', 'Interior', 'Badges')}

    def give(name, obj):
        out.setdefault(name, []).append(obj)

    def middle(obj):
        bpy.context.view_layer.update()
        c = np.array([(obj.matrix_world @ Vector(b))[:] for b in obj.bound_box])
        return (c.min(0) + c.max(0)) / 2
    for name, obj in cut(shell, surface, list(CUTS)).items():
        give(name or 'Body', obj)
    for name, obj in cut(liner, surface, ['DoorFL', 'DoorFR', 'Boot'], lambda p: p[:, 2] < 0.90).items():
        give(name or 'Interior', obj)
    for name, obj in cut(panes[0], surface, ['DoorFL', 'DoorFR']).items():
        if len(obj.data.polygons):
            give(name + 'Glass' if name else 'Glass', obj)
        else:
            bpy.data.objects.remove(obj)
    for obj in panes[1:-1]:
        give('Glass', obj)
    give('BootGlass', panes[-1])
    on_door = ('Mirror', 'MirrorGlass', 'MirrorFoot', 'Handle', 'HandleFront', 'HandleRear', 'HandleLock', 'Divider', 'DoorCard',
               'CardRib', 'ArmRest', 'WinderHub', 'Winder', 'WinderKnob', 'Opener', 'CardCap', 'LockKnob')
    on_boot = ('HeaterWire', 'HeaterBar', 'RearWiperArm', 'RearWiperBlade', 'Lock')
    for group, objects in (('Body', solid), ('Glass', glass), ('Interior', cabin), ('Badges', badges)):
        for obj in objects:
            kind = obj.name.split('.')[0]
            x, y, z = middle(obj)
            name = None
            if kind in on_door or (kind in ('WaistLine', 'Seal') and -0.2 < x < 0.2 and abs(y) > 0.4):
                name = 'DoorFL' if y > 0 else 'DoorFR'
            elif kind in on_boot or (kind == 'Seal' and x < -1.3) or (kind == 'WasherJet' and x < 0) or (group == 'Badges' and x < 0 and z > 0.74):
                name = 'Boot'
            elif kind == 'VentBar' or kind == 'WasherJet':
                name = 'Bonnet'
            elif kind.startswith('BumperFront') or (x > 0 and kind in ('BumperBolt', 'PlateFront', 'PlateStrap')) \
                    or kind.startswith('Indicator') or (kind.startswith('Fog') and x > 0) or (group == 'Badges' and x > 0 and z < 0.45):
                name = 'BumperF'
            elif kind.startswith('BumperRear') or kind == 'BumperBolt':
                name = 'BumperR'
            to = 'Plates' if kind in PLATES else group
            give(name + (to if to in ('Glass', 'Badges', 'Plates') else '') if name else to, obj)
    return out


# ---- sheets that follow the skin
class Sheet:
    """A flat grid in a view (u, v), laid onto the skin; f are the seams measured in that view."""

    def __init__(self, materials, lift, field, lo, hi, cell=0.045):
        self.materials, self.lift, self.field = materials, lift, field
        nu, nv = (max(2, int(round((b - a) / cell))) for a, b in zip(lo, hi))
        u, v = np.meshgrid(np.linspace(lo[0], hi[0], nu + 1), np.linspace(lo[1], hi[1], nv + 1), indexing='ij')
        i = (np.arange(nu)[:, None] * (nv + 1) + np.arange(nv)[None]).ravel()
        t = np.concatenate([np.stack([i, i + nv + 1, i + nv + 2], 1), np.stack([i, i + nv + 2, i + 1], 1)])
        m = Mesh(np.stack([u.ravel(), v.ravel(), 0 * u.ravel()], 1), t)
        m.refine(lambda a, b, l: (l > 0.03) & (np.abs(field((a + b) / 2)) < l * 0.6), None, 1)
        self.base = m.take(m.split(field, 1e-4))

    def place(self, q, depth):
        """Points at a depth below the skin and the outward normals."""
        e = 0.006
        p = self.lift(q)
        du = self.lift(q + [e, 0, 0]) - self.lift(q - [e, 0, 0])
        dv = self.lift(q + [0, e, 0]) - self.lift(q - [0, e, 0])
        n = np.cross(du, dv)
        n /= np.maximum(np.linalg.norm(n, axis=1), 1e-12)[:, None]
        n *= np.sign((n * self.lift.out).sum(1))[:, None]
        d = depth(q) if callable(depth) else np.full(len(q), float(depth))
        return p - n * d[:, None], n

    def part(self, f):
        m = Mesh(self.base.p.copy(), self.base.t.copy())
        return m.take(m.split(f, 1e-4))

    def skin(self, m, depth, material, way=1):
        p, _ = self.place(m.p, depth)
        n = np.zeros_like(p)
        fn = np.cross(p[m.t[:, 1]] - p[m.t[:, 0]], p[m.t[:, 2]] - p[m.t[:, 0]])
        for i in range(3):
            np.add.at(n, m.t[:, i], fn)
        n *= np.sign((n * self.lift.out).sum(1))[:, None] * way
        return write('Sheet', p, m.t, n, 0, [self.materials[material]])

    def wall(self, m, f, d0, d1, material, turn=1, skip=None):
        """Along the zero line of f, from depth d0 to d1. turn = 1: it looks out of the region."""
        e = m.border()
        a, b = m.p[e[:, 0]], m.p[e[:, 1]]
        ok = (np.abs(f(a)) < 6e-3) & (np.abs(f(b)) < 6e-3) & (np.linalg.norm(a - b, axis=1) > 5e-4)
        if skip is not None:
            ok &= ~skip((a + b) / 2)
        a, b = a[ok], b[ok]
        (p0, n0), (p1, n1), (p2, _), (p3, _) = self.place(a, d0), self.place(b, d0), self.place(b, d1), self.place(a, d1)
        k = len(a)
        i = np.arange(k)
        o = np.cross(p1 - p0, n0 + n1)
        o /= np.maximum(np.linalg.norm(o, axis=1), 1e-12)[:, None]
        mid = (a + b) / 2
        g = np.stack([f(mid + s) - f(mid - s) for s in np.eye(3)[:2] * 0.002], 1)
        g /= np.maximum(np.linalg.norm(g, axis=1), 1e-9)[:, None]
        away = self.lift(mid + np.concatenate([g, 0 * g[:, :1]], 1) * 0.004) - self.lift(mid)
        o *= np.sign((o * away).sum(1))[:, None] * turn
        t = np.concatenate([np.stack([i, i + k, i + 2 * k], 1), np.stack([i, i + 2 * k, i + 3 * k], 1)])
        return write('Wall', np.concatenate([p0, p1, p2, p3]), t, np.tile(o, (4, 1)), 0, [self.materials[material]])


class Lift:
    """Rays onto the smooth skin; start(q) gives their origins, way their direction."""

    def __init__(self, surface, start, way):
        self.tree, self.start, self.way, self.out = surface.tree, start, Vector(way), -np.array(way, float)

    def __call__(self, q):
        out = []
        for s in self.start(q):
            hit = self.tree.ray_cast(Vector(s), self.way)[0]
            out.append((hit or self.tree.find_nearest(Vector(s) + self.way * 2.2)[0])[:])
        return np.array(out).reshape(-1, 3)


def build(materials, surface):
    """What the open parts show: {mesh name: [objects]}."""
    out = {k: [] for k in ('Body', 'Interior', 'DoorFL', 'DoorFR', 'Bonnet', 'Boot')}
    door = polygon_field(rounded(panels.DOOR), lambda q: q[:, :2])
    window = polygon_field(rounded(panels.DOOR_WINDOW), lambda q: q[:, :2])
    for sign, name in ((1, 'DoorFL'), (-1, 'DoorFR')):
        lift = Lift(surface, lambda q: np.stack([q[:, 0], 0 * q[:, 0] + 3 * sign, q[:, 1]], 1), (0, -sign, 0))
        s = Sheet(materials, lift, door, (-0.56, 0.32), (0.69, 1.35))
        inner = lambda q: np.interp(q[:, 1], [0.880, 0.935], [0.050, 0.019])
        behind = lambda q: inner(q) + 0.007
        width = lambda q: np.interp(q[:, 1], [0.39, 0.44, 0.88, 0.94], [0.110, 0.046, 0.046, 0.019])
        low = s.part(lambda q: q[:, 1] - 0.93)
        out[name] += [s.wall(s.base, door, 0.0095, inner, 'Paint'), s.skin(low, inner, 'Trim', -1)]
        hem = lambda q: -door(q) - width(q)
        ring = s.part(hem)
        out['Body'] += [s.skin(s.part(lambda q: hem(q) + 0.003), behind, 'Paint'), s.wall(ring, door, 0.0095, behind, 'Paint', -1),
                        s.skin(ring, lambda q: behind(q) + 0.00005, 'Rubber'),       # the lip of the seal, 3 mm beyond the paint
                        s.wall(ring, hem, lambda q: inner(q) + 0.0005, lambda q: behind(q) + 0.005, 'Rubber')]     # the seal touches the door
        out['Interior'].append(s.skin(ring, lambda q: behind(q) + 0.005, 'Interior', -1))
        out['Body'].append(s.skin(ring, lambda q: behind(q) + 0.0001, 'Interior', -1))       # no white back of the frame beside the lining
        # sill plate, latch and striker, check strap
        out['Body'].append(box('SillPlate', (0.10, sign * 0.722, 0.345), (1.08, 0.060, 0.012), materials['Rubber'], 0.004))
        y = surface.side(-0.45, 0.70, sign).y - sign * 0.030
        out['Body'].append(box('Striker', (-0.452, y, 0.720), (0.020, 0.020, 0.060), materials['Chrome'], 0.004))
        out[name].append(box('Latch', (-0.476, y, 0.720), (0.014, 0.034, 0.090), materials['Chrome'], 0.004))
        for z in (0.50, 0.80):
            out['Body'].append(box('Hinge', (0.655, surface.side(0.655, z, sign).y - sign * 0.032, z), (0.050, 0.030, 0.060), materials['Paint'], 0.005))
    # tailgate
    x0, z0, dx, dz = SLOPE
    lift = Lift(surface, lambda q: np.stack([x0 + dx * q[:, 1] - dz * 2, q[:, 0], z0 + dz * q[:, 1] + dx * 2], 1), (dz, 0, -dx))
    flat = lambda q: np.stack([np.abs(q[:, 0]), q[:, 1]], 1)
    outline = polygon_field(panels.mirror_outline(panels.HATCH), flat)
    # the shut line runs at 0.735 m above the hollow of the plate, as in _hatch: where the skin has that height
    ys, vs = np.linspace(0, 0.74, 38), np.linspace(-0.40, -0.10, 61)
    low = [np.interp(0.737, lift(np.stack([0 * vs + y, vs], 1))[:, 2], vs) for y in ys]
    hatch = lambda q: np.maximum(outline(q), np.interp(np.abs(q[:, 0]), ys, low) - q[:, 1])
    glass = polygon_field(panels.mirror_outline(panels.HATCH_GLASS), flat)
    s = Sheet(materials, lift, hatch, (-0.74, -0.36), (0.74, 0.52))
    deep = lambda q: np.full(len(q), 0.050)       # the black surround lies up to 37 mm in
    panel = s.part(lambda q: 0.004 - glass(q))
    out['Boot'] += [s.wall(s.base, hatch, 0.0095, deep, 'Paint'), s.skin(panel, deep, 'Interior', -1),
                    s.wall(panel, lambda q: 0.004 - glass(q), 0.040, deep, 'Interior')]
    out['Boot'].append(box('HatchTrim', (-1.690, 0, 0.840), (0.012, 0.92, 0.090), materials['Interior'], 0.005, (0, -0.24, 0)))
    width = lambda q: np.interp(q[:, 1], [-0.12, -0.05], [0.040, 0.019])
    ring = s.part(lambda q: -hatch(q) - width(q))
    behind = lambda q: deep(q) + 0.006
    out['Body'] += [s.skin(ring, behind, 'Paint'), s.wall(ring, hatch, 0.0095, behind, 'Paint', -1),
                    s.wall(ring, lambda q: -hatch(q) - width(q), behind, lambda q: behind(q) + 0.005, 'Rubber')]
    out['Interior'].append(s.skin(ring, lambda q: behind(q) + 0.005, 'Interior', -1))
    # bonnet
    lift = Lift(surface, lambda q: np.stack([q[:, 0], q[:, 1], 0 * q[:, 0] + 3], 1), (0, 0, -1))
    shut = polygon_field(SHUT, lambda q: np.stack([q[:, 0], np.abs(q[:, 1])], 1))
    lid = lambda q: np.maximum(shut(q), q[:, 0] - 1.775)
    s = Sheet(materials, lift, lid, (0.84, -0.72), (1.80, 0.72), 0.06)
    out['Bonnet'] += [s.wall(s.base, lid, 0.0095, 0.020, 'Paint', 1, lambda q: q[:, 0] > 1.77), s.skin(s.base, 0.020, 'Paint', -1)]
    frame = lambda q: lid(q) + 0.075
    out['Bonnet'] += [s.skin(s.part(frame), 0.028, 'Trim', -1), s.wall(s.part(frame), frame, 0.020, 0.028, 'Trim')]
    rim = lambda q: -lid(q) - 0.034
    ring = s.part(rim)
    out['Body'] += [s.skin(ring, 0.026, 'Paint'), s.wall(ring, lid, 0.0095, 0.026, 'Paint', -1, lambda q: q[:, 0] > 1.77)]
    out['Body'] += bay_walls(s, ring, rim, materials) + bay(materials) + boot(materials)
    return out


def bay_walls(s, ring, rim, materials):
    """Straight down from the edge the bonnet lies on, to the floor or onto the wheel housings."""
    e = ring.border()
    a, b = ring.p[e[:, 0]], ring.p[e[:, 1]]
    ok = (np.abs(rim(a)) < 8e-3) & (np.abs(rim(b)) < 8e-3) & (a[:, 0] + b[:, 0] < 3.44)      # the grille closes the front
    a, b = s.place(a[ok], 0.026)[0], s.place(b[ok], 0.026)[0]

    def low(q):
        r = 0.3505
        h = 0.2876 + np.sqrt(np.maximum(r * r - (q[:, 0] - 1.136) ** 2, 0))
        z = np.where((np.abs(q[:, 0] - 1.136) < r + 0.08) & (np.abs(q[:, 1]) > 0.5), np.maximum(h + 0.004, 0.480), np.where(q[:, 0] > 1.49, 0.360, 0.240))
        return np.stack([q[:, 0], q[:, 1], z], 1)
    k = len(a)
    i = np.arange(k)
    o = np.cross(b - a, [0, 0, 1.0])
    o /= np.maximum(np.linalg.norm(o, axis=1), 1e-9)[:, None]
    mid = (a + b) / 2 - [1.32, 0, 0]
    o *= -np.sign((o * mid).sum(1))[:, None]
    t = np.concatenate([np.stack([i, i + k, i + 2 * k], 1), np.stack([i, i + 2 * k, i + 3 * k], 1)])
    return [write('BayWall', np.concatenate([a, b, low(b), low(a)]), t, np.tile(o, (4, 1)), 0, [materials['Paint']])]


def bay(m):
    """The 1.6 litre four, standing across, leaning back, with its K-Jetronic; everything stays below 0.76 m in front."""
    black, trim, dark, alu, rubber, red = (m[k] for k in ('Plastic', 'Trim', 'Interior', 'Rim', 'Rubber', 'Red'))
    lean = (0, -0.26, 0)
    out = [box('Block', (1.330, -0.080, 0.440), (0.300, 0.520, 0.300), dark, 0.015, lean),
           box('Head', (1.290, -0.080, 0.625), (0.230, 0.500, 0.100), alu, 0.010, lean),
           box('CamCover', (1.268, -0.080, 0.698), (0.150, 0.480, 0.060), alu, 0.016, lean),
           box('TimingCover', (1.300, -0.365, 0.560), (0.250, 0.050, 0.290), black, 0.018, lean),
           box('Gearbox', (1.300, 0.300, 0.400), (0.280, 0.260, 0.240), alu, 0.040),
           box('Radiator', (1.690, 0.060, 0.510), (0.040, 0.640, 0.380), trim, 0.006),
           box('RadiatorTankL', (1.690, 0.400, 0.510), (0.055, 0.050, 0.390), black, 0.012),
           box('RadiatorTankR', (1.690, -0.280, 0.510), (0.055, 0.050, 0.390), black, 0.012),
           box('SlamPanel', (1.735, 0, 0.752), (0.075, 1.32, 0.016), m['Paint'], 0.004),
           box('LockPlate', (1.725, 0, 0.764), (0.040, 0.090, 0.008), m['Chrome'], 0.002),
           box('AirBox', (1.520, 0.500, 0.590), (0.200, 0.220, 0.200), black, 0.018),
           box('MeteringUnit', (1.505, 0.480, 0.712), (0.150, 0.170, 0.050), alu, 0.012),
           box('Battery', (0.985, 0.500, 0.700), (0.170, 0.240, 0.160), black, 0.008),
           box('BatteryLid', (0.985, 0.500, 0.785), (0.164, 0.234, 0.014), trim, 0.004),
           box('WashTank', (1.560, -0.530, 0.600), (0.150, 0.160, 0.190), m['Plate'], 0.022),
           box('CoolantTank', (0.990, -0.500, 0.715), (0.150, 0.170, 0.120), m['Plate'], 0.030),
           box('FireWall', (0.868, 0, 0.560), (0.016, 0.940, 0.640), m['Paint'], 0.004),
           box('FireWallTop', (0.868, 0, 0.752), (0.014, 1.36, 0.255), m['Paint'], 0.004),
           box('Coil', (0.905, 0.150, 0.720), (0.060, 0.060, 0.120), alu, 0.020)]
    out.append(revolve('OilCap', [(0.0, 0.016), (0.024, 0.016), (0.027, 0.0), (0.0, 0.0)], black, 28, (0, 0, 0), 'y'))
    out[-1].data.transform(Matrix.Translation((1.262, -0.190, 0.728))
                           @ Matrix.Rotation(math.pi / 2, 4, 'X'))
    out.append(revolve('Booster', [(0.0, 0.10), (0.05, 0.10), (0.105, 0.075), (0.115, 0.04), (0.115, 0.02), (0.10, 0.0), (0.0, 0.0)], trim, 40,
                       (0.880, 0.300, 0.690), 'x'))
    out.append(box('MasterCylinder', (1.030, 0.300, 0.690), (0.120, 0.044, 0.044), alu, 0.012))
    out.append(box('BrakeFluid', (1.030, 0.300, 0.742), (0.100, 0.056, 0.050), m['Plate'], 0.012))
    pipe = round_profile(0.040, 0.040, 0.0195, 4)
    for i in range(4):
        y = 0.090 - 0.115 * i
        out.append(sweep('IntakePipe', spline([(1.245, y, 0.640), (1.170, y, 0.690), (1.090, y, 0.700), (1.020, y + 0.01, 0.660)], 5), pipe, alu))
        out.append(box('Injector', (1.200, y, 0.728), (0.020, 0.020, 0.036), m['LensAmber'], 0.005))
        out.append(sweep('FuelLine', spline([(1.200, y, 0.740), (1.215, y + 0.06, 0.758), (1.330, 0.22, 0.756), (1.450, 0.440, 0.742)], 5),
                         round_profile(0.007, 0.007, 0.0034, 2), alu))
        out.append(sweep('PlugLead', spline([(1.375, y, 0.610), (1.400, y, 0.660), (1.370, y + 0.05, 0.700), (1.330, 0.215, 0.690)], 5),
                         round_profile(0.008, 0.008, 0.0039, 2), rubber))
    out.append(box('Plenum', (1.000, -0.080, 0.640), (0.090, 0.460, 0.090), alu, 0.030))
    out.append(revolve('Distributor', [(0.0, 0.060), (0.020, 0.060), (0.036, 0.040), (0.038, 0.0), (0.0, 0.0)], black, 28, (1.290, 0.170, 0.690), 'y'))
    out.append(sweep('AirHose', spline([(1.490, 0.440, 0.735), (1.440, 0.330, 0.750), (1.200, 0.240, 0.748), (1.040, 0.150, 0.700)], 6),
                     round_profile(0.058, 0.058, 0.028, 4), rubber))
    hose = round_profile(0.034, 0.034, 0.0165, 4)
    out.append(sweep('HoseTop', spline([(1.675, -0.250, 0.670), (1.600, -0.260, 0.690), (1.480, -0.230, 0.670), (1.380, -0.170, 0.640)], 6), hose, rubber))
    out.append(sweep('HoseTank', spline([(1.050, -0.480, 0.680), (1.150, -0.440, 0.700), (1.330, -0.400, 0.700), (1.480, -0.300, 0.660)], 6),
                     round_profile(0.022, 0.022, 0.0105, 3), rubber))
    out.append(sweep('Loom', spline([(0.900, 0.420, 0.790), (0.900, 0.200, 0.800), (0.900, -0.200, 0.800), (0.910, -0.440, 0.780)], 6),
                     round_profile(0.018, 0.018, 0.0088, 3), rubber))
    for sign in (1, -1):
        out.append(revolve('StrutTower', [(0.0, 0.066), (0.030, 0.066), (0.034, 0.050), (0.070, 0.048), (0.088, 0.036), (0.096, 0.0), (0.098, -0.035)],
                           m['Paint'], 40, (0, 0, 0), 'y'))
        out[-1].data.transform(Matrix.Translation((1.105, sign * 0.560, 0.690))
                               @ Matrix.Rotation(math.pi / 2, 4, 'X'))
    # fan in its frame behind the cooler
    out.append(revolve('FanRing', [(0.150, -0.012), (0.158, -0.012), (0.158, 0.012), (0.150, 0.012), (0.150, -0.012)], black, 48, (1.650, 0.080, 0.510), 'x'))
    out.append(revolve('FanHub', [(0.0, -0.030), (0.040, -0.026), (0.044, 0.015), (0.0, 0.015)], black, 28, (1.650, 0.080, 0.510), 'x'))
    for i in range(5):
        a = 2 * math.pi * i / 5
        out.append(box('FanBlade', (1.650, 0.080 - 0.095 * math.sin(a), 0.510 + 0.095 * math.cos(a)), (0.005, 0.052, 0.112), black, 0.002, (a, 0.35, 0)))
    return out


def boot(m):
    """Lined boot below the shelf."""
    dark = m['Interior']
    out = [box('BootFloor', (-1.540, 0, 0.400), (0.420, 1.120, 0.020), dark, 0.004),
           box('BootBack', (-1.730, 0, 0.560), (0.014, 1.120, 0.330), dark, 0.004),
           box('BootSill', (-1.745, 0, 0.728), (0.046, 1.200, 0.014), m['Rubber'], 0.004)]
    for sign in (1, -1):
        out.append(box('BootSide', (-1.540, sign * 0.565, 0.620), (0.440, 0.014, 0.460), dark, 0.004))
        out.append(sweep('GasSpring', [(-1.560, sign * 0.545, 0.800), (-1.420, sign * 0.545, 1.130)], round_profile(0.018, 0.018, 0.0088, 3), m['Trim']))
    out.append(box('FuelCover', (-1.462, -0.712, 0.818), (0.140, 0.010, 0.140), dark, 0.004))
    return out


# ---- hinges: point (Blender metres), axis, angle (right hand), mass, note
def table():
    t = {}
    for s, k in ((1, 'L'), (-1, 'R')):
        t['DoorF' + k] = ((0.650, s * 0.775, 0.650), (0, 0, 1), -68 * s, 27, 'hinged at its front edge')
    t['Bonnet'] = ((0.880, 0, 0.900), (0, 1, 0), -55, 13, 'hinged at the windscreen, nose goes up')
    t['Boot'] = ((-1.335, 0, 1.345), (0, 1, 0), 78, 18, 'tailgate with window, hinged at the roof')
    t['BumperF'] = (None, (0, 1, 0), 0, 9, 'with indicators, fog lamps and number plate; comes off, origin in its middle')
    t['BumperR'] = (None, (0, 1, 0), 0, 7, 'comes off, origin in its middle')
    return t


def hang(objects):
    """Origins on the hinges, also for panes and badges. objects: {mesh name: object}."""
    for name, (o, *_) in table().items():
        if o is None:
            c = np.array([v.co[:] for v in objects[name].data.vertices])
            o = (c.min(0) + c.max(0)) / 2
        for k in (name, name + 'Glass', name + 'Badges', name + 'Plates'):
            if k in objects:
                obj = objects[k]
                normals = [c.vector[:] for c in obj.data.corner_normals]
                obj.data.transform(Matrix.Translation(-Vector(o)))
                obj.data.normals_split_custom_set(normals)           # they are stored relative to the faces, which thin faces lose
                obj.location = o


def note(path, objects, model, prefix):
    data = {'model': model,
            'units': 'origin in metres, Blender axes (X forward, Y left, Z up); axis + open are for vehicles.json "parts" '
                     '(X forward, Y right, Z up, signs as in import_vehicles.py); blenderAxis + blenderOpen: right-hand rotation in Blender',
            'parts': {}}
    for name, (_, axis, angle, mass, text) in table().items():
        way = 1 if angle >= 0 else -1
        data['parts'][name] = dict(origin=[round(v, 4) for v in objects[name].location],
                                   axis=[way * a + 0.0 for a in (-axis[0], axis[1], -axis[2])], open=abs(angle), mass=mass,
                                   blenderAxis=list(axis), blenderOpen=angle,
                                   meshes=[prefix + k for k in (name, name + 'Glass', name + 'Badges', name + 'Plates') if k in objects], note=text)
    with open(path, 'w', newline='\n') as f:
        json.dump(data, f, indent=1)
        f.write('\n')
