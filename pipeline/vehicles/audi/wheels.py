"""The 22 inch wheels with tyres; brakes go into the body because they do not turn."""
import json
import os

import numpy as np

import geo
from geo import plate
from measure import AXLE_Z, TRACK_FRONT, TRACK_REAR, WHEELBASE, DROP, TYRE_RADIUS, TYRE_WIDTH

D = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'lines.json')))
RIM = 298.0
HALF = TYRE_WIDTH / 2


def turn(p, k):
    a = k * 2 * np.pi / 5
    p = np.asarray(p, float)
    return np.stack([p[:, 0] * np.cos(a) - p[:, 1] * np.sin(a), p[:, 0] * np.sin(a) + p[:, 1] * np.cos(a)], 1)


def line(k):
    return np.array(D['wheel'][str(k)]) - [0, 367]


def face(q):
    """The dished outer face: hub further in than the rim. Points are (xa, z) from the axle."""
    r = np.hypot(*q.T)
    y = 96 + 30 * (r / RIM) ** 1.6
    n = np.stack([-q[:, 0] / np.maximum(r, 1) * .10 * (r / RIM), np.ones(len(q)), -q[:, 1] / np.maximum(r, 1) * .10 * (r / RIM)], 1)
    return np.stack([q[:, 0], y, q[:, 1]], 1), n / np.linalg.norm(n, axis=1)[:, None], np.tile([0, 1., 0], (len(q), 1))


def tyre():
    R, w = TYRE_RADIUS, HALF
    half = [(R - 74, 118), (R - 76, 126), (R - 70, 132), (R - 60, 137), (R - 48, 141), (R - 36, w), (R - 26, 141.5), (R - 17, 138), (R - 10, 132), (R - 5, 124), (R - 2.6, 114),
            (R - 1.6, 100)]
    grooves = [(88, 76), (36, 24)]
    right = list(half)
    for a, b in grooves:
        right += [(R - .6, a), (R - 7.5, a - 1), (R - 7.5, b + 1), (R - .4, b)]
    right += [(R, 0)]
    left = [(r, -y) for r, y in right[::-1][1:]]
    return geo.lathe((right + left)[::-1], 144, 40)       # from the inner to the outer side: faces point outwards


def sipes():
    """Slanted cuts in the tread; those in the shoulder run over the edge onto the sidewall. Thin dark strips."""
    P, T, N, k = [], [], [], 0
    R = TYRE_RADIUS + .3
    for s in (-1, 1):
        for i in range(72):
            a = i * 2 * np.pi / 72 + (s > 0) * .04
            for line_, w in (([(92, .4, 0), (112, 2.6, .022), (124, 5.0, .035), (132, 10.0, .042), (137.2, 16.0, .045)], .0105), ([(40, .4, 0), (74, .4, -.05)], .0075)):
                for (y0, d0, u0), (y1, d1, u1) in zip(line_[:-1], line_[1:]):
                    n = np.array([d1 - d0, y1 - y0]) / np.hypot(d1 - d0, y1 - y0)          # (sideways, outwards)
                    q = [(a + u0, y0, R - d0), (a + u0 + w, y0, R - d0), (a + u1 + w, y1, R - d1), (a + u1, y1, R - d1)]
                    P += [((r + .25 * n[1]) * np.cos(t), s * (y + .5 * n[0]), (r + .25 * n[1]) * np.sin(t)) for t, y, r in q]
                    N += [(n[1] * np.cos(t), s * n[0], n[1] * np.sin(t)) for t, y, r in q]
                    T += [(k, k + 1, k + 2), (k, k + 2, k + 3)]
                    k += 4
    return np.array(P), np.array(T), np.array(N)


def sidewall_text(text, height, middle, angle):
    """Raised letters on the outer sidewall, bent round the wheel; angle of their middle from the top, clockwise from outside."""
    v, t = geo.lettering(text, height, 0, 1.08, .012)
    e1, e2 = v[t[:, 1]] - v[t[:, 0]], v[t[:, 2]] - v[t[:, 0]]
    t = t[np.abs(e1[:, 0] * e2[:, 1] - e1[:, 1] * e2[:, 0]) > .02]            # no slivers
    r = middle + v[:, 1]
    a = np.radians(angle) + v[:, 0] * 1.25 / middle
    y = np.interp(r, [TYRE_RADIUS - 66, TYRE_RADIUS - 60, TYRE_RADIUS - 48, TYRE_RADIUS - 36, TYRE_RADIUS - 26], [134, 137, 141, HALF, 141.5]) + .7
    return np.stack([r * np.sin(a), y, r * np.cos(a)], 1), t, np.tile([0, 1., 0], (len(v), 1))


def side_ribs():
    """Raised rings and block marks on the sidewall."""
    R = TYRE_RADIUS
    parts = [geo.lathe([(R - 23, 140.6), (R - 23.5, 142.6), (R - 25.5, 142.9), (R - 26, 141.4)], 96),
             geo.lathe([(R - 62, 136), (R - 63, 137.4), (R - 65.5, 136.2), (R - 66, 133)], 96)]
    return parts


def wheel_items():
    items = []
    add = lambda mat, s: items.append((*s, mat))
    add('Rubber', tyre())
    add('Liner', sipes())
    for text, h, a in (('HOAMAT', 17, 0), ('SPORT ZERO', 17, 180), ('285/30 ZR22', 11, 90), ('101Y  XL  RADIAL  TUBELESS', 7, 270)):
        add('TyreText', sidewall_text(text, h, TYRE_RADIUS - 45, a))
    for s in side_ribs():
        add('Rubber', s)
    # barrel, both lips
    R = RIM
    add('RimCut', geo.lathe([(R - 9, 124), (R - 7, 128), (R - 1, 131), (R + 1, 128)], 120, 40))
    add('Rim', geo.lathe([(R - 8, 122), (R - 3, 126), (R, 131), (R + 1, 134), (R - 2, 136), (R - 7, 134), (R - 10, 126), (R - 14, 112), (R - 17, 40), (R - 24, -60), (R - 16, -120), (R - 6, -132),
                          (R + 1, -132), (R + 1, -126)], 120, 40))
    windows = [geo.clean(np.array(w)[:-1] - [0, 367]) for w in D['windows']]
    slots = [turn(line(640)[:-1], k) for k in range(5)]
    pockets = [turn(line(651)[:-1], k) for k in range(5)]
    nuts = [geo.superellipse(*(np.array([57 * np.cos(a), 57 * np.sin(a)])), 14.5, 14.5, 18) for a in np.radians(126 - 72 * np.arange(5))]
    disc = geo.superellipse(0, 0, R - 8, R - 8, 150)
    add('Rim', plate(disc, face, windows + slots + pockets + nuts, offset=-12, depth=52, bevel=3.5, grid=26))
    # back of the disc: a plain sheet with the windows
    p, t, n = plate(disc, face, windows, offset=-64, depth=0, grid=70)
    add('Rim', (p, t, -n))
    a, b = line(647), line(643)
    bright = np.concatenate([a, b[1:5]])
    r = np.maximum(np.hypot(*bright.T), 1)
    bright = bright * np.minimum(1, (R - 5) / r)[:, None]
    wedge = np.array([(40, 286), (25, 194), (21, 187), (1, 166), (-3, 160), (-4, 149), (100, 259), (88, 268), (66, 277)])
    slot = geo.inset(line(640)[:-1], -2)
    for k in range(5):
        add('RimCut', plate(turn(bright, k), face, offset=0, depth=12, bevel=1.4, step=22))
        add('Rim', plate(turn(wedge, k), face, [turn(slot, k)], offset=-3.5, depth=8, bevel=2, step=25))
    add('Liner', plate(geo.superellipse(0, 0, 215, 215, 48), face, windows, offset=-46, depth=0))
    for c in slots + pockets:
        add('Liner', plate(geo.inset(c, -4), face, offset=-34, depth=2))
    for c in nuts:
        add('Liner', plate(geo.inset(c, -1), face, offset=-36, depth=2))
        m = c.mean(0)
        add('Chrome', plate(geo.superellipse(*m, 9, 9, 6), face, offset=-20, depth=14, bevel=1.5))
    add('Trim', plate(geo.superellipse(0, 0, 30, 30, 40), face, offset=-3, depth=10, bevel=3))
    for i in range(4):
        c = (i - 1.5) * 10.4
        add('BadgeWheel', plate(geo.superellipse(c, 0, 7.4, 7.4, 24), face, [geo.superellipse(c, 0, 5.9, 5.9, 24)], offset=-1.75, depth=1))      # at least 0.5 mm above the domed cap
    return items


def brake(xa, y, front):
    """Disc and caliper, standing still. Points in drawing millimetres on the left."""
    items = []
    r = 212 if front else 184
    c = np.array([xa, y, AXLE_Z])
    holes = []
    for i in range(24):
        for j, q in enumerate((r - 22, r - 45, r - 66)):
            a = i * np.pi / 12 + j * .09
            holes.append(geo.superellipse(q * np.cos(a), q * np.sin(a), 4, 4, 6))
    flat = lambda q: (np.stack([q[:, 0], np.full(len(q), 40.), q[:, 1]], 1) + c, np.tile([0, 1., 0], (len(q), 1)), np.tile([0, 1., 0], (len(q), 1)))
    items.append((*plate(geo.superellipse(0, 0, r, r, 72), flat, holes, depth=34, bevel=1), 'Disc'))
    p, t, n = plate(geo.superellipse(0, 0, r, r, 72), flat, offset=-34, depth=0)
    items.append((p, t, -n, 'Disc'))
    items.append((*plate(geo.superellipse(0, 0, 100, 100, 40), flat, offset=18, depth=30, bevel=6), 'Plastic'))
    mid, half = (np.radians(8), .82) if front else (np.radians(172), .50)
    def cal(x, yy, z):
        x, yy, z = x - c[0], yy - c[1], z - c[2]
        rad, ang = np.hypot(x, z), (np.arctan2(z, x) - mid + np.pi) % (2 * np.pi) - np.pi
        e = np.abs(ang) * 190 - half * 190
        g = geo.skin.smax(np.abs(rad - (r - 26)) - 46, e, 24)
        g = geo.skin.smax(g, np.abs(yy - 24) - 44, 16)
        return geo.skin.smin(g, geo.skin.smax(np.abs(rad - (r - 18)) - 24, geo.skin.smax(np.abs(ang) * 190 - 70, np.abs(yy - 30) - 48, 6), 6), 10)
    a = r + 40
    items.append((*geo.blob(cal, c - [a, 34, a], c + [a, 84, a], 10), 'Caliper'))
    return items


def add(made, mats, world):
    import bpy
    import shell
    body = shell.Out()
    for xa, track, front in ((0, TRACK_FRONT, True), (WHEELBASE, TRACK_REAR, False)):
        for p, t, n, m in brake(xa, track / 2, front):
            body.add(p, t, n, m, 'Brakes')
    b = shell.assemble(body, bpy, world, mats)['Brakes']
    items = wheel_items()
    own = lambda p: np.stack([-p[:, 0], p[:, 1], p[:, 2]], 1) / 1000
    for name, xa, y in (('WheelFL', 0, TRACK_FRONT / 2), ('WheelFR', 0, -TRACK_FRONT / 2),
                        ('WheelRL', WHEELBASE, TRACK_REAR / 2), ('WheelRR', WHEELBASE, -TRACK_REAR / 2)):
        o = shell.Out()
        for p, t, n, m in items:
            if y < 0:                                   # the same wheel turned round, not mirrored
                p, n = p * [-1, -1, 1], n * [-1, -1, 1]
            o.add(p, t, n, m, name, False)
        w = shell.assemble(o, bpy, own, mats)[name]
        at = world(np.array([[xa, y, AXLE_Z]], float))[0]
        w.location = (at[0], at[1], TYRE_RADIUS / 1000)
        made[name] = w
    bpy.ops.object.select_all(action='DESELECT')
    b.select_set(True)
    made['Body'].select_set(True)
    bpy.context.view_layer.objects.active = made['Body']
    bpy.ops.object.join()
