"""Build the Suzuki Samurai 1.3 JX hardtop (1987): suzuki.blend and suzuki.glb.

    blender --background --factory-startup --python pipeline/vehicles/suzuki/build.py
"""
import os
import sys
import time

import bpy
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True

import cabin
import materials
import parts
import shell
import under
import wheels
from measure import MID, TYRE_RADIUS

OUT = os.path.join(HERE, '..', '..', '..', 'assets', 'vehicles', 'suzuki')


def world(p):
    """Design frame (mm, xa to the back) to the game frame (metres, x to the front, middle of the car)."""
    return np.stack([(MID - p[:, 0]) / 1000, p[:, 1] / 1000, p[:, 2] / 1000], 1)


def build():
    t = time.time()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0
    mats = materials.make()
    out = shell.Out()
    shell.cut(out)
    print('cut', round(time.time() - t, 1), flush=True)
    parts.steps(out)
    wheels.brakes(out)
    under.steps(out)
    cabin.steps(out)
    made = shell.assemble(out, bpy, world, mats)
    own = lambda p: np.stack([-p[:, 0], p[:, 1], p[:, 2]], 1) / 1000
    for name, xa, y in wheels.places():
        o = shell.Out()
        for p, tt, n, m in wheels.wheel(name, y):
            o.add(p, tt, n, m, name, False)
        w = shell.assemble(o, bpy, own, mats)[name]
        w.location = ((MID - xa) / 1000, y / 1000, TYRE_RADIUS / 1000)
        made[name] = w
    bpy.context.view_layer.update()
    finish(made)
    print('done', round(time.time() - t, 1))


def finish(made):
    os.makedirs(OUT, exist_ok=True)
    lo, hi, tris = np.full(3, 9.0), np.full(3, -9.0), {}
    for o in made.values():
        c = np.empty(len(o.data.vertices) * 3)
        o.data.vertices.foreach_get('co', c)
        c = c.reshape(-1, 3) + np.array(o.location)
        lo, hi = np.minimum(lo, c.min(0)), np.maximum(hi, c.max(0))
        o.data.calc_loop_triangles()
        tris[o.name] = len(o.data.loop_triangles)
    for o in made.values():
        m = np.empty(len(o.data.polygons), np.int32)
        o.data.polygons.foreach_get('material_index', m)
        print('MATERIALS', o.name, tuple(round(v, 4) for v in o.location), {o.data.materials[i].name: int((m == i).sum()) for i in np.unique(m)})
    print('TRIANGLES', tris, sum(tris.values()))
    print('BOUNDS', lo.round(3), hi.round(3), 'SIZE', (hi - lo).round(3))
    bpy.ops.object.select_all(action='SELECT')
    bpy.ops.export_scene.gltf(filepath=os.path.join(OUT, 'suzuki.glb'), use_selection=True, export_format='GLB', export_yup=True)
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, 'suzuki.blend'), compress=True)


build()
