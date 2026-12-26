"""Road, rail, bridge and river surfaces.

The surfaces never overlap: every piece is cut out of what a more important piece already covers, so
junctions have no flicker. A minor road takes over the height of the road it meets, so there are no
steps. Markings are drawn by the material from the UVs:

    UV0  metres from the left edge, metres along the road (wrapped at WRAP)
    UV1  road width, style (STYLE_*)
    UV2  metres beyond the stop line, its kind (1 give way, 2 stop; negative: left half)
    UV3  flags (1 solid centre line, 2 left edge open, 4 right edge open), age of the asphalt
"""
import collections
import numpy as np
import shapely
from scipy import ndimage as nd
from shapely.geometry import LineString, Point, Polygon
from shapely.strtree import STRtree

from glb import Mesh
from roadnet import RAIL, RIVER, normals_of, outgoing, priority

WRAP = 240.0        # a common multiple of all dash patterns
TILE = 1275.0       # one mesh per tile and kind, same size as a landscape component
CELL = 8.0
STYLE_JUNCTION, STYLE_PLAIN, STYLE_MOTORWAY, STYLE_EDGES, STYLE_RURAL, STYLE_URBAN = -1, 0, 1, 2, 3, 4
UP = np.array([0., 1., 0.])


def offsets(p, t, half, side):
    """The line half metres to one side (side -1 left, 1 right), without loops on the inside of curves."""
    n = normals_of(t)
    seg = np.maximum(np.hypot(*np.diff(p, axis=0).T), 1e-6)
    turn = np.r_[0, (t[:-1, 0] * t[1:, 1] - t[:-1, 1] * t[1:, 0]) / seg]
    k = nd.maximum_filter1d(np.maximum(turn * side, 0), 3)
    reach = np.minimum(half, .9 / np.maximum(k, 1e-6))
    return p + n * (reach * side)[:, None]


def project(line, q):
    """For points q: distance to the centre line, running length, signed offset and how far beyond an end.

    The running length is found between cross sections, the same way the surface is built."""
    p, s, tangent = line['p'], line['s'], line['t']
    first, last = 0, len(p) - 1
    if last > 24:       # only the part of a long line near the points
        near = ((q[:, None] - p) ** 2).sum(2).argmin(1)
        first, last = max(0, near.min() - 5), min(last, near.max() + 5)
    total = len(p) - 1
    p, s, tangent = p[first:last + 1], s[first:last + 1], tangent[first:last + 1]
    a, b = p[:-1], p[1:]
    ab = b - a
    t = np.clip(((q[:, None] - a) * ab).sum(2) / np.maximum((ab * ab).sum(1), 1e-9), 0, 1)
    foot = a + ab * t[..., None]
    d = np.linalg.norm(q[:, None] - foot, axis=2)
    k = d.argmin(1)
    r = np.arange(len(q))
    off = q - foot[r, k]
    side = np.sign(off[:, 1] * ab[k, 0] - off[:, 0] * ab[k, 1])
    dist = d[r, k]
    d0, d1 = ((q - p[k]) * tangent[k]).sum(1), ((q - p[k + 1]) * tangent[k + 1]).sum(1)
    k = np.clip(k - (d0 < 0) + (d1 > 0), 0, len(a) - 1)
    d0, d1 = ((q - p[k]) * tangent[k]).sum(1), ((q - p[k + 1]) * tangent[k + 1]).sum(1)
    u = np.clip(d0 / np.where(np.abs(d0 - d1) > 1e-6, d0 - d1, 1e-6), 0, 1)
    past = np.where((k + first == 0) & (d0 < 0), -d0, 0) + np.where((k + first == total - 1) & (d1 > 0), d1, 0)
    return dist, s[k] + (s[k + 1] - s[k]) * u, dist * side, past


class Cover:
    """What is already built, in a grid."""

    def __init__(self):
        self.grid = collections.defaultdict(list)

    def cells(self, poly):
        x0, z0, x1, z1 = poly.bounds
        return [(i, j) for i in range(int(x0 // CELL), int(x1 // CELL) + 1)
                for j in range(int(z0 // CELL), int(z1 // CELL) + 1)]

    def add(self, poly, chain, v, y):
        item = (poly, chain, v, y)
        for c in self.cells(poly):
            self.grid[c].append(item)

    def near(self, poly, chain=None, v=0, y=0, reach=0):
        seen, out = set(), []
        for c in self.cells(poly):
            for item in self.grid.get(c, ()):
                if id(item) in seen:
                    continue
                seen.add(id(item))
                other, oc, ov, oy = item
                if abs(oy - y) < 2.0 and not (oc == chain and abs(ov - v) < reach) and other.intersects(poly):
                    out.append(other)
        return out


def cut(poly, others):
    if not others:
        return [poly]
    left = shapely.difference(poly, shapely.union_all(others, grid_size=.001), grid_size=.001)
    return [p for p in shapely.get_parts(left) if p.geom_type == 'Polygon' and p.area > .02]


def triangulate(poly):
    """Corner points and triangles of a polygon."""
    tris = shapely.get_parts(shapely.constrained_delaunay_triangles(poly))
    pts = np.array([np.asarray(t.exterior.coords)[:3] for t in tris]).reshape(-1, 2)
    if not len(pts):
        return pts, np.zeros((0, 3), int)
    uniq, inverse = np.unique(np.round(pts, 3), axis=0, return_inverse=True)
    return uniq, inverse.reshape(-1, 3)


class Builder:
    def __init__(self, lines, nodes, area, style, built_up, ground):
        self.lines, self.nodes, self.area, self.style = lines, nodes, area, style
        self.ground = ground
        self.tiles = collections.defaultdict(Mesh)
        self.origin = {}
        self.asphalt, self.pavement, self.shoulder = Cover(), Cover(), Cover()
        self.gaps = []      # surface height above the terrain, for the check
        self.lift = style['lift']
        self.land = None    # the finished terrain, for retaining walls
        self.keep_free = None   # shape without pavements
        self.rows = None    # (first, last) tile rows to build, for working in parallel
        self.roads = [l for l in lines if l['cls'] != RIVER]
        for l in lines:
            l['urban'] = built_up(l['p']) > style['pavement']['builtUpShare']
        self.lanes = [LineString(l['p']) for l in self.roads]
        self.lane_tree = STRtree(self.lanes)
        self.ribbons = [self.ribbon(l) for l in self.roads]
        self.ribbon_tree = STRtree(self.ribbons)

    def ribbon(self, l, extra=0.):
        a = offsets(l['p'], l['t'], l['w'] / 2 + extra, -1)
        b = offsets(l['p'], l['t'], l['w'] / 2 + extra, 1)
        return shapely.make_valid(Polygon(np.r_[a, b[::-1]]))

    # ---- heights -------------------------------------------------------------------------------

    def higher(self, l):
        """More important roads close enough to shape the height of this one, least important first."""
        near = self.lane_tree.query(self.lanes[l['index']], predicate='dwithin', distance=30)
        # pieces of one chain need an order too
        order = lambda o: (o['cls'], not o.get('leads'), *priority(o), o['index'])
        return sorted((self.roads[j] for j in near if order(self.roads[j]) < order(l)), key=order, reverse=True)

    def surface(self, l, q, s):
        """Height of road l at the points q with running length s, before the lift.

        Every road starts from its own height and takes over that of each more important one it comes
        close to, always in the same order, so two roads get the same height where they touch."""
        y = np.interp(s, l['s'], l['y0'])
        low, high = q.min(0), q.max(0)
        for o in l['higher']:
            if (o['box'][0] > high).any() or (o['box'][1] < low).any():      # too far away to matter
                continue
            d, at, _, past = project(o, q)
            yo = np.interp(at, o['s'], o['y0'])
            t = np.clip((d - np.interp(at, o['s'], o['w']) / 2 - .2) / 8, 0, 1)
            w = (1 - t * t * (3 - 2 * t)) * np.clip(2.5 - np.abs(yo - y), 0, 1)    # not across levels
            w = w * np.clip(1 - past / .5, 0, 1)    # a road only counts alongside its own length
            y = y + (yo - y) * w
        return y

    def settle_heights(self):
        for i, l in enumerate(self.roads):
            l['index'] = i
            l['y0'] = l['y']
            if l.get('leads'):      # comes down a little at the junction, so that the others need not climb to it
                o = l['leads']
                k = np.hypot(*(l['p'][[0, -1]] - o['at']).T).argmin()
                d = np.abs(l['s'] - l['s'][-k]) / o['length']
                l['y0'] = l['y'] - o['dip'] * np.sin(np.pi * np.minimum(d, 1) ** .6) ** 2
            reach = l['w'].max() / 2 + 8.3
            l['box'] = l['p'].min(0) - reach, l['p'].max(0) + reach
        for l in self.roads:
            l['higher'] = self.higher(l)
            l['y'] = self.surface(l, l['p'], l['s'])

    def here(self, p, margin=60.):
        """Which points matter for the tile rows that are being built."""
        z = np.atleast_2d(p)[:, 1] - self.area['z0']
        if not self.rows:
            return np.ones(len(z), bool)
        return (z > self.rows[0] * TILE - margin) & (z < self.rows[1] * TILE + margin)

    # ---- output --------------------------------------------------------------------------------

    def emit(self, kind, material, pos, nor, uv, tri):
        """pos is n x 3 in world metres; the mesh tile is chosen by the first triangle."""
        if not len(tri):
            return
        mid = pos[tri[0]].mean(0)
        tx, tz = (int((mid[0] - self.area['x0']) // TILE), int((mid[2] - self.area['z0']) // TILE))
        if self.rows and not self.rows[0] <= tz < self.rows[1]:
            return
        key = (kind, tx, tz)
        if key not in self.origin:
            self.origin[key] = np.array([self.area['x0'] + (tx + .5) * TILE, round(float(mid[1])),
                                         self.area['z0'] + (tz + .5) * TILE])
        self.tiles[key].add(material, pos - self.origin[key], nor, uv, tri)

    def wall(self, kind, material, a, b, ya, yb, height, out, v=0., tops=None):
        """A vertical face from a to b (x, z), between the base heights ya/yb and height above them, or tops."""
        length = float(np.hypot(*(b - a)))
        top_a, top_b = tops or (ya + height, yb + height)
        pos = np.array([[a[0], ya, a[1]], [b[0], yb, b[1]], [a[0], top_a, a[1]], [b[0], top_b, b[1]]])
        nor = np.tile([out[0], 0, out[1]], (4, 1))
        uv = np.array([[0, v], [0, v + length], [top_a - ya, v], [top_b - yb, v + length]])
        self.emit(kind, material, pos, nor, [uv], np.array([[0, 1, 2], [1, 3, 2]]))

    def skirt(self, a, b, ya, yb, out_a, out_b):
        """A bank of gravel from an open edge down into the ground, so that no gap shows below it."""
        low_a, low_b = a + out_a * .7, b + out_b * .7
        if self.land:
            q = np.array([a, b, low_a, low_b])
            floor = self.land(q[:, 0], q[:, 1])
            deep = max(ya, yb) - floor.min()
            if deep > 1.4:      # the land falls away: a retaining wall instead of a bank
                foot = min(ya, yb, floor.min()) - .6
                self.wall('Road', 'M_Concrete', a, b, foot, foot, 1., (out_a + out_b) / 2, tops=(ya, yb))
                return
        pos = np.array([[a[0], ya, a[1]], [b[0], yb, b[1]], [low_a[0], ya - 1.5, low_a[1]],
                        [low_b[0], yb - 1.5, low_b[1]]])
        normal = np.array([(out_a[0] + out_b[0]) / 2, .5, (out_a[1] + out_b[1]) / 2])
        v = a @ (b - a) / max(np.hypot(*(b - a)), 1e-6) % WRAP
        uv = np.array([[.35, v], [.35, v + np.hypot(*(b - a))], [.9, v], [.9, v + np.hypot(*(b - a))]])
        self.emit('Road', 'M_Shoulder', pos, np.tile(normal / np.linalg.norm(normal), (4, 1)), [uv],
                  np.array([[0, 1, 2], [1, 3, 2]]))

    def built(self, q, y, covers):
        """Is there a surface at this point and about this height already?"""
        probe = Point(q)
        return any(o.contains(probe) for cover in covers for o in cover.near(probe.buffer(.05), None, 0, y))

    def pavement_skirt(self, a, b, ya, yb, out):
        self.skirt(a, b, ya, yb, out, out)

    def outer_skirt(self, l, k, side, width):
        """The skirt along the outer side of the verge of piece k."""
        edge = offsets(l['p'][k:k + 2], l['t'][k:k + 2], l['w'][k:k + 2] / 2 + width, side)
        out = normals_of(l['t'][k:k + 2]) * side
        mid = edge.mean(0)
        ym = float(l['y'][k] + l['y'][k + 1]) / 2
        if self.built(mid + out.mean(0) * .05, ym, [self.asphalt, self.pavement]):
            return
        y = self.surface(l, edge, l['s'][k:k + 2]) - .14
        self.skirt(edge[0], edge[1], y[0], y[1], out[0], out[1])

    # ---- road markings -------------------------------------------------------------------------

    def plan_markings(self):
        """Decides style per road and finds the give-way and stop lines."""
        for l in self.roads:
            c, w = l['cls'], l['width']
            if c == 0:
                l['style'] = STYLE_MOTORWAY if w >= 9 else STYLE_EDGES
            elif l['oneway'] and c <= 4:
                l['style'] = STYLE_MOTORWAY if w >= 7 and not l['link'] else STYLE_EDGES
            elif c <= 4:
                l['style'] = (STYLE_URBAN if l['urban'].mean() > .5 else STYLE_RURAL) if w >= 6.4 else STYLE_EDGES
            else:
                l['style'] = STYLE_PLAIN
            l['stops'] = []
            bend = np.abs(np.gradient(np.unwrap(np.arctan2(*np.gradient(l['p'], axis=0).T)))) / np.gradient(l['s'])
            l['solid'] = nd.maximum_filter1d(bend, 15) > 1 / 110
        for n in self.nodes:
            ends = [(self.lines[i], e) for i, e in n['ends'] if self.lines[i]['cls'] < RAIL]
            if len(ends) < 3:
                continue
            major, me = min(ends, key=lambda x: priority(x[0]))
            if major['cls'] > 4:
                continue
            axis = outgoing(major, me)
            for l, e in ends:
                if l['cls'] <= major['cls'] or l['chain'] == major['chain']:
                    continue
                d = outgoing(l, e)
                sine = max(abs(d[0] * axis[1] - d[1] * axis[0]), .4)
                at = major['width'] / 2 / sine + l['width'] / 2 / sine * np.sqrt(max(0, 1 - sine * sine)) + .6
                if at + 4 > l['s'][-1]:
                    continue
                # traffic toward the node keeps to its right
                toward = (1 if e == 1 else -1) * l['direction']
                kind = 2 if l['cls'] - major['cls'] >= 3 else 1
                l['stops'].append((e, at, kind * toward))

    def open_side(self, l, mid, out, y):
        """Does another road join at this edge?"""
        p = Point(mid + out * .7)
        for j in self.ribbon_tree.query(p, predicate='intersects'):
            o = self.roads[j]
            if o['chain'] != l['chain'] and o['cls'] < RAIL:
                _, at, _, _ = project(o, mid[None])
                if abs(np.interp(at[0], o['s'], o['y']) - y) < 1:
                    return True
        return False

    # ---- asphalt -------------------------------------------------------------------------------

    def carriageways(self):
        for l in sorted(self.roads, key=priority):
            self.road(l)

    def road(self, l):
        p, s, w = l['p'], l['s'], l['w']
        bridge, rail = l['bridge'], l['cls'] == RAIL
        kind = 'Bridge' if bridge else 'Rail' if rail else 'Tunnel' if l['tunnel'] else 'Road'
        material = 'M_Ballast' if rail else 'M_Asphalt'
        tangent = l['t']
        L, R = offsets(p, tangent, w / 2, -1), offsets(p, tangent, w / 2, 1)
        # u runs from the left edge when looking along the chain
        if l['direction'] < 0:
            L, R = R, L
        tone = self.style['tone'].get(l.get('name_cls'), .6)
        tone = float(np.clip(tone + (l['chain'] * .6180339 % 1 - .5) * .18, 0, 1))
        slope = np.gradient(l['y'], s)
        nor = np.c_[-slope * tangent[:, 0], np.ones(len(s)), -slope * tangent[:, 1]]
        nor /= np.linalg.norm(nor, axis=1)[:, None]
        for k in np.flatnonzero(self.here(p[:-1])):
            quad = shapely.make_valid(Polygon([L[k], R[k], R[k + 1], L[k + 1]]))
            if quad.area < .02:
                continue
            ym = float(l['y'][k] + l['y'][k + 1]) / 2
            vm = float(l['v'][k] + l['v'][k + 1]) / 2
            reach = max(2.5 * float(w[k]), 6.)
            pieces = [q for part in shapely.get_parts(quad) if part.geom_type == 'Polygon'
                      for q in cut(part, self.asphalt.near(part, l['chain'], vm, ym, reach))]
            self.asphalt.add(quad, l['chain'], vm, ym)
            if not pieces:
                continue
            flags = 0
            if l['style'] > 0:
                flags = int(l['solid'][k])
                right = np.array([-tangent[k][1], tangent[k][0]]) * l['direction']
                mid = (p[k] + p[k + 1]) / 2
                for bit, side in ((2, -1), (4, 1)):
                    if self.open_side(l, mid + right * side * w[k] / 2, right * side, ym):
                        flags |= bit
            stop = None
            for end, at, code in l['stops']:
                d = (s[k] if end == 0 else s[-1] - s[k + 1])
                if at - 3 < d < at + 3:
                    stop = (end, at, code)
            start_v = np.floor(min(l['v'][k], l['v'][k + 1]) / WRAP) * WRAP
            a, b = p[k], p[k + 1]
            ab = b - a
            for piece in pieces:
                pts, tri = triangulate(piece)
                if not len(tri):
                    continue
                # 0 on this cross section and 1 on the next one, so that neighbouring quads agree on heights
                d0, d1 = (pts - a) @ tangent[k], (pts - b) @ tangent[k + 1]
                t = np.clip(d0 / np.where(np.abs(d0 - d1) > 1e-6, d0 - d1, 1e-6), 0, 1)
                at = s[k] + (s[k + 1] - s[k]) * t
                width = w[k] + (w[k + 1] - w[k]) * t
                right = np.c_[np.interp(at, s, -tangent[:, 1]), np.interp(at, s, tangent[:, 0])]
                u = ((pts - (a + ab * t[:, None])) * right).sum(1) * l['direction'] + width / 2
                v = l['v'][k] + (l['v'][k + 1] - l['v'][k]) * t - start_v
                y = self.surface(l, pts, at) + self.lift
                pos = np.c_[pts[:, 0], y, pts[:, 1]]
                dist = np.full(len(pts), 100.)
                code = 0
                if stop:
                    end, line_at, code = stop
                    dist = (at if end == 0 else s[-1] - at) - line_at
                uv = [np.c_[u, v], np.c_[width, np.full(len(pts), l['style'])],
                      np.c_[dist, np.full(len(pts), code)], np.c_[np.full(len(pts), flags), np.full(len(pts), tone)]]
                normal = np.c_[np.interp(at, s, nor[:, 0]), np.interp(at, s, nor[:, 1]), np.interp(at, s, nor[:, 2])]
                self.emit(kind, material, pos, normal, uv, tri)
                if not bridge and not l['tunnel']:
                    self.gaps.append(pos)

    def fillets(self):
        """Rounded corners where roads meet."""
        radius = self.style['filletRadius']
        for n in self.nodes:
            ends = [(self.lines[i], e) for i, e in n['ends'] if self.lines[i]['cls'] < RAIL]
            if len(ends) < 3 or not self.here(n['at'])[0]:
                continue
            here = Point(n['at'])
            disk = here.buffer(22)
            near = [self.roads[j] for j in self.ribbon_tree.query(disk, predicate='intersects')]
            y0 = float(ends[0][0]['y'][-ends[0][1]])
            near = [o for o in near if o['cls'] < RAIL
                    and abs(np.interp(project(o, n['at'][None])[1][0], o['s'], o['y']) - y0) < 2]
            if not near:
                continue
            union = shapely.union_all([shapely.intersection(self.ribbons[o['index']], here.buffer(30))
                                       for o in near], grid_size=.001)
            closed = union.buffer(radius, quad_segs=6).buffer(-radius, quad_segs=6)
            corners = shapely.difference(closed, union, grid_size=.001).intersection(disk)
            key = ('junction', ends[0][0]['node'][ends[0][1]])
            for corner in shapely.get_parts(corners):
                if corner.geom_type != 'Polygon' or corner.area < .3:
                    continue
                pieces = cut(corner, self.asphalt.near(corner, key, 0, y0))
                for piece in pieces:
                    pts, tri = triangulate(shapely.segmentize(piece, 1.5))
                    if not len(tri):
                        continue
                    y = self.blend_height(near, pts) + self.lift
                    pos = np.c_[pts[:, 0], y, pts[:, 1]]
                    tone = self.style['tone'].get(ends[0][0].get('name_cls'), .6)
                    uv = [np.c_[np.full(len(pts), 4.), pts[:, 1] % WRAP],
                          np.c_[np.full(len(pts), 8.), np.full(len(pts), STYLE_JUNCTION)],
                          np.c_[np.full(len(pts), 100.), np.zeros(len(pts))],
                          np.c_[np.zeros(len(pts)), np.full(len(pts), tone)]]
                    self.emit('Road', 'M_Asphalt', pos, np.tile(UP, (len(pts), 1)), uv, tri)
                    # the open side of the corner
                    ring = np.asarray(shapely.segmentize(shapely.geometry.polygon.orient(piece), 1.5).exterior.coords)
                    for a, b in zip(ring[:-1], ring[1:]):
                        length = np.hypot(*(b - a))
                        if length < .05:
                            continue
                        out = np.array([b[1] - a[1], a[0] - b[0]]) / length
                        probe = (a + b) / 2 + out * .1
                        if union.buffer(.02).contains(Point(probe)) or self.built(probe, y0, [self.asphalt]):
                            continue
                        h = self.blend_height(near, np.array([a, b])) + self.lift - .01
                        self.skirt(a, b, h[0], h[1], out, out)
                    self.asphalt.add(piece, key, 0, y0)
                    self.gaps.append(pos)

    def blend_height(self, roads, pts):
        """Height between several roads, matching each one at its own edge."""
        heights, weights = [], []
        for o in roads:
            d, at, _, _ = project(o, pts)
            gap = np.maximum(d - np.interp(at, o['s'], o['w']) / 2, 0)
            heights.append(self.surface(o, pts, at))
            weights.append(1 / (gap + .02) ** 3)
        w = np.array(weights)
        return (w * np.array(heights)).sum(0) / w.sum(0)

    # ---- verges --------------------------------------------------------------------------------

    def has_pavement(self, l):
        return not l['bridge'] and not l['tunnel'] and l.get('name_cls') in self.style['pavement']['classes']

    def band(self, l, k, side, inner, outer):
        """The quad beside piece k of a road, between two distances from its centre line."""
        ks = slice(max(0, k - 1), k + 3)
        first = k - ks.start
        a = offsets(l['p'][ks], l['t'][ks], l['w'][ks] / 2 + inner, side)[first:first + 2]
        b = offsets(l['p'][ks], l['t'][ks], l['w'][ks] / 2 + outer, side)[first:first + 2]
        return shapely.make_valid(Polygon([a[0], a[1], b[1], b[0]]))

    def verges(self):
        pavement, gravel = self.style['pavement'], self.style['shoulderWidth']
        solid = [l for l in sorted(self.roads, key=priority) if not l['bridge'] and not l['tunnel'] and l['cls'] < RAIL]
        for paved in (True, False):
            for l in solid:
                for k in np.flatnonzero(self.here(l['p'][:-1])):
                    urban = self.has_pavement(l) and l['urban'][k] and not (
                        self.keep_free is not None and self.keep_free.contains(Point(l['p'][k])))
                    if paved != urban:
                        continue
                    for side in (-1, 1):
                        if paved:
                            self.pave(l, k, side, pavement['width'], pavement['kerb'])
                        else:
                            self.gravel(l, k, side, gravel)
                            self.outer_skirt(l, k, side, gravel)

    def pieces_beside(self, quad, l, k, covers):
        ym = float(l['y'][k] + l['y'][k + 1]) / 2
        vm = float(l['v'][k] + l['v'][k + 1]) / 2
        out = []
        for part in shapely.get_parts(quad):
            if part.geom_type != 'Polygon' or part.area < .02:
                continue
            others = self.asphalt.near(part, None, 0, ym)
            for cover in covers:
                others += cover.near(part, l['chain'], vm, ym, 6.)
            out += cut(part, others)
        return out, ym, vm

    def pave(self, l, k, side, width, kerb):
        quad = self.band(l, k, side, 0, width)
        pieces, ym, vm = self.pieces_beside(quad, l, k, [self.pavement])
        self.pavement.add(quad, l['chain'], vm, ym)
        for piece in pieces:
            pts, tri = triangulate(piece)
            if not len(tri):
                continue
            d, at, _, _ = project(l, pts)
            y = self.surface(l, pts, at) + self.lift + kerb
            pos = np.c_[pts[:, 0], y, pts[:, 1]]
            u = d - np.interp(at, l['s'], l['w']) / 2
            self.emit('Road', 'M_Pavement', pos, np.tile(UP, (len(pts), 1)), [np.c_[u, at % WRAP]], tri)
            self.gaps.append(pos)
            # kerb stones where the piece borders the carriageway, a plain edge at the outside
            ring = np.asarray(shapely.geometry.polygon.orient(piece).exterior.coords)
            for a, b in zip(ring[:-1], ring[1:]):
                if np.hypot(*(b - a)) < .05:
                    continue
                mid = (a + b) / 2
                out = np.array([b[1] - a[1], a[0] - b[0]]) / np.hypot(*(b - a))
                probe = Point(mid + out * .08)
                road = any(q.contains(probe) for q in self.asphalt.near(probe.buffer(.1), None, 0, ym))
                dm, atm, _, _ = project(l, mid[None])
                edge = dm[0] - np.interp(atm[0], l['s'], l['w']) / 2 > width - .1
                if not road and not edge:
                    continue
                _, ends, _, _ = project(l, np.array([a, b]))
                base = self.surface(l, np.array([a, b]), ends) + self.lift
                if road:
                    self.wall('Road', 'M_Kerb', a, b, base[0] - .03, base[1] - .03, kerb + .03, out, float(ends[0] % WRAP))
                else:
                    self.pavement_skirt(a, b, base[0] + kerb, base[1] + kerb, out)

    def gravel(self, l, k, side, width):
        quad = self.band(l, k, side, 0, width)
        pieces, ym, vm = self.pieces_beside(quad, l, k, [self.pavement, self.shoulder])
        self.shoulder.add(quad, l['chain'], vm, ym)
        for piece in pieces:
            pts, tri = triangulate(piece)
            if not len(tri):
                continue
            d, at, _, _ = project(l, pts)
            u = np.clip(d - np.interp(at, l['s'], l['w']) / 2, 0, width)
            y = self.surface(l, pts, at) + self.lift - .01 - (u / width) * (self.lift + .14)
            pos = np.c_[pts[:, 0], y, pts[:, 1]]
            self.emit('Road', 'M_Shoulder', pos, np.tile(UP, (len(pts), 1)), [np.c_[u, at % WRAP]], tri)

    # ---- bridges -------------------------------------------------------------------------------

    def bridges(self):
        rail, deck = self.style['parapet'], self.style['deck']
        verge, thick, height = rail['verge'], rail['width'], rail['height']
        for l in self.roads:
            if not l['bridge']:
                continue
            p, s = l['p'], l['s']
            y = l['y'] + self.lift
            t = l['t']
            n = normals_of(t)
            since_pier = self.style['pierSpacing'] / 2
            edge = l['w'] / 2 + verge
            for side in (-1, 1):
                road, outer = offsets(p, t, l['w'] / 2, side), offsets(p, t, edge, side)
                inner = offsets(p, t, edge - thick, side)
                for k in range(len(s) - 1):
                    out = n[k] * side
                    quad = lambda a, b, da, db, nor: self.emit(
                        'Bridge', 'M_Concrete',
                        np.array([[a[k][0], y[k] + da, a[k][1]], [a[k + 1][0], y[k + 1] + da, a[k + 1][1]],
                                  [b[k][0], y[k] + db, b[k][1]], [b[k + 1][0], y[k + 1] + db, b[k + 1][1]]]),
                        np.tile(nor, (4, 1)),
                        [np.array([[0, s[k]], [0, s[k + 1]], [1, s[k]], [1, s[k + 1]]])],
                        np.array([[0, 1, 2], [1, 3, 2]]))
                    quad(road, outer, -.005, -.005, UP)
                    quad(outer, outer, -deck, 0, [out[0], 0, out[1]])
                    # no parapet where another road joins on the bridge
                    mid = (inner[k] + inner[k + 1]) / 2
                    if any(self.roads[j]['chain'] != l['chain']
                           and abs(np.interp(project(self.roads[j], mid[None])[1][0], self.roads[j]['s'],
                                             self.roads[j]['y']) - l['y'][k]) < 1.5
                           for j in self.ribbon_tree.query(Point(mid), predicate='intersects')):
                        continue
                    self.wall('Bridge', 'M_Concrete', outer[k], outer[k + 1], y[k], y[k + 1], height, out, s[k])
                    self.wall('Bridge', 'M_Concrete', inner[k], inner[k + 1], y[k], y[k + 1], height, -out, s[k])
                    quad(inner, outer, height, height, UP)
            left, right = offsets(p, t, edge, -1), offsets(p, t, edge, 1)
            for k in range(len(s) - 1):
                pos = np.array([[left[k][0], y[k] - deck, left[k][1]], [left[k + 1][0], y[k + 1] - deck, left[k + 1][1]],
                                [right[k][0], y[k] - deck, right[k][1]],
                                [right[k + 1][0], y[k + 1] - deck, right[k + 1][1]]])
                uv = np.array([[0, s[k]], [0, s[k + 1]], [2 * edge[k], s[k]], [2 * edge[k], s[k + 1]]])
                self.emit('Bridge', 'M_Concrete', pos, np.tile(-UP, (4, 1)), [uv], np.array([[0, 1, 2], [1, 3, 2]]))
                since_pier += s[k + 1] - s[k]
                if since_pier >= self.style['pierSpacing'] and s[-1] - s[k] > 8 and not l.get('bare'):
                    since_pier = 0
                    self.pier(l, k, float(y[k]) - deck)

    def pier(self, l, k, top):
        at = l['p'][k]
        floor = float(self.ground(at[:1], at[1:])[0]) - 1.5
        if top - floor < 3.5:
            return
        # not through a road below
        probe = Point(at).buffer(float(l['w'][k]) * .35 + 1)
        for j in self.ribbon_tree.query(probe, predicate='intersects'):
            if self.roads[j]['chain'] != l['chain'] and np.mean(self.roads[j]['y']) < top - 2:
                return
        t = l['p'][k + 1] - at
        t /= max(np.hypot(*t), 1e-6)
        n = np.array([-t[1], t[0]])
        half = float(l['w'][k]) * .35
        corners = [at - t * .6 - n * half, at + t * .6 - n * half, at + t * .6 + n * half, at - t * .6 + n * half]
        for i in range(4):
            a, b = corners[i], corners[(i + 1) % 4]
            out = (a + b) / 2 - at
            self.wall('Bridge', 'M_Concrete', a, b, floor, floor, top - floor, out / np.linalg.norm(out))

    # ---- rivers --------------------------------------------------------------------------------

    def rivers(self, lift=.25):
        for l in self.lines:
            if l['cls'] != RIVER:
                continue
            p, s = l['p'], l['s']
            flow = 1 if l['y'][0] >= l['y'][-1] else -1
            L, R = offsets(p, l['t'], l['width'] / 2, -flow), offsets(p, l['t'], l['width'] / 2, flow)
            # the banks reach down, so that no gap shows where the ground beside the water is lower
            shore = [offsets(p, l['t'], l['width'] / 2 + 2.5, side) for side in (-flow, flow)]
            for edge, low in zip((L, R), shore):
                for k in range(len(s) - 1):
                    y = l['y'][k:k + 2] + lift
                    pos = np.array([[edge[k][0], y[0], edge[k][1]], [edge[k + 1][0], y[1], edge[k + 1][1]],
                                    [low[k][0], y[0] - 1.6, low[k][1]], [low[k + 1][0], y[1] - 1.6, low[k + 1][1]]])
                    uv = np.array([[0, s[k] % WRAP], [0, s[k] % WRAP + s[k + 1] - s[k]], [.5, s[k] % WRAP],
                                   [.5, s[k] % WRAP + s[k + 1] - s[k]]])
                    self.emit('River', 'M_Shoulder', pos, np.tile(UP, (4, 1)), [uv], np.array([[0, 1, 2], [1, 3, 2]]))
            for k in range(0, len(s) - 1):
                y = l['y'][k:k + 2] + lift
                pos = np.array([[L[k][0], y[0], L[k][1]], [L[k + 1][0], y[1], L[k + 1][1]],
                                [R[k][0], y[0], R[k][1]], [R[k + 1][0], y[1], R[k + 1][1]]])
                v = s[k:k + 2] * flow
                v = v - np.floor(v.min() / WRAP) * WRAP
                w = l['width']
                uv = [np.array([[0, v[0]], [0, v[1]], [w, v[0]], [w, v[1]]]), np.tile([w, 0], (4, 1))]
                self.emit('River', 'M_Water', pos, np.tile(UP, (4, 1)), uv, np.array([[0, 1, 2], [1, 3, 2]]))

    def build(self, places=None, tubes=None):
        self.plan_markings()
        self.carriageways()
        self.fillets()
        if places:
            places.build()
        if tubes:
            tubes.build()
        self.verges()
        self.bridges()
        self.rivers()
        return self.tiles, self.origin
