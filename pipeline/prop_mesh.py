"""Small modelling kit for roadside objects, on top of the glb writer.

Model space is glTF: x forward (towards the road), y up, z right. Metres.
"""
import numpy as np
from glb import Mesh

UP = np.array([0., 1, 0])


def unit(v):
    v = np.asarray(v, float)
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


class Model(Mesh):
    DIGITS, MIN_AREA = 5, 1e-10   # keep bolts and thin edges

    def add(self, material, pos, nor, uv, idx):
        super().add(material, pos, nor, [uv], idx)

    def add_to(self, target, matrix=np.eye(3), offset=(0, 0, 0)):
        """Add all parts to another model, turned by the matrix and then moved."""
        for material, p in self.parts.items():
            start = 0
            for pos, nor, uv, idx in zip(p['pos'], p['nor'], p['uv'], p['idx']):
                target.add(material, pos @ matrix.T + offset, nor @ matrix.T, uv[0], idx - start)
                start += len(pos)
        return target

    def triangles(self):
        return sum(len(i) for p in self.parts.values() for i in p['idx'])

    def faces(self, material, pos, nor, tris, inside):
        """Add triangles and turn each one so that it looks away from the point 'inside'."""
        pos, tris = np.asarray(pos, float), np.array(tris)
        a, b, c = pos[tris[:, 0]], pos[tris[:, 1]], pos[tris[:, 2]]
        wrong = (np.cross(b - a, c - a) * ((a + b + c) / 3 - inside)).sum(1) < 0
        tris[wrong] = tris[wrong][:, ::-1]
        uv = np.c_[pos[:, 0] + pos[:, 2], -pos[:, 1]]
        self.add(material, pos, nor, uv, tris)

    def block(self, material, corners, bevel=.008):
        """Bevelled six-sided solid. corners[i] has bits x=1, y=2, z=4. The chamfers shade as rounded edges."""
        c = np.asarray(corners, float)
        mid = c.mean(0)
        pos, nor, ids = [], [], {}
        for axis in range(3):
            for side in range(2):
                quad = [i for i in range(8) if (i >> axis) & 1 == side]
                q = c[quad]
                n = unit(np.cross(q[3] - q[0], q[2] - q[1]))
                if n @ (q.mean(0) - mid) < 0:
                    n = -n
                for i in quad:
                    p = c[i].copy()
                    for other in range(3):
                        if other != axis:
                            d = c[i ^ (1 << other)] - c[i]
                            p += unit(d) * min(bevel, np.linalg.norm(d) * .4)
                    ids[axis, i] = len(pos)
                    pos.append(p)
                    nor.append(n)
        tris = []

        def quad(a, b, c_, d):
            tris.extend([(a, b, c_), (a, c_, d)])
        for axis in range(3):
            u, v = [1 << o for o in range(3) if o != axis]
            for side in range(2):
                i = side << axis
                quad(ids[axis, i], ids[axis, i | u], ids[axis, i | u | v], ids[axis, i | v])
        for along in range(3):
            a, b = [o for o in range(3) if o != along]
            for s in range(2):
                for t in range(2):
                    i = (s << a) | (t << b)
                    j = i | (1 << along)
                    quad(ids[a, i], ids[a, j], ids[b, j], ids[b, i])
        tris.extend([(ids[0, i], ids[1, i], ids[2, i]) for i in range(8)])
        self.faces(material, pos, nor, tris, mid)

    def box(self, material, centre, size, bevel=.008, turn=0.):
        """Bevelled box, optionally turned around the up axis."""
        c, s = np.cos(turn), np.sin(turn)
        R = np.array([[c, 0, -s], [0, 1, 0], [s, 0, c]])
        corners = [np.array([(i & 1) - .5, (i >> 1 & 1) - .5, (i >> 2 & 1) - .5]) * size for i in range(8)]
        self.block(material, [R @ p + centre for p in corners], bevel)

    def tube(self, material, path, radius, sides=12, caps=True, phase=0.):
        """Round (or polygonal) tube along a path. radius is one value or one per point."""
        path = np.asarray(path, float)
        r = np.broadcast_to(radius, len(path))
        t = unit(np.gradient(path, axis=0))
        ref = np.array([1., 0, 0]) if abs(t[0][0]) < .9 else np.array([0., 0, 1])
        a = np.linspace(0, 2 * np.pi, sides + 1) + phase
        rings, normals = [], []
        for p, d, rad in zip(path, t, r):
            u = unit(ref - d * (ref @ d))
            ref = u
            v = np.cross(d, u)
            n = np.outer(np.cos(a), u) + np.outer(np.sin(a), v)
            rings.append(p + n * rad)
            normals.append(n)
        m = sides + 1
        for k in range(len(path) - 1):
            pos = np.r_[rings[k], rings[k + 1]]
            nor = np.r_[normals[k], normals[k + 1]]
            if sides <= 8:      # flat facets for polygonal shapes
                for j in range(sides):
                    q = [j, j + 1, m + j + 1, m + j]
                    n = unit(np.cross(pos[q[2]] - pos[q[0]], pos[q[3]] - pos[q[1]]))
                    if n @ (nor[j] + nor[j + 1]) < 0:
                        n = -n
                    self.faces(material, pos[q], [n] * 4, [(0, 1, 2), (0, 2, 3)], (path[k] + path[k + 1]) / 2)
            else:
                tris = [x for j in range(sides) for x in ((j, j + 1, m + j), (j + 1, m + j + 1, m + j))]
                self.faces(material, pos, nor, tris, (path[k] + path[k + 1]) / 2)
        if caps:
            for k, out in ((0, -t[0]), (len(path) - 1, t[-1])):
                pos = np.r_[rings[k][:sides], path[k:k + 1]]
                tris = [(j, (j + 1) % sides, sides) for j in range(sides)]
                self.faces(material, pos, [out] * len(pos), tris, path[k] - out)

    def lathe(self, material, profile, sides=20, at=(0, 0, 0)):
        """Turned part around the up axis: profile is a list of (radius, height)."""
        r, y = np.array(profile, float).T
        for i in range(len(r) - 1):
            path = np.array([[0, y[i], 0], [0, y[i + 1], 0]]) + at
            if abs(y[i + 1] - y[i]) < 1e-4:
                path[1, 1] += 1e-4
            self.tube(material, path, r[i:i + 2], sides, caps=i in (0, len(r) - 2))

    def sheet(self, material, profile, z0, z1, thick=.003, shift=None):
        """Folded steel sheet: a profile of (x, y) points extruded along z. The front looks to +x.

        shift(z) returns an (x, y) offset and lets the sheet bend along its length."""
        p = np.array(profile, float)
        t = unit(np.gradient(p, axis=0))
        n = np.c_[t[:, 1], -t[:, 0]]
        if n[:, 0].mean() < 0:
            n = -n
        steps = 2 if shift is None else 9
        zs = np.linspace(z0, z1, steps)
        off = [np.zeros(2) if shift is None else np.asarray(shift(z), float) for z in zs]
        front = np.array([np.c_[p + o, np.full(len(p), z)] for o, z in zip(off, zs)])
        back = front - np.r_['1', n, np.zeros((len(p), 1))] * thick
        normal = np.c_[n, np.zeros(len(p))]
        m = len(p)
        for surface, sign in ((front, 1), (back, -1)):
            for k in range(steps - 1):
                pos = np.r_[surface[k], surface[k + 1]]
                tris = np.array([x for j in range(m - 1) for x in ((j, j + 1, m + j), (j + 1, m + j + 1, m + j))])
                a, b, c = pos[tris[:, 0]], pos[tris[:, 1]], pos[tris[:, 2]]
                wrong = (np.cross(b - a, c - a) * (normal[tris[:, 0] % m] * sign)).sum(1) < 0
                tris[wrong] = tris[wrong][:, ::-1]
                self.add(material, pos, np.r_[normal, normal] * sign, pos[:, [2, 1]], tris)
        for edge in (0, m - 1):        # long edges
            for k in range(steps - 1):
                q = [front[k][edge], front[k + 1][edge], back[k + 1][edge], back[k][edge]]
                out = np.r_[p[edge] - p[edge - 1 if edge else 1], 0]
                self.faces(material, q, [unit(out)] * 4, [(0, 1, 2), (0, 2, 3)], np.mean(q, 0) - unit(out))
        for k, d in ((0, -1), (steps - 1, 1)):     # cut ends
            pos = np.r_[front[k], back[k]]
            tris = [x for j in range(m - 1) for x in ((j, j + 1, m + j), (j + 1, m + j + 1, m + j))]
            self.faces(material, pos, [[0, 0, d]] * len(pos), tris, pos.mean(0) - [0, 0, d * 9])

    def plate(self, face_material, back_material, outline, x, thick=.025, both=False):
        """Sign plate: a convex outline of (z, y) points, front at x looking to +x.

        The texture covers the bounding box of the outline and reads correctly from the front."""
        o = np.array(outline, float)
        lo, hi = o.min(0), o.max(0)
        mid = o.mean(0)
        n = len(o)
        fan = [(n, i, (i + 1) % n) for i in range(n)]

        def face(material, px, d):
            pts = np.r_[o, [mid]]
            pos = np.c_[np.full(n + 1, px), pts[:, 1], pts[:, 0]]
            u = (pts[:, 0] - lo[0]) / (hi[0] - lo[0])
            u = 1 - u if d > 0 else u      # seen from the front, z runs to the left
            v = (hi[1] - pts[:, 1]) / (hi[1] - lo[1])
            tris = np.array(fan)
            a, b, c = pos[tris[:, 0]], pos[tris[:, 1]], pos[tris[:, 2]]
            tris[np.cross(b - a, c - a)[:, 0] * d < 0] = tris[np.cross(b - a, c - a)[:, 0] * d < 0][:, ::-1]
            self.add(material, pos, [[d, 0, 0]] * len(pos), np.c_[u, v], tris)
        face(face_material, x, 1)
        face(face_material if both else back_material, x - thick, -1)
        centre = np.array([x - thick / 2, mid[1], mid[0]])
        for i in range(n):
            a, b = o[i], o[(i + 1) % n]
            q = np.array([[x, a[1], a[0]], [x, b[1], b[0]], [x - thick, b[1], b[0]], [x - thick, a[1], a[0]]])
            nor = unit(np.cross(q[1] - q[0], q[3] - q[0]))
            if nor @ (q.mean(0) - centre) < 0:
                nor = -nor
            self.faces(back_material, q, [nor] * 4, [(0, 1, 2), (0, 2, 3)], centre)


def rounded_rect(width, height, radius, centre=(0, 0), steps=5):
    """Outline as (z, y) points."""
    out = []
    for k, (sz, sy) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
        c = np.array([sz * (width / 2 - radius), sy * (height / 2 - radius)]) + centre
        for a in np.linspace(k * np.pi / 2, (k + 1) * np.pi / 2, steps):
            out.append(c + radius * np.array([np.cos(a), np.sin(a)]))
    return out


def circle(radius, centre=(0, 0), sides=40):
    a = np.linspace(0, 2 * np.pi, sides, endpoint=False)
    return np.c_[np.cos(a), np.sin(a)] * radius + centre
