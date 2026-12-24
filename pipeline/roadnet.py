"""The road network: which pieces continue each other, smooth centre lines and heights.

A line is a dict with cls, name, bridge, width and p (n x 2, metres). Pieces that continue each other
form a chain: it is smoothed as one curve and carries one running length for the road markings.
"""
import collections
import heapq
import numpy as np
import shapely
from scipy import ndimage as nd, sparse
from scipy.sparse.linalg import spsolve

RAIL, RIVER = 11, 12


def arc(p):
    return np.r_[0, np.cumsum(np.hypot(*np.diff(p, axis=0).T))]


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


def smooth_lines(lines, nodes, chains, style, step):
    """Smooth every chain and cut it back into its pieces, sampled every step metres."""
    junction = {k for k, n in enumerate(nodes) if len(n['ends']) > 2}
    for c, chain in enumerate(chains):
        pts, cuts = [], [0]
        for i, direction in chain:
            p = lines[i]['p'][::direction]
            s = arc(p)
            u = np.linspace(0, s[-1], max(2, int(np.ceil(s[-1])) + 1))
            dense = np.c_[np.interp(u, s, p[:, 0]), np.interp(u, s, p[:, 1])]
            pts.append(dense if not pts else dense[1:])
            cuts.append(cuts[-1] + len(u) - 1)
        pts = np.concatenate(pts)
        pinned = [cuts[k + e] for k, (i, d) in enumerate(chain) for e in (0, 1)
                  if lines[i]['node'][e if d == 1 else 1 - e] in junction]
        cls = lines[chain[0][0]]['cls']
        tune = dict(style, tolerance=.3, maxTolerance=.6) if cls == RAIL else style
        half = max(lines[i]['width'] for i, _ in chain) / 2
        q = relax(pts, pinned, tune, half)
        s = arc(q)
        # directions come from the whole chain, so that neighbouring pieces get the same end cross section
        tq = np.gradient(q, axis=0)
        tq /= np.maximum(np.hypot(*tq.T), 1e-6)[:, None]
        for k, (i, direction) in enumerate(chain):
            a, b = cuts[k], cuts[k + 1]
            part, u = q[a:b + 1], s[a:b + 1] - s[a]
            want = sample(part, u, step)
            p = np.c_[np.interp(want, u, part[:, 0]), np.interp(want, u, part[:, 1])]
            t = np.c_[np.interp(want, u, tq[a:b + 1, 0]), np.interp(want, u, tq[a:b + 1, 1])]
            t /= np.maximum(np.hypot(*t.T), 1e-6)[:, None]
            if direction < 0:
                p, t, want = p[::-1], -t[::-1], u[-1] - want[::-1]
            lines[i].update(p=p, t=t, s=want, chain=c, direction=direction,
                            v=s[a] + (want if direction > 0 else want[-1] - want))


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


def smooth(s, y, sigma):
    """Gaussian smoothing over a distance in metres, independent of the point spacing."""
    u = np.linspace(0, s[-1], max(2, int(s[-1]) + 1))
    return np.interp(s, u, nd.gaussian_filter1d(np.interp(u, s, y), sigma * (len(u) - 1) / s[-1], mode='nearest'))


def bend(y, s, start, end, reach=30.):
    """Move both ends to the wanted heights and fade the change out along the line."""
    reach = min(reach, s[-1] / 2)
    return y + (start - y[0]) * np.clip(1 - s / reach, 0, 1) + (end - y[-1]) * np.clip(1 - (s[-1] - s) / reach, 0, 1)


def priority(l):
    """Lower wins: where two surfaces overlap, only the winner is built."""
    return (l['cls'], -l['width'], l['chain'])


def set_heights(lines, nodes, ground):
    for l in lines:
        y = ground(l['p'][:, 0], l['p'][:, 1])
        if l['cls'] == RIVER:
            y = nd.uniform_filter1d(nd.minimum_filter1d(y, 17), 31, mode='nearest')
        elif not l['bridge']:
            y = bend(smooth(l['s'], y, 12), l['s'], y[0], y[-1])
        l['y'] = y
    # all pieces at a node meet at the height of the most important ones
    at = {}
    for k, n in enumerate(nodes):
        ends = [(lines[i], e) for i, e in n['ends'] if not lines[i]['bridge'] and lines[i]['cls'] != RIVER]
        if ends:
            top = min(priority(l) for l, _ in ends)
            at[k] = float(np.mean([l['y'][-e] for l, e in ends if priority(l) == top]))
    for l in lines:
        if not l['bridge'] and l['cls'] != RIVER:
            l['y'] = bend(l['y'], l['s'], at[l['node'][0]], at[l['node'][1]])
    # bridges run straight between the roads at their ends, also across several pieces
    spans = [l for l in lines if l['bridge'] and l['cls'] != RIVER]
    links, height = collections.defaultdict(list), {}
    for l in spans:
        a, b, w = *l['node'], 1 / max(1, l['s'][-1])
        links[a].append((b, w))
        links[b].append((a, w))
        height.setdefault(a, at.get(a, l['y'][0]))
        height.setdefault(b, at.get(b, l['y'][-1]))
    free = [k for k in links if k not in at and len(links[k]) > 1]
    for _ in range(300):
        for k in free:
            height[k] = sum(height[o] * w for o, w in links[k]) / sum(w for _, w in links[k])
    for l in spans:
        a, b = height[l['node'][0]], height[l['node'][1]]
        l['y'] = a + (b - a) * l['s'] / l['s'][-1]


def point_at(l, s):
    return np.array([np.interp(s, l['s'], l['p'][:, 0]), np.interp(s, l['s'], l['p'][:, 1])])


def spread(lines, nodes, start, at, reach, blocked=()):
    """Distance along the network from the point at running length 'at' of line start to every node."""
    l = lines[start]
    out, queue = {}, [(at, l['node'][0]), (l['s'][-1] - at, l['node'][1])]
    heapq.heapify(queue)
    while queue:
        d, n = heapq.heappop(queue)
        if n in out or d > reach:
            continue
        out[n] = d
        for i, end in nodes[n]['ends']:
            if i not in blocked:
                heapq.heappush(queue, (d + lines[i]['s'][-1], lines[i]['node'][1 - end]))
    return out


def distances(lines, nodes, start, at, reach, blocked=()):
    """For every line within reach: the network distance of each of its points from the start point."""
    near = spread(lines, nodes, start, at, reach, blocked)
    out = {}
    for i in {i for n in near for i, _ in nodes[n]['ends'] if i not in blocked} | {start}:
        l = lines[i]
        d = np.minimum(near.get(l['node'][0], np.inf) + l['s'], near.get(l['node'][1], np.inf) + l['s'][-1] - l['s'])
        out[i] = np.minimum(d, np.abs(l['s'] - at)) if i == start else d
    return out


def find_crossings(lines, nodes):
    """Where a bridge passes over another road or railway: dicts of the two lines and where they cross."""
    solid = [i for i, l in enumerate(lines) if l['cls'] != RIVER]
    shapes = [shapely.LineString(lines[i]['p']) for i in solid]
    tree = shapely.STRtree(shapes)
    out = []
    for a, i in enumerate(solid):
        up = lines[i]
        if not up['bridge']:
            continue
        for b in tree.query(shapes[a], predicate='intersects'):
            j = solid[b]
            low = lines[j]
            if j == i or low['bridge'] and low['y'].mean() >= up['y'].mean():
                continue
            for x in shapely.get_parts(shapes[a].intersection(shapes[b])):
                q = np.array(x.coords[0])
                su, sl = shapes[a].project(shapely.Point(q)), shapes[b].project(shapely.Point(q))
                # lines that join close by only merge here, they do not pass over each other
                if group(up['cls']) == group(low['cls']):
                    d = distances(lines, nodes, i, su, 80).get(j)
                    if d is not None and np.interp(sl, low['s'], d) < 60:
                        continue
                tu = point_at(up, min(su + 1, up['s'][-1])) - point_at(up, max(su - 1, 0))
                tl = point_at(low, min(sl + 1, low['s'][-1])) - point_at(low, max(sl - 1, 0))
                sine = abs(tu[0] * tl[1] - tu[1] * tl[0]) / max(np.linalg.norm(tu) * np.linalg.norm(tl), 1e-9)
                span = min((low['width'] + up['width']) / 2 / max(sine, .3) + 2, 30)
                out.append(dict(up=i, low=j, su=float(su), sl=float(sl), span=float(span), at=q))
    return out


def gap(lines, c, deck):
    """Smallest height between the lower surface and the underside of the deck at one crossing."""
    up, low = lines[c['up']], lines[c['low']]
    s = np.linspace(max(0, c['su'] - c['span']), min(up['s'][-1], c['su'] + c['span']), 30)
    q = np.c_[np.interp(s, up['s'], up['p'][:, 0]), np.interp(s, up['s'], up['p'][:, 1])]
    d = np.linalg.norm(q[:, None] - low['p'][None], axis=2)
    over = d.min(1) < low['width'] / 2 + 1.5
    under = low['y'][d.argmin(1)]
    values = (np.interp(s, up['s'], up['y']) - deck - under)[over]
    return float(values.min()) if len(values) else np.inf


def ramp(d, height, grade, flat, curve):
    """Height left at distance d from a crossing: level over it, a rounded crest, then a straight ramp."""
    x = np.maximum(d - flat, 0)
    bend = grade * curve
    return np.maximum(height - np.where(x < curve, grade * x * x / (2 * curve), grade * x - bend / 2), 0)


def clear_bridges(lines, nodes, style, deck):
    """Raise roads that pass too low over others. Under a railway the road dips instead."""
    crossings = find_crossings(lines, nodes)
    base = [l['y'].copy() for l in lines]
    for c in crossings:
        c['need'] = 0.
    for _ in range(8):
        worst = 0
        for c in crossings:
            short = style['height'] + .15 - gap(lines, c, deck)
            if short > .05:
                c['need'] += short
                worst = max(worst, short)
        if not worst:
            break
        up, down = [np.zeros(len(l['y'])) for l in lines], [np.zeros(len(l['y'])) for l in lines]
        for c in crossings:
            if not c['need']:
                continue
            dip = lines[c['up']]['cls'] == RAIL and lines[c['low']]['cls'] != RAIL
            start, other, at = (c['low'], c['up'], c['sl']) if dip else (c['up'], c['low'], c['su'])
            cls = lines[start]['cls']
            grade = style['ramp']['motorway' if cls == 0 else 'rail' if cls == RAIL else 'other']
            flat = c['span']
            reach = flat + style['curve'] + c['need'] / grade
            # the ramp must not take along what passes on the other side of the same crossing
            blocked = {x['up' if dip else 'low'] for x in crossings if np.linalg.norm(x['at'] - c['at']) < 60}
            blocked.discard(start)
            for i, d in distances(lines, nodes, start, at, reach, blocked).items():
                target = down if dip else up
                target[i] = np.maximum(target[i], ramp(d, c['need'], grade, flat, style['curve']))
        for l, y, a, b in zip(lines, base, up, down):
            l['y'] = y + a - b
    print('bridge crossings', len(crossings), 'raised or lowered', sum(c['need'] > 0 for c in crossings),
          'by up to', round(max((c['need'] for c in crossings), default=0), 1), 'm')


def report_clearance(lines, nodes, deck):
    found = [(gap(lines, c, deck), c) for c in find_crossings(lines, nodes)]
    found = [f for f in found if np.isfinite(f[0])]
    value, c = min(found, key=lambda f: f[0])
    print(f"smallest clearance under a bridge {value:.2f} m at x {c['at'][0]:.0f} z {c['at'][1]:.0f}")
