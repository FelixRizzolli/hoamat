"""Four wheels: tyre with tread lugs and red rim. Pivot at the wheel centre, outer face outwards."""
import math
import bpy
from mathutils import Vector
import geo
import materials
from measures import (FRONT_TYRE, REAR_TYRE, AXLE_F_X, AXLE_R_X, AXLE_F_Z, AXLE_R_Z, TRACK_F, TRACK_R)


def tyre(group, c, s, t, lugs, height, label):
    """Carcass, tread lugs, sidewall rings and the size lettering. The lug tips reach the nominal radius."""
    w, R, ri = t['width'] / 2, t['radius'], t['rim'] / 2
    base = R - height
    h = base - ri
    side = [(w * 0.74, ri - 0.004), (w * 0.86, ri + 0.012), (w * 0.900, ri + 0.024), (w * 0.905, ri + 0.034),
            (w * 0.880, ri + 0.038), (w * 0.93, ri + h * 0.36), (w * 0.950, ri + h * 0.44),
            (w * 0.962, ri + h * 0.45), (w * 0.968, ri + h * 0.50), (w * 0.960, ri + h * 0.51),
            (w * 0.960, ri + h * 0.66), (w * 0.94, ri + h * 0.82), (w * 0.88, ri + h * 0.94),
            (w * 0.76, base - 0.002), (w * 0.40, base + 0.001), (0.0, base + 0.002)]
    prof = side + [(-a, r) for a, r in side[-2::-1]]
    geo.lathe('tyre', [(s * a, r) for a, r in prof], c, (0, 1, 0), 'Rubber', steps=120, group=group)

    # one lug: stations from the middle of the tread over the shoulder onto the sidewall,
    # (offset, radius) of its foot and of its crest, and the half width there
    st = [(-0.06, base - 0.004, -0.06, R - 0.001, 0.86), (0.10, base - 0.004, 0.10, R, 0.94),
          (0.28, base - 0.004, 0.28, R, 0.96), (0.46, base - 0.004, 0.46, R - 0.001, 1.0),
          (0.62, base - 0.005, 0.63, R - 0.003, 1.05), (0.76, base - 0.008, 0.79, R - 0.006, 1.12),
          (0.84, base - 0.014, 0.90, R - 0.011, 1.18), (0.885, base - 0.024, 0.965, R - 0.020, 1.22),
          (0.905, base - 0.045, 0.995, R - 0.036, 1.20), (0.915, base - 0.070, 1.0, R - 0.062, 1.10),
          (0.925, base - 0.092, 0.985, base - 0.062, 0.95), (0.935, base - 0.106, 0.950, base - 0.092, 0.80)]
    sweep_back = w * 1.02 / R           # about 45 degrees across the tread
    half = 0.0165 if w > 0.15 else 0.0145
    pitch = 2 * math.pi / lugs

    def turn(u):                        # the lug bends: steep in the middle, flatter at the shoulder
        u = max(u, -0.1)
        return sweep_back * (1.22 * u - 0.30 * u * u) if u < 1 else sweep_back * 0.92
    for flank in (1, -1):
        for k in range(lugs):
            start = pitch * (k + (0.25 if flank > 0 else 0.75))
            outlines = []
            for i, (ab, rb, at, rt, f) in enumerate(st):
                lean = math.atan2(1.0, 1.05) if i < 7 else 0.35
                wide = half * f / max(math.cos(lean) ** 0.35, 0.6)
                pts = []
                # foot, flank, small chamfer, crest; the sides are drafted
                for a, r, d in ((ab, rb, -wide * 1.55), (at, rt - 0.005, -wide * 1.06), (at, rt, -wide * 0.86),
                                (at, rt, wide * 0.86), (at, rt - 0.005, wide * 1.06), (ab, rb, wide * 1.55)):
                    ang = start + turn(a) + d / R
                    # the front face moves down when driving forwards and the middle of the V leads
                    pts.append(Vector((c[0] + r * math.cos(ang), c[1] + flank * a * w, c[2] + r * math.sin(ang))))
                outlines.append(pts)
            geo.loft('lug', outlines, 'Rubber', mats=lambda i, k: 'RubberWorn' if k in (1, 2, 3) and i < 8 else 'Rubber',
                     group=group, smooth=True)
    # low bar between two lugs at the shoulder, and the size on both sidewalls
    for flank in (1, -1):
        for start in (0.6, 0.6 + math.pi):
            lettering(group, c, flank, label, ri + h * 0.585, h * 0.105, w * 0.960, start)
            lettering(group, c, flank, 'RADIAL  TUBELESS', ri + h * 0.27, h * 0.075, w * 0.912, start + 1.5)


def lettering(group, c, flank, body, radius, size, offset, start):
    """Raised letters that follow the sidewall."""
    cu = bpy.data.curves.new('mark', 'FONT')
    cu.body, cu.size, cu.align_x, cu.align_y = body, size * 1.35, 'CENTER', 'CENTER'
    cu.extrude, cu.resolution_u = 0.0022, 2
    o = bpy.data.objects.new('mark', cu)
    bpy.context.collection.objects.link(o)
    bpy.context.view_layer.update()
    me = bpy.data.meshes.new_from_object(o.evaluated_get(bpy.context.evaluated_depsgraph_get()))
    bpy.data.objects.remove(o)
    for v in me.vertices:
        ang = start + flank * v.co.x * 1.25 / radius
        r = radius + v.co.y
        v.co = (c[0] + r * math.cos(ang), c[1] + flank * (offset + v.co.z), c[2] + r * math.sin(ang))
    me.materials.clear()
    me.materials.append(materials.get('Rubber'))
    ob = bpy.data.objects.new('mark', me)
    bpy.context.collection.objects.link(ob)
    geo.PARTS.setdefault(group, []).append(ob)


def ring_plate(group, name, c, s, r_in, r_out, a, thick, mat, angles=(), lug=0.0, half=0.0):
    """Flat ring at offset a; with lugs that reach out at the given angles."""
    n = 144

    def outer(t):
        r = r_out
        for ang in angles:
            d = abs((t - ang + math.pi) % (2 * math.pi) - math.pi)
            r = max(r, r_out + lug * max(0.0, min(1.0, (half - d) / (half * 0.45))))
        return r
    verts, faces = [], []
    for i in range(n):
        t = 2 * math.pi * i / n
        for r in (r_in, outer(t)):
            for off in (a, a - thick):
                verts.append(Vector((c[0] + r * math.cos(t), c[1] + s * off, c[2] + r * math.sin(t))))
    for i in range(n):
        j = (i + 1) % n
        p, q = 4 * i, 4 * j
        faces += [(p, p + 2, q + 2, q), (p + 1, q + 1, q + 3, p + 3),
                  (p + 2, p + 3, q + 3, q + 2), (p, q, q + 1, p + 1)]
    geo.obj(name, verts, faces, mat, group=group, bevel=0.004)


def hex_disc(group, c, s, r_in, r_corner, a, thick, angles):
    n = 180
    verts, faces = [], []
    for i in range(n):
        t = 2 * math.pi * i / n
        d = (t - angles[0]) % (math.pi / 3) - math.pi / 6       # angle from the middle of an edge
        flat = r_corner * math.cos(math.pi / 6) / math.cos(d)
        bow = 0.050 * r_corner * math.cos(3 * d) ** 2            # edges curve inwards
        r = min(flat - bow, r_corner - 0.016)
        near = math.pi / 6 - abs(d)
        if near < 0.085:                                         # the lug that carries the clamp bolt
            r = r_corner
        for rr in (r_in, r):
            for off in (a, a - thick):
                verts.append(Vector((c[0] + rr * math.cos(t), c[1] + s * off, c[2] + rr * math.sin(t))))
    for i in range(n):
        j = (i + 1) % n
        p, q = 4 * i, 4 * j
        faces += [(p, p + 2, q + 2, q), (p + 1, q + 1, q + 3, p + 3),
                  (p + 2, p + 3, q + 3, q + 2), (p, q, q + 1, p + 1)]
    geo.obj('disc', verts, faces, 'Rim', group=group, bevel=0.004)


def bolts(group, c, s, a, r, count, size, phase=0.0):
    for i in range(count):
        t = 2 * math.pi * i / count + phase
        p = (c[0] + r * math.cos(t), c[1] + s * a, c[2] + r * math.sin(t))
        geo.cyl('bolt', p, (p[0], p[1] + s * 0.018, p[2]), size, 'Chrome', steps=6, bevel=0.002, group=group)
        geo.cyl('washer', p, (p[0], p[1] + s * 0.005, p[2]), size * 1.6, 'Rim', steps=16, bevel=0.001,
                group=group)


def barrel(group, c, s, t, inner_r):
    """Rim barrel with both flanges; inner_r is the radius of its drop centre."""
    w, ri = t['width'] / 2, t['rim'] / 2
    outer = w * 0.78
    prof = [(outer - 0.006, ri - 0.002), (outer + 0.006, ri + 0.016), (outer + 0.018, ri + 0.014),
            (outer + 0.020, ri - 0.006), (outer + 0.006, ri - 0.022), (outer - 0.030, ri - 0.026),
            (outer - 0.050, inner_r), (-outer + 0.050, inner_r), (-outer + 0.030, ri - 0.026),
            (-outer - 0.006, ri - 0.022), (-outer - 0.018, ri + 0.012), (-outer + 0.006, ri - 0.002)]
    geo.lathe('barrel', [(s * a, r) for a, r in prof], c, (0, 1, 0), 'Rim', steps=96, group=group)


def front_wheel(group, c, s):
    t = FRONT_TYRE
    ri = t['rim'] / 2
    tyre(group, c, s, t, 18, 0.032, '280 / 70 R 20')
    barrel(group, c, s, t, ri - 0.050)
    # deep pressed dish
    prof = [(-0.010, ri - 0.050), (-0.030, 0.175), (0.000, 0.150), (0.040, 0.128), (0.048, 0.075), (0.048, 0.0)]
    prof = [(0.040, 0.0), (0.030, 0.125), (-0.038, 0.172), (-0.018, ri - 0.050)] + prof       # pressed steel, closed at the back
    geo.lathe('dish', [(s * a, r) for a, r in prof], c, (0, 1, 0), 'Rim', steps=72, group=group)
    geo.lathe('hub', [(s * a, r) for a, r in ((0.045, 0.0), (0.045, 0.082), (0.095, 0.078), (0.108, 0.060), (0.110, 0.0))], c,
              (0, 1, 0), 'Frame', steps=40, group=group)
    bolts(group, c, s, 0.046, 0.106, 6, 0.0145, math.pi / 6)


def rear_wheel(group, c, s):
    t = REAR_TYRE
    ri = t['rim'] / 2
    tyre(group, c, s, t, 20, 0.038, '340 / 85 R 28')
    barrel(group, c, s, t, ri - 0.055)
    angles = [math.pi / 2 + i * math.pi / 3 for i in range(6)]
    # welded clamps on the barrel, the disc with its six arms, the raised hub face
    ring_plate(group, 'clamp_ring', c, s, ri - 0.072, ri - 0.050, -0.007, 0.012, 'Rim')
    hex_disc(group, c, s, 0.075, ri - 0.048, 0.010, 0.016, angles)
    geo.lathe('press', [(s * a, r) for a, r in ((0.010, 0.190), (0.030, 0.165), (0.030, 0.075))], c,
              (0, 1, 0), 'Rim', steps=72, group=group)
    geo.lathe('hub', [(s * a, r) for a, r in ((0.018, 0.0), (0.018, 0.078), (0.068, 0.072), (0.078, 0.050), (0.079, 0.0))], c,
              (0, 1, 0), 'Frame', steps=40, group=group)
    bolts(group, c, s, 0.030, 0.118, 8, 0.015)
    for ang in angles:
        p = (c[0] + (ri - 0.080) * math.cos(ang), c[1], c[2] + (ri - 0.080) * math.sin(ang))
        bolts(group, p, s, 0.010, 0.0, 1, 0.017)


def build():
    """Returns {name: centre}."""
    centres = {}
    for end, x, z, track, make in (('F', AXLE_F_X, AXLE_F_Z, TRACK_F, front_wheel),
                                   ('R', AXLE_R_X, AXLE_R_Z, TRACK_R, rear_wheel)):
        for side, s in (('L', 1), ('R', -1)):
            name = 'Wheel' + end + side
            centres[name] = (x, s * track / 2, z)
            make(name, centres[name], s)
    return centres
