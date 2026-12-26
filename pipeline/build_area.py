"""Build one detailed area for Unreal: graded terrain plus road, rail, river and bridge meshes.

    python pipeline/fetch_dtm.py      once, downloads the 2.5 m terrain
    python pipeline/fetch_osm.py      once, downloads the roads
    python pipeline/build_area.py     writes build/<area>/

    build_area.py [area ...] [--plain] [--no-far] [--rock] [--leave-rock]

Where measured/roads/*.json has a survey of a road, its line, height, width and cross slope are used instead of the map
(measured.py). --plain leaves the surveys out, into build/<area>-plain. Areas come from areas.json, small ones for trying
things out from measured/areas.json. --no-far leaves out the distant land, --rock adds fine meshes for steep rock,
--leave-rock builds no walls on measured steep sides, for a later stage that builds the rock there.

Output: heightmap.png (16 bit), holes.png (tunnel mouths), area.json (what the Unreal import needs), roads.json (centre lines
for placing props), meshes/*.glb and textures/*.png. Road settings are in road_style.json. Coordinates as in build.py: metres, x east, y up, z south.
"""
import collections, json, math, multiprocessing, os, pickle, shutil, sys
import numpy as np
import shapely
from PIL import Image
from pyproj import Transformer
from scipy import ndimage as nd
from scipy.spatial import cKDTree

from glb import Mesh
import check_lanes, far, measured_portals, measured_steps, osm_roads, places, road_textures, roadheights, roadmesh, roadnet, tunnels

HERE = os.path.dirname(os.path.abspath(__file__))
RAW, DATA, BUILD = HERE + '/../raw', HERE + '/../web/data', HERE + '/../build'
CRS = '+proj=tmerc +lat_0=46.5 +lon_0=11.35 +k=1 +x_0=0 +y_0=0 +ellps=WGS84'
CLASSES = ['motorway', 'trunk', 'primary', 'secondary', 'tertiary', 'unclassified', 'residential',
           'service', 'pedestrian', 'footway', 'cycleway', 'rail', 'river']
RAIL, RIVER = 11, 12
SINK = 0.10         # graded terrain below the smoothed centre line
SLOPE = 7.0         # width of the embankment that blends back into the terrain
RIVER_LIFT = 0.25
CENTRE, ZSCALE = 1280.0, 440.0  # landscape height range: CENTRE +- 2.56 * ZSCALE metres


def base_heights(x, z):
    """Coarse 50 m terrain from the base pack, used where the province has no data."""
    region = json.load(open(DATA + '/region.json', encoding='utf-8'))
    ox, oz = region['origin']
    size, cell = region['block'], region['cell']
    out = np.full(x.shape, np.nan)
    bx, bz = ((x - ox) // size).astype(int), ((z - oz) // size).astype(int)
    for b in set(zip(bx.ravel().tolist(), bz.ravel().tolist())):
        path = f'{DATA}/base/h_{b[0]}_{b[1]}.png'
        if not os.path.exists(path):
            continue
        im = np.asarray(Image.open(path)).astype(float)
        h = (im[..., 0] * 256 + im[..., 1]) / 10
        m = (bx == b[0]) & (bz == b[1])
        out[m] = nd.map_coordinates(h, [(z[m] - oz - b[1] * size) / cell, (x[m] - ox - b[0] * size) / cell], order=1)
    return out


def terrain(area):
    d = np.load(f"{RAW}/dtm_{area.get('data', area['id'])}.npz")
    h, cell = d['h'].astype(np.float64), area['cell']
    nx, nz = (c * area['quads'] + 1 for c in area['components'])
    to_utm = Transformer.from_crs(CRS, 'EPSG:25832', always_xy=True)
    bad = np.isnan(h)
    filled = np.where(bad, 0, h)
    H, B = np.empty((nz, nx)), np.empty((nz, nx))
    xs = area['x0'] + np.arange(nx) * cell
    for r in range(0, nz, 500):
        gx, gz = np.meshgrid(xs, area['z0'] + np.arange(r, min(r + 500, nz)) * cell)
        e, n = to_utm.transform(gx, -gz)
        p = [(float(d['n0']) - n) / float(d['res']), (e - float(d['e0'])) / float(d['res'])]
        H[r:r + 500] = nd.map_coordinates(filled, p, order=1, mode='nearest')
        B[r:r + 500] = nd.map_coordinates(bad.astype(float), p, order=1, mode='nearest')
    hole = B > 0
    if hole.any():
        # fill with the coarse terrain, shifted so that it meets the detailed terrain at the edge
        q = np.argwhere(hole)
        x, z = area['x0'] + q[:, 1] * cell, area['z0'] + q[:, 0] * cell
        near = nd.distance_transform_edt(hole, return_distances=False, return_indices=True)[:, hole]
        nx_, nz_ = area['x0'] + near[1] * cell, area['z0'] + near[0] * cell
        dist = np.hypot(x - nx_, z - nz_)
        offset = H[near[0], near[1]] - base_heights(nx_, nz_)
        H[hole] = base_heights(x, z) + offset * np.exp(-dist / 200)
        if np.isnan(H).any():
            raise SystemExit('terrain still has holes')
    print('terrain', H.shape, round(H.min(), 1), round(H.max(), 1), 'filled', f'{hole.mean():.2%}')
    return H


def built_up(area):
    """Returns f(points) = share of built-up land within about 40 m, from the base pack's land cover."""
    region = json.load(open(DATA + '/region.json', encoding='utf-8'))
    ox, oz = region['origin']
    cell, block = region['cover'], region['block']
    x1, z1 = (a + c * area['quads'] * area['cell'] for a, c in zip((area['x0'], area['z0']), area['components']))
    i0, j0 = int((area['x0'] - ox) // cell), int((area['z0'] - oz) // cell)
    i1, j1 = int((x1 - ox) // cell) + 1, int((z1 - oz) // cell) + 1
    grid = np.zeros((j1 - j0, i1 - i0))
    n = block // cell
    for bx in range(i0 // n, i1 // n + 1):
        for bz in range(j0 // n, j1 // n + 1):
            path = f'{DATA}/base/c_{bx}_{bz}.png'
            if not os.path.exists(path):
                continue
            im = np.asarray(Image.open(path)) == 5
            a, b = max(i0, bx * n), min(i1, (bx + 1) * n)
            c, d = max(j0, bz * n), min(j1, (bz + 1) * n)
            grid[c - j0:d - j0, a - i0:b - i0] = im[c - bz * n:d - bz * n, a - bx * n:b - bx * n]
    share = nd.uniform_filter(grid, 3)
    return lambda p: nd.map_coordinates(share, [(p[:, 1] - oz) / cell - j0 - .5, (p[:, 0] - ox) / cell - i0 - .5],
                                        order=1, mode='nearest')


class Land:
    """Terrain height at points."""

    def __init__(self, H, area):
        self.H, self.area = H, area

    def __call__(self, x, z):
        a = self.area
        return nd.map_coordinates(self.H, [(np.asarray(z) - a['z0']) / a['cell'], (np.asarray(x) - a['x0']) / a['cell']],
                                  order=1, mode='nearest')


def carve(H, lines, area, depth):
    """Lower the terrain under the rivers, so that the water does not sit on the ground."""
    H = H.copy()
    cell = area['cell']
    for l in lines:
        if l['cls'] != RIVER:
            continue
        n = max(2, int(l['s'][-1] / cell) + 1)
        s = np.linspace(0, l['s'][-1], n)
        x, z, y = (np.interp(s, l['s'], v) for v in (l['p'][:, 0], l['p'][:, 1], l['y']))
        k = int(l['width'] / 2 / cell)
        dr, dc = np.mgrid[-k:k + 1, -k:k + 1]
        inside = np.hypot(dr, dc) * cell <= l['width'] / 2 - cell / 2
        dr, dc = dr[inside], dc[inside]
        r = np.clip(np.round((z - area['z0']) / cell).astype(int)[:, None] + dr, 0, H.shape[0] - 1)
        c = np.clip(np.round((x - area['x0']) / cell).astype(int)[:, None] + dc, 0, H.shape[1] - 1)
        bank = (np.hypot(dr, dc) * cell / (l['width'] / 2)) ** 4
        np.minimum.at(H, (r, c), y[:, None] - depth * (1 - bank))
    return H


def slope_limit(level, rise, cell, steps):
    """Lowest surface that is nowhere steeper than rise above any point of level (inf where unknown)."""
    out = level
    for _ in range(steps):
        new = out.copy()
        for dr, dc in ((0, 1), (1, 0), (1, 1), (1, -1)):
            d = np.float32(rise * cell * math.hypot(dr, dc))
            a = (slice(dr, None), slice(max(dc, 0), out.shape[1] + min(dc, 0)))
            b = (slice(None, out.shape[0] - dr), slice(max(-dc, 0), out.shape[1] + min(-dc, 0)))
            np.minimum(new[a], out[b] + d, out=new[a])
            np.minimum(new[b], out[a] + d, out=new[b])
        out = new
    return out


def grade(H, lines, area, banks, extra, pavement):
    """Level the terrain under every road and railway and join it to the land with even banks."""
    P, Y, W, U = [], [], [], []
    for l in lines:
        if l['bridge'] or l['tunnel'] or l['cls'] == RIVER:
            continue
        n = max(2, int(l['s'][-1] / 1.5) + 2)
        s = np.linspace(0, l['s'][-1], n)
        P.append(np.c_[np.interp(s, l['s'], l['p'][:, 0]), np.interp(s, l['s'], l['p'][:, 1])])
        Y.append(np.interp(s, l['s'], l['y']))
        W.append(np.full(n, l['width'] / 2))
        paved = l['urban'] if l.get('name_cls') in pavement['classes'] else np.zeros(len(l['s']))
        U.append(np.interp(s, l['s'], np.asarray(paved, float)) > .5)
    P.append(extra[:, :2])
    Y.append(extra[:, 2])
    W.append(extra[:, 3])
    U.append(np.zeros(len(extra), bool))
    P, Y, W, U = map(np.concatenate, (P, Y, W, U))
    cell = area['cell']
    flat = 1.5 * cell    # the level strip must cover whole terrain cells next to the road
    seed = flat + 2 * cell   # the banks start from true distances, so that the grid does not show in them
    mask = np.zeros(H.shape, bool)
    q = np.round((P - [area['x0'], area['z0']]) / cell).astype(int)
    mask[q[:, 1], q[:, 0]] = True
    reach = W.max() + seed
    mask = nd.distance_transform_edt(~mask) * cell < reach + cell
    r, c = np.nonzero(mask)
    d, i = cKDTree(P).query(np.c_[area['x0'] + c * cell, area['z0'] + r * cell], k=32, distance_upper_bound=reach)
    ok = np.isfinite(d)
    i = np.where(ok, i, 0)
    side = np.where(ok, np.maximum(d - W[i], 0), 1e6)
    # where two roads lie close but at different heights, the ground belongs to one of them: to the nearer,
    # but right beside a road never to one that lies higher
    first = np.where(side <= 1.25 * cell, Y[i], np.inf).min(1)
    nearest = Y[i][np.arange(len(i)), side.argmin(1)]
    own = np.where(nearest - first > 1.5, first, nearest)
    same = np.abs(Y[i] - own[:, None]) < 1.5 + .2 * d.clip(max=99)
    w = np.where(ok & same, 1 / (.3 + side) ** 3, 0)
    any_ = (side <= seed).any(1)
    side, w, i, r, c = side[any_], w[any_], i[any_], r[any_], c[any_]
    level = (w * Y[i]).sum(1) / w.sum(1) - SINK
    # outside a pavement the land reaches nearly up to it
    level += np.where(U[i[np.arange(len(i)), side.argmin(1)]] & (side.min(1) > pavement['width'] + .2), .16, 0)
    off = np.maximum(side - flat, 0)
    top = np.where(side <= seed, Y[i] - SINK + banks['cut'] * off, np.inf).min(1)
    bottom = np.where(side <= seed, Y[i] - SINK - banks['fill'] * off, -np.inf).max(1)
    near = side.min(1) <= flat
    upper = np.full(H.shape, np.inf, np.float32)
    lower = np.full(H.shape, np.inf, np.float32)
    upper[r, c] = np.where(near, level, top)
    lower[r, c] = -np.where(near, level, bottom)
    upper = slope_limit(upper, banks['cut'], cell, banks['steps'])
    lower = -slope_limit(lower, banks['fill'], cell, banks['steps'])
    # a bank ends at the next road, it does not go on behind it
    strip = np.ones(H.shape, bool)
    strip[r[near], c[near]] = False
    away, (nr, nc) = nd.distance_transform_edt(strip, return_indices=True)
    beside = np.zeros(H.shape, np.float32)
    beside[r[near], c[near]] = level[near]
    beside = beside[nr, nc]
    lower, upper = np.minimum(lower, beside), np.maximum(upper, beside)
    # banks of embankments first, then cuts: where two roads disagree, no land stands above the lower one
    G = np.minimum(np.maximum(H.astype(np.float32), lower), upper).astype(float)
    # a bank only reaches so far: farther out the land keeps its own shape, gorges and cliffs included
    t = np.clip((away * cell - banks['full']) / (banks['end'] - banks['full']), 0, 1)
    G += (H - G) * t * t * (3 - 2 * t)
    G[r[near], c[near]] = level[near]
    print('graded cells', int((np.abs(G - H) > .01).sum()), 'largest change',
          round(float(np.abs(G - H).max()), 1), 'm')
    return G


def save_meshes(tiles, origin, out):
    shutil.rmtree(out + '/meshes', ignore_errors=True)
    os.makedirs(out + '/meshes')
    placed = []
    for (kind, tx, tz), m in sorted(tiles.items()):
        name = f'SM_{kind}_{tx:02d}_{tz:02d}'
        m.save(f'{out}/meshes/{name}.glb')
        placed.append(dict(name=name, kind=kind, origin=origin[kind, tx, tz].tolist()))
    return placed


def check(H, lines, area, surfaces):
    """How often does the terrain stick out of a road?"""
    f = lambda x, z: nd.map_coordinates(H, [(z - area['z0']) / area['cell'], (x - area['x0']) / area['cell']], order=1)
    p = np.concatenate(surfaces)
    g = p[:, 1] - f(p[:, 0], p[:, 2])
    print(f'terrain above road: {(g < 0).mean():.2%}, road floating over 0.5 m: {(g > .5).mean():.2%}')
    steep = [np.abs(np.diff(l['y']) / np.diff(l['s'])) for l in lines if l['cls'] < 7 and not l['bridge']]
    print('road gradient, 99th percentile', f'{np.percentile(np.concatenate(steep), 99):.0%}')


def road_entry(l, style, survey=None):
    lift = RIVER_LIFT if l['cls'] == RIVER else style['lift']
    pavement = style['pavement']
    paved = l['cls'] != RIVER and not l['bridge'] and not l['tunnel'] and l['name_cls'] in pavement['classes'] and l['urban'].mean() > .5
    entry = dict(cls=l['name_cls'], name=l['name'], bridge=l['bridge'], tunnel=l['tunnel'], oneway=l['oneway'], width=l['width'],
                urban=bool(l['urban'].mean() > .5), pavement=pavement['width'] if paved else 0,
                points=np.round(np.c_[l['p'][:, 0], l['y'] + lift, l['p'][:, 1]], 2).tolist())
    return dict(entry, **survey.entry(l)) if survey else entry


def build_rows(job):
    path, rows = job
    with open(path, 'rb') as f:
        builder, sites, tubes = pickle.load(f)
    builder.rows = rows
    builder.build(sites, tubes)
    lanes = check_lanes.Lanes([(np.c_[l['p'][:, 0], l['y'] + builder.lift, l['p'][:, 1]], l['w'] / 2)
                               for l in builder.roads if l['cls'] < roadnet.RAIL],
                              high=getattr(builder, 'free_height', check_lanes.HIGH))
    print('  rows', rows, 'pieces taken out of lanes:', check_lanes.clear(builder.tiles, builder.origin, lanes), flush=True)
    return {k: dict(m.parts) for k, m in builder.tiles.items()}, builder.origin, tubes.lamps, builder.gaps


def build_parallel(builder, sites, tubes):
    """Every process builds a few rows of tiles. Near its border it also works out what the neighbour builds."""
    area = builder.area
    total = math.ceil(area['components'][1] * area['quads'] * area['cell'] / roadmesh.TILE)
    path = f"{BUILD}/{area['id']}/builder.pickle"
    sys.setrecursionlimit(100000)
    with open(path, 'wb') as f:
        pickle.dump((builder, sites, tubes), f, protocol=5)
    tiles, origin, lamps, gaps = {}, {}, [], []
    with multiprocessing.Pool(min(9, total)) as pool:
        for parts, o, la, g in pool.imap_unordered(build_rows, [(path, (r, r + 1)) for r in range(total)]):
            for key, part in parts.items():
                tiles[key] = Mesh()
                tiles[key].parts = part
            origin.update(o)
            lamps += la
            gaps += g
    os.remove(path)
    return tiles, origin, lamps, gaps


def passage_lamps(area, style):
    """Lamps of short passages under a railway or a house, which are open roads in the data"""
    x1, z1 = (area[k] + n * area['quads'] * area['cell'] for k, n in zip(('x0', 'z0'), area['components']))
    return [p for p in style.get('passageLamps', []) if area['x0'] < p[0] < x1 and area['z0'] < p[2] < z1]


def build(area, survey=None, distant=True):
    out = f"{BUILD}/{area['id']}"
    os.makedirs(out, exist_ok=True)
    H = terrain(area)
    if survey:
        H = survey.terrain(H, area, RAW)
    ground = Land(H, area)
    style = json.load(open(HERE + '/road_style.json'))
    lines = osm_roads.load(area, RAW)
    for l in lines:
        l['name_cls'] = CLASSES[l['cls']]
    if survey:
        survey.lay(lines)
    nodes = roadnet.find_nodes(lines)
    chains = roadnet.make_chains(lines, nodes)
    roadnet.smooth_lines(lines, nodes, chains, style['smoothing'], style['step'], ground, survey)
    roadnet.make_room(lines, nodes)
    roadnet.taper_widths(lines, nodes)
    if survey:
        survey.values(lines, nodes, style)
        survey.uncover(lines)
    roadheights.solve(lines, nodes, chains, survey.ground(ground) if survey else ground, style, ground)
    if survey:
        survey.level(lines, style['lift'])
    for l in lines:      # heights as below the other road, but no tube: the terrain is cut open
        l['tunnel'] = l['tunnel'] and not l.get('open')
    builder = (survey.builder if survey else roadmesh.Builder)(lines, nodes, area, style, built_up(area), ground)
    builder.settle_heights()
    sites = places.Places(builder, area, RAW)
    bed, extra = carve(H, lines, area, style['riverBed']), sites.ground_points()
    G = grade(bed, survey.strips(lines) if survey else lines, area, style['banks'], extra, style['pavement'])
    if survey:
        G = survey.shape_land(G, bed, lines, area, extra, style['pavement'], builder)
    builder.keep_free = shapely.union_all([k['shape'] for k in sites.parks]).buffer(9)
    portals = tunnels.find_portals(lines, nodes, area['cell'], style['tunnel'])
    bare, low = G, np.zeros(G.shape, bool)
    G, holes = tunnels.shape_terrain(G, lines, area, style['tunnel'], SINK, survey.house_feet if survey else None, low)
    if survey:
        holes = measured_portals.pierced(G, holes, lines, area, style)
        G = measured_portals.banks(bare, G, holes, low, lines, portals, area, style, survey.house_feet)
        G = measured_portals.spikes(bare, G)
    builder.land = Land(G, area)
    tubes = tunnels.Tubes(builder, portals, style['tunnel'], Land(G, area))
    if survey:
        encode = lambda G: np.round(32768 + (G - CENTRE) * 100 * 128 / ZSCALE).astype(np.uint16)
        for name in ('ground.png', 'walls.json'):
            if os.path.exists(f'{out}/{name}'):
                os.remove(f'{out}/{name}')
        Image.fromarray(encode(G)).save(out + '/heightmap.png')
        with open(out + '/area.json', 'w') as f:
            json.dump(dict(area, blocked=sites.outlines(), zCentre=CENTRE, zScale=ZSCALE), f)
        with open(out + '/roads.json', 'w', encoding='utf-8') as f:
            json.dump([road_entry(l, style, survey) for l in lines], f, ensure_ascii=False)
        with open(HERE + '/props.json', encoding='utf-8') as f:
            settings = json.load(f)
        on = [l for l in lines if l['cls'] != roadnet.RIVER and not l['bridge'] and not l['tunnel']]
        import measured, measured_walls      # they need this module themselves
        flat, cover = G, G.copy()
        G, strips, walls = measured_walls.lower(G, area, out, measured.load(rock=survey.rock or survey.leave_rock, leave_rock=survey.leave_rock), settings,
                                                (np.concatenate([l['p'] for l in on]), np.concatenate([l['w'] / 2 for l in on])))
        measured_walls.save(out, flat, walls, encode)
        builder.land = tubes.land = Land(G, area)
        tubes.ground = -.4
        tubes.patch = strips + measured_portals.patch(bare, G, holes, low, lines, portals, area, style, cover)
    tiles, origin, lamps, gaps = build_parallel(builder, sites, tubes)
    if survey:
        survey.finish(tiles, origin)
        ends = collections.Counter(tuple(np.round(l['p'][k], 1)) for l in lines if l['cls'] not in (roadnet.RIVER, 'rail') for k in (0, -1))
        measured_steps.level(tiles, origin, np.array([at for at, n in ends.items() if n > 2]))
        G = measured_walls.beside_leads(G, area, style)
        G = measured_walls.below_asphalt(G, area, tiles, origin, holes)
        G = measured_portals.under_cover(G, holes, cover)
        measured_portals.skirts(tiles, origin, G, holes, lines, portals, area, style)
    if distant:
        far.build(tiles, origin, area, base_heights, G)
    check(G, lines, area, gaps)
    v = np.round(32768 + (G - CENTRE) * 100 * 128 / ZSCALE)
    if v.min() < 0 or v.max() > 65535:
        raise SystemExit('height range does not fit the landscape')
    Image.fromarray(v.astype(np.uint16)).save(out + '/heightmap.png')
    Image.fromarray(holes.astype(np.uint8) * 255).save(out + '/holes.png')
    placed = save_meshes(tiles, origin, out)
    road_textures.write(out + '/textures')
    if survey:
        survey.textures(out + '/textures')
    start, towards = sites.start['at'], sites.start['towards']
    level = float(nd.map_coordinates(G, [[(start[1] - area['z0']) / area['cell']], [(start[0] - area['x0']) / area['cell']]], order=1)[0])
    with open(out + '/area.json', 'w') as f:
        json.dump(dict(area, start=start, startTowards=towards, startHeight=round(level, 1), tunnelLamps=lamps + passage_lamps(area, style), blocked=sites.outlines(), zCentre=CENTRE, zScale=ZSCALE, meshes=placed), f, indent=1)
    with open(out + '/roads.json', 'w', encoding='utf-8') as f:
        json.dump([road_entry(l, style, survey) for l in lines], f, ensure_ascii=False, separators=(',', ':'))
    km = collections.Counter()
    for l in lines:
        km[CLASSES[l['cls']]] += l['s'][-1] / 1000
    print({k: round(x, 1) for k, x in km.items()}, 'meshes', len(placed))


def chosen(args):
    """The areas and the survey that the command line asks for."""
    import measured
    areas = json.load(open(HERE + '/areas.json'))
    names = [a for a in args if not a.startswith('--')] or [a['id'] for a in areas]
    small = HERE + '/measured/areas.json'
    if os.path.exists(small):
        areas += json.load(open(small))
    plain = '--plain' in args
    survey = None if plain else measured.load(rock='--rock' in args, leave_rock='--leave-rock' in args)
    for a in areas:
        if a['id'] in names:
            yield dict(a, id=a['id'] + '-plain', data=a.get('data', a['id'])) if plain else a, survey, '--no-far' not in args


if __name__ == '__main__':
    for choice in chosen(sys.argv[1:]):
        build(*choice)
