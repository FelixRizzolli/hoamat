"""Corrects the normals of a finished .glb without touching its shape: normals.py <folder for the copies> <Golf,Ape or nothing for all>

1 calm (flat = [(mesh ending, slot, [low, high] in cm)]): a corner between one large flat face and small rounded ones takes the normal of the flat face, so that a flat panel stays calm up to its ribs.
2 mirrors: turns the normals of the slot Mirror so that the driver's eye (cm, vehicle axes) sees the road behind.
Only the numbers of NORMAL change, file size, corners and triangles stay. Eye and flat places ("calm") are read from vehicles.json.
tools/import-vehicles.ps1 calls it, because the Python of the editor has no numpy."""
import json
import os
import struct
import sys

import numpy as np

KIND = {5121: 'u1', 5123: '<u2', 5125: '<u4', 5126: '<f4'}
FLAT, SHARE, LIMIT = np.cos(np.radians(1.5)), .5, np.cos(np.radians(20.))
BEHIND = 3000.                                       # cm, distance of the point the mirrors look at
unit = lambda v: v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)


def calm(at, faces, normals, box):
    """Normals of the corners inside the box (cm). Corners at one place belong together when their old normals differ by less than 20 degrees.
    Not for curved panels: there the weight of large triangles makes waves."""
    cross = np.cross(at[faces[:, 1]] - at[faces[:, 0]], at[faces[:, 2]] - at[faces[:, 0]])
    area = np.linalg.norm(cross, axis=1)
    face = unit(cross)
    if (face * normals[faces[:, 0]]).sum() < 0:                           # the swap of two axes turns the sense of rotation
        face = -face
    _, place = np.unique(np.round(at, 3), axis=0, return_inverse=True)
    place = place.ravel()
    order = np.argsort(place[faces].ravel(), kind='stable')
    owner, start = order // 3, np.searchsorted(place[faces].ravel()[order], np.arange(place.max() + 2))
    new = normals.copy()
    for i in np.nonzero(((at >= box[0]) & (at <= box[1])).all(1))[0]:
        f = np.unique(owner[start[place[i]]:start[place[i] + 1]])
        f = f[(area[f] > 0) & (face[f] @ normals[i] > LIMIT)]
        if len(f) < 2:
            continue
        flat = face[f] @ face[f[area[f].argmax()]] > FLAT
        if area[f][flat].sum() > SHARE * area[f].sum():
            new[i] = unit((face[f][flat] * area[f][flat, None]).sum(0))
    return new


def turned(normals, old, want):
    """The normals turned by the rotation from old to want"""
    axis, c = np.cross(old, want), float(old @ want)
    return normals * c + np.cross(axis, normals) + axis * (normals @ axis)[:, None] / (1 + c)


def correct(source, target, eye=None, flat=(), mirror='Mirror'):
    """Writes the corrected copy; returns [(mesh, slot, corners changed, largest change in degrees)]"""
    blob = bytearray(open(source, 'rb').read())
    size = struct.unpack('<I', blob[12:16])[0]
    j, data = json.loads(bytes(blob[20:20 + size])), memoryview(blob)[28 + size:]

    def rows(i, width):
        a, t = j['accessors'][i], np.dtype(KIND[j['accessors'][i]['componentType']])
        v = j['bufferViews'][a['bufferView']]
        return np.ndarray((a['count'], width), t, data, v.get('byteOffset', 0) + a.get('byteOffset', 0), (v.get('byteStride') or t.itemsize * width, t.itemsize))

    turn = lambda p: np.asarray(p, float)[..., [0, 2, 1]]                 # file: forward, up, right; the same swap leads back
    report = []

    def visit(i, shift):
        node = j['nodes'][i]
        shift = shift + np.array(node.get('translation', (0, 0, 0)), float)
        for q in j['meshes'][node['mesh']]['primitives'] if 'mesh' in node else ():
            slot = j['materials'][q['material']]['name']
            boxes = [box for name, of, box in flat if node['name'].endswith(name) and slot == of]
            if not boxes and not (slot == mirror and eye is not None):
                continue
            at, out = (rows(q['attributes'][k], 3) for k in ('POSITION', 'NORMAL'))
            faces, old = rows(q['indices'], 1).reshape(-1, 3).astype(int), np.asarray(out, float)
            p, n = turn(at + shift) * 100, turn(old)
            if boxes:
                new = n
                for box in boxes:
                    new = calm(p, faces, new, np.array(box, float))
                new = turn(new)
            else:
                new = old.copy()
                alone = p[:, 1].min() > 0 or p[:, 1].max() < 0             # one mirror, however near to the middle
                for side in (np.ones(len(p), bool),) if alone else ((p[:, 1] < -20), (abs(p[:, 1]) <= 20), (p[:, 1] > 20)):
                    seen = side & (n[:, 0] < -.5)
                    if not seen.any():
                        continue
                    middle = (p[seen].min(0) + p[seen].max(0)) / 2
                    outer = 0 if abs(middle[1]) <= 20 else np.sign(middle[1])
                    back = unit(np.array([-BEHIND, middle[1] + outer * .06 * BEHIND, 80]) - middle)
                    f = faces[seen[faces].all(1)]
                    area = np.linalg.norm(np.cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]]), axis=1)
                    now = unit((n[f].mean(1) * area[:, None]).sum(0))
                    new[seen] = turn(turned(n[seen], now, unit(back + unit(np.array(eye, float) - middle))))
            angle = np.degrees(np.arccos(np.clip((unit(new) * unit(old)).sum(1), -1, 1)))
            out[:] = new
            report.append((node['name'], slot, int((angle > .05).sum()), round(float(angle.max()), 1)))
        for c in node.get('children', ()):
            visit(c, shift)

    for r in j['scenes'][j.get('scene', 0)]['nodes']:
        visit(r, np.zeros(3))
    del data
    open(target, 'wb').write(blob)
    return report


if __name__ == '__main__':
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    only = [k for k in ''.join(sys.argv[2:3]).split(',') if k]
    os.makedirs(sys.argv[1], exist_ok=True)
    for key, v in json.load(open(f'{root}/game/Content/Python/vehicles.json', encoding='utf-8')).items():
        if v.get('model') and (not only or key in only):
            source = f'{root}/{v["model"]}'
            if open(source, 'rb').read(4) != b'glTF':
                sys.exit(f'{source} is no .glb file')
            for row in correct(source, f'{sys.argv[1]}/{os.path.basename(source)}', v['camera']['eye'], v.get('calm', ())):
                print(key, *row)
