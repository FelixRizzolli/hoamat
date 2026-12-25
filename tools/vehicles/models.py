"""Write the vehicle meshes as .glb files.

    python tools/vehicles/models.py [output folder, default build/vehicles] [Golf,Ape]

Needs numpy and scipy. game/Content/Python/import_vehicles.py imports the files into Unreal.
"""
import json
import os
import sys

import car
import light
import tractor
import wheel

ROOT = os.path.dirname(os.path.abspath(__file__)) + '/../..'
CONFIG = ROOT + '/game/Content/Python/vehicles.json'


def four_wheels(v):
    body, interior = (tractor if v['kind'] == 'tractor' else car).build(v['body'])
    parts = dict(Body=body, Glass=body.take('Glass', 'Lens'), Interior=interior)
    for end, short in (('front', 'F'), ('rear', 'R')):
        w, look = v['wheels'][end], v['wheels'][end]['look']
        make = wheel.tractor if v['kind'] == 'tractor' else wheel.car
        right = make(w['radius'], w['width'], look['rim'], look['spokes'])
        parts[f'Wheel{short}L'], parts[f'Wheel{short}R'] = right.flipped(), right
    return parts


def build(out, only=()):
    os.makedirs(out, exist_ok=True)
    for name, v in json.load(open(CONFIG, encoding='utf-8')).items():
        if v.get('model') or (only and name not in only):
            continue        # an external file is used instead
        if v['kind'] in ('threewheeler', 'scooter'):
            parts = (light.ape if v['kind'] == 'threewheeler' else light.scooter)(v)
        else:
            parts = four_wheels(v)
        for part, mesh in parts.items():
            mesh, origin = mesh if isinstance(mesh, tuple) else (mesh, (0, 0, 0))
            print(name, part, mesh.save(f'{out}/SM_{name}{part}.glb', origin=origin), 'triangles')


if __name__ == '__main__':
    build(sys.argv[1] if len(sys.argv) > 1 else ROOT + '/build/vehicles', sys.argv[2].split(',') if len(sys.argv) > 2 and sys.argv[2] else ())
