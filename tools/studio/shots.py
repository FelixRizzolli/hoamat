"""Write the picture list for the character studio.

    python shots.py <out folder> <list.json> [name prefixes ...]

Names: <person>_<light>_<view>, then ends_, orbit_, panel_, life_ (series) and gpu_ (measurements).
"""
import json
import sys
from pathlib import Path

VIEWS = ['full', 'torso', 'face', 'eyes', 'mouth', 'hair', 'side', 'back', 'hands', 'feet']
LIGHTS = ['soft', 'day', 'evening', 'neutral']
PEOPLE = ['man', 'woman']
SLIDERS = ['weight', 'height', 'nose', 'jaw']


def shots():
    out = []

    def add(name, person, view, light='soft', hair=1, **extra):
        out.append(dict(name=name, person=PEOPLE.index(person), view=view, light=light, hair=hair, **extra))

    for person in PEOPLE:
        for light in LIGHTS:
            for view in VIEWS:
                add(f'{person}_{light}_{view}', person, view, light)
        for side, value in (('min', -1), ('max', 1)):
            sliders = {s: value for s in SLIDERS}
            for view in ('full', 'face', 'eyes', 'mouth', 'hands', 'feet', 'back'):
                add(f'ends_{person}_{side}_{view}', person, view, sliders=sliders, idle=True)
        for yaw in (60, 135, 180, 270):
            add(f'orbit_{person}_{yaw}', person, 'full', yaw=yaw)
        add(f'orbit_{person}_faceback', person, 'face', yaw=180)
        for name, extra in (('high', dict(pitch=30)), ('low', dict(pitch=-15)), ('near', dict(zoom=6)),
                            ('far', dict(zoom=-4))):
            add(f'orbit_{person}_{name}', person, 'face', **extra)
        add(f'panel_{person}_right', person, 'full', panel=0.32)
        add(f'panel_{person}_face', person, 'face', panel=0.32)
        add(f'panel_{person}_left', person, 'face', panel=-0.32)
        add(f'panel_{person}_hands', person, 'hands', panel=0.32)
        for hair in (0, 2):
            add(f'hair_{person}_{hair}', person, 'hair', hair=hair)
            add(f'hair_{person}_{hair}_back', person, 'back', hair=hair)
        add(f'life_{person}_face', person, 'face', idle=True, series=16, step=0.45)
        add(f'life_{person}_full', person, 'full', idle=True, series=8, step=1.1)
        add(f'life_{person}_side', person, 'side', idle=True, series=6, step=0.7)
        add(f'life_{person}_blink', person, 'eyes', idle=True, series=70, step=0.09)
        sliders = {s: 1 for s in SLIDERS}
        add(f'life_{person}_max', person, 'face', idle=True, series=8, step=0.6, sliders=sliders)
        add(f'life_{person}_min', person, 'face', idle=True, series=8, step=0.6,
            sliders={s: -1 for s in SLIDERS})
        # a smile that is set from outside stays while the life goes on
        add(f'life_{person}_smile', person, 'face', idle=True, series=6, step=0.7, controls={
            f'CTRL_expressions_{c}': 0.8 for c in ('mouthCornerPullL', 'mouthCornerPullR', 'eyeCheekRaiseL', 'eyeCheekRaiseR')})
    # the change of view as it moves
    add('move_start', 'woman', 'full', idle=True)
    add('move_face', 'woman', 'face', idle=True, move=True, series=6, step=0.15)
    for light in LIGHTS:
        for view in ('face', 'hair', 'full'):
            add(f'gpu_{light}_{view}', 'man', view, light, hair=2, idle=True, measure=True)
        add(f'gpu_{light}_womanhair', 'woman', 'hair', light, hair=2, idle=True, measure=True)
    return out


def main(out, path, *only):
    chosen = [s for s in shots() if not only or s['name'].startswith(only)]
    Path(path).write_text(json.dumps({'out': Path(out).resolve().as_posix(), 'warmup': 900, 'shots': chosen}, indent=1))
    print(len(chosen), 'shots')


if __name__ == '__main__':
    main(*sys.argv[1:])
