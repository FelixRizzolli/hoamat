"""Lanes, junction paths, foot paths, crossings and parking places for the traffic of one area.

    python pipeline/lanes.py [area] [--roads folder] [--picture file.png]

Run it after build_area.py. It reads build/<area>/roads.json, area.json and heightmap.png, and raw/osm_<area>.json
if that exists (speed limits, one-way streets, foot paths, car parks), and writes
game/Content/Hoamat/Traffic/<area>.lanes. The numbers are in traffic_style.json. Metres, x east, y up, z south;
the file holds x east, y south, z up, as Unreal does. lanes_file.py describes the file.
"""
import argparse, collections, json, math, os
import numpy as np
from PIL import Image
from scipy import ndimage as nd
from scipy.spatial import cKDTree

import lanes_file
from lanes_walk import WalkNet
from lanes_parking import parking_places

HERE = os.path.dirname(os.path.abspath(__file__))
CRS = '+proj=tmerc +lat_0=46.5 +lon_0=11.35 +k=1 +x_0=0 +y_0=0 +ellps=WGS84'
CLASSES = ['motorway', 'trunk', 'primary', 'secondary', 'tertiary', 'unclassified', 'residential', 'service']
OSM_CLASS = {**{c: i for i, c in enumerate(CLASSES)}, 'living_street': 6}
STRAIGHT, RIGHT, LEFT = 0, 1, 2
FREE, YIELD, STOP, EQUAL, SIGNAL = 0, 1, 2, 3, 4      # how an arm enters a junction


def arc(p):
    return np.r_[0, np.cumsum(np.hypot(*np.diff(p[:, :2], axis=0).T))]


def tangents(p):
    t = np.gradient(p[:, :2], axis=0) if len(p) > 2 else np.repeat((p[-1:, :2] - p[:1, :2]), len(p), 0)
    return t / np.maximum(np.hypot(*t.T), 1e-6)[:, None]


def at_length(p, s, u):
    return np.column_stack([np.interp(u, s, p[:, k]) for k in range(p.shape[1])])


def bend_radius(p, reach=3.):
    """Radius of the circle through each point and the points reach metres before and after it."""
    s = arc(p)
    reach = max(min(reach, s[-1] / 3), 1e-3)
    # near the ends there is no point so far away: the bend goes on as it is next to them
    at = np.clip(s, reach, s[-1] - reach)
    a, b, c = (at_length(p, s, at + d)[:, :2] for d in (-reach, 0, reach))
    ab, bc, ca = (np.hypot(*(u - v).T) for u, v in ((a, b), (b, c), (c, a)))
    area = np.abs((b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0]))
    return ab * bc * ca / np.maximum(2 * area, 1e-6)


def thin(p, extra, side=.04, up=.05, longest=12.):
    """Indices of the points that are needed to keep the line within the tolerances."""
    keep, a = [0], 0
    n = len(p)
    while a < n - 1:
        b = a + 1
        while b + 1 < n:
            c = b + 1
            d = p[c, :2] - p[a, :2]
            length = max(np.hypot(*d), 1e-6)
            q = p[a + 1:c]
            off = np.abs((q[:, 0] - p[a, 0]) * d[1] - (q[:, 1] - p[a, 1]) * d[0]) / length
            u = np.clip(((q[:, :2] - p[a, :2]) @ d) / length ** 2, 0, 1)
            if length > longest or off.max() > side or np.abs(p[a, 2] + u * (p[c, 2] - p[a, 2]) - q[:, 2]).max() > up \
                    or np.abs(extra[a + 1:c + 1] - extra[a]).max() > 0:
                break
            b = c
        keep.append(b)
        a = b
    return np.array(keep)


# ---- roads ------------------------------------------------------------------------------------------

class Road:
    """A piece of road between two nodes. p is x, y (south), z (up); the rest has one value per point."""

    def __init__(self, p, cls, oneway, width, limit, tunnel, bridge, urban, pavement, name, lanes, ring):
        n = len(p)
        self.p, self.cls, self.oneway, self.name, self.lanes, self.ring = p, cls, oneway, name, lanes, ring
        self.w = np.full(n, 1.) * width
        self.tilt = np.zeros(n)     # rise per metre to the right
        self.aside = np.zeros(n)    # the lane keeps so far right of the line, see part_halves
        self.limit = np.full(n, float(limit))
        self.tunnel, self.bridge = np.full(n, bool(tunnel)), np.full(n, bool(bridge))
        self.urban = np.full(n, bool(urban))
        self.pavement = np.full(n, float(pavement))
        self.node = [None, None]
        self.stops = []        # (end, kind) from the map

    ARRAYS = ('w', 'tilt', 'aside', 'limit', 'tunnel', 'bridge', 'urban', 'pavement')

    def turned(self):
        self.p = self.p[::-1]
        for k in self.ARRAYS:
            setattr(self, k, getattr(self, k)[::-1])
        self.tilt = -self.tilt
        self.node = self.node[::-1]
        self.stops = [(1 - e, k) for e, k in self.stops]
        return self

    def join(self, o):
        """Adds o, which starts where this one ends."""
        self.p = np.concatenate([self.p, o.p[1:]])
        for k in self.ARRAYS:
            setattr(self, k, np.concatenate([getattr(self, k), getattr(o, k)[1:]]))
        self.node[1] = o.node[1]
        self.stops += [(e, k) for e, k in o.stops if e == 1]
        self.lanes = max(self.lanes, o.lanes)
        self.cls = min(self.cls, o.cls)

    @property
    def length(self):
        return float(arc(self.p)[-1])


class Osm:
    """Tags of the mapped roads, found again by position."""

    def __init__(self, path):
        from pyproj import Transformer
        self.found = os.path.exists(path)
        self.elements = json.load(open(path, encoding='utf-8'))['elements'] if self.found else []
        to = Transformer.from_crs('EPSG:4326', CRS, always_xy=True)
        self.nodes, self.ways = [], []
        for e in self.elements:
            if e['type'] == 'node':
                x, y = to.transform(e['lon'], e['lat'])
                self.nodes.append((np.array([x, -y]), e['tags']))
            elif e['type'] == 'way' and 'geometry' in e:
                x, y = to.transform([g['lon'] for g in e['geometry']], [g['lat'] for g in e['geometry']])
                self.ways.append((np.c_[x, -np.array(y)], e.get('tags', {}), e['nodes']))
        P, T, W = [], [], []
        for i, (p, t, _) in enumerate(self.ways):
            if t.get('highway', '').removesuffix('_link') not in OSM_CLASS or len(p) < 2:
                continue
            s = np.r_[0, np.cumsum(np.hypot(*np.diff(p, axis=0).T))]
            u = np.arange(1., max(s[-1], 2), 3.)
            q = np.c_[np.interp(u, s, p[:, 0]), np.interp(u, s, p[:, 1])]
            k = np.clip(np.searchsorted(s, u) - 1, 0, len(p) - 2)
            d = np.diff(p, axis=0)[k]
            P.append(q)
            T.append(d / np.maximum(np.hypot(*d.T), 1e-6)[:, None])
            W.append(np.full(len(q), i))
        if P:
            self.p, self.t, self.w = map(np.concatenate, (P, T, W))
            self.tree = cKDTree(self.p)

    def tags(self, p, cls):
        """(tags, same direction as p) of the mapped road that p follows best, or None."""
        if not self.found:
            return None
        k = np.unique(np.linspace(0, len(p) - 1, 9).astype(int))
        t = tangents(p)[k]
        d, j = self.tree.query(p[k, :2], k=12, distance_upper_bound=14)
        votes, along = collections.Counter(), collections.Counter()
        for a in range(len(k)):
            for dist, i in zip(d[a], j[a]):
                if i == len(self.p):
                    break
                dot = float(self.t[i] @ t[a])
                if abs(dot) < .8:
                    continue
                w = int(self.w[i])
                own = OSM_CLASS[self.ways[w][1]['highway'].removesuffix('_link')]
                votes[w] += 1 / (1.5 + dist) * (1 if own == cls else .35)
                along[w] += np.sign(dot)
        if not votes:
            return None
        w = votes.most_common(1)[0][0]
        return self.ways[w][1], along[w] >= 0


def speed_limit(tags, cls, urban, style):
    text = str(tags.get('maxspeed', '')).split(';')[0]
    if text.isdigit():
        return float(text)
    if tags.get('highway') == 'living_street':
        return style['limits']['living_street']
    if tags.get('highway', '').endswith('_link'):
        return style['limits']['link']
    kind = CLASSES[cls]
    limit = style['limits'][kind]
    return min(limit, style['limits']['urban']) if urban and cls > 1 else limit


def read_roads(folder, osm, style):
    roads = []
    for r in json.load(open(folder + '/roads.json', encoding='utf-8')):
        if r['cls'] not in CLASSES or len(r['points']) < 2:
            continue
        p = np.array(r['points'], float)[:, [0, 2, 1]]
        keep = np.r_[True, np.hypot(*np.diff(p[:, :2], axis=0).T) > .02]
        # roads with a survey have a width and a cross slope at each point
        width = np.array(r['widths'], float)[keep] if 'widths' in r else np.full(keep.sum(), float(r['width']))
        tilt = np.array(r['tilt'], float)[keep] if 'tilt' in r else np.zeros(keep.sum())
        p = p[keep]
        if len(p) < 2:
            continue
        cls = CLASSES.index(r['cls'])
        found = osm.tags(p, cls)
        tags, same = found or ({}, True)
        ring = tags.get('junction') == 'roundabout'
        if 'oneway' in r:
            oneway = r['oneway']
        else:       # an older build: the direction comes from the map
            oneway = tags.get('oneway') in ('yes', '-1') or ring or r['cls'] == 'motorway'
            if oneway and same == (tags.get('oneway') == '-1'):
                p, width, tilt = p[::-1], width[::-1], -tilt[::-1]
        lanes = tags.get('lanes', '')
        lanes = int(lanes) if str(lanes).isdigit() else 0
        roads.append(Road(p, cls, oneway, width, speed_limit(tags, cls, r['urban'], style), r.get('tunnel', False),
                          r['bridge'], r['urban'], r['pavement'], r['name'], lanes, ring))
        roads[-1].tilt = tilt
    return roads


def find_nodes(roads):
    """Joins the ends that lie on each other. Returns node -> [(road, end)] and the places."""
    ends = np.array([r.p[-e] for r in roads for e in (0, 1)])
    parent = list(range(len(ends)))

    def root(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a
    for a, b in cKDTree(ends * [1, 1, .25]).query_pairs(.7):
        parent[root(a)] = root(b)
    nodes = collections.defaultdict(list)
    for i in range(len(ends)):
        nodes[root(i)].append((roads[i // 2], i % 2))
        roads[i // 2].node[i % 2] = root(i)
    return nodes, {n: ends[n] for n in nodes}


def join_roads(roads, nodes):
    """Pieces that only continue each other become one road."""
    gone = set()
    for n in list(nodes):
        ends = nodes[n]
        if len(ends) != 2 or ends[0][0] is ends[1][0]:
            continue
        (a, ea), (b, eb) = ends
        if a.oneway != b.oneway or (a.oneway and ea == eb) or a.ring != b.ring:
            continue
        if ea == 0:
            if eb == 1:
                a, b, ea, eb = b, a, eb, ea
            else:
                a.turned()
                nodes[a.node[0]] = [(r, 0 if r is a else e) for r, e in nodes[a.node[0]]]
                ea = 1
        if eb == 1:
            b.turned()
        end = b.node[1]
        a.join(b)
        nodes[end] = [(a, 1) if r is b else (r, e) for r, e in nodes[end]]
        del nodes[n]
        gone.add(id(b))
    return [r for r in roads if id(r) not in gone]


def soften(r, reach=15.):
    """Widths change gradually, as on the built road."""
    s = arc(r.p)
    if s[-1] > 4 and np.ptp(r.w) > 0:
        u = np.arange(0, s[-1] + 1, 1.)
        w = nd.uniform_filter1d(np.interp(u, s, r.w), int(reach), mode='nearest')
        r.w = np.minimum(np.interp(s, u, w), r.w + .5)


def part_halves(roads, apart=3.4):
    """The two halves of a divided road are often mapped closer together than two lorries need."""
    P, T, W = [], [], []
    for i, r in enumerate(roads):
        if r.oneway and r.cls < 5 and not r.ring:
            s = arc(r.p)
            u = np.arange(0, s[-1], 1.5)
            q = at_length(r.p, s, u)
            P.append(q)
            T.append(tangents(q) if len(q) > 1 else np.zeros((len(q), 2)))
            W.append(np.full(len(q), i))
    if not P:
        return
    P, T, W = map(np.concatenate, (P, T, W))
    tree = cKDTree(P * [1, 1, .5])
    count = 0
    for i in np.unique(W):
        own = np.flatnonzero(W == i)
        need = np.zeros(len(own))
        for k, a in enumerate(own):
            for b in tree.query_ball_point(P[a] * [1, 1, .5], apart):
                if W[b] != i and T[a] @ T[b] < -.9:
                    d = P[b] - P[a]
                    left = -(T[a][0] * d[1] - T[a][1] * d[0])      # y is south: right is positive
                    if abs(T[a] @ d[:2]) < 1.5 and left > .3:
                        need[k] = max(need[k], (apart - left) / 2)
        if need.max() < .1 or len(own) < 4:
            continue
        r = roads[i]
        count += 1
        need = nd.uniform_filter1d(nd.maximum_filter1d(need, 15, mode='nearest'), 13, mode='nearest')
        s = arc(r.p)
        u = np.arange(0, s[-1], 1.5)
        v = np.unique(np.r_[s, np.arange(3., s[-1] - 1, 3.)])
        near = np.clip(np.searchsorted(s, v), 0, len(s) - 1)
        r.p = at_length(r.p, s, v)
        for key in r.ARRAYS:
            a = getattr(r, key)
            setattr(r, key, np.interp(v, s, a) if key in ('w', 'tilt') else a[near])
        r.aside = np.interp(v, u, need)
    print('halves moved apart', count)


# ---- lanes ------------------------------------------------------------------------------------------

class Lane:
    def __init__(self, p, road, w, limit, flags):
        self.p, self.road, self.w, self.limit, self.flags = p, road, w, limit, flags
        self.next, self.opposite, self.left, self.right = [], None, None, None
        self.start, self.end = -1, -1           # junctions
        self.cls = road.cls if road else 0
        self.turn, self.conflicts, self.from_lane, self.arm = STRAIGHT, [], None, FREE
        self.exit = 0

    @property
    def length(self):
        return float(arc(self.p)[-1])


def outward(r, end, reach=9.):
    """Direction in which a road leaves its node."""
    p = r.p if end == 0 else r.p[::-1]
    s = arc(p)
    d = at_length(p, s, [min(reach, s[-1])])[0, :2] - p[0, :2]
    return d / max(np.hypot(*d), 1e-6)


def width_at(r, end):
    return float(r.w[0 if end == 0 else -1])


def trims(nodes, style):
    """How far every road ends before its junction: (id of road, end) -> metres."""
    out = {}
    beside = set()          # short roads that lie on top of another one over most of their length
    for ends in nodes.values():
        if len(ends) < 3:
            continue
        dirs = [outward(*e) for e in ends]
        for i, (r, e) in enumerate(ends):
            need = style['junction']['least']
            for j, (o, f) in enumerate(ends):
                if i == j:
                    continue
                cross, dot = abs(dirs[i][0] * dirs[j][1] - dirs[i][1] * dirs[j][0]), float(dirs[i] @ dirs[j])
                if dot < -.9:
                    continue
                sine = max(cross, .4)
                need = max(need, width_at(o, f) / 2 / sine + width_at(r, e) / 2 / sine * math.sqrt(max(0, 1 - sine * sine)) + .6)
            out[id(r), e] = min(need, style['junction']['most'])
        # roads that part at a small angle: up to where a car on one is clear of a car on the other
        for i, (r, e) in enumerate(ends):
            for j in range(i + 1, len(ends)):
                o, f = ends[j]
                if float(dirs[i] @ dirs[j]) < .5 or r is o:
                    continue
                need = parting(r, e, o, f, style['junction']['apart'])
                for q, g in ((r, e), (o, f)):
                    if not q.ring and min(need, style['junction']['longest']) > q.length * .45 and q.length < style['junction']['fuse']:
                        beside.add(id(q))
                    out[id(q), g] = max(out[id(q), g], min(need, style['junction']['longest'], q.length * .45))
    return out, beside


def parting(r, e, o, f, apart):
    """Metres from the node until the lanes of two roads are clear of each other."""
    a, b = (q.p if g == 0 else q.p[::-1] for q, g in ((r, e), (o, f)))
    sa, sb = arc(a), arc(b)
    u = np.arange(1, min(sa[-1], 80), 1.)
    pa, pb = at_length(a, sa, u)[:, :2], at_length(b, sb, np.arange(0, min(sb[-1], 90), 1.))[:, :2]
    d = cKDTree(pb).query(pa)[0]
    want = apart + sum(0 if q.oneway else width_at(q, g) / 4 for q, g in ((r, e), (o, f)))
    clear = np.flatnonzero(d > want)
    return float(u[clear[0]]) + 1 if len(clear) else 60.


def clusters(roads, nodes, cut, beside, style):
    """Nodes that are too close to each other for a car to stand between them become one junction,
    also those where a car between them would stand in the way of another road."""
    parent = {n: n for n in nodes}

    def root(a):
        while parent[a] != a:
            a = parent[a]
        return a
    inside = set()
    for r in roads:
        a, b = cut.get((id(r), 0)), cut.get((id(r), 1))
        if a is None or b is None:
            continue
        if r.ring:
            # a ring stays a ring: its pieces keep a third of their length
            for e in (0, 1):
                cut[id(r), e] = min(cut[id(r), e], r.length * .3)
        elif r.length < a + b + style['junction']['gap'] or id(r) in beside:
            inside.add(id(r))
            parent[root(r.node[0])] = root(r.node[1])
    return {n: root(n) for n in nodes}, inside


def make_lanes(roads, cut, inside, style):
    lanes = []
    for index, r in enumerate(roads):
        r.index = index
        r.out, r.into = {0: [], 1: []}, {0: [], 1: []}       # lanes that leave and reach each end
        if id(r) in inside:
            continue
        s = arc(r.p)
        a = min(cut.get((id(r), 0), 0), s[-1] * .45)
        b = min(cut.get((id(r), 1), 0), s[-1] * .45)
        u = np.unique(np.r_[a, s[(s > a + .05) & (s < s[-1] - b - .05)], s[-1] - b])
        p = at_length(r.p, s, u)
        t = at_length(np.c_[tangents(r.p), np.zeros(len(s))], s, u)[:, :2]
        t /= np.maximum(np.hypot(*t.T), 1e-6)[:, None]
        near = np.clip(np.searchsorted(s, u), 0, len(s) - 1)
        w, limit, tilt = np.interp(u, s, r.w), r.limit[near], np.interp(u, s, r.tilt)
        flags = r.tunnel[near] * 1 + r.bridge[near] * 2 + r.urban[near] * 4 + (r.pavement[near] > 0) * 8
        right = np.c_[-t[:, 1], t[:, 0]]
        if r.oneway:
            two = r.w.min() >= 7 and (r.cls == 0 or r.lanes >= 2)
            aside = np.interp(u, s, r.aside)
            shifts = [.25, -.25] if two else [0]            # the right hand lane first
            group = [Lane(shifted(p, right, w * k + aside, tilt), r, w, limit, flags) for k in shifts]
            for l in group:
                r.out[0].append(l)
                r.into[1].append(l)
            if two:
                group[0].left, group[1].right = group[1], group[0]
            lanes += group
            continue
        four = r.lanes >= 4 and r.w.min() >= 12
        sides = []
        for way in (1, -1):
            group = [Lane(shifted(p, right, w * k * way, tilt)[::way], r, w[::way], limit[::way], flags[::way])
                     for k in ([.375, .125] if four else [.25])]
            for l in group:
                r.out[0 if way > 0 else 1].append(l)
                r.into[1 if way > 0 else 0].append(l)
            if four:
                group[0].left, group[1].right = group[1], group[0]
            sides.append(group)
        for l, o in zip(*sides):
            l.opposite, o.opposite = o, l
        lanes += sides[0] + sides[1]
    return lanes


def shifted(p, right, by, tilt):
    """The line by metres further right, on a road surface that rises tilt per metre to the right"""
    return np.c_[p[:, :2] + right * np.asarray(by)[:, None], p[:, 2] + tilt * by]


def curve(a, b, middle):
    """A smooth path from the end of lane a to the start of lane b, by way of the points in middle."""
    pa, ta = a.p[-1], tangents(a.p)[-1]
    pb, tb = b.p[0], tangents(b.p)[0]
    if len(middle):
        q = np.concatenate([[pa], [np.r_[pa[:2] + ta * 1.5, pa[2]]], middle, [np.r_[pb[:2] - tb * 1.5, pb[2]]], [pb]])
        s = arc(q)
        keep = np.r_[True, np.diff(s) > .2]
        keep[-1] = True
        q = q[keep]
        s = arc(q)
        n = max(4, int(s[-1] / .8) + 1)
        q = at_length(q, s, np.linspace(0, s[-1], n))
        for _ in range(12):
            q[1:-1] = (q[:-2] + 2 * q[1:-1] + q[2:]) / 4
        return q
    d = np.hypot(*(pb - pa)[:2])
    turn = math.degrees(math.acos(np.clip(float(ta @ tb), -1, 1)))
    half = math.radians(max(turn, 1)) / 2
    h = d * min(4 / 3 * math.tan(half / 2) / (2 * math.sin(half)), .8)       # as close to a circle as it gets
    n = max(3, int(d * (1.2 if turn > 30 else .5)) + 2)
    u = np.linspace(0, 1, n)[:, None]
    q = (1 - u) ** 3 * pa[:2] + 3 * (1 - u) ** 2 * u * (pa[:2] + ta * h) + 3 * (1 - u) * u ** 2 * (pb[:2] - tb * h) + u ** 3 * pb[:2]
    return np.c_[q, pa[2] + (pb[2] - pa[2]) * u[:, 0]]


def turn_of(a, b):
    ta, tb = tangents(a.p)[-1], tangents(b.p)[0]
    angle = math.degrees(math.atan2(ta[0] * tb[1] - ta[1] * tb[0], ta @ tb))     # right is positive, y is south
    return angle, STRAIGHT if abs(angle) < 32 else RIGHT if angle > 0 else LEFT


class Junction:
    def __init__(self, at, arms):
        self.at, self.arms, self.kind = at, arms, FREE      # arms: (road, end)
        self.paths = []


def make_junctions(roads, nodes, places, group, inside, osm, style):
    """Junction paths from every lane that arrives to every lane that leaves, with their conflicts."""
    by = collections.defaultdict(list)
    for n in nodes:
        by[group[n]].append(n)
    signals = np.array([p for p, t in osm.nodes if t.get('highway') == 'traffic_signals'] or [[1e9, 1e9]])
    signals = cKDTree(signals)
    junctions, paths = [], []
    links = collections.defaultdict(list)
    for r in roads:
        if id(r) in inside:
            for e in (0, 1):
                if e == 0 or not r.oneway:
                    links[r.node[e]].append((r, e))
    for members in by.values():
        arms = [(r, e) for n in members for r, e in nodes[n] if id(r) not in inside]
        into = [(l, r, e) for r, e in arms for l in r.into[e]]
        out = [(l, r, e) for r, e in arms for l in r.out[e]]
        if not into or not out:
            continue
        j = Junction(np.mean([places[n] for n in members], axis=0), arms)
        real = len(arms) > 2 or len(members) > 1
        for l, r, e in into:
            ways = through(links, r.node[e]) if len(members) > 1 else {r.node[e]: []}
            for o, q, f in out:
                if q is r and e == f or q.node[f] not in ways:
                    continue
                angle, turn = turn_of(l, o)
                middle = ways[q.node[f]]
                if abs(angle) > style['junction']['sharpest'] and not middle:
                    continue
                # with two lanes, the right one turns right and the left one turns left
                if len(r.into[e]) > 1 and (turn == RIGHT and l.right or turn == LEFT and l.left):
                    continue
                if len(r.into[e]) > 1 and len(q.out[f]) > 1 and bool(l.right) != bool(o.right):
                    continue
                if len(r.into[e]) == 1 and len(q.out[f]) > 1 and (o.right if turn != LEFT else o.left):
                    continue
                c = Lane(curve(l, o, middle_points(middle)), r, np.r_[l.w[-1], o.w[0]], np.r_[l.limit[-1], o.limit[0]], np.r_[l.flags[-1], o.flags[0]])
                n = len(c.p)
                mix = np.linspace(0, 1, n)
                c.w = l.w[-1] * (1 - mix) + o.w[0] * mix
                c.limit = np.full(n, min(l.limit[-1], o.limit[0]))
                c.flags = np.full(n, int(l.flags[-1]) & int(o.flags[0]))
                c.turn, c.from_lane, c.angle, c.arm_key, c.out = turn, l, angle, (r.index, e), o
                c.arm_dir = -outward(r, e)
                c.next = [o]
                l.next.append(c)
                l.end = o.start = c.start = c.end = len(junctions)
                j.paths.append(c)
        if not j.paths:
            continue
        paths += j.paths
        if real:
            rank_arms(j, signals, style)
            conflicts(j, style)
        junctions.append(j)
    return junctions, paths


def through(links, start):
    """Nodes that can be reached inside a junction made of several, each with the road pieces on the way."""
    found, queue = {start: []}, [start]
    while queue:
        n = queue.pop(0)
        for r, e in links[n]:
            m = r.node[1 - e]
            if m not in found:
                found[m] = found[n] + [(r, e)]
                queue.append(m)
    return found


def middle_points(way):
    out = []
    for r, e in way:
        s = arc(r.p)
        p = at_length(r.p, s, np.linspace(0, s[-1], max(3, int(s[-1] / 2) + 1)))
        t = tangents(p)
        if e == 1:
            p, t = p[::-1], -t[::-1]
        by = 0 if r.oneway else float(r.w.mean()) / 4
        out.append(shifted(p, np.c_[-t[:, 1], t[:, 0]], np.full(len(p), by), 0))
    return np.concatenate(out) if out else np.zeros((0, 3))


def rank_arms(j, signals, style):
    """Who has to wait: as painted on the road by roadmesh.py, otherwise whoever comes from the right goes first."""
    arms = {(r.index, e): r for r, e in j.arms}
    kinds = {}
    best = min(r.cls for r in arms.values())
    if any(r.ring for r in arms.values()):
        kinds = {k: FREE if r.ring else YIELD for k, r in arms.items()}
        j.kind = YIELD
    elif len(arms) > 2 and signals.query(j.at[:2])[0] < style['junction']['signalReach'] and best <= 4:
        kinds = dict.fromkeys(arms, SIGNAL)
        j.kind = SIGNAL
    elif len(arms) <= 2:
        kinds = dict.fromkeys(arms, FREE)
    elif best <= 4:
        # the main road: the pair of best arms that runs straightest through
        top = [(k, outward(r, k[1])) for k, r in arms.items() if r.cls == best]
        pair = min(((a, b) for i, a in enumerate(top) for b in top[i + 1:]), key=lambda v: float(v[0][1] @ v[1][1]), default=None)
        main = {pair[0][0], pair[1][0]} if pair else {top[0][0]}
        for k, r in arms.items():
            kinds[k] = FREE if k in main else STOP if r.cls - best >= 3 else YIELD
        j.kind = YIELD
    else:
        kinds = dict.fromkeys(arms, EQUAL)
        j.kind = EQUAL
    for c in j.paths:
        c.arm = kinds[c.arm_key]


def yields(a, b):
    """1: a waits for b, 2: b waits for a, 0: whoever comes first."""
    order = {FREE: 0, SIGNAL: 0, EQUAL: 1, YIELD: 1, STOP: 2}
    if order[a.arm] != order[b.arm]:
        return 1 if order[a.arm] > order[b.arm] else 2
    facing = float(a.arm_dir @ b.arm_dir) < -.6
    if facing:
        if (a.turn == LEFT) != (b.turn == LEFT):
            return 1 if a.turn == LEFT else 2
        return 0
    # b comes from the right when it drives towards our left
    side = a.arm_dir[0] * b.arm_dir[1] - a.arm_dir[1] * b.arm_dir[0]
    if a.arm == SIGNAL:
        return 0
    return 1 if side < 0 else 2


def conflicts(j, style):
    reach = style['junction']['clearance']
    dense = []
    for c in j.paths:
        s = arc(c.p)
        u = np.linspace(0, s[-1], max(2, int(s[-1] / .5) + 1))
        dense.append((u, at_length(c.p, s, u)))
    for i, a in enumerate(j.paths):
        for k in range(i + 1, len(j.paths)):
            b = j.paths[k]
            if a.from_lane is b.from_lane:
                continue
            (ua, pa), (ub, pb) = dense[i], dense[k]
            d = np.hypot(*(pa[:, None, :2] - pb[None, :, :2]).transpose(2, 0, 1))
            near = (d < reach) & (np.abs(pa[:, None, 2] - pb[None, :, 2]) < 2.5)
            if not near.any():
                continue
            na, nb = np.flatnonzero(near.any(1)), np.flatnonzero(near.any(0))
            # two lanes of one road whose ways cross: whoever comes first
            y = 0 if a.arm_key == b.arm_key else yields(a, b)
            # side by side in the same direction all along: whoever is behind can simply follow
            ta, tb = tangents(pa), tangents(pb)
            closest = d.argmin(1)[na]
            follow = 4 if (ta[na] * tb[closest]).sum(1).min() > .8 else 0
            a.conflicts.append((b, ua[na[0]], ua[na[-1]], ub[nb[0]], ub[nb[-1]], y + follow))
            b.conflicts.append((a, ub[nb[0]], ub[nb[-1]], ua[na[0]], ua[na[-1]], {0: 0, 1: 2, 2: 1}[y] + follow))


def finish(lane, style, path=False):
    """Points with width, limit, speed in bends and the distance that is free for overtaking."""
    p, s = lane.p, arc(lane.p)
    radius = bend_radius(p, 2. if path else 3.) if len(p) > 2 else np.full(len(p), 1e4)
    radius = nd.minimum_filter1d(radius, 3)
    bend = np.clip(np.sqrt(style['bends']['sideways'] * radius), style['bends']['slowest'], 60)
    for k in range(len(p) - 2, -1, -1):         # brake in time
        bend[k] = min(bend[k], math.sqrt(bend[k + 1] ** 2 + 2 * style['bends']['braking'] * (s[k + 1] - s[k])))
    lane.bend = bend
    open_ = np.zeros(len(p))
    if not path and lane.road and lane.cls > 0:
        closed = (radius < style['overtaking']['radius']) | (lane.w < style['overtaking']['width']) | (lane.flags & 1 > 0)
        last = s[-1] - (style['overtaking']['beforeJunction'] if lane.end >= 0 else 0)
        for k in range(len(p) - 1, -1, -1):
            if closed[k]:
                last = s[k]
            open_[k] = max(0, last - s[k])
    lane.open = open_
    lane.radius = radius
    code = np.round(lane.limit) + lane.flags * 1000
    keep = thin(p, code)
    if len(p) > 4:      # bends need points close enough for wheels to follow
        keep = np.unique(np.r_[keep, np.flatnonzero((radius < 40) & (np.arange(len(p)) % 2 == 0))])
    for k in ('w', 'limit', 'flags', 'bend', 'open', 'radius'):
        setattr(lane, k, np.asarray(getattr(lane, k))[keep])
    lane.p = p[keep]


class Ground:
    def __init__(self, folder):
        a = self.a = json.load(open(folder + '/area.json'))
        Image.MAX_IMAGE_PIXELS = None
        self.h = (np.asarray(Image.open(folder + '/heightmap.png')).astype(float) - 32768) / 128 * a['zScale'] / 100 + a['zCentre']

    def inside(self, p, margin=20.):
        a = self.a
        x1, z1 = (v + c * a['quads'] * a['cell'] for v, c in zip((a['x0'], a['z0']), a['components']))
        return (p[:, 0] > a['x0'] + margin) & (p[:, 0] < x1 - margin) & (p[:, 1] > a['z0'] + margin) & (p[:, 1] < z1 - margin)

    def __call__(self, p):
        a = self.a
        return nd.map_coordinates(self.h, [(p[:, 1] - a['z0']) / a['cell'], (p[:, 0] - a['x0']) / a['cell']], order=1, mode='nearest')


def goals(roads, nodes, lanes, spots, style):
    """Where trips begin and end: the edges of the map, dead ends and car parks. (kind, lane, s, weight)"""
    out = []
    for l in lanes:
        if l.next or l.length < 5:
            continue
        cls = CLASSES[l.cls]
        edge = l.cls <= 5 and (l.cls <= 3 or l.length > 60)
        out.append((0 if l.cls <= 4 else 1, l, max(l.length - 3, 0), style['goals'].get(cls, 1.) if edge else .5))
    lots = collections.defaultdict(list)
    for q in spots:
        lots[q['lot']].append(q)
    for group in lots.values():
        out.append((2, group[0]['lane'], group[0]['s'], min(8., math.sqrt(len(group)))))
    return out


def build(folder, osm_path, out, style):
    osm = Osm(osm_path)
    ground = Ground(folder)
    roads = read_roads(folder, osm, style)
    nodes, places = find_nodes(roads)
    roads = join_roads(roads, nodes)
    for r in roads:
        soften(r)
    part_halves(roads)
    cut, beside = trims(nodes, style)
    group, inside = clusters(roads, nodes, cut, beside, style)
    lanes = make_lanes(roads, cut, inside, style)
    junctions, paths = make_junctions(roads, nodes, places, group, inside, osm, style)
    walk = WalkNet(roads, nodes, places, cut, group, inside, lanes, osm, ground, style)
    for l in lanes:
        finish(l, style)
    for l in paths:
        finish(l, style, True)
    walk.place_crossings(paths)
    spots = parking_places(lanes, osm, ground, style)
    targets = goals(roads, nodes, lanes, spots, style)
    numbers = lanes_file.write(out, lanes, paths, junctions, walk, spots, targets)
    km = collections.Counter()
    for l in lanes:
        km[CLASSES[l.cls]] += l.length / 1000
    print('lanes', len(lanes), 'junction paths', len(paths), 'junctions', collections.Counter(j.kind for j in junctions if len(j.arms) > 2),
          'conflicts', sum(len(c.conflicts) for c in paths))
    print('lane km', {k: round(v, 1) for k, v in km.items()})
    print('one-way roads', sum(r.oneway for r in roads), 'rings', sum(r.ring for r in roads), 'parking places', len(spots), 'goals', len(targets))
    walk.report()
    print(numbers, os.path.getsize(out), 'bytes')
    return lanes, paths, walk, spots, targets


def picture(path, lanes, paths, walk, spots, box=None):
    import matplotlib
    matplotlib.use('Agg')
    import matplotlib.pyplot as plt
    fig, ax = plt.subplots(figsize=(16, 16))
    for l in lanes:
        ax.plot(l.p[:, 0], l.p[:, 1], '-', c='k', lw=.7)
        k = len(l.p) // 2
        if len(l.p) > 1:
            d = l.p[k] - l.p[k - 1]
            ax.annotate('', l.p[k, :2], l.p[k, :2] - d[:2] / max(np.hypot(*d[:2]), .1), arrowprops=dict(arrowstyle='->', lw=.7), annotation_clip=True)
    for l in paths:
        ax.plot(l.p[:, 0], l.p[:, 1], '-', c={0: 'g', 1: 'orange', 2: 'r', 3: 'm', 4: 'c'}[l.arm], lw=.7)
    for e in walk.edges:
        ax.plot(e['p'][:, 0], e['p'][:, 1], c=['b', 'c', 'olive', 'red', 'brown'][e['kind']], lw=1)
    for q in spots:
        ax.plot(*q['at'][:2], 's', c='purple', ms=4)
        ax.plot(q['into'][:, 0], q['into'][:, 1], c='purple', lw=.4)
    if box:
        ax.set_xlim(box[0], box[1])
        ax.set_ylim(box[3], box[2])
    ax.set_aspect('equal')
    fig.savefig(path, dpi=80, bbox_inches='tight')


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('area', nargs='?', default='auer-montan')
    ap.add_argument('--roads', help='folder with roads.json, area.json and heightmap.png')
    ap.add_argument('--osm')
    ap.add_argument('--out')
    ap.add_argument('--picture')
    ap.add_argument('--box', type=float, nargs=4)
    a = ap.parse_args()
    target = a.out or f'{HERE}/../game/Content/Hoamat/Traffic/{a.area}.lanes'
    os.makedirs(os.path.dirname(os.path.abspath(target)), exist_ok=True)
    with open(HERE + '/traffic_style.json') as f:
        made = build(a.roads or f'{HERE}/../build/{a.area}', a.osm or f'{HERE}/../raw/osm_{a.area}.json', target, json.load(f))
    if a.picture:
        picture(a.picture, *made[:4], a.box)
