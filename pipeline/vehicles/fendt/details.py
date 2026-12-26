"""Attached parts: mirrors, lamps, wipers, intake hose, engine sides, tanks, steps and both linkages."""
import math
from mathutils import Vector
import geo
from measures import REAR_GREEN, FRONT_TIP_X, AXLE_F_X, AXLE_F_Z


def build():
    for s in (1, -1):
        mirror(s)
        pillar_lamps(s)
        tail_lamp(s)
        guide_ring(s)
        warning_label(s)
        bellows_strip(s)
        steps(s)
        engine_side(s)
    wipers()
    intake()
    tanks()
    front_linkage()
    rear_linkage()
    hydraulics()


def eye(name, c, axis, r, width, mat='Chrome', hole=0.5, group='Body'):
    """Ball end: a ring with the ball inside."""
    h = width / 2
    geo.lathe(name, [(-h * 0.7, r * 0.72), (-h, r * 0.86), (-h * 0.6, r), (h * 0.6, r), (h, r * 0.86), (h * 0.7, r * 0.72), (-h * 0.7, r * 0.72)],
              c, axis, mat, steps=32, group=group)
    geo.lathe(name, [(-h * 1.1, r * hole * 0.9), (-h * 0.75, r * 0.66), (0, r * 0.76), (h * 0.75, r * 0.66),
                     (h * 1.1, r * hole * 0.9), (h * 0.9, r * hole * 0.75), (-h * 0.9, r * hole * 0.75),
                     (-h * 1.1, r * hole * 0.9)], c, axis, 'Frame', steps=24, group=group)


def screw(p, axis, r=0.007, mat='Frame'):
    p, a = Vector(p), Vector(axis).normalized()
    geo.cyl('screw', p, p + a * r * 0.9, r, mat, steps=6, bevel=0.001)


# ---------------------------------------------------------------- cab outside

def mirror(s):
    for z in (1.975, 2.08):
        geo.box('arm_clamp', -0.075, -0.030, s * 0.480, s * 0.520, z - 0.022, z + 0.022, 'Trim', bevel=0.006)
    with geo.part('Mirror' + ('L' if s > 0 else 'R')):
        geo.tube('mirror_arm', [(-0.055, s * 0.500, 1.965), (-0.030, s * 0.512, 2.10), (-0.010, s * 0.520, 2.205),
                                (0.005, s * 0.550, 2.236), (0.025, s * 0.66, 2.246), (0.035, s * 0.752, 2.240),
                                (0.040, s * 0.776, 2.205), (0.040, s * 0.778, 2.085)], 0.0105, 'Trim', n=40, steps=12)
        # rounded housing, bulged at the front
        outl = []
        for x, k in ((-0.030, 0.97), (-0.020, 1.0), (0.012, 0.985), (0.038, 0.86), (0.052, 0.60)):
            outl.append([Vector((x, s * (0.682 + a * k), 2.095 + b * k)) for a, b in geo.rounded(0.150, 0.245, 0.030, 5)])
        geo.loft('mirror', outl, 'Trim')
        outl = [[Vector((x, s * (0.682 + a), 2.095 + b)) for a, b in geo.rounded(0.134, 0.228, 0.024, 5)] for x in (-0.028, -0.0325)]
        geo.loft('mirror_glass', outl, 'Chrome')
        geo.tube('mirror_joint', [(0.035, s * 0.778, 2.10), (0.022, s * 0.745, 2.10)], 0.017, 'Trim')


def pillar_lamps(s):
    # upright light bar and the round work lamp under it
    geo.box('bar_case', -0.075, -0.040, s * 0.497, s * 0.527, 1.985, 2.165, 'Trim', bevel=0.006)
    for k in range(8):
        geo.cyl('bar_led', (-0.040, s * 0.512, 2.000 + 0.0215 * k), (-0.036, s * 0.512, 2.000 + 0.0215 * k), 0.0085, 'Led',
                steps=12, bevel=0.001)
    geo.box('bar_lens', -0.038, -0.034, s * 0.501, s * 0.523, 1.989, 2.161, 'Lens', bevel=0.0015, group='Glass')
    c = (-0.030, s * 0.556, 1.925)
    geo.lathe('work_case', [(-0.045, 0.0), (-0.045, 0.020), (-0.020, 0.037), (0.010, 0.041), (0.016, 0.038), (0.010, 0.033)],
              c, (1, 0, 0), 'Trim', steps=32)
    geo.lathe('work_bowl', [(0.010, 0.033), (-0.004, 0.022), (-0.008, 0.0)], c, (1, 0, 0), 'Chrome', steps=24)
    geo.lathe('work_bulb', [(-0.008, 0.012), (0.000, 0.010), (0.002, 0.0)], c, (1, 0, 0), 'Led', steps=16)
    geo.lathe('work_lens', [(0.012, 0.034), (0.017, 0.020), (0.018, 0.0)], c, (1, 0, 0), 'Lens', steps=24, group='Glass')
    geo.tube('work_arm', [(-0.050, s * 0.556, 1.900), (-0.060, s * 0.530, 1.860), (-0.080, s * 0.505, 1.850)], 0.010, 'Trim')
    # grab handle on the pillar
    geo.tube('grab', [(-0.095, s * 0.500, 1.835), (-0.066, s * 0.527, 1.815), (-0.056, s * 0.530, 1.70),
                      (-0.066, s * 0.524, 1.625), (-0.085, s * 0.500, 1.610)], 0.011, 'Trim')
    # hinges under the door
    for x in (-0.150, -0.385):
        geo.box('door_hinge', x - 0.030, x + 0.030, s * 0.470, s * 0.500, 0.742, 0.768, 'Paint', bevel=0.005)


def tail_lamp(s):
    geo.loft('tail_case', [[Vector((x, s * (0.462 + a * k), z + b * k)) for a, b in geo.rounded(0.134, 0.176, 0.014, 3)]
                           for x, k, z in ((-1.430, 0.92, 1.440), (-1.515, 1.0, 1.434), (-1.528, 0.95, 1.433))], 'Cast')
    geo.box('tail_recess', -1.534, -1.522, s * 0.478, s * 0.512, 1.364, 1.504, 'Trim', bevel=0.005)
    for k in range(9):
        geo.cyl('tail_led', (-1.533, s * 0.495, 1.376 + 0.0145 * k), (-1.537, s * 0.495, 1.376 + 0.0145 * k), 0.0062,
                'LensRed' if k < 5 else 'LensAmber', steps=10, bevel=0.001)
    geo.box('tail_lens', -1.541, -1.536, s * 0.480, s * 0.510, 1.366, 1.502, 'Lens', bevel=0.002, group='Glass')
    for z in (1.374, 1.492):
        screw((-1.528, s * 0.415, z), (-1, 0, 0), 0.006, 'Trim')


def guide_ring(s):
    """Hose guide beside the nose."""
    x, y, z = 1.235, s * 0.372, 1.150
    ring = [(x, y + 0.052 * math.cos(a), z + 0.052 * math.sin(a)) for a in [2 * math.pi * k / 24 for k in range(25)]]
    geo.tube('ring', ring, 0.0055, 'Frame', n=36, steps=8)
    geo.tube('ring_stay', [(x, y, z - 0.052), (x, y, 1.02), (x, y, 0.935), (x + 0.01, y - s * 0.012, 0.905),
                           (x + 0.05, y - s * 0.115, 0.868)], 0.0075, 'Frame', n=24, steps=8)
    geo.box('ring_foot', x - 0.010, x + 0.010, y - 0.009, y + 0.009, z - 0.105, z - 0.045, 'Frame', bevel=0.003)


def warning_label(s):
    """Yellow label with a white header on the sloping back of the mudguard: three rows of simple pictograms."""
    line = [p for p in geo.spline(REAR_GREEN, 400) if p.x < -1.45]
    start = min(range(len(line)), key=lambda i: abs(line[i].y - 1.345))
    run = [0.0]
    for p, q in zip(line[start:], line[start + 1:]):
        run.append(run[-1] + (q - p).length)

    def at(u, v, lift):
        """u across (0..1, left to right seen from behind), v down along the slope in metres."""
        i = max(k for k in range(len(run) - 1) if k == 0 or run[k] <= v)
        p, q = line[start + i], line[start + i + 1]
        t = (q - p).normalized()
        p = p + t * (v - run[i])
        n = Vector((t.y, -t.x)) if t.y < 0 else Vector((-t.y, t.x))
        if n.x > 0:
            n = -n
        y = s * 0.318 + 0.052 - 0.104 * u
        return Vector((p.x + n.x * lift, y, p.y + n.y * lift))

    def sheet(u0, u1, v0, v1, mat, lift):
        rows = [[at(u0 + (u1 - u0) * i / 2, v0 + (v1 - v0) * k / 6, lift) for i in range(3)] for k in range(7)]
        geo.grid('label', rows, mat, group='Badges', facing=(-1, 0, 0.5))

    def shape(points, u, v, lift=0.0078):
        """Flat black figure; points in millimetres around (u, v), up is positive."""
        geo.obj('sign', [at(u + x / 104.0, v - y / 1000.0, lift) for x, y in points], [tuple(range(len(points)))], 'Trim',
                group='Badges', smooth=False, facing=(-1, 0, 0.5))

    def triangle(u, v):
        out = [(-16, -11), (16, -11), (0, 16)]
        inn = [(-11, -8), (11, -8), (0, 10)]
        for i in range(3):
            j = (i + 1) % 3
            shape([out[i], out[j], inn[j], inn[i]], u, v)

    def disc(x, y, rad, u, v):
        shape([(x + rad * math.cos(math.pi * k / 5), y + rad * math.sin(math.pi * k / 5)) for k in range(10)], u, v)
    sheet(0, 1, 0.0, 0.040, 'White', 0.0055)
    sheet(0, 1, 0.040, 0.166, 'Label', 0.0055)
    shape([(-9, -7), (9, -7), (0, 8)], 0.80, 0.021)
    for x0, x1, v in ((0.08, 0.55, 0.012), (0.08, 0.48, 0.020), (0.08, 0.52, 0.028)):
        sheet(x0, x1, v, v + 0.0022, 'Trim', 0.0078)
    for v in (0.081, 0.123):            # thin lines between the rows and columns
        sheet(0.03, 0.97, v, v + 0.0016, 'Trim', 0.0078)
    for k, v in enumerate((0.061, 0.103, 0.145)):
        triangle(0.27, v)
        if k == 0:                      # hand under a load, open book
            shape([(-5, -6), (6, -6), (3, 0), (-2, 2)], 0.27, v)
            shape([(-15, -9), (0, -5), (0, 6), (-15, 2)], 0.74, v)
            shape([(2, -5), (15, -9), (15, 2), (2, 6)], 0.74, v)
        elif k == 1:                    # person between machine and implement
            disc(0, 3, 2.6, 0.27, v)
            shape([(-3, -7), (3, -7), (2, 0), (-2, 0)], 0.27, v)
            for x in (-12, 4):
                disc(x, 9, 3.4, 0.74, v)
                shape([(x - 4, -10), (x + 4, -10), (x + 3, 5), (x - 3, 5)], 0.74, v)
            shape([(11, -10), (14, -10), (14, 10), (11, 10)], 0.74, v)
        else:                           # turning shaft, padlock
            disc(0, -2, 4.5, 0.27, v)
            shape([(-8, -10), (8, -10), (8, 2), (-8, 2)], 0.76, v)
            shape([(-6, 2), (-3.5, 2), (-3.5, 9), (-6, 9)], 0.76, v)
            shape([(3.5, 2), (6, 2), (6, 9), (3.5, 9)], 0.76, v)
            shape([(-6, 9), (6, 9), (4, 12), (-4, 12)], 0.76, v)


def bellows_strip(s):
    """Ribbed rubber strip between bonnet and cab."""
    for k in range(13):
        z = 1.135 + 0.030 * k
        geo.box('bellow', -0.030, 0.026, s * 0.232, s * (0.286 + 0.004 * (k % 2)), z, z + 0.021, 'Rubber', bevel=0.005)


def steps(s):
    """Two trays below the door, held by side plates."""
    for z, y1 in ((0.545, 0.580), (0.335, 0.612)):
        geo.box('tread', -0.430, -0.120, s * 0.440, s * y1, z, z + 0.022, 'Frame', bevel=0.006)
        geo.box('tread_lip', -0.430, -0.120, s * (y1 - 0.012), s * (y1 + 0.004), z - 0.012, z + 0.030, 'Frame', bevel=0.004)
        for k in range(9):
            x = -0.415 + 0.034 * k
            geo.box('tooth', x, x + 0.016, s * 0.460, s * (y1 - 0.020), z + 0.020, z + 0.028, 'Trim', bevel=0.002)
    for x in (-0.430, -0.128):
        geo.prism('step_side', [(x, 0.720), (x + 0.012, 0.720), (x + 0.012, 0.330), (x, 0.330)], s * 0.440, s * 0.505,
                  'Frame', bevel=0.003)


def wipers():
    # windscreen
    geo.sweep('wiper_blade', [(-0.052, -0.360, 1.722), (-0.026, -0.24, 1.718), (-0.010, -0.12, 1.712), (-0.004, -0.010, 1.706)],
              geo.rounded(0.012, 0.020, 0.004), 'Rubber', side=(1, 0, 0))
    geo.tube('wiper_arm', [(-0.018, -0.190, 1.716), (0.006, -0.06, 1.700), (0.008, 0.060, 1.684), (-0.004, 0.105, 1.682)], 0.007, 'Trim')
    geo.lathe('wiper_pivot', [(-0.015, 0.0), (-0.015, 0.020), (0.016, 0.018), (0.020, 0.0)], (-0.014, 0.105, 1.682), (1, 0, 0), 'Trim', steps=20)
    # rear window
    with geo.part('Boot'):
        geo.box('wiper_motor', -1.398, -1.352, 0.135, 0.265, 2.085, 2.135, 'Trim', bevel=0.010)
        geo.tube('wiper_arm', [(-1.405, 0.165, 2.105), (-1.425, 0.160, 2.04), (-1.445, 0.150, 1.90)], 0.006, 'Trim')
        geo.sweep('wiper_blade', [(-1.408, 0.165, 2.060), (-1.437, 0.155, 1.90), (-1.466, 0.140, 1.70)],
                  geo.rounded(0.014, 0.010, 0.003), 'Rubber', side=(0, 1, 0))
        for s in (1, -1):       # speaker like vents and hinge blocks at the top of the rear window
            geo.box('rear_hinge', -1.392, -1.340, s * 0.385, s * 0.425, 2.075, 2.165, 'Trim', bevel=0.010)
            geo.cyl('rear_knob', (-1.410, s * 0.375, 1.985), (-1.436, s * 0.375, 1.985), 0.019, 'Trim', steps=20)


# ---------------------------------------------------------------- engine bay

def intake():
    """Corrugated hose out of the bonnet, down to the upright filter canister on the left."""
    with geo.part('Bonnet'):
        geo.tube('opening', [(0.575, 0.292, 1.415), (0.585, 0.306, 1.468), (0.540, 0.306, 1.512), (0.480, 0.306, 1.498),
                             (0.455, 0.300, 1.440), (0.462, 0.298, 1.410)], 0.016, 'Trim', n=30)
        geo.lathe('opening_in', [(0.0, 0.0), (0.006, 0.060), (-0.030, 0.064)], (0.522, 0.306, 1.446), (0, 1, 0), 'Rubber', steps=28, facing=(0, 1, 0))
    # inside the bonnet the hose goes on to the engine
    geo.tube('hose_in', [(0.520, 0.288, 1.462), (0.516, 0.250, 1.440), (0.500, 0.215, 1.360), (0.480, 0.190, 1.280)], 0.038, 'Rubber', steps=16)
    path = [(0.520, 0.285, 1.462), (0.522, 0.340, 1.440), (0.524, 0.368, 1.375), (0.520, 0.375, 1.27), (0.500, 0.384, 1.16),
            (0.450, 0.398, 1.04), (0.385, 0.412, 0.93), (0.345, 0.420, 0.865)]
    geo.tube('hose', path, 0.0, 'Rubber', n=112, steps=16, radii=lambda i, n: 0.0415 + (0.0018 if i % 3 == 0 else 0.0))
    geo.lathe('clamp', [(-0.010, 0.046), (0.010, 0.046)], (0.352, 0.418, 0.880), (-0.45, 0.09, -0.85), 'Chrome', steps=28,
              solidify=0.003)
    c = (0.322, 0.425, 0.0)
    geo.lathe('canister', [(0.850, 0.0), (0.850, 0.050), (0.842, 0.088), (0.795, 0.108), (0.780, 0.112), (0.774, 0.117),
                           (0.762, 0.117), (0.756, 0.112), (0.560, 0.112), (0.552, 0.116), (0.540, 0.116), (0.532, 0.112),
                           (0.425, 0.112), (0.412, 0.106), (0.410, 0.0)], c, (0, 0, 1), 'Plastic', steps=48)
    geo.tube('outlet', [(0.300, 0.455, 0.500), (0.296, 0.500, 0.465), (0.290, 0.540, 0.415), (0.288, 0.548, 0.392)], 0.036, 'Trim',
             steps=20)
    for z in (0.60, 0.72):
        geo.box('canister_band', 0.215, 0.330, 0.20, 0.335, z, z + 0.026, 'Frame', bevel=0.004)


def engine_side(s):
    """Pipes, filters, pumps and castings; the two sides differ."""
    left = s > 0
    y = 0.150
    # louvred box under the bonnet edge
    geo.box('shield', 0.545, 0.905, s * 0.205, s * 0.248, 0.955, 1.046, 'Plastic', bevel=0.006)
    for k in range(13):
        x = 0.560 + 0.026 * k
        geo.box('shield_rib', x, x + 0.010, s * 0.246, s * 0.256, 0.962, 1.034, 'Plastic', bevel=0.002)
    # block ribs, bolts, sump flange
    geo.box('flange', 0.16, 0.86, s * 0.12, s * 0.168, 0.552, 0.572, 'Frame', bevel=0.004)
    for k in range(9):
        screw((0.19 + 0.08 * k, s * 0.166, 0.562), (0, s, 0), 0.009, 'Frame')
        if k < 8:
            geo.box('block_rib', 0.205 + 0.08 * k, 0.217 + 0.08 * k, s * 0.145, s * 0.160, 0.58, 0.90, 'Frame', bevel=0.003)
    for k in range(4):
        x = 0.27 + 0.15 * k
        geo.tube('runner', [(x, s * 0.12, 0.985), (x + 0.004, s * 0.175, 0.975), (x + 0.010, s * 0.196, 0.93)], 0.023, 'Frame')
        geo.tube('fuel', [(x + 0.03, s * 0.10, 1.045), (x + 0.045, s * 0.165, 1.035), (x + 0.07, s * 0.188, 0.985),
                          (x + 0.10, s * 0.176, 0.905)], 0.0042, 'Chrome', steps=8)
    geo.tube('manifold', [(0.20, s * 0.198, 0.905), (0.45, s * 0.205, 0.905), (0.80, s * 0.198, 0.905)], 0.032, 'Frame', steps=16)
    # hoses and pipes that run along the side
    runs = [([(0.12, 0.19, 1.00), (0.24, 0.235, 0.985), (0.42, 0.235, 0.955), (0.62, 0.22, 0.960), (0.95, 0.20, 0.99)], 0.0085, 'Rubber'),
            ([(0.12, 0.20, 0.80), (0.28, 0.23, 0.79), (0.45, 0.225, 0.74), (0.70, 0.20, 0.70), (0.95, 0.17, 0.72)], 0.0130, 'Rubber'),
            ([(0.10, 0.18, 0.62), (0.30, 0.215, 0.60), (0.55, 0.205, 0.64), (0.78, 0.19, 0.60), (1.00, 0.15, 0.63)], 0.0075, 'Frame'),
            ([(0.10, 0.18, 0.645), (0.30, 0.215, 0.625), (0.55, 0.205, 0.665), (0.78, 0.19, 0.625), (1.00, 0.15, 0.655)], 0.0075, 'Frame'),
            ([(0.60, 0.15, 0.88), (0.66, 0.225, 0.86), (0.78, 0.235, 0.88), (0.90, 0.215, 0.93), (1.02, 0.19, 0.95)], 0.0260, 'Rubber'),
            ([(0.20, 0.17, 0.86), (0.205, 0.225, 0.83), (0.215, 0.22, 0.70), (0.30, 0.19, 0.62)], 0.0100, 'Rubber')]
    for pts, r, mat in runs:
        dx = 0.0 if left else 0.035
        geo.tube('run', [(x + dx, s * yy, z) for x, yy, z in pts], r, mat, steps=10)
    if left:
        engine_left()
    else:
        engine_right()


def pipe(points, r, mat='Frame', clamps=(), steps=16):
    """Pipe with collars at the given fractions of its length."""
    geo.tube('pipe', points, r, mat, steps=steps)
    path = geo.spline(points, 41)
    for f in clamps:
        i = min(max(int(f * 40), 1), 39)
        d = (path[i + 1] - path[i - 1]).normalized()
        geo.cyl('pipe_collar', path[i] - d * 0.007, path[i] + d * 0.007, r * 1.22, 'Cast', steps=20, bevel=0.0015)


def engine_left():
    """Filters, wiring and the ribbed charge air pipe under the bonnet edge."""
    path = [(0.900, 0.235, 0.955), (0.800, 0.262, 0.948), (0.700, 0.268, 0.950), (0.655, 0.262, 0.975), (0.640, 0.235, 1.010)]
    geo.tube('charge_pipe', path, 0.0, 'Rubber', n=60, steps=14, radii=lambda i, n: 0.027 + (0.0025 if i % 4 < 2 else 0.0))
    geo.cyl('oil_filter', (0.545, 0.250, 0.560), (0.545, 0.250, 0.715), 0.041, 'Trim', steps=32)
    for k in range(10):
        an = 2 * math.pi * k / 10
        geo.box('filter_flat', 0.545 + 0.040 * math.cos(an) - 0.005, 0.545 + 0.040 * math.cos(an) + 0.005,
                0.250 + 0.040 * math.sin(an) - 0.005, 0.250 + 0.040 * math.sin(an) + 0.005, 0.562, 0.590, 'Trim', bevel=0.001)
    geo.cyl('oil_filter_head', (0.545, 0.243, 0.715), (0.545, 0.243, 0.765), 0.050, 'Frame', steps=28)
    geo.cyl('fuel_filter', (0.430, 0.262, 0.850), (0.430, 0.262, 0.985), 0.034, 'Trim', steps=28)
    geo.cyl('fuel_filter_head', (0.430, 0.255, 0.985), (0.430, 0.255, 1.020), 0.040, 'Frame', steps=28)
    geo.cyl('filler_neck', (0.612, 0.232, 0.900), (0.618, 0.258, 0.940), 0.021, 'Trim', steps=20)
    geo.cyl('filler_cap', (0.618, 0.258, 0.940), (0.622, 0.274, 0.962), 0.026, 'Plate', steps=20, bevel=0.004)
    geo.box('filler_cap_grip', 0.603, 0.641, 0.262, 0.272, 0.952, 0.970, 'Plate', bevel=0.003)
    # bracket plate with plugs and switches
    geo.box('bracket', 0.480, 0.512, 0.215, 0.262, 0.480, 0.880, 'Frame', bevel=0.004)
    geo.box('bracket', 0.500, 0.700, 0.238, 0.250, 0.800, 0.900, 'Frame', bevel=0.004)
    for i in range(4):
        for j in range(2):
            geo.box('connector', 0.525 + 0.042 * i, 0.553 + 0.042 * i, 0.248, 0.272 + 0.006 * ((i + j) % 2), 0.808 + 0.044 * j, 0.840 + 0.044 * j,
                    'Trim' if (i + j) % 3 else 'Cast', bevel=0.004)
            geo.tube('wire', [(0.539 + 0.042 * i, 0.268, 0.812 + 0.044 * j), (0.560 + 0.040 * i, 0.285, 0.780 + 0.02 * j),
                              (0.600 + 0.040 * i, 0.262, 0.740 + 0.02 * j)], 0.0045, 'Rubber', steps=8)
    for k in range(5):                  # bundle that sweeps down to the frame
        d = 0.013 * k
        geo.tube('harness', [(0.900, 0.205, 0.900 - d), (0.800, 0.250, 0.868 - d), (0.700, 0.262, 0.785 - d), (0.620, 0.262, 0.690 - d * 1.2),
                             (0.510, 0.268, 0.655 - d), (0.380, 0.230, 0.640 - d)], 0.0052, 'Rubber' if k % 2 else 'Frame', steps=8)
    pipe([(0.760, 0.215, 0.560), (0.740, 0.246, 0.640), (0.690, 0.250, 0.700), (0.660, 0.225, 0.770)], 0.015, 'Frame', (0.12, 0.88))
    pipe([(0.380, 0.205, 0.560), (0.420, 0.240, 0.620), (0.430, 0.248, 0.740), (0.440, 0.225, 0.850)], 0.013, 'Frame', (0.15, 0.6))
    pipe([(0.880, 0.190, 0.650), (0.830, 0.232, 0.690), (0.830, 0.236, 0.780), (0.880, 0.205, 0.850)], 0.018, 'Rubber', (0.12, 0.88))
    geo.cyl('valve_red', (0.250, 0.235, 0.812), (0.240, 0.285, 0.835), 0.020, 'Stripe', steps=20, bevel=0.004)
    geo.cyl('valve', (0.300, 0.205, 0.830), (0.300, 0.262, 0.830), 0.022, 'Trim', steps=20)
    geo.box('ecu', 0.720, 0.870, 0.150, 0.222, 0.580, 0.690, 'Frame', bevel=0.008)
    for k in range(6):
        geo.box('ecu_fin', 0.735 + 0.022 * k, 0.742 + 0.022 * k, 0.220, 0.232, 0.590, 0.680, 'Frame', bevel=0.001)


def engine_right():
    """Coolant pipes in S curves, turbo charger, covers and hydraulic lines, placed from the right side photo."""
    y = -0.262
    pipe([(0.340, y + 0.02, 0.985), (0.385, y, 0.952), (0.440, y - 0.006, 0.935), (0.462, y - 0.004, 0.880), (0.430, y, 0.845), (0.402, y, 0.800),
          (0.400, y, 0.745), (0.360, y + 0.004, 0.722), (0.260, y + 0.030, 0.720)], 0.0185, 'Frame', (0.10, 0.34, 0.60, 0.80))
    pipe([(0.560, y + 0.03, 0.900), (0.535, y, 0.862), (0.490, y - 0.004, 0.842), (0.478, y - 0.004, 0.790), (0.500, y, 0.752), (0.535, y, 0.735),
          (0.545, y, 0.685), (0.515, y + 0.004, 0.625), (0.440, y + 0.006, 0.602), (0.270, y + 0.02, 0.572)], 0.0185, 'Frame', (0.10, 0.30, 0.47, 0.66, 0.88))
    pipe([(0.640, y, 0.925), (0.560, y - 0.004, 0.948), (0.500, y - 0.006, 0.962), (0.430, y, 0.985), (0.350, y + 0.02, 1.000)], 0.0095, 'Cast', (0.5,))
    pipe([(0.300, y + 0.02, 0.690), (0.360, y - 0.012, 0.680), (0.420, y - 0.014, 0.660), (0.470, y - 0.006, 0.670)], 0.0110, 'Rubber', (0.5,))
    for k in range(3):
        geo.tube('line', [(0.300, y + 0.012, 0.640 - 0.016 * k), (0.380, y - 0.016, 0.632 - 0.016 * k), (0.430, y - 0.018, 0.575 - 0.010 * k),
                          (0.560, y + 0.010, 0.545 - 0.010 * k)], 0.0055, 'Rubber' if k == 1 else 'Frame', steps=8)
    # turbo charger with the pale wheel cover
    c = (0.620, -0.225, 0.845)
    geo.lathe('turbo', [(-0.040, 0.0), (-0.040, 0.030), (-0.034, 0.052), (-0.012, 0.063), (0.014, 0.060), (0.030, 0.044), (0.040, 0.030), (0.062, 0.028)],
              c, (1, 0, 0), 'Frame', steps=40)
    geo.lathe('turbo_ring', [(-0.0015, 0.0645), (0.008, 0.0645)], c, (1, 0, 0), 'Cast', steps=40, solidify=0.003)
    geo.box('turbo_tag', 0.604, 0.624, -0.292, -0.286, 0.832, 0.872, 'White', bevel=0.001, group='Badges')
    pipe([(0.680, -0.225, 0.845), (0.730, -0.235, 0.842), (0.765, -0.235, 0.880), (0.800, -0.215, 0.955)], 0.026, 'Rubber', (0.12, 0.9), 20)
    # folded metal box and slim heat shield below the louvres
    geo.box('cover_box', 0.625, 0.765, -0.285, -0.225, 0.892, 0.962, 'Frame', bevel=0.004)
    geo.box('cover_lid', 0.618, 0.772, -0.292, -0.222, 0.952, 0.968, 'Cast', bevel=0.003)
    geo.cyl('alternator', (0.750, -0.205, 0.705), (0.870, -0.205, 0.705), 0.064, 'Frame', steps=36)
    for k in range(14):
        an = 2 * math.pi * k / 14
        geo.box('alt_fin', 0.770, 0.850, -0.205 + 0.062 * math.cos(an) - 0.004, -0.205 + 0.062 * math.cos(an) + 0.004,
                0.705 + 0.062 * math.sin(an) - 0.004, 0.705 + 0.062 * math.sin(an) + 0.004, 'Frame', bevel=0.001)
    geo.box('gear_case', 0.300, 0.380, -0.250, -0.180, 0.780, 0.900, 'Frame', bevel=0.012)
    for z in (0.800, 0.840, 0.880):
        screw((0.340, -0.250, z), (0, -1, 0), 0.010, 'Cast')
    geo.cyl('starter', (0.560, -0.215, 0.600), (0.720, -0.215, 0.600), 0.040, 'Trim', steps=28)
    geo.cyl('starter_coil', (0.580, -0.252, 0.650), (0.690, -0.252, 0.650), 0.021, 'Trim', steps=20)
    geo.tube('exhaust', [(0.560, -0.200, 0.800), (0.565, -0.215, 0.700), (0.600, -0.205, 0.540), (0.600, -0.200, 0.440)], 0.030, 'Frame', steps=18)
    for x, z in ((0.300, 0.610), (0.340, 0.550), (0.455, 0.700), (0.560, 0.790)):
        geo.cyl('union', (x, -0.235, z), (x, -0.282, z), 0.013, 'Cast', steps=6, bevel=0.002)


def ribbed(name, outline, s, y0, y1, zs, x0, x1):
    geo.prism(name, outline, s * y0, s * y1, 'Plastic', bevel=0.022)
    for z in zs:
        geo.box('rib', x0(z), x1(z), s * (y1 - 0.012), s * (y1 + 0.007), z, z + 0.012, 'Plastic', bevel=0.004)


def tanks():
    # left: tall tank beside the cab, its foot runs back under the door
    ribbed('tank', [(-0.050, 0.400), (0.175, 0.400), (0.190, 0.640), (0.205, 1.080), (0.150, 1.205), (0.040, 1.215),
                    (-0.045, 1.190)], 1, 0.215, 0.500, [0.50 + 0.085 * k for k in range(8)],
           lambda z: -0.030, lambda z: 0.158 + 0.03 * (z - 0.45))
    geo.cyl('filler', (0.030, 0.410, 1.205), (0.030, 0.410, 1.262), 0.044, 'Trim', steps=32)
    for k in range(16):
        a = 2 * math.pi * k / 16
        geo.box('filler_grip', 0.030 + 0.043 * math.cos(a) - 0.004, 0.030 + 0.043 * math.cos(a) + 0.004,
                0.410 + 0.043 * math.sin(a) - 0.004, 0.410 + 0.043 * math.sin(a) + 0.004, 1.222, 1.258, 'Trim', bevel=0.001)
    geo.lathe('blue_cap', [(0.0, 0.026), (0.022, 0.024), (0.026, 0.0)], (0.115, 0.390, 1.208), (0.25, 0, 1), 'CapBlue', steps=24)
    geo.prism('underbox', [(-0.440, 0.430), (-0.060, 0.400), (-0.060, 0.735), (-0.440, 0.735)], 0.200, 0.455, 'Plastic', bevel=0.025)
    geo.box('door_box', -0.375, -0.175, 0.450, 0.466, 0.570, 0.705, 'Trim', bevel=0.010)
    geo.box('door_box_grip', -0.310, -0.240, 0.462, 0.474, 0.660, 0.690, 'Plastic', bevel=0.006)
    # right: box with the distributor by the cab corner, fuel tank with labels below
    geo.prism('valve_box', [(0.032, 0.885), (0.200, 0.765), (0.262, 0.788), (0.278, 1.140), (0.100, 1.148), (0.030, 0.990)], -0.225, -0.485,
              'Frame', bevel=0.012)
    geo.box('valve_lid', 0.098, 0.272, -0.475, -0.250, 1.142, 1.166, 'Cast', bevel=0.008)
    for x in (0.128, 0.185, 0.242):
        for y in (-0.430, -0.330):
            geo.cyl('valve_cap', (x, y, 1.144), (x, y, 1.192), 0.030, 'Cast', steps=24, bevel=0.004)
            geo.cyl('valve_cap_top', (x, y, 1.190), (x, y, 1.198), 0.021, 'Frame', steps=24, bevel=0.002)
    ribbed('tank_right', [(-0.050, 0.400), (0.200, 0.410), (0.215, 0.700), (0.180, 0.735), (-0.050, 0.735)], -1, 0.215, 0.495,
           [0.47, 0.55, 0.63], lambda z: -0.035, lambda z: 0.180)
    # cover plate with its bolts, and the seam around it
    geo.prism('valve_seam', [(0.050, 0.892), (0.194, 0.792), (0.246, 0.808), (0.260, 1.122), (0.106, 1.129), (0.048, 0.986)], -0.480, -0.4865, 'Trim', bevel=0.001)
    geo.prism('valve_cover', [(0.054, 0.895), (0.195, 0.797), (0.242, 0.812), (0.256, 1.118), (0.109, 1.125), (0.052, 0.985)], -0.480, -0.4895, 'Frame', bevel=0.003)
    for x, z in ((0.069, 0.903), (0.194, 0.815), (0.229, 0.826), (0.241, 1.104), (0.117, 1.110), (0.067, 0.983)):
        screw((x, -0.488, z), (0, -1, 0), 0.0065, 'Chrome')
    geo.prism('underbox', [(-0.440, 0.400), (-0.060, 0.400), (-0.060, 0.735), (-0.440, 0.735)], -0.200, -0.458, 'Plastic', bevel=0.022)
    for x0, x1, z0, z1, mat in ((-0.395, -0.305, 0.440, 0.505, 'White'), (-0.290, -0.245, 0.435, 0.510, 'Plate'),
                                (-0.225, -0.120, 0.440, 0.500, 'White')):
        geo.box('label', x0, x1, -0.4615, -0.456, z0, z1, mat, bevel=0.001, group='Badges')
        for k in range(4):
            geo.box('label_line', x0 + 0.006, x1 - 0.010 - 0.008 * (k % 2), -0.4625, -0.461, z0 + 0.010 + 0.013 * k,
                    z0 + 0.014 + 0.013 * k, 'Trim', bevel=0, group='Badges')
    # warning label on the left bonnet side
    # lower frame and drain parts between the axles
    for s in (1, -1):
        geo.box('side_frame', 0.10, 0.88, s * 0.175, s * 0.205, 0.490, 0.548, 'Frame', bevel=0.008)
        for k in range(5):
            screw((0.18 + 0.15 * k, s * 0.204, 0.52), (0, s, 0), 0.011, 'Frame')


# ---------------------------------------------------------------- front linkage

def front_linkage():
    tip = FRONT_TIP_X
    for s in (1, -1):
        # side plates bolted to the front frame
        geo.prism('link_cheek', [(1.270, 0.640), (1.340, 0.830), (1.500, 0.835), (1.548, 0.790), (1.540, 0.640), (1.560, 0.440),
                                 (1.545, 0.350), (1.470, 0.335), (1.420, 0.420), (1.380, 0.560)], s * 0.128, s * 0.156, 'Cast', bevel=0.006)
        for x, z in ((1.36, 0.78), (1.44, 0.79), (1.36, 0.66), (1.46, 0.60)):
            screw((x, s * 0.155, z), (0, s, 0), 0.014, 'Cast')
        geo.cyl('arm_pin', (1.505, s * 0.170, 0.385), (1.505, s * 0.055, 0.385), 0.024, 'Chrome', steps=20)
        with geo.part('BumperF'):
            # lift cylinder in front of it
            geo.cyl('lift_tube', (1.585, s * 0.100, 0.830), (1.610, s * 0.100, 0.600), 0.034, 'Cast', steps=28)
            geo.cyl('lift_collar', (1.610, s * 0.100, 0.604), (1.614, s * 0.100, 0.572), 0.039, 'Cast', steps=28)
            geo.cyl('lift_rod', (1.612, s * 0.100, 0.580), (1.632, s * 0.100, 0.530), 0.020, 'Chrome', steps=20)
            geo.cyl('lift_head', (1.583, s * 0.140, 0.842), (1.583, s * 0.062, 0.842), 0.036, 'Cast', steps=28)
            geo.tube('lift_hose', [(1.575, s * 0.120, 0.80), (1.60, s * 0.175, 0.80), (1.55, s * 0.205, 0.72), (1.42, s * 0.20, 0.66)], 0.009, 'Rubber')
            # lower arm from the pivot to the cross plate
            geo.prism('lower_arm', [(1.480, 0.345), (1.470, 0.430), (1.530, 0.450), (1.620, 0.545), (1.735, 0.612), (1.735, 0.470),
                                    (1.640, 0.400), (1.540, 0.335)], s * 0.066, s * 0.112, 'Cast', bevel=0.007)
            # catch hook with its latch
            y = s * 0.355
            geo.prism('hook', [(tip - 0.200, 0.540), (tip - 0.060, 0.510), (tip - 0.012, 0.545), (tip, 0.615), (tip - 0.008, 0.685),
                               (tip - 0.030, 0.710), (tip - 0.052, 0.693), (tip - 0.042, 0.643), (tip - 0.064, 0.611),
                               (tip - 0.098, 0.615), (tip - 0.112, 0.647), (tip - 0.108, 0.707), (tip - 0.130, 0.721),
                               (tip - 0.152, 0.695), (tip - 0.165, 0.635)], y - 0.024, y + 0.024, 'Cast', bevel=0.006)
            geo.prism('latch', [(tip - 0.150, 0.655), (tip - 0.080, 0.643), (tip - 0.070, 0.661), (tip - 0.140, 0.685)], y - 0.010, y + 0.034 * 1.0, 'Chrome', bevel=0.003)
            geo.cyl('hook_pin', (tip - 0.145, s * 0.250, 0.655), (tip - 0.145, s * 0.335, 0.655), 0.009, 'Chrome', steps=14)
            geo.cyl('hook_bolt', (tip - 0.120, s * 0.378, 0.570), (tip - 0.120, s * 0.391, 0.570), 0.016, 'Cast', steps=6)
    with geo.part('BumperF'):
        # cross plate: wide bow with two sharp points at the bottom, V shaped in plan
        half = [(0.345, tip - 0.165, 0.548, 0.662), (0.300, tip - 0.172, 0.538, 0.664), (0.235, tip - 0.182, 0.512, 0.667),
                (0.180, tip - 0.192, 0.480, 0.669), (0.150, tip - 0.198, 0.452, 0.670), (0.132, tip - 0.202, 0.432, 0.670),
                (0.120, tip - 0.204, 0.434, 0.670), (0.108, tip - 0.206, 0.512, 0.670), (0.085, tip - 0.208, 0.516, 0.662),
                (0.045, tip - 0.210, 0.516, 0.655), (0.0, tip - 0.210, 0.516, 0.654)]
        outl = []
        for y, x, z0, z1 in [(-y, x, z0, z1) for y, x, z0, z1 in half[:-1]] + half[::-1]:
            outl.append([Vector((x - 0.012, y, z0)), Vector((x + 0.010, y, z0)), Vector((x + 0.010, y, z1)), Vector((x - 0.012, y, z1))])
        geo.loft('cross_plate', outl, 'Cast', bevel=0.0025)
        # folded bar welded across its face and the two gussets behind the points
        fold = [(-0.168, 0.566), (-0.150, 0.582), (-0.08, 0.578), (0.0, 0.576), (0.08, 0.578), (0.150, 0.582), (0.168, 0.566)]
        geo.sweep('cross_fold', [(tip - 0.183 - 0.010 * (1 - abs(y) / 0.168), y, z) for y, z in fold], geo.rounded(0.030, 0.034, 0.007), 'Cast', side=(0, 0, 1))
        for s in (1, -1):
            geo.prism('gusset', [(1.700, 0.520), (tip - 0.200, 0.434), (tip - 0.200, 0.668), (1.700, 0.640)], s * 0.120, s * 0.134, 'Cast', bevel=0.003)
            geo.tube('hitch_pin', [(tip - 0.260, s * 0.160, 0.690), (tip - 0.255, s * 0.220, 0.695), (tip - 0.255, s * 0.255, 0.690), (tip - 0.250, s * 0.262, 0.655)], 0.009, 'Cast')
        # bent hose bar between the cylinders
        geo.tube('swing_bar', [(1.622, -0.085, 0.815), (1.630, -0.055, 0.785), (1.632, 0.0, 0.772), (1.630, 0.055, 0.785), (1.622, 0.085, 0.815)], 0.012, 'Cast')
    # power take-off with its yellow guard
    arch = [(0.080, 0.560), (0.080, 0.665)] + [(0.080 * math.cos(math.pi * k / 14), 0.665 + 0.080 * math.sin(math.pi * k / 14)) for k in range(1, 14)] + [(-0.080, 0.665), (-0.080, 0.560)]
    inner = [(y * 0.90, 0.560 if z < 0.57 else 0.560 + (z - 0.560) * 0.945) for y, z in arch]
    for x0, x1 in ((1.500, 1.590),):
        rows = [[Vector((x, y, z)) for y, z in arch] for x in (x0, x1)] + [[Vector((x, y, z)) for y, z in inner] for x in (x1, x0)]
        geo.grid('pto_guard', rows, 'Plate')
        # front face with the round opening around the shaft
        ring = []
        for y, z in arch:
            an = math.atan2(z - 0.655, y) if z > 0.57 else (-0.9 if y > 0 else math.pi + 0.9)
            ring.append((0.046 * math.cos(an), 0.655 + 0.046 * math.sin(an)))
        geo.grid('pto_face', [[Vector((x1, y, z)) for y, z in arch], [Vector((x1, y, z)) for y, z in ring],
                              [Vector((x0, y, z)) for y, z in ring]], 'Plate')
        geo.obj('pto_face', [Vector((x1, y, z)) for y, z in (arch[0], arch[-1], ring[-1], (0.0, 0.609), ring[0])], [(0, 1, 2, 3, 4)], 'Plate', facing=(1, 0, 0))
    geo.box('pto_plate', 1.480, 1.505, -0.078, 0.078, 0.560, 0.705, 'Plate', bevel=0.004)
    geo.cyl('pto_shaft', (1.480, 0, 0.655), (1.625, 0, 0.655), 0.022, 'Trim', steps=24)
    for k in range(6):
        a = math.pi * k / 3
        geo.cyl('pto_spline', (1.560, 0.021 * math.cos(a), 0.655 + 0.021 * math.sin(a)), (1.622, 0.021 * math.cos(a), 0.655 + 0.021 * math.sin(a)), 0.005, 'Cast', steps=8, bevel=0.001)
    geo.box('cross_tube', 1.470, 1.560, -0.135, 0.135, 0.800, 0.862, 'Cast', bevel=0.012)
    # top link folded up in front of the grille
    foot, ball = Vector((1.560, 0.012, 0.880)), Vector((1.665, 0.012, 1.245))
    d = (ball - foot).normalized()
    for s in (1, -1):
        geo.prism('top_lug', [(1.505, 0.845), (1.590, 0.845), (1.580, 0.905), (1.545, 0.915)], 0.012 + s * 0.026, 0.012 + s * 0.040, 'Frame', bevel=0.004)
    with geo.part('BumperF'):
        eye('top_eye', foot, (0, 1, 0), 0.030, 0.036)
        geo.cyl('top_thread', foot + d * 0.025, foot + d * 0.095, 0.013, 'Chrome', steps=18)
        geo.cyl('top_body', foot + d * 0.085, ball - d * 0.105, 0.021, 'Trim', steps=24)
        geo.cyl('top_nut', ball - d * 0.115, ball - d * 0.090, 0.025, 'Chrome', steps=6)
        geo.cyl('top_thread', ball - d * 0.095, ball - d * 0.030, 0.014, 'Chrome', steps=18)
        eye('top_ball', ball, (0.35, 0.94, 0.0), 0.044, 0.040)
        geo.tube('top_lever', [foot + d * 0.13 + Vector((0.022, 0, 0)), foot + d * 0.16 + Vector((0.030, 0.05, 0.02)), foot + d * 0.17 + Vector((0.030, 0.095, 0.03))], 0.006, 'Frame')
        geo.box('top_grip', 1.628, 1.652, 0.095, 0.150, 1.045, 1.075, 'White', bevel=0.007)
        geo.tube('top_stay', [foot + d * 0.05 + Vector((0, -0.03, 0)), foot + d * 0.15 + Vector((0.005, -0.055, 0)), foot + d * 0.22 + Vector((0.01, -0.050, 0)), foot + d * 0.27 + Vector((0.02, -0.085, 0))], 0.006, 'Frame')
    # steering cylinder and track rods on the axle
    geo.cyl('steer', (AXLE_F_X + 0.15, -0.150, AXLE_F_Z + 0.075), (AXLE_F_X + 0.15, 0.150, AXLE_F_Z + 0.075), 0.034, 'Frame', steps=24)
    for s in (1, -1):
        geo.cyl('steer_rod', (AXLE_F_X + 0.15, s * 0.150, AXLE_F_Z + 0.075), (AXLE_F_X + 0.13, s * 0.315, AXLE_F_Z + 0.070), 0.014, 'Chrome', steps=18)
        geo.cyl('steer_end', (AXLE_F_X + 0.13, s * 0.318, AXLE_F_Z + 0.030), (AXLE_F_X + 0.13, s * 0.318, AXLE_F_Z + 0.105), 0.022, 'Frame', steps=18)
        geo.cyl('spring', (1.270, s * 0.200, 0.545), (1.215, s * 0.205, 0.810), 0.027, 'Trim', steps=24)
        geo.box('spring_tag', 1.262, 1.271, s * 0.186, s * 0.214, 0.660, 0.705, 'Plate', bevel=0.001, group='Badges')
        geo.tube('axle_hose', [(1.22, s * 0.17, 0.82), (1.28, s * 0.24, 0.74), (1.24, s * 0.29, 0.62), (1.20, s * 0.31, 0.53)], 0.009, 'Rubber')
        geo.tube('axle_hose', [(1.16, s * 0.15, 0.82), (1.22, s * 0.25, 0.78), (1.17, s * 0.32, 0.66), (1.12, s * 0.33, 0.57)], 0.007, 'Rubber')


# ---------------------------------------------------------------- rear linkage

def bellow_radius(i, n):
    return 0.031 + 0.0085 * abs(math.sin(math.pi * 11 * i / (n - 1)))


def rear_linkage():
    # hitch ladder: two upright rails with the automatic hitch between them
    for s in (1, -1):
        geo.box('rail', -1.665, -1.560, s * 0.088, s * 0.112, 0.440, 0.985, 'Cast', bevel=0.006)
        geo.box('rail_flange', -1.672, -1.654, s * 0.080, s * 0.126, 0.440, 0.985, 'Cast', bevel=0.004)
        for k in range(7):
            geo.cyl('rail_hole', (-1.6735, s * 0.103, 0.500 + 0.072 * k), (-1.6705, s * 0.103, 0.500 + 0.072 * k), 0.008, 'Trim', steps=14, bevel=0)
    # automatic hitch: slide between the rails, cap plate, open funnel with side walls and a spoon shaped lower lip
    geo.box('hitch_slide', -1.665, -1.585, -0.086, 0.086, 0.690, 0.900, 'Cast', bevel=0.008)

    def lip(name, stations):
        geo.loft(name, [[Vector((x, -w, z0)), Vector((x, -w * 0.5, z0 - d)), Vector((x, w * 0.5, z0 - d)), Vector((x, w, z0)),
                         Vector((x, w, z0 + 0.014)), Vector((x, w * 0.5, z0 + 0.014 - d)), Vector((x, -w * 0.5, z0 + 0.014 - d)), Vector((x, -w, z0 + 0.014))]
                        for x, w, z0, d in stations], 'Cast', bevel=0.003)
    lip('jaw_top', [(-1.640, 0.074, 0.866, 0.0), (-1.720, 0.074, 0.866, 0.0), (-1.760, 0.070, 0.876, 0.004), (-1.790, 0.050, 0.890, 0.004)])
    lip('jaw_low', [(-1.640, 0.070, 0.752, 0.010), (-1.720, 0.070, 0.748, 0.018), (-1.775, 0.068, 0.728, 0.016), (-1.815, 0.052, 0.702, 0.012), (-1.828, 0.040, 0.694, 0.006)])
    for s in (1, -1):
        geo.loft('jaw_wall', [[Vector((x, s * y, z0)), Vector((x, s * (y + 0.010), z0)), Vector((x, s * (y + 0.010), z1)), Vector((x, s * y, z1))]
                              for x, y, z0, z1 in ((-1.640, 0.060, 0.750, 0.870), (-1.710, 0.062, 0.750, 0.870), (-1.745, 0.060, 0.750, 0.820), (-1.768, 0.054, 0.738, 0.775))], 'Cast', bevel=0.003)
        geo.box('jaw_ear', -1.700, -1.650, s * 0.070, s * 0.088, 0.840, 0.905, 'Cast', bevel=0.004)
    geo.cyl('hitch_pin', (-1.725, 0, 0.735), (-1.725, 0, 0.930), 0.0155, 'Cast', steps=20)
    geo.lathe('hitch_cap', [(0.0, 0.050), (0.012, 0.050), (0.020, 0.034), (0.034, 0.030), (0.044, 0.036), (0.054, 0.030), (0.058, 0.0)],
              (-1.720, 0, 0.880), (0, 0, 1), 'Cast', steps=28)
    geo.sweep('hitch_bow', [(-1.700, -0.060, 0.900), (-1.715, -0.030, 0.952), (-1.720, 0.0, 0.960), (-1.715, 0.030, 0.952), (-1.700, 0.060, 0.900)],
              geo.rounded(0.016, 0.026, 0.005), 'Cast', side=(1, 0, 0))
    geo.tube('hitch_lever', [(-1.655, -0.050, 0.930), (-1.640, -0.035, 0.985), (-1.640, 0.025, 0.992), (-1.655, 0.055, 0.965)], 0.010, 'Cast')
    # stepped cross piece under the hitch
    geo.prism('hitch_step', [(-1.600, 0.560), (-1.690, 0.560), (-1.700, 0.575), (-1.690, 0.640), (-1.655, 0.660), (-1.600, 0.660)], -0.084, 0.084, 'Cast', bevel=0.004)
    geo.box('hitch_step_plate', -1.706, -1.688, -0.046, 0.046, 0.560, 0.608, 'Cast', bevel=0.004)
    geo.lathe('hitch_plug', [(0.0, 0.017), (0.012, 0.015), (0.014, 0.0)], (-1.665, 0, 0.690), (-1, 0, 0), 'Cast', steps=20)
    geo.box('drawbar_block', -1.655, -1.560, -0.084, 0.084, 0.500, 0.590, 'Cast', bevel=0.012)
    geo.cyl('rear_pto', (-1.560, 0, 0.520), (-1.690, 0, 0.520), 0.022, 'Chrome', steps=24)
    for s in (1, -1):
        # lift arm, lift rod with rubber bellows
        geo.prism('lift_arm', [(-1.360, 1.000), (-1.380, 1.070), (-1.560, 1.045), (-1.655, 1.000), (-1.650, 0.955), (-1.540, 0.975)],
                  s * 0.182, s * 0.214, 'Cast', bevel=0.008)
        geo.cyl('lift_pin', (-1.632, s * 0.170, 0.980), (-1.632, s * 0.232, 0.980), 0.022, 'Cast', steps=20)
        geo.cyl('lift_upper', (-1.632, s * 0.198, 0.980), (-1.640, s * 0.196, 0.800), 0.018, 'Cast', steps=18)
        geo.tube('lift_bellows', [(-1.638, s * 0.197, 0.850), (-1.646, s * 0.192, 0.700), (-1.654, s * 0.186, 0.555)], 0.0, 'Rubber', n=67, steps=14, radii=bellow_radius)
        geo.cyl('lift_lower', (-1.654, s * 0.186, 0.570), (-1.660, s * 0.182, 0.440), 0.015, 'Chrome', steps=18)
        geo.cyl('lift_fork', (-1.660, s * 0.158, 0.440), (-1.660, s * 0.208, 0.440), 0.026, 'Cast', steps=20)
        # lower link bending outwards
        geo.sweep('lower_link', geo.spline([(-1.300, s * 0.170, 0.500), (-1.500, s * 0.172, 0.455), (-1.660, s * 0.176, 0.415), (-1.700, s * 0.184, 0.402),
                                           (-1.800, s * 0.258, 0.340), (-1.835, s * 0.292, 0.318), (-1.852, s * 0.320, 0.306), (-1.862, s * 0.430, 0.290)], 34),
                  geo.rounded(0.062, 0.026, 0.006), 'Cast', side=(0, 0, 1))
        y = s * 0.424
        geo.prism('link_hook', [(-1.820, 0.325), (-1.800, 0.255), (-1.850, 0.215), (-1.925, 0.180), (-1.985, 0.185), (-2.000, 0.225),
                                (-1.990, 0.275), (-1.968, 0.280), (-1.965, 0.245), (-1.940, 0.228), (-1.905, 0.248), (-1.900, 0.300),
                                (-1.880, 0.350), (-1.840, 0.355)], y - 0.022, y + 0.022, 'Cast', bevel=0.006)
        geo.prism('link_latch', [(-1.880, 0.318), (-1.955, 0.292), (-1.962, 0.306), (-1.890, 0.342)], y - 0.012, y + 0.012, 'Chrome', bevel=0.003)
        geo.cyl('link_pin', (-1.860, s * 0.395, 0.290), (-1.860, s * 0.485, 0.290), 0.016, 'Cast', steps=18)
        geo.tube('stabiliser', [(-1.40, s * 0.255, 0.560), (-1.56, s * 0.232, 0.480), (-1.74, s * 0.215, 0.385)], 0.012, 'Cast')
        geo.tube('rear_hose', [(-1.47, s * 0.205, 1.12), (-1.54, s * 0.232, 1.02), (-1.52, s * 0.240, 0.86), (-1.46, s * 0.225, 0.70)], 0.010, 'Rubber')
    # top link leaning up to its holder at the rear window
    foot, top = Vector((-1.640, -0.020, 1.010)), Vector((-1.605, -0.140, 1.505))
    d = (top - foot).normalized()
    for s in (1, -1):
        geo.prism('top_bracket', [(-1.550, 0.960), (-1.665, 0.970), (-1.670, 1.035), (-1.560, 1.080)], -0.020 + s * 0.030, -0.020 + s * 0.046, 'Cast', bevel=0.005)
    eye('rear_eye', foot, (0, 1, 0), 0.032, 0.040)
    geo.cyl('rear_thread', foot + d * 0.028, foot + d * 0.090, 0.015, 'Chrome', steps=18)
    geo.cyl('rear_body', foot + d * 0.080, top - d * 0.130, 0.0235, 'Trim', steps=24)
    geo.cyl('rear_nut', top - d * 0.140, top - d * 0.112, 0.027, 'Chrome', steps=6)
    geo.cyl('rear_thread', top - d * 0.115, top - d * 0.030, 0.015, 'Chrome', steps=18)
    eye('rear_ball', top, (0.25, 0.94, 0.2), 0.046, 0.042)
    geo.tube('rear_stay', [top - d * 0.10 + Vector((-0.012, 0.022, 0)), top - d * 0.17 + Vector((-0.012, 0.050, 0)), top - d * 0.24 + Vector((-0.012, 0.052, 0))], 0.005, 'Cast')


def hydraulics():
    """Couplings, trailer plugs, covers and the leak oil bottle in the recess behind the cab."""
    geo.box('recess', -1.500, -1.440, -0.262, 0.175, 1.030, 1.345, 'Trim', bevel=0.012)
    geo.box('valve_block', -1.560, -1.490, 0.020, 0.158, 1.125, 1.285, 'Trim', bevel=0.012)
    for i, z in enumerate((1.245, 1.168)):
        for y, mat in ((0.128, 'Plate'), (0.089, 'CapOrange'), (0.050, 'CapBlue')):
            geo.cyl('coupling', (-1.555, y, z), (-1.610, y, z - 0.010), 0.0185, 'Trim', steps=20)
            geo.cyl('coupling_cap', (-1.608, y, z - 0.010), (-1.618, y, z - 0.012), 0.0130, mat, steps=20, bevel=0.003)
    geo.cyl('flow_knob', (-1.545, 0.030, 1.275), (-1.545, 0.030, 1.365), 0.013, 'Trim', steps=16)
    geo.cyl('flow_knob', (-1.545, 0.030, 1.355), (-1.545, 0.030, 1.395), 0.022, 'Trim', steps=20)
    geo.box('valve_block', -1.555, -1.490, -0.110, 0.010, 1.170, 1.310, 'Frame', bevel=0.010)
    geo.box('valve_label', -1.5575, -1.554, -0.058, -0.028, 1.245, 1.285, 'White', bevel=0, group='Badges')
    # capped couplings on the right, trailer socket
    geo.lathe('cover_yellow', [(0.0, 0.026), (0.020, 0.030), (0.034, 0.024), (0.038, 0.0)], (-1.570, -0.178, 1.185), (-1, 0, 0.25), 'Plate', steps=24)
    geo.box('cover_yellow_tab', -1.600, -1.585, -0.235, -0.180, 1.178, 1.192, 'Plate', bevel=0.004)
    geo.lathe('cover_red', [(0.0, 0.022), (0.020, 0.025), (0.032, 0.019), (0.035, 0.0)], (-1.575, -0.165, 1.105), (-1, 0, -0.1), 'Stripe', steps=24)
    geo.box('cover_red_tab', -1.602, -1.588, -0.200, -0.165, 1.075, 1.095, 'Stripe', bevel=0.004)
    geo.cyl('air_pipe', (-1.480, -0.178, 1.185), (-1.572, -0.178, 1.185), 0.017, 'Frame', steps=18)
    geo.cyl('air_pipe', (-1.480, -0.165, 1.105), (-1.577, -0.165, 1.105), 0.015, 'Frame', steps=18)
    geo.box('socket', -1.590, -1.480, -0.272, -0.212, 1.110, 1.182, 'Trim', bevel=0.010)
    geo.box('socket_lid', -1.602, -1.588, -0.276, -0.208, 1.118, 1.190, 'Trim', bevel=0.0068)
    for y, z, r in ((-0.150, 1.285, 0.022), (-0.205, 1.300, 0.018), (0.085, 1.080, 0.014), (0.045, 1.075, 0.012)):
        geo.cyl('plug', (-1.490, y, z), (-1.545, y, z), r, 'Trim', steps=18)
    # clear hoses and the white bottle with its red lid
    geo.tube('drain', [(-1.560, 0.070, 1.110), (-1.600, 0.078, 1.040), (-1.610, 0.060, 0.950), (-1.590, 0.050, 0.890)], 0.010, 'White')
    geo.tube('drain', [(-1.560, 0.105, 1.110), (-1.590, 0.140, 1.050), (-1.600, 0.156, 0.985)], 0.007, 'White')
    geo.box('bottle', -1.665, -1.585, 0.124, 0.200, 0.800, 0.945, 'White', bevel=0.012)
    geo.cyl('bottle_lid', (-1.625, 0.162, 0.944), (-1.625, 0.162, 0.974), 0.031, 'Stripe', steps=24)
    geo.box('bottle_clip', -1.650, -1.575, 0.122, 0.206, 0.792, 0.860, 'Frame', bevel=0.004)
    # curved hoses across the recess
    for y0, y1, z in ((0.10, -0.10, 1.315), (0.06, -0.20, 1.332), (-0.02, -0.245, 1.215)):
        geo.tube('cross_hose', [(-1.505, y0, z - 0.06), (-1.540, y0 * 0.7 + y1 * 0.3, z), (-1.540, y0 * 0.3 + y1 * 0.7, z), (-1.505, y1, z - 0.07)], 0.011, 'Rubber')
    geo.cyl('round_plug', (-1.448, 0.335, 1.415), (-1.485, 0.335, 1.412), 0.024, 'Trim', steps=24)
    geo.box('small_plug', -1.480, -1.448, -0.345, -0.310, 1.395, 1.440, 'Trim', bevel=0.006)
