"""Triangle meshes that can be cut along the zero line of a function."""
import numpy as np


def arr(p):
    return np.asarray(p, float)


class Mesh:
    def __init__(self, p, t):
        self.p, self.t = arr(p), np.asarray(t, np.int64)

    def take(self, mask):
        t = self.t[mask]
        used, inv = np.unique(t, return_inverse=True)
        return Mesh(self.p[used], inv.reshape(-1, 3))

    def _cut_edges(self, mark, point):
        """Insert points on marked edges; mark(e) -> bool, point(e) -> positions; e is (n, 2)."""
        t = self.t
        e = np.sort(np.concatenate([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]]), 1)
        u, inv = np.unique(e, axis=0, return_inverse=True)
        inv = inv.reshape(-1)
        m = mark(u)
        if not m.any():
            return None
        new = np.full(len(u), -1, np.int64)
        new[m] = len(self.p) + np.arange(m.sum())
        q = point(u[m])
        self.p = np.concatenate([self.p, q])
        n = len(t)
        M = np.stack([new[inv[:n]], new[inv[n:2 * n]], new[inv[2 * n:]]], 1)      # on ab, bc, ca
        cnt = (M >= 0).sum(1)
        out, src = [t[cnt == 0]], [np.nonzero(cnt == 0)[0]]

        def rot(rows, first):
            r = (np.arange(3)[None] + first[:, None]) % 3
            return np.take_along_axis(t[rows], r, 1), np.take_along_axis(M[rows], r, 1)
        r = np.nonzero(cnt == 1)[0]
        if len(r):
            v, w = rot(r, (M[r] >= 0).argmax(1))
            out += [np.stack([v[:, 0], w[:, 0], v[:, 2]], 1), np.stack([w[:, 0], v[:, 1], v[:, 2]], 1)]
            src += [r, r]
        r = np.nonzero(cnt == 2)[0]
        if len(r):
            v, w = rot(r, ((M[r] < 0).argmax(1) + 1) % 3)       # points on ab and bc, none on ca
            out.append(np.stack([w[:, 0], v[:, 1], w[:, 1]], 1))
            d1 = np.linalg.norm(self.p[v[:, 0]] - self.p[w[:, 1]], axis=1)
            d2 = np.linalg.norm(self.p[w[:, 0]] - self.p[v[:, 2]], axis=1)
            s = (d1 < d2)[:, None]
            out.append(np.where(s, np.stack([v[:, 0], w[:, 0], w[:, 1]], 1), np.stack([v[:, 0], w[:, 0], v[:, 2]], 1)))
            out.append(np.where(s, np.stack([v[:, 0], w[:, 1], v[:, 2]], 1), np.stack([w[:, 0], w[:, 1], v[:, 2]], 1)))
            src += [r, r, r]
        r = np.nonzero(cnt == 3)[0]
        if len(r):
            v, w = t[r], M[r]
            out += [np.stack([v[:, 0], w[:, 0], w[:, 2]], 1), np.stack([w[:, 0], v[:, 1], w[:, 1]], 1),
                    np.stack([w[:, 2], w[:, 1], v[:, 2]], 1), w]
            src += [r] * 4
        self.t = np.concatenate(out)
        return np.concatenate(src)

    def refine(self, test, project=None, rounds=8):
        """Halve the edges for which test(a, b, length) holds, and again until none is left."""
        for _ in range(rounds):
            def mark(e):
                a, b = self.p[e[:, 0]], self.p[e[:, 1]]
                return test(a, b, np.linalg.norm(a - b, axis=1))

            def point(e):
                q = (self.p[e[:, 0]] + self.p[e[:, 1]]) / 2
                return project(q) if project else q
            if self._cut_edges(mark, point) is None:
                break
        return self

    def split(self, s, tol=0.25):
        """Cut along the zero line of the function s(points); returns the triangles with s < 0."""
        v = s(self.p)
        v = np.where(np.abs(v) < tol, 0, v)

        def mark(e):
            return v[e[:, 0]] * v[e[:, 1]] < 0

        def point(e):
            a, b = v[e[:, 0]], v[e[:, 1]]
            k = (a / (a - b))[:, None]
            return self.p[e[:, 0]] * (1 - k) + self.p[e[:, 1]] * k
        self._cut_edges(mark, point)
        v = np.concatenate([v, np.zeros(len(self.p) - len(v))])
        w = v[self.t]
        k = np.abs(w).argmax(1)
        d = w[np.arange(len(w)), k]
        flat = d == 0
        if flat.any():
            d[flat] = s(self.p[self.t[flat]].mean(1))
        return d < 0

    def border(self):
        """Directed edges with a triangle on one side only."""
        t = self.t
        e = np.concatenate([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]])
        n = len(self.p)
        key, back = e[:, 0] * n + e[:, 1], e[:, 1] * n + e[:, 0]
        return e[~np.isin(key, back)]
