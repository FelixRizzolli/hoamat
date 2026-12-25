"""Build the Piaggio Ape 50 E4 (2018, long open bed with alloy drop sides): ape.blend and ape.glb.

    blender --background --factory-startup --python pipeline/vehicles/ape/build.py
"""
import importlib
import os
import sys
import time

import bpy
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True

import kit
import materials

OUT = os.path.join(HERE, '..', '..', '..', 'assets', 'vehicles', 'ape')
RAKE, DROP = .0106, 18.8        # the body leans forward a little and sits at the official height of 1550 mm


def world(p, frame='body'):
    """Body or road millimetres to metres."""
    q = np.array(p, float)
    if frame == 'body':
        q[:, 2] -= RAKE * q[:, 0] + DROP
    return q / 1000


def build(parts):
    t = time.time()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0
    out = kit.Out()
    for name in parts:
        out.frame = 'body'
        importlib.import_module(name).build(out)
        print(name, round(time.time() - t, 1), 'triangles', sum(len(i[1]) * (2 if i[5] else 1) for i in out.items))
    print('BIG', sorted(((v, k) for k, v in out.count.items()), reverse=True)[:24])
    pivots = {k: world([v])[0] * 1000 for k, v in out.pivots.items()}
    pivots.update(getattr(out, 'wheels', {}))
    for k in list(pivots):
        pivots[k + 'Glass'] = pivots[k + 'Badges'] = pivots[k]
    made = kit.assemble(out, bpy, world, materials.make(), 'SM_Ape')
    for name, at in pivots.items():
        if name in made:
            at = np.array(at) / 1000
            me = made[name].data
            c = np.empty(len(me.vertices) * 3)
            me.vertices.foreach_get('co', c)
            c = (c.reshape(-1, 3) - at).ravel()
            me.vertices.foreach_set('co', c)
            made[name].location = at
            me.update()
    finish(made)
    print('done', round(time.time() - t, 1))


def finish(made):
    os.makedirs(OUT, exist_ok=True)
    lo, hi, tris = np.full(3, 9.0), np.full(3, -9.0), {}
    for k, o in made.items():
        c = np.empty(len(o.data.vertices) * 3)
        o.data.vertices.foreach_get('co', c)
        c = c.reshape(-1, 3) + np.array(o.location)
        if k not in ('Body', 'Glass', 'Interior', 'Badges'):
            print(k, 'origin', np.array(o.location).round(4), 'bounds', c.min(0).round(4), c.max(0).round(4))
        lo, hi = np.minimum(lo, c.min(0)), np.maximum(hi, c.max(0))
        o.data.calc_loop_triangles()
        tris[o.name] = len(o.data.loop_triangles)
    print('TRIANGLES', tris, sum(tris.values()))
    print('BOUNDS', lo.round(3), hi.round(3), 'SIZE', (hi - lo).round(3))
    if PREVIEW:
        bpy.ops.wm.save_as_mainfile(filepath=os.path.join(HERE, '..', '..', '..', '..', 'review', 'ape', 'preview.blend'), compress=True)
        return
    bpy.ops.object.select_all(action='SELECT')
    bpy.ops.export_scene.gltf(filepath=os.path.join(OUT, 'ape.glb'), use_selection=True, export_format='GLB', export_yup=True)
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, 'ape.blend'), compress=True)


ALL = ['cab', 'bed', 'chassis', 'interior', 'wheels']
PREVIEW = '--preview' in sys.argv        # only review/ape/preview.blend, the vehicle file stays as it is
args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
build([a for a in args if a in ALL] or ALL)
