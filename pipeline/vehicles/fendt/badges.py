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
    geo.PARTS.setdefault('Badges', []).append(ob)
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


def build():
    tree = surface()
    for s in (1, -1):
        # white and red stripe along the hood
        for x0, x1, mat in ((0.09, 0.42, 'Letter'), (0.42, 0.86, 'Stripe'), (0.86, 1.00, 'Stripe')):
            rows = []
            for i in range(13):
                x = x0 + (x1 - x0) * i / 12
                z = 1.487 - 0.030 * x ** 2
                half = 0.024 if x < 0.86 else 0.024 * (1.01 - x) / 0.15
                rows.append([side_point(tree, x, z + half * f, s, 0.003) for f in (-1, -0.5, 0, 0.5, 1)])
            geo.grid('stripe', rows, mat, group='Badges')
        # text is made on a flat plane at |y| = 1 and then laid onto the surface
        for body, size, x, z, width, mat, shear in (('FENDT', 0.050, 0.625, 1.475, 0.26, 'Letter', 0.25),
                                                     ('211 F  VARIO', 0.036, 0.255, 1.485, 0.25, 'Stripe', 0.0)):
            o = text(body, size, (x, s, z), (-s, 0, s * 0.030), (0, 0, 1), mat, width=width, shear=shear)
            wrap(tree, o.data, s, 0.0065)
    # name on the grille and the triangle emblem above it
    text('FENDT', 0.056, (1.492, 0, 1.180), (0, 1, 0), (-0.14, 0, 1), 'Letter', width=0.235, shear=0.12)
    pts = [(1.508, 0.0, 1.405), (1.514, -0.048, 1.316), (1.514, 0.048, 1.316), (1.526, 0.0, 1.346)]
    geo.obj('triangle', pts, [(0, 1, 3), (1, 2, 3), (2, 0, 3), (0, 2, 1)], 'Letter', group='Badges',
            smooth=False, bevel=0.003)
