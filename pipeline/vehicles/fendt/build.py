"""Fendt 211 F Vario. Rebuild the .blend and the .glb with one command:

    blender --background --factory-startup --python pipeline/vehicles/fendt/build.py
"""
import json, os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
import bpy
from mathutils import Vector
import geo, hood, cab, fenders, chassis, wheels, badges
from measures import FRONT_TYRE, REAR_TYRE, WHEELBASE

ASSETS = os.path.normpath(HERE + '/../../../assets/vehicles/fendt')


def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    hood.build()
    cab.build()
    fenders.build()
    chassis.build()
    centres = wheels.build()
    badges.build()

    objs = [geo.join(g, g) for g in ('Body', 'Glass', 'Badges')]
    objs += [geo.join(n, n, c) for n, c in centres.items()]

    tris, lo, hi = {}, Vector((9, 9, 9)), Vector((-9, -9, -9))
    for o in objs:
        o.data.calc_loop_triangles()
        tris[o.name] = len(o.data.loop_triangles)
        for v in o.data.vertices:
            p = o.matrix_basis @ v.co
            lo = Vector(map(min, lo, p))
            hi = Vector(map(max, hi, p))
    info = dict(
        model='Fendt 211 F Vario',
        axes='Blender X forward, Y left, Z up; glTF +X forward, +Y up, +Z right',
        wheelbase=WHEELBASE,
        wheels={n: dict(centre=[round(a, 3) for a in c],
                        radius=(FRONT_TYRE if n[5] == 'F' else REAR_TYRE)['radius'],
                        width=(FRONT_TYRE if n[5] == 'F' else REAR_TYRE)['width']) for n, c in centres.items()},
        collision_box=dict(min=[round(a, 3) for a in lo], max=[round(a, 3) for a in hi]),
        triangles=tris)
    with open(HERE + '/vehicle.json', 'w', newline='\n') as f:
        json.dump(info, f, indent=1)
        f.write('\n')
    os.makedirs(ASSETS, exist_ok=True)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=ASSETS + '/fendt.blend', compress=True)
    for o in objs:      # a mesh must not share its name with a material
        o.name = o.data.name = 'SM_Fendt' + o.name
    bpy.ops.export_scene.gltf(filepath=ASSETS + '/fendt.glb', export_format='GLB', export_yup=True)
    print('triangles', tris, sum(tris.values()))
    print('bounds', [round(a, 3) for a in lo], [round(a, 3) for a in hi])


main()
