"""Lettering and the hood stripe, kept in their own object so they can be swapped."""
import math
import bpy
import bmesh
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree
import geo
import materials
from measures import HOOD_TOP_Z


def text(body, size, origin, right, up, mat='Letter', width=None, shear=0.0):
    cu = bpy.data.curves.new('text', 'FONT')
    cu.body = body
    cu.size = size
    cu.align_x = 'CENTER'
    cu.align_y = 'CENTER'
    cu.extrude = 0.002
    cu.offset = size * 0.010          # a little bolder; more makes small outlines cross
    cu.shear = shear
    o = bpy.data.objects.new('text', cu)
    bpy.context.collection.objects.link(o)
    bpy.context.view_layer.update()
    me = bpy.data.meshes.new_from_object(o.evaluated_get(bpy.context.evaluated_depsgraph_get()))
    bpy.data.objects.remove(o)
    if width:
        xs = [v.co.x for v in me.vertices]
        me.transform(Matrix.Scale(width / (max(xs) - min(xs)), 4, (1, 0, 0)))
    r, u = Vector(right).normalized(), Vector(up).normalized()
    n = r.cross(u)
    u = n.cross(r)
    m = Matrix((r, u, n)).transposed().to_4x4()
    m.translation = Vector(origin)
    me.transform(m)
    me.materials.clear()
    me.materials.append(materials.get(mat))
    ob = bpy.data.objects.new('text', me)
    bpy.context.collection.objects.link(ob)
    geo.put(ob, 'Badges')
    return ob


def surface():
    """Ray tree of the finished hood."""
    dg = bpy.context.evaluated_depsgraph_get()
    hood = bpy.data.objects['hood']
    return BVHTree.FromObject(hood, dg)


def side_point(tree, x, z, s, lift):
    hit = tree.ray_cast(Vector((x, 1.0, z)), Vector((0, -1, 0)))[0]      # the mirror copy is symmetric
    return Vector((x, s * (hit.y + lift), z))


def wrap(tree, mesh, s, lift):
    """Lay a flat lettering mesh onto the hood side."""
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.triangulate(bm, faces=bm.faces)
    for _ in range(3):         # short edges, so that no face cuts through the curved panel
        long = [e for e in bm.edges if e.calc_length() > 0.008]
        bmesh.ops.subdivide_edges(bm, edges=long, cuts=1)
        bmesh.ops.triangulate(bm, faces=bm.faces)
    bm.to_mesh(mesh)
    bm.free()
    for v in mesh.vertices:
        v.co = side_point(tree, v.co.x, v.co.z, s, lift + max(s * v.co.y - 1.0, 0.0))


def stripe_z(x):
    return 1.470 - 0.030 * x ** 2 - 0.012 * x


def drop_slivers(mesh):
    """Font outlines leave triangles without area; they show nothing and disturb the shading in the game."""
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.triangulate(bm, faces=bm.faces)
    bmesh.ops.dissolve_degenerate(bm, edges=bm.edges, dist=1e-6)
    bmesh.ops.triangulate(bm, faces=bm.faces)
    bmesh.ops.delete(bm, geom=[f for f in bm.faces if f.calc_area() < 1e-10], context='FACES')
    bm.to_mesh(mesh)
    bm.free()


def build():
    with geo.part('Bonnet'):
        on_bonnet()
    text('BZ  211 F', 0.108, (-1.5975, 0.010, 2.269), (0, -1, 0), (0, 0, 1), 'Trim', width=0.370)
    for group in ('Badges', 'BonnetBadges'):
        for o in geo.PARTS[group]:
            if o.name.startswith('text'):
                drop_slivers(o.data)


def on_bonnet():
    tree = surface()
    for s in (1, -1):
        # white and red stripe along the hood, both with slanted ends
        for x0, x1, mat in ((0.075, 0.405, 'White'), (0.415, 0.770, 'Stripe')):
            rows = []
            for i in range(17):
                row = []
                for f in (-1, -0.5, 0, 0.5, 1):
                    a0 = x0 + (0.0 if mat == 'White' else 0.022 * f)
                    a1 = x1 + (0.022 * f if mat == 'White' else 0.045 * f)
                    x = a0 + (a1 - a0) * i / 16
                    row.append(side_point(tree, x, stripe_z(x) + 0.0235 * f, s, 0.002))
                rows.append(row)
            geo.grid('stripe', rows, mat, group='Badges')
        # text is made on a flat plane at |y| = 1 and then laid onto the surface
        for body, size, x, z, width, mat, shear in (('FENDT', 0.066, 0.590, stripe_z(0.59) + 0.004, 0.245, 'White', 0.22),
                                                     ('211', 0.038, 0.165 if s < 0 else 0.325, stripe_z(0.165 if s < 0 else 0.325), 0.066, 'Trim', 0.0),
                                                     ('F  VARIO', 0.026, 0.290 if s < 0 else 0.200, stripe_z(0.29 if s < 0 else 0.20) - 0.003, 0.135, 'Trim', 0.0)):
            if s > 0 and body == 'FENDT':
                continue
            o = text(body, size, (x, s, z), (-s, 0, s * 0.030), (0, 0, 1), mat, width=width, shear=shear)
            wrap(tree, o.data, s, 0.0065)
    # name on the grille and the triangle emblem above it
    text('FENDT', 0.056, (1.507, 0, 1.196), (0, 1, 0), (0.24, 0, 1), 'Letter', width=0.215, shear=0.12)
    pts = [(1.553, 0.0, 1.388), (1.535, -0.050, 1.300), (1.535, 0.050, 1.300), (1.560, 0.0, 1.330)]
    geo.obj('triangle', pts, [(0, 1, 3), (1, 2, 3), (2, 0, 3), (0, 2, 1)], 'Letter', group='Badges',
            smooth=False, bevel=0.003)
