"""Road tunnels: the tube with its lamps, concrete portals, and the holes in the terrain.

Behind every mouth stands a concrete box (BOX terrain cells long). The terrain is cut out inside it, and
from there on the land lies above the tube. Where that is impossible, because another road runs beside
the tunnel, the box simply continues.
"""
import collections, heapq
import numpy as np
import shapely
from scipy.spatial import cKDTree
from shapely.geometry import Point, Polygon

from roadnet import RIVER, normals_of

FRONT, BOX = .6, 4.4      # in terrain cells: where the hole starts, length of the portal box


def walk_width(l, style):
    return l['w'] / 2 + style['walk']


def find_portals(lines, nodes, cell, style):
    """Sets l['mouth'] (distance to the nearest tunnel mouth) and l['portal'] (its number) per point."""
    tubes = [i for i, l in enumerate(lines) if l['tunnel']]
    portals, dist, owner, queue = [], {}, {}, []
    for i in tubes:
        l = lines[i]
        for end in (0, 1):
            others = [j for j, _ in nodes[l['node'][end]]['ends'] if j != i]
            if any(lines[j]['tunnel'] for j in others):
                continue
            k = -end
            inward = l['t'][k] * (1 if end == 0 else -1)
            portals.append(dict(line=i, end=end, at=l['p'][k], t=inward, y=float(l['y'][k]),
                                half=float(walk_width(l, style)[k])))
            heapq.heappush(queue, (0., l['node'][end], len(portals) - 1))
    links = collections.defaultdict(list)
    for i in tubes:
        a, b = lines[i]['node']
        links[a].append((b, lines[i]['s'][-1]))
        links[b].append((a, lines[i]['s'][-1]))
    while queue:
        d, n, k = heapq.heappop(queue)
        if n in dist:
            continue
        dist[n], owner[n] = d, k
        for m, length in links[n]:
            heapq.heappush(queue, (d + length, m, k))
    for i in tubes:
        l = lines[i]
        a, b = l['node']
        da, db = dist.get(a, 1e6) + l['s'], dist.get(b, 1e6) + l['s'][-1] - l['s']
        l['mouth'] = np.minimum(da, db)
        l['portal'] = np.where(da <= db, owner.get(a, -1), owner.get(b, -1))
    # how wide the box may be on each side before it reaches the next road
    pts = np.concatenate([l['p'] for l in lines if l['cls'] != RIVER])
    y = np.concatenate([l['y'] for l in lines if l['cls'] != RIVER])
    half = np.concatenate([l['w'] / 2 for l in lines if l['cls'] != RIVER])
    tube = np.concatenate([np.full(len(l['p']), l['tunnel']) for l in lines if l['cls'] != RIVER])
    tree = cKDTree(pts)
    for p in portals:
        near = np.array(tree.query_ball_point(p['at'], 40))
        q = pts[near] - p['at']
        along, off = q @ p['t'], q @ np.array([-p['t'][1], p['t'][0]])
        ok = (along > -2) & (along < BOX * cell + 2) & (np.abs(y[near] - p['y']) < 5)
        wide = p['half'] + 1.9 * cell
        p['side'] = {}
        for side in (-1, 1):
            m = ok & (off * side > p['half'] + .5)
            room = np.where(tube[near], off * side / 2, off * side - half[near] - 1.2)[m]
            p['side'][side] = float(np.clip(room.min() if len(room) else wide, p['half'] + .3, wide))
    return portals


def shape_terrain(G, lines, area, style, sink, feet=None, kept=None):
    """Cuts the mouths free and covers the tubes with land. Returns the terrain and the mask of the holes.

    Beside a house (`feet`: x, z, y along its walls) the land stays down and the side of the tube shows; `kept` marks these points."""
    tubes = [l for l in lines if l['tunnel']]
    hole = np.zeros(G.shape, bool)
    if not tubes:
        return G, hole
    cell = area['cell']

    def dense(ls, key):
        out = []
        for l in ls:
            s = np.linspace(0, l['s'][-1], max(2, int(l['s'][-1]) + 1))
            out.append(np.column_stack([np.interp(s, l['s'], v) for v in key(l)]))
        return np.concatenate(out)
    T = dense(tubes, lambda l: (l['p'][:, 0], l['p'][:, 1], l['y'], walk_width(l, style), l['mouth']))
    O = dense([l for l in lines if not l['tunnel'] and not l['bridge'] and l['cls'] != RIVER],
              lambda l: (l['p'][:, 0], l['p'][:, 1], l['y'], l['w'] / 2))
    reach = T[:, 3].max() + 2.2 * cell
    r0 = np.floor((T[:, :2] - reach - [area['x0'], area['z0']]) / cell).astype(int)
    n = int(2 * reach / cell) + 2
    keys = np.unique(np.concatenate([(r0[:, 1] + a) * G.shape[1] + r0[:, 0] + b for a in range(n) for b in range(n)]))
    r, c = np.divmod(keys, G.shape[1])
    ok = (r > 0) & (r < G.shape[0] - 1) & (c > 0) & (c < G.shape[1] - 1)
    r, c = r[ok], c[ok]
    q = np.c_[area['x0'] + c * cell, area['z0'] + r * cell]
    d, i = cKDTree(T[:, :2]).query(q)
    keep = d < T[i, 3] + 2.2 * cell
    r, c, q, d, i = r[keep], c[keep], q[keep], d[keep], i[keep]
    y, half, mouth = T[i, 2], T[i, 3], T[i, 4]
    near = [np.array(v, int) for v in cKDTree(O[:, :2]).query_ball_point(q, O[:, 3].max() + 1.2 * cell)]
    beside = np.zeros(len(q), bool)
    for k, v in enumerate(near):
        if len(v):
            on = np.hypot(*(O[v, :2] - q[k]).T) < O[v, 3] + 1.1 * cell
            beside[k] = (on & (O[v, 2] < y[k] + style['roof'] + .3)).any()
    G = G.copy()
    g = G[r, c]
    inside = d < half + 1.2 * cell
    front = inside & (mouth < FRONT * cell)
    cut = inside & ~front & (mouth < (FRONT + 3.2) * cell)
    low = cut & (mouth < (FRONT + 1.7) * cell)
    g = np.where(front | low, np.minimum(g, y - sink - .2), g)
    roof = y + style['roof'] + .5
    g = np.where(cut & ~low & ~beside, np.maximum(g, roof), g)
    covered = ~front & ~cut & ~beside & (d < half + 1.6 * cell)
    g = np.where(covered, np.maximum(g, roof), g)
    # beside an open road the box goes on, and the ground stays below the tube
    along = inside & ~front & ~cut & beside & (g < roof)
    g = np.where(along, np.minimum(g, y - sink - .2), g)
    if feet is not None and len(feet):
        for k, v in enumerate(cKDTree(feet[:, :2]).query_ball_point(q, 1.42 * cell)):
            want = feet[v, 2].min() - .05 if v else 1e9
            if want < roof[k] and g[k] > want:
                g[k] = min(want, y[k] - sink - .2) if inside[k] else want
                kept[r[k], c[k]] = True
        print('tunnel terrain: kept down for houses at', int(kept.sum()), 'points')
    G[r, c] = g
    hole[r[cut | along], c[cut | along]] = True
    # no slope may run through the inside of a tube, from land on its roof down to an open road beside it
    around = np.stack([G[r + a, c + b] for a in (-1, 0, 1) for b in (-1, 0, 1)])
    through = (d < half + 1.2 * cell) & ~front & (around.min(0) < y + style['roof'] - .5) & (around.max(0) > y + .3)
    hole[r[through], c[through]] = True
    print('tunnel terrain: holes in', int(hole.sum()), 'points, land raised at', int((covered & (g > G[r, c] - 1e-6) & (g == roof)).sum()))
    return G, hole


class Tubes:
    def __init__(self, builder, portals, style, land):
        self.b, self.portals, self.style, self.land = builder, portals, style, land
        self.cell = builder.area['cell']
        self.lamps = []
        self.ground = None  # split the walls here, metres above the road: what is below may stand in the way of a road below
        self.patch = []     # ground over the portals: material, points, normals, triangles
        self.shapes = {l['index']: self.outline(l) for l in builder.roads if l['tunnel']}

    def outline(self, l):
        from roadmesh import offsets
        half = walk_width(l, self.style)
        a, b = offsets(l['p'], l['t'], half, -1), offsets(l['p'], l['t'], half, 1)
        return shapely.make_valid(Polygon(np.r_[a, b[::-1]]))

    def quad(self, material, a, b, ya, yb, normal, v):
        """Between two lines a and b (2 x 2 points each) with their heights."""
        pos = np.array([[a[0][0], ya[0], a[0][1]], [a[1][0], ya[1], a[1][1]],
                        [b[0][0], yb[0], b[0][1]], [b[1][0], yb[1], b[1][1]]])
        width = float(np.linalg.norm(pos[2] - pos[0]))
        uv = np.array([[0, v[0]], [0, v[1]], [width, v[0]], [width, v[1]]])
        self.b.emit('Tunnel', material, pos, np.tile(normal, (4, 1)), [uv], np.array([[0, 1, 2], [1, 3, 2]]))

    def joined(self, l, q, y):
        """Does another tube or road run through this point at the same level?"""
        for j in self.b.ribbon_tree.query(Point(q).buffer(1.5), predicate='intersects'):
            o = self.b.roads[j]
            if o['chain'] == l['chain']:
                continue
            shape = self.shapes.get(j)
            if shape is not None and not shape.buffer(-.15).contains(Point(q)) or shape is None and \
                    not self.b.ribbons[j].contains(Point(q)):
                continue
            k = np.hypot(*(o['p'] - q).T).argmin()
            if abs(o['y'][k] - y) < .6:
                return True
        return False

    def build(self):
        for l in self.b.roads:
            if l['tunnel']:
                self.tube(l)
        for p in self.portals:
            self.face(p)
        for material, pos, nor, tri in self.patch:
            self.b.emit('Tunnel', material, pos, nor, [pos[:, [0, 2]] / 100], tri)
        return self.lamps

    def tube(self, l):
        from roadmesh import offsets
        st, p, t, s = self.style, l['p'], l['t'], l['s']
        y = l['y'] + self.b.lift
        n = normals_of(t)
        half, road = walk_width(l, st), l['w'] / 2
        top, spring = st['height'], st['height'] - 1.
        for side in (-1, 1):
            line = {key: offsets(p, t, w, side) for key, w in
                    (('road', road), ('wall', half), ('bevel', half - .8), ('middle', half * 0))}
            for k in np.flatnonzero(self.b.here(p[:-1])):
                two, v = slice(k, k + 2), s[k:k + 2]
                h, inward = y[two], n[k] * -side
                face = np.array([inward[0], 0, inward[1]])
                mid = line['wall'][two].mean(0)
                if not self.joined(l, mid, l['y'][k]):
                    self.quad('M_Kerb', line['road'][two], line['road'][two], h - .05, h + .15, face, v)
                    self.quad('M_Concrete', line['road'][two], line['wall'][two], h + .15, h + .15, (0, 1, 0), v)
                    self.quad('M_TunnelWall', line['wall'][two], line['wall'][two], h, h + spring, face, v)
                    self.quad('M_Concrete', line['wall'][two], line['bevel'][two], h + spring, h + top,
                              (face - [0, 1, 0]) / 2 ** .5, v)
                self.quad('M_Concrete', line['bevel'][two], line['middle'][two], h + top, h + top, (0, -1, 0), v)
                self.shell(l, k, side, h)
        for at in np.arange(min(st['lampSpacing'] / 2, s[-1] / 2), s[-1], st['lampSpacing']):
            c = np.array([np.interp(at, s, p[:, 0]), np.interp(at, s, p[:, 1])])
            k = min(int(np.searchsorted(s, at)), len(s) - 1)
            h = float(np.interp(at, s, y)) + top - .06
            a, b = c - t[k] * .75, c + t[k] * .75
            for w in (n[k] * .16,):
                self.quad('M_TunnelLamp', [a - w, b - w], [a + w, b + w], [h, h], [h, h], (0, -1, 0), (0, 1.5))
            if self.b.here(c, 0.)[0]:
                self.lamps.append([round(float(v), 2) for v in (c[0], h - .1, c[1])])

    def shell(self, l, k, side, h):
        """The outside of the concrete box, wherever no land covers the tube."""
        from roadmesh import offsets
        st, mouth = self.style, float(l['mouth'][k:k + 2].mean())
        two = slice(k, k + 2)
        half = float(walk_width(l, st)[k])
        roof = h + st['roof'] - .1
        q = l['p'][k] + normals_of(l['t'][k:k + 1])[0] * side * (half + .5)
        box = mouth < BOX * self.cell
        far = q + normals_of(l['t'][k:k + 1])[0] * side * self.cell * 1.5
        if not box and min(float(self.land(v[:1], v[1:])[0]) for v in (q, far)) > roof[0] and \
                float(self.land(l['p'][k][:1], l['p'][k][1:])[0]) > roof[0]:
            return
        wide = half + .4
        if box:
            into = 1 if l['mouth'][k + 1] >= l['mouth'][k] else -1
            wide = self.portals[int(l['portal'][k])]['side'][side * into]
        edge = offsets(l['p'][two], l['t'][two], np.full(2, wide), side)
        out = normals_of(l['t'][k:k + 1])[0] * side
        v = l['s'][two]
        self.quad('M_Concrete', l['p'][two], edge, roof, roof, (0, 1, 0), v)
        if self.joined(l, edge.mean(0), l['y'][k]):
            return
        if self.ground is None:
            self.quad('M_Concrete', edge, edge, h - 2.5, roof, (out[0], 0, out[1]), v)
            return
        self.quad('M_Concrete', edge, edge, h - 2.5, h + self.ground, (out[0], 0, out[1]), v)
        self.quad('M_Concrete', edge, edge, h + self.ground, roof, (out[0], 0, out[1]), v)

    def face(self, p):
        """The front wall of the box, with the opening in it."""
        st, half = self.style, p['half']
        h = p['y'] + self.b.lift
        left, right = -p['side'][-1], p['side'][1]
        top = st['roof'] + .7
        wall = Polygon([(left, -2.5), (right, -2.5), (right, top), (left, top)])
        a, b = st['height'], st['height'] - 1.
        mouth = Polygon([(-half, 0), (half, 0), (half, b), (half - .8, a), (.8 - half, a), (-half, b)])
        mouth = mouth.union(Polygon([(-half, -.02), (half, -.02), (half, .5), (-half, .5)]))
        from roadmesh import triangulate
        right_of = np.array([-p['t'][1], p['t'][0]])
        # no wall across a road that runs beside this one
        front = shapely.LineString([p['at'] + right_of * left, p['at'] + right_of * right])
        for j in self.b.ribbon_tree.query(front, predicate='intersects'):
            o = self.b.roads[j]
            if abs(o['y'][np.hypot(*(o['p'] - p['at']).T).argmin()] - p['y']) > 3:
                continue
            for part in shapely.get_parts(shapely.intersection(front, self.shapes.get(j, self.b.ribbons[j]))):
                if part.length > .1:
                    u = (np.asarray(part.coords) - p['at']) @ right_of
                    mouth = mouth.union(Polygon([(u.min(), -.02), (u.max(), -.02), (u.max(), b), (u.min(), b)]))
        front = [wall.difference(mouth)]
        if self.ground is not None:
            front = [front[0].intersection(shapely.box(left - 1, a, right + 1, b)) for a, b in ((-9, self.ground), (self.ground, 99))]
        for depth, normal, shape in (*((-.05, -p['t'], s) for s in front),
                                     (.35, p['t'], Polygon([(left, st['roof'] - .1), (right, st['roof'] - .1), (right, top), (left, top)]))):
            pts, tri = triangulate(shape)
            q = p['at'] + p['t'] * depth + pts[:, :1] * right_of
            pos = np.c_[q[:, 0], h + pts[:, 1], q[:, 1]]
            self.b.emit('Tunnel', 'M_Concrete', pos, np.tile([normal[0], 0, normal[1]], (len(pts), 1)),
                        [pts[:, ::-1]], tri)
        ends = np.array([p['at'] + p['t'] * d + right_of * left for d in (-.05, .35)])
        other = ends + right_of * (right - left)
        self.quad('M_Concrete', ends, other, np.full(2, h + top), np.full(2, h + top), (0, 1, 0), (0, .4))
