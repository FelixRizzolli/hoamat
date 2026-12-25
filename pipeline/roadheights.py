"""Heights of the whole road and railway network, solved in one go.

Every line follows the terrain as closely as its class allows: no steeper than its limit, and as smooth
as its speed needs. Bridges and tunnels ignore the terrain and only join their ends. Where two lines cross
on different levels, the upper one keeps the clearance. The balance is a sparse least squares problem;
the limits are added as stiff springs until none is broken.
"""
import collections
import numpy as np
import shapely
from scipy import ndimage as nd, sparse
from scipy.sparse.linalg import splu

from roadnet import RAIL, RIVER, normals_of

STIFF = 1e6


def river_heights(l, ground):
    y = ground(l['p'][:, 0], l['p'][:, 1])
    return nd.uniform_filter1d(nd.minimum_filter1d(y, 17), 31, mode='nearest')


def crossings(lines):
    """Pairs of lines that cross without a junction: (upper, lower, distance on each, half span, same level)."""
    shapes = [shapely.LineString(l['p']) for l in lines]
    tree = shapely.STRtree(shapes)
    out = []
    for i, j in zip(*tree.query(shapes, predicate='intersects')):
        a, b = lines[i], lines[j]
        if i >= j or a['cls'] == RIVER and b['cls'] == RIVER:
            continue
        ends = [q for q in (a['p'][0], a['p'][-1]) for r in (b['p'][0], b['p'][-1]) if np.hypot(*(q - r)) < .6]
        for x in shapely.get_parts(shapely.intersection(shapes[i], shapes[j])):
            q = np.array(x.coords[0])
            if any(np.hypot(*(q - e)) < 3 for e in ends):
                continue
            up, low = (i, j) if (a['layer'], -a['cls']) >= (b['layer'], -b['cls']) else (j, i)
            if a['tunnel'] and b['tunnel']:      # mapped levels are unreliable here: the longer one is deeper
                up, low = (i, j) if a['s'][-1] < b['s'][-1] else (j, i)
            if RIVER in (a['cls'], b['cls']):
                up, low = (i, j) if b['cls'] == RIVER else (j, i)
            su, sl = shapes[up].project(shapely.Point(q)), shapes[low].project(shapely.Point(q))
            tu, tl = (l['t'][np.abs(l['s'] - s).argmin()] for l, s in ((lines[up], su), (lines[low], sl)))
            sine = max(abs(tu[0] * tl[1] - tu[1] * tl[0]), .3)
            span = min((lines[up]['width'] + lines[low]['width']) / 2 / sine + 1, 30.)
            same = a['layer'] == b['layer'] and RIVER not in (a['cls'], b['cls']) and not (a['tunnel'] and b['tunnel'])
            out.append(dict(up=up, low=low, su=su, sl=sl, span=span, same=same, at=q))
    return out


def merges(lines, nodes, reach=220.):
    """Where two roads leave a junction side by side: they are one surface until their edges part.

    Yields (road, point, other road, its point, share of its next point)."""
    heading = lambda i, e: lines[i]['t'][-e] * (1 if e == 0 else -1)

    def way(i, e):
        """Points along a road from a junction, and on along its straightest continuation."""
        out, seen = [], set()
        length = 0.
        while i not in seen and length < reach:
            seen.add(i)
            l = lines[i]
            ks = range(len(l['p'])) if e == 0 else range(len(l['p']) - 1, -1, -1)
            out += [(i, k) for k in ks]
            length += l['s'][-1]
            leave = -heading(i, 1 - e)
            nexts = [(float(heading(j, f) @ leave), j, f) for j, f in nodes[l['node'][1 - e]]['ends'] if j not in seen]
            if not nexts or max(nexts)[0] < .9:
                break
            _, i, e = max(nexts)
        return out
    done = set()
    for n in nodes:
        ends = [(i, e) for i, e in n['ends'] if lines[i]['cls'] < RAIL]
        if len(ends) < 3:
            continue
        for x in range(len(ends)):
            for z in range(x + 1, len(ends)):
                (i, e), (j, f) = ends[x], ends[z]
                if i == j or heading(i, e) @ heading(j, f) < .75:
                    continue
                a, b = way(i, e), way(j, f)
                q = np.array([lines[m]['p'][k] for m, k in b])
                for m, k in a:
                    d = np.hypot(*(q - lines[m]['p'][k]).T)
                    near = int(d.argmin())
                    mb, kb = b[near]
                    if m == mb:
                        break
                    extra = 1.7 if lines[m]['tunnel'] or lines[mb]['tunnel'] else .5
                    if d[near] > (lines[m]['w'][k] + lines[mb]['w'][kb]) / 2 + extra:
                        break
                    if (m, k, mb) in done:
                        continue
                    done.add((m, k, mb))
                    # between this point of the other road and the next one
                    lb, best = lines[mb], (kb, 0.)
                    for k2 in (kb - 1, kb + 1):
                        if 0 <= k2 < len(lb['p']):
                            v = lb['p'][k2] - lb['p'][kb]
                            share = float((lines[m]['p'][k] - lb['p'][kb]) @ v / max(v @ v, 1e-6))
                            if share > best[1]:
                                best = (k2, min(share, 1.))
                    yield m, k, mb, kb, best


def needed(up, low, style):
    """Height the upper line must have above the lower one."""
    if low['cls'] == RIVER:
        return style['deck'] + 1.0 if up['bridge'] else 0.
    if low['tunnel']:
        return style['tunnel']['roof'] + .6 + (style['deck'] if up['bridge'] else 0)
    return style['clearance'] + (style['deck'] if up['bridge'] else .8)


def solve(lines, nodes, chains, ground, style, land=None):
    """Sets l['y'] for every line. Returns the crossings.

    ground may hold measured road heights, land is then the terrain itself, for the rivers. A line can bring its own limit
    (maxGrade) and its own smoothing (swing)."""
    limit_of = lambda l: l.get('maxGrade', style['maxGrade'][l['name_cls']])
    swing_of = lambda l: l.get('swing', style['verticalSmoothing'][l['name_cls']])
    first, total = [], len(nodes)
    for l in lines:
        first.append(total)
        total += len(l['p']) - 2
    index = [np.r_[l['node'][0], np.arange(f, f + len(l['p']) - 2), l['node'][1]].astype(int)
             for l, f in zip(lines, first)]
    solid = [i for i, l in enumerate(lines) if l['cls'] != RIVER]
    rows, cols, vals, goal, weight = [], [], [], [], []
    count = 0

    def add(ix, coef, b, w):
        """One equation per row of ix."""
        nonlocal count
        n, k = ix.shape
        rows.append(np.repeat(np.arange(count, count + n), k))
        cols.append(ix.ravel())
        vals.append(coef.ravel())
        goal.append(np.broadcast_to(b, n).astype(float))
        weight.append(np.broadcast_to(w, n).astype(float))
        count += n
        return slice(count - n, count)

    data, grade = [], []
    for i in solid:
        l = lines[i]
        ds = np.maximum(np.diff(l['s']), .3)
        share = np.r_[ds[0], ds[1:] + ds[:-1], ds[-1]] / 2
        n = normals_of(l['t']) * l['width'] * .35
        g = np.median([ground(*(l['p'] + n * k).T) for k in (-1, 0, 1)], axis=0)
        l['ground'] = g
        free = l['bridge'] or l['tunnel']
        data.append(add(index[i][:, None], np.ones((len(g), 1)), g, share * (1e-7 if free else 1)))
        ix = np.c_[index[i][:-1], index[i][1:]]
        grade.append((add(ix, np.c_[-1 / ds, 1 / ds], 0., 0.), limit_of(l), ds))
    for i in solid:      # measured heights of single roads, rows of x, z, y, also for the road before and after them
        if not lines[i].get('fixed'):
            continue
        same, used = [j for j in solid if lines[j]['chain'] == lines[i]['chain']], 0
        for x, z, y in lines[i]['fixed']:
            far, j = min((np.hypot(*(lines[j]['p'] - [x, z]).T).min(), j) for j in same)
            if far < 3:
                k = np.hypot(*(lines[j]['p'] - [x, z]).T).argmin()
                add(index[j][[k]][:, None], np.ones((1, 1)), y - style['lift'], 1e3)
                used += 1
        print('measured heights of', lines[i]['name'], used, 'of', len(lines[i]['fixed']))
    for chain in chains:
        if lines[chain[0][0]]['cls'] == RIVER:
            continue
        ix = np.concatenate([(index[i][::d])[0 if k == 0 else 1:] for k, (i, d) in enumerate(chain)])
        h = np.concatenate([np.diff(lines[i]['s'])[::d] for i, d in chain])
        h = np.maximum(h, .3)
        # bridges have no land to follow, so they swing wider
        length = np.concatenate([np.full(len(lines[i]['s']) - 1, swing_of(lines[i]) * (1.6 if lines[i]['bridge'] else 1))
                                 for i, _ in chain])
        if len(ix) < 3:
            continue
        a, b = h[:-1], h[1:]
        mean = (a + b) / 2
        coef = np.c_[1 / a, -1 / a - 1 / b, 1 / b] / mean[:, None]
        add(np.c_[ix[:-2], ix[1:-1], ix[2:]], coef, 0., np.minimum(length[1:], length[:-1]) ** 4 * mean)
    # straight on through a junction there is no kink either
    for n in nodes:
        ends = [(i, e) for i, e in n['ends'] if lines[i]['cls'] < RAIL]
        for x in range(len(ends)):
            for z in range(x + 1, len(ends)):
                (i, e), (j, f) = ends[x], ends[z]
                a, b = lines[i], lines[j]
                if i == j or a['chain'] == b['chain'] or a['t'][-e] @ b['t'][-f] * (1 if e == f else -1) > -.8:
                    continue
                u, v = (int(np.abs(np.abs(l['s'] - l['s'][-g]) - 6).argmin()) for l, g in ((a, e), (b, f)))
                hu, hv = max(abs(a['s'][u] - a['s'][-e]), .5), max(abs(b['s'][v] - b['s'][-f]), .5)
                mean = (hu + hv) / 2
                length = min(swing_of(a), swing_of(b))
                add(np.array([[index[i][u], a['node'][e], index[j][v]]]),
                    np.array([[1 / hu, -1 / hu - 1 / hv, 1 / hv]]) / mean, 0., length ** 4 * mean)
    found, tied = crossings(lines), 0
    # beside a crossing on two levels the clearance goes first: slip roads up to it must not be held down
    apart = collections.defaultdict(list)

    def around(i, hops):
        out = {i}
        for _ in range(hops):
            out |= {j for o in out for n in lines[o]['node'] for j, _ in nodes[n]['ends']}
        return out
    for c in found:
        if not c['same'] and RIVER not in (lines[c['up']]['cls'], lines[c['low']]['cls']):
            for a in around(c['up'], 2):
                for d in around(c['low'], 1):
                    apart[a, d].append(c['at'])
                    apart[d, a].append(c['at'])
    for m, k, mb, kb, (k2, share) in merges(lines, nodes):
        if any(np.hypot(*(lines[m]['p'][k] - q)) < 40 for q in apart.get((m, mb), ())):
            continue
        add(np.array([[index[m][k], index[mb][kb], index[mb][k2]]]), np.array([[1., share - 1, -share if k2 != kb else 0.]]), 0., 1e5)
        tied += 1
    print('points where roads run side by side:', tied)
    for l in lines:
        if l['cls'] == RIVER:
            l['y'] = river_heights(l, land or ground)
    keep = []
    for c in found:
        up, low = lines[c['up']], lines[c['low']]
        need = needed(up, low, style)
        for d in ((0,) if c['same'] else (-c['span'], -c['span'] / 2, 0, c['span'] / 2, c['span'])):
            s = c['su'] + d
            if not 0 <= s <= up['s'][-1]:
                continue
            ku = int(np.abs(up['s'] - s).argmin())
            near = np.hypot(*(low['p'] - up['p'][ku]).T)
            kl = int(near.argmin())
            if near[kl] > c['span'] + 3:
                continue
            if low['cls'] == RIVER:
                if up['bridge']:
                    keep.append((add(index[c['up']][[ku]][:, None], np.ones((1, 1)), low['y'][kl] + need, 0.), 1, None))
            elif c['same']:
                add(np.array([[index[c['up']][ku], index[c['low']][kl]]]), np.array([[1., -1.]]), 0., 1e4)
            else:
                keep.append((add(np.array([[index[c['up']][ku], index[c['low']][kl]]]), np.array([[1., -1.]]), need, 0.), 1, None))
    # a tunnel stays under the ground, away from its mouths
    for i in solid:
        l = lines[i]
        if l['tunnel'] and l['s'][-1] > 60:
            inner = (l['s'] > 25) & (l['s'] < l['s'][-1] - 25)
            if inner.any():
                ix = index[i][inner][:, None]
                top = l['ground'][inner] - style['tunnel']['roof'] - .8
                keep.append((add(ix, np.ones((len(ix), 1)), top, 0.), -1, 3.))
    A = sparse.csr_matrix((np.concatenate(vals), (np.concatenate(rows), np.concatenate(cols))), shape=(count, total))
    b, w = np.concatenate(goal), np.concatenate(weight)
    base = w.copy()
    unused = np.asarray(abs(A).T.sum(1)).ravel() == 0
    tiny = sparse.diags(np.where(unused, 1., 1e-9))
    y = None
    for step in range(style.get('solverSteps', 40)):
        M = (A.T @ sparse.diags(w) @ A + tiny).tocsc()
        y = splu(M, permc_spec='MMD_AT_PLUS_A', diag_pivot_thresh=0., options=dict(SymmetricMode=True)).solve(A.T @ (w * b))
        r = A @ y
        changed = 0
        for part in data:      # a wrong ground height, for example beside a cliff, must not pull the road along
            off = np.abs(r[part] - b[part])
            w[part] = base[part] * np.minimum(1, .4 / np.maximum(off, 1e-6))
        for part, limit, ds in grade:
            over = np.abs(r[part]) > limit
            changed += int((over != (w[part] > 0)).sum())
            w[part] = np.where(over, STIFF * ds, 0)
            b[part] = np.sign(r[part]) * limit * .995
        for part, sense, soft in keep:
            broken = (b[part] - r[part]) * sense > 0
            changed += int((broken != (w[part] > 0)).sum())
            w[part] = np.where(broken, soft or 1e5, 0)
        if step > 8 and changed == 0:
            break
    for i in solid:
        lines[i]['y'] = y[index[i]]
    print('heights:', total, 'points,', step + 1, 'steps,', len(found), 'crossings')
    report(lines, found, style)
    return found


def report(lines, found, style):
    worst = collections.defaultdict(lambda: (0, None))
    off = collections.defaultdict(list)
    for l in lines:
        if l['cls'] == RIVER:
            continue
        g = np.abs(np.diff(l['y'])) / np.maximum(np.diff(l['s']), .3)
        k = int(g.argmax())
        if g[k] > worst[l['name_cls']][0]:
            worst[l['name_cls']] = float(g[k]), tuple(l['p'][k].round().tolist())
        if not (l['bridge'] or l['tunnel']):
            off[l['name_cls']].append(np.abs(l['y'] - l['ground']))
    for name, (g, at) in worst.items():
        o = np.concatenate(off[name]) if off[name] else np.zeros(1)
        print(f'  {name}: steepest {g:.1%} at {at}, off the ground 95% {np.percentile(o, 95):.2f} m, most {o.max():.1f} m')
    short = []
    for c in found:
        up, low = lines[c['up']], lines[c['low']]
        if c['same'] or low['cls'] == RIVER and not up['bridge']:
            continue
        gap = np.interp(c['su'], up['s'], up['y']) - np.interp(c['sl'], low['s'], low['y']) - needed(up, low, style)
        if gap < -.1:
            short.append((round(float(gap), 2), up['name_cls'], low['name_cls'], c['at'].round().tolist()))
    print('  crossings with too little room:', len(short), sorted(short)[:12])
