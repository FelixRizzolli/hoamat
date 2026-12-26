"""Write the picture list for the clothes.

    python clothes_shots.py <out folder> <list.json> [name prefixes ...]
    tools\\test-character.ps1 <list.json>
"""

import json
import sys
from pathlib import Path

from character_shots import shot

SLIDERS = ['body_weight', 'body_height', 'face_jaw_width']
OUTFITS = {
    'basic': {'legs': 'jeans', 'top': 'tshirt', 'socks': 'socks', 'shoes': 'trainers'},
    'shirt': {'legs': 'jeans', 'top': 'none', 'shirt': 'shirt', 'socks': 'socks', 'shoes': 'boots'},
    'checked': {'legs': 'jeans', 'top': 'none', 'shirt': 'checked', 'socks': 'socks', 'shoes': 'boots'},
    'hoodie': {'legs': 'jeans', 'top': 'tshirt', 'jacket': 'hoodie', 'socks': 'socks', 'shoes': 'trainers'},
    'fleece': {'legs': 'chino', 'top': 'tshirt', 'jacket': 'fleece', 'socks': 'socks', 'shoes': 'boots', 'hat': 'beanie'},
    'work': {'legs': 'jeans', 'top': 'tshirt', 'jacket': 'work', 'socks': 'socks', 'shoes': 'hay', 'hat': 'cap'},
    'knit': {'legs': 'chino', 'top': 'none', 'shirt': 'shirt', 'jacket': 'knit', 'socks': 'socks', 'shoes': 'boots', 'hat': 'felt'},
    'apron': {'legs': 'jeans', 'top': 'none', 'shirt': 'checked', 'apron': 'blue', 'socks': 'socks', 'shoes': 'hay', 'hat': 'felt'},
    'summer': {'legs': 'shorts', 'top': 'tshirt', 'socks': 'socks', 'shoes': 'trainers', 'hat': 'cap'},
    'lederhosen': {'legs': 'leather', 'belt': 'braces', 'top': 'none', 'shirt': 'checked', 'socks': 'socks', 'shoes': 'hay', 'hat': 'felt'},
    'dirndl': {'legs': 'skirt', 'top': 'none', 'shirt': 'dirndl', 'apron': 'dirndl', 'socks': 'socks', 'shoes': 'boots'},
    'dress': {'shirt': 'summer', 'socks': 'socks', 'shoes': 'trainers'},
    'rolled': {'legs': 'chino', 'top': 'none', 'shirt': 'rolled', 'shirt_tuck': 'in', 'socks': 'socks', 'shoes': 'boots'},
    'long': {'legs': 'jeans', 'top': 'none', 'shirt': 'checked_long', 'socks': 'socks', 'shoes': 'boots'},
}
WOMAN_ONLY = ('dirndl', 'dress')
# accessories, each set worn over a plain outfit
SETS = {
    'round': {'glasses': 'round', 'earring_l': 'hoop', 'nose': 'ring', 'brow': 'ring', 'necklace': 'chain'},
    'square': {'glasses': 'square', 'glasses_lens': 'sun', 'earring_r': 'drop', 'necklace': 'beads'},
    'oval': {'glasses': 'oval', 'earring_l': 'stud', 'earring_r': 'stud', 'scarf': 'knit'},
    'browline': {'glasses': 'browline', 'gloves': 'knit', 'scarf': 'knit'},
    'hands': {'watch': 'watch', 'rings': 'three', 'bracelet': 'beads'},
    'gloves': {'gloves': 'work', 'rings': 'band'},
    'backpack': {'backpack': 'canvas'},
}
# eye, target; heights count from the ground
VIEWS = {
    'front': ([0, 750, 105], [0, 0, 96], 32), 'side': ([750, 0, 105], [0, 0, 96], 32), 'back': ([0, -750, 105], [0, 0, 96], 32),
    'chest': ([55, 190, 150], [0, 0, 130], 24), 'waist': ([55, 170, 120], [0, 0, 98], 22), 'seat': ([-30, -180, 110], [0, 0, 88], 22),
    'head': ([70, 120, 168], [0, 0, 163], 16), 'profile': ([140, 15, 163], [0, 0, 162], 16), 'neck': ([40, 170, 155], [0, 0, 142], 20),
    'hand': ([120, 120, 115], [40, 0, 88], 16), 'hand2': ([-120, 120, 115], [-40, 0, 88], 16),
    'feet': ([90, 150, 55], [0, 5, 9], 20), 'cloth': ([20, 80, 140], [8, 0, 132], 16), 'face': ([60, 130, 165], [0, 0, 162], 22),
}


def picture(name, view, outfit, person, sliders=None, **extra):
    eye, target, fov = VIEWS[view]
    choices = {f'clothes_{k}': v for k, v in outfit.items()}
    choices.update({f'accessories_{k}': v for k, v in extra.pop('accessories', {}).items()})
    base = shot(name, 'full', sliders, person=person, choices=choices, **extra)
    base.update(eye=eye, target=target, fov=fov, still=not extra.get('walk'))
    return base


def shots():
    out = []
    for person, p in ((0, 'man'), (1, 'woman')):
        for name, outfit in OUTFITS.items():
            if name in WOMAN_ONLY and person == 0:
                continue
            for view in ('front', 'side', 'back', 'chest'):
                out.append(picture(f'{p}_{name}_{view}', view, outfit, person))
        for view in ('waist', 'seat', 'feet', 'cloth'):
            out.append(picture(f'{p}_basic_{view}', view, OUTFITS['basic'], person))
        out.append(picture(f'{p}_shirt_feet', 'feet', OUTFITS['shirt'], person))
        out.append(picture(f'{p}_checked_cloth', 'cloth', OUTFITS['checked'], person))
        for name in ('fleece', 'work', 'knit', 'apron', 'summer'):
            out.append(picture(f'{p}_{name}_face', 'face', OUTFITS[name], person))
        for end, value in (('allmin', -1), ('allmax', 1)):
            sliders = {s: value for s in SLIDERS}
            for name in ('basic', 'checked', 'work', 'apron'):
                for view in ('front', 'side'):
                    out.append(picture(f'{p}_{end}_{name}_{view}', view, OUTFITS[name], person, sliders))
        for name, worn in SETS.items():
            views = ('hand', 'hand2') if name in ('hands', 'gloves') else ('head', 'profile', 'neck')
            if name == 'backpack':
                views = ('front', 'side', 'back', 'chest')
            for view in views:
                out.append(picture(f'{p}_acc_{name}_{view}', view, OUTFITS['basic'], person, accessories=worn))
        for end, value in (('allmin', -1), ('allmax', 1)):
            for name in ('round', 'square'):
                out.append(picture(f'{p}_acc_{end}_{name}_head', 'head', OUTFITS['basic'], person, {s: value for s in SLIDERS},
                                   accessories=SETS[name]))
        if person:
            for view in ('front', 'side'):
                out.append(picture(f'{p}_allmax_dress_{view}', view, OUTFITS['dress'], person, {s: 1 for s in SLIDERS}))
                out.append(picture(f'{p}_allmin_dress_{view}', view, OUTFITS['dress'], person, {s: -1 for s in SLIDERS}))
            out.append(picture(f'{p}_dress_walk', 'side', OUTFITS['dress'], person, walk=True, time=0.2))
        bare = {'legs': 'jeans', 'top': 'none', 'socks': 'socks', 'shoes': 'boots'}
        for end, sliders in (('', {}), ('allmin_', {s: -1 for s in SLIDERS}), ('allmax_', {s: 1 for s in SLIDERS})):
            for view in ('waist', 'side'):
                out.append(picture(f'{p}_{end}bare_{view}', view, bare, person, sliders))
        for name in ('lederhosen', 'dirndl')[:person + 1]:
            out.append(picture(f'{p}_{name}_walk', 'side', OUTFITS[name], person, walk=True, time=0.2))
            out.append(picture(f'{p}_allmax_{name}_front', 'front', OUTFITS[name], person, {s: 1 for s in SLIDERS}))
            out.append(picture(f'{p}_allmin_{name}_front', 'front', OUTFITS[name], person, {s: -1 for s in SLIDERS}))
        for i, when in enumerate((0.2, 0.6)):
            for name in ('basic', 'hoodie'):
                out.append(picture(f'{p}_walk_{name}{i}', 'side', OUTFITS[name], person, walk=True, time=when))
    return out


def main(out, path, *only):
    chosen = [s for s in shots() if not only or s['name'].startswith(only)]
    Path(path).write_text(json.dumps({'out': Path(out).resolve().as_posix(), 'warmup': 600, 'stats': False, 'shots': chosen}, indent=1))
    print(len(chosen), 'pictures')


if __name__ == '__main__':
    main(*sys.argv[1:])
