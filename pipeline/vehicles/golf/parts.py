"""Bumpers, arch extensions, stripes, grille, mirrors and other exterior parts, plus a simple cabin."""
import math

import bmesh
import bpy
from mathutils import Vector

import body as shell
import dims
from util import add_object, box, recalc_normals, revolve, round_profile, spline, sweep

# Plan view of the bumper centre lines, from the middle to the end on the arch.
FRONT_BUMPER = [(1.8250, 0.0), (1.8225, 0.35), (1.812, 0.60), (1.790, 0.735), (1.745, 0.788), (1.700, 0.800)]
REAR_BUMPER = [(-1.8250, 0.0), (-1.823, 0.35), (-1.815, 0.60), (-1.792, 0.720), (-1.735, 0.768),
               (-1.640, 0.785)]
BUMPER_Z, REAR_BUMPER_Z, BUMPER_DEPTH, BUMPER_HEIGHT = 0.482, 0.464, 0.074, 0.104


def both_sides(half):
    return [(x, -y) for x, y in reversed(half[1:])] + half


def front_bumper_x(y):
    """Front face of the front bumper at a given y."""
    pts = FRONT_BUMPER
    for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
        if y <= y1:
            return x0 + (x1 - x0) * (y - y0) / (y1 - y0) + BUMPER_DEPTH / 2
    return pts[-1][0]


def bumpers(materials):
    out = []
    for name, half in (('BumperFront', FRONT_BUMPER), ('BumperRear', REAR_BUMPER)):
        z = BUMPER_Z if name == 'BumperFront' else REAR_BUMPER_Z
        path = spline([(x, y, z) for x, y in both_sides(half)], 6)
        out.append(sweep(name, path, round_profile(BUMPER_DEPTH, BUMPER_HEIGHT, 0.014), materials['Plastic']))
        rib = [p + Vector((0.035 if p.x > 0 else -0.035, 0, -0.010)) for p in path[6:-6]]
        out.append(sweep(name + 'Rib', rib, round_profile(0.012, 0.016, 0.004), materials['Plastic']))
    spoiler = [(1.530, -0.750, 0.290), (1.650, -0.715, 0.262), (1.740, -0.620, 0.245), (1.778, -0.40, 0.240),
               (1.786, 0.0, 0.240), (1.778, 0.40, 0.240), (1.740, 0.620, 0.245), (1.650, 0.715, 0.262),
               (1.530, 0.750, 0.290)]
    lip = [(-0.010, 0.058), (-0.016, 0.050), (0.012, -0.062), (0.028, -0.060), (0.012, 0.050), (0.004, 0.058)]
    out.append(sweep('ChinSpoiler', spline(spoiler, 6), lip, materials['Plastic']))
    return out


def arch_flares(materials, surface):
    """Black plastic extensions around the wheel arches."""
    out = []
    r_in, width = shell.ARCH_RADIUS - 0.010, 0.050
    for axle, _, _ in shell.ARCHES:
        for sign in (1, -1):
            centres = [(axle - r_in, z, -1.0, 0.0) for z in (0.250, 0.280)]
            for i in range(49):
                a = math.radians(180 - i * 180 / 48)
                centres.append((axle + r_in * math.cos(a), dims.AXLE_HEIGHT + r_in * math.sin(a),
                                math.cos(a), math.sin(a)))
            centres += [(axle + r_in, z, 1.0, 0.0) for z in (0.280, 0.250)]
            verts, faces = [], []
            for x, z, dx, dz in centres:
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


def strip(name, surface, points, width, material, sign, offset=0.0025, vertical=False):
    """A thin band lying on the body side along (x, z) points."""
    verts, faces = [], []
    for x, z in points:
        for dx, dz in (((-width / 2, 0), (width / 2, 0)) if vertical else ((0, -width / 2), (0, width / 2))):
            hit = surface.side(x + dx, z + dz, sign, offset)
            if hit is None:
                hit = Vector((x + dx, sign * 0.8, z + dz))
            verts.append(hit)
    for i in range(len(points) - 1):
        faces.append((2 * i, 2 * i + 2, 2 * i + 3, 2 * i + 1) if sign < 0 else
                     (2 * i, 2 * i + 1, 2 * i + 3, 2 * i + 2))
    return add_object(name, verts, faces, material)


def line(a, b, n=40):
    return [(a[0] + (b[0] - a[0]) * i / n, a[1] + (b[1] - a[1]) * i / n) for i in range(n + 1)]


def side_trim(materials, surface):
    out = []
    door_front, door_rear = 0.660, -0.492
    arch = shell.ARCH_RADIUS + 0.045
    for sign in (1, -1):
        for a, b in (((1.640, 0.722), (door_front + 0.006, 0.732)), ((door_front - 0.006, 0.732),
                     (door_rear + 0.006, 0.734)), ((door_rear - 0.006, 0.734), (-1.760, 0.726))):
            out.append(strip('WaistLine', surface, line(a, b), 0.014, materials['Trim'], sign, 0.004))
        front, rear = dims.FRONT_AXLE - arch, dims.REAR_AXLE + arch
        for z, width, name in ((0.442, 0.042, 'Stripe'), (0.394, 0.011, 'StripeThin'), (0.292, 0.016, 'SillTrim')):
            out.append(strip(name, surface, line((front, z), (rear, z), 60), width, materials['Trim'], sign))
        # Door shut lines.
        for pts, vertical in ((line((door_front, 0.305), (door_front, 0.915)), True),
                              (line((door_rear, 0.305), (door_rear, 0.905)), True),
                              (line((door_rear, 0.308), (door_front, 0.308)), False)):
            out.append(strip('DoorGap', surface, pts, 0.005, materials['Rubber'], sign, 0.0012, vertical))
        # Bonnet shut line, on top just inside the fold.
        verts, faces = [], []
        for i in range(31):
            x = 1.785 + (0.93 - 1.785) * i / 30
            y = sign * (0.655 + 0.055 * (1.785 - x) / 0.855)
            for dy in (-0.003, 0.003):
                verts.append(surface.top(x, y + dy, 0.0012) or Vector((x, y + dy, 0.8)))
        for i in range(30):
            faces.append((2 * i, 2 * i + 2, 2 * i + 3, 2 * i + 1))
        out.append(add_object('BonnetGap', verts, faces, materials['Rubber']))
    return out


def opening_loops(obj):
    """Closed border loops of a mesh, as lists of points."""
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    remaining = {e for e in bm.edges if e.is_boundary}
    loops = []
    while remaining:
        edge = remaining.pop()
        start, current = edge.verts
        loop = [start, current]
        while current != start:
            nxt = next((e for e in current.link_edges if e in remaining), None)
            if nxt is None:
                break
            remaining.remove(nxt)
            current = nxt.other_vert(current)
            loop.append(current)
        if current == start:
            loops.append([v.co.copy() for v in loop[:-1]])
    bm.free()
    return loops


def openings(materials, body):
    """Window seals and the red frame of the grille follow the borders of the openings."""
    out = []
    for loop in opening_loops(body):
        centre = sum(loop, Vector()) / len(loop)
        if centre.z > 0.95:
            if abs(centre.x) < 1.8:
                up = (0, centre.y, 0) if abs(centre.y) > 0.4 else (1, 0, 1)
                out.append(sweep('Seal', loop, round_profile(0.020, 0.014, 0.006, 2), materials['Rubber'],
                                 Vector(up).normalized(), closed=True))
        elif centre.x > 1.7:
            out.append(sweep('GrilleFrame', loop, round_profile(0.012, 0.012, 0.004, 2), materials['Red'],
                             (1, 0, 0), closed=True))
    return out


def grille(materials):
    out = [box('GrilleBack', (1.730, 0, 0.648), (0.012, 1.45, 0.180), materials['Interior'], 0)]
    for i in range(11):
        z = 0.575 + i * 0.0147
        out.append(box('Slat', (1.783, 0, z), (0.018, 1.400, 0.0050), materials['Plastic'], 0.0015, segments=1))
    for y in (-0.42, -0.21, 0.0, 0.21, 0.42):
        out.append(box('SlatPost', (1.772, y, 0.648), (0.012, 0.012, 0.170), materials['Plastic'], 0.002))
    return out


def text(name, body, location, size, material, rotation, extrude=0.003):
    curve = bpy.data.curves.new(name, 'FONT')
    curve.body = body
    curve.size = size
    curve.extrude = extrude
    curve.align_x = curve.align_y = 'CENTER'
    temp = bpy.data.objects.new(name + 'Curve', curve)
    bpy.context.collection.objects.link(temp)
    mesh = bpy.data.meshes.new_from_object(temp.evaluated_get(bpy.context.evaluated_depsgraph_get()))
    bpy.data.objects.remove(temp)
    mesh.materials.clear()
    mesh.materials.append(material)
    obj = bpy.data.objects.new(name, mesh)
    obj.location, obj.rotation_euler = location, rotation
    bpy.context.collection.objects.link(obj)
    return obj


def badges(materials):
    front = (math.pi / 2, 0, math.pi / 2)
    back = (math.pi / 2, 0, -math.pi / 2)
    x, z, r = 1.800, 0.649, 0.058
    out = [revolve('EmblemBack', [(0.001, -0.004), (r, -0.004), (r, 0.0)], materials['Trim'], 40, (x, 0, z), 'x'),
           revolve('EmblemRing', [(r, -0.002), (r - 0.003, 0.006), (r - 0.008, 0.006), (r - 0.010, -0.002)],
                   materials['Chrome'], 40, (x, 0, z), 'x')]
    for stroke in ([(-0.018, 0.047), (0.0, 0.006), (0.018, 0.047)],
                   [(-0.042, 0.026), (-0.020, -0.042), (0.0, -0.004), (0.020, -0.042), (0.042, 0.026)]):
        out.append(sweep('EmblemLetter', [(x + 0.002, y, z + dz) for y, dz in stroke],
                         round_profile(0.008, 0.008, 0.002), materials['Chrome'], (1, 0, 0)))
    out.append(box('GtiPlate', (1.793, 0.245, 0.645), (0.006, 0.150, 0.070), materials['Trim'], 0.002))
    out.append(text('GTI', 'GTI', (1.798, 0.245, 0.645), 0.066, materials['Chrome'], front))
    for body, y, width in (('VOLKSWAGEN', 0.50, 0.20), ('GOLF GTI', -0.52, 0.20)):
        out.append(box('NamePlate', (-1.828, y, 0.778), (0.006, width, 0.034), materials['Trim'], 0.002))
        out.append(text('Name', body, (-1.833, y, 0.778), 0.026, materials['Chrome'], back, 0.001))
    return out


def details(materials, surface, antenna_tip):
    out = []
    # Number plates.
    out.append(box('PlateFront', (1.858, 0, 0.362), (0.006, 0.515, 0.112), materials['Plate'], 0.002))
    out.append(text('PlateText', 'Golf I GTI', (1.863, 0, 0.362), 0.058, materials['Trim'],
                    (math.pi / 2, 0, math.pi / 2), 0.001))
    out.append(box('PlateRear', (-1.845, 0, 0.635), (0.006, 0.515, 0.112), materials['Plate'], 0.002))
    # Door mirrors, handles, fuel cap.
    for sign in (1, -1):
        out.append(box('Mirror', (0.335, sign * 0.868, 0.985), (0.080, 0.160, 0.098), materials['Plastic'], 0.022,
                       (0, 0, sign * math.radians(8))))
        out.append(box('MirrorGlass', (0.293, sign * 0.870, 0.985), (0.004, 0.138, 0.076), materials['Chrome'],
                       0.002, (0, 0, sign * math.radians(8))))
        out.append(box('MirrorFoot', (0.365, sign * 0.780, 0.942), (0.050, 0.060, 0.040), materials['Plastic'],
                       0.012))
        hit = surface.side(-0.345, 0.825, sign)
        y = abs(hit.y) if hit else 0.805
        out.append(box('HandleDish', (-0.340, sign * (y - 0.001), 0.820), (0.165, 0.006, 0.052),
                       materials['Trim'], 0.002))
        out.append(box('Handle', (-0.345, sign * (y + 0.016), 0.828), (0.150, 0.020, 0.024), materials['Chrome'],
                       0.008))
    hit = surface.side(-1.452, 0.815, -1)
    if hit:
        out.append(revolve('FuelCap', [(0.066, -0.014), (0.064, -0.002), (0.050, 0.000), (0.040, 0.008),
                                       (0.001, 0.010)], materials['Plastic'], 40,
                           (hit.x, hit.y + 0.002, hit.z), 'y'))
        for v in out[-1].data.vertices:  # mirror outwards on the right side
            v.co.y = 2 * hit.y - v.co.y
        recalc_normals(out[-1])
    # Quarter light divider in the door window.
    for sign in (1, -1):
        out.append(sweep('Divider', [(0.300, sign * 0.772, 0.930), (0.272, sign * 0.648, 1.298)],
                         round_profile(0.022, 0.012, 0.004, 2), materials['Rubber'], (0, sign, 0)))
    # Aerial.
    base = Vector((0.820, 0.700, 0.920))
    tip = Vector(antenna_tip)
    out.append(sweep('AerialFoot', [base, base.lerp(tip, 0.04)], round_profile(0.018, 0.018, 0.008),
                     materials['Chrome'], (1, 0, 0)))
    out.append(sweep('Aerial', [base, tip], round_profile(0.006, 0.006, 0.002, 2), materials['Trim'], (1, 0, 0)))
    # Wipers, parked towards the right hand side.
    for pivot, end in ((-0.03, -0.55), (0.43, -0.05)):
        arm, blade = [], []
        for i in range(13):
            t = i / 12
            y = pivot + (end - pivot) * t
            p = surface.top(0.885 - 0.085 * math.sin(math.pi / 2 * t) - 0.02 * y * y, y, 0.022)
            if p is None:
                p = Vector((0.82, y, 0.98))
            arm.append(p)
            if i > 2:
                blade.append(p + Vector((0.022, 0, -0.008)))
        out.append(sweep('WiperArm', arm, round_profile(0.012, 0.010, 0.003, 2), materials['Plastic']))
        out.append(sweep('WiperBlade', blade, round_profile(0.010, 0.022, 0.003, 2), materials['Rubber']))
    out.append(sweep('Exhaust', [(-1.50, 0.45, 0.250), (-1.84, 0.47, 0.250)],
                     round_profile(0.050, 0.050, 0.024), materials['Chrome']))
    # Tailgate lock, rear wiper and the fog lamp under the rear bumper.
    lock = surface.front(0.0, 0.820, -1)
    if lock:
        out.append(revolve('Lock', [(0.024, 0.004), (0.022, -0.010), (0.010, -0.014), (0.001, -0.014)],
                           materials['Trim'], 24, lock, 'x'))
    wiper = [surface.front(y, z, -1, 0.022) for y, z in ((0.10, 0.950), (0.20, 0.975), (0.30, 1.040),
                                                         (0.38, 1.150))]
    if all(wiper):
        out.append(sweep('RearWiper', spline(wiper, 6), round_profile(0.012, 0.012, 0.004, 2),
                         materials['Plastic'], (-1, 0, 0)))
    out.append(box('RearFog', (-1.800, 0.40, 0.350), (0.055, 0.160, 0.075), materials['LensRed'], 0.015))
    # Roof drip rails above the doors.
    for sign in (1, -1):
        rail = [(x, sign * (y + 0.006), z - 0.004) for x, y, z in
                [(0.56, 0.680, 1.133)] + shell.ROOF_EDGE[:]]
        out.append(sweep('DripRail', spline(rail[1:], 4), round_profile(0.012, 0.010, 0.004, 2),
                         materials['Paint'], (0, 0, 1)))
    return out


def underside(materials):
    """Floor, wheel housings and brakes."""
    dark = materials['Interior']
    out = [box('Floor', (0.0, 0, 0.235), (3.40, 1.04, 0.030), dark, 0),
           box('FloorMiddle', ((dims.FRONT_AXLE + dims.REAR_AXLE) / 2, 0, 0.228),
               (dims.WHEELBASE - 2 * shell.ARCH_RADIUS - 0.01, 1.52, 0.030), dark, 0)]
    radius = shell.ARCH_RADIUS + 0.012
    for axle, _, _ in shell.ARCHES:
        for sign in (1, -1):
            verts, faces = [], []
            for i in range(25):
                a = math.radians(-8 + 196 * i / 24)
                x, z = axle + radius * math.cos(a), dims.AXLE_HEIGHT + radius * math.sin(a)
                verts += [(x, sign * 0.50, z), (x, sign * 0.765, z), (axle, sign * 0.50, dims.AXLE_HEIGHT)]
            for i in range(24):
                a = i * 3
                faces += [(a, a + 1, a + 4, a + 3), (a, a + 3, a + 2)]
            out.append(add_object('Housing', verts, faces, dark))
            track = dims.TRACK_FRONT if axle > 0 else dims.TRACK_REAR
            out.append(revolve('Brake', [(0.001, 0.0), (0.12, 0.0), (0.12, sign * 0.018), (0.001, sign * 0.018)],
                               materials['Chrome'], 40, (axle, sign * (track / 2 - 0.035), dims.AXLE_HEIGHT)))
    return out


def cabin(materials):
    """Placeholder cabin so that the windows do not look into an empty shell."""
    dark = materials['Interior']
    out = [box('Dashboard', (0.66, 0, 0.855), (0.28, 1.38, 0.13), dark, 0.05),
           box('ParcelShelf', (-1.45, 0, 0.885), (0.42, 1.10, 0.025), dark, 0.005),
           box('CabinFloor', (-0.2, 0, 0.32), (2.0, 1.40, 0.04), dark, 0)]
    for y in (0.36, -0.36):
        out += [box('SeatBase', (-0.12, y, 0.47), (0.48, 0.50, 0.16), dark, 0.06),
                box('SeatBack', (-0.38, y, 0.79), (0.15, 0.48, 0.56), dark, 0.06, (0, -0.25, 0)),
                box('HeadRest', (-0.48, y, 1.16), (0.09, 0.24, 0.15), dark, 0.04)]
    out += [box('RearSeat', (-0.90, 0, 0.50), (0.45, 1.25, 0.18), dark, 0.06),
            box('RearBack', (-1.14, 0, 0.73), (0.14, 1.25, 0.42), dark, 0.05, (0, -0.3, 0))]
    wheel = [(0.185 + 0.016 * math.cos(a), 0.016 * math.sin(a)) for a in
             [2 * math.pi * i / 12 for i in range(13)]]
    ring = revolve('SteeringWheel', wheel, dark, 48, (0, 0, 0), 'x')
    ring.location, ring.rotation_euler = (0.40, 0.36, 0.905), (0, -0.35, 0)
    out.append(ring)
    out.append(box('Mirror_inside', (0.36, 0, 1.262), (0.02, 0.22, 0.06), dark, 0.01))
    return out
