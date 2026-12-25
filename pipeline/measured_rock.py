"""Rock beside measured roads: relief on the steep sides, nets, rockfall fences and the faces of retaining walls.

The shape comes from the 0.5 m terrain (measured.Faces). What the terrain cannot show is added by rule and never moves the
rock towards the road: blocks, ledges and cracks as the quartz porphyry of Bozen breaks. Fences stand where the official
register has them; nets and the look of the walls are assumed (`basis` in the data says so).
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


def resample(f):
    """The steep side as a grid with even steps up the face: points, normals and which of them count."""
    P = np.nan_to_num(np.dstack([f['xz'][..., 0], f['y'], f['xz'][..., 1]]))
    n = len(P)
    arc = np.concatenate([np.zeros((n, 1)), np.cumsum(np.linalg.norm(np.diff(P, axis=1), axis=2), axis=1)], axis=1)
    cols = int(np.clip(np.ceil(np.percentile(arc[:, -1], 90) / STEP) + 1, len(f['offs']), 110))
    share = nd.gaussian_filter1d(arc / np.maximum(arc[:, -1:], 1e-6), 3, axis=0, mode='nearest')
    u = np.linspace(0, 1, cols)
    Q, off, own = np.empty((n, cols, 3)), np.empty((n, cols)), np.empty((n, cols), bool)
    for r in range(n):
        for k in range(3):
            Q[r, :, k] = np.interp(u, share[r], P[r, :, k])
        off[r] = np.interp(u, share[r], f['offs'])
        i = np.clip(np.searchsorted(share[r], u, side='right') - 1, 0, len(f['offs']) - 2)
        own[r] = f['own'][r, i] & f['own'][r, i + 1]
    # twice as many rows
    rows = np.arange(0, n - .5, STEP)
    lo = np.minimum(rows.astype(int), n - 2)
    t = (rows - lo)[:, None]
    Q = Q[lo] * (1 - t[..., None]) + Q[lo + 1] * t[..., None]
    off = off[lo] * (1 - t) + off[lo + 1] * t
    return Q, off, own[lo] & own[lo + 1], f['s'][0] + rows


def normals(P, like=None):
    """Normals of a grid. They point up, or to the same side as others: carved rock hangs over here and there."""
    n = np.cross(np.gradient(P, axis=0), np.gradient(P, axis=1))
    side = n[..., 1:2] if like is None else (n * like).sum(2, keepdims=True)
    n *= np.where(side < 0, -1, 1)
    return n / np.maximum(np.linalg.norm(n, axis=2), 1e-9)[..., None]


def carve(f):
    """The finished surface of a steep side: P, normals, ok, and the depth of the relief."""
    P, off, own, s = resample(f)
    n = normals(np.stack([nd.gaussian_filter(P[..., k], 1.2, mode='nearest') for k in range(3)], -1))
    # only rock gets relief: none on banks, at the rims and at the verge
    strong = np.clip((np.degrees(np.arccos(np.clip(n[..., 1], -1, 1))) - 42) / 14, 0, 1)
    rim = nd.distance_transform_edt(np.pad(own, 1))[1:-1, 1:-1] * STEP
    strong *= np.clip((rim - .4) / 1.2, 0, 1) * np.clip((off - f['offs'][0]) / .5, 0, 1)
    d = np.zeros(own.shape)
    on = (strong > 0) & own
    d[on] = relief(P[on]) * strong[on]
    # away from the road, never towards it: a drop goes down and in, a cliff goes back
    P = P - n * d[..., None]
    P[:, -1, 1] -= .3           # the rim dips into the land
    return dict(p=P, n=normals(P, n), ok=own, s=s, off=off, strong=strong)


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
