"""Parking places on the mapped car parks that lie beside a road.

A car drives forward from its lane along the aisle into the place, backs out onto the aisle and drives back to a lane.
"""
import math
import numpy as np
from scipy.spatial import cKDTree

from lanes_walk import slim


def arc(p):
    return np.r_[0, np.cumsum(np.hypot(*np.diff(p[:, :2], axis=0).T))]


def smooth(points, radius=4., step=.7):
    """A path through the corners with rounded bends."""
    q = np.asarray(points, float)
    out = [q[0]]
    for a, b, c in zip(q[:-2], q[1:-1], q[2:]):
        la, lc = np.hypot(*(a - b)), np.hypot(*(c - b))
        r = min(radius, la * .49, lc * .49)
        u = np.linspace(0, 1, 9)[:, None]
        p, s = b + (a - b) / max(la, 1e-6) * r, b + (c - b) / max(lc, 1e-6) * r
        out += list((1 - u) ** 2 * p + 2 * u * (1 - u) * b + u ** 2 * s)
    out.append(q[-1])
    out = np.array(out)
    s = arc(out)
    out = out[np.r_[True, np.diff(s) > 1e-3]]
    s = arc(out)
    u = np.linspace(0, s[-1], max(3, int(s[-1] / step) + 1))
    return np.c_[np.interp(u, s, out[:, 0]), np.interp(u, s, out[:, 1])]


def inside(poly, q):
    x, y = q[:, 0], q[:, 1]
    hit = np.zeros(len(q), bool)
    for a, b in zip(poly, np.roll(poly, -1, axis=0)):
        cross = (a[1] > y) != (b[1] > y)
        with np.errstate(divide='ignore', invalid='ignore'):
            hit ^= cross & (x < (b[0] - a[0]) * (y - a[1]) / (b[1] - a[1]) + a[0])
    return hit


def parking_places(lanes, osm, ground, style):
    k = style['parking']
    # every lane, to keep the places off the roads
    every = []
    for l in lanes:
        s = arc(l.p)
        u = np.arange(0, s[-1], 1.)
        every.append(np.column_stack([np.interp(u, s, l.p[:, c]) for c in range(3)]))
    every = np.concatenate(every)
    roads = cKDTree(every[:, :2])
    P, L, S = [], [], []
    for i, l in enumerate(lanes):
        if l.cls < 3 or l.length < 25:
            continue
        s = arc(l.p)
        u = np.arange(9, s[-1] - 9, 2.)
        if len(u):
            P.append(np.column_stack([np.interp(u, s, l.p[:, c]) for c in range(3)]))
            L.append(np.full(len(u), i))
            S.append(u)
    if not P:
        return []
    P, L, S = map(np.concatenate, (P, L, S))
    tree = cKDTree(P[:, :2])
    out, lot = [], 0
    for poly, t, _ in osm.ways:
        if t.get('amenity') != 'parking' or t.get('parking', 'surface') not in ('surface', 'street_side') \
                or t.get('access') in ('private', 'no') or len(poly) < 4 or not ground.inside(poly, 40).all():
            continue
        z = ground(poly)
        d = np.diff(poly, axis=0)
        long_ = d[np.hypot(*d.T).argmax()]
        x = long_ / np.hypot(*long_)
        y = np.array([-x[1], x[0]])
        a, b = poly @ x, poly @ y
        size = np.array([np.ptp(a), np.ptp(b)])
        if min(size) < k['depth'] or np.ptp(z) / max(size) > k['steepest']:
            continue
        base = np.array([a.min(), b.min()])
        world = lambda u, v: (base[0] + u) * x + (base[1] + v) * y
        # rows of places on both sides of aisles that run along the longer side
        aisles = []
        if size[1] >= 2 * k['depth'] + k['aisle']:
            module = 2 * k['depth'] + k['aisle']
            n = int(size[1] // module)
            aisles = [((j + .5) * size[1] / n, (-1, 1)) for j in range(n)]
        elif size[1] >= k['depth'] + k['aisle']:
            aisles = [(size[1] - k['aisle'] / 2, (-1,))]
        found = []
        for v, sides in aisles:
            ends = [world(0, v), world(size[0], v)]
            near = [tree.query(e) for e in ends]
            first = int(near[1][0] < near[0][0])
            if near[first][0] > k['reach'] / 2:
                continue
            gate = ends[first]
            lane, at = int(L[near[first][1]]), float(S[near[first][1]])
            if abs(P[near[first][1], 2] - ground(gate[None])[0]) > 1.5:
                continue
            deep = x if first == 0 else -x
            for side in sides:
                for j in range(int((size[0] - 2) // k['width'])):
                    u = 2 + (j + .5) * k['width']
                    along = u if first == 0 else size[0] - u
                    door = world(along, v)
                    centre = door + y * side * (k['aisle'] / 2 + k['depth'] / 2)
                    box = [centre + deep * p * 1.1 + y * q * 2.2 for p in (-1, 1) for q in (-1, 1)]
                    if not inside(poly, np.array(box)).all():
                        continue
                    near_road = every[roads.query_ball_point(centre, k['depth'] / 2 + 2.5)]
                    off = near_road[:, :2] - centre
                    if ((np.abs(off @ y) < k['depth'] / 2 + 1.4) & (np.abs(off @ x) < k['width'] / 2 + 1.4)
                            & (np.abs(near_road[:, 2] - ground(centre[None])[0]) < 2.5)).any():
                        continue
                    found.append((lane, at, gate, door, centre, deep, y * side))
        found = found[:int(k['most'])]
        for lane, at, gate, door, centre, deep, turn in found:
            l = lanes[lane]
            s = arc(l.p)
            pos = lambda q: np.array([np.interp(q, s, l.p[:, c]) for c in (0, 1)])
            start, further = max(at - 8, 0), min(at + 8, s[-1] - .5)
            into = smooth([pos(start), pos(max(at - 3, .1)), gate, door, centre])
            back = smooth([centre, door, door + deep * 6.5])[:]
            ahead = smooth([door + deep * 6.5, door, gate, pos(min(at + 3, s[-1] - .6)), pos(further)])
            h = lambda q: np.c_[q, ground(q)]
            into, back, ahead = (slim(h(q), .05, .1, 8.) for q in (into, back, ahead))
            onto = pos(start), pos(further)
            into[0, 2], ahead[-1, 2] = (np.interp(q, s, l.p[:, 2]) for q in (start, further))
            out.append(dict(lot=lot, lane=l, s=start, out=further, at=np.r_[centre, ground(centre[None])[0]],
                            yaw=math.atan2(turn[1], turn[0]), into=into, back=back, ahead=ahead))
        lot += bool(found)
    return free_ways(out)


def free_ways(places):
    """Leaves out places that stand in the way of another one."""
    def in_way(a, b):
        """Does the way of a go through a car on b?"""
        d = np.array([math.cos(b['yaw']), math.sin(b['yaw'])])
        off = np.concatenate([a[k][:, :2] for k in ('into', 'back', 'ahead')])
        seg = [np.linspace(p, q, 4)[:-1] for p, q in zip(off[:-1], off[1:]) if np.hypot(*(q - p)) < 12]
        off = np.concatenate(seg + [off[-1:]]) - b['at'][:2]
        return bool(((np.abs(off @ d) < 2.9) & (np.abs(off @ np.array([-d[1], d[0]])) < 1.95)).any())

    if not places:
        return places
    tree = cKDTree(np.array([p['at'][:2] for p in places]))
    bad = [set() for _ in places]
    for i, p in enumerate(places):
        for j in tree.query_ball_point(p['at'][:2], 110):
            if i != j and in_way(p, places[j]):
                bad[i].add(j)
                bad[j].add(i)
    keep = set(range(len(places)))
    while True:
        worst = max(keep, key=lambda i: len(bad[i] & keep), default=None)
        if worst is None or not bad[worst] & keep:
            break
        keep.remove(worst)
    return [p for i, p in enumerate(places) if i in keep]
