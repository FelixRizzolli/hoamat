"""Fendt 211 F Vario. Rebuild the .blend and the .glb with one command:

    blender --background --factory-startup --python pipeline/vehicles/fendt/build.py
"""
import json, math, os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
import bpy
from mathutils import Vector
import geo, parts, bay, hood, cab, fenders, chassis, details, interior, wheels, badges
from measures import FRONT_TYRE, REAR_TYRE, WHEELBASE

ASSETS = os.path.normpath(HERE + '/../../../assets/vehicles/fendt')


def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    hood.build()
    cab.build()
    fenders.build()
    chassis.build()
    details.build()
    interior.build()
    bay.build()
    centres = wheels.build()
    badges.build()

    objs = [geo.join(g, g) for g in ('Body', 'Glass', 'Interior', 'Badges')]
    objs += [geo.join(n, n, c) for n, c in centres.items()]
    for name, row in parts.table().items():         # origin on the hinge, also for the panes and badges
        objs += [geo.join(n, n, row[0]) for n in (name, name + 'Glass', name + 'Badges') if n in geo.PARTS]
    if geo.PARTS:
        raise RuntimeError(f'not exported: {list(geo.PARTS)}')
    preview = sys.argv[sys.argv.index('--') + 1] if '--' in sys.argv else None     # only a .blend at this path
    if preview:
        bpy.ops.wm.save_as_mainfile(filepath=preview, compress=True)
        return
    parts.write(HERE + '/parts.json', [o.name for o in objs])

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
        wheels={n: dict(centre=[round(a, 4) for a in c],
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
    for n, c in centres.items():       # pivot, outer radius and width as exported
        co = [v.co for v in bpy.data.objects['SM_Fendt' + n].data.vertices]
        print('WHEEL', n, [round(a, 4) for a in c], 'radius', round(max(math.hypot(p.x, p.z) for p in co), 4),
              'box', [(round(min(p[i] for p in co), 4), round(max(p[i] for p in co), 4)) for i in range(3)])
    print('parts', [o.name for o in objs][8:])
    print('bounds', [round(a, 3) for a in lo], [round(a, 3) for a in hi])


main()
