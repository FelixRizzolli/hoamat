"""Collects the solids into game meshes (metres, origin per part). Plain numpy, so it can be tested without Blender."""
import numpy as np

import body
import cabin
import chassis
import kit
import wheels
from measure import MID

PREFIX = 'SM_Haflinger'
MODULES = (body, wheels, chassis, cabin)


def collect():
    o = kit.Out()
    for m in MODULES:
        m.build(o)
    assert not o.bad, o.bad
    origins = {**body.HINGES, **wheels.CENTRES}
    made = {}
    for g in dict.fromkeys(i[3] for i in o.items):
        it = [i for i in o.items if i[3] == g]
        mats = list(dict.fromkeys(i[2] for i in it))
        c = np.array(origins.get(g, (MID, 0, 0)), float)
        p = np.concatenate([i[0] for i in it]).reshape(-1, 3)
        n = np.concatenate([i[1] for i in it]).reshape(-1, 3)
        m = np.concatenate([np.full(len(i[0]), mats.index(i[2])) for i in it])
        key = np.concatenate([np.round((p - c) * 100), np.round(n * 200)], 1).astype(np.int32)      # 0.01 mm
        _, first, back = np.unique(key, axis=0, return_index=True, return_inverse=True)
        t = back.reshape(-1, 3)
        p = (p[first] - c) / 1000
        a = np.linalg.norm(np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]), axis=1)
        ok = (a > 2e-10) & (t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 2] != t[:, 0])
        made[g] = dict(points=p, normals=n[first], triangles=t[ok], material=m[ok], materials=mats, origin=(c - [MID, 0, 0]) / 1000)
    return made


def report(made):
    lo, hi, tris = np.full(3, 9.0), np.full(3, -9.0), {}
    for g, m in made.items():
        q = m['points'][np.unique(m['triangles'])] + m['origin']
        lo, hi, tris[g] = np.minimum(lo, q.min(0)), np.maximum(hi, q.max(0)), len(m['triangles'])
        f = m['points'][m['triangles']]
        fn = np.cross(f[:, 1] - f[:, 0], f[:, 2] - f[:, 0])
        bad = (np.einsum('ij,ij->i', fn, m['normals'][m['triangles']].sum(1)) < 0).sum()
        if bad:
            print('  normals against the face', g, bad)
        if g.startswith('Wheel'):
            print('  lowest point', g, round(q[:, 2].min(), 4))
    print('TRIANGLES', tris, sum(tris.values()))
    print('BOUNDS', lo.round(3), hi.round(3), 'SIZE', (hi - lo).round(3))


if __name__ == '__main__':
    M = collect()
    report(M)
    import re
    names = set(re.findall(r'^    (\w+)=\(\(', open(__file__.replace('meshes.py', 'materials.py')).read(), re.M))
    used = {x for m in M.values() for x in m['materials']}
    print('MATERIALS', len(used), 'missing', used - names, 'unused', names - used)
