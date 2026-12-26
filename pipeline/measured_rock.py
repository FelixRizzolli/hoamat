"""Rock beside measured roads: relief on the steep sides, nets, rockfall fences and the faces of retaining walls.

The shape comes from the 0.5 m terrain (measured.Faces). What the terrain cannot show is added by rule and never moves the
rock towards the road: blocks, ledges and cracks as the quartz porphyry of Bozen breaks. Fences stand where the official
register has them; nets and the look of the walls are assumed (`basis` in the data says so).
Many of these points lie on flat blocks: thin() leaves them out of the mesh.
"""
import numpy as np
from scipy import ndimage as nd

import roadnet

STEP = .5           # metres between two points of the rock, along the road and up the face
DEEP = .55          # deepest hollow
NET, TILE = .14, 3.  # the net hangs this far in front of the rock; size of its texture


def noise(cell, seed):
    """A random number 0..1 for whole-numbered cells, the same on every computer."""
    c = np.asarray(cell, np.int64)
    h = (c[..., 0] * 73856093 ^ c[..., 1] * 19349663 ^ c[..., 2] * 83492791 ^ seed * 2654435761) & 0xffffffff
    h = ((h ^ h >> 15) * 2246822519) & 0xffffffff
    h = ((h ^ h >> 13) * 3266489917) & 0xffffffff
    return (h ^ h >> 16) / 2 ** 32


def blocks(p, size, seed):
    """Which block a point belongs to, as a random number, and how near the crack beside it is (0 on the crack)."""
    q = p / size
    base = np.floor(q).astype(np.int64)
    first, second, value = np.full(len(p), 9.), np.full(len(p), 9.), np.zeros(len(p))
    for i in range(-1, 2):
        for j in range(-1, 2):
            for k in range(-1, 2):
                c = base + [i, j, k]
                at = c + np.stack([noise(c, seed + n) for n in range(3)], -1) * .8 + .1
                d = np.sqrt(((q - at) ** 2).sum(1))
                near = d < first
                second = np.where(near, first, np.minimum(second, d))
                value = np.where(near, noise(c, seed + 7), value)
                first = np.where(near, d, first)
    return value, np.clip((second - first) * 4, 0, 1)


def relief(p):
    """How deep the rock lies behind its smooth shape, 0..DEEP."""
    warp = np.stack([np.sin(p[:, 1] * .9 + p[:, 2] * .5), np.sin(p[:, 0] * .7 + p[:, 2] * .8), np.sin(p[:, 0] * .8 - p[:, 1] * .6)], -1) * .25
    q = p + warp
    big, crack = blocks(q, np.array([1.7, 2.6, 1.7]), 1)
    small, _ = blocks(q, np.array([.8, 1., .8]), 11)
    # ledges: the face steps back every few metres of height
    level = (p[:, 1] + 1.3 * np.sin(p[:, 0] * .11) + 1.1 * np.sin(p[:, 2] * .13)) / 3.1
    ledge = level - np.floor(level)
    d = .27 * big + .1 * small + .1 * (1 - crack) + .12 * ledge
    return np.clip(d, 0, DEEP)


def join(faces, nearest_on, band=3.):
    """Where the sides of two bends meet, each knows the land between them from its own cross sections, up to 1.7 m apart.
    Near the middle both take the same mixed height, so that there is one surface and no ragged edge."""
    before = [f['y'].copy() for f in faces]
    count = 0
    for f in faces:
        f['calm'] = np.ones(f['y'].shape)       # 0 where another side lies in the same place: no relief there
    for a, f in enumerate(faces):
        depth = (f['free'] - f['offs']) / 2         # metres to the middle line, negative behind it
        rows, cols = np.nonzero((depth < band) & (f['free'] < 90) & np.isfinite(f['y']))
        if not len(rows):
            continue
        q = f['xz'][rows, cols]
        for b, g in enumerate(faces):
            low, high = np.array(g['box'][0]) - 1, np.array(g['box'][1]) + 1
            near = np.flatnonzero(((q > low) & (q < high)).all(1)) if a != b else []
            if not len(near):
                continue
            r = g['road']
            # only its own stretch: the nearest point of the whole road may lie on this bend
            line = np.c_[r.at(g['s'], r.p[:, 0]), r.at(g['s'], r.p[:, 1])]
            s, d, off, _ = nearest_on(line, g['s'], q[near])
            e = d - r.at(s, r.w) / 2
            on = (off * g['sign'] > 0) & (e >= g['offs'][0]) & (e < g['offs'][-1]) & (s > g['s'][0]) & (s < g['s'][-1])
            near, s, e = near[on], s[on], e[on]
            row = np.clip((s - g['s'][0]).astype(int), 0, len(g['s']) - 2)
            u = np.clip(s - g['s'][0] - row, 0, 1)
            col = np.clip(np.searchsorted(g['offs'], e) - 1, 0, len(g['offs']) - 2)
            v = (e - g['offs'][col]) / (g['offs'][col + 1] - g['offs'][col])
            y = before[b]
            other = (y[row, col] * (1 - v) + y[row, col + 1] * v) * (1 - u) + (y[row + 1, col] * (1 - v) + y[row + 1, col + 1] * v) * u
            i, k = rows[near], cols[near]
            w = np.clip(.5 - depth[i, k] / band / 2, 0, 1)
            own = before[a][i, k]
            good = np.isfinite(other) & (np.abs(other - own) < np.where(f['offs'][k] < 3, 4, 12))
            f['y'][i[good], k[good]] = (own + (other - own) * w)[good]
            f['calm'][i[good], k[good]] = np.clip((depth[i, k][good] - 1.2) / (band - 1.2), 0, 1)
            # and they lap over each other by about three metres, so that no gap stays
            lap = good & (depth[i, k] <= -.5) & (depth[i, k] > -1.8)
            f['own'][i[lap], k[lap]] = True
            count += int(good.sum())
    return count


def resample(f):
    """The steep side as a grid with even steps up the face: points, normals and which of them count."""
    P = np.nan_to_num(np.dstack([f['xz'][..., 0], f['y'], f['xz'][..., 1]]))
    n = len(P)
    arc = np.concatenate([np.zeros((n, 1)), np.cumsum(np.linalg.norm(np.diff(P, axis=1), axis=2), axis=1)], axis=1)
    want = max(np.percentile(arc[:, -1], 90) / STEP, len(f['offs']) / 2)
    cols = next((n for n in (8, 16, 32, 64) if want < n * 1.4), 128) + 1        # thin() needs a power of two
    share = nd.gaussian_filter1d(arc / np.maximum(arc[:, -1:], 1e-6), 3, axis=0, mode='nearest')
    u = np.linspace(0, 1, cols)
    Q, off, own, calm = np.empty((n, cols, 3)), np.empty((n, cols)), np.empty((n, cols), bool), np.ones((n, cols))
    for r in range(n):
        for k in range(3):
            Q[r, :, k] = np.interp(u, share[r], P[r, :, k])
        off[r] = np.interp(u, share[r], f['offs'])
        if 'calm' in f:
            calm[r] = np.interp(u, share[r], f['calm'][r])
        i = np.clip(np.searchsorted(share[r], u, side='right') - 1, 0, len(f['offs']) - 2)
        own[r] = f['own'][r, i] & f['own'][r, i + 1]
    # twice as many rows
    rows = np.arange(0, n - .5, STEP)
    lo = np.minimum(rows.astype(int), n - 2)
    t = (rows - lo)[:, None]
    Q = Q[lo] * (1 - t[..., None]) + Q[lo + 1] * t[..., None]
    off = off[lo] * (1 - t) + off[lo + 1] * t
    calm = calm[lo] * (1 - t) + calm[lo + 1] * t
    return Q, off, own[lo] & own[lo + 1], f['s'][0] + rows, calm


def normals(P, like=None):
    """Normals of a grid. They point up, or to the same side as others: carved rock hangs over here and there."""
    n = np.cross(np.gradient(P, axis=0), np.gradient(P, axis=1))
    side = n[..., 1:2] if like is None else (n * like).sum(2, keepdims=True)
    n *= np.where(side < 0, -1, 1)
    return n / np.maximum(np.linalg.norm(n, axis=2), 1e-9)[..., None]


def carve(f):
    """The finished surface of a steep side: P, normals, ok, and the depth of the relief."""
    P, off, own, s, calm = resample(f)
    n = normals(np.stack([nd.gaussian_filter(P[..., k], 1.2, mode='nearest') for k in range(3)], -1))
    # only rock gets relief: none on banks, at the rims and at the verge
    strong = np.clip((np.degrees(np.arccos(np.clip(n[..., 1], -1, 1))) - 42) / 14, 0, 1)
    rim = nd.distance_transform_edt(np.pad(own, 1))[1:-1, 1:-1] * STEP
    strong *= np.clip((rim - .4) / 1.2, 0, 1) * np.clip((off - f['offs'][0]) / .5, 0, 1)
    strong *= calm
    d = np.zeros(own.shape)
    on = (strong > 0) & own
    d[on] = relief(P[on]) * strong[on]
    d = nd.gaussian_filter(d, .8)          # no knife edges: their shadows look like holes
    # away from the road, never towards it: a drop goes down and in, a cliff goes back
    P = P - n * d[..., None]
    P[:, -1, 1] -= .3 * calm[:, -1]           # the rim dips into the land
    return dict(p=P, n=normals(P, n), ok=own, s=s, off=off, strong=strong, calm=calm)


def thin(P, ok, tol):
    """Triangles over a grid of points: many where the shape bends, few where it is flat, without cracks between them.
    The grid is cut into right-angled triangles, halved again and again until none is more than tol away from the points.
    P: rows x (2^k + 1) x 3, ok: which points count, tol: rows x columns, metres. Returns m x 3 numbers of points."""
    n = P.shape[1] - 1
    rows = int(np.ceil(max(len(P) - 1, 1) / n)) * n + 1
    more = rows - len(P)
    P = np.concatenate([P, np.repeat(P[-1:], more, 0)])
    good = ok[:-1, :-1] & ok[1:, :-1] & ok[:-1, 1:] & ok[1:, 1:]
    good = np.concatenate([good, np.zeros((more, n), bool)])
    tol = np.concatenate([tol, np.repeat(tol[-1:], more, 0)])
    # all points at the border between good and missing squares stay
    around = np.pad(good.astype(int), 1, mode='edge')
    count = around[:-1, :-1] + around[1:, :-1] + around[:-1, 1:] + around[1:, 1:]
    E = np.where((count > 0) & (count < 4), np.inf, 0)
    gap = lambda i, j, di, dj: np.linalg.norm(P[i, j] - (P[i - di, j - dj] + P[i + di, j + dj]) / 2, axis=-1) / tol[i, j]

    def raise_to(i, j, own, near):
        value = np.maximum(E[i, j], np.where(count[i, j] > 0, own, 0))
        for di, dj in near:
            a, b = i + di, j + dj
            inside = (a >= 0) & (a < rows) & (b >= 0) & (b <= n)
            value = np.maximum(value, np.where(inside, E[a.clip(0, rows - 1), b.clip(0, n)], 0))
        E[i, j] = value
    s = 1
    while s < n:
        h = s // 2
        low = [(h, h), (h, -h), (-h, h), (-h, -h)] if h else []
        i, j = np.meshgrid(np.arange(s, rows, 2 * s), np.arange(0, n + 1, 2 * s), indexing='ij')
        raise_to(i, j, gap(i, j, s, 0), low)
        i, j = np.meshgrid(np.arange(0, rows, 2 * s), np.arange(s, n + 1, 2 * s), indexing='ij')
        raise_to(i, j, gap(i, j, 0, s), low)
        # the middle of a square: its diagonal starts in the middle of the next larger square
        i, j = np.meshgrid(np.arange(s, rows, 2 * s), np.arange(s, n + 1, 2 * s), indexing='ij')
        same = ((i // (2 * s)) % 2) == ((j // (2 * s)) % 2) if 2 * s < n else np.ones(i.shape, bool)
        raise_to(i, j, np.where(same, gap(i, j, s, s), gap(i, j, s, -s)), [(s, 0), (-s, 0), (0, s), (0, -s)])
        s *= 2
    top = np.arange(0, rows - 1, n)
    o, e = np.zeros(len(top), int), np.full(len(top), n)
    a = np.concatenate([np.c_[top, o], np.c_[top + n, e]])
    b = np.concatenate([np.c_[top + n, e], np.c_[top, o]])
    c = np.concatenate([np.c_[top + n, o], np.c_[top, e]])
    out = []
    while len(a):
        m = a + b
        whole = (m % 2 == 0).all(1)
        m = m // 2
        split = whole & (E[m[:, 0], m[:, 1]] > 1)
        out.append(np.stack([a[~split], b[~split], c[~split]], 1))
        a, b, c, m = a[split], b[split], c[split], m[split]
        a, b, c = np.concatenate([c, b]), np.concatenate([a, c]), np.concatenate([m, m])
    t = np.concatenate(out)
    cell = np.floor(t.mean(1)).astype(int)
    t = t[good[cell[:, 0], cell[:, 1]]]
    return t[..., 0] * (n + 1) + t[..., 1]


def rim(tri, width):
    """The outer edges of a set of triangles, without the one along the road (column 0)."""
    e = np.sort(np.concatenate([tri[:, [0, 1]], tri[:, [1, 2]], tri[:, [2, 0]]]), axis=1)
    e, count = np.unique(e, axis=0, return_counts=True)
    e = e[count == 1]
    return e[(e % width).max(1) > 0]


def net_of(face, f, b):
    """A net in front of a carved face: it spans the hollows, so it is smoother than the rock."""
    rows = np.flatnonzero((face['s'] >= b['start']) & (face['s'] <= b['end']))
    if len(rows) < 8:
        return None
    P, n = face['p'][rows], face['n'][rows]
    near = np.stack([nd.gaussian_filter(P[..., k], 1.6, mode='nearest') for k in range(3)], -1)
    n = normals(near, n)
    ahead = nd.maximum_filter(((P - near) * n).sum(2), 5)
    q = near + n * (np.maximum(ahead, 0) + NET)[..., None]
    # it begins half a metre above the road, out of the lane
    base = P[:, :1, 1]
    ok = face['ok'][rows] & (face['strong'][rows] > .1) & (P[..., 1] > base + .5) & (face['off'][rows] > .95)
    u = np.cumsum(np.r_[0, np.linalg.norm(np.diff(q[:, 0], axis=0), axis=1)])
    v = np.concatenate([np.zeros((len(q), 1)), np.cumsum(np.linalg.norm(np.diff(q, axis=1), axis=2), axis=1)], axis=1)
    return dict(p=q, n=n, ok=ok, uv=np.dstack([np.repeat(u[:, None], q.shape[1], 1), v]) / TILE)


def sheet(b, face, material):
    """Send a grid of points to the tile meshes, one row after the other."""
    P, n, ok, uv = face['p'], face['n'], face['ok'], face.get('uv')
    width = P.shape[1]
    good = ok[:-1, :-1] & ok[1:, :-1] & ok[:-1, 1:] & ok[1:, 1:]
    for k in np.flatnonzero(b.here(P[:-1, 0][:, [0, 2]], 0)):
        cols = np.flatnonzero(good[k])
        if not len(cols):
            continue
        pos, nor = P[k:k + 2].reshape(-1, 3), n[k:k + 2].reshape(-1, 3)
        quad = np.stack([cols, cols + 1, cols + width, cols + width + 1], 1)
        tri = quad[:, [0, 1, 2, 1, 3, 2]].reshape(-1, 3)
        b.emit('Rock', material, pos, nor, [pos[:, [0, 2]] / 100 if uv is None else uv[k:k + 2].reshape(-1, 2)], tri)
    return good


def box(b, material, at, along, up, size):
    """A beam: middle of its foot, two directions, size (along, up, across)."""
    across = np.cross(along, up)
    corner = lambda i, j, k: at + along * size[0] * (i - .5) + up * size[1] * j + across * size[2] * (k - .5)
    for n, quad in ((along, [(1, j, k) for j in (0, 1) for k in (0, 1)]), (-along, [(0, j, k) for j in (0, 1) for k in (0, 1)]),
                    (across, [(i, j, 1) for i in (0, 1) for j in (0, 1)]), (-across, [(i, j, 0) for i in (0, 1) for j in (0, 1)]),
                    (up, [(i, 1, k) for i in (0, 1) for k in (0, 1)])):
        b.emit('Rock', material, np.array([corner(*q) for q in quad]), np.tile(n, (4, 1)), [np.zeros((4, 2))], np.array([[0, 1, 2], [1, 3, 2]]))


FENCES = dict(elastic=(4., 8.), ropes=(2.5, 4.), panels=(2.5, 4.))      # height, distance of the posts: assumed


def fence(b, f):
    """A rockfall fence of the register: steel posts with a net between them, or with ropes."""
    height, gap = FENCES[f['model']]
    p = np.array(f['points'], float)
    if not b.here(p[:1], 0)[0]:
        return
    s = roadnet.arc(p)
    u = np.linspace(0, s[-1], max(2, int(round(s[-1] / gap)) + 1))
    fine = np.unique(np.r_[u, np.arange(0, s[-1], 1.)])
    q = np.c_[np.interp(fine, s, p[:, 0]), np.interp(fine, s, p[:, 1])]
    y = b.land(q[:, 0], q[:, 1])
    foot = np.interp(u, fine, y)
    at = np.c_[np.interp(u, s, p[:, 0]), foot - .4, np.interp(u, s, p[:, 1])]
    d = np.gradient(at[:, [0, 2]], axis=0)
    d /= np.maximum(np.hypot(*d.T), 1e-9)[:, None]
    up = np.array([0, 1., 0])
    for a, t in zip(at, d):
        box(b, 'M_Steel', a, np.array([t[0], 0, t[1]]), up, (.16, height + .4, .16))
    top = np.interp(fine, u, foot + height - .05)       # the net hangs straight from post to post and reaches the ground
    low = np.minimum(y + .05, top - .5)
    rope = [0, .25, .5, .75, 1.] if f['model'] == 'ropes' else [0, 1.]
    for share in rope:
        for k in range(len(fine) - 1):
            a, c = (np.array([q[j, 0], low[j] + (top[j] - low[j]) * share, q[j, 1]]) for j in (k, k + 1))
            t = c - a
            size = np.linalg.norm(t)
            if size > .01:
                t = t / size
                box(b, 'M_Steel', (a + c) / 2, t, np.cross(np.cross(t, up), t), (size, .03, .03))
    if f['model'] != 'ropes':
        P = np.stack([np.c_[q[:, 0], low, q[:, 1]], np.c_[q[:, 0], top, q[:, 1]]], 1)
        t = np.gradient(q, axis=0)
        n = np.c_[-t[:, 1], np.zeros(len(t)), t[:, 0]]
        n /= np.maximum(np.linalg.norm(n, axis=1), 1e-9)[:, None]
        uv = np.dstack([np.c_[fine, fine], np.c_[low - low, top - low]]) / TILE
        for k in range(len(q) - 1):
            b.emit('Rock', 'M_RockNet', P[k:k + 2].reshape(-1, 3), np.repeat(n[k:k + 2], 2, 0), [uv[k:k + 2].reshape(-1, 2)], np.array([[0, 1, 2], [1, 3, 2]]))


def beside_lanes(f, lines, room=1.2):
    """The parts of a fence that do not stand on a road. Over a tunnel mouth it may cross the line of the road."""
    p = np.array(f['points'], float)
    free = np.full(len(p), 99.)
    for l in lines:
        if l['cls'] != roadnet.RIVER:
            d = np.hypot(l['p'][:, None, 0] - p[None, :, 0], l['p'][:, None, 1] - p[None, :, 1])
            free = np.minimum(free, (d - l['w'][:, None] / 2).min(0))
    lab, n = nd.label(free > room)
    return [dict(f, points=p[lab == i].tolist()) for i in range(1, n + 1) if (lab == i).sum() > 2]
