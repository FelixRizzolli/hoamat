"""Ground over the tunnel portals, for builds with a survey.

The terrain is cut out in whole squares behind a tunnel mouth. These squares reach beyond the concrete box, and one could look
past its roof into the open. Here pieces of ground close them: behind the front wall they follow the land and lie over the roof
of the box, before it they follow the low ground beside the road.
"""
import numpy as np
from scipy import ndimage as nd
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


def lie(F, area, q):
    """Normals of the land as the landscape shades it: from the neighbours of the terrain points."""
    cell = area['cell']
    c, r = (q[:, 0] - area['x0']) / cell, (q[:, 1] - area['z0']) / cell
    i, j = np.clip(r.astype(int), 1, F.shape[0] - 3), np.clip(c.astype(int), 1, F.shape[1] - 3)
    u, v = np.clip(c - j, 0, 1), np.clip(r - i, 0, 1)
    out = np.zeros((len(q), 3))
    for a, b, w in ((0, 0, (1 - u) * (1 - v)), (0, 1, u * (1 - v)), (1, 0, (1 - u) * v), (1, 1, u * v)):
        y, x = i + a, j + b
        n = np.c_[F[y, x - 1] - F[y, x + 1], np.full(len(q), 2 * cell), F[y - 1, x] - F[y + 1, x]]
        out += w[:, None] * n / np.linalg.norm(n, axis=1)[:, None]
    return out / np.linalg.norm(out, axis=1)[:, None]


def pierced(G, holes, lines, area, style):
    """The holes and all terrain points that would stand inside a tube."""
    tubes = [l for l in lines if l['tunnel']]
    if not tubes:
        return holes
    st, holes = style['tunnel'], holes.copy()
    T = dense(tubes, lambda l: walk_width(l, st))
    near = np.argwhere(nd.binary_dilation(holes, iterations=3) & ~holes)
    q = np.c_[area['x0'] + near[:, 1] * area['cell'], area['z0'] + near[:, 0] * area['cell']]
    count = 0
    for (r, c), at, found in zip(near, q, cKDTree(T[:, :2]).query_ball_point(q, T[:, 3].max() + .6)):
        t = T[found]
        t = t[np.hypot(*(t[:, :2] - at).T) < t[:, 3] + .5]
        if ((t[:, 2] - .1 < G[r, c]) & (G[r, c] < t[:, 2] + st['height'])).any():
            holes[r, c], count = True, count + 1
    print('terrain points inside a tube:', count)
    return holes


def banks(bare, G, holes, kept, lines, portals, area, style, houses=None, fall=1.6):
    """Natural banks at the ends of the front walls instead of single high terrain points: they fall 1 : 1.6 and leave
    the verges of all open roads free. Before the wall they start lower: a point as high as the wall would be a sharp
    pyramid beside the road, so points that were raised above the `bare` land for the tube come down too. The height that is
    added runs out to nothing at the outer edge, also on falling land. Nothing is raised beside a house (`kept`, and 3 m from
    the foot points in `houses`) and under or beside a bridge. The land over a tube is not
    lowered into or through it: at double portals the wall of one ends above the other."""
    if not portals:
        return G
    st, cell = style['tunnel'], area['cell']
    roads = dense([{k: v for k, v in l.items() if k != 'portal'} for l in lines if not l['tunnel'] and l['cls'] != RIVER],
                  lambda l: l['w'] / 2)
    bridges = [{k: v for k, v in l.items() if k != 'portal'} for l in lines if l['bridge'] and l['cls'] != RIVER]
    decks = dense(bridges, lambda l: l['w'] / 2) if bridges else np.full((1, 5), 1e9)
    deck_tree = cKDTree(decks[:, :2])
    tree, G, count, less = cKDTree(roads[:, :2]), G.copy(), 0, 0
    filled = G > bare + .05
    tubes = dense([l for l in lines if l['tunnel']], lambda l: walk_width(l, st))
    tube_tree = cKDTree(tubes[:, :2])

    def cuts_tube(q, old, new):
        t = tubes[tube_tree.query_ball_point(q, tubes[:, 3].max() + .5)]
        t = t[np.hypot(*(t[:, :2] - q).T) < t[:, 3] + .5]
        return ((t[:, 2] < old) & (new < t[:, 2] + st['height'])).any()
    near_house = nd.binary_dilation(kept, iterations=2)
    land, feet = G.copy(), None if houses is None else cKDTree(houses[:, :2])
    for p in portals:
        across = np.array([-p['t'][1], p['t'][0]])
        for side in (-1, 1):
            end = p['at'] + across * side * p['side'][side] + p['t'] * DEPTH
            top = p['y'] + st['roof'] + .3
            reach = (st['roof'] + 1) * fall
            c0, r0 = np.floor((end - reach - [area['x0'], area['z0']]) / cell).astype(int)
            n = int(2 * reach / cell) + 2
            for r in range(max(r0, 1), min(r0 + n, G.shape[0] - 1)):
                for c in range(max(c0, 1), min(c0 + n, G.shape[1] - 1)):
                    q = np.array([area['x0'] + c * cell, area['z0'] + r * cell])
                    if holes[r, c] or near_house[r, c] or (q - end) @ (across * side) < -.5 * cell:
                        continue
                    far, k = deck_tree.query(q)
                    if far < decks[k, 3] + 4:
                        continue
                    want = top - np.hypot(*(q - end)) / fall - 2.5 * np.clip(1 - (q - end) @ p['t'] / (1.5 * cell), 0, 1)
                    for k in tree.query_ball_point(q, 14.):
                        free = np.hypot(*(roads[k, :2] - q)) - roads[k, 3] - 1.2 - .7 * cell
                        want = min(want, roads[k, 2] - .3 + max(free, 0) / 1.4)
                    down, more = want, (st['roof'] + 1) * (1 - np.hypot(*(q - end)) / reach)
                    if feet:
                        more = min(more, (feet.query(q)[0] - 3) / fall)
                    want = min(want, land[r, c] + max(more, 0))
                    if want > G[r, c]:
                        G[r, c], count, filled[r, c] = want, count + 1, False
                    elif filled[r, c] and (q - end) @ p['t'] < 1.5 * cell and np.hypot(*(q - end)) < reach:
                        low = max(down, bare[r, c])
                        if not cuts_tube(q, G[r, c], low):
                            G[r, c], less = low, less + 1
    print('banks at tunnel portals:', count, 'terrain points raised,', less, 'lowered')
    return G


def under_cover(G, holes, cover, most=.8):
    """Heights in the holes behind the front walls: they bend the light on the land around the hole. A hole point beside low
    land stays low, because Unreal still shows a part of the squares at the edge of a hole: it would stand in the mouth."""
    beside = np.where(holes, np.inf, G)
    lowest = nd.minimum_filter(beside, 3)
    return np.where(holes & (cover - lowest < most), cover, G)


def patch(bare, G, holes, low, lines, portals, area, style, cover=None):
    """Pieces of ground for tunnels.Tubes: material, points, normals, triangles. `low`: terrain points kept down for a house.
    `cover` becomes the land with the ground over the tubes, also in the holes."""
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
    F = G.copy()
    F[R, C] = np.maximum(up + SINK, G[R, C] - 1e6 * (over & ~house))
    if cover is not None:
        cover[...] = F
    ground, fronts, squares = [], [], 0

    def under(q, height, p=None):
        """Is there a road or a tube below or in this point, so that nothing may close it? The road before the portal `p`
        does not count behind its front wall."""
        behind = p is not None and (q - p['at']) @ p['t'] > 0
        for points, t in ((roads, open_tree), (tubes, tree)):
            for k in t.query_ball_point(q, 9.):
                if behind and points is roads and (points[k, :2] - p['at']) @ p['t'] < .5:
                    continue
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
                if len(piece) > 2 and not (sky and under(piece[:, [0, 2]].mean(0), piece[:, 1].mean(), p)):
                    ground.append((piece, sky))
    out = []
    for piece, sky in ground:
        n = np.cross(piece[1] - piece[0], piece[2] - piece[0])
        if np.linalg.norm(n) < 1e-4:
            continue
        n *= (1 if n[1] > 0 else -1) / np.linalg.norm(n)
        out.append(finish(piece, n, np.array([[0, j, j + 1] for j in range(1, len(piece) - 1)])))
        if sky:
            out[-1] = (*out[-1][:2], lie(F, area, piece[:, [0, 2]]), out[-1][3])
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


def spikes(bare, G, most=1., above=.3):
    """The land over a tube is raised to its roof. A single raised point beside low ground would be a sharp spike: it goes down to
    just above its highest neighbour. The real land (`bare`) is not touched."""
    G, count = G.copy(), 0
    ring = np.ones((3, 3), bool)
    ring[1, 1] = False
    for _ in range(3):
        top = nd.maximum_filter(G, footprint=ring)
        r, c = np.nonzero((G > top + most) & (G > bare + .5))
        G[r, c] = np.maximum(top[r, c] + above, bare[r, c])
        count += len(r)
    print('spikes over tubes taken down:', count)
    return G


def skirts(tiles, origin, G, holes, lines, portals, area, style, most=3., deep=.5):
    """The concrete walls of the tubes go down into the final ground: where it is lower than their feet, they would hang in the
    air. Openings stay open: nothing below the upper edge of a mouth, over an open road, or deeper than `most`."""
    from measured_walls import land     # it needs this module itself
    tri, nor, own = [], [], []
    for key, mesh in tiles.items():
        part = mesh.parts['M_Concrete'] if key[0] == 'Tunnel' and 'M_Concrete' in mesh.parts else None
        if part and part['idx']:
            idx = np.concatenate(part['idx'])
            t = np.concatenate(part['pos'])[idx] + origin[key]
            n = np.concatenate(part['nor'])[idx[:, 0]]
            up = np.abs(n[:, 1]) < .3
            tri.append(t[up])
            nor.append(n[up])
            own += [key] * int(up.sum())
    if not tri:
        return
    tri, nor = np.concatenate(tri), np.concatenate(nor)
    ends = np.take_along_axis(tri, np.argsort(tri[:, :, 1], axis=1)[:, :2, None], axis=1)
    run = np.hypot(*(ends[:, 1] - ends[:, 0])[:, [0, 2]].T)
    flat = (run > .1) & (np.abs(ends[:, 1, 1] - ends[:, 0, 1]) < .5 * run)
    ends, nor, own = ends[flat], nor[flat], [k for k, f in zip(own, flat) if f]
    mid = ends.mean(1)
    lowest = np.array([ends[j][:, :, 1].min() for j in cKDTree(mid[:, [0, 2]]).query_ball_point(mid[:, [0, 2]], 1.5)])
    d, k = cKDTree([p['at'] for p in portals]).query(mid[:, [0, 2]])
    lintel = (d < 16) & (mid[:, 1] > np.array([p['y'] for p in portals])[k] + style['tunnel']['height'] - 1.5)
    take = np.flatnonzero(~lintel & (mid[:, 1] < lowest + .6))
    roads = np.concatenate([np.c_[l['p'], l['y'], l['w'] / 2] for l in lines if not l['tunnel'] and l['cls'] != RIVER])
    tree, wide, done, count = cKDTree(roads[:, :2]), roads[:, 3].max() + 4., set(), 0
    for e, n, key in ((ends[j], nor[j], own[j]) for j in take):
        name = tuple(sorted(tuple(np.round(q, 2)) for q in e))
        r, c = [((e[:, a] - area[z]) / area['cell']).astype(int) for a, z in ((2, 'z0'), (0, 'x0'))]
        if name in done or holes[np.r_[r, r, r + 1, r + 1], np.r_[c, c + 1, c, c + 1]].any():
            continue
        done.add(name)
        steps = e[0] + (e[1] - e[0]) * np.linspace(0, 1, 5)[:, None]
        ground = land(G, area, steps[:, [0, 2]])
        if not .05 < (steps[:, 1] - ground).max() < most:
            continue
        here = e.mean(0)
        near = roads[tree.query_ball_point(here[[0, 2]], wide)]
        # points of a road may be a few metres apart: a little more than half the width
        if ((np.hypot(*(near[:, :2] - here[[0, 2]]).T) < near[:, 3] + .8) & (near[:, 2] < e[:, 1].max() + .5)).any():
            continue
        foot = e.copy()
        foot[:, 1] = np.minimum(e[:, 1], ground.min() - deep)
        side = np.hypot(*(e[1] - e[0])[[0, 2]])
        uv = np.array([[e[0, 1], 0], [e[1, 1], side], [foot[0, 1], 0], [foot[1, 1], side]])
        tiles[key].add('M_Concrete', np.r_[e, foot] - origin[key], np.tile(n, (4, 1)), [uv], np.array([[0, 1, 2], [1, 3, 2]]))
        count += 1
    print('feet of tunnel walls made longer:', count)


def finish(pos, n, tri):
    """Triangles in the order of the other meshes: the front is where the normal points."""
    turn = np.cross(pos[tri[:, 1]] - pos[tri[:, 0]], pos[tri[:, 2]] - pos[tri[:, 0]]) @ n > 0
    return 'M_Terrain', pos, np.tile(n, (len(pos), 1)), np.where(turn[:, None], tri[:, ::-1], tri)
