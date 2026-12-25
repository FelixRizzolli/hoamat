"""Building blocks: closed slabs, lofted grids, smoothing by angle, reliefs on a curved skin."""
import sys

import numpy as np

import geo
import skin
from geo import arr


def thin(p, t, n, exact=False, angle=1.6):
    """Leave out points that a flat area does not need. Borders and creases stay exactly as they are."""
    import bmesh
    bm = bmesh.new()
    name = bm.verts.layers.int.new('id')                   # the operators below renumber the points
    vs = []
    for i, q in enumerate(p.tolist()):
        v = bm.verts.new(q)
        v[name] = i
        vs.append(v)
    fn = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
    fn /= np.maximum(np.linalg.norm(fn, axis=1), 1e-12)[:, None]
    # only faces of nearly the same direction may join, or a gentle dome would become flat
    _, key = np.unique(np.round(n[t].mean(1) * 26 if exact else fn * 22), axis=0, return_inverse=True)
    for (a, b, c), k in zip(t.tolist(), (key.reshape(-1) % 32000).tolist()):
        try:
            bm.faces.new((vs[a], vs[b], vs[c])).material_index = k
        except ValueError:                                 # the same triangle twice
            pass
    bm.normal_update()
    bmesh.ops.dissolve_limit(bm, angle_limit=np.radians(angle), use_dissolve_boundaries=False, verts=bm.verts, edges=bm.edges, delimit={'MATERIAL'})
    bmesh.ops.triangulate(bm, faces=bm.faces, quad_method='BEAUTY', ngon_method='BEAUTY')
    q = np.array([[v[name] for v in f.verts] for f in bm.faces], np.int64)
    bm.free()
    _, i = np.unique(np.sort(q, 1), axis=0, return_index=True)
    return q[np.sort(i)]


class Out:
    """Collects raw meshes: points in body millimetres, triangles, normals, material, mesh name.

    both: True mirrors to the other side, False keeps as is. frame 'body' takes part in the rake of
    the body, 'road' stands on the ground (wheels and front suspension).
    """
    def __init__(self):
        self.items = []
        self.frame = 'body'
        self.count = {}
        self.pivots = {}                               # body frame, taken to the road by build.py

    def add(self, p, t, n, mat, group='Body', both=False):
        if len(t) > 300:
            k = arr(p)
            t = np.asarray(t, np.int64)
            t = t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 2] != t[:, 0])]
            q = thin(k, t, arr(n), mat == 'Rim')
            a = np.cross(k[q[:, 1]] - k[q[:, 0]], k[q[:, 2]] - k[q[:, 0]])
            q = q[np.linalg.norm(a, axis=1) > 1e-5]
            used, inv = np.unique(q, return_inverse=True)
            p, n, t = k[used], arr(n)[used], inv.reshape(-1, 3)
        if len(t):
            f = sys._getframe(1)
            while f.f_code.co_filename == __file__:
                f = f.f_back
            w = f.f_code.co_name + ':' + str(f.f_lineno)
            self.count[w] = self.count.get(w, 0) + len(t) * (2 if both else 1)
            self.items.append((arr(p), np.asarray(t, np.int64), arr(n), mat, group, both, self.frame))

    def solid(self, pt, mat, group='Body', both=False, angle=32, closed=True):
        """Closed or correctly wound mesh without normals."""
        p, t = pt
        if closed:
            q = p - p.mean(0)
            if np.einsum('ij,ij->', q[t[:, 0]], np.cross(q[t[:, 1]], q[t[:, 2]])) < 0:
                t = t[:, ::-1]
        self.add(*soft(p, t, angle), mat, group, both)


def soft(p, t, angle=32):
    """Shared normals where neighbours meet at less than angle, sharp edges elsewhere."""
    p, t = arr(p), np.asarray(t, np.int64)
    _, first, inv = np.unique(np.round(p, 3), axis=0, return_index=True, return_inverse=True)
    t = inv.reshape(-1)[t]
    p = p[first]
    t = t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 2] != t[:, 0])]
    fn = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
    ar = np.linalg.norm(fn, axis=1)
    k = ar > 1e-6
    t, fn, ar = t[k], fn[k], ar[k]
    un = fn / ar[:, None]
    m = len(t)
    c, f = t.reshape(-1), np.repeat(np.arange(m), 3)
    o = np.argsort(c, kind='stable')
    c, f = c[o], f[o]
    start = np.concatenate([[0], np.nonzero(np.diff(c))[0] + 1])
    size = np.diff(np.concatenate([start, [len(c)]]))
    s0, sz = np.repeat(start, size), np.repeat(size, size)
    acc, cs = np.zeros((len(c), 3)), np.cos(np.radians(angle))
    for j in range(size.max()):
        q = np.nonzero(j < sz)[0]
        g = f[s0[q] + j]
        ok = (un[f[q]] * un[g]).sum(1) > cs
        acc[q[ok]] += fn[g[ok]]
    acc /= np.maximum(np.linalg.norm(acc, axis=1), 1e-9)[:, None]
    n = np.empty((3 * m, 3))
    n[o] = acc
    v = t.reshape(-1)
    key = np.concatenate([v[:, None], np.round(n * 200)], 1)
    _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
    return p[v[first]], inv.reshape(-1, 3), n[first]


def grid(P, cu=False, cv=False, caps=False):
    """Triangles of a grid of points (m, n, 3); cu / cv close it, caps fills the end rings."""
    P = arr(P)
    m, n = P.shape[:2]
    i, j = np.meshgrid(np.arange(m if cu else m - 1), np.arange(n if cv else n - 1), indexing='ij')
    i, j = i.ravel(), j.ravel()
    q = lambda a, b: (a % m) * n + b % n
    t = [np.stack([q(i, j), q(i + 1, j), q(i + 1, j + 1)], 1), np.stack([q(i, j), q(i + 1, j + 1), q(i, j + 1)], 1)]
    p = P.reshape(-1, 3)
    if caps:
        c0, c1 = P[0].mean(0), P[-1].mean(0)
        k, a = len(p), np.arange(n)
        p = np.concatenate([p, [c0, c1]])
        t += [np.stack([np.full(n, k), a, (a + 1) % n], 1), np.stack([np.full(n, k + 1), (m - 1) * n + (a + 1) % n, (m - 1) * n + a], 1)]
    return p, np.concatenate(t)


def plane(origin, u, v):
    """Frame for slab: 2D points and height to space."""
    o, u, v = arr(origin), arr(u), arr(v)
    u, v = u / np.linalg.norm(u), v / np.linalg.norm(v)
    n = np.cross(u, v)

    def S(q, h):
        return o + q[:, :1] * u + q[:, 1:2] * v + np.reshape(h, (-1, 1)) * n
    return S


def handed(S, q, h, e):
    """+1 if S keeps the orientation (u, v, height), -1 if it mirrors."""
    q = arr(q)
    p = S(np.stack([q, q + [e, 0], q + [0, e], q]), arr([h, h, h, h + e]))
    return 1 if np.cross(p[1] - p[0], p[2] - p[0]) @ (p[3] - p[0]) >= 0 else -1


def slab(outline, S, h0, h1, holes=(), bevel=0.0, seg=2, gridsize=0, back=True, step=0):
    """Closed plate between the heights h0 and h1 with a rounded upper edge (and round hole edges)."""
    lo = arr(outline) if geo.area(outline) > 0 else arr(outline)[::-1]
    if step:
        lo = geo.resample(lo, step)
    hs = [arr(h) if geo.area(h) > 0 else arr(h)[::-1] for h in holes]
    hs = [geo.resample(h, step) if step else h for h in hs]
    loops = [lo] + hs
    lev = [(0.0, h0)]
    if bevel:
        lev += [(bevel * (1 - np.cos(a)), h1 - bevel * (1 - np.sin(a))) for a in np.linspace(0, np.pi / 2, seg + 1)]
    else:
        lev.append((0.0, h1))
    P, T, k = [], [], 0

    def ring(l, i, d):
        return geo.inset(l, d if i == 0 else -d) if d else l
    for i, l in enumerate(loops):
        n = len(l)
        for d, h in lev:
            P.append(S(ring(l, i, d), np.full(n, h)))
        a = np.arange(n)
        b = (a + 1) % n
        for r in range(len(lev) - 1):
            r0, r1 = k + r * n, k + (r + 1) * n
            q = np.concatenate([np.stack([r0 + a, r0 + b, r1 + b], 1), np.stack([r0 + a, r1 + b, r1 + a], 1)])
            T.append(q if i == 0 else q[:, ::-1])
        k += len(lev) * n
    d = lev[-1][0]
    v, t, _ = geo.triangulate(ring(lo, 0, d), [ring(h, 1, d) for h in hs], gridsize)
    P.append(S(v, np.full(len(v), h1)))
    T.append(t + k)
    k += len(v)
    if back:
        v, t, _ = geo.triangulate(lo, hs, gridsize)
        P.append(S(v, np.full(len(v), h0)))
        T.append(t[:, ::-1] + k)
    T = np.concatenate(T)
    if handed(S, lo.mean(0), h1, .02 * np.ptp(lo, axis=0).max()) * (h1 - h0) < 0:
        T = T[:, ::-1]
    return np.concatenate(P), T


def rrect(cx, cy, w, h, r, n=5):
    return geo.smooth([(cx - w / 2, cy - h / 2), (cx + w / 2, cy - h / 2), (cx + w / 2, cy + h / 2), (cx - w / 2, cy + h / 2)], r, n)


def circle(cx, cy, r, n=32, a0=0.0):
    a = np.linspace(0, 2 * np.pi, n, endpoint=False) + a0
    return np.stack([cx + r * np.cos(a), cy + r * np.sin(a)], 1)


def box(c, size, bevel=2.0, r=0.0, axis=2, R=None):
    """Box with rounded edges; axis is the direction of the round edges r."""
    c, s = arr(c), arr(size)
    a, b = [(1, 2), (2, 0), (0, 1)][axis]
    u, v = np.eye(3)[a], np.eye(3)[b]
    o = rrect(0, 0, s[a], s[b], r, 4) if r else arr([(-s[a] / 2, -s[b] / 2), (s[a] / 2, -s[b] / 2), (s[a] / 2, s[b] / 2), (-s[a] / 2, s[b] / 2)])
    S = plane((0, 0, 0), u, v)
    h = s[axis] / 2
    b0 = min(bevel, h * .8)
    lev = [(b0, -h), (b0 * .3, -h + b0 * .3), (0, -h + b0), (0, h - b0), (b0 * .3, h - b0 * .3), (b0, h)] if b0 else [(0, -h), (0, h)]
    P = np.stack([S(geo.inset(o, d) if d else o, np.full(len(o), z)) for d, z in lev])
    p, t = grid(P, cv=True, caps=True)
    if R is not None:
        p = p @ arr(R).T
    return p + c, t


def moved(pt, d):
    return pt[0] + arr(d), pt[1]


def rot(axis, deg):
    a = np.radians(deg)
    c, s = np.cos(a), np.sin(a)
    return arr({'x': [[1, 0, 0], [0, c, -s], [0, s, c]], 'y': [[c, 0, s], [0, 1, 0], [-s, 0, c]], 'z': [[c, -s, 0], [s, c, 0], [0, 0, 1]]}[axis])


def frame_to(d):
    """Rotation that takes the y axis (geo.lathe) onto d."""
    d = arr(d) / np.linalg.norm(d)
    u = np.cross(d, (0, 0, 1.0) if abs(d[2]) < .9 else (1.0, 0, 0))
    u /= np.linalg.norm(u)
    return np.stack([u, d, np.cross(u, d)], 1)


def turned(profile, at, d, n=32, sharp=30):
    """Lathe body: (radius, height) along direction d from the point at."""
    p, t, nn = geo.lathe(profile, n, sharp)
    R = frame_to(d)
    return p @ R.T + arr(at), t, nn @ R.T


def rod(a, b, r, n=12, bevel=1.0):
    a, b = arr(a), arr(b)
    l = np.linalg.norm(b - a)
    bevel = min(bevel, r * .5, l * .3)
    return turned([(0, 0), (r - bevel, 0), (r, bevel), (r, l - bevel), (r - bevel, l), (0, l)], a, b - a, n, 50)


def bend(pts, r, n=6):
    """Round the corners of a 3D path."""
    p = arr(pts)
    out = [p[0]]
    for a, b, c in zip(p[:-2], p[1:-1], p[2:]):
        u, v = a - b, c - b
        lu, lv = np.linalg.norm(u), np.linalg.norm(v)
        d = min(r, lu * .48, lv * .48)
        s, e = b + u / lu * d, b + v / lv * d
        out += [(1 - t) ** 2 * s + 2 * t * (1 - t) * b + t * t * e for t in np.linspace(0, 1, n + 1)]
    return np.array(out + [p[-1]])


def coil(a, b, r, wire, turns, n=8):
    a, b = arr(a), arr(b)
    R = frame_to(b - a)
    k = int(turns * 20)
    s = np.linspace(0, 1, k + 1)
    w = s * turns * 2 * np.pi
    q = np.stack([r * np.cos(w), s * np.linalg.norm(b - a), r * np.sin(w)], 1)
    return geo.tube(q @ R.T + a, wire, n, up=R[:, 1])


def letters(out, text, S, height, h0, h1, mat, group, **k):
    """Raised letters: front faces plus walls."""
    v, t = geo.lettering(text, height, **k)
    m = geo.Mesh(np.c_[v, np.zeros(len(v))], t)
    e = m.border()
    a, b = v[e[:, 0]], v[e[:, 1]]
    n = len(a)
    i = np.arange(n)
    p = np.concatenate([S(v, np.full(len(v), h1)), S(a, np.full(n, h0)), S(b, np.full(n, h0)), S(b, np.full(n, h1)), S(a, np.full(n, h1))])
    o = len(v)
    t = np.concatenate([t, np.stack([o + i, o + n + i, o + 2 * n + i], 1), np.stack([o + i, o + 2 * n + i, o + 3 * n + i], 1)])
    fn = np.cross(v[t[0, 1]] - v[t[0, 0]], v[t[0, 2]] - v[t[0, 0]])
    out.solid((p, t if fn * handed(S, v.mean(0), h1, .02 * height) > 0 else t[:, ::-1]), mat, group, closed=False)


# ---- working on a curved skin
def base(f, lo, hi, cell, near=(), fine=10.0, keep=None, bends=6):
    """Mesh of f = 0, fine where it bends and along the lines in near."""
    p, q = skin.surface_net(f, lo, hi, cell)
    proj = lambda p: skin.project(p, steps=3, f=f)
    m = geo.Mesh(skin.project(p, steps=4, f=f), np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]))
    if keep is not None:
        m = m.take(keep(m.p[m.t].mean(1)))

    def bent(a, b, l):
        i = np.nonzero(l > 5)[0]
        na, nb = skin.normals(a[i], f), skin.normals(b[i], f)
        nm = skin.normals(skin.project((a[i] + b[i]) / 2, steps=2, f=f), f)
        c = np.minimum((na * nb).sum(1), 2 * np.minimum((na * nm).sum(1), (nb * nm).sum(1)) ** 2 - 1)
        hit = np.zeros(len(l), bool)
        hit[i] = c < np.cos(np.radians(np.where(l[i] > 12, 11, 17)))
        return hit

    def close(a, b, l):
        i = np.nonzero(l > fine)[0]
        c = (a[i] + b[i]) / 2
        s = np.full(len(i), 1e9)
        for r in near:
            s = np.minimum(s, np.abs(r(c)))
        hit = np.zeros(len(l), bool)
        hit[i] = s < l[i] * .6
        return hit
    if near:
        m.refine(close, proj, 5)
    m.refine(bent, proj, bends)
    m.relax(proj)
    return m


def cut(m, region, tol=.1):
    """Split m along region = 0: (inside, outside)."""
    i = m.split(region, tol)
    return m.take(i), m.take(~i)


def grad(region, p, h=.5):
    g = np.empty_like(p)
    for i in range(3):
        a, b = p.copy(), p.copy()
        a[:, i] += h
        b[:, i] -= h
        g[:, i] = (region(a) - region(b)) / (2 * h)
    return g


def relief(out, m, f, region, prof, mat, group='Body', both=True, wall=None, wallmat=None, thick=0):
    """Lay the piece m on the skin with a height profile [(distance from its edge, height), ...]."""
    m = geo.Mesh(m.p.copy(), m.t.copy())
    prof = arr(prof)
    for d in prof[1:, 0]:
        if d < 900:
            m.split(lambda p: region(p) + d, .1)
    n = skin.normals(m.p, f)
    g = grad(region, m.p)
    g -= n * (g * n).sum(1)[:, None]
    d = np.maximum(-region(m.p), 0)
    h = np.interp(d, prof[:, 0], prof[:, 1])
    s = (np.interp(d + .5, prof[:, 0], prof[:, 1]) - np.interp(np.maximum(d - .5, 0), prof[:, 0], prof[:, 1])) / np.where(d < .5, d + .5, 1)
    k = n + g * s[:, None]
    k /= np.maximum(np.linalg.norm(k, axis=1), 1e-9)[:, None]
    p = m.p + n * h[:, None]
    out.add(p, m.t, k, mat, group, both)
    if wall is not None:
        flange(out, geo.Mesh(m.p, m.t), f, h, wall, wallmat or mat, group, both, thick)


def flange(out, m, f, top, bottom, mat, group='Body', both=True, thick=0):
    """Walls from the open borders of m (at height top) down to height bottom."""
    e = m.border()
    if not len(e):
        return
    a, b = m.p[e[:, 0]], m.p[e[:, 1]]
    if both:                                       # no wall along the middle, where the mirror image joins
        k = ~((np.abs(a[:, 1]) < 1e-3) & (np.abs(b[:, 1]) < 1e-3))
        e, a, b = e[k], a[k], b[k]
    na, nb = skin.normals(a, f), skin.normals(b, f)
    top = np.broadcast_to(top, (len(m.p),))
    ta, tb = top[e[:, 0]][:, None], top[e[:, 1]][:, None]
    p = np.concatenate([a + na * ta, b + nb * tb, b + nb * bottom, a + na * bottom])
    n = len(a)
    i = np.arange(n)
    o = np.cross(b - a, na + nb)
    o /= np.maximum(np.linalg.norm(o, axis=1), 1e-9)[:, None]
    acc = np.zeros((len(m.p), 3))
    np.add.at(acc, np.concatenate([e[:, 0], e[:, 1]]), np.concatenate([o, o]))
    acc /= np.maximum(np.linalg.norm(acc, axis=1), 1e-9)[:, None]
    va = np.where((acc[e[:, 0]] * o).sum(1)[:, None] > .8, acc[e[:, 0]], o)
    vb = np.where((acc[e[:, 1]] * o).sum(1)[:, None] > .8, acc[e[:, 1]], o)
    t = np.concatenate([np.stack([i, i + 3 * n, i + 2 * n], 1), np.stack([i, i + 2 * n, i + n], 1)])
    w = np.concatenate([va, vb, vb, va])
    out.add(p, t, w, mat, group, both)
    if thick:                                      # the same wall from its other side
        out.add(p - w * thick, t[:, ::-1], -w, mat, group, both)


def assemble(out, bpy, world, materials, prefix):
    """Make Blender objects, one per mesh name."""
    groups = {}
    for p, t, n, mat, group, both, frame in out.items:
        for s in ((1, -1) if both else (1,)):
            # a name with # becomes L on the left and R in the mirror image
            g = groups.setdefault(group.replace('#', 'L' if s > 0 else 'R'), dict(p=[], t=[], n=[], m=[], k=0, mats=[]))
            if mat not in g['mats']:
                g['mats'].append(mat)
            f = arr([1, s, 1])
            q, m = world(p * f, frame), n * f
            fn = np.cross(q[t[:, 1]] - q[t[:, 0]], q[t[:, 2]] - q[t[:, 0]])
            turn = (fn * m[t].sum(1)).sum(1) < 0
            g['p'].append(q)
            g['n'].append(m)
            g['t'].append(np.where(turn[:, None], t[:, ::-1], t) + g['k'])
            g['m'].append(np.full(len(t), g['mats'].index(mat)))
            g['k'] += len(p)
    made = {}
    for name, g in groups.items():
        p, t, n, mi = (np.concatenate(g[k]) for k in ('p', 't', 'n', 'm'))
        e = np.linalg.norm(np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]), axis=1)
        ok = e > 2e-10
        t, mi = t[ok], mi[ok]
        used, inv = np.unique(t, return_inverse=True)
        p, n, t = p[used], n[used], inv.reshape(-1, 3)
        me = bpy.data.meshes.new(prefix + name)
        me.from_pydata(p.tolist(), [], t.tolist())
        for mat in g['mats']:
            me.materials.append(materials[mat])
        me.polygons.foreach_set('material_index', mi.astype(np.int32))
        me.shade_smooth()
        me.normals_split_custom_set_from_vertices(n.tolist())
        me.update()
        o = bpy.data.objects.new(prefix + name, me)
        bpy.context.collection.objects.link(o)
        made[name] = o
    return made
