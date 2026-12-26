"""Models the garments of one person. Run by Blender:

    blender -b --python tools/clothes/make.py -- <Man_body.json> <Man_clothes.json> [garment keys ...]

Next to the result, a folder "textures" gets the fabric and garment textures.

Several Blenders share the work, and what was made before is taken from a folder "cache": a garment is made
again only when the body, its settings or the code it uses have changed. HOAMAT_CLOTHES_CACHE names another
folder for that, HOAMAT_CLOTHES_JOBS the number of Blenders.
"""

import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

sys.path.insert(0, str(Path(__file__).parent))

import accessories  # noqa: E402
import backpack  # noqa: E402
import detail  # noqa: E402
import extras  # noqa: E402
import garments  # noqa: E402
import shape  # noqa: E402
import shoes  # noqa: E402
import tracht  # noqa: E402
import textures  # noqa: E402
from body import Body, unit, vertex_normals  # noqa: E402


def occlusion(points, normals, trees):
    """How open a point is, 0 to 1: a few short rays into the half space above it"""
    random = np.random.default_rng(4)
    directions = unit(random.standard_normal((14, 3)))
    out = np.ones(len(points))
    for i, (p, n) in enumerate(zip(points, normals)):
        blocked = 0.0
        origin = Vector(p + n * 0.12)
        for d in directions:
            if d @ n < 0:
                d = -d
            d = unit(d + n * 0.6)
            for tree in trees:
                hit = tree.ray_cast(origin, Vector(d), 7.0)
                # hits close by are patches and facings lying on the point, not shade
                if hit[0] is not None and hit[3] > 0.7:
                    blocked += 1 - hit[3] / 7.0
                    break
        out[i] = 1 - blocked / len(directions)
    return np.clip(out * 1.15, 0, 1)


def covered(points, normals, tree, reach=7.0, below=0.25):
    out = np.zeros(len(points), bool)
    for i, (p, n) in enumerate(zip(points, normals)):
        hit = tree.ray_cast(Vector(p - n * below), Vector(n), reach)
        out[i] = hit[0] is not None
    return out


def erode(mask, triangles, rings):
    for _ in range(rings):
        outside = ~mask[triangles].all(1)
        mask = mask.copy()
        mask[np.unique(triangles[outside])] = False
    return mask


def joined(garment):
    """All points and triangles of a garment"""
    points, triangles, base = [], [], 0
    for piece in garment.pieces:
        points.append(piece.cloth.points)
        triangles.append(piece.cloth.triangles + base)
        base += len(piece.cloth.points)
    return np.concatenate(points), np.concatenate(triangles)


def flat(values, digits=4):
    return [round(float(v), digits) for v in np.asarray(values).ravel()]


def export(body, garment, uv1):
    names = []
    for piece in garment.pieces:
        if piece.material not in names:
            names.append(piece.material)
    points, triangles = joined(garment)
    normals = np.concatenate([p.cloth.normals() for p in garment.pieces])
    ao = occlusion(points, normals, [BVHTree.FromPolygons(points.tolist(), triangles.tolist()), body.tree])
    ground = np.clip((22 - points[:, 2]) / 20, 0, 1)
    anchors = []
    groups, weights = [], []
    corners, index, out_triangles = [], {}, []
    base = 0
    for i, piece in enumerate(garment.pieces):
        for anchor in piece.cloth.anchors:
            anchors.append([x for v, w in anchor.items() for x in (int(v), round(float(w), 4))])
        material = names.index(piece.material)
        count = len(piece.cloth.points)
        groups += [piece.group] * count
        weights += [1.0] * count if piece.hold is None else flat(piece.hold(piece.cloth.points), 3)
        for t, triangle in enumerate(piece.cloth.triangles):
            three = []
            for k, v in enumerate(triangle):
                v = int(v) + base
                key = (v, round(float(piece.uv[t][k][0]), 3), round(float(piece.uv[t][k][1]), 3),
                       round(float(uv1[i][t][k][0]), 4), round(float(uv1[i][t][k][1]), 4))
                if key not in index:
                    index[key] = len(index)
                    corners += [v] + flat(normals[v]) + list(key[1:]) + [0.0, round(float(ao[v]), 3), round(float(ground[v]), 3), 1.0]
                three.append(index[key])
            # the editor winds triangles the other way round
            if body.flipped:
                three.reverse()
            out_triangles += three + [material]
        base += len(piece.cloth.points)
    out = {'materials': names, 'verts': flat(points), 'anchors': anchors, 'corners': corners, 'tris': out_triangles}
    if garment.loose is not None:
        out.update(loose=flat(garment.loose(points), 3), sigma=garment.sigma, calm_from=garment.calm_from)
    if any(g >= 0 for g in groups):
        out.update(groups=groups, weights=weights)
    return out


def report_stretch(key, garment):
    """How evenly the fabric lies on the large pieces"""
    pieces = [p for p in garment.pieces if any(n in ('front', 'back', 'arm_l', 'arm_r') for n in p.panel[:1])
              or len(p.cloth.triangles) > 2000]
    if not pieces:
        return ''
    values, scales = zip(*(shape.stretch(p.cloth, p.uv) for p in pieces))
    values, scales = np.concatenate(values), np.concatenate(scales)
    return (f'CLOTHES stretch {key}: median {np.median(values):.2f}, 95% below {np.percentile(values, 95):.2f}, '
            f'over 1.3 on {np.mean(values > 1.3) * 100:.1f}% of triangles, texel size {np.percentile(scales, 5):.2f} to '
            f'{np.percentile(scales, 95):.2f}')


def load_entries(person):
    """The garments of one person in order, with the values of the one they are like"""
    here = Path(__file__).parent
    definitions = json.loads((here / 'clothes.json').read_text())
    entries = definitions['garments'] + json.loads((here / 'accessories.json').read_text())['garments']
    by_key = {f"{e['slot']}_{e['id']}": e for e in entries}
    # "like": a variant of another garment, with a few values changed
    for entry in entries:
        if 'like' in entry:
            base = by_key[entry['like']]
            changed = dict(entry, shape=dict(base.get('shape', {}), **entry.get('shape', {})))
            entry.clear()
            entry.update(dict(base, **changed))
    return definitions, {key: entry for key, entry in by_key.items() if person in entry.get('for', [person])}, by_key


KINDS = dict(garments.KINDS, **extras.KINDS, **tracht.KINDS, **accessories.KINDS, **backpack.KINDS, shoes=shoes.shoes)


def spec_of(entry, by_key, person):
    spec = dict(entry.get('shape', {}), **entry.get('people', {}).get(person, {}))
    if entry['kind'] == 'braces':
        shirt = by_key['shirt_checked']
        spec['shirt'] = dict(shirt['shape'], **shirt.get('people', {}).get(person, {}))
    return spec


def sources(module, found=None):
    """The own files a module needs, itself included"""
    found = {} if found is None else found
    file = Path(__file__).parent / f'{module}.py'
    if module not in found and file.exists():
        found[module] = file.read_bytes().replace(b'\r\n', b'\n')
        for name in re.findall(rb'^(?:from|import) (\w+)', found[module], re.M):
            sources(name.decode(), found)
    return found


def digest(*parts):
    out = hashlib.sha1()
    for part in parts:
        out.update(part if isinstance(part, bytes) else json.dumps(part, sort_keys=True).encode())
        out.update(b'|')
    return out.hexdigest()[:20]


def stamps(body_file, person, entries, by_key):
    """One name per garment that changes with everything the garment is made from"""
    body = Path(body_file).read_bytes()
    own = {module: digest(*(code for _, code in sorted(sources(module).items()))) for module in
           {KINDS[e['kind']].__module__ for e in entries.values()} | {'make', 'detail'}}
    return {key: digest(body, person, key, entry, spec_of(entry, by_key, person), own['detail'],
                        own['make'], own[KINDS[entry['kind']].__module__]) for key, entry in entries.items()}


def write_whole(file, write):
    """Another Blender never sees half a file"""
    part = file.with_name(f'{os.getpid()}_{file.name}')
    write(part)
    os.replace(part, file)


def make_garment(body, person, key, entry, by_key, place):
    """Models one garment and keeps the result, its pictures and what the others need to know of it"""
    began = time.time()
    said = []
    garment = KINDS[entry['kind']](body, spec_of(entry, by_key, person))
    trees = [shape.tree_of(piece.cloth) for piece in garment.pieces]
    stretch = report_stretch(key, garment)
    if stretch:
        said.append(stretch)
    detail.SIZE = entry.get('texture', 1024)
    shutil.rmtree(place, ignore_errors=True)
    (place / 'pictures').mkdir(parents=True)
    uv1 = detail.paint(garment, entry.get('stitch', {}), trees, place / 'pictures', f'{person}_{key}')
    # the edges get their thickness after painting, which works on the flat panels
    for i, piece in enumerate(garment.pieces):
        if piece.rim:
            shape.edge_rows(piece, piece.rim, piece.thickness, uv1[i], lambda extra, k=i: uv1.__setitem__(k, extra))
    data = export(body, garment, uv1)
    data.update(key=key, slot=entry['slot'], id=entry['id'], layer=entry['layer'], lift=garment.lift,
                hat=garment.hat or 'None', looks=entry['materials'], detail=f'{person}_{key}')
    points, triangles = joined(garment)
    np.savez(place / 'cloth.npz', points=points, triangles=triangles,
             normals=np.concatenate([p.cloth.normals() for p in garment.pieces]),
             over=np.concatenate([np.full(len(p.cloth.points), p.over) for p in garment.pieces]),
             # a collar stays whole: half of it drawn in would leave a saw edge
             collar=np.concatenate([np.full(len(p.cloth.points), p.panel[0] == 'collar') for p in garment.pieces]))
    said.append(f"CLOTHES {person} {key}: {len(data['verts']) // 3} vertices, {len(data['tris']) // 4} triangles, "
                f"{time.time() - began:.0f} s")
    (place / 'said.txt').write_text('\n'.join(said))
    # written last: a garment with this file is complete
    write_whole(place / 'garment.json', lambda file: file.write_text(json.dumps(data, separators=(',', ':'))))


def under(body, cloths, names, key, entries, file):
    """What one garment hides: the skin below it, and what is worn below it is drawn towards the skin"""
    known = json.loads(file.read_text()) if file.exists() else {}
    if not entries[key].get('hides', True):
        return
    points, triangles = cloths(key)['points'], cloths(key)['triangles']
    tree = None
    before = len(known)
    if 'skin' not in known:
        tree = BVHTree.FromPolygons(points.tolist(), triangles.tolist())
        near = np.where(((body.points >= points.min(0) - 7) & (body.points <= points.max(0) + 7)).all(1))[0]
        mask = np.zeros(len(body.points), bool)
        mask[near] = covered(body.points[near], body.normals[near], tree)
        chosen = np.where(erode(mask, body.triangles, 2))[0]
        room = body.room(body.points[chosen], -body.normals[chosen], 6)
        delta = -body.normals[chosen] * np.minimum(1.2, room * 0.4)[:, None]
        known['skin'] = [x for v, d in zip(chosen, delta) for x in [int(v)] + flat(d, 3)]
    for other, entry in entries.items():
        if entry['layer'] >= entries[key]['layer'] or names[other] in known:
            continue
        tree = tree or BVHTree.FromPolygons(points.tolist(), triangles.tolist())
        inner = cloths(other)
        p = inner['points']
        # seen from the body, so that cords and loops count too
        outward = body.heights(p)[1]
        mask = erode(covered(p, outward, tree, below=3.0), inner['triangles'], 1)
        chosen = np.where(mask & ~inner['collar'])[0]
        found = []
        if len(chosen):
            height, outward = body.heights(p[chosen])
            delta = -outward * np.clip(height + 0.5, 0, 3.0)[:, None]
            found = [x for v, d in zip(chosen, delta) for x in [int(v)] + flat(d, 3)]
        known[names[other]] = found
    if len(known) != before:
        write_whole(file, lambda part: part.write_text(json.dumps(known, separators=(',', ':'))))


def share(task, keys, arguments, claims):
    """Lets several Blenders work on the keys, each takes the next free one"""
    count = min(len(keys), int(os.environ.get('HOAMAT_CLOTHES_JOBS') or max(1, min(8, (os.cpu_count() or 2) // 2))))
    if not count:
        return
    folder = claims / f'{os.getpid()}_{task}'
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)
    # the numbers library would start one thread per core in every Blender
    environment = dict(os.environ, OPENBLAS_NUM_THREADS='2', OMP_NUM_THREADS='2')
    command = [bpy.app.binary_path, '-b', '--factory-startup', '--python-exit-code', '1', '--python', __file__, '--',
               f'--{task}', str(folder), *arguments, *keys]
    logs = [open(folder / f'{index}.log', 'w+', encoding='utf-8', errors='replace') for index in range(count)]
    running = [subprocess.Popen(command, env=environment, stdout=log, stderr=subprocess.STDOUT) for log in logs]
    failed = [index for index, one in enumerate(running) if one.wait()]
    for log in logs:
        log.seek(0)
    text = logs[failed[0]].read()[-4000:] if failed else ''
    for log in logs:
        log.close()
    if failed:
        raise RuntimeError(f'{task} failed:\n{text}')
    shutil.rmtree(folder, ignore_errors=True)


def claimed(folder, keys):
    for key in keys:
        try:
            os.close(os.open(Path(folder) / f'{key}.taken', os.O_CREAT | os.O_EXCL))
        except FileExistsError:
            continue
        yield key


def cloth_reader(cache, names):
    kept = {}

    def read(key):
        if key not in kept:
            with np.load(cache / names[key] / 'cloth.npz') as file:
                kept[key] = {name: file[name] for name in file.files}
        return kept[key]
    return read


def prune(cache, days=5):
    """Throws away what no run has used for some days"""
    for old in cache.iterdir():
        if time.time() - old.stat().st_mtime > days * 86400:
            shutil.rmtree(old, ignore_errors=True) if old.is_dir() else old.unlink(missing_ok=True)


def main(*arguments):
    task = folder = None
    if arguments[0] in ('--model', '--cover'):
        task, folder, *arguments = arguments
    body_file, out_file, *only = arguments
    start = time.time()
    out_file = Path(out_file)
    person = out_file.name.split('_')[0]
    definitions, entries, by_key = load_entries(person)
    names = stamps(body_file, person, entries, by_key)
    cache = Path(os.environ.get('HOAMAT_CLOTHES_CACHE') or out_file.parent / 'cache')
    cache.mkdir(parents=True, exist_ok=True)
    cloths = cloth_reader(cache, names)
    if task:
        body = Body(body_file)
        for key in claimed(folder, only):
            if task == '--model':
                make_garment(body, person, key, entries[key], by_key, cache / names[key])
            else:
                under(body, cloths, names, key, entries, cache / f'{names[key]}.hide.json')
        return

    if only:
        entries = {key: entry for key, entry in entries.items() if key in only}
    textures.write(out_file.parent / 'textures', definitions['fabrics'])
    missing = [key for key in entries if not (cache / names[key] / 'garment.json').exists()]
    share('model', missing, [body_file, str(out_file)], cache / 'claims')
    print(f'CLOTHES {person}: {len(missing)} of {len(entries)} garments made, the others were there, {time.time() - start:.0f} s')
    for key in entries:
        place = cache / names[key]
        os.utime(place)
        for picture in (place / 'pictures').iterdir():
            shutil.copyfile(picture, out_file.parent / 'textures' / picture.name)
        if key in missing:
            print((place / 'said.txt').read_text())

    hide = {}
    # shirts that can be worn inside the trousers
    body = Body(body_file)
    for key, entry in entries.items():
        if not entry.get('tuck'):
            continue
        points = cloths(key)['points']
        moved = garments.tucked(body, points, cloths(key)['over'])
        chosen = np.where(np.linalg.norm(moved - points, axis=1) > 0.02)[0]
        hide.setdefault('tuck', {})[key] = [x for v in chosen for x in [int(v)] + flat(moved[v] - points[v], 3)]

    def lacking(key):
        file = cache / f'{names[key]}.hide.json'
        known = json.loads(file.read_text()) if file.exists() else {}
        below = [names[other] for other, entry in entries.items() if entry['layer'] < entries[key]['layer']]
        return entries[key].get('hides', True) and not all(name in known for name in ['skin', *below])
    share('cover', [key for key in entries if lacking(key)], [body_file, str(out_file)], cache / 'claims')
    for key, entry in entries.items():
        own = hide.setdefault(key, {})
        if not entry.get('hides', True):
            continue
        file = cache / f'{names[key]}.hide.json'
        os.utime(file)
        known = json.loads(file.read_text())
        own['skin'] = known['skin']
        for other, inner in entries.items():
            if inner['layer'] < entry['layer'] and known[names[other]]:
                own[other] = known[names[other]]

    # put together as text, the garments are large
    result = ','.join((cache / names[key] / 'garment.json').read_text() for key in entries)
    out_file.write_text('{"garments":[' + result + '],"hide":' + json.dumps(hide, separators=(',', ':')) + '}')
    prune(cache)
    print(f'CLOTHES {person}: {time.time() - start:.0f} s')


if __name__ == '__main__':
    main(*sys.argv[sys.argv.index('--') + 1:])
