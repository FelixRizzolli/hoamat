"""Bumpers, arch extensions, stripes, grille, mirrors and other exterior parts."""
import math

from mathutils import Matrix, Vector

import body as shell
import dims
import panels
from cut import rounded
from util import add_object, box, frame, recalc_normals, revolve, round_profile, spline, sweep, text

# Plan view of the bumper centre lines, from the middle to the end on the arch.
FRONT_BUMPER = [(1.8250, 0.0), (1.8235, 0.35), (1.816, 0.60), (1.796, 0.713), (1.748, 0.756), (1.690, 0.766)]
REAR_BUMPER = [(-1.8250, 0.0), (-1.824, 0.35), (-1.819, 0.60), (-1.799, 0.700), (-1.744, 0.738),
               (-1.640, 0.756)]
BUMPER_Z, REAR_BUMPER_Z, BUMPER_DEPTH, BUMPER_HEIGHT = 0.482, 0.428, 0.075, 0.104


def both_sides(half):
    return [(x, -y) for x, y in reversed(half[1:])] + half


def front_bumper_x(y):
    """Front face of the front bumper at a given y."""
    pts = spline(FRONT_BUMPER, 12)
    for p, q in zip(pts, pts[1:]):
        if y <= q.y:
            return p.x + (q.x - p.x) * (y - p.y) / (q.y - p.y) + BUMPER_DEPTH / 2
    return pts[-1].x


def bumpers(materials):
    """Black beams with a pressed step along top and bottom and square end caps."""
    out = []
    d, h = BUMPER_DEPTH / 2, BUMPER_HEIGHT / 2
    beam = [(-d, -h), (d - 0.014, -h), (d - 0.008, -h + 0.005), (d - 0.007, -h + 0.018), (d, -h + 0.024),
            (d, h - 0.024), (d - 0.007, h - 0.018), (d - 0.008, h - 0.005), (d - 0.014, h), (-d, h)]
    for name, half, z in (('BumperFront', FRONT_BUMPER, BUMPER_Z), ('BumperRear', REAR_BUMPER, REAR_BUMPER_Z)):
        face = 1 if z == BUMPER_Z else -1
        path = spline([(x, y, z) for x, y in both_sides(half)], 6)
        out.append(sweep(name, path, [(face * u, v) for u, v in beam], materials['Plastic']))
        for sign in (1, -1):
            end = [p for p in path if sign * p.y > half[-3][1] - 0.005]
            cap = round_profile(BUMPER_DEPTH + 0.003, BUMPER_HEIGHT + 0.004, 0.010)
            out.append(sweep(name + 'Cap', end, cap, materials['Plastic']))
        for y in (-0.50, 0.50):
            x = front_bumper_x(abs(y)) if face > 0 else -front_bumper_x(abs(y))
            out.append(revolve('BumperBolt', [(0.007, 0.0), (0.006, face * 0.0022), (0.0, face * 0.0028)],
                               materials['Trim'], 12, (x - face * 0.001, y, z), 'x'))
    return out + chin_spoiler(materials)


def chin_spoiler(materials):
    """Leans forward from the valance; its lower edge sweeps up to the ends. Two halves with a joint."""
    # from arch to arch: a low lip at the sides that grows into the spoiler round the corner
    upper = [(1.478, 0.752, 0.268), (1.560, 0.748, 0.270), (1.625, 0.726, 0.284), (1.672, 0.672, 0.302), (1.698, 0.590, 0.314), (1.710, 0.500, 0.317),
             (1.716, 0.280, 0.316), (1.717, 0.0012, 0.315)]
    lower = [(1.480, 0.758, 0.238), (1.566, 0.752, 0.226), (1.640, 0.730, 0.212), (1.696, 0.680, 0.200), (1.732, 0.600, 0.191), (1.748, 0.508, 0.185),
             (1.758, 0.280, 0.180), (1.760, 0.0012, 0.179)]
    rows, thick, out = (0.0, 0.12, 0.35, 0.65, 0.92, 1.0), 0.006, []
    edges = spline(upper, 6), spline(lower, 6)
    for sign in (1, -1):
        grid = []
        for p, q in zip(*edges):
            line = [p.lerp(q, t) - Vector((0.010 * math.sin(math.pi * t), 0, 0)) for t in rows]
            grid.append([Vector((c.x, sign * c.y, c.z)) for c in line])
        n, m = len(grid), len(rows)
        verts = [c for line in grid for c in line]
        for i in range(n):
            for k in range(m):
                along = grid[min(i + 1, n - 1)][k] - grid[max(i - 1, 0)][k]
                down = grid[i][min(k + 1, m - 1)] - grid[i][max(k - 1, 0)]
                normal = along.cross(down).normalized()
                verts.append(grid[i][k] - (normal if normal.x > 0 else -normal) * thick)
        faces = []
        for i in range(n - 1):
            for k in range(m - 1):
                a, b = i * m + k, (i + 1) * m + k
                faces += [(a, b, b + 1, a + 1), (n * m + a, n * m + a + 1, n * m + b + 1, n * m + b)]
        border = ([i * m for i in range(n)] + [(n - 1) * m + k for k in range(1, m)]
                  + [i * m + m - 1 for i in range(n - 2, -1, -1)] + [k for k in range(m - 2, 0, -1)])
        faces += [(a, b, n * m + b, n * m + a) for a, b in zip(border, border[1:] + border[:1])]
        out.append(add_object('ChinSpoiler', verts, faces, materials['Trim']))
        recalc_normals(out[-1])
    return out


def arch_flares(materials, surface):
    """Black plastic extensions around the wheel arches."""
    out = []
    r_in = shell.ARCH_RADIUS - 0.010
    for axle, _, _ in shell.ARCHES:
        for sign in (1, -1):
            centres = [(axle - r_in, z, -1.0, 0.0) for z in (0.250, 0.280)]
            for i in range(97):
                a = math.radians(180 - i * 180 / 96)
                centres.append((axle + r_in * math.cos(a), dims.AXLE_HEIGHT + r_in * math.sin(a),
                                math.cos(a), math.sin(a)))
            centres += [(axle + r_in, z, 1.0, 0.0) for z in (0.280, 0.250)]
            verts, faces = [], []
            for x, z, dx, dz in centres:
                # The front foot is broader, down to the valance.
                width = 0.050 + (0.036 * min(1, max(0, (0.50 - z) / 0.22)) if axle > 0 and dx > 0 else 0)
                xo, zo = x + dx * width, z + dz * width
                skin = surface.side(xo + dx * 0.006, zo + dz * 0.006, sign)
                skin_y = abs(skin.y) if skin else shell.side_y(zo) * shell.taper(xo)
                edge = min(skin_y + 0.016, dims.WIDTH / 2)
                verts += [(x, sign * (skin_y - 0.040), z), (x, sign * edge, z),
                          (x + dx * width * 0.65, sign * (edge - 0.001), z + dz * width * 0.65),
                          (xo, sign * (skin_y + 0.004), zo), (xo, sign * (skin_y - 0.012), zo)]
            for i in range(len(centres) - 1):
                for k in range(4):
                    a = i * 5 + k
                    faces.append((a, a + 1, a + 6, a + 5))
            flare = add_object('Flare', verts, faces, materials['Plastic'], sharp_angle=50)
            recalc_normals(flare)
            out.append(flare)
    return out


def bead(name, surface, points, width, height, material, sign):
    """A raised strip lying on the body side along (x, z) points."""
    path = []
    for x, z in points:
        hit = surface.side(x, z, sign)
        if hit:
            path.append(hit)
    return sweep(name, path, round_profile(height * 2, width, min(height, width / 2) * 0.8, 2), material)


def line(a, b, n=40):
    return [(a[0] + (b[0] - a[0]) * i / n, a[1] + (b[1] - a[1]) * i / n) for i in range(n + 1)]


def side_trim(materials, surface):
    out = []
    arch = shell.ARCH_RADIUS + 0.035
    front, rear = dims.FRONT_AXLE - arch, dims.REAR_AXLE + arch
    for sign in (1, -1):
        for a, b in (((1.745, 0.727), (0.674, 0.732)), ((0.668, 0.732), (-0.4965, 0.734)),
                     ((-0.5035, 0.734), (-1.765, 0.730))):
            out.append(bead('WaistLine', surface, line(a, b), 0.010, 0.0030, materials['Trim'], sign))
        out.append(bead('SillTrim', surface, line((front, 0.302), (rear, 0.302), 60), 0.013, 0.004,
                        materials['Trim'], sign))
    tail = [surface.front(-0.712 + 1.424 * i / 40, 0.735, -1) for i in range(41)]
    out.append(sweep('TailLine', tail, round_profile(0.008, 0.010, 0.003, 2), materials['Trim']))
    return out


WINDOW_SEAL = [(-0.0035, -0.001), (-0.0030, 0.0030), (0.0010, 0.0050), (0.0060, 0.0042), (0.0110, 0.0005),
               (0.0120, -0.0060), (0.0040, -0.0085), (-0.0010, -0.0085)]
DOOR_SEAL = [(-0.0010, -0.001), (-0.0008, 0.0015), (0.0030, 0.0022), (0.0090, 0.0005), (0.0125, -0.0050),
             (0.0125, -0.0095), (0.0020, -0.0100), (-0.0008, -0.0090)]


def seals(materials, loops):
    """Rubber round every pane, following the cut openings."""
    out = []
    for name in ('door', 'quarter', 'screen', 'hatch'):
        for loop in loops[name]:
            out.append(frame('Seal', loop, DOOR_SEAL if name == 'door' else WINDOW_SEAL, materials['Rubber']))
            if name in ('door', 'screen'):      # inside: a dark lip over the painted edge of the opening
                wide = -0.030 if name == 'screen' else -0.010
                back = -0.0200 if name == 'screen' else -0.0235
                out.append(frame('Garnish', loop, [(0.0095, -0.0088), (0.0095, back + 0.003), (0.0065, back), (wide, back), (wide, back + 0.004), (0.0, -0.0088)], materials['Rubber']))
    return out


def clear_of_lamps(path, radius):
    """Pieces of a path across the nose that the headlamps leave free."""
    runs, run = [], []
    for p in path:
        if math.hypot(abs(p.y) - panels.LAMP_Y, p.z - panels.LAMP_Z) < radius:
            if len(run) > 1:
                runs.append(run)
            run = []
        else:
            run.append(p)
    if len(run) > 1:
        runs.append(run)
    return runs


def grille(materials, surface):
    out = [box('GrilleBack', (1.725, 0, 0.648), (0.012, 1.46, 0.190), materials['Interior'], 0)]
    # Red frame, seated in the mouth of the opening.
    corners = rounded([(-0.716, 0.573, 0.012), (0.716, 0.573, 0.012), (0.716, 0.733, 0.012), (-0.716, 0.733, 0.012)], 4)
    path = []
    for (y0, z0), (y1, z1) in zip(corners, corners[1:] + corners[:1]):
        n = max(1, round(math.hypot(y1 - y0, z1 - z0) / 0.008))
        for i in range(n):
            y, z = y0 + (y1 - y0) * i / n, z0 + (z1 - z0) * i / n
            hit = surface.front(y, z)
            path.append(hit + Vector((-0.001, 0, 0)))
    for run in clear_of_lamps(path, 0.1015):
        out.append(sweep('GrilleFrame', run, round_profile(0.009, 0.012, 0.003, 2), materials['Red'], (1, 0, 0)))
    count = 13
    for i in range(count):
        z = 0.5865 + i * (0.7205 - 0.5865) / (count - 1)
        slat = []
        for k in range(119):
            y = -0.708 + 1.416 * k / 118
            slat.append(surface.front(y, z) + Vector((-0.016, 0, 0)))
        for run in clear_of_lamps(slat, 0.106):
            run = run[::9] + ([run[-1]] if (len(run) - 1) % 9 else [])
            out.append(sweep('Slat', run, [(-0.012, -0.0022), (0.009, -0.0016), (0.0105, 0.0), (0.009, 0.0016),
                                           (-0.012, 0.0022)], materials['Plastic'], caps=False))
    for i in range(-5, 6):
        y = i * 0.098
        hit = surface.front(y, 0.65)
        out.append(box('SlatPost', (hit.x - 0.020, y, 0.653), (0.014, 0.0045, 0.150), materials['Plastic'], 0))
    return out


SLAB, SANS, BOLD, ITALIC = 'rockb.ttf', 'segoeui.ttf', 'segoeuib.ttf', 'ariblk.ttf'
FRONT_FACE = (math.pi / 2, 0, math.pi / 2)
BACK_FACE = (math.pi / 2, 0, -math.pi / 2)


def badges(materials, surface):
    z, r = 0.6535, 0.052
    x = surface.front(0, z).x - 0.003
    dark = materials['Plastic']
    out = [revolve('EmblemRing', [(r, -0.012), (r, 0.003), (r - 0.002, 0.005), (r - 0.007, 0.005), (r - 0.009, 0.003),
                                  (r - 0.009, -0.012)], dark, 48, (x, 0, z), 'x')]
    for stroke in ([(-0.0185, 0.0425), (0.0, 0.0045), (0.0185, 0.0425)],
                   [(-0.0400, 0.0235), (-0.0195, -0.0410), (0.0, -0.0020), (0.0195, -0.0410), (0.0400, 0.0235)]):
        out.append(sweep('EmblemLetter', [(x, y, z + dz) for y, dz in stroke],
                         round_profile(0.0085, 0.010, 0.002), dark, (1, 0, 0)))
    y = 0.318
    hit = surface.front(y, 0.645)
    out.append(box('GtiPlate', (hit.x - 0.003, y, 0.645), (0.005, 0.132, 0.060), dark, 0.0015))
    out.append(text('GTI', 'GTI', (hit.x + 0.0005, y, 0.645), 0.058, materials['Chrome'], FRONT_FACE, 0.0025, SLAB,
                    0.108))

    def plate(y0, y1, z, height):
        hit = surface.front((y0 + y1) / 2, z, -1)
        a, b = surface.front(y0, z, -1), surface.front(y1, z, -1)
        turn = math.atan2(b.x - a.x, y1 - y0)
        out.append(box('NamePlate', (hit.x - 0.0015, hit.y, z), (0.005, abs(y1 - y0), height), dark, 0.0012,
                       (0, 0, -turn)))
        return hit.x - 0.0045, (math.pi / 2, 0, -math.pi / 2 - turn)
    px, rotation = plate(0.468, 0.673, 0.777, 0.027)
    out.append(text('Volkswagen', 'VOLKSWAGEN', (px, 0.5705, 0.777), 0.026, materials['Chrome'], rotation, 0.0008,
                    SLAB, 0.190))
    px, rotation = plate(-0.588, -0.456, 0.779, 0.030)
    out.append(text('Golf', 'GOLF', (px, -0.522, 0.779), 0.028, materials['Chrome'], rotation, 0.0008, ITALIC,
                    0.116, 0.3))
    px, rotation = plate(-0.676, -0.584, 0.772, 0.042)
    out.append(text('GtiRear', 'GTI', (px, -0.630, 0.772), 0.036, materials['Chrome'], rotation, 0.0008, SLAB, 0.080))
    # black Italian plates of the seventies: orange province, white invented number
    for x, z, face, rotation, w, h in ((1.8605, 0.352, 1, FRONT_FACE, 0.262, 0.058), (PLATE_REAR_X - 0.0045, 0.622, -1, BACK_FACE, 0.336, 0.109)):
        size = h * 0.98
        out.append(text('PlateBold', 'BZ', (x, face * -w * 0.345, z), size, materials['PlateOrange'], rotation, 0.0006, BOLD, w * 0.20))
        out.append(text('PlateLight', '276508', (x, face * w * 0.130, z), size, materials['PlateWhite'], rotation, 0.0006, BOLD, w * 0.62))
    return out


PLATE_REAR_X = -1.8180


def side_frame(surface, x, z, sign):
    """Point on the flank with an upright pair of axes on the panel."""
    p = surface.side(x, z, sign)
    ahead, above = surface.side(x + 0.03, z, sign), surface.side(x, z + 0.03, sign)
    u = (ahead - p).normalized()
    n = u.cross(above - p).normalized()
    if n.y * sign < 0:
        n = -n
    v = n.cross(u) if n.cross(u).z > 0 else u.cross(n)
    return p, Matrix((u, v, n)).transposed().to_4x4()


def place(obj, origin, matrix, offset=(0, 0, 0)):
    """Move a part modelled at the origin (x along, y up, z outwards) onto the panel."""
    obj.data.transform(Matrix.Translation(origin) @ matrix @ Matrix.Translation(offset))
    recalc_normals(obj)
    return obj


def fuel_cap(materials, surface):
    """Black cap with six finger notches, sunk into its bowl."""
    p, m = side_frame(surface, panels.FUEL_CAP[0], panels.FUEL_CAP[1], -1)
    rings = [(0.0400, -0.022), (0.0400, -0.003), (0.0385, 0.0005), (0.0350, 0.0020), (0.0300, 0.0025),
             (0.0145, 0.0025), (0.0135, 0.0060), (0.0110, 0.0068)]
    steps = 96
    verts, faces = [], []
    for i in range(steps):
        a = 2 * math.pi * i / steps
        notch = max(0.0, math.cos(6 * a) - 0.62) / 0.38
        for r, h in rings:
            q = r - (0.0085 * min(1, notch * 1.6) if r > 0.028 else 0)
            verts.append((q * math.cos(a), q * math.sin(a), h))
    k = len(rings)
    for i in range(steps):
        j = (i + 1) % steps
        faces += [(i * k + s, j * k + s, j * k + s + 1, i * k + s + 1) for s in range(k - 1)]
    faces.append(tuple(i * k + k - 1 for i in range(steps)))
    cap = place(add_object('FuelCap', verts, faces, materials['Plastic'], sharp_angle=35), p, m)
    bowl = revolve('FuelBowl', [(0.0490, -0.0012), (0.0478, 0.0004), (0.0462, 0.0002), (0.0448, -0.0014), (0.0440, -0.004),
                                (0.0435, -0.020), (0.0, -0.021)], materials['Paint'], 72)
    lock = revolve('FuelLock', [(0.0070, 0.0060), (0.0068, 0.0080), (0.0, 0.0082)], materials['Chrome'], 20)
    lock.data.transform(Matrix.Rotation(math.pi / 2, 4, 'X'))
    if max(v.co.z for v in lock.data.vertices) <= 0:
        lock.data.transform(Matrix.Scale(-1, 4, (0, 0, 1)))
    # Turned the same way as the lock: the axis of the profile becomes the outward axis.
    bowl.data.transform(Matrix(((1, 0, 0, 0), (0, 0, 1, 0), (0, 1, 0, 0), (0, 0, 0, 1))))
    for v in bowl.data.vertices:    # follow the slight curve of the panel at the lip
        if v.co.z > -0.003:
            q = p + (m @ Vector((v.co.x, v.co.y, 0)))
            v.co.z += (surface.side(q.x, q.z, -1).y - q.y) * -1
    return [cap, place(bowl, p, m), place(lock, p, m)]


def door_handle(materials, surface, sign):
    """Chrome bar on two black feet, lock in the rear one."""
    p, m = side_frame(surface, -0.330, 0.822, sign)
    out = [place(box('Handle', (0, 0, 0), (0.160, 0.019, 0.009), materials['Chrome'], 0.0035), p, m, (0.008, 0, 0.0065)),
           place(box('HandleFront', (0, 0, 0), (0.030, 0.023, 0.024), materials['Plastic'], 0.005), p, m,
                 (0.100, 0, -0.0005)),
           place(box('HandleRear', (0, 0, 0), (0.048, 0.025, 0.024), materials['Plastic'], 0.005), p, m,
                 (-0.092, 0, 0.0))]
    lock = revolve('HandleLock', [(0.0095, 0.009), (0.0090, 0.0130), (0.0, 0.0135)], materials['Chrome'], 24)
    lock.data.transform(Matrix.Rotation(math.pi / 2, 4, 'X'))
    if max(v.co.z for v in lock.data.vertices) <= 0:
        lock.data.transform(Matrix.Scale(-1, 4, (0, 0, 1)))
    out.append(place(lock, p, m, (-0.094, 0, 0)))
    return out


def mirror(materials, sign):
    """Plastic door mirror on a short foot in the window corner."""
    housing = []
    for x, w, h in ((0.384, 0.040, 0.030), (0.378, 0.100, 0.066), (0.360, 0.142, 0.092), (0.318, 0.156, 0.102),
                    (0.312, 0.156, 0.102), (0.314, 0.144, 0.090), (0.322, 0.140, 0.086)):
        housing.append([(x, u, v) for u, v in round_profile(w, h, min(w, h) * 0.22, 5)])
    k = len(housing[0])
    verts = [Vector((x, sign * (0.868 + y), 0.990 + z)) for ring in housing for x, y, z in ring]
    faces = [(i * k + j, i * k + (j + 1) % k, (i + 1) * k + (j + 1) % k, (i + 1) * k + j)
             for i in range(len(housing) - 1) for j in range(k)] + [tuple(range(k))]
    body = add_object('Mirror', verts, faces, materials['Plastic'], sharp_angle=50)
    recalc_normals(body)
    glass = box('MirrorGlass', (0.323, sign * 0.868, 0.990), (0.003, 0.142, 0.088), materials['Mirror'], 0.001)
    foot = sweep('MirrorFoot', [(0.352, sign * 0.765, 0.925), (0.352, sign * 0.795, 0.930),
                                (0.350, sign * 0.822, 0.952)], round_profile(0.034, 0.024, 0.008), materials['Plastic'],
                 (1, 0, 0))
    return [body, glass, foot]


def details(materials, surface, glazing, antenna_tip):
    out = []
    side_glass, hatch_glass = glazing
    # Number plates.
    out.append(box('PlateFront', (1.8565, 0, 0.352), (0.006, 0.262, 0.058), materials['PlateBlack'], 0.0025))
    for y in (-0.12, 0.12):
        out.append(box('PlateStrap', (1.842, y, 0.415), (0.022, 0.022, 0.030), materials['Trim'], 0.002))
    out.append(box('PlateFrame', (PLATE_REAR_X + 0.003, 0, 0.622), (0.010, 0.356, 0.126), materials['Trim'], 0.004))
    out.append(box('PlateRear', (PLATE_REAR_X - 0.002, 0, 0.622), (0.004, 0.336, 0.109), materials['PlateBlack'], 0.0015))
    for y in (0.135, -0.135):
        out.append(box('PlateLamp', (-1.812, y, 0.716), (0.030, 0.060, 0.014), materials['Trim'], 0.004))
        out.append(box('PlateLampLens', (-1.814, y, 0.708), (0.022, 0.046, 0.005), materials['Plate'], 0.002))
    out += fuel_cap(materials, surface)
    for sign in (1, -1):
        out += mirror(materials, sign) + door_handle(materials, surface, sign)
        # Quarter light divider in the door window.
        path = [side_glass.side(0.287 - 0.077 * i / 40, 0.908 + 0.400 * i / 40, sign) for i in range(41)]
        path = [p for p in path if p]
        out.append(sweep('Divider', path, round_profile(0.016, 0.018, 0.004, 2), materials['Rubber'], (0, sign, 0)))
        # Gutter from the foot of the windscreen pillar over the roof edge.
        rail = []
        low, high = Vector(shell.BELT[4]), Vector(shell.ROOF_EDGE[0])
        for i in range(1, 13):
            q = low.lerp(high, i / 13)
            rail.append(Vector((q.x + 0.004, sign * q.y, q.z)))
        rail += [Vector((x, sign * y, z)) for x, y, z in spline(shell.ROOF_EDGE, 5)]
        rail = [surface.nearest(p) for p in rail]
        rail = [p + n * 0.002 for p, n in rail]
        out.append(sweep('DripRail', rail, round_profile(0.013, 0.007, 0.003, 2), materials['Paint'], (0, 0, 1)))
        dark = [p + Vector((0, sign * 0.002, -0.0055)) for p in rail[1:]]
        out.append(sweep('DripRailShadow', dark, round_profile(0.008, 0.004, 0.0015, 1), materials['Rubber'], (0, 0, 1)))
    # Aerial.
    base = surface.top(0.800, 0.690) or Vector((0.800, 0.690, 0.920))
    tip = Vector(antenna_tip)
    out.append(revolve('AerialFoot', [(0.015, -0.006), (0.014, 0.006), (0.008, 0.016), (0.006, 0.030), (0.0, 0.031)],
                       materials['Plastic'], 20, (0, 0, 0)))
    out[-1].data.transform(Matrix.Translation(base) @ Matrix.Rotation(math.pi / 2, 4, 'X'))
    if sum(v.co.z for v in out[-1].data.vertices) / len(out[-1].data.vertices) < base.z:
        out[-1].data.transform(Matrix.Translation(base) @ Matrix.Scale(-1, 4, (0, 0, 1)) @ Matrix.Translation(-base))
        recalc_normals(out[-1])
    out.append(sweep('Aerial', [base, base.lerp(tip, 0.4), tip], round_profile(0.0045, 0.0045, 0.002, 2),
                     materials['Chrome'], (1, 0, 0)))
    out += heater_wires(materials, hatch_glass) + wipers(materials, surface, hatch_glass) + air_intake(materials, surface)
    # Hollow tail pipe with its silencer.
    pipe = [(0.0215, 0.0), (0.0215, 0.330), (0.0195, 0.331), (0.0190, 0.329), (0.0190, 0.20), (0.0, 0.20)]
    tail = revolve('Exhaust', pipe, materials['Rim'], 28)
    turn = Vector((-1, 0.10, -0.05)).to_track_quat('Y', 'Z').to_matrix().to_4x4()
    tail.data.transform(Matrix.Translation((-1.500, 0.505, 0.245)) @ turn)
    out.append(tail)
    out.append(revolve('Silencer', [(0.0, -1.560), (0.060, -1.555), (0.070, -1.540), (0.070, -1.310), (0.060, -1.295),
                                    (0.0, -1.290)], materials['Rim'], 32, (0, 0.40, 0.262), 'x'))
    # Tailgate lock.
    lock = surface.front(0.0, 0.812, -1)
    out.append(revolve('Lock', [(0.0260, 0.004), (0.0250, -0.006), (0.0215, -0.0105), (0.0120, -0.0115),
                                (0.0110, -0.0095), (0.0, -0.0095)], materials['Plastic'], 32, lock, 'x'))
    # Red fog lamp under the rear bumper: a bowed lens with round corners and upright flutes, held by two screws.
    out.append(box('RearFogBody', (-1.788, 0.440, 0.312), (0.044, 0.134, 0.080), materials['Plastic'], 0.012))
    columns, rows, verts = 36, 14, []
    for i in range(columns + 1):
        for k in range(rows + 1):
            u, v = 2 * i / columns - 1, 2 * k / rows - 1
            far = max(abs(u), abs(v))
            round_ = far / max((abs(u) ** 7 + abs(v) ** 7) ** (1 / 7), 1e-6)
            edge = 0.014 if far > 0.999 else 0.0
            flute = 0.0011 * (i % 2) + 0.0005 * (k % 2) if abs(u) < 0.80 and abs(v) < 0.86 else 0.0
            verts.append(Vector((-1.8135 - 0.0095 * (1 - far ** 4) - flute + edge, 0.440 + u * round_ * 0.071 * (1 - 0.035 * v * v), 0.312 + v * round_ * 0.0435 * (1 - 0.06 * u * u))))
    step = rows + 1
    out.append(add_object('RearFogLens', verts, [(i * step + k, i * step + k + 1, (i + 1) * step + k + 1, (i + 1) * step + k) for i in range(columns) for k in range(rows)],
                          materials['LensRed'], smooth=False))
    if out[-1].data.polygons[len(out[-1].data.polygons) // 2].normal.x > 0:
        out[-1].data.flip_normals()
    for y in (0.3765, 0.5035):
        ring = [Vector((-1.8195, y + 0.0036 * math.cos(math.tau * n / 12), 0.312 + 0.0036 * math.sin(math.tau * n / 12))) for n in range(12)]
        out.append(add_object('RearFogScrew', ring + [p + Vector((0.006, 0, 0)) for p in ring] + [Vector((-1.8208, y, 0.312))],
                              [(n, (n + 1) % 12, 24) for n in range(12)] + [(n + 12, (n + 1) % 12 + 12, (n + 1) % 12, n) for n in range(12)], materials['Chrome']))
        recalc_normals(out[-1])
    out.append(box('RearFogArm', (-1.788, 0.440, 0.372), (0.026, 0.024, 0.050), materials['Trim'], 0.003))
    # Towing eyes.
    for x, y, z in ((1.735, -0.42, 0.262), (-1.760, -0.50, 0.352)):
        ring = [(x + 0.022 * math.cos(a), y, z + 0.022 * math.sin(a)) for a in
                [2 * math.pi * i / 20 for i in range(20)]]
        out.append(sweep('TowEye', ring, round_profile(0.010, 0.010, 0.004, 2), materials['Trim'], (0, 1, 0),
                         closed=True))
    return out


def heater_wires(materials, hatch_glass):
    """Fine lines on the inside of the rear window with a bus bar at each end."""
    out, ends = [], []
    inside = Vector((0.0022, 0, 0))

    def reach(z):
        y = 0.60
        while y > 0.3 and not hatch_glass.front(y, z, -1):
            y -= 0.002
        return y - 0.030
    for i in range(14):
        z = 1.270 - 0.0195 * i
        half = reach(z)
        path = [hatch_glass.front(half * (k / 8 - 1), z, -1) for k in range(17)]
        path = [p + inside for p in path if p]
        ends.append((path[0], path[-1]))
        out.append(sweep('HeaterWire', path, [(-0.0005, -0.0006), (0.0005, -0.0006), (0.0005, 0.0006), (-0.0005, 0.0006)],
                         materials['HeaterWire']))
    for k in (0, 1):
        out.append(sweep('HeaterBar', [e[k] for e in ends], [(-0.003, -0.0005), (0.003, -0.0005), (0.003, 0.0005),
                                                            (-0.003, 0.0005)], materials['HeaterWire'], (-0.74, 0, 0.67)))
    return out


def wipers(materials, surface, hatch_glass):
    out = []
    plastic, rubber = materials['Plastic'], materials['Rubber']
    up = Vector((0.62, 0, 0.78))

    def knob(p, direction):
        cap = revolve('WiperPivot', [(0.013, -0.012), (0.012, 0.010), (0.008, 0.015), (0.0, 0.016)], plastic, 20)
        cap.data.transform(Matrix.Translation(p) @ direction.to_track_quat('Y', 'Z').to_matrix().to_4x4())
        recalc_normals(cap)
        return cap
    for pivot, end in ((-0.03, -0.53), (0.43, -0.05)):
        foot = surface.nearest((0.905, pivot, 0.945))[0]
        blade = []
        for i in range(17):
            y = pivot - 0.10 + (end - 0.06 - pivot + 0.10) * i / 16
            q, n = surface.nearest((0.830 - 0.115 * y * y, y, 0.998))
            blade.append(q + n * 0.012)
        middle = blade[9]
        arm = spline([foot + up * 0.010, foot.lerp(middle, 0.25) + up * 0.024, foot.lerp(middle, 0.7) + up * 0.022,
                      middle + up * 0.010], 6)
        out.append(knob(foot, up))
        out.append(sweep('WiperArm', arm, round_profile(0.010, 0.007, 0.002, 2), plastic, tuple(up)))
        out.append(sweep('WiperBlade', blade, [(-0.0015, -0.012), (0.0015, -0.012), (0.003, 0.0), (0.004, 0.006),
                                               (-0.004, 0.006), (-0.003, 0.0)], rubber, tuple(up)))
    # Rear wiper: pivot in the black panel, parked upright at the left.
    back = Vector((-0.74, 0, 0.67))
    foot, n = surface.nearest((-1.735, 0.152, 0.912))
    foot = foot - n * 0.027

    def pane(y, z):
        return hatch_glass.front(y, z, -1)
    p1, p2 = pane(0.395, 0.965), pane(0.470, 1.215)
    if p1 and p2:
        blade = [p1.lerp(p2, i / 10) + back * 0.014 for i in range(11)]
        out.append(knob(foot + back * 0.012, back))
        knee = blade[2]
        out.append(sweep('RearWiperArm', [foot + back * 0.022, foot.lerp(knee, 0.5) + back * 0.024,
                                          knee + back * 0.012],
                         round_profile(0.010, 0.007, 0.002, 2), plastic, tuple(back)))
        out.append(sweep('RearWiperBlade', blade, round_profile(0.007, 0.018, 0.002, 2), rubber, tuple(back)))
    jet, n = surface.nearest((-1.735, 0.090, 0.912))
    out.append(box('WasherJet', jet - n * 0.020, (0.016, 0.016, 0.014), plastic, 0.005))
    return out


def air_intake(materials, surface):
    """Body-colour bars that turn the slot before the windscreen into a row of vents. Thin as sheet metal: from a flat
    angle thicker ones show only their painted sides and the vents are gone."""
    out = []
    for i in range(48):
        y = 0.0285 + (i % 24) * 0.0131
        y = y if i < 24 else -y
        x = 0.974 - 0.005 * abs(y) / 0.335
        hit = surface.nearest((x, y, surface.top(x, y).z))[0]
        out.append(box('VentBar', hit + Vector((0, 0, -0.0007)), (0.037, 0.0055, 0.0014), materials['Paint'], 0))
        # dark behind the gap, where the painted wall of the recess would show
        gap = surface.nearest((x - 0.016, y + 0.00655 * (1 if y > 0 else -1), hit.z))[0]
        out.append(box('VentBar', gap + Vector((0, 0, -0.0068)), (0.003, 0.0125, 0.0110), materials['Rubber'], 0))
    jet = surface.top(0.985, 0.0)
    out.append(box('WasherJet', jet + Vector((0, 0, 0.002)), (0.016, 0.018, 0.010), materials['Plastic'], 0.003))
    return out


def underside(materials):
    """Floor, wheel housings and brakes."""
    dark, trim = materials['Interior'], materials['Trim']
    out = [box('Floor', (0.150, 0, 0.235), (3.10, 1.04, 0.030), dark, 0),
           box('FloorRear', (-1.530, 0, 0.285), (0.28, 1.04, 0.030), dark, 0),
           box('FloorMiddle', ((dims.FRONT_AXLE + dims.REAR_AXLE) / 2, 0, 0.246),
               (dims.WHEELBASE - 2 * shell.ARCH_RADIUS - 0.01, 1.52, 0.030), dark, 0)]
    radius = shell.ARCH_RADIUS + 0.012
    for axle, _, _ in shell.ARCHES:
        for sign in (1, -1):
            for extra, side in ((0.0, 1), (0.0005, -1)):    # one sheet for the wheel's side, one for the car's side
                verts, faces = [], []
                for i in range(25):
                    a = math.radians(-6 + 192 * i / 24)
                    # the body is narrower behind the rear wheels: stay behind the flare there
                    edge = 0.765 - (0.043 * min(1, max(0, -0.3 - math.cos(a)) / 0.5) if axle < 0 else 0)
                    x, z = axle + (radius + extra) * math.cos(a), dims.AXLE_HEIGHT + (radius + extra) * math.sin(a)
                    verts += [(x, sign * (0.50 - extra), z), (x, sign * edge, z),
                              (axle, sign * (0.50 - extra), dims.AXLE_HEIGHT)]
                for i in range(24):
                    a = i * 3
                    faces += [(a, a + 1, a + 4, a + 3), (a, a + 3, a + 2)]
                if sign * side > 0:
                    faces = [f[::-1] for f in faces]
                out.append(add_object('Housing', verts, faces, dark))
            track = dims.TRACK_FRONT if axle > 0 else dims.TRACK_REAR
            out.append(revolve('Brake', [(0.001, 0.0), (0.12, 0.0), (0.12, sign * 0.018), (0.001, sign * 0.018)],
                               materials['Chrome'], 40, (axle, sign * (track / 2 - 0.035), dims.AXLE_HEIGHT)))
    beam = round_profile(0.060, 0.060, 0.025)
    out.append(sweep('RearBeam', [(-1.140, -0.560, 0.285), (-1.140, 0.560, 0.285)], beam, dark))
    out.append(box('Sump', (1.250, -0.10, 0.262), (0.36, 0.42, 0.110), dark, 0.03))
    for sign in (1, -1):
        out.append(sweep('TrailingArm', [(-1.05, sign * 0.52, 0.300), (-1.264, sign * 0.585, 0.287)], beam, dark))
        out.append(sweep('Wishbone', [(1.10, sign * 0.32, 0.230), (1.136, sign * 0.600, 0.215)], beam, dark))
        out.append(sweep('Strut', [(1.120, sign * 0.565, 0.300), (1.105, sign * 0.520, 0.600)], beam, dark))
        out.append(sweep('Damper', [(-1.264, sign * 0.565, 0.290), (-1.230, sign * 0.530, 0.600)], beam, dark))
        out.append(coil('RearSpring', Vector((-1.258, sign * 0.558, 0.350)), Vector((-1.232, sign * 0.532, 0.590)), trim))
        out.append(coil('FrontSpring', Vector((1.117, sign * 0.555, 0.400)), Vector((1.106, sign * 0.523, 0.590)), trim))
        shaft = [(1.180, sign * 0.150, 0.270), (1.136, sign * 0.600, 0.2876)]
        out.append(sweep('DriveShaft', shaft, round_profile(0.026, 0.026, 0.0129, 3), trim))
        for t in (0.12, 0.88):    # folded rubber boots
            boot = [(0.0, -0.040)]
            for i in range(5):
                boot += [(0.030 + 0.003 * i, -0.036 + 0.015 * i), (0.024 + 0.003 * i, -0.029 + 0.015 * i)]
            boot = revolve('Boot', boot + [(0.0, 0.040)], materials['Rubber'], 20)
            a, b = Vector(shaft[0]), Vector(shaft[1])
            turn = ((b - a) if t > 0.5 else (a - b)).to_track_quat('Y', 'Z').to_matrix().to_4x4()
            boot.data.transform(Matrix.Translation(a.lerp(b, t)) @ turn)
            out.append(boot)
        out.append(sweep('SillRail', [(0.76, sign * 0.44, 0.214), (-0.88, sign * 0.44, 0.214)],
                         round_profile(0.070, 0.022, 0.006, 2), dark))
        out.append(sweep('TrackRod', [(1.020, sign * 0.250, 0.285), (1.040, sign * 0.600, 0.280)],
                         round_profile(0.016, 0.016, 0.0079, 2), trim))
    # The bar inside the open rear axle, tank, cross members.
    out.append(sweep('AntiRollBar', [(-1.105, -0.52, 0.262), (-1.105, 0.52, 0.262)],
                     round_profile(0.020, 0.020, 0.0099, 3), trim))
    out.append(box('Tank', (-0.960, -0.270, 0.226), (0.200, 0.460, 0.060), trim, 0.020))
    out.append(box('Subframe', (0.980, 0, 0.225), (0.110, 0.780, 0.050), dark, 0.012))
    for x in (0.55, 0.20, -0.20, -0.62):
        out.append(box('FloorRib', (x, -0.22, 0.219), (0.040, 0.360, 0.012), dark, 0.004))
    # Exhaust from the engine along the tunnel to the last silencer.
    pipe = round_profile(0.042, 0.042, 0.0209, 4)
    run = spline([(1.080, 0.060, 0.270), (0.900, 0.060, 0.196), (0.600, 0.060, 0.192), (-0.230, 0.060, 0.192)], 6)
    out.append(sweep('ExhaustFront', run, pipe, materials['Rim']))
    out.append(box('MiddleSilencer', (-0.430, 0.060, 0.190), (0.420, 0.170, 0.090), materials['Rim'], 0.040, segments=5))
    run = spline([(-0.630, 0.060, 0.192), (-0.900, 0.080, 0.194), (-1.080, 0.200, 0.200), (-1.210, 0.350, 0.235),
                  (-1.310, 0.400, 0.262)], 6)
    out.append(sweep('ExhaustRear', run, pipe, materials['Rim']))
    for x, y, z in ((-0.230, 0.060, 0.192), (-1.250, 0.374, 0.246)):
        out.append(revolve('Clamp', [(0.0205, -0.012), (0.026, -0.012), (0.026, 0.012), (0.0205, 0.012)], trim, 20,
                           (x, y, z), 'x'))
    return out


def coil(name, low, high, material, turns=5, radius=0.052):
    axis = (high - low).normalized()
    u = axis.orthogonal().normalized()
    v = axis.cross(u)
    steps = int(turns * 10)
    path = [low.lerp(high, i / steps) + (u * math.cos(2 * math.pi * i / 10) + v * math.sin(2 * math.pi * i / 10)) * radius
            for i in range(steps + 1)]
    return sweep(name, path, round_profile(0.012, 0.012, 0.0059, 1), material, tuple(axis))
