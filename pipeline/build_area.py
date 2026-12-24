"""Build one detailed area for Unreal: graded terrain plus road, rail, river and bridge meshes.

    python pipeline/fetch_dtm.py      once, downloads the 2.5 m terrain
    python pipeline/build_area.py     writes build/<area>/

Output: heightmap.png (16 bit), area.json (what the Unreal import needs), roads.json (centre lines
for placing props), meshes/*.glb and textures/*.png. Road settings are in road_style.json. Coordinates as in build.py: metres, x east, y up, z south.
"""
import collections, json, math, os, shutil
import numpy as np
from PIL import Image
from pyproj import Transformer
from scipy import ndimage as nd
from scipy.spatial import cKDTree

import road_textures, roadmesh, roadnet

HERE = os.path.dirname(os.path.abspath(__file__))
RAW, DATA, BUILD = HERE + '/../raw', HERE + '/../web/data', HERE + '/../build'
CRS = '+proj=tmerc +lat_0=46.5 +lon_0=11.35 +k=1 +x_0=0 +y_0=0 +ellps=WGS84'
CLASSES = ['motorway', 'trunk', 'primary', 'secondary', 'tertiary', 'unclassified', 'residential',
           'service', 'pedestrian', 'footway', 'cycleway', 'rail', 'river']
RAIL, RIVER = 11, 12
SINK = 0.10         # graded terrain below the smoothed centre line
SLOPE = 7.0         # width of the embankment that blends back into the terrain
RIVER_LIFT = 0.25
CENTRE, ZSCALE = 1200.0, 400.0  # landscape height range: CENTRE +- 2.56 * ZSCALE metres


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
    d = np.load(f"{RAW}/dtm_{area['id']}.npz")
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


def load_lines(area):
    """Centre lines from the base pack, cut to the area."""
    region = json.load(open(DATA + '/region.json', encoding='utf-8'))
    ox, oz = region['origin']
    x0, z0 = area['x0'], area['z0']
    x1, z1 = (a + c * area['quads'] * area['cell'] for a, c in zip((x0, z0), area['components']))
    lines = []
    for bx, bz in region['blocks']:
        if ox + bx * region['block'] > x1 or ox + (bx + 1) * region['block'] < x0:
            continue
        if oz + bz * region['block'] > z1 or oz + (bz + 1) * region['block'] < z0:
            continue
        o = json.load(open(f'{DATA}/base/r_{bx}_{bz}.json', encoding='utf-8'))
        for r in o['roads']:
            p = np.cumsum(np.array(r[4:], float).reshape(-1, 3), axis=0)[:, [0, 2]] / 10
            ok = (p[:, 0] > x0 + 15) & (p[:, 0] < x1 - 15) & (p[:, 1] > z0 + 15) & (p[:, 1] < z1 - 15)
            i = 0
            while i < len(p):
                j = i
                while j < len(p) and ok[j]:
                    j += 1
                if j - i > 1:
                    q = p[i:j]
                    q = q[np.r_[True, np.hypot(*np.diff(q, axis=0).T) > .05]]
                    if len(q) > 1:
                        lines.append(dict(cls=r[0], bridge=r[1] == 1, name=o['names'][r[2]], width=r[3] / 10, p=q))
                i = max(j, i + 1)
    return lines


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


def grade(H, lines, area, banks):
    """Level the terrain under every road and railway and join it to the land with even banks."""
    P, Y, W = [], [], []
    for l in lines:
        if l['bridge'] or l['cls'] == RIVER:
            continue
        n = max(2, int(l['s'][-1] * 2) + 1)
        s = np.linspace(0, l['s'][-1], n)
        P.append(np.c_[np.interp(s, l['s'], l['p'][:, 0]), np.interp(s, l['s'], l['p'][:, 1])])
        Y.append(np.interp(s, l['s'], l['y']))
        W.append(np.full(n, l['width'] / 2))
    P, Y, W = np.concatenate(P), np.concatenate(Y), np.concatenate(W)
    cell = area['cell']
    flat = 1.5 * cell    # the level strip must cover whole terrain cells next to the road
    seed = flat + 2 * cell   # the banks start from true distances, so that the grid does not show in them
    mask = np.zeros(H.shape, bool)
    q = np.round((P - [area['x0'], area['z0']]) / cell).astype(int)
    mask[q[:, 1], q[:, 0]] = True
    reach = W.max() + seed
    mask = nd.distance_transform_edt(~mask) * cell < reach + cell
    r, c = np.nonzero(mask)
    d, i = cKDTree(P).query(np.c_[area['x0'] + c * cell, area['z0'] + r * cell], k=24, distance_upper_bound=reach)
    ok = np.isfinite(d)
    i = np.where(ok, i, 0)
    side = np.where(ok, np.maximum(d - W[i], 0), 1e6)
    w = np.where(ok, 1 / (.3 + side) ** 3, 0)
    any_ = (side <= seed).any(1)
    side, w, i, r, c = side[any_], w[any_], i[any_], r[any_], c[any_]
    level = (w * Y[i]).sum(1) / w.sum(1) - SINK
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
    # banks of embankments first, then cuts: where two roads disagree, no land stands above the lower one
    G = np.minimum(np.maximum(H.astype(np.float32), lower), upper).astype(float)
    # a bank only reaches so far: farther out the land keeps its own shape, gorges and cliffs included
    strip = np.ones(H.shape, bool)
    strip[r[near], c[near]] = False
    t = np.clip((nd.distance_transform_edt(strip) * cell - banks['full']) / (banks['end'] - banks['full']), 0, 1)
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


def road_entry(l, style):
    lift = RIVER_LIFT if l['cls'] == RIVER else style['lift']
    pavement = style['pavement']
    paved = l['cls'] != RIVER and not l['bridge'] and l['name_cls'] in pavement['classes'] and l['urban'].mean() > .5
    return dict(cls=l['name_cls'], name=l['name'], bridge=l['bridge'], width=l['width'],
                urban=bool(l['urban'].mean() > .5), pavement=pavement['width'] if paved else 0,
                points=np.round(np.c_[l['p'][:, 0], l['y'] + lift, l['p'][:, 1]], 2).tolist())


def build(area):
    out = f"{BUILD}/{area['id']}"
    os.makedirs(out, exist_ok=True)
    H = terrain(area)
    ground = lambda x, z: nd.map_coordinates(
        H, [(z - area['z0']) / area['cell'], (x - area['x0']) / area['cell']], order=1, mode='nearest')
    style = json.load(open(HERE + '/road_style.json'))
    lines = load_lines(area)
    for l in lines:
        l['name_cls'] = CLASSES[l['cls']]
    nodes = roadnet.find_nodes(lines)
    roadnet.smooth_lines(lines, nodes, roadnet.make_chains(lines, nodes), style['smoothing'], style['step'])
    roadnet.taper_widths(lines, nodes)
    roadnet.set_heights(lines, nodes, ground)
    roadnet.clear_bridges(lines, nodes, style['clearance'], style['deck'])
    builder = roadmesh.Builder(lines, nodes, area, style, built_up(area), ground)
    builder.settle_heights()
    roadnet.report_clearance(lines, nodes, style['deck'])
    G = grade(carve(H, lines, area, style['riverBed']), lines, area, style['banks'])
    tiles, origin = builder.build()
    check(G, lines, area, builder.gaps)
    v = np.round(32768 + (G - CENTRE) * 100 * 128 / ZSCALE)
    if v.min() < 0 or v.max() > 65535:
        raise SystemExit('height range does not fit the landscape')
    Image.fromarray(v.astype(np.uint16)).save(out + '/heightmap.png')
    placed = save_meshes(tiles, origin, out)
    road_textures.write(out + '/textures')
    region = json.load(open(DATA + '/region.json', encoding='utf-8'))
    start = next(t['start'] for t in region['towns'] if t['id'] == area['towns'][0])[:2]
    level = float(nd.map_coordinates(G, [[(start[1] - area['z0']) / area['cell']], [(start[0] - area['x0']) / area['cell']]], order=1)[0])
    with open(out + '/area.json', 'w') as f:
        json.dump(dict(area, start=start, startHeight=round(level, 1), zCentre=CENTRE, zScale=ZSCALE, meshes=placed), f, indent=1)
    with open(out + '/roads.json', 'w', encoding='utf-8') as f:
        json.dump([road_entry(l, style) for l in lines], f, ensure_ascii=False, separators=(',', ':'))
    km = collections.Counter()
    for l in lines:
        km[CLASSES[l['cls']]] += l['s'][-1] / 1000
    print({k: round(x, 1) for k, x in km.items()}, 'meshes', len(placed))


if __name__ == '__main__':
    for a in json.load(open(HERE + '/areas.json')):
        build(a)
