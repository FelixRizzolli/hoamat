"""Write the picture list for the test character.

    python character_shots.py <out folder> <list.json> [name prefixes ...]
"""

import json
import sys
from pathlib import Path

SLIDERS = ['weight', 'height', 'nose', 'jaw', 'skin']
ENDS = {'weight': (-1, 1), 'height': (-1, 1), 'nose': (-1, 1), 'jaw': (-1, 1), 'skin': (0, 1)}
# how far the eyes move up with the height slider, in cm
EYES = 164
RISE = {-1: -15, 0: 0, 1: 17}
POSES = {
    'blink': ['eyeBlinkL', 'eyeBlinkR'],
    'smile': ['mouthCornerPullL', 'mouthCornerPullR', 'eyeCheekRaiseL', 'eyeCheekRaiseR'],
    'jaw': ['jawOpen'],
    'left': ['eyeLookLeftL', 'eyeLookLeftR'],
    'right': ['eyeLookRightL', 'eyeLookRightR'],
}


def shot(name, camera, sliders=None, pose=None, **extra):
    sliders = sliders or {}
    eyes = EYES + RISE.get(sliders.get('height', 0), 0)
    eye, target, fov = {
        'full': ([0, 640, 105], [0, 0, 98], 30),
        'angle': ([420, 480, 130], [0, 0, 98], 30),
        'back': ([0, -230, 120], [0, 0, 120], 45),
        'torso': ([60, 260, 140], [0, 0, 125], 32),
        'face': ([0, 135, eyes - 6], [0, 0, eyes - 6], 23),
        'face_side': ([135, 20, eyes - 4], [0, 0, eyes - 4], 23),
        'face_angle': ([80, 110, eyes], [0, 0, eyes - 6], 23),
        'close': ([30, 100, eyes - 2], [0, 4, eyes - 4], 18),
    }[camera]
    controls = {f'CTRL_expressions_{c}': 1 for c in POSES[pose]} if pose else {}
    return dict(name=name, sliders=sliders, controls=controls, eye=eye, target=target, fov=fov, **extra)


def shots():
    low = {s: ENDS[s][0] for s in SLIDERS}
    high = {s: ENDS[s][1] for s in SLIDERS}
    out = [shot('neutral_full', 'full'), shot('neutral_face', 'face'), shot('neutral_close', 'close'),
           shot('neutral_side', 'face_side'), shot('neutral_angle', 'angle'), shot('neutral_torso', 'torso')]
    for slider in SLIDERS:
        for side, value in zip(('min', 'max'), ENDS[slider]):
            out.append(shot(f'{slider}_{side}_face', 'face', {slider: value}))
            if slider in ('weight', 'height', 'skin'):
                out.append(shot(f'{slider}_{side}_full', 'full', {slider: value}))
    for name, sliders in (('allmin', low), ('allmax', high)):
        out += [shot(f'{name}_full', 'full', sliders), shot(f'{name}_face', 'face', sliders),
                shot(f'{name}_side', 'face_side', sliders), shot(f'{name}_angle', 'angle', sliders),
                shot(f'{name}_torso', 'torso', sliders)]
        for pose in POSES:
            out.append(shot(f'pose_{pose}_{name}', 'face', sliders, pose))
        out.append(shot(f'pose_jaw_{name}_side', 'face_angle', sliders, 'jaw'))
    for pose in POSES:
        out.append(shot(f'pose_{pose}_neutral', 'face', pose=pose))
    out += [shot('nojacket_full', 'full', jacket=False), shot('nojacket_torso', 'torso', jacket=False),
            shot('nohair_face', 'face', hair=False), shot('nohair_angle', 'face_angle', hair=False),
            shot('hair_angle', 'face_angle'), shot('hair_back', 'back'),
            shot('hair_red_face', 'face_angle', colour=[0.25, 0.07, 0.02]),
            shot('nojacket_allmax', 'angle', high, jacket=False),
            shot('walk_a', 'angle', walk=True, time=0.2), shot('walk_b', 'angle', walk=True, time=0.6),
            shot('walk_allmax', 'angle', high, walk=True, time=0.4),
            shot('walk_allmin', 'angle', low, walk=True, time=0.4),
            shot('panel', 'full', ui=True)]
    return out


def main(out, path, *only):
    chosen = [s for s in shots() if not only or s['name'].startswith(only)]
    Path(path).write_text(json.dumps({'out': Path(out).resolve().as_posix(), 'warmup': 900, 'stats': not only,
                                      'shots': chosen}, indent=1))
    print(len(chosen), 'pictures')


if __name__ == '__main__':
    main(*sys.argv[1:])
