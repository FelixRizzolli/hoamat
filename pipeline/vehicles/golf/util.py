"""Small mesh helpers shared by the part scripts."""
import math

import bmesh
import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree


def add_object(name, verts, faces, material=None, smooth=True, sharp_angle=40):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([tuple(v) for v in verts], [], faces)
    mesh.update()
    if smooth:
        mesh.shade_smooth()
        mesh.set_sharp_from_angle(angle=math.radians(sharp_angle))
    if material:
        mesh.materials.append(material)
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    return obj


def recalc_normals(obj):
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(obj.data)
    bm.free()


def box(name, center, size, material, bevel=0.008, rotation=(0, 0, 0), segments=3):
    """Box with rounded edges."""
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1)
    bmesh.ops.scale(bm, vec=size, verts=bm.verts)
    if bevel > 0:
        bmesh.ops.bevel(bm, geom=bm.edges[:], offset=bevel, segments=segments, affect='EDGES', profile=0.5)
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    mesh.shade_smooth()
    mesh.set_sharp_from_angle(angle=math.radians(50))
    mesh.materials.append(material)
    obj = bpy.data.objects.new(name, mesh)
    obj.location = center
    obj.rotation_euler = rotation
    bpy.context.collection.objects.link(obj)
    return obj


def spline(points, steps=8):
    """Catmull-Rom curve through the points."""
    pts = [Vector(p) for p in points]
    ext = [2 * pts[0] - pts[1]] + pts + [2 * pts[-1] - pts[-2]]
    out = []
    for i in range(1, len(ext) - 2):
        p0, p1, p2, p3 = ext[i - 1:i + 3]
        for s in range(steps):
            t = s / steps
            out.append(0.5 * (2 * p1 + (p2 - p0) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t
                              + (3 * p1 - p0 - 3 * p2 + p3) * t ** 3))
    out.append(pts[-1])
    return out


def sweep(name, path, profile, material, up=(0, 0, 1), closed=False, caps=True):
    """Sweep a closed 2D profile [(side, up), ...] along a 3D path."""
    path = [Vector(p) for p in path]
    n, m = len(path), len(profile)
    up = Vector(up)
    verts = []
    for i, p in enumerate(path):
        a = path[(i - 1) % n] if (closed or i > 0) else p
        b = path[(i + 1) % n] if (closed or i < n - 1) else p
        tangent = (b - a).normalized()
        side = tangent.cross(up).normalized()
        top = side.cross(tangent).normalized()
        verts += [p + side * u + top * v for u, v in profile]
    faces = []
    for i in range(n if closed else n - 1):
        j = (i + 1) % n
        for k in range(m):
            faces.append((i * m + k, i * m + (k + 1) % m, j * m + (k + 1) % m, j * m + k))
    if caps and not closed:
        faces.append(tuple(range(m))[::-1])
        faces.append(tuple((n - 1) * m + k for k in range(m)))
    obj = add_object(name, verts, faces, material)
    recalc_normals(obj)
    return obj


def round_profile(width, height, radius, steps=3):
    """Rounded rectangle, centred."""
    out = []
    for cx, cy, start in ((1, 1, 0), (-1, 1, 90), (-1, -1, 180), (1, -1, 270)):
        for s in range(steps + 1):
            a = math.radians(start + 90 * s / steps)
            out.append((cx * (width / 2 - radius) + radius * math.cos(a),
                        cy * (height / 2 - radius) + radius * math.sin(a)))
    return out


def revolve(name, profile, material, segments=72, center=(0, 0, 0), axis='y', sharp_angle=40):
    """Revolve [(radius, offset along axis), ...] about an axis."""
    verts = []
    m = len(profile)
    for i in range(segments):
        a = 2 * math.pi * i / segments
        c, s = math.cos(a), math.sin(a)
        for r, h in profile:
            p = (r * c, h, r * s) if axis == 'y' else (h, r * c, r * s)
            verts.append(Vector(p) + Vector(center))
    faces = []
    for i in range(segments):
        j = (i + 1) % segments
        for k in range(m - 1):
            faces.append((i * m + k, j * m + k, j * m + k + 1, i * m + k + 1))
    obj = add_object(name, verts, faces, material, sharp_angle=sharp_angle)
    recalc_normals(obj)
    return obj


class Surface:
    """Raycasts onto the finished body, to lay trim on it."""

    def __init__(self, obj):
        mesh = obj.data
        self.tree = BVHTree.FromPolygons([v.co.copy() for v in mesh.vertices], [list(p.vertices) for p in mesh.polygons])

    def side(self, x, z, sign=1, offset=0.0):
        """Outermost point of the body side at (x, z)."""
        hit, normal, _, _ = self.tree.ray_cast(Vector((x, 3 * sign, z)), Vector((0, -sign, 0)))
        if hit is None:
            return None
        return hit + Vector((0, sign * offset, 0))

    def front(self, y, z, sign=1, offset=0.0):
        hit, _, _, _ = self.tree.ray_cast(Vector((3 * sign, y, z)), Vector((-sign, 0, 0)))
        return None if hit is None else hit + Vector((sign * offset, 0, 0))

    def top(self, x, y, offset=0.0):
        hit, _, _, _ = self.tree.ray_cast(Vector((x, y, 3)), Vector((0, 0, -1)))
        return None if hit is None else hit + Vector((0, 0, offset))
