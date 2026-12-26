"""Boots and trainers, built around the feet: an upper, a sole with a lip, collar, caps, laces."""

import bmesh
import bpy
import numpy as np
from mathutils import kdtree

from body import unit
from cloth import Cloth
from garments import Garment
from shape import Piece, bump, disc, noise, patch, step, surface_point, tree_of, tube


def remesh(parts, voxel):
    """One closed, even surface around several clouds of points, each taken as its convex hull"""
    mesh = bpy.data.meshes.new('hulls')
    build = bmesh.new()
    for cloud in parts:
        verts = [build.verts.new(p) for p in cloud]
        bmesh.ops.convex_hull(build, input=verts)
    bmesh.ops.recalc_face_normals(build, faces=build.faces)
    build.to_mesh(mesh)
    build.free()
    item = bpy.data.objects.new('hulls', mesh)
    bpy.context.collection.objects.link(item)
    modifier = item.modifiers.new('remesh', 'REMESH')
    modifier.mode = 'VOXEL'
    modifier.voxel_size = voxel
    done = item.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh()
    done.calc_loop_triangles()
    points = np.array([v.co for v in done.vertices])
    triangles = np.array([t.vertices for t in done.loop_triangles])
    bpy.data.objects.remove(item)
    return points, triangles


class Foot:
    def __init__(self, body, side):
        self.body = body
        self.side = side
        ankle = body.bone[f'foot_{side}']
        ball = body.bone[f'ball_{side}']
        ahead = np.array([ball[0] - ankle[0], ball[1] - ankle[1], 0.0])
        self.ahead = unit(ahead)
        self.across = np.array([self.ahead[1], -self.ahead[0], 0.0])
        self.ankle = ankle
        share = body.weight[f'foot_{side}'] + body.weight[f'leg_{side}']
        near = (share > 0.5) & (body.points[:, 2] < ankle[2] + 22)
        self.ids = np.where(near)[0]
        self.points = body.points[self.ids]
        self.t = (self.points - ankle) @ self.ahead
        self.s = (self.points - ankle) @ self.across
        low = self.points[:, 2] < 6
        self.heel, self.toe = self.t[low].min(), self.t[low].max()
        self.tree = kdtree.KDTree(len(self.ids))
        for i, p in enumerate(self.points):
            self.tree.insert(p, i)
        self.tree.balance()

    def at(self, t, s, z):
        return self.ankle * (1, 1, 0) + self.ahead * t + self.across * s + np.array([0, 0, z])

    def anchor(self, point):
        total = {}
        for _co, index, distance in self.tree.find_n(point, 4):
            total[int(self.ids[index])] = 1 / (distance + 0.3) ** 2
        norm = sum(total.values())
        return {v: w / norm for v, w in total.items()}

    def slice(self, chosen, ease, extra=None):
        """The points of a slice pushed outwards by ease, as a cloud for a hull"""
        points = self.points[chosen]
        centre = points.mean(0)
        out = []
        for d in ((1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1)):
            out.append(points + np.array(d) * ease)
        cloud = np.concatenate(out)
        if len(cloud) > 400:
            cloud = cloud[:: len(cloud) // 400]
        return cloud

    def radius(self, z):
        """Centre and size of the leg at this height"""
        near = self.points[np.abs(self.points[:, 2] - z) < 1.2]
        centre = (near.max(0) + near.min(0)) / 2
        return centre, np.linalg.norm(near[:, :2] - centre[:2], axis=1).max()


def upper(foot, spec, top):
    ease = spec.get('ease', 0.55)
    parts = []
    for t in np.arange(foot.heel, foot.toe - 1.0, 1.6):
        chosen = (np.abs(foot.t - t) < 1.6) & (foot.points[:, 2] < foot.ankle[2] + 1.5)
        if chosen.sum() > 4:
            parts.append(foot.slice(chosen, ease))
    # the toe box is rounder and higher than the toes themselves
    width = np.ptp(foot.s[(foot.t > foot.toe - 6) & (foot.points[:, 2] < 6)])
    centre = foot.s[(foot.t > foot.toe - 6) & (foot.points[:, 2] < 6)].mean()
    box = []
    narrow = spec.get('toe_wide', 1.0)
    for t, w, h in ((foot.toe - 6, 0.5, spec.get('toe_height', 4.6) + 0.8), (foot.toe - 2.5, 0.49, spec.get('toe_height', 4.6)),
                    (foot.toe + 0.2, 0.36, spec.get('toe_height', 4.6) - 1.0), (foot.toe + spec.get('beyond', 1.1), 0.2, 2.4)):
        for a in np.linspace(0, np.pi, 12):
            box.append(foot.at(t, centre - np.cos(a) * (width * w * narrow + ease), 0.2 + np.sin(a) ** 0.7 * h))
    chosen = (foot.t > foot.toe - 9) & (foot.points[:, 2] < 7)
    parts.append(np.concatenate([foot.slice(chosen, ease), np.array(box[:12])]))
    parts.append(np.array(box[:24]))
    parts.append(np.array(box[12:36]))
    parts.append(np.array(box[24:]))
    for z in np.arange(foot.ankle[2] - 3, top + 3, 2.0):
        chosen = np.abs(foot.points[:, 2] - z) < 1.6
        parts.append(foot.slice(chosen, ease + spec.get('shaft', 0.2)))
    points, triangles = remesh(parts, spec.get('voxel', 0.55))
    cloth = Cloth(foot.body, points, triangles, [{}] * len(points))
    cloth.smooth(30, 0.55)
    # smoothing draws the upper in until toes show: keep it off the skin
    cloth.outside(0.3)
    cloth.smooth(3, 0.3)
    cloth.outside(0.2)
    cloth.points[:, 2] = np.maximum(cloth.points[:, 2], 0.0)
    return cloth


def opening(foot, cloth, spec, top):
    """Height of the upper edge: a tongue in front, a tab behind, lower at the sides"""
    centre, _r = foot.radius(top)
    d = cloth.points - centre
    angle = np.arctan2(d @ foot.across, d @ foot.ahead)
    return top + spec.get('tongue', 1.2) * bump(angle, 0.5) + spec.get('tab', 0.8) * bump(np.abs(angle) - np.pi, 0.45)


def toe_spring(foot, spec, t):
    """
    How far the front of the sole bends up from the ground. Never as far as the sole is thick: the upper stays
    around the toes and would come out below.
    """
    return min(spec.get('spring', 1.3), spec.get('lift', 3.0) - 0.6) * step(foot.toe - 6, foot.toe + 2, t)


def sole(foot, spec, garment, cloth_above):
    lift = spec.get('lift', 3.0)
    lip = spec.get('lip', 0.5)
    # the sole follows the footprint of the upper
    d = cloth_above.points - foot.ankle * (1, 1, 0)
    low = cloth_above.points[:, 2] < 2.2
    ts, ss = (d @ foot.ahead)[low], (d @ foot.across)[low]
    stations = np.linspace(ts.min() - 0.1, ts.max() + 0.4, 34)
    edges = []
    for t in stations:
        near = np.abs(ts - np.clip(t, ts.min() + 0.5, ts.max() - 0.7)) < 0.9
        edges.append((ss[near].min(), ss[near].max()))
    edges = np.array(edges)
    for _ in range(3):
        edges[1:-1] = (edges[:-2] + 2 * edges[1:-1] + edges[2:]) / 4
    left, right = [], []
    for t, (a, b) in zip(stations, edges):
        # round at both ends
        end = max(min((t - stations[0]) / 2.6, (stations[-1] - t) / 3.4, 1), 0)
        round_ = max(np.sqrt(1 - (1 - end) ** 2), 0.3)
        middle = (a + b) / 2
        left.append((t, middle + (a - middle) * round_))
        right.append((t, middle + (b - middle) * round_))
    outline = np.array(left + right[::-1])
    for _ in range(2):
        outline = (np.roll(outline, 1, 0) + 2 * outline + np.roll(outline, -1, 0)) / 4
    n = len(outline)
    normals = []
    for i in range(n):
        d = outline[(i + 1) % n] - outline[i - 1]
        normals.append(unit(np.array([-d[1], d[0]])))
    normals = np.array(normals)
    inside = outline.mean(0)
    if np.dot(normals[0], outline[0] - inside) < 0:
        normals = -normals
    # from below: (outwards, height, bends up at the toe, material)
    profile = [(-0.9, -lift, 1), (lip - 0.25, -lift + 0.15, 1), (lip, -lift + 0.5, 1), (lip, -lift + lift * spec.get('band', 0.45), 1),
               (lip - 0.28, -lift + lift * spec.get('band', 0.45) + 0.12, 1), (lip + spec.get('flare', 0.0), -0.45, 1),
               (lip + 0.05, 0.45, 1), (lip - 0.15, 0.95, 0.9), (-0.55, 1.1, 0.9)]
    points, anchors, uvs, triangles = [], [], [], []
    length = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(outline, axis=0, append=outline[:1]), axis=1))])
    run = 0
    heights = []
    for k, (out, z, spring) in enumerate(profile):
        for i in range(n):
            t, s = outline[i] + normals[i] * out
            lug = 0.45 if k <= 2 and spec.get('lugs', False) and (length[i] % 2.6) < 0.9 and k > 0 else 0
            zz = z + toe_spring(foot, spec, t) * spring * (1 if k < 6 else 0.8) + lug
            # a heel of its own: the sole rises under the arch of the foot
            if k < 3:
                zz += spec.get('arch', 0.0) * step(foot.heel + 5.5, foot.heel + 6.5, t) * step(foot.toe - 8.5, foot.toe - 12.5, t)
            p = foot.at(t - normals[i][0] * lug * 0.6, s - normals[i][1] * lug * 0.6, zz)
            points.append(p)
            anchors.append(foot.anchor(p))
        if k:
            run += np.hypot(out - profile[k - 1][0], z - profile[k - 1][1])
        heights.append(run)
    for k in range(len(profile) - 1):
        for i in range(n):
            j = (i + 1) % n
            a, b, c, d = k * n + i, k * n + j, (k + 1) * n + j, (k + 1) * n + i
            u0, u1 = length[i], length[i + 1]
            v0, v1 = -heights[k], -heights[k + 1]
            triangles += [(a, b, c), (a, c, d)]
            uvs += [((u0, v0), (u1, v0), (u1, v1)), ((u0, v0), (u1, v1), (u0, v1))]
    # the tread: strips across from one side to the other
    for i in range(n // 2 - 1):
        a, b, c, d = i, i + 1, n - 2 - i, n - 1 - i
        for tri in ((a, b, c), (a, c, d)):
            triangles.append(tri)
            uvs.append(tuple((outline[v % n][1], outline[v % n][0]) for v in tri))
    cloth = Cloth(foot.body, points, np.array(triangles), anchors)
    # which way round the outline runs depends on the side of the foot
    mid = cloth.points.mean(0)
    p = cloth.points[cloth.triangles]
    out = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
    if (out * (p.mean(1) - mid)).sum() < 0:
        cloth.triangles = cloth.triangles[:, ::-1]
        uvs = [u[::-1] for u in uvs]
    name = f'sole_{foot.side}'
    garment.add(Piece(cloth, 'sole', np.array(uvs), np.array([name] * len(triangles), dtype=object)))


def unwrap_foot(foot, cloth):
    """Around the foot and along it: one flat panel per shoe, cut open under the sole"""
    p = cloth.points
    d = p - foot.ankle * (1, 1, 0)
    t, s = d @ foot.ahead, d @ foot.across
    angle = np.arctan2(s, p[:, 2] - 4.0)
    a = angle[cloth.triangles]
    middle = np.arctan2(np.sin(a).sum(1), np.cos(a).sum(1))
    a = middle[:, None] + np.angle(np.exp(1j * (a - middle[:, None])))
    uv = np.stack([a * 6.0, -(t + p[:, 2] * 0.8)[cloth.triangles]], 2)
    return Piece(cloth, 'main', uv, np.array([f'upper_{foot.side}'] * len(cloth.triangles), dtype=object))


def shoes(body, spec):
    g = Garment(body)
    g.lift = spec.get('lift', 3.0)
    for side in 'lr':
        foot = Foot(body, side)
        top = foot.ankle[2] + spec.get('top', 8)
        cloth = upper(foot, spec, top)
        cloth.cut(cloth.points[:, 2] - opening(foot, cloth, spec, top))
        cloth.largest()
        cloth.anchors = [foot.anchor(p) for p in cloth.points]
        main = unwrap_foot(foot, cloth)
        g.add(main, rim=1.4, thickness=0.35)

        def local(q):
            d = q - foot.ankle * (1, 1, 0)
            return d @ foot.ahead, d @ foot.across, q[:, 2]

        def add_patch(value, out, material, rim=0.0):
            part = patch(cloth, lambda q: value(*local(q)), out, material)
            if part is None:
                return None
            flat = unwrap_foot(foot, part.cloth)
            flat.material, flat.over = material, out
            flat.panel[:] = f'patch{len(g.pieces)}'
            return g.add(flat, rim, 0.15)

        # toe cap, heel counter and the strip the laces run through
        # the edge of the cap is one round bow over the toes
        middle = foot.s[foot.t > foot.toe - 5].mean()
        add_patch(lambda t, s, z: np.maximum(foot.toe - spec.get('cap', 4.5) - t + 0.11 * (s - middle) ** 2, z - 6.5), 0.14,
                  spec.get('cap_material', 'second'))
        add_patch(lambda t, s, z: np.maximum(t - (foot.heel + 5.5) + z * 0.25, z - spec.get('heel_height', 8.5)), 0.16, spec.get('cap_material', 'second'))
        lace_from, lace_to = foot.toe - spec.get('lace_end', 9.5), foot.ankle[0] * 0 + 3.0
        add_patch(lambda t, s, z: np.maximum.reduce([np.abs(s) - 3.6, 1.35 - np.abs(s), t - lace_from, -1.0 - t, 6.0 - z]), 0.22, 'second')
        if spec.get('side_panel', False):
            add_patch(lambda t, s, z: np.maximum.reduce([np.abs(z - 4.2 - 0.25 * (lace_from - t)) - 1.1, t - lace_from - 1, foot.heel + 4 - t,
                                                        2.5 - np.abs(s)]), 0.12, 'second')

        # eyelets and laces: find the surface from above and in front
        tree = tree_of(cloth)
        rows = []
        path = []
        for z in (None,):
            # along the instep: first flat forwards, then up the shaft
            line = [(t, None) for t in np.arange(lace_from - 0.8, 2.2, -spec.get('lace_step', 1.9))]
            line += [(None, z) for z in np.arange(10.5, top - 0.6, spec.get('lace_step', 1.9))]
        for t, z in line:
            row = []
            for s in (-2.1, 2.1):
                if z is None:
                    hit = surface_point(tree, foot.at(t, s, 45), (0, 0, -1))
                else:
                    hit = surface_point(tree, foot.at(40, s, z), -foot.ahead)
                # a ray that went in through the opening is no eyelet
                if hit and hit[0][2] > 5:
                    normal = hit[1] if hit[1] @ (hit[0] - foot.at(0, 0, 4)) > 0 else -hit[1]
                    row.append((hit[0] + normal * 0.34, normal))
            if len(row) == 2:
                rows.append(row)
        for i, row in enumerate(rows):
            for point, normal in row:
                g.add(disc(body, point - normal * 0.1, normal, 0.42, 0.22, foot.anchor(point), spec.get('eyelet', 'metal'),
                           f'eye{len(g.pieces)}', 8))
        for i in range(len(rows) - 1):
            for a, b in ((0, 1), (1, 0)):
                start, end = rows[i][a], rows[i + 1][b]
                middle = (start[0] + end[0]) / 2 + unit(start[1] + end[1]) * (0.55 if a == 0 else 0.3)
                points = [start[0] + start[1] * 0.12, middle, end[0] + end[1] * 0.12]
                curve = [points[0] * (1 - k) ** 2 + points[1] * 2 * k * (1 - k) * 1.0 + points[2] * k * k for k in np.linspace(0, 1, 7)]
                g.add(tube(body, curve, spec.get('lace', 0.24), [foot.anchor(p) for p in curve], 'lace', f'lace{len(g.pieces)}', 5,
                           [unit(start[1] + end[1])] * 7, 0.6))
        if rows:
            # the bow
            a, b = rows[-1][0], rows[-1][1]
            knot = (a[0] + b[0]) / 2 + unit(a[1] + b[1]) * 0.7
            for sign in (-1, 1):
                out = foot.across * sign
                loop = [knot, knot + out * 2.2 + foot.ahead * 0.8 + (0, 0, 0.6), knot + out * 3.0 + foot.ahead * 0.5 - (0, 0, 0.7),
                        knot + out * 1.6 + foot.ahead * 0.9 - (0, 0, 0.8), knot]
                tail = [knot, knot + out * 0.9 + foot.ahead * 1.2 - (0, 0, 0.4), knot + out * 1.7 + foot.ahead * 2.0 - (0, 0, 2.0)]
                for points, name in ((loop, 'bow'), (tail, 'tail')):
                    g.add(tube(body, points, spec.get('lace', 0.24), [foot.anchor(p) for p in points], 'lace', f'{name}{len(g.pieces)}', 6))

        # padded collar around the opening
        loops = cloth.loops()
        if loops:
            ring = max(loops, key=len)
            points = cloth.points[ring]
            for _ in range(3):
                points = (np.roll(points, 1, 0) + 2 * points + np.roll(points, -1, 0)) / 4
            if spec.get('padding', 0.45):
                middle = points.mean(0)
                inwards = unit((middle - points) * (1, 1, 0))
                points = (points + inwards * spec.get('padding', 0.45) * 0.55)[::2]
                g.add(tube(body, points, spec.get('padding', 0.45), [foot.anchor(p) for p in points],
                           spec.get('collar_material', 'second'), f'collar_{side}', 8, closed=True))
        sole(foot, spec, g, cloth)

    def folds(points, fine=True):
        # leather creases where the toes bend
        out = 0.05 * noise(points, 3, 21) + (0.02 * noise(points, 0.9, 22) if fine else 0)
        y = points[:, 1] - body.bone['ball_l'][1]
        out += 0.12 * bump(y - 0.5, 2.5) * step(2, 4, points[:, 2]) * np.sin(2 * np.pi * (y + 1.2 * noise(points, 2.5, 23)) / 1.5)
        return out * spec.get('creases', 1.0)

    def wear(points):
        low = 1 - step(0.5, 5, points[:, 2])
        toe = step(0, 6, points[:, 1] - body.bone['ball_l'][1])
        return np.clip((0.55 * low + 0.45 * toe + 0.2) * (0.5 + 0.9 * noise(points, 1.8, 24)), 0, 1)

    g.folds = folds
    g.wear = wear
    return g
