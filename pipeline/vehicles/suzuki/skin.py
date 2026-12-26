"""Body surface of the Samurai: flat panels, crisp folds, small radii. field(xa, y, z) is negative inside.

body: tub with wings, cowl and cabin. lid: the bonnet, a solid of its own that sits on the wings.
"""
import numpy as np


def table(points):
    x, y = np.array(points, float).T
    return lambda q: np.interp(q, x, y)


def pchip(points):
    """Smooth monotone curve through (x, value); constant beyond both ends."""
    x, y = np.array(points, float).T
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
    h = np.maximum(k - np.abs(a - b), 0) / k
    return np.maximum(a, b) + h * h * h * k / 6


def smin(a, b, k):
    return -smax(-a, -b, k)


def rmax(a, b, r):
    """Intersection of two half spaces with a round edge of radius r."""
    a, b = a + r, b + r
    return np.minimum(np.maximum(a, b), 0) + np.hypot(np.maximum(a, 0), np.maximum(b, 0)) - r


def step(x, a, b):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


WHEELBASE, AXLE_Z = 2030, 334.0


def rake(xa):
    """The folds along the side climb a little towards the back."""
    return 0.0177 * (np.clip(xa, 580, 2650) - 1040)


# half width by height: sill, lower swage, flat door, ledge under the waist, waist fold, lean of the windows
def sections(*parts):
    """Smooth curves that meet in real folds."""
    fs = [pchip(p) for p in parts]
    ends = np.array([p[-1][0] for p in parts[:-1]], float)

    def f(q):
        i = np.searchsorted(ends, q)
        r = fs[0](q)
        for k in range(1, len(fs)):
            r = np.where(i == k, fs[k](q), r)
        return r
    return f


SIDE = sections([(400, 676), (490, 682), (553, 686)], [(553, 686), (558, 683)], [(558, 683), (600, 683.5)], [(600, 683.5), (607, 690)],
                [(607, 690), (700, 691.5), (850, 691), (921, 688.5)], [(921, 688.5), (929, 679)], [(929, 679), (1000, 675), (1024, 672)],
                [(1024, 672), (1028, 667)], [(1028, 667), (1112, 652), (1250, 624.5), (1400, 594), (1500, 573.5), (1600, 552.5)])
# the wings get narrower towards the lamps
TAPER = pchip([(-470, 40), (-420, 29), (-350, 21), (-200, 13), (0, 7), (300, 2), (560, 0)])
NOSE = pchip([(560, -436), (605, -447), (655, -457), (700, -456), (800, -439), (850, -430), (885, -422)])
NOSE_PLAN = pchip([(0, 0), (347, 5), (480, 13), (593, 22), (640, 29), (700, 42)])
SHUT = table([(-450, 868), (-350, 871), (0, 893), (200, 905), (405, 917), (420, 917.5)])       # top of the wings under the bonnet
FLOOR = table([(-460, 598), (-250, 598), (-200, 500), (400, 497), (2300, 505), (2370, 600), (2700, 612)])
REAR = table([(500, 2650), (612, 2644), (949, 2624), (957, 2617), (1040, 2610), (1555, 2536), (1700, 2515)])
REAR_PLAN = pchip([(0, 0), (400, 3), (595, 10), (700, 18)])
WS0, WS_LEAN = 593.0, 0.62                                                       # windscreen plane: xa at z = 1150


def ws(z):
    return WS0 + (z - 1150) * WS_LEAN


ROOF = pchip([(700, 1541), (833, 1557), (1030, 1577), (1431, 1601), (1750, 1615), (2055, 1627), (2200, 1626), (2480, 1611), (2600, 1597)])
CROWN = pchip([(750, 17), (1000, 26), (1400, 34), (1800, 36), (2600, 34)])


def groove(xa, y):
    """Two flat channels along the roof."""
    up = lambda x, a, b: np.clip((x - a) / (b - a), 0, 1)                    # straight flanks with real folds
    a = up(np.abs(np.abs(y) - 122), 50, 42) * up(xa, 1035, 1055) * up(xa, 2440, 2425)
    return 4.5 * a


def side(xa, z):
    return SIDE(z - rake(xa)) - TAPER(xa)


def roof(xa, y):
    return ROOF(xa) + CROWN(xa) * (1 - (y / 540) ** 2) - groove(xa, y)


def walls(xa, y, z):
    """Upright faces of the tub all round."""
    f = y - side(xa, z)
    f = rmax(f, (NOSE(z) + NOSE_PLAN(y) - xa) * .98, 34)
    return rmax(f, xa - REAR(z) + REAR_PLAN(y), 72)


def tub(xa, y, z):
    f = walls(xa, y, z)
    k = np.clip((xa - 400) / 9, 0, 1)                                      # the step lies in the gap behind the bonnet
    top = SHUT(xa) * (1 - k) + cowl_top(xa, y) * k
    return smax(f, z - top, 5)


def cowl_top(xa, y):
    """Panel between bonnet and windscreen, raised in the middle like the bonnet."""
    return 1027 + (xa - 405) * .05 + 14 * step(y, 640, 440) + 16 * step(y, 452, 426)


def cabin(xa, y, z):
    f = y - side(xa, z)
    f = rmax(f, (ws(z) - xa) * .85, 30)
    f = rmax(f, xa - REAR(z) + REAR_PLAN(y), np.interp(z, [1000, 1100, 1580], [72, 72, 46]))
    f = rmax(f, (z - roof(xa, y)) * .995, np.interp(xa, [2250, 2480], [42, 18]))      # tighter lip at the back
    return np.maximum(f, 990 - z)


def field(xa, y, z):
    y = np.abs(y)
    f = np.minimum(tub(xa, y, z), cabin(xa, y, z))
    return smax(f, FLOOR(xa) - z, 5)


# ---- bonnet
LID_Y = pchip([(-410, 567), (-390, 580), (-350, 605), (-250, 632), (-100, 646), (100, 656), (405, 663.5)])
LID_EDGE = pchip([(-400, 905), (-348, 932), (-268, 953), (-85, 983), (98, 1007), (282, 1024), (410, 1031)])     # height at y = 600
LID_MID = pchip([(-410, 935), (-348, 961), (-250, 987), (-85, 1020), (68, 1042), (200, 1056), (290, 1063), (410, 1064)])
LID_NOSE = pchip([(860, -397), (884, -393), (905, -388), (930, -374), (960, -350), (1000, -300)])


def lid_step(xa):
    """The raised middle gets wider to the back."""
    return np.interp(xa, [-400, 290, 410], [338, 432, 440])


def lid_top(xa, y):
    e, m = LID_EDGE(xa), LID_MID(xa)
    outer = e + 13 * (1 - np.clip(y / 600, 0, 1.2) ** 2)
    w = lid_step(xa)
    rise = np.maximum(m - 4 * (y / 400) ** 2 - outer, 0) * step(xa, -385, -300)
    back = np.interp(xa, [285, 292, 400], [1, 1, .35])                     # and slopes down in front of the hinges
    return outer + rise * back * step(w - y, -17, 17)


def lid(xa, y, z):
    y = np.abs(y)
    f = y - LID_Y(xa) + np.maximum(z - 1000, 0) * .06
    f = rmax(f, (LID_NOSE(z) + 14 * (y / 560) ** 3 - xa) * .9, 26)
    f = rmax(f, z - lid_top(xa, y), 13)
    f = np.maximum(f, SHUT(xa) - 40 - z)                                   # runs on below and behind; shell.lid() cuts it straight
    return np.maximum(f, xa - 450)


def gradient(p, h=0.6, f=field):
    g = np.empty_like(p)
    for i in range(3):
        a, b = p.copy(), p.copy()
        a[:, i] += h
        b[:, i] -= h
        g[:, i] = (f(*a.T) - f(*b.T)) / (2 * h)
    return g


def project(p, offset=0.0, steps=5, f=field):
    """Move points onto the surface f = offset along the gradient."""
    p = p.copy()
    for _ in range(steps):
        g = gradient(p, f=f)
        d = (f(*p.T) - offset) / np.maximum((g * g).sum(1), 0.05)
        p -= g * np.clip(d, -30, 30)[:, None]
    return p


def normals(p, f=field, h=0.6):
    g = gradient(p, h, f)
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


def body_mesh(cell=24.0, f=field, lo=(-500, 0, 470), hi=(2700, 720, 1700)):
    p, q = surface_net(f, lo, hi, cell)
    return project(p, steps=4, f=f), q
