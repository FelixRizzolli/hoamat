"""Closed solids in plain numpy (millimetres). Every maker returns (points, triangles); Out turns them so that the
volume is positive, which makes all faces look outwards, and smooths the normals below a crease angle."""
import numpy as np

A = lambda x: np.asarray(x, float)


def unit(v):
    v = A(v)
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)


# ---- outlines
def area(p):
    x, y = A(p).T
    return .5 * np.sum(x * np.roll(y, -1) - np.roll(x, -1) * y)


def ccw(p):
    p = A(p)
    return p if area(p) > 0 else p[::-1]


def rounded(poly, r, n=4):
    """Outline with round corners; r one value or one per corner."""
    p, out = A(poly), []
    r = np.broadcast_to(r, len(p))
    for i in range(len(p)):
        a, b, c = p[i - 1], p[i], p[(i + 1) % len(p)]
        if r[i] <= 0:
            out.append(b)
            continue
        u, v = unit(a - b), unit(c - b)
        half = np.arccos(np.clip(u @ v, -1, 1)) / 2
        d = min(r[i] / max(np.tan(half), 1e-6), np.linalg.norm(a - b) * .48, np.linalg.norm(c - b) * .48)
        for t in np.linspace(0, 1, n + 1):                 # quadratic arc, good enough for small radii
            out.append((1 - t) ** 2 * (b + u * d) + 2 * t * (1 - t) * b + t * t * (b + v * d))
    out = A(out)
    return out[np.linalg.norm(out - np.roll(out, 1, 0), axis=1) > 1e-3]


def rect(x0, y0, x1, y1, r=0, n=4):
    p = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
    return rounded(p, r, n) if r else A(p)


def circle(cx=0, cy=0, r=1, n=32, ry=None):
    a = np.linspace(0, 2 * np.pi, n, endpoint=False)
    return np.stack([cx + r * np.cos(a), cy + (ry or r) * np.sin(a)], 1)


def slot(x0, x1, y, r, n=8):
    a = np.linspace(-np.pi / 2, np.pi / 2, n + 1)
    return np.concatenate([np.stack([x1 + r * np.cos(a), y + r * np.sin(a)], 1), np.stack([x0 - r * np.cos(a), y - r * np.sin(a)], 1)])


def inset(poly, d):
    p = ccw(poly)
    e = unit(np.roll(p, -1, 0) - p)
    n = np.stack([-e[:, 1], e[:, 0]], 1)
    n0 = np.roll(n, 1, 0)
    k = np.maximum(1 + (n * n0).sum(1), .35)
    return p + (n + n0) / k[:, None] * d


def earclip(outer, holes=()):
    """Triangles of an outline with holes: points and indices (outer points first, then the holes)."""
    loops = [ccw(outer)] + [ccw(h)[::-1] for h in holes]
    pts = np.concatenate(loops)
    ids, k = [], 0
    for l in loops:
        ids.append(list(range(k, k + len(l))))
        k += len(l)
    ring = ids[0]

    def crosses(a, b, loop):
        q, r = pts[loop], pts[np.roll(loop, -1)]
        d1 = (b[0] - a[0]) * (q[:, 1] - a[1]) - (b[1] - a[1]) * (q[:, 0] - a[0])
        d2 = (b[0] - a[0]) * (r[:, 1] - a[1]) - (b[1] - a[1]) * (r[:, 0] - a[0])
        e = r - q
        d3 = e[:, 0] * (a[1] - q[:, 1]) - e[:, 1] * (a[0] - q[:, 0])
        d4 = e[:, 0] * (b[1] - q[:, 1]) - e[:, 1] * (b[0] - q[:, 0])
        return np.any((d1 * d2 < -1e-9) & (d3 * d4 < -1e-9))
    rest = sorted(ids[1:], key=lambda h: -pts[h][:, 0].max())
    while rest:                                              # cut a bridge from every hole to the ring
        h = rest.pop(0)
        i = h[int(np.argmax(pts[h][:, 0]))]
        d = np.linalg.norm(pts[ring] - pts[i], axis=1)
        for j in np.argsort(d):
            b = pts[ring[j]]
            if not crosses(pts[i], b, ring) and not any(crosses(pts[i], b, q) for q in [h] + rest):
                break
        s = h.index(i)
        ring = ring[:j + 1] + h[s:] + h[:s] + [i] + ring[j:]
    tri, ring = [], list(ring)
    while len(ring) > 3:
        P = pts[ring]
        a, c = np.roll(P, 1, 0), np.roll(P, -1, 0)
        cr = (P[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (P[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0])
        lens = np.linalg.norm(c - a, axis=1)
        done = False
        for j in np.argsort(np.where(cr > 1e-9, lens, 1e9)):
            if cr[j] <= 1e-9:
                break
            u, v, w = a[j], P[j], c[j]

            def side(p, q):
                return (q[0] - p[0]) * (P[:, 1] - p[1]) - (q[1] - p[1]) * (P[:, 0] - p[0])
            inn = (side(u, v) >= -1e-9) & (side(v, w) >= -1e-9) & (side(w, u) >= -1e-9)
            same = (np.abs(P - u).sum(1) < 1e-9) | (np.abs(P - v).sum(1) < 1e-9) | (np.abs(P - w).sum(1) < 1e-9)
            if not np.any(inn & ~same):
                tri.append((ring[j - 1], ring[j], ring[(j + 1) % len(ring)]))
                ring.pop(int(j))
                done = True
                break
        if not done:                                         # only collinear points are left somewhere
            j = int(np.argmin(np.abs(cr)))
            tri.append((ring[j - 1], ring[j], ring[(j + 1) % len(ring)]))
            ring.pop(j)
    tri.append(tuple(ring))
    return pts, np.array(tri, np.int64), [len(l) for l in loops]


# ---- solids
def frame(o, u, v):
    """Plane with origin o and axes u, v: maps (a, b, height) to space."""
    o, u, v = A(o), unit(u), unit(v)
    n = np.cross(u, v)
    return lambda q, h=0.0: o + A(q)[:, :1] * u + A(q)[:, 1:2] * v + (np.broadcast_to(h, len(q)))[:, None] * n


def _axis(k, i, j):
    def make(at, s=1):
        def f(q, h=0.0):
            q = A(q)
            out = np.empty((len(q), 3))
            out[:, i], out[:, j], out[:, k] = q[:, 0], q[:, 1], at + s * np.broadcast_to(h, len(q))
            return out
        return f
    return make


XZ, YZ, XY = _axis(1, 0, 2), _axis(0, 1, 2), _axis(2, 0, 1)      # plane name(position, direction of the height)


def plate(outer, at, depth, bevel=0.0, holes=(), back_bevel=0.0):
    """Sheet with thickness: face at height 0, going down to -depth, edges chamfered."""
    outer = ccw(outer)
    holes = [ccw(h) for h in holes]
    layers = [(bevel, 0.0)] if bevel else []
    layers += [(0.0, -bevel), (0.0, -depth + back_bevel)]
    if back_bevel:
        layers += [(back_bevel, -depth)]
    _, t, _ = earclip(inset(outer, bevel) if bevel else outer, [inset(h, -bevel) if bevel else h for h in holes])
    P, k = [], 0
    for ins, z in layers:
        l = [inset(outer, ins) if ins else outer] + [(inset(h, -ins) if ins else h)[::-1] for h in holes]
        q = np.concatenate(l)
        P.append(at(q, z))
        k = len(q)
    T = [t, t[:, ::-1] + k * (len(layers) - 1)]
    s = 0
    for m in [len(outer)] + [len(h) for h in holes]:
        i = np.arange(m) + s
        j = np.roll(i, -1)
        for a in range(len(layers) - 1):
            u, v = a * k, (a + 1) * k
            T += [np.stack([i + u, i + v, j + v], 1), np.stack([i + u, j + v, j + u], 1)]
        s += m
    return np.concatenate(P), np.concatenate(T)


def slab(front, back):
    """Closed body between two grids of points (nu, nv, 3)."""
    nu, nv = front.shape[:2]
    i, j = np.meshgrid(np.arange(nu - 1), np.arange(nv - 1), indexing='ij')
    q = (i * nv + j).ravel()
    f = np.concatenate([np.stack([q, q + nv, q + nv + 1], 1), np.stack([q, q + nv + 1, q + 1], 1)])
    m = nu * nv
    edge = np.concatenate([np.arange(nu) * nv, (nu - 1) * nv + np.arange(1, nv), (np.arange(nu - 2, -1, -1)) * nv + nv - 1, np.arange(nv - 2, 0, -1)])
    e2 = np.roll(edge, -1)
    side = np.concatenate([np.stack([edge, edge + m, e2 + m], 1), np.stack([edge, e2 + m, e2], 1)])
    t = np.concatenate([f, f[:, ::-1] + m, side])
    return np.concatenate([front.reshape(-1, 3), back.reshape(-1, 3)]), t


def masked(front, back, keep):
    """Like slab, but only the grid cells marked in keep (nu-1, nv-1): a sheet with rectangular openings."""
    nu, nv = front.shape[:2]
    i, j = np.nonzero(keep)
    q = i * nv + j
    f = np.concatenate([np.stack([q, q + nv, q + nv + 1], 1), np.stack([q, q + nv + 1, q + 1], 1)])
    m = nu * nv
    e = np.concatenate([np.stack([q, q + nv], 1), np.stack([q + nv, q + nv + 1], 1), np.stack([q + nv + 1, q + 1], 1), np.stack([q + 1, q], 1)])
    k, r = e[:, 0] * m + e[:, 1], e[:, 1] * m + e[:, 0]
    e = e[~np.isin(k, r)]
    t = np.concatenate([f, f[:, ::-1] + m, np.stack([e[:, 0], e[:, 0] + m, e[:, 1] + m], 1), np.stack([e[:, 0], e[:, 1] + m, e[:, 1]], 1)])
    used, t = np.unique(t, return_inverse=True)
    return np.concatenate([front.reshape(-1, 3), back.reshape(-1, 3)])[used], t.reshape(-1, 3)


def steps(lo, hi, edges=(), ramp=3.0, most=1e9):
    """Grid lines: dense at the edges of an embossing, coarse elsewhere."""
    v = [lo, hi]
    for e in edges:
        v += [e - ramp, e, e + ramp]
    v = np.unique(np.round([x for x in v if lo <= x <= hi], 3))
    out = [v[0]]
    for a, b in zip(v[:-1], v[1:]):
        if b - out[-1] < .4 and b != hi:
            continue
        n = max(1, int(np.ceil((b - a) / most)))
        out += [a + (b - a) * k / n for k in range(1, n + 1)]
    return np.array(out)


def soft(d, ramp=3.0):
    """0 outside, 1 inside, smooth over +-ramp; d negative inside."""
    t = np.clip((ramp - d) / (2 * ramp), 0, 1)
    return t * t * (3 - 2 * t)


def box_d(u, v, u0, v0, u1, v1, r=0.0):
    """Signed distance to a rectangle with round corners."""
    x, y = np.abs(u - (u0 + u1) / 2) - (u1 - u0) / 2 + r, np.abs(v - (v0 + v1) / 2) - (v1 - v0) / 2 + r
    return np.hypot(np.maximum(x, 0), np.maximum(y, 0)) + np.minimum(np.maximum(x, y), 0) - r


def sheet(us, vs, at, h=0.0, thick=1.5):
    """Pressed sheet: at(u, v, height) places the grid, h(u, v) is the embossing."""
    u, v = np.meshgrid(us, vs, indexing='ij')
    z = h(u, v) if callable(h) else np.full(u.shape, float(h))
    return slab(at(u, v, z), at(u, v, z - thick))


def fillet(path, r, n=5):
    """Bend a line of points with radius r at the inner points."""
    p, out = A(path), [A(path[0])]
    r = np.broadcast_to(r, len(p))
    for i in range(1, len(p) - 1):
        u, v = unit(p[i - 1] - p[i]), unit(p[i + 1] - p[i])
        half = np.arccos(np.clip(u @ v, -1, 1)) / 2
        if half > 1.55 or r[i] <= 0:
            out.append(p[i])
            continue
        d = min(r[i] / np.tan(half), np.linalg.norm(p[i - 1] - p[i]) * .49, np.linalg.norm(p[i + 1] - p[i]) * .49)
        rr = d * np.tan(half)
        c = p[i] + unit(u + v) * rr / np.sin(half)
        a, b = p[i] + u * d - c, p[i] + v * d - c
        w = np.arccos(np.clip(unit(a) @ unit(b), -1, 1))
        for t in np.linspace(0, 1, n + 1):
            out.append(c + (np.sin((1 - t) * w) * a + np.sin(t * w) * b) / np.sin(w))
    out.append(p[-1])
    out = A(out)
    return out[np.concatenate([[True], np.linalg.norm(np.diff(out, axis=0), axis=1) > 1e-3])]


def sweep(section, path, closed=False, up=(0, 0, 1), scale=None):
    """Move a section (a sideways, b towards up) along a path with mitred corners."""
    sec, p = ccw(section), A(path)
    m, n = len(p), len(sec)
    d = unit(np.roll(p, -1, 0) - p)
    if not closed:
        d[-1] = d[-2]
    d0 = np.roll(d, 1, 0)
    if not closed:
        d0[0] = d[0]
    t = unit(d + d0)
    side = np.empty_like(p)
    s = np.cross(t[0], A(up))
    if np.linalg.norm(s) < 1e-3:
        s = np.cross(t[0], (1, .3, 0))
    for i in range(m):                                       # carry the frame along without twist
        s = unit(s - (s @ t[i]) * t[i])
        side[i] = s
    if closed:                                               # spread the leftover twist
        e = unit(side[-1] - (side[-1] @ t[0]) * t[0])
        w = np.arctan2(np.cross(e, side[0]) @ t[0], e @ side[0])
        for i in range(m):
            a = w * i / m
            side[i] = side[i] * np.cos(a) + np.cross(t[i], side[i]) * np.sin(a)
    top = np.cross(side, t)
    k = 1 / np.maximum(np.einsum('ij,ij->i', t, d), .3)       # widen at mitres
    bend = unit(d - d0) * (np.linalg.norm(d - d0, axis=1, keepdims=True) > 1e-6)
    sc = np.ones(m) if scale is None else np.broadcast_to(scale, m)
    off = (sec[None, :, :1] * side[:, None] + sec[None, :, 1:] * top[:, None]) * sc[:, None, None]
    off = off + (np.einsum('ijk,ik->ij', off, bend) * (k - 1)[:, None])[..., None] * bend[:, None]
    P = (p[:, None] + off).reshape(-1, 3)
    i, j = np.meshgrid(np.arange(m if closed else m - 1), np.arange(n), indexing='ij')
    i, j = i.ravel(), j.ravel()
    q = lambda a, b: (a % m) * n + b % n
    T = [np.stack([q(i, j), q(i + 1, j), q(i + 1, j + 1)], 1), np.stack([q(i, j), q(i + 1, j + 1), q(i, j + 1)], 1)]
    if not closed:
        _, c, _ = earclip(sec)
        T += [c, c[:, ::-1] + (m - 1) * n]
    return P, np.concatenate(T)


def tube(path, r, n=12, bend=0, closed=False, scale=None, seg=5):
    p = fillet(path, bend, seg) if bend else A(path)
    return sweep(circle(r=r, n=n), p, closed, scale=scale)


def bar(path, w, h, bend=0, up=(0, 0, 1), r=2.0, seg=5):
    """Bar with a rectangular section, w sideways and h towards up."""
    p = fillet(path, bend, seg) if bend else A(path)
    return sweep(rect(-w / 2, -h / 2, w / 2, h / 2, min(r, w * .3, h * .3), 1), p, up=up)


def lathe(profile, at=(0, 0, 0), axis=(0, 1, 0), n=32, ring=False):
    """Turn a line of (radius, along the axis). Starts and ends on the axis, or is a closed ring."""
    q = A(profile)
    ax = unit(axis)
    u = unit(np.cross(ax, (0, 0, 1) if abs(ax[2]) < .9 else (1, 0, 0)))
    v = np.cross(ax, u)
    a = np.linspace(0, 2 * np.pi, n, endpoint=False)
    rad = np.cos(a)[:, None] * u + np.sin(a)[:, None] * v
    if not ring:
        if q[0, 0] > 1e-6:
            q = np.concatenate([[(0, q[0, 1])], q])
        if q[-1, 0] > 1e-6:
            q = np.concatenate([q, [(0, q[-1, 1])]])
    P, ids, k = [], [], 0
    for r, h in q:
        if r < 1e-6:
            P.append((A(at) + ax * h)[None])
            ids.append(np.full(n, k))
            k += 1
        else:
            P.append(A(at) + ax * h + rad * r)
            ids.append(np.arange(n) + k)
            k += n
    T = []
    for i in range(len(q) if ring else len(q) - 1):
        a0, a1 = ids[i], ids[(i + 1) % len(q)]
        b0, b1 = np.roll(a0, -1), np.roll(a1, -1)
        T += [np.stack([a0, a1, b1], 1), np.stack([a0, b1, b0], 1)]
    T = np.concatenate(T)
    ok = (T[:, 0] != T[:, 1]) & (T[:, 1] != T[:, 2]) & (T[:, 2] != T[:, 0])
    return np.concatenate(P), T[ok]


def cyl(a, b, r, n=20, bevel=1.0, r2=None):
    a, b = A(a), A(b)
    l = np.linalg.norm(b - a)
    r2 = r if r2 is None else r2
    e = min(bevel, r * .4, l * .4)
    q = [(r - e, 0), (r, e), (r2, l - e), (r2 - e, l)] if e > 0 else [(r, 0), (r2, l)]
    return lathe(q, a, b - a, n)


def box(lo, hi, bevel=1.5):
    lo, hi = A(lo), A(hi)
    e = min(bevel, *(hi - lo) * .4)
    return plate(rect(lo[0], lo[1], hi[0], hi[1]), XY(hi[2]), hi[2] - lo[2], e, back_bevel=e)


def bolt(at, axis, r=6, h=4, washer=True, stud=0):
    """Hexagon head with washer."""
    ax, parts, s = unit(axis), [], 0
    if washer:
        parts.append(lathe([(r * 1.3, 0), (r * 1.3, 1.2)], at, ax, 12))
        s = 1.2
    parts.append(lathe([(r, s), (r, s + h * .8), (r * .8, s + h)], at, ax, 6))
    if stud:
        parts.append(lathe([(r * .5, s + h), (r * .5, s + h + stud)], at, ax, 8))
    return parts


def coil(a, b, R, r, turns, n=9, per=18):
    """Coil spring with flat ends between two points."""
    a, b = A(a), A(b)
    ax = unit(b - a)
    u = unit(np.cross(ax, (1, .2, 0)))
    v = np.cross(ax, u)
    m = int(turns * per)
    s = np.linspace(0, 1, m + 1)
    w = s * turns * 2 * np.pi
    k = np.clip((s * turns - .75) / (turns - 1.5), 0, 1)
    l = np.linalg.norm(b - a) - 2 * r
    p = a + ax * (r + k * l)[:, None] + R * (np.cos(w)[:, None] * u + np.sin(w)[:, None] * v)
    return tube(p, r, n)


def mesh_wires(inside, u0, v0, u1, v1, at, pitch=7.0, w=1.5, t=1.2):
    """Expanded metal: two sets of slanted flat wires, clipped by inside(points)."""
    out = []
    for s in (1, -1):
        d = unit([1.0, .62 * s])
        nrm = np.array([-d[1], d[0]])
        c = A([(u0 + u1) / 2, (v0 + v1) / 2])
        L = np.hypot(u1 - u0, v1 - v0) / 2 + pitch
        for k in np.arange(-L, L, pitch):
            q = c + nrm * k + np.arange(-L, L, 2.0)[:, None] * d
            idx = np.flatnonzero(np.diff(np.concatenate([[0], inside(q).astype(int), [0]])))
            for a, b in zip(idx[::2], idx[1::2]):
                if b - a > 2:
                    e, f, o = q[a], q[b - 1], nrm * w / 2
                    out.append(plate([e - o, f - o, f + o, e + o], lambda z, h=0, s=s: at(z, np.asarray(h) + (.3 if s > 0 else 0)), t))
    return out


# ---- letters made of strokes on a 4 x 6 grid
O_ = [(1, 0), (3, 0), (4, 1), (4, 5), (3, 6), (1, 6), (0, 5), (0, 1), (1, 0)]
GLYPHS = {
    'A': [[(0, 0), (2, 6), (4, 0)], [(.7, 2), (3.3, 2)]], 'B': [[(0, 0), (0, 6), (2.6, 6), (3.6, 5.3), (3.6, 4), (2.6, 3.2), (0, 3.2)], [(2.6, 3.2), (4, 2.3), (4, .9), (2.8, 0), (0, 0)]],
    'C': [[(4, 5), (3, 6), (1, 6), (0, 5), (0, 1), (1, 0), (3, 0), (4, 1)]], 'E': [[(3.8, 6), (0, 6), (0, 0), (3.8, 0)], [(0, 3.1), (3, 3.1)]],
    'F': [[(3.8, 6), (0, 6), (0, 0)], [(0, 3.1), (3, 3.1)]], 'G': [[(4, 5), (3, 6), (1, 6), (0, 5), (0, 1), (1, 0), (3, 0), (4, 1), (4, 2.8), (2.4, 2.8)]],
    'H': [[(0, 0), (0, 6)], [(4, 0), (4, 6)], [(0, 3.1), (4, 3.1)]], 'I': [[(1, 0), (1, 6)]], 'L': [[(0, 6), (0, 0), (3.6, 0)]],
    'M': [[(0, 0), (0, 6), (2.2, 2.4), (4.4, 6), (4.4, 0)]], 'N': [[(0, 0), (0, 6), (4, 0), (4, 6)]], 'O': [O_],
    'P': [[(0, 0), (0, 6), (2.8, 6), (4, 5.1), (4, 3.6), (2.8, 2.7), (0, 2.7)]], 'R': [[(0, 0), (0, 6), (2.8, 6), (4, 5.1), (4, 3.7), (2.8, 2.9), (0, 2.9)], [(2.4, 2.9), (4, 0)]],
    'S': [[(4, 5), (3, 6), (1, 6), (0, 5), (0, 4), (1, 3.2), (3, 2.8), (4, 2), (4, 1), (3, 0), (1, 0), (0, 1)]], 'T': [[(0, 6), (4, 6)], [(2, 6), (2, 0)]],
    'U': [[(0, 6), (0, 1), (1, 0), (3, 0), (4, 1), (4, 6)]], 'Y': [[(0, 6), (2, 3), (4, 6)], [(2, 3), (2, 0)]], 'Z': [[(0, 6), (4, 6), (0, 0), (4, 0)]],
    '0': [O_], '1': [[(.4, 4.6), (2, 6), (2, 0)]], '2': [[(0, 5), (1, 6), (3, 6), (4, 5), (4, 3.8), (0, 0), (4, 0)]],
    '3': [[(0, 5.2), (1, 6), (3, 6), (4, 5), (4, 4), (3, 3.2), (1.6, 3.2)], [(3, 3.2), (4, 2.3), (4, 1), (3, 0), (1, 0), (0, .8)]], '4': [[(3, 0), (3, 6), (0, 1.6), (4, 1.6)]],
    '5': [[(3.8, 6), (.4, 6), (.2, 3.2), (2.8, 3.6), (4, 2.6), (4, 1), (3, 0), (1, 0), (0, .8)]], '6': [[(3.6, 5.4), (3, 6), (1, 6), (0, 5), (0, 1), (1, 0), (3, 0), (4, 1), (4, 2.6), (3, 3.5), (1, 3.5), (0, 2.6)]],
    '7': [[(0, 6), (4, 6), (1.4, 0)]], '8': [[(1, 3.2), (.2, 4), (.2, 5.2), (1, 6), (3, 6), (3.8, 5.2), (3.8, 4), (3, 3.2), (1, 3.2), (0, 2.3), (0, .9), (1, 0), (3, 0), (4, .9), (4, 2.3), (3, 3.2)]],
    '9': [[(.4, .6), (1, 0), (3, 0), (4, 1), (4, 5), (3, 6), (1, 6), (0, 5), (0, 3.4), (1, 2.5), (3, 2.5), (4, 3.4)]], '-': [[(.6, 2.9), (3.4, 2.9)]], ' ': [],
    'k': [[(0, 0), (0, 6)], [(3, 4), (0, 1.6)], [(1.2, 2.6), (3.2, 0)]], 'm': [[(0, 0), (0, 4)], [(0, 3), (1, 4), (2, 3), (2, 0)], [(2, 3), (3, 4), (4, 3), (4, 0)]]}


def text(s, height, at, stroke=.8, depth=1.0, space=1.7, width=1.0):
    """Letters as raised strokes, centred on (0, 0) of the plane."""
    k, x, runs = height / 6, 0.0, []
    for ch in s:
        g = GLYPHS[ch]
        runs += [[(x + p[0], p[1]) for p in l] for l in g]
        x += max([p[0] for l in g for p in l], default=2.4) + space
    w, out = x - space, []
    quad = lambda a, b, c, d: [np.stack([a, b, c], 1), np.stack([a, c, d], 1)]
    for l in runs:
        q = (A(l) - [w / 2, 3]) * [k * width, k]
        closed = np.allclose(q[0], q[-1])
        q = q[:-1] if closed else q
        e = unit(np.roll(q, -1, 0) - q)
        if not closed:
            e[-1] = e[-2]
        e0 = np.roll(e, 1, 0)
        if not closed:
            e0[0] = e[0]
            q = q.copy()
            q[0] -= e[0] * stroke * k / 2
            q[-1] += e[-1] * stroke * k / 2
        nn = unit(e + e0)
        n = np.stack([-nn[:, 1], nn[:, 0]], 1) / np.maximum((nn * e).sum(1), .45)[:, None] * stroke * k / 2
        m = len(q)
        i = np.arange(m if closed else m - 1)
        j = (i + 1) % m
        P = np.concatenate([at(q + n, 0), at(q - n, 0), at(q + n, -depth), at(q - n, -depth)])
        T = quad(i, i + m, j + m, j) + quad(i + 2 * m, j + 2 * m, j + 3 * m, i + 3 * m) + quad(i, j, j + 2 * m, i + 2 * m) + quad(i + m, i + 3 * m, j + 3 * m, j + m)
        if not closed:
            z = np.array([0])
            T += quad(z, z + 2 * m, z + 3 * m, z + m) + quad(z + m - 1, z + 2 * m - 1, z + 4 * m - 1, z + 3 * m - 1)
        out.append((P, np.concatenate(T)))
    return out


# ---- collecting
def volume(p, t):
    c = p.mean(0)
    a, b, d = p[t[:, 0]] - c, p[t[:, 1]] - c, p[t[:, 2]] - c
    return np.einsum('ij,ij->i', a, np.cross(b, d)).sum() / 6


def leaks(p, t):
    """Edges that do not have exactly one neighbour running the other way."""
    e = np.concatenate([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]])
    n = len(p)
    k, r = e[:, 0] * n + e[:, 1], e[:, 1] * n + e[:, 0]
    k0, c = np.unique(k, return_counts=True)
    return int((c > 1).sum() + (~np.isin(k, r)).sum())


def corner_normals(p, t, angle):
    """One normal per triangle corner: neighbours round the point that differ by less than the angle."""
    fn = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
    ar = np.linalg.norm(fn, axis=1)
    un = fn / np.maximum(ar, 1e-12)[:, None]
    key = np.unique(np.round(p, 3), axis=0, return_inverse=True)[1].reshape(-1)
    v, f = key[t].ravel(), np.repeat(np.arange(len(t)), 3)
    o = np.argsort(v, kind='stable')
    _, start, cnt = np.unique(v[o], return_index=True, return_counts=True)
    N, c = np.zeros((len(v), 3)), np.cos(np.radians(angle))
    for m in np.unique(cnt):
        ids = o[start[cnt == m][:, None] + np.arange(m)]      # corners round points with m corners
        for a in range(0, len(ids), 4000):
            b = ids[a:a + 4000]
            u = un[f[b]]
            w = (np.einsum('ijk,ilk->ijl', u, u) > c) * ar[f[b]][:, None]
            N[b] = np.einsum('ijl,ilk->ijk', w, u)
    N = N.reshape(-1, 3, 3)
    l = np.linalg.norm(N, axis=2, keepdims=True)
    return np.where(l > 1e-12, N / np.maximum(l, 1e-12), un[:, None])


class Out:
    """Finished pieces: corner points (n, 3, 3), corner normals, material and mesh name."""
    def __init__(self):
        self.items, self.bad = [], []

    def add(self, material, parts, group='Body', mirror=False, angle=38, name=''):
        for p, t in [parts] if isinstance(parts, tuple) else parts:
            p, t = A(p), np.asarray(t, np.int64)
            l = leaks(p, t)
            if l:
                self.bad.append((name or material, group, l, len(t)))
            if volume(p, t) < 0:
                t = t[:, ::-1]
            a = np.linalg.norm(np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]), axis=1)
            t = t[a > 1e-4]
            n, q = corner_normals(p, t, angle), p[t]
            self.items.append((q, n, material, group))
            if mirror:
                f = np.array([1, -1, 1.0])
                g = group[:-1] + 'R' if mirror == 'LR' else group      # BoardL -> BoardR
                self.items.append(((q * f)[:, ::-1], (n * f)[:, ::-1], material, g))


def move(parts, m=np.eye(3), o=(0, 0, 0)):
    return [(A(p) @ A(m).T + A(o), t) for p, t in ([parts] if isinstance(parts, tuple) else parts)]


def turn(axis, deg):
    a = np.radians(deg)
    c, s = np.cos(a), np.sin(a)
    return {'x': A([[1, 0, 0], [0, c, -s], [0, s, c]]), 'y': A([[c, 0, s], [0, 1, 0], [-s, 0, c]]), 'z': A([[c, -s, 0], [s, c, 0], [0, 0, 1]])}[axis]
