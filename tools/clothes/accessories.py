"""Glasses, jewellery, watch, scarf and gloves."""

import numpy as np
from mathutils import Vector

from body import unit
from cloth import Cloth
from garments import Garment, near_anchor, resample, take
from shape import Piece, disc, noise, step, tree_of, tube


class Head:
    """Places on the face, found on the skin of the head"""

    def __init__(self, body):
        p = body.points[body.head_mesh & (body.points[:, 2] > body.bone['head'][2] - 6)]
        self.points = p
        middle = p[(np.abs(p[:, 0]) < 1.0) & (p[:, 2] < body.height - 8)]
        self.nose = middle[middle[:, 1].argmax()]
        self.eyes = self.nose[2] + 3.9
        side = p[(p[:, 2] > self.nose[2] - 2.5) & (p[:, 2] < self.eyes + 1) & (p[:, 1] < self.nose[1] - 7)]
        widest = np.abs(side[:, 0]).max()
        outer = side[np.abs(side[:, 0]) > widest - 1.0]
        # top and bottom of the ear, and how far it stands out
        self.ear = np.array([widest - 0.5, outer[:, 1].mean(), outer[:, 2].max()])
        low = side[np.abs(side[:, 0]) > widest - 1.6]
        lobe = low[low[:, 2] < low[:, 2].min() + 0.7]
        self.lobe = np.array([np.abs(lobe[:, 0]).mean(), lobe[:, 1].mean(), low[:, 2].min() + 0.5])

    def front(self, x, z):
        """The point of the face furthest forward there"""
        near = self.points[(np.abs(self.points[:, 0] - x) < 0.7) & (np.abs(self.points[:, 2] - z) < 0.7)]
        return near[near[:, 1].argmax()]


def hard(piece_, group, hold=None):
    piece_.group = group
    piece_.hold = hold
    return piece_


def mirrored(p, side):
    return np.array([p[0] * side, p[1], p[2]])


def ring(centre, a, b, ra, rb, count=32):
    """An oval loop in the plane of the directions a and b"""
    angle = np.linspace(0, 2 * np.pi, count, endpoint=False)[:, None]
    return centre + np.cos(angle) * np.array(a, float) * ra + np.sin(angle) * np.array(b, float) * rb


def loop(g, path, radius, anchors, material, name, sides=8, up=None, flat=1.0):
    return g.add(tube(g.body, path, radius, anchors, material, name, sides, up, flat, True))


# ---------------------------------------------------------------- glasses

def glasses(body, spec):
    g = Garment(body)
    head = Head(body)
    small = 0.93 if body.height < 172 else 1.0
    wide, high = spec.get('wide', 2.5) * small, spec.get('high', 1.7) * small
    square = spec.get('square', 0.0)
    thick = spec.get('thick', 0.22)
    z = head.eyes - 0.2
    y = max(head.front(x, z + dz)[1] for x in (2.0, 3.2, 4.5) for dz in (-1.5, 0, 1.5, 2.2))
    y = max(y + 0.45, head.front(0.0, z)[1] + 0.55)
    anchor = near_anchor(body, head.front(0, z))
    angle = np.linspace(0, 2 * np.pi, 48, endpoint=False)
    for side in (1, -1):
        c, s = np.cos(angle), np.sin(angle)
        # between an oval and a rounded box
        power = 1 - 0.65 * square
        x = np.sign(c) * np.abs(c) ** power * wide
        h = np.sign(s) * np.abs(s) ** power * high
        h = np.where(s > 0, h * spec.get('brow', 1.0), h)
        centre = np.array([side * (wide + spec.get('bridge', 0.85)), y, z])
        rim = centre + np.stack([x * side, -0.06 * x ** 2, h], 1)
        upper = rim[:, 2] > z + 0.2 * high
        radius = thick
        loop(g, rim, radius, [anchor] * len(rim), 'main', f'rim{side}', 8, [(0, 1, 0)] * len(rim))
        if spec.get('browline'):
            path = rim[np.where(upper)[0]]
            path = path[np.argsort(path[:, 0] * side)]
            g.add(tube(body, path + (0, 0.05, 0.05), thick * 2.2, [anchor] * len(path), 'main', f'browline{side}', 8))
        inner = centre + (rim - centre) * 0.99
        points = np.concatenate([[centre + (0, 0.12, 0)], inner])
        triangles = [(0, 1 + i, 1 + (i + 1) % len(rim)) for i in range(len(rim))]
        cloth = Cloth(body, points, triangles, [anchor] * len(points))
        uv = cloth.points[cloth.triangles][:, :, [0, 2]]
        g.add(Piece(cloth, 'lens', uv, np.array([f'lens{side}'] * len(triangles), dtype=object)))
        # the arm of the frame: along the temple, over the ear and down behind it
        hinge = centre + (side * wide, -0.06 * wide ** 2, high * 0.45)
        ear = mirrored(head.ear, side) + (side * 0.45, 0.3, -0.35)
        path = [hinge, hinge + (side * 0.5, -0.8, 0), np.array([ear[0] * 0.99, (hinge[1] + ear[1]) / 2, (hinge[2] + ear[2]) / 2]), ear,
                ear + (-side * 0.5, -1.4, -0.5), ear + (-side * 1.0, -2.0, -2.6)]
        # not through the temple
        for p in path[1:4]:
            near = head.points[(np.abs(head.points[:, 1] - p[1]) < 0.8) & (np.abs(head.points[:, 2] - p[2]) < 0.8)
                               & (head.points[:, 0] * side > 0)]
            if len(near) and p[1] > head.ear[1] + 1.5:
                p[0] = side * max(p[0] * side, np.abs(near[:, 0]).max() + 0.3)
        path = resample(np.array(path), 30)
        g.add(tube(body, path, thick * 0.9, [near_anchor(body, p) for p in path], 'main', f'temple{side}', 8,
                   [(side, 0, 0)] * len(path), 1.4))
    bridge = [np.array([x, y + 0.12 * (1 - abs(x) / 0.9), z + high * 0.45 + 0.25 * (1 - (x / 0.9) ** 2)])
              for x in np.linspace(-0.95, 0.95, 9)]
    g.add(tube(body, bridge, thick * 0.85, [anchor] * len(bridge), 'main', 'bridge', 8))
    nose = np.array([0, head.front(0, z)[1], z])
    for piece_ in g.pieces:
        hard(piece_, 0, lambda p: 0.05 + np.exp(-np.linalg.norm(p - nose, axis=1) / 2)
             + np.exp(-np.linalg.norm(np.abs(p * (1, 0, 0)) + p * (0, 1, 1) - head.ear, axis=1) / 2))
    return g


# ---------------------------------------------------------------- earrings and piercings

def earring(body, spec):
    g = Garment(body)
    head = Head(body)
    side = spec['side']
    lobe = mirrored(head.lobe, side)
    anchor = near_anchor(body, lobe)
    out = np.array([side, 0.0, 0.0])
    style = spec['style']
    if style == 'stud':
        g.add(disc(body, lobe + out * 0.35, out, 0.32, 0.3, anchor, 'main', 'stud'))
    elif style == 'hoop':
        loop(g, ring(lobe + out * 0.3 + (0, 0, -0.85), (0, 1, 0), (0, 0, 1), 0.95, 1.0), 0.13, [anchor] * 32, 'main', 'hoop')
    else:
        g.add(disc(body, lobe + out * 0.35, out, 0.2, 0.2, anchor, 'main', 'stud'))
        g.add(tube(body, [lobe + out * 0.4, lobe + out * 0.4 + (0, 0, -1.8)], 0.06, [anchor] * 2, 'main', 'chain', 6))
        g.add(disc(body, lobe + out * 0.4 + (0, 0, -2.4), out, 0.65, 0.25, anchor, 'main', 'drop', 16))
        g.add(disc(body, lobe + out * 0.4 + (0, 0, -2.4), -out, 0.65, 0.25, anchor, 'main', 'dropback', 16))
    for piece_ in g.pieces:
        hard(piece_, 0)
    return g


def brow_bar(g, body, head):
    """A curved bar through the tail of the left brow: a flat arc on the skin with a ball at each end.
    Every point lies on the skin by itself, so that it stays there on every face."""
    x, z = 4.6, head.eyes + 1.7

    def skin(dx, dz):
        start = head.front(x + dx, z + dz)
        hit, normal = body.tree.ray_cast(Vector((x + dx, start[1] + 4.0, z + dz)), Vector((0, -1, 0)), 10)[:2]
        return (np.array(hit), np.array(normal)) if hit is not None else (start, np.array([0.0, 1.0, 0.0]))

    path, out, anchors = [], [], []
    for t in np.linspace(-1, 1, 11):
        point, normal = skin(0.16 * t, 0.5 * t)
        normal = unit(normal)
        anchors.append(near_anchor(body, point))
        # just above the skin in the middle, into it at the ends
        path.append(point + normal * (0.02 + 0.13 * (1 - t * t)))
        out.append(normal)
    hard(g.add(tube(body, path, 0.08, anchors, 'main', 'ring', 8, out)), 0)
    for k, i in enumerate((0, 10)):
        hard(g.add(disc(body, path[i] + out[i] * 0.04, out[i], 0.13, 0.12, anchors[i], 'main', f'ball{k}')), 0)


def piercing(body, spec):
    g = Garment(body)
    head = Head(body)
    if spec['at'] == 'nose':
        # around the edge of the left nostril
        at = head.front(1.25, head.nose[2] - 0.55) + (0.1, -0.15, -0.2)
        path = ring(at, unit(np.array([1, 0.4, 0])), (0, 0, 1), 0.34, 0.34, 24)
    else:
        brow_bar(g, body, head)
        return g
    anchor = near_anchor(body, at)
    hard(loop(g, path, 0.09, [anchor] * len(path), 'main', 'ring'), 0)
    for k in (6, 18):
        hard(g.add(disc(body, path[k], path[k] - at, 0.14, 0.14, anchor, 'main', f'ball{k}')), 0)
    return g


# ---------------------------------------------------------------- necklaces and scarf

def neck_path(body, drop, above, count=90):
    """A loop around the neck that hangs to drop cm below it in front, lying on the skin"""
    neck = body.bone['neck_01']
    angle = np.linspace(-np.pi, np.pi, count, endpoint=False)
    path = []
    for a in angle:
        front = np.clip(np.cos(a), 0, 1)
        z = neck[2] + 1.5 - drop * front ** 1.6
        direction = np.array([np.sin(a), np.cos(a), 0])
        centre = np.array([0, neck[1] + 0.3, z])
        hit = body.tree.ray_cast(Vector(centre), Vector(direction), 40)
        far = hit[0]
        # the outermost skin in this direction, so that it lies on the chest
        if far is None:
            back = body.tree.ray_cast(Vector(centre + direction * 40), Vector(-direction), 40)
            far = back[0]
        path.append(np.array(far) + direction * above if far is not None else centre + direction * 7)
    path = np.array(path)
    for _ in range(4):
        path = (np.roll(path, 1, 0) + 2 * path + np.roll(path, -1, 0)) / 4
    height, outward = body.heights(path)
    return path + outward * np.maximum(above - height, 0)[:, None]


def necklace(body, spec):
    g = Garment(body)
    path = neck_path(body, spec.get('drop', 8), spec.get('above', 0.25), 150 if spec.get('beads') else 90)
    anchors = [near_anchor(body, p) for p in path]
    low = path[path[:, 1].argmax()]
    low = path[np.where(np.abs(path[:, 0]) < 1, path[:, 2], 1e9).argmin()]
    if spec.get('beads'):
        loop(g, path, 0.12, anchors, 'main', 'cord')
        for k in range(0, len(path), 2):
            outward = body.heights(path[k:k + 1])[1][0]
            g.add(disc(body, path[k], outward, 0.42, 0.45, anchors[k], 'main', f'bead{k}', 10))
    else:
        loop(g, path, 0.16, anchors, 'main', 'chain', 6, None, 0.6)
        outward = body.heights(low[None])[1][0]
        g.add(disc(body, low + outward * 0.1 + (0, 0, -0.9), outward, 0.8, 0.3, near_anchor(body, low), 'main', 'pendant', 20))
    return g


def scarf(body, spec):
    """A knitted scarf twice around the neck, one end hanging in front and one shorter"""
    g = Garment(body)
    neck = body.bone['neck_01']
    for k, (drop, lift, thick) in enumerate(((3.0, 1.8, 2.7), (7.0, 2.5, 2.5))):
        path = neck_path(body, drop, lift, 72)
        turn = np.linspace(0, 2 * np.pi, len(path), endpoint=False)
        # one side of each wrap rides higher, as cloth slung around does
        path[:, 2] += 1.4 - 2.6 * k + 1.1 * np.sin(turn + 2.5 * k) + 0.4 * np.sin(3 * turn + k)
        normals = unit((path - (0, neck[1], 0)) * (1, 1, 0.1) + (0, 0, 2.5))
        piece_ = g.add(tube(body, path, thick, [near_anchor(body, p) for p in path], 'main', f'wrap{k}', 24, normals, 0.5, True))
        p = piece_.cloth.points
        # soft rolls of cloth that run around the neck and cross each other, and a little sagging
        around = np.arctan2(p[:, 0], p[:, 1] - neck[1])
        rolls = np.sin(2 * np.pi * (p[:, 2] + 1.3 * np.sin(2 * around + 2 * k) + 1.5 * noise(p, 5, 76)) / 2.4)
        p += (0.25 * rolls + noise(p, 3.5, 71 + k) * 0.3)[:, None] * unit(p - (0, neck[1], neck[2]))
    start = neck[2] - 4
    for k, (x, to, length) in enumerate(((4.5, 7.5, 31.0), (-1.5, -7.0, 21.0))):
        path = []
        for z in np.linspace(start, start - length, 44):
            hit = body.tree.ray_cast(Vector((x, 100, z)), Vector((0, -1, 0)), 200)
            share = (start - z) / length
            along = x + (to - x) * share + 1.1 * np.sin(5.5 * share + 2 * k) * share
            path.append(np.array([along, hit[0][1] + 3.2 + 0.9 * k if hit[0] else neck[1] + 10, z]))
        path = np.array(path)
        for _ in range(12):
            path[1:-1, 1] = np.maximum(path[1:-1, 1], (path[:-2, 1] + path[2:, 1]) / 2)
        anchors = [near_anchor(body, p - (0, 3, 0)) for p in path]
        end = g.add(tube(body, path, 4.2, anchors, 'main', f'end{k}', 24, [(0, 1, 0)] * len(path), 0.28))
        p = end.cloth.points
        share = np.clip((start - p[:, 2]) / length, 0, 1)
        centre = x + (to - x) * share + 1.1 * np.sin(5.5 * share + 2 * k) * share
        open_ = step(start, start - 16, p[:, 2])
        # gathered at the neck, and pinched again further down
        width = (0.45 + 0.55 * open_) * (1 - 0.18 * np.sin(np.pi * np.clip(2.2 * share - 0.9, 0, 1)))
        p[:, 0] = centre + (p[:, 0] - centre) * width
        p[:, 1] += (1.6 - 0.6 * open_) * np.sin((p[:, 0] - centre) * 1.9 + 1.3 * k + noise(p, 6, 73) * 2) + 0.7 * noise(p, 4, 74)
        p[:, 1] += 0.5 * np.sin(2 * np.pi * (p[:, 2] + 0.8 * (p[:, 0] - centre)) / 7.5) * open_
        for i in range(-3, 4):
            tip = path[-1] + (i * 1.1, 0, 0)
            g.add(tube(body, [tip, tip + (0.15 * i, 0, -3.0)], 0.18, [anchors[-1]] * 2, 'main', f'fringe{k}{i}', 5))
    g.loose = lambda p: step(neck[2] - 6, neck[2] - 14, p[:, 2])
    return g


# ---------------------------------------------------------------- arms and hands

def around_limb(body, a, b, at, above, count=36):
    """A loop around a limb at the share `at` of the way from a to b, lying on the skin"""
    axis = unit(b - a)
    centre = a + (b - a) * at
    u = unit(np.cross(axis, (0, 1, 0)))
    v = np.cross(axis, u)
    path, out = [], []
    for angle in np.linspace(0, 2 * np.pi, count, endpoint=False):
        direction = u * np.cos(angle) + v * np.sin(angle)
        hit = body.tree.ray_cast(Vector(centre), Vector(direction), 12)
        distance = hit[3] if hit[0] is not None else 3.0
        path.append(centre + direction * (distance + above))
        out.append(direction)
    path = np.array(path)
    for _ in range(2):
        path = (np.roll(path, 1, 0) + 2 * path + np.roll(path, -1, 0)) / 4
    return path, np.array(out), axis


def watch(body, spec):
    g = Garment(body)
    side = spec.get('side', 'l')
    elbow, wrist = body.bone[f'lowerarm_{side}'], body.bone[f'hand_{side}']
    path, out, axis = around_limb(body, elbow, wrist, spec.get('at', 0.94), 0.22)
    anchors = [near_anchor(body, p) for p in path]
    hold = near_anchor(body, path.mean(0))
    if spec['style'] == 'watch':
        hard(loop(g, path, 1.05, anchors, 'second', 'strap', 10, out, 0.16), 0)
        # the case on the back of the wrist, which faces away from the body and up
        outer = np.array([np.sign(wrist[0]), 0.0, 0.8])
        k = int((out @ unit(outer)).argmax())
        at, normal = path[k], out[k]
        anchor = anchors[k]
        hard(g.add(disc(body, at, normal, 1.7, 0.65, anchor, 'main', 'case', 28)), 0)
        hard(g.add(disc(body, at + normal * 0.57, normal, 1.42, 0.12, anchor, 'face', 'dial', 28)), 0)
        for name, angle, length in (('hour', 2.2, 0.8), ('minute', 0.4, 1.25)):
            direction = unit(axis * np.cos(angle) + np.cross(normal, axis) * np.sin(angle))
            tip = at + normal * 0.74
            hard(g.add(tube(body, [tip, tip + direction * length], 0.07, [anchor] * 2, 'second', name, 5)), 0)
        crown = at + unit(np.cross(normal, axis)) * 1.95 + normal * 0.3
        hard(g.add(disc(body, crown, np.cross(normal, axis), 0.28, 0.35, anchor, 'main', 'crown')), 0)
    else:
        hard(loop(g, path, 0.22, anchors, 'main', 'cord'), 0)
        for k in range(0, len(path), 2):
            hard(g.add(disc(body, path[k], out[k], 0.42, 0.35, anchors[k], 'second', f'bead{k}', 8)), 0)
    return g


def rings(body, spec):
    g = Garment(body)
    for number, (side, finger) in enumerate(spec.get('fingers', [['l', 'ring']])):
        a, b = body.bone[f'{finger}_01_{side}'], body.bone[f'{finger}_02_{side}']
        path, out, _axis = around_limb(body, a, b, 0.45, 0.08, 24)
        anchor = near_anchor(body, path.mean(0))
        hard(loop(g, path, spec.get('thick', 0.16), [anchor] * len(path), 'main', f'ring{number}', 8, out, 0.6), number)
    return g


class HandFrame:
    """Directions of a hand: along to the fingers, across the palm, out of the palm"""

    def __init__(self, body, side):
        self.wrist = body.bone[f'hand_{side}']
        knuckle = body.bone[f'middle_01_{side}']
        self.palm = float(np.linalg.norm(knuckle - self.wrist))
        self.along = unit(knuckle - self.wrist)
        across = body.bone[f'index_01_{side}'] - body.bone[f'pinky_01_{side}']
        self.across = unit(across - self.along * (across @ self.along))
        normal = np.cross(self.along, self.across)
        # the palms of a hanging arm face the body
        self.normal = -normal if normal[0] * self.wrist[0] > 0 else normal

    def local(self, points):
        d = points - self.wrist
        return d @ self.along, d @ self.across, d @ self.normal


def gloves(body, spec):
    g = Garment(body)
    cloth = take(body, ['torso', 'head', 'leg_l', 'leg_r', 'foot_l', 'foot_r'], 0.6)
    keep = np.zeros(len(cloth.points))
    keep[:] = 1.0
    for side in 'lr':
        wrist, elbow = body.bone[f'hand_{side}'], body.bone[f'lowerarm_{side}']
        along = unit(wrist - elbow)
        mine = (cloth.points[:, 0] > 0) == (wrist[0] > 0)
        keep[mine] = (-(cloth.points[mine] - wrist) @ along) - spec.get('cuff', 6)
    cloth.cut(keep)
    cloth.largest(2)
    cloth.offset(spec.get('thickness', 0.28), 0.4)
    cloth.smooth(3, 0.3)
    cloth.outside(0.14)
    tree = tree_of(cloth)
    main = Piece(cloth, 'main', cloth.points[cloth.triangles][:, :, [1, 2]], np.array(['glove'] * len(cloth.triangles), dtype=object))
    g.add(main, rim=0.8, thickness=0.2)
    for side in 'lr':
        elbow, wrist = body.bone[f'lowerarm_{side}'], body.bone[f'hand_{side}']
        path, out, _axis = around_limb(body, elbow, wrist, 0.86, 0.55)
        g.add(tube(body, path, 1.6, [near_anchor(body, p) for p in path], 'second', f'cuff{side}', 8, out, 0.2, True))
        hand = HandFrame(body, side)

        def add_patch(value, out_, material):
            # finer than the glove, so that the edge of the patch runs smoothly
            part = cloth.copy().subdivide()
            part.cut(value(*hand.local(part.points)))
            if len(part.triangles):
                part.points += part.normals() * out_
                uv = part.points[part.triangles][:, :, [1, 2]]
                g.add(Piece(part, material, uv, np.array([f'patch{len(g.pieces)}'] * len(part.triangles), dtype=object)),
                      rim=0.4, thickness=0.12)

        if spec.get('style') == 'work':
            # leather over the palm and over the knuckles, held by a strap with a button
            add_patch(lambda a, w, n: np.maximum.reduce([0.8 - a, a - hand.palm - 1.5, 0.5 - n, np.abs(w) - 4.2]), 0.14, 'patch')
            add_patch(lambda a, w, n: np.maximum.reduce([np.abs(a - hand.palm) - 1.4, n + 0.3, np.abs(w) - 4.4]), 0.18, 'patch')
            strap, turn, _ = around_limb(body, elbow, wrist, 0.93, 0.75)
            g.add(tube(body, strap, 0.95, [near_anchor(body, p) for p in strap], 'patch', f'strap{side}', 8, turn, 0.18, True))
            k = int((turn @ -hand.normal).argmax())
            g.add(disc(body, strap[k], turn[k], 0.55, 0.45, near_anchor(body, strap[k]), 'button', f'button{side}', 12))
        else:
            # two knitted stripes above the ribbing
            for at, material in ((0.905, 'patch'), (0.945, 'patch')):
                band, turn, _ = around_limb(body, elbow, wrist, at, 0.5)
                g.add(tube(body, band, 0.42, [near_anchor(body, p) for p in band], material, f'stripe{side}{at}', 6, turn, 0.3, True))
        # three seams down the back of the hand
        for w in (-1.6, 0.0, 1.6):
            points = np.array([wrist + hand.along * a + hand.across * w * (0.6 + 0.4 * a / hand.palm) - hand.normal * 4.0
                               for a in np.linspace(2.0, hand.palm - 0.4, 14)])
            g.lines.append((np.array([tree.find_nearest(Vector(p))[0] for p in points]), 'stitch'))
    g.folds = lambda p, fine=True: 0.07 * noise(p, 1.5, 72)
    return g


KINDS = {'glasses': glasses, 'earring': earring, 'piercing': piercing, 'necklace': necklace, 'scarf': scarf, 'watch': watch,
         'rings': rings, 'gloves': gloves}
