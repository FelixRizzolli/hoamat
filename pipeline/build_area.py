"""Build one detailed area for Unreal: graded terrain plus road, rail, river and bridge meshes.

    python pipeline/fetch_dtm.py      once, downloads the 2.5 m terrain
    python pipeline/build_area.py     writes build/<area>/

Output: heightmap.png (16 bit), area.json (what the Unreal import needs), roads.json (centre lines
for placing props) and meshes/*.glb. Coordinates as in build.py: metres, x east, y up, z south.
"""
import collections, json, math, os, shutil, struct
import numpy as np
from PIL import Image
from pyproj import Transformer
from scipy import ndimage as nd
from scipy.spatial import cKDTree

HERE = os.path.dirname(os.path.abspath(__file__))
RAW, DATA, BUILD = HERE + '/../raw', HERE + '/../web/data', HERE + '/../build'
CRS = '+proj=tmerc +lat_0=46.5 +lon_0=11.35 +k=1 +x_0=0 +y_0=0 +ellps=WGS84'
CLASSES = ['motorway', 'trunk', 'primary', 'secondary', 'tertiary', 'unclassified', 'residential',
           'service', 'pedestrian', 'footway', 'cycleway', 'rail', 'river']
RAIL, RIVER = 11, 12
STEP = 4.0          # distance between cross sections
LIFT = 0.12         # road surface above the graded terrain
SINK = 0.10         # graded terrain below the smoothed centre line
SLOPE = 7.0         # width of the embankment that blends back into the terrain
RIVER_LIFT = 0.25
DECK = 1.2          # bridge deck thickness
TILE = 1275.0       # one mesh per tile and kind, same size as a landscape component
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


def resample(p):
    d = np.r_[0, np.cumsum(np.hypot(*np.diff(p, axis=0).T))]
    s = np.unique(np.r_[np.linspace(0, d[-1], max(2, int(math.ceil(d[-1] / STEP)) + 1)), d])
    s = s[np.r_[True, np.diff(s) > .3]]
    s[-1] = d[-1]
    return np.c_[np.interp(s, d, p[:, 0]), np.interp(s, d, p[:, 1])], s


def smooth(s, y, sigma):
    """Gaussian smoothing over a distance in metres, independent of the point spacing."""
    u = np.linspace(0, s[-1], max(2, int(s[-1]) + 1))
    return np.interp(s, u, nd.gaussian_filter1d(np.interp(u, s, y), sigma * (len(u) - 1) / s[-1], mode='nearest'))


def bend(y, s, start, end, reach=30.):
    """Move both ends to the wanted heights and fade the change out along the line."""
    reach = min(reach, s[-1] / 2)
    return y + (start - y[0]) * np.clip(1 - s / reach, 0, 1) + (end - y[-1]) * np.clip(1 - (s[-1] - s) / reach, 0, 1)


def set_heights(lines, ground):
    for l in lines:
        l['p'], l['s'] = resample(l['p'])
        y = ground(l['p'][:, 0], l['p'][:, 1])
        if l['cls'] == RIVER:
            y = nd.uniform_filter1d(nd.minimum_filter1d(y, 9), 15, mode='nearest')
        elif not l['bridge']:
            y = bend(smooth(l['s'], y, 12), l['s'], y[0], y[-1])
        l['y'] = y
    # side roads and joints meet the line they connect to
    solid = [l for l in lines if not l['bridge'] and l['cls'] != RIVER]
    pts = np.concatenate([l['p'] for l in solid])
    hs = np.concatenate([l['y'] for l in solid])
    own = np.concatenate([np.full(len(l['p']), i) for i, l in enumerate(solid)])
    tree = cKDTree(pts)

    def meet(q, y, me):
        k = [j for j in tree.query_ball_point(q, 3.) if own[j] != me and abs(hs[j] - y) < 2.5]
        return float(np.mean(hs[k])) if k else y
    ends = [(meet(l['p'][0], l['y'][0], i), meet(l['p'][-1], l['y'][-1], i)) for i, l in enumerate(solid)]
    for l, (a, b) in zip(solid, ends):
        l['y'] = bend(l['y'], l['s'], (a + l['y'][0]) / 2, (b + l['y'][-1]) / 2)
    # bridges run straight between the roads at their ends, also across several pieces
    key = lambda q: (round(q[0]), round(q[1]))
    fixed = {}
    for l in solid:
        fixed[key(l['p'][0])], fixed[key(l['p'][-1])] = l['y'][0], l['y'][-1]
    spans = [l for l in lines if l['bridge'] and l['cls'] != RIVER]
    links, height = collections.defaultdict(list), {}
    for l in spans:
        a, b, w = key(l['p'][0]), key(l['p'][-1]), 1 / max(1, l['s'][-1])
        links[a].append((b, w))
        links[b].append((a, w))
        height.setdefault(a, fixed.get(a, l['y'][0]))
        height.setdefault(b, fixed.get(b, l['y'][-1]))
    free = [k for k in links if k not in fixed and len(links[k]) > 1]
    for _ in range(300):
        for k in free:
            height[k] = sum(height[o] * w for o, w in links[k]) / sum(w for _, w in links[k])
    for l in spans:
        a, b = height[key(l['p'][0])], height[key(l['p'][-1])]
        l['y'] = a + (b - a) * l['s'] / l['s'][-1]


def grade(H, lines, area):
    """Level the terrain under every road and railway and blend it back at the sides."""
    P, Y, W = [], [], []
    for l in lines:
        if l['bridge'] or l['cls'] == RIVER:
            continue
        n = max(2, int(l['s'][-1]) + 1)
        s = np.linspace(0, l['s'][-1], n)
        P.append(np.c_[np.interp(s, l['s'], l['p'][:, 0]), np.interp(s, l['s'], l['p'][:, 1])])
        Y.append(np.interp(s, l['s'], l['y']))
        W.append(np.full(n, l['width'] / 2))
    P, Y, W = np.concatenate(P), np.concatenate(Y), np.concatenate(W)
    cell = area['cell']
    flat = 1.5 * cell   # the level strip must cover whole terrain cells next to the road
    mask = np.zeros(H.shape, bool)
    q = np.round((P - [area['x0'], area['z0']]) / cell).astype(int)
    mask[q[:, 1], q[:, 0]] = True
    reach = W.max() + flat + SLOPE
    mask = nd.distance_transform_edt(~mask) * cell < reach + cell
    r, c = np.nonzero(mask)
    d, i = cKDTree(P).query(np.c_[area['x0'] + c * cell, area['z0'] + r * cell], k=12, distance_upper_bound=reach)
    ok = np.isfinite(d)
    i = np.where(ok, i, 0)
    side = np.where(ok, np.maximum(d - W[i], 0), 1e6)
    w = np.where(ok, 1 / (.3 + side) ** 3, 0)
    any_ = ok.any(1)
    level = (w * Y[i]).sum(1)[any_] / w.sum(1)[any_] - SINK
    near = side.min(1)[any_]
    t = np.clip((near - flat) / SLOPE, 0, 1)
    t = t * t * (3 - 2 * t)
    r, c = r[any_], c[any_]
    G = H.copy()
    G[r, c] = level * (1 - t) + H[r, c] * t
    print('graded cells', len(r), 'largest change', round(float(np.abs(G - H).max()), 1), 'm')
    return G


def sections(l):
    """Left and right edge of every cross section."""
    t = np.gradient(l['p'], axis=0)
    t /= np.maximum(np.hypot(*t.T), 1e-6)[:, None]
    n = np.c_[-t[:, 1], t[:, 0]]    # points to the right when looking along the line (z is south)
    return l['p'] - n * l['width'] / 2, l['p'] + n * l['width'] / 2


def lift(l):
    # a more important road lies slightly higher, so overlapping surfaces do not flicker
    return RIVER_LIFT if l['cls'] == RIVER else LIFT + .012 * (RIVER - l['cls'])


class Mesh:
    def __init__(self):
        self.parts = collections.defaultdict(lambda: ([], [], [], []))
        self.count = collections.Counter()

    def strip(self, material, a, b, ua, ub, v, flip=False):
        """Quads between two polylines a and b (n x 3)."""
        pos, uv, nor, idx = self.parts[material]
        n, k = len(a), self.count[material]
        t = np.gradient(a, axis=0)
        m = np.cross(b - a, t) * (-1 if flip else 1)
        m /= np.maximum(np.linalg.norm(m, axis=1), 1e-9)[:, None]
        pos += [a, b]
        nor += [m, m]
        uv += [np.c_[np.full(n, ua), v], np.c_[np.full(n, ub), v]]
        i = np.arange(n - 1) + k
        q = np.stack([i, i + n, i + 1, i + n, i + n + 1, i + 1], 1)
        idx.append((q if not flip else q[:, ::-1]).ravel())
        self.count[material] += 2 * n

    def save(self, path):
        blob, views, acc, prims, mats = b'', [], [], [], []

        def add(a, target, kind, comp):
            nonlocal blob
            raw = a.tobytes()
            views.append(dict(buffer=0, byteOffset=len(blob), byteLength=len(raw), target=target))
            blob += raw + b'\0' * (-len(raw) % 4)
            o = dict(bufferView=len(views) - 1, componentType=comp, count=len(a), type=kind)
            if kind == 'VEC3':
                o.update(min=a.min(0).tolist(), max=a.max(0).tolist())
            acc.append(o)
            return len(acc) - 1
        for name, (pos, uv, nor, idx) in self.parts.items():
            f = lambda parts: np.concatenate(parts).astype('<f4')
            attr = dict(POSITION=add(f(pos), 34962, 'VEC3', 5126), NORMAL=add(f(nor), 34962, 'VEC3', 5126),
                        TEXCOORD_0=add(f(uv), 34962, 'VEC2', 5126))
            i = add(np.concatenate(idx).astype('<u4'), 34963, 'SCALAR', 5125)
            prims.append(dict(attributes=attr, indices=i, material=len(mats)))
            mats.append(dict(name=name))
        name = os.path.splitext(os.path.basename(path))[0]
        doc = json.dumps(dict(asset=dict(version='2.0'), scene=0, scenes=[dict(nodes=[0])],
                              nodes=[dict(mesh=0, name=name)], meshes=[dict(name=name, primitives=prims)],
                              materials=mats, accessors=acc, bufferViews=views,
                              buffers=[dict(byteLength=len(blob))])).encode()
        doc += b' ' * (-len(doc) % 4)
        with open(path, 'wb') as f:
            f.write(struct.pack('<4sII', b'glTF', 2, 28 + len(doc) + len(blob)))
            f.write(struct.pack('<I4s', len(doc), b'JSON') + doc)
            f.write(struct.pack('<I4s', len(blob), b'BIN\0') + blob)


def build_meshes(lines, area, out):
    tiles = collections.defaultdict(Mesh)
    origin = {}
    for l in lines:
        kind = 'River' if l['cls'] == RIVER else 'Bridge' if l['bridge'] else 'Rail' if l['cls'] == RAIL else 'Road'
        top = {'River': 'M_Water', 'Rail': 'M_Ballast'}.get(kind, 'M_Ballast' if l['cls'] == RAIL else 'M_Asphalt')
        L, R = sections(l)
        y = l['y'] + lift(l)
        mid = (l['p'][:-1] + l['p'][1:]) / 2
        tile = np.floor((mid - [area['x0'], area['z0']]) / TILE).astype(int)
        i = 0
        while i < len(tile):
            j = i
            while j < len(tile) and (tile[j] == tile[i]).all():
                j += 1
            tx, tz = tile[i].tolist()
            ref = np.array([area['x0'] + (tx + .5) * TILE, 0, area['z0'] + (tz + .5) * TILE])
            key = (kind, tx, tz)
            origin.setdefault(key, np.array([ref[0], round(float(y[i])), ref[2]]))
            m, o, k = tiles[key], origin[key], slice(i, j + 1)
            a = np.c_[L[k, 0], y[k], L[k, 1]] - o
            b = np.c_[R[k, 0], y[k], R[k, 1]] - o
            v, w = l['s'][k], l['width']
            m.strip(top, a, b, 0, w, v)
            if kind == 'Bridge':
                down = np.array([0, DECK, 0])
                m.strip('M_Concrete', a - down, a, 0, DECK, v)
                m.strip('M_Concrete', b, b - down, 0, DECK, v)
                m.strip('M_Concrete', b - down, a - down, 0, w, v)
            i = j
    shutil.rmtree(out + '/meshes', ignore_errors=True)
    os.makedirs(out + '/meshes')
    placed = []
    for (kind, tx, tz), m in sorted(tiles.items()):
        name = f'SM_{kind}_{tx:02d}_{tz:02d}'
        m.save(f'{out}/meshes/{name}.glb')
        placed.append(dict(name=name, kind=kind, origin=origin[kind, tx, tz].tolist()))
    return placed


def check(H, lines, area):
    """How often does the terrain stick out of a road?"""
    f = lambda x, z: nd.map_coordinates(H, [(z - area['z0']) / area['cell'], (x - area['x0']) / area['cell']], order=1)
    gaps = []
    for l in lines:
        if l['bridge'] or l['cls'] == RIVER:
            continue
        L, R = sections(l)
        for e in (L, l['p'], R):
            gaps.append(l['y'] + lift(l) - f(e[:, 0], e[:, 1]))
    g = np.concatenate(gaps)
    print(f'terrain above road: {(g < 0).mean():.2%}, road floating over 0.5 m: {(g > .5).mean():.2%}')
    steep = [np.abs(np.diff(l['y']) / np.diff(l['s'])) for l in lines if l['cls'] < 7 and not l['bridge']]
    print('road gradient, 99th percentile', f'{np.percentile(np.concatenate(steep), 99):.0%}')


def build(area):
    out = f"{BUILD}/{area['id']}"
    os.makedirs(out, exist_ok=True)
    H = terrain(area)
    ground = lambda x, z: nd.map_coordinates(
        H, [(z - area['z0']) / area['cell'], (x - area['x0']) / area['cell']], order=1, mode='nearest')
    lines = load_lines(area)
    set_heights(lines, ground)
    G = grade(H, lines, area)
    check(G, lines, area)
    v = np.round(32768 + (G - CENTRE) * 100 * 128 / ZSCALE)
    if v.min() < 0 or v.max() > 65535:
        raise SystemExit('height range does not fit the landscape')
    Image.fromarray(v.astype(np.uint16)).save(out + '/heightmap.png')
    placed = build_meshes(lines, area, out)
    region = json.load(open(DATA + '/region.json', encoding='utf-8'))
    start = next(t['start'] for t in region['towns'] if t['id'] == area['towns'][0])[:2]
    level = float(nd.map_coordinates(G, [[(start[1] - area['z0']) / area['cell']], [(start[0] - area['x0']) / area['cell']]], order=1)[0])
    with open(out + '/area.json', 'w') as f:
        json.dump(dict(area, start=start, startHeight=round(level, 1), zCentre=CENTRE, zScale=ZSCALE, meshes=placed), f, indent=1)
    with open(out + '/roads.json', 'w', encoding='utf-8') as f:
        json.dump([dict(cls=CLASSES[l['cls']], name=l['name'], bridge=l['bridge'], width=l['width'],
                        points=np.round(np.c_[l['p'][:, 0], l['y'] + lift(l), l['p'][:, 1]], 2).tolist())
                   for l in lines], f, ensure_ascii=False, separators=(',', ':'))
    km = collections.Counter()
    for l in lines:
        km[CLASSES[l['cls']]] += l['s'][-1] / 1000
    print({k: round(x, 1) for k, x in km.items()}, 'meshes', len(placed))


if __name__ == '__main__':
    for a in json.load(open(HERE + '/areas.json')):
        build(a)
