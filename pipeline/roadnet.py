"""The road network: which pieces continue each other, and smooth centre lines.

A line is a dict with cls, name, bridge, tunnel, layer, width and p (n x 2, metres). Pieces that continue each other
form a chain: it is smoothed as one curve and carries one running length for the road markings.
"""
import collections
import numpy as np
from scipy import ndimage as nd, sparse
from scipy.sparse.linalg import spsolve

RAIL, RIVER = 11, 12
LEDGE = {1, 2, 3, 4, 5, 6}      # road classes that may move sideways onto their ledge


def arc(p):
    return np.r_[0, np.cumsum(np.hypot(*np.diff(p, axis=0).T))]


def normals_of(t):
    """Unit vectors to the right of the directions t (z is south)."""
    return np.c_[-t[:, 1], t[:, 0]]


def rounded(p, corner=70.):
    """Points every metre along a curve through all of p, and the index of each corner point.

    Mapped roads have straight pieces between their points. Here every point gets the direction of the
    circle through it and its neighbours, so that bends are round. Sharp corners stay as they are."""
    d = np.diff(p, axis=0)
    length = np.maximum(np.hypot(*d.T), 1e-6)
    d = d / length[:, None]
    into, out = d.copy(), d.copy()      # direction at the end and at the start of each piece
    for k in range(1, len(p) - 1):
        if d[k - 1] @ d[k] > np.cos(np.radians(corner)):
            t = d[k - 1] * length[k] + d[k] * length[k - 1]
            into[k - 1] = out[k] = t / max(np.hypot(*t), 1e-9)
    pts, cuts = [p[:1]], [0]
    for k in range(len(d)):
        near = [length[j] for j in (k - 1, k + 1) if 0 <= j < len(d)]
        reach = min([length[k]] + [1.6 * n for n in near])
        u = np.linspace(0, 1, max(2, int(np.ceil(length[k])) + 1))[1:, None]
        a, b = out[k] * reach, into[k] * reach
        pts.append((2 * u ** 3 - 3 * u ** 2 + 1) * p[k] + (u ** 3 - 2 * u ** 2 + u) * a
                   + (3 * u ** 2 - 2 * u ** 3) * p[k + 1] + (u ** 3 - u ** 2) * b)
        cuts.append(cuts[-1] + len(u))
    return np.concatenate(pts), cuts


def group(cls):
    return 'river' if cls == RIVER else 'rail' if cls == RAIL else 'road'


def outgoing(line, end, reach=8.):
    """Unit direction from one end into the line."""
    p = line['p'] if end == 0 else line['p'][::-1]
    s = arc(p)
    d = min(reach, s[-1])
    v = np.array([np.interp(d, s, p[:, 0]), np.interp(d, s, p[:, 1])]) - p[0]
    return v / max(np.linalg.norm(v), 1e-9)


def find_nodes(lines):
    """Join line ends that lie within half a metre. Sets line['node'] = [start, end]."""
    nodes, grid = [], collections.defaultdict(list)
    for i, l in enumerate(lines):
        l['node'] = [None, None]
        for end in (0, 1):
            q = l['p'][-end]
            g = group(l['cls'])
            cx, cz = int(q[0] // 2), int(q[1] // 2)
            found = next((n for dx in (-1, 0, 1) for dz in (-1, 0, 1) for n in grid[g, cx + dx, cz + dz]
                          if np.hypot(*(nodes[n]['at'] - q)) < .5), None)
            if found is None:
                found = len(nodes)
                nodes.append(dict(at=q.copy(), ends=[]))
                grid[g, cx, cz].append(found)
            nodes[found]['ends'].append((i, end))
            l['node'][end] = found
    return nodes


def make_chains(lines, nodes):
    """Pair the ends that continue each other and follow the pairs."""
    pair = {}
    for n in nodes:
        ends = n['ends']
        options = []
        for a in range(len(ends)):
            for b in range(a + 1, len(ends)):
                (i, ei), (j, ej) = ends[a], ends[b]
                turn = np.degrees(np.arccos(np.clip(-outgoing(lines[i], ei) @ outgoing(lines[j], ej), -1, 1)))
                cost = turn + 25 * (lines[i]['cls'] != lines[j]['cls']) + 3 * abs(lines[i]['width'] - lines[j]['width'])
                if len(ends) == 2 and turn < 150 or turn < 45:
                    options.append((cost, ends[a], ends[b]))
        for _, a, b in sorted(options):
            if a not in pair and b not in pair and a[0] != b[0]:
                pair[a], pair[b] = b, a
    used, chains = set(), []
    starts = [(i, e) for i in range(len(lines)) for e in (0, 1) if (i, e) not in pair]
    for i, e in starts + [(i, 0) for i in range(len(lines))]:
        if i in used:
            continue
        chain = []
        while i not in used:
            used.add(i)
            chain.append((i, 1 if e == 0 else -1))
            out = (i, 1 - e)
            if out not in pair:
                break
            i, e = pair[out]
        chains.append(chain)
    return chains


def relax(p, pinned, style, half):
    """Smooth a densely sampled polyline without leaving it by more than the tolerance."""
    n = len(p)
    if n < 4:
        return p.copy()
    d2 = sparse.diags([1., -2., 1.], [0, 1, 2], shape=(n - 2, n))
    stiff = (style['length'] ** 4) * (d2.T @ d2)
    weight = np.ones(n)
    weight[pinned] = 1e8
    weight[[0, -1]] = 1e8
    tol = np.full(n, style['tolerance'])
    for _ in range(14):
        q = spsolve((sparse.diags(weight) + stiff).tocsc(), weight[:, None] * p)
        # curves tighter than the road is wide would fold its inner edge, so let those cut a little more
        bend = np.zeros(n)
        bend[1:-1] = np.hypot(*(q[2:] - 2 * q[1:-1] + q[:-2]).T)
        tight = nd.maximum_filter1d(bend, 7) > 1 / (half + 2.)
        tol = np.where(tight, np.minimum(tol + .25, style['maxTolerance']), tol)
        far = np.hypot(*(q - p).T) > tol
        if not far.any():
            break
        weight[nd.binary_dilation(far, iterations=2)] *= 3
    return q


def sample(p, u, step, turn=.07):
    """Running lengths to cut at: every step metres, closer in bends so that they stay round."""
    heading = np.unwrap(np.arctan2(*np.gradient(p, axis=0).T))
    bend = nd.maximum_filter1d(np.abs(np.gradient(heading)) / np.maximum(np.gradient(u), 1e-6), 3)
    density = np.clip(bend / turn, 1 / step, 1.6)
    count = np.r_[0, np.cumsum((density[1:] + density[:-1]) / 2 * np.diff(u))]
    n = max(2, int(np.ceil(count[-1])) + 1)
    return np.interp(np.linspace(0, count[-1], n), count, u)


def onto_ledge(p, held, ground, reach=8, every=10.):
    """Move a road on a slope sideways to the ledge that the terrain shows, at most reach metres.

    The map is a few metres off in places, which matters where a road is cut into a steep slope.
    The points in held stay where they are."""
    s = arc(p)
    n = int(s[-1] / every) + 1
    if n < 4:
        return p
    u = np.linspace(0, s[-1], n)
    q = np.c_[np.interp(u, s, p[:, 0]), np.interp(u, s, p[:, 1])]
    t = np.gradient(q, axis=0)
    side = normals_of(t / np.maximum(np.hypot(*t.T), 1e-6)[:, None])
    shift = np.arange(-reach, reach + 1)
    at = lambda o: ground(*(q[:, None] + side[:, None] * (shift + o)[None, :, None]).transpose(2, 0, 1))
    tilt = np.abs(at(3) - at(-3)) / 6 + np.abs(at(1.5) - at(-1.5)) / 6
    # flat land says nothing about the place of the road
    hill = np.clip(np.abs(at(12)[:, reach] - at(-12)[:, reach]) / 24 / .25 - 1, 0, 1)
    cost = tilt * hill[:, None] + .0035 * shift ** 2
    for h in held:
        k = int(round(s[h] / s[-1] * (n - 1)))
        cost[k] = np.where(shift == 0, 0, 1e6)
    best, back = cost[0], []
    for k in range(1, n):
        ways = np.stack([np.r_[np.full(1, 1e9), best[:-1]] + .03, best, np.r_[best[1:], np.full(1, 1e9)] + .03])
        w = ways.argmin(0)
        back.append(w)
        best = ways.min(0) + cost[k]
    j = [int(best.argmin())]
    for w in back[::-1]:
        j.append(int(np.clip(j[-1] + w[j[-1]] - 1, 0, 2 * reach)))
    off = shift[j[::-1]].astype(float)
    off = np.convolve(np.pad(off, 3, mode='edge'), np.array([1, 3, 5, 6, 5, 3, 1]) / 24, 'valid')
    move = np.c_[np.interp(s, u, off * side[:, 0]), np.interp(s, u, off * side[:, 1])]
    near = np.min([np.abs(s - s[h]) for h in held], axis=0) if len(held) else np.full(len(s), 1e9)
    return p + move * np.clip(near / 25, 0, 1)[:, None]


def smooth_lines(lines, nodes, chains, style, step, ground=None, survey=None):
    """Smooth every chain and cut it back into its pieces, sampled every step metres. Measured roads stay on their survey."""
    junction = {k for k, n in enumerate(nodes) if len(n['ends']) > 2}
    for c, chain in enumerate(chains):
        raw, ends = [], [0]
        for i, direction in chain:
            p = lines[i]['p'][::direction]
            raw.append(p if not raw else p[1:])
            ends.append(ends[-1] + len(p) - 1)
        pts, where = rounded(np.concatenate(raw))
        cuts = [where[e] for e in ends]
        pinned = [cuts[k + e] for k, (i, d) in enumerate(chain) for e in (0, 1)
                  if lines[i]['node'][e if d == 1 else 1 - e] in junction]
        cls = lines[chain[0][0]]['cls']
        tune = dict(style, tolerance=.3, maxTolerance=.6) if cls == RAIL else style
        half = max(lines[i]['width'] for i, _ in chain) / 2
        if ground and cls in LEDGE:
            fixed = {0, len(pts) - 1, *pinned}
            for k, (i, _) in enumerate(chain):
                if lines[i]['tunnel'] or lines[i]['bridge'] or lines[i]['oneway']:
                    fixed |= set(range(cuts[k], cuts[k + 1] + 1))
            moved = onto_ledge(pts, sorted(fixed), ground)
            pts = survey.hold(pts, moved) if survey else moved
        q = relax(pts, pinned, tune, half)
        s = arc(q)
        # directions come from the whole chain, so that neighbouring pieces get the same end cross section
        tq = np.gradient(q, axis=0)
        tq /= np.maximum(np.hypot(*tq.T), 1e-6)[:, None]
        for k, (i, direction) in enumerate(chain):
            a, b = cuts[k], cuts[k + 1]
            part, u = q[a:b + 1], s[a:b + 1] - s[a]
            want = sample(part, u, lines[i].get('step', step))
            p = np.c_[np.interp(want, u, part[:, 0]), np.interp(want, u, part[:, 1])]
            t = np.c_[np.interp(want, u, tq[a:b + 1, 0]), np.interp(want, u, tq[a:b + 1, 1])]
            t /= np.maximum(np.hypot(*t.T), 1e-6)[:, None]
            if direction < 0:
                p, t, want = p[::-1], -t[::-1], u[-1] - want[::-1]
            lines[i].update(p=p, t=t, s=want, chain=c, direction=direction,
                            v=s[a] + (want if direction > 0 else want[-1] - want))


def make_room(lines, nodes, reach=25., gap=2.2):
    """Slip roads of tunnels leave the main road fully within reach metres, so that they have room to climb.

    On the map many of them run half inside the main road up to the junction above it."""
    heading = lambda i, e: lines[i]['t'][-e] * (1 if e == 0 else -1)
    moved = set()
    for n, node in enumerate(nodes):
        ends = [(i, e) for i, e in node['ends'] if lines[i]['cls'] < RAIL]
        for i, e in ends:
            mains = [(j, f) for j, f in ends if j != i and lines[j]['width'] > lines[i]['width']
                     and heading(i, e) @ heading(j, f) > .75]
            if not lines[i]['oneway'] or not mains or i in moved:
                continue
            j, f = max(mains, key=lambda m: lines[m[0]]['width'])
            # the slip road up to the next real junction
            way, at, end = [(i, e)], i, e
            while True:
                k = lines[at]['node'][1 - end]
                more = [(a, b) for a, b in nodes[k]['ends'] if a != at]
                if len(more) != 1 or not lines[more[0][0]]['oneway'] or more[0][0] in [w[0] for w in way]:
                    break
                at, end = more[0]
                way.append((at, end))
            if not (lines[j]['tunnel'] or any(lines[a]['tunnel'] for a, _ in way)):
                continue
            # the main road, straight on through its joints
            main, at, end, length = [], j, f, 0.
            total = sum(lines[a]['s'][-1] for a, _ in way)
            while length < total + 50:
                main.append(lines[at]['p'][::1 if end == 0 else -1])
                length += lines[at]['s'][-1]
                leave = -heading(at, 1 - end)
                more = [(heading(a, b) @ leave, a, b) for a, b in nodes[lines[at]['node'][1 - end]]['ends']
                        if a != at and lines[a]['cls'] < RAIL]
                if not more or max(more)[0] < .9:
                    break
                _, at, end = max(more)
            main = np.concatenate(main)
            before, clear = 0., False
            for a, b in way:
                l = lines[a]
                s = before + (l['s'] if b == 0 else l['s'][-1] - l['s'])
                before += l['s'][-1]
                d = np.hypot(*(l['p'][:, None] - main[None]).transpose(2, 0, 1))
                near = d.argmin(1)
                d = d.min(1)
                away = (l['p'] - main[near]) / np.maximum(d, .05)[:, None]
                u = np.clip(s / reach, 0, 1)
                full = (lines[j]['width'] + l['width']) / 2 + gap
                want = full * u * u * (3 - 2 * u)
                # once it is clear it keeps its own way, also where it comes near the main road again
                order = np.argsort(s)
                done = clear | np.maximum.accumulate((d >= full)[order])
                clear = bool(done[-1])
                held = np.zeros(len(d), bool)
                held[order] = done
                push = np.maximum(want - d, 0) * ~held * np.clip((total - s) / 15, 0, 1) * (d > .3)
                l['p'] = l['p'] + away * push[:, None]
                old = l['s']
                l['s'] = arc(l['p'])
                t = np.gradient(l['p'], axis=0)
                t /= np.maximum(np.hypot(*t.T), 1e-6)[:, None]
                l['t'] = np.where((push > 1e-3)[:, None], t, l['t'])
                l['v'] = l['v'][0] + (l['s'] if l['direction'] > 0 else -l['s'])
                moved.add(a)
    print('slip roads moved clear of tunnels:', len(moved))


def taper_widths(lines, nodes, reach=15.):
    """Where a road changes width without a junction, change it gradually."""
    for l in lines:
        l['w'] = np.full(len(l['p']), float(l['width']))
    for n in nodes:
        if len(n['ends']) != 2:
            continue
        mean = sum(lines[i]['width'] for i, _ in n['ends']) / 2
        for i, end in n['ends']:
            l = lines[i]
            d = l['s'] if end == 0 else l['s'][-1] - l['s']
            t = np.clip(1 - d / min(reach, l['s'][-1] / 2), 0, 1)
            l['w'] = l['w'] + (mean - l['width']) * t


def priority(l):
    """Lower wins: where two surfaces overlap, only the winner is built."""
    return (l['cls'], -l['width'], l['chain'])
