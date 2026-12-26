"""One table for all sliders of body and face: writes shape.json (for the bake) and the catalog pages body and face.

Run it in the main folder: python tools/make_character_shapes.py
Change sliders here and not in the written files.
"""
import json

def G(i, move=None, turn=None, scale=None, symmetric=None):
    out = {'gizmo': i}
    if move: out['move'] = move
    if turn: out['turn'] = turn
    if scale: out['scale'] = scale
    if symmetric is not None: out['symmetric'] = symmetric
    return out

def L(marks, move=None, widen=None, symmetric=None):
    out = {'landmarks': marks}
    if move: out['move'] = move
    if widen: out['widen'] = widen
    if symmetric is not None: out['symmetric'] = symmetric
    return out

def F(*ops): return {'face': list(ops)}
def B(**v): return {'body': {k.replace('_', ' '): x for k, x in v.items()}}

# handles of the face model (left of a pair, the right one mirrors it)
TOP, TEMPLE, BACK, FOREHEAD, BROW, EYE, CHEEKBONE, EAR, NOSE, CHEEK, MOUTH, CHIN, UNDERCHIN, JAW = 0, 1, 3, 4, 5, 7, 9, 11, 13, 14, 16, 17, 18, 20
UPPERLID = [36, 20, 35, 52, 44, 51]
LOWERLID = [37, 53]

entries = []   # id, page, group, view, en, de, it, low, high

def S(id, page, group, view, en, de, it, low, high):
    entries.append((id, page, group, view, (en, de, it), low, high))

def body(id, en, de, it, low, high, group='shape', view='full'):
    S('body_' + id, 'body', group, view, en, de, it, low, high)

# the model leaves legs and arms thin when only the fat grows, so they get a share of their own
body('weight', 'Body weight', 'Gewicht', 'Peso', B(Fat=-1.3, Muscularity=-0.4), B(Fat=2.6, Thigh=8, Calf=4.5, Knee=2.5, Bicep=2.5, Forearm=1.5), group='build')
body('muscles', 'Muscles', 'Muskeln', 'Muscoli', B(Muscularity=-1.5), B(Muscularity=1.9), group='build')
body('height', 'Height', 'Größe', 'Altezza', B(Height=-15), B(Height=17), group='build')
body('posture', 'Posture', 'Haltung', 'Postura',
     {'joints': {'spine_02': [-5, 0, 0], 'spine_04': [-8, 0, 0], 'neck_01': [7, 0, 0], 'head': [5, 0, 0], 'clavicle_l': [0, 0, 7], 'clavicle_r': [0, 0, -7]}},
     {'joints': {'spine_02': [2, 0, 0], 'spine_04': [4, 0, 0], 'neck_01': [-3, 0, 0], 'head': [-2, 0, 0], 'clavicle_l': [0, 0, -4], 'clavicle_r': [0, 0, 4]}}, group='build')
body('shoulders', 'Shoulders', 'Schultern', 'Spalle', B(Across_Shoulder=-4), B(Across_Shoulder=7), group='torso', view='torso')
body('chest', 'Chest', 'Brust', 'Petto', B(Chest=-8), B(Chest=12), group='torso', view='torso')
body('waist', 'Waist', 'Taille', 'Vita', B(Waist=-6), B(Waist=14), group='torso', view='torso')
def swell(bone, up, rx, rz, depth): return {'bone': bone, 'offset': [0, 0, up], 'radius': [rx, rz], 'depth': depth}
# the measurements only widen the middle, the bump in front comes on top
body('belly', 'Belly', 'Bauch', 'Pancia', dict(B(High_Hip=-5, Waist=-2), swells=[swell('spine_02', -6, 10, 9, -0.6)]),
     dict(B(High_Hip=8, Waist=12), swells=[swell('spine_02', -6, 11, 10, 2.5)]), group='torso', view='side')
body('hips', 'Hips', 'Hüfte', 'Fianchi', B(Hip=-6, High_Hip=-3), B(Hip=10, High_Hip=6), group='torso', view='torso')
body('arms', 'Upper arms', 'Oberarme', 'Braccia', B(Bicep=-5, Elbow=-2), B(Bicep=9, Elbow=3), group='arms', view='torso')
body('forearms', 'Forearms', 'Unterarme', 'Avambracci', B(Forearm=-4, Wrist=-2), B(Forearm=6, Wrist=3), group='arms', view='torso')
body('arm_length', 'Arm length', 'Armlänge', 'Lunghezza braccia', B(Upper_Arm_Length=-2.5, Lower_Arm_Length=-2), B(Upper_Arm_Length=2.5, Lower_Arm_Length=2), group='arms')
body('hands', 'Hand size', 'Handgröße', 'Grandezza mani', {'grow': {'bones': ['hand_l', 'hand_r'], 'factor': 0.9}},
     {'grow': {'bones': ['hand_l', 'hand_r'], 'factor': 1.13}}, group='arms', view='hands')
body('thighs', 'Thighs', 'Oberschenkel', 'Cosce', B(Thigh=-7), B(Thigh=12), group='legs')
body('calves', 'Calves', 'Waden', 'Polpacci', B(Calf=-4.5, Knee=-2), B(Calf=7, Knee=3), group='legs')
body('legs', 'Leg length', 'Beinlänge', 'Lunghezza gambe', B(Inseam=-5), B(Inseam=5.5), group='legs')
body('feet', 'Foot size', 'Fußgröße', 'Grandezza piedi', {'grow': {'bones': ['foot_l', 'foot_r'], 'factor': 0.9}},
     {'grow': {'bones': ['foot_l', 'foot_r'], 'factor': 1.13}}, group='legs', view='feet')

# what age does to the body, driven by the age slider of the skin like the face
body('age', 'Age of the body', 'Alter des Körpers', 'Età del corpo', None,
     dict(B(Muscularity=-0.7, Fat=0.25, Waist=4, Bicep=-1.2, Thigh=-2, Calf=-1),
          joints={'spine_02': [-2.5, 0, 0], 'spine_04': [-4.5, 0, 0], 'neck_01': [4, 0, 0], 'head': [2, 0, 0], 'clavicle_l': [0, 0, 3], 'clavicle_r': [0, 0, -3]},
          swells=[swell('spine_01', 0, 11, 6, 1.6)]), group='build')

def face(group, id, en, de, it, low, high, view='face'):
    S('face_' + id, 'face', group, view, en, de, it, low, high)

face('head', 'head_width', 'Head width', 'Kopfbreite', 'Larghezza testa', F(G(TEMPLE, [-0.55, 0, 0])), F(G(TEMPLE, [0.75, 0, 0])))
face('head', 'head_height', 'Head height', 'Kopfhöhe', 'Altezza testa', F(G(TOP, [0, 0, -0.9])), F(G(TOP, [0, 0, 0.9])))
face('head', 'head_depth', 'Back of the head', 'Hinterkopf', 'Nuca', F(G(BACK, [0, 1.1, 0])), F(G(BACK, [0, -1.2, 0])), view='side')
face('head', 'length', 'Face length', 'Gesichtslänge', 'Lunghezza viso',
     F(G(CHIN, [0, 0, 0.6]), G(UNDERCHIN, [0, 0, 0.5]), G(MOUTH, [0, 0, 0.25])), F(G(CHIN, [0, 0, -0.75]), G(UNDERCHIN, [0, 0, -0.6]), G(MOUTH, [0, 0, -0.3])))
face('head', 'width', 'Face width', 'Gesichtsbreite', 'Larghezza viso',
     F(G(CHEEKBONE, [-0.3, 0, 0]), G(CHEEK, [-0.45, 0, 0]), G(JAW, [-0.45, 0, 0])), F(G(CHEEKBONE, [0.3, 0, 0]), G(CHEEK, [0.55, 0, 0]), G(JAW, [0.5, 0, 0])))
face('forehead', 'forehead_height', 'Forehead height', 'Stirnhöhe', 'Altezza fronte', F(G(FOREHEAD, [0, 0, -0.7])), F(G(FOREHEAD, [0, 0, 0.8])))
face('forehead', 'forehead_slope', 'Forehead slope', 'Stirnneigung', 'Inclinazione fronte', F(G(FOREHEAD, [0, -0.65, 0])), F(G(FOREHEAD, [0, 0.55, 0])), view='side')
face('forehead', 'forehead_round', 'Forehead curve', 'Stirnwölbung', 'Curva fronte', F(G(FOREHEAD, scale=-0.12)), F(G(FOREHEAD, scale=0.2)), view='side')
face('brows', 'brow_height', 'Brow height', 'Brauenhöhe', 'Altezza sopracciglia', F(G(BROW, [0, 0, -0.9])), F(G(BROW, [0, 0, 1.1])))
face('brows', 'brow_ridge', 'Brow ridge', 'Brauenwulst', 'Arcata sopraccigliare', F(G(BROW, [0, -0.4, 0])), F(G(BROW, [0, 0.45, 0])), view='side')
face('brows', 'brow_tilt', 'Brow tilt', 'Brauenneigung', 'Inclinazione sopracciglia', F(G(BROW, turn=[0, -4, 0])), F(G(BROW, turn=[0, 4, 0])))
face('brows', 'brow_spacing', 'Brow distance', 'Brauenabstand', 'Distanza sopracciglia', F(G(BROW, [-0.3, 0, 0])), F(G(BROW, [0.4, 0, 0])))
face('brows', 'brow_arch', 'Brow arch', 'Brauenbogen', 'Arco sopracciglia', F(L([26, 10], [0, 0, -0.25], symmetric=False)), F(L([26, 10], [0, 0, 0.35])))
face('eyes', 'eye_size', 'Eye size', 'Augengröße', 'Grandezza occhi', F(G(EYE, scale=-0.17)), F(G(EYE, scale=0.22)), view='eyes')
face('eyes', 'eye_spacing', 'Eye distance', 'Augenabstand', 'Distanza occhi', F(G(EYE, [-0.35, 0, 0])), F(G(EYE, [0.4, 0, 0])), view='eyes')
face('eyes', 'eye_height', 'Eye height', 'Augenhöhe', 'Altezza occhi', F(G(EYE, [0, 0, -0.4])), F(G(EYE, [0, 0, 0.4])), view='eyes')
face('eyes', 'eye_depth', 'Eye depth', 'Augentiefe', 'Profondità occhi', F(G(EYE, [0, 0.4, 0])), F(G(EYE, [0, -0.45, 0])), view='eyes')
face('eyes', 'eye_tilt', 'Eye tilt', 'Augenneigung', 'Inclinazione occhi', F(G(EYE, turn=[0, -3, 0])), F(G(EYE, turn=[0, 3.2, 0])), view='eyes')
face('eyes', 'eye_width', 'Eye width', 'Augenbreite', 'Larghezza occhi', F(L([18, 22], widen=-0.22)), F(L([18, 22], widen=0.28)), view='eyes')
face('eyes', 'eye_upper_lid', 'Upper lids', 'Oberlider', 'Palpebre superiori', F(L(UPPERLID, [0, 0, -0.13])), F(L(UPPERLID, [0, 0, 0.11])), view='eyes')
face('eyes', 'eye_lower_lid', 'Lower lids', 'Unterlider', 'Palpebre inferiori', F(L(LOWERLID, [0, 0, 0.09])), F(L(LOWERLID, [0, 0, -0.12])), view='eyes')
face('nose', 'nose_size', 'Nose size', 'Nasengröße', 'Grandezza naso', F(G(NOSE, scale=-0.11)), F(G(NOSE, scale=0.17)))
face('nose', 'nose_width', 'Nose width', 'Nasenbreite', 'Larghezza naso',
     F(L([45, 67], widen=-0.28), L([74, 70], widen=-0.2)), F(L([45, 67], widen=0.35), L([74, 70], widen=0.25)))
face('nose', 'nose_length', 'Nose length', 'Nasenlänge', 'Lunghezza naso',
     F(L([64, 65, 45, 67], [0, 0, 0.3])), F(L([64, 65, 45, 67], [0, 0, -0.38])), view='side')
face('nose', 'nose_height', 'Nose position', 'Nasenlage', 'Posizione naso', F(G(NOSE, [0, 0, -0.35])), F(G(NOSE, [0, 0, 0.4])))
face('nose', 'nose_bridge', 'Bridge height', 'Nasenrücken', 'Altezza dorso', F(L([6, 40, 57], [0, -0.3, 0])), F(L([6, 40, 57], [0, 0.3, 0])), view='side')
face('nose', 'nose_bridge_width', 'Bridge width', 'Nasenwurzelbreite', 'Larghezza dorso', F(L([40, 57], widen=-0.2)), F(L([40, 57], widen=0.28)))
face('nose', 'nose_tip', 'Tip forward', 'Nasenspitze', 'Punta naso', F(L([64], [0, -0.35, 0])), F(L([64], [0, 0.35, 0])), view='side')
face('nose', 'nose_tip_up', 'Tip up or down', 'Nasenspitze hoch', 'Punta su o giù',
     F(L([64], [0, 0, -0.32]), L([65], [0, 0, -0.12])), F(L([64], [0, 0, 0.32]), L([65], [0, 0, 0.18])), view='side')
face('nose', 'nose_nostrils', 'Nostrils', 'Nasenflügel', 'Narici', F(L([45, 67], [0, -0.07, 0.08], widen=-0.1)), F(L([45, 67], [0, 0.05, -0.12], widen=0.22)))
face('nose', 'nose_hump', 'Nose hump', 'Nasenhöcker', 'Gobba naso', F(L([74, 70], [0, -0.25, 0])), F(L([74, 70], [0, 0.4, 0.1])), view='side')
face('cheeks', 'cheekbone_width', 'Cheekbone width', 'Wangenknochenbreite', 'Larghezza zigomi', F(G(CHEEKBONE, [-0.45, 0, 0])), F(G(CHEEKBONE, [0.55, 0, 0])))
face('cheeks', 'cheekbone_height', 'Cheekbone height', 'Wangenknochenhöhe', 'Altezza zigomi', F(G(CHEEKBONE, [0, 0, -0.4])), F(G(CHEEKBONE, [0, 0, 0.4])))
face('cheeks', 'cheekbone_depth', 'Cheekbones', 'Wangenknochen', 'Zigomi', F(G(CHEEKBONE, [0, -0.45, 0])), F(G(CHEEKBONE, [0, 0.45, 0], scale=0.08)))
face('cheeks', 'cheeks', 'Cheeks', 'Wangen', 'Guance', F(G(CHEEK, [-0.4, -0.35, 0])), F(G(CHEEK, [0.45, 0.3, 0], scale=0.1)))
face('mouth', 'mouth_width', 'Mouth width', 'Mundbreite', 'Larghezza bocca', F(L([32, 48], widen=-0.4)), F(L([32, 48], widen=0.45)), view='mouth')
face('mouth', 'mouth_height', 'Mouth position', 'Mundlage', 'Posizione bocca', F(G(MOUTH, [0, 0, -0.4])), F(G(MOUTH, [0, 0, 0.35])), view='mouth')
face('mouth', 'mouth_depth', 'Mouth forward', 'Mund vor', 'Sporgenza bocca', F(G(MOUTH, [0, -0.35, 0])), F(G(MOUTH, [0, 0.35, 0])), view='mouth')
face('mouth', 'mouth_upper_lip', 'Upper lip', 'Oberlippe', 'Labbro superiore',
     F(L([5, 31, 47], [0, -0.1, -0.18])), F(L([5, 31, 47], [0, 0.14, 0.22])), view='mouth')
face('mouth', 'mouth_lower_lip', 'Lower lip', 'Unterlippe', 'Labbro inferiore',
     F(L([4, 9, 16], [0, -0.1, 0.2])), F(L([4, 9, 16], [0, 0.14, -0.22])), view='mouth')
face('mouth', 'mouth_corners', 'Mouth corners', 'Mundwinkel', 'Angoli bocca', F(L([32, 48], [0, 0, -0.48])), F(L([32, 48], [0, 0, 0.45])), view='mouth')
face('jaw', 'jaw_width', 'Jaw width', 'Kieferbreite', 'Larghezza mascella', F(G(JAW, [-0.65, 0, 0])), F(G(JAW, [0.8, 0, 0])))
face('jaw', 'jaw_height', 'Jaw corner height', 'Kieferwinkelhöhe', 'Altezza angolo mascella', F(G(JAW, [0, 0, -0.5])), F(G(JAW, [0, 0, 0.5])), view='side')
face('jaw', 'jaw_depth', 'Jaw corner depth', 'Kieferwinkellage', 'Posizione mascella', F(G(JAW, [0, -0.55, 0])), F(G(JAW, [0, 0.55, 0])), view='side')
face('chin', 'chin_height', 'Chin height', 'Kinnhöhe', 'Altezza mento', F(G(CHIN, [0, 0, 0.45])), F(G(CHIN, [0, 0, -0.6])))
face('chin', 'chin_depth', 'Chin forward', 'Kinn vor', 'Sporgenza mento', F(G(CHIN, [0, -0.7, 0])), F(G(CHIN, [0, 0.6, 0])), view='side')
face('chin', 'chin_width', 'Chin width', 'Kinnbreite', 'Larghezza mento', F(L([3, 30], widen=-0.4)), F(L([3, 30], widen=0.55)))
face('chin', 'chin_under', 'Under the chin', 'Unterkinn', 'Sottomento', F(G(UNDERCHIN, [0, 0, 0.45])), F(G(UNDERCHIN, [0, 0.3, -0.6], scale=0.1)), view='side')
face('ears', 'ear_size', 'Ear size', 'Ohrengröße', 'Grandezza orecchie', F(G(EAR, scale=-0.13)), F(G(EAR, scale=0.22)), view='side')
face('ears', 'ear_out', 'Ears sticking out', 'Abstehende Ohren', 'Orecchie a sventola', F(G(EAR, [-0.2, 0, 0], turn=[0, 0, -13])), F(G(EAR, [0.75, 0, 0], turn=[0, 0, 20])))
face('ears', 'ear_height', 'Ear height', 'Ohrenhöhe', 'Altezza orecchie', F(G(EAR, [0, 0, -1.4])), F(G(EAR, [0, 0, 1.3])), view='side')
face('neck', 'neck_width', 'Neck width', 'Halsbreite', 'Larghezza collo', B(Neck=-3.5, Neck_Base=-3.5), B(Neck=6, Neck_Base=6))
face('neck', 'neck_length', 'Neck length', 'Halslänge', 'Lunghezza collo', B(Neck_Length=-2), B(Neck_Length=2.5))

def side(s):
    return [G(5, [0, 0, 0.22 * s], symmetric=False), G(8, [0, 0, -0.14 * s], symmetric=False),
            G(NOSE, [0.11 * s, 0, 0]), G(MOUTH, turn=[0, 0.9 * s, 0]), G(JAW, [0.22 * s, 0, 0], symmetric=False),
            L([48], [0, 0, 0.09 * s], symmetric=False), G(12, [0, 0, 0.2 * s], symmetric=False)]
face('character', 'asymmetry', 'Asymmetry', 'Asymmetrie', 'Asimmetria', F(*side(-1)), F(*side(1)))
# the shapes of age; the slider of the skin agent (skin_age) drives this end
def C(depth, width, *line): return {'depth': depth, 'width': width, 'line': [list(p) for p in line]}
AGE = F(G(CHEEK, [-0.15, -0.3, -0.9]), G(CHEEKBONE, [0, 0, -0.2]), G(TEMPLE, [-0.25, 0, 0]), G(JAW, [0, 0, -0.7], scale=0.12),
        G(UNDERCHIN, [0, 0.2, -0.8], scale=0.15), G(EYE, [0, -0.35, 0]), G(BROW, [0, -0.1, -0.3]), L([32, 48], [0, 0, -0.14]),
        L(UPPERLID, [0, 0, -0.07]), L([5, 31, 47], [0, -0.04, -0.12]), L([4, 9, 16], [0, -0.03, 0.09]),
        G(NOSE, [0, 0, -0.2], scale=0.1), G(EAR, scale=0.18))
# the places are those of the painted wrinkles of the skin (tools/make_skin_art.py): side, down
AGE['creases'] = [
    C(0.22, 0.3, (2.0, 0.7), (2.75, 1.9), (3.15, 3.2), (3.3, 4.4)),            # nose to mouth
    C(-0.12, 0.5, (3.0, 0.9), (3.9, 2.4), (4.2, 3.8)),                         # the cheek hanging over it
    C(0.18, 0.3, (2.9, 4.3), (3.1, 5.4), (3.0, 6.6)),                          # mouth corner down
    C(-0.3, 0.9, (3.6, 6.0), (4.2, 6.4)),                                      # jowls
    C(0.14, 0.28, (1.6, -2.0), (2.8, -1.35), (4.0, -1.5), (4.7, -2.0)),        # under the eyes
    C(-0.07, 0.35, (2.0, -1.85), (3.2, -1.75), (4.2, -1.95)),                  # bags
    C(0.1, 0.16, (4.85, -2.9), (6.3, -3.7)),                                   # crow's feet
    C(0.1, 0.16, (4.85, -2.6), (6.3, -2.2)),
    C(0.08, 0.34, (0.0, -7.55), (2.3, -7.45), (4.6, -7.2)),                    # forehead
    C(0.08, 0.34, (0.0, -8.75), (2.0, -8.7), (4.0, -8.45)),
    C(0.09, 0.18, (0.55, -5.6), (0.75, -4.4), (0.85, -3.6)),                   # between the brows
    C(0.11, 0.25, (0.0, 12.4), (2.0, 12.2), (3.4, 11.7)),                      # neck
    C(0.1, 0.25, (0.0, 14.2), (2.2, 14.0), (3.6, 13.4)),
    C(-0.14, 0.35, (1.2, 10.4), (1.5, 12.5), (1.8, 14.6)),                     # neck cords
]
face('character', 'age', 'Age in the face', 'Alter im Gesicht', 'Età del viso', None, AGE)

# ---- face presets: each a mix of three of the plugin's, so that none of them is copied, plus a character
MEN = [('Bruce', 'Kelvin', 'Trey'), ('Victor', 'Omari', 'Mikel'), ('Lorenzo', 'Jorge', 'Dominic'), ('Walter', 'Orlando', 'Mateo'),
       ('Cameron', 'Isaiah', 'Bo'), ('Kelvin', 'Victor', 'Jorge'), ('Mateo', 'Bruce', 'Cameron'), ('Dominic', 'Trey', 'Walter'),
       ('Orlando', 'Lorenzo', 'Isaiah'), ('Mikel', 'Bo', 'Omari')]
WOMEN = [('Ada', 'Aoi', 'Etta'), ('Jelena', 'Grace', 'Zuri'), ('Vivian', 'Sook-ja', 'Sunita'), ('Celeste', 'Lani', 'Asha'),
         ('Aera', 'Tuya', 'Ada'), ('Sunita', 'Jelena', 'Grace'), ('Zuri', 'Celeste', 'Aoi'), ('Lani', 'Vivian', 'Etta'),
         ('Tuya', 'Asha', 'Jelena'), ('Grace', 'Aera', 'Celeste')]
LIPS_UP, LIPS_LOW, CORNERS, NOSTRILS, TIP = [5, 31, 47], [4, 9, 16], [32, 48], [45, 67], [64]
def characters():
    return [
        # round
        [G(CHEEK, [0.45, 0.3, 0], scale=0.12), G(CHIN, [0, -0.2, 0.55]), G(JAW, [0.35, 0, 0.2]), G(NOSE, scale=-0.1), G(TOP, [0, 0, -0.4])],
        # long and narrow
        [G(TEMPLE, [-0.55, 0, 0]), G(CHIN, [0, 0, -0.8]), G(UNDERCHIN, [0, 0, -0.5]), G(CHEEK, [-0.4, 0, 0]), G(FOREHEAD, [0, 0, 0.5]),
         L([64, 65, 45, 67], [0, 0, -0.3]), L(CORNERS, widen=-0.2)],
        # square
        [G(JAW, [0.75, 0, -0.35]), L([3, 30], widen=0.45), G(BROW, [0, 0.25, -0.3]), L(CORNERS, widen=0.3), G(FOREHEAD, [0, 0, -0.4])],
        # heart
        [G(CHEEKBONE, [0.45, 0.2, 0.2]), G(JAW, [-0.6, 0, 0]), L([3, 30], widen=-0.3), G(TEMPLE, [0.45, 0, 0]), G(CHIN, [0, 0, -0.3]),
         L(LIPS_UP, [0, 0.06, 0.1])],
        # soft, big eyes, small nose
        [G(EYE, scale=0.12), G(NOSE, scale=-0.11), L(TIP, [0, 0, 0.28]), L(LIPS_UP, [0, 0.12, 0.18]), L(LIPS_LOW, [0, 0.12, -0.2]), G(CHIN, [0, 0, 0.35])],
        # strong nose, narrow lips
        [G(NOSE, scale=0.14), L([6, 40, 57], [0, 0.3, 0]), L([74, 70], [0, 0.3, 0]), L(TIP, [0, 0.1, -0.2]), L(LIPS_UP, [0, -0.08, -0.12]),
         L(LIPS_LOW, [0, -0.08, 0.14])],
        # high cheekbones, slanted eyes
        [G(CHEEKBONE, [0.25, 0.4, 0.4]), G(CHEEK, [-0.45, -0.35, 0]), G(EYE, turn=[0, 3.2, 0]), L([26, 10], [0, 0, 0.25]), G(JAW, [-0.2, 0, 0])],
        # broad
        [L(NOSTRILS, widen=0.3), L([74, 70], widen=0.2), L(LIPS_UP, [0, 0.14, 0.18]), L(LIPS_LOW, [0, 0.12, -0.18]), G(EYE, [0.4, 0, 0]),
         G(CHEEKBONE, [0.4, 0, 0]), L(CORNERS, widen=0.25)],
        # delicate
        [G(EYE, [-0.3, 0, 0]), L(CORNERS, widen=-0.35), L(NOSTRILS, widen=-0.22), L([26, 10], [0, 0, 0.35]), G(TEMPLE, [-0.25, 0, 0]),
         G(CHEEKBONE, [-0.2, 0, 0]), L([3, 30], widen=-0.25), G(NOSE, [0, 0, 0.25])],
        # deep set, strong chin
        [G(EYE, [0, -0.4, 0]), G(BROW, [0, 0.4, -0.2]), G(CHIN, [0, 0.55, -0.2]), L(LIPS_UP, [0, -0.06, -0.1]), G(FOREHEAD, [0, -0.35, 0]),
         L(CORNERS, [0, 0, -0.08]), G(MOUTH, [0, 0, -0.2])],
    ]

def scaled(ops, factor):
    for op in ops:
        for key in ('move', 'turn'):
            if key in op:
                op[key] = [round(v * factor, 3) for v in op[key]]
        for key in ('scale', 'widen'):
            if key in op:
                op[key] = round(op[key] * factor, 3)
    return ops

def mix(names, shares, strength):
    return {'blend': {n: share for n, share in zip(names, shares)}, 'strength': strength}

def presets(names, shares, strength, character):
    return [dict(mix(n, shares, strength), face=pulled({'face': scaled(ops, character)})['face'])
            for n, ops in zip(names, characters())]

# The women are told as settings of the sliders, so that each can be tried out on a finished person before a bake.
# Age in the face brings its folds with it.
WOMEN_CHARACTERS = [
    # young and round
    dict(cheeks=0.8, width=0.45, chin_height=-0.5, nose_size=-0.5, eye_size=0.35, mouth_upper_lip=0.4, jaw_width=-0.15),
    # young and delicate
    dict(eye_size=0.6, nose_size=-0.6, nose_tip_up=0.5, jaw_width=-0.45, chin_width=-0.3, length=-0.45, mouth_width=-0.3),
    # old
    dict(age=0.75, cheeks=-0.25, nose_size=0.25, mouth_upper_lip=-0.35, eye_size=-0.2),
    # middle-aged and round
    dict(age=0.4, cheeks=0.65, width=0.45, jaw_width=0.25, chin_under=0.45, nose_width=0.25),
    # heart shaped
    dict(cheekbone_width=0.65, jaw_width=-0.55, chin_width=-0.45, forehead_height=0.35, mouth_lower_lip=0.3),
    # soft and long
    dict(length=0.5, nose_length=0.3, eye_tilt=0.45, mouth_lower_lip=0.45, cheeks=0.25, forehead_round=0.4),
    # strong
    dict(jaw_width=0.55, chin_width=0.4, chin_depth=0.25, cheekbone_depth=0.6, nose_bridge=0.35, brow_ridge=0.25),
    # middle-aged and narrow
    dict(age=0.35, width=-0.45, nose_hump=0.45, nose_length=0.25, cheekbone_height=0.45, mouth_upper_lip=-0.25),
    # broad and soft
    dict(width=0.45, nose_width=0.55, mouth_upper_lip=0.65, mouth_lower_lip=0.55, mouth_width=0.3, cheeks=0.45, eye_spacing=0.3),
    # old and round
    dict(age=0.65, cheeks=0.55, width=0.3, nose_width=0.3, chin_under=0.35, chin_height=-0.3),
]

def told(weights):
    """A face as settings of the sliders, face_ left out of their names"""
    by_id = {s['id']: s for s in sliders}
    ops, creases = [], []
    for name, weight in weights.items():
        end = by_id['face_' + name]['high' if weight > 0 else 'low']
        ops += scaled(json.loads(json.dumps(end['face'])), abs(weight))
        creases += [dict(c, depth=round(c['depth'] * abs(weight), 3)) for c in end.get('creases', [])]
    return dict(face=ops, creases=creases) if creases else dict(face=ops)

# the face model only follows a part of what a landmark is pulled, the lids least of all
def pulled(end):
    for op in (end or {}).get('face', []):
        if 'landmarks' in op:
            factor = 4 if op['landmarks'] in (UPPERLID, LOWERLID) else 3.5
            for key in ('move', 'widen'):
                if key in op:
                    op[key] = [round(v * factor, 3) for v in op[key]] if key == 'move' else round(op[key] * factor, 3)
    return end

SIDED = ('brows', 'eyes', 'cheeks', 'jaw', 'ears')

SHARED = [('torso', 2.5, ['body_weight', 'body_waist', 'body_belly', 'body_chest', 'body_hips']), ('nose', 2.2, []), ('eyes', 3.0, [])]

sliders = []
for id, page, group, view, labels, low, high in entries:
    low, high = pulled(low), pulled(high)
    s = {'id': id, 'label': labels[0], 'min': -1 if low else 0, 'max': 1, 'default': 0}
    if page == 'face' and (group in SIDED or id == 'face_mouth_corners'): s['sides'] = True
    if low: s['low'] = low
    s['high'] = high
    # sliders that pull at the same place share a limit: set all to their ends, and each counts for less
    for group, limit, members in SHARED:
        if id in members or (group == 'nose' and id.startswith('face_nose')) or (group == 'eyes' and id.startswith('face_eye')):
            s['shared'], s['sharedLimit'] = group, limit
    sliders.append(s)

def lines(items):
    return ',\n'.join('    ' + json.dumps(i, ensure_ascii=False) for i in items)

with open('game/Content/Python/shape.json', 'w', encoding='utf-8', newline='\n') as f:
    f.write('{\n  "sliders": [\n' + lines(sliders) + '\n  ],\n  "presets": {\n    "Man": '
            + json.dumps(presets(MEN, (0.45, 0.33, 0.22), 1.2, 0.5)) + ',\n    "Woman": '
            + json.dumps([dict(mix(n, (0.6, 0.25, 0.15), 1.1), **told(w)) for n, w in zip(WOMEN, WOMEN_CHARACTERS)]) + '\n  }\n}\n')

def label(t): return {'en': t[0], 'de': t[1], 'it': t[2]}
for wanted in ('body', 'face'):
    out = []
    if wanted == 'face':
        options = [{'id': 'none', 'label': label(('Own', 'Eigenes', 'Proprio'))}] + [
            {'id': f'p{i}', 'label': label((f'Face {i}', f'Gesicht {i}', f'Viso {i}'))} for i in range(1, 11)]
        out.append({'id': 'face_shape', 'kind': 'choice', 'page': 'face', 'group': 'preset', 'view': 'face', 'default': 'none',
                    'label': label(('Face', 'Gesicht', 'Viso')), 'options': options})
        out.append({'id': 'face_shape_b', 'kind': 'choice', 'page': 'face', 'group': 'preset', 'view': 'face', 'default': 'none',
                    'label': label(('Second face', 'Zweites Gesicht', 'Secondo viso')), 'options': options})
        out.append({'id': 'face_mix', 'kind': 'slider', 'page': 'face', 'group': 'preset', 'view': 'face', 'min': 0, 'max': 1, 'default': 0,
                    'label': label(('Blend of the two', 'Mischung', 'Miscela'))})
    for id, page, group, view, labels, low, high in entries:
        if page == wanted and id not in ('face_age', 'body_age'):
            out.append({'id': id, 'kind': 'slider', 'page': page, 'group': group, 'view': view, 'min': -1 if low else 0, 'max': 1,
                        'default': 0, 'label': label(labels)})
            if page == 'face' and (group in SIDED or id == 'face_mouth_corners'):
                out[-1]['sides'] = True
    with open(f'game/Content/Hoamat/Characters/Catalog/{wanted}.json', 'w', encoding='utf-8', newline='\n') as f:
        f.write('{\n  "entries": [\n' + lines(out) + '\n  ]\n}\n')
print(len(sliders), 'sliders', sum(e[1] == 'body' for e in entries), 'body')
