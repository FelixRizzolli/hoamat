"""Rock faces, nets and rockfall fences beside measured roads: python pipeline/build_rock.py [area] [--textures]

Second step after build_measured.py: reads build/<area>/ (roads.json, heightmap.png) and the survey, writes build/<area>/rock/.
The road meshes are not touched, so the rock can be built and imported again on its own.

    meshes/SM_Rock_<x>_<z>.glb          one piece per 160 m; _L1 and _L2 are its coarser levels, _Hit is only for collision
    meshes/SM_Net_<x>_<z>.glb           nets, posts and ropes, without collision
    heightmap.png                       the terrain, lowered below the rock
    rock.json                           list of the pieces with their places
"""
import json, os, shutil, sys, time
import numpy as np
from PIL import Image
from scipy import ndimage as nd
from scipy.spatial import cKDTree

import build_area, check_lanes, measured, measured_props, measured_rock, measured_textures, roadnet
from glb import Mesh

PIECE = 160.
# how far (m) the triangles may be away from the shape: beside the road, and more per metre of distance from it
LEVELS = dict(L0=(.22, .025), L1=(.45, .03), L2=(1.1, .05), Hit=(.3, .04))


class Pieces:
    """Collects the meshes, with the same functions as roadmesh.Builder as far as measured_rock needs them."""

    def __init__(self, land):
        self.land, self.tiles, self.origin = land, {}, {}

    def here(self, p, margin=0):
        return np.ones(len(np.atleast_2d(p)), bool)

    def emit(self, kind, material, pos, nor, uv, tri):
        """Every triangle goes to the piece its middle lies in."""
        kind = 'Net' if kind == 'Rock' and material != 'M_Rock' else kind
        at = np.floor(pos[tri].mean(1)[:, [0, 2]] / PIECE).astype(int)
        for x, z in np.unique(at, axis=0):
            mine = tri[(at == [x, z]).all(1)]
            used, new = np.unique(mine, return_inverse=True)
            key = kind, int(x), int(z)
            if key not in self.tiles:
                self.tiles[key] = Mesh()
                # all levels of a piece share one origin
                self.origin.setdefault((int(x), int(z)), np.array([(x + .5) * PIECE, round(float(pos[mine[0, 0], 1])), (z + .5) * PIECE]))
            self.tiles[key].add(material, pos[used] - self.origin[int(x), int(z)], nor[used], [u[used] for u in uv], new.reshape(-1, 3))


def curtain(b, kind, P, tri, calm, depth=5.):
    """From the rim of a steep side straight down into the terrain, so that no gap shows where the two meet."""
    width, flat = P.shape[1], P.reshape(-1, 3)
    e = measured_rock.rim(tri, width)
    # the triangle at every edge tells which side is outside
    owner = {}
    for t in tri:
        for i in range(3):
            owner[tuple(sorted((t[i], t[i - 1])))] = t
    pos, nor = [], []
    for i, k in e[(calm.reshape(-1)[e] > .02).any(1)]:      # at a seam the other side closes the gap
        a, c = flat[i], flat[k]
        out = np.array([a[2] - c[2], 0, c[0] - a[0]])
        size = np.linalg.norm(out)
        if size < 1e-6:
            continue
        inner = flat[owner[i, k]].mean(0) - (a + c) / 2
        out *= (1 if out @ inner < 0 else -1) / size
        down = np.array([0, depth, 0])
        if np.cross(c - a, -down) @ out < 0:       # the front looks outwards
            a, c = c, a
        pos += [a, c, a - down, c - down]
        nor += [out] * 4
    if pos:
        n = np.arange(0, len(pos), 4)[:, None]
        b.emit(kind, 'M_Rock', np.array(pos), np.array(nor), [np.zeros((len(pos), 2))], (n + [[0, 1, 2, 1, 3, 2]]).reshape(-1, 3))


def grid(b, kind, material, face, tol, rim=True):
    P, n = face['p'], face['n']
    tri = measured_rock.thin(P, face['ok'], tol)
    tri = tri[(tri < P.shape[0] * P.shape[1]).all(1)]
    if rim:
        P = P.copy()
        P[:, 0, 1] -= .5        # its foot stands in the shoulder, not on it
    uv = face.get('uv')
    b.emit(kind, material, P.reshape(-1, 3), n.reshape(-1, 3), [np.zeros((P.shape[0] * P.shape[1], 2)) if uv is None else uv.reshape(-1, 2)], tri)
    if rim:
        curtain(b, kind, P, tri, face['calm'])
    return len(tri)


def retaining(b, face, f, shoulder, look='M_Concrete'):
    """The road build sets a plain wall at the end of its shoulder where the land falls away. It ends above ground where the
    rock is lower than the terrain was; this one stands in front of it and goes on down into the rock."""
    r, P = f['road'], face['p']
    half, s = r.at(face['s'], r.w) / 2, face['s']
    edge = r.at(s, r.y) + r.at(s, r.slope) * f['sign'] * half - .15
    near = face['off'] < shoulder + .7
    foot = np.where(near & face['ok'], P[:, :, 1], 1e9).min(1)
    line = np.c_[r.at(s, r.p[:, 0]), r.at(s, r.p[:, 1])]
    out = roadnet.normals_of(np.gradient(line, axis=0)) * f['sign']
    out /= np.maximum(np.hypot(*out.T), 1e-9)[:, None]
    q = line + out * (half + shoulder + .03)[:, None]
    high = (edge - foot > 1.) & (foot < 1e8)
    for k in np.flatnonzero(high[:-1] & high[1:]):
        low, ya, yb = min(foot[k], foot[k + 1]) - .6, edge[k], edge[k + 1]
        pos = np.array([[q[k, 0], ya, q[k, 1]], [q[k + 1, 0], yb, q[k + 1, 1]], [q[k, 0], low, q[k, 1]], [q[k + 1, 0], low, q[k + 1, 1]]])
        n = (out[k] + out[k + 1]) / 2
        uv = np.array([[s[k], 0], [s[k + 1], 0], [s[k], ya - low], [s[k + 1], yb - low]])
        for kind in ('RockL0', 'RockL1', 'RockL2', 'RockHit'):
            b.emit(kind, look, pos, np.tile([n[0], 0, n[1]], (4, 1)), [uv], facing(pos, [[0, 1, 2], [1, 3, 2]], [n[0], 0, n[1]]))


def facing(pos, tri, n):
    """The triangles turned so that their front looks along n."""
    tri = np.array(tri)
    a, b, c = pos[tri[0]]
    return tri if np.cross(b - a, c - a) @ np.asarray(n) > 0 else tri[:, ::-1]


def settle(G, area, b, faces, rim, edge, most=4., deep=9., spare=1.5):
    """Lower the terrain wherever it still comes through the rock. Unreal splits a square from (row, column) to (row + 1,
    column + 1). Beside roads the ground stays: the terrain carries the road there."""
    rng, points = np.random.default_rng(1), []
    for (kind, x, z), mesh in b.tiles.items():
        if kind not in ('RockL0', 'RockL1') or 'M_Rock' not in mesh.parts:
            continue
        part, base = mesh.parts['M_Rock'], 0
        pos, idx = np.concatenate(part['pos']), np.concatenate(part['idx'])
        v = (pos + b.origin[x, z])[idx]
        n = np.cross(v[:, 1] - v[:, 0], v[:, 2] - v[:, 0])
        size = np.linalg.norm(n, axis=1)
        good = np.abs(n[:, 1]) > .12 * size         # the curtains stand in the ground on purpose
        v, size = v[good], size[good]
        k = np.repeat(np.arange(len(v)), np.clip(np.ceil(size / .3), 1, 80).astype(int))
        u = rng.random((len(k), 2))
        u[u.sum(1) > 1] = 1 - u[u.sum(1) > 1]
        points += [v[k, 0] + (v[k, 1] - v[k, 0]) * u[:, :1] + (v[k, 2] - v[k, 0]) * u[:, 1:], v.reshape(-1, 3)]
    p = np.concatenate(points)
    p = p[cKDTree(rim).query(p[:, [0, 2]], distance_upper_bound=.8)[0] > .8]
    c, r = (p[:, 0] - area['x0']) / area['cell'], (p[:, 2] - area['z0']) / area['cell']
    i, j = np.floor(r).astype(int), np.floor(c).astype(int)
    inside = (i >= 0) & (j >= 0) & (i < G.shape[0] - 1) & (j < G.shape[1] - 1)
    p, i, j, v, u = p[inside], i[inside], j[inside], (r - np.floor(r))[inside], (c - np.floor(c))[inside]
    # corners and their shares in the triangle a point lies in
    upper = u > v
    corner = np.stack([np.ravel_multi_index(q, G.shape) for q in ((i, j), (np.where(upper, i, i + 1), np.where(upper, j + 1, j)), (i + 1, j + 1))], 1)
    share = np.stack([1 - np.maximum(u, v), np.abs(u - v), np.minimum(u, v)], 1)
    H, first = G.ravel(), G.ravel().copy()
    # below the middle of the rock it may go deeper than at the rim, where only the curtain covers the step
    full = np.zeros(G.shape, bool)
    full[i, j] = True
    lowest = first - np.where(nd.binary_erosion(full, np.ones((2, 2)), origin=(0, 0)).ravel(), deep, most)
    used = np.unique(corner)
    at = np.c_[used % G.shape[1], used // G.shape[1]] * area['cell'] + [area['x0'], area['z0']]
    near, k = faces.every.query(at, k=8)
    free = np.zeros(H.size, bool)
    free[used] = (near - faces.half[k]).min(1) > spare
    # at an open rim only a little, or the rim would stand in the air
    away = cKDTree(edge).query(at)[0] / area['cell']
    lowest[used] = np.maximum(lowest[used], first[used] - np.interp(away, [1., 2.4], [.6, deep]))
    may = share * free[corner]
    for _ in range(60):
        over = (H[corner] * share).sum(1) - p[:, 1] + .08
        k = np.flatnonzero((over > .01) & ((may ** 2).sum(1) > .02))
        if not len(k):
            break
        down = np.zeros(H.size)
        np.maximum.at(down, corner[k].ravel(), (over[k, None] * may[k] / (may[k] ** 2).sum(1)[:, None]).ravel())
        H = np.maximum(H - down, lowest)
    over = (H[corner] * share).sum(1) - p[:, 1]
    print('terrain settled at', int((H < first - .01).sum()), 'points; still above the rock by more than 5 cm: %.2f %%, 30 cm: %.2f %%, 1 m: %.2f %%'
          % tuple((over > t).mean() * 100 for t in (.05, .3, 1.)))
    return H.reshape(G.shape)


def close_gaps(survey, most=12.):
    """The survey cuts a steep side where it is gentler for a few metres. Such a gap would stay as a slot between two meshes:
    the heights above the road are interpolated across it (computed, not measured)."""
    count = 0
    for r in survey.roads:
        steep = sorted((b for b in r.barriers if b['type'] == 'steep_side'), key=lambda b: (b['side'], b['start']))
        kept = []
        for b in steep:
            a = kept[-1] if kept else None
            if a and a['side'] == b['side'] and a['step'] == b['step'] and a['offsets'] == b['offsets']:
                last = a['start'] + (len(a['heights']) - 1) * a['step']
                n = int(round((b['start'] - last) / a['step']))
                if 0 < n <= most / a['step'] and abs(last + n * a['step'] - b['start']) < 1e-3:
                    one, two = (np.array(h, float) for h in (a['heights'][-1], b['heights'][0]))
                    a['heights'] = list(a['heights']) + [one + (two - one) * k / n for k in range(1, n)] + list(b['heights'])
                    count += 1
                    continue
            kept.append(dict(b))
        r.barriers = [b for b in r.barriers if b['type'] != 'steep_side'] + kept
    print('gaps closed between steep sides:', count)


def soften(faces, wide=17, most=1.):
    """Below a retaining wall the land falls away. Single spurs that stand up there like thumbs are lowered to the slope beside
    them and widened (changed on purpose, not as measured)."""
    count = 0
    for f in faces.all:
        r, s = f['road'], f['s']
        edge = r.at(s, r.y)
        y = np.where(f['own'] & np.isfinite(f['y']), f['y'] - edge[:, None], np.nan)
        near = f['offs'] < 5
        fall = nd.median_filter((np.nan_to_num(np.nanmin(np.where(near, y, np.nan), axis=1), nan=0) < -most).astype(float), 9)
        fall = np.clip(nd.gaussian_filter1d(nd.maximum_filter1d(fall, 7), 3), 0, 1)
        if fall.max() < .1:
            continue
        full = np.where(np.isfinite(y), y, 0)
        cut = nd.grey_opening(full, size=(min(wide, len(s) // 2 * 2 - 1), 1), mode='nearest')
        cut = np.minimum(nd.gaussian_filter1d(cut, 2.5, axis=0, mode='nearest'), full)
        new = full + (cut - full) * fall[:, None]
        count += int((full - new > .5).sum())
        f['y'] = np.where(np.isfinite(y), new + edge[:, None], f['y'])
    print('spurs below walls lowered by more than 0.5 m at', count, 'points')


def taper(faces, ground, hidden=.35):
    """Let every steep side run into the terrain wherever its rim is open: at its ends, at the outer edge and where another road
    cuts it. There it would stand as a slab above the ground. Not along its own road, and not where another side goes on.
    f['rise']: 0 at such a rim, 1 where the measured shape counts."""
    for f in faces.all:
        whole = f['own'][:, :3].all(1)      # where another road takes the foot away, nothing is left to stand on
        lab, n = nd.label(whole)
        for i in range(1, n + 1):
            if (lab == i).sum() < 8:
                whole[lab == i] = False
        # and nothing beyond a gap, seen from the road
        f['own'] = np.logical_and.accumulate(f['own'] & whole[:, None], axis=1)
    every = [cKDTree(f['xz'][f['own']]) if f['own'].any() else None for f in faces.all]
    edge = [np.zeros((0, 2))]
    for a, f in enumerate(faces.all):
        f['rise'] = np.ones(f['y'].shape)
        if every[a] is None:
            continue
        own, xz = f['own'], f['xz']
        full = np.pad(own, 1)
        full[:, 0] = True       # along the road
        inner = nd.binary_erosion(full, np.ones((3, 3)), border_value=0)[1:-1, 1:-1]
        inner[1:-1, 0] = own[:-2, 0] & own[2:, 0]
        rim = own & ~inner
        low, high = np.array(f['box'][0]) - 2, np.array(f['box'][1]) + 2
        for c, g in enumerate(faces.all):
            if c != a and every[c] is not None and (low < g['box'][1]).all() and (high > g['box'][0]).all():
                rim[rim] = every[c].query(xz[rim])[0] > 1.3
        T = ground(xz[..., 0], xz[..., 1])
        edge.append(xz[rim])
        long = np.clip(np.abs(np.nan_to_num(f['y'] - T)) * 1.2, 5, 10)
        for one, two in ((0, 6), (6, 8), (8, 11)):
            some = rim & (long >= one) & (long < two)
            if some.any():
                d = cKDTree(xz[some]).query(xz.reshape(-1, 2), distance_upper_bound=12)[0].reshape(own.shape)
                f['rise'] = np.minimum(f['rise'], np.clip(d / min(two, 10), 0, 1))
        rise = f['rise'] = f['rise'] ** 2 * (3 - 2 * f['rise'])
        f['y'] = np.where(np.isfinite(f['y']), T * (1 - rise) + np.nan_to_num(f['y']) * rise - .2 * (1 - rise), np.nan)
        f['calm'] = np.where(rise < 1, np.maximum(f['calm'] * rise, .03), f['calm'])
    edge = np.concatenate(edge)
    print('rims run into the terrain at', len(edge), 'points')
    # the terrain stays as it is over the rim that now lies below it
    return np.concatenate([f['xz'][f['own'] & (f['rise'] < hidden)] for f in faces.all]), edge


def main(name):
    begin = time.time()
    root, area, entries = check_lanes.load(name)
    out = root + '/rock'
    shutil.rmtree(out + '/meshes', ignore_errors=True)
    os.makedirs(out + '/meshes')
    survey = measured.Survey(rock=True)
    close_gaps(survey)
    lines = measured_props.built(root, survey)
    faces = measured.Faces(survey, lines, area['cell'])
    soften(faces)
    print('sides joined at', measured_rock.join(faces.all, measured.nearest_on), 'points')
    G = area['zCentre'] + (np.array(Image.open(root + '/heightmap.png')).astype(float) - 32768) * area['zScale'] / 12800
    level = G.copy()
    ground = lambda x, z, G=level: nd.map_coordinates(G, [(np.asarray(z) - area['z0']) / area['cell'], (np.asarray(x) - area['x0']) / area['cell']], order=1)
    rim, edge = taper(faces, ground)
    own = [f['own'] for f in faces.all]
    for f in faces.all:
        f['own'] = f['own'] & (f['rise'] >= .35)
    faces.tuck(G, area)
    for f, o in zip(faces.all, own):
        f['own'] = o
    b = Pieces(lambda x, z: np.maximum(faces.height(x, z, ground(x, z)), ground(x, z, G)))
    rock, nets = faces.meshes()
    style = json.load(open(build_area.HERE + '/road_style.json'))
    shoulder = style['shoulderWidth']
    for face, f in zip(rock, faces.all):
        retaining(b, face, f, shoulder)
        far = np.clip(face['off'] - 6, 0, 60)
        for level, (near, more) in LEVELS.items():
            grid(b, 'Rock' + level, 'M_Rock', face, (near + more * far) * (.3 + .7 * face['calm']))
    for net in nets:
        grid(b, 'Net', 'M_RockNet', net, np.full(net['ok'].shape, .4), rim=False)
    for r in survey.roads:
        if r.used:
            for f in r.barriers:
                if f['type'] == 'rockfall_fence':
                    for part in measured_rock.beside_lanes(f, lines):
                        measured_rock.fence(b, part)
    G = settle(G, area, b, faces, rim, edge)
    v = np.round(32768 + (G - area['zCentre']) * 12800 / area['zScale'])
    Image.fromarray(v.astype(np.uint16)).save(out + '/heightmap.png')
    # nothing of it may stand in a lane
    lanes = check_lanes.Lanes([(np.array(l['points'], float), check_lanes.half_widths(l)) for l in entries], thin=True)
    placed, bad, total = [], 0, {}
    for (kind, x, z), mesh in sorted(b.tiles.items()):
        at = b.origin[x, z]
        level = kind[4:] if kind.startswith('Rock') else 'L0'
        for material, part in mesh.parts.items():
            pos, idx = np.concatenate(part['pos']), np.concatenate(part['idx'])
            total[kind, material] = total.get((kind, material), 0) + len(idx)
            if level == 'L0':
                for _, q, road, up in lanes.hits('Rock', material, pos[idx] + at):
                    bad += len(q)
                    print('IN A LANE', material, q[0].round(1), 'height', up[0].round(1))
        name = f"SM_{'Rock' if level != 'L0' or kind != 'Net' else 'Net'}_{x}_{z}" + ('' if level == 'L0' else '_' + level)
        mesh.save(f'{out}/meshes/{name}.glb')
        placed.append(dict(name=name, kind='Net' if kind == 'Net' else 'Rock', level=level, origin=at.tolist()))
    with open(out + '/rock.json', 'w') as f:
        json.dump(dict(area=area['id'], meshes=placed), f, indent=1)
    if '--textures' in sys.argv or not os.path.exists(out + '/textures/T_RockNet.png'):
        measured_textures.write(out + '/textures')      # a minute or two
    for k, n in sorted(total.items()):
        print(*k, n, 'triangles')
    print(len(placed), 'meshes,', bad, 'points in lanes,', round(time.time() - begin), 's')


if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1 and sys.argv[1][0] != '-' else json.load(open(build_area.HERE + '/areas.json'))[0]['id'])
