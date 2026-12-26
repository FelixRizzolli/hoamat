"""Body surface of the RS 6 Avant as one smooth implicit solid.

Millimetres in the drawing frame of measure.py: xa behind the front axle, y half width, z height.
field(xa, y, z) is negative inside. All tables are read off the maker's dimension drawing.
"""
import numpy as np


def pchip(points):
    """Vectorised monotone cubic through (x, value); constant beyond both ends."""
    x = np.array([p[0] for p in points], float)
    y = np.array([p[1] for p in points], float)
    h, d = np.diff(x), np.diff(y) / np.diff(x)
    m = np.concatenate([[d[0]], np.zeros(len(x) - 2), [d[-1]]])
    for i in range(1, len(x) - 1):
        if d[i - 1] * d[i] > 0:
            w0, w1 = 2 * h[i] + h[i - 1], h[i] + 2 * h[i - 1]
            m[i] = (w0 + w1) / (w0 / d[i - 1] + w1 / d[i])

    def f(q):
        q = np.clip(q, x[0], x[-1])
        i = np.clip(np.searchsorted(x, q, side='right') - 1, 0, len(x) - 2)
        t = (q - x[i]) / h[i]
        t2, t3 = t * t, t * t * t
        return ((2 * t3 - 3 * t2 + 1) * y[i] + (t3 - 2 * t2 + t) * h[i] * m[i]
                + (3 * t2 - 2 * t3) * y[i + 1] + (t3 - t2) * h[i] * m[i + 1])
    return f


def smax(a, b, k):
    """Maximum with a rounded transition of size k: the edge between two surfaces."""
    h = np.maximum(k - np.abs(a - b), 0) / k
    return np.maximum(a, b) + h * h * h * k / 6


def smin(a, b, k):
    return -smax(-a, -b, k)


def step(x, a, b):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * t * (t * (6 * t - 15) + 10)


WHEELBASE, AXLE_Z = 2929, 367
LIP = 446                       # radius of the flat band around the wheel arches

# ---- body side: half width by height, in front, in the doors and at the back
_low = [(150, 915), (205, 922), (240, 912), (275, 906), (340, 914), (450, 929), (600, 936), (720, 936)]
SIDE_F = pchip(_low + [(800, 931), (840, 921), (880, 903), (915, 881), (960, 846), (990, 806), (1040, 700)])
SIDE_M = pchip(_low + [(800, 933), (860, 924), (910, 907), (960, 883), (1000, 858), (1040, 834), (1090, 800)])
SIDE_R = pchip(_low + [(800, 935), (850, 929), (905, 912), (950, 893), (985, 871), (1005, 840), (1025, 795), (1060, 720)])
FLARE = pchip([(150, 915), (205, 925), (300, 944), (450, 962), (620, 972), (811, 975), (1100, 975)])
# lower door crease: upper and lower line of the facet
DOOR_UP = pchip([(480, 322), (575, 334), (778, 377), (954, 392), (1500, 418), (2073, 437), (2240, 426), (2360, 391), (2460, 385)])
DOOR_LOW = pchip([(480, 322), (575, 333), (2360, 391), (2460, 385)])


def side(xa, z):
    f, r = step(xa, 1100, 100), step(xa, 1700, 3000)
    y = SIDE_M(z) * (1 - f - r) + SIDE_F(z) * f + SIDE_R(z) * r
    # facet above the sill
    up, low = DOOR_UP(xa), DOOR_LOW(xa)
    a = 0.26 * np.maximum(up - low, 0)
    t = np.clip((z - low) / np.maximum(up - low, 1), 0, 1)
    over = np.exp(-np.maximum(z - up, 0) / 120)
    y = y - a * (over * step(z, up - 5, up + 5) + t * (1 - step(z, up - 5, up + 5)))
    # hollow in the doors below the shoulder
    y = y - 7 * step(xa, 650, 1250) * step(xa, 2500, 1900) * np.exp(-((z - 700) / 130) ** 2)
    # the front wing is slimmer above the bumper
    y = y - 50 * step(xa, -230, -540) * step(z, 500, 780)
    for wheel, front, back in ((0, 130, 210), (WHEELBASE, 210, 270)):
        dx, dz = xa - wheel, np.maximum(z - AXLE_Z, 0)
        rad = np.maximum(np.hypot(dx, dz), 1)
        c = (dx / rad) ** 2
        ramp = 215 * (1 - c) + c * np.where(dx < 0, front, back * (1 - 0.6 * step(z, 560, 760)))
        # crisp edge at the lip, soft run-out into the body
        t = np.clip((rad - 462) / ramp, 0, 1)
        w = (1 - t) ** 2 * (1 + .6 * t)
        away = np.maximum(rad - LIP - 16, 0)                                 # starts level, so that no kink shows in the light
        y = y + w * np.maximum(FLARE(z) - y, 0) - 4.5 * step(rad, LIP, LIP + 16) * np.exp(-away * away / (away + 20) / 110)
    return y


# ---- top sheets
CENTRE = pchip([(-875, 700), (-859, 731), (-803, 782), (-748, 819), (-696, 846), (-564, 896), (-409, 938),
                (-185, 976), (80, 1006), (307, 1021), (419, 1026), (560, 1030), (800, 1030)])
RIDGE_Y = pchip([(-900, 200), (-848, 209), (-696, 256), (-494, 297), (-100, 352), (295, 398), (560, 425)])
SHUT_Y = pchip([(-900, 395), (-819, 437), (-756, 477), (-645, 526), (-447, 594), (-308, 634), (-110, 678), (114, 718),
                (340, 751), (542, 772)])
SHUT_Z = pchip([(-900, 690), (-823, 731), (-744, 782), (-641, 826), (-521, 864), (-321, 911), (-122, 945), (54, 966),
                (275, 985), (535, 998)])
CREST_Z = pchip([(-900, 640), (-760, 715), (-628, 773), (-579, 804), (-480, 845), (-396, 871), (-290, 895), (-161, 917),
                 (33, 941), (453, 975), (542, 990)])


def bonnet(xa, y):
    c, yr, ys, zs, zc = CENTRE(xa), RIDGE_Y(xa), SHUT_Y(xa), SHUT_Z(xa), CREST_Z(xa)
    yc = 745 + (zc - 773) * 92 / 205
    yc = np.maximum(yc, ys + 30)
    fade = step(xa, 480, 150) * step(xa, -870, -640)                       # the ridges run out towards the windscreen
    zr = c - 11 - (c - zs) * 0.10
    a = c - (c - zr) * (y / yr) ** 2.6
    t = np.clip((y - yr) / (ys - yr), 0, 1)
    b = zr + (zs - zr) * t + (zr - zs) * 0.42 * t * (1 - t) - 13 * fade * np.sin(np.pi * np.clip(t * 2.4, 0, 1) ** .6) ** 2 * (1 - t)
    s = np.clip((y - ys) / (yc - ys), 0, 3)
    slope = (zs - zr) / (ys - yr) * (1 - 0.42)
    g = zs + (zc - zs) * s + (1 - s) * s * np.maximum(0, slope * (yc - ys) - (zc - zs)) * 0.6
    g = g - 8 * fade * np.sin(np.pi * np.clip(s * 1.6, 0, 1) ** .6) ** 2 * (1 - np.clip(s, 0, 1))
    return np.where(y < yr, a, np.where(y < ys, b, g))


GLASS = pchip([(300, 960), (474, 1057), (600, 1128), (855, 1264), (981, 1330), (1095, 1386), (1240, 1434), (1418, 1464),
               (1628, 1483), (1877, 1490), (2168, 1490), (2592, 1481), (2988, 1458), (3166, 1440), (3330, 1408),
               (3440, 1350), (3600, 1250), (3745, 1160), (3860, 1088), (3960, 1025)])
BOW_F = pchip([(0, 0), (249, 14), (452, 48), (543, 73), (645, 112), (698, 150), (800, 235), (1000, 420)])
BOW_R = pchip([(0, 0), (215, 9), (386, 33), (508, 65), (628, 124), (700, 175), (1000, 420)])
BELT_Z = pchip([(300, 985), (621, 997), (993, 1003), (1935, 1041), (3399, 1068), (3800, 1068)])
BELT_Y = pchip([(300, 770), (560, 796), (622, 803), (1000, 814), (1426, 817), (2109, 806), (2736, 780), (3347, 729), (3600, 700), (3900, 655)])
LEAN = pchip([(500, .455), (900, .46), (1261, .515), (1746, .545), (2503, .535), (2876, .515), (3200, .48), (3700, .45)])
SHELF = pchip([(300, 960), (520, 992), (621, 1001), (993, 1006), (1935, 1044), (3399, 1072), (3720, 1071), (3860, 1066), (3960, 1040)])


def cabin(xa, y, z):
    x1 = xa - BOW_F(y) * (1 - 0.5 * step(xa, 500, 1200)) * step(xa, 1700, 1200) + BOW_R(y) * step(xa, 2700, 3350)
    top = GLASS(x1) - 0.6 * np.maximum(300 - x1, 0) - 0.6 * np.maximum(x1 - 3960, 0) - 30 * (y / 536) ** 2 * step(xa, 700, 1500)
    slope = np.where(x1 < 1300, .87, np.where(x1 > 3300, .83, 1.0))
    f_top = (z - top) * slope
    zb = BELT_Z(xa)
    up = np.clip((z - zb) / 380, -0.3, 1.3)
    s = BELT_Y(xa) - (z - zb) * LEAN(xa) + 34 * up * (1 - up)
    return smax(f_top, (y - s) * .87, 46 - 26 * step(xa, 2900, 3400))


# ---- ends
NOSE = pchip([(150, -900), (190, -925), (215, -950), (240, -960), (262, -955), (300, -948), (450, -953), (580, -946), (660, -927),
              (700, -905), (722, -884), (760, -862), (800, -840), (900, -800)])
NOSE_PLAN = pchip([(0, 0), (150, 3), (291, 13), (400, 25), (489, 43), (572, 78), (640, 124), (716, 181), (800, 248), (862, 306),
                   (904, 352), (940, 432), (964, 530), (980, 640), (1010, 800)])
TAIL = pchip([(200, 3960), (290, 3985), (380, 4018), (500, 4034), (585, 4030), (603, 4012), (632, 3960), (655, 3951), (700, 3946),
              (770, 3939), (850, 3936), (905, 3947), (928, 3950), (988, 3934), (1042, 3912), (1076, 3868), (1100, 3840)])
# hollow for the number plate, only between the lamps
PLATE = pchip([(716, 0), (747, 13), (800, 27), (850, 37), (868, 33), (903, 1), (915, 0)])
TAIL_UP = pchip([(0, 0), (150, 5), (323, 23), (440, 46), (533, 70), (612, 100), (674, 145), (737, 217), (790, 285), (816, 325),
                 (850, 400), (890, 480), (925, 560), (950, 640), (970, 740), (985, 900)])
TAIL_LOW = pchip([(0, 0), (150, 4), (275, 13), (420, 34), (524, 55), (632, 86), (735, 128), (792, 168), (824, 206), (850, 270), (876, 350),
                  (920, 500), (968, 690), (985, 900)])
FLOOR = pchip([(-960, 208), (-880, 200), (-420, 186), (420, 200), (2500, 212), (3340, 242), (3650, 285), (4030, 312)])


def field(xa, y, z):
    y = np.abs(y)
    f_side = y - side(xa, z)
    nose = NOSE(z) + NOSE_PLAN(y)
    # the bumper falls back between the grille and the side intakes
    nose = nose + 18 * np.exp(-((y - 600) / 100) ** 2 - ((z - 420) / 150) ** 2)
    f_nose = (nose - xa) * np.interp(y, [0, 550, 800, 1000], [1, .9, .75, .4])
    low = step(z, 684, 592)
    tail = TAIL(z) - (TAIL_UP(y) * (1 - low) + TAIL_LOW(y) * low) - PLATE(z) * step(y, 640, 500)
    f_tail = (xa - tail) * np.interp(y, [0, 500, 740, 860, 1000], [1, .95, .65, .35, .25])
    top = np.where(xa < 620, bonnet(xa, y), SHELF(xa))
    top = top * (1 - step(xa, 500, 620)) + SHELF(xa) * step(xa, 500, 620)
    f_top = (z - top) * np.interp(xa, [-860, -600, -300, 0], [.75, .88, .95, 1])
    k_top = np.interp(xa, [-800, -300, 400, 700, 3000, 3600], [30, 55, 45, 16, 16, 24])
    body = smax(f_side, f_top, k_top)
    body = smax(smax(body, f_nose, 24), f_tail, 24)
    c = smax(smax(cabin(xa, y, z), f_tail, 24), 900 - z, 1)
    f = smin(body, c, 10)
    return smax(f, FLOOR(xa) - z, 14)


def gradient(p, h=0.8, f=field):
    g = np.empty_like(p)
    for i in range(3):
        a, b = p.copy(), p.copy()
        a[:, i] += h
        b[:, i] -= h
        g[:, i] = (f(*a.T) - f(*b.T)) / (2 * h)
    return g


def project(p, offset=0.0, steps=5, f=field):
    """Move points onto the surface field = offset along the gradient."""
    p = p.copy()
    for _ in range(steps):
        g = gradient(p, f=f)
        d = (f(*p.T) - offset) / np.maximum((g * g).sum(1), 0.05)
        p -= g * np.clip(d, -30, 30)[:, None]
    return p


def normals(p, f=field):
    g = gradient(p, f=f)
    return g / np.maximum(np.linalg.norm(g, axis=1), 1e-9)[:, None]


def surface_net(f, lo, hi, cell, mirror=True):
    """Quad mesh of f = 0 in a box; y runs from -hi to hi when mirrored."""
    xs = np.arange(lo[0], hi[0] + cell, cell)
    zs = np.arange(lo[2], hi[2] + cell, cell)
    n = int(np.ceil(hi[1] / cell)) + 1
    ys = (np.arange(n) + 0.5) * cell
    X, Y, Z = np.meshgrid(xs, ys, zs, indexing='ij')
    v = np.stack([f(X[i], Y[i], Z[i]) for i in range(len(xs))])
    if mirror:
        v = np.concatenate([v[:, ::-1], v], axis=1)
        ys = np.concatenate([-ys[::-1], ys])
    s = v < 0
    c = np.zeros([a - 1 for a in v.shape], np.int8)
    for i in (0, 1):
        for j in (0, 1):
            for k in (0, 1):
                c += s[i:c.shape[0] + i, j:c.shape[1] + j, k:c.shape[2] + k]
    act = (c > 0) & (c < 8)
    idx = np.full(c.shape, -1, np.int64)
    idx[act] = np.arange(act.sum())
    I, J, K = np.nonzero(act)
    p = np.zeros((len(I), 3))
    cnt = np.zeros(len(I))
    base = np.stack([I, J, K], 1).astype(float)
    for ax in range(3):
        o1, o2 = [a for a in range(3) if a != ax]
        for a in (0, 1):
            for b in (0, 1):
                off = np.zeros(3, int)
                off[o1], off[o2] = a, b
                e = off.copy()
                e[ax] = 1
                va = v[I + off[0], J + off[1], K + off[2]]
                vb = v[I + e[0], J + e[1], K + e[2]]
                hit = (va < 0) != (vb < 0)
                t = np.where(hit, va / np.where(hit, va - vb, 1), 0)
                q = base + off
                q[:, ax] += t
                p[hit] += q[hit]
                cnt[hit] += 1
    p /= cnt[:, None]
    pts = np.stack([xs[0] + p[:, 0] * cell, ys[0] + p[:, 1] * cell, zs[0] + p[:, 2] * cell], 1)
    quads = []
    for ax in range(3):
        o1, o2 = (ax + 1) % 3, (ax + 2) % 3
        sl = [slice(1, -1)] * 3
        sl[ax] = slice(0, -1)
        a = s[tuple(sl)]
        sh = list(sl)
        sh[ax] = slice(1, None)
        b = s[tuple(sh)]
        P = np.stack(np.nonzero(a != b), 1)
        for col in (o1, o2):
            P[:, col] += 1
        flip = a[a != b]
        q = []
        for d1, d2 in ((1, 1), (0, 1), (0, 0), (1, 0)):
            r = P.copy()
            r[:, o1] -= d1
            r[:, o2] -= d2
            q.append(idx[r[:, 0], r[:, 1], r[:, 2]])
        q = np.stack(q, 1)
        q[flip] = q[flip][:, ::-1]          # xa runs backwards, so faces turn over
        quads.append(q)
    return pts, np.concatenate(quads)


def body_mesh(cell=22.0):
    p, q = surface_net(field, (-1000, 0, 150), (4070, 1010, 1520), cell)
    return project(p, steps=4), q
