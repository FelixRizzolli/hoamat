"""Write the vehicle meshes as .glb files.

    python tools/vehicles/models.py [output folder, default build/vehicles]

Needs numpy and scipy. game/Content/Python/import_vehicles.py imports the files into Unreal.
"""
import json
import os
import sys

import car
import tractor
import wheel

ROOT = os.path.dirname(os.path.abspath(__file__)) + '/../..'
CONFIG = ROOT + '/game/Content/Python/vehicles.json'


def build(out):
    os.makedirs(out, exist_ok=True)
    for name, v in json.load(open(CONFIG, encoding='utf-8')).items():
        body = (tractor if v['kind'] == 'tractor' else car).build(v['body'])
        print(name, 'body', body.save(f'{out}/SM_{name}Body.glb'), 'triangles')
        for end in ('front', 'rear'):
            w, look = v['wheels'][end], v['wheels'][end]['look']
            make = wheel.tractor if v['kind'] == 'tractor' else wheel.car
            mesh = make(w['radius'], w['width'], look['rim'], look['spokes'])
            print(name, end, 'wheel', mesh.save(f'{out}/SM_{name}Wheel{end.capitalize()}.glb'), 'triangles')


if __name__ == '__main__':
    build(sys.argv[1] if len(sys.argv) > 1 else ROOT + '/build/vehicles')
