"""Models the garments of one person. Run by Blender:

    blender -b --python tools/clothes/make.py -- <Man_body.json> <Man_clothes.json> [garment keys ...]

Next to the result, a folder "textures" gets the fabric and garment textures.
"""

import json
import sys
import time
from pathlib import Path

import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

sys.path.insert(0, str(Path(__file__).parent))

import accessories  # noqa: E402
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
        return
    values, scales = zip(*(shape.stretch(p.cloth, p.uv) for p in pieces))
    values, scales = np.concatenate(values), np.concatenate(scales)
    print(f'CLOTHES stretch {key}: median {np.median(values):.2f}, 95% below {np.percentile(values, 95):.2f}, '
          f'over 1.3 on {np.mean(values > 1.3) * 100:.1f}% of triangles, texel size {np.percentile(scales, 5):.2f} to '
          f'{np.percentile(scales, 95):.2f}')


def main(body_file, out_file, *only):
    start = time.time()
    definitions = json.loads((Path(__file__).parent / 'clothes.json').read_text())
    entries = definitions['garments'] + json.loads((Path(__file__).parent / 'accessories.json').read_text())['garments']
    by_key = {f"{e['slot']}_{e['id']}": e for e in entries}
    # "like": a variant of another garment, with a few values changed
    for entry in entries:
        if 'like' in entry:
            base = by_key[entry['like']]
            changed = dict(entry, shape=dict(base.get('shape', {}), **entry.get('shape', {})))
            entry.clear()
            entry.update(dict(base, **changed))
    body = Body(body_file)
    out_file = Path(out_file)
    person = out_file.name.split('_')[0]
    folder = out_file.parent / 'textures'
    textures.write(folder, definitions['fabrics'])

    built = {}
    result = []
    for entry in entries:
        key = f"{entry['slot']}_{entry['id']}"
        if only and key not in only:
            continue
        if person not in entry.get('for', [person]):
            continue
        began = time.time()
        spec = dict(entry.get('shape', {}), **entry.get('people', {}).get(person, {}))
        kinds = dict(garments.KINDS, **extras.KINDS, **tracht.KINDS, **accessories.KINDS, shoes=shoes.shoes)
        if entry['kind'] == 'braces':
            spec['shirt'] = dict(by_key['shirt_checked']['shape'], **by_key['shirt_checked'].get('people', {}).get(person, {}))
        garment = kinds[entry['kind']](body, spec)
        trees = [shape.tree_of(piece.cloth) for piece in garment.pieces]
        report_stretch(key, garment)
        detail.SIZE = entry.get('texture', 1024)
        uv1 = detail.paint(garment, entry.get('stitch', {}), trees, folder, f'{person}_{key}')
        # the edges get their thickness after painting, which works on the flat panels
        for i, piece in enumerate(garment.pieces):
            if piece.rim:
                shape.edge_rows(piece, piece.rim, piece.thickness, uv1[i], lambda extra, k=i: uv1.__setitem__(k, extra))
        data = export(body, garment, uv1)
        data.update(key=key, slot=entry['slot'], id=entry['id'], layer=entry['layer'], lift=garment.lift,
                    hat=garment.hat or 'None', looks=entry['materials'], detail=f'{person}_{key}')
        result.append(data)
        built[key] = (entry['layer'], garment, entry)
        print(f"CLOTHES {person} {key}: {len(data['verts']) // 3} vertices, {len(data['tris']) // 4} triangles, "
              f"{time.time() - began:.0f} s")

    skin_neighbours = body.triangles
    hide = {}
    # shirts that can be worn inside the trousers
    for key, (layer, garment, entry) in built.items():
        if not entry.get('tuck'):
            continue
        points = np.concatenate([p.cloth.points for p in garment.pieces])
        over = np.concatenate([np.full(len(p.cloth.points), p.over) for p in garment.pieces])
        moved = garments.tucked(body, points, over)
        chosen = np.where(np.linalg.norm(moved - points, axis=1) > 0.02)[0]
        hide.setdefault('tuck', {})[key] = [x for v in chosen for x in [int(v)] + flat(moved[v] - points[v], 3)]

    for key, (layer, garment, own) in built.items():
        points, triangles = joined(garment)
        tree = BVHTree.FromPolygons(points.tolist(), triangles.tolist())
        entry = hide.setdefault(key, {})
        near = np.where(((body.points >= points.min(0) - 7) & (body.points <= points.max(0) + 7)).all(1))[0]
        mask = np.zeros(len(body.points), bool)
        mask[near] = covered(body.points[near], body.normals[near], tree)
        mask = erode(mask, skin_neighbours, 2)
        if not own.get('hides', True):
            continue
        chosen = np.where(mask)[0]
        room = body.room(body.points[chosen], -body.normals[chosen], 6)
        depth = np.minimum(1.2, room * 0.4)
        delta = -body.normals[chosen] * depth[:, None]
        entry['skin'] = [x for v, d in zip(chosen, delta) for x in [int(v)] + flat(d, 3)]
        # what is worn below this one is drawn towards the skin where it is covered
        for other, (below, inner, _entry) in built.items():
            if below >= layer:
                continue
            p, t = joined(inner)
            n = np.concatenate([piece.cloth.normals() for piece in inner.pieces])
            # seen from the body, so that cords and loops count too
            outward = body.heights(p)[1]
            mask = erode(covered(p, outward, tree, below=3.0), t, 1)
            # a collar stays whole: half of it drawn in would leave a saw edge
            names = np.concatenate([np.full(len(piece.cloth.points), piece.panel[0] == 'collar') for piece in inner.pieces])
            chosen = np.where(mask & ~names)[0]
            if not len(chosen):
                continue
            height, outward = body.heights(p[chosen])
            delta = -outward * np.clip(height + 0.5, 0, 3.0)[:, None]
            entry[other] = [x for v, d in zip(chosen, delta) for x in [int(v)] + flat(d, 3)]

    out_file.write_text(json.dumps({'garments': result, 'hide': hide}, separators=(',', ':')))
    print(f'CLOTHES {person}: {time.time() - start:.0f} s')


main(*sys.argv[sys.argv.index('--') + 1:])
