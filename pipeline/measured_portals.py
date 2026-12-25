"""Ground over the tunnel portals, for builds with a survey.

The terrain is cut out in whole squares behind a tunnel mouth. These squares reach beyond the concrete box, and one could look
past its roof into the open. Here pieces of ground close them: behind the front wall they follow the land and lie over the roof
of the box, before it they follow the low ground beside the road.
"""
import numpy as np
from scipy.spatial import cKDTree

from roadnet import RIVER
from tunnels import walk_width

SINK = .03      # below the terrain that is left beside the piece
DEPTH = .3      # the ground ends this far behind the front of the portal
CORNERS = [(0, 0), (0, 1), (1, 1), (1, 0)]


def dense(lines, key):
    out = []
    for l in lines:
        s = np.linspace(0, l['s'][-1], max(2, int(l['s'][-1]) + 1))
        near = np.abs(s[:, None] - l['s']).argmin(1) if 'portal' in l else np.zeros(len(s), int)
        cols = [np.interp(s, l['s'], np.broadcast_to(v, len(l['s']))) for v in (l['p'][:, 0], l['p'][:, 1], l['y'], key(l))]
        out.append(np.column_stack(cols + [l['portal'][near] if 'portal' in l else near - 1]))
    return np.concatenate(out)


def clip(poly, at, t):
    """The part of a polygon (x, y, z) behind a vertical plane, and the edge that lies in the plane."""
    side = (poly[:, [0, 2]] - at) @ t
    out, edge = [], []
    for k in range(len(poly)):
        a, b, u, v = poly[k], poly[(k + 1) % len(poly)], side[k], side[(k + 1) % len(poly)]
        if u >= 0:
            out.append(a)
        if (u >= 0) != (v >= 0):
            out.append(a + (b - a) * u / (u - v))
            edge.append(out[-1])
    return np.array(out).reshape(-1, 3), np.array(edge).reshape(-1, 3)


def patch(bare, G, holes, low, lines, portals, area, style):
    """Pieces of ground for tunnels.Tubes: material, points, normals, triangles. `low`: terrain points kept down for a house."""
    if not holes.any():
        return []
    st, cell = style['tunnel'], area['cell']
    r, c = np.nonzero(holes[:-1, :-1] | holes[1:, :-1] | holes[:-1, 1:] | holes[1:, 1:])
    R, C = [np.stack([v + k[a] for k in CORNERS], 1) for a, v in enumerate((r, c))]
    X, Z = area['x0'] + C * cell, area['z0'] + R * cell
    tubes = dense([l for l in lines if l['tunnel']], lambda l: walk_width(l, st))
    roads = dense([{k: v for k, v in l.items() if k != 'portal'} for l in lines if not l['tunnel'] and not l['bridge'] and l['cls'] != RIVER],
                  lambda l: l['w'] / 2)
    tree, open_tree = cKDTree(tubes[:, :2]), cKDTree(roads[:, :2])
    i = tree.query(np.stack([X, Z], 2))[1]
    over, house = np.zeros(i.shape, bool), low[R, C]
    for k in np.ndindex(i.shape):       # where tubes cross, the upper one counts
        q = np.array([X[k], Z[k]])
        near = np.array(tree.query_ball_point(q, tubes[:, 3].max() + 1.2 * cell), int)
        near = near[np.hypot(*(tubes[near, :2] - q).T) < tubes[near, 3] + 1.2 * cell]
        if len(near):
            over[k], i[k] = True, near[tubes[near, 2].argmax()]
    down = np.where(over, np.minimum(bare[R, C], tubes[i, 2] - .3), G[R, C]) - SINK
    up = np.where(over & ~house, np.maximum(bare[R, C], tubes[i, 2] + st['roof'] + .5), G[R, C]) - SINK
    ground, fronts, squares = [], [], 0

    def under(q, height):
        """Is there a road or a tube below or in this point, so that nothing may close it?"""
        for points, t in ((roads, open_tree), (tubes, tree)):
            for k in t.query_ball_point(q, 9.):
                if np.hypot(*(points[k, :2] - q)) < points[k, 3] + .3 and points[k, 2] - 1 < height < points[k, 2] + (1e3 if points is roads else st['roof']):
                    return True
        return False
    for k in range(len(r)):
        if (over[k] & house[k]).any() and (over[k] & ~house[k]).any():
            continue        # between a house and the land on the roof there is only the side of the box
        mid = np.array([X[k].mean(), Z[k].mean()])
        near = [p for p in portals if np.hypot(*(p['at'] - mid)) < 2.5 * cell + p['half'] and abs(p['y'] - tubes[i[k], 2].max()) < 3]
        p = min(near, key=lambda p: np.hypot(*(p['at'] - mid)), default=None)
        squares += 1
        for tri in ((0, 1, 2), (0, 2, 3)):
            tri = list(tri)
            high, deep = [np.c_[X[k], v[k], Z[k]][tri] for v in (up, down)]
            if p is None:
                pieces = [(high, True)]
            else:
                at = p['at'] + p['t'] * DEPTH
                back, edge = clip(high, at, p['t'])
                pieces = [(back, True), (clip(deep, at, -p['t'])[0], False)]
                if len(edge) == 2:
                    fronts.append((p, edge, clip(deep, at, p['t'])[1]))
            for piece, sky in pieces:
                if len(piece) > 2 and not (sky and under(piece[:, [0, 2]].mean(0), piece[:, 1].mean())):
                    ground.append(piece)
    out = []
    for piece in ground:
        n = np.cross(piece[1] - piece[0], piece[2] - piece[0])
        if np.linalg.norm(n) < 1e-4:
            continue
        n *= (1 if n[1] > 0 else -1) / np.linalg.norm(n)
        out.append(finish(piece, n, np.array([[0, j, j + 1] for j in range(1, len(piece) - 1)])))
    count = 0
    for p, edge, foot in fronts:
        if len(foot) < 2:
            continue
        across = np.array([-p['t'][1], p['t'][0]])
        u, v = (edge[:, [0, 2]] - p['at']) @ across, (foot[:, [0, 2]] - p['at']) @ across
        edge, foot, u = edge[np.argsort(u)], foot[np.argsort(v)], np.sort(u)
        left, right = -p['side'][-1], p['side'][1]
        cuts = [u[0]] + [x for x in (left, right) if u[0] < x < u[1]] + [u[1]]
        for a, b in zip(cuts, cuts[1:]):
            if b - a < .02:
                continue
            f = (np.array([a, b]) - u[0]) / (u[1] - u[0])
            top, bottom = [e[0] + (e[1] - e[0]) * f[:, None] for e in (edge, foot)]
            if left <= (a + b) / 2 <= right:        # here the front wall stands
                bottom = np.c_[top[:, 0], np.full(2, p['y'] + style['lift'] + st['roof'] + .6), top[:, 2]]
            elif under(top[:, [0, 2]].mean(0), (top[:, 1].mean() + bottom[:, 1].mean()) / 2):
                continue
            if (top[:, 1] - bottom[:, 1]).max() < .02:
                continue
            bottom[:, 1] = np.minimum(bottom[:, 1], top[:, 1])
            piece = finish(np.r_[top, bottom], np.array([-p['t'][0], 0, -p['t'][1]]), np.array([[0, 1, 2], [1, 3, 2]]))
            twin = any(o is not p and np.hypot(*(o['at'] - p['at'])) < 20 and np.hypot(*(top[:, [0, 2]].mean(0) - o['at'])) < 9 for o in portals)
            out.append((('M_Concrete' if twin else 'M_Terrain'), *piece[1:]))
            count += 1
    for p in portals:       # a floor below the edges of the road in the mouth
        l = lines[p['line']]
        across, half = np.array([-p['t'][1], p['t'][0]]), p['half'] + .35
        s = min(5., l['s'][-1])
        inner = float(np.interp(s if p['end'] == 0 else l['s'][-1] - s, l['s'], l['y']))
        pos = np.array([[*(p['at'] + p['t'] * d + across * u)] for d in (-.7, s) for u in (-half, half)])
        y = np.array([p['y'], p['y'], inner, inner]) + style['lift'] - .22
        floor = finish(np.c_[pos[:, 0], y, pos[:, 1]], np.array([0., 1, 0]), np.array([[0, 1, 2], [1, 3, 2]]))
        out.append(('M_Concrete', *floor[1:]))
    print('ground over tunnel portals:', squares, 'squares,', count, 'pieces at front walls')
    return out


def finish(pos, n, tri):
    """Triangles in the order of the other meshes: the front is where the normal points."""
    turn = np.cross(pos[tri[:, 1]] - pos[tri[:, 0]], pos[tri[:, 2]] - pos[tri[:, 0]]) @ n > 0
    return 'M_Terrain', pos, np.tile(n, (len(pos), 1)), np.where(turn[:, None], tri[:, ::-1], tri)
