"""Cab interior: floor, lining, console, steering wheel, seat, armrest, terminal and headliner. Own mesh."""
import math
import bpy
from mathutils import Matrix, Vector
import geo
import cab
import screens
from screens import Sheet
from measures import REAR_GREEN

G = dict(group='Interior')


def build():
    lining()
    console()
    steering()
    moved(seat, -0.18)          # a driver of 1.80 m has room under the roof and reaches the pedals
    moved(armrest, -0.07)
    terminal()
    headliner()


def moved(make, up):
    """Make something and lift it by so much."""
    known = set(bpy.data.objects)
    make()
    for o in set(bpy.data.objects) - known:
        o.data.transform(Matrix.Translation((0, 0, up)))


def lining():
    geo.box('mat', -0.560, -0.085, -0.445, 0.445, 0.790, 0.806, 'Rubber', bevel=0.004, **G)
    for k in range(9):
        geo.box('mat_rib', -0.470 + 0.040 * k, -0.455 + 0.040 * k, -0.30, 0.30, 0.804, 0.809, 'Rubber', bevel=0.001, **G)
    for s in (1, -1):       # beige cover over the inside of the mudguard
        rows = []
        path = [p for p in geo.spline(REAR_GREEN, 60) if p.x > -1.440 and p.y > 0.81]
        for i, q in enumerate(path):
            d = (path[min(i + 1, len(path) - 1)] - path[max(i - 1, 0)]).normalized()
            q = q + Vector((d.y, -d.x)) * 0.014      # outwards, above the green arch
            p = Vector((q.x, q.y - 0.022))
            y = cab.side_y(p.x, p.y)
            lift = 0.022
            rows.append([Vector((p.x - 0.01, s * (y - 0.030), p.y - 0.02)), Vector((p.x, s * (y - 0.034), p.y + lift * 0.7)),
                         Vector((p.x, s * (y - 0.060), p.y + lift)), Vector((p.x, s * 0.330, p.y + lift)),
                         Vector((p.x, s * 0.300, p.y + lift * 0.4)), Vector((p.x, s * 0.292, p.y - 0.12)),
                         Vector((p.x, s * 0.290, 0.790))])
        geo.grid('arch', rows, 'Beige', subdiv=1, crease_cols=(1, 4), crease_rows=(0, len(rows) - 1),
                 solidify=0.004, facing=(0, -s, 1), **G)
        # dark tray on top beside the seat
        geo.sweep('arch_tray', [(-0.90, s * 0.395, 1.392), (-1.10, s * 0.395, 1.446), (-1.36, s * 0.390, 1.462)], geo.rounded(0.110, 0.030, 0.010), 'Trim', **G)
        with geo.part('DoorF' + ('L' if s > 0 else 'R')):
            geo.tube('door_bar', [(-0.105, s * 0.470, 1.32), (-0.30, s * 0.455, 1.365), (-0.62, s * 0.462, 1.40), (-0.95, s * 0.470, 1.47)], 0.010, 'Trim', **G)
            geo.box('door_lock', -0.175, -0.115, s * 0.445, s * 0.482, 1.290, 1.440, 'Trim', bevel=0.012, **G)
    # raised middle under the seat and the rear shelf
    geo.prism('tunnel', [(-0.560, 0.79), (-0.640, 1.02), (-0.760, 1.12), (-1.400, 1.12), (-1.400, 0.79)], -0.300, 0.300, 'Plastic', bevel=0.02, **G)
    geo.box('rear_shelf', -1.420, -1.250, -0.420, 0.420, 1.120, 1.440, 'Plastic', bevel=0.020, **G)
    for s in (1, -1):       # beige corner posts at the back
        geo.sweep('post_cover', [(-1.385, s * 0.425, 1.47), (-1.350, s * 0.425, 1.75), (-1.300, s * 0.415, 2.02), (-1.270, s * 0.400, 2.19)],
                  geo.rounded(0.040, 0.044, 0.012), 'Beige', **G)


def console():
    # full beige body round the column: widest at the shoulder, drawn in towards the feet, open below for the pedals
    shape = geo.spline([(z, x, w) for z, x, w in ((0.968, -0.300, 0.160), (0.974, -0.345, 0.194), (0.998, -0.380, 0.216), (1.080, -0.408, 0.226), (1.200, -0.432, 0.236),
                        (1.320, -0.448, 0.244), (1.385, -0.453, 0.248), (1.420, -0.444, 0.246), (1.444, -0.415, 0.239), (1.456, -0.370, 0.226))], 30)
    back, n = -0.088, 48
    rows = []
    for z, x, w in shape:
        turn = [math.pi * i / n for i in range(n + 1)]
        rows.append([Vector((back + (x - back) * math.sin(t) ** 0.72, math.copysign(abs(math.cos(t)) ** 0.72, math.cos(t)) * w, z)) for t in turn])
    geo.loft('console', rows, 'Beige', **G)
    geo.box('console_foot', -0.250, -0.085, -0.180, 0.180, 0.800, 0.985, 'Plastic', bevel=0.020, **G)
    # rubber boot between the body and the column
    ribs = [(0.012 + 0.0065 * i, 0.094 - 0.0026 * i + (0.0020 if i % 2 else 0.0)) for i in range(17)]
    geo.lathe('column_boot', ribs + [(0.118, 0.034)], (-0.322, 0, 1.418), (-0.61, 0, 0.79), 'Rubber', steps=40, **G)
    # dark top with the instrument panel
    geo.loft('dash_top', [[Vector((x, a, z + b)) for a, b in geo.rounded(2 * w, h, 0.016, 3)] for x, w, z, h in
                          ((-0.075, 0.262, 1.452, 0.036), (-0.220, 0.250, 1.468, 0.046), (-0.330, 0.200, 1.470, 0.040))], 'Trim', **G)
    screens.dashboard()
    red = Sheet((-0.334, 0.062, 1.4735), (0, -1, 0), (0, 0, 1))         # hazard lights
    ring = lambda r: [(r * math.cos(math.pi * i / 12), r * math.sin(math.pi * i / 12)) for i in range(24)]
    red.block('Trim', ring(13), ((-6, 1.0), (4, 1.0), (5, 0.92)))
    red.block('Stripe', ring(10.5), ((3, 1.0), (7, 1.0), (8, 0.92)))
    red.pen('White', [(-5, -3.5), (5, -3.5), (0, 5)], 0.9, 8.5, True)
    pedals()


def pedals():
    """Clutch on the left, small pedal in the middle, two brake pedals side by side, throttle bow with the orange latch."""
    def pad(x, y, z, w, h, mat='Rubber', knobs=True):
        s = Sheet((x, y, z), (0, -1, 0), (0.62, 0, 0.78))
        s.block(mat, geo.rounded(w, h, 6, 3), ((-9, 0.95), (-7, 1.0), (0, 1.0), (1.5, 0.97)))
        if knobs:
            nx, ny = int((w - 8) / 11), int((h - 8) / 11)
            for i in range(nx):
                for j in range(ny):
                    cx, cy = (i - (nx - 1) / 2) * 11, (j - (ny - 1) / 2) * 11
                    s.block('Trim', [(cx - 3.8, cy - 3.8), (cx + 3.8, cy - 3.8), (cx + 3.8, cy + 3.8), (cx - 3.8, cy + 3.8)], ((0, 1.0), (3.2, 0.72)))
        return s
    pad(-0.425, 0.185, 0.880, 88, 58)
    geo.tube('pedal_arm', [(-0.412, 0.180, 0.884), (-0.375, 0.165, 0.915), (-0.350, 0.130, 0.965), (-0.300, 0.110, 1.010)], 0.008, 'Trim', **G)
    pad(-0.405, 0.012, 0.892, 48, 42, 'Beige', False)
    geo.tube('pedal_arm', [(-0.396, 0.012, 0.898), (-0.365, 0.012, 0.930), (-0.330, 0.012, 1.000)], 0.007, 'Trim', **G)
    for y in (-0.098, -0.180):
        pad(-0.425, y, 0.886, 74, 62)
        geo.sweep('pedal_arm', [(-0.413, y, 0.892), (-0.372, y, 0.918), (-0.340, y, 0.965), (-0.290, y, 1.020)], geo.rounded(0.012, 0.022, 0.004), 'Trim', bevel=0.001, **G)
    geo.cyl('pedal_axle', (-0.318, -0.225, 0.985), (-0.318, 0.050, 0.985), 0.011, 'Frame', steps=16, **G)
    for y in (-0.232, -0.284):
        geo.tube('bow', [(-0.280, y, 0.820), (-0.292, y, 0.920), (-0.330, y, 0.955), (-0.372, y, 0.925), (-0.388, y, 0.862), (-0.386, y, 0.812)], 0.006, 'Trim', **G)
    geo.sweep('bow_plate', [(-0.296, -0.258, 0.915), (-0.330, -0.258, 0.947), (-0.368, -0.258, 0.920), (-0.382, -0.258, 0.865)], geo.rounded(0.046, 0.006, 0.002), 'Frame', **G)
    geo.sweep('latch', geo.spline([(-0.376, -0.250, 0.902), (-0.398, -0.250, 0.895), (-0.412, -0.252, 0.868), (-0.432, -0.256, 0.848), (-0.468, -0.258, 0.838)], 14), geo.rounded(0.030, 0.010, 0.003), 'CapOrange', bevel=0.001, **G)


def steering():
    c = Vector((-0.500, 0.0, 1.655))
    axis = Vector((-0.66, 0, 0.75)).normalized()
    foot = Vector((-0.315, 0, 1.415))
    geo.tube('column', [foot, foot.lerp(c, 0.5), c - axis * 0.05], 0.0, 'Rubber', n=61, steps=20,
             radii=lambda i, n: 0.036 + 0.010 * abs(math.sin(math.pi * 9 * i / (n - 1))), **G)
    geo.cyl('column_head', c - axis * 0.080, c - axis * 0.012, 0.040, 'Trim', steps=24, **G)
    u = Vector((0, 1, 0))
    v = axis.cross(u).normalized()
    ring = [c + (u * math.cos(a) + v * math.sin(a)) * 0.178 for a in [2 * math.pi * k / 40 for k in range(41)]]
    geo.tube('wheel', ring, 0.0145, 'Trim', n=61, steps=12, **G)
    geo.lathe('wheel_hub', [(-0.016, 0.028), (0.004, 0.041), (0.011, 0.037), (0.013, 0.0)], c, axis, 'Trim', steps=28, **G)
    for a in (math.pi / 2, math.radians(220), math.radians(320)):
        e = u * math.cos(a) + v * math.sin(a)
        geo.sweep('spoke', [c + e * 0.030, c + e * 0.100 - axis * 0.004, c + e * 0.176], geo.rounded(0.034, 0.012, 0.004), 'Trim',
                  side=axis.cross(e), **G)
    a = 2.5
    e = u * math.cos(a) + v * math.sin(a)
    geo.cyl('knob', c + e * 0.178, c + e * 0.178 + axis * 0.055, 0.017, 'Trim', steps=20, **G)
    hub = Sheet(c + axis * 0.0135, (0, -1, 0), axis.cross(Vector((0, -1, 0))))      # silver triangle with the name
    hub.block('Alu', chaikin([(-37, 22), (37, 22), (0, -38)], 3), ((-4, 1.0), (1.5, 1.0), (2.5, 0.95)))
    hub.text('Trim', 'FENDT', 0, 7, 8.5, 2.95, bold=0.03, width=42)
    # left: thick lever for the driving direction with its orange key; right: lever with a rubber boot
    low = c - axis * 0.055
    geo.sweep('shuttle', [low + u * 0.030, low + u * 0.110 + axis * 0.004, low + u * 0.168 + axis * 0.010], geo.rounded(0.030, 0.034, 0.008), 'Trim', side=axis, bevel=0.002, **G)
    geo.cyl('shuttle_ring', low + u * 0.166 + axis * 0.010, low + u * 0.196 + axis * 0.012, 0.0175, 'Trim', steps=20, **G)
    geo.cyl('shuttle_key', low + u * 0.194 + axis * 0.012, low + u * 0.208 + axis * 0.013, 0.0125, 'CapOrange', steps=18, bevel=0.003, **G)
    way = [low - u * 0.030, low - u * 0.105 + axis * 0.006 - v * 0.012, low - u * 0.140 + axis * 0.012 - v * 0.028]
    geo.tube('stalk_boot', way[:2], 0.0, 'Rubber', n=31, steps=16, radii=lambda i, n: 0.017 - 0.006 * i / (n - 1) + 0.0018 * abs(math.sin(math.pi * 8 * i / (n - 1))), **G)
    geo.tube('stalk', [way[1], way[2], low - u * 0.200 + axis * 0.020 - v * 0.055], 0.0, 'Trim', n=12, radii=lambda i, n: 0.0095 + 0.004 * i / (n - 1), **G)


def chaikin(pts, times):
    """Closed outline with cut corners."""
    for _ in range(times):
        pts = [(p[0] * k + q[0] * (1 - k), p[1] * k + q[1] * (1 - k)) for p, q in zip(pts, pts[1:] + pts[:1]) for k in (0.85, 0.15)]
    return pts


def cushion(name, stations, mat, radius):
    geo.loft(name, [[Vector((x + px * b, a, z + pz * b)) for a, b in geo.rounded(w, h, min(radius, h * 0.48), 5)]
                    for x, z, w, h, px, pz in stations], mat, **G)


def seat():
    # the suspension is inside the raised middle
    geo.box('seat_base', -1.120, -0.790, -0.165, 0.165, 1.285, 1.320, 'Frame', bevel=0.010, **G)
    geo.box('seat_pan', -1.160, -0.740, -0.215, 0.215, 1.312, 1.345, 'Trim', bevel=0.012, **G)
    # cushion: middle panel and side bolsters
    cushion('seat_cushion', [(-0.700, 1.372, 0.330, 0.050, 0, 1), (-0.725, 1.383, 0.400, 0.085, 0, 1), (-0.90, 1.385, 0.430, 0.085, 0, 1),
                             (-1.080, 1.378, 0.430, 0.080, 0, 1), (-1.120, 1.376, 0.400, 0.060, 0, 1)], 'Fabric', 0.030)
    for s in (1, -1):
        geo.sweep('seat_bolster', [(-0.745, s * 0.175, 1.418), (-0.90, s * 0.188, 1.428), (-1.070, s * 0.190, 1.425)], geo.rounded(0.070, 0.046, 0.018), 'Trim', **G)
    # back rest, leaning back, with bolsters and the head part
    def back(t):
        return Vector((-1.075 - 0.150 * t, 0, 1.400 + 0.480 * t))
    d = (back(1) - back(0)).normalized()
    n = Vector((d.z, 0, -d.x))
    prof = [(0.00, 0.360, 0.060), (0.05, 0.410, 0.090), (0.35, 0.430, 0.095), (0.62, 0.400, 0.085), (0.72, 0.330, 0.075), (0.80, 0.290, 0.070),
            (0.95, 0.280, 0.062), (1.00, 0.230, 0.040)]
    geo.loft('seat_back', [[back(t) + Vector((0, a, 0)) + n * b for a, b in geo.rounded(w, h, min(0.030, h * 0.45), 5)] for t, w, h in prof], 'Fabric', **G)
    for s in (1, -1):
        geo.sweep('back_bolster', [back(t) + Vector((0, s * w, 0)) + n * 0.050 for t, w in ((0.08, 0.178), (0.30, 0.186), (0.50, 0.176), (0.64, 0.150))],
                  geo.rounded(0.060, 0.044, 0.018), 'Trim', **G)
    for t in (0.18, 0.30, 0.42, 0.54):      # stitched cross seams
        geo.sweep('seam', [back(t) + Vector((0, y, 0)) + n * 0.0475 for y in (-0.135, 0.0, 0.135)], geo.rounded(0.004, 0.004, 0.001, 1), 'Trim', side=n, **G)
    geo.box('back_shell', -1.300, -1.262, -0.120, 0.120, 1.560, 1.740, 'Trim', bevel=0.012, **G)
    for s in (1, -1):       # belt
        geo.tube('belt', [(-1.13, s * 0.225, 1.345), (-1.05, s * 0.232, 1.385), (-1.00, s * 0.228, 1.415)], 0.010, 'Trim', **G)
    geo.box('buckle', -1.012, -0.990, -0.240, -0.215, 1.405, 1.455, 'Stripe', bevel=0.004, **G)


def armrest():
    """On the driver's right, from back to front: pad, keys, valve levers, row of coloured keys, both joysticks, terminal."""
    y = -0.327                  # middle of the control module; its inner side stays clear of the seat
    geo.loft('armrest', [[Vector((x, yc + a, z + b)) for a, b in geo.rounded(w, h, 0.018, 4)] for x, yc, z, w, h in
                         ((-1.090, -0.297, 1.556, 0.095, 0.040), (-1.060, -0.298, 1.560, 0.116, 0.056), (-0.930, -0.305, 1.562, 0.130, 0.060), (-0.882, -0.310, 1.560, 0.136, 0.056))], 'Fabric', **G)
    geo.box('armrest_leg', -1.030, -0.950, -0.325, -0.245, 1.205, 1.545, 'Trim', bevel=0.012, **G)
    geo.box('module_leg', -0.800, -0.640, -0.372, -0.300, 1.205, 1.525, 'Trim', bevel=0.012, **G)
    geo.prism('key_shelf', [(-0.768, 1.506), (-0.768, 1.540), (-0.835, 1.546), (-0.888, 1.572), (-0.900, 1.540), (-0.892, 1.512)], y - 0.080, y + 0.092, 'Frame', bevel=0.006, **G)
    geo.prism('module', [(-0.578, 1.505), (-0.556, 1.530), (-0.560, 1.560), (-0.712, 1.578), (-0.756, 1.543), (-0.775, 1.500)], y - 0.100, y + 0.100, 'Frame', bevel=0.008, **G)

    row = Sheet((-0.734, y, 1.5605), (0, -1, 0), Vector((0.044, 0, 0.035)))
    for i, (mat, sign) in enumerate((('Stripe', 'swap'), ('CapOrange', 'up'), ('CapOrange', 'swap'), ('CapOrange', 'shaft'), ('CapOrange', 'down'),
                                     ('CapBlue', 'square'), ('CapBlue', 'square'), ('CapBlue', 'up'), ('CapBlue', 'down'))):
        row.key(mat, -80 + 20 * i, 0, 18, 20, sign, 'White')
    # four levers for the hydraulic valves, two yellow keys for the rear shaft
    for i in range(4):
        q = y + 0.066 - 0.044 * i
        geo.cyl('valve_axle', (-0.803, q - 0.016, 1.546), (-0.803, q + 0.016, 1.546), 0.015, 'Trim', steps=20, bevel=0.002, **G)
        geo.prism('valve', [(-0.794, 1.552), (-0.798, 1.578), (-0.806, 1.594), (-0.816, 1.597), (-0.820, 1.590), (-0.812, 1.576), (-0.811, 1.552)], q - 0.0155, q + 0.0155, 'Plastic', bevel=0.003, **G)
    top = Sheet((-0.782, y, 1.5418), (0, -1, 0), (1, 0, 0.08))
    for x in (-24, -4):
        top.key('Label', x, 0, 17, 15, 'shaft', 'Trim')
    keys = Sheet((-0.861, y + 0.006, 1.5588), (0, -1, 0), Vector((0.053, 0, -0.026)))
    for i in range(6):
        keys.key('Plastic', -62 + 24 * i, -4, 18, 18, ('up', 'down', 'swap', 'drop', 'square', 'plus')[i], 'White')
        keys.rect(('DialRed', 'DialBlue', 'DialBlue', 'DialBlue', 'DialBlue', 'DialGreen')[i], -67 + 24 * i, -57 + 24 * i, 12, 13.6, 0.5)

    multi_joystick(Vector((-0.650, y + 0.052, 1.560)))
    cross_joystick(Vector((-0.640, y - 0.050, 1.570)))


def terminal():
    geo.tube('terminal_arm', [(-0.585, -0.418, 1.475), (-0.560, -0.415, 1.610), (-0.540, -0.390, 1.705)], 0.011, 'Trim', **G)
    screens.terminal()


def multi_joystick(p):
    """Drive joystick: foot with eight keys, neck, fan-shaped head with keys, two thumb wheels and the turquoise hitch cross."""
    at = lambda x, y, z: p + Vector((x, y, z))
    geo.loft('stick_foot', [[at(x + a, b, z) for a, b in geo.rounded(l, w, r, 4)] for z, x, l, w, r in
                            ((-0.004, 0.004, 0.100, 0.088, 0.014), (0.006, 0.004, 0.098, 0.086, 0.014), (0.048, 0.018, 0.064, 0.076, 0.014), (0.056, 0.022, 0.050, 0.066, 0.014))], 'Trim', **G)
    side = Sheet(at(-0.0365, 0.0, 0.0270), (0, -1, 0), Vector((0.031, 0, 0.042)))
    for i in range(4):
        for j in range(2):
            side.key('White' if (i, j) == (0, 1) else 'CapOrange', -27 + 18 * i, -9 + 18 * j, 16.5, 16.5, ('swap', 'shaft', 'up', 'square', 'plus', 'down', 'swap', 'field')[i + 4 * j], 'Trim' if (i, j) == (0, 1) else 'White')
    geo.loft('stick_neck', [[at(x + a, b, z) for a, b in geo.rounded(l, w, 0.011, 4)] for z, x, l, w in
                            ((0.050, 0.024, 0.048, 0.062), (0.068, 0.026, 0.036, 0.046), (0.090, 0.026, 0.032, 0.036), (0.112, 0.034, 0.028, 0.036))], 'Plastic', **G)
    head = Sheet(at(0.026, 0.002, 0.140), (0.05, -1, 0), Vector((0.62, 0, 0.76)))
    fan = chaikin([(-50, 6), (-42, 36), (-6, 50), (34, 46), (52, 30), (44, 4), (22, -18), (17, -52), (-13, -52), (-18, -20)], 2)
    head.block('Trim', fan, ((-24, 0.70), (-19, 0.88), (-8, 1.0), (-2, 1.0), (0, 0.975)))
    for x, y, sign in ((-20, 36, 'up'), (24, 37, 'swap'), (38, 22, 'square'), (2, -40, 'square')):
        head.key('White', x, y, 14, 14, sign)
    # hitch cross: up, down and two side keys
    head.key('CapTeal', 1, 17, 13, 17, 'up')
    head.key('CapTeal', 5, -5, 13, 17, 'down')
    head.key('CapTeal', 20, 4, 14, 14, 'plus')
    head.key('CapTeal', -14, -3, 14, 14, 'plus')
    for x, y, mat in ((-34, 14, 'Label'), (3, 37, 'Stripe')):      # thumb wheels for the valves
        axle = head.r
        geo.cyl('thumb', head.at(x, y, 0) - axle * 0.005, head.at(x, y, 0) + axle * 0.005, 0.0075, 'Rubber', steps=14, bevel=0.0012, **G)
        for d in (-8, 8):
            head.rect(mat, x + d - 1, x + d + 1, y - 4, y + 4, 0.5)


def cross_joystick(p):
    """Second joystick for two valves on a round boot."""
    geo.lathe('cross_boot', [(-0.004, 0.036), (0.006, 0.035), (0.010, 0.029), (0.016, 0.031), (0.020, 0.024), (0.026, 0.026), (0.030, 0.018), (0.036, 0.015), (0.040, 0.0)], p, (0, 0, 1), 'Rubber', steps=32, **G)
    geo.loft('cross_stick', [[p + Vector((x + a, 0.002 + b, z)) for a, b in geo.rounded(l, w, 0.0115, 4)] for z, x, l, w in
                             ((0.034, 0.0, 0.028, 0.028), (0.070, 0.004, 0.033, 0.032), (0.100, 0.004, 0.040, 0.037), (0.122, -0.002, 0.046, 0.042), (0.132, -0.006, 0.040, 0.036), (0.137, -0.008, 0.026, 0.025))], 'Trim', **G)
    geo.lathe('cross_top', [(0.0, 0.010), (0.004, 0.010), (0.006, 0.0075), (0.012, 0.0085), (0.014, 0.0)], p + Vector((-0.008, 0.002, 0.135)), (-0.2, 0, 1), 'Plastic', steps=20, **G)
    s = Sheet(p + Vector((-0.0207, 0.002, 0.111)), (0, -1, 0), Vector((-0.38, 0, 0.92)))
    s.key('White', 0, -4, 13, 11, 'swap')
    screens.glyph(s, 'plus', 'CapTeal', (0, 6), 7, 0.6)


def headliner():
    geo.loft('headliner', [[Vector((x, y, z)) for y, z in ((-w, 2.196), (-w + 0.05, z0), (w - 0.05, z0), (w, 2.196))] for x, w, z0 in
                           ((-0.240, 0.400, 2.168), (-0.420, 0.420, 2.150), (-1.050, 0.420, 2.150), (-1.270, 0.400, 2.168))], 'Beige', bevel=0.010, **G)
    for s in (1, -1):       # air vents and speakers
        for x in (-0.36, -0.62):
            geo.lathe('vent', [(0.0, 0.036), (0.010, 0.033), (0.008, 0.028), (0.004, 0.0)], (x, s * 0.300, 2.152), (0, 0, -1), 'Trim', steps=24, **G)
        geo.lathe('speaker', [(0.0, 0.052), (0.008, 0.049), (0.006, 0.0)], (-1.120, s * 0.290, 2.152), (0, 0, -1), 'Trim', steps=28, **G)
    geo.cyl('blind', (-0.215, -0.380, 2.172), (-0.215, 0.380, 2.172), 0.022, 'Trim', steps=20, **G)      # rolled up sun blind
    geo.box('blind_cloth', -0.226, -0.222, -0.370, 0.370, 2.075, 2.170, 'Fabric', bevel=0.001, **G)
    # inner mirror and a small roof terminal
    geo.tube('mirror_stalk', [(-0.245, -0.180, 2.160), (-0.250, -0.180, 2.10), (-0.265, -0.180, 2.06)], 0.006, 'Trim', **G)
    geo.box('inner_mirror', -0.290, -0.262, -0.255, -0.105, 2.005, 2.070, 'Trim', bevel=0.010, **G)
    geo.box('radio', -0.520, -0.420, 0.045, 0.225, 2.095, 2.155, 'Trim', bevel=0.012, **G)
