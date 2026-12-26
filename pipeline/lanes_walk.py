"""Ways for people on foot: pavements, verges, foot paths, steps and the places where they cross a road."""
import collections, math
import numpy as np
from scipy.spatial import cKDTree

PAVEMENT, VERGE, PATH, CROSSING, STEPS = 0, 1, 2, 3, 4
FOOT = {'footway', 'path', 'pedestrian', 'steps', 'track', 'cycleway'}


def arc(p):
    return np.r_[0, np.cumsum(np.hypot(*np.diff(p[:, :2], axis=0).T))]


def along(p, s, u):
    return np.column_stack([np.interp(u, s, p[:, k]) for k in range(p.shape[1])])


def meet(a, b, c, d):
    """Parameters on a-b and c-d where the two segments cross, or None."""
    r, q = b - a, d - c
    n = r[0] * q[1] - r[1] * q[0]
    if abs(n) < 1e-9:
        return None
    t = ((c[0] - a[0]) * q[1] - (c[1] - a[1]) * q[0]) / n
    u = ((c[0] - a[0]) * r[1] - (c[1] - a[1]) * r[0]) / n
    return (t, u) if -1e-6 <= t <= 1 + 1e-6 and -1e-6 <= u <= 1 + 1e-6 else None


class Strip:
    """One side of one road. It is cut where crossings and paths meet it."""

    def __init__(self, road, side, p, kind, width):
        self.road, self.side, self.p, self.kind, self.width = road, side, p, kind, width
        self.s = arc(p)
        self.cuts = {0.: None, float(self.s[-1]): None}     # length -> node

    def cut(self, u):
        u = float(np.clip(u, 0, self.s[-1]))
        near = min(self.cuts, key=lambda v: abs(v - u))
        if abs(near - u) > 2.5:
            self.cuts[u] = None
            return u
        return near


class WalkNet:
    def __init__(self, roads, nodes, places, cut, group, inside, lanes, osm, ground, style):
        self.nodes, self.edges, self.spots = [], [], []
        self.style, self.ground, self.lanes = style['walk'], ground, lanes
        self.roads = [r for r in roads if id(r) not in inside]
        self.strips = {}
        self.sample_roads(roads)
        requests = self.paths_over_roads(osm)
        for r in self.roads:
            self.sides(r, cut)
        for r, u, marked in requests:
            self.request(r, u, marked)
        paths = self.foot_paths(osm)
        for r in self.roads:
            self.crossings_along(r)
        self.finish_strips()
        self.corners(nodes, group, inside)
        self.finish_paths(paths)
        self.standing_places()

    def node(self, p):
        self.nodes.append(np.asarray(p, float))
        return len(self.nodes) - 1

    def edge(self, a, b, p, kind, width, roads=(), marked=False, town=False):
        p = np.asarray(p, float)
        length = float(arc(p)[-1])
        if a == b or length < .05:
            return
        self.edges.append(dict(a=a, b=b, p=p, kind=kind, width=width, roads=list(roads), marked=marked, town=town, length=length, cross=[]))

    # ---- beside the roads ----

    def sample_roads(self, roads):
        P, R, S = [], [], []
        for i, r in enumerate(roads):
            s = arc(r.p)
            u = np.linspace(0, s[-1], max(2, int(s[-1] / 2) + 1))
            P.append(np.c_[along(r.p, s, u), np.interp(u, s, r.w), np.interp(u, s, r.tunnel | r.bridge)])
            R.append(np.full(len(u), i))
            S.append(u)
        self.all_roads = roads
        self.rp, self.ri, self.rs = map(np.concatenate, (P, R, S))
        self.tree = cKDTree(self.rp[:, :2])

    def sides(self, r, cut):
        s = arc(r.p)
        urban, paved = r.urban.mean() > .4, r.pavement.max() > 0
        if r.cls < 2 or r.ring or r.cls <= 3 and not urban or r.tunnel.mean() > .5:
            return
        ends = [min(cut.get((id(r), e), 0) + (2.2 if (id(r), e) in cut else 0), s[-1] * .47) for e in (0, 1)]
        u = np.unique(np.r_[ends[0], s[(s > ends[0]) & (s < s[-1] - ends[1])], s[-1] - ends[1]])
        p = along(r.p, s, u)
        t = np.gradient(r.p[:, :2], axis=0)
        t = along(np.c_[t, np.zeros(len(t))], s, u)[:, :2]
        t /= np.maximum(np.hypot(*t.T), 1e-6)[:, None]
        w = np.interp(u, s, r.w) / 2
        pavement = float(r.pavement.max())
        off = w + (pavement / 2 if paved else self.style['verge'])
        for side in (-1, 1):
            q = p.copy()
            q[:, :2] += np.c_[-t[:, 1], t[:, 0]] * (off * side)[:, None]
            q[:, 2] += np.interp(u, s, r.tilt) * w * side
            if paved:
                q[:, 2] += .12
            # inside of a tight bend the offset line folds back: leave those points out
            keep = [0]
            for k in range(1, len(q)):
                if (q[k, :2] - q[keep[-1], :2]) @ t[k] > .3 or k == len(q) - 1:
                    keep.append(k)
            self.strips[id(r), side] = Strip(r, side, q[keep], PAVEMENT if paved else VERGE, pavement if paved else .8)
        r.first, r.crossings, r.town = ends[0], {}, urban

    def request(self, r, u, marked):
        """People cross road r at length u."""
        if (id(r), 1) not in self.strips:
            return
        total = self.strips[id(r), 1].s[-1]
        share = np.clip((u - r.first) / max(total, 1), 0, 1)
        near = min(r.crossings, key=lambda v: abs(v - share) * total, default=None)
        if near is not None and abs(near - share) * total < 12:
            r.crossings[near] |= marked
            return
        if min(share, 1 - share) * total > 8:
            r.crossings[share] = marked

    def crossings_along(self, r):
        if (id(r), 1) not in self.strips:
            return
        total = self.strips[id(r), 1].s[-1]
        every = self.style['crossingEvery'] if r.town else self.style['crossingEvery'] * 4
        have = sorted([0., *r.crossings, 1.])
        for a, b in zip(have[:-1], have[1:]):
            n = int((b - a) * total / every)
            for k in range(1, n + 1):
                r.crossings[a + (b - a) * k / (n + 1)] = bool(r.town and r.cls <= 5)
        for share, marked in r.crossings.items():
            ends = []
            for side in (-1, 1):
                strip = self.strips[id(r), side]
                ends.append((strip, strip.cut(share * strip.s[-1])))
            r.crossings[share] = (marked, ends)

    def finish_strips(self):
        for strip in self.strips.values():
            keys = sorted(strip.cuts)
            for u in keys:
                strip.cuts[u] = self.node(along(strip.p, strip.s, [u])[0])
            for a, b in zip(keys[:-1], keys[1:]):
                inner = strip.p[(strip.s > a + .05) & (strip.s < b - .05)]
                p = np.concatenate([along(strip.p, strip.s, [a]), inner, along(strip.p, strip.s, [b])])
                self.edge(strip.cuts[a], strip.cuts[b], slim(p, .06, .06, 15.), strip.kind, strip.width, town=strip.road.town)
        for r in self.roads:
            for marked, ends in getattr(r, 'crossings', {}).values():
                (s0, u0), (s1, u1) = ends
                a, b = s0.cuts[u0], s1.cuts[u1]
                self.edge(a, b, [self.nodes[a], self.nodes[b]], CROSSING, 2.5, [r], marked, r.town)

    def corners(self, nodes, group, inside):
        """Around every junction the pavements join, and people cross its arms."""
        by = collections.defaultdict(list)
        for n, ends in nodes.items():
            by[group[n]] += [(r, e) for r, e in ends if id(r) not in inside]
        for arms in by.values():
            found = []
            for r, e in arms:
                p = r.p if e == 0 else r.p[::-1]
                s = arc(p)
                d = along(p, s, [min(9., s[-1])])[0, :2] - p[0, :2]
                right = left = None
                if (id(r), 1) in self.strips:
                    a, b = self.strips[id(r), 1], self.strips[id(r), -1]
                    if e == 1:
                        a, b = b, a
                    end = lambda q: q.cuts[min(q.cuts) if e == 0 else max(q.cuts)]
                    right, left = end(a), end(b)
                    if len(arms) > 1:
                        self.edge(left, right, [self.nodes[left], self.nodes[right]], CROSSING, 2.5, [r],
                                  bool(r.town and r.cls <= 4), r.town)
                found.append((math.atan2(d[1], d[0]), r, right, left))
            found.sort(key=lambda v: v[0])
            n = len(found)
            for i in range(n):
                _, r, right, _ = found[i]
                if right is None:
                    continue
                over = []
                for k in range(1, n + 1):
                    _, o, _, left = found[(i + k) % n]
                    if left is not None:
                        break
                    over.append(o)
                else:
                    continue
                if any(o.cls < 2 for o in over) or len(over) > 1 or n == 1 and left == right:
                    continue
                a, b = self.nodes[right], self.nodes[left]
                if np.hypot(*(a - b)[:2]) > 45 or abs(a[2] - b[2]) > 4:
                    continue
                if n == 1:
                    kind, over = VERGE, []
                else:
                    kind = CROSSING if over else VERGE if r.pavement.max() == 0 else PAVEMENT
                self.edge(right, left, [a, b], kind, 1.3, over, False, r.town)

    # ---- mapped foot paths ----

    def usable(self, t):
        if t.get('highway') not in FOOT or t.get('foot') in ('no', 'private') or t.get('area') == 'yes':
            return False
        if t.get('access') in ('no', 'private') and t.get('foot') not in ('yes', 'designated', 'permissive'):
            return False
        return t.get('tunnel', 'no') == 'no' and t.get('footway') != 'sidewalk'

    def paths_over_roads(self, osm):
        """Where mapped paths cross a road."""
        out = []
        for p, t, _ in osm.ways:
            if not self.usable(t) or t.get('bridge', 'no') != 'no':
                continue
            marked = t.get('footway') == 'crossing' and t.get('crossing') != 'unmarked'
            for a, b in zip(p[:-1], p[1:]):
                length = np.hypot(*(b - a))
                n = max(1, int(length / 4))
                q = a + (b - a) * np.linspace(0, 1, n + 1)[:, None]
                d, j = self.tree.query(q, distance_upper_bound=5)
                for i in {self.ri[k] for k in j if k < len(self.ri)}:
                    r = self.all_roads[i]
                    near = [k for k in j if k < len(self.ri) and self.ri[k] == i]
                    if self.rp[near[0], 4] > .5:
                        continue
                    lo, hi = max(min(near) - 3, 0), min(max(near) + 3, len(self.ri) - 1)
                    for k in range(lo, hi):
                        if self.ri[k] != i or self.ri[k + 1] != i:
                            continue
                        if meet(a, b, self.rp[k, :2], self.rp[k + 1, :2]):
                            out.append((r, self.rs[k], marked))
                            break
        return out

    def foot_paths(self, osm):
        """Pieces of mapped paths outside the roads, with their ends tied to pavements."""
        uses = collections.Counter()
        ways = [w for w in osm.ways if self.usable(w[1]) and w[1].get('footway') != 'crossing' and len(w[0]) > 1]
        for _, _, ids in ways:
            uses.update(ids)
            uses.update([ids[0], ids[-1]])
        strips = list(self.strips.values())
        P, I, U = [], [], []
        for i, q in enumerate(strips):
            u = np.linspace(0, q.s[-1], max(2, int(q.s[-1] / 2) + 1))
            P.append(along(q.p, q.s, u)[:, :2])
            I.append(np.full(len(u), i))
            U.append(u)
        if not P:
            return []
        P, I, U = map(np.concatenate, (P, I, U))
        tree = cKDTree(P)
        out = []
        for p, t, ids in ways:
            a = 0
            for b in range(1, len(p)):
                if uses[ids[b]] < 2 and b < len(p) - 1:
                    continue
                part, keys = p[a:b + 1], (ids[a], ids[b])
                a = b
                s = arc(part)
                if s[-1] < 1:
                    continue
                q = np.c_[np.interp(np.linspace(0, s[-1], max(2, int(s[-1] / 1.5) + 1)), s, part[:, 0]),
                          np.interp(np.linspace(0, s[-1], max(2, int(s[-1] / 1.5) + 1)), s, part[:, 1])]
                ok = self.ground.inside(q, 5)
                d, j = self.tree.query(q)
                ok &= d > self.rp[j, 3] / 2 + (.9 if t['highway'] != 'track' else .5)
                edges = np.flatnonzero(np.diff(np.r_[False, ok, False].astype(int)))
                for u, v in edges.reshape(-1, 2):
                    piece = q[u:v]
                    if len(piece) < 2:
                        continue
                    ends = []
                    for k, at in ((0, piece[0]), (1, piece[-1])):
                        whole = u == 0 if k == 0 else v == len(q)
                        d1, j1 = tree.query(at)
                        if (not whole and d1 < self.style['snap']) or d1 < 3:
                            strip = strips[I[j1]]
                            ends.append(('strip', strip, strip.cut(U[j1])))
                        elif whole:
                            ends.append(('osm', keys[k]))
                        else:
                            ends.append(('free',))
                    width = {'track': 2.5, 'pedestrian': 4., 'steps': 1.5}.get(t['highway'], 1.4)
                    out.append((piece, ends, STEPS if t['highway'] == 'steps' else PATH, width))
        return out

    def finish_paths(self, paths):
        shared = {}
        for p, ends, kind, width in paths:
            z = self.ground(p)
            q = np.c_[p, z]
            ids = []
            for k, end in enumerate(ends):
                if end[0] == 'strip':
                    ids.append(end[1].cuts[end[2]])
                elif end[0] == 'osm':
                    if end[1] not in shared:
                        shared[end[1]] = self.node(q[-k])
                    ids.append(shared[end[1]])
                else:
                    ids.append(self.node(q[-k]))
            q = np.concatenate([[self.nodes[ids[0]]], q[1:-1], [self.nodes[ids[1]]]])
            self.edge(ids[0], ids[1], slim(q), kind, width, town=False)

    # ---- after the lanes have got their final points ----

    def place_crossings(self, paths):
        """Finds every lane that a way crosses. A pavement that has to cross a road becomes a crossing."""
        import shapely
        lanes = self.lanes + paths
        lines = [shapely.LineString(l.p[:, :2]) for l in lanes]
        tree = shapely.STRtree(lines)
        ways = [shapely.LineString(e['p'][:, :2]) for e in self.edges]
        for i, j in tree.query(ways, predicate='intersects').T:
            e, l = self.edges[i], lanes[j]
            for hit in shapely.get_parts(shapely.intersection(ways[i], lines[j])):
                if hit.is_empty:
                    continue
                q = shapely.Point(hit.coords[0])
                at, lane_at = float(ways[i].project(q)), float(lines[j].project(q))
                s, sl = arc(e['p']), arc(l.p)
                if abs(np.interp(at, s, e['p'][:, 2]) - np.interp(lane_at, sl, l.p[:, 2])) < 2.5:
                    e['cross'].append((l, lane_at, at))
        for e in self.edges:
            e['cross'].sort(key=lambda c: c[2])
            if e['cross']:
                e['kind'] = CROSSING

    def standing_places(self):
        """Places on pavements in towns where people stop: to talk, to look, to wait."""
        since = 0.
        for i, e in enumerate(self.edges):
            if e['kind'] != PAVEMENT or not e['town'] or e['length'] < 6:
                continue
            since += e['length']
            if since > self.style['standEvery']:
                since = 0
                self.spots.append((i, e['length'] / 2, 0))

    def report(self):
        km = collections.Counter()
        for e in self.edges:
            km[['pavement', 'verge', 'path', 'crossing', 'steps'][e['kind']]] += e['length'] / 1000
        parent = list(range(len(self.nodes)))

        def root(a):
            while parent[a] != a:
                parent[a] = parent[parent[a]]
                a = parent[a]
            return a
        for e in self.edges:
            parent[root(e['a'])] = root(e['b'])
        size = collections.Counter()
        for e in self.edges:
            size[root(e['a'])] += e['length'] / 1000
        print('walk km', {k: round(v, 1) for k, v in km.items()}, 'nodes', len(self.nodes), 'largest connected parts',
              [round(v, 1) for _, v in size.most_common(4)], 'standing places', len(self.spots),
              'crossings without a lane', sum(e['kind'] == CROSSING and not e['cross'] for e in self.edges))


def slim(p, side=.25, up=.3, longest=20.):
    keep, a = [0], 0
    while a < len(p) - 1:
        b = a + 1
        while b + 1 < len(p):
            d = p[b + 1] - p[a]
            length = max(np.hypot(*d[:2]), 1e-6)
            q = p[a + 1:b + 1] - p[a]
            u = (q[:, :2] @ d[:2]) / length ** 2
            if length > longest or np.abs(q[:, 0] * d[1] - q[:, 1] * d[0]).max() / length > side or np.abs(u * d[2] - q[:, 2]).max() > up:
                break
            b += 1
        keep.append(b)
        a = b
    return p[keep]
