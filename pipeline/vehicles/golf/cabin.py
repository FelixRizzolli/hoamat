"""Cabin of the first GTI: tartan sports seats, black dashboard, four-button wheel, golf-ball gear knob."""
import math

import bmesh
import bpy
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

import dash
from util import add_object, box, recalc_normals, revolve, round_profile, spline, sweep

PITCH = 0.0085
# Repeat of the cloth, 60 mm: a large black field, thin lines and a broad band. (width in mm, 0 black, 1 thin line, 2 band)
WEAVE = [(18.5, 0), (18.5, 0), (1.6, 1), (2.6, 0), (1.6, 1), (2.2, 0), (11.0, 2), (2.4, 0), (1.6, 1)]


def cushion(name, size, material, puff=0.02, power=5.0, detail=14):
    """Upholstered block: a superellipsoid, origin in its middle."""
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=2)
    bmesh.ops.subdivide_edges(bm, edges=bm.edges[:], cuts=detail, use_grid_fill=True)
    for v in bm.verts:
        p = v.co
        k = (abs(p.x) ** power + abs(p.y) ** power + abs(p.z) ** power) ** (1 / power)
        q = p / k
        q.z *= 1 + puff / size[2] * 2 * max(0, 1 - q.x ** 2) * max(0, 1 - q.y ** 2)
        v.co = Vector((q.x * size[0] / 2, q.y * size[1] / 2, q.z * size[2] / 2))
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    mesh.shade_smooth()
    mesh.materials.append(material)
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    return obj


def tartan(materials, base, x0, x1, half, gaps=()):
    """Woven centre panel on the +z face of a cushion. gaps are seams across it."""
    mesh = base.data
    tree = BVHTree.FromPolygons([v.co.copy() for v in mesh.vertices], [list(p.vertices) for p in mesh.polygons])

    def lines(a, b, start):                    # grid lines of the weave between two ends, and what lies between them
        at, kinds, k, p = [a, a + .006], [0], 0, a + .006
        k = start
        while True:
            w, kind = WEAVE[k % len(WEAVE)]
            p += w / 1000
            k += 1
            if p > b - .006:
                break
            at.append(p)
            kinds.append(kind)
        if b - .006 - at[-1] > .0015:
            at.append(b - .006)
            kinds.append(WEAVE[(k - 1) % len(WEAVE)][1])
        return at + [b], kinds + [0]
    xs, kx = lines(x0, x1, 1)
    ys, ky = lines(-half, half, 1)
    nx, ny = len(xs) - 1, len(ys) - 1
    verts, faces, slots = [], [], []
    for i in range(nx + 1):
        for j in range(ny + 1):
            x, y = xs[i], ys[j]
            hit, _, _, _ = tree.ray_cast(Vector((x, y, 1)), Vector((0, 0, -1)))
            edge = min(i, nx - i, j, ny - j)
            lift = [-0.004, 0.003, 0.0055][min(edge, 2)]
            if any(abs(x - g) < PITCH * 0.6 for g in gaps):
                lift = -0.001
            verts.append((x, y, hit.z + lift))
    for i in range(nx):
        for j in range(ny):
            a = i * (ny + 1) + j
            faces.append((a, a + ny + 1, a + ny + 2, a + 1))
            u, v = kx[i], ky[j]
            slots.append(3 if 1 in (u, v) else [0, 1, 1, 2][(u == 2) + 2 * (v == 2)])
    obj = add_object('Tartan', verts, faces, None, sharp_angle=180)
    for name in ('SeatCloth', 'SeatCheck', 'SeatRed', 'SeatLine'):
        obj.data.materials.append(materials[name])
    for p, s in zip(obj.data.polygons, slots):
        p.material_index = s
    if obj.data.polygons[0].normal.z < 0:
        obj.data.flip_normals()
    return obj


def put(objects, matrix):
    for obj in objects:
        obj.data.transform(matrix)
    return objects


def front_seat(materials, y):
    cloth, black = materials['SeatCloth'], materials['Plastic']
    base = cushion('SeatBase', (0.50, 0.50, 0.150), cloth, 0.004)
    seat = [base, tartan(materials, base, -0.215, 0.225, 0.150, (0.06,))]
    for sign in (1, -1):
        seat += put([cushion('SeatBolster', (0.46, 0.105, 0.150), cloth, 0.0, 3.0, 9)],
                    Matrix.Translation((0.0, sign * 0.198, 0.050)))
    put(seat, Matrix.Translation((-0.035, y, 0.418)) @ Matrix.Rotation(-0.17, 4, 'Y'))
    # Backrest modelled lying down: x up the back, z towards the driver.
    back = cushion('SeatBack', (0.60, 0.48, 0.110), cloth, 0.004)
    rest = [back, tartan(materials, back, -0.235, 0.235, 0.140, (-0.08, 0.08))]
    for sign in (1, -1):
        rest += put([cushion('BackBolster', (0.46, 0.100, 0.130), cloth, 0.0, 3.0, 9)],
                    Matrix.Translation((-0.050, sign * 0.188, 0.028)))
        rest.append(sweep('HeadRestStalk', [(0.27, sign * 0.075, 0.0), (0.37, sign * 0.075, 0.0)],
                          round_profile(0.010, 0.010, 0.004, 2), materials['Chrome']))
    rest += put([cushion('HeadRest', (0.185, 0.255, 0.085), materials['Interior'], 0.0, 3.2, 10)],
                Matrix.Translation((0.418, 0, 0.012)))
    lean = Matrix.Rotation(math.radians(20), 4, 'Y')
    up = Matrix(((0, 0, 1), (0, -1, 0), (1, 0, 0))).to_4x4()    # x -> up, z -> forward
    put(rest, Matrix.Translation((-0.255, y, 0.430)) @ Matrix.Rotation(-math.radians(21), 4, 'Y')
        @ Matrix.Translation((-0.02, 0, 0.300)) @ up)
    rail = box('SeatFrame', (-0.035, y, 0.350), (0.42, 0.42, 0.04), black, 0.01)
    return seat + rest + [rail]


def rear_bench(materials):
    cloth = materials['SeatCloth']
    base = cushion('RearSeat', (0.48, 1.20, 0.180), cloth, 0.0, 6.0, 16)
    seat = [base] + [put([tartan(materials, base, -0.20, 0.20, 0.215)], Matrix.Translation((0, s * 0.285, 0)))[0]
                     for s in (1, -1)]
    put(seat, Matrix.Translation((-0.860, 0, 0.500)) @ Matrix.Rotation(-0.14, 4, 'Y'))
    back = cushion('RearBack', (0.50, 1.20, 0.130), cloth, 0.0, 6.0, 16)
    rest = [back] + [put([tartan(materials, back, -0.19, 0.19, 0.215)], Matrix.Translation((0, s * 0.285, 0)))[0]
                     for s in (1, -1)]
    up = Matrix(((0, 0, 1), (0, -1, 0), (1, 0, 0))).to_4x4()
    put(rest, Matrix.Translation((-1.090, 0, 0.560)) @ Matrix.Rotation(-math.radians(24), 4, 'Y')
        @ Matrix.Translation((0, 0, 0.18)) @ up)
    return seat + rest


def gear_lever(materials):
    x, y, z = 0.270, 0.0, 0.590
    bm = bmesh.new()
    bmesh.ops.create_icosphere(bm, subdivisions=4, radius=1)
    coarse = bmesh.new()
    bmesh.ops.create_icosphere(coarse, subdivisions=3, radius=1)
    pits = [v.co.copy() for v in coarse.verts]
    coarse.free()
    for v in bm.verts:
        n = v.co.normalized()
        near = max(n.dot(p) for p in pits)
        v.co = n * (0.0215 - (0.0013 if near > 0.9995 else 0))
    mesh = bpy.data.meshes.new('GolfBall')
    bm.to_mesh(mesh)
    bm.free()
    mesh.materials.append(materials['Trim'])
    mesh.shade_smooth()
    ball = bpy.data.objects.new('GolfBall', mesh)
    ball.location = (x, y, z)
    bpy.context.collection.objects.link(ball)
    boot = revolve('GearBoot', [(0.055, 0.0), (0.045, 0.030), (0.047, 0.036), (0.030, 0.062), (0.031, 0.068),
                                (0.010, 0.095)], materials['Interior'], 28)
    boot.data.transform(Matrix.Translation((x + 0.03, y, 0.400)) @ Matrix(((1, 0, 0), (0, 0, 1), (0, 1, 0))).to_4x4())
    recalc_normals(boot)
    return [ball, boot,
            sweep('GearLever', [(x + 0.028, y, 0.44), (x, y, z - 0.015)], round_profile(0.009, 0.009, 0.004, 2),
                  materials['Chrome'], (1, 0, 0)),
            box('HandBrake', (-0.120, 0, 0.470), (0.240, 0.030, 0.030), materials['Plastic'], 0.010, (0, -0.22, 0))]


def door_card(materials, surface, sign):
    """Ribbed vinyl card with arm rest, winder and opener."""
    black, vinyl = materials['Plastic'], materials['Interior']
    out = []
    verts, faces = [], []
    xs = [0.600 - 1.060 * i / 24 for i in range(25)]
    zs = [0.340 + 0.555 * i / 16 for i in range(17)]
    for x in xs:
        for z in zs:
            hit = surface.side(x, z, sign)
            verts.append((x, hit.y - sign * 0.052, z))
    for i in range(24):
        for k in range(16):
            a = i * 17 + k
            faces.append((a, a + 1, a + 18, a + 17))
    card = add_object('DoorCard', verts, faces, vinyl)
    if card.data.polygons[0].normal.y * sign > 0:
        card.data.flip_normals()
    out.append(card)
    y = surface.side(0.05, 0.65, sign).y
    for i in range(7):
        z = 0.690 + i * 0.022
        pts = [(x, surface.side(x, z, sign).y - sign * 0.053, z) for x in xs[1:-1:3]]
        out.append(sweep('CardRib', pts, round_profile(0.005, 0.010, 0.002, 1), vinyl))
    out.append(box('ArmRest', (0.020, y - sign * 0.080, 0.630), (0.300, 0.052, 0.050), black, 0.016))
    out.append(revolve('WinderHub', [(0.016, 0.0), (0.016, -sign * 0.018), (0.0, -sign * 0.019)], black, 20,
                       (0.330, y - sign * 0.052, 0.640)))
    out.append(box('Winder', (0.330, y - sign * 0.076, 0.590), (0.016, 0.010, 0.110), black, 0.004))
    out.append(revolve('WinderKnob', [(0.010, 0.0), (0.011, -sign * 0.022), (0.0, -sign * 0.024)], black, 16,
                       (0.330, y - sign * 0.078, 0.540)))
    out.append(box('Opener', (0.200, y - sign * 0.056, 0.775), (0.085, 0.012, 0.030), materials['Chrome'], 0.004))
    out.append(box('CardCap', (0.070, surface.side(0.07, 0.90, sign).y - sign * 0.036, 0.894), (1.040, 0.040, 0.022),
                   black, 0.008))
    out.append(revolve('LockKnob', [(0.005, 0.0), (0.006, 0.020), (0.0, 0.022)], black, 10))
    out[-1].data.transform(Matrix.Translation((-0.395, surface.side(-0.395, 0.90, sign).y - sign * 0.030, 0.905))
                           @ Matrix(((1, 0, 0), (0, 0, 1), (0, 1, 0))).to_4x4())
    recalc_normals(out[-1])
    return out


def build(materials, surface):
    dark, black = materials['Interior'], materials['Plastic']
    carpet = materials['Carpet']
    out = [box('CabinFloor', (-0.20, 0, 0.320), (2.10, 1.42, 0.040), carpet, 0),
           box('ToeBoard', (0.755, 0, 0.415), (0.250, 1.36, 0.020), carpet, 0, (0, -0.82, 0)),
           box('Tunnel', (0.05, 0, 0.365), (1.30, 0.190, 0.085), carpet, 0.025),
           box('Bulkhead', (0.840, 0, 0.570), (0.020, 1.36, 0.52), dark, 0),
           box('RearWall', (-1.330, 0, 0.560), (0.020, 1.30, 0.50), dark, 0),
           box('ParcelShelf', (-1.440, 0, 0.850), (0.400, 1.06, 0.018), black, 0.005)]
    for y in (0.345, -0.345):
        out += front_seat(materials, y)
        # ribbed rubber mat
        out.append(box('FootMat', (0.440, y, 0.3425), (0.400, 0.400, 0.006), materials['Rubber'], 0.003))
        for i in range(7):
            out.append(box('MatRib', (0.440, y - 0.165 + i * 0.055, 0.3465), (0.360, 0.006, 0.004), materials['Rubber'], 0.0012, (0, 0, 0), 1))
    out += rear_bench(materials) + dash.build(materials) + gear_lever(materials)
    for sign in (1, -1):
        out += door_card(materials, surface, sign)
        out.append(box('SunVisor', (0.290, sign * 0.300, 1.300), (0.135, 0.330, 0.018), materials['Headliner'], 0.007,
                       (0, 0.35, 0)))
    return out
