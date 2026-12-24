"""Tyres and the silver steel wheel with eight slots and a black centre."""
import math

import bpy
from mathutils import Matrix, Vector

import dims
from util import add_object, recalc_normals, revolve

SEGMENTS = 96
SLOTS = 8


def tyre(materials):
    half = dims.TYRE_WIDTH / 2
    r = dims.TYRE_RADIUS
    inner = dims.RIM_RADIUS - 0.010
    side = [(inner, half - 0.022), (inner + 0.012, half - 0.008), (0.205, half + 0.003), (0.240, half + 0.001),
            (0.266, half - 0.006), (r - 0.008, half - 0.014), (r - 0.001, half - 0.026)]
    tread = [(r, 0.046), (r - 0.006, 0.043), (r - 0.006, 0.036), (r, 0.033), (r, 0.009), (r - 0.006, 0.006),
             (r - 0.006, -0.006), (r, -0.009), (r, -0.033), (r - 0.006, -0.036), (r - 0.006, -0.043), (r, -0.046)]
    profile = side + tread + [(a, -b) for a, b in reversed(side)]
    return revolve('Tyre', profile, materials['Rubber'], SEGMENTS)


def rim(materials):
    lip = [(dims.RIM_RADIUS - 0.012, -0.070), (dims.RIM_RADIUS, -0.066), (0.160, -0.050), (0.150, 0.020),
           (0.160, 0.052), (0.170, 0.068), (dims.RIM_RADIUS, 0.070), (dims.RIM_RADIUS, 0.075), (0.168, 0.077),
           (0.160, 0.064), (0.155, 0.040)]
    parts = [revolve('Lip', lip, materials['Rim'], SEGMENTS)]

    # Pressed disc as a polar grid; the slots are left out of the grid.
    radii = [(0.1555, 0.038), (0.146, 0.046), (0.136, 0.056), (0.122, 0.059), (0.106, 0.060), (0.095, 0.064),
             (0.080, 0.062), (0.068, 0.047), (0.040, 0.045), (0.012, 0.045)]
    per_slot = SEGMENTS // SLOTS
    verts, faces = [], []
    for i in range(SEGMENTS):
        for k, (r, y) in enumerate(radii):
            a = 2 * math.pi * i / SEGMENTS
            if k in (2, 3):  # shallow ribs between the slots
                y += 0.004 if (i % per_slot) in (8, 9, 10) else 0
            verts.append((r * math.cos(a), y, r * math.sin(a)))
    n = len(radii)
    for i in range(SEGMENTS):
        j = (i + 1) % SEGMENTS
        for k in range(n - 1):
            if k in (2, 3) and i % per_slot < 6:
                continue
            faces.append((i * n + k, j * n + k, j * n + k + 1, i * n + k + 1))
    disc = add_object('Disc', verts, faces, materials['Rim'], sharp_angle=35)
    recalc_normals(disc)
    parts.append(disc)

    cap = [(0.043, 0.042), (0.040, 0.070), (0.030, 0.082), (0.0, 0.085)]
    parts.append(revolve('Cap', cap, materials['Plastic'], 32))
    for i in range(4):
        a = math.radians(45 + 90 * i)
        bolt = [(0.011, 0.045), (0.011, 0.058), (0.007, 0.062), (0.0, 0.062)]
        parts.append(revolve('Bolt', bolt, materials['Trim'], 12, (0.052 * math.cos(a), 0, 0.052 * math.sin(a))))
    return parts


def build(materials, join):
    master = join([tyre(materials)] + rim(materials), 'WheelFL')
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
