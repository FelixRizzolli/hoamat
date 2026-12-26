"""Small geometry toolbox: outlines, dropping them on the body surface, cutting the body mesh."""
import os

import numpy as np

import skin


# ---- 2D outlines
def arr(p):
    return np.asarray(p, float)


def smooth(poly, radius=6.0, n=4, closed=True, sharp=20):
    """Round the corners of an outline with small arcs."""
    p = arr(poly)
    out = []
    m = len(p)
    for i in range(m):
        if not closed and i in (0, m - 1):
            out.append(p[i])
            continue
        a, b, c = p[i - 1], p[i], p[(i + 1) % m]
        u, v = a - b, c - b
        lu, lv = np.hypot(*u), np.hypot(*v)
        if lu < 1e-6 or lv < 1e-6:
            continue
        ang = np.degrees(np.arccos(np.clip(-(u @ v) / lu / lv, -1, 1)))
        if ang < sharp:
            out.append(b)
            continue
        d = min(radius, lu * .45, lv * .45)
        s, e = b + u / lu * d, b + v / lv * d
        for t in np.linspace(0, 1, n + 1):
            out.append((1 - t) ** 2 * s + 2 * t * (1 - t) * b + t * t * e)
    return np.array(out)


def resample(poly, step, closed=True):
    """Insert points so that no side is longer than step."""
    p = arr(poly)
    q = np.roll(p, -1, 0) if closed else p[1:]
    out = []
    for a, b in zip(p, q):
        n = max(1, int(np.ceil(np.hypot(*(b - a)) / step)))
        out += [a + (b - a) * k / n for k in range(n)]
    if not closed:
        out.append(p[-1])
    return np.array(out)


def area(p):
    x, y = arr(p).T
    return 0.5 * np.sum(x * np.roll(y, -1) - np.roll(x, -1) * y)


def inset(poly, d):
    """Offset a closed outline inwards by d."""
    p = arr(poly)
    if area(p) < 0:
        p = p[::-1]
    e = np.roll(p, -1, 0) - p
    l = np.maximum(np.hypot(*e.T), 1e-9)
    n = np.stack([-e[:, 1], e[:, 0]], 1) / l[:, None]
    n0 = np.roll(n, 1, 0)
    k = np.maximum(1 + (n * n0).sum(1), 0.35)
    return p + (n + n0) / k[:, None] * d


def clean(poly, eps=0.4):
    p = arr(poly)
    keep = np.hypot(*(p - np.roll(p, 1, 0)).T) > eps
    return p[keep]


def distance(poly, q, closed=True):
    p = arr(poly)
    a, b = (p, np.roll(p, -1, 0)) if closed else (p[:-1], p[1:])
    d = np.full(len(q), 1e18)
    for u, v in zip(a, b):
        e = v - u
        t = np.clip(((q - u) @ e) / max(e @ e, 1e-12), 0, 1)
        r = q - u - t[:, None] * e
        d = np.minimum(d, (r * r).sum(1))
    return np.sqrt(d)


def inside(poly, q):
    p = arr(poly)
    c = np.zeros(len(q), bool)
    for u, v in zip(p, np.roll(p, -1, 0)):
        if u[1] == v[1]:
            continue
        m = (u[1] > q[:, 1]) != (v[1] > q[:, 1])
        c ^= m & (q[:, 0] < (v[0] - u[0]) * (q[:, 1] - u[1]) / (v[1] - u[1]) + u[0])
    return c


def sdf(poly, q, reach=120.0):
    """Signed distance to a closed outline, negative inside; exact only near the outline."""
    q = arr(q)
    p = arr(poly)
    d = np.full(len(q), float(reach))
    near = np.all((q > p.min(0) - reach) & (q < p.max(0) + reach), 1)
    if near.any():
        s = distance(p, q[near])
        d[near] = np.minimum(np.where(inside(p, q[near]), -s, s), reach)
    return d


def line(poly, q, reach=60.0):
    """Distance to an open line."""
    q, p = arr(q), arr(poly)
    d = np.full(len(q), float(reach))
    near = np.all((q > p.min(0) - reach) & (q < p.max(0) + reach), 1)
    if near.any():
        d[near] = np.minimum(distance(p, q[near], False), reach)
    return d


# ---- dropping plane points on the surface
AXES = {'front': (0, (1, 2), 1), 'rear': (0, (1, 2), -1), 'side': (1, (0, 2), -1), 'top': (2, (0, 1), -1)}


def drop(view, pts, lo=None, hi=None, f=skin.field):
    """3D points where the view rays of the 2D points meet the surface from outside."""
    ax, (i, j), sign = AXES[view]
    pts = arr(pts)
    lo = {'front': -520, 'rear': 1500, 'side': 0, 'top': 300}[view] if lo is None else lo
    hi = {'front': 1500, 'rear': 2720, 'side': 760, 'top': 1700}[view] if hi is None else hi
    n = 120
    t = np.linspace(lo, hi, n) if sign > 0 else np.linspace(hi, lo, n)
    P = np.zeros((len(pts), 3))
    P[:, i], P[:, j] = pts[:, 0], pts[:, 1]

    def at(v):
        q = P.copy()
        q[:, ax] = v
        return q
    F = np.stack([f(*at(np.full(len(pts), v)).T) for v in t], 1)
    neg = F < 0
    k = np.where(neg.any(1), neg.argmax(1), np.abs(F).argmin(1))
    k = np.clip(k, 1, n - 1)
    a, b = t[k - 1], t[k]
    for _ in range(22):
        m = (a + b) / 2
        s = f(*at(m).T) < 0
        b, a = np.where(s, m, b), np.where(s, a, m)
    return at((a + b) / 2)


# ---- mesh cutting
class Mesh:
    def __init__(self, p, t):
        self.p, self.t = arr(p), np.asarray(t, np.int64)

    def take(self, mask):
        t = self.t[mask]
        used, inv = np.unique(t, return_inverse=True)
        return Mesh(self.p[used], inv.reshape(-1, 3))

    def _cut_edges(self, mark, point):
        """Insert points on marked edges; mark(e) -> bool, point(e) -> positions; e is (n, 2)."""
        t = self.t
        e = np.sort(np.concatenate([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]]), 1)
        u, inv = np.unique(e, axis=0, return_inverse=True)
        inv = inv.reshape(-1)
        m = mark(u)
        if not m.any():
            return None
        new = np.full(len(u), -1, np.int64)
        new[m] = len(self.p) + np.arange(m.sum())
        q = point(u[m])
        self.p = np.concatenate([self.p, q])
        n = len(t)
        M = np.stack([new[inv[:n]], new[inv[n:2 * n]], new[inv[2 * n:]]], 1)      # on ab, bc, ca
        cnt = (M >= 0).sum(1)
        out, src = [t[cnt == 0]], [np.nonzero(cnt == 0)[0]]

        def rot(rows, first):
            r = (np.arange(3)[None] + first[:, None]) % 3
            return np.take_along_axis(t[rows], r, 1), np.take_along_axis(M[rows], r, 1)
        r = np.nonzero(cnt == 1)[0]
        if len(r):
            v, w = rot(r, (M[r] >= 0).argmax(1))
            out += [np.stack([v[:, 0], w[:, 0], v[:, 2]], 1), np.stack([w[:, 0], v[:, 1], v[:, 2]], 1)]
            src += [r, r]
        r = np.nonzero(cnt == 2)[0]
        if len(r):
            v, w = rot(r, ((M[r] < 0).argmax(1) + 1) % 3)       # points on ab and bc, none on ca
            out.append(np.stack([w[:, 0], v[:, 1], w[:, 1]], 1))
            d1 = np.linalg.norm(self.p[v[:, 0]] - self.p[w[:, 1]], axis=1)
            d2 = np.linalg.norm(self.p[w[:, 0]] - self.p[v[:, 2]], axis=1)
            s = (d1 < d2)[:, None]
            out.append(np.where(s, np.stack([v[:, 0], w[:, 0], w[:, 1]], 1), np.stack([v[:, 0], w[:, 0], v[:, 2]], 1)))
            out.append(np.where(s, np.stack([v[:, 0], w[:, 1], v[:, 2]], 1), np.stack([w[:, 0], w[:, 1], v[:, 2]], 1)))
            src += [r, r, r]
        r = np.nonzero(cnt == 3)[0]
        if len(r):
            v, w = t[r], M[r]
            out += [np.stack([v[:, 0], w[:, 0], w[:, 2]], 1), np.stack([w[:, 0], v[:, 1], w[:, 1]], 1),
                    np.stack([w[:, 2], w[:, 1], v[:, 2]], 1), w]
            src += [r] * 4
        self.t = np.concatenate(out)
        return np.concatenate(src)

    def refine(self, test, project=None, rounds=8):
        """Halve the edges for which test(a, b, length) holds, and again until none is left."""
        for _ in range(rounds):
            def mark(e):
                a, b = self.p[e[:, 0]], self.p[e[:, 1]]
                return test(a, b, np.linalg.norm(a - b, axis=1))

            def point(e):
                q = (self.p[e[:, 0]] + self.p[e[:, 1]]) / 2
                return project(q) if project else q
            if self._cut_edges(mark, point) is None:
                break
        return self

    def split(self, s, tol=0.25):
        """Cut along the zero line of the function s(points); returns the triangles with s < 0."""
        v = s(self.p)
        v = np.where(np.abs(v) < tol, 0, v)

        def mark(e):
            return v[e[:, 0]] * v[e[:, 1]] < 0

        def point(e):
            a, b = v[e[:, 0]], v[e[:, 1]]
            k = (a / (a - b))[:, None]
            return self.p[e[:, 0]] * (1 - k) + self.p[e[:, 1]] * k
        self._cut_edges(mark, point)
        v = np.concatenate([v, np.zeros(len(self.p) - len(v))])
        w = v[self.t]
        k = np.abs(w).argmax(1)
        d = w[np.arange(len(w)), k]
        flat = d == 0
        if flat.any():
            d[flat] = s(self.p[self.t[flat]].mean(1))
        return d < 0

    def flip(self, rounds=6):
        """Swap the diagonal of two neighbours where that avoids long thin triangles."""
        for _ in range(rounds):
            t, n = self.t, len(self.t)
            e = np.concatenate([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]])
            opp = np.concatenate([t[:, 2], t[:, 0], t[:, 1]])
            tri = np.tile(np.arange(n), 3)
            key = np.sort(e, 1) @ np.array([len(self.p), 1])
            o = np.argsort(key, kind='stable')
            i = np.nonzero(key[o][1:] == key[o][:-1])[0]
            i, j = o[i], o[i + 1]
            a, b, c, d = e[i, 0], e[i, 1], opp[i], opp[j]            # triangles abc and bad
            P = self.p

            def angle(q, u, v):
                u, v = P[u] - P[q], P[v] - P[q]
                return np.arctan2(np.linalg.norm(np.cross(u, v), axis=1), (u * v).sum(1))

            def normal(u, v, w):
                k = np.cross(P[v] - P[u], P[w] - P[u])
                return k / np.maximum(np.linalg.norm(k, axis=1), 1e-9)[:, None]
            gain = angle(c, a, b) + angle(d, a, b) - np.pi
            n1, n2 = normal(a, b, c), normal(b, a, d)
            m1, m2 = normal(a, d, c), normal(d, b, c)
            ok = (gain > .05) & ((n1 * n2).sum(1) > .94) & ((m1 * m2).sum(1) > .94) & ((n1 * m1).sum(1) > .9) & ((n1 * m2).sum(1) > .9)
            k = np.nonzero(ok)[0]
            if not len(k):
                break
            k = k[np.argsort(-gain[k])]
            rank = np.full(n, len(k))                                # every triangle takes part once
            np.minimum.at(rank, tri[i[k]], np.arange(len(k)))
            np.minimum.at(rank, tri[j[k]], np.arange(len(k)))
            r = np.arange(len(k))
            k = k[(rank[tri[i[k]]] == r) & (rank[tri[j[k]]] == r)]
            t = t.copy()
            t[tri[i[k]]] = np.stack([a[k], d[k], c[k]], 1)
            t[tri[j[k]]] = np.stack([d[k], b[k], c[k]], 1)
            self.t = t
        return self

    def relax(self, project, rounds=3, k=.6):
        """Even out the triangles: move points towards their neighbours along the surface."""
        for _ in range(rounds):
            self.flip()
            t, n = self.t, len(self.p)
            e = np.concatenate([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]])
            s, c = np.zeros((n, 3)), np.zeros(n)
            np.add.at(s, e[:, 0], self.p[e[:, 1]])
            np.add.at(c, e[:, 0], 1)
            fixed = np.zeros(n, bool)
            fixed[self.border().ravel()] = True
            q = self.p + k * (s / np.maximum(c, 1)[:, None] - self.p)
            free = ~fixed
            self.p[free] = project(q[free])
        return self.flip()

    def border(self):
        """Directed edges with a triangle on one side only."""
        t = self.t
        e = np.concatenate([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]])
        n = len(self.p)
        key, back = e[:, 0] * n + e[:, 1], e[:, 1] * n + e[:, 0]
        return e[~np.isin(key, back)]




def side_of(poly, q, reach=60.0):
    """Distance to an open line with a sign for the side of the line."""
    q, p = arr(q), arr(poly)
    d = np.full(len(q), float(reach))
    near = np.nonzero(np.all((q > p.min(0) - reach) & (q < p.max(0) + reach), 1))[0]
    if not len(near):
        return d
    w = q[near]
    best, sign = np.full(len(w), 1e18), np.ones(len(w))
    for u, v in zip(p[:-1], p[1:]):
        e = v - u
        t = np.clip(((w - u) @ e) / max(e @ e, 1e-12), 0, 1)
        r = w - u - t[:, None] * e
        k = (r * r).sum(1)
        c = e[0] * (w - u)[:, 1] - e[1] * (w - u)[:, 0]
        m = k < best
        best = np.where(m, k, best)
        sign = np.where(m, np.sign(c) + (c == 0), sign)
    d[near] = np.minimum(np.sqrt(best), reach) * sign
    return d


# ---- flat shapes with thickness
def triangulate(outer, holes=(), grid=0):
    """Triangles of an outline with holes; grid adds inner points so that it can follow a curve."""
    from mathutils import Vector
    from mathutils.geometry import delaunay_2d_cdt
    loops = [clean(outer, .05)] + [clean(h, .05) for h in holes]
    pts, edges, k = [], [], 0
    for l in loops:
        pts.append(l)
        n = len(l)
        edges += [(k + i, k + (i + 1) % n) for i in range(n)]
        k += n
    if grid:
        lo, hi = loops[0].min(0), loops[0].max(0)
        g = np.stack(np.meshgrid(np.arange(lo[0] + grid / 2, hi[0], grid), np.arange(lo[1] + grid / 2, hi[1], grid)), -1).reshape(-1, 2)
        g = g[inside(loops[0], g)]
        for l in loops:
            if len(g):
                g = g[distance(l, g) > grid * .4]
        for h in loops[1:]:
            if len(g):
                g = g[~inside(h, g)]
        pts.append(g)
    v, _, f, *_ = delaunay_2d_cdt([Vector(p) for p in np.concatenate(pts)], edges, [], 0, 1e-4)
    v = np.array([tuple(p) for p in v])
    t = np.array([tuple(x) for x in f], np.int64).reshape(-1, 3)
    c = v[t].mean(1)
    ok = inside(loops[0], c)
    for h in loops[1:]:
        ok &= ~inside(h, c)
    return v, t[ok], loops


def plate(outer, surf, holes=(), offset=0.0, depth=10.0, bevel=0.0, grid=0, step=0, taper=0.0):
    """A shape cut out of sheet. surf(points) gives positions, normals and the outward axis.

    Returns points, triangles and normals. Holes may widen towards the front with bevel.
    """
    outer = arr(outer) if area(outer) > 0 else arr(outer)[::-1]
    holes = [arr(h) if area(h) > 0 else arr(h)[::-1] for h in holes]
    if step:
        outer = resample(outer, step)
    face = inset(outer, bevel) if bevel else outer
    hface = [inset(h, -bevel) if bevel else h for h in holes]
    v, t, _ = triangulate(face, hface, grid)
    p, n, ax = surf(v)
    P, T, N, k = [p + ax * offset], [t], [n], len(p)

    def wall(As, Bs, da, db, sharp):
        """Walls between pairs of loops, all in one go because surf is slow to call."""
        nonlocal k
        S0, S1, A2, B2 = [], [], [], []
        for a, b in zip(As, Bs):
            a2 = np.roll(a, -1, 0)
            e = a2 - a
            o = np.stack([e[:, 1], -e[:, 0]], 1)
            o /= np.maximum(np.hypot(*o.T), 1e-9)[:, None]
            prev, nxt = np.roll(o, 1, 0), np.roll(o, -1, 0)
            s0 = np.where(((o * prev).sum(1) > .75)[:, None], o + prev, o)
            s1 = np.where(((o * nxt).sum(1) > .75)[:, None], o + nxt, o)
            S0.append(s0 / np.maximum(np.hypot(*s0.T), 1e-9)[:, None])
            S1.append(s1 / np.maximum(np.hypot(*s1.T), 1e-9)[:, None])
            A2.append(a2)
            B2.append(np.roll(b, -1, 0))
        a, b, a2, b2, s0, s1 = (np.concatenate(z) for z in (As, Bs, A2, B2, S0, S1))
        m = len(a)
        q = np.concatenate([a, a2, b2, b])
        w = np.concatenate([s0, s1, s1, s0])
        d = np.repeat([da, da, db, db], m)[:, None]
        x, nn, axx = surf(np.concatenate([q, q + w * .5]))
        x, x1, nn, axx = x[:4 * m], x[4 * m:], nn[:4 * m], axx[:4 * m]
        flat = x1 - x
        flat -= axx * (flat * axx).sum(1)[:, None]
        flat /= np.maximum(np.linalg.norm(flat, axis=1), 1e-9)[:, None]
        w = flat + nn * sharp
        i = np.arange(m) + k
        P.append(x + axx * d)
        N.append(w / np.linalg.norm(w, axis=1)[:, None])
        T.append(np.concatenate([np.stack([i, i + m, i + 2 * m], 1), np.stack([i, i + 2 * m, i + 3 * m], 1)]))
        k += 4 * m
    back = lambda ls: [l[::-1] for l in ls]
    if bevel:
        wall([face] + back(hface), [outer] + back(holes), offset, offset - bevel, 1.0)
    if depth > bevel:
        inner = [inset(h, taper) if taper else h for h in holes]
        wall([outer] + back(holes), [outer] + back(inner), offset - bevel, offset - depth, 0.0)
    return np.concatenate(P), np.concatenate(T), np.concatenate(N)


def mesh_normals(p, t):
    fn = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
    n = np.zeros_like(p)
    for i in range(3):
        np.add.at(n, t[:, i], fn)
    return n / np.maximum(np.linalg.norm(n, axis=1), 1e-9)[:, None]


def on_skin(view, f=skin.field, lo=None, hi=None, square=False):
    """surf for plate: follows the body as seen in that view; square moves along the skin's normal."""
    ax, _, sign = AXES[view]
    a = np.zeros(3)
    a[ax] = -sign

    def surf(q):
        p = drop(view, q, lo, hi, f)
        n = skin.normals(p, f)
        return p, n, n if square else np.tile(a, (len(p), 1))
    return surf


def on_plane(origin, u, v):
    """surf for plate: a flat sheet with axes u and v."""
    o, u, v = arr(origin), arr(u), arr(v)
    n = np.cross(u, v)
    n /= np.linalg.norm(n)

    def surf(q):
        k = np.tile(n, (len(q), 1))
        return o + q[:, :1] * u + q[:, 1:] * v, k, k
    return surf


def blob(f, lo, hi, cell, steps=3, relax=0):
    """Mesh of an implicit body in a box; relax smooths bodies whose field has kinks inside."""
    lo, hi = arr(lo) - cell * 1.5, arr(hi) + cell * 1.5

    def g(x, y, z):
        return f(x, y + lo[1], z)
    p, q = skin.surface_net(g, (lo[0], 0, lo[2]), (hi[0], hi[1] - lo[1], hi[2]), cell, mirror=False)
    p[:, 1] += lo[1]
    t = np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]])
    if not relax:
        p = skin.project(p, steps=steps, f=f)
        return p, t, skin.normals(p, f)
    e = np.concatenate([q[:, [0, 1]], q[:, [1, 2]], q[:, [2, 3]], q[:, [3, 0]]])
    e = np.concatenate([e, e[:, ::-1]])
    cnt = np.maximum(np.bincount(e[:, 0], minlength=len(p)), 1)[:, None]

    def mean(v):
        s = np.zeros_like(v)
        np.add.at(s, e[:, 0], v[e[:, 1]])
        return s / cnt
    for _ in range(relax):                              # Taubin: smooth without shrinking
        p = p + .5 * (mean(p) - p)
        p = p - .52 * (mean(p) - p)
    fn = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
    n = np.zeros_like(p)
    for i in range(3):
        np.add.at(n, t[:, i], fn)
    for _ in range(2):
        n = n + mean(n)
    n /= np.maximum(np.linalg.norm(n, axis=1), 1e-9)[:, None]
    out = f(*(p + n * 2).T).mean() > f(*(p - n * 2).T).mean()
    return p, t, n if out else -n


def tube(path, radius, n=10, closed=False, flat=1.0, up=(0, 0, 1)):
    """Round bar along a path; radius may vary per point; flat squeezes it along up."""
    p = arr(path)
    m = len(p)
    r = np.broadcast_to(radius, (m,)).astype(float)
    d = np.roll(p, -1, 0) - np.roll(p, 1, 0)
    if not closed:
        d[0], d[-1] = p[1] - p[0], p[-1] - p[-2]
    d /= np.maximum(np.linalg.norm(d, axis=1), 1e-9)[:, None]
    s = np.cross(d, up)
    s /= np.maximum(np.linalg.norm(s, axis=1), 1e-9)[:, None]
    w = np.cross(s, d)
    a = np.linspace(0, 2 * np.pi, n, endpoint=False)
    N = np.cos(a)[None, :, None] * s[:, None] + np.sin(a)[None, :, None] * w[:, None]
    P = p[:, None] + (np.cos(a)[None, :, None] * s[:, None] + flat * np.sin(a)[None, :, None] * w[:, None]) * r[:, None, None]
    i, j = np.meshgrid(np.arange(m if closed else m - 1), np.arange(n), indexing='ij')
    i, j = i.ravel(), j.ravel()
    q = lambda x, y: (x % m) * n + y % n
    t = np.concatenate([np.stack([q(i, j), q(i + 1, j), q(i + 1, j + 1)], 1), np.stack([q(i, j), q(i + 1, j + 1), q(i, j + 1)], 1)])
    P, N = P.reshape(-1, 3), N.reshape(-1, 3)
    if not closed:
        k = len(P)
        for e, sg in ((0, -1), (m - 1, 1)):
            ring = P[e * n:e * n + n]
            t = np.concatenate([t, np.stack([np.full(n - 2, k), k + np.arange(1, n - 1), k + np.arange(2, n)], 1)])
            P, N = np.concatenate([P, ring]), np.concatenate([N, np.tile(d[e] * sg, (n, 1))])
            k += n
    return P, t, N


def lathe(profile, n=96, sharp=30):
    """Turn a (radius, axial) line around the y axis. Returns points, triangles, normals."""
    q = arr(profile)
    e = np.diff(q, axis=0)
    e /= np.maximum(np.hypot(*e.T), 1e-9)[:, None]
    nn = np.stack([e[:, 1], -e[:, 0]], 1)
    P, T, N, k = [], [], [], 0
    a = np.linspace(0, 2 * np.pi, n + 1)
    c, s = np.cos(a), np.sin(a)
    for i in range(len(e)):
        n0 = nn[i] + nn[i - 1] if i and nn[i] @ nn[i - 1] > np.cos(np.radians(sharp)) else nn[i]
        n1 = nn[i] + nn[i + 1] if i + 1 < len(e) and nn[i] @ nn[i + 1] > np.cos(np.radians(sharp)) else nn[i]
        for (r, y), m in ((q[i], n0), (q[i + 1], n1)):
            m = m / np.hypot(*m)
            P.append(np.stack([r * c, np.full(n + 1, y), r * s], 1))
            N.append(np.stack([m[0] * c, np.full(n + 1, m[1]), m[0] * s], 1))
        j = np.arange(n) + k
        T.append(np.concatenate([np.stack([j, j + 1, j + n + 2], 1), np.stack([j, j + n + 2, j + n + 1], 1)]))
        k += 2 * (n + 1)
    return np.concatenate(P), np.concatenate(T), np.concatenate(N)


def sheet(origin, u, v):
    """surf for plate: flat sheet that reads correctly with u to the right (the design frame is left-handed)."""
    f = on_plane(origin, u, v)

    def surf(q):
        p, n, a = f(q)
        return p, -n, -a
    return surf


# ---- letters drawn with a broad pen: lines per letter in units of the letter height
STROKES = {
    'S': (1.2, [[(1.17, .87), (.13, .87), (.13, .5), (1.07, .5), (1.07, .13), (.02, .13)]]),
    'U': (1.2, [[(.14, 1), (.14, .13), (1.06, .13), (1.06, 1)]]), 'Z': (1.2, [[(.02, .87), (1.0, .87), (.2, .13), (1.18, .13)]]),
    'K': (1.2, [[(.14, 0), (.14, 1)], [(.2, .5), (.62, .5)], [(.5, .42), (1.05, 1)], [(.5, .58), (1.05, 0)]]), 'I': (.28, [[(.14, 0), (.14, 1)]]),
    'J': (1.1, [[(.96, 1), (.96, .13), (.14, .13), (.14, .42)]]), 'X': (1.15, [[(.12, 1), (1.03, 0)], [(1.03, 1), (.12, 0)]]),
    'P': (1.15, [[(.14, 0), (.14, .87), (1.0, .87), (1.0, .42), (.27, .42)]]), 'E': (1.1, [[(1.08, .87), (.14, .87), (.14, .13), (1.08, .13)], [(.2, .5), (1.0, .5)]]),
    'D': (1.15, [[(.14, .3), (.14, .87), (.75, .87), (1.01, .65), (1.01, .35), (.75, .13), (.14, .13), (.14, .3)]]),
    'A': (1.2, [[(.12, 0), (.6, .93), (1.08, 0)], [(.3, .3), (.9, .3)]]), 'M': (1.4, [[(.14, 0), (.14, .9), (.7, .25), (1.26, .9), (1.26, 0)]]),
    'R': (1.15, [[(.14, 0), (.14, .87), (1.0, .87), (1.0, .45), (.27, .45)], [(.6, .45), (1.03, 0)]]), 'L': (1.0, [[(.14, 1), (.14, .13), (1.0, .13)]]),
    'T': (1.1, [[(0, .87), (1.1, .87)], [(.55, .85), (.55, 0)]]), 'N': (1.2, [[(.14, 0), (.14, .9), (1.06, .1), (1.06, 1)]]),
    'O': (1.2, [[(.14, .4), (.14, .87), (1.06, .87), (1.06, .13), (.14, .13), (.14, .4)]]), 'H': (1.2, [[(.14, 0), (.14, 1)], [(1.06, 0), (1.06, 1)], [(.2, .5), (1.0, .5)]]),
    'B': (1.15, [[(.14, .13), (.14, .87), (.95, .87), (.95, .5), (.27, .5)], [(.9, .5), (1.01, .45), (1.01, .13), (.05, .13)]]), 'C': (1.1, [[(1.08, .87), (.14, .87), (.14, .13), (1.08, .13)]]),
    '0': (.9, [[(.13, .4), (.13, .87), (.77, .87), (.77, .13), (.13, .13), (.13, .4)]]), '1': (.55, [[(.05, .75), (.36, .92), (.36, 0)]]),
    '2': (.9, [[(.05, .87), (.77, .87), (.77, .5), (.13, .5), (.13, .13), (.88, .13)]]), '3': (.9, [[(.05, .87), (.77, .87), (.77, .13), (.05, .13)], [(.25, .5), (.7, .5)]]),
    '4': (.95, [[(.6, 0), (.6, 1)], [(.45, 1), (.13, .3), (.92, .3)]]), '5': (.9, [[(.85, .87), (.13, .87), (.13, .52), (.77, .52), (.77, .13), (.03, .13)]]),
    '6': (.9, [[(.8, .87), (.13, .87), (.13, .13), (.77, .13), (.77, .5), (.24, .5)]]), '7': (.85, [[(.03, .87), (.75, .87), (.3, 0)]]),
    '8': (.9, [[(.13, .4), (.13, .87), (.77, .87), (.77, .13), (.13, .13), (.13, .4)], [(.2, .5), (.7, .5)]]), '9': (.9, [[(.66, .5), (.13, .5), (.13, .87), (.77, .87), (.77, .13), (.05, .13)]]),
    's': (.95, [[(.92, .59), (.1, .59), (.1, .35), (.84, .35), (.84, .1), (.02, .1)]]), 'a': (.95, [[(.05, .59), (.83, .59), (.83, 0)], [(.76, .35), (.1, .35), (.1, .1), (.76, .1)]]),
    'm': (1.4, [[(.12, 0), (.12, .59), (1.28, .59), (1.28, 0)], [(.7, .5), (.7, 0)]]), 'u': (.95, [[(.12, .69), (.12, .1), (.83, .1), (.83, .69)]]),
    'r': (.75, [[(.12, 0), (.12, .59), (.74, .59)]]), 'i': (.26, [[(.13, 0), (.13, .69)], [(.13, .8), (.13, 1)]]),
    '/': (.6, [[(.1, 0), (.5, 1)]]), '-': (.6, [[(.08, .5), (.52, .5)]]), ' ': (.6, []),
}


def pen(points, w):
    """Outline of a broad line with mitred corners."""
    p = arr(points)
    d = np.diff(p, axis=0)
    d /= np.hypot(*d.T)[:, None]
    n = np.stack([-d[:, 1], d[:, 0]], 1)
    o = np.zeros_like(p)
    o[0], o[-1] = n[0], n[-1]
    for i in range(1, len(p) - 1):
        m = n[i - 1] + n[i]
        o[i] = m / max(m @ m / 2, .45)
    return np.concatenate([p + o * w / 2, (p - o * w / 2)[::-1]])


def letters(text, height, width=None, stroke=.25, gap=.16, lean=0.0):
    """Outlines of a text, centred on (0, 0): list of closed polygons (u to the right, v up)."""
    out, x = [], 0.0
    for c in text:
        adv, lines = STROKES[c]
        out += [pen(l, stroke) + [x, 0] for l in lines]
        x += adv + gap
    x -= gap
    k = height if width is None else width / x
    return [(q - [x / 2, .5]) * [k, height] + np.outer((q[:, 1] - .5) * height * lean, [1, 0]) for q in out]


def prism(poly, origin, u, v, h, bevel=0.0, holes=(), grid=0):
    """Closed flat body: outline in the plane u, v around origin, thickness h along u x v."""
    o, u, v = arr(origin), arr(u), arr(v)
    n = np.cross(u, v)
    n /= np.linalg.norm(n)
    a = plate(poly, on_plane(o + n * h / 2, u, v), holes, depth=h / 2, bevel=bevel, grid=grid)
    f = lambda q: arr(q)[::-1, ::-1]
    b = plate(f(poly), on_plane(o - n * h / 2, v, u), [f(q) for q in holes], depth=h / 2, bevel=bevel, grid=grid)
    return join(a, b)


def join(*parts):
    P, T, N, k = [], [], [], 0
    for p, t, n in parts:
        P.append(p)
        T.append(np.asarray(t) + k)
        N.append(n)
        k += len(p)
    return np.concatenate(P), np.concatenate(T), np.concatenate(N)


def rect(a, b, c, d, r=0.0, n=4):
    """Rectangle a..b by c..d with round corners."""
    q = [(a, c), (b, c), (b, d), (a, d)]
    return smooth(q, r, n) if r else arr(q)


AX = np.eye(3)


def box(lo, hi, bevel=1.5, r=0.0, axis=2):
    """Block with folded edges; r rounds the four edges along the axis."""
    lo, hi = arr(lo), arr(hi)
    i, j = [(1, 2), (2, 0), (0, 1)][axis]
    h = (hi - lo)[axis]
    return prism(rect(lo[i], hi[i], lo[j], hi[j], r), AX[axis] * (lo + hi)[axis] / 2, AX[i], AX[j], h, min(bevel, h * .4))


def turned(profile, n=96, sharp=30, inside=False):
    """lathe with the normals away from the solid, or into the bowl with inside; the order of the profile does not matter."""
    q = arr(profile)
    closed = np.vstack([q, [0, q[-1, 1]], [0, q[0, 1]]])
    return lathe(q if (area(closed) > 0) != inside else q[::-1], n, sharp)


def spin(profile, at, axis, n=32, sharp=30, inside=False, ring=False):
    """Turned part: (radius, height) along the direction axis, starting at the point at. Closed at both ends unless ring."""
    if not inside and not ring:
        profile = [(0, profile[0][1])] * int(profile[0][0] > 0) + list(profile) + [(0, profile[-1][1])] * int(profile[-1][0] > 0)
    p, t, m = turned(profile, n, sharp, inside)
    a = arr(axis) / np.linalg.norm(axis)
    u = np.cross(a, [0, 0, 1.] if abs(a[2]) < .9 else [1., 0, 0])
    u /= np.linalg.norm(u)
    w = np.cross(a, u)
    M = np.stack([u, a, w])
    k = 1 if np.linalg.det(M) > 0 else -1
    M[2] *= k
    return p @ M + arr(at), t, m @ M


def move(s, d):
    return s[0] + arr(d), s[1], s[2]


def superellipse(cx, cy, rx, ry, n=48, power=2.0):
    a = np.linspace(0, 2 * np.pi, n, endpoint=False)
    c, s = np.cos(a), np.sin(a)
    return np.stack([cx + rx * np.sign(c) * np.abs(c) ** (2 / power), cy + ry * np.sign(s) * np.abs(s) ** (2 / power)], 1)
