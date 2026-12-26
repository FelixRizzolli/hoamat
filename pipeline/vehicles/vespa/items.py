"""Small shapes used everywhere: turned parts in any direction, boxes, screws, strips on a surface, text."""
import numpy as np

import geo
import skin
from skin import smax


def unit(v):
    v = np.asarray(v, float)
    return v / np.linalg.norm(v)


def frame(axis, up=(0, 0, 1)):
    """Columns u, axis, w; u is as far as possible across up."""
    a = unit(axis)
    u = np.cross(a, up)
    u = unit(u) if np.linalg.norm(u) > 1e-3 else np.array([1., 0, 0])
    return np.stack([u, a, np.cross(u, a)], 1)


def place(m, origin, axis, up=(0, 0, 1)):
    """Move a part made around the y axis to a point and direction."""
    p, t, n = m
    R = frame(axis, up)
    return p @ R.T + np.asarray(origin, float), t, n @ R.T


def turned(profile, origin, axis, n=48, sharp=30):
    """Lathe part: (radius, height along the axis), from the outside bottom to the middle of the top."""
    return place(geo.lathe(profile, n, sharp), origin, axis)


def screw(origin, axis, r=5.0, h=3.0):
    """Round head with a small rounding."""
    return turned([(r, -1), (r, h * .35), (r * .8, h * .8), (r * .4, h), (0, h * 1.05)], origin, axis, 20, 50)


def nut(origin, axis, r=7.0, h=6.0):
    p, t, _ = geo.lathe([(r, 0), (r, h - 1), (r - 1.2, h), (0, h)], 6, 5)
    p, t, _ = place((p, t, np.zeros_like(p)), origin, axis)
    return p, outward(p, t, np.asarray(origin, float) + unit(axis) * h / 2), None


def outward(p, t, centre):
    """Wind the triangles of a convex body to look away from its centre."""
    fn = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
    turn = (fn * (p[t].mean(1) - centre)).sum(1) < 0
    return np.where(turn[:, None], t[:, ::-1], t)


def box(centre, half, axes=None, r=3.0, cell=None):
    """Box with rounded edges as an implicit body."""
    c, h = np.asarray(centre, float), np.asarray(half, float)
    A = np.eye(3) if axes is None else np.stack([unit(a) for a in axes])

    def f(x, y, z):
        d = np.stack([x - c[0], y - c[1], z - c[2]], -1) @ A.T
        q = np.abs(d) - h + r
        return np.linalg.norm(np.maximum(q, 0), axis=-1) + np.minimum(q.max(-1), 0) - r
    e = np.abs(A.T) @ h
    cell = cell or max(1.6, min(h) / 2.5)
    return geo.blob(f, c - e, c + e, cell)


def cast(origin, directions, f, reach=700.0, n=220):
    """Where rays from a point outside first meet the body f."""
    o, d = np.asarray(origin, float), np.asarray(directions, float)
    o = np.broadcast_to(o, d.shape)
    d = d / np.linalg.norm(d, axis=1)[:, None]
    t = np.linspace(0, reach, n)
    F = np.stack([f(*(o + d * v).T) for v in t], 1) < 0
    k = np.clip(np.where(F.any(1), F.argmax(1), n - 1), 1, n - 1)
    a, b = t[k - 1], t[k]
    for _ in range(20):
        m = (a + b) / 2
        s = f(*(o + d * m[:, None]).T) < 0
        a, b = np.where(s, a, m), np.where(s, m, b)
    return o + d * b[:, None]


def spline(p, n=8):
    """Smooth line through points."""
    p = np.asarray(p, float)
    q = np.concatenate([[2 * p[0] - p[1]], p, [2 * p[-1] - p[-2]]])
    out = []
    for a, b, c, d in zip(q[:-3], q[1:-2], q[2:-1], q[3:]):
        for t in np.arange(n) / n:
            out.append(.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t ** 3))
    return np.array(out + [p[-1]])


def strip(line, normals, width, height, crown=.35, base=2.0):
    """A moulding along a line on a surface: flat bottom, rounded top. Points, triangles, normals."""
    p, nn = np.asarray(line, float), np.asarray(normals, float)
    d = np.gradient(p, axis=0)
    d /= np.linalg.norm(d, axis=1)[:, None]
    s = np.cross(nn, d)
    s /= np.linalg.norm(s, axis=1)[:, None]
    w = width / 2
    prof = [(-w, -base), (-w, height * (1 - crown)), (-w * .8, height * (1 - crown * .3)), (-w * .4, height), (w * .4, height), (w * .8, height * (1 - crown * .3)), (w, height * (1 - crown)), (w, -base)]
    k = len(prof)
    P = np.stack([p + s * a + nn * b for a, b in prof], 1)
    m = len(p)
    i, j = [v.ravel() for v in np.meshgrid(np.arange(m - 1), np.arange(k), indexing='ij')]
    q = lambda a, b: a * k + b % k
    t = np.concatenate([np.stack([q(i, j), q(i + 1, j), q(i + 1, j + 1)], 1), np.stack([q(i, j), q(i + 1, j + 1), q(i, j + 1)], 1)])
    ends = [np.stack([np.zeros(k - 2, int), np.arange(1, k - 1), np.arange(2, k)], 1) + e for e in (0, (m - 1) * k)]
    P = P.reshape(-1, 3)
    mid = np.repeat(p - nn * base * .5, k, 0)
    n = P - mid
    n -= np.repeat(d, k, 0) * (n * np.repeat(d, k, 0)).sum(1)[:, None]
    n /= np.maximum(np.linalg.norm(n, axis=1), 1e-9)[:, None]
    caps = [(P[e.min():e.min() + k], np.tile(v, (k, 1)), e - e.min()) for e, v in zip(ends, (-d[0], d[-1]))]
    out_p, out_n, out_t, c = [P], [n], [t], len(P)
    for a, b, e in caps:
        out_p.append(a), out_n.append(b), out_t.append(e + c)
        c += k
    return np.concatenate(out_p), np.concatenate(out_t), np.concatenate(out_n)


def text(string, height, **k):
    """Letters as flat triangles; without Blender a row of bars stands in for them (tests only)."""
    try:
        return geo.lettering(string, height, **k)
    except ModuleNotFoundError:
        P, T = [], []
        w = height * .62
        for i, c in enumerate(string):
            if c == ' ':
                continue
            x = (i - (len(string) - 1) / 2) * w * 1.15
            j = len(P)
            P += [(x - w * .42, -height / 2), (x + w * .42, -height / 2), (x + w * .42, height / 2), (x - w * .42, height / 2)]
            T += [(j, j + 1, j + 2), (j, j + 2, j + 3)]
        return np.array(P, float), np.array(T)


def letters(string, height, origin, u, v, lift=.4, **k):
    """Text on a plane with axes u and v."""
    q, t = text(string, height, **k)
    u, v = unit(u), unit(v)
    n = np.cross(u, v)
    return np.asarray(origin, float) + q[:, :1] * u + q[:, 1:] * v + n * lift, t, np.tile(n, (len(q), 1))
