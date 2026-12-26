"""Cab frame, door and windows, roof."""
import math
from mathutils import Vector
import geo
from measures import A_PILLAR, C_PILLAR, DOOR_SILL, CAB_Y, ROOF_X, ROOF_HALF, ROOF_TOP, ROOF_LAMPS

REAR_NARROW = 0.955      # the cab is a little narrower at the back and at the front
FRONT_NARROW = 0.975


def side_y(x, z):
    plan = geo.interp([(-1.45, REAR_NARROW), (-0.95, 1.0), (-0.55, 1.0), (-0.07, FRONT_NARROW)], x)
    return geo.interp(CAB_Y, z) * plan


def on_side(line, n, s=1):
    return [Vector((p.x, s * side_y(p.x, p.y), p.y)) for p in geo.spline(line, n)]


def xz_at(line, z):
    """x of a pillar line at height z."""
    return geo.interp([(pz, px) for px, pz in line], z)


def glass_panel(name, rows, bulge, out):
    """Window between rows of boundary-matched points, pushed out in the middle."""
    nr, nc = len(rows), len(rows[0])
    pts = []
    for i, r in enumerate(rows):
        fi = math.sin(math.pi * i / (nr - 1))
        pts.append([p + Vector(out) * bulge * max(fi * math.sin(math.pi * j / (nc - 1)), 0) ** 0.6
                    for j, p in enumerate(r)])
    geo.grid(name, pts, 'Glass', group='Glass', smooth=True)


def frame_tube(name, path, w=0.055, h=0.045, mat='Paint', side=(0, 1, 0)):
    geo.sweep(name, path, geo.rounded(w, h, 0.016), mat, side=side)


def seal(path, side=(0, 1, 0), w=0.022):
    geo.sweep('seal', path, geo.rounded(w, 0.016, 0.006), 'Trim', side=side)


def build():
    top_z = A_PILLAR[-1][1]
    for s in (1, -1):
        a = on_side(A_PILLAR, 24, s)
        c = on_side(C_PILLAR, 20, s)
        sill = on_side(DOOR_SILL, 40, s)
        top = on_side([(A_PILLAR[-1][0], top_z), (-0.75, top_z + 0.004), (C_PILLAR[-1][0], top_z)], 30, s)
        frame_tube('a_pillar', a, 0.050, 0.062)
        frame_tube('c_pillar', [p + Vector((0, s * 0.006, 0)) for p in c], 0.034, 0.070)
        frame_tube('roof_rail', top, 0.045, 0.050, 'Trim')
        frame_tube('sill', sill, 0.040, 0.050)
        # black seal of the door, just inside the painted frame
        ring_a = [p + Vector((-0.043, 0, 0)) for p in a]
        ring_c = [p + Vector((0.046, 0, 0)) for p in c]
        ring_t = [p + Vector((0, 0, -0.041)) for p in top[1:-1]]
        ring_s = [p + Vector((0, 0, 0.037)) for p in sill[2:-2]]
        name = 'DoorF' + ('L' if s > 0 else 'R')
        # rubber on the cab frame behind it, hidden by the closed door
        for path, to_frame in ((ring_a, (0.012, 0)), (ring_c, (-0.012, 0)), (ring_t, (0, 0.012)), (ring_s, (0, -0.012))):
            with geo.part(name):
                seal(path, w=0.036)
            if path is ring_s:
                path = [p for p in path if p.x > -0.40]     # further back the mudguard takes over
            geo.sweep('frame_seal', [p + Vector((to_frame[0], -s * 0.013, to_frame[1])) for p in path],
                      geo.rounded(0.016, 0.012, 0.004), 'Rubber', side=(0, 1, 0))

        # door glass: a surface bounded by the sill, the two pillars and the roof rail
        n, m = 24, 14
        edge_sill = geo.spline(DOOR_SILL, n)
        edge_a, edge_c = geo.spline(A_PILLAR, m), geo.spline(C_PILLAR, m)
        edge_top = [edge_a[-1].lerp(edge_c[-1], i / (n - 1)) for i in range(n)]
        rows = []
        for k in range(m):
            f = k / (m - 1)
            row = []
            for i in range(n):
                u = i / (n - 1)
                p = edge_sill[i].lerp(edge_top[i], f)
                p += (edge_a[k] - edge_sill[0].lerp(edge_top[0], f)) * (1 - u)
                p += (edge_c[k] - edge_sill[-1].lerp(edge_top[-1], f)) * u
                row.append(Vector((p.x, s * (side_y(p.x, p.y) - 0.006), p.y)))
            rows.append(row)
        with geo.part(name):
            glass_panel('door_glass', rows, 0.018, (0, s, 0))

            # handle and hinges
            geo.sweep('handle', [(-0.135, s * 0.535, 1.33), (-0.150, s * 0.545, 1.42), (-0.135, s * 0.535, 1.52)],
                      geo.rounded(0.024, 0.030, 0.010), 'Plastic')
            for z in (1.50, 2.12):
                x = xz_at(C_PILLAR, z)
                geo.sweep('hinge', [(x - 0.01, s * (side_y(x, z) + 0.030), z), (x + 0.22, s * (side_y(x + 0.2, z) + 0.026), z - 0.012)],
                          geo.rounded(0.026, 0.034, 0.010), 'Plastic', side=(0, 0, 1))
        for z in (1.50, 2.12):              # pins of the hinges on the pillar
            x = xz_at(C_PILLAR, z)
            p = Vector((x - 0.004, s * (side_y(x, z) + 0.030), z))
            geo.cyl('door_pin', p - Vector((0, 0, 0.011)), p + Vector((0, 0, 0.011)), 0.006, 'Chrome', steps=12, bevel=0.001)
            geo.cyl('pin_foot', p - Vector((0, s * 0.036, 0)), p, 0.007, 'Trim', steps=12, bevel=0.001)

    front_and_rear()
    roof()


def front_and_rear():
    top_z = A_PILLAR[-1][1]
    bottom = 1.10

    def screen_row(z, n=21, bulge=0.055):
        x = xz_at(A_PILLAR, z)
        half = side_y(x, z) - 0.020
        return [Vector((x + bulge * (1 - (2 * j / (n - 1) - 1) ** 2), -half + 2 * half * j / (n - 1), z))
                for j in range(n)]
    zs = [bottom + (top_z - bottom) * k / 12 for k in range(13)]
    geo.grid('windscreen', [screen_row(z) for z in zs], 'Glass', group='Glass')
    for z, w in ((bottom, 0.045), (top_z, 0.040)):
        frame_tube('screen_bar', screen_row(z), w, w, side=(1, 0, 0))
    seal(screen_row(bottom + 0.035, bulge=0.052), side=(1, 0, 0))
    seal(screen_row(top_z - 0.032, bulge=0.052), side=(1, 0, 0))
    # bulkhead below the windscreen
    rows = [screen_row(z, bulge=0.02) for z in (0.76, 0.93, 1.10)]
    geo.grid('bulkhead', rows, 'Plastic', solidify=0.02)

    # rear window with cut lower corners in a wide black frame, painted wall below
    def rear_point(u, z):
        x = xz_at(C_PILLAR, max(z, C_PILLAR[0][1])) - 0.012
        half = side_y(x, max(z, 1.45)) - 0.014
        return Vector((x - 0.022 - 0.045 * (1 - u * u), u * half, z))
    n = 25
    z0, z1 = 1.488, top_z - 0.075

    def lower(u):
        return z0 + 0.27 * max(abs(u) - 0.82, 0) / 0.18
    rows = [[rear_point(-1 + 2 * j / (n - 1), lower(-1 + 2 * j / (n - 1)) * (1 - f) + z1 * f) for j in range(n)]
            for f in [k / 10 for k in range(11)]]
    ring = rows[0] + [r[-1] for r in rows[1:]] + rows[-1][-2::-1] + [r[0] for r in rows[-2:0:-1]]
    with geo.part('Boot'):
        geo.grid('rear_window', rows, 'Glass', group='Glass')
        geo.sweep('rear_frame', ring + ring[:1], geo.rounded(0.018, 0.046, 0.007), 'Trim', side=(1, 0, 0))
    geo.sweep('rear_seal', [p + Vector((0.016, 0, 0)) for p in ring + ring[:1]], geo.rounded(0.014, 0.026, 0.005), 'Rubber', side=(1, 0, 0))
    wall = [[rear_point(-1.02 + 2.04 * j / (n - 1), 1.10 * (1 - f) + (lower(-1 + 2 * j / (n - 1)) + 0.004) * f)
             for j in range(n)] for f in [k / 6 for k in range(7)]]
    geo.grid('rear_wall', wall, 'Paint', solidify=0.012)
    # floor
    geo.box('floor', -0.46, -0.08, -0.455, 0.455, 0.735, 0.790, 'Plastic')
    geo.box('floor_rear', -1.40, -0.46, -0.33, 0.33, 0.80, 0.96, 'Plastic')


def roof():
    x_f, x_r = ROOF_X
    # stations from front to back: x of the lower and of the upper edge, half width, lower edge, upper edge, crown
    top = ROOF_TOP
    st = [(x_f - 0.060, x_f, 0.490, 2.243, 2.356, 2.372), (x_f - 0.090, x_f - 0.050, 0.508, 2.243, 2.364, 2.390),
          (-0.34, -0.33, ROOF_HALF, 2.245, 2.382, 2.424), (-0.60, -0.60, ROOF_HALF, 2.249, 2.396, top - 0.014),
          (-0.90, -0.90, ROOF_HALF, 2.253, 2.402, top), (-1.20, -1.20, ROOF_HALF, 2.257, 2.397, top - 0.008),
          (-1.45, -1.45, 0.510, 2.260, 2.384, 2.440), (x_r + 0.02, x_r + 0.03, 0.502, 2.262, 2.374, 2.420),
          (x_r + 0.004, x_r + 0.012, 0.500, 2.262, 2.370, 2.414)]
    rows = []
    for i, (xb, xt, w, zb, ze, z) in enumerate(st):
        half = [(w - 0.050, zb - 0.004, 0), (w - 0.006, zb, 0), (w, zb + 0.012, 0), (w - 0.010, ze - 0.034, 0.8),
                (w - 0.030, ze - 0.006, 1), (w - 0.060, ze + 0.004, 1), (w * 0.60, z - (z - ze) * 0.30, 1),
                (w * 0.30, z - (z - ze) * 0.07, 1), (0.0, z, 1)]
        row = []
        for y, hz, f in half:
            dx = 0.030 * (1 - (y / w) ** 2) if i < 2 else 0.0        # the visor bows forward in the middle
            row.append(Vector((xb + (xt - xb) * f + dx, y, hz)))
        rows.append(row)
    geo.grid('roof', rows, 'RoofWhite', mirror=True, subdiv=2, crease_cols=(1, 2), crease_rows=(0, len(st) - 1),
             solidify=0.010)
    # dark end wall that closes the shell above the number plate box
    end = [p + Vector((0.016, 0, -0.004)) for p in rows[-1][2:]]
    end = [Vector((x_r + 0.022, p.y * 0.99, p.z)) for p in end] + [Vector((x_r + 0.022, 0, 2.262))]
    geo.obj('roof_end', end, [tuple(range(len(end)))], 'Plastic', mirror=True, facing=(-1, 0, 0))
    # white front between the lamp housings
    front = [[Vector((-0.118 + 0.022 * f - 0.03 * (y / 0.3) ** 2, y, 2.222 + (2.352 - 2.222) * f)) for y in
              (0.0, 0.10, 0.20, 0.30)] for f in (0, 0.33, 0.66, 1.0)]
    geo.grid('roof_front', front, 'RoofWhite', mirror=True, facing=(1, 0, 0))
    # part lines of the shell
    for x in (-0.50, -0.92, -1.36):
        w = ROOF_HALF + 0.0005
        for s in (1, -1):
            geo.sweep('roof_line', [(x, s * w, 2.262), (x, s * (w - 0.004), 2.320), (x, s * (w - 0.010), 2.360)],
                      geo.rounded(0.004, 0.004, 0.001, 1), 'Trim', side=(1, 0, 0))
    # dark underside and the headliner
    under = [(-0.15, 0.485, 2.196), (-0.45, 0.496, 2.206), (-0.90, 0.496, 2.206), (-1.30, 0.490, 2.196)]
    geo.loft('underside', [[Vector((x, y, z)) for y, z in ((-w, 2.262), (-w - 0.004, z + 0.02), (-w + 0.03, z),
                                                           (w - 0.03, z), (w + 0.004, z + 0.02), (w, 2.262))]
                           for x, w, z in under], 'Plastic', bevel=0.006)
    for s in (1, -1):       # green hinge brackets under the roof edge
        for x in (-0.44, -0.94):
            geo.box('roof_hinge', x - 0.062, x + 0.062, s * 0.488, s * 0.511, 2.206, 2.240, 'Paint', bevel=0.006)
            geo.box('roof_hinge_in', x - 0.044, x + 0.044, s * 0.500, s * 0.5125, 2.214, 2.230, 'Trim', bevel=0.004)
    roof_front()
    roof_rear()


def roof_front():
    """Black lamp housings built into both front corners, slanted back towards the top."""
    for s in (1, -1):
        def face(x, pts):
            return [Vector((x + dx, s * y, z)) for dx, y, z in pts]
        front = [(0.004, 0.150, 2.196), (0.000, 0.482, 2.190), (-0.034, 0.450, 2.356), (-0.034, 0.222, 2.342)]
        back = [(-0.16, 0.150, 2.200), (-0.16, 0.502, 2.196), (-0.13, 0.470, 2.360), (-0.13, 0.215, 2.348)]
        geo.loft('lamp_housing', [face(-0.030, back), face(-0.052, front)], 'Trim', bevel=0.012)
        geo.loft('lamp_lip', [[Vector((x, s * y, z)) for y, z in
                               ((0.110, 2.182), (0.500, 2.178), (0.500, 2.198), (0.110, 2.200))]
                              for x in (-0.19, -0.034)], 'Trim', bevel=0.006)
        slant = Vector((1, 0, 0.22)).normalized()
        for y, r in ROOF_LAMPS:
            z = 2.272
            c = Vector((-0.050 - 0.034 * (z - 2.19) / 0.166, s * y, z))
            geo.lathe('roof_ring', [(-0.004, r + 0.010), (0.010, r + 0.008), (0.008, r), (-0.004, r), (-0.004, r + 0.010)], c, slant, 'Plastic',
                      steps=32)
            geo.lathe('roof_bowl', [(0.007, r), (0.004, r * 0.55), (0.002, 0.0)], c, slant, 'Chrome', steps=32)
            geo.lathe('roof_bulb', [(0.002, r * 0.42), (0.009, r * 0.34), (0.011, 0.0)], c, slant, 'Led', steps=20)
            geo.lathe('roof_lens', [(0.008, r), (0.014, r * 0.7), (0.017, 0.0)], c, slant, 'Lens', steps=32,
                      group='Glass')
        for y, z in ((0.178, 2.215), (0.462, 2.212), (0.300, 2.340)):
            geo.cyl('screw', (-0.060, s * y, z), (-0.044 - 0.2 * (z - 2.19), s * y, z), 0.006, 'Frame', steps=10,
                    bevel=0.001)
    # grab bracket in the middle
    geo.sweep('bracket', [(-0.090, -0.098, 2.318), (-0.066, -0.066, 2.300), (-0.066, 0.066, 2.300),
                          (-0.090, 0.098, 2.318)], geo.rounded(0.018, 0.012, 0.004), 'Trim', side=(1, 0, 0))
    for y in (-0.098, 0.098):
        geo.box('bracket_foot', -0.112, -0.086, y - 0.014, y + 0.014, 2.300, 2.334, 'Trim', bevel=0.004)


def roof_rear():
    """Dark box under the back of the roof: number plate, plugs and two work lamps below."""
    def outline(x, w, zt, zm, zl, zb):
        half = ((w * 0.86, zb), (w * 0.945, zl), (w, zm), (w * 0.925, zt))
        return [Vector((x, y, z)) for y, z in half] + [Vector((x, -y, z)) for y, z in half[::-1]]
    geo.loft('rear_box', [outline(-1.26, 0.490, 2.345, 2.300, 2.225, 2.195),
                          outline(-1.44, 0.494, 2.360, 2.306, 2.195, 2.145),
                          outline(-1.560, 0.494, 2.360, 2.308, 2.188, 2.120),
                          outline(-1.580, 0.488, 2.354, 2.306, 2.192, 2.130)], 'Plastic', bevel=0.010)
    geo.box('plate_frame', -1.592, -1.576, -0.230, 0.296, 2.178, 2.342, 'Trim', bevel=0.005)
    geo.box('plate', -1.597, -1.590, -0.216, 0.282, 2.206, 2.332, 'White', bevel=0.0033)
    geo.box('plate_blue', -1.5985, -1.592, 0.236, 0.280, 2.209, 2.329, 'CapBlue', bevel=0.0015)
    geo.box('plug', -1.620, -1.576, -0.330, -0.280, 2.215, 2.318, 'Trim', bevel=0.010)
    geo.box('marker', -1.602, -1.578, -0.425, -0.398, 2.258, 2.312, 'LensAmber', bevel=0.006, group='Glass')
    for y, z in ((0.40, 2.31), (0.40, 2.19), (-0.37, 2.19), (-0.37, 2.33)):
        geo.cyl('screw', (-1.576, y, z), (-1.584, y, z), 0.007, 'Frame', steps=10, bevel=0.001)
    for s in (1, -1):
        y0, y1 = s * 0.300, s * 0.445
        geo.box('rear_lamp_case', -1.625, -1.575, y0, y1, 2.082, 2.122, 'Frame', bevel=0.010)
        geo.box('rear_lamp_base', -1.600, -1.570, s * 0.350, s * 0.395, 2.112, 2.150, 'Plastic')
        for k in range(4):
            y = s * (0.318 + 0.0365 * k)
            geo.lathe('led_cup', [(0.0, 0.015), (0.004, 0.012), (0.005, 0.0)], (-1.625, y, 2.102), (-1, 0, 0),
                      'Led', steps=16)
        geo.box('rear_lamp_lens', -1.634, -1.628, y0 + s * 0.006, y1 - s * 0.006, 2.086, 2.118, 'Lens',
                bevel=0.003, group='Glass')
