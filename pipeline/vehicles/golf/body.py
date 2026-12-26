"""The body shell: one quad cage (left half) with Mirror and Subdivision Surface.

Edge loops follow the car's feature lines. The points below lie ON the real surface: the cage vertices are
solved so that the subdivided surface passes through them.
"""
import math

import bmesh
import bpy
from mathutils import Vector

import dims
from util import Surface

# Side columns from nose to tail: x at the waist line, x at the belt line.
COLUMNS = [(1.790, 1.790), (1.625, 1.600), (1.310, 1.300), (1.000, 0.950), (0.790, 0.760), (0.656, 0.540),
           (0.300, 0.230), (-0.060, -0.110), (-0.430, -0.450), (-0.784, -0.800), (-1.010, -1.020),
           (-1.265, -1.270), (-1.515, -1.500), (-1.768, -1.720)]
NOSE, A_BASE, TAIL = 0, 4, 13

# Heights and half widths of the side rows: sill, lower stripe, upper stripe, waist crease.
ROW_Z = [0.232, 0.305, 0.462, 0.725]
ROW_Y = [0.770, 0.798, 0.810, 0.812]

# Plan view taper: (x, factor on the half widths).
TAPER = [(1.80, 0.915), (1.62, 0.958), (1.31, 0.990), (0.66, 1.000), (-0.50, 1.000), (-1.01, 0.992),
         (-1.51, 0.945), (-1.80, 0.880)]

# Belt line (bonnet edge in front, window sill behind): (x, half width, z) per column.
BELT = [(1.790, 0.710, 0.757), (1.600, 0.748, 0.785), (1.300, 0.766, 0.838), (0.950, 0.774, 0.895),
        (0.760, 0.777, 0.916), (0.540, 0.776, 0.900), (0.230, 0.780, 0.895), (-0.110, 0.781, 0.893),
        (-0.450, 0.781, 0.894), (-0.800, 0.780, 0.898), (-1.020, 0.775, 0.902), (-1.270, 0.759, 0.910),
        (-1.500, 0.735, 0.930), (-1.720, 0.705, 0.933)]

# Roof edge above columns A_BASE..TAIL: (x, half width). Its height follows the roof curve.
ROOF_SIDE = [(0.305, 0.556), (0.120, 0.572), (-0.100, 0.5795), (-0.310, 0.5825), (-0.540, 0.5825),
             (-0.765, 0.579), (-0.905, 0.575), (-1.035, 0.569), (-1.165, 0.561), (-1.285, 0.549)]


def roof_z(x):
    return 1.395 - 0.064 * (x + 0.35) ** 2


ROOF_EDGE = [(x, y, roof_z(x) - 0.038 + 0.022 * (x + 0.5) ** 2) for x, y in ROOF_SIDE]

# Centre line (x, z) matching each point of the loop nose -> bonnet -> A pillar -> roof -> tailgate -> tail.
NOSE_CENTRE = [(1.722, 0.278), (1.808, 0.385), (1.828, 0.562), (1.831, 0.690)]
BONNET_CENTRE = [(1.824, 0.772), (1.622, 0.818), (1.320, 0.873), (1.050, 0.918), (0.912, 0.938)]
PILLAR_CENTRE = [(0.858, 0.975), (0.628, 1.166), (0.425, 1.318)]
ROOF_X = [0.335, 0.135, -0.100, -0.310, -0.540, -0.765, -0.910, -1.050, -1.190, -1.340]
ROOF_CENTRE = [(x, roof_z(x)) for x in ROOF_X]  # one even curve
HATCH_CENTRE = [(-1.440, 1.288), (-1.590, 1.116), (-1.714, 0.988)]
TAIL_CENTRE = [(-1.822, 0.723), (-1.822, 0.535), (-1.797, 0.415), (-1.682, 0.238)]

# Position across the car of the four rows between centre and edge.
ACROSS = [0.0, 0.40, 0.755, 0.918, 1.0]

# Wheel arch opening: angle on the circle for the points from rear to front.
ARCH_RADIUS = 0.338
ARCH_FLARE = 0.045
ARCH_ANGLES = [180, 160, 137, 114, 90, 66, 43, 20, 0]
ARCHES = [(dims.FRONT_AXLE, 1, 5), (dims.REAR_AXLE, 9, 13)]  # axle x, front column, rear column


def lerp(a, b, t):
    return a + (b - a) * t


def side_y(z):
    """Half width of the side at a height, so that the arches stay flush with the panel."""
    pts = list(zip(ROW_Z, ROW_Y))
    if z <= pts[0][0]:
        return pts[0][1]
    for (z0, y0), (z1, y1) in zip(pts, pts[1:]):
        if z <= z1:
            return lerp(y0, y1, (z - z0) / (z1 - z0))
    return pts[-1][1]


def taper(x):
    pts = sorted(TAPER)
    if x <= pts[0][0]:
        return pts[0][1]
    for (x0, f0), (x1, f1) in zip(pts, pts[1:]):
        if x <= x1:
            return lerp(f0, f1, (x - x0) / (x1 - x0))
    return pts[-1][1]


class Cage:
    def __init__(self):
        self.points = []
        self.keys = {}
        self.faces = []  # (indices, tag)
        self.creases = {}
        self.corners = {}  # vertex -> crease, rounds the corners of openings

    def v(self, key, p=None):
        if key not in self.keys:
            self.keys[key] = len(self.points)
            self.points.append(Vector(p))
        return self.keys[key]

    def face(self, idx, tag='paint'):
        self.faces.append((tuple(idx), tag))

    def crease(self, idx, value):
        for a, b in zip(idx, idx[1:]):
            self.creases[frozenset((a, b))] = max(value, self.creases.get(frozenset((a, b)), 0))


def build_cage():
    c = Cage()
    has_low_rows = [True] * len(COLUMNS)
    for _, front, rear in ARCHES:
        for i in range(front + 1, rear):
            has_low_rows[i] = False

    # Side rows 0..3 plus the belt (row 4).
    side = {}
    for i, (x3, x4) in enumerate(COLUMNS):
        rows = range(4) if has_low_rows[i] else [3]
        for r in rows:
            x = x3 if i != TAIL else x3 + [0.108, -0.007, -0.022, -0.017][r]
            y = ROW_Y[r] * taper(x3)
            z = ROW_Z[r]
            if i == NOSE:  # the nose panel has its own row heights
                x, y, z = [(1.645, 0.612, 0.270), (1.765, 0.722, 0.385), (1.790, 0.748, 0.562),
                           (1.791, 0.750, 0.690)][r]
            elif i == 1 and r < 2:
                y = [0.690, 0.748][r]    # the valance draws in below the bumper
            elif i == TAIL:
                y = [0.640, 0.708, 0.718, 0.718][r]
                z = [0.236, 0.395, ROW_Z[2], ROW_Z[3]][r]  # the tail corner tucks up
            side[i, r] = c.v(('side', i, r), (x, y, z))
        side[i, 4] = c.v(('side', i, 4), BELT[i])

    for i in range(len(COLUMNS) - 1):
        for r in range(4):
            if all((k, q) in side for k in (i, i + 1) for q in (r, r + 1)):
                c.face([side[i, r], side[i + 1, r], side[i + 1, r + 1], side[i, r + 1]])

    # Wheel arches: an outer ring of side vertices, a flare seat and the opening.
    arch_loops = []
    for axle, front, rear in ARCHES:
        outer = [side[rear, 0], side[rear, 1], side[rear, 2]]
        outer += [side[i, 3] for i in range(rear, front - 1, -1)]
        outer += [side[front, 2], side[front, 1], side[front, 0]]
        angles = ARCH_ANGLES
        assert len(outer) == len(angles) + 2
        opening = [(axle + ARCH_RADIUS * math.cos(math.radians(a)),
                    dims.AXLE_HEIGHT + ARCH_RADIUS * math.sin(math.radians(a))) for a in angles]
        opening = [(opening[0][0] - 0.004, ROW_Z[0])] + opening + [(opening[-1][0] + 0.004, ROW_Z[0])]
        inner, middle = [], []
        for k, (x, z) in enumerate(opening):
            y = side_y(z) * taper(x)
            inner.append(c.v(('arch', axle, k), (x, y - 0.002, z)))
            d = Vector((x - axle, max(z - dims.AXLE_HEIGHT, 0))).normalized()
            seat_z = z + d.y * ARCH_FLARE if k not in (0, 10) else z
            middle.append(c.v(('seat', axle, k), (x + d.x * ARCH_FLARE, side_y(seat_z) * taper(x), seat_z)))
        for k in range(len(outer) - 1):
            c.face([inner[k], middle[k], middle[k + 1], inner[k + 1]])
            c.face([middle[k], outer[k], outer[k + 1], middle[k + 1]])
        c.crease(inner, 0.85)
        arch_loops.append(inner)

    # Greenhouse side: rows belt, window bottom, window middle, window top, roof edge.
    green = {}
    columns = range(A_BASE, len(COLUMNS))
    for i, top in zip(columns, ROOF_EDGE):
        base = Vector(BELT[i])
        top = Vector(top)
        green[i, 0] = side[i, 4]
        for r, t in ((1, 0.25), (2, 0.52), (3, 0.78)):    # even rows keep the surface free of folds
            p = base.lerp(top, t)
            p.y += 0.010 * math.sin(math.pi * t)  # tumblehome is slightly curved
            green[i, r] = c.v(('green', i, r), p)
        green[i, 4] = c.v(('green', i, 4), top)

    for i in range(A_BASE, TAIL):
        for r in range(4):
            tag = 'paint'
            c.face([green[i, r], green[i + 1, r], green[i + 1, r + 1], green[i, r + 1]], tag)

    # The loop from the nose over the top to the tail, filled across to the centre line.
    loop, centre, sharp = [], [], []

    def add(edge, cx_cz, tag_after, power):
        loop.append(edge)
        centre.append(cx_cz)
        sharp.append((tag_after, power))

    for r in range(4):
        add(side[NOSE, r], NOSE_CENTRE[r], 'nose%d' % r, 3.0)
    for i in range(A_BASE + 1):
        add(side[i, 4], BONNET_CENTRE[i], 'bonnet' if i < A_BASE else 'cowl', 2.6)
    for r in range(1, 4):
        add(green[A_BASE, r], PILLAR_CENTRE[r - 1], 'screen' if r < 3 else 'header', 2.7)
    for i, p in zip(columns, ROOF_CENTRE):
        add(green[i, 4], p, 'roof' if i < TAIL else 'hinge', 2.7)
    for r in (3, 2, 1):
        add(green[TAIL, r], HATCH_CENTRE[3 - r], 'hatchglass' if r > 1 else 'hatchbase', 2.9)
    add(side[TAIL, 4], (-1.764, 0.916), 'panel', 2.4)
    for r in (3, 2, 1, 0):
        add(side[TAIL, r], TAIL_CENTRE[3 - r], 'tail', 2.6)

    grid = []
    for k, (edge, (cx, cz), (_, power)) in enumerate(zip(loop, centre, sharp)):
        e = c.points[edge]
        row = []
        for v, a in enumerate(ACROSS[:-1]):
            p = (cx + (e.x - cx) * a ** power, e.y * a, cz + (e.z - cz) * a ** power)
            row.append(c.v(('across', k, v), p))
        row.append(edge)
        grid.append(row)

    for k in range(len(grid) - 1):
        for v in range(4):
            c.face([grid[k][v], grid[k + 1][v], grid[k + 1][v + 1], grid[k][v + 1]])

    # Feature lines: (vertices, crease).
    c.crease([side[i, 3] for i in range(len(COLUMNS))], 0.55)
    c.crease([side[i, 4] for i in range(A_BASE + 1)], 0.75)
    c.crease([side[i, 4] for i in range(A_BASE, len(COLUMNS))], 0.45)
    c.crease([green[i, 4] for i in columns], 0.45)
    c.crease([green[A_BASE, r] for r in range(5)], 0.55)
    c.crease([green[TAIL, r] for r in range(5)], 0.55)
    c.crease([side[TAIL, r] for r in range(5)], 0.45)
    c.crease([side[NOSE, r] for r in range(5)], 0.65)
    c.crease(grid[loop.index(side[NOSE, 4])], 0.75)   # bonnet front edge
    c.crease(grid[loop.index(side[TAIL, 4])], 0.45)

    return c, arch_loops


def cage_object(name, cage, tags, materials, slot_of):
    used = sorted({i for idx, tag in cage.faces if tag in tags for i in idx})
    remap = {old: new for new, old in enumerate(used)}
    faces = [(tuple(remap[i] for i in idx), tag) for idx, tag in cage.faces if tag in tags]
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([tuple(cage.points[i]) for i in used], [], [f for f, _ in faces])
    mesh.update()
    for mat in materials:
        mesh.materials.append(mat)
    for poly, (_, tag) in zip(mesh.polygons, faces):
        poly.material_index = slot_of[tag]
        poly.use_smooth = True
    creases = mesh.attributes.new('crease_edge', 'FLOAT', 'EDGE')
    for edge in mesh.edges:
        key = frozenset(used[i] for i in edge.vertices)
        creases.data[edge.index].value = cage.creases.get(key, 0)
    sharp = mesh.attributes.new('crease_vert', 'FLOAT', 'POINT')
    for new, old in enumerate(used):
        sharp.data[new].value = cage.corners.get(old, 0)
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.faces.ensure_lookup_table()
    top = max(bm.faces, key=lambda f: f.calc_center_median().z)
    if top.normal.z < 0:
        bmesh.ops.reverse_faces(bm, faces=bm.faces)
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    mirror = obj.modifiers.new('Mirror', 'MIRROR')
    mirror.use_axis = (False, True, False)
    mirror.use_clip = True
    mirror.merge_threshold = 0.0005
    subsurf = obj.modifiers.new('Subdivision', 'SUBSURF')
    subsurf.levels = subsurf.render_levels = 3
    subsurf.boundary_smooth = 'ALL'
    return obj, used


def solve_cage(obj, targets, iterations=14):
    """Move the cage vertices until the subdivided surface passes through the target points."""
    mesh = obj.data
    subsurf = obj.modifiers['Subdivision']
    subsurf.levels = 2
    depsgraph = bpy.context.evaluated_depsgraph_get()
    for _ in range(iterations):
        depsgraph.update()
        worst = 0
        evaluated = obj.evaluated_get(depsgraph).to_mesh()
        for i, vert in enumerate(mesh.vertices):
            delta = targets[i] - evaluated.vertices[i].co
            if abs(targets[i].y) < 1e-6:
                delta.y = 0
            vert.co += delta * 0.7
            worst = max(worst, delta.length)
        mesh.update()
        obj.evaluated_get(depsgraph).to_mesh_clear()
        print('INFO solve', round(worst, 5))
    subsurf.levels = 3


def bake(obj, name):
    """Apply the modifiers into a new object."""
    depsgraph = bpy.context.evaluated_depsgraph_get()
    mesh = bpy.data.meshes.new_from_object(obj.evaluated_get(depsgraph))
    mesh.name = name
    out = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(out)
    return out


def build(materials):
    """The smooth shell and a coarser copy a little inside it."""
    cage, _ = build_cage()
    body_cage, used = cage_object('BodyCage', cage, {'paint'}, [materials['Paint']], {'paint': 0})
    solve_cage(body_cage, [cage.points[i] for i in used])
    body = bake(body_cage, 'Body')
    body_cage.modifiers['Subdivision'].levels = 2
    liner = bake(body_cage, 'Liner')
    skin = Surface(body)
    for vert in liner.data.vertices:
        hit, normal = skin.nearest(vert.co)
        if normal.dot(vert.normal) < 0.6 and vert.co.y > 0:
            print('INFO fold', [round(c, 3) for c in vert.co], [round(c, 2) for c in vert.normal],
                  [round(c, 2) for c in normal])
        vert.co = hit - normal * 0.018
    liner.data.materials.clear()
    liner.data.materials.append(materials['Interior'])
    liner.data.materials.append(materials['Headliner'])
    body_cage.modifiers['Subdivision'].levels = 3
    body_cage.hide_viewport = body_cage.hide_render = True
    return body, liner
