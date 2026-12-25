"""Roadside objects with the measured roads: guard rails stand where the survey lists them, on the real edge.

On measured roads the list in measured/roads/*.json replaces the rule of prop_place.py; everywhere else the rule stays. A rail
is built from the same separate 2 m modules (beam, post, end). props/barriers.json names every module, with its neighbours,
its fixing and what it stands up to, so that the game can bend or tear out single ones (measured/barriers.json).
"""
import json
import os
import numpy as np
from PIL import Image
from scipy import ndimage as nd
from scipy.spatial import cKDTree

import measured, prop_models, prop_place, prop_world
from build_area import HERE
from prop_place import unit
from prop_world import right
from roadnet import RIVER


def built(source, survey):
    """The built roads in the form that measured.Faces needs. The survey learns which parts were used and its final cross slope."""
    number = {r.id: j for j, r in enumerate(survey.roads)}
    out, slopes = [], {}
    for r in survey.roads:
        r.used = []
    for o in json.load(open(source + '/roads.json', encoding='utf-8')):
        p = np.array(o['points'], float)[:, [0, 2]]
        j, at = number.get(o.get('survey')), np.array(o.get('at', []))
        out.append(dict(p=p, w=np.array(o.get('widths', np.full(len(p), o['width']))), tunnel=o['tunnel'],
                        cls=RIVER if o['cls'] == 'river' else 0, survey=j, at=at))
        if j is not None:
            survey.roads[j].used.append((float(at.min()), float(at.max())))
            slopes.setdefault(j, []).append(np.c_[at, np.array(o['tilt']) * (1 if at[-1] >= at[0] else -1)])
    for j, parts in slopes.items():
        a = np.concatenate(parts)
        a = a[np.argsort(a[:, 0], kind='stable')]
        survey.roads[j].slope = np.interp(survey.roads[j].s, a[:, 0], a[:, 1])
    return out


class World(prop_world.World):
    sides = walls = None

    def __init__(self, source, cfg, survey):
        super().__init__(source, cfg)
        lines = built(source, survey)
        if os.path.exists(source + '/ground.png'):      # measured_walls.py
            self.new, a = self.height, json.load(open(source + '/area.json'))
            self.height = a['zCentre'] + (np.asarray(Image.open(source + '/ground.png')).astype(float) - 32768) * a['zScale'] / 12800
            self.face = np.array(json.load(open(source + '/walls.json')), float).reshape(-1, 4)
            self.walls = cKDTree(self.face[:, :2]) if len(self.face) else None
        if survey.rock:
            self.sides = measured.Faces(survey, lines, self.cell)

    def ground(self, q):
        """The fine meshes of steep sides count as ground too. In front of a wall the terrain lies lower than the old ground."""
        q = np.atleast_2d(q)
        h = np.atleast_1d(super().ground(q)).copy()
        if self.walls is not None:
            d, i = self.walls.query(q, distance_upper_bound=5.)
            near = np.flatnonzero(np.isfinite(d))
            off = q[near] - self.face[i[near], :2]
            near = near[(off * self.face[i[near], 2:]).sum(1) > .3]
            if len(near):
                h[near] = np.minimum(h[near], self.cut(q[near]))
        if self.sides is not None:
            h = self.sides.height(q[:, 0], q[:, 1], h)
        return float(h[0]) if len(h) == 1 else h

    def cut(self, q):
        """The terrain as it was built."""
        return nd.map_coordinates(self.new, [(q[:, 1] - self.z0) / self.cell, (q[:, 0] - self.x0) / self.cell], order=1, mode='nearest')

    def clearance_each(self, q):
        out = np.full(len(q), 99.)
        for i, near in enumerate(self.tree.query_ball_point(q, 14.)):
            if near:
                out[i] = (np.hypot(*(self.pts[near] - q[i]).T) - self.hws[near]).min()
        return out


class Placer(prop_place.Placer):
    def __init__(self, world, survey):
        super().__init__(world)
        self.survey = survey
        self.listed = {r.id for r in survey.roads if any(b['type'] == 'guard_rail' for b in r.barriers)}
        self.modules = []       # every rail module: (run, kind, mesh, index in items, s)
        self.runs_built = []

    def guard_rails(self):
        super().guard_rails()       # the rule, for all other roads
        for r in self.survey.roads:
            if r.id in self.listed:
                for b in r.barriers:
                    if b['type'] == 'guard_rail':
                        self.measured_rail(r, b)

    def wall_module(self, side, a, b, ya, yb):
        """The terrain below a planned wall is lower now: take a deeper wall where that is needed."""
        found = super().wall_module(side, a, b, ya, yb)
        if found is None or self.w.walls is None:
            return found
        f, along, stretch, index = found
        depths = self.cfg['wall']['depths']
        low = self.w.cut(np.linspace(a, b, 9) + f * .05).min()
        while index + 1 < len(depths) and (ya + yb) / 2 - depths[index] > low - self.cfg['wall']['footing']:
            index += 1
        self.gap = max(getattr(self, 'gap', -9.), (ya + yb) / 2 - depths[index] - low)
        return f, along, stretch, index

    def wall_stretch(self, side, q, height):
        """The rule builds no wall on or in front of a side whose shape was measured."""
        if self.w.sides is None:
            return super().wall_stretch(side, q, height)
        free = np.isnan(self.w.sides.height(q[:, 0], q[:, 1], np.full(len(q), np.nan)))
        for run in self.runs(free):
            if len(run) >= 5:
                super().wall_stretch(side, q[run], height[run])

    def measured_rail(self, r, b, offset=.6):
        sign = 1 if b['side'] == 'right' else -1
        s = np.arange(b['start'], b['end'], .25)
        used = np.any([(s >= u0) & (s <= u1) for u0, u1 in r.used] + [np.zeros(len(s), bool)], axis=0)
        s = s[used]
        if len(s) < 16:
            return
        c = np.c_[r.at(s, r.p[:, 0]), r.at(s, r.p[:, 1])]
        t = np.gradient(c, axis=0)
        t /= np.maximum(np.hypot(*t.T), 1e-9)[:, None]
        half = r.at(s, r.w)[:, None] / 2
        q = c + np.array([right(v) for v in t]) * sign * (half + offset)
        # the verge falls away a little beside the asphalt
        y = r.at(s, r.y) + r.at(s, r.slope) * sign * half[:, 0] - .05
        u = np.r_[0, np.cumsum(np.hypot(*np.diff(q, axis=0).T))]
        n = max(2, int(round(u[-1] / prop_models.BEAM)) + 1)
        v = np.linspace(0, u[-1], n)
        q, y, s = np.c_[np.interp(v, u, q[:, 0]), np.interp(v, u, q[:, 1])], np.interp(v, u, y), np.interp(v, u, s)
        on_road = np.array([p for p in q])
        ok = self.w.clearance_each(on_road) >= .4
        ok &= np.array([not self.w.in_junction(p[None]) for p in q])
        if self.w.mouths is not None:
            ok &= self.w.mouths.query(q)[0] > 2.
        for run in self.runs(ok):
            if len(run) > 3:
                self.measured_run(r, b, sign, q[run], y[run], s[run])

    def measured_run(self, r, b, side, q, y, s):
        run = len(self.runs_built)
        self.runs_built.append(dict(road=r.id, side=b['side'], start=round(float(s[0]), 1), end=round(float(s[-1]), 1),
                                    model=b.get('model', 'w_beam'), basis=b.get('basis', '')))
        beams = len(q) - 1
        for i in range(beams):
            d, mid = q[i + 1] - q[i], (q[i] + q[i + 1]) / 2
            f = right(unit(d)) * -side
            along = unit(np.array([d[0], y[i + 1] - y[i], d[1]])) * np.sign(right(f) @ d)
            stretch = np.hypot(np.linalg.norm(d), y[i + 1] - y[i]) / prop_models.BEAM
            self.add('rail_beam', mid, (y[i] + y[i + 1]) / 2, f, along, stretch)
            self.modules.append((run, i, 'beam', 'rail_beam', len(self.items['rail_beam']) - 1, float((s[i] + s[i + 1]) / 2)))
            self.rail_length['survey'] += stretch * prop_models.BEAM
            self.checks.append(('rail_beam', np.array([q[i], mid, q[i + 1]]), .35, mid, None))
        for i, p in enumerate(q):
            d = unit(q[min(i + 1, beams)] - q[max(i - 1, 0)])
            self.add('rail_post', p, y[i], right(d) * -side)
            self.modules.append((run, i, 'post', 'rail_post', len(self.items['rail_post']) - 1, float(s[i])))
            self.checks.append(('rail_post', p[None], .35, p, None))
        for at, towards in ((0, q[0] - q[1]), (-1, q[-1] - q[-2])):
            d = unit(towards)
            forward = d * (1 if at == -1 else -1)
            f = right(forward) * -side
            tail = np.array([q[at] + d * k for k in (1.5, 3.0)])
            if self.allowed(tail, .2):
                mesh = 'rail_end_plus' if right(f) @ d > 0 else 'rail_end_minus'
                self.add(mesh, q[at], y[at], f)
                self.modules.append((run, 0 if at == 0 else beams - 1, 'end', mesh, len(self.items[mesh]) - 1, float(s[at])))
                self.checks.append((mesh, tail, .2, q[at], None))
        for l_n, l in enumerate(self.w.lines):      # no delineators behind a rail
            if l.survey == r.id:
                at = [nearest(l, p) for p in (q[0], q[-1])]
                if at[0][1] < 9 and at[1][1] < 9:
                    self.railed[l_n, side * sense(l, r)].append(tuple(sorted(a[0] for a in at)))


def nearest(l, p):
    d = np.hypot(*(l.p - p).T)
    k = int(d.argmin())
    return float(l.s[k]), float(d[k])


def sense(l, r):
    """1 where the line runs like its survey, -1 against it."""
    k = [int(np.hypot(*(r.p - p).T).argmin()) for p in (l.p[0], l.p[-1])]
    return 1 if k[1] >= k[0] else -1


def check(world, placer):
    """Like build_props.check, with the true width at every place."""
    pts = np.concatenate([c[1] for c in placer.checks])
    kind = np.concatenate([[c[0].split('_')[0]] * len(c[1]) for c in placer.checks])
    clear = world.clearance_each(pts)
    inside = np.array([world.in_junction(p[None]) for p in pts])
    ground = np.array([0 if c[4] is None else c[4] - world.ground(c[3]) for c in placer.checks])
    report = dict(points=len(pts), onCarriageway=int((clear < 0).sum()), inJunction=int(inside.sum()),
                  maxHeightError=round(float(np.abs(ground).max()), 3),
                  closestToRoadEdge={k: round(float(clear[kind == k].min()), 2) for k in sorted(set(kind))})
    print('checks:', json.dumps(report))
    if report['onCarriageway'] or report['inJunction']:
        raise SystemExit('placement rules broken')
    return report


def barriers(placer, area, tile, names):
    """Every breakable module: which instance it is, its neighbours, and its values from measured/barriers.json."""
    kinds = json.load(open(HERE + '/measured/barriers.json', encoding='utf-8'))
    place = {}
    for mesh, items in placer.items.items():        # the same order as in placement.json
        count = {}
        for i, it in enumerate(items):
            t = f"{int((it[0] - area['x0']) // tile):02d}_{int((it[2] - area['z0']) // tile):02d}"
            place[mesh, i] = t, count.get(t, 0)
            count[t] = count.get(t, 0) + 1
    out = []
    for run, k, part, mesh, i, s in placer.modules:
        t, n = place[mesh, i]
        out.append([run, k, part, names[mesh], t, n, round(s, 1)])
    walls = []
    for w, run in enumerate(placer.wall_run):
        index = {id(it): i for mesh in {m for m, _ in run} for i, it in enumerate(placer.items[mesh])}
        walls.append([[names[mesh], *place[mesh, index[id(it)]]] for mesh, it in run])
    return dict(kinds=kinds, runs=placer.runs_built, columns=['run', 'number', 'part', 'mesh', 'tile', 'instance', 's'], modules=out, walls=walls)


def write_barriers(out, placer, area, tile, names):
    data = barriers(placer, area, tile, names)
    with open(out + '/barriers.json', 'w', encoding='utf-8') as f:
        json.dump(data, f, separators=(',', ':'))
    print('breakable: rail runs', len(data['runs']), 'modules', len(data['modules']), 'walls', len(data['walls']),
          'wall modules', sum(map(len, data['walls'])))
