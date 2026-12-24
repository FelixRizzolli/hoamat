"""Four wheels: tyre carcass and red rim. Pivot at the wheel centre, outer face outwards.
The tread lugs come with the details."""
import math
from mathutils import Vector
import geo
from measures import (FRONT_TYRE, REAR_TYRE, AXLE_F_X, AXLE_R_X, AXLE_F_Z, AXLE_R_Z, TRACK_F, TRACK_R)


def tyre(group, c, s, t):
    """Profile in (offset outwards, radius)."""
    w, R, ri = t['width'] / 2, t['radius'] - 0.008, t['rim'] / 2
    h = R - ri
    prof = [(w * 0.74, ri - 0.004), (w * 0.86, ri + 0.014), (w * 0.93, ri + h * 0.16),
            (w * 1.00, ri + h * 0.42), (w * 0.99, ri + h * 0.66), (w * 0.95, ri + h * 0.84),
            (w * 0.87, R - 0.016), (w * 0.72, R - 0.003), (w * 0.35, R), (0.0, R + 0.001)]
    prof = prof + [(-a, r) for a, r in prof[-2::-1]]
    geo.lathe('tyre', [(s * a, r) for a, r in prof], c, (0, 1, 0), 'Rubber', steps=96, group=group)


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
    tyre(group, c, s, t)
    barrel(group, c, s, t, ri - 0.050)
    # deep pressed dish
    prof = [(-0.010, ri - 0.050), (-0.030, 0.175), (0.000, 0.150), (0.040, 0.128), (0.048, 0.075), (0.048, 0.0)]
    geo.lathe('dish', [(s * a, r) for a, r in prof], c, (0, 1, 0), 'Rim', steps=72, group=group,
              solidify=0.0)
    geo.lathe('hub', [(s * a, r) for a, r in ((0.045, 0.082), (0.095, 0.078), (0.108, 0.060), (0.110, 0.0))], c,
              (0, 1, 0), 'Frame', steps=40, group=group)
    bolts(group, c, s, 0.047, 0.108, 6, 0.014, math.pi / 6)


def rear_wheel(group, c, s):
    t = REAR_TYRE
    ri = t['rim'] / 2
    tyre(group, c, s, t)
    barrel(group, c, s, t, ri - 0.055)
    angles = [math.pi / 2 + i * math.pi / 3 for i in range(6)]
    # welded clamps on the barrel, the disc with its six arms, the raised hub face
    ring_plate(group, 'clamp_ring', c, s, ri - 0.072, ri - 0.050, 0.035, 0.012, 'Rim')
    hex_disc(group, c, s, 0.075, ri - 0.048, 0.052, 0.016, angles)
    geo.lathe('press', [(s * a, r) for a, r in ((0.052, 0.190), (0.072, 0.165), (0.072, 0.075))], c,
              (0, 1, 0), 'Rim', steps=72, group=group)
    geo.lathe('hub', [(s * a, r) for a, r in ((0.060, 0.078), (0.105, 0.072), (0.115, 0.050), (0.116, 0.0))], c,
              (0, 1, 0), 'Frame', steps=40, group=group)
    bolts(group, c, s, 0.072, 0.118, 8, 0.015)
    for ang in angles:
        p = (c[0] + (ri - 0.080) * math.cos(ang), c[1], c[2] + (ri - 0.080) * math.sin(ang))
        bolts(group, p, s, 0.052, 0.0, 1, 0.017)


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
