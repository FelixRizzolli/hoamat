"""Packs the field tiles for the game: game/Content/Hoamat/Fields/<place>.hfp and fields.json.

  python mk_fields.py <folder with types.json and one folder for each place> <game/Content/Hoamat/Fields>

.hfp, little endian: 'HFP1', number of tiles, then for each tile i32 ix, i32 iz, u32 offset, packed size and full
size of the instances (.hfi), and the same three of the ground classes (512 x 512 bytes, row 0 = north), then the
data, packed with zlib. A size of 0: the tile has none.
"""
import glob
import json
import os
import re
import struct
import sys
import zlib

import numpy as np
from PIL import Image

SOURCE, TARGET = sys.argv[1:3]
types = json.load(open(SOURCE + '/types.json'))


def role(t):
    n = t['name']
    for key, value in (('VineRow', 'plants'), ('AppleRow', 'plants'), ('EndPost', 'end'), ('Pergola', 'plants'), ('TrellisEnd', 'end'),
                       ('OrchardEnd', 'end'), ('_Post', 'post'), ('Wires', 'wires'), ('NetOpen', 'net'), ('SideNet', 'sidenet'),
                       ('Sprinkler', 'pole'), ('Gate', 'gate'), ('Shrub', 'shrub')):
        if key in n:
            return value
    return 'tree'


def one(t):
    n, r, out = t['name'], role(t), {}
    out['name'], out['role'] = 'SM_Trellis_Steel_SideNet' if r == 'sidenet' else n, r      # the name of the asset in the game
    out['length'] = t.get('length', 3.6 if r == 'gate' else 0)
    out['start'] = 'start' in t['pivot']             # the pivot is at the beginning of the section, not in the middle
    if t.get('height'):
        out['height'], out['width'] = t['height'], t['width']
    elif r == 'plants':
        out['height'], out['width'] = (3.4, 1.3) if 'Apple' in n else (2.2, 2.6) if 'Pergola' in n else (2.05, .6)
    if t.get('standin') and t['standin'] != 'box':
        out['standin'] = t['standin']
    if r == 'plants':
        out['broken'] = (['SM_AppleRow_Broken_A', 'SM_AppleRow_Broken_B'] if 'Apple' in n else ['SM_Pergola_Broken_A', 'SM_Pergola_Broken_B'] if 'Pergola' in n
                         else ['SM_VineRow_Broken_Flat_A', 'SM_VineRow_Broken_Flat_B', 'SM_VineRow_Broken_Leaning_A'])
        out['seasons'] = True
    elif r in ('tree', 'shrub'):
        out['seasons'] = True
    elif n.startswith('SM_Trellis_') and r == 'post':
        out['broken'] = [n + 'Broken']
    elif r in ('gate', 'pole'):
        out['broken'] = [n + '_Broken']
    if r == 'net':
        out['winter'] = 'SM_OrchardFrame_NetFolded'
    # how far it is drawn as it is; beyond that only what has cards
    out['far'] = {'wires': 90, 'pole': 200, 'post': 260, 'end': 260, 'sidenet': 260, 'gate': 300}.get(r, 0)
    return out


things = {'vine_section_steel': 'field_vine_steel', 'vine_section_wood': 'field_vine_wood', 'vine_section_concrete': 'field_vine_concrete', 'row_end': 'field_vine_end',
          'apple_section': 'field_apple_row', 'apple_section_net': 'field_apple_row_net', 'pergola_section': 'field_pergola', 'gate': 'field_gate_yard',
          'sprinkler': 'field_sprinkler', 'tree': '', 'shrub': 'field_hedge'}
os.makedirs(TARGET, exist_ok=True)
out = {
    'note': 'Made by tools/mk_fields.py from the tiles of the fields topic. Distances in metres, times in milliseconds.',
    'rings': {'near': 150, 'near_leave': 175, 'cells': 400, 'cells_leave': 440, 'cards': 950, 'cards_leave': 1030, 'far': 3000, 'far_leave': 3200,
              'solid': 100, 'solid_leave': 125, 'ground': 380},
    'budget': {'apply_ms': 1.0, 'ground_ms': 0.4, 'jobs': 3, 'reads': 3, 'instances_per_step': 400, 'things_per_frame': 80},
    # degrees when damaged and when broken; hide: gone when broken; drop: comes down by so many metres; swap: takes the broken mesh
    'roles': {'plants': {'lean': 14, 'broken': 82, 'swap': True, 'seconds': 0.5}, 'post': {'lean': 14, 'broken': 82, 'swap': True, 'seconds': 0.5},
              'wires': {'lean': 14, 'hide': True, 'seconds': 0.5}, 'net': {'lean': 10, 'broken': 16, 'drop': 2.6, 'seconds': 0.9},
              'sidenet': {'lean': 14, 'broken': 84, 'seconds': 0.5}, 'end': {'lean': 20, 'broken': 78, 'seconds': 0.5},
              'pole': {'lean': 25, 'broken': 84, 'swap': True, 'seconds': 0.3}, 'gate': {'lean': 12, 'broken': 84, 'swap': True, 'seconds': 0.4},
              'tree': {'lean': 9, 'broken': 80, 'seconds': 1.8}, 'shrub': {'lean': 20, 'broken': 74, 'seconds': 0.4}},
    # by the diameter of the trunk in cm
    'trees': [{'to': 9, 'thing': 'field_tree_young'}, {'to': 18, 'thing': 'field_tree_small'}, {'to': 32, 'thing': 'field_tree'}, {'to': 1000, 'thing': 'field_tree_big'}],
    'kinds': [{'name': g['name'], 'thing': things[g['name']]} for g in types['groups']],
    'types': [one(t) for t in types['types']],
    'places': []}
total = 0
for place in sorted(d for d in os.listdir(SOURCE) if os.path.isdir(f'{SOURCE}/{d}')):
    names = sorted({os.path.basename(p)[:-4] for p in glob.glob(f'{SOURCE}/{place}/x*_z*.*')})
    head, body, at = [], [], 8 + 32 * len(names)
    for name in names:
        ix, iz = map(int, re.fullmatch(r'x(-?\d+)_z(-?\d+)', name).groups())
        row = [ix, iz]
        for ending in ('.hfi', '.png'):
            path, raw = f'{SOURCE}/{place}/{name}{ending}', b''
            if os.path.exists(path):
                raw = open(path, 'rb').read() if ending == '.hfi' else np.asarray(Image.open(path)).astype('u1').tobytes()
            data = zlib.compress(raw, 9) if raw else b''
            row += [at if raw else 0, len(data), len(raw)]
            body.append(data)
            at += len(data)
        head.append(struct.pack('<ii6I', *row))
    with open(f'{TARGET}/{place}.hfp', 'wb') as f:
        f.write(b'HFP1' + struct.pack('<I', len(names)) + b''.join(head) + b''.join(body))
    out['places'].append(place)
    total += at
    print(place, len(names), 'tiles', round(at / 1e6, 1), 'MB')
json.dump(out, open(f'{TARGET}/fields.json', 'w'), indent=1)
print('together', round(total / 1e6, 1), 'MB')
