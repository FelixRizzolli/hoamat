"""Cab frame, door and windows, roof."""
import math
from mathutils import Vector
import geo
from measures import A_PILLAR, C_PILLAR, DOOR_SILL, CAB_Y, ROOF_X, ROOF_HALF, ROOF_Z, ROOF_LAMPS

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
        frame_tube('c_pillar', c, 0.050, 0.070)
        frame_tube('roof_rail', top, 0.045, 0.050)
        frame_tube('sill', sill, 0.040, 0.050)
        # black seal of the door, just inside the painted frame
        ring_a = [p + Vector((-0.043, 0, 0)) for p in a]
        ring_c = [p + Vector((0.046, 0, 0)) for p in c]
        ring_t = [p + Vector((0, 0, -0.041)) for p in top[1:-1]]
        ring_s = [p + Vector((0, 0, 0.037)) for p in sill[2:-2]]
        for path in (ring_a, ring_c, ring_t, ring_s):
            seal(path, w=0.036)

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
        glass_panel('door_glass', rows, 0.018, (0, s, 0))

        # handle and hinges
        geo.sweep('handle', [(-0.135, s * 0.535, 1.33), (-0.150, s * 0.545, 1.42), (-0.135, s * 0.535, 1.52)],
                  geo.rounded(0.024, 0.030, 0.010), 'Plastic')
        for z in (1.50, 2.12):
            x = xz_at(C_PILLAR, z)
            geo.sweep('hinge', [(x - 0.01, s * (side_y(x, z) + 0.030), z), (x + 0.22, s * (side_y(x + 0.2, z) + 0.026), z - 0.012)],
                      geo.rounded(0.026, 0.034, 0.010), 'Plastic', side=(0, 0, 1))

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

    # rear window with rounded lower corners, painted wall below
    def rear_point(u, z):
        x = xz_at(C_PILLAR, max(z, C_PILLAR[0][1])) - 0.012
        half = side_y(x, max(z, 1.45)) - 0.030
        return Vector((x - 0.045 * (1 - u * u), u * half, z))
    n = 21
    z0, z1 = 1.475, top_z - 0.045

    def lower(u):
        return z0 + 0.10 * max(abs(u) - 0.55, 0) ** 2 / 0.2025
    rows = [[rear_point(-1 + 2 * j / (n - 1), lower(-1 + 2 * j / (n - 1)) * (1 - f) + z1 * f) for j in range(n)]
            for f in [k / 10 for k in range(11)]]
    geo.grid('rear_window', rows, 'Glass', group='Glass')
    for path in (rows[0], rows[-1], [r[0] for r in rows], [r[-1] for r in rows]):
        seal(path, side=(1, 0, 0), w=0.034)
    wall = [[rear_point(-1.04 + 2.08 * j / (n - 1), 1.13 * (1 - f) + (lower(-1 + 2 * j / (n - 1)) - 0.018) * f)
             for j in range(n)] for f in [k / 6 for k in range(7)]]
    geo.grid('rear_wall', wall, 'Paint', solidify=0.012)
    for s in (1, -1):
        frame_tube('rear_post', [rear_point(s * 1.03, z) for z in [1.45 + 0.077 * k for k in range(11)]], 0.045, 0.05)
    # floor
    geo.box('floor', -0.46, -0.08, -0.455, 0.455, 0.735, 0.790, 'Plastic')
    geo.box('floor_rear', -1.40, -0.46, -0.33, 0.33, 0.80, 0.96, 'Plastic')


def roof():
    x_f, x_r = ROOF_X
    zb, zc = ROOF_Z
    # stations from front to back: x, half width, top edge z, crown z
    st = [(x_f - 0.035, 0.440, 2.318, 2.345), (x_f - 0.09, 0.490, 2.350, 2.386),
          (-0.34, 0.508, 2.362, 2.412), (-0.55, ROOF_HALF, 2.374, 2.432),
          (-0.85, ROOF_HALF, 2.386, zc), (-1.15, ROOF_HALF, 2.388, zc - 0.002),
          (-1.40, 0.505, 2.378, 2.432), (x_r + 0.05, 0.492, 2.362, 2.410), (x_r, 0.470, 2.345, 2.385)]
    rows = []
    for i, (x, w, ze, z) in enumerate(st):
        half = [(w - 0.028, zb), (w - 0.004, zb + 0.014), (w, zb + 0.044), (w - 0.012, ze - 0.028),
                (w - 0.040, ze), (w * 0.62, z - (z - ze) * 0.34), (w * 0.30, z - (z - ze) * 0.07), (0.0, z)]
        row = []
        for y, hz in half:
            # the front edge is curved in plan view
            dx = -0.06 * (y / ROOF_HALF) ** 4 if i < 2 else 0.0
            row.append(Vector((x + dx, y, hz)))
        rows.append(row)

    def mats(i, j):
        return 'Trim' if j < 2 else 'RoofWhite'
    geo.grid('roof', rows, mats=mats, mirror=True, subdiv=2, crease_cols=(2,), crease_rows=(0, len(st) - 1))
    for i, mat in ((0, 'RoofWhite'), (len(st) - 1, 'Trim')):
        r = rows[i]
        pts = r + [Vector((r[0].x, 0, zb))]
        geo.obj('roof_end', pts, [tuple(range(len(pts)))], mat, mirror=True)
    geo.box('ceiling', x_r + 0.06, x_f - 0.07, -0.46, 0.46, zb - 0.006, zb + 0.03, 'Trim')
    roof_front()
    roof_rear()
    # dome of the air filter housing / receiver
    rows = []
    for x, w, h in ((-0.74, 0.14, 0.0), (-0.80, 0.21, 0.042), (-1.00, 0.24, 0.060), (-1.30, 0.23, 0.060),
                    (-1.44, 0.19, 0.040), (-1.50, 0.12, 0.0)):
        base = zc - 0.035
        rows.append([Vector((x, y, base + hh)) for y, hh in
                     ((w, 0), (w - 0.008, h * 0.8 + 0.004), (w - 0.04, h + 0.012), (w * 0.4, h + 0.018), (0, h + 0.02))])
    geo.grid('dome', rows, 'RoofWhite', mirror=True, subdiv=2, crease_cols=(0,))


def roof_front():
    """Black lamp housings built into both front corners, slanted back towards the top."""
    for s in (1, -1):
        def face(x, pts):
            return [Vector((x + dx, s * y, z)) for dx, y, z in pts]
        front = [(0.000, 0.170, 2.222), (0.000, 0.482, 2.222), (-0.045, 0.462, 2.392), (-0.045, 0.200, 2.372)]
        back = [(-0.19, 0.165, 2.222), (-0.19, 0.500, 2.222), (-0.19, 0.480, 2.398), (-0.19, 0.195, 2.380)]
        geo.loft('lamp_housing', [face(0.0, back), face(-0.032, front)], 'Trim', bevel=0.014)
        # lip under the housing
        geo.loft('lamp_lip', [[Vector((x, s * y, z)) for y, z in
                               ((0.140, 2.214), (0.495, 2.214), (0.495, 2.236), (0.140, 2.236))]
                              for x in (-0.17, -0.020)], 'Trim', bevel=0.006)
        slant = Vector((1, 0, 0.26)).normalized()
        for y, r in ROOF_LAMPS:
            z = 2.300
            c = Vector((-0.032 - 0.045 * (z - 2.222) / 0.17, s * y, z))
            geo.lathe('roof_ring', [(-0.004, r + 0.010), (0.012, r + 0.008), (0.010, r)], c, slant, 'Plastic',
                      steps=32)
            geo.lathe('roof_bowl', [(0.009, r), (0.005, r * 0.5), (0.003, 0.0)], c, slant, 'Chrome', steps=32)
            geo.lathe('roof_bulb', [(0.003, r * 0.3), (0.009, r * 0.2), (0.011, 0.0)], c, slant, 'Led', steps=16)
            geo.lathe('roof_lens', [(0.010, r), (0.017, r * 0.7), (0.021, 0.0)], c, slant, 'Lens', steps=32,
                      group='Glass')
    # bracket in the middle
    geo.sweep('bracket', [(-0.058, -0.075, 2.318), (-0.045, -0.045, 2.306), (-0.045, 0.045, 2.306),
                          (-0.058, 0.075, 2.318)], geo.rounded(0.016, 0.014, 0.004), 'Plastic', side=(1, 0, 0))


def roof_rear():
    """Tapered box with bevelled corners, plate recess and two work lamps below."""
    def outline(x, w, top_w, z0, z1):
        pts = ((-w + 0.07, z0), (w - 0.07, z0), (w, z0 + 0.065), (w, z1 - 0.045), (top_w, z1),
               (-top_w, z1), (-w, z1 - 0.045), (-w, z0 + 0.065))
        return [Vector((x, y, z)) for y, z in pts]
    geo.loft('rear_box', [outline(-1.50, 0.505, 0.470, 2.170, 2.392), outline(-1.61, 0.495, 0.462, 2.185, 2.388),
                          outline(-1.700, 0.468, 0.430, 2.220, 2.375)], 'Plastic', bevel=0.012)
    # raised frame around the plate recess
    for y0, y1, z0, z1 in ((-0.250, 0.310, 2.366, 2.380), (-0.250, 0.310, 2.226, 2.240),
                           (-0.250, -0.236, 2.240, 2.366), (0.296, 0.310, 2.240, 2.366)):
        geo.box('plate_frame', -1.716, -1.690, y0, y1, z0, z1, 'Trim', bevel=0.004)
    geo.box('plate', -1.710, -1.698, -0.228, 0.288, 2.245, 2.360, 'Plate', bevel=0.004)
    geo.box('plate_lamp', -1.722, -1.695, -0.345, -0.300, 2.270, 2.345, 'Trim', bevel=0.010)
    geo.box('marker', -1.712, -1.695, -0.425, -0.395, 2.295, 2.335, 'LensAmber', bevel=0.006, group='Glass')
    for s in (1, -1):
        y0, y1 = s * 0.285, s * 0.440
        geo.box('rear_lamp_case', -1.700, -1.640, y0, y1, 2.140, 2.190, 'Trim', bevel=0.012)
        geo.box('rear_lamp_base', -1.660, -1.640, s * 0.345, s * 0.380, 2.180, 2.225, 'Plastic')
        for k in range(4):
            y = s * (0.305 + 0.037 * k)
            geo.lathe('led_cup', [(0.0, 0.015), (0.006, 0.010), (0.007, 0.0)], (-1.700, y, 2.165), (-1, 0, 0),
                      'Chrome', steps=16)
        geo.box('rear_lamp_lens', -1.714, -1.706, y0 + s * 0.008, y1 - s * 0.008, 2.148, 2.182, 'Lens',
                bevel=0.003, group='Glass')
