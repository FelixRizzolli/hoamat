"""Mesh helpers. Every part is made as its own object and tagged with the export group."""
import math
from contextlib import contextmanager
import bpy
import bmesh
from mathutils import Matrix, Vector
import materials

PARTS = {}      # export group -> objects
CURRENT = []    # opening part that new objects belong to


@contextmanager
def part(name):
    """Objects made inside belong to this opening part: <name>, <name>Glass, <name>Badges."""
    CURRENT.append(name)
    yield
    CURRENT.pop()


def put(o, group):
    if CURRENT and CURRENT[-1]:
        group = CURRENT[-1] + (group if group in ('Glass', 'Badges') else '')
    PARTS.setdefault(group, []).append(o)


def interp(table, x):
    """Piecewise linear lookup in [(x, y), ...] with x rising."""
    if x <= table[0][0]:
        return table[0][1]
    for (x0, y0), (x1, y1) in zip(table, table[1:]):
        if x <= x1:
            return y0 + (y1 - y0) * (x - x0) / (x1 - x0)
    return table[-1][1]


def spline(points, n):
    """n points spread evenly along a Catmull-Rom curve through the points."""
    p = [Vector(q) for q in points]
    p = [p[0] * 2 - p[1]] + p + [p[-1] * 2 - p[-2]]
    fine = []
    for i in range(1, len(p) - 2):
        for k in range(20):
            t = k / 20
            a, b, c, d = p[i - 1], p[i], p[i + 1], p[i + 2]
            fine.append(0.5 * ((2 * b) + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t
                               + (3 * b - a - 3 * c + d) * t * t * t))
    fine.append(p[-2])
    length = [0.0]
    for a, b in zip(fine, fine[1:]):
        length.append(length[-1] + (b - a).length)
    out, j = [], 0
    for i in range(n):
        s = length[-1] * i / (n - 1)
        while j < len(fine) - 2 and length[j + 1] < s:
            j += 1
        f = (s - length[j]) / max(length[j + 1] - length[j], 1e-9)
        out.append(fine[j].lerp(fine[j + 1], min(max(f, 0), 1)))
    return out


def obj(name, verts, faces, mat='Paint', group='Body', face_mats=None, creases=(), mirror=False,
        subdiv=0, bevel=0.0, solidify=0.0, smooth=True, recalc=True, facing=None):
    """mat: default slot; face_mats: slot name per face; creases: vertex index pairs.

    facing: direction an open sheet is seen from; without it Blender guesses the side."""
    names = [mat]
    for m in face_mats or []:
        if m not in names:
            names.append(m)
    me = bpy.data.meshes.new(name)
    me.from_pydata([tuple(v) for v in verts], [], faces)
    for n in names:
        me.materials.append(materials.get(n))
    for i, poly in enumerate(me.polygons):
        poly.material_index = names.index(face_mats[i]) if face_mats else 0
        poly.use_smooth = smooth
    bm = bmesh.new()
    bm.from_mesh(me)
    if recalc:
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    if facing:
        bm.normal_update()
        if sum(f.normal.dot(Vector(facing)) * f.calc_area() for f in bm.faces) < 0:
            bmesh.ops.reverse_faces(bm, faces=bm.faces)
    if creases:
        layer = bm.edges.layers.float.new('crease_edge')
        bm.verts.ensure_lookup_table()
        for a, b in creases:
            e = bm.edges.get((bm.verts[a], bm.verts[b]))
            if e:
                e[layer] = 1.0
    bm.to_mesh(me)
    bm.free()
    o = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(o)
    if mirror:
        m = o.modifiers.new('mirror', 'MIRROR')
        m.use_axis = (False, True, False)
        m.use_clip = True
        m.merge_threshold = 0.001
    if subdiv:
        m = o.modifiers.new('subdiv', 'SUBSURF')
        m.levels = m.render_levels = subdiv
    if solidify:
        m = o.modifiers.new('solidify', 'SOLIDIFY')
        m.thickness = solidify
        m.offset = -1
    if bevel:
        m = o.modifiers.new('bevel', 'BEVEL')
        m.width = bevel
        m.segments = 3
        m.limit_method = 'ANGLE'
        m.angle_limit = math.radians(35)
        m.harden_normals = False
    if smooth and not subdiv:
        me.set_sharp_from_angle(angle=math.radians(50 if bevel else 40))
    put(o, group)
    return o


def grid(name, rows, mat='Paint', mats=None, crease_rows=(), crease_cols=(), **kw):
    """Quad surface through rows of points. mats(i, j) gives the slot of the face at row i, column j."""
    nr, nc = len(rows), len(rows[0])
    verts = [p for r in rows for p in r]
    faces, fm = [], []
    for i in range(nr - 1):
        for j in range(nc - 1):
            a = i * nc + j
            faces.append((a, a + 1, a + nc + 1, a + nc))
            fm.append(mats(i, j) if mats else mat)
    cr = [(i * nc + j, i * nc + j + 1) for i in crease_rows for j in range(nc - 1)]
    cr += [(i * nc + j, (i + 1) * nc + j) for j in crease_cols for i in range(nr - 1)]
    return obj(name, verts, faces, mat, face_mats=fm, creases=cr, **kw)


def prism(name, outline, y0, y1, mat='Frame', bevel=0.012, **kw):
    """A side view outline [(x, z), ...] extruded from y0 to y1."""
    n = len(outline)
    verts = [(x, y0, z) for x, z in outline] + [(x, y1, z) for x, z in outline]
    faces = [tuple(range(n)), tuple(range(2 * n - 1, n - 1, -1))]
    faces += [(i, i + n, (i + 1) % n + n, (i + 1) % n) for i in range(n)]
    return obj(name, verts, faces, mat, bevel=bevel, **kw)


def box(name, x0, x1, y0, y1, z0, z1, mat='Frame', bevel=0.012, **kw):
    return prism(name, [(x0, z0), (x1, z0), (x1, z1), (x0, z1)], y0, y1, mat, bevel, **kw)


def lathe(name, profile, centre, axis=(0, 1, 0), mat='Frame', steps=48, mats=None, **kw):
    """profile: [(offset along the axis, radius), ...] revolved around the axis.

    An end at radius 0 becomes one point; a profile that ends where it starts becomes a closed ring.
    A cap or bowl (one end open) faces along the axis when its point comes last, against it otherwise."""
    ax = Vector(axis).normalized()
    u = ax.orthogonal().normalized()
    v = ax.cross(u)
    c = Vector(centre)
    n = len(profile)
    poles = [abs(profile[k][1]) < 1e-9 for k in range(n)]
    wrap = tuple(profile[0]) == tuple(profile[-1]) and not poles[0]
    ring = {}                                   # profile index -> index of its first vertex
    verts, faces, fm = [], [], []
    for k, (h, r) in enumerate(profile):
        if wrap and k == n - 1:
            ring[k] = ring[0]
            continue
        ring[k] = len(verts)
        for s in range(1 if poles[k] else steps):
            a = 2 * math.pi * s / steps
            verts.append(c + ax * h + (u * math.cos(a) + v * math.sin(a)) * r)
    for s in range(steps):
        t = (s + 1) % steps
        for k in range(n - 1):
            quad = [ring[k] + (0 if poles[k] else s), ring[k] + (0 if poles[k] else t),
                    ring[k + 1] + (0 if poles[k + 1] else t), ring[k + 1] + (0 if poles[k + 1] else s)]
            face = tuple(dict.fromkeys(quad))
            if len(face) > 2:
                faces.append(face)
                fm.append(mats(k) if mats else mat)
    if poles[0] != poles[-1]:
        kw.setdefault('facing', ax if poles[-1] else -ax)
    return obj(name, verts, faces, mat, face_mats=fm, **kw)


def cyl(name, p0, p1, r, mat='Frame', steps=24, bevel=0.006, **kw):
    p0, p1 = Vector(p0), Vector(p1)
    ax = p1 - p0
    u = ax.orthogonal().normalized()
    v = ax.normalized().cross(u)
    verts = []
    for p in (p0, p1):
        verts += [p + (u * math.cos(2 * math.pi * i / steps) + v * math.sin(2 * math.pi * i / steps)) * r
                  for i in range(steps)]
    faces = [(i, (i + 1) % steps, (i + 1) % steps + steps, i + steps) for i in range(steps)]
    faces += [tuple(range(steps - 1, -1, -1)), tuple(range(steps, 2 * steps))]
    return obj(name, verts, faces, mat, bevel=bevel, **kw)


def sweep(name, path, section, mat='Paint', side=(0, 1, 0), scale=None, **kw):
    """Closed section [(u, v), ...] carried along the path; u is along 'side', v across it."""
    pts = [Vector(p) for p in path]
    s = Vector(side).normalized()
    m = len(section)
    verts = []
    for i, p in enumerate(pts):
        t = (pts[min(i + 1, len(pts) - 1)] - pts[max(i - 1, 0)]).normalized()
        u = (s - t * s.dot(t)).normalized()
        v = t.cross(u)
        k = scale[i] if scale else 1.0
        verts += [p + u * a * k + v * b * k for a, b in section]
    faces = []
    for i in range(len(pts) - 1):
        for k in range(m):
            a, b = i * m + k, i * m + (k + 1) % m
            faces.append((a, b, b + m, a + m))
    faces += [tuple(range(m - 1, -1, -1)), tuple(range((len(pts) - 1) * m, len(pts) * m))]
    return obj(name, verts, faces, mat, **kw)


def rounded(w, h, r, n=3):
    """Rounded rectangle section of size w x h."""
    out = []
    for cx, cy, a0 in ((1, 1, 0), (-1, 1, 90), (-1, -1, 180), (1, -1, 270)):
        for k in range(n + 1):
            a = math.radians(a0 + 90 * k / n)
            out.append((cx * (w / 2 - r) + r * math.cos(a), cy * (h / 2 - r) + r * math.sin(a)))
    return out


def join(group, name, origin=(0, 0, 0)):
    """Apply all modifiers of a group and join it into one object with the given pivot."""
    objs = PARTS.pop(group)
    dg = bpy.context.evaluated_depsgraph_get()
    for o in objs:
        me = bpy.data.meshes.new_from_object(o.evaluated_get(dg), preserve_all_data_layers=True, depsgraph=dg)
        o.modifiers.clear()
        o.data = me
    bpy.ops.object.select_all(action='DESELECT')
    for o in objs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    if len(objs) > 1:
        bpy.ops.object.join()
    o = objs[0]
    o.name = o.data.name = name
    o.data.transform(Matrix.Translation(-Vector(origin)))
    o.location = origin
    return o


def loft(name, outlines, mat='Frame', cap=True, mats=None, **kw):
    """Closed outlines of equal length joined in order, with end caps."""
    n = len(outlines[0])
    verts = [p for o in outlines for p in o]
    faces, fm = [], []
    for i in range(len(outlines) - 1):
        for k in range(n):
            a, b = i * n + k, i * n + (k + 1) % n
            faces.append((a, b, b + n, a + n))
            fm.append(mats(i, k) if mats else mat)
    if cap:
        faces += [tuple(range(n - 1, -1, -1)), tuple(range((len(outlines) - 1) * n, len(outlines) * n))]
        fm += [mat, mat]
    return obj(name, verts, faces, mat, face_mats=fm, **kw)


def tube(name, points, r, mat='Plastic', n=None, steps=12, radii=None, **kw):
    """Round hose or bar along a smooth curve; radii(i, n) changes the radius along the way."""
    if n is None:
        length = sum((Vector(b) - Vector(a)).length for a, b in zip(points, points[1:]))
        n = max(2, min(40, int(length / 0.018))) if len(points) > 2 else 2
    path = spline(points, n)
    u = None
    outlines = []
    for i, p in enumerate(path):
        t = (path[min(i + 1, n - 1)] - path[max(i - 1, 0)]).normalized()
        u = t.orthogonal().normalized() if u is None else (u - t * u.dot(t)).normalized()
        v = t.cross(u)
        k = radii(i, n) if radii else r
        outlines.append([p + (u * math.cos(2 * math.pi * j / steps) + v * math.sin(2 * math.pi * j / steps)) * k
                         for j in range(steps)])
    return loft(name, outlines, mat, **kw)


def plate(name, corners, thick, mat='Frame', bevel=0.004, **kw):
    """Flat piece through corner points in space, thickened along its normal."""
    p = [Vector(c) for c in corners]
    nrm = (p[1] - p[0]).cross(p[2] - p[0]).normalized() * thick / 2
    return loft(name, [[q - nrm for q in p], [q + nrm for q in p]], mat, bevel=bevel, **kw)
