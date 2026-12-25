"""Leather braces, the skirt and the bodice of the Dirndl."""

import numpy as np

from garments import Garment, button, near_anchor, nearest_anchor, take, tucked, upper, waist_of
from shape import Piece, disc, noise, patch, step, surface_point, tree_of, tube
from cloth import Cloth


def trunk_tree(body):
    """The skin without arms and hands, for rays that must not stop at them"""
    return tree_of(take(body, ['arm_l', 'arm_r', 'hand_l', 'hand_r'], 0.4))


# ---------------------------------------------------------------- braces

def braces(body, spec):
    """Two leather straps from the waistband over the shoulders, with a band across the chest"""
    g = Garment(body)
    waist = waist_of(body)
    neck = body.bone['neck_01']
    small = 0.86 if body.height < 172 else 1.0
    skin = trunk_tree(body)
    # they lie on a shirt that is tucked in
    pieces = upper(body, spec['shirt']).pieces
    shirt = pieces[0].cloth
    # the straps lie on the collar, not through it
    collars = [tree_of(piece.cloth) for piece in pieces[1:] if piece.cloth.points[:, 2].min() > body.bone['neck_01'][2] - 16]
    shirt.points = tucked(body, shirt.points)
    arm = shirt.weight('arm_l', 'arm_r', 'hand_l', 'hand_r')
    shirt.compact(~(arm[shirt.triangles] > 0.6).all(1))
    under = tree_of(shirt)

    def on(x, z, front):
        origin, direction = (x, 100 if front else -100, z), (0, -1 if front else 1, 0)
        best = None
        for tree, gap in ((skin, float(np.interp(z - waist, [-3, 1], [0.95, 0.9]))), (under, 0.45), *((tree, 0.55) for tree in collars)):
            hit = surface_point(tree, origin, direction)
            if hit is not None:
                y = hit[0][1] + (gap if front else -gap)
                if best is None or (y > best[1]) == front:
                    best = np.array([x, y, z])
        return best

    for sign in (1, -1):
        front = [p for p in (on(sign * 8.0 * small, z, True) for z in np.linspace(waist - 2.6, neck[2] - 4.5, 56)) if p is not None]
        back = [p for p in (on(sign * np.interp(z, [waist, neck[2] - 9], [5.0, 8.0]) * small, z, False)
                            for z in np.linspace(neck[2] - 4.5, waist - 2.6, 56)) if p is not None]
        over = []
        x = sign * 8.0 * small
        for y in np.linspace(front[-1][1], back[0][1], 12)[1:-1]:
            hits = [surface_point(tree, (x, y, neck[2] + 8), (0, 0, -1)) for tree in (skin, under, *collars)]
            z = max(hit[0][2] + gap for hit, gap in zip(hits, (0.9, 0.45, *[0.55] * len(collars))) if hit)
            over.append(np.array([x, y, np.clip(z, neck[2] - 10, neck[2] + 4)]))
        path = np.concatenate([front, np.array(over).reshape(-1, 3), back])
        for _ in range(3):
            path[1:-1] = (path[:-2] + 2 * path[1:-1] + path[2:]) / 4
        ups = []
        for p in path:
            near = np.array(body.tree.find_nearest(p.tolist())[0])
            ups.append(p - near)
        g.add(tube(body, path, 1.7 * small, [near_anchor(body, p) for p in path], 'main', f'strap{sign}', 10, ups, 0.16))
        # each end is buttoned to the waistband
        for end, facing in ((path[0], 1), (path[-1], -1)):
            for up in (0.7, 2.2):
                g.add(disc(body, end + (0, facing * 0.25, up), (0, facing, 0), 0.75, 0.45, near_anchor(body, end), 'button',
                           f'button{len(g.pieces)}'))
    z = neck[2] - spec.get('band_down', 20)
    path = np.array([p for p in (on(x, z, True) for x in np.linspace(-8, 8, 18) * small) if p is not None])
    path[:, 1] = np.maximum(path[:, 1], np.percentile(path[:, 1], 85)) + 0.35
    g.add(tube(body, path, 2.6 * small, [near_anchor(body, p) for p in path], 'main', 'band', 10, [(0, 1, 0)] * len(path), 0.12))
    for sign in (1, -1):
        g.lines.append((path + (0, 0.4, sign * 1.7), 'stitch'))
    g.folds = lambda p, fine=True: 0.05 * noise(p, 2, 61) + (0.02 * noise(p, 0.6, 62) if fine else 0)
    g.wear = lambda p: np.clip(noise(p, 3, 63), 0, 1) * 0.6
    return g


# ---------------------------------------------------------------- skirt

def hanging(body, points):
    """Skin weights for wide cloth: it follows the hips at the top and, further down, partly the leg on its side"""
    pelvis = body.bone['pelvis'][2]
    knee = body.bone['calf_l'][2]
    centre_y = body.bone['pelvis'][1]
    anchors, cache = [], {}

    def skin(point):
        key = tuple(np.round(point / 2).astype(int))
        if key not in cache:
            cache[key] = int(np.linalg.norm(body.points - point, axis=1).argmin())
        return cache[key]

    thigh = abs(body.bone['foot_l'][0]) + 2
    for p in points:
        angle = np.arctan2(p[0], p[1] - centre_y)
        hip = skin(np.array([14 * np.sin(angle), centre_y + 12 * np.cos(angle), max(p[2], pelvis - 2)]))
        legs = 0.75 * step(pelvis + 2, knee + 8, p[2])
        left = np.clip(0.5 + p[0] / 30, 0, 1)
        z = np.clip(p[2], knee - 6, pelvis - 14)
        anchor = {hip: float(1 - legs)}
        for x, share in ((thigh, left), (-thigh, 1 - left)):
            index = skin(np.array([x, centre_y + 9 * np.cos(angle), z]))
            anchor[index] = anchor.get(index, 0) + float(legs * share)
        anchors.append({k: v for k, v in anchor.items() if v > 0.001})
    return anchors


def skirt(body, spec):
    """A wide skirt with folds, hanging from the waist over the hips"""
    g = Garment(body)
    pelvis = body.bone['pelvis'][2]
    knee = body.bone['calf_l'][2]
    centre_y = body.bone['pelvis'][1]
    waist = pelvis + spec.get('rise', 13)
    bottom = knee + spec.get('hem', -9)
    columns, rows = 144, 56
    angles = np.linspace(-np.pi, np.pi, columns, endpoint=False)
    heights = np.linspace(waist, bottom, rows)
    tree = trunk_tree(body)
    radius = np.zeros((rows, columns))
    for j, z in enumerate(heights):
        for i, a in enumerate(angles):
            direction = np.array([np.sin(a), np.cos(a), 0])
            hit = surface_point(tree, np.array([0, centre_y, z]) + direction * 70, -direction)
            if hit:
                radius[j, i] = max(0, (hit[0] - (0, centre_y, z)) @ direction)
    # the band sits on the skin, further down the cloth stands off
    radius += np.interp(waist - heights, [0, 4, 10], [spec.get('waist', 0.35), spec.get('waist', 0.35) + 0.15, spec.get('gap', 1.6)])[:, None]
    radius = np.maximum(radius, 9)

    def smoothed(r, times):
        for _ in range(times):
            r = np.maximum(r, (np.roll(r, 3) + np.roll(r, -3)) / 2)
        for _ in range(8):
            r = (np.roll(r, 1) + 2 * r + np.roll(r, -1)) / 4
        return r

    flare = spec.get('flare', 0.22)
    radius[0] = smoothed(radius[0], 2)
    for j in range(1, rows):
        step_down = heights[j - 1] - heights[j]
        radius[j] = np.maximum(smoothed(radius[j], 12), radius[j - 1] + flare * step_down)
    count = spec.get('pleats', 22)
    fall = step(0, 0.55, np.linspace(0, 1, rows))[:, None]
    gathers = 0.35 * (1 - step(0, 0.12, np.linspace(0, 1, rows)))[:, None] * np.sin(angles * count * 2)[None, :]
    # smooth under the waistband, or its edges come out scalloped
    gathers = gathers * step(spec.get('band', 3.5) - 0.5, spec.get('band', 3.5) + 1.0, waist - heights)[:, None]
    wave = np.sin(angles * count + 1.5 * np.sin(angles * 3))[None, :]
    shaped = radius + fall * spec.get('depth', 1.7) * (wave + 0.6) + gathers

    points = np.stack([shaped * np.sin(angles)[None, :], centre_y + shaped * np.cos(angles)[None, :],
                       np.repeat(heights[:, None], columns, 1)], 2).reshape(-1, 3)

    anchors = hanging(body, points)

    triangles, uvs, panels = [], [], []
    around = 2 * np.pi * radius.mean(1)
    for j in range(rows - 1):
        for i in range(columns):
            k = (i + 1) % columns
            a, b, c, d = j * columns + i, j * columns + k, (j + 1) * columns + k, (j + 1) * columns + i
            u0, u1 = i / columns * around[rows // 2], (i + 1) / columns * around[rows // 2]
            v0, v1 = waist - heights[j], waist - heights[j + 1]
            triangles += [(a, c, b), (a, d, c)]
            uvs += [((u0, v0), (u1, v1), (u1, v0)), ((u0, v0), (u0, v1), (u1, v1))]
    cloth = Cloth(body, points, triangles, anchors)
    g.add(Piece(cloth, 'main', np.array(uvs), np.array(['skirt'] * len(triangles), dtype=object)), rim=2.0, thickness=0.25)
    band = patch(cloth, lambda q: (waist - spec.get('band', 3.5)) - q[:, 2], 0.3, 'main', 'upper', 'waistband')
    g.add(band, rim=0.5, thickness=0.25)
    g.folds = lambda p, fine=True: 0.15 * noise(p, 6, 64) + (0.05 * noise(p, 2, 65) if fine else 0)
    g.wear = lambda p: np.clip(0.6 * step(bottom + 8, bottom, p[:, 2]) * (0.5 + noise(p, 4, 66)), 0, 1)
    g.loose = lambda p: step(waist - 2, waist - 13, p[:, 2])
    g.sigma = 6.0
    return g


# ---------------------------------------------------------------- summer dress

def dress(body, spec):
    """A sleeveless bodice and a light skirt from the waist, in one"""
    g = upper(body, spec['bodice'])
    lower = skirt(body, spec['skirt'])
    g.pieces += lower.pieces
    waist = body.bone['pelvis'][2] + spec['skirt'].get('rise', 13)
    top_wear = g.wear
    g.wear = lambda p: np.where(p[:, 2] < waist, lower.wear(p), top_wear(p))
    top_folds = g.folds
    g.folds = lambda p, fine=True: np.where(p[:, 2] < waist, lower.folds(p, fine), top_folds(p, fine))
    g.loose = lower.loose
    g.sigma = 6.0
    return g


# ---------------------------------------------------------------- Dirndl bodice over a blouse

def dirndl(body, spec):
    """A white blouse with puffed sleeves and a laced-in bodice with a deep square neckline"""
    blouse = dict(spec['blouse'], material='blouse')
    g = upper(body, blouse)
    cloth = g.pieces[0].cloth
    neck = body.bone['neck_01']
    waist = body.bone['pelvis'][2] + spec.get('rise', 11)
    low = neck[2] - spec.get('down', 19)

    def region(q):
        x = np.abs(q[:, 0])
        arm = np.zeros(len(q), bool)
        for side in 'lr':
            along, _a, radius, _axis = body.arm[side].coordinates(q)
            arm |= (radius < 8) & (along > 7)
        under = q[:, 2] - low
        straps = np.maximum.reduce([x - 12.0, 7.0 - x, q[:, 2] - (neck[2] + 8)])
        value = np.minimum(under, straps)
        value = np.maximum(value, waist - 4 - q[:, 2])
        return np.where(arm, 10.0, value)

    bodice = patch(cloth, region, 0.5, 'main', 'upper', 'bodice')
    g.add(bodice, rim=0.8, thickness=0.25)
    for z in np.arange(low - 2.5, waist + 1, -4.2):
        button(g, bodice.cloth, 0.0, z, 'metal', 0.6, True, 0.45)
    return g


KINDS = {'braces': braces, 'skirt': skirt, 'dirndl': dirndl, 'dress': dress}
