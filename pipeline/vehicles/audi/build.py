"""Build the Audi RS 6 Avant (C8): audi.blend and audi.glb.

    blender --background --factory-startup --python pipeline/vehicles/audi/build.py
"""
import os
import sys
import time

import bpy
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True

import details
import grain
import materials
import parts
import shell
import wheels
from measure import MID, DROP

OUT = os.path.join(HERE, '..', '..', '..', 'assets', 'vehicles', 'audi')


def world(p):
    return np.stack([(MID - p[:, 0]) / 1000, p[:, 1] / 1000, (p[:, 2] - DROP) / 1000], 1)


def build():
    t = time.time()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0
    mats = materials.make()
    grain.apply(bpy, mats, os.path.normpath(OUT))
    out = shell.Out()
    pieces, _ = shell.cut(out)
    print('cut', round(time.time() - t, 1))
    details.steps(out, pieces)
    parts.build(out)
    made = shell.assemble(out, bpy, world, mats, parts.table())
    parts.write(os.path.join(HERE, 'parts.json'), made, 'Audi RS 6 Avant', 'SM_Audi')
    wheels.add(made, mats, world)
    finish(made)
    print('done', round(time.time() - t, 1))


def finish(made):
    os.makedirs(OUT, exist_ok=True)
    lo, hi, tris = np.full(3, 9.0), np.full(3, -9.0), {}
    for o in made.values():
        grain.unwrap(o)
        c = np.empty(len(o.data.vertices) * 3)
        o.data.vertices.foreach_get('co', c)
        c = c.reshape(-1, 3) + np.array(o.location)
        lo, hi = np.minimum(lo, c.min(0)), np.maximum(hi, c.max(0))
        o.data.calc_loop_triangles()
        tris[o.name] = len(o.data.loop_triangles)
    for o in made.values():
        m = np.empty(len(o.data.polygons), np.int32)
        o.data.polygons.foreach_get('material_index', m)
        print('MATERIALS', o.name, {o.data.materials[i].name: int((m == i).sum()) for i in np.unique(m)})
    print('TRIANGLES', tris, sum(tris.values()))
    print('BOUNDS', lo.round(3), hi.round(3), 'SIZE', (hi - lo).round(3))
    bpy.ops.object.select_all(action='SELECT')
    bpy.ops.export_scene.gltf(filepath=os.path.join(OUT, 'audi.glb'), use_selection=True, export_format='GLB', export_yup=True)
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, 'audi.blend'), compress=True)


build()
