"""Build the roadside objects of one area: lamps, guard rails, signs, delineators, walls and poles.

    python pipeline/build_props.py        after build_area.py, writes build/<area>/props/

Output: meshes/*.glb, textures/*.png and placement.json for game/Content/Python/import_props.py.
"""
import collections
import json
import os
import shutil
import numpy as np
import shapely
from build_area import BUILD, HERE
import prop_models
import prop_signs
from prop_place import Placer
from prop_world import World


def sign_meshes(signs, cfg, textures):
    """One mesh per kind of sign, with its textures. Returns mesh name -> Model."""
    def texture(name, image):
        image.save(f'{textures}/T_PropSign_{name}.png')
        return f'MI_PropSign_{name}'
    out = {}
    for mesh, spec in signs.items():
        if spec[0] == 'town':
            out[mesh] = prop_models.village_sign(texture(f'Town{spec[1]}', prop_signs.village(spec[1], spec[2])))
        elif spec[0] == 'speed':
            out[mesh] = prop_models.speed_sign(texture(f'Speed{spec[1]}', prop_signs.speed(spec[1])))
        elif spec[0] == 'chevron':
            colours = cfg['chevron']['background'], cfg['chevron']['arrow']
            out[mesh] = prop_models.chevron_sign(*(texture('Chevron' + t.capitalize(),
                                                           prop_signs.chevron(t, *colours))
                                                   for t in ('left', 'right')))
        else:
            plates = []
            for name, turn, local in spec[1]:
                key = ''.join(c for c in name.split(' / ')[0] if c.isalnum()) + turn.capitalize() + \
                      ('Local' if local else '')
                plates.append(texture(key, prop_signs.direction(name, turn, local)))
            out[mesh] = prop_models.direction_sign(plates)
    return out


def models(heights):
    out = dict(lamp_main=prop_models.lamp_main(), lamp_street=prop_models.lamp_street(),
               rail_beam=prop_models.rail_beam(), rail_post=prop_models.rail_post(),
               rail_end_plus=prop_models.rail_end(1), rail_end_minus=prop_models.rail_end(-1),
               delineator=prop_models.delineator(), pole=prop_models.pole(), wires=prop_models.wires())
    for i, h in enumerate(heights):
        for k, variant in enumerate('ab'):
            out[f'wall_{i}_{variant}'] = prop_models.wall(h, 10 * i + k)
    return out


def mesh_name(key):
    return 'SM_Prop_' + ''.join(part[0].upper() + part[1:] for part in key.split('_'))


def check(world, placer):
    """Independent control of the placement rules, with exact distances to the centre lines."""
    geo = [shapely.LineString(l.p) for l in world.lines]
    hw = np.array([l.hw for l in world.lines])
    tree = shapely.STRtree(geo)
    pts = np.concatenate([c[1] for c in placer.checks])
    owner = np.concatenate([np.full(len(c[1]), i) for i, c in enumerate(placer.checks)])
    clear = np.full(len(pts), 99.)
    points = shapely.points(pts)
    a, b = tree.query(points, predicate='dwithin', distance=30.)
    np.minimum.at(clear, a, shapely.distance(points[a], np.array(geo)[b]) - hw[b])
    jx = world.junctions
    inside = np.zeros(len(pts), bool)
    for x, z, r in jx:
        inside |= np.hypot(pts[:, 0] - x, pts[:, 1] - z) < r - .01
    ground = np.array([c[4] - world.ground(c[3]) for c in placer.checks])
    kind = np.array([placer.checks[i][0].split('_')[0] for i in owner])
    report = dict(points=len(pts), onCarriageway=int((clear < 0).sum()), inJunction=int(inside.sum()),
                  maxHeightError=round(float(np.abs(ground).max()), 3),
                  closestToRoadEdge={k: round(float(clear[kind == k].min()), 2) for k in sorted(set(kind))})
    print('checks:', json.dumps(report))
    if report['onCarriageway'] or report['inJunction']:
        raise SystemExit('placement rules broken')
    return report


def build(area, cfg):
    source = f"{BUILD}/{area['id']}"
    out = source + '/props'
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out + '/meshes')
    os.makedirs(out + '/textures')
    world = World(source, cfg)
    placer = Placer(world)
    entrances = placer.run()
    built = models(cfg['wall']['heights'])
    built.update(sign_meshes(placer.signs, cfg, out + '/textures'))
    names, triangles = {}, {}
    for key, model in built.items():
        if key not in placer.items:
            continue
        names[key] = mesh_name(key)
        model.save(f'{out}/meshes/{names[key]}.glb')
        triangles[names[key]] = int(sum(sum(len(i) for i in part[3]) for part in model.parts.values()) / 3)
    instances = collections.defaultdict(lambda: collections.defaultdict(list))
    tile = cfg['tile']
    for key, items in placer.items.items():
        for it in items:
            t = f"{int((it[0] - area['x0']) // tile):02d}_{int((it[2] - area['z0']) // tile):02d}"
            instances[t][names[key]].append(it)
    lights = collections.defaultdict(list)
    for light in placer.lights:
        t = f"{int((light[1] - area['x0']) // tile):02d}_{int((light[3] - area['z0']) // tile):02d}"
        lights[t].append(light)
    counts = {names[k]: len(v) for k, v in sorted(placer.items.items())}
    report = check(world, placer)
    report.update(counts=counts, triangles=triangles, lights=len(placer.lights), junctions=len(world.junctions),
                  entrances=entrances, hairpins=[[round(float(v)) for v in p] for p in placer.found_hairpins])
    with open(out + '/placement.json', 'w', encoding='utf-8') as f:
        json.dump(dict(meshes=sorted(names.values()), tiles=instances, lights=lights,
                       lamp=cfg['lamp'], report=report), f, separators=(',', ':'))
    print('counts:', counts)
    print('instances', sum(counts.values()), 'tiles', len(instances), 'lights', len(placer.lights),
          'junctions', len(world.junctions), 'hairpins', len(placer.found_hairpins), 'town signs', dict(entrances))
    print('signs:', {k: v for k, v in placer.signs.items() if k in placer.items})


if __name__ == '__main__':
    settings = json.load(open(HERE + '/props.json', encoding='utf-8'))
    for a in json.load(open(HERE + '/areas.json')):
        build(a, settings)
