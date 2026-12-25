"""Small pictures of the hair, beard, brow and lash choices for the interface.

    python make_hair_thumbs.py list <shot list.json> <picture folder>    what the game has to photograph
    python make_hair_thumbs.py make <picture folder>                     writes the thumbnails

Written to game/Content/Hoamat/Characters/Catalog/Thumbs/<entry id>/<option id>.png, 128 px square.
The pictures show MetaHuman faces, so they are built like the other assets and not kept in git.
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
FAR = 110
# entry: person (0 man, 1 woman), point from between the eyes, width of the picture there in cm, turn in degrees
FRAMES = {
    'hair_style': (1, (0, -3, -7), 50, 35),
    'hair_beard': (0, (0, 2, -8), 24, 30),
    'hair_moustache': (0, (0, 5, -5.5), 11, 0),
    'hair_stubble': (0, (0, 2, -7), 18, 25),
    'hair_brows': (1, (0, 3, 1), 13, 0),
    'hair_lashes': (1, (3.2, 3, 0), 4.5, 15),
}


def options():
    for entry in json.loads((CATALOG / 'hair.json').read_text(encoding='utf-8'))['entries']:
        if entry['id'] in FRAMES:
            for option in entry['options']:
                if option['id'] not in ('none', 'auto'):
                    yield entry['id'], option['id']


def photo(entry, option):
    person, at, width, turn = FRAMES[entry]
    picture = shot(f'thumb__{entry}__{option}', 'face', choices={entry: option}, person=person, hair=0)
    a = math.radians(turn)
    # the picture is 16:9, the angle is its width and the thumbnail its middle square
    half = width / 2 * 16 / 9 / FAR
    picture.update(eye=[at[0] + FAR * math.sin(a), at[1] + FAR * math.cos(a), at[2]], target=list(at),
                   fov=round(math.degrees(2 * math.atan(half)), 2))
    return picture


def make(pictures):
    count = 0
    for entry, option in options():
        path = Path(pictures) / f'thumb__{entry}__{option}.png'
        if not path.exists():
            print('missing', path.name)
            continue
        picture = Image.open(path).convert('RGB')
        left = (picture.width - picture.height) // 2
        picture = picture.crop((left, 0, left + picture.height, picture.height)).resize((SIZE, SIZE), Image.LANCZOS)
        (THUMBS / entry).mkdir(parents=True, exist_ok=True)
        picture.save(THUMBS / entry / f'{option}.png')
        count += 1
    print(count, 'thumbnails in', THUMBS)


if __name__ == '__main__':
    if sys.argv[1] == 'list':
        Path(sys.argv[2]).write_text(json.dumps({'out': Path(sys.argv[3]).resolve().as_posix(), 'warmup': 900, 'stats': False,
                                                 'shots': [photo(*o) for o in options()]}))
    else:
        make(sys.argv[2])
