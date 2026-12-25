"""A garment while it is modelled: a triangle mesh in which every point knows the skin it came from."""

import numpy as np

from body import GROUPS, unit, vertex_normals


def blend(*parts):
    """Weighted sum of anchors, the four strongest kept"""
    total = {}
    for anchor, share in parts:
        for vertex, weight in anchor.items():
            total[vertex] = total.get(vertex, 0) + weight * share
    best = sorted(total.items(), key=lambda item: -item[1])[:4]
    norm = sum(w for _, w in best) or 1
    return {v: w / norm for v, w in best}


class Cloth:
    def __init__(self, body, points, triangles, anchors):
        self.body = body
        self.points = np.array(points, float)
        self.triangles = np.array(triangles, int).reshape(-1, 3)
        self.anchors = list(anchors)

    @classmethod
    def skin(cls, body):
        cloth = cls(body, body.points.copy(), body.triangles.copy(), [{i: 1.0} for i in range(len(body.points))])
        return cloth

    def weight(self, *groups):
        """How much each point belongs to these body parts"""
        sums = sum(self.body.weight[g] for g in groups)
        return np.array([sum(sums[v] * w for v, w in a.items()) for a in self.anchors])

    def normals(self):
        return vertex_normals(self.points, self.triangles)

    def compact(self, keep):
        """Keeps these triangles and the points they use"""
        triangles = self.triangles[keep]
        used = np.unique(triangles)
        index = np.full(len(self.points), -1)
        index[used] = np.arange(len(used))
        self.points = self.points[used]
        self.anchors = [self.anchors[i] for i in used]
        self.triangles = index[triangles]

    def cut(self, value):
        """Removes what has value > 0, with a clean edge where it is 0"""
        value = np.array(value, float)
        points = self.points.copy()
        # points next to the cut are moved onto it, so that no slivers appear
        snapped = {}
        for t in self.triangles:
            for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
                if value[a] * value[b] < 0:
                    at = value[a] / (value[a] - value[b])
                    if at < 0.25:
                        snapped.setdefault(int(a), (b, at))
        for a, (b, at) in snapped.items():
            points[a] = self.points[a] + (self.points[b] - self.points[a]) * at
            self.anchors[a] = blend((self.anchors[a], 1 - at), (self.anchors[b], at))
            value[a] = 0
        new_points = list(points)
        edges = {}

        def crossing(a, b):
            key = (min(a, b), max(a, b))
            if key not in edges:
                at = value[a] / (value[a] - value[b])
                edges[key] = len(new_points)
                new_points.append(points[a] + (points[b] - points[a]) * at)
                self.anchors.append(blend((self.anchors[a], 1 - at), (self.anchors[b], at)))
            return edges[key]

        triangles = []
        for t in self.triangles:
            inside = [value[v] <= 0 for v in t]
            if all(inside):
                if any(value[v] < 0 for v in t):
                    triangles.append(tuple(t))
                continue
            if not any(value[v] < 0 for v in t):
                continue
            ring = []
            for k in range(3):
                a, b = int(t[k]), int(t[(k + 1) % 3])
                if value[a] <= 0:
                    ring.append(a)
                if value[a] * value[b] < 0:
                    ring.append(crossing(a, b))
            for k in range(1, len(ring) - 1):
                triangles.append((ring[0], ring[k], ring[k + 1]))
        self.points = np.array(new_points)
        self.triangles = np.array(triangles, int)
        self.compact(np.ones(len(self.triangles), bool))
        return self

    def components(self):
        parent = list(range(len(self.points)))

        def find(i):
            while parent[i] != i:
                parent[i] = parent[parent[i]]
                i = parent[i]
            return i

        for t in self.triangles:
            a = find(t[0])
            for v in t[1:]:
                parent[find(v)] = a
        return np.array([find(i) for i in range(len(self.points))])

    def largest(self, count=1):
        label = self.components()[self.triangles[:, 0]]
        values, sizes = np.unique(label, return_counts=True)
        self.compact(np.isin(label, values[np.argsort(-sizes)][:count]))
        return self

    def subdivide(self):
        points = list(self.points)
        edges = {}

        def middle(a, b):
            key = (min(a, b), max(a, b))
            if key not in edges:
                edges[key] = len(points)
                points.append((self.points[a] + self.points[b]) / 2)
                self.anchors.append(blend((self.anchors[a], 0.5), (self.anchors[b], 0.5)))
            return edges[key]

        triangles = []
        for a, b, c in self.triangles.tolist():
            ab, bc, ca = middle(a, b), middle(b, c), middle(c, a)
            triangles += [(a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca)]
        self.points = np.array(points)
        self.triangles = np.array(triangles)
        return self

    def edges(self):
        t = self.triangles
        e = np.sort(np.concatenate([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]]), axis=1)
        return np.unique(e, axis=0, return_counts=True)

    def loops(self):
        """Open borders as ordered rings of points, in the direction of their triangles"""
        directed = set()
        for a, b, c in self.triangles.tolist():
            directed |= {(a, b), (b, c), (c, a)}
        following = {}
        for a, b in directed:
            if (b, a) not in directed:
                following.setdefault(a, []).append(b)
        loops = []
        while following:
            start = next(iter(following))
            loop = [start]
            at = start
            while at in following:
                nxt = following[at].pop()
                if not following[at]:
                    del following[at]
                at = nxt
                if at == start:
                    break
                loop.append(at)
            if len(loop) > 5:
                loops.append(loop)
        return loops

    def border(self):
        out = np.zeros(len(self.points), bool)
        for loop in self.loops():
            out[loop] = True
        return out

    def smooth(self, iterations, strength=0.5, amount=None):
        """Evens the surface out; a border is only evened along itself, so that it keeps its line"""
        e, count = self.edges()
        border_edges = e[count == 1]
        border = np.zeros(len(self.points), bool)
        border[border_edges.ravel()] = True
        inner = e[~(border[e[:, 0]] & border[e[:, 1]]) | (count == 1)]
        a = np.concatenate([inner[:, 0], inner[:, 1]])
        b = np.concatenate([inner[:, 1], inner[:, 0]])
        take = ~border[a] | border[b]
        a, b = a[take], b[take]
        n = np.maximum(np.bincount(a, minlength=len(self.points)), 1)[:, None]
        has = np.bincount(a, minlength=len(self.points)) > 0
        factor = strength * (np.ones(len(self.points)) if amount is None else amount)
        for _ in range(iterations):
            mean = np.zeros_like(self.points)
            np.add.at(mean, a, self.points[b])
            move = mean / n - self.points
            self.points += move * (factor * has)[:, None]
        return self

    def outside(self, gap):
        """No point closer to the skin than gap (a number or one per point)"""
        height, outward = self.body.heights(self.points)
        self.points += outward * np.maximum(gap - height, 0)[:, None]
        return self

    def offset(self, ease, share=0.45):
        """Away from the skin by ease, but in armpits and between legs not further than half way to the skin opposite"""
        normals = self.normals()
        for _ in range(3):
            summed = normals.copy()
            e, _count = self.edges()
            np.add.at(summed, e[:, 0], normals[e[:, 1]])
            np.add.at(summed, e[:, 1], normals[e[:, 0]])
            normals = unit(summed)
        room = self.body.room(self.points, normals)
        amount = np.minimum(ease, np.maximum(room * share, 0.15))
        self.points += normals * amount[:, None]
        return self

    def settle(self, gap, iterations, strength=0.5, rounds=4):
        """Smooth like cloth that bridges hollows, while staying outside the skin"""
        for _ in range(rounds):
            self.smooth(iterations // rounds, strength)
            self.outside(gap)
        return self

    def push(self, distance):
        self.points += self.normals() * np.asarray(distance)[:, None]
        return self

    def merge(self, other):
        base = len(self.points)
        self.points = np.concatenate([self.points, other.points])
        self.triangles = np.concatenate([self.triangles, other.triangles + base])
        self.anchors += other.anchors
        return self

    def copy(self):
        return Cloth(self.body, self.points.copy(), self.triangles.copy(), [dict(a) for a in self.anchors])
