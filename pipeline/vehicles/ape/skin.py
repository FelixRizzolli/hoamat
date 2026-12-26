"""Cab of the Ape 50 (E4, 2018) as one smooth implicit solid, plus the tools that work on such solids.

Millimetres in the body frame: x forward (0 = middle of the vehicle), y left, z up from the ground,
before the light forward rake of the empty vehicle (see build.world). field(x, y, z) < 0 is inside.
Numbers come from four press photos measured together (cameras and points solved in one go).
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
    h = np.maximum(k - np.abs(a - b), 0) / k
    return np.maximum(a, b) + h * h * h * k / 6


def smin(a, b, k):
    return -smax(-a, -b, k)


def step(x, a, b):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * t * (t * (6 * t - 15) + 10)


BELT = 815.0                                       # pressed crease around the whole cab
Y_BELT = pchip([(100, 497), (290, 496), (600, 487), (870, 477), (960, 472), (1300, 440)])
Y_TOP = pchip([(100, 421), (290, 419), (600, 404), (870, 398), (1300, 380)])       # at z = 1510
Y_LOW = pchip([(100, 488), (290, 486), (600, 471), (870, 445), (960, 436), (1300, 400)])   # at z = 250
REAR, REAR_Y, CHAMFER = 108.0, 306.0, 218.0


def side(x, z):
    b = Y_BELT(x)
    up = b - (z - BELT) * (b - Y_TOP(x)) / 695
    t = np.clip((BELT - z) / 565, 0, 1.2)
    low = b - (b - Y_LOW(x)) * (.35 * t + .65 * t * t)
    return smin(up, low, 14)


FRONT_LOW = pchip([(200, 1150), (300, 1172), (400, 1190), (600, 1212), (700, 1219), (815, 1225)])
DROP = pchip([(-70, 3), (0, 0), (70, 3), (138, 12), (200, 23), (257, 37), (300, 53), (347, 79), (385, 102), (419, 130), (460, 195), (520, 330)])


def nose(y, z):
    up = 1159 + (910 - z) * .680
    x0 = smin(up, FRONT_LOW(np.minimum(z, 815)) + np.maximum(z - 815, 0) * .02, 16)
    return x0 - DROP(y * (1 + .05 * step(z, 1050, 1500)))


BOTTOM = pchip([(100, 244), (860, 240), (900, 243), (1000, 283), (1080, 318), (1163, 345), (1260, 372)])


def wheelbox(x, y, z):
    """Housing of the front wheel, open to the front and below."""
    back = 800 + np.maximum(z - 240, 0) * .28
    f = smax(y - (205 - 50 * step(x, 1000, 820)), z - 505 + np.maximum(980 - x, 0) * .55, 60)
    return smax(f, back - x, 60)


RIBS = [(1150, 1186), (1095, 1129), (1038, 1071), (945, 1003), (851, 912)]          # raised bands in the rear wall


def d_ribs(x, y, z):
    d = np.full_like(x, 99.)
    for a, b in RIBS:
        d = np.minimum(d, np.maximum(np.maximum(np.abs(y) - 250, np.abs(z - (a + b) / 2) - (b - a) / 2), x - 120))
    return d


d_chamfer = lambda x, y, z: np.maximum(np.maximum(np.abs(x - 173) - 26, np.abs(z - 880) - 575), 300 - np.abs(y))
d_door = lambda x, y, z: np.maximum(np.maximum(np.maximum(319 + (z - 420) * .012 - x, x - 818), 418 - z), 380 - np.abs(y))
d_hood = lambda x, y, z: np.maximum(z - 996, 900 - x)


def press(x, y, z):
    """Pressed shapes in the sheet metal, positive = towards the inside."""
    d = -4.5 * step(d_ribs(x, y, z), 5, -5) + 5 * step(d_chamfer(x, y, z), 5, -5)
    d = d - 1.6 * step(d_door(x, y, z), 2.5, -2.5) * step(z, 1010, 960)
    a = np.abs(y)
    return d + 2.6 * step(d_hood(x, y, z), 4, -4) * step(z, 880, 965) * step(a, 125, 150) * step(a, 335, 300)


def field(x, y, z, pressed=True):
    y = np.abs(y)
    fs = y - side(x, z)
    slant = np.interp(z, [780, 850], [1.0, .827])
    ff = (x - nose(y, z)) * slant * np.interp(y, [0, 300, 420, 500], [1, .93, .75, .5])
    f = smax(fs, ff, 46)
    ys = side(np.full_like(x, CHAMFER), z)
    dx, dy = CHAMFER - REAR, ys - REAR_Y
    l = np.hypot(dx, dy)
    fc = ((y - REAR_Y) * dx - (x - REAR) * dy) / l
    f = smax(f, fc, 22)
    f = smax(f, REAR - x, 26)
    f = smax(f, BOTTOM(x) - z, 14)
    f = smax(f, z - 1560, 5)
    f = smax(f, -wheelbox(x, y, z), 26)
    return f + press(x, y, z) if pressed else f


FASCIA_X = pchip([(600, 1255), (640, 1259), (726, 1262), (792, 1256), (820, 1250)])
FASCIA_DROP = pchip([(-80, 6), (0, 0), (80, 6), (146, 22), (220, 45), (298, 70), (360, 91), (401, 110), (440, 150), (470, 205), (500, 330)])


def fascia(x, y, z):
    """Outer face of the black lamp surround, a separate moulding in front of the cab."""
    y = np.abs(y)
    ff = (x - FASCIA_X(z) + FASCIA_DROP(y)) * np.interp(y, [0, 300, 420, 500], [1, .93, .75, .5])
    return smax(y - side(x, z) - 9, ff, 40)


COWL_X = pchip([(380, 1331), (392, 1329), (455, 1311), (510, 1269), (560, 1239), (585, 1226), (615, 1208)])


def cowl(x, y, z):
    """Black plastic nose over the front wheel; it is screwed to the cab and does not steer."""
    y = np.abs(y)
    ff = (x - COWL_X(z) + 6 * (y / 200) ** 2) * .86
    fs = (y - (904 - .522 * x - .039 * z)) * .88
    f = smax(fs, (z - 606 + .10 * (x - 1200)) * .98, 85)         # round upper corners
    f = smax(ff, f, 24)
    return smax(f, 372 - (1330 - x) * .27 - z, 3)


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


def normals(p, f=field, h=0.8):
    g = gradient(p, h, f)
    return g / np.maximum(np.linalg.norm(g, axis=1), 1e-9)[:, None]


def cast(o, d, lo, hi, f=field, n=400):
    """First hit of rays o + t d with the solid, t between lo and hi."""
    t = np.linspace(lo, hi, n)
    F = np.stack([f(*(o + d * v).T) for v in t], 1)
    neg = F < 0
    k = np.where(neg.any(1), neg.argmax(1), np.abs(F).argmin(1))
    k = np.clip(k, 1, n - 1)
    a, b = t[k - 1], t[k]
    for _ in range(24):
        m = (a + b) / 2
        s = f(*(o + d * m[:, None]).T) < 0
        b, a = np.where(s, m, b), np.where(s, a, m)
    return o + d * ((a + b) / 2)[:, None], neg.any(1)


def surface_net(f, lo, hi, cell):
    """Quad mesh of f = 0 in a box."""
    ax = [np.arange(lo[i], hi[i] + cell, cell) for i in range(3)]
    X, Y, Z = np.meshgrid(*ax, indexing='ij')
    v = np.stack([f(X[i], Y[i], Z[i]) for i in range(len(ax[0]))])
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
    p, cnt = np.zeros((len(I), 3)), np.zeros(len(I))
    base = np.stack([I, J, K], 1).astype(float)
    for a0 in range(3):
        o1, o2 = [a for a in range(3) if a != a0]
        for a in (0, 1):
            for b in (0, 1):
                off = np.zeros(3, int)
                off[o1], off[o2] = a, b
                e = off.copy()
                e[a0] = 1
                va, vb = v[I + off[0], J + off[1], K + off[2]], v[I + e[0], J + e[1], K + e[2]]
                hit = (va < 0) != (vb < 0)
                t = np.where(hit, va / np.where(hit, va - vb, 1), 0)
                q = base + off
                q[:, a0] += t
                p[hit] += q[hit]
                cnt[hit] += 1
    p /= cnt[:, None]
    pts = np.stack([ax[i][0] + p[:, i] * cell for i in range(3)], 1)
    quads = []
    for a0 in range(3):
        o1, o2 = (a0 + 1) % 3, (a0 + 2) % 3
        sl = [slice(1, -1)] * 3
        sl[a0] = slice(0, -1)
        a = s[tuple(sl)]
        sh = list(sl)
        sh[a0] = slice(1, None)
        b = s[tuple(sh)]
        P = np.stack(np.nonzero(a != b), 1)
        P[:, o1] += 1
        P[:, o2] += 1
        flip = ~a[a != b]
        q = []
        for d1, d2 in ((1, 1), (0, 1), (0, 0), (1, 0)):
            r = P.copy()
            r[:, o1] -= d1
            r[:, o2] -= d2
            q.append(idx[r[:, 0], r[:, 1], r[:, 2]])
        q = np.stack(q, 1)
        q[flip] = q[flip][:, ::-1]
        quads.append(q)
    return pts, np.concatenate(quads)
