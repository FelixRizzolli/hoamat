"""Tyres and the silver steel wheel with eight slots and a black centre."""
import math

import bpy
import numpy as np
from mathutils import Matrix, Vector

import dims
from cut import Shell, polygon_field, rounded, side
from util import add_object, box, recalc_normals, revolve, text

SEGMENTS = 96
SLOTS = 8
BLOCKS = 60   # tread blocks round the shoulder


def tyre(materials):
    """175/70 R13: ribbed side wall, three rain grooves and sipes over the shoulder."""
    half, r = dims.TYRE_WIDTH / 2, dims.TYRE_RADIUS
    wall = [(0.1735, half - 0.030, 0), (0.1785, half - 0.018, 0), (0.1812, half - 0.0085, 0), (0.186, half - 0.0045, 0),
            (0.1875, half - 0.0055, 0), (0.189, half - 0.003, 0), (0.200, half, 0), (0.212, half + 0.001, 0),
            (0.2135, half + 0.0002, 0), (0.215, half - 0.0004, 0), (0.230, half - 0.0006, 0),
            (0.243, half - 0.0014, 0), (0.2445, half - 0.0028, 0), (0.246, half - 0.0018, 0),
            (0.258, half - 0.004, 0), (0.264, half - 0.0065, 0), (0.270, half - 0.0088, 0.003),
            (r - 0.0085, half - 0.0130, 0.005), (r - 0.0030, half - 0.0185, 0.006), (r - 0.0010, half - 0.026, 0.006)]
    tread = [(r - 0.0004, 0.052, 0.006), (r - 0.0002, 0.043, 0.004), (r - 0.0002, 0.039, 0), (r - 0.007, 0.0375, 0),
             (r - 0.007, 0.0325, 0), (r, 0.031, 0), (r, 0.021, 0.004), (r, 0.014, 0.004), (r, 0.0045, 0),
             (r - 0.007, 0.0030, 0)]
    left = wall + tread
    profile = left + [(a, -b, c) for a, b, c in reversed(left)]
    fractions = ((0.0, 0), (0.86, 0), (0.88, 1), (0.98, 1))
    verts, faces = [], []
    for b in range(BLOCKS):
        for f, low in fractions:
            for k, (radius, y, depth) in enumerate(profile):
                a = 2 * math.pi * (b + f) / BLOCKS
                q = radius - depth * low
                verts.append((q * math.cos(a), y, q * math.sin(a)))
    n, total = len(profile), BLOCKS * len(fractions)
    for i in range(total):
        j = (i + 1) % total
        faces += [(i * n + k, j * n + k, j * n + k + 1, i * n + k + 1) for k in range(n - 1)]
    obj = add_object('Tyre', verts, faces, materials['Rubber'], sharp_angle=32)
    recalc_normals(obj)
    return obj


def lettering(materials):
    """Raised size marking, bent round the outer side wall."""
    out, radius, face = [], 0.2292, dims.TYRE_WIDTH / 2 + 0.0009
    for body, middle, width in (('175/70 R13', 0, 0.150), ('82 S', 78, 0.050), ('TUBELESS', 180, 0.130),
                                ('RADIAL', 270, 0.095)):
        obj = text('TyreText', body, (0, 0, 0), 0.0215, materials['TyreText'], (0, 0, 0), 0.0010, 'ariblk.ttf', width, detail=2)
        for v in obj.data.vertices:
            u, w, h = v.co
            a, r = u / radius + math.radians(middle), radius + w
            v.co = (-r * math.sin(a), face - 0.0010 + h, r * math.cos(a))
        out.append(obj)
    return out


def disc(materials):
    """Pressed centre with eight slots near its edge."""
    profile = [(0.1500, 0.018), (0.1495, 0.030), (0.1470, 0.037), (0.1420, 0.0405), (0.1350, 0.043), (0.1270, 0.046),
               (0.1190, 0.049), (0.1110, 0.0518), (0.1030, 0.0540), (0.0950, 0.0552), (0.0870, 0.0550),
               (0.0800, 0.0530), (0.0745, 0.0490), (0.0705, 0.0430), (0.0680, 0.0370), (0.0650, 0.0335),
               (0.0600, 0.0325), (0.0480, 0.0325), (0.0300, 0.0325)]
    obj = revolve('Disc', profile, materials['Rim'], SEGMENTS)
    if obj.data.polygons[SEGMENTS].normal.y < 0:
        obj.data.flip_normals()
    shell = Shell(obj)

    def around(angle, corners):
        c, s = math.cos(angle), math.sin(angle)
        return [(u * c - v * s, u * s + v * c) for u, v in rounded(corners, 4)]
    slot = [(0.1100, -0.0175, 0.004), (0.1345, -0.0235, 0.005), (0.1345, 0.0235, 0.005), (0.1100, 0.0175, 0.004)]
    dent = [(0.0960, -0.0190, 0.006), (0.1445, -0.0300, 0.008), (0.1445, 0.0300, 0.008), (0.0960, 0.0190, 0.006)]
    angles = [2 * math.pi * (i + 0.5) / SLOTS for i in range(SLOTS)]

    def sector(angle):
        def region(co):
            a = np.arctan2(co[:, 2], co[:, 0]) - angle
            return (np.abs((a + math.pi) % (2 * math.pi) - math.pi) < 0.38) & (np.hypot(co[:, 0], co[:, 2]) > 0.08)
        return region
    for a in angles:    # the pressing falls towards the slot and leaves a ridge on both sides
        field = polygon_field(around(a, dent), side)
        shell.push(field, sector(a), lambda f, co: np.where(f < 0, 0.0055 * np.clip(-f / 0.007, 0, 1)
                   * np.clip((np.hypot(co[:, 0], co[:, 2]) - 0.096) / 0.022, 0, 1), 0), (0.0, -0.0035, -0.007),
                   direction=(0, 1, 0))
    for a in angles:
        shell.opening(polygon_field(around(a, slot), side), sector(a), 0.005, 'Rim')
    shell.finish(35)
    return obj


def inside(materials):
    """What one sees of the wheel from below the car: rear edge of the band, back of the disc between the slots."""
    r = dims.RIM_RADIUS
    band = [(r - 0.014, -0.0741), (r - 0.002, -0.0756), (r + 0.0011, -0.0710)]
    verts, faces = [], []
    n = SEGMENTS
    for i in range(n):
        a = 2 * math.pi * i / n
        verts += [(q * math.cos(a), y, q * math.sin(a)) for q, y in band]
    for i in range(n):
        a, b = i * len(band), (i + 1) % n * len(band)
        faces += [(a + k, a + k + 1, b + k + 1, b + k) for k in range(len(band) - 1)]
    out = [add_object('BandEdge', verts, faces, materials['Rim'])]
    rings = [(0.1490, 0.0250), (0.1355, 0.0300), (0.1095, 0.0395), (0.0800, 0.0470), (0.0680, 0.0340), (0.0640, 0.0300), (0.0100, 0.0295)]
    angles = []
    for i in range(SLOTS):      # the first column of every sector is the slot
        middle = 2 * math.pi * (i + 0.5) / SLOTS
        angles += [middle - 0.178, middle + 0.178, middle + 0.321, middle + 0.464]
    m, n = len(rings), len(angles)
    verts = [(q * math.cos(a), y, q * math.sin(a)) for a in angles for q, y in rings]
    faces = [(i * m + k, i * m + k + 1, (i + 1) % n * m + k + 1, (i + 1) % n * m + k)
             for i in range(n) for k in range(m - 1) if k != 1 or i % 4]
    out.append(add_object('DiscBack', verts, faces, materials['Rim']))
    for obj in out:
        if obj.data.polygons[0].normal.y > 0:
            obj.data.flip_normals()
    return out


def rim(materials):
    r = dims.RIM_RADIUS
    band = [(r - 0.014, -0.074), (r - 0.002, -0.0755), (r + 0.001, -0.071), (r - 0.004, -0.066), (0.166, -0.060),
            (0.158, -0.045), (0.150, -0.030), (0.150, 0.026), (0.1515, 0.034), (0.1545, 0.0385), (0.1590, 0.0405),
            (0.1620, 0.0440), (0.1635, 0.0540), (0.1655, 0.0590), (0.1690, 0.0612), (0.1710, 0.0655),
            (0.1730, 0.0715), (0.1755, 0.0752), (0.1785, 0.0762), (0.1800, 0.0735), (0.1785, 0.0690)]
    out = [revolve('Band', band, materials['Rim'], SEGMENTS, sharp_angle=50), disc(materials)]
    # Dark gap between disc and band, hub behind the slots.
    out.append(revolve('Gap', [(0.1515, 0.0330), (0.1488, 0.0330)], materials['Trim'], SEGMENTS))
    cap = [(0.0360, 0.031), (0.0360, 0.060), (0.0345, 0.0640), (0.0310, 0.0655), (0.0290, 0.0645), (0.0, 0.0645)]
    out.append(revolve('Cap', cap, materials['Plastic'], 40))
    out.append(revolve('CapRing', [(0.0205, 0.0640), (0.0205, 0.0652), (0.0190, 0.0652), (0.0190, 0.0640)],
                       materials['Plastic'], 32))
    for i in range(4):
        a = math.radians(45 + 90 * i)
        bolt = [(0.0125, 0.031), (0.0118, 0.046), (0.0100, 0.0500), (0.0060, 0.0525), (0.0, 0.0530)]
        out.append(revolve('Bolt', bolt, materials['Plastic'], 16,
                           (0.0500 * math.cos(a), 0, 0.0500 * math.sin(a))))
        a = math.radians(90 * i)
        out.append(revolve('Hole', [(0.0062, 0.0315), (0.0060, 0.0330), (0.0050, 0.0328)], materials['Rim'], 14,
                           (0.0545 * math.cos(a), 0, 0.0545 * math.sin(a))))
        out.append(revolve('HoleDark', [(0.0052, 0.0329), (0.0, 0.0329)], materials['Trim'], 14,
                           (0.0545 * math.cos(a), 0, 0.0545 * math.sin(a))))
    valve = [(0.0055, 0.034), (0.0050, 0.054), (0.0038, 0.0560), (0.0038, 0.0640), (0.0, 0.0645)]
    a = math.radians(-80)
    out.append(revolve('Valve', valve, materials['Rubber'], 10, (0.1565 * math.cos(a), 0, 0.1565 * math.sin(a))))
    a = math.radians(35)
    out.append(box('Weight', (0.1705 * math.cos(a), 0.0665, 0.1705 * math.sin(a)), (0.006, 0.010, 0.040),
                   materials['Chrome'], 0.002, (0, -a, 0), 2))
    for y0, stroke in ((0.0650, [(-0.0065, 0.0165), (0.0, 0.0020), (0.0065, 0.0165)]),
                       (0.0650, [(-0.0150, 0.0095), (-0.0070, -0.0150), (0.0, -0.0010), (0.0070, -0.0150),
                                 (0.0150, 0.0095)])):
        for (u0, v0), (u1, v1) in zip(stroke, stroke[1:]):
            length, angle = math.hypot(u1 - u0, v1 - v0), math.atan2(v1 - v0, u1 - u0)
            out.append(box('CapLetter', ((u0 + u1) / 2, y0, (v0 + v1) / 2), (length + 0.002, 0.0012, 0.0026),
                           materials['Plastic'], 0, (0, -angle, 0)))
    return out


def build(materials, join):
    master = join([tyre(materials)] + lettering(materials) + rim(materials) + inside(materials), 'WheelFL')
    wheels = {'WheelFL': master}
    for name, axle, sign, track in (('WheelFR', dims.FRONT_AXLE, -1, dims.TRACK_FRONT),
                                    ('WheelRL', dims.REAR_AXLE, 1, dims.TRACK_REAR),
                                    ('WheelRR', dims.REAR_AXLE, -1, dims.TRACK_REAR)):
        mesh = master.data.copy()
        if sign < 0:
            mesh.transform(Matrix.Rotation(math.pi, 4, 'Z'))
        obj = bpy.data.objects.new(name, mesh)
        bpy.context.collection.objects.link(obj)
        obj.location = Vector((axle, sign * track / 2, dims.AXLE_HEIGHT))
        wheels[name] = obj
    master.location = (dims.FRONT_AXLE, dims.TRACK_FRONT / 2, dims.AXLE_HEIGHT)
    return list(wheels.values())
