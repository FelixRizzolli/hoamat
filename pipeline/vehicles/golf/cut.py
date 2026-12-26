"""Cuts outlines into a finished mesh: shut lines, pockets, window openings, painted stripes.

An outline is a scalar field over space (negative inside). Its contour lines are inserted as real edges, so
panel gaps follow any curve without disturbing the smooth surface around them.
"""
import math

import bmesh
import bpy
import numpy as np
from mathutils import Vector

EPS = 2e-5


def rounded(corners, steps=8):
    """Closed polyline from (u, v, radius) corners."""
    out, n = [], len(corners)
    for i, (u, v, r) in enumerate(corners):
        p = Vector((u, v))
        a = (Vector(corners[i - 1][:2]) - p).normalized()
        b = (Vector(corners[(i + 1) % n][:2]) - p).normalized()
        if r <= 0:
            out.append((u, v))
            continue
        half = a.angle(b) / 2
        reach = r / math.tan(half)
        centre = p + (a + b).normalized() * (r / math.sin(half))
        s, e = p + a * reach - centre, p + b * reach - centre
        turn = math.atan2(s.x * e.y - s.y * e.x, s.dot(e))
        a0 = math.atan2(s.y, s.x)
        for k in range(steps + 1):
            t = a0 + turn * k / steps
            out.append((centre.x + r * math.cos(t), centre.y + r * math.sin(t)))
    return out


def circle(u, v, r, steps=48):
    return [(u + r * math.cos(2 * math.pi * i / steps), v + r * math.sin(2 * math.pi * i / steps))
            for i in range(steps)]


def polygon_field(points, project):
    """Signed distance to a closed outline, measured in the projection."""
    a = np.array(points, float)
    b = np.roll(a, -1, axis=0)
    d = b - a
    len2 = np.maximum((d * d).sum(1), 1e-18)

    def field(co):
        q = project(co)
        best = np.full(len(q), 1e9)
        inside = np.zeros(len(q), bool)
        for i in range(len(a)):
            w = q - a[i]
            t = np.clip((w @ d[i]) / len2[i], 0, 1)
            e = w - t[:, None] * d[i]
            best = np.minimum(best, (e * e).sum(1))
            ya, yb = a[i, 1], b[i, 1]
            if ya != yb:
                cross = (ya > q[:, 1]) != (yb > q[:, 1])
                inside ^= cross & (q[:, 0] < d[i, 0] * (q[:, 1] - ya) / (yb - ya) + a[i, 0])
        return np.where(inside, -1, 1) * np.sqrt(best)
    return field


def side(co):
    return co[:, [0, 2]]


def front(co):
    return np.stack([np.abs(co[:, 1]), co[:, 2]], 1)


def front_full(co):
    return co[:, [1, 2]]


def top(co):
    return np.stack([co[:, 0], np.abs(co[:, 1])], 1)


def tilted(x0, z0, dx, dz):
    """(|y|, distance along a slope through x0, z0)."""
    def project(co):
        return np.stack([np.abs(co[:, 1]), dx * (co[:, 0] - x0) + dz * (co[:, 2] - z0)], 1)
    return project


class Shell:
    def __init__(self, obj):
        self.obj = obj
        self.mesh = obj.data
        self.bm = bmesh.new()
        self.bm.from_mesh(self.mesh)
        self.bm.normal_update()
        self.n0 = self.bm.verts.layers.float_vector.new('n0')
        self.hard = self.bm.faces.layers.int.new('hard')
        for v in self.bm.verts:
            v[self.n0] = v.normal
        self.slots = {m.name: i for i, m in enumerate(self.mesh.materials)}

    def slot(self, name):
        if name not in self.slots:
            self.mesh.materials.append(bpy.data.materials[name])
            self.slots[name] = len(self.mesh.materials) - 1
        return self.slots[name]

    def values(self, field, region, verts=None):
        verts = list(self.bm.verts) if verts is None else verts
        co = np.array([v.co[:] for v in verts], float).reshape(-1, 3)
        f = np.full(len(co), 1e6)
        mask = region(co)
        if mask.any():
            f[mask] = field(co[mask])
        return dict(zip(verts, f.tolist()))

    def refine(self, points, project, region, radius=0.03, size=0.009):
        """Subdivide the faces around the given outline points."""
        pts = np.array(points, float)

        def near(co):
            q = project(co)
            return np.sqrt(((q[:, None, :] - pts[None, :, :]) ** 2).sum(2)).min(1)
        for _ in range(4):
            faces = list(self.bm.faces)
            co = np.array([f.calc_center_median()[:] for f in faces], float)
            mask = region(co)
            d = np.full(len(co), 9.0)
            if mask.any():
                d[mask] = np.concatenate([near(c) for c in np.array_split(co[mask], 1 + mask.sum() // 4000)])
            edges = set()
            for f, dist in zip(faces, d):
                reach = max(e.calc_length() for e in f.edges)
                if dist < radius + reach * 0.5:
                    edges.update(e for e in f.edges if e.calc_length() > size)
            if not edges:
                break
            bmesh.ops.subdivide_edges(self.bm, edges=list(edges), cuts=1, use_grid_fill=True)

    def contour(self, field, region, level=0.0):
        """Insert the line field == level as edges."""
        vals = self.values(field, region)
        cross = []
        for e in self.bm.edges:
            a, b = vals[e.verts[0]], vals[e.verts[1]]
            if a > 1e5 or b > 1e5:
                continue
            a, b = a - level, b - level
            if abs(a) > EPS and abs(b) > EPS and (a < 0) != (b < 0):
                cross.append((e, a))
        if cross:
            p0 = np.array([e.verts[0].co[:] for e, _ in cross], float)
            p1 = np.array([e.verts[1].co[:] for e, _ in cross], float)
            sign = np.sign([a for _, a in cross])
            lo, hi = np.zeros(len(cross)), np.ones(len(cross))
            for _ in range(22):
                mid = (lo + hi) / 2
                f = field(p0 + (p1 - p0) * mid[:, None]) - level
                same = np.sign(f) == sign
                lo, hi = np.where(same, mid, lo), np.where(same, hi, mid)
        on = {v for v, f in vals.items() if abs(f - level) <= EPS}
        for (e, _), t in zip(cross, ((lo + hi) / 2).tolist() if cross else []):
            _, v = bmesh.utils.edge_split(e, e.verts[0], t)
            on.add(v)
        todo = {f for v in on for f in v.link_faces}
        while todo:
            f = todo.pop()
            vs = [v for v in f.verts if v in on]
            if len(vs) < 2:
                continue
            pairs = [(a, b) for i, a in enumerate(vs) for b in vs[i + 1:]
                     if not any(b in e.verts for e in a.link_edges if e in f.edges)]
            if not pairs:
                continue
            if len(pairs) > 1:
                mids = np.array([((a.co + b.co) / 2)[:] for a, b in pairs], float)
                err = np.abs(field(mids) - level)
                k = int(err.argmin())
                if err[k] > 0.004:
                    continue
            else:
                k = 0
            try:
                new, _ = bmesh.utils.face_split(f, *pairs[k])
            except ValueError:
                continue
            if new and len(vs) > 3:
                todo.update((f, new))

    def reset_normals(self, verts):
        self.bm.normal_update()
        for v in verts:
            v[self.n0] = v.normal

    def push(self, field, region, depth, levels=(), direction=None, reset=True):
        """Smooth displacement; depth(values, coords) in metres, positive inwards."""
        for level in levels:
            self.contour(field, region, level)
        vals = self.values(field, region)
        verts = [v for v, f in vals.items() if f < 1e5]
        co = np.array([v.co[:] for v in verts], float)
        amount = depth(np.array([vals[v] for v in verts]), co)
        moved = []
        for v, d in zip(verts, amount.tolist()):
            if abs(d) > 1e-7:
                v.co -= (Vector(direction) if direction else Vector(v[self.n0])) * d
                moved.append(v)
        if reset:
            self.reset_normals({w for v in moved for e in v.link_edges for w in e.verts})

    def groove(self, field, region, half=0.0024, depth=0.010, floor='Rubber', wall=None):
        """Shut line."""
        inner = half * 0.62
        for level in (-half, half, -inner, inner):
            self.contour(field, region, level)
        vals = self.values(field, region)
        for f in self.bm.faces:
            m = max(abs(vals[v]) for v in f.verts)
            if m <= half + 1e-4 and abs(field(np.array([f.calc_center_median()[:]]))[0]) > half * 1.5:
                continue    # spans a corner of the outline
            if m <= inner + 1e-4:
                f.material_index = self.slot(floor)
                f[self.hard] = 1
            elif m <= half + 1e-4:
                f[self.hard] = 1
                if wall:
                    f.material_index = self.slot(wall)
        for v, f in vals.items():
            if abs(f) <= inner + 1e-4:
                v.co -= Vector(v[self.n0]) * depth

    def pocket(self, field, region, depth, wall=0.002, floor=None, direction=None):
        """Recess with a floor that follows the surface."""
        self.contour(field, region, 0.0)
        self.contour(field, region, -wall)
        vals = self.values(field, region)
        for f in self.bm.faces:
            m = max(vals[v] for v in f.verts)
            if m <= -wall + 1e-4:
                if floor:
                    f.material_index = self.slot(floor)
            elif m <= 1e-4:
                f[self.hard] = 1
        for v, f in vals.items():
            if f <= -wall + 1e-4:
                v.co -= (Vector(direction) if direction else Vector(v[self.n0])) * depth

    def paint(self, field, region, name, only='Paint'):
        self.contour(field, region, 0.0)
        vals = self.values(field, region)
        for f in self.bm.faces:
            if f.material_index == self.slot(only) and not f[self.hard] and max(vals[v] for v in f.verts) <= 1e-4:
                f.material_index = self.slot(name)

    def inside(self, field, region):
        vals = self.values(field, region)
        return [f for f in self.bm.faces if max(vals[v] for v in f.verts) <= 1e-4]

    def opening(self, field, region, flange=0.016, material='Paint', drop=False):
        """Cut out the inside. Returns (panel mesh data, border loops with normals)."""
        self.contour(field, region, 0.0)
        faces = self.inside(field, region)
        inner = set(faces)
        rim = [e for f in faces for e in f.edges if any(g not in inner for g in e.link_faces)]
        loops = chain(rim, self.n0)
        verts = list({v for f in faces for v in f.verts})
        index = {v: i for i, v in enumerate(verts)}
        panel = ([v.co.copy() for v in verts], [Vector(v[self.n0]) for v in verts],
                 [[index[v] for v in f.verts] for f in faces])
        bmesh.ops.delete(self.bm, geom=faces, context='FACES')
        for loop in loops:      # run against the skin that stays, so that the walls continue its outer side
            e = self.bm.edges.get((loop[0][2], loop[1][2]))
            if e and e.link_loops and e.link_loops[0].vert == loop[0][2]:
                loop.reverse()
        if flange:
            slot = self.slot(material)
            for loop in loops:
                lower = [self.bm.verts.new(p - n * flange) for p, n, _ in loop]
                for v, (_, n, _) in zip(lower, loop):
                    v[self.n0] = n
                k = len(loop)
                for i in range(k):
                    j = (i + 1) % k
                    f = self.bm.faces.new((loop[i][2], loop[j][2], lower[j], lower[i]))
                    f[self.hard], f.material_index, f.smooth = 1, slot, True
        return panel, [[(p, n) for p, n, _ in loop] for loop in loops]

    def cut_below(self, field, region):
        """Remove what lies on the negative side."""
        self.contour(field, region, 0.0)
        bmesh.ops.delete(self.bm, geom=self.inside(field, region), context='FACES')
        loose = [v for v in self.bm.verts if not v.link_faces]
        bmesh.ops.delete(self.bm, geom=loose, context='VERTS')

    def finish(self, sharp=38):
        """Write back; untouched skin keeps the normals of the smooth surface."""
        bm = self.bm
        bmesh.ops.dissolve_degenerate(bm, dist=3e-5, edges=bm.edges)
        for f in bm.faces:
            f.smooth = True
        # Renderers that work with one normal per vertex need the skin parted from the walls of a cut.
        bm.normal_update()
        limit = math.radians(sharp)
        parted = [e for e in bm.edges if len(e.link_faces) == 2 and any(f[self.hard] for f in e.link_faces)
                  and (not all(f[self.hard] for f in e.link_faces) or e.calc_face_angle(0) > limit)]
        bmesh.ops.split_edges(bm, edges=parted)
        bm.verts.index_update()
        bm.faces.index_update()
        n0, hard = [], []
        bm.verts.index_update()
        bm.faces.index_update()
        for f in bm.faces:
            hard.append(f[self.hard])
        for v in bm.verts:
            n0.append(Vector(v[self.n0]).normalized())
        bm.to_mesh(self.mesh)
        bm.free()
        mesh = self.mesh
        mesh.set_sharp_from_angle(angle=math.radians(sharp))
        corner = [Vector(c.vector) for c in mesh.corner_normals]
        for p in mesh.polygons:
            if not hard[p.index]:
                for li in p.loop_indices:
                    corner[li] = n0[mesh.loops[li].vertex_index]
        mesh.normals_split_custom_set([c[:] for c in corner])
        for name in ('n0', 'hard'):
            if name in mesh.attributes:
                mesh.attributes.remove(mesh.attributes[name])


def chain(edges, layer):
    left, loops = set(edges), []
    while left:
        e = left.pop()
        start, cur = e.verts
        seq = [start, cur]
        while cur != start:
            nxt = next((g for g in cur.link_edges if g in left), None)
            if nxt is None:
                break
            left.remove(nxt)
            cur = nxt.other_vert(cur)
            seq.append(cur)
        if cur == start:
            seq.pop()
        loops.append([(v.co.copy(), Vector(v[layer]).normalized(), v) for v in seq])
    return loops


def panel_object(name, panel, material, inset=0.0):
    """A cut-out panel as its own object, with the smooth normals of the skin."""
    co, normals, faces = panel
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([tuple(p - n * inset) for p, n in zip(co, normals)], [], faces)
    mesh.shade_smooth()
    mesh.materials.append(material)
    mesh.normals_split_custom_set_from_vertices([n[:] for n in normals])
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    return obj
