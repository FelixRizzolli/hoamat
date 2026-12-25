"""The apron, the wool hat and the cap."""

import numpy as np
from mathutils import Vector

from body import unit
from cloth import Cloth
from garments import Garment, button, lie_on, near_anchor, nearest_anchor, resample, strip, take
from tracht import hanging, skirt
from shape import Piece, bump, disc, hull_radius, noise, patch, piece, step, surface_point, tree_of, tube


# ---------------------------------------------------------------- apron

def apron(body, spec):
    """A bib apron hanging in front, with a strap around the neck and ties around the waist"""
    g = Garment(body)
    pelvis = body.bone['pelvis'][2]
    knee = body.bone['calf_l'][2]
    neck = body.bone['neck_01']
    waist = pelvis + spec.get('rise', 11)
    bottom = knee + spec.get('hem', -2)
    bib = spec.get('bib', True)
    top = neck[2] - spec.get('bib_down', 16) if bib else waist + 1.5
    # over a skirt the apron lies on the skirt, not on the legs
    under = tree_of(skirt(body, spec['skirt']).pieces[0].cloth) if 'skirt' in spec else body.tree
    clear = spec.get('clear', 2.6)
    small = 0.85 if body.height < 172 else 1.0
    columns, rows_count = 36, 64

    def half_width(z):
        if not bib:
            return small * np.interp(z, [bottom, top], [23.0, 15.0])
        return small * np.interp(z, [bottom, waist - 16, waist - 1, waist + 1.5, top], [27.0, 24.0, 17.0, 12.5, 10.5])

    # what stands out furthest at each place in front, from below the knee to the chest
    def front_of(x, z):
        if 'skirt' in spec:
            z = min(z, body.bone['pelvis'][2] + spec['skirt'].get('rise', 13) - 0.5)
        hit = under.ray_cast(Vector((x, 100, z)), Vector((0, -1, 0)), 200)
        return None if hit[0] is None else hit[0][1]

    heights = np.linspace(top, bottom, rows_count)
    across = np.linspace(-1, 1, columns)
    grid = np.zeros((rows_count, columns, 3))
    for j, z in enumerate(heights):
        for i, u in enumerate(across):
            x = u * half_width(z)
            y = front_of(x, z)
            grid[j, i] = (x, -100 if y is None else y + clear, z)
    centre_y = body.bone['pelvis'][1]
    y = grid[:, :, 1]
    # over the gap between the legs the cloth is held by the legs on both sides
    for j in range(rows_count):
        row = y[j]
        good = row > -50
        row[:] = np.interp(np.arange(columns), np.where(good)[0], row[good])
        for _ in range(30):
            row[1:-1] = np.maximum(row[1:-1], (row[:-2] + row[2:]) / 2)
    # it hangs: straight down from belly and hips
    for j in range(1, rows_count):
        y[j] = np.maximum(y[j], y[j - 1] - (heights[j - 1] - heights[j]) * spec.get('taper', 0.08))
    for _ in range(6):
        y[1:-1] = np.maximum(y[1:-1], (y[:-2] + y[2:]) / 2)
    # round the sides of the body
    for j, z in enumerate(heights):
        for i, u in enumerate(across):
            y[j, i] = max(y[j, i] - 1.5 * u ** 4, (front_of(grid[j, i, 0], z) or -100) + clear * 0.7)
    # folds that open downwards from the tie
    fall = step(waist, bottom + 8, heights)[:, None]
    wave = np.sin(across[None, :] * 9.5 + 1.2 * noise(grid.reshape(-1, 3) * (1, 0, 0.25), 7, 41).reshape(rows_count, columns))
    y += 0.9 * fall * wave + 0.25 * noise(grid.reshape(-1, 3), 5, 42).reshape(rows_count, columns)

    points = grid.reshape(-1, 3)
    anchors = []
    near = np.where((body.points[:, 1] > centre_y) & (body.points[:, 2] > bottom - 5) & (body.points[:, 2] < top + 5)
                    & (np.abs(body.points[:, 0]) < 24))[0]
    for p in points:
        # below the hips the apron swings with both legs alike
        d = np.linalg.norm((body.points[near] - p) * (0.6 if p[2] < pelvis else 1, 0.25, 1), axis=1)
        best = np.argsort(d)[:4]
        w = 1 / (d[best] + 1.5) ** 2
        anchor = {int(near[b]): float(v) for b, v in zip(best, w / w.sum())}
        anchors.append(anchor)
    if 'skirt' in spec:
        anchors = hanging(body, points)
        g.loose = lambda p: step(waist - 1, waist - 9, p[:, 2])
        g.calm_from = 'legs_skirt'
    else:
        g.loose = lambda p: step(pelvis + 4, pelvis - 12, p[:, 2])
    g.sigma = 6.0
    triangles, uvs = [], []
    for j in range(rows_count - 1):
        for i in range(columns - 1):
            a, b, c, d = j * columns + i, j * columns + i + 1, (j + 1) * columns + i + 1, (j + 1) * columns + i
            for tri in ((a, c, b), (a, d, c)):
                triangles.append(tri)
                uvs.append([(points[v][0], -points[v][2]) for v in tri])
    cloth = Cloth(body, points, triangles, anchors)
    main = Piece(cloth, 'main', np.array(uvs), np.array(['apron'] * len(triangles), dtype=object))
    g.add(main, rim=1.6, thickness=0.25)

    def anchor_at(p):
        return nearest_anchor(cloth, p)

    # the band at the waist and the ties around the back
    band = patch(cloth, lambda q: np.maximum(q[:, 2] - waist - 1.6, waist - 1.6 - q[:, 2]), 0.3, 'main', 'upper', 'tie')
    g.add(band, rim=0.4, thickness=0.2)

    body_tree = tree_of(take(body, ['arm_l', 'arm_r', 'hand_l', 'hand_r'], 0.4))

    def around(z, from_angle, to_angle, count, out):
        path = []
        for angle in np.linspace(from_angle, to_angle, count):
            direction = np.array([np.sin(angle), np.cos(angle), 0])
            centre = np.array([0, centre_y, z])
            hit = surface_point(body_tree, centre + direction * 80, -direction)
            path.append(hit[0] + direction * out if hit else centre + direction * 14)
        return np.array(path)

    edge = np.arcsin(min(1, half_width(waist) / 19))
    for sign in (1, -1):
        path = around(waist, sign * edge, sign * np.pi, 30, clear + 0.3)
        path[0] = grid[np.argmin(np.abs(heights - waist)), -1 if sign > 0 else 0]
        ups = [unit((p - (0, centre_y, p[2]))) for p in path]
        g.add(tube(body, path, 1.3, [anchor_at(p) if abs(p[0]) < 10 and p[1] > 0 else near_anchor(body, p) for p in path], 'main',
                   f'tie{sign}', 8, ups, 0.18))
    back = around(waist, np.pi, np.pi + 0.001, 2, clear + 1.0)[0]
    for sign in (1, -1):
        loop = [back, back + (sign * 4, -1.0, 1.5), back + (sign * 5.5, -0.8, -0.5), back + (sign * 2.5, -0.9, -1.2), back]
        tail = [back, back + (sign * 1.8, -1.0, -4), back + (sign * 3.2, -0.6, -13)]
        for path, name in ((loop, 'bow'), (tail, 'tail')):
            g.add(tube(body, resample(np.array(path), 16), 1.0, [near_anchor(body, back)] * 16, 'main', f'{name}{sign}', 8,
                       [(0, -1, 0)] * 16, 0.2))
    if bib:
        # the strap: up from the bib, over the shoulders and behind the neck
        corners = [grid[0, -3], grid[0, 2]]
        path = [corners[0]]
        for angle in np.linspace(0.75, 2 * np.pi - 0.75, 30):
            x, y_ = np.sin(angle) * 8.0 * small, neck[1] + 0.6 + np.cos(angle) * 8.0
            hit = body.tree.ray_cast(Vector((x, y_, neck[2] + 6)), Vector((0, 0, -1)), 60)
            # behind the neck the ray can miss the shoulders and hit something far below
            z = np.clip(hit[0][2] if hit[0] else neck[2], neck[2] - 4, neck[2] + 3.5)
            path.append(np.array([x, y_, z + 1.3]))
        path.append(corners[1])
        path = resample(np.array(path), 48)
        ups = []
        for i, p in enumerate(path):
            nearest = body.tree.find_nearest(Vector(p))
            ups.append(unit(p - np.array(nearest[0])))
            if np.linalg.norm(p - np.array(nearest[0])) < 1.4:
                path[i] = np.array(nearest[0]) + ups[-1] * 1.4
        g.add(tube(body, path, 1.1, [near_anchor(body, p) for p in path], 'main', 'strap', 8, ups, 0.2))
        # one pocket across the front
        pocket = patch(cloth, lambda q: np.maximum.reduce([np.abs(q[:, 0]) - 15 * small, q[:, 2] - waist + 6, waist - 24 - q[:, 2]]),
                       0.25, 'main', 'upper', 'pocket')
        g.add(pocket, rim=0.4, thickness=0.2)
        g.lines.append((np.array([grid[j, columns // 2] for j in range(rows_count) if waist - 24 < heights[j] < waist - 6]), 'double'))

    def folds(p, fine=True):
        z = p[:, 2]
        out = 0.12 * noise(p, 6, 43) + (0.06 * noise(p, 2, 44) if fine else 0)
        # sharp creases from having lain folded in a drawer
        out += 0.12 * bump(p[:, 0] - 6, 0.6) - 0.1 * bump(p[:, 0] + 7, 0.6) + 0.09 * bump(z - waist + 30, 0.6)
        out += 0.2 * bump(z - waist, 4) * np.sin(p[:, 0] * 1.6 + 2 * noise(p, 4, 45))
        return out

    g.folds = folds
    g.wear = lambda p: np.clip((0.5 * bump(p[:, 2] - waist + 20, 14) + 0.3 * bump(p[:, 2] - bottom, 5)) * (0.5 + noise(p, 4, 46)), 0, 1)
    return g


# ---------------------------------------------------------------- hats

def dome(body, spec):
    """The skin of the head above a rim, smoothed into the shape of a hat"""
    eye = body.height - spec.get('eye_down', 11.6)
    cloth = take(body, ['torso', 'arm_l', 'arm_r', 'hand_l', 'hand_r', 'leg_l', 'leg_r', 'foot_l', 'foot_r'], 0.5)
    centre_y = body.bone['head'][1] + 1.0
    p = cloth.points

    def rim(q):
        angle = np.arctan2(q[:, 0], q[:, 1] - centre_y)
        t = (1 - np.cos(angle)) / 2
        return eye + spec.get('front', 5.5) * (1 - t) + spec.get('back', -0.5) * t + spec.get('side', 0.3) * np.sin(angle) ** 2

    cloth.cut(rim(p) - p[:, 2])
    cloth.largest()
    cloth.offset(spec.get('thick', 0.8), 0.9)
    hull_radius(cloth, (0, centre_y), np.ones(len(cloth.points), bool), 2.0, 0.9)
    cloth.settle(spec.get('gap', 0.7), 24, 0.6)
    return cloth, rim, centre_y


def cylinder_piece(cloth, centre_y, material, name):
    p = cloth.points
    angle = np.arctan2(p[:, 0], p[:, 1] - centre_y)
    a = angle[cloth.triangles]
    middle = np.arctan2(np.sin(a).sum(1), np.cos(a).sum(1))
    a = middle[:, None] + np.angle(np.exp(1j * (a - middle[:, None])))
    uv = np.stack([a * 9.0, -p[:, 2][cloth.triangles]], 2)
    return Piece(cloth, material, uv, np.array([name] * len(cloth.triangles), dtype=object))


def beanie(body, spec):
    g = Garment(body)
    g.hat = 'cap'
    cloth, rim, centre_y = dome(body, spec)
    # knitted cloth stands a little above the crown and slumps to the back
    p = cloth.points
    top = p[:, 2].max()
    crown = step(top - 7, top, p[:, 2])
    p[:, 2] += spec.get('slack', 1.8) * crown
    p[:, 1] -= spec.get('slack', 1.8) * 0.8 * crown
    g.add(cylinder_piece(cloth, centre_y, 'main', 'hat'), rim=1.0, thickness=0.4)
    cuff = patch(cloth, lambda q: q[:, 2] - rim(q) - spec.get('cuff', 4.5), 0.45, 'main')
    part = cylinder_piece(cuff.cloth, centre_y, 'second', 'cuff')
    part.over = 0.45
    g.add(part, rim=0.8, thickness=0.45)

    def folds(points, fine=True):
        return 0.14 * noise(points, 3.5, 51) + (0.05 * noise(points, 1.2, 52) if fine else 0)

    g.folds = folds
    g.wear = lambda points: np.clip(noise(points, 3, 53) * 0.4, 0, 1)
    return g


def cap(body, spec):
    g = Garment(body)
    g.hat = 'cap'
    cloth, rim, centre_y = dome(body, spec)
    main = cylinder_piece(cloth, centre_y, 'main', 'hat')
    g.add(main, rim=1.2, thickness=0.25)
    tree = tree_of(cloth)
    top = cloth.points[:, 2].max()
    # the seams of the six parts of the crown, and the button where they meet
    for k in range(6):
        angle = k / 6 * 2 * np.pi
        direction = np.array([np.sin(angle), np.cos(angle), 0])
        line = []
        for up in np.linspace(0.02, 1.45, 24):
            d = direction * np.cos(up) + np.array([0, 0, np.sin(up)])
            centre = np.array([0, centre_y, top - 9])
            hit = surface_point(tree, centre + d * 40, -d)
            if hit:
                line.append(hit[0])
        g.lines.append((np.array(line), 'double'))
    hit = surface_point(tree, (0, centre_y, top + 20), (0, 0, -1))
    g.add(disc(body, hit[0], (0, 0, 1), 0.9, 0.55, nearest_anchor(cloth, hit[0]), 'main', 'knob'))
    # the visor: forwards from the rim, slightly down and bent to the sides
    count, depth = 25, 6
    angles = np.linspace(-0.92, 0.92, count)
    base = []
    for angle in angles:
        direction = np.array([np.sin(angle), np.cos(angle), 0])
        z = rim(np.array([[direction[0] * 10, centre_y + direction[1] * 10, 0]]))[0] + 0.5
        hit = surface_point(tree, np.array([0, centre_y, z]) + direction * 40, -direction)
        base.append(hit[0] if hit else np.array([0, centre_y, z]) + direction * 11)
    base = np.array(base)
    anchor = [nearest_anchor(cloth, q) for q in base]
    long = spec.get('visor', 7.0)
    reach = long * np.cos(np.linspace(-1.5, 1.5, count)) ** 0.5
    for thick, name in ((0.0, 'visor'), (-0.45, 'under')):
        rows = []
        for j in range(depth):
            v = j / (depth - 1)
            row = base.copy()
            row[:, 1] += reach * v
            row[:, 0] *= 1 + 0.06 * v
            row[:, 2] += thick - 1.6 * v - 1.1 * (angles / 0.92) ** 2 * v
            rows.append(row)
        sheet = strip(body, rows, anchor, 'main' if name == 'visor' else 'second', name)
        g.add(sheet)
    edge = rows[-1] + (0, 0, 0.22)
    path = np.concatenate([[base[0]], edge, [base[-1]]])
    path = resample(path, 50)
    g.add(tube(body, path, 0.3, [nearest_anchor(cloth, q) for q in path], 'main', 'lip', 6))
    g.folds = lambda points, fine=True: 0.08 * noise(points, 3, 54) + (0.03 * noise(points, 1, 55) if fine else 0)
    g.wear = lambda points: np.clip((0.3 + noise(points, 2.5, 56)) * (0.3 + step(8, 14, points[:, 1])), 0, 1)
    return g


def felt(body, spec):
    """A felt hat: a dented crown, a brim and a twisted cord"""
    g = Garment(body)
    g.hat = 'brim'
    cloth, rim, centre_y = dome(body, spec)
    p = cloth.points
    low = rim(p)
    top = p[:, 2].max()
    # the crown stands tall, narrows upwards and has a crease from front to back
    rise = np.clip((p[:, 2] - low) / (top - low), 0, 1)
    p[:, 2] = low + rise * (top - low + spec.get('tall', 3.5))
    p[:, 0] *= 1 - 0.12 * step(0.35, 1.0, rise)
    p[:, 2] -= spec.get('dent', 2.6) * step(0.75, 1.0, rise) * bump(p[:, 0], 3.5)
    cloth.smooth(2, 0.4)
    g.add(cylinder_piece(cloth, centre_y, 'main', 'hat'), rim=0.6, thickness=0.25)
    tree = tree_of(cloth)
    count = 73
    angles = np.linspace(-np.pi, np.pi, count)
    base = []
    for angle in angles:
        direction = np.array([np.sin(angle), np.cos(angle), 0])
        z = rim(np.array([[direction[0] * 10, centre_y + direction[1] * 10, 0]]))[0] + 0.7
        hit = surface_point(tree, np.array([0, centre_y, z]) + direction * 40, -direction)
        base.append(hit[0] if hit else np.array([0, centre_y, z]) + direction * 11)
    base = np.array(base)
    anchors = [nearest_anchor(cloth, q) for q in base]
    out = unit((base - (0, centre_y, 0)) * (1, 1, 0))
    wide = spec.get('brim', 4.6)
    # turned up at the sides and the back, down in front
    front = bump(angles, 1.0)
    rows = [base + out * wide * v + np.array([0, 0, 1]) * (v ** 2 * (1.6 * (1 - front) - 1.0 * front))[:, None]
            for v in np.linspace(0, 1, 5)]
    g.add(strip(body, rows, anchors, 'main', 'brim'), rim=0.4, thickness=0.3)
    g.add(tube(body, rows[-1], 0.22, anchors, 'main', 'binding', 6, out))
    for k, offset in enumerate((0.0, np.pi)):
        wave = np.linspace(0, 2 * np.pi * 22, count) + offset
        path = base + out * (0.45 + 0.22 * np.sin(wave))[:, None] + np.array([0, 0, 1]) * (1.0 + 0.3 * np.cos(wave))[:, None]
        g.add(tube(body, path, 0.3, anchors, 'second', f'cord{k}', 6, out))
    g.folds = lambda points, fine=True: 0.1 * noise(points, 4, 57) + (0.03 * noise(points, 1, 58) if fine else 0)
    g.wear = lambda points: np.clip(noise(points, 3, 59) * 0.5, 0, 1)
    return g


KINDS = {'apron': apron, 'beanie': beanie, 'cap': cap, 'felt': felt}
