"""Junctions without steps, for builds with a survey.

Where steep village streets meet, each street brings its own slope, and the pieces of asphalt of one junction can meet with a
step that a wheel feels. Around such a step the finished surface is blended into one smooth sheet; kerbs and markings follow.
"""
import numpy as np
from scipy.spatial import cKDTree

LOW, WORK, HIGH = .06, .1, .6     # a step is higher than LOW, one above WORK is repaired; more than HIGH is another level
NEAR = .2               # two points of asphalt this close belong to the same place
SEARCH, REACH = 14., 8.
SIGMA = 1.6
SMALL, SHORT = .012, 4.  # low steps are blended over a shorter way


def samples(t, step=.3):
    """Points on triangles (n x 3 x 3), about one every `step` metres."""
    size = np.ceil(np.linalg.norm(t - np.roll(t, 1, axis=1), axis=2).max(1) / step).astype(int).clip(1, 60)
    out = [np.zeros((0, 3))]
    for m in np.unique(size):
        w = np.array([[i, j, m - i - j] for i in range(m + 1) for j in range(m + 1 - i)]) / m
        out.append(np.einsum('kc,tcd->tkd', w, t[size == m]).reshape(-1, 3))
    return np.concatenate(out)


def small_steps(t):
    """The same for steps from SMALL up, too low for a wheel, but lamps throw a row of shadows from them. The slope of the road
    itself is taken off."""
    n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
    t, n = t[np.abs(n[:, 1]) > 1e-6], n[np.abs(n[:, 1]) > 1e-6]
    size = np.ceil(np.linalg.norm(t - np.roll(t, 1, axis=1), axis=2).max(1) / .15).astype(int).clip(1, 80)
    q, g = [np.zeros((0, 3))], [np.zeros((0, 2))]
    for m in np.unique(size):
        w = np.array([[i, j, m - i - j] for i in range(m + 1) for j in range(m + 1 - i) if 0 in (i, j, m - i - j)]) / m
        k = size == m
        q.append(np.einsum('kc,tcd->tkd', w, t[k]).reshape(-1, 3))
        g.append(np.repeat(-n[k][:, [0, 2]] / n[k][:, 1:2], len(w), axis=0))
    q, g = np.concatenate(q), np.concatenate(g)
    i, j = cKDTree(q[:, [0, 2]]).query_pairs(.1, output_type='ndarray').T
    off = q[j][:, [0, 2]] - q[i][:, [0, 2]]
    rise = q[j, 1] - q[i, 1]
    d = np.minimum(np.abs(rise - (off * g[i]).sum(1)), np.abs(rise - (off * g[j]).sum(1)))
    k = (d > SMALL) & (np.abs(rise) < HIGH)
    return (q[i[k]] + q[j[k]]) / 2, d[k]


def steps(q):
    """Middles and heights of all places in the points q where the surface jumps."""
    tree = cKDTree(q[:, [0, 2]])
    i, j = tree.query_pairs(NEAR, output_type='ndarray').T
    d = np.abs(q[i, 1] - q[j, 1])
    k = d > LOW
    return (q[i[k]] + q[j[k]]) / 2, d[k]


def level(tiles, origin, junctions):
    """Moves the points of the meshes around every step at the junctions (x, z)."""
    tri, own, arrays = [], [], []
    for key, mesh in tiles.items():
        if key[0] != 'Road':
            continue
        for material, part in mesh.parts.items():
            for k in range(len(part['pos'])):
                arrays.append((part['pos'], k, origin[key], material == 'M_Asphalt'))
        part = mesh.parts.get('M_Asphalt')
        if part and part['idx']:
            tri.append(np.concatenate(part['pos'])[np.concatenate(part['idx'])] + origin[key])
    tri = np.concatenate(tri)
    n = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
    tri = tri[np.abs(n[:, 1]) > .5 * np.linalg.norm(n, axis=1)]
    middle = cKDTree(tri.mean(1)[:, [0, 2]])
    points = np.concatenate([a[k] + o for a, k, o, _ in arrays])
    first = np.cumsum([0] + [len(a[k]) for a, k, _, _ in arrays])
    asphalt = np.concatenate([np.full(len(a[k]), road) for a, k, _, road in arrays])
    spots, moved = [], np.zeros(len(points))
    for at in junctions:
        near = middle.query_ball_point(at, SEARCH + 4)
        if len(near) < 2:
            continue
        where, high = steps(samples(tri[near]))
        if len(where) and WORK < high.max() < HIGH:      # above HIGH there is a road above another one
            spots.append((where, high.max(), REACH))
        if not len(where) or high.max() < HIGH:
            where, high = small_steps(tri[near])
            if len(where):
                spots.append((where, high.max(), SHORT))
    if spots:
        one = lambda q: q[np.unique(np.round(q[:, [0, 2]] / .3), axis=0, return_index=True)[1]]
        w, near = np.zeros(len(points)), np.zeros(len(points), bool)
        for reach in (REACH, SHORT):
            where = [q for q, _, r in spots if r == reach]
            if not where:
                continue
            where = one(np.concatenate(where))
            far, i = cKDTree(where[:, [0, 2]]).query(points[:, [0, 2]], distance_upper_bound=reach)
            k = np.flatnonzero(np.isfinite(far))
            k = k[np.abs(points[k, 1] - where[i[k], 1]) < 2.5]
            w[k], near[k] = np.maximum(w[k], 1 - far[k] / reach), True
        k = np.flatnonzero(near)
        w = w[k]
        w, road = w * w * (3 - 2 * w), asphalt[k]
        at = cKDTree(np.concatenate([q for q, _, _ in spots])[:, [0, 2]])
        far, _ = at.query(tri.mean(1)[:, [0, 2]], distance_upper_bound=REACH + 6)
        q, p = samples(tri[np.isfinite(far)]), points[k[road]]
        # a plane through the asphalt around each point, near points count more
        want = np.zeros(len(p))
        for m, around in enumerate(cKDTree(q[:, [0, 2]]).query_ball_point(p[:, [0, 2]], 2.5 * SIGMA)):
            r = q[around]
            r = r[np.abs(r[:, 1] - p[m, 1]) < 1.5]
            d = r[:, [0, 2]] - p[m, [0, 2]]
            g = np.exp(-(d ** 2).sum(1) / (2 * SIGMA ** 2))
            A = np.c_[np.ones(len(d)), d]
            weight, here = g.sum(), p[m, 1]
            want[m] = here if weight < 3 else here + np.linalg.solve((A * g[:, None]).T @ A + np.diag([1e-9, .5, .5]), (A * g[:, None]).T @ (r[:, 1] - here))[0]
        shift = np.clip(want - p[:, 1], -HIGH, HIGH) * w[road]
        moved[k[road]] = shift
        # kerbs, markings and skirts go with the asphalt beside them
        rest = k[~road]
        _, i = cKDTree(p * [1, 3, 1]).query(points[rest] * [1, 3, 1])
        flat = np.hypot(*(p[i][:, [0, 2]] - points[rest][:, [0, 2]]).T)
        moved[rest] = shift[i] * np.clip(1.5 - flat / 2, 0, 1)
    for (a, k, _, _), start in zip(arrays, first):
        d = moved[start:start + len(a[k])]
        if d.any():
            a[k] = a[k] + np.c_[np.zeros(len(d)), d, np.zeros(len(d))]
    print(f'steps in junctions: {sum(r == REACH for _, _, r in spots)} junctions blended, {sum(r == SHORT for _, _, r in spots)} with low steps, highest step {max([h for _, h, _ in spots], default=0):.2f} m, moved by at most {np.abs(moved).max():.2f} m')
