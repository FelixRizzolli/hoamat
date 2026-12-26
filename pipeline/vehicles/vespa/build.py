"""Build the Vespa PX 125 E (1983): vespa.blend and vespa.glb.

    blender --background --factory-startup --python pipeline/vehicles/vespa/build.py
"""
import os
import sys
import time

import bpy
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True

import body
import engine
import front
import materials
import shell
import trim
import wheels
from measure import AXIS_X, AXIS_Z, AXLE_Z, LIFT, MID, RAKE, WHEELBASE

OUT = os.path.join(HERE, '..', '..', '..', 'assets', 'vehicles', 'vespa')

# origin of every mesh that moves or comes off, in working millimetres
PIVOTS = dict(Steer=(AXIS_X, 0, AXIS_Z), WheelF=(0, 0, AXLE_Z), WheelR=(-WHEELBASE, 0, AXLE_Z), Stand=tuple(engine.STAND), Seat=(-640, 0, 676),
              SidePanelL=(-1140, 150, 460), SidePanelR=(-1140, -150, 460), MirrorL=tuple(front.MIRROR), MirrorR=tuple(front.MIRROR * [1, -1, 1]))


for _k in ('SidePanelL', 'SidePanelR'):
    PIVOTS[_k + 'Glass'] = PIVOTS[_k + 'Badges'] = PIVOTS[_k]


def world(p):
    return (np.asarray(p, float) + [-MID, 0, LIFT]) / 1000


def centre_wheel(o):
    """The game turns a wheel around the middle of its bounds: move the origin there."""
    c = np.empty(len(o.data.vertices) * 3)
    o.data.vertices.foreach_get('co', c)
    c = c.reshape(-1, 3)
    m = (c.min(0) + c.max(0)) / 2
    o.data.vertices.foreach_set('co', (c - m).ravel())
    o.location = [a + b for a, b in zip(o.location, m)]
    o.data.update()
    print('WHEEL', o.name, 'centre', np.round(np.array(o.location), 4), 'moved', m.round(4))


def build():
    t = time.time()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0
    mats = materials.make()
    out = shell.Out()
    for part in (body, front, wheels, engine, trim):
        part.build(out)
        print(part.__name__, round(time.time() - t, 1))
    made = shell.assemble(out, bpy, world, mats, PIVOTS)
    for name in ('WheelF', 'WheelR'):
        centre_wheel(made[name])
    finish(made)
    print('done', round(time.time() - t, 1))


def finish(made):
    os.makedirs(OUT, exist_ok=True)
    lo, hi, tris = np.full(3, 9.0), np.full(3, -9.0), {}
    for name, o in made.items():
        c = np.empty(len(o.data.vertices) * 3)
        o.data.vertices.foreach_get('co', c)
        c = c.reshape(-1, 3) + np.array(o.location)
        if not name.startswith('Mirror'):
            lo, hi = np.minimum(lo, c.min(0)), np.maximum(hi, c.max(0))
        tris[o.name] = len(o.data.polygons)
        m = np.empty(len(o.data.polygons), np.int32)
        o.data.polygons.foreach_get('material_index', m)
        print('MATERIALS', o.name, {o.data.materials[i].name: int((m == i).sum()) for i in np.unique(m)})
    print('TRIANGLES', tris, sum(tris.values()))
    print('BOUNDS without mirrors', lo.round(3), hi.round(3), 'SIZE', (hi - lo).round(3))
    p = world(np.array([[AXIS_X, 0, AXIS_Z]]))[0]
    print('STEER pivot', p.round(4), 'rake', RAKE)
    bpy.ops.object.select_all(action='SELECT')
    bpy.ops.export_scene.gltf(filepath=os.path.join(OUT, 'vespa.glb'), use_selection=True, export_format='GLB', export_yup=True)
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, 'vespa.blend'), compress=True)


build()
