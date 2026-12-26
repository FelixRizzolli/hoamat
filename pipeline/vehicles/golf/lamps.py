"""Head, fog, indicator and tail lamps."""
import math

from mathutils import Vector

from util import add_object, box, recalc_normals, revolve, round_profile, spline, sweep

HEADLAMP = (1.792, 0.605, 0.640)
HEADLAMP_RADIUS = 0.0905


def fluted_lens(name, centre, radius, material):
    """Domed round lens with the vertical flutes of the H4 lamp."""
    rings, spokes = 22, 96
    verts, faces = [Vector((0.026, 0, 0))], []
    for i in range(1, rings + 1):
        r = radius * i / rings
        for j in range(spokes):
            a = 2 * math.pi * j / spokes
            y, z = r * math.cos(a), r * math.sin(a)
            dome = 0.026 * (1 - (r / radius) ** 2)
            fade = min(1, (radius - r) / 0.012)
            period = 0.0125 if abs(z) < 0.045 else 0.022
            verts.append(Vector((dome + 0.0011 * fade * math.cos(2 * math.pi * y / period), y, z)))
    for j in range(spokes):
        k = (j + 1) % spokes
        faces.append((0, 1 + j, 1 + k))
        for i in range(rings - 1):
            a, b = 1 + i * spokes, 1 + (i + 1) * spokes
            faces.append((a + j, b + j, b + k, a + k))
    return add_object(name, [v + Vector(centre) for v in verts], faces, material, sharp_angle=80)


def headlamp(materials, sign):
    x, y, z = HEADLAMP
    c = (x, sign * y, z)
    r = HEADLAMP_RADIUS
    ring = [(0.1045, -0.050), (0.1045, 0.000), (0.1030, 0.0045), (0.0985, 0.0060), (0.0940, 0.0050), (r, -0.004),
            (r - 0.001, -0.012)]
    trim = [(r + 0.0005, -0.004), (r - 0.0005, 0.0035), (r - 0.0035, 0.0035), (r - 0.0045, -0.006)]
    bowl = [(r - 0.003, -0.006)] + [(q, -0.062 + 0.056 * (q / (r - 0.003)) ** 2) for q in
                                    (0.080, 0.070, 0.060, 0.050, 0.040, 0.030, 0.020, 0.012)]
    solid = [revolve('LampRing', ring, materials['Plastic'], 64, c, 'x'),
             revolve('LampTrim', trim, materials['Chrome'], 64, c, 'x'),
             revolve('Reflector', bowl, materials['Chrome'], 64, c, 'x'),
             revolve('Bulb', [(0.012, -0.064), (0.0095, -0.034), (0.0085, -0.022), (0.0, -0.020)],
                     materials['Chrome'], 20, c, 'x')]
    return solid, [fluted_lens('HeadLens', c, r - 0.003, materials['Lens'])]


def fog_lamp(materials, sign):
    """Rectangular halogen lamp hung below the bumper."""
    y, z, x = sign * 0.392, 0.345, 1.815
    rim = [(x + 0.002, y + u, z + v) for u, v in round_profile(0.180, 0.096, 0.010, 4)]
    bowl = [(-0.028 + 0.030 * (v / 0.044) ** 2, v) for v in (-0.044, -0.033, -0.022, -0.011, 0.0, 0.011, 0.022, 0.033, 0.044)]
    bowl += [(-0.034, 0.044), (-0.034, -0.044)]
    solid = [box('FogHousing', (x - 0.034, y, z), (0.018, 0.170, 0.088), materials['Chrome'], 0.008),
             sweep('FogRim', rim, round_profile(0.012, 0.016, 0.004, 2), materials['Chrome'], (1, 0, 0), closed=True),
             sweep('FogReflector', [(x, y - 0.087, z), (x, y + 0.087, z)], bowl, materials['Chrome']),
             revolve('FogBulb', [(0.0, 0.0), (0.005, 0.004), (0.005, 0.016), (0.0, 0.019)], materials['Plate'], 12,
                     (x - 0.028, y, z), 'x'),
             box('FogBracket', (x - 0.022, y, z + 0.066), (0.030, 0.026, 0.040), materials['Trim'], 0.004),
             revolve('FogNut', [(0.014, z + 0.050), (0.014, z + 0.062), (0.0, z + 0.062)], materials['Chrome'], 12,
                     (0, 0, 0), 'y')]
    nut = solid[-1]
    for v in nut.data.vertices:
        v.co = Vector((v.co.x + x - 0.022, v.co.z + y, v.co.y))
    recalc_normals(nut)
    teeth = 24
    verts, faces = [], []
    for i in range(teeth * 2 + 1):
        t = i / (teeth * 2)
        bulge = 0.0045 * (1 - (2 * t - 1) ** 4)
        for v in (-0.044, -0.040, 0.0, 0.040, 0.044):
            edge = 0.0 if abs(v) > 0.042 or i in (0, teeth * 2) else 1.0
            verts.append((x + 0.0100 + edge * (0.003 + bulge + (0.0012 if i % 2 else 0)),
                          y + (t - 0.5) * 0.174, z + v))
    for i in range(teeth * 2):
        for k in range(4):
            a = i * 5 + k
            faces.append((a, a + 5, a + 6, a + 1))
    return solid, [add_object('FogLens', verts, faces, materials['Lens'], sharp_angle=60)]


def ribbed(depth, height, pitch, tooth, bottom=0.0):
    """Profile of a lens block with fine horizontal ribs on its face: (outwards, up)."""
    count = max(1, round(height / pitch))
    z0 = bottom - height / 2
    out = [(-0.004, z0), (depth - 0.003, z0), (depth, z0 + 0.003)]
    for i in range(1, count):
        z = z0 + height * i / count
        out += [(depth, z - pitch * 0.25), (depth - tooth, z)]
    return out + [(depth, z0 + height - 0.003), (depth - 0.003, z0 + height), (-0.004, z0 + height)]


def lens_grid(name, path, z0, z1, depth, material, across=0.0046, up=0.0058, tooth=0.0013):
    """The fine square pattern of a lens: small pyramids along a path, standing on the face at this depth."""
    path = [Vector(p) for p in path]
    far = [0.0]
    for a, b in zip(path, path[1:]):
        far.append(far[-1] + (b - a).length)

    def at(s):
        k = next((i for i in range(1, len(far) - 1) if far[i] >= s), len(far) - 1)
        a, b = path[k - 1], path[k]
        way = (b - a).normalized()
        n = Vector((way.y, -way.x, 0))
        mid = (a + b) / 2
        if n.x * (mid.x + 1.0) + n.y * mid.y < 0:
            n = -n
        return a + way * (s - far[k - 1]), n
    cols, rows = max(1, round(far[-1] / across)), max(1, round((z1 - z0) / up))
    verts, faces = [], []
    for i in range(cols):
        (a, na), (b, nb), (c, nc) = at(far[-1] * (i + 0.04) / cols), at(far[-1] * (i + 0.96) / cols), at(far[-1] * (i + 0.5) / cols)
        for j in range(rows):
            low, high = z0 + (z1 - z0) * (j + 0.04) / rows, z0 + (z1 - z0) * (j + 0.96) / rows
            k = len(verts)
            for p, n, z, h in ((a, na, low, 0), (b, nb, low, 0), (b, nb, high, 0), (a, na, high, 0), (c, nc, (low + high) / 2, tooth)):
                q = p + n * (depth + 0.0002 + h)
                verts.append(Vector((q.x, q.y, z)))
            turn = (verts[k + 1] - verts[k]).cross(verts[k + 3] - verts[k]).dot(nc) > 0
            faces += [((k + e, k + (e + 1) % 4, k + 4) if turn else (k + (e + 1) % 4, k + e, k + 4)) for e in range(4)]
    return add_object(name, verts, faces, material, smooth=False)


def tail_lamp(materials, surface, sign):
    """The small lamps of the first series: amber round the corner, red with a reflector, white inside."""
    z, height = 0.650, 0.130

    def skin(points):
        out = []
        for kind, value in points:
            hit = (surface.front(sign * value, z, -1) if kind == 'y' else surface.side(value, z, sign))
            out.append(Vector((hit.x, hit.y, z)))
        return out
    outer = skin([('y', 0.642), ('y', 0.665), ('y', 0.690), ('x', -1.790), ('x', -1.770), ('x', -1.752)])
    red, white = skin([('y', 0.521), ('y', 0.580), ('y', 0.639)]), skin([('y', 0.450), ('y', 0.485), ('y', 0.518)])
    flip = sign > 0

    def block(name, path, profile, material):
        profile = [(-u if flip else u, v) for u, v in profile]
        return sweep(name, path, profile, material)
    # black frame, a little lower than the lenses; it shows between the fields too
    seat = [(-0.006, -height / 2 - 0.0045), (0.0125, -height / 2 - 0.0045), (0.0135, -height / 2 - 0.003), (0.0135, height / 2 + 0.003),
            (0.0125, height / 2 + 0.0045), (-0.006, height / 2 + 0.0045)]
    frame = skin([('y', 0.4455)]) + white + red + outer + skin([('x', -1.7475)])
    solid = [block('TailSeat', spline(frame, 3), seat, materials['Trim']),
             block('TailAmber', spline(outer, 5), ribbed(0.017, height, height, 0.0), materials['LampAmberRear']),
             lens_grid('TailAmber', spline(outer, 5), z - height / 2 + 0.004, z + height / 2 - 0.004, 0.017, materials['LampAmberRear']),
             block('TailRed', red, ribbed(0.016, height / 2 - 0.001, height, 0.0, -height / 4), materials['LensRed']),
             lens_grid('TailRed', red, z - height / 2 + 0.004, z - 0.004, 0.016, materials['LensRed'])]
    # Reflector: small pyramids in the upper half of the red field.
    solid.append(block('TailReflector', red, ribbed(0.0140, height / 2 - 0.001, 0.0080, 0.0, height / 4),
                       materials['LensRed']))
    verts, faces = [], []
    first, last = red[0], red[-1]
    for i in range(14):
        for j in range(8):
            y0, z0 = 0.5235 + i * 0.0081, z + 0.0025 + j * 0.0075
            x = first.x + (last.x - first.x) * (i + 0.5) / 14 - 0.0142
            b = len(verts)
            verts += [(x, sign * y0, z0), (x, sign * (y0 + 0.0078), z0), (x, sign * (y0 + 0.0078), z0 + 0.0072),
                      (x, sign * y0, z0 + 0.0072), (x - 0.0030, sign * (y0 + 0.0039), z0 + 0.0036)]
            faces += [(b + a, b + (a + 1) % 4, b + 4) for a in range(4)]
    prisms = add_object('TailPrisms', verts, faces, materials['LensRed'], smooth=False)
    if (prisms.data.polygons[0].normal.x > 0):
        prisms.data.flip_normals()
    solid.append(prisms)
    solid.append(block('TailMirror', white, [(0.002, -height / 2 + 0.003), (0.0140, -height / 2 + 0.003),
                                             (0.0140, height / 2 - 0.003), (0.002, height / 2 - 0.003)],
                       materials['Chrome']))
    solid.append(lens_grid('TailMirror', white, z - height / 2 + 0.005, z + height / 2 - 0.005, 0.0140, materials['Chrome'], 0.0050, 0.0058, 0.0014))      # the grid shines through
    return solid, [block('TailWhite', white, ribbed(0.016, height, height, 0.0), materials['Lens'])]


def indicator(materials, bumper_front_x, sign):
    """Amber lamp let into the bumper."""
    z = 0.479
    pts = [(bumper_front_x(y) - 0.0015, sign * y, z) for y in (0.560, 0.600, 0.640, 0.680, 0.700)]
    s = sign
    seat = [(s * u, v) for u, v in round_profile(0.004, 0.056, 0.0015)]
    out = [sweep('IndicatorSeat', [Vector(p) + Vector((-0.001, 0, 0)) for p in pts], seat, materials['Trim'])]
    # Sunk between a raised rim: fine upright flutes crossed by coarser level ribs.
    y0, y1, half = 0.5645, 0.6955, 0.0225
    for edge in (-1, 1):
        out.append(sweep('IndicatorRim', [Vector(p) + Vector((0.0040, 0, edge * (half + 0.0022))) for p in pts],
                         [(s * u, v) for u, v in round_profile(0.008, 0.0040, 0.0012, 2)], materials['Trim']))
    for y in (y0 - 0.0022, y1 + 0.0022):
        out.append(box('IndicatorRim', (bumper_front_x(y) + 0.0025, sign * y, z), (0.008, 0.0040, 2 * half + 0.008),
                       materials['Trim'], 0.0010, segments=2))
    columns, rows = 36, 12
    verts, faces = [], []
    for i in range(columns + 1):
        y = y0 + (y1 - y0) * i / columns
        for k in range(rows + 1):
            edge = i in (0, columns) or k in (0, rows)
            depth = 0.0 if edge else 0.0058 - 0.0014 * (i % 2) - 0.0022 * (k % 4 in (0, 1)) * (0.5 + 0.5 * (k % 4 == 0))
            verts.append((bumper_front_x(y) + depth, sign * y, z - half + 2 * half * k / rows))
    for i in range(columns):
        for k in range(rows):
            a, b = i * (rows + 1) + k, (i + 1) * (rows + 1) + k
            faces.append((a, b, b + 1, a + 1) if sign > 0 else (a, a + 1, b + 1, b))
    out.append(add_object('Indicator', verts, faces, materials['LensAmber'], sharp_angle=15))
    for y in (0.568, 0.686):
        out.append(revolve('IndicatorScrew', [(0.004, 0.0), (0.004, 0.0060), (0.0, 0.0063)], materials['Chrome'], 8,
                           (bumper_front_x(y), sign * y, 0.479), 'x'))
    return out, []


def build(materials, surface, bumper_front_x):
    solid, glass = [], []
    for sign in (1, -1):
        for part in (headlamp(materials, sign), fog_lamp(materials, sign), tail_lamp(materials, surface, sign),
                     indicator(materials, bumper_front_x, sign)):
            solid += part[0]
            glass += part[1]
    return solid, glass
