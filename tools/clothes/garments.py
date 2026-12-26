"""The garments, modelled on one body. Sizes are in cm; values a player or artist tunes are in clothes.json.

Each function returns a Garment. `lines` are seams drawn into its textures, `folds` and `wear` are functions
of places on it.
"""

import numpy as np
from mathutils import Vector

from body import unit
from cloth import Cloth
from shape import (Axis, Piece, bump, disc, distance_to, hang, hull_radius, noise, patch, piece, step, surface_point,
                   tree_of, tube, widen)


class Garment:
    def __init__(self, body):
        self.body = body
        self.pieces = []
        # (points on the surface, kind): kind 'seam', 'stitch', 'double'
        self.lines = []
        self.folds = lambda p, fine=True: np.zeros(len(p))
        self.wear = lambda p: np.zeros(len(p))
        self.lift = 0
        self.hat = None
        # loose cloth: share 0..1 per point of a smooth offset for the sliders instead of the skin's, its radius
        # in cm, and the garment below whose offsets it takes over
        self.loose = None
        self.sigma = 5.0
        self.calm_from = None

    def add(self, piece, rim=0.0, thickness=0.25):
        if piece is None:
            return None
        piece.rim = rim
        piece.thickness = thickness
        # hard things: pieces of one group keep their shape under the sliders, held where hold(points) is high
        piece.group = -1
        piece.hold = None
        self.pieces.append(piece)
        return piece


# ---------------------------------------------------------------- shared

def arm_values(cloth):
    """Which points belong to an arm, and how far down it they are from the shoulder"""
    s = np.zeros(len(cloth.points))
    share = np.zeros(len(cloth.points))
    for side in 'lr':
        w = cloth.weight(f'arm_{side}', f'hand_{side}')
        along = cloth.body.arm[side].coordinates(cloth.points)[0]
        mine = w > share
        s[mine], share[mine] = along[mine], w[mine]
    return share, s


def take(body, groups_out, threshold=0.6):
    """The skin without the parts that are certainly not covered, so that the cuts have less to do"""
    cloth = Cloth.skin(body)
    gone = sum(body.weight[g] for g in groups_out) > threshold
    cloth.compact(~gone[cloth.triangles].all(1))
    return cloth


def neck_cut(cloth, half_width, depth_front, depth_back, rise=0.0):
    """Value for cutting the opening for the neck: an oval around it, seen from above"""
    neck = cloth.body.bone['neck_01']
    p = cloth.points
    dy = p[:, 1] - (neck[1] + 0.6)
    depth = np.where(dy > 0, depth_front, depth_back)
    oval = np.sqrt((p[:, 0] / half_width) ** 2 + (dy / depth) ** 2)
    inside = (1 - oval) * min(half_width, depth_front)
    value = np.minimum(inside, p[:, 2] - (neck[2] - 9))
    # whatever stands higher than the collar goes anyway
    return np.maximum(value, p[:, 2] - (neck[2] + 3.5 + rise))


def line_on(cloth, points, front=True):
    """Points given as (x, z), laid onto the front or back of a garment"""
    tree = tree_of(cloth)
    out = []
    for (ax, az), (bx, bz) in zip(points, points[1:]):
        count = max(2, int(np.hypot(bx - ax, bz - az)))
        for t in np.linspace(0, 1, count):
            hit = surface_point(tree, (ax + (bx - ax) * t, 100 if front else -100, az + (bz - az) * t), (0, -1 if front else 1, 0))
            if hit:
                out.append(hit[0])
    return np.array(out)


def nearest_anchor(cloth, point):
    index = np.linalg.norm(cloth.points - point, axis=1).argmin()
    return cloth.anchors[index]


def near_anchor(body, point):
    """Tied to the one closest point of the skin"""
    return {int(np.linalg.norm(body.points - point, axis=1).argmin()): 1.0}


def button(garment, cloth, x, z, material, radius=0.85, front=True, height=0.35):
    hit = surface_point(tree_of(cloth), (x, 100 if front else -100, z), (0, -1 if front else 1, 0))
    if hit:
        point, normal = hit[0], hit[1]
        if normal[1] * (1 if front else -1) < 0:
            normal = -normal
        garment.add(disc(garment.body, point, normal, radius, height, nearest_anchor(cloth, point), material, f'button{len(garment.pieces)}'))


def polygon_sdf(x, y, corners):
    """Signed distance to a polygon, negative inside"""
    points = np.stack([x, y], 1)
    corners = np.array(corners, float)
    best = np.full(len(x), 1e9)
    inside = np.zeros(len(x), bool)
    for a, b in zip(corners, np.roll(corners, -1, 0)):
        edge = b - a
        rel = points - a
        t = np.clip(rel @ edge / (edge @ edge), 0, 1)
        best = np.minimum(best, np.linalg.norm(rel - t[:, None] * edge, axis=1))
        crosses = (a[1] > y) != (b[1] > y)
        at = a[0] + (y - a[1]) / (edge[1] if edge[1] else 1e-9) * edge[0]
        inside ^= crosses & (x < at)
    return np.where(inside, -best, best)


def shaped(cloth, folds, gap, share=0.8):
    """Pushes the large folds into the surface, not at its borders and never into the skin"""
    height, _out = cloth.body.heights(cloth.points)
    cloth.push(np.maximum(folds(cloth.points, False) * np.where(cloth.border(), 0, share), gap - 0.15 - height))
    cloth.smooth(2, 0.3)


def waist_of(body):
    """Height of the trouser waistband"""
    return body.bone['pelvis'][2] + (11 if body.height < 172 else 10)


def tucked(body, points, over=0.0):
    """Where the points of a shirt go when it is worn inside the trousers: flat below the band, bloused above"""
    waist = waist_of(body)
    share = sum(np.array(body.weight[g]) for g in ('arm_l', 'arm_r', 'hand_l', 'hand_r'))
    out = points.copy()
    over = np.broadcast_to(over, len(points))
    near = np.where(points[:, 2] < waist + 19)[0]
    height, outward = body.heights(points[near])
    for i, h, n in zip(near, height, outward):
        z = points[i, 2] - waist
        if z > 0 and share[body.triangles[body.tree.find_nearest(Vector(points[i]))[2]][0]] > 0.5:
            continue
        target = float(np.interp(z, [-6, -2.5, 0.5, 4, 8], [-0.9, 0.05, 0.45, 1.1, 1.5])) + over[i] * step(-6, -2, z)
        amount = max(h - target, 0) * float(step(19, 8, z))
        out[i] = points[i] - n * amount
    return out


# ---------------------------------------------------------------- trousers

def fit(cloth, share, gap):
    """Draws cloth back onto the skin where it has to hold, like a waistband; share is 0..1 per point"""
    tree = cloth.body.tree
    for i in np.where(share > 0)[0]:
        near, normal, _triangle, _distance = tree.find_nearest(Vector(cloth.points[i]))
        near, normal = np.array(near), np.array(normal)
        away = cloth.points[i] - near
        distance = np.linalg.norm(away)
        if away @ normal > 0:
            wanted = near + away / max(distance, 1e-6) * min(distance, gap)
        else:
            wanted = near + normal * gap
        cloth.points[i] += (wanted - cloth.points[i]) * share[i]


def trousers(body, spec):
    """Jeans, chinos, shorts: two legs and a seat, with waistband and pockets"""
    g = Garment(body)
    pelvis = body.bone['pelvis'][2]
    knee = body.bone['calf_l'][2]
    ankle = body.bone['foot_l'][2]
    crotch = pelvis - 9
    waist = pelvis + spec.get('rise', 10)
    short = spec.get('short', False)
    hem = knee + spec.get('hem', 6) if short else ankle + spec.get('hem', -3)
    centre_y = body.bone['pelvis'][1]
    gap = spec.get('gap', 0.45)

    cloth = take(body, ['arm_l', 'arm_r', 'hand_l', 'hand_r', 'head', 'foot_l', 'foot_r'], 0.5)
    p = cloth.points
    dip = 1.3 * np.cos(np.arctan2(p[:, 0], p[:, 1] - centre_y))
    cloth.cut(p[:, 2] - (waist - dip))
    p = cloth.points
    tilt = 0 if short else spec.get('tilt', 2.2) * np.cos(np.arctan2(np.abs(p[:, 0]) - body.bone['foot_l'][0], p[:, 1] - body.bone['foot_l'][1]))
    cloth.cut(hem + tilt - p[:, 2])
    cloth.largest()

    p = cloth.points
    ease = np.interp(p[:, 2], [hem, knee, crotch, waist - 8, waist], [1.0, 0.9, spec.get('thigh', 0.6), 0.6, 0.35])
    cloth.offset(ease)
    hips = cloth.points[:, 2] > crotch - 1
    hull_radius(cloth, (0, centre_y), hips, 2.0, 0.9)
    for side in 'lr':
        group = f'leg_{side}'
        mine = (cloth.points[:, 0] > 0) == (body.bone[f'thigh_{side}'][0] > 0)
        below = mine & (cloth.points[:, 2] < crotch - 2)
        axis = Axis(body, group, ankle - 2, crotch - 4)
        knee_radius = axis.radius(body, group, knee) + spec.get('knee', 1.1)
        opening = max(axis.radius(body, group, ankle + 4) + spec.get('opening', 4.2), knee_radius * spec.get('taper', 0.93))
        if short:
            widen(cloth, axis, below, [hem, crotch - 2], [axis.radius(body, group, hem) + 2.2, 0], 0.8)
        else:
            upper = axis.radius(body, group, knee + 18) + 0.8
            widen(cloth, axis, below, [hem, knee - 14, knee, knee + 18], [opening, opening * 0.99, knee_radius, upper])
    cloth.settle(gap, 24, 0.5)
    # cloth is stretched flat over the front, whatever is under it is not drawn anyway
    p = cloth.points
    front = bump(np.abs(p[:, 0]), 6) * bump(p[:, 2] - crotch - 3, 7) * step(2, 6, p[:, 1] - centre_y)
    cloth.smooth(60, 0.6, front)

    def folds(points, fine=True):
        x, y, z = points[:, 0], points[:, 1], points[:, 2]
        front = step(-1, 4, y - centre_y)
        shift = noise(points, 7, 3)
        out = 0.2 * noise(points, 6, 1) + (0.07 * noise(points, 2.2, 2) if fine else 0)
        around = np.arctan2(y - body.bone['foot_l'][1], np.abs(x) - body.bone['foot_l'][0])
        if not short:
            # the leg is longer than needed and stacks above the shoe
            stack = step(hem + 18, hem + 7, z) * step(hem + 0.5, hem + 3, z)
            out += spec.get('stack', 0.7) * stack * (0.6 + 0.6 * noise(points, 5, 4)) * np.sin(2 * np.pi * (z + 1.6 * np.sin(around + 0.7) + 2.0 * shift) / 4.6)
            # creases in the hollow of the knee
            behind = 1 - step(-4, 0, y - body.bone['calf_l'][1])
            out += 0.32 * behind * bump(z - knee - 1, 7) * np.sin(2 * np.pi * (z + 1.5 * shift) / 4.6)
            out += 0.2 * front * bump(z - knee - 5, 8) * np.sin(2 * np.pi * (z + 0.4 * np.abs(x) + 2 * shift) / 5.5)
        # whiskers from the crotch towards the hips
        spread = bump(np.abs(x) - 7, 5) * bump(z - crotch - 4, 6)
        out += 0.28 * front * spread * np.sin(2 * np.pi * (z - 0.55 * np.abs(x) + 1.2 * shift) / 3.2)
        # under the seat
        out += 0.3 * (1 - front) * bump(z - crotch + 4, 5) * np.sin(2 * np.pi * (z + 0.35 * np.abs(x) + 1.5 * shift) / 3.6)
        return out * spec.get('creases', 1.0)

    g.folds = folds
    shaped(cloth, folds, gap)
    # the inner side of the knee is a clean line against the other leg
    inner = step(-2, 3, abs(body.bone['calf_l'][0]) - np.abs(cloth.points[:, 0]))
    cloth.smooth(20, 0.55, inner * bump(cloth.points[:, 2] - knee, 16))
    cloth.outside(gap)
    fit(cloth, step(waist - 8, waist - 2.5, cloth.points[:, 2]), spec.get('waist_gap', 0.25))
    g.add(piece(cloth, 'main', 'trousers'), rim=1.6, thickness=0.3)

    def line(points, kind, front=True, on=None):
        g.lines.append((line_on(on or cloth, points, front), kind))

    band_width = spec.get('band', 4)
    band = patch(cloth, lambda q: (waist - band_width - 1.3 * np.cos(np.arctan2(q[:, 0], q[:, 1] - centre_y))) - q[:, 2],
                 0.22, 'main', 'band', 'waistband')
    g.add(band, rim=1.0, thickness=0.3)
    button(g, band.cloth, 0.0, waist - 1.3 - band_width / 2, spec.get('button', 'metal'), 0.85)
    # belt loops
    band_tree = tree_of(band.cloth)
    for angle in (-2.75, -1.55, -0.62, 0.62, 1.55, 2.75):
        path, ups, anchors = [], [], []
        top = waist - 1.3 * np.cos(angle)
        for z in np.linspace(top - band_width - 0.5, top + 0.2, 6):
            direction = np.array([np.sin(angle), np.cos(angle), 0])
            start = np.array([0, centre_y, min(z, top - 0.3)]) + direction * 60
            hit = surface_point(band_tree, start, -direction)
            if hit:
                path.append(np.array([hit[0][0], hit[0][1], z]) + direction * 0.28)
                ups.append(direction)
                anchors.append(nearest_anchor(cloth, hit[0]))
        if len(path) > 2:
            g.add(tube(body, path, 0.55, anchors, 'main', f'loop{len(g.pieces)}', 8, ups, 0.35))

    if spec.get('flap'):
        # the front flap with its two buttons, held by plain stitched seams
        outline = [(-8.5, waist - 4), (8.5, waist - 4), (7.5, waist - 17), (-7.5, waist - 17)]
        flap = patch(cloth, lambda q: np.maximum(polygon_sdf(q[:, 0], q[:, 2], outline), centre_y - q[:, 1]), 0.45, 'main',
                     'trousers', 'flap')
        g.add(flap, rim=0.6, thickness=0.25)
        for side in (-1, 1):
            button(g, flap.cloth, side * 7.0, waist - 5.6, 'button', 1.0)
        line([(-7, waist - 7), (-6.3, waist - 15.5), (6.3, waist - 15.5), (7, waist - 7)], 'double', True, flap.cloth)

    # back pockets
    top = waist - spec.get('pocket', 9.5)
    wide = 0.83 if body.height < 172 else 0.92
    outline = [(2.6, top), (2.6 + 12.5 * wide, top + 0.8), (2.6 + 11.6 * wide, top - 11), (2.6 + 6 * wide, top - 13.8), (3.4, top - 11.5)]
    pocket = patch(cloth, lambda q: np.maximum(polygon_sdf(np.abs(q[:, 0]), q[:, 2], outline), (q[:, 1] - centre_y + 2)),
                   0.2, 'main', 'trousers')
    g.add(pocket, rim=0.5, thickness=0.18)

    for side in (-1, 1):
        # front pocket openings and yoke
        line([(side * 6.5, waist - 5.5), (side * 8, waist - 9), (side * 10.5, waist - 11.5), (side * 16, waist - 12.5)], 'double')
        line([(0, waist - 8.5), (side * 5, waist - 7.6), (side * 16, waist - 6.2)], 'double', False)
    line([(0, waist - 6), (0, crotch + 2)], 'seam', False)
    # the fly
    line([(3.0, waist - 5.3), (3.0, waist - 11), (2.2, waist - 13), (0.2, waist - 14)], 'stitch')

    def wear(points):
        x, y, z = points[:, 0], points[:, 1], points[:, 2]
        front = step(-1, 5, y - centre_y)
        leg = bump(np.abs(x) - body.bone['calf_l'][0], 6)
        out = 0.55 * front * leg * bump(z - (crotch - 14), 14)
        out += 0.7 * front * bump(np.abs(x) - 11, 4) * bump(z - knee, 6)
        out += 0.6 * (1 - front) * bump(np.abs(x) - 8, 6) * bump(z - crotch - 6, 7)
        out += 0.3 * np.clip(folds(points, False), 0, 1)
        return np.clip(out * (0.8 + 0.5 * noise(points, 3, 5)), 0, 1)

    g.wear = wear
    return g


# ---------------------------------------------------------------- tops

def neck_ring(cloth):
    """The border around the neck, ordered, starting at the back and going towards +X"""
    neck = cloth.body.bone['neck_01']
    rings = [loop for loop in cloth.loops() if cloth.points[loop][:, 2].mean() > neck[2] - 9
             and np.abs(cloth.points[loop][:, 0]).max() < 15]
    ring = max(rings, key=len)
    points = cloth.points[ring]
    angle = np.arctan2(points[:, 0], points[:, 1] - neck[1])
    turn = np.angle(np.exp(1j * np.diff(np.append(angle, angle[0])))).sum()
    if turn < 0:
        ring = ring[::-1]
        angle = angle[::-1]
    start = int(np.argmax(np.abs(angle)))
    return ring[start:] + ring[:start]


def resample(path, count, closed=False):
    path = np.concatenate([path, path[:1]]) if closed else path
    length = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))])
    at = np.linspace(0, length[-1], count, endpoint=not closed)
    return np.stack([np.interp(at, length, path[:, k]) for k in range(3)], 1)


def strip(body, rows, anchors, material, name):
    """A sheet through rows of points of the same count; anchors per column"""
    count = len(rows[0])
    points = [p for row in rows for p in row]
    point_anchors = [anchors[i] for _row in rows for i in range(count)]
    lengths = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(rows[0], axis=0), axis=1))])
    down = np.zeros(count)
    triangles, uvs = [], []
    for k in range(len(rows) - 1):
        step_ = np.linalg.norm(rows[k + 1] - rows[k], axis=1)
        for i in range(count - 1):
            a, b, c, d = k * count + i, k * count + i + 1, (k + 1) * count + i + 1, (k + 1) * count + i
            u0, u1 = lengths[i], lengths[i + 1]
            triangles += [(a, b, c), (a, c, d)]
            uvs += [((u0, down[i]), (u1, down[i + 1]), (u1, down[i + 1] + step_[i + 1])),
                    ((u0, down[i]), (u1, down[i + 1] + step_[i + 1]), (u0, down[i] + step_[i]))]
        down = down + step_
    cloth = Cloth(body, points, triangles, point_anchors)
    return Piece(cloth, material, np.array(uvs), np.array([name] * len(triangles), dtype=object))


def lie_on(cloth_tree, points, lift):
    """Moves points that are under a surface, or close over it, to lift above it"""
    out = points.copy()
    for i, p in enumerate(points):
        near, normal, _index, distance = cloth_tree.find_nearest(Vector(p))
        normal = np.array(normal)
        near = np.array(near)
        if normal @ (near - np.array([0, 0, near[2]])) < 0:
            normal = -normal
        if (p - near) @ normal < lift:
            out[i] = p + normal * (lift - (p - near) @ normal)
    return out


def collar(g, cloth, spec, neck):
    """A collar that stands around the neck: 'fold' is a shirt collar, turned down with points, 'stand' stays up"""
    ring = neck_ring(cloth)
    path = cloth.points[ring]
    for _ in range(4):
        path = (np.roll(path, 1, 0) + 2 * path + np.roll(path, -1, 0)) / 4
    count = 72
    path = resample(path, count + 1, True)
    angle = np.arctan2(path[:, 0], path[:, 1] - neck[1])
    # open in front
    keep = np.abs(angle) > spec.get('open', 0.16)
    order = np.argsort(np.where(angle < 0, angle + 2 * np.pi, angle))
    order = order[keep[order]]
    path, angle = path[order], angle[order]
    anchors = [nearest_anchor(cloth, p) for p in path]
    out = unit((path - (0, neck[1], 0)) * (1, 1, 0))
    up = np.array([0, 0, 1.0])
    tree = tree_of(cloth)
    stand = spec.get('stand', 2.4)
    if spec['collar'] == 'stand':
        rows = [path, path + up * stand * 0.6 - out * 0.15, path + up * stand - out * 0.35, path + up * (stand + 0.25) - out * 0.05,
                path + up * (stand - 0.1) + out * 0.25, path + up * stand * 0.45 + out * 0.45]
    else:
        body = g.body
        front = bump(angle, 0.75)
        leaf = spec.get('leaf', 3.6) * (1 + 0.6 * front)
        lift = float(np.median(body.heights(path)[0]))

        def lay(points, above):
            """Onto the garment below: a given height over the skin, the line evened out so that no notch is left"""
            for _ in range(3):
                height, outward = body.heights(points)
                points = points + outward * (above - height)[:, None]
                points[1:-1] = (points[:-2] + 2 * points[1:-1] + points[2:]) / 4
            height, outward = body.heights(points)
            return points + outward * np.maximum(above - 0.1 - height, 0)[:, None]

        # soft cloth: a low stand, a round fold, and leaves that sink onto the shirt with an uneven edge
        low = stand * spec.get('soft', 0.7)
        fold = path + up * low - out * 0.05
        edge = lay(path + out * (leaf * 0.9)[:, None] + up * (0.3 - leaf * 0.55)[:, None], lift + 0.3)
        edge += out * (0.22 * noise(edge, 3.0, 91))[:, None]
        roll = fold + out * 0.95 - up * 0.2
        middle = lay(roll * 0.5 + edge * 0.5, lift + 0.65)
        # the edge turns under, so that the leaf has a body
        under = edge - out * 0.45 - out * 0.1 * front[:, None] - up * 0.1
        rows = [path, path + up * low * 0.65 - out * 0.1, fold, fold + out * 0.4 + up * 0.35, roll, middle, edge, under]
    piece_ = strip(g.body, rows, anchors, spec.get('collar_material', 'main'), 'collar')
    g.add(piece_, rim=0.8, thickness=0.45)


def hood(g, cloth, spec, neck):
    """A hood lying down the back, and the roll of cloth around the neck"""
    body = g.body
    ring = neck_ring(cloth)
    path = cloth.points[ring]
    for _ in range(6):
        path = (np.roll(path, 1, 0) + 2 * path + np.roll(path, -1, 0)) / 4
    angle = np.arctan2(path[:, 0], path[:, 1] - neck[1])
    tree = tree_of(cloth)
    across, down = 24, 18
    top_z = path[np.abs(angle) > 2.4][:, 2].mean() + 1.0
    half = np.abs(path[:, 0]).max() + 2.5
    rows = []
    for j in range(down):
        v = j / (down - 1)
        width = half * np.interp(v, [0, 0.3, 0.6, 0.8, 0.92, 1], [0.95, 1.1, 0.98, 0.82, 0.66, 0.4])
        row = []
        for i in range(across):
            u = i / (across - 1) * 2 - 1
            x = u * width
            z = top_z - v * spec.get('hood', 27) + 2.5 * abs(u) ** 2 * (1 - v) + 5.0 * abs(u) ** 2.5 * v
            hit = surface_point(tree, (x, -100, min(z, neck[2] - 1)), (0, 1, 0))
            y = hit[0][1] if hit else neck[1] - 8
            puff = 4.6 * max(0, 1 - u * u) ** 0.35 * np.sin(np.pi * min(0.14 + v * 0.8, 1)) ** 0.7 + 0.6
            # a soft fold down the middle and along the lip
            puff -= 1.1 * bump(u, 0.12) * bump(v - 0.45, 0.35)
            puff += 0.7 * bump(v - 0.16, 0.07)
            row.append(np.array([x, y - puff, z]))
        rows.append(np.array(row))
    rows = np.array(rows)
    for _ in range(3):
        rows[1:-1, 1:-1] = (rows[:-2, 1:-1] + rows[2:, 1:-1] + rows[1:-1, :-2] + rows[1:-1, 2:]) / 4
    anchors = [nearest_anchor(cloth, p) for p in rows[down // 3]]
    g.add(strip(body, list(rows), anchors, 'main', 'hood'), rim=1.0, thickness=0.4)
    # the roll: thick behind the neck, thinning towards the front
    roll = resample(path, 65, True)
    angle = np.arctan2(roll[:, 0], roll[:, 1] - neck[1])
    order = np.argsort(np.where(angle < 0, angle + 2 * np.pi, angle))
    roll, angle = roll[order], angle[order]
    keep = np.abs(angle) > 0.2
    roll, angle = roll[keep], angle[keep]
    out = unit((roll - (0, neck[1], 0)) * (1, 1, 0))
    thick = 0.6 + 1.7 * step(0.4, 2.6, np.abs(angle))
    roll = roll + out * (thick * 0.7)[:, None] + np.array([0, 0, 1]) * (thick * 0.35)[:, None]
    piece_ = tube(body, roll, 1.0, [nearest_anchor(cloth, p) for p in roll], 'main', 'roll', 14,
                  unit(out + (0, 0, 1.3)), 0.6)
    p = piece_.cloth.points
    sides = 14
    for i, t in enumerate(thick):
        p[i * sides:(i + 1) * sides] = roll[i] + (p[i * sides:(i + 1) * sides] - roll[i]) * t
    g.add(piece_)


def upper(body, spec):
    """T-shirts, shirts, sweaters and jackets"""
    g = Garment(body)
    neck = body.bone['neck_01']
    pelvis = body.bone['pelvis'][2]
    chest_y = body.bone['spine_03'][1]
    hem = pelvis + spec.get('hem', -3)
    upper_arm = np.linalg.norm(body.bone['lowerarm_l'] - body.bone['upperarm_l'])
    fore_arm = np.linalg.norm(body.bone['hand_l'] - body.bone['lowerarm_l'])
    sleeve = spec.get('sleeve', 0.34)
    sleeve = sleeve * (upper_arm + fore_arm)
    long_sleeve = sleeve > upper_arm + 6
    gap = spec.get('gap', 0.45)
    loose = spec.get('loose', 0.0)
    cuff = spec.get('cuff', 0)
    band = spec.get('band', 0)
    opening = spec.get('neck', [7.6, 7.8, 6.2])

    cloth = take(body, ['hand_l', 'hand_r', 'foot_l', 'foot_r'], 0.5 if long_sleeve else 0.3)
    share, s = arm_values(cloth)
    cloth.cut(np.where(share > 0.35, s - sleeve, -10))
    share, _s = arm_values(cloth)
    cloth.cut(np.where(share < 0.35, hem - cloth.points[:, 2], -10))
    value = neck_cut(cloth, *opening)
    if spec.get('v', 0):
        # an open top button: the opening runs down to a point
        p = cloth.points
        vee = np.minimum((p[:, 2] - (neck[2] - spec['v'])) * 0.42 - np.abs(p[:, 0]), p[:, 1] - neck[1])
        value = np.maximum(value, np.minimum(vee, neck[2] + 3 - p[:, 2]))
    cloth.cut(value)
    cloth.largest()

    share, s = arm_values(cloth)
    p = cloth.points
    arm_ease = np.interp(s, [6, upper_arm, sleeve - 4, sleeve], [0.45, 0.85, 0.9, 0.7]) if long_sleeve else np.interp(s, [6, sleeve], [0.45, 0.85])
    trunk_ease = np.interp(p[:, 2], [hem, pelvis + 8, pelvis + 22, neck[2] - 14, neck[2] - 4], [1.5, 1.35, 0.85, 0.55, 0.3])
    ease = np.where(share > 0.5, arm_ease + loose * step(8, 20, s), trunk_ease + loose * step(neck[2] - 4, neck[2] - 16, p[:, 2]))
    cloth.offset(ease + spec.get('thick', 0.0), 0.45)
    share, s = arm_values(cloth)
    trunk = share < 0.45
    hull_radius(cloth, (0, chest_y), trunk & (cloth.points[:, 2] < neck[2] - 14), 2.5, 0.85)
    hang(cloth, (0, chest_y), trunk, neck[2] - 17, spec.get('taper', 0.07), spec.get('hang', 0.75))
    cloth.settle(gap + spec.get('thick', 0.0) * 0.6, 28, 0.5)

    def pull_in():
        # ribbed bands hug the body and the cloth above them bellies out
        share, s = arm_values(cloth)
        height, outward = body.heights(cloth.points)
        near = np.zeros(len(cloth.points))
        if cuff:
            near = np.where(share > 0.5, step(sleeve - cuff - 1.5, sleeve - cuff + 0.3, s), 0)
        if band:
            near = np.maximum(near, np.where(share < 0.45, step(hem + band + 2, hem + band - 0.3, cloth.points[:, 2]), 0))
        target = spec.get('hug', 0.5) + spec.get('thick', 0.0)
        cloth.points -= outward * (np.maximum(height - target, 0) * near)[:, None]

    pull_in()
    cloth.smooth(4, 0.4)

    elbow = upper_arm

    def folds(points, fine=True):
        x, y, z = points[:, 0], points[:, 1], points[:, 2]
        shift = noise(points, 9, 11)
        amount = spec.get('creases', 1.0)
        out = 0.2 * noise(points, 7, 12) + (0.06 * noise(points, 2.5, 13) if fine else 0)
        along = np.zeros(len(points))
        around = np.zeros(len(points))
        arm = np.zeros(len(points))
        for letter in 'lr':
            chain = body.arm[letter]
            mine = (x > 0) == (body.bone[f'upperarm_{letter}'][0] > 0)
            s_, angle, radius, _axis = chain.coordinates(points)
            along[mine], around[mine] = s_[mine], angle[mine]
            arm[mine] = (step(2, 7, s_) * step(11, 8, radius))[mine]
        trunk_ = 1 - arm
        # gathers at the waist, pulls from the armpits
        out += trunk_ * 0.26 * bump(z - pelvis - 13, 8) * np.sin(2 * np.pi * (z + 0.3 * x + 4.5 * shift) / 7) * (0.6 + 0.8 * noise(points, 8, 18))
        shoulder = body.bone['upperarm_l']
        dx, dz = np.abs(x) - (shoulder[0] - 3), z - (shoulder[2] - 9)
        out += 0.3 * bump(np.hypot(dx, dz), 9) * np.sin(2 * np.pi * (dz + 0.9 * dx + 2 * shift) / 4.0)
        if long_sleeve:
            # crowded folds in the crook of the elbow and above the cuff
            out += arm * 0.42 * bump(along - elbow, 7) * np.sin(2 * np.pi * (along + 2.6 * np.sin(around) + 3.5 * shift) / 4.6) * (0.7 + 0.7 * noise(points, 4, 16))
            out += arm * spec.get('bunch', 0.5) * (0.5 + 0.7 * noise(points, 3.5, 17)) * bump(along - (sleeve - cuff - 4), 4) * np.sin(
                2 * np.pi * (along + 1.5 * np.sin(around + 1) + 2 * shift) / 3.4)
        if band:
            out += trunk_ * spec.get('bunch', 0.5) * bump(z - hem - band - 3.5, 3.5) * np.sin(2 * np.pi * (z + 2.5 * shift + 0.15 * x) / 4)
        return out * amount

    g.folds = folds
    shaped(cloth, folds, gap, 0.8)
    main = g.add(piece(cloth, spec.get('material', 'main'), 'upper'), rim=1.2, thickness=spec.get('edge', 0.22))

    def panel(sdf, out, material, rim=0.4, thickness=0.15, name=None):
        part = patch(cloth, sdf, out, material, 'upper', name)
        return g.add(part, rim=rim, thickness=thickness) if part else None

    def front(q):
        return chest_y + 1 - q[:, 1]

    def on_arm(q):
        """Length along the arm and distance from its bone"""
        out = np.zeros(len(q))
        along = np.zeros(len(q))
        for letter in 'lr':
            mine = (q[:, 0] > 0) == (body.bone[f'upperarm_{letter}'][0] > 0)
            s_, _a, radius, _x = body.arm[letter].coordinates(q)
            along[mine] = s_[mine]
            out[mine] = radius[mine]
        return along, out

    if cuff:
        def cuffs(q):
            along, radius = on_arm(q)
            return np.where(radius < 9, sleeve - cuff - along, 10)

        panel(cuffs, 0.12, spec.get('band_material', 'second'), 0.8, 0.2, 'cuff')
    if band:
        def waist_band(q):
            along, radius = on_arm(q)
            return np.where((radius < 7) & (along > 15), 10, q[:, 2] - hem - band)

        panel(waist_band, 0.12, spec.get('band_material', 'second'), 0.8, 0.2, 'hemband')

    ring = neck_ring(cloth)
    ring_line = [cloth.points[ring + ring[:1]]]
    if spec.get('collar') == 'band':
        panel(lambda q: distance_to(q, ring_line)[0] - spec.get('collar_width', 1.9), 0.18, 'second', 0.6, 0.3, 'collar')
    elif spec.get('collar') in ('fold', 'stand'):
        collar(g, cloth, spec, neck)
    if spec.get('hood'):
        hood(g, cloth, spec, neck)

    # the front: a strip with buttons, or a zip
    low_neck = cloth.points[ring][:, 2].min()
    if spec.get('placket'):
        width = spec['placket']
        panel(lambda q: np.maximum(np.abs(q[:, 0]) - width / 2, front(q)), 0.16, 'main', 0.4, 0.15, 'placket')
        surface = g.pieces[-1].cloth
        for z in np.arange(low_neck - spec.get('first_button', 2.0), hem + 6, -spec.get('button_step', 9.0)):
            button(g, surface, 0.0, z, spec.get('button', 'button'), spec.get('button_size', 0.65), True, 0.28)
    if spec.get('zip'):
        panel(lambda q: np.maximum(np.abs(q[:, 0]) - 1.2, front(q)), 0.12, spec.get('zip_material', 'second'), 0.3, 0.1, 'zip')
        path = line_on(cloth, [(0, low_neck - 0.3), (0, hem + 0.8)])
        out = np.array([0, 0.35, 0])
        path = resample(path, 60) + out
        g.add(tube(body, path, 0.32, [nearest_anchor(cloth, p) for p in path], 'metal', 'teeth', 6, [(0, 1, 0)] * 60, 0.5))
        pull = [path[2] + (0, 0.3, 0), path[2] + (0.3, 0.9, -2.8)]
        g.add(tube(body, pull, 0.28, [nearest_anchor(cloth, pull[0])] * 2, 'metal', 'pull', 6, [(0, 1, 0)] * 2, 0.4))

    for pocket in spec.get('pockets', []):
        if pocket == 'chest' or pocket == 'chests':
            top = neck[2] - spec.get('chest_down', 15)
            wide, high = spec.get('chest_wide', 10.5), spec.get('chest_high', 11.5)
            for sign in ((1,) if pocket == 'chest' else (1, -1)):
                x0 = 3.6 if body.height > 172 else 3.0
                outline = [(x0, top), (x0 + wide, top + 0.5), (x0 + wide, top - high), (x0 + wide / 2, top - high - 1.4), (x0, top - high)]
                panel(lambda q: np.maximum(polygon_sdf(q[:, 0] * sign, q[:, 2], outline), front(q)), 0.2, 'main', 0.4, 0.15)
                if spec.get('flaps'):
                    flap = [(x0 - 0.3, top + 0.8), (x0 + wide + 0.3, top + 1.3), (x0 + wide + 0.3, top - 3.2), (x0 + wide / 2, top - 4.6),
                            (x0 - 0.3, top - 3.2)]
                    part = panel(lambda q: np.maximum(polygon_sdf(q[:, 0] * sign, q[:, 2], flap), front(q)), 0.45, 'main', 0.4, 0.2)
                    if part:
                        button(g, part.cloth, sign * (x0 + wide / 2), top - 2.6, spec.get('button', 'button'), 0.6)
        if pocket == 'kangaroo':
            low = hem + band + 0.5
            outline = [(-13.5, low), (13.5, low), (13.5, low + 5), (9, low + 17), (-9, low + 17), (-13.5, low + 5)]
            panel(lambda q: np.maximum(polygon_sdf(q[:, 0], q[:, 2], outline), front(q)), 0.45, 'main', 0.5, 0.3, 'kangaroo')
        if pocket == 'side':
            for sign in (1, -1):
                outline = [(6.0, hem + band + 3), (16, hem + band + 3), (16, hem + band + 17), (6.0, hem + band + 17)]
                panel(lambda q: np.maximum(polygon_sdf(q[:, 0] * sign, q[:, 2], outline), front(q)), 0.3, 'main', 0.4, 0.2)

    if spec.get('cords'):
        for sign in (1, -1):
            path = line_on(cloth, [(sign * 3.4, low_neck - 0.5), (sign * 3.9, low_neck - 8), (sign * 3.5, low_neck - 17 - sign * 1.5)])
            path = resample(path, 20) + (0, 0.7, 0)
            anchors = [nearest_anchor(cloth, p) for p in path]
            g.add(tube(body, path, 0.3, anchors, 'cord', f'cord{sign}', 6))
            g.add(tube(body, [path[-1], path[-1] - (0, -0.1, 2.0)], 0.4, [anchors[-1]] * 2, 'metal', f'tip{sign}', 8))

    def wear(points):
        x, z = points[:, 0], points[:, 2]
        out = 0.3 * np.clip(folds(points, False), 0, 1)
        out += 0.5 * bump(z - hem, 3) + 0.4 * bump(z - (neck[2] + 1), 3)
        for letter in 'lr':
            s_, _a, radius, _x = body.arm[letter].coordinates(points)
            out += (radius < 8) * (0.6 * bump(s_ - elbow, 5) + 0.6 * bump(s_ - sleeve, 3))
        return np.clip(out * (0.7 + 0.6 * noise(points, 2.5, 15)), 0, 1)

    g.wear = wear
    if spec.get('roll'):
        share, _s = arm_values(cloth)
        for loop in cloth.loops():
            if share[loop].mean() > 0.5:
                ring = cloth.points[loop + loop[:1]]
                for _ in range(3):
                    ring[1:-1] = (ring[:-2] + 2 * ring[1:-1] + ring[2:]) / 4
                normals = cloth.normals()[loop + loop[:1]]
                for k, shift in enumerate((0.25, 0.45)):
                    path = resample(ring + normals * shift, 48)
                    arm = body.arm['l' if (path[:, 0].mean() > 0) == (body.bone['upperarm_l'][0] > 0) else 'r']
                    along = unit(arm.joints[1] - arm.joints[0])
                    path = path - along * (0.4 + 1.5 * k)
                    g.add(tube(body, path, 0.95, [nearest_anchor(cloth, p) for p in path], 'main', f'roll{len(g.pieces)}',
                               10, normals[np.linspace(0, len(normals) - 1, 48).astype(int)], 0.55))

    def loose_share(points):
        arm = np.zeros(len(points))
        for letter in 'lr':
            along, _a, radius, _x = body.arm[letter].coordinates(points)
            arm = np.maximum(arm, step(9, 7, radius) * step(8, 14, along))
        return step(hem + 24, hem + 6, points[:, 2]) * (1 - arm)

    g.loose = loose_share
    g.sigma = 4.0
    return g


def socks(body, spec):
    g = Garment(body)
    top = body.bone['foot_l'][2] + spec.get('height', 17)
    cloth = take(body, ['arm_l', 'arm_r', 'hand_l', 'hand_r', 'head', 'torso'], 0.5)
    cloth.cut(cloth.points[:, 2] - top)
    cloth.largest(2)
    cloth.offset(spec.get('thickness', 0.22), 0.3)
    cloth.outside(0.12)

    def folds(points, fine=True):
        z = points[:, 2]
        return 0.12 * bump(z - body.bone['foot_l'][2] - 2, 4) * np.sin(2 * np.pi * (z + noise(points, 3, 31)) / 2.2)

    g.folds = folds
    main = piece(cloth, 'main', 'trousers')
    g.add(main, rim=0.8, thickness=0.2)
    band = patch(cloth, lambda q: top - spec.get('rib', 3.5) - q[:, 2], 0.14, 'second', 'trousers')
    g.add(band, rim=0.5, thickness=0.2)
    return g


KINDS = {'trousers': trousers, 'upper': upper, 'socks': socks}
