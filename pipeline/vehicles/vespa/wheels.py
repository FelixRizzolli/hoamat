"""Front and rear wheel (the same part) and the spare: tyre 3.50-10 with cut tread, stamped steel rim, finned drum with hub nut on the left."""
import numpy as np

import geo
from items import nut, screw, turned
from measure import TYRE_RADIUS as R


def crown(y):
    return R - 9.5 * (np.abs(y) / 40) ** 2.2


def tyre():
    side = [(R - 85, 34), (R - 88, 40), (R - 82, 43), (R - 74, 44), (R - 62, 45.6), (R - 48, 47), (R - 36, 46.6), (R - 26, 45), (R - 17, 42.5), (crown(41) - 5, 41)]
    mid = [(crown(y) - 6.0, y) for y in (34, 22, 10, 0)]
    right = side + mid
    return geo.lathe((right + [(r, -y) for r, y in right[::-1][1:]])[::-1], 128, 50)


def tread():
    """Zigzag blocks in four rows, sticking out of the carcass."""
    P, T, k = [], [], 0
    n = 46
    da = 2 * np.pi / n
    rows = [[(-.42, 2.2), (.10, 2.2), (.42, 8), (.30, 16.5), (-.22, 16.5), (-.46, 9)], [(-.40, 20), (.16, 20), (.44, 28), (.40, 42.4), (-.24, 42.4), (-.16, 28)]]
    for i in range(n):
        for s in (1, -1):
            for j, row in enumerate(rows):
                a0 = (i + (.5 if j else 0) + (.27 if s < 0 else 0)) * da
                q = geo.resample(np.array([(a * da * R, y) for a, y in row]), 9)
                c = q.mean(0)
                ring = lambda e, dr: [((crown(y) - dr) * np.cos(a0 + x / R), s * y, (crown(y) - dr) * np.sin(a0 + x / R)) for x, y in c + (q - c) * e]
                m = len(q)
                P += ring(1.0, 7) + ring(1.0, .9) + ring(.9, 0) + ring(0, 0)[:1]
                for l in (0, 1):
                    for g in range(m):
                        h = (g + 1) % m
                        T += [(k + l * m + g, k + l * m + h, k + (l + 1) * m + h), (k + l * m + g, k + (l + 1) * m + h, k + (l + 1) * m + g)]
                T += [(k + 2 * m + g, k + 2 * m + (g + 1) % m, k + 3 * m) for g in range(m)]
                k += 3 * m + 1
    P, T = np.array(P), np.array(T)
    fn = np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]])
    c = P[T].mean(1)
    block = np.arange(len(T))
    # outwards from a point under each block
    size = np.array([len(geo.resample(np.array([(a * da * R, y) for a, y in row]), 9)) for row in rows])
    start = np.cumsum(np.concatenate([[0], np.tile(size * 5, n * 2)]))
    b = np.searchsorted(start, block, side='right') - 1
    cen = np.stack([np.bincount(b, c[:, i]) for i in range(3)], 1) / np.bincount(b)[:, None]
    cen *= ((np.hypot(cen[:, 0], cen[:, 2]) - 8) / np.hypot(cen[:, 0], cen[:, 2]))[:, None] * [1, 0, 1] + [0, 1, 0]
    turn = (fn * (c - cen[b])).sum(1) < 0
    T = np.where(turn[:, None], T[:, ::-1], T)
    return P, T, None


def side_marks():
    out = []
    for s in (1, -1):
        for r, y in ((R - 24, 44.7), (R - 78, 43.6)):
            out.append(geo.lathe([(r + 2, s * (y - .8)), (r + 1, s * (y + .9)), (r - 1, s * (y + 1)), (r - 2, s * (y - .8))][::s], 96, 60))
    return out


def rim(drum=True):
    """Two stamped halves bolted together; the disc is part of the left half."""
    left = [(134, 38), (138.5, 42), (138, 45), (135, 45.5), (131, 43), (127.5, 34), (125, 22), (117, 13), (108, 10), (92, 10)]
    items = [('Rim', geo.lathe(left, 112, 40)), ('Rim', geo.lathe([(r, -y) for r, y in left[::-1]], 112, 40)),
             ('Rim', geo.lathe([(127, 36), (124, 24), (124, -24), (127, -36)], 96, 40))]
    a = np.radians(np.arange(5) * 72 + 18)
    for c, s in zip(np.cos(a), np.sin(a)):
        items.append(('Chrome', nut((103 * c, 9, 103 * s), (0, 1, 0), 7.5, 7)))
        items.append(('Chrome', turned([(4, 6), (4, 13), (0, 14)], (103 * c, 9, 103 * s), (0, 1, 0), 10)))
        items.append(('Chrome', nut((103 * c, -9, 103 * s), (0, -1, 0), 7, 5)))
    b = a + np.radians(36)
    for c, s in zip(np.cos(b), np.sin(b)):
        items.append(('Chrome', nut((112 * c, 11, 112 * s), (0, 1, 0), 5.5, 4)))
    items.append(('Rubber', turned([(5, 0), (4.5, 16), (3.2, 18), (3.2, 26), (0, 27)], (117 * np.cos(.35), 14, 117 * np.sin(.35)), (-.55 * np.cos(.35), .8, -.55 * np.sin(.35)), 14)))
    return items


def hub():
    """Aluminium drum: smooth middle, ring of radial fins, domed nut cover."""
    items = [('Drum', geo.lathe([(93, -24), (93, 12), (91, 16), (88, 17), (66, 18), (62, 24), (58, 31), (50, 35), (34, 38), (24, 40), (22, 42), (0, 42)], 112, 32)),
             ('Drum', geo.lathe([(80, -14), (84, -24), (93, -24)], 80, 32)), ('Liner', geo.lathe([(0, -13), (80, -13)], 60)),
             ('Chrome', geo.lathe([(21, 40), (21, 47), (19.5, 54), (15.5, 59), (9, 62), (0, 63)], 48, 50))]
    items.append(('Cast', geo.lathe([(0, -63), (8, -63), (8, -13)], 16)))      # axle end, hidden in the brake plate; puts the middle of the bounds on y = 0
    for i in range(32):                                 # fins
        a = 2 * np.pi * i / 32
        c, s = np.cos(a), np.sin(a)
        q = np.array([(64, 16), (89, 15), (89, 19), (84, 24), (68, 27), (62, 25)])
        w = 1.7
        front = np.stack([q[:, 0] * c - w * s, q[:, 1], q[:, 0] * s + w * c], 1)
        back = np.stack([q[:, 0] * c + w * s, q[:, 1], q[:, 0] * s - w * c], 1)
        m = len(q)
        P = np.concatenate([front, back])
        T = [(0, g, g + 1) for g in range(1, m - 1)] + [(m, m + g + 1, m + g) for g in range(1, m - 1)]
        for g in range(m):
            h = (g + 1) % m
            T += [(g, h, m + h), (g, m + h, m + g)]
        T = np.array(T)
        fn = np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]])
        turn = (fn * (P[T].mean(1) - P.mean(0))).sum(1) < 0
        items.append(('Drum', (P, np.where(turn[:, None], T[:, ::-1], T), None)))
    return items


def wheel(spare=False):
    items = [('Rubber', tyre())] + ([] if spare else [('Rubber', tread())]) + [('Rubber', m) for m in side_marks()] + rim()
    if spare:                                           # the spare sits behind a plastic cover
        items.append(('Plastic', geo.lathe([(196, 40), (203, 44), (205, 49), (203, 53), (196, 56), (150, 60), (146, 57), (90, 59), (30, 60), (0, 60)], 96, 40)))
    else:
        items += hub()
    return items


def build(out):
    from measure import AXLE_Z, WHEELBASE
    for name, x in (('WheelF', 0), ('WheelR', -WHEELBASE)):
        for mat, (p, t, n) in wheel():
            out.add(p + [x, 0, AXLE_Z], t, n, mat, name)
    for mat, (p, t, n) in wheel(True):
        out.add(p + [-1115, 163, 390], t, n, mat, 'Body')
