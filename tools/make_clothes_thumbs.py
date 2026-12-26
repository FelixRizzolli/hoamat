"""Small pictures of the clothes and accessories, for the interface.

    python make_clothes_thumbs.py list <shot list.json> <picture folder>    what the game has to photograph
    python make_clothes_thumbs.py make <picture folder>                     writes the thumbnails

Written to game/Content/Hoamat/Characters/Catalog/Thumbs/<entry id>/<option id>.png, 128 px square.
Each garment is worn alone, over the underwear, and every kind has one camera.
They are photographs of MetaHuman bodies, so they are built like the other assets and not kept in git.
"""

import json
import math
import sys
from pathlib import Path

from PIL import Image

from character_shots import shot

ROOT = Path(__file__).resolve().parent.parent
CATALOG = ROOT / 'game/Content/Hoamat/Characters/Catalog'
THUMBS = CATALOG / 'Thumbs'
SIZE = 128

# what the camera looks at (cm), how wide the square is, and from where: degrees to the left of the person
# and degrees from above. 'head' counts from between the eyes, else from the ground for a man of 176 cm.
VIEWS = {
    'clothes_legs': ((0, 0, 54), 112, 20, 3), 'clothes_top': ((0, 0, 122), 80, 20, 3), 'clothes_shirt': ((0, 0, 122), 80, 20, 3),
    'clothes_jacket': ((0, 0, 122), 82, 20, 3), 'clothes_belt': ((0, 0, 118), 74, 15, 3), 'clothes_apron': ((0, 0, 92), 112, 15, 3),
    'clothes_socks': ((0, 2, 16), 48, 35, 15), 'clothes_shoes': ((0, 5, 8), 44, 40, 25),
    'clothes_hat': ('head', (0, 0, 5), 36, 30, 5), 'accessories_glasses': ('head', (0, 0, 0), 21, 25, 0),
    'accessories_glasses_lens': ('head', (0, 0, 0), 21, 25, 0), 'accessories_earring_l': ('head', (7, -4, -3), 10, 75, 0),
    'accessories_earring_r': ('head', (-7, -4, -3), 10, -75, 0), 'accessories_nose': ('head', (0, 4, -4), 9, 35, 0),
    'accessories_brow': ('head', (3, 3, 1), 10, 20, 0), 'accessories_necklace': ('head', (0, 0, -19), 30, 10, 0),
    'accessories_scarf': ('head', (0, 0, -20), 44, 20, 0), 'accessories_watch': ((40, 0, 90), 22, 50, 20),
    'accessories_bracelet': ((40, 0, 90), 22, 50, 20), 'accessories_rings': ((40, 0, 86), 20, 50, 20),
    'accessories_gloves': ((40, 0, 88), 26, 50, 20),
    'accessories_backpack': ((0, -10, 122), 70, 150, 10),
}
# the summer dress is a shirt that goes down to the knees
OPTION_VIEWS = {('clothes_shirt', 'summer'): ((0, 0, 96), 130, 15, 3)}
# worn with it so that it makes sense
ALSO = {'clothes_belt': {'clothes_legs': 'chino'}, 'accessories_glasses_lens': {'accessories_glasses': 'round'}}
WOMAN = 0.94
FAR = 200


def entries():
    out = []
    for name in ('clothes.json', 'accessories.json'):
        out += [e for e in json.loads((CATALOG / name).read_text(encoding='utf-8'))['entries'] if e['kind'] == 'choice']
    return out


def shots():
    bare = {e['id']: 'none' for e in entries() if any(o['id'] == 'none' for o in e['options'])}
    out = []
    for entry in entries():
        name = entry['id']
        if name not in VIEWS:
            continue
        for option in entry['options']:
            if option['id'] == 'none':
                continue
            person = 1 if option.get('people') == ['Woman'] else 0
            view = OPTION_VIEWS.get((name, option['id']), VIEWS[name])
            head = view[0] == 'head'
            target, width, turn, above = view[1:] if head else view
            if not head and person:
                target = tuple(v * WOMAN for v in target)
            turn, above = math.radians(turn), math.radians(above)
            # the person looks along y, its left is x
            eye = [target[0] + FAR * math.sin(turn) * math.cos(above), target[1] + FAR * math.cos(turn) * math.cos(above),
                   target[2] + FAR * math.sin(above)]
            picture = shot(f'thumb__{name}__{option["id"]}', 'face', person=person, hair=0, colours={},
                           choices=dict(bare, **ALSO.get(name, {}), **{name: option['id']}))
            # the picture is 16:9 and the angle is its width; only the middle square is kept
            picture.update(eye=eye, target=list(target), atEyes=head,
                           fov=round(math.degrees(2 * math.atan(width / 2 * 16 / 9 / FAR)), 2))
            out.append(picture)
    return out


def make(pictures):
    count = 0
    for one in shots():
        _, entry, option = one['name'].split('__')
        path = Path(pictures) / f'{one["name"]}.png'
        if not path.exists():
            print('missing', path.name)
            continue
        picture = Image.open(path).convert('RGB')
        side = picture.height
        left = (picture.width - side) // 2
        (THUMBS / entry).mkdir(parents=True, exist_ok=True)
        picture.crop((left, 0, left + side, side)).resize((SIZE, SIZE), Image.LANCZOS).save(THUMBS / entry / f'{option}.png')
        count += 1
    print(count, 'thumbnails in', THUMBS)


if __name__ == '__main__':
    if sys.argv[1] == 'list':
        Path(sys.argv[2]).write_text(json.dumps({'out': Path(sys.argv[3]).resolve().as_posix(), 'warmup': 900, 'stats': False,
                                                 'shots': shots()}))
    else:
        make(sys.argv[2])
