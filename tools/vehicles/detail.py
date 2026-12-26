"""Nanite rounds every corner to a grid. Fails if a slot of a vehicle loses more than 5 % of its triangles or its area on it:
that is what happened to the figures of dials. tools/import-vehicles.ps1 calls it, because the Python of the editor has no numpy."""
import json
import os
import struct
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, f'{ROOT}/game/Content/Python')
from vehicle_spec import NANITE_PRECISION

KIND = {5121: np.uint8, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
LOSS = 5        # percent
SLIVER = 1e-3   # of the average triangle of the slot, smaller ones were nothing to see before


def slots(path):
    """(mesh, slot, corners of the triangles in cm)"""
    blob = open(path, 'rb').read()
    size = struct.unpack('<I', blob[12:16])[0]
    j, data = json.loads(blob[20:20 + size]), blob[28 + size:]

    def rows(i, width):
        a = j['accessors'][i]
        v, t = j['bufferViews'][a['bufferView']], np.dtype(KIND[a['componentType']])
        return np.ndarray((a['count'], width), t, data, v.get('byteOffset', 0) + a.get('byteOffset', 0), (v.get('byteStride') or t.itemsize * width, t.itemsize))

    for mesh in j['meshes']:
        for p in mesh['primitives']:
            faces = rows(p['indices'], 1).reshape(-1, 3).astype(int)
            yield mesh['name'], j['materials'][p['material']]['name'], rows(p['attributes']['POSITION'], 3).astype(float)[faces] * 100


def area(corners):
    return np.linalg.norm(np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0]), axis=1) / 2


def lost(corners, precision):
    """Percent of the triangles that become nothing, percent of the area that comes or goes"""
    before, after = area(corners), area(np.round(corners * 2 ** precision) / 2 ** precision)
    real = before > SLIVER * before.mean()
    return 100 * (after[real] < 1e-9).mean(), 100 * abs(after.sum() / before.sum() - 1)


if __name__ == '__main__':
    only = [k for k in ''.join(sys.argv[1:2]).split(',') if k]
    bad = 0
    for key, v in json.load(open(f'{ROOT}/game/Content/Python/vehicles.json', encoding='utf-8')).items():
        if not v.get('model') or not v.get('nanite') or (only and key not in only):
            continue
        worst = (0, '')
        for mesh, slot, corners in slots(f'{ROOT}/{v["model"]}'):
            triangles, share = lost(corners, NANITE_PRECISION)
            worst = max(worst, (max(triangles, share), f'{mesh}.{slot}'))
            if max(triangles, share) > LOSS:
                bad += 1
                print(f'ERROR {key} {mesh}.{slot}: {triangles:.0f} % of {len(corners)} triangles and {share:.0f} % of the area are lost')
        print(f'{key}: grid {10 / 2 ** NANITE_PRECISION:.3f} mm, the worst slot {worst[1]} loses {worst[0]:.1f} %')
    sys.exit(1 if bad else 0)
