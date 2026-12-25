"""Build the roadside objects of one area: lamps, guard rails, signs, delineators, walls and poles.

    python pipeline/build_props.py        after build_area.py, writes build/<area>/props/

Takes the same names and --plain and --rock as build_area.py. Measured roads bring their own guard rails (measured_props.py).

Output: meshes/*.glb, textures/*.png and placement.json for game/Content/Python/import_props.py.
"""
import collections
import json
import os
import shutil
import sys
import numpy as np
import shapely
from build_area import BUILD, HERE, chosen
from lamps import LAMPS, MATERIALS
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


def models(depths):
    out = dict(rail_beam=prop_models.rail_beam(), rail_post=prop_models.rail_post(),
               rail_end_plus=prop_models.rail_end(1), rail_end_minus=prop_models.rail_end(-1),
               delineator=prop_models.delineator(), pole=prop_models.pole(), wires=prop_models.wires())
    for key, lamp in LAMPS.items():
        out[key] = lamp.build()
        if lamp.glass():
            out[key + '_glass'] = lamp.glass()
    for i, h in enumerate(depths):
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
    ground = np.array([0 if c[4] is None else c[4] - world.ground(c[3]) for c in placer.checks])   # walls: own check
    kind = np.array([placer.checks[i][0].split('_')[0] for i in owner])
    report = dict(points=len(pts), onCarriageway=int((clear < 0).sum()), inJunction=int(inside.sum()),
                  maxHeightError=round(float(np.abs(ground).max()), 3),
                  closestToRoadEdge={k: round(float(clear[kind == k].min()), 2) for k in sorted(set(kind))})
    print('checks:', json.dumps(report))
    if report['onCarriageway'] or report['inJunction']:
        raise SystemExit('placement rules broken')
    return report


def check_walls(world, placer, depths):
    """Is every wall module buried along its whole foot, and do neighbours meet at the crest?"""
    cover, step, ends, modules = 99., 0., 0.,0
    for run in placer.wall_run:
        previous = None
        for mesh, it in run:
            o = np.array(it[0:3])
            f = np.array([it[3], 0, it[4]])
            along, stretch = np.array(it[5:8]), it[8]
            up = np.cross(along, f)
            up *= np.sign(up[1]) / np.linalg.norm(up)
            depth = depths[int(mesh.split('_')[1])]
            foot = np.array([o + along * z * stretch + f * x - up * depth
                             for z in np.linspace(-1, 1, 21) for x in (0, -.25, -.5)])
            cover = min(cover, float((world.ground(foot[:, [0, 2]]) - foot[:, 1]).min()))
            a, b = sorted((o - along * stretch, o + along * stretch), key=lambda p: p @ along)
            modules += 1
            here = [a, b]
            if previous:
                pairs = [(np.hypot(*(p - q)[[0, 2]]), abs(p[1] - q[1]), p) for p in here for q in previous]
                gap, height, _ = min(pairs, key=lambda x: x[0])
                if gap < .2:
                    step = max(step, float(height))
            previous = here
        for mesh, it in (run[0], run[-1]) if run else ():
            ends = max(ends, float(it[1] - world.ground(np.array([it[0], it[2]]))))
    report = dict(modules=modules, leastFootDepth=round(cover, 3), largestCrestStep=round(step, 3),
                  highestEndModule=round(ends, 2))
    print('walls:', json.dumps(report))
    if cover < .4:
        raise SystemExit('a wall does not reach the ground')
    return report


def build(area, cfg, survey=None):
    source = f"{BUILD}/{area['id']}"
    out = source + '/props'
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out + '/meshes')
    os.makedirs(out + '/textures')
    if survey:
        import measured_props
        survey.rock = survey.rock or survey.leave_rock
        world = measured_props.World(source, cfg, survey)
        placer = measured_props.Placer(world, survey)
    else:
        world = World(source, cfg)
        placer = Placer(world)
    entrances = placer.run()
    built = models(cfg['wall']['depths'])
    built.update(sign_meshes(placer.signs, cfg, out + '/textures'))
    names, triangles = {}, {}
    for key, model in built.items():
        if key not in placer.items:
            continue
        names[key] = mesh_name(key)
        model.save(f'{out}/meshes/{names[key]}.glb')
        triangles[names[key]] = model.triangles()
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
    report = (measured_props.check if survey else check)(world, placer)
    report['walls'] = check_walls(world, placer, cfg['wall']['depths'])
    report['railKm'] = {k: round(v / 1000, 1) for k, v in sorted(placer.rail_length.items())}
    print('guard rail km per class:', report['railKm'], 'total', round(sum(placer.rail_length.values()) / 1000, 1))
    report.update(counts=counts, triangles=triangles, lights=len(placer.lights), junctions=len(world.junctions),
                  entrances=entrances, hairpins=[[round(float(v)) for v in p] for p in placer.found_hairpins])
    with open(out + '/placement.json', 'w', encoding='utf-8') as f:
        json.dump(dict(meshes=sorted(names.values()), tiles=instances, lights=lights,
                       lamp={k: cfg['lamp'][k] for k in ('drawDistance', 'nightAtImport', 'colour')},
                       lightKinds=[light for key in LAMPS for light in LAMPS[key].lights], materials=MATERIALS,
                       collision={names[k]: LAMPS[k].collision for k in LAMPS if k in names}, wallDepths=cfg['wall']['depths'], report=report), f, separators=(',', ':'))
    if survey:
        measured_props.write_barriers(out, placer, area, tile, names)
    print('counts:', counts)
    print('instances', sum(counts.values()), 'tiles', len(instances), 'lights', len(placer.lights),
          'junctions', len(world.junctions), 'hairpins', len(placer.found_hairpins), 'town signs', dict(entrances))
    print('signs:', {k: v for k, v in placer.signs.items() if k in placer.items})


if __name__ == '__main__':
    settings = json.load(open(HERE + '/props.json', encoding='utf-8'))
    for a, survey, _ in chosen(sys.argv[1:]):
        build(a, settings, survey)
