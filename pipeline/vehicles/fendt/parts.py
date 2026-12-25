"""Parts that open or come off: hinge point, axis, angle. build.py writes them to parts.json."""
import json
import math
from mathutils import Vector
import cab
from measures import AXLE_F_X, AXLE_F_Z, C_PILLAR


def door_hinge(s, z):
    """Pin of a door hinge; both pins lie on one line that leans with the rear pillar."""
    x = cab.xz_at(C_PILLAR, z)
    return Vector((x - 0.004, s * (cab.side_y(x, z) + 0.030), z))


def table():
    """name: (origin, axis, angle in degrees about it (Blender, right hand), mass in kg, note)"""
    out = {}
    for s, side in ((1, 'L'), (-1, 'R')):
        low, high = door_hinge(s, 1.50), door_hinge(s, 2.12)
        out['DoorF' + side] = ((low + high) / 2, (high - low).normalized(), s * DOOR_OPEN, 30,
                               'glass door, hinged at the rear pillar, front edge swings out')
    out['Boot'] = (Vector((-1.368, 0, 2.172)), Vector((0, 1, 0)), BOOT_OPEN, 14, 'rear window, hinged at the top, lower edge swings out')
    out['Bonnet'] = (Vector((0.050, 0, 1.565)), Vector((0, 1, 0)), -BONNET_OPEN, 38, 'one piece with mask and headlamps, hinged at the cab, nose goes up')
    out['BumperF'] = (Vector((1.700, 0, 0.650)), Vector((1, 0, 0)), 8, 190, 'front linkage with lift cylinders and top link; comes off in one piece, origin in its middle')
    for s, side in ((1, 'L'), (-1, 'R')):
        out['FenderF' + side] = (Vector((AXLE_F_X, s * 0.335, AXLE_F_Z)), Vector((0, 0, 1)), 0, 6,
                                 'front mudguard, only comes off; origin on the steering axis of the wheel')
        out['Mirror' + side] = (Vector((-0.055, s * 0.500, 2.030)), Vector((0, 0, 1)), s * 70, 3, 'mirror with its arm, folds back')
    return out


DOOR_OPEN, BOOT_OPEN, BONNET_OPEN = 75, 45, 50


def write(path, names):
    data = {'model': 'Fendt 211 F Vario',
            'units': 'origin in metres, Blender axes (X forward, Y left, Z up); axis + open are for vehicles.json "parts" '
                     '(X forward, Y right, Z up, signs as in import_vehicles.py); blenderAxis + blenderOpen: right-hand rotation in Blender',
            'parts': {}}
    for name, (origin, axis, angle, mass, note) in table().items():
        way = 1 if angle >= 0 else -1
        # a mirrored Y axis turns the sense of rotations about X and Z, not about Y
        game = [round(way * a, 4) + 0.0 for a in (-axis.x, axis.y, -axis.z)]
        data['parts'][name] = dict(origin=[round(a, 4) for a in origin], axis=game, open=abs(angle), mass=mass,
                                   blenderAxis=[round(a, 4) + 0.0 for a in axis], blenderOpen=angle,
                                   meshes=['SM_Fendt' + n for n in names if n in (name, name + 'Glass', name + 'Badges')], note=note)
    with open(path, 'w', newline='\n') as f:
        json.dump(data, f, indent=1)
        f.write('\n')
