"""Measured roads: where a survey exists, it wins over the guesses from OpenStreetMap.

Reads measured/roads/*.json (format: measured/README.md) and puts the values into the stages of build_area.py: centre line,
tunnel mouths, width per station, height, cross slope, the land right beside the road. Whatever a file
leaves out (null) keeps the value of the normal pipeline. build_area.build() asks a Survey at every stage; without one it
builds from the map alone.
"""
import glob, json, os
import numpy as np
import shapely
from PIL import Image, ImageDraw
from pyproj import Transformer
from scipy import ndimage as nd
from scipy.spatial import cKDTree

import measured_rock, measured_textures, roadmesh, roadnet

HERE = os.path.dirname(os.path.abspath(__file__))
FADE = 25.          # metres over which a side road follows its moved junction
RAMP = 20.          # the cross slope runs out over this length before a bridge or a tunnel
SWING = 10.          # smoothing of the height of a measured road, like verticalSmoothing in road_style.json
LAND, LAND_END = 14., 20.       # metres beside the edge: measured land, and where it has turned into the graded one
TUBE = 2
STEP = 1.           # metres between two cross sections: with a cross slope longer pieces show as ripples in bends
EVEN = 5.           # metres over which the cross slope is evened out: the stations are 5 m apart and rounded
GAME = '+proj=tmerc +lat_0=46.5 +lon_0=11.35 +k=1 +x_0=0 +y_0=0 +ellps=WGS84'      # the CRS of build_area.py
WALLS = dict(stone='M_WallStone', concrete='M_WallConcrete')


def nearest_on(p, s, q, tree=None):
    """For points q: running length on the line p, distance, and offset to its right."""
    a, ab = p[:-1], np.diff(p, axis=0)
    tree = tree or cKDTree((p[:-1] + p[1:]) / 2)
    k = tree.query(q, k=min(4, len(a)))[1].reshape(len(q), -1)
    t = np.clip(((q[:, None] - a[k]) * ab[k]).sum(2) / np.maximum((ab[k] ** 2).sum(2), 1e-9), 0, 1)
    off = q[:, None] - a[k] - ab[k] * t[..., None]
    d = np.hypot(off[..., 0], off[..., 1])
    j, r = d.argmin(1), np.arange(len(q))
    k, t, off = k[r, j], t[r, j], off[r, j]
    n = roadnet.normals_of(ab[k] / np.maximum(np.hypot(*ab[k].T), 1e-9)[:, None])
    return s[k] + (s[k + 1] - s[k]) * t, d[r, j], (off * n).sum(1), n


def filled(s, v, other=np.nan):
    ok = np.isfinite(v)
    return np.interp(s, s[ok], v[ok]) if ok.any() else np.full(len(s), other)


class Road:
    def __init__(self, o, place):
        a = np.array(o['stations'], float)
        a = a[np.r_[True, np.diff(a[:, 0]) > .5]]
        self.id, self.name, self.place = o['id'], o.get('name', ''), place
        self.s, self.p, self.y, self.w, self.tilt, self.kind = a[:, 0], a[:, 1:3], a[:, 3], a[:, 4], a[:, 5], a[:, 6].astype(int)
        self.classes, self.reach = o['classes'], o.get('reach', 5.)
        self.keep = o.get('line') == 'keep'         # the mapped line is good, only the values count
        self.sides, self.barriers, self.walls = o.get('sides'), o.get('barriers', []), o.get('walls', {}).get('look')
        self.shape = shapely.LineString(self.p)
        # the cross slope ends before bridges and tunnels, which are built level
        t = np.where(self.kind == 0, np.nan_to_num(self.tilt), 0)
        special = self.s[self.kind > 0]
        if len(special):
            t = t * np.clip((np.abs(self.s[:, None] - special).min(1) - 2) / RAMP, 0, 1)
        self.slope = t
        self.metre = np.arange(self.s[0], self.s[-1] + 1)
        self.even = nd.gaussian_filter1d(np.interp(self.metre, self.s, t), EVEN, mode='nearest')
        self.used = []          # ranges of s that were put into lines

    def mouths(self):
        """Running lengths of the tunnel mouths."""
        t = np.flatnonzero(np.diff((self.kind == TUBE).astype(int)))
        return (self.s[t] + self.s[t + 1]) / 2

    def at(self, s, v):
        return np.interp(s, self.s, v)

    def between(self, a, b):
        """Points of the centre line from running length a to b, in this order."""
        lo, hi = min(a, b), max(a, b)
        inner = self.s[(self.s > lo + 2) & (self.s < hi - 2)]
        s = np.r_[lo, inner, hi]
        p = np.c_[self.at(s, self.p[:, 0]), self.at(s, self.p[:, 1])]
        return p if a <= b else p[::-1]


def load(folder=HERE + '/measured/roads', only=None, rock=False, leave_rock=False):
    """The surveys in a folder, or None where there are none. leave_rock: build_rock.py makes the steep sides later."""
    survey = Survey(folder, only, rock)
    survey.leave_rock = leave_rock
    if leave_rock:
        import build_rock
        build_rock.close_gaps(survey)       # no walls in short gaps that the rock closes
    print('measured roads:', len(survey.roads))
    return survey if survey.roads else None


class Survey:
    def __init__(self, folder=HERE + '/measured/roads', only=None, rock=False):
        self.leave_rock = False
        self.roads, self.rock, self.known = [], rock, None      # rock: build steep sides as fine meshes
        for path in sorted(glob.glob(folder + '/*.json')):
            data = json.load(open(path, encoding='utf-8'))
            if data.get('format') == 1 and (not only or data['place'] in only):
                self.roads += [Road(o, data['place']) for o in data['roads']]
        # a road with its own line goes first
        self.roads.sort(key=lambda r: r.keep)
        self.tree = shapely.STRtree([r.shape for r in self.roads])

    # ---- centre lines

    def match(self, l):
        """The measured road that runs along a mapped line, or None."""
        if l['cls'] >= roadnet.RAIL or l['link']:
            return None
        s = roadnet.arc(l['p'])
        u = np.linspace(0, s[-1], max(3, int(s[-1] / 4) + 2))
        q = np.c_[np.interp(u, s, l['p'][:, 0]), np.interp(u, s, l['p'][:, 1])]
        t = np.gradient(q, axis=0)
        t /= np.maximum(np.hypot(*t.T), 1e-9)[:, None]
        name, best = l['name_cls'], None
        for j in sorted(self.tree.query(shapely.LineString(q), predicate='dwithin', distance=8.)):
            r = self.roads[j]
            if name not in r.classes and not (name == 'residential' and 'living_street' in r.classes):
                continue
            if l['oneway'] and not r.keep:
                continue
            at, d, _, n = nearest_on(r.p, r.s, q)
            along = np.abs(t[:, 0] * n[:, 1] - t[:, 1] * n[:, 0]) > .8
            inside = (at > r.s[0]) & (at < r.s[-1]) | (d < .5)
            good = (d < r.reach) & along & inside
            if good.mean() < (.6 if r.keep else .8) or abs(at[-1] - at[0]) < .5 * s[-1]:
                continue
            cost = (r.keep, float(d.mean()))
            if best is None or cost < best[0]:
                best = cost, j
        return best and best[1]

    def lay(self, lines):
        """Put the measured centre lines into the mapped network. Junctions move along."""
        key = lambda q: tuple(np.round(q, 1))
        for l in lines:
            l['survey'] = self.match(l)
            if l['survey'] is not None and not self.roads[l['survey']].keep:
                l['step'] = STEP
        ends = {}
        for l in lines:
            for e in (0, -1):
                ends.setdefault((l['cls'] >= roadnet.RAIL, key(l['p'][e])), []).append((l, e))
        moves = {}
        for (rail, k), here in ends.items():
            own = [(l, e) for l, e in here if l['survey'] is not None and not self.roads[l['survey']].keep]
            if not own:
                continue
            r = self.roads[own[0][0]['survey']]
            at = float(nearest_on(r.p, r.s, own[0][0]['p'][own[0][1]][None])[0][0])
            if len({bool(l['tunnel']) for l, _ in own}) == 2:      # a tunnel mouth: at the measured place
                m = r.mouths()
                if len(m) and np.abs(m - at).min() < 40:
                    at = float(m[np.abs(m - at).argmin()])
            moves[rail, k] = np.array([r.at(at, r.p[:, 0]), r.at(at, r.p[:, 1])]), at
        count = 0
        for l in lines:
            group = l['cls'] >= roadnet.RAIL
            found = [moves.get((group, key(l['p'][e]))) for e in (0, -1)]
            r = None if l['survey'] is None else self.roads[l['survey']]
            if r and not r.keep and all(found) and abs(found[0][1] - found[1][1]) > 1:
                l['p'] = r.between(found[0][1], found[1][1])
                count += 1
            elif any(found):
                s = roadnet.arc(l['p'])
                u = np.unique(np.r_[s, np.arange(0, min(s[-1], FADE), 5.), s[-1] - np.arange(0, min(s[-1], FADE), 5.)])
                p = np.c_[np.interp(u, s, l['p'][:, 0]), np.interp(u, s, l['p'][:, 1])]
                move = [f[0] - l['p'][e] if f else np.zeros(2) for f, e in zip(found, (0, -1))]
                reach = min(FADE, s[-1])
                l['p'] = p + np.clip(1 - u / reach, 0, 1)[:, None] * move[0] + np.clip(1 - (s[-1] - u) / reach, 0, 1)[:, None] * move[1]
        kept = sum(l['survey'] is not None for l in lines) - count
        print(f'measured: {count} lines laid on their survey, {kept} keep the mapped line, {len(moves)} junctions moved')
        self.dense()
        return lines

    def dense(self):
        """Points every metre with road, running length, height, half width, kind and rise per metre in x and z."""
        out = []
        for j, r in enumerate(self.roads):
            s = np.arange(r.s[0], r.s[-1], 1.)
            p, y = np.c_[r.at(s, r.p[:, 0]), r.at(s, r.p[:, 1])], filled(s, r.at(s, r.y))
            t = np.gradient(p, axis=0) if len(s) > 1 else np.zeros((len(s), 2))
            rise = np.gradient(y)[:, None] if len(s) > 1 else np.zeros((len(s), 1))
            out.append(np.c_[p, np.full(len(s), j), s, y, filled(s, r.at(s, r.w)) / 2,
                             r.kind[np.searchsorted(r.s, s).clip(0, len(r.s) - 1)], t * rise])
        self.points = np.concatenate(out) if out else np.zeros((0, 9))
        self.near = cKDTree(self.points[:, :2]) if len(self.points) else None

    def hold(self, p, moved):
        """The search for the ledge in the terrain must not push a road off its survey."""
        if not any(not r.keep for r in self.roads):
            return moved
        mask = self.points[:, 2] < sum(not r.keep for r in self.roads)
        d = cKDTree(self.points[mask, :2]).query(p)[0]
        return p + (moved - p) * np.clip((d - .6) / 3, 0, 1)[:, None]

    # ---- widths, heights, cross slope

    def values(self, lines, nodes, style, reach=15.):
        """After smoothing: width and cross slope at every point of the lines, and how closely the height follows the survey."""
        for l in lines:
            r = None if l['survey'] is None else self.roads[l['survey']]
            if r is not None and np.isfinite(r.y).any() and not l['tunnel']:
                l['maxGrade'] = max(style['maxGrade'][l['name_cls']], .16)
                l['swing'] = min(style['verticalSmoothing'][l['name_cls']], SWING)
        for l in lines:
            l['tilt'], l['usual_width'] = np.zeros(len(l['p'])), float(l['width'])
            # gives its height to the other roads of its class, even to wider ones
            l['leads'] = next((o for o in style.get('leads', []) if np.hypot(*(l['p'] - o['at']).T).min() < 1), None)
            if l['survey'] is None:
                continue
            r = self.roads[l['survey']]
            at, d, _, n = nearest_on(r.p, r.s, l['p'])
            sense = np.sign((n * roadnet.normals_of(l['t'])).sum(1))
            fit = d < r.reach
            l['at'] = at
            width = filled(at, r.at(at, r.w))
            if r.keep:          # town streets: yard entries and parking bays are no lane
                step = max(float(np.median(np.diff(l['s']))), .1)
                width = nd.gaussian_filter1d(nd.median_filter(width, int(24 / step) | 1, mode='nearest'), 5 / step, mode='nearest')
            l['w'] = np.where(fit & np.isfinite(width), width, l['w'])
            l['width'] = float(np.median(l['w']))
            # the smoothed line does not run exactly on the survey, and slip roads are built level
            l['tilt'] = np.where(fit, np.interp(at, r.metre, r.even) * sense, 0) * (not (l['bridge'] or l['tunnel']))
            r.used.append((float(at.min()), float(at.max())))
        self.level_ends(lines, nodes)
        # a town street comes level into a junction, otherwise the two surfaces miss each other
        for n in nodes:
            for i, end in n['ends']:
                l = lines[i]
                if l['survey'] is not None and self.roads[l['survey']].keep:
                    d = l['s'] if end == 0 else l['s'][-1] - l['s']
                    l['tilt'] = l['tilt'] * np.clip((d - 4) / 10, 0, 1)
        # beside a fork the measured asphalt is that of both roads: there the usual width is enough
        for n in nodes:
            if len(n['ends']) > 2:
                for i, end in n['ends']:
                    l = lines[i]
                    if l['survey'] is not None and self.roads[l['survey']].keep:
                        d = l['s'] if end == 0 else l['s'][-1] - l['s']
                        t = np.clip((24 - d) / 14, 0, 1)
                        l['w'] = l['w'] + (np.minimum(l['w'], l['usual_width']) - l['w']) * t
        # where one road goes on in the next line, both have the same width
        for n in nodes:
            if len(n['ends']) == 2:
                ends = [(lines[i], 0 if end == 0 else -1) for i, end in n['ends']]
                fixed = [l['w'][e] for l, e in ends if l['tunnel'] or l['bridge']]
                mean = fixed[0] if fixed else sum(l['w'][e] for l, e in ends) / 2
                for l, e in ends:
                    if not (l['tunnel'] or l['bridge']):
                        d = l['s'] if e == 0 else l['s'][-1] - l['s']
                        l['w'] = l['w'] + (mean - l['w'][e]) * np.clip(1 - d / min(reach, l['s'][-1] / 2), 0, 1)

    def level_ends(self, lines, nodes):
        """The cross slope runs out before a measured road goes on as something level: bridges, tunnels, the one-way halves
        around an island, the end of the survey. Counted along the survey, so that it runs on over short pieces."""
        ends = {}
        flat = lambda l: l['survey'] is None or l['bridge'] or l['tunnel']
        for n in nodes:
            for i, end in n['ends']:
                l = lines[i]
                if flat(l):
                    continue
                on = [o for j, _ in n['ends'] if j != i for o in [lines[j]] if o['survey'] == l['survey'] and not flat(o)]
                if not on:
                    ends.setdefault(l['survey'], []).append(float(l['at'][0 if end == 0 else -1]))
        for l in lines:
            if not flat(l) and l['survey'] in ends:
                d = np.abs(l['at'][:, None] - np.array(ends[l['survey']])).min(1)
                t = np.clip((d - 1) / RAMP, 0, 1)
                l['tilt'] = l['tilt'] * t * t * (3 - 2 * t)

    @staticmethod
    def places():
        path = HERE + '/measured/villages.json'
        if not os.path.exists(path):
            return dict(level=[], open=[])
        with open(path, encoding='utf-8') as f:
            return json.load(f)

    def uncover(self, lines):
        """Short roads below a bridge or an arch are tunnels on the map, but no land covers them."""
        for at in self.places()['open']:
            near = [l for l in lines if l['tunnel'] and l['s'][-1] < 20 and np.hypot(*(l['p'] - [at['x'], at['z']]).T).min() < 4]
            for l in near:
                l['open'] = True
            print('open road, no tunnel:', len(near), 'at', at['x'], at['z'])

    def level(self, lines, lift):
        """In the villages the asphalt lies at the measured height, not `lift` above it: the doors of the houses stand there."""
        for v in self.places()['level']:
            for l in lines:
                if l['cls'] < roadnet.RAIL:
                    d = np.hypot(*(l['p'] - [v['x'], v['z']]).T)
                    t = np.clip((v['radius'] + v['ramp'] - d) / v['ramp'], 0, 1)
                    l['y'] = l['y'] - lift * t * t * (3 - 2 * t)

    def ground(self, other):
        """Terrain height, but the measured height on a measured road."""
        # not in tunnels and on bridges: there the ground is the land above or below. Roundabouts and one-way halves in a gap
        # between two laid stretches stand on the survey too
        mask = np.isfinite(self.points[:, 4]) & (self.points[:, 6] == 0)
        for j in np.unique(self.points[:, 2]).astype(int):
            m, u = self.points[:, 2] == j, self.roads[j].used
            lo, hi = (min(a for a, _ in u), max(b for _, b in u)) if u else (1, 0)
            mask[m] &= (self.points[m, 3] >= lo - 1) & (self.points[m, 3] <= hi + 1)
        q = self.points[mask]
        if not len(q):
            return other
        tree = cKDTree(q[:, :2])

        def height(x, z):
            x, z = np.asarray(x, float), np.asarray(z, float)
            y = np.array(other(x, z), float)
            d, i = tree.query(np.c_[x.ravel(), z.ravel()])
            on = d < q[i, 5] + 1.5
            near = q[i[on]]
            y.ravel()[on] = near[:, 4] + ((np.c_[x.ravel(), z.ravel()][on] - near[:, :2]) * near[:, 7:9]).sum(1)     # not in steps of a metre
            return y
        return height

    def mask(self):
        """Which dense points belong to a stretch that was used."""
        out = np.zeros(len(self.points), bool)
        for j in np.unique(self.points[:, 2]).astype(int):
            m = np.flatnonzero(self.points[:, 2] == j)
            s = self.points[m, 3]
            for a, b in self.roads[j].used:
                out[m[(s >= a - 1) & (s <= b + 1)]] = True
        return out

    # ---- the land beside the road

    def terrain(self, H, area, raw):
        H, self.known = detailed(H, area, raw)
        return H

    @staticmethod
    def strips(lines):
        return [q for l in lines for q in strips(l)]

    def shape_land(self, G, H, lines, area, extra, pavement, builder):
        """After grading (G, from the land H): the real land beside the roads, and room for the landmarks."""
        if self.known is not None:
            G = real_land(G, H, self.known, lines, area, extra, pavement)
        G = self.beside(G, lines, area)
        if self.rock:
            faces = Faces(self, lines, area['cell'])
            faces.tuck(G, area)
            (builder.faces, builder.nets), builder.sides = faces.meshes(), faces
            builder.survey_walls = {j: r.walls for j, r in enumerate(self.roads) if r.walls}
            builder.fences = [part for r in self.roads if r.used for f in r.barriers if f['type'] == 'rockfall_fence'
                              for part in measured_rock.beside_lanes(f, lines)]
        pads, feet = [], {}
        for path in sorted(glob.glob(HERE + '/measured/feet/*.geojson')):
            with open(path, encoding='utf-8') as f:
                feet[os.path.basename(path)] = json.load(f)
        if os.path.exists(HERE + '/measured/pads.json'):
            with open(HERE + '/measured/pads.json', encoding='utf-8') as f:
                pads = json.load(f)
        cut_pads(G, area, pads, feet)
        for name, data in feet.items():
            cut_feet(G, area, data, lines, name)
        stand_walls(G, H, area, pads)
        points = [p for data in feet.values() for p in foot_points(data)]
        self.house_feet = np.concatenate(points) if points else None
        return G

    @staticmethod
    def builder(*args):
        return Builder(*args)

    @staticmethod
    def finish(tiles, origin):
        close_holes(tiles, origin)

    def textures(self, out):
        if self.rock:
            measured_textures.write(out)

    def entry(self, l):
        """Extra keys in roads.json."""
        if l['survey'] is None:
            return {}
        return dict(survey=self.roads[l['survey']].id, at=np.round(l['at'], 1).tolist(), widths=np.round(l['w'], 2).tolist(),
                    tilt=np.round(l['tilt'], 4).tolist())

    def beside(self, G, lines, area):
        """Cliffs and drops at the edge of a measured road, from its cross sections."""
        cell = area['cell']
        mask = self.mask()
        G = G.copy()
        pts = np.concatenate([l['p'] for l in lines if l['cls'] != roadnet.RIVER and not l['tunnel']])
        half = np.concatenate([l['w'] / 2 for l in lines if l['cls'] != roadnet.RIVER and not l['tunnel']])
        every, changed = cKDTree(pts), 0
        for j, r in enumerate(self.roads):
            q = self.points[mask & (self.points[:, 2] == j)]
            if not r.sides or not len(q):
                continue
            reach = q[:, 5].max() + LAND_END
            c0, r0 = np.floor((q[:, :2].min(0) - reach - [area['x0'], area['z0']]) / cell).astype(int).clip(0)
            c1, r1 = np.ceil((q[:, :2].max(0) + reach - [area['x0'], area['z0']]) / cell).astype(int) + 1
            rr, cc = np.meshgrid(np.arange(r0, min(r1, G.shape[0])), np.arange(c0, min(c1, G.shape[1])), indexing='ij')
            rr, cc = rr.ravel(), cc.ravel()
            at = np.c_[area['x0'] + cc * cell, area['z0'] + rr * cell]
            keep = cKDTree(q[:, :2]).query(at, distance_upper_bound=reach)[0] < reach
            rr, cc, at = rr[keep], cc[keep], at[keep]
            s, d, off, _ = nearest_on(r.p, r.s, at)
            edge = d - r.at(s, r.w) / 2
            want = np.full(len(at), np.nan)
            for name, sign in (('left', -1), ('right', 1)):
                on = np.flatnonzero((off * sign > 0) & (edge > .5) & (edge < LAND_END))
                want[on] = r.at(s[on], r.y) + self.profile(r, name, s[on], edge[on])
            near, i = every.query(at, k=16)
            free = (near - half[i]).min(1)       # distance to the edge of any road
            own = edge <= free + .6
            old = G[rr, cc]
            t = np.clip((edge - LAND) / (LAND_END - LAND), 0, 1)
            t = t * t * (3 - 2 * t)
            new = old.copy()
            # a drop begins right at the edge. Rising land has to stay so far away that no terrain triangle reaches the lane
            low = own & (want < old)
            high = own & (want > old) & (free > 1.42 * cell + .4)
            use = np.isfinite(want) & (low | high)
            new[use] = (want + (old - want) * t)[use]
            G[rr, cc] = new
            changed += int((np.abs(new - old) > .1).sum())
        print('measured: land beside the roads changed at', changed, 'points')
        return G

    @staticmethod
    def profile(r, name, s, edge):
        """Height against the middle of the road, some way from its edge. nan where nothing was measured."""
        offs, a = np.array(r.sides['offsets'], float), np.array(r.sides[name], float)
        k = np.clip(np.searchsorted(r.s, s) - 1, 0, len(r.s) - 2)
        t = (s - r.s[k]) / (r.s[k + 1] - r.s[k])
        e = np.clip(np.searchsorted(offs, edge) - 1, 0, len(offs) - 2)
        u = np.clip((edge - offs[e]) / (offs[e + 1] - offs[e]), 0, 1)
        row = lambda m: a[m, e] * (1 - u) + a[m, e + 1] * u
        return row(k) * (1 - t) + row(k + 1) * t


def strips(l):
    """A road with cross slope or changing width as three level strips, for grading the land below it."""
    if l['survey'] is None or l['bridge'] or l['tunnel'] or l['cls'] >= roadnet.RAIL:
        return [l]
    out = []
    for k in (-1, 0, 1):
        side = k or 1
        p = roadmesh.offsets(l['p'], l['t'], l['w'] * abs(k) / 3, side)
        out.append(dict(l, p=p, y=l['y'] + l['tilt'] * k * l['w'] / 3, width=float(l['w'].max()) / 3))
    return out


class Builder(roadmesh.Builder):
    """Roads with cross slope, and steep sides from the cross sections."""
    free_height = 4.      # lanes are cleared up to the height of a lorry

    survey = None
    now = None

    def lean(self, l, at, off):
        reach = np.interp(at, l['s'], l['w']) / 2 + self.style['shoulderWidth']
        return np.interp(at, l['s'], l['tilt']) * np.clip(off, -reach, reach)

    def surface(self, l, q, s):
        """As in roadmesh, but every road brings its cross slope along."""
        y = np.interp(s, l['s'], l['y0'])
        if l['survey'] is not None or l['oneway']:
            _, at, off, past = roadmesh.project(l, q)
            y = y + self.lean(l, at, off) + self.carry(l, at, past)
        low, high = q.min(0), q.max(0)
        for o in l['higher']:
            if (o['box'][0] > high).any() or (o['box'][1] < low).any():
                continue
            d, at, off, past = roadmesh.project(o, q)
            yo = np.interp(at, o['s'], o['y0'])
            if o['tilt'].any():
                yo = yo + self.lean(o, at, off)
            t = np.clip((d - np.interp(at, o['s'], o['w']) / 2 - .2) / 8, 0, 1)
            w = (1 - t * t * (3 - 2 * t)) * np.clip(2.5 - np.abs(yo - y), 0, 1)
            if past.any() and self.goes_on(l, o):
                # a one-way half begins on the surface of the road it comes from, carried on over its end
                yo = yo + self.carry(o, at, past)
                w = (1 - t * t * (3 - 2 * t)) * np.clip(2.5 - np.abs(yo - y), 0, 1)
            else:
                w = w * np.clip(1 - past / .5, 0, 1)
            y = y + (yo - y) * w
        return y

    @staticmethod
    def carry(l, at, past):
        """Beyond its end a road rises on as before: the gusset between it and the next road must not lie flat."""
        k, s, y = min(3, len(l['s']) - 1), l['s'], l['y0']
        ends = np.array([(y[0] - y[k]) / max(s[k] - s[0], .1), (y[-1] - y[-1 - k]) / max(s[-1] - s[-1 - k], .1)])
        return ends[(at > s[-1] / 2).astype(int)] * np.minimum(past, l['w'].max() / 2 + 3)

    @staticmethod
    def goes_on(l, o):
        """Is l a one-way half that starts or ends where the measured road o does?"""
        return o['survey'] is not None and l['oneway'] and not o['oneway'] and bool(set(l['node']) & set(o['node']))

    def road(self, l):
        self.now = l if l['tilt'].any() else None
        super().road(l)
        self.now = None

    def gravel(self, l, k, side, width):
        self.now = l if l['tilt'].any() else None
        super().gravel(l, k, side, width)
        self.now = None

    def emit(self, kind, material, pos, nor, uv, tri):
        if self.now is not None and len(tri):       # light falls on the leaning surface
            l = self.now
            _, at, _, _ = roadmesh.project(l, pos[:, [0, 2]])
            t = np.c_[np.interp(at, l['s'], l['t'][:, 0]), np.interp(at, l['s'], l['t'][:, 1])]
            right, tilt = roadnet.normals_of(t), np.interp(at, l['s'], l['tilt'])
            nor = np.array(nor, float)
            nor[:, [0, 2]] -= (tilt * nor[:, 1])[:, None] * right
            nor /= np.linalg.norm(nor, axis=1)[:, None]
        super().emit(kind, material, pos, nor, uv, tri)

    def bridges(self):
        super().bridges()
        for face in self.faces:
            self.rock(face)
        for net in self.nets:
            measured_rock.sheet(self, net, 'M_RockNet')
        for f in self.fences:
            measured_rock.fence(self, f)

    nets, fences, wall_at = (), (), None

    def outer_skirt(self, l, k, side, width):
        look = self.survey_walls.get(l['survey']) if l['survey'] is not None else None
        self.wall_at = look and (WALLS[look], l['s'][k], l['s'][k + 1])
        super().outer_skirt(l, k, side, width)
        self.wall_at = None

    survey_walls = {}

    def pavement_skirt(self, a, b, ya, yb, out):
        """The outer side of a pavement is a plain edge, without the grass that grows into gravel."""
        q = np.array([a, b, a + out * .7, b + out * .7])
        foot = min(ya - 1.5, yb - 1.5, self.land(q[:, 0], q[:, 1]).min() - .6)
        self.wall('Road', 'M_Concrete', a, b, foot, foot, 1., out, tops=(ya, yb))

    def skirt(self, a, b, ya, yb, out_a, out_b):
        """Where the measured land falls away right at the edge there is a retaining wall: with stones or joints."""
        if self.wall_at is None:
            return super().skirt(a, b, ya, yb, out_a, out_b)
        low = np.array([a, b, a + out_a * .7, b + out_b * .7])
        floor = self.land(low[:, 0], low[:, 1]).min()
        if max(ya, yb) - floor <= 1.4:
            return super().skirt(a, b, ya, yb, out_a, out_b)
        material, s0, s1 = self.wall_at
        foot, out = min(ya, yb, floor) - .6, (out_a + out_b) / 2
        pos = np.array([[a[0], ya, a[1]], [b[0], yb, b[1]], [a[0], foot, a[1]], [b[0], foot, b[1]]])
        # metres along the road and down from the top, so that courses follow the road
        uv = np.array([[s0, 0], [s1, 0], [s0, ya - foot], [s1, yb - foot]])
        self.emit('Rock', material, pos, np.tile([out[0], 0, out[1]], (4, 1)), [uv], np.array([[0, 1, 2], [1, 3, 2]]))

    faces, sides, terrain = (), None, None

    @property
    def land(self):
        """The finished ground, for retaining walls: the fine sides count where there are some."""
        if self.terrain is None or self.sides is None:
            return self.terrain
        return lambda x, z: self.sides.height(x, z, self.terrain(x, z))

    @land.setter
    def land(self, value):
        self.terrain = value

    def rock(self, face):
        """A steep side as its own mesh: the terrain grid is too coarse for it."""
        good = measured_rock.sheet(self, face, 'M_Rock')
        self.curtain(face['p'], good)

    def curtain(self, P, cells, depth=5.):
        """From the rim of a steep side straight down into the terrain, so that no crack shows where the two meet."""
        full = np.pad(cells, 1)
        rows, cols = np.nonzero(cells)
        for dr, dc, one, two in ((0, 1, (0, 1), (1, 1)), (0, -1, (0, 0), (1, 0)), (1, 0, (1, 0), (1, 1)), (-1, 0, (0, 0), (0, 1))):
            rim = ~full[rows + 1 + dr, cols + 1 + dc]
            if dc == -1:
                rim &= cols > 0         # not along the road
            for r, c in zip(rows[rim], cols[rim]):
                a, b = P[r + one[0], c + one[1]], P[r + two[0], c + two[1]]
                if not self.here(a[[0, 2]], 0)[0]:
                    continue
                along = b - a
                out = np.array([-along[2], 0, along[0]])
                size = np.linalg.norm(out)
                if size < 1e-6:
                    continue
                out *= (1 if out @ (P[r:r + 2, c:c + 2].reshape(-1, 3).mean(0) - (a + b) / 2) < 0 else -1) / size
                down = np.array([0, depth, 0])
                pos = np.array([a, b, a - down, b - down])
                self.emit('Rock', 'M_Rock', pos, np.tile(out, (4, 1)), [pos[:, [0, 2]] / 100], np.array([[0, 1, 2], [1, 3, 2]]))


class Faces:
    """The land beside a measured road where it is too steep for the terrain grid: fine meshes, with the terrain below."""

    def __init__(self, survey, lines, cell):
        self.all, self.cell = [], cell
        on = [l for l in lines if l['cls'] != roadnet.RIVER and not l['tunnel']]
        every = cKDTree(np.concatenate([l['p'] for l in on]))
        half = np.concatenate([l['w'] / 2 for l in on])
        self.every, self.half = every, half
        whose = np.concatenate([np.full(len(l['p']), -1 if l['survey'] is None else l['survey']) for l in on])
        where = np.concatenate([np.zeros(len(l['p'])) if l['survey'] is None else l['at'] for l in on])
        for j, r in enumerate(survey.roads):
            for b in r.barriers:
                if b['type'] == 'steep_side':
                    s = b['start'] + np.arange(len(b['heights'])) * b['step']
                    used = np.any([(s >= u0) & (s <= u1) for u0, u1 in r.used] + [np.zeros(len(s), bool)], axis=0)
                    if used.sum() > 8:
                        self.all.append(self.grid(r, b, s, used, every, half, np.where(whose == j, where, 1e9)))

    def grid(self, r, b, s, used, every, half, where):
        offs, h = np.array(b['offsets'], float), np.array(b['heights'], float)
        line = np.c_[r.at(s, r.p[:, 0]), r.at(s, r.p[:, 1])]
        t = np.gradient(line, axis=0)
        t /= np.maximum(np.hypot(*t.T), 1e-9)[:, None]
        sign = 1 if b['side'] == 'right' else -1
        d = r.at(s, r.w)[:, None] / 2 + offs
        side = roadnet.normals_of(t) * sign
        xz = line[:, None] + side[:, None] * d[..., None]
        y = r.at(s, r.y)[:, None] + h
        # it begins below the verge
        lip = r.at(s, r.y) + r.at(s, r.slope) * sign * r.at(s, r.w) / 2 - .12
        y[:, 0] = np.minimum(y[:, 0], lip)
        # distance to the edge of any other road, or of another bend of this one
        near, i = every.query(xz.reshape(-1, 2), k=64)
        this = np.abs(where[i] - np.repeat(s, len(offs))[:, None]) < 60
        free = np.where(this, 99., near - half[i]).min(1).reshape(y.shape)
        own = (offs <= free + 1.) & np.isfinite(y) & used[:, None]
        # inside of a bend the outer points would run backwards
        run = (np.diff(xz, axis=0) * t[1:, None]).sum(2) > .1
        own[1:] &= run
        own[:-1] &= run
        return dict(road=r, sign=sign, s=s, offs=offs, xz=xz, y=y, own=own, free=free, tree=cKDTree((r.p[:-1] + r.p[1:]) / 2),
                    box=(xz.reshape(-1, 2).min(0).tolist(), xz.reshape(-1, 2).max(0).tolist()))

    def height(self, x, z, other):
        """Height of the fine mesh at points beside the road, elsewhere the given height."""
        x, z = np.atleast_1d(np.asarray(x, float)), np.atleast_1d(np.asarray(z, float))
        out, q = np.array(other, float).reshape(x.shape), np.c_[x.ravel(), z.ravel()]
        flat = out.ravel()
        for f in self.all:
            low, high = f['box']
            if len(q) < 9 and not any(low[0] < a < high[0] and low[1] < b < high[1] for a, b in q.tolist()):
                continue
            i = np.flatnonzero(((q > low) & (q < high)).all(1))
            if not len(i):
                continue
            r = f['road']
            s, d, off, _ = nearest_on(r.p, r.s, q[i], f['tree'])
            e = d - r.at(s, r.w) / 2
            on = (off * f['sign'] > 0) & (e >= f['offs'][0]) & (e < f['offs'][-1] - 1) & (s > f['s'][0]) & (s < f['s'][-1])
            i, s, e = i[on], s[on], e[on]
            if not len(i):
                continue
            row = np.clip((s - f['s'][0]).astype(int), 0, len(f['s']) - 2)
            u = np.clip(s - f['s'][0] - row, 0, 1)
            col = np.clip(np.searchsorted(f['offs'], e) - 1, 0, len(f['offs']) - 2)
            v = (e - f['offs'][col]) / (f['offs'][col + 1] - f['offs'][col])
            y, own = f['y'], f['own'][row, col] & f['own'][row + 1, col] & f['own'][row, col + 1] & f['own'][row + 1, col + 1]
            value = (y[row, col] * (1 - v) + y[row, col + 1] * v) * (1 - u) + (y[row + 1, col] * (1 - v) + y[row + 1, col + 1] * v) * u
            flat[i[own]] = value[own]
        return out

    def tuck(self, G, area):
        """Lower the terrain below the meshes, so that no triangle of it comes through. Where two sides meet, between two
        bends of a road, it goes below both."""
        reach = self.cell * 1.45
        pts = np.concatenate([f['xz'][f['own']] for f in self.all] or [np.zeros((0, 2))])
        if not len(pts):
            return
        y = np.concatenate([f['y'][f['own']] for f in self.all])
        tree, count = cKDTree(pts), 0
        cells = np.unique(np.round((pts - [area['x0'], area['z0']]) / self.cell).astype(int), axis=0)
        cells = cells[(cells >= 0).all(1) & (cells[:, 0] < G.shape[1]) & (cells[:, 1] < G.shape[0])]
        at = cells * self.cell + [area['x0'], area['z0']]
        inside = tree.query(at)[0] < 1.
        # covered all around, by a mesh or by a road: at an outer rim the terrain meets the mesh
        for k in range(8):
            way = np.array([np.cos(k * np.pi / 4), np.sin(k * np.pi / 4)])
            for r in (.5 * reach, reach):
                q = at + way * r
                near, i = self.every.query(q, k=8)
                inside &= (tree.query(q)[0] < 1.) | ((near - self.half[i]).min(1) < 1.4)
        for k, near in zip(np.flatnonzero(inside), tree.query_ball_point(at[inside], reach)):
            low, (c, r) = y[near].min() - .3, cells[k]
            if low < G[r, c]:
                G[r, c] = low
                count += 1
        print('measured:', len(self.all), 'steep sides as fine meshes,', count, 'terrain points tucked below them')

    def meshes(self):
        """The carved rock and the nets in front of it."""
        rock, nets = [], []
        for f in self.all:
            face = measured_rock.carve(f)
            rock.append(face)
            for b in f['road'].barriers:
                if b['type'] == 'rock_net' and (1 if b['side'] == 'right' else -1) == f['sign']:
                    net = measured_rock.net_of(face, f, b)
                    if net:
                        nets.append(net)
        print('measured: rock grid of', sum(r['p'].shape[0] * r['p'].shape[1] for r in rock), 'points,', len(nets), 'nets')
        return rock, nets


def detailed(H, area, raw, rim=60.):
    """The terrain with the 0.5 m model of the province where raw/ground_detail.npz has it (the pipeline loads the 2.5 m
    model, which is another survey: in Montan the two differ by 0.8 m rms). It fades out towards the edge of the data."""
    path = raw + '/ground_detail.npz'
    if not os.path.exists(path):
        print('measured: no raw/ground_detail.npz, the terrain stays as it is')
        return H, None
    d = np.load(path)
    diff, cell = d['diff'].astype(np.float32), float(d['cell'])
    known = diff > -32768
    share = np.clip(nd.distance_transform_edt(np.pad(known, 1))[1:-1, 1:-1].astype(np.float32) * cell / rim, 0, 1)
    diff = np.where(known, diff, 0) * share / 100
    x = (area['x0'] + np.arange(H.shape[1]) * area['cell'] - float(d['x0'])) / cell
    z = (area['z0'] + np.arange(H.shape[0]) * area['cell'] - float(d['z0'])) / cell
    sure = np.zeros(H.shape, np.float32)
    for r in range(0, len(z), 500):
        sure[r:r + 500] = nd.map_coordinates(share, np.meshgrid(z[r:r + 500], x, indexing='ij'), order=1, mode='constant')
        H[r:r + 500] += nd.map_coordinates(diff, np.meshgrid(z[r:r + 500], x, indexing='ij'), order=1, mode='constant')
    print(f'measured: 0.5 m terrain used on {(share > 0).sum() * cell ** 2 / 1e6:.0f} km2')
    return H, sure


def real_land(G, H, known, lines, area, extra, pavement):
    """Beside a road grade() levels a strip of 5 m and lays even banks, a good guess where the ground is only roughly known.
    With the 0.5 m terrain the land outside the road is known: go back to it as near as the grid allows."""
    cell = area['cell']
    P, W, M = [extra[:, :2]], [extra[:, 3]], []
    for l in lines:
        if l['cls'] == roadnet.RIVER:
            continue
        if l['bridge'] or l['tunnel']:
            M.append(l['p'])
            continue
        n = max(2, int(l['s'][-1] / 1.5) + 2)
        s = np.linspace(0, l['s'][-1], n)
        paved = np.asarray(l['urban'] if l.get('name_cls') in pavement['classes'] else np.zeros(len(l['s'])), float)
        P.append(np.c_[np.interp(s, l['s'], l['p'][:, 0]), np.interp(s, l['s'], l['p'][:, 1])])
        W.append(np.interp(s, l['s'], l['w']) / 2 + pavement['width'] * (np.interp(s, l['s'], paved) > .5))
    P, W = np.concatenate(P), np.concatenate(W)
    r, c = np.nonzero(np.abs(G - H) > .02)
    at = np.c_[area['x0'] + c * cell, area['z0'] + r * cell]
    edge = np.full(len(at), 99.)
    for k in range(0, len(at), 200000):
        d, i = cKDTree(P).query(at[k:k + 200000], k=24)
        edge[k:k + 200000] = (d - W[i]).min(1)
    old, land = G[r, c], H[r, c]
    # land that rises has to stay away so far that no terrain triangle reaches the lane
    begin = np.where(land > old, 1.42 * cell + .2, .6 * cell)
    t = np.clip((edge - begin) / cell, 0, 1)
    if M:       # bridge ends and tunnel mouths keep the banks of the pipeline
        t *= np.clip(cKDTree(np.concatenate(M)).query(at)[0] / 10 - 1.5, 0, 1)
    t *= known[r, c]
    G = G.copy()
    G[r, c] = old + (land - old) * t * t * (3 - 2 * t)
    print('measured: real land beside the roads at', int((t > 0).sum()), 'points')
    return G


def foot_points(data):
    """The foot lines of houses in the game frame: x, z, y every 0.3 m, one array per line."""
    to_game = Transformer.from_crs('EPSG:25832', GAME, always_xy=True)
    for f in data['features']:
        e, n, y = np.array(f['geometry']['coordinates'], float).T
        x, z = to_game.transform(e, n)
        p = np.c_[x, -np.asarray(z), y]
        s = roadnet.arc(p[:, :2])
        u = np.arange(0, s[-1] + .3, .3)
        yield np.c_[[np.interp(u, s, p[:, k]) for k in range(3)]].T


def cut_pads(G, area, pads, feet=None, skirt=2.5):
    """Make room in the terrain for the landmark models. Usual way: cut only, never fill, with every corner of a terrain square
    that touches the outline, so that no triangle comes through the paving. `inside`: cut only the points inside, for houses whose
    neighbour ground is higher; beside a wall not deeper than `skirt` below its foot line, because the walls of the models go on
    3 m below that line and the terrain slopes down to the cut points outside too. `level`: cut and fill."""
    cell = area['cell']
    walls = [p for data in (feet or {}).values() for p in foot_points(data)]
    walls = np.concatenate(walls) if walls else np.zeros((0, 3))
    for pad in pads:
        if pad.get('way') == 'wall':
            continue
        shape, way = shapely.Polygon(pad['outline']), pad.get('way')
        c, r = [np.floor((np.array(v) - o) / cell).astype(int) for v, o in zip(np.array(pad['outline']).T, (area['x0'], area['z0']))]
        if min(c.min(), r.min()) < 1 or c.max() > G.shape[1] - 3 or r.max() > G.shape[0] - 3:
            continue
        cc, rr = [v.ravel() for v in np.meshgrid(np.arange(c.min() - 1, c.max() + 3), np.arange(r.min() - 1, r.max() + 3))]
        x, z = area['x0'] + cc * cell, area['z0'] + rr * cell
        if way:
            near = shapely.contains_xy(shape, x, z)
        else:
            near = shapely.intersects(shapely.buffer(shape, cell / 2, join_style='mitre'),
                                      shapely.box(x - cell / 2, z - cell / 2, x + cell / 2, z + cell / 2))
        cc, rr = cc[near], rr[near]
        floor = np.full(len(cc), float(np.max(pad['y'])))
        if np.ndim(pad['y']):       # a height for every corner of the outline: the plane through them
            o, y = np.array(pad['outline'], float), np.array(pad['y'], float)
            plane = np.linalg.lstsq(np.c_[o - o.mean(0), np.ones(len(o))], y, rcond=None)[0]
            floor = np.clip(np.c_[np.c_[x[near], z[near]] - o.mean(0), np.ones(len(cc))] @ plane, y.min(), y.max())
        if way == 'inside' and len(cc):
            here = walls[np.hypot(walls[:, 0] - x[near].mean(), walls[:, 1] - z[near].mean()) < np.ptp(x[near]) + np.ptp(z[near]) + 10]
            for k, i in enumerate(cKDTree(here[:, :2]).query_ball_point(np.c_[x[near], z[near]], 1.42 * cell) if len(here) else ()):
                floor[k] = max(floor[k], here[i, 2].max(initial=-1e9) - skirt)
        cut = G[rr, cc] - floor
        G[rr, cc] = pad['y'] if way == 'level' else np.minimum(G[rr, cc], floor)
        print(f"pad {pad['name']}: {(cut > 0).sum()} of {len(cut)} terrain points cut, at most {max(cut.max(initial=0), 0):.1f} m"
              + (f", filled up to {max(-cut.min(initial=0), 0):.1f} m" if way == 'level' else ''))


def stand_walls(G, H, area, pads):
    """Ground at a wall of the landmark models (way `wall`; `line`: x, z, height on top, height at the foot along the outer
    face; `inward`: a point behind it). The terrain triangles under the face stay at the height of the foot, and right behind them the
    ground is back at the measured height H. The slope between is covered by the paving of the model, `strip` metres wide."""
    cell = area['cell']
    for pad in pads:
        if pad.get('way') != 'wall':
            continue
        line = np.array(pad['line'], float)
        face, s = shapely.LineString(line[:, :2]), roadnet.arc(line[:, :2])
        lo, hi = line[:, :2].min(0) - pad['strip'] - cell, line[:, :2].max(0) + pad['strip'] + cell
        c0, r0 = np.floor((lo - [area['x0'], area['z0']]) / cell).astype(int)
        c1, r1 = np.ceil((hi - [area['x0'], area['z0']]) / cell).astype(int)
        if min(c0, r0) < 0 or c1 >= G.shape[1] or r1 >= G.shape[0]:
            continue
        cc, rr = [v.ravel() for v in np.meshgrid(np.arange(c0, c1), np.arange(r0, r1))]
        x, z = area['x0'] + cc * cell, area['z0'] + rr * cell
        inner = [shapely.buffer(face, d, single_sided=True, join_style='mitre') for d in (pad['strip'], -pad['strip'])]
        inner = next(p for p in inner if p.contains(shapely.Point(pad['inward'])))
        behind = shapely.contains_xy(inner, x, z)
        low = np.zeros(G.shape, bool)
        for corners in (((0, 0), (0, 1), (1, 1)), ((0, 0), (1, 0), (1, 1))):      # the triangles of Unreal
            shape = shapely.polygons(np.stack([np.c_[x + b * cell, z + a * cell] for a, b in corners], 1))
            touched = shapely.intersects(face, shape)
            for a, b in corners:
                low[rr[touched] + a, cc[touched] + b] = True
        foot = np.interp(shapely.line_locate_point(face, shapely.points(x, z)), s, line[:, 3])
        down = low[rr, cc]
        up = behind & ~down
        before = G[rr, cc].copy()
        G[rr[down], cc[down]] = np.minimum(before, foot)[down]
        G[rr[up], cc[up]] = H[rr, cc][up] - .05
        print(f"wall {pad['name']}: {down.sum()} points at the foot, cut up to {(before - G[rr, cc])[down].max():.1f} m, "
              f"{up.sum()} behind it, filled up to {(G[rr, cc] - before)[up].max(initial=0):.1f} m")


def cut_feet(G, area, data, lines, name, reach=.6, below=.05, around=2.):
    """No ground in front of a door: the terrain squares that touch the strip before a house wall go down to just below the
    foot line of the house. A corner of a square takes the lowest line within `around` metres, or the nearest one: with the
    lowest of the whole square, twice as many points would be cut deep. Only cut, never filled, and never under a road."""
    cell, best = area['cell'], {}
    for p in foot_points(data):
        t = np.gradient(p[:, :2], axis=0) if len(p) > 1 else np.zeros((1, 2))
        side = roadnet.normals_of(t / np.maximum(np.hypot(*t.T), 1e-9)[:, None])
        line = (p[:, :2] - [area['x0'], area['z0']]) / cell
        for off in (-reach, 0, reach):
            q = (p[:, :2] + side * off - [area['x0'], area['z0']]) / cell
            for dx in (0, 1):
                for dz in (0, 1):
                    for c, r, h, q0 in zip(np.floor(q[:, 0]).astype(int) + dx, np.floor(q[:, 1]).astype(int) + dz, p[:, 2] - below, line):
                        near, low = best.get((r, c), (1e9, 1e9))
                        far = max(np.hypot(*(q0 - [c, r])) * cell, around)
                        if far < near - .01:
                            best[r, c] = far, h
                        elif far <= near + .01:
                            best[r, c] = near, min(low, h)
    at = np.array([k for k in best if 0 <= k[0] < G.shape[0] and 0 <= k[1] < G.shape[1]])
    if not len(at):
        return
    on = [l for l in lines if l['cls'] != roadnet.RIVER and not l['bridge'] and not l['tunnel']]
    half = np.concatenate([l['w'] / 2 for l in on])
    d, i = cKDTree(np.concatenate([l['p'] for l in on])).query(at[:, ::-1] * cell + [area['x0'], area['z0']], k=16)
    at = at[(d - half[i]).min(1) > .3]
    want = np.array([best[tuple(k)][1] for k in at])
    cut = G[at[:, 0], at[:, 1]] - want
    G[at[:, 0], at[:, 1]] -= np.maximum(cut, 0)
    print(f'house feet {name}: {(cut > 0).sum()} of {len(cut)} terrain points cut, median {np.median(cut[cut > 0]) if (cut > 0).any() else 0:.2f} m, '
          f'{(cut > 2).sum()} by more than 2 m, at most {max(cut.max(), 0):.1f} m')


def close_holes(tiles, origin, largest=6., cell=60., margin=8.):
    """Small gaps between pieces of asphalt, mostly in the gussets of forks, get a piece of plain asphalt."""
    tri, own = [], []
    for key, mesh in tiles.items():
        if key[0] != 'Road':
            continue
        for material, part in mesh.parts.items():
            if part['idx'] and material in ('M_Asphalt', 'M_Pavement', 'M_Kerb', 'M_Shoulder'):
                t = np.concatenate(part['pos'])[np.concatenate(part['idx'])] + origin[key]
                n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
                t = t[np.abs(n[:, 1]) > .5 * np.linalg.norm(n, axis=1)]
                tri.append(t)
                own.append(np.full(len(t), material == 'M_Asphalt'))
    tri, own = np.concatenate(tri), np.concatenate(own)
    flat = tri[:, :, [0, 2]]
    mid = flat.mean(1)
    tree, corners = cKDTree(mid), cKDTree(tri[own].reshape(-1, 3)[:, [0, 2]])
    heights, count, size = tri[own].reshape(-1, 3)[:, 1], 0, 0.
    # a quick picture (10 cm) shows where to look, the exact shape is worked out only there
    pixel, spots = .1, []
    wide = int((cell + 2 * margin) / pixel)
    for c in np.unique(np.floor(mid[own] / cell).astype(int), axis=0):
        zero = c * cell - margin
        image = Image.new('1', (wide, wide))
        draw = ImageDraw.Draw(image)
        for t in (flat[tree.query_ball_point((c + .5) * cell, cell * .71 + 2 * margin)] - zero) / pixel:
            draw.polygon([tuple(q) for q in t.tolist()], fill=1)
        lab, n = nd.label(~np.asarray(image))
        area = np.bincount(lab.ravel(), minlength=n + 1) * pixel ** 2
        small = [i + 1 for i, box in enumerate(nd.find_objects(lab)) if .015 < area[i + 1] < largest]
        if small:
            for r, q in nd.center_of_mass(lab > 0, lab, small):
                p = zero + np.array([q, r]) * pixel
                if (np.floor(p / cell) == c).all():
                    spots.append(p)
    done = []
    for p in spots:
        i = np.array(tree.query_ball_point(p, 13.))
        whole = shapely.union_all(shapely.buffer(shapely.polygons(flat[i]), .003, join_style='mitre'), grid_size=.001)
        for ring in [r for g in shapely.get_parts(whole) if g.geom_type == 'Polygon' for r in g.interiors]:
            hole = shapely.Polygon(ring).buffer(.006, join_style='mitre')
            if hole.is_empty:
                continue
            hole = max(shapely.get_parts(hole), key=lambda g: g.area)
            x, z = hole.centroid.coords[0]
            if not .002 < hole.area < largest or np.hypot(x - p[0], z - p[1]) > 4 \
                    or any(abs(x - u) + abs(z - v) < .05 for u, v in done):
                continue
            done.append((x, z))
            pts, idx = roadmesh.triangulate(hole)
            d, k = corners.query(pts, k=3)
            y = heights[k]
            if not len(idx) or d[:, 0].max() > 2.5 or np.ptp(y[:, 0]) > 1.5:      # not at the edge of asphalt, or two levels
                continue
            t = np.c_[pts[:, 0], y[:, 0], pts[:, 1]][idx]
            n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
            if np.ptp(y[:, 0]) > .2 and (np.hypot(n[:, 0], n[:, 2]) > np.maximum(.35 * np.abs(n[:, 1]), .02)).any():
                continue        # a ramp steeper than any street: between two roads that lie at different heights
            key = min((q for q in tiles if q[0] == 'Road'), key=lambda q: np.hypot(origin[q][0] - x, origin[q][2] - z))
            uv = [np.c_[np.full(len(pts), 4.), pts[:, 1] % roadmesh.WRAP], np.tile([8., roadmesh.STYLE_JUNCTION], (len(pts), 1)),
                  np.tile([100., 0.], (len(pts), 1)), np.tile([0., .6], (len(pts), 1))]
            tiles[key].add('M_Asphalt', np.c_[pts[:, 0], y[:, 0], pts[:, 1]] - origin[key], np.tile(roadmesh.UP, (len(pts), 1)), uv, idx)
            count, size = count + 1, size + hole.area
    print(f'holes closed in the asphalt: {count}, {size:.1f} m2')
