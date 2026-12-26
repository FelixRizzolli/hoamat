"""Small pictures of the faces to choose from, for the interface.

    python make_face_thumbs.py list <shot list.json> <picture folder>    what the game has to photograph
    python make_face_thumbs.py make <picture folder>                     writes the thumbnails

Men and women have faces of their own under the same names, so there is one folder per person:
game/Content/Hoamat/Characters/Catalog/Thumbs/<entry id>/<person>/<option id>.png, 128 px square.
The pictures show MetaHuman faces, so they are built like the other assets and not kept in git.
"""

import json
import math
import sys
from pathlib import Path

from PIL import Image

from character_shots import shot

ROOT = Path(__file__).resolve().parent.parent
THUMBS = ROOT / 'game/Content/Hoamat/Characters/Catalog/Thumbs'
SIZE = 128
PEOPLE = ('Man', 'Woman')
# both choices offer the same faces
ENTRIES = ('face_shape', 'face_shape_b')


def options():
    entries = json.loads((THUMBS.parent / 'face.json').read_text(encoding='utf-8'))['entries']
    return [o['id'] for o in next(e for e in entries if e['id'] == ENTRIES[0])['options'] if o['id'] != 'none']


def shots():
    out = []
    for person, name in enumerate(PEOPLE):
        for option in options():
            picture = shot(f'face__{name}__{option}', 'face', choices={'face_shape': option}, person=person, hair=-1)
            # a little from the side, so that nose and chin can be told apart; the middle square is 28 cm wide
            far = 110
            turn = math.radians(25)
            picture.update(eye=[far * math.sin(turn), far * math.cos(turn), -2], target=[0, 0, -2],
                           fov=round(math.degrees(2 * math.atan(14 * 16 / 9 / far)), 2))
            out.append(picture)
    return out


def make(pictures):
    count = 0
    for one in shots():
        _, name, option = one['name'].split('__')
        path = Path(pictures) / f'{one["name"]}.png'
        if not path.exists():
            print('missing', path.name)
            continue
        picture = Image.open(path).convert('RGB')
        side = picture.height
        left = (picture.width - side) // 2
        small = picture.crop((left, 0, left + side, side)).resize((SIZE, SIZE), Image.LANCZOS)
        for entry in ENTRIES:
            (THUMBS / entry / name).mkdir(parents=True, exist_ok=True)
            small.save(THUMBS / entry / name / f'{option}.png')
        count += 1
    print(count, 'faces in', THUMBS)


if __name__ == '__main__':
    if sys.argv[1] == 'list':
        Path(sys.argv[2]).write_text(json.dumps({'out': Path(sys.argv[3]).resolve().as_posix(), 'warmup': 900, 'stats': False,
                                                 'shots': shots()}))
    else:
        make(sys.argv[2])
