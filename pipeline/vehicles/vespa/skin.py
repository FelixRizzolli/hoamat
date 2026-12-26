"""Implicit surfaces: a body is a function f(x, y, z), negative inside. Millimetres, x forward, y left, z up."""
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


def gradient(p, f, h=0.8):
    g = np.empty_like(p)
    for i in range(3):
        a, b = p.copy(), p.copy()
        a[:, i] += h
        b[:, i] -= h
        g[:, i] = (f(*a.T) - f(*b.T)) / (2 * h)
    return g


def project(p, f, offset=0.0, steps=5):
    """Move points onto the surface field = offset along the gradient."""
    p = p.copy()
    for _ in range(steps):
        g = gradient(p, f)
        d = (f(*p.T) - offset) / np.maximum((g * g).sum(1), 0.05)
        p -= g * np.clip(d, -30, 30)[:, None]
    return p


def normals(p, f):
    g = gradient(p, f)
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
        q[flip] = q[flip][:, ::-1]
        quads.append(q)
    return pts, np.concatenate(quads)
