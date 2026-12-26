"""Test routes along the finished roads: the quickest way between places, in the right hand lane.

    python pipeline/routes.py [area ...]        after build_area.py, writes build/<area>/routes.json

An area can bring its own routes: "routes": {name: [start, goal, classes to avoid]}.
"""
import collections, heapq, json, os, sys
import numpy as np
from build_area import BUILD, HERE

SPEED = dict(motorway=30, trunk=22, primary=20, secondary=14, tertiary=10, unclassified=5, residential=4, service=3)
START = [-3790, 18569]
ROUTES = {'bozen': (START, [300, 200], ('motorway',)), 'san-lugano': (START, [4485, 20800], ('motorway',)),
          'back': ([300, 200], START, ('motorway',)), 'auer': (START, [-4060, 16956], ('motorway', 'trunk')),
          'glen': (START, [-3300, 20600], ('motorway', 'trunk'))}


def find(roads, start, goal, avoid):
    ends, links = {}, collections.defaultdict(list)

    def node(p):
        key = tuple(np.round(np.array(p) / [.5, 2, .5]).astype(int))
        for dx in (0, -1, 1):
            for dy in (0, -1, 1):
                for dz in (0, -1, 1):
                    if (key[0] + dx, key[1] + dy, key[2] + dz) in ends:
                        return ends[key[0] + dx, key[1] + dy, key[2] + dz]
        ends[key] = len(ends)
        return ends[key]
    at = {}
    for i, r in enumerate(roads):
        if r['cls'] not in SPEED or r['cls'] in avoid:
            continue
        a, b = node(r['points'][0]), node(r['points'][-1])
        at[a], at[b] = r['points'][0], r['points'][-1]
        p = np.array(r['points'])
        cost = np.hypot(*np.diff(p[:, [0, 2]], axis=0).T).sum() / SPEED[r['cls']]
        links[a].append((b, cost, i, 1))
        if not r['oneway']:
            links[b].append((a, cost, i, -1))
    near = lambda q: min(at, key=lambda n: np.hypot(at[n][0] - q[0], at[n][2] - q[1]))
    s, t = near(start), near(goal)
    cost, back, queue = {s: 0}, {}, [(0, s)]
    while queue:
        d, n = heapq.heappop(queue)
        if n == t:
            break
        if d > cost[n]:
            continue
        for m, c, i, way in links[n]:
            if d + c < cost.get(m, 1e18):
                cost[m], back[m] = d + c, (n, i, way)
                heapq.heappush(queue, (d + c, m))
    if t not in cost:
        raise SystemExit(f'no way from {start} to {goal}')
    out, n = [], t
    while n != s:
        n, i, way = back[n]
        out.append((i, way))
    return out[::-1]


def lane(roads, way):
    pts, shift, lean = [], [], []
    for i, d in way:
        r = roads[i]
        p = r['points'][::d]
        first = 1 if pts else 0
        off = [0 if r['oneway'] and r['width'] < 7 else w / 4 for w in r.get('widths', [r['width']] * len(p))]
        pts += p[first:]
        shift += off[::d][first:]
        lean += [v * d for v in r.get('tilt', [0] * len(p))][::d][first:]
    p = np.array(pts)
    s = np.r_[0, np.cumsum(np.maximum(np.hypot(*np.diff(p[:, [0, 2]], axis=0).T), 1e-3))]
    u = np.arange(0, s[-1], 2.)
    q = np.column_stack([np.interp(u, s, p[:, k]) for k in range(3)])
    kernel = np.ones(9) / 9
    off = np.convolve(np.pad(np.interp(u, s, shift), 4, mode='edge'), kernel, 'valid')
    t = np.gradient(q[:, [0, 2]], axis=0)
    t = np.column_stack([np.convolve(np.pad(t[:, k], 2, mode='edge'), np.ones(5) / 5, 'valid') for k in (0, 1)])
    t /= np.maximum(np.hypot(*t.T), 1e-6)[:, None]
    q[:, 1] += np.interp(u, s, lean) * off
    q[:, 0] -= t[:, 1] * off
    q[:, 2] += t[:, 0] * off
    return np.round(q, 2).tolist(), s[-1]


if __name__ == '__main__':
    areas = json.load(open(HERE + '/areas.json'))
    names = sys.argv[1:] or [a['id'] for a in areas]
    if os.path.exists(HERE + '/measured/areas.json'):
        areas += json.load(open(HERE + '/measured/areas.json'))
    for area in areas:
        if area['id'] not in names:
            continue
        folder = f"{BUILD}/{area['id']}"
        roads = json.load(open(folder + '/roads.json', encoding='utf-8'))
        out = {}
        for name, (start, goal, avoid) in area.get('routes', ROUTES).items():
            way = find(roads, start, goal, avoid)
            out[name], length = lane(roads, way)
            tunnel = sum(len(roads[i]['points']) for i, _ in way if roads[i]['tunnel'])
            print(f'{name}: {length / 1000:.1f} km, tunnel points {tunnel}')
        json.dump(out, open(folder + '/routes.json', 'w'), separators=(',', ':'))
