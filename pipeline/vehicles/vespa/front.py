"""Everything that turns with the handlebar (mesh Steer), and the two mirrors as own meshes."""
import numpy as np

import forms
import geo
import skin
from items import box, cast, frame, letters, nut, place, screw, spline, strip, turned, unit
from measure import AXLE_Z, axis
from shell import even, iso, rows
from skin import smax, smin

G = 'Steer'
LAMP = np.array([-212.0, 0, 1003.0])
DIAL = np.array([-384.0, 0, 1010.0])
DIAL_N = unit([-.45, 0, 1.0])


def mudguard(out):
    f = forms.fender
    m = iso(f, (-345, -128, 250), (212, 128, 575), 12)
    m.refine(lambda a, b, l: (l > 2.5) & (np.abs(a[:, 2] - forms.Z_FENDER(a[:, 0])) < l), lambda q: skin.project(q, f, steps=3), 3)
    m = m.take(~m.split(lambda p: p[:, 2] - forms.Z_FENDER(p[:, 0]), .05))
    even(m, f, 15, 3.4)
    rows(m, f, lambda p: p[:, 2] - 412, (-4, 0, 4))
    out.sheet(m, f, 1.8, 'Paint', 'Paint', G)
    a = np.radians(np.linspace(37, 80, 26))              # grey rubber strip on the crest
    r = forms.R_FENDER(np.degrees(a))
    line = np.stack([forms.FC[0] + r * np.cos(a), 0 * a, forms.FC[1] + r * np.sin(a)], 1)
    line = skin.project(line, f, steps=6)
    out.add(*strip(line, skin.normals(line, f), 27, 9, .5), 'Grey', G)
    out.add(*screw((-42, -114.5, 407), (0, -1, 0), 6, 5), 'Chrome', G)
    out.add(*screw((-42, 113.5, 407), (0, 1, 0), 6, 5), 'Chrome', G)


def fork(out):
    path = spline([(axis(905), 0, 905), (axis(800), 0, 800), (axis(680), 0, 680), (axis(560), 0, 560), (axis(505), -22, 505), (-84, -66, 448), (0, -76, 400), (48, -76, 330), (74, -80, 236)], 7)
    r = np.interp(path[:, 2], [230, 300, 500, 740, 760, 900], [15, 17, 19, 19, 34, 35])
    out.add(*geo.tube(path[path[:, 2] < 752], r[path[:, 2] < 752], 20, up=(0, 1, 0)), 'Cast', G)
    col = np.array([(axis(z), 0, z) for z in np.linspace(905, 700, 12)])
    out.add(*geo.tube(col, 32, 40, up=(0, 1, 0)), 'Paint', G)
    # trailing link with its cover
    A, B = np.array([-14., AXLE_Z - 14]), np.array([74., AXLE_Z + 17])

    def link(x, y, z, r, y0, y1):
        q = np.stack([x, z], -1) - A
        d = B - A
        t = np.clip((q @ d) / (d @ d), 0, 1)
        return smax(np.linalg.norm(q - t[..., None] * d, axis=-1) - r, np.abs(y - (y0 + y1) / 2) - (y1 - y0) / 2, 7)
    out.add(*geo.blob(lambda x, y, z: link(x, y, z, 21, -112, -92), (-40, -114, 165), (102, -88, 252), 3.2), 'Silver', G)
    out.add(*geo.blob(lambda x, y, z: link(x, y, z, 16, -98, -74), (-40, -100, 165), (102, -72, 252), 4), 'Cast', G)
    d = np.array([B[0] - A[0], 0, B[1] - A[1]]) / np.hypot(*(B - A))
    ridge = np.array([A[0], -111.5, A[1]]) + d * np.linspace(-6, 100, 14)[:, None]
    out.add(*strip(ridge, np.tile([0, -1., 0], (14, 1)), 7, 2.6, .6), 'Silver', G)
    # spring with its two covers, damper
    top, low = np.array([-62., -82, 392]), np.array([-30., -86, 222])
    a = low - top
    L = np.linalg.norm(a)
    out.add(*turned([(0, 0), (31, 0), (33, 3), (33, 96), (31.5, 99), (27, 99)], top, a, 48), 'Silver', G)
    out.add(*turned([(24.5, 90), (24.5, L - 34), (22, L - 26), (14, L - 22), (0, L - 22)], top, a, 48), 'Chrome', G)
    out.add(*turned([(10, L - 30), (10, L + 4), (0, L + 4)], top, a, 24), 'Cast', G)
    top, low = np.array([32., -84, 392]), np.array([72., -88, 232])
    a = low - top
    L = np.linalg.norm(a)
    out.add(*turned([(0, 0), (21, 0), (22, 3), (22, 118), (20, 121), (15, 121)], top, a, 40), 'Silver', G)
    out.add(*turned([(17, 110), (17, L - 12), (14, L - 6), (0, L - 6)], top, a, 32), 'Cast', G)
    # brake plate (does not turn with the wheel), lever, nut, cables
    o = np.array([0, 0, AXLE_Z], float)
    out.add(*turned([(90, 25), (90, 29), (84, 33), (60, 36), (44, 44), (30, 60), (22, 74), (0, 76)], o, (0, -1, 0), 72, 32), 'Cast', G)
    out.add(*nut((0, -110, AXLE_Z - 9), (0, -1, 0), 12, 6), 'Chrome', G)
    out.add(*box((-66, -46, AXLE_Z + 14), (26, 4, 8), [(1, 0, .5), (0, 1, 0), (-.5, 0, 1)], 3), 'Chrome', G)
    out.add(*screw((-52, -50, AXLE_Z + 20), (0, -1, 0), 7, 5), 'Chrome', G)
    for dy, end in ((0, (-88, -52, AXLE_Z + 4)), (9, (30, -60, AXLE_Z + 60))):
        c = spline([(axis(560) + 26, -30 - dy, 548), (10, -58 - dy, 470), (88 + dy, -66 - dy, 392), (112 - dy, -70, 320), (70, -62, 262 + dy), end], 8)
        out.add(*geo.tube(c, 3.3, 8), 'Rubber', G)


def housing(out):
    f = forms.headset
    m = iso(f, (-435, -156, 862), (-205, 156, 1092), 8.5)
    even(m, f, 14, 2.4)
    out.skin(m, f, 'Paint', G)
    # steering lock on the neck
    c = np.array([axis(905) - 45, 0, 897.])
    out.add(*turned([(10, -8), (10, 3), (8.5, 4.5), (6, 4.5), (6, 2), (0, 2)], c, (-1, 0, .35), 28), 'Trim', G)
    # head lamp: painted rim ring, bright inner ring, bowl, fluted glass
    x = np.array([1., 0, .02])
    out.add(*turned([(80, -6), (82, 2), (80.5, 7), (76, 10), (71.5, 9.5), (69.5, 5)], LAMP, x, 88, 60), 'Chrome', G)
    out.add(*turned([(70, 6), (67, 3), (58, -14), (44, -30), (24, -40), (0, -44)][::1], LAMP, x, 72, 60), 'LampClear', G)
    out.add(*turned([(17, -42), (17, -12), (14, -8), (0, -7)], LAMP, x, 32), 'Chrome', G)
    q = np.linspace(-1, 1, 81)
    U, V = np.meshgrid(q, np.linspace(-1, 1, 25))
    r = np.maximum(np.maximum(np.abs(U), np.abs(V)), 1e-9)
    e = r / np.maximum(np.hypot(U, V), 1e-9)
    Y, Z = U * e * 70.5, V * e * 70.5
    h = 7 + 9 * (1 - (Y ** 2 + Z ** 2) / 70.5 ** 2)
    k = (np.arange(80)[None] + 81 * np.arange(24)[:, None]).ravel()
    t = np.concatenate([np.stack([k, k + 1, k + 82], 1), np.stack([k, k + 82, k + 81], 1)])
    flute = 1.7 * np.abs(np.sin(np.pi * Y / 7.0)) * (np.hypot(Y, Z) < 66)
    out.add(*turned([(70.5, 6.5), (66, 8.4), (56, 11), (42, 13.6), (26, 15.3), (0, 16)], LAMP, x, 72, 80), 'Lens', G)
    n = np.stack([1 + 0 * Y, Y * .0036 * 1.0 - 1.7 * np.pi / 7 * np.cos(np.pi * Y / 7) * np.sign(np.sin(np.pi * Y / 7)) * -1, Z * .0036], -1).reshape(-1, 3)
    n /= -np.linalg.norm(n, axis=1)[:, None]
    out.add(LAMP + np.stack([h - 2.2 - flute, Y, Z], -1).reshape(-1, 3), t, n, 'Lens', G)
    # speedometer in its tilted recess
    out.add(*turned([(47.5, -6), (49.5, 2.5), (48, 5.5), (43.5, 4.5), (41, 1)], DIAL, DIAL_N, 72, 60), 'Trim', G)
    out.add(*turned([(42, 0), (0, 0)], DIAL, DIAL_N, 64), 'Dial', G)
    out.add(*turned([(42, 3.4), (30, 4.6), (0, 5.4)], DIAL, DIAL_N, 64, 60), 'Lens', G)
    u, v = np.array([0, -1., 0]), np.cross(DIAL_N, [0, -1., 0])          # the rider reads it from behind
    on = lambda a, r: DIAL + u * r * np.cos(a) + v * r * np.sin(a)
    s = 1 if np.cross(u, v) @ DIAL_N > 0 else -1
    for i, a in enumerate(np.radians(np.linspace(205, -25, 25))):
        big = i % 4 == 0
        c = (on(a, 31) + on(a, 35 if big else 33.5)) / 2 + DIAL_N * .5
        d = unit(on(a, 1) - DIAL)
        w = np.cross(DIAL_N, d)
        l = 2.2 if big else 1.3
        p = np.array([c + d * l + w * .5, c + d * l - w * .5, c - d * l - w * .5, c - d * l + w * .5])
        out.add(p, np.array([(0, 1, 2), (0, 2, 3)]), np.tile(DIAL_N, (4, 1)), 'Letter', G)
        if big:
            out.add(*letters(str(i * 5), 5.2, on(a, 25.5), u, v * s, .6), 'Letter', G)
    out.add(*letters('km/h', 4.2, on(np.radians(-90), 24), u, v * s, .6), 'Letter', G)
    out.add(*letters('VEGLIA', 2.6, on(np.radians(90), 12), u, v * s, .6), 'Letter', G)
    a = np.radians(205)
    out.add(*geo.tube([DIAL + DIAL_N * 1.6 - u * 0, on(a, 31) + DIAL_N * 1.6], [1.3, .5], 6), 'LampAmber', G)
    out.add(*turned([(5, 0), (5, 2.4), (0, 3)], DIAL, DIAL_N, 20), 'Trim', G)


GRIP0, GRIP1 = np.array([-349., 150, 973]), np.array([-388., 338, 957])


def controls(out):
    ax = GRIP1 - GRIP0
    L = np.linalg.norm(ax)
    # ribbed grip
    n, a = 144, np.linspace(0, 2 * np.pi, 145)
    prof = [(20, 0), (20.5, 3), (20.5, 9), (18.2, 11), (17.6, 60), (18, L - 14), (19.5, L - 10), (19.5, L - 4), (16, L), (0, L + 1)]
    P, N, T, k = [], [], [], 0
    rib = np.where(np.arange(145) % 6 < 3, 0, -1.3)
    rows = []
    for i, (r, y) in enumerate(prof):
        rr = r + (rib if 3 <= i <= 5 else 0)
        rr = np.maximum(rr, 0)
        rows.append(np.stack([rr * np.cos(a), np.full(145, y), rr * np.sin(a)], 1))
    P = np.concatenate(rows)
    for i in range(len(prof) - 1):
        j = np.arange(n) + i * 145
        T += [np.stack([j, j + 1, j + 146], 1), np.stack([j, j + 146, j + 145], 1)]
    T = np.concatenate(T)
    fn = np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]])
    c = P[T].mean(1) * [1, 0, 1] + [0, 0, 0]
    turn = (fn * (c + [0, 1e-3, 0])).sum(1) < 0
    grip = place((P, np.where(turn[:, None], T[:, ::-1], T), np.zeros_like(P)), GRIP0, ax)
    lever = spline([(-322, 146, 976), (-297, 164, 975), (-274, 205, 973), (-270, 268, 974), (-282, 338, 979)], 7)
    r = np.interp(np.linspace(0, 1, len(lever)), [0, .12, .3, .8, 1], [11, 9, 7.6, 5.6, 5.2])
    for s in (1, -1):
        m = np.array([1., s, 1])
        q, t, _ = grip
        out.add(q * m, t if s > 0 else t[:, ::-1], None, 'Rubber', G)
        out.add(*geo.tube(lever * m, r, 14, flat=.62), 'Chrome', G)
        out.add(*turned([(0, -8), (4.5, -6.5), (7.5, -2.5), (7.5, 2.5), (4.5, 6.5), (0, 8)], lever[-1] * m, [0, s, 0], 20, 80), 'Chrome', G)
        out.add(*screw(np.array([-318, 142, 990]) * m, (0, 0, 1), 6, 3.5), 'Chrome', G)
        # switch box behind the arm
        c = np.array([-371, 131, 982.]) * m
        e = unit(ax * m)
        axes = (np.cross(e, [0, 0, 1.]), e, [0, 0, 1.])
        out.add(*box(c, (12, 26, 18), axes, 3, 3), 'Plastic', G)
        out.add(*box(c + [-12, 6 * s, 3], (4, 6, 4.5), axes, 1.5, 1.6), 'Trim', G)
        out.add(*box(c + [-12, -11 * s, 3], (3, 5, 4), axes, 1.5, 1.6), 'Trim', G)
        for i in range(-2, 3):
            out.add(*box(c + [-15.4, 6 * s + i * 2.1, 3], (.8, .5, 3.6), axes, .4, .5), 'Plastic', G)
    # ribs of the clamp for the gear change on the left
    out.add(*turned([(22, -8), (22, 0), (20, 1.5)], GRIP0, ax, 40), 'Paint', G)


MIRROR = np.array([-326., 112, 1000])


def mirrors(out):
    """Round chrome mirrors of the period on a bent rod; origin at the clamp."""
    rod = spline([MIRROR, MIRROR + [-2, 6, 34], MIRROR + [-8, 42, 108], MIRROR + [-14, 92, 168], MIRROR + [-14, 118, 184]], 8)
    c = MIRROR + [-20, 136, 192]
    for s, name in ((1, 'MirrorL'), (-1, 'MirrorR')):
        m = np.array([1., s, 1])
        d = unit([-1, -.10 * s, .02])
        out.add(*geo.tube(rod * m, 4.2, 12), 'Chrome', name)
        out.add(*turned([(9, -4), (9, 6), (6, 10), (0, 11)], MIRROR * m, (0, 0, 1), 24), 'Chrome', name)
        out.add(*turned([(0, -19), (14, -18), (32, -13), (45, -5), (51, 2), (52.5, 6), (51, 8), (48.5, 8), (48, 6)], c * m, d, 64, 60), 'Chrome', name)
        out.add(*turned([(48.5, 6), (0, 6.8)], c * m, d, 64, 60), 'Mirror', name)


def build(out):
    mudguard(out)
    fork(out)
    housing(out)
    controls(out)
    mirrors(out)
