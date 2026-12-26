"""Meshes from the forms: iso surfaces, thin sheets with two faces, gaps, and the collector that makes Blender objects."""
import numpy as np

import geo
import skin
from geo import Mesh


def iso(f, lo, hi, cell, steps=5):
    p, t, n = geo.blob(f, lo, hi, cell, steps=steps)
    fn = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
    turn = (fn * n[t].sum(1)).sum(1) < 0
    if turn.mean() > .5:
        t = t[:, ::-1]
    return Mesh(p, t)


def even(m, f, angle=9.0, least=1.6, rounds=2):
    """Halve edges over which the surface turns by more than the angle, so that creases and small radii run clean."""
    c = np.cos(np.radians(angle))

    def test(a, b, l):
        return (l > least) & ((skin.normals(a, f) * skin.normals(b, f)).sum(1) < c)
    m.refine(test, lambda q: skin.project(q, f, steps=3), rounds)
    return m.flip()


def rows(m, f, line, at):
    """Lay edges along a crease: cut at these distances from the zero line of line(points), then back on the surface."""
    for d in at:
        m.split(lambda p: line(p) - d, .3)
    m.p = skin.project(m.p, f, steps=3)


def flange(m, f, depth, skip=None, inward=1):
    """Turn the open borders of a skin piece inwards: points, triangles, normals."""
    e = m.border()
    a, b = m.p[e[:, 0]], m.p[e[:, 1]]
    if skip is not None:
        keep = ~skip((a + b) / 2)
        e, a, b = e[keep], a[keep], b[keep]
    if not len(e):
        return np.zeros((0, 3)), np.zeros((0, 3), int), np.zeros((0, 3))
    na, nb = skin.normals(a, f) * inward, skin.normals(b, f) * inward
    n = len(a)
    i = np.arange(n)
    out = np.cross(b - a, (na + nb) * inward)
    out /= np.maximum(np.linalg.norm(out, axis=1), 1e-9)[:, None]
    acc = np.zeros((len(m.p), 3))
    np.add.at(acc, np.concatenate([e[:, 0], e[:, 1]]), np.concatenate([out, out]))
    acc /= np.maximum(np.linalg.norm(acc, axis=1), 1e-9)[:, None]
    va = np.where((acc[e[:, 0]] * out).sum(1)[:, None] > .8, acc[e[:, 0]], out)
    vb = np.where((acc[e[:, 1]] * out).sum(1)[:, None] > .8, acc[e[:, 1]], out)
    p = np.concatenate([a, b, b - nb * depth, a - na * depth])
    return p, np.concatenate([np.stack([i, i + 3 * n, i + 2 * n], 1), np.stack([i, i + 2 * n, i + n], 1)]), np.concatenate([va, vb, vb, va])


def loops(m, least=8):
    """The open borders of a mesh as ordered lines of points."""
    nxt = {}
    for a, b in m.border():
        nxt.setdefault(int(a), []).append(int(b))
    out = []
    while nxt:
        s = next(iter(nxt))
        l, k = [s], s
        while k in nxt:
            j = nxt[k].pop()
            if not nxt[k]:
                del nxt[k]
            if j == s:
                break
            l.append(j)
            k = j
        if len(l) >= least:
            out.append(m.p[l])
    return out


def even_line(p, step, closed=True, rounds=2):
    """Points at equal distances along a line, slightly smoothed."""
    q = np.concatenate([p, p[:1]]) if closed else np.asarray(p, float)
    s = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(q, axis=0), axis=1))])
    n = max(4, int(s[-1] / step))
    t = np.linspace(0, s[-1], n + (not closed))[:n if closed else None]
    if closed:
        t = np.arange(n) * s[-1] / n
    r = np.stack([np.interp(t, s, q[:, i]) for i in range(3)], 1)
    for _ in range(rounds):
        a = (np.roll(r, 1, 0) + 2 * r + np.roll(r, -1, 0)) / 4
        r = a if closed else np.concatenate([r[:1], a[1:-1], r[-1:]])
    return r


class Out:
    """Collects raw meshes: points in working millimetres, triangles, normals, material, mesh name.

    both: True adds a mirrored copy, False only the part itself.
    """
    def __init__(self):
        self.items = []

    def add(self, p, t, n, material, group='Body', both=False):
        if len(t):
            self.items.append((np.asarray(p, float), np.asarray(t, np.int64), n, material, group, both))

    def skin(self, m, f, material, group='Body', offset=0.0, both=False):
        n = skin.normals(m.p, f)
        self.add(m.p + n * offset, m.t, n, material, group, both)

    def sheet(self, m, f, thick, material, inner=None, group='Body', both=False, skip=None):
        """A pressed panel: outer face, inner face and the edge between them."""
        n = skin.normals(m.p, f)
        self.add(m.p, m.t, n, material, group, both)
        self.add(m.p - n * thick, m.t, -n, inner or material, group, both)
        self.add(*flange(m, f, thick, skip), material, group, both)

    def plate(self, outer, surf, material, group='Body', both=False, back=None, **k):
        self.add(*geo.plate(outer, surf, **k), material, group, both)
        if back:
            def under(q):
                p, n, a = surf(q)
                return p + a * (k.get('offset', 0) - k.get('depth', 10)), -n, -a
            holes = k.get('holes', ())
            v, t, _ = geo.triangulate(geo.resample(outer, k['step']) if k.get('step') else outer, holes, k.get('grid', 0))
            p, n, a = under(v)
            self.add(p, t, n, back, group, both)


def arrays(items):
    """All triangles of one mesh name: points, triangles wound to look along the normals, normals, material index, material names."""
    P, T, N, M, mats, k = [], [], [], [], [], 0
    for p, t, n, mat, _, both in items:
        if mat not in mats:
            mats.append(mat)
        if n is None:
            fn = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
            fn /= np.maximum(np.linalg.norm(fn, axis=1), 1e-9)[:, None]
            p, n, t = p[t].reshape(-1, 3), np.repeat(fn, 3, 0), np.arange(3 * len(t)).reshape(-1, 3)
        for s in ((1, -1) if both else (1,)):
            q, m = p * [1, s, 1.], n * [1, s, 1.]
            fn = np.cross(q[t[:, 1]] - q[t[:, 0]], q[t[:, 2]] - q[t[:, 0]])
            ok = np.linalg.norm(fn, axis=1) > 2e-4
            turn = (fn * m[t].sum(1)).sum(1) < 0
            P.append(q)
            N.append(m)
            T.append((np.where(turn[:, None], t[:, ::-1], t) + k)[ok])
            M.append(np.full(ok.sum(), mats.index(mat)))
            k += len(q)
    T, M = np.concatenate(T), np.concatenate(M)
    _, first = np.unique(np.sort(T, 1), axis=0, return_index=True)       # the same three points twice is no valid mesh
    first = np.sort(first)
    return np.concatenate(P), T[first], np.concatenate(N), M[first], mats


def assemble(out, bpy, world, materials, pivots, prefix='SM_Vespa'):
    """Make Blender objects, one per mesh name; pivots gives the origin of a mesh in working millimetres."""
    made = {}
    names = list(dict.fromkeys(i[4] for i in out.items))
    for name in names:
        p, t, n, mi, mats = arrays([i for i in out.items if i[4] == name])
        at = world(np.array([pivots.get(name, (0, 0, 0))], float))[0] if name in pivots else np.zeros(3)
        me = bpy.data.meshes.new(prefix + name)
        me.from_pydata((world(p) - at).tolist(), [], t.tolist())
        for mat in mats:
            me.materials.append(materials[mat])
        me.polygons.foreach_set('material_index', mi.astype(np.int32))
        me.shade_smooth()
        me.normals_split_custom_set_from_vertices(n.tolist())
        me.update()
        o = bpy.data.objects.new(prefix + name, me)
        o.location = at
        bpy.context.collection.objects.link(o)
        made[name] = o
    return made
