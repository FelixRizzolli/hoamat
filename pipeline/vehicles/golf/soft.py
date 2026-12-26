"""Soft moulded bodies: the zero surface of a distance field as an even mesh (metres)."""
import numpy as np

from util import add_object


def smin(a, b, k):
    h = np.clip(.5 + .5 * (b - a) / k, 0, 1)
    return b * (1 - h) + a * h - k * h * (1 - h)


def mould(name, field, lo, hi, cell, material):
    """field(x, y, z) < 0 inside."""
    lo, hi = np.array(lo, float) - 2 * cell, np.array(hi, float) + 2 * cell
    n = np.ceil((hi - lo) / cell).astype(int) + 1
    g = np.meshgrid(*[lo[i] + cell * np.arange(n[i]) for i in range(3)], indexing='ij')
    f = field(*g)
    corner = [(i, j, k) for i in (0, 1) for j in (0, 1) for k in (0, 1)]
    cut = lambda c: f[tuple(slice(c[a], n[a] - 1 + c[a]) for a in range(3))]
    v = np.stack([cut(c) for c in corner])
    active = (v < 0).any(0) & (v >= 0).any(0)
    index = np.full(active.shape, -1)
    index[active] = np.arange(active.sum())
    total, count = np.zeros((active.sum(), 3)), np.zeros(active.sum())
    v = v[:, active]
    for a, p in enumerate(corner):                         # middle of the crossings on the twelve edges of a cell
        for b, q in enumerate(corner):
            if a < b and sum(abs(i - j) for i, j in zip(p, q)) == 1:
                w = (v[a] < 0) != (v[b] < 0)
                t = v[a][w] / (v[a][w] - v[b][w])
                total[w] += np.array(p) + t[:, None] * (np.array(q) - p)
                count[w] += 1
    where = np.stack(np.nonzero(active), 1)
    verts = lo + cell * (where + total / count[:, None])
    e = cell * .3
    for _ in range(3):                                     # onto the surface
        d = field(*verts.T)
        gr = np.stack([field(*(verts + s).T) - field(*(verts - s).T) for s in np.eye(3) * e], 1) / (2 * e)
        verts -= gr * (d / np.maximum((gr ** 2).sum(1), .2))[:, None]
    faces = []
    for a in range(3):
        b, c = (a + 1) % 3, (a + 2) % 3
        s0, s1 = [slice(1, -1)] * 3, [slice(1, -1)] * 3
        s0[a], s1[a] = slice(0, -1), slice(1, None)
        p, q = f[tuple(s0)] < 0, f[tuple(s1)] < 0
        at = np.stack(np.nonzero(p != q), 1)
        at[:, [b, c]] += 1
        up = p[p != q]
        o = np.eye(3, dtype=int)
        ring = [index[tuple((at - x).T)] for x in (0 * o[b], o[b], o[b] + o[c], o[c])]
        r = np.stack(ring, 1)
        r[~up] = r[~up][:, ::-1]
        faces.append(r)
    faces = np.concatenate(faces)
    obj = add_object(name, verts, faces.tolist(), material, sharp_angle=180)
    p = obj.data.polygons[len(obj.data.polygons) // 2]      # outwards
    c = np.array(p.center)
    if field(*(c + np.array(p.normal) * cell * .4)) < field(*(c - np.array(p.normal) * cell * .4)):
        obj.data.flip_normals()
    return obj
