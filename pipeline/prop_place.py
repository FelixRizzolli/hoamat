"""Placement rules. Every instance is [x, y, z, facing x, facing z, along x, along y, along z, scale].

'facing' is the local +X of the model (towards the road), 'along' its local right side (glTF z).
"""
import collections
import numpy as np
import shapely
from scipy import ndimage as nd
from lamps import LAMPS
import prop_models
from prop_world import right


def unit(v):
    return v / max(np.linalg.norm(v), 1e-9)


class Placer:
    listed = frozenset()        # measured roads that bring their own list of guard rails

    def __init__(self, world):
        self.w, self.cfg = world, world.cfg
        self.rng = np.random.default_rng(self.cfg['seed'])
        self.items = collections.defaultdict(list)
        self.checks = []        # (mesh, footprint, margin, ground height used)
        self.lights = []
        self.signs = {}         # mesh name -> description of a sign mesh
        self.rail_length = collections.Counter()    # metres per road class
        self.wall_run = []      # the modules of each unbroken wall, for the control
        self.used = collections.defaultdict(list)
        self.railed = collections.defaultdict(list)     # (line, side) -> ranges of distances

    # ---- basics

    def allowed(self, footprint, margin):
        w = self.w
        return w.clearance(footprint) >= margin and not w.in_junction(footprint) and \
            not (w.mouths and w.mouths.query(footprint)[0].min() < self.cfg['tunnelMouth']) and \
            not any(shapely.contains_xy(b, footprint[:, 0], footprint[:, 1]).any() for b in w.blocked)

    def free(self, p, radius, group='point'):
        cell = lambda q: (int(q[0] // 32), int(q[1] // 32))
        cx, cz = cell(p)
        for i in (-1, 0, 1):
            for k in (-1, 0, 1):
                for q, r in self.used[group, cx + i, cz + k]:
                    if np.hypot(*(p - q)) < radius + r:
                        return False
        return True

    def take(self, p, radius, group='point'):
        self.used[group, int(p[0] // 32), int(p[1] // 32)].append((p, radius))

    def add(self, mesh, p, y, facing, along=None, scale=1.):
        f = unit(facing)
        if along is None:
            r = right(f)
            along = (r[0], 0, r[1])
        self.items[mesh].append([round(float(v), 3) for v in (p[0], y, p[1], f[0], f[1], *along, scale)])

    def upright(self, mesh, p, facing, footprint, margin, radius):
        """Put one object on the ground, if the rules allow it."""
        if not self.allowed(footprint, margin) or not self.free(p, radius):
            return False
        y = self.w.ground(p)
        self.add(mesh, p, y, facing)
        self.take(p, radius)
        self.checks.append((mesh, footprint, margin, p, y))
        return True

    # ---- guard rails and walls

    def offset_path(self, l, side, offset, step=prop_models.BEAM):
        """Points every 'step' metres beside a line, with the matching distance along the road."""
        s = np.linspace(0, l.length, max(2, int(l.length / .5) + 1))
        q = np.array([l.beside(v, side, offset) for v in s])
        u = np.r_[0, np.cumsum(np.hypot(*np.diff(q, axis=0).T))]
        if u[-1] < step:
            return None
        t = np.linspace(0, u[-1], max(2, int(round(u[-1] / step)) + 1))
        return np.c_[np.interp(t, u, q[:, 0]), np.interp(t, u, q[:, 1])], np.interp(t, u, s)

    @staticmethod
    def runs(flag):
        lab, n = nd.label(flag)
        return [np.flatnonzero(lab == i + 1) for i in range(n)]

    def tidy(self, flag, close, shortest):
        """Close small gaps and drop short pieces (lengths in modules)."""
        flag = flag.copy()
        for run in self.runs(~flag):
            if len(run) <= close and run[0] > 0 and run[-1] < len(flag) - 1:
                flag[run] = True
        for run in self.runs(flag):
            if len(run) < shortest:
                flag[run] = False
        return flag

    def bridge_ends(self):
        return [p for l in self.w.roads if l.bridge for p in (l.p[0], l.p[-1])]

    def outer_bend(self, l, s, side):
        """Where the given side is the outer side of a tight bend."""
        c = self.cfg['guardRail']
        half = c['bendWindow'] / 2
        turn = []
        for v in s:
            a, b = l.at(v - half)[1], l.at(v + half)[1]
            turn.append(np.arctan2(a[0] * b[1] - a[1] * b[0], a @ b))     # positive: turns right
        span = np.minimum(s + half, l.length) - np.maximum(s - half, 0)
        turn = np.array(turn)
        return (np.abs(turn) * c['bendRadius'] > span) & (-np.sign(turn) == side)

    def guard_rails(self):
        c, w = self.cfg['guardRail'], self.w
        ends = np.array(self.bridge_ends())
        module = prop_models.BEAM
        for n, l in enumerate(w.lines):
            if l.cls not in self.cfg['classes']['guardRail'] or l.bridge or l.survey in self.listed:
                continue
            approach = [np.hypot(*(ends - p).T).min() < 3 for p in (l.p[0], l.p[-1])]
            for side in (1, -1):
                path = self.offset_path(l, side, c['offset'])
                if path is None:
                    continue
                q, s = path
                if l.cls == 'motorway':
                    steep = np.ones(len(s), bool)
                else:
                    probes = np.array([w.ground(np.array([l.beside(v, side, d) for d in c['probe']])) for v in s])
                    drop = np.array([l.at(v)[2] for v in s]) - probes.min(1)
                    if l.cls in self.cfg['classes']['signed']:
                        steep = (drop > c['drop']) | (self.outer_bend(l, s, side) & (drop > c['bendDrop']))
                    else:
                        steep = drop > c['dropMinor']
                if approach[0]:
                    steep |= s < c['bridgeApproach']
                if approach[1]:
                    steep |= s > l.length - c['bridgeApproach']
                steep = self.tidy(steep, int(c['closeGap'] / module), int(c['minRun'] / module))
                ok = steep & np.array([self.allowed(p[None], .4) for p in q])
                for run in self.runs(ok):
                    if len(run) > 3:
                        self.rail_run(n, side, l, q[run], s[run])

    def pieces(self, q, shortest, longest_step, rough):
        """Cut a row of points where the ground breaks away. Returns index ranges of unbroken pieces."""
        y = np.atleast_1d(self.w.ground(q))
        length = np.hypot(*np.diff(q, axis=0).T)
        sag = np.abs(np.atleast_1d(self.w.ground((q[:-1] + q[1:]) / 2)) - (y[:-1] + y[1:]) / 2)
        ok = (length > .8) & (length < 3) & (sag <= rough) & (np.abs(np.diff(y)) <= longest_step)
        return [(run[0], run[-1] + 2) for run in self.runs(ok) if len(run) >= shortest]

    def rail_run(self, n, side, l, q, s):
        for a, b in self.pieces(q, 3, 2., .3):
            self.rail_piece(n, side, q[a:b], s[a:b])

    def rail_piece(self, n, side, q, s):
        w = self.w
        y = np.atleast_1d(w.ground(q))
        self.railed[n, side].append((s.min(), s.max()))
        for i in range(len(q) - 1):
            a, b = q[i], q[i + 1]
            d = b - a
            mid = (a + b) / 2
            f = right(unit(d)) * -side
            along = unit(np.array([d[0], y[i + 1] - y[i], d[1]])) * np.sign(right(f) @ d)
            stretch = np.hypot(np.linalg.norm(d), y[i + 1] - y[i]) / prop_models.BEAM
            self.add('rail_beam', mid, (y[i] + y[i + 1]) / 2, f, along, stretch)
            self.rail_length[w.lines[n].cls] += stretch * prop_models.BEAM
            self.checks.append(('rail_beam', np.array([a, mid, b]), .35, mid, (y[i] + y[i + 1]) / 2))
        for i, p in enumerate(q):
            d = unit(q[min(i + 1, len(q) - 1)] - q[max(i - 1, 0)])
            self.add('rail_post', p, y[i], right(d) * -side)
            self.checks.append(('rail_post', p[None], .35, p, y[i]))
        for at, towards in ((0, q[0] - q[1]), (-1, q[-1] - q[-2])):
            d = unit(towards)       # points away from the run
            forward = d * (1 if at == -1 else -1)
            f = right(forward) * -side
            end = 'rail_end_plus' if right(f) @ d > 0 else 'rail_end_minus'
            tail = np.array([q[at] + d * k for k in (1.5, 3.0)])
            if self.allowed(tail, .2):
                self.add(end, q[at], y[at], f)
                self.checks.append((end, tail, .2, q[at], y[at]))

    def walls(self):
        c, w = self.cfg['wall'], self.w
        for l in w.lines:
            if l.cls not in self.cfg['classes']['wall'] or l.bridge:
                continue
            for side in (1, -1):
                path = self.offset_path(l, side, c['offset'])
                if path is None:
                    continue
                q, s = path
                road = np.array([l.at(v)[2] for v in s])
                behind = np.array([w.ground(np.array([l.beside(v, side, d) for d in
                                                      (c['offset'] + c['back'], 11.0)])) for v in s])
                rise = behind[:, 0] - np.atleast_1d(w.ground(q))
                flag = (rise > c['rise']) & (behind[:, 1] - road > c['uphill'])
                flag = self.tidy(flag, 2, int(c['minRun'] / prop_models.BEAM))
                back = np.array([l.beside(v, side, c['offset'] + c['bank']) for v in s])
                ok = flag & np.array([self.allowed(np.array([a, b]), c['offset'] - .3) and self.free(a, .8, 'wall')
                                      and self.free(a, .8, 'sign')
                                      for a, b in zip(q, back)])
                height = np.clip(rise + .3, *c['height'])
                for run in self.runs(ok):
                    if len(run) >= 5:
                        self.wall_stretch(side, q[run], height[run])

    def wall_crest(self, q, height):
        """Crest height at every point: smooth, and stepping down into the ground towards both ends."""
        start, rise = self.cfg['wall']['taper']
        ground = np.atleast_1d(self.w.ground(q))
        k = np.arange(len(q))
        limit = start + rise * np.minimum(k, k[::-1])
        smoothed = nd.gaussian_filter1d(ground + np.minimum(height, limit), 1.0, mode='nearest')
        return np.minimum(np.maximum(smoothed, ground + .25), ground + limit)

    def wall_module(self, side, a, b, ya, yb):
        """Frame of one module and the variant that reaches far enough down, or None.

        The crest runs from (a, ya) to (b, yb). A sloped module leans along the road, so its foot is tested
        where it really ends up."""
        d = b - a
        length = np.linalg.norm(d)
        if not .8 < length < 3 or abs(yb - ya) > self.cfg['wall']['maxSlope'] * length:
            return None
        f = right(unit(d)) * -side
        along = unit(np.array([d[0], yb - ya, d[1]])) * np.sign(right(f) @ d)
        stretch = np.hypot(length, yb - ya) / prop_models.BEAM
        f3 = np.array([f[0], 0, f[1]])
        up = np.cross(along, f3)
        up *= np.sign(up[1]) / np.linalg.norm(up)
        crest = np.array([(a[0] + b[0]) / 2, (ya + yb) / 2, (a[1] + b[1]) / 2])
        face = np.array([crest + along * z * stretch + f3 * x
                         for z in np.linspace(-1.1, 1.1, 23) for x in (.05, -.25, -.55)])
        # terrain that sticks out in front of the face would cut the lower edge into teeth
        t = np.linspace(0, 1, 9)
        front = a + np.outer(t, d) + f * .1
        ground = self.w.ground(np.array([a, b]))
        if (self.w.ground(front) - (ground[0] + t * (ground[1] - ground[0]))).max() > self.cfg['wall']['bump']:
            return None
        for index, depth in enumerate(self.cfg['wall']['depths']):
            foot = face - up * depth
            if (self.w.ground(foot[:, [0, 2]]) - foot[:, 1]).min() >= self.cfg['wall']['footing']:
                return f, along, stretch, index
        return None

    def wall_stretch(self, side, q, height):
        """Cut a run where the ground is too rough for one module, then build the unbroken parts."""
        crest = self.wall_crest(q, height)
        ok = np.array([self.wall_module(side, q[i], q[i + 1], crest[i], crest[i + 1]) is not None
                       for i in range(len(q) - 1)])
        for part in self.runs(ok):
            first, last = part[0], part[-1] + 1
            while last - first >= 4:
                points = q[first:last + 1]
                crest = self.wall_crest(points, height[first:last + 1])    # the ends fade into the ground
                frames = [self.wall_module(side, points[i], points[i + 1], crest[i], crest[i + 1])
                          for i in range(len(points) - 1)]
                bad = next((i for i, m in enumerate(frames) if m is None), None)
                if bad is None:
                    self.wall_piece(points, crest, frames)
                    break
                if bad >= 4:      # keep the part before the problem, then go on behind it
                    self.wall_stretch(side, q[first:first + bad + 1], height[first:first + bad + 1])
                first += bad + 1

    def wall_piece(self, points, crest, frames):
        built = []
        for i, (f, along, stretch, depth) in enumerate(frames):
            a, b = points[i], points[i + 1]
            mesh = f'wall_{depth}_{"ab"[self.rng.integers(2)]}'
            mid = (a + b) / 2
            self.add(mesh, mid, (crest[i] + crest[i + 1]) / 2, f, along, stretch)
            self.checks.append((mesh, np.array([a, mid, b]), self.cfg['wall']['offset'] - .3, mid, None))
            built.append((mesh, self.items[mesh][-1]))
            self.take(a, .8, 'wall')
        self.wall_run.append(built)

    # ---- signs

    def sign(self, mesh, spec, p, facing, half_width, margin=.4):
        f = unit(facing)
        across = right(f)
        footprint = np.array([p - across * half_width, p, p + across * half_width])
        if self.upright(mesh, p, f, footprint, margin, half_width):
            self.signs[mesh] = spec
            self.take(p, half_width, 'sign')
            return True
        return False

    def sign_beside(self, mesh, spec, p, heading, half_road, half_width):
        """Stand a sign on the right of traffic that drives along 'heading', facing it."""
        for along in (0, 4, -4, 8, -8, 13, -13):
            for offset in (1.5, 2.2):
                q = p + heading * along + right(heading) * (half_road + offset)
                if self.sign(mesh, spec, q, -heading, half_width):
                    return True
        return False

    def road_at(self, p):
        """Half width of the road that passes through a point."""
        near = self.w.tree.query_ball_point(p, 3.)
        return max([self.w.hws[k] for k in near], default=3.)

    def entrances(self):
        """Town name and 50 sign where a main road reaches Auer or Montan."""
        w = self.w
        signed = set(self.cfg['classes']['signed'])
        done = []
        for (a, b), (length, cls) in w.edges.items():
            if cls not in signed or length < 1:
                continue
            for town, label in w.towns.items():
                if w.village(w.nodes[b]) != label or w.village(w.nodes[a]) == label:
                    continue
                heading = unit(w.nodes[b] - w.nodes[a])
                ahead = w.walk(b, heading, 90)
                behind = w.walk(a, -heading, 60)
                if np.mean([w.village(w.nodes[k]) == label for k in ahead]) < .8 or \
                        np.mean([w.village(w.nodes[k]) == 0 for k in behind]) < .7:
                    continue
                p = w.nodes[b]
                if any(t == town and np.hypot(*(p - q)) < 150 and h @ heading > .3 for t, q, h in done):
                    continue
                it = next(t['it'] for t in self.cfg['towns'] if t['de'] == town)
                if not self.sign_beside(f'sign_town_{town}', ('town', town, it), p, heading, self.road_at(p), .7):
                    continue
                done.append((town, p, heading))
                if len(ahead) > 3:
                    k = ahead[min(len(ahead) - 1, 4)]
                    d = unit(w.nodes[k] - w.nodes[ahead[max(0, min(len(ahead) - 1, 4) - 1)]])
                    self.sign_beside('sign_speed_50', ('speed', '50'), w.nodes[k], d, self.road_at(w.nodes[k]), .3)
        return collections.Counter(t for t, _, _ in done)

    def slow_streets(self):
        c, w = self.cfg['speed30'], self.w
        placed = []
        signed = [i for i, l in enumerate(w.lines) if l.cls in self.cfg['classes']['signed']]
        for l in w.lines:
            if l.cls != 'residential' or l.length < 40:
                continue
            for end, s, sense in ((l.p[0], 14, 1), (l.p[-1], l.length - 14, -1)):
                if not any(w.own[k] in signed for k in w.tree.query_ball_point(end, 4.)):
                    continue
                p, d, _ = l.at(s)
                near = any(w.village(p) == label and np.hypot(*(p - t['at'])) < c['radius']
                           for t in self.cfg['towns'] for name, label in w.towns.items() if name == t['de'])
                if not near or any(np.hypot(*(p - q)) < c['gap'] for q in placed):
                    continue
                if self.sign_beside('sign_speed_30', ('speed', '30'), p, d * sense, l.hw, .3):
                    placed.append(p)

    def directions(self):
        """Direction signs before the junctions of the main roads."""
        w = self.w
        signed = set(self.cfg['classes']['signed'])
        ways = [(d, w.way_to(d['at'])) for d in self.cfg['destinations']]
        arms = collections.defaultdict(set)
        for (a, b), (_, cls) in w.edges.items():
            if cls in signed:
                arms[a].add(b)
        forks = [a for a, n in arms.items() if len(n) > 2 or any(
            w.edges[a, b][1] in signed for b in w.next[a] for c in [0] if len(arms[a]) > 1
            and any(w.edges[a, x][1] == 'join' for x in w.next[a]))]
        clusters = []
        for a in sorted(forks):
            if all(np.hypot(*(w.nodes[a] - w.nodes[c])) > 60 for c in clusters):
                clusters.append(a)
        placed = []
        for c in clusters:
            centre = w.nodes[c]
            near = w.node_tree.query_ball_point(centre, 45)
            for a in near:
                dist = np.hypot(*(w.nodes[a] - centre))
                if not (32 < dist <= 37.5 and a in arms):
                    continue
                heading = unit(centre - w.nodes[a])
                if any(np.hypot(*(w.nodes[a] - q)) < 80 and h @ heading > .6 for q, h in placed):
                    continue
                plates = []
                for dest, (dist_to, nxt) in ways:
                    if np.hypot(*(centre - dest['at'])) < 500:
                        continue
                    path = [a]
                    while nxt[path[-1]] >= 0 and len(path) < 60:
                        path.append(nxt[path[-1]])
                    gap = [np.hypot(*(w.nodes[k] - centre)) for k in path]
                    passed = next((i for i, g in enumerate(gap) if g < 20), None)
                    if passed is None:
                        continue
                    out = next((w.nodes[k] for k, g in zip(path[passed:], gap[passed:]) if g > 30), None)
                    if out is None:
                        continue
                    o = unit(out - centre)
                    angle = np.degrees(np.arctan2(heading[0] * o[1] - heading[1] * o[0], heading @ o))
                    if abs(angle) > 150:
                        continue
                    turn = 'straight' if abs(angle) < 35 else 'right' if angle > 0 else 'left'
                    local = bool(w.village(centre) and dist_to[a] < 1500)
                    plates.append((dist_to[a], dest['name'], turn, local))
                plates = [pl[1:] for pl in sorted(plates)[:3]]
                if not plates or all(t == 'straight' for _, t, _ in plates):
                    continue
                plates.sort(key=lambda pl: ('straight', 'left', 'right').index(pl[1]))
                key = tuple(plates)
                mesh = next((m for m, s in self.signs.items() if s == ('direction', key)), None)
                mesh = mesh or f'sign_dir_{sum(m.startswith("sign_dir") for m in self.signs):02d}'
                p = w.nodes[a]
                if self.sign_beside(mesh, ('direction', key), p, heading, self.road_at(p), .78):
                    placed.append((p, heading))

    def hairpins(self):
        c, w = self.cfg['hairpin'], self.w
        found = []
        for l in w.lines:
            if l.cls not in self.cfg['classes']['hairpin'] or l.bridge or l.length < c['window']:
                continue
            s = np.arange(0, l.length, 2.)
            d = np.array([l.at(v)[1] for v in s])
            a = np.degrees(np.unwrap(np.arctan2(d[:, 1], d[:, 0])))
            half = int(c['window'] / 4)
            change = np.array([a[min(i + half, len(a) - 1)] - a[max(i - half, 0)] for i in range(len(a))])
            curvature = np.abs(np.gradient(nd.uniform_filter1d(a, 5), 2.))
            for run in self.runs(np.abs(change) >= c['angle']):
                apex = run[np.argmax(curvature[run])]
                lo = hi = apex
                while lo > 0 and curvature[lo - 1] > 1.4:
                    lo -= 1
                while hi < len(s) - 1 and curvature[hi + 1] > 1.4:
                    hi += 1
                p = l.at(s[apex])[0]
                if any(np.hypot(*(p - q)) < 30 for q in found):
                    continue
                found.append(p)
                outer = -np.sign(change[apex])      # turning right: the outer side is the left one
                for v in np.arange(s[lo] + 2, s[hi] - 1, c['chevronSpacing']):
                    q = l.beside(v, outer, c['offset'])
                    heading = l.at(v)[1]
                    facing = -right(heading) * outer
                    board = np.array([q - facing * .3, q, q + facing * .3])
                    if self.upright('sign_chevron', q, facing, board, .6, .5):
                        self.take(q, .5, 'sign')
                        self.signs['sign_chevron'] = ('chevron',)
                for v, sense in ((s[lo] - c['limitAhead'], 1), (s[hi] + c['limitAhead'], -1)):
                    if 0 < v < l.length:
                        p, d, _ = l.at(v)
                        self.sign_beside(f'sign_speed_{c["limit"]}', ('speed', c['limit']), p, d * sense, l.hw, .3)
        self.found_hairpins = found

    # ---- lamps, poles, delineators

    def lamp_model(self, l):
        """The kind of lamp along a road, None for no lamps."""
        main = l.cls in self.cfg['classes']['lampMain']
        if not (main or l.cls in self.cfg['classes']['street']) or l.bridge:
            return None
        c, town = self.cfg['lamp'], self.w.village(l.at(l.length / 2)[0])
        for rule in c['rules']:
            if town == self.w.towns[rule['town']] and l.name.startswith(rule.get('road', '')) and \
                    (main or not rule.get('mainOnly')):
                return rule['model']
        return c['main'] if main else c['street']

    def lamps(self):
        c, w = self.cfg['lamp'], self.w
        first_light = dict(zip(LAMPS, np.cumsum([0] + [len(lamp.lights) for lamp in LAMPS.values()])))
        order = sorted(range(len(w.lines)), key=lambda i: w.lines[i].cls not in self.cfg['classes']['lampMain'])
        for n in order:
            l = w.lines[n]
            usual = self.lamp_model(l)
            if not usual:
                continue
            k = c['models'][usual]
            preferred = 1 if n % 2 else -1
            for s in np.arange(min(9, l.length / 2), l.length, k['spacing']):
                for side in (preferred, -preferred):
                    p = l.beside(s, side, k['offset'])
                    f = unit(-right(l.at(s)[1]) * side)
                    square = [q['model'] for q in c['squares'] if np.hypot(*(p - q['at'])) < q['radius']]
                    model = 'lamp_' + (square or [usual])[0]
                    if w.village(p) and self.free(p, c['minGap'] / 2, 'lamp') and self.free(p, c['signGap'], 'sign') and \
                            self.free(p, .6, 'wall') and self.upright(model, p, f, p[None], .9, .5):
                        self.take(p, c['minGap'] / 2, 'lamp')
                        y = w.ground(p)
                        if LAMPS[model].glass():
                            self.add(model + '_glass', p, y, f)
                        for i, light in enumerate(LAMPS[model].lights):
                            (x, up, z), (ax, ay, az) = light['at'], light['aim']
                            at, aim = p + f * x + right(f) * z, f * ax + right(f) * az
                            self.lights.append([int(first_light[model]) + i] + [round(float(v), 3) for v in (
                                at[0], y + up, at[1], aim[0], ay, aim[1])])
                        break

    def poles(self):
        c, w = self.cfg['poles'], self.w
        for n, l in enumerate(w.lines):
            if l.cls not in self.cfg['classes']['poles'] or l.bridge or l.length < c['minLine'] or n % 2:
                continue
            last = None
            for s in np.arange(10, l.length - 5, c['spacing']):
                p = l.beside(s, 1, c['offset'])
                f = -right(l.at(s)[1])
                if w.village(p) or not self.free(p, 4, 'sign') or not self.free(p, 1.5, 'wall') or not self.upright('pole', p, f, p[None], 1.2, .6):
                    last = None
                    continue
                y = w.ground(p)
                if last is not None:
                    a, ya = last
                    d = p - a
                    if np.linalg.norm(d) < c['spacing'] * 1.3:
                        side = right(unit(right(unit(d)) * -1))
                        along = unit(np.array([d[0], y - ya, d[1]])) * np.sign(side @ d)
                        self.add('wires', (a + p) / 2, (y + ya) / 2, -right(unit(d)), along,
                                 np.hypot(np.linalg.norm(d), y - ya))
                last = p, y

    def delineators(self):
        c, w = self.cfg['delineator'], self.w
        for n, l in enumerate(w.lines):
            if l.cls not in self.cfg['classes']['main'] or l.bridge:
                continue
            s = c['spacing'] / 2
            while s < l.length:
                turn = np.arccos(np.clip(l.at(s - 10)[1] @ l.at(s + 10)[1], -1, 1))
                for side in (1, -1):
                    if any(a - 4 <= s <= b + 4 for a, b in self.railed[n, side]):
                        continue
                    p = l.beside(s, side, c['offset'])
                    if not w.village(p):
                        self.upright('delineator', p, -right(l.at(s)[1]) * side, p[None], .5, .4)
                s += c['curveSpacing'] if turn * c['curveRadius'] > 20 else c['spacing']

    def run(self):
        entrances = self.entrances()
        self.directions()
        self.hairpins()
        self.slow_streets()
        self.guard_rails()
        self.walls()
        self.lamps()
        self.poles()
        self.delineators()
        return entrances
