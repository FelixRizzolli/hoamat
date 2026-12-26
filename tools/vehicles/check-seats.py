"""Do the people sit on the seats of the vehicles? Compares rides.json with the models.

blender -b --factory-startup --python-exit-code 1 --python tools/vehicles/check-seats.py [-- rides.json]
Checks every vehicle that has both a place in rides.json and a model in assets/vehicles.
"""
import glob
import json
import math
import os
import sys

import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HEAD, SKULL = Vector((-16, 0, 64.5)), 16       # from the hip to the head bone of a person of 1.80 m, and from there to the top, cm
given = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
rides = json.load(open(given[0] if given else ROOT + '/game/Content/Hoamat/Player/rides.json', encoding='utf-8-sig'))['rides']


def cabin():
    points, faces = [], []
    graph = bpy.context.evaluated_depsgraph_get()
    for o in bpy.data.objects:
        if o.type == 'MESH' and 'Interior' in o.name:
            mesh = o.evaluated_get(graph).to_mesh()
            start = len(points)
            points += [(o.matrix_world @ v.co) * 100 for v in mesh.vertices]
            faces += [[start + i for i in f.vertices] for f in mesh.polygons]
    return BVHTree.FromPolygons(points, faces) if faces else None


wrong = checked = 0
for key, ride in rides.items():
    files = glob.glob(f'{ROOT}/assets/vehicles/{key.lower()}/*.blend')
    if not files:
        continue
    bpy.ops.wm.open_mainfile(filepath=files[0])
    tree = cabin()
    if not tree:
        continue
    checked += 1
    place = lambda p: Vector((p['x'], -p['y'], p['z']))        # the game counts y to the right, the model to the left

    def far(start, way):
        hit = tree.ray_cast(start, Vector(way))
        return hit[3] if hit[0] else math.inf

    def check(what, value, low, high):
        global wrong
        good = low <= value <= high
        wrong += not good
        print(f'SEAT {"ok   " if good else "WRONG"} {key} {what}: {value:.1f} cm, wanted {low} to {high}')

    for seat in ride['seats']:
        hip = place(seat['hip'])
        check(f'{seat["id"]} hip above the cushion', far(hip + Vector((0, 0, 25)), (0, 0, -1)) - 25, 3, 10)       # from above, so a hip inside the cushion is found
        check(f'{seat["id"]} hip in front of the backrest', far(hip + Vector((0, 0, 10)), (-1, 0, 0)), 8, 20)
        # from the chest up: a head that is through the roof would find nothing above it
        check(f'{seat["id"]} room above the head', far(hip + HEAD * .8, (0, 0, 1)) - HEAD.z * .2 - SKULL, 1, 40)
    tilt, middle = math.radians(ride['wheelTilt']), place(ride['wheel'])
    top = Vector((math.sin(tilt), 0, math.cos(tilt)))
    check('hands to the rim', max(tree.find_nearest(middle + way * ride['wheelRadius'])[3] for way in (top, -top, Vector((0, 1, 0)), Vector((0, -1, 0)))), 0, 4)
for path in glob.glob(ROOT + '/assets/vehicles/*/*Interior*.glb') + glob.glob(ROOT + '/assets/vehicles/*/*.blend'):
    if os.path.basename(os.path.dirname(path)) not in {key.lower() for key in rides}:
        print(f'SEAT MISSING {os.path.basename(os.path.dirname(path))} has a model, but no place in rides.json, so the game guesses one')
print(f'SEATS {checked} vehicles, {wrong} wrong')
sys.exit(1 if wrong or not checked else 0)
