"""Builds assets/vehicles/golf/golf.blend: blender --background --factory-startup --python build.py"""
import sys
from pathlib import Path

import bmesh
import bpy
from mathutils import Vector

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.dont_write_bytecode = True

import body
import cabin
import doors
import grain
import lamps
import materials
import panels
import parts
import wheels
from util import Surface

ROOT = HERE.parents[2]
BLEND = ROOT / 'assets' / 'vehicles' / 'golf' / 'golf.blend'
GLB = BLEND.with_suffix('.glb')
AERIAL_TIP = (0.64, 0.70, 1.80)


def join(objects, name):
    """Join objects into one; their transforms are applied."""
    bpy.context.view_layer.update()
    for obj in objects:
        matrix = obj.matrix_world.copy()
        obj.data.transform(matrix)
        obj.matrix_world.identity()
    with bpy.context.temp_override(active_object=objects[0], selected_editable_objects=objects,
                                   selected_objects=objects):
        bpy.ops.object.join()
    objects[0].name = objects[0].data.name = name
    return objects[0]


def tidy(obj, smallest=1e-9):
    """Triangulate and remove slivers; the normals stay as they are."""
    mesh = obj.data
    normals = [Vector(c.vector) for c in mesh.corner_normals]
    bm = bmesh.new()
    bm.from_mesh(mesh)
    layer = bm.loops.layers.float_vector.new('keep')
    i = 0
    for face in bm.faces:
        for loop in face.loops:
            loop[layer] = normals[i]
            i += 1
    bmesh.ops.triangulate(bm, faces=bm.faces)
    for _ in range(4):
        thin = [f for f in bm.faces if f.calc_area() < smallest]
        weld = {}
        for f in thin:
            e = min(f.edges, key=lambda e: e.calc_length())
            a, b = e.verts
            if e.calc_length() < 4e-5 and not {a, b} & (set(weld) | set(weld.values())):
                weld[a] = b
        bmesh.ops.weld_verts(bm, targetmap=weld)
        for f in [f for f in bm.faces if f.calc_area() < smallest]:
            if f.is_valid:
                e = max(f.edges, key=lambda e: e.calc_length())
                if len(e.link_faces) == 2 and len({g.material_index for g in e.link_faces}) == 1:
                    bmesh.utils.edge_rotate(e, True)
    left = [f for f in bm.faces if f.calc_area() < smallest]
    bmesh.ops.delete(bm, geom=left, context='FACES')
    bm.to_mesh(mesh)
    bm.free()
    kept = [Vector(d.vector) for d in mesh.attributes['keep'].data]
    mesh.attributes.remove(mesh.attributes['keep'])
    mesh.normals_split_custom_set([(n.normalized() if n.length > 1e-6 else n)[:] for n in kept])
    print('INFO tidy', obj.name, 'slivers dropped', len(left))


def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    mats = materials.create()
    grain.apply(bpy, mats, str(BLEND.parent))
    shell, liner = body.build(mats)
    surface = Surface(shell)    # the smooth skin before anything is cut
    panes, loops = panels.build(shell, liner, mats)
    glazing = Surface(panes[0]), Surface(panes[-1])

    lamp_solid, lamp_glass = lamps.build(mats, surface, parts.front_bumper_x)
    solid = (parts.bumpers(mats) + parts.arch_flares(mats, surface) + parts.side_trim(mats, surface)
             + parts.seals(mats, loops) + parts.grille(mats, surface)
             + parts.details(mats, surface, glazing, AERIAL_TIP) + parts.underside(mats) + lamp_solid)
    groups = doors.split(shell, liner, panes, solid, lamp_glass, parts.badges(mats, surface), cabin.build(mats, surface), surface, tidy)
    for name, objects in doors.build(mats, surface).items():
        groups[name] += objects
    made = {name: join(objects, name) for name, objects in groups.items() if objects}
    doors.hang(made)
    doors.note(HERE / 'parts.json', made, 'Volkswagen Golf GTI (1976)', 'SM_Golf')
    wheels.build(mats, join)

    BLEND.parent.mkdir(parents=True, exist_ok=True)
    bpy.context.preferences.filepaths.save_version = 0
    for obj in bpy.data.objects:
        if obj.type == 'MESH':
            grain.unwrap(obj)
    bpy.ops.wm.save_as_mainfile(filepath=str(BLEND), compress=True)
    for obj in list(bpy.data.objects):      # a mesh must not share its name with a material
        if obj.type == 'MESH' and not obj.hide_render:
            obj.name = obj.data.name = 'SM_Golf' + obj.name
            tidy(obj)
    bpy.ops.export_scene.gltf(filepath=str(GLB), export_format='GLB', export_yup=True, use_renderable=True)
    total = 0
    for obj in bpy.data.objects:
        if obj.type == 'MESH' and not obj.hide_render:
            obj.data.calc_loop_triangles()
            total += len(obj.data.loop_triangles)
            print('TRIS', obj.name, len(obj.data.loop_triangles))
    print('TRIS total', total)
    measure()


def measure():
    """Overall sizes without mirrors and aerial."""
    points = []
    for obj in bpy.data.objects:
        if obj.type == 'MESH' and not obj.hide_render:
            co = [obj.matrix_world @ v.co for v in obj.data.vertices]
            low, high = [min(p[k] for p in co) for k in range(3)], [max(p[k] for p in co) for k in range(3)]
            if 'Wheel' in obj.name:
                print('INFO', obj.name, 'pivot', [round(v, 4) for v in obj.location], 'centre',
                      [round((a + b) / 2, 4) for a, b in zip(low, high)], 'size',
                      [round(b - a, 4) for a, b in zip(low, high)])
            points += co
    no_mirror = [p for p in points if not (0.2 < p.x < 0.5 and 0.90 < p.z < 1.08)]
    print('INFO length %.4f from %.4f to %.4f' % (max(p.x for p in points) - min(p.x for p in points),
                                                min(p.x for p in points), max(p.x for p in points)))
    print('INFO width %.4f' % (2 * max(abs(p.y) for p in no_mirror)))
    wide = max(no_mirror, key=lambda p: abs(p.y))
    print('INFO widest at', [round(c, 3) for c in wide])
    print('INFO height %.4f' % max(p.z for p in points if p.x < 0.3))
    print('INFO lowest %.4f' % min(p.z for p in points))


main()
