"""15 inch steel wheels with eight windows, tyres 205/70 R15; brakes stay with the axles because they do not turn."""
import numpy as np

import geo
from geo import plate, spin, letters, superellipse
from measure import AXLE_Z, TRACK_FRONT, TRACK_REAR, WHEELBASE, TYRE_RADIUS, TYRE_WIDTH

R = TYRE_RADIUS
RIM = 206.0                                     # outer radius of the rim flange
FACE = [(0, 26), (52, 26), (60, 28), (84, 34), (100, 36), (150, 30), (168, 24), (176, 20)]         # dish: radius, height over the middle of the wheel


def height(r):
    return np.interp(r, *np.array(FACE, float).T)


def face(q):
    """Dished face of the wheel; points are (xa, z) from the axle, outside is +y."""
    r = np.hypot(*q.T)
    d = (height(r + 2) - height(r - 2)) / 4
    k = -d / np.maximum(r, 1)
    n = np.stack([q[:, 0] * k, np.ones(len(q)), q[:, 1] * k], 1)
    return np.stack([q[:, 0], height(r), q[:, 1]], 1), n / np.linalg.norm(n, axis=1)[:, None], np.tile([0, 1., 0], (len(q), 1))


def polar(points):
    a, r = np.radians(np.array([p[0] for p in points], float)), np.array([p[1] for p in points], float)
    return np.stack([r * np.cos(a), r * np.sin(a)], 1)


def window(k):
    """One of the eight openings: wide outside, narrow inside."""
    m = 45 * k
    out = [(m + d, 163) for d in np.linspace(-13.5, 13.5, 7)]
    return geo.smooth(polar(out + [(m + 12.5, 150), (m + 6.5, 118), (m - 6.5, 118), (m - 12.5, 150)]), 7, 3)


def tyre(n=112):
    w = TYRE_WIDTH / 2
    half = [(RIM - 8, 70), (RIM - 1, 82), (RIM + 6, 86), (RIM + 16, 89), (RIM + 34, 97), (RIM + 54, w), (RIM + 74, w), (R - 34, 100), (R - 20, 95), (R - 12, 91.5), (R - 9, 88)]
    tread = [(R - 9, 86), (R - 9, 46), (R - 9, 38), (R - 9, 12)]
    rows = half + tread + [(r, -y) for r, y in tread[::-1]] + [(r, -y) for r, y in half[::-1]]
    return geo.turned(rows, n, 40)


def blocks():
    """Tread of an all-season tyre: two shoulder rows and three middle rows of separate blocks with sipes."""
    P, T, N, k = [], [], [], 0
    rows = [(-90, -58, 56, .05, 0), (-53, -22, 56, -.06, .5), (-17, 17, 56, .04, 0), (22, 53, 56, -.06, .5), (58, 90, 56, .05, 0)]
    for y0, y1, n, lean, off in rows:
        for i in range(n):
            a0 = (i + off) * 2 * np.pi / n
            w = 2 * np.pi / n
            for s0, s1 in ((.04, .43), (.49, .88)):                              # a sipe halves every block
                q = []
                for t, y in ((s0, y0), (s1, y0), (s1, y1), (s0, y1)):
                    a = a0 + t * w + lean * ((y - y0) / (y1 - y0) - .5) * w * 6
                    edge = 4.5 if abs(y) > 80 else 0
                    q.append((a, y, R - edge))
                top = np.array([(r * np.cos(a), y, r * np.sin(a)) for a, y, r in q])
                low = np.array([((R - 10.5) * np.cos(a), y, (R - 10.5) * np.sin(a)) for a, y, r in q])
                nn = np.array([(np.cos(a), 0, np.sin(a)) for a, y, r in q])
                P.append(top); N.append(nn)
                T += [(k, k + 1, k + 2), (k, k + 2, k + 3)]
                k += 4
                mid = low.mean(0)
                for j in range(4):
                    c = np.array([top[j], top[(j + 1) % 4], low[(j + 1) % 4], low[j]])
                    m = np.cross(c[1] - c[0], c[3] - c[0])
                    m /= np.linalg.norm(m)
                    m = m if m @ (c.mean(0) - mid) > 0 else -m
                    P.append(c); N.append(np.tile(m, (4, 1)))
                    T += [(k, k + 1, k + 2), (k, k + 2, k + 3)]
                    k += 4
    return np.concatenate(P), np.array(T), np.concatenate(N)


def sidewall(text, height, r, start, out=1):
    """Raised letters round the sidewall."""
    items = []
    for q in letters(text, height, stroke=.2):
        def surf(p):
            a = start - out * p[:, 0] / r
            rr = r + p[:, 1]
            y = np.interp(rr, [RIM + 16, RIM + 34, RIM + 54, RIM + 74, R - 34, R - 20], [89, 97, 102.5, 102.5, 100, 95])
            n = np.tile([0, float(out), 0], (len(p), 1))
            return np.stack([rr * np.cos(a), out * y, rr * np.sin(a)], 1), n, n
        items.append(plate(geo.resample(q, 14), surf, offset=.9, depth=2))
    return items


def wheel_items(spare=False, front=False):
    items = []
    add = lambda mat, s: items.append((*s, mat))
    add('Rubber', tyre(72 if spare else 112))
    add('Rubber', blocks())
    for s in (1, -1):
        for r, h in ((RIM + 24, 94), (R - 27, 98.6)):                             # rings on the sidewall
            q = [(r - 2.5, h - 2), (r - 1.2, h + 1.4), (r + 1.2, h + 1.4), (r + 2.5, h - 1)]
            p, t, n = geo.lathe(q if s > 0 else [(a, -b) for a, b in q[::-1]], 72)
            add('Rubber', (p, t, n if (n[:, 1] * s).sum() > 0 else -n))
    for text, h, r, a, o in (('SUEDTIROL', 17, 262, 2.35, 1), ('205/70 R15 95 S', 9, 258, -.7, 1), ('TUBELESS', 7, 240, .9, 1), ('205/70 R15', 9, 258, 1.2, -1)):
        text = text.replace('  ', ' ')
        for s in sidewall(text, h, r, a, o):
            add('Rubber', s)
    # rim: flange, bead seat, well, inner flange
    add('Rim', geo.turned([(176, 20), (177, 46), (186, 56), (192, 62), (195, 72), (200, 77), (204.5, 77.5), (RIM + 1, 74), (RIM - 1, 70)], 72, 35, True))
    add('Rim', geo.turned([(RIM - 1, -70), (RIM + 1, -75), (204, -77), (198, -74), (193, -62), (180, -54), (168, -40), (164, -10), (168, 10), (174, 16), (174, 20)], 60, 35, True))
    # disc with windows, small holes, hub opening
    bolt = [superellipse(69.85 * np.cos(a), 69.85 * np.sin(a), 8.5, 8.5, 14) for a in np.radians(270 + 72 * np.arange(5))]
    small = [superellipse(98 * np.cos(a), 98 * np.sin(a), r, r, 14) for a, r in ((np.radians(20), 9), (np.radians(200), 5), (np.radians(340), 5))]
    holes = [window(k) for k in range(8)] + bolt + small + [superellipse(0, 0, 54, 54, 40)]
    add('Rim', plate(superellipse(0, 0, 176, 176, 96), face, holes, depth=5, bevel=1.2, grid=20))
    back = lambda q: (face(q * [-1, 1])[0] + [0, -5, 0], *[np.tile([0, -1., 0], (len(q), 1))] * 2)
    flip = lambda q: geo.arr(q)[::-1] * [-1, 1]
    add('Rim', plate(superellipse(0, 0, 176, 176, 72), back, [flip(h) for h in holes], depth=.4, grid=30))
    # valve
    a = np.radians(200)
    c = np.array([165 * np.cos(a), 27, 165 * np.sin(a)])
    add('Rubber', spin([(5, 0), (4.5, 12), (3.5, 20)], c, (-.25 * np.cos(a), 1, -.25 * np.sin(a)), 12))
    add('Metal', spin([(3.6, 20), (3.6, 30), (0, 31)], c, (-.25 * np.cos(a), 1, -.25 * np.sin(a)), 12))
    if spare:
        add('Plastic', spin([(0, 30), (38, 30), (52, 25), (55, 18)], (0, 0, 0), (0, 1, 0), 32))
        return items
    # hub: locking hub in front, black cap behind; wheel nuts
    if front:
        add('Metal', spin([(53, 0), (53, 40), (47, 44), (46, 62), (40, 66)], (0, 0, 0), (0, 1, 0), 36))
        add('Metal', spin([(40, 66), (37, 68), (36, 74), (0, 75)], (0, 0, 0), (0, 1, 0), 36))
        for i in range(6):
            w = i * np.pi / 3
            add('Metal', spin([(0, 5), (4.5, 5), (5, 0)], (43 * np.cos(w), 64, 43 * np.sin(w)), (0, 1, 0), 6))
        add('Under', geo.box((-24, 74, -5), (24, 80, 5), 2))
    else:
        add('Plastic', spin([(54, 0), (54, 46), (50, 58), (38, 66), (14, 68), (14, 64), (0, 64)], (0, 0, 0), (0, 1, 0), 40))
        for i in range(16):
            w = i * np.pi / 8
            add('Plastic', geo.tube([(54.5 * np.cos(w), 34, 54.5 * np.sin(w)), (51 * np.cos(w), 57, 51 * np.sin(w))], 2.2, 5))
    for w in np.radians(270 + 72 * np.arange(5)):
        x, z = 69.85 * np.cos(w), 69.85 * np.sin(w)
        add('Chrome', spin([(12, 2), (10.5, 7), (10.5, 16), (8, 19), (6, 19)], (x, 29, z), (0, 1, 0), 6, 10))
        add('Metal', spin([(6, 15), (6, 24), (0, 25)], (x, 29, z), (0, 1, 0), 10))
    return items


def brake(xa, y, front):
    """Disc and caliper in front, drum behind. Points in design millimetres on the left."""
    items = []
    c = np.array([xa, y, AXLE_Z])
    if front:
        items.append((*spin([(70, -4), (144, -4), (145, -5), (145, -14), (144, -15), (70, -15), (68, -40), (0, -40)], c, (0, 1, 0), 56), 'Disc'))
        items.append((*spin([(52, 14), (62, 10), (66, -4)], c, (0, 1, 0), 32), 'Under'))
        for lo, hi in (((86, -44, -62), (152, -17, 62)), ((92, -3, -50), (150, 12, 50)), ((143, -44, -50), (160, 12, 50))):
            items.append((*geo.move(geo.box(lo, hi, 5), c), 'Under'))
    else:
        items.append((*spin([(0, 20), (66, 20), (74, 12), (122, 8), (128, 2), (128, -44), (134, -46), (134, -54), (0, -54)], c, (0, 1, 0), 56), 'Under'))
        for i in range(24):
            w = i * np.pi / 12
            items.append((*geo.move(geo.tube([(129 * np.cos(w), 0, 129 * np.sin(w)), (129 * np.cos(w), -42, 129 * np.sin(w))], 2.5, 4), c), 'Under'))
    return items


def brakes(out):
    for xa, track, front in ((0, TRACK_FRONT, True), (WHEELBASE, TRACK_REAR, False)):
        for p, t, n, m in brake(xa, track / 2, front):
            out.add(p, t, n, m)


def places():
    for name, xa, y in (('WheelFL', 0, TRACK_FRONT / 2), ('WheelFR', 0, -TRACK_FRONT / 2), ('WheelRL', WHEELBASE, TRACK_REAR / 2), ('WheelRR', WHEELBASE, -TRACK_REAR / 2)):
        yield name, xa, y


def wheel(name, y):
    """Raw mesh items of one wheel around its axle; the right side is the left one turned round, not mirrored."""
    for p, t, n, m in wheel_items(front=name.startswith('WheelF')):
        lo = p[:, 1] * 0
        yield (p, t, n, m) if y > 0 else (p * [-1, -1, 1], t, n * [-1, -1, 1], m)
