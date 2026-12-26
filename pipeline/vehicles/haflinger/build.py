"""Build the Steyr-Puch Haflinger 700 AP: haflinger.blend and haflinger.glb.

    blender --background --factory-startup --python pipeline/vehicles/haflinger/build.py
"""
import os
import sys
import time

import bpy
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True

import materials
import meshes

OUT = os.path.join(HERE, '..', '..', '..', 'assets', 'vehicles', 'haflinger')


def build():
    t = time.time()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0
    mats, made = materials.make(), meshes.collect()
    print('solids', round(time.time() - t, 1))
    for name, m in made.items():
        me = bpy.data.meshes.new(meshes.PREFIX + name)
        me.from_pydata(m['points'].tolist(), [], m['triangles'].tolist())
        for k in m['materials']:
            me.materials.append(mats[k])
        me.polygons.foreach_set('material_index', m['material'].astype(np.int32))
        me.shade_smooth()
        me.normals_split_custom_set_from_vertices(m['normals'].tolist())
        me.update()
        if me.validate(verbose=True):
            print('REPAIRED', name)
        o = bpy.data.objects.new(meshes.PREFIX + name, me)
        o.location = m['origin']
        bpy.context.collection.objects.link(o)
    meshes.report(made)
    os.makedirs(OUT, exist_ok=True)
    bpy.ops.object.select_all(action='SELECT')
    bpy.ops.export_scene.gltf(filepath=os.path.join(OUT, 'haflinger.glb'), use_selection=True, export_format='GLB', export_yup=True)
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, 'haflinger.blend'), compress=True)
    print('done', round(time.time() - t, 1))


build()
