"""Ground at the stone walls of the props, for builds with a survey.

The terrain grid (3.3 m) is too coarse for a wall: the ground climbs in front of it and stands there as green teeth. Here the
walls are planned with the placement rules first. Then the terrain stays at the level of the verge up to and behind the wall, and
a strip of ground from the crest to the land behind closes the gap. The props are placed on the old ground afterwards
(ground.png), so that they stand where they would without this step.
"""
import json
import numpy as np
from PIL import Image
from scipy import ndimage as nd
from scipy.spatial import cKDTree

import measured_props
from measured_portals import finish, lie

BACK = [.3, 1.2, 2.4, 3.6, 5., 6.5, 8.]     # cross line of the strip, metres behind the face
SINK = .03
FALL = .15, .5       # slope of the ground from the crest to the land behind: where that rises again, and where it does not


class Plan(measured_props.Placer):
    def __init__(self, world, survey):
        super().__init__(world, survey)
        self.planned = []

    def wall_piece(self, points, crest, frames):
        self.planned.append((np.array(points), np.array(crest), np.array([f[0] for f in frames])))
        super().wall_piece(points, crest, frames)


def land(G, area, q):
    """Terrain height with the triangles of Unreal: a square is split from its first corner to the opposite one."""
    c, r = [(q[..., a] - o) / area['cell'] for a, o in ((0, area['x0']), (1, area['z0']))]
    i, j = [np.clip(v.astype(int), 0, m - 2) for v, m in ((r, G.shape[0]), (c, G.shape[1]))]
    r, c = r - i, c - j
    a, b, d, e = G[i, j], G[i, j + 1], G[i + 1, j], G[i + 1, j + 1]
    return np.where(c > r, a + (b - a) * c + (e - b) * r, a + (d - a) * r + (e - d) * c)


def lower(G, area, source, survey, cfg, lines_on):
    """Returns the terrain with room at the walls, the strips of ground behind them, and the walls as x, z, facing x, z."""
    world = measured_props.World(source, cfg, survey)
    placer = Plan(world, survey)
    placer.run()
    cell, corner = area['cell'], np.array([area['x0'], area['z0']])
    best, strips, walls = {}, [], []
    P, half = lines_on
    roads = cKDTree(P)
    for q, crest, f in placer.planned:
        n = np.r_[f[:1], f[:-1] + f[1:], f[-1:]]
        n /= np.hypot(*n.T)[:, None]
        verge = np.minimum(world.ground(q + n * 1.4), world.ground(q + n * .2))
        # smooth it beside the road, whose own slope stays in it
        road = world.hs[world.tree.query(q + n * 2.5)[1]]
        verge = nd.gaussian_filter1d(nd.minimum_filter1d(np.clip(verge - road, -.35, .3), 5, mode='nearest'), 1., mode='nearest') + road
        t = np.arange(0, len(q) - 1 + 1e-6, .125)
        at = lambda v: np.array([np.interp(t, np.arange(len(q)), c) for c in np.atleast_2d(v.T)]).T
        Q, N, V = at(q), at(n), at(verge)[:, 0]
        tree = cKDTree(Q)
        squares = np.unique(np.concatenate([np.floor((Q + N * o - corner) / cell).astype(int) for o in np.arange(-.3, 1.5, .3)]), axis=0)
        for c, r in np.unique(np.concatenate([squares + k for k in ((0, 0), (1, 0), (0, 1), (1, 1))]), axis=0):
            d, i = tree.query(corner + [c * cell, r * cell])
            # at the ends only where the ground would really stand in front of the wall
            if (4 < i < len(Q) - 5 or G[r, c] - V[i] > .6) and d < best.get((r, c), (1e9,))[0]:
                best[r, c] = d, V[i] - .02
        walls.append(np.c_[q, n])
        # two modules further at both ends, where the squares go on
        ends = [q[0] + (q[0] - q[1]) * k for k in (2, 1)], [q[-1] + (q[-1] - q[-2]) * k for k in (1, 2)]
        q2, n2 = np.r_[ends[0], q, ends[1]], np.r_[n[:1], n[:1], n, n[-1:], n[-1:]]
        top = np.r_[1e9, 1e9, crest, 1e9, 1e9]
        cross = np.array([q2 - n2 * o for o in BACK]).transpose(1, 0, 2)
        y = land(G, area, cross)
        # even near the wall, like the land further back
        even, near = nd.gaussian_filter1d(y, 1.5, axis=0, mode='nearest'), np.clip(1 - (np.array(BACK) - 1.2) / 3.8, 0, 1)
        y = y + (even - y) * near
        y = np.minimum(y, top[:, None] - .06 + np.array(BACK) - BACK[0]) - SINK
        # no hollow behind the crest: the ground runs back from it until it meets the land, but not over another road
        crest2 = np.r_[-1e9, -1e9, crest, -1e9, -1e9][:, None] - .06 - SINK
        back = np.array(BACK) - BACK[0]
        rises = (y[:, :5] >= crest2 - FALL[0] * back[:5]).any(1)
        slope = nd.gaussian_filter1d(np.where(rises, *FALL), 1.5, mode='nearest')[:, None]
        d, i = roads.query(cross, k=16)
        free = np.logical_and.accumulate((d - half[i]).min(2) > .8, axis=1)
        free[:, -1] = False
        fill = np.where(free, crest2 - slope * back, -1e9)
        raised = fill > y + .05
        strips.append((cross, np.maximum(y, fill), n2, raised))
    at = np.array(list(best)).reshape(-1, 2)
    d, i = roads.query(at[:, ::-1] * cell + corner, k=16)
    at = at[(d - half[i]).min(1) > .3]
    want = np.array([best[tuple(k)][1] for k in at])
    cut = np.maximum(G[at[:, 0], at[:, 1]] - want, 0)
    old, G = G, G.copy()
    G[at[:, 0], at[:, 1]] -= cut
    pieces, changed = [], G < old - .02
    for cross, y, n, raised in strips:
        # shaded like the land around it, only the filled part has its own slope
        S = np.dstack([cross[..., 0], y, cross[..., 1]])
        own = np.cross(np.gradient(S, axis=0), np.gradient(S, axis=1))
        own *= np.sign(own[..., 1:2]) / np.maximum(np.linalg.norm(own, axis=2, keepdims=True), 1e-9)
        w = nd.gaussian_filter(raised.astype(float), .7, mode='nearest')[..., None]
        normals = w * own + (1 - w) * lie(old, area, cross.reshape(-1, 2)).reshape(S.shape)
        normals /= np.maximum(np.linalg.norm(normals, axis=2, keepdims=True), 1e-9)
        for k in range(len(cross) - 1):
            c, r = np.floor((cross[k:k + 2].reshape(-1, 2) - corner) / cell).astype(int).T
            if not raised[k:k + 2].any() and not any(changed[r + a, c + b].any() for a in (0, 1) for b in (0, 1)):
                continue
            pos = np.concatenate([np.c_[cross[j][:, 0], y[j], cross[j][:, 1]] for j in (k, k + 1)])
            m = len(BACK)
            tri = np.array([[j, j + 1, m + j] for j in range(m - 1)] + [[j + 1, m + j + 1, m + j] for j in range(m - 1)])
            normal = np.cross(pos[1:m] - pos[:m - 1], pos[m:2 * m - 1] - pos[:m - 1]).mean(0)
            normal *= np.sign(normal[1]) / np.linalg.norm(normal)
            up = np.array([0, 1, 0]) if not np.isfinite(normal).all() else normal
            material, pos_, nor, _ = finish(pos, up, tri)
            nor = np.concatenate([normals[j] for j in (k, k + 1)])
            order = np.cross(pos[tri[:, 1]] - pos[tri[:, 0]], pos[tri[:, 2]] - pos[tri[:, 0]])[:, 1] > 0
            pieces.append((material, pos_, nor, np.where(order[:, None], tri[:, ::-1], tri)))
            front = pos[[0, m]]
            low = front - [0, 3., 0]
            pieces.append(finish(np.r_[front, low], np.array([n[k][0], 0, n[k][1]]), np.array([[0, 1, 2], [1, 3, 2]])))
    print(f'hollows behind walls filled: {sum(int(s[3].any(1).sum()) for s in strips)} of {sum(len(s[1]) for s in strips)} places')
    print(f'ground at walls: {len(strips)} walls, {(cut > 0).sum()} terrain points cut, '
          f'median {np.median(cut[cut > 0]) if (cut > 0).any() else 0:.2f} m, at most {cut.max(initial=0):.1f} m')
    return G, pieces, np.concatenate(walls) if walls else np.zeros((0, 4))


def beside_leads(G, area, style):
    """The ground follows where a road gives its height to a junction; below_asphalt takes back what is too much."""
    G = G.copy()
    for o in style.get('leads', []):
        r, c = np.mgrid[:G.shape[0], :G.shape[1]]
        x, z, reach, up = o['ground']
        G[np.hypot(area['x0'] + c * area['cell'] - x, area['z0'] + r * area['cell'] - z) < reach] += up
    return G


def below_asphalt(G, area, tiles, origin, holes, gap=.02, most=.8):
    """Terrain points lowered as little as possible, so that no triangle of the ground comes through asphalt or pavement.

    The profile of a road knows only its own strip; here the finished surfaces count, junctions and car parks too."""
    G, cell = G.copy(), area['cell']
    shut = (holes[:-1, :-1] > 0) | (holes[1:, :-1] > 0) | (holes[:-1, 1:] > 0) | (holes[1:, 1:] > 0)
    corners, weights, wanted = [], [], []
    for key, mesh in tiles.items():
        if key[0] not in ('Road', 'Place'):
            continue
        for material in ('M_Asphalt', 'M_Pavement'):
            part = mesh.parts.get(material)
            if not part or not part['idx']:
                continue
            t = np.concatenate(part['pos'])[np.concatenate(part['idx'])] + origin[key]
            n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
            t = t[np.abs(n[:, 1]) > .5 * np.linalg.norm(n, axis=1)]
            size = np.ceil(np.linalg.norm(t - np.roll(t, 1, axis=1), axis=2).max(1) / .5).astype(int).clip(1, 40)
            for m in np.unique(size):
                w = np.array([[i, j, m - i - j] for i in range(m + 1) for j in range(m + 1 - i)]) / m
                q = np.einsum('kc,tcd->tkd', w, t[size == m]).reshape(-1, 3)
                c, r = (q[:, 0] - area['x0']) / cell, (q[:, 2] - area['z0']) / cell
                ok = (c >= 0) & (r >= 0) & (c < G.shape[1] - 1) & (r < G.shape[0] - 1)
                q, c, r = q[ok], c[ok], r[ok]
                i, j = r.astype(int), c.astype(int)
                near = ~shut[i, j] & (np.maximum.reduce([G[i, j], G[i + 1, j], G[i, j + 1], G[i + 1, j + 1]]) > q[:, 1] - gap)
                q, i, j, r, c = q[near], i[near], j[near], (r - i)[near], (c - j)[near]
                right, wide = c > r, G.shape[1]       # the same two triangles as in land()
                corners.append(np.c_[i * wide + j, np.where(right, i * wide + j + 1, (i + 1) * wide + j), (i + 1) * wide + j + 1])
                weights.append(np.c_[1 - np.maximum(c, r), np.abs(c - r), np.minimum(c, r)])
                wanted.append(q[:, 1] - gap)
    corners, weights, wanted = np.concatenate(corners), np.concatenate(weights), np.concatenate(wanted)
    flat, before = G.ravel(), G.copy()
    over = (flat[corners] * weights).sum(1) - wanted
    use = over < most       # more than that is another level, not a bump
    found, high, other = int((over[use] > gap).sum()), over[use].max(initial=0) - gap, int((~use).sum())
    corners, weights, wanted = corners[use], weights[use], wanted[use]
    for _ in range(12):
        over = (flat[corners] * weights).sum(1) - wanted
        k = over > .001
        if not k.any():
            break
        drop = np.zeros(len(flat))
        np.maximum.at(drop, corners[k], over[k, None] * weights[k] / (weights[k] ** 2).sum(1)[:, None])
        flat -= drop
    over, cut = (flat[corners] * weights).sum(1) - wanted, before - G
    print(f'ground through asphalt: {found} samples, at most {high:.2f} m; {int((cut > .001).sum())} terrain points lowered, '
          f'at most {cut.max():.2f} m; left {int((over > gap).sum())}, on another level {other}')
    return G


def save(source, old, walls, encode):
    Image.fromarray(encode(old)).save(source + '/ground.png')
    with open(source + '/walls.json', 'w') as f:
        json.dump(np.round(walls, 3).tolist(), f, separators=(',', ':'))
