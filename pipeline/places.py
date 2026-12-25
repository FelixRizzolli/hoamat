"""Car parks and sports grounds, listed by hand in places.json. Shapes come from OpenStreetMap."""
import json, os
import numpy as np
import shapely
from shapely.geometry import LineString, Point, Polygon

import osm_roads
from roadmesh import STYLE_JUNCTION, UP, WRAP, cut, triangulate
from roadnet import RAIL

KINDS = {'soccer': 1, 'tennis': 2, 'sand': 3}


class Places:
    def __init__(self, builder, area, raw):
        self.b = builder
        with open(os.path.dirname(os.path.abspath(__file__)) + '/places.json') as f:
            self.places = json.load(f)
        self.parks, self.pitches, self.start = [], [], None
        for place in self.places:
            pitches = [dict(kind=q['kind'], box=self.box(osm_roads.polygon(area, raw, q['way']))) for q in place['pitches']]
            for q in pitches:
                a, b, c, d = q['box']
                g = np.linspace(.05, .95, 9)
                pts = np.array([a + (b - a) * u + (d - a) * v for u in g for v in g])
                q['y'] = float(np.median(builder.ground(pts[:, 0], pts[:, 1])))
            for way in place['parking']:
                shape = shapely.make_valid(Polygon(osm_roads.polygon(area, raw, way)))
                shape = shape.difference(shapely.union_all([Polygon(q['box']).buffer(.4) for q in pitches]))
                shape = max(shapely.get_parts(shape), key=lambda s: s.area)
                near = [builder.roads[j] for j in builder.lane_tree.query(shape, predicate='dwithin', distance=12)
                        if builder.roads[j]['cls'] < RAIL and not builder.roads[j]['tunnel']]
                self.parks.append(dict(shape=shape, near=near, bays=place['bays']))
            self.pitches += pitches
            if 'start' in place:
                self.start = place['start']

    @staticmethod
    def box(p):
        """The rectangle around an area: corner, along the short side, opposite, along the long side."""
        q = np.asarray(shapely.minimum_rotated_rectangle(Polygon(p)).exterior.coords)[:4]
        if np.hypot(*(q[1] - q[0])) > np.hypot(*(q[2] - q[1])):
            q = np.roll(q, -1, axis=0)
        return q

    def outlines(self, margin=1.5):
        """Where no lamp, sign or guard rail may stand."""
        return [np.round(np.asarray(s.buffer(margin, join_style='mitre').exterior.coords), 2).tolist()
                for s in [k['shape'] for k in self.parks] + [Polygon(q['box']) for q in self.pitches]]

    def height(self, park, pts):
        return self.b.blend_height(park['near'], pts)

    def ground_points(self, step=1.5):
        """Points with height and radius that the terrain has to be level with."""
        out = []
        for shape, level in [(k['shape'], lambda q, k=k: self.height(k, q)) for k in self.parks] + \
                            [(Polygon(q['box']), lambda p, q=q: np.full(len(p), q['y'])) for q in self.pitches]:
            x0, z0, x1, z1 = shape.bounds
            g = np.array(np.meshgrid(np.arange(x0, x1, step), np.arange(z0, z1, step))).reshape(2, -1).T
            g = g[shapely.contains_xy(shape, g[:, 0], g[:, 1])]
            out.append(np.c_[g, level(g), np.full(len(g), .8)])
        return np.concatenate(out)

    def flat(self, material, shape, level, uv):
        for part in shapely.get_parts(shape):
            if part.geom_type != 'Polygon' or part.area < .001:
                continue
            pts, tri = triangulate(shapely.segmentize(part, 3.))
            if len(tri):
                y = level(pts)
                self.b.emit('Place', material, np.c_[pts[:, 0], y, pts[:, 1]], np.tile(UP, (len(pts), 1)), uv(pts), tri)

    def edge(self, shape, level):
        ring = np.asarray(shapely.segmentize(shapely.geometry.polygon.orient(shape), 2.).exterior.coords)
        for a, b in zip(ring[:-1], ring[1:]):
            out = np.array([b[1] - a[1], a[0] - b[0]]) / max(np.hypot(*(b - a)), 1e-6)
            y = level(np.array([a, b]))
            if not self.b.built((a + b) / 2 + out * .1, float(y[0]), [self.b.asphalt]):
                self.b.skirt(a, b, y[0] - .01, y[1] - .01, out, out)

    def build(self):
        lift = self.b.lift
        for park in self.parks:
            level = lambda q: self.height(park, q) + lift
            y0 = float(level(np.asarray(park['shape'].centroid.coords))[0])
            whole = park['shape']
            for piece in cut(whole, [self.b.ribbons[o['index']] for o in park['near']]):
                self.flat('M_Asphalt', piece, level, lambda q: [
                    np.c_[np.full(len(q), 4.), q[:, 1] % WRAP], np.c_[np.full(len(q), 8.), np.full(len(q), STYLE_JUNCTION)],
                    np.c_[np.full(len(q), 100.), np.zeros(len(q))], np.c_[np.zeros(len(q)), np.full(len(q), .8)]])
                self.edge(piece, level)
                self.b.asphalt.add(piece, 'place', 0, y0 - lift)
            roads = shapely.union_all([self.b.ribbons[o['index']] for o in park['near']]).buffer(.1)
            for row in park['bays']:
                self.bays(whole, roads, row, level)
        for q in self.pitches:
            self.pitch(q)

    def bays(self, park, roads, row, level):
        a, b = np.array(row['from']), np.array(row['to'])
        d = (b - a) / np.hypot(*(b - a))
        n = np.array([-d[1], d[0]])
        if not park.contains(Point((a + b) / 2 + n * row['depth'] / 2)):
            n = -n
        strokes = [LineString([a + d * v, a + d * v + n * row['depth']]) for v in np.arange(0, np.hypot(*(b - a)) + .1, 2.6)]
        paint = shapely.union_all([k.buffer(.06, cap_style='flat') for k in strokes + [LineString([a, b])]])
        self.flat('M_Paint', paint.intersection(park).difference(roads), lambda q: level(q) + .012, lambda q: [q])

    def pitch(self, q):
        a, b, _, d = q['box']
        W, L = np.hypot(*(b - a)), np.hypot(*(d - a))
        u, v = (b - a) / W, (d - a) / L
        y = q['y'] + self.b.lift
        shape = Polygon(q['box'])
        self.flat('M_Pitch', shape, lambda p: np.full(len(p), y), lambda p: [
            np.c_[(p - a) @ u, (p - a) @ v], np.tile([W, L], (len(p), 1)), np.tile([KINDS[q['kind']], 0], (len(p), 1))])
        self.edge(shape, lambda p: np.full(len(p), y))
        at = lambda s, t: a + u * s + v * t
        if q['kind'] == 'soccer':
            for t, back in ((1.5, -1), (L - 1.5, 1)):
                for s in (W / 2 - 2.5, W / 2 + 2.5):
                    self.post(at(s, t), y, 2., .1, 'M_Paint')
                    self.post(at(s, t + back * 1.1), y, 1.9, .06, 'M_Steel')
                self.beam(at(W / 2 - 2.5, t), at(W / 2 + 2.5, t), y + 2., .1, 'M_Paint')
            for s, t in ((-1.2, 4), (-1.2, L - 4), (W + 1.2, 4), (W + 1.2, L - 4)):
                self.post(at(s, t), y - 1, 13., .24, 'M_Steel')
                self.beam(at(s, t) - v * .9, at(s, t) + v * .9, y + 12., .35, 'M_Steel')
            self.fence([at(-.7, L + .3), at(W + .7, L + .3)], y, 4.)
            self.fence([at(-.7, -.3), at(W + .7, -.3)], y, 4.)
            self.fence([at(-.7, -.3), at(-.7, L + .3)], y, 1.1)
            self.fence([at(W + .7, -.3), at(W + .7, L + .3)], y, 1.1)
        if q['kind'] == 'tennis':
            for i in (.25, .75):
                self.beam(at(W * i - 5.9, L / 2), at(W * i + 5.9, L / 2), y + .95, .05, 'M_Paint')
                for s in (-5.9, 5.9):
                    self.post(at(W * i + s, L / 2), y, 1.05, .08, 'M_Steel')
            corners = [at(.2, .2), at(W - .2, .2), at(W - .2, L - .2), at(.2, L - .2)]
            for i in range(4):
                self.fence([corners[i], corners[(i + 1) % 4]], y, 3.)

    def solid(self, corners, material):
        """A box from 8 corners: four at one end, then four at the other in the same order."""
        c = np.array(corners)
        centre = c.mean(0)
        for f in ((0, 1, 2, 3), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)):
            p = c[list(f)]
            n = np.cross(p[1] - p[0], p[3] - p[0])
            n = n / max(np.linalg.norm(n), 1e-9) * (1 if n @ (p.mean(0) - centre) > 0 else -1)
            self.b.emit('Place', material, p, np.tile(n, (4, 1)), [p[:, :2]], np.array([[0, 1, 2], [0, 2, 3]]))

    def post(self, at, y, height, size, material):
        h = size / 2
        ring = [(-h, -h), (h, -h), (h, h), (-h, h)]
        self.solid([[at[0] + x, k, at[1] + z] for k in (y, y + height) for x, z in ring], material)

    def beam(self, a, b, y, size, material):
        n = np.array([-(b - a)[1], (b - a)[0]]) / np.hypot(*(b - a)) * size / 2
        self.solid([[p[0] + n[0] * i, y + size / 2 * k, p[1] + n[1] * i] for p in (a, b)
                    for i, k in ((-1, -1), (1, -1), (1, 1), (-1, 1))], material)

    def fence(self, ends, y, height):
        a, b = ends
        n = max(1, int(round(np.hypot(*(b - a)) / 3)))
        for k in range(n + 1):
            self.post(a + (b - a) * k / n, y - .8, height + .8, .06, 'M_Steel')
        for level in np.arange(height, 0, -.5):
            self.beam(a, b, y + level, .03 if level < height else .05, 'M_Steel')
