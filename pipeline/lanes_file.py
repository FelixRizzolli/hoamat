"""The .lanes file: a header with the number of records of every kind, then the records. Little endian.

Must match game/Source/HoamatTraffic/Private/HoamatLaneFile.cpp. Raise VERSION in both when a record changes.
"""
import struct
import numpy as np

MAGIC, VERSION = 0x4E4C4F48, 4

POINT = np.dtype([('p', '<f4', 3), ('width', 'u1'), ('limit', 'u1'), ('bend', 'u1'), ('open', 'u1'), ('radius', 'u1'), ('flags', 'u1'), ('pad', 'u1', 2)])
LANE = np.dtype([('first', '<i4'), ('count', '<i4'), ('length', '<f4'), ('road', '<i4'), ('opposite', '<i4'), ('left', '<i4'), ('right', '<i4'),
                 ('firstNext', '<i4'), ('nextCount', '<i4'), ('start', '<i4'), ('end', '<i4'), ('firstConflict', '<i4'), ('conflictCount', '<i4'),
                 ('from', '<i4'), ('cls', 'u1'), ('path', 'u1'), ('turn', 'u1'), ('arm', 'u1')])
CONFLICT = np.dtype([('path', '<i4'), ('from', '<f4'), ('to', '<f4'), ('otherFrom', '<f4'), ('otherTo', '<f4'), ('wait', '<i4')])
JUNCTION = np.dtype([('p', '<f4', 3), ('kind', '<i4')])
NODE = np.dtype([('p', '<f4', 3)])
EDGE = np.dtype([('a', '<i4'), ('b', '<i4'), ('first', '<i4'), ('count', '<i4'), ('length', '<f4'), ('width', '<f4'), ('firstCross', '<i4'),
                 ('crossCount', '<i4'), ('kind', 'u1'), ('marked', 'u1'), ('town', 'u1'), ('pad', 'u1')])
CROSS = np.dtype([('lane', '<i4'), ('laneAt', '<f4'), ('at', '<f4'), ('edge', '<i4')])
SPOT = np.dtype([('p', '<f4', 3), ('yaw', '<f4'), ('lane', '<i4'), ('at', '<f4'), ('out', '<f4'), ('lot', '<i4'), ('into', '<i4', 2), ('back', '<i4', 2), ('ahead', '<i4', 2)])
STAND = np.dtype([('edge', '<i4'), ('at', '<f4'), ('kind', '<i4')])
GOAL = np.dtype([('p', '<f4', 3), ('lane', '<i4'), ('at', '<f4'), ('weight', '<f4'), ('kind', '<i4')])


def write(path, lanes, paths, junctions, walk, spots, goals):
    everything = lanes + paths
    index = {id(l): i for i, l in enumerate(everything)}
    of = lambda l: -1 if l is None else index[id(l)]
    points, records, nexts, crossing = [], np.zeros(len(everything), LANE), [], []
    at = 0
    byte = lambda v, k: np.clip(np.round(np.asarray(v, float) * k), 0, 255).astype('u1')
    for i, l in enumerate(everything):
        q = np.zeros(len(l.p), POINT)
        q['p'] = l.p
        q['width'], q['limit'], q['bend'] = byte(l.w, 10), byte(l.limit, 1), byte(l.bend, 4)
        q['open'], q['radius'], q['flags'] = byte(l.open, .25), byte(l.radius, 2), l.flags
        points.append(q)
        r = records[i]
        length = float(np.hypot(*np.diff(l.p[:, :2], axis=0).T).sum())
        for k, v in dict(first=at, count=len(l.p), length=length, road=l.road.index, opposite=of(l.opposite), left=of(l.left), right=of(l.right),
                         firstNext=len(nexts), nextCount=len(l.next), start=l.start, end=l.end, firstConflict=len(crossing),
                         conflictCount=len(l.conflicts), cls=l.cls, path=i >= len(lanes), turn=l.turn, arm=l.arm, **{'from': of(l.from_lane)}).items():
            r[k] = v
        nexts += [of(o) for o in l.next]
        crossing += [(of(o), a, b, c, d, y) for o, a, b, c, d, y in l.conflicts]
        at += len(l.p)
    walk_points, edges, cross = [], np.zeros(len(walk.edges), EDGE), []
    n = 0
    for i, e in enumerate(walk.edges):
        for k, v in dict(a=e['a'], b=e['b'], first=n, count=len(e['p']), length=float(np.hypot(*np.diff(e['p'][:, :2], axis=0).T).sum()),
                         width=e['width'], firstCross=len(cross), crossCount=len(e['cross']), kind=e['kind'], marked=e['marked'], town=e['town']).items():
            edges[i][k] = v
        walk_points.append(e['p'])
        cross += [(of(l), a, b, i) for l, a, b in e['cross']]
        n += len(e['p'])
    spot = np.zeros(len(spots), SPOT)
    for i, q in enumerate(spots):
        for k in ('into', 'back', 'ahead'):
            spot[i][k] = (n, len(q[k]))
            walk_points.append(q[k])
            n += len(q[k])
        spot[i]['p'], spot[i]['yaw'], spot[i]['lane'], spot[i]['at'], spot[i]['out'], spot[i]['lot'] = q['at'], q['yaw'], of(q['lane']), q['s'], q['out'], q['lot']
    goal = np.zeros(len(goals), GOAL)
    for i, (kind, l, s, weight) in enumerate(goals):
        run = np.r_[0, np.cumsum(np.hypot(*np.diff(l.p[:, :2], axis=0).T))]
        goal[i] = (tuple(np.interp(s, run, l.p[:, c]) for c in range(3)), of(l), s, weight, kind)
    parts = [np.concatenate(points), records, np.array(nexts, '<i4'), np.array(crossing, CONFLICT),
             np.array([(tuple(j.at), j.kind) for j in junctions], JUNCTION), np.array([(tuple(p),) for p in walk.nodes], NODE), edges,
             np.concatenate(walk_points).astype('<f4').copy().view(NODE).reshape(-1), np.array(cross, CROSS), spot, np.array(walk.spots, STAND), goal]
    with open(path, 'wb') as f:
        f.write(struct.pack('<III', MAGIC, VERSION, len(parts)))
        f.write(struct.pack(f'<{len(parts)}I', *map(len, parts)))
        for q in parts:
            f.write(q.tobytes())
    return dict(zip(('points', 'lanes', 'links', 'conflicts', 'junctions', 'walkNodes', 'walkEdges', 'walkPoints', 'crossings', 'parking', 'standing', 'goals'), map(len, parts)))
