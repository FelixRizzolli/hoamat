"""Write the picture list for the test character.

    python character_shots.py <out folder> <list.json> [name prefixes ...]
"""

import json
import sys
from pathlib import Path

SLIDERS = ['body_weight', 'body_height', 'face_nose_width', 'face_jaw_width', 'skin_tone']
ENDS = {'body_weight': (-1, 1), 'body_height': (-1, 1), 'face_nose_width': (-1, 1), 'face_jaw_width': (-1, 1), 'skin_tone': (0, 1)}
POSES = {
    'blink': ['eyeBlinkL', 'eyeBlinkR'],
    'smile': ['mouthCornerPullL', 'mouthCornerPullR', 'eyeCheekRaiseL', 'eyeCheekRaiseR'],
    'jaw': ['jawOpen'],
    'left': ['eyeLookLeftL', 'eyeLookLeftR'],
    'right': ['eyeLookRightL', 'eyeLookRightR'],
}


def shot(name, camera, sliders=None, pose=None, **extra):
    sliders = sliders or {}
    # views of the face are at eye level, whatever the height of the character
    eye, target, fov, at_eyes = {
        'full': ([0, 750, 105], [0, 0, 98], 32, False),
        'angle': ([480, 560, 130], [0, 0, 98], 32, False),
        'back': ([0, -230, 0], [0, 0, -12], 45, True),
        'torso': ([60, 270, -15], [0, 0, -36], 36, True),
        'face': ([0, 140, -2], [0, 0, -2], 28, True),
        'face_side': ([140, 8, -2], [0, 0, -2], 28, True),
        'face_angle': ([85, 112, 0], [0, 0, -3], 28, True),
        'close': ([28, 92, 0], [0, 4, -2], 19, True),
        'eyes': ([0, 75, 0], [0, 4, 0], 15, True),
    }[camera]
    controls = {f'CTRL_expressions_{c}': 1 for c in POSES[pose]} if pose else {}
    return dict(name=name, sliders=sliders, controls=controls, eye=eye, target=target, fov=fov, atEyes=at_eyes,
                # portraits stand square to the camera, the idle animation turns the body
                still=camera.startswith(('face', 'close', 'eyes', 'torso')), **extra)


def person_shots(person, p):
    low = {s: ENDS[s][0] for s in SLIDERS}
    high = {s: ENDS[s][1] for s in SLIDERS}
    out = []

    def add(name, camera, sliders=None, pose=None, **extra):
        out.append(shot(f'{p}_{name}', camera, sliders, pose, person=person, **extra))

    for camera in ('full', 'face', 'close', 'eyes', 'face_side', 'face_angle', 'angle', 'torso'):
        add(f'neutral_{camera}', camera)
    for slider in SLIDERS:
        for side, value in zip(('min', 'max'), ENDS[slider]):
            add(f'{slider}_{side}_face', 'face', {slider: value})
            if slider in ('body_weight', 'body_height', 'skin_tone'):
                add(f'{slider}_{side}_full', 'full', {slider: value})
    for index in range(7):
        add(f'tone{index}', 'torso', {'skin_tone': index / 6})
    for name, sliders in (('allmin', low), ('allmax', high)):
        for camera in ('full', 'face', 'face_side', 'angle', 'torso'):
            add(f'{name}_{camera}', camera, sliders)
        for pose in POSES:
            add(f'pose_{pose}_{name}', 'face', sliders, pose)
    for pose in POSES:
        add(f'pose_{pose}_neutral', 'face', pose=pose)
    for style in (-1, 0, 1, 2):
        add(f'hair{style}_angle', 'face_angle', hair=style)
        add(f'hair{style}_back', 'back', hair=style)
        if style >= 0:
            add(f'hair{style}_allmax', 'face_angle', high, hair=style)
            add(f'hair{style}_allmin', 'face_angle', low, hair=style)
            for lod in (1, 2, 3):
                add(f'hair{style}_lod{lod}', 'face_angle', hair=style, hairlod=lod)
    add('red', 'face_angle', melanin=0.35, redness=0.9, hair=1)
    add('blond', 'face_angle', melanin=0.15, redness=0.25, hair=1)
    add('black', 'face_angle', melanin=0.95, redness=0.1, hair=1)
    add('dyed', 'face_angle', melanin=0.15, dye=[0.1, 0.25, 0.8], hair=1)
    add('noclothes_full', 'full', top=False, bottom=False)
    add('noclothes_torso', 'torso', top=False, bottom=False)
    add('walk_a', 'angle', walk=True, time=0.2)
    add('walk_b', 'angle', walk=True, time=0.6)
    add('walk_allmax', 'angle', high, walk=True, time=0.4)
    add('walk_allmin', 'angle', low, walk=True, time=0.4)
    return out


def shots():
    out = person_shots(0, 'man') + person_shots(1, 'woman')
    out += [shot('man_beard_face', 'face', person=0, beard=True), shot('man_beard_side', 'face_side', person=0, beard=True),
            shot('man_beard_allmax', 'face_angle', {s: ENDS[s][1] for s in SLIDERS}, person=0, beard=True),
            shot('man_beard_allmin', 'face_angle', {s: ENDS[s][0] for s in SLIDERS}, person=0, beard=True),
            shot('man_beard_jaw', 'face_angle', pose='jaw', person=0, beard=True),
            shot('panel', 'full', ui=True)]
    return out


def main(out, path, *only):
    chosen = [s for s in shots() if not only or s['name'].startswith(only)]
    Path(path).write_text(json.dumps({'out': Path(out).resolve().as_posix(), 'warmup': 900, 'stats': not only,
                                      'shots': chosen}, indent=1))
    print(len(chosen), 'pictures')


if __name__ == '__main__':
    main(*sys.argv[1:])
