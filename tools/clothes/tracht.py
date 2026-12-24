"""Leather braces, the skirt and the bodice of the Dirndl."""

import numpy as np

from garments import Garment, button, near_anchor, nearest_anchor, take, upper
from shape import Piece, disc, noise, patch, step, surface_point, tree_of, tube
from cloth import Cloth


def trunk_tree(body):
    """The skin without arms and hands, for rays that must not stop at them"""
    return tree_of(take(body, ['arm_l', 'arm_r', 'hand_l', 'hand_r'], 0.4))


# ---------------------------------------------------------------- braces

def braces(body, spec):
    """Two leather straps over the shoulders with a band across the chest"""
    g = Garment(body)
    waist = body.bone['pelvis'][2] + spec.get('rise', 10) - 7
    neck = body.bone['neck_01']
    small = 0.86 if body.height < 172 else 1.0
    out = spec.get('gap', 2.3)
    tree = trunk_tree(body)

    def on(x, z, front):
        hit = surface_point(tree, (x, 100 if front else -100, z), (0, -1 if front else 1, 0))
        return None if hit is None else hit[0] + (0, out if front else -out, 0)

    for sign in (1, -1):
        x = sign * 8.0 * small
        front = [p for p in (on(x, z, True) for z in np.linspace(waist, neck[2] - 9, 40)) if p is not None]
        back = [p for p in (on(sign * np.interp(z, [waist, neck[2] - 9], [5.0, 8.0]) * small, z, False)
                            for z in np.linspace(neck[2] - 9, waist, 40)) if p is not None]
        over = []
        for y in np.linspace(front[-1][1] - out, back[0][1] + out, 12)[1:-1]:
            hit = surface_point(tree, (x, y, neck[2] + 8), (0, 0, -1))
            if hit:
                over.append(np.array([x, y, np.clip(hit[0][2], neck[2] - 10, neck[2] + 3) + out]))
        front, back = np.array(front), np.array(back)
        # what hangs over them (a shirt) falls from the chest and the shoulder blades
        for part, side, order in ((front, 1, range(len(front) - 2, -1, -1)), (back, -1, range(1, len(back)))):
            for k in order:
                before = k + 1 if side > 0 else k - 1
                reach = part[before, 1] * side - 0.1 * abs(part[before, 2] - part[k, 2])
                part[k, 1] = side * max(part[k, 1] * side, reach)
        path = np.concatenate([front, np.array(over).reshape(-1, 3), back])
        for _ in range(3):
            path[1:-1] = (path[:-2] + 2 * path[1:-1] + path[2:]) / 4
        ups = []
        for p in path:
            near = np.array(body.tree.find_nearest(p.tolist())[0])
            ups.append(p - near)
        g.add(tube(body, path, 1.9 * small, [near_anchor(body, p) for p in path], 'main', f'strap{sign}', 10, ups, 0.14))
    z = neck[2] - spec.get('band_down', 20)
    path = np.array([p for p in (on(x, z, True) for x in np.linspace(-8, 8, 18) * small) if p is not None])
    path[:, 1] = np.maximum(path[:, 1], np.percentile(path[:, 1], 85)) + 0.35
    g.add(tube(body, path, 2.6 * small, [near_anchor(body, p) for p in path], 'main', 'band', 10, [(0, 1, 0)] * len(path), 0.12))
    for sign in (1, -1):
        g.lines.append((path + (0, 0.4, sign * 1.7), 'stitch'))
        hit = on(sign * 7.6 * small, waist + 1.5, True)
        if hit is not None:
            g.add(disc(body, hit + (0, 0.3, 0), (0, 1, 0), 1.0, 0.6, near_anchor(body, hit), 'button', f'button{sign}'))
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
    radius += np.interp(waist - heights, [0, 4, 10], [0.35, 0.5, spec.get('gap', 1.6)])[:, None]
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


KINDS = {'braces': braces, 'skirt': skirt, 'dirndl': dirndl}
