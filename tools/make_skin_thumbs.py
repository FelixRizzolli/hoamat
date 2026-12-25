"""Small pictures of the choices of the skin, eyes, make-up and tattoo part, for the interface.

    python make_skin_thumbs.py list <shot list.json> <picture folder>    what the game has to photograph
    python make_skin_thumbs.py make <picture folder> <mask folder>       writes the thumbnails

Written to game/Content/Hoamat/Characters/Catalog/Thumbs/<entry id>/<option id>.png, 128 px square.
Tattoo designs are drawn from the own masks, everything that needs a face is photographed in the game.
The pictures show MetaHuman faces, so they are built like the other assets and not kept in git.
"""

import json
import sys
from pathlib import Path

from PIL import Image

from character_shots import shot

ROOT = Path(__file__).resolve().parent.parent
CATALOG = ROOT / 'game/Content/Hoamat/Characters/Catalog'
THUMBS = CATALOG / 'Thumbs'
SIZE = 128
SKIN = (206, 160, 134)
INK = (28, 34, 40)

# entries that offer the same options get the same pictures
SAME = {
    'tattoos_1_design': [f'tattoos_{n}_design' for n in range(1, 7)],
    'skin_eye_left': ['skin_eye_left', 'skin_eye_right'],
    'skin_scar1': ['skin_scar1', 'skin_scar2', 'skin_scar3'],
}


def options(entry):
    for name in ('skin.json', 'makeup.json', 'tattoos.json'):
        for one in json.loads((CATALOG / name).read_text(encoding='utf-8'))['entries']:
            if one['id'] == entry:
                return [o['id'] for o in one['options'] if o['id'] != 'none']
    raise KeyError(entry)


def photo(entry, option, person, at, width, sliders=None, choices=None, colours=None):
    """A picture whose middle square, width cm wide, is the thumbnail; at is relative to between the eyes"""
    picture = shot(f'thumb__{entry}__{option}', 'face', sliders or {}, None, choices=choices or {}, colours=colours or {},
                   person=person, hair=0)
    far = 90
    # the picture is 16:9 and the angle is its width
    half = width / 2 * 16 / 9 / far
    import math
    picture.update(eye=[at[0], at[1] + far, at[2]], target=list(at), fov=round(math.degrees(2 * math.atan(half)), 2))
    return picture


def shots():
    out = []
    for option in options('skin_eye_left'):
        out.append(photo('skin_eye_left', option, 1, (3.2, 3, 0), 3.4, choices={'skin_eye_left': option, 'skin_eye_right': option}))
    for option in options('makeup_eyeshadow'):
        out.append(photo('makeup_eyeshadow', option, 1, (3.2, 3, 0.4), 5.4, {'makeup_eyeshadow_strength': 1},
                         {'makeup_eyeshadow': option}, {'makeup_eyeshadow_colour': [0.12, 0.05, 0.16]}))
    for option in options('makeup_eyeliner'):
        out.append(photo('makeup_eyeliner', option, 1, (3.2, 3, 0.2), 4.8, {'makeup_eyeliner_strength': 1},
                         {'makeup_eyeliner': option}))
    for option in options('makeup_blush'):
        out.append(photo('makeup_blush', option, 1, (0, 3, -3), 19, {'makeup_blush_strength': 1},
                         {'makeup_blush': option}, {'makeup_blush_colour': [0.55, 0.05, 0.07]}))
    for option in options('makeup_paint'):
        out.append(photo('makeup_paint', option, 0, (0, 3, -2), 22, {'makeup_paint_strength': 1}, {'makeup_paint': option}))
    for option in options('skin_scar1'):
        out.append(photo('skin_scar1', option, 0, (3.4, 2, -3.2), 6.5, {'skin_scar1_strength': 1},
                         {'skin_scar1': option, 'skin_scar1_place': 'cheek_l'}))
    return out


def save(picture, entry, option):
    picture = picture.resize((SIZE, SIZE), Image.LANCZOS)
    for name in SAME.get(entry, [entry]):
        (THUMBS / name).mkdir(parents=True, exist_ok=True)
        picture.save(THUMBS / name / f'{option}.png')


def make(pictures, masks):
    count = 0
    for option in options('tattoos_1_design'):
        mask = Image.open(Path(masks) / f'tattoo_{option}.png').convert('L')
        ground = Image.new('RGB', mask.size, SKIN)
        # thin lines would pale away when made small
        ground.paste(INK, (0, 0), mask.resize((SIZE * 2, SIZE * 2), Image.LANCZOS).point(lambda v: min(255, int(v * 1.7)))
                     .resize(mask.size, Image.BICUBIC))
        save(ground, 'tattoos_1_design', option)
        count += 1
    for one in shots():
        _, entry, option = one['name'].split('__')
        path = Path(pictures) / f'{one["name"]}.png'
        if not path.exists():
            print('missing', path.name)
            continue
        picture = Image.open(path).convert('RGB')
        side = picture.height
        left = (picture.width - side) // 2
        save(picture.crop((left, 0, left + side, side)), entry, option)
        count += 1
    print(count, 'thumbnails in', THUMBS)


if __name__ == '__main__':
    if sys.argv[1] == 'list':
        Path(sys.argv[2]).write_text(json.dumps({'out': Path(sys.argv[3]).resolve().as_posix(), 'warmup': 900, 'stats': False,
                                                 'shots': shots()}))
    else:
        make(sys.argv[2], sys.argv[3])
