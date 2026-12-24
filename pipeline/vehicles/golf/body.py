"""The body shell: one quad cage (left half) with Mirror and Subdivision Surface.

Edge loops follow the car's feature lines. The points below lie ON the real surface: the cage vertices are
solved so that the subdivided surface passes through them.
"""
import math

import bmesh
import bpy
from mathutils import Vector

import dims

# Side columns from nose to tail: x at the waist line, x at the belt line.
COLUMNS = [(1.790, 1.790), (1.625, 1.600), (1.310, 1.300), (1.000, 0.950), (0.790, 0.760), (0.656, 0.560),
           (0.070, 0.070), (-0.450, -0.430), (-0.525, -0.530), (-0.784, -0.800), (-1.010, -1.020),
           (-1.265, -1.270), (-1.515, -1.500), (-1.768, -1.720)]
NOSE, A_BASE, TAIL = 0, 4, 13

# Heights and half widths of the side rows: sill, lower stripe, upper stripe, waist crease.
ROW_Z = [0.232, 0.305, 0.462, 0.725]
ROW_Y = [0.770, 0.798, 0.812, 0.815]

# Plan view taper: (x, factor on the half widths).
TAPER = [(1.80, 0.915), (1.62, 0.958), (1.31, 0.990), (0.66, 1.000), (-0.50, 1.000), (-1.01, 0.992),
         (-1.51, 0.945), (-1.80, 0.880)]

# Belt line (bonnet edge in front, window sill behind): (x, half width, z) per column.
BELT = [(1.790, 0.710, 0.757), (1.600, 0.748, 0.785), (1.300, 0.766, 0.838), (0.950, 0.774, 0.895),
        (0.760, 0.775, 0.925), (0.560, 0.772, 0.918), (0.070, 0.777, 0.913), (-0.430, 0.777, 0.913),
        (-0.530, 0.777, 0.916), (-0.800, 0.776, 0.919), (-1.020, 0.771, 0.922), (-1.270, 0.756, 0.926),
        (-1.500, 0.735, 0.930), (-1.720, 0.705, 0.933)]

# Roof edge above columns A_BASE..TAIL: (x, half width). Its height follows the roof curve.
ROOF_SIDE = [(0.305, 0.612), (0.195, 0.613), (-0.130, 0.615), (-0.465, 0.615), (-0.575, 0.612),
             (-0.765, 0.606), (-0.905, 0.599), (-1.035, 0.590), (-1.165, 0.578), (-1.285, 0.562)]


def roof_z(x):
    return 1.395 - 0.064 * (x + 0.35) ** 2


ROOF_EDGE = [(x, y, roof_z(x) - 0.046 + 0.012 * (x + 0.5) ** 2) for x, y in ROOF_SIDE]

# Centre line (x, z) matching each point of the loop nose -> bonnet -> A pillar -> roof -> tailgate -> tail.
NOSE_CENTRE = [(1.755, 0.272), (1.815, 0.385), (1.828, 0.562), (1.830, 0.732)]
BONNET_CENTRE = [(1.824, 0.772), (1.622, 0.818), (1.320, 0.873), (1.050, 0.918), (0.912, 0.938)]
PILLAR_CENTRE = [(0.858, 0.975), (0.628, 1.166), (0.425, 1.318)]
ROOF_X = [0.335, 0.210, -0.130, -0.465, -0.575, -0.765, -0.910, -1.050, -1.190, -1.340]
ROOF_CENTRE = [(x, roof_z(x)) for x in ROOF_X]  # one even curve
HATCH_CENTRE = [(-1.440, 1.288), (-1.590, 1.116), (-1.714, 0.988)]
TAIL_CENTRE = [(-1.822, 0.723), (-1.822, 0.535), (-1.800, 0.430), (-1.738, 0.345)]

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
            x = x3 if i != TAIL else x3 + [0.068, -0.012, -0.022, -0.017][r]
            y = ROW_Y[r] * taper(x3)
            z = ROW_Z[r]
            if i == NOSE:  # the nose panel has its own row heights
                x, y, z = [(1.705, 0.690, 0.272), (1.770, 0.728, 0.385), (1.790, 0.748, 0.562),
                           (1.790, 0.750, 0.732)][r]
            elif i == TAIL:
                y = [0.690, 0.712, 0.718, 0.718][r]
                z = [0.318, 0.385, ROW_Z[2], ROW_Z[3]][r]  # the tail corner tucks up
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
        # Behind the quarter window there is no frame edge to follow, so row 1 sits higher.
        z1, z3 = base.z + {12: 0.10, 13: 0.055}.get(i, 0.024), top.z - 0.042
        for r, z in ((1, z1), (2, lerp(z1, z3, 0.5)), (3, z3)):
            t = (z - base.z) / (top.z - base.z)
            p = base.lerp(top, t)
            p.y += 0.010 * math.sin(math.pi * t)  # tumblehome is slightly curved
            green[i, r] = c.v(('green', i, r), p)
        green[i, 4] = c.v(('green', i, 4), top)

    windows = {(5, 6), (6, 7), (8, 9), (9, 10), (10, 11)}
    for i in range(A_BASE, TAIL):
        for r in range(4):
            tag = 'glass' if (i, i + 1) in windows and r in (1, 2) else 'paint'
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
        add(green[A_BASE, r], PILLAR_CENTRE[r - 1], 'screen' if r < 3 else 'header', 2.2)
    for i, p in zip(columns, ROOF_CENTRE):
        add(green[i, 4], p, 'roof' if i < TAIL else 'hinge', 2.0)
    for r in (3, 2, 1):
        add(green[TAIL, r], HATCH_CENTRE[3 - r], 'hatchglass' if r > 1 else 'hatchbase', 2.4)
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
            part = sharp[k][0]
            tag = 'paint'
            if part == 'screen' or (part == 'header' and False):
                tag = 'glass' if v < 3 else 'paint'
            if part == 'hatchglass':
                tag = 'glass' if v < 2 else ('black' if v == 2 else 'paint')
            if part in ('hatchbase', 'panel'):
                tag = 'black' if v < 3 and part == 'hatchbase' else 'paint'
            if part == 'nose2' and v < 3:
                tag = 'grille'
            c.face([grid[k][v], grid[k + 1][v], grid[k + 1][v + 1], grid[k][v + 1]], tag)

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

    for i in (5, 7, 8, 11):
        for r in (1, 3):
            c.corners[green[i, r]] = 0.45
    screen = loop.index(side[A_BASE, 4])
    hatch = loop.index(green[TAIL, 3])
    for k, v in ((screen + 1, 3), (screen + 3, 3), (hatch, 2), (hatch + 2, 2)):
        c.corners[grid[k][v]] = 0.45
    for r in (2, 3):
        c.corners[grid[r][3]] = 0.5

    # Borders of the openings stay crisp.
    edges = {}
    for idx, tag in c.faces:
        for a, b in zip(idx, idx[1:] + idx[:1]):
            edges.setdefault(frozenset((a, b)), set()).add(tag)
    for edge, tags in edges.items():
        if len(tags) > 1 and tags & {'glass', 'grille'}:
            c.creases[edge] = max(c.creases.get(edge, 0), 0.8)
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
        evaluated = obj.evaluated_get(depsgraph).to_mesh()
        for i, vert in enumerate(mesh.vertices):
            delta = targets[i] - evaluated.vertices[i].co
            if abs(targets[i].y) < 1e-6:
                delta.y = 0
            vert.co += delta * 0.7
        mesh.update()
        obj.evaluated_get(depsgraph).to_mesh_clear()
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
    cage, arch_loops = build_cage()
    paint = [materials[n] for n in ('Paint', 'Trim')]
    body_cage, used = cage_object('BodyCage', cage, {'paint', 'black'}, paint, {'paint': 0, 'black': 1})
    solve_cage(body_cage, [cage.points[i] for i in used])
    body = bake(body_cage, 'Body')
    body.data.set_sharp_from_angle(angle=math.radians(55))

    # Glass shares the opening borders with the body, then sits a few millimetres inside.
    glass_cage, used_glass = cage_object('GlassCage', cage, {'glass'}, [materials['Glass']], {'glass': 0})
    solved = {old: body_cage.data.vertices[new].co.copy() for new, old in enumerate(used)}
    targets = [cage.points[i] for i in used_glass]
    for new, old in enumerate(used_glass):
        if old in solved:
            glass_cage.data.vertices[new].co = solved[old]
    solve_cage(glass_cage, targets)
    glass = bake(glass_cage, 'Glass')
    normals = [v.normal.copy() for v in glass.data.vertices]
    for vert, normal in zip(glass.data.vertices, normals):
        vert.co -= normal * 0.006

    liner = bake(body_cage, 'Liner')
    normals = [v.normal.copy() for v in liner.data.vertices]
    for vert, normal in zip(liner.data.vertices, normals):
        vert.co -= normal * 0.012
    liner.data.flip_normals()
    liner.data.materials.clear()
    liner.data.materials.append(materials['Interior'])
    for poly in liner.data.polygons:
        poly.material_index = 0

    for obj in (body_cage, glass_cage):
        obj.hide_viewport = obj.hide_render = True
    return body, glass, liner
