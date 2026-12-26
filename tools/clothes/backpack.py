"""A canvas rucksack with a lid, a front pocket, side pockets, leather bottom and straps. One size for everybody."""

import numpy as np
from mathutils import Vector

from body import unit
from cloth import Cloth
from garments import Garment, near_anchor, resample
from shape import Piece, disc, noise, step, tube
from tracht import trunk_tree


def box(body, centre, size, material, name, anchor_of, taper=0.0, corner=0.45, soft=0.35, seed=80, columns=56, rows=36):
    """A rounded bag: width, depth and height in size; narrower at the top by taper. Returns a Piece"""
    wide, deep, high = size
    angle = np.linspace(-np.pi, np.pi, columns, endpoint=False)
    v = np.linspace(0, 1, rows)
    # rounded at the bottom and the top
    end = np.clip(np.minimum(v, 1 - v) / 0.14, 0, 1)
    shrink = 0.08 + 0.92 * np.sqrt(1 - (1 - end) ** 2)
    c, s = np.cos(angle), np.sin(angle)
    x = np.sign(s) * np.abs(s) ** corner
    y = np.sign(c) * np.abs(c) ** corner
    points = []
    for j in range(rows):
        narrow = 1 - taper * v[j] ** 2
        for i in range(columns):
            points.append(centre + (x[i] * wide / 2 * narrow * shrink[j], y[i] * deep / 2 * narrow * shrink[j], (v[j] - 0.5) * high))
    points = np.array(points)
    out = unit((points - centre) * (1 / wide, 1 / deep, 1 / high))
    points += (soft * (noise(points, 6, seed) + 0.4 * noise(points, 2.5, seed + 1)))[:, None] * out
    # middle points that close the bottom and the top
    bottom, top = len(points), len(points) + 1
    points = np.concatenate([points, [centre - (0, 0, high / 2), centre + (0, 0, high / 2)]])
    length = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(points[(rows // 2) * columns:(rows // 2 + 1) * columns], axis=0,
                                                                     append=points[(rows // 2) * columns][None]), axis=1))])
    triangles, uvs = [], []
    for j in range(rows - 1):
        for i in range(columns):
            k = (i + 1) % columns
            a, b, c_, d = j * columns + i, j * columns + k, (j + 1) * columns + k, (j + 1) * columns + i
            u0, u1, h0, h1 = length[i], length[i + 1], -v[j] * high, -v[j + 1] * high
            triangles += [(a, b, c_), (a, c_, d)]
            uvs += [((u0, h0), (u1, h0), (u1, h1)), ((u0, h0), (u1, h1), (u0, h1))]
    for i in range(columns):
        k = (i + 1) % columns
        for tri in ((bottom, k, i), (top, (rows - 1) * columns + i, (rows - 1) * columns + k)):
            triangles.append(tri)
            uvs.append(tuple((points[p][0], points[p][1] + (high + deep if tri[0] == top else -high - deep)) for p in tri))
    cloth = Cloth(body, points, triangles, [anchor_of(p) for p in points])
    triangles = cloth.points[cloth.triangles]
    normal = np.cross(triangles[:, 1] - triangles[:, 0], triangles[:, 2] - triangles[:, 0])
    if (normal * (triangles.mean(1) - centre)).sum() < 0:
        cloth.triangles = cloth.triangles[:, ::-1]
        uvs = [u[::-1] for u in uvs]
    return Piece(cloth, material, np.array(uvs), np.array([name] * len(cloth.triangles), dtype=object))


def backpack(body, spec):
    g = Garment(body)
    tree = trunk_tree(body)
    wide, deep, high = spec.get('size', [29.0, 13.0, 39.0])
    top = body.bone['neck_01'][2] - spec.get('below_neck', 9)

    def cast(origin, direction):
        hit = tree.ray_cast(Vector(origin), Vector(direction), 200)
        return np.array(hit[0]) if hit[0] is not None else None

    # the back of the bag lies against the furthest point of the back
    back = min(hit[1] for z in np.linspace(top - high * 0.8, top, 12) for x in (-9, -4, 4, 9)
               for hit in [cast((x, -100, z), (0, 1, 0))] if hit is not None)
    face = back - spec.get('room', 0.7)
    centre = np.array([0, face - deep / 2, top - high / 2])
    held = near_anchor(body, np.array([0, back, top - 10]))
    same = lambda p: held

    def add(piece_, rim=0.0, thickness=0.15):
        piece_.group = 0
        piece_.hold = lambda p: 0.02 + np.exp(-np.linalg.norm(p - (0, face, top - 8), axis=1) / 6)
        return g.add(piece_, rim, thickness)

    add(box(body, centre, (wide, deep, high), 'main', 'bag', same, taper=0.2))
    # leather bottom, a pocket in front, one at each side, and the lid that falls over the top
    add(box(body, centre - (0, 0, high / 2 - 4.5), (wide + 0.6, deep + 0.6, 9.0), 'second', 'bottom', same, corner=0.45, soft=0.2, seed=82))
    add(box(body, centre + (0, -deep / 2 - 1.2, -high * 0.17), (wide * 0.68, 4.6, high * 0.36), 'main', 'pocket', same, soft=0.3, seed=84))
    for side in (-1, 1):
        add(box(body, centre + (side * (wide / 2 - 0.2), 0, -high * 0.2), (4.6, deep * 0.66, high * 0.34), 'main', f'side{side}', same,
                soft=0.3, seed=86))
    lid = box(body, centre + (0, -0.7, high / 2 - 5.0), (wide * 0.83 + 0.8, deep * 0.86 + 1.4, 12.5), 'main', 'lid', same, taper=0.1,
              soft=0.35, seed=88)
    add(lid)
    front = centre[1] - (deep * 0.86 + 1.4) / 2 - 0.5 - 0.6
    for side in (-1, 1):
        x = side * wide * 0.21
        # a leather strap from the lid to the pocket, with its buckle
        path = [np.array([x, centre[1] - 2.0, top + 0.6]), np.array([x, front + 1.6, top - 0.8]), np.array([x, front + 0.2, top - 4]),
                np.array([x, front + 0.2, top - 10]), np.array([x, front + 0.6, top - 13.5])]
        path = resample(np.array(path), 20)
        add(band(body, path, 1.3, same, 'second', f'lidstrap{side}', (0, 1, 0), 0.18))
        at = np.array([x, front - 0.4, top - 11.0])
        frame = [at + (dx, 0, dz) for dx, dz in ((-1.7, -1.3), (1.7, -1.3), (1.7, 1.3), (-1.7, 1.3))]
        add(band(body, frame, 0.28, same, 'metal', f'buckle{side}', (0, 1, 0), 1.0, True))
    # the grip between the straps
    grip = [np.array([x, face - 3.0, top - 0.5 + 3.2 * (1 - (x / 4.5) ** 2)]) for x in np.linspace(-4.5, 4.5, 14)]
    add(band(body, grip, 0.7, same, 'second', 'grip', (0, 1, 0), 0.5))

    above = spec.get('above', 1.8)

    def lifted(points):
        """Over the skin, with room for a shirt and a light jacket"""
        points = resample(np.array(points), 60)
        for _ in range(4):
            height, outward = body.heights(points)
            points = points + outward * np.maximum(above - height, 0)[:, None]
            points[1:-1] = (points[:-2] + 2 * points[1:-1] + points[2:]) / 4
        return points

    shoulder = body.bone['upperarm_l']
    armpit = shoulder[2] - 10
    straps = {}
    for side in (-1, 1):
        x = side * abs(shoulder[0]) * 0.56
        over = []
        # up the back, over the shoulder, down the front
        start = np.array([x * 0.8, face + 0.2, top - 3])
        over.append(start)
        hit = cast((x, -100, top + 1), (0, 1, 0))
        if hit is not None:
            over.append(hit + (0, -above, 0))
        for y in (shoulder[1] - 4, shoulder[1] - 0.5, shoulder[1] + 3):
            hit = cast((x, y, 250), (0, 0, -1))
            if hit is not None:
                over.append(hit + (0, 0, above))
        for z in (shoulder[2] - 1, shoulder[2] - 7, armpit - 3, armpit - 9):
            hit = cast((x * 1.02, 100, z), (0, -1, 0))
            if hit is not None:
                over.append(hit + (0, above, 0))
        path = lifted(over)
        straps[side] = path
        anchors = [near_anchor(body, p) for p in path]
        g.add(tube(body, path, 2.2, anchors, 'main', f'strap{side}', 10, unit(body.heights(path)[1]), 0.24), 0.0, 0.2)
        # the thin end runs under the arm to the bottom of the bag
        z = armpit - 9
        under = [path[-1]]
        for angle, height in ((0.75, z - 2), (1.35, z - 5), (1.95, z - 8), (2.45, top - high + 9)):
            direction = np.array([side * np.sin(angle), np.cos(angle), 0])
            hit = cast(np.array([0, shoulder[1], height]) + direction * 80, -direction)
            if hit is not None:
                under.append(hit + direction * above)
        under.append(np.array([side * (wide / 2 - 3), face - 1.0, top - high + 6]))
        path = lifted(under)
        anchors = [near_anchor(body, p) for p in path]
        g.add(tube(body, path, 1.2, anchors, 'second', f'tail{side}', 8, unit(body.heights(path)[1]), 0.25), 0.0, 0.2)
    # the chest strap between the two, with a clip; it is tight and stays in front of a closed jacket
    z = armpit + 1
    ends = [straps[side][np.abs(straps[side][:, 2] - z) + 100 * (straps[side][:, 1] < shoulder[1]) == np.min(
        np.abs(straps[side][:, 2] - z) + 100 * (straps[side][:, 1] < shoulder[1]))][0] for side in (-1, 1)]
    across = [ends[0]]
    for share in np.linspace(0.15, 0.85, 7):
        p = ends[0] * (1 - share) + ends[1] * share
        hit = cast((p[0], 100, p[2]), (0, -1, 0))
        across.append(np.array([p[0], max(p[1], hit[1] + above + 1.1 * np.sin(np.pi * share)) if hit is not None else p[1], p[2]]))
    across.append(ends[1])
    across = resample(np.array(across), 30)
    g.add(tube(body, across, 0.7, [near_anchor(body, p) for p in across], 'second', 'sternum', 6, [(0, 1, 0)] * 30, 0.25))
    middle = across[15] + (0, 0.35, 0)
    g.add(disc(body, middle, np.array([0, 1.0, 0]), 1.0, 0.35, near_anchor(body, middle), 'metal', 'clip', 8))

    g.folds = lambda p, fine=True: 0.18 * noise(p, 5, 90) + (0.06 * noise(p, 1.6, 91) if fine else 0)
    g.wear = lambda p: np.clip(step(top - high + 10, top - high, p[:, 2]) * 0.8 + 0.15 + 0.5 * noise(p, 3, 92), 0, 1)
    return g


def band(body, path, radius, anchor_of, material, name, up, flat, closed=False):
    path = np.array(path)
    return tube(body, path, radius, [anchor_of(p) for p in path], material, name, 8, [up] * len(path), flat, closed)


KINDS = {'backpack': backpack}
