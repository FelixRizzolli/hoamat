"""Looks for anything that stands in a lane: python pipeline/check_lanes.py [area]

Every upright surface of the built meshes is sampled and compared with the roads in roads.json. A car needs the
lane free from just above the asphalt up to its roof. Run it after build_area.py; it finds in seconds
what a test drive only finds by driving into it.
"""
import collections, json, os, struct, sys
from concurrent.futures import ProcessPoolExecutor
import numpy as np
import shapely
from scipy.spatial import cKDTree

LOW, HIGH, EDGE, STEP = .12, 2.0, .45, .4
TALL = 4.            # lorries and buses: for the check, and for clear() where a survey is used
SKIP = {'Border', 'Far', 'River'}
# what a car may stand on: only its upright faces are in the way. Everything else counts with every face, also cables and nets
GROUND = {'M_Asphalt', 'M_Shoulder', 'M_Pavement', 'M_Kerb', 'M_Concrete', 'M_Terrain', 'M_Markings', 'M_Gravel', 'M_Ballast',
          'M_Pitch', 'M_Paint', 'M_Water'}


def triangles(path):
    """Corner points of every triangle and the names of the materials."""
    raw = open(path, 'rb').read()
    size = struct.unpack('<I', raw[12:16])[0]
    head, blob = json.loads(raw[20:20 + size]), raw[28 + size:]

    def read(k):
        o = head['accessors'][k]
        at = head['bufferViews'][o['bufferView']].get('byteOffset', 0)
        kind, n = {5126: ('<f4', 3), 5125: ('<u4', 1)}[o['componentType']]
        return np.frombuffer(blob, kind, o['count'] * n, at).reshape(-1, n)
    for prim in head['meshes'][0]['primitives']:
        pos, idx = read(prim['attributes']['POSITION']), read(prim['indices']).reshape(-1, 3)
        yield head['materials'][prim['material']]['name'], pos[idx].astype(float)


def samples(tri):
    """Points on the triangles, not more than STEP apart, and the triangle each belongs to."""
    side = np.linalg.norm(tri - np.roll(tri, 1, axis=1), axis=2).max(1)
    n = np.maximum(np.ceil(side / STEP).astype(int), 1)
    for k in np.unique(n):
        which = np.flatnonzero(n == k)
        a, b = np.meshgrid(np.arange(k + 1), np.arange(k + 1))
        ok = a + b <= k
        w = np.c_[a[ok], b[ok], k - a[ok] - b[ok]] / k
        yield np.einsum('wc,tcd->twd', w, tri[which]).reshape(-1, 3), np.repeat(which, len(w))


class Lanes:
    """The free space above all roads. roads: (points x y z, half width) of each."""

    def __init__(self, roads, thin=False, high=HIGH):
        self.thin = thin        # look at thin and level parts too (cables, nets, beams)
        self.high = TALL if thin else high
        out = []
        for i, (p, half) in enumerate(roads):
            s = np.r_[0, np.cumsum(np.hypot(*np.diff(p[:, ::2], axis=0).T))]
            if s[-1] < 1:
                continue
            u = np.linspace(0, s[-1], int(s[-1]) + 1)
            q = np.column_stack([np.interp(u, s, p[:, k]) for k in range(3)])
            t = np.gradient(q, axis=0)
            t /= np.maximum(np.hypot(t[:, 0], t[:, 2]), 1e-6)[:, None]
            out.append(np.column_stack([q, t, np.interp(u, s, half), np.full(len(q), i)]))
        a = np.concatenate(out)
        self.p, self.t, self.half, self.road = a[:, :3], a[:, 3:6], a[:, 6], a[:, 7].astype(int)
        self.tree = cKDTree(self.p * [1, 2, 1])

    def hits(self, kind, material, tri):
        """Yields (triangles, points, roads, heights above the road) of everything that stands in a lane."""
        face = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
        keep = (np.ptp(tri[:, :, 1], axis=1) > LOW) & (np.abs(face[:, 1]) < .8 * np.linalg.norm(face, axis=1))
        if kind == 'Tunnel' and material in ('M_Concrete', 'M_Kerb'):      # the walkways too, but never the asphalt
            keep |= True
        if self.thin and material not in GROUND:
            keep |= True
        index = np.flatnonzero(keep)
        if not len(index):
            return
        for q, which in samples(tri[index]):
            near = self.tree.query(q * [1, 2, 1], k=6, distance_upper_bound=9)[1]
            for k in near.T:
                ok = np.flatnonzero(k < len(self.p))
                k = k[ok]
                d, t = q[ok] - self.p[k], self.t[k]
                along = d[:, 0] * t[:, 0] + d[:, 2] * t[:, 2]
                side = np.abs(d[:, 2] * t[:, 0] - d[:, 0] * t[:, 2])
                up = d[:, 1] - along * t[:, 1]
                bad = np.flatnonzero((np.abs(along) < .8) & (side < self.half[k] - EDGE) & (up > LOW) & (up < self.high))
                if len(bad):
                    yield index[which[ok[bad]]], q[ok[bad]], self.road[k[bad]], up[bad]


def clear(tiles, origin, lanes):
    """Takes everything out of the meshes that stands in a lane, such as the support wall of a road beside it."""
    gone = 0
    for key, mesh in tiles.items():
        if key[0] in SKIP or key[0] == 'Place':
            continue
        for material, part in mesh.parts.items():
            pos, idx = np.concatenate(part['pos']), np.concatenate(part['idx'])
            if not len(idx):
                continue
            bad = np.zeros(len(idx), bool)
            for which, *_ in lanes.hits(key[0], material, pos[idx] + origin[key]):
                bad[which] = True
            part['idx'] = [idx[~bad]]
            gone += int(bad.sum())
    return gone


def load(name):
    root = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'build', name)
    area = json.load(open(root + '/area.json', encoding='utf-8'))
    return root, area, [l for l in json.load(open(root + '/roads.json', encoding='utf-8')) if l['cls'] not in ('rail', 'river')]


def half_widths(l):
    """Half the width at every point: roads with a survey have their own list."""
    return np.array(l.get('widths') or [l['width']] * len(l['points']), float) / 2


def surface(tri, q):
    """Height of the triangles at the points q (x, z, wanted height), the nearest within 1.2 m, else nan."""
    face = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
    tri = tri[np.abs(face[:, 1]) > .5 * np.linalg.norm(face, axis=1)]
    out = np.full(len(q), np.nan)
    if not len(tri):
        return out
    low, high = tri.min(1), tri.max(1)
    tree = shapely.STRtree(shapely.box(low[:, 0], low[:, 2], high[:, 0], high[:, 2]))
    i, j = tree.query(shapely.points(q[:, 0], q[:, 1]), predicate='intersects')
    a, b, c = tri[j, 0], tri[j, 1], tri[j, 2]
    d = (b[:, 2] - c[:, 2]) * (a[:, 0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (a[:, 2] - c[:, 2])
    x, z = q[i, 0] - c[:, 0], q[i, 1] - c[:, 2]
    u = ((b[:, 2] - c[:, 2]) * x + (c[:, 0] - b[:, 0]) * z) / d
    v = ((c[:, 2] - a[:, 2]) * x + (a[:, 0] - c[:, 0]) * z) / d
    y = u * a[:, 1] + v * b[:, 1] + (1 - u - v) * c[:, 1]
    ok = (np.minimum(u, v) > -1e-3) & (u + v < 1.001) & (np.abs(y - q[i, 2]) < 1.2)
    i, y = i[ok], y[ok]
    order = np.argsort(y)            # a car stands on the highest one
    out[i[order]] = y[order]
    return out


def floor(job):
    """The surface along the middle of both lanes of some roads, every half metre."""
    name, k, n = job
    root, area, lines = load(name)
    q, tag = [], []
    for i, l in enumerate(lines):
        p = np.array(l['points'], float)
        s = np.r_[0, np.cumsum(np.hypot(*np.diff(p[:, ::2], axis=0).T))]
        u = np.arange(.25, s[-1], .5)
        c = np.column_stack([np.interp(u, s, p[:, a]) for a in range(3)])
        if len(u) < 4:
            continue
        t = np.gradient(c, axis=0)
        t /= np.maximum(np.hypot(t[:, 0], t[:, 2]), 1e-6)[:, None]
        for side in (-1, 1):
            off = side * (l['width'] / 4 if l['width'] >= 4.6 else .7)
            q.append(np.c_[c[:, 0] - t[:, 2] * off, c[:, 2] + t[:, 0] * off, c[:, 1]])
            tag.append(np.c_[np.full(len(u), i), np.full(len(u), side), u])
    q, tag = np.concatenate(q), np.concatenate(tag)
    mine = np.flatnonzero((q[:, 1] // 1000).astype(int) % n == k)      # strips of land
    q, tag = q[mine], tag[mine]
    best = np.full(len(q), np.nan)
    for m in area['meshes']:
        if m['kind'] in SKIP:
            continue
        for _, tri in triangles(f"{root}/meshes/{m['name']}.glb"):
            tri = tri + m['origin']
            box = tri.min((0, 1)), tri.max((0, 1))
            near = np.flatnonzero((q[:, 0] > box[0][0]) & (q[:, 0] < box[1][0]) & (q[:, 1] > box[0][2]) & (q[:, 1] < box[1][2]))
            if len(near):
                best[near] = np.fmax(best[near], surface(tri, q[near]))
    bad = []
    hole = np.isnan(best)
    bad += [('hole', *q[a], *tag[a], 0.) for a in np.flatnonzero(hole)]
    # a step: the road rises or falls much more over half a metre than its line does
    same = (np.diff(tag[:, 0]) == 0) & (np.diff(tag[:, 1]) == 0) & (np.diff(tag[:, 2]) < .6)
    step = np.abs(np.diff(best) - np.diff(q[:, 2]))
    bad += [('step', *q[a], *tag[a], float(step[a])) for a in np.flatnonzero(same & (step > .06))]
    return bad


def look(job):
    name, part = job
    root, area, lines = load(name)
    lanes = Lanes([(np.array(l['points'], float), half_widths(l)) for l in lines], thin=True)
    found = []
    for m in part:
        for material, tri in triangles(f"{root}/meshes/{m['name']}.glb"):
            for _, q, road, up in lanes.hits(m['kind'], material, tri + m['origin']):
                found += [(*v.round(1).tolist(), int(i), m['kind'] + ' ' + material, round(float(u), 2))
                          for v, i, u in zip(q, road, up)]
    return found


def main(name='auer-montan'):
    root, area, lines = load(name)
    meshes = [m for m in area['meshes'] if m['kind'] not in SKIP]
    n = 6
    with ProcessPoolExecutor(n) as pool:
        found = sum(pool.map(look, [(name, meshes[k::n]) for k in range(n)]), [])
        rough = sum(pool.map(floor, [(name, k, n) for k in range(n)]), [])
    places = collections.defaultdict(list)
    for x, y, z, i, what, up in found:
        places[i, round(x / 12), round(z / 12)].append((x, y, z, what, up))
    for (i, _, _), hits in sorted(places.items(), key=lambda v: -len(v[1])):
        l = lines[i]
        what = ', '.join(f'{k} {n}x' for k, n in collections.Counter(h[3] for h in hits).most_common(3))
        kind = 'tunnel' if l['tunnel'] else 'bridge' if l['bridge'] else 'road'
        print(f"{hits[0][0]} {hits[0][2]}  {l['cls']} {kind} {l['name'][:30]}: {what}, up to {max(h[4] for h in hits)} m")
    print(len(places), 'places with something in a lane')
    for kind in ('hole', 'step'):
        spots = collections.defaultdict(list)
        for b in rough:
            if b[0] == kind:
                spots[b[4], round(b[1] / 12), round(b[2] / 12)].append(b)
        for (i, _, _), hits in sorted(spots.items(), key=lambda v: -len(v[1]) - v[1][0][7]):
            l = lines[int(i)]
            print(f"{kind} {hits[0][1]:.1f} {hits[0][2]:.1f}  {l['cls']} {'tunnel' if l['tunnel'] else 'bridge' if l['bridge'] else 'road'} "
                  f"{l['name'][:30]}: {len(hits)}x, {max(h[7] for h in hits):.2f} m")
        print(len(spots), f'places with a {kind} in the road')


if __name__ == '__main__':
    main(*sys.argv[1:])
