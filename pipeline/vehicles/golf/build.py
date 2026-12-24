"""Builds assets/vehicles/golf/golf.blend: blender --background --factory-startup --python build.py"""
import sys
from pathlib import Path

import bpy

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.dont_write_bytecode = True

import body
import lamps
import materials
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


def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    mats = materials.create()
    shell, glass, liner = body.build(mats)
    surface = Surface(shell)

    lamp_solid, lamp_glass = lamps.build(mats, surface, parts.front_bumper_x)
    solid = (parts.bumpers(mats) + parts.arch_flares(mats, surface) + parts.side_trim(mats, surface)
             + parts.openings(mats, shell) + parts.grille(mats) + parts.details(mats, surface, AERIAL_TIP)
             + parts.underside(mats) + lamp_solid)
    join([shell] + solid, 'Body')
    join([glass] + lamp_glass, 'Glass')
    join(parts.cabin(mats) + [liner], 'Interior')
    join(parts.badges(mats), 'Badges')
    wheels.build(mats, join)

    BLEND.parent.mkdir(parents=True, exist_ok=True)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(BLEND), compress=True)
    for obj in list(bpy.data.objects):      # a mesh must not share its name with a material
        if obj.type == 'MESH' and not obj.hide_render:
            obj.name = obj.data.name = 'SM_Golf' + obj.name
    bpy.ops.export_scene.gltf(filepath=str(GLB), export_format='GLB', export_yup=True, use_renderable=True)
    for obj in bpy.data.objects:
        if obj.type == 'MESH' and not obj.hide_render:
            obj.data.calc_loop_triangles()
            print('TRIS', obj.name, len(obj.data.loop_triangles))


main()
