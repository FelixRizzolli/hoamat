"""The roads and the ground, as the placement rules see them. Metres: x east, y up, z south."""
import collections
import json
import numpy as np
from PIL import Image
from scipy import ndimage as nd
from scipy.sparse import csr_matrix
from scipy.sparse.csgraph import dijkstra
from scipy.spatial import cKDTree
import shapely


def right(d):
    """The direction to the right of d, both (x, z)."""
    return np.array([-d[1], d[0]])


class Line:
    def __init__(self, o):
        p = np.array(o['points'], float)
        keep = np.r_[True, np.hypot(*np.diff(p[:, [0, 2]], axis=0).T) > .05]
        p = p[keep]
        self.cls, self.name, self.bridge, self.width = o['cls'], o['name'], o['bridge'], o['width']
        self.tunnel, self.oneway = o['tunnel'], o['oneway']
        self.p, self.y = p[:, [0, 2]], p[:, 1]
        self.s = np.r_[0, np.cumsum(np.hypot(*np.diff(self.p, axis=0).T))]
        self.hw, self.length = self.width / 2, float(self.s[-1])
        self.survey = o.get('survey')       # a measured road has its true width at every point
        self.half = np.array(o['widths'], float)[keep] / 2 if 'widths' in o else None

    def at(self, s):
        """Position, direction and road height at a distance along the line."""
        s = min(max(s, 0), self.length)
        i = min(max(np.searchsorted(self.s, s, 'right') - 1, 0), len(self.s) - 2)
        t = (s - self.s[i]) / (self.s[i + 1] - self.s[i])
        d = (self.p[i + 1] - self.p[i]) / (self.s[i + 1] - self.s[i])
        return self.p[i] * (1 - t) + self.p[i + 1] * t, d, float(self.y[i] * (1 - t) + self.y[i + 1] * t)

    def half_at(self, s):
        return self.hw if self.half is None else np.interp(s, self.s, self.half)

    def beside(self, s, side, offset):
        """Point beside the road: side +1 is right of the line direction, offset counts from the edge."""
        p, d, _ = self.at(s)
        return p + right(d) * side * (self.half_at(s) + offset)


class World:
    def __init__(self, source, cfg):
        self.cfg = cfg
        area = json.load(open(source + '/area.json'))
        v = np.asarray(Image.open(source + '/heightmap.png')).astype(float)
        self.height = area['zCentre'] + (v - 32768) * area['zScale'] / 128 / 100
        self.x0, self.z0, self.cell = area['x0'], area['z0'], area['cell']
        every = [Line(o) for o in json.load(open(source + '/roads.json', encoding='utf-8'))]
        self.network = [l for l in every if l.cls not in ('river', 'rail')]     # with tunnels, to find the way
        self.lines = [l for l in every if not l.tunnel]
        self.roads = [l for l in self.lines if l.cls not in ('river', 'rail')]
        tubes = [l for l in every if l.tunnel]
        mouths = [p for l in tubes for p in (l.p[0], l.p[-1])]
        self.mouths = cKDTree(np.array(mouths)) if mouths else None
        self.blocked = [shapely.Polygon(p) for p in area.get('blocked', [])]
        self._samples()
        self._junctions()
        self._village()
        self._graph()

    def ground(self, q):
        q = np.atleast_2d(q)
        h = nd.map_coordinates(self.height, [(q[:, 1] - self.z0) / self.cell, (q[:, 0] - self.x0) / self.cell],
                               order=1, mode='nearest')
        return float(h[0]) if len(h) == 1 else h

    def _samples(self):
        pts, hw, own, hs, edge = [], [], [], [], []
        for i, l in enumerate(self.lines):
            s = np.linspace(0, l.length, max(2, int(l.length / .5) + 2))
            pts.append(np.c_[np.interp(s, l.s, l.p[:, 0]), np.interp(s, l.s, l.p[:, 1])])
            hw.append(np.full(len(s), l.half_at(s)))
            hs.append(np.interp(s, l.s, l.y))
            own.append(np.full(len(s), i))
            edge.append(np.minimum(s, l.length - s))
        self.pts, self.hws, self.own, self.hs, self.from_end = map(np.concatenate, (pts, hw, own, hs, edge))
        self.tree = cKDTree(self.pts)

    def clearance(self, q):
        """Smallest distance from the points to the edge of any road, railway or river. Negative: on it."""
        best = 99.
        for p, near in zip(np.atleast_2d(q), self.tree.query_ball_point(np.atleast_2d(q), 30.)):
            if near:
                d = np.hypot(*(self.pts[near] - p).T) - self.hws[near]
                best = min(best, float(d.min()))
        return best

    def _junctions(self):
        found = []
        road = np.array([l.cls not in ('river', 'rail') for l in self.lines])
        for i, l in enumerate(self.lines):
            if not road[i]:
                continue
            for p, y in ((l.p[0], l.y[0]), (l.p[-1], l.y[-1])):
                near = [k for k in self.tree.query_ball_point(p, 3.5)
                        if self.own[k] != i and road[self.own[k]] and abs(self.hs[k] - y) < 2.5]
                others = {int(self.own[k]) for k in near}
                through = any(self.from_end[k] > 6 for k in near)
                if len(others) > 1 or through:
                    hw = max([l.hw] + [self.lines[o].hw for o in others])
                    found.append((p[0], p[1], hw + self.cfg['junctionRadius']))
        geo = [shapely.LineString(l.p) for l in self.roads]
        tree = shapely.STRtree(geo)
        for i, j in zip(*tree.query(geo, predicate='intersects')):
            a, b = self.roads[i], self.roads[j]
            if i >= j or a.bridge or b.bridge:
                continue
            for p in shapely.get_parts(shapely.intersection(geo[i], geo[j])):
                if p.geom_type == 'Point':
                    ends = min(np.hypot(*(np.array(p.coords[0]) - e)) for e in (a.p[0], a.p[-1], b.p[0], b.p[-1]))
                    if ends > 4:
                        found.append((p.x, p.y, max(a.hw, b.hw) + self.cfg['junctionRadius']))
        self.junctions = np.array(found)
        self.junction_tree = cKDTree(self.junctions[:, :2])

    def in_junction(self, q):
        for p in np.atleast_2d(q):
            for k in self.junction_tree.query_ball_point(p, 25.):
                if np.hypot(*(p - self.junctions[k, :2])) < self.junctions[k, 2]:
                    return True
        return False

    def _village(self):
        """Built-up areas, recognised by the density of residential streets."""
        v = self.cfg['village']
        c = v['cell']
        size = (int((self.height.shape[0] - 1) * self.cell / c) + 1, int((self.height.shape[1] - 1) * self.cell / c) + 1)
        g = np.zeros(size)
        for l in self.roads:
            if l.cls == 'residential':
                mid = (l.p[:-1] + l.p[1:]) / 2
                np.add.at(g, (((mid[:, 1] - self.z0) / c).astype(int), ((mid[:, 0] - self.x0) / c).astype(int)),
                          np.diff(l.s))
        n = v['window'] // c
        self.labels, _ = nd.label(nd.uniform_filter(g, n) * n * n > v['minResidential'])
        # the built-up area of each named town is the one nearest to its centre
        cells = np.argwhere(self.labels)
        self.towns = {}
        for town in self.cfg['towns']:
            x, z = town['at']
            d = np.hypot(cells[:, 1] * c + self.x0 - x, cells[:, 0] * c + self.z0 - z)
            self.towns[town['de']] = int(self.labels[tuple(cells[d.argmin()])])

    def village(self, p):
        """Number of the built-up area at a point, 0 outside."""
        c = self.cfg['village']['cell']
        r, k = int((p[1] - self.z0) / c), int((p[0] - self.x0) / c)
        if 0 <= r < self.labels.shape[0] and 0 <= k < self.labels.shape[1]:
            return int(self.labels[r, k])
        return 0

    def _graph(self):
        """Road network for finding the way to a destination and walking along a road."""
        index, nodes, edges = {}, [], {}
        ids = []
        for l in self.network:
            row = []
            for p, y in zip(l.p, l.y):
                key = (round(p[0]), round(p[1]), round(y / 3))
                if key not in index:
                    index[key] = len(nodes)
                    nodes.append(p)
                row.append(index[key])
            ids.append(row)
            for a, b, d in zip(row[:-1], row[1:], np.diff(l.s)):
                if a != b:
                    edges[a, b] = edges[b, a] = (float(d), l.cls)
        self.nodes = np.array(nodes)
        tree = cKDTree(self.nodes)
        for l, row in zip(self.network, ids):       # side roads join the line they meet
            for a, y in ((row[0], l.y[0]), (row[-1], l.y[-1])):
                for b in tree.query_ball_point(self.nodes[a], 3.5):
                    if b != a and (a, b) not in edges:
                        d = float(np.hypot(*(self.nodes[a] - self.nodes[b])))
                        edges[a, b] = edges[b, a] = (d, 'join')
        self.node_tree, self.edges = tree, edges
        self.next = collections.defaultdict(list)
        for a, b in edges:
            self.next[a].append(b)
        ij = np.array(list(edges))
        self.matrix = csr_matrix(([edges[a, b][0] + .01 for a, b in edges], (ij[:, 0], ij[:, 1])),
                                 shape=(len(nodes),) * 2)

    def way_to(self, at):
        """Distance to a destination from every node, and the next node on the way."""
        _, goal = self.node_tree.query(at)
        return dijkstra(self.matrix, indices=int(goal), return_predecessors=True)

    def walk(self, node, heading, distance):
        """Follow the road as straight as possible. Returns the visited nodes."""
        out, done, seen = [node], 0., {node}
        while done < distance:
            options = []
            for b in self.next[node]:
                d = self.nodes[b] - self.nodes[node]
                n = np.hypot(*d)
                if b not in seen and n > 0:
                    options.append((float(d @ heading) / n, b, d / n, n))
            if not options:
                break
            score, node, direction, n = max(options, key=lambda o: o[0])
            if score < -.2:
                break
            if n > 1:
                heading = direction
            seen.add(node)
            out.append(node)
            done += n
        return out
