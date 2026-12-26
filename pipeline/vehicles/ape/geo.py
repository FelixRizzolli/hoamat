"""Small geometry toolbox: outlines, signed distances, cutting triangle meshes, tubes, lathes, lettering."""
import os

import numpy as np


# ---- 2D outlines
FONT = r'C:\Windows\Fonts\bahnschrift.ttf'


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


def mesh_normals(p, t):
    fn = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
    n = np.zeros_like(p)
    for i in range(3):
        np.add.at(n, t[:, i], fn)
    return n / np.maximum(np.linalg.norm(n, axis=1), 1e-9)[:, None]


def on_plane(origin, u, v):
    """surf for plate: a flat sheet with axes u and v."""
    o, u, v = arr(origin), arr(u), arr(v)
    n = np.cross(u, v)
    n /= np.linalg.norm(n)

    def surf(q):
        k = np.tile(n, (len(q), 1))
        return o + q[:, :1] * u + q[:, 1:] * v, k, k
    return surf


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


def lettering(text, height, shear=0.0, spacing=1.0, bold=0.0, font=FONT):
    """Flat triangles of a text, centred, cap height as given: points (u, v), triangles."""
    import bpy
    c = bpy.data.curves.new('t', 'FONT')
    c.body, c.size, c.shear, c.space_character, c.offset = text, 1, shear, spacing, bold
    c.align_x, c.resolution_u = 'CENTER', 4
    if os.path.exists(font):                          # DIN letters as on number plates
        c.font = bpy.data.fonts.load(font, check_existing=True)
    o = bpy.data.objects.new('t', c)
    m = o.to_mesh()
    m.calc_loop_triangles()
    v = np.array([x.co[:2] for x in m.vertices])
    t = np.array([x.vertices[:] for x in m.loop_triangles], np.int64)
    o.to_mesh_clear()
    bpy.data.objects.remove(o)
    bpy.data.curves.remove(c)
    lo, hi = v.min(0), v.max(0)
    return (v - (lo + hi) / 2) * height / (hi[1] - lo[1]), t


def pressed_text(text, height, bevel, spacing=1.0, font=FONT):
    """Letters with a rounded edge: points (u, v, height 0..1), triangles. bevel in the unit of height."""
    import bpy
    c = bpy.data.curves.new('t', 'FONT')
    b = bevel / height * .7
    c.body, c.size, c.space_character, c.offset, c.bevel_depth, c.bevel_resolution = text, 1, spacing, b * .15, b, 2
    c.align_x, c.resolution_u = 'CENTER', 5
    if os.path.exists(font):
        c.font = bpy.data.fonts.load(font, check_existing=True)
    o = bpy.data.objects.new('t', c)
    m = o.to_mesh()
    m.calc_loop_triangles()
    v = np.array([x.co[:] for x in m.vertices])
    t = np.array([x.vertices[:] for x in m.loop_triangles], np.int64)
    o.to_mesh_clear()
    bpy.data.objects.remove(o)
    bpy.data.curves.remove(c)
    t = t[(v[t][:, :, 2] > -b * .02).all(1)]
    v[:, 2] = np.clip(v[:, 2] / b, 0, 1)
    lo, hi = v.min(0), v.max(0)
    v[:, :2] = (v[:, :2] - (lo + hi)[:2] / 2) * height / (hi[1] - lo[1])
    f = np.cross(v[t[:, 1]] - v[t[:, 0]], v[t[:, 2]] - v[t[:, 0]])[:, 2]
    return v, np.where(f[:, None] < -1e-9, t[:, ::-1], t)


def superellipse(cx, cy, rx, ry, n=48, power=2.0):
    a = np.linspace(0, 2 * np.pi, n, endpoint=False)
    c, s = np.cos(a), np.sin(a)
    return np.stack([cx + rx * np.sign(c) * np.abs(c) ** (2 / power), cy + ry * np.sign(s) * np.abs(s) ** (2 / power)], 1)
