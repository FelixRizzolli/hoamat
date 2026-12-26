"""Turns an entry of vehicles.json into the values of the data asset. Plain Python without the editor.

Only what a vehicle needs has to be in the file: everything marked optional in docs/asset-guidelines.md
gets a value here that fits its size, its engine and its tyres.
"""
import json
import math
import os
import struct

# grip on dry asphalt, slip and slip angle with the best grip, grip on loose ground, rolling resistance
TYRES = dict(
    classic=(.95, .13, 9, 1.0, .014),
    road=(1.02, .11, 8, 1.0, .012),
    sport=(1.2, .10, 7, .92, .012),
    winter=(.94, .13, 9, 1.35, .014),
    offroad=(.88, .15, 10, 1.3, .017),
    agri=(.8, .16, 11, 1.45, .024),
    truck=(.78, .12, 8, 1.1, .009),
    trucksoft=(.72, .15, 10, 1.4, .014),        # coarse tread of an all-terrain truck
    moped=(.88, .13, 9, 1.0, .018),
    scooter=(.95, .13, 9, 1.0, .017),
)
# what is known about parts by the beginning of their name: does it open, mass in kg, hits in km/h that loosen it and tear it off
PARTS = dict(
    Door=('swings', 20, 26, 50), Bonnet=('swings', 14, 24, 58), Boot=('swings', 16, 24, 58), Board=('swings', 9, 20, 45),
    Body=('fixed', 3, 0, 999), Bumper=('hangs', 7, 16, 32), Mirror=('fixed', .8, 0, 15), Fender=('fixed', 6, 0, 36), Handlebar=('fixed', 3, 0, 60),
    Plates=('fixed', .3, 0, 25),
)


def axle(spec, share):
    x, y, z = spec['position']
    grip, slip, angle, loose, rolling = TYRES[spec.get('tyre', 'road')]
    return dict(
        Position=(x, 0 if spec.get('single') else y, z), Radius=spec['radius'], Width=spec['width'],
        Inertia=spec.get('inertia', 0), Frequency=spec['hz'], Damping=spec['damping'], Bump=spec['bump'],
        RollBar=0 if spec.get('single') else spec['rollbar'], RollCentre=spec.get('rollCentre', 5),
        Grip=spec.get('grip', grip), SideGrip=spec.get('sideGrip', .95), LoadLoss=spec.get('loadLoss', .12), RatedLoad=spec.get('ratedLoad', 0),
        PeakSlip=spec.get('peakSlip', slip), PeakAngle=spec.get('peakAngle', angle),
        Relaxation=spec.get('relaxation', round(.42 * spec['radius'], 1)), Rolling=spec.get('rolling', rolling),
        LooseGrip=spec.get('loose', loose), Brake=spec['brake'], Handbrake=spec['handbrake'], Steer=spec['steer'],
        DriveShare=share, SlipLimit=spec.get('lsd', 0), SlipPreload=spec.get('preload', 0),
        bCanLock=spec.get('lock', False))


def seats(v):
    """Driver and front passenger of a closed car when the file names no seats."""
    if 'seats' in v:
        return [dict(Position=tuple(s['at']), Yaw=s.get('yaw', 0), Exit=tuple(s['exit']),
                     Door=s.get('door', 'None'), bDriver=i == 0, bSaddle=s.get('saddle', False))
                for i, s in enumerate(v['seats'])]
    _, width, _ = v['chassis']['box']
    eye_x, eye_y, eye_z = v['camera']['eye']
    out = width / 2 + 55
    if v.get('kind', 'car') not in ('car', 'truck'):
        return [dict(Position=(v['camera']['eye'][0], 0, eye_z - 75), Yaw=0, Exit=(v['camera']['eye'][0], -out, 0),
                     Door='None' if v['kind'] in ('scooter', 'bicycle') else 'DoorFL', bDriver=True, bSaddle=False)]
    # the hip is under the eyes. Without a place beside the middle (camera on the bonnet) guess one.
    x, y, z = (eye_x - 14, abs(eye_y), eye_z - 70) if abs(eye_y) > 10 else (-10, .22 * width, 50)
    driver = 1 if eye_y > 10 else -1
    return [dict(Position=(x, side * y, z), Yaw=0, Exit=(x + 15, side * out, 0), Door='DoorFL' if side < 0 else 'DoorFR',
                 bDriver=side == driver, bSaddle=False) for side in (driver, -driver)]


def properties(key, v):
    """Everything except names, meshes and materials."""
    chassis, drive, camera, lean = v['chassis'], v['drive'], v['camera'], v.get('lean', {})
    # front to rear. Vehicles with more than two axles name the others as they like.
    wheels = sorted(v['wheels'].items(), key=lambda item: -item[1]['position'][0])
    # the driver can add the other axle: 50/50 and without a differential between them
    late = [name for name in ('front', 'rear') if drive.get(name + 'Axle') == 'switchable']
    switchable = bool(late)
    layout = 'all' if switchable else drive['layout']
    split = drive.get('split', .5)
    if isinstance(split, list):
        split = split[0] / sum(split)       # [front, rear]
    shares = dict(front=dict(front=1), rear=dict(rear=1), none={},
                  all=dict(front=split, rear=1 - split))[layout]
    length, width, height = chassis['box']
    scale = [math.sqrt(s) for s in chassis.get('inertia', (1, 1, 1))]
    gyration = chassis.get('gyration') or [round(k * s, 1) for k, s in
                                           zip((.35 * width, .30 * length, .31 * length), scale)]
    peak = max((torque for _, torque in drive['torque']), default=0)
    turbo = drive.get('turbo', 0)
    idle, up = drive['idleRpm'], drive['shiftUp']
    result = dict(
        Kind=v.get('kind', 'car'), BoxSize=tuple(chassis['box']), BoxCentre=tuple(chassis['centre']),
        Mass=chassis['mass'], CentreOfMass=tuple(chassis['centreOfMass']), Gyration=tuple(gyration),
        DragCoefficient=chassis['drag'],
        FrontalArea=chassis.get('area', round(.85e-4 * chassis['frontal'][0] * chassis['frontal'][1], 3)),
        Axles=[axle(spec, shares.get(name, 0)) for name, spec in wheels],
        TorqueCurve=[tuple(p) for p in drive['torque']], MaxRPM=drive['maxRpm'], IdleRPM=idle,
        EngineInertia=drive.get('engineInertia', round(.0011 * peak, 4)),
        EngineBrake=tuple(drive.get('engineBrake', (round(.1 * peak, 2), round(.3 * peak, 2)) if not turbo
                                    else (round(.06 * peak, 1), round(.17 * peak, 1)))),
        TurboLag=turbo, Gearbox=dict(manual='Manual', automatic='Automatic', stepless='Stepless')[drive.get('gearbox', 'manual')],
        GearRatios=list(drive['gears']), ReverseRatio=drive['reverse'], FinalRatio=drive['final'],
        Efficiency=drive.get('efficiency', .92 if drive['layout'] != 'all' or switchable else .88),
        ShiftUpRPM=up, ShiftDownRPM=drive['shiftDown'], ShiftTime=drive.get('shiftTime', .4),
        LaunchRPM=drive.get('launch', round(idle + .4 * (up - idle))), ClutchTorque=drive.get('clutch', 2 * peak),
        MaxPull=drive.get('maxPull', 0), SpeedLimitKmh=drive['speedLimit'], ReverseLimitKmh=drive.get('reverseLimit', 0),
        CentreSlipLimit=drive.get('centreLsd', 0), CentrePreload=drive.get('centrePreload', 0),
        bCanLockCentre=drive.get('centreLock', False), bPartTimeFourWheel=switchable,
        bHasABS=drive.get('abs', False), bHasTractionControl=drive.get('tc', False),
        MaxLean=lean.get('max', 0), StandLean=lean.get('stand', 0), Seats=seats(v),
        ChaseDistance=camera['distance'], ChaseHeight=camera['height'], DriverEye=tuple(camera['eye']))
    if 'crank' in v:
        result.update(CrankPivot=tuple(v['crank']['pivot']), PedalLPivot=tuple(v['crank']['pedalL']), PedalRPivot=tuple(v['crank']['pedalR']))
    if 'stand' in v:
        result.update(StandPivot=tuple(v['stand']['pivot']), StandAxis=tuple(v['stand']['axis']), StandAngle=v['stand']['angle'])
    for name, field in (('candela', 'HeadlampCandela'), ('kelvin', 'HeadlampKelvin'), ('height', 'HeadlampHeight')):
        if name in v.get('headlamps', {}):
            result[field] = v['headlamps'][name]
    if 'cabinLight' in v:
        result['CabinCandela'] = v['cabinLight']
    if v.get('kind') == 'truck' or 'brakeDelay' in drive:
        result['BrakeDelay'] = drive.get('brakeDelay', .5)
    for name, field in (('hitch', 'Hitch'), ('drawbar', 'Drawbar')):
        result['bHas' + field] = name in v
        if name in v:
            result[field] = tuple(v[name])
    if late == ['rear']:
        result['SwitchedAxle'] = 1
    if 'at' in drive:
        result['EnginePlace'] = tuple(drive['at'])
    if 'steer' in v:
        result.update(SteerPivot=tuple(v['steer']['pivot']), SteerRake=v['steer']['rake'])
    return result


def wheel_parts(v):
    """Names of the wheel meshes, in the order of the solver: left before right, front to rear."""
    names = []
    for name, spec in sorted(v['wheels'].items(), key=lambda item: -item[1]['position'][0]):
        letter = name[0].upper()
        names += ['Wheel' + letter] if spec.get('single') else [f'Wheel{letter}L', f'Wheel{letter}R']
    return names


def gltf(path):
    """The JSON part of a .glb"""
    with open(path, 'rb') as file:
        head = file.read(20)
        return json.loads(file.read(struct.unpack('<I', head[12:16])[0]))


def reslot(source, rules, target, faces=()):
    """Copy a .glb and give some triangles of it another material slot. Every rule names a mesh by its end and the
    slot "from" and "to", and picks triangles by "behind" (cm, everything further back), "above" and "below" (cm over the ground), "inner" (cm, nearer to the middle), "facing" (direction)
    and "touches" (a corner near this point: forward, right, up, reach in cm);
    "inside" (two corners of a box, all of the triangle must be in it) and "island" (forward, right, up, reach in cm: everything that hangs
    together with a corner near this point); all that are named must fit. To the slot "" means away with it.
    faces: what gauge_faces drew, added to the meshes."""
    with open(source, 'rb') as file:
        blob = file.read()
    length = struct.unpack('<I', blob[12:16])[0]
    j, data = json.loads(blob[20:20 + length]), bytearray(blob[28 + length:])
    kinds = {5121: 'B', 5123: 'H', 5125: 'I'}

    def rows(index, count):
        a = j['accessors'][index]
        view = j['bufferViews'][a['bufferView']]
        kind = '<' + ('f' if a['componentType'] == 5126 else kinds[a['componentType']]) * count
        start = view.get('byteOffset', 0) + a.get('byteOffset', 0)
        step = view.get('byteStride') or struct.calcsize(kind)
        return [struct.unpack_from(kind, data, start + i * step) for i in range(a['count'])]

    def store(numbers):
        data.extend(bytes(-len(data) % 4))
        j['bufferViews'].append(dict(buffer=0, byteOffset=len(data), byteLength=4 * len(numbers), target=34963))
        data.extend(struct.pack(f'<{len(numbers)}I', *numbers))
        j['accessors'].append(dict(bufferView=len(j['bufferViews']) - 1, componentType=5125, count=len(numbers), type='SCALAR'))
        return len(j['accessors']) - 1

    for rule in rules:
        slots = [m['name'] for m in j['materials']]
        if rule['to'] and rule['to'] not in slots:
            j['materials'].append(dict(j['materials'][slots.index(rule['from'])], name=rule['to']))
            slots.append(rule['to'])
        moved = 0
        for n in j['nodes']:
            if 'mesh' not in n or not n['name'].endswith(rule['mesh']):
                continue
            shift = n.get('translation', (0, 0, 0))
            primitives = j['meshes'][n['mesh']]['primitives']
            for primitive in list(primitives):
                if primitive['material'] != slots.index(rule['from']):
                    continue
                points = rows(primitive['attributes']['POSITION'], 3)
                corners = [row[0] for row in rows(primitive['indices'], 1)]
                stay, go = [], []
                whole = island(points, corners, [value / 100 for value in rule['island']], shift) if 'island' in rule else ()
                for i in range(0, len(corners), 3):
                    a, b, c = (points[k] for k in corners[i:i + 3])
                    hit = 'behind' not in rule or (a[0] + b[0] + c[0]) / 3 + shift[0] < rule['behind'] / 100
                    hit = hit and ('above' not in rule or (a[1] + b[1] + c[1]) / 3 + shift[1] > rule['above'] / 100)
                    hit = hit and ('below' not in rule or (a[1] + b[1] + c[1]) / 3 + shift[1] < rule['below'] / 100)
                    hit = hit and ('inner' not in rule or abs((a[2] + b[2] + c[2]) / 3 + shift[2]) < rule['inner'] / 100)
                    if hit and 'touches' in rule:
                        x, y, z, reach = (value / 100 for value in rule['touches'])
                        hit = any(math.dist([p + q for p, q in zip(corner, shift)], (x, z, y)) < reach for corner in (a, b, c))
                    if hit and 'inside' in rule:
                        hit = all(low <= (p[k] + shift[k]) * 100 <= high for p in (a, b, c) for k, low, high in zip((0, 2, 1), *rule['inside']))
                    hit = hit and ('island' not in rule or i in whole)
                    if hit and 'facing' in rule:
                        u, w = [q - p for p, q in zip(a, b)], [q - p for p, q in zip(a, c)]
                        cross = (u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0])
                        x, y, z = rule['facing']        # ours: forward, right, up. The file: forward, up, right
                        hit = cross[0] * x + cross[1] * z + cross[2] * y > .45 * math.hypot(*cross)
                    (go if hit else stay).extend(corners[i:i + 3])
                if not go:
                    continue
                moved += len(go) // 3
                if not rule['to']:
                    if stay:
                        primitive['indices'] = store(stay)
                    else:
                        primitives.remove(primitive)
                elif stay:
                    primitives.append(dict(primitive, indices=store(go), material=slots.index(rule['to'])))
                    primitive['indices'] = store(stay)
                else:
                    primitive['material'] = slots.index(rule['to'])
        if not moved:
            raise RuntimeError(f'{source}: no triangle for {rule}')
    for face in faces:
        n = next(n for n in j['nodes'] if 'mesh' in n and n['name'].endswith(face['mesh']))
        shift = n.get('translation', (0, 0, 0))
        if face['slot'] not in [m['name'] for m in j['materials']]:
            j['materials'].append(dict(name=face['slot'], pbrMetallicRoughness=dict(baseColorFactor=[.5, .5, .5, 1], roughnessFactor=.4, metallicFactor=0)))

        def put(rows, kind):
            data.extend(bytes(-len(data) % 4))
            j['bufferViews'].append(dict(buffer=0, byteOffset=len(data), byteLength=4 * sum(map(len, rows)), target=34962))
            data.extend(struct.pack(f'<{sum(map(len, rows))}f', *(value for row in rows for value in row)))
            j['accessors'].append(dict(bufferView=len(j['bufferViews']) - 1, componentType=5126, count=len(rows), type=kind,
                                       min=[min(c) for c in zip(*rows)], max=[max(c) for c in zip(*rows)]))
            return len(j['accessors']) - 1
        places = [[p[0] / 100 - shift[0], p[2] / 100 - shift[1], p[1] / 100 - shift[2]] for p in face['points']]
        x, y, z = face['normal']
        j['meshes'][n['mesh']]['primitives'].append(dict(
            attributes=dict(POSITION=put(places, 'VEC3'), NORMAL=put([[x, z, y]] * len(places), 'VEC3'), TEXCOORD_0=put(face['uv'], 'VEC2')),
            indices=store(face['corners']), material=[m['name'] for m in j['materials']].index(face['slot'])))
    data.extend(bytes(-len(data) % 4))
    j['buffers'][0]['byteLength'] = len(data)
    text = json.dumps(j, separators=(',', ':')).encode()
    text += b' ' * (-len(text) % 4)
    os.makedirs(os.path.dirname(target), exist_ok=True)
    with open(target, 'wb') as file:
        file.write(struct.pack('<4sIIII', b'glTF', 2, 28 + len(text) + len(data), len(text), 0x4E4F534A))
        file.write(text)
        file.write(struct.pack('<II', len(data), 0x004E4942))
        file.write(data)
    return target


def island(points, corners, near, shift):
    """Numbers of the first corners of all triangles that hang together with a corner near this point (forward, right, up, reach in m)"""
    key = [tuple(round(value, 5) for value in p) for p in points]
    x, y, z, reach = near
    owners = {}
    for i in range(0, len(corners), 3):
        for k in corners[i:i + 3]:
            owners.setdefault(key[k], []).append(i)
    found, todo = set(), [k for k in owners if math.dist([p + q for p, q in zip(k, shift)], (x, z, y)) < reach]
    seen = set(todo)
    while todo:
        for i in owners[todo.pop()]:
            if i not in found:
                found.add(i)
                for k in corners[i:i + 3]:
                    if key[k] not in seen:
                        seen.add(key[k])
                        todo.append(key[k])
    return found


# a cell of the figures that tools/vehicles/digits.py draws, for a figure of height 1
FIGURE_CELL, FIGURE_FIELD = .625, 1.25


def gauge_faces(v):
    """The areas on which figures and arcs of digital instruments are drawn, for reslot. Lengths in cm.

    figures: "at" (middle), "up" (direction on the screen), "height" of a figure, "cells". arc: "pivot", "up", "radius" (inner, outer), "from" and "to" (degrees, clockwise from up).
    """
    faces = []
    for slot, spec in v.get('gauges', {}).items():
        if 'cells' not in spec and 'radius' not in spec:
            continue
        length = math.hypot(*spec['up'])
        up = [value / length for value in spec['up']]
        normal = (-up[2], 0, up[0])         # to the driver; the right hand side stays level
        at = lambda middle, right, high: [middle[0] + up[0] * high, middle[1] + right, middle[2] + up[2] * high]
        if 'cells' in spec:
            wide, high = spec['height'] * FIGURE_CELL * spec['cells'] / 2, spec['height'] * FIGURE_FIELD / 2
            points = [at(spec['at'], x * wide, y * high) for x, y in ((-1, 1), (1, 1), (1, -1), (-1, -1))]
            uv, corners = [[0, 0], [1, 0], [1, 1], [0, 1]], [0, 2, 1, 0, 3, 2]
        else:
            points, uv, corners = [], [], []
            steps = max(2, round((spec['to'] - spec['from']) / 3))
            for i in range(steps + 1):
                angle = math.radians(spec['from'] + (spec['to'] - spec['from']) * i / steps)
                for k, radius in enumerate(spec['radius']):
                    points.append(at(spec['pivot'], radius * math.sin(angle), radius * math.cos(angle)))
                    uv.append([i / steps, 1 - k])
                if i:
                    a = 2 * i
                    corners += [a - 2, a, a - 1, a - 1, a, a + 1]
        faces.append(dict(mesh=spec.get('mesh', 'Interior'), slot=slot, points=points, normal=normal, uv=uv, corners=corners))
    return faces


# Places of Nanite meshes are rounded to 2^-10 cm. The usual choice of the engine is up to 0.6 mm and eats figures, badges and mirrors.
NANITE_PRECISION = 10


def slot_triangles(path):
    """Triangles in the file: {mesh in small letters: {slot: number}}"""
    j = gltf(path)
    found = {}
    for mesh in j['meshes']:
        slots = found.setdefault(mesh['name'].lower(), {})
        for p in mesh['primitives']:
            name = j['materials'][p['material']]['name']
            slots[name] = slots.get(name, 0) + j['accessors'][p['indices']]['count'] // 3
    return found


class Outline:
    """What the file says about its meshes: origin of every object and the middle of its points, cm"""

    def __init__(self, path):
        j = gltf(path)
        self.origin, self.middle = {}, {}
        turn = lambda p: (p[0] * 100, p[2] * 100, p[1] * 100)

        def visit(index, shift):
            n = j['nodes'][index]
            shift = [a + b for a, b in zip(shift, n.get('translation', (0, 0, 0)))]
            if 'mesh' in n:
                mesh = j['meshes'][n['mesh']]
                boxes = [j['accessors'][p['attributes']['POSITION']] for p in mesh['primitives']]
                low, high = ([pick(b[end][k] for b in boxes) for k in range(3)] for pick, end in ((min, 'min'), (max, 'max')))
                for name in {n.get('name', ''), mesh.get('name', '')}:
                    self.origin[name.lower()] = turn(shift)
                    self.middle[name.lower()] = turn([(a + b) / 2 for a, b in zip(low, high)])
            for child in n.get('children', ()):
                visit(child, shift)

        for root in j['scenes'][j.get('scene', 0)]['nodes']:
            visit(root, (0, 0, 0))
        # plain colours by material name, for slots the game has no material for
        self.colours, self.grain = {}, {}
        for m in j.get('materials', ()):
            pbr = m.get('pbrMetallicRoughness', {})
            plain = not ({'baseColorTexture', 'metallicRoughnessTexture'} & set(pbr)) and 'normalTexture' not in m \
                and 'emissiveTexture' not in m and not any(m.get('emissiveFactor', ())) and m.get('alphaMode', 'OPAQUE') == 'OPAQUE'
            looks = (pbr.get('baseColorFactor', (1, 1, 1, 1))[:3], pbr.get('roughnessFactor', 1), pbr.get('metallicFactor', 1),
                     m.get('extensions', {}).get('KHR_materials_clearcoat', {}).get('clearcoatFactor', 0) > .05)
            if plain:
                self.colours[m['name']] = looks
            elif 'normalTexture' in m and not {'baseColorTexture', 'metallicRoughnessTexture'} & set(pbr):
                # leather, cloth: a plain colour with a normal map
                image = j['images'][j['textures'][m['normalTexture']['index']]['source']]
                self.grain[m['name']] = (*looks[:3], image.get('name', ''), m['normalTexture'].get('scale', 1))


def name_start(names):
    """SM_Golf for SM_GolfBody, SM_GolfDoorFL ..."""
    bodies = [name for name in names if name.endswith('Body')]
    if len(bodies) != 1:
        raise RuntimeError(f'need one mesh with a name that ends in Body, found {sorted(names)}')
    return bodies[0][:-4]


def sort_parts(v, meshes):
    """Meshes of the vehicle itself (None if there is none), and the names of all others: parts of their own.
    <Part>Glass and <Part>Badges belong to their part."""
    wheels = wheel_parts(v)
    missing = [name for name in ['Body'] + wheels if name not in meshes]
    if missing:
        raise RuntimeError(f'meshes are missing: {missing}, found {sorted(meshes)}')
    names = ['Body', 'Glass', 'Interior', 'Badges', 'Steer'] + wheels
    parts = []
    for name in sorted(set(meshes) - set(names)):
        whole = next((name[:-len(end)] for end in ('Glass', 'Badges') if name.endswith(end)), None)
        if not whole or whole not in meshes or whole in names:
            parts.append(name)
    return {name: meshes.get(name) for name in names}, parts


def skin_hides(skin, name):
    """* at the start stands for any beginning."""
    return any(name.endswith(h[1:]) if h.startswith('*') else name == h for h in skin.get('hide', ()))


def extras(v, own):
    """Number plates (<Part>Plates, their letters <Part>PlateText) and meshes that only some skins show, which sit on another part: name -> that part."""
    found = {name: name[:-len(end)] for name in own for end in ('Plates', 'PlateText') if name.endswith(end) and name[:-len(end)] in own}
    for name in own:
        if any(skin_hides(skin, name) for skin in v.get('skins', {}).values()):
            whole = max((o for o in own if o != name and name.startswith(o)), key=len, default=None)
            if whole:
                found[name] = whole
    return found


def described_parts(v, repository):
    """"parts" of the vehicle, or parts.json in the folder of its model scripts, pipeline/vehicles/<model>."""
    if 'parts' in v:
        return v['parts']
    path = os.path.join(repository, 'pipeline/vehicles', os.path.basename(os.path.dirname(v.get('model') or '')), 'parts.json')
    if v.get('model') and os.path.exists(path):
        return json.load(open(path, encoding='utf-8'))['parts']
    return {}


def hinge(name, middle, at_front):
    """Axis and angle of a part that swings, from where its middle lies beside the hinge."""
    x, y, z = middle
    if name.startswith('Door'):
        # opens to the outside, whether the hinge is in front or behind
        way = 1 if name.endswith('L') else -1
        return (0, 0, way if x < 0 else -way), 65
    if name.startswith('Board'):
        return (1 if name.endswith('L') else -1, 0, 0), 95      # side of a load bed, falls to the outside
    if name.startswith('Boot'):
        if abs(y) > abs(z):
            return (0, 0, 1 if y > 0 else -1), 80               # hinged at the side
        if z > abs(x):
            return (0, -1, 0), 95                               # back of a load bed, falls to the back
        return (0, 1 if z < 0 or x < 0 else -1, 0), 75
    if z > abs(x):
        return (0, 1 if at_front else -1, 0), 80                # lid that stands and falls away from the car
    return (0, -1 if x > 0 else 1, 0), 60


def part(v, name, pivot, middle, own):
    """Values of one part, and whether anything is known about it. own: its entry under "parts"."""
    kind, mass, loose, lost = next((values for start, values in PARTS.items() if name.startswith(start)), ('fixed', 8, 0, 40))
    known = bool(own) or any(name.startswith(start) for start in PARTS)
    axis, angle = (0, 0, 1), 0
    if kind == 'swings':
        axis, angle = hinge(name, middle, pivot[0] > 0)
    elif kind == 'hangs':
        axis, angle = (1, 0, 0), 9
    on = own.get('on')
    if on is None and v.get('steer') and name.startswith(('Handlebar', 'Mirror') if v['kind'] in ('scooter', 'bicycle') else 'Handlebar'):
        on = 'Steer'
    if on is None and (name in ('Crank', 'PedalL', 'PedalR') and 'crank' in v or name == 'Stand' and 'stand' in v):
        on = name
    if on is None and name.startswith('FenderF'):
        # a mudguard of its own over the wheel turns with it, one of the body does not
        front = max(v['wheels'].values(), key=lambda w: w['position'][0])
        if math.dist((pivot[0], pivot[2]), (front['position'][0], front['position'][2])) < 6:
            on = 'Wheel' + name[6:]
    return dict(
        Name=name, Pivot=tuple(pivot), Axis=tuple(own.get('axis', axis)), OpenAngle=0 if 'slide' in own else own.get('open', angle),
        Slide=tuple(own.get('slide', (0, 0, 0))), On=on or 'None', bHangs=own.get('hangs', kind == 'hangs'),
        LooseFrom=own.get('loose', loose or lost), LostFrom=own.get('lost', lost), Mass=own.get('mass', mass)), known


def sentence(look):
    how = 'fixed' if not look['OpenAngle'] and not any(look['Slide']) else \
        f'slides {look["Slide"]}' if any(look['Slide']) else f'{"hangs" if look["bHangs"] else "opens"} {look["OpenAngle"]} around {look["Axis"]}'
    on = f', on {look["On"]}' if look['On'] != 'None' else ''
    return f'{look["Name"]}: hinge {tuple(round(p) for p in look["Pivot"])}, {how}{on}, {look["Mass"]} kg, comes off at {look["LostFrom"]} km/h'
