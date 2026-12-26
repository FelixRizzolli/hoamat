"""Sports seats after the press photos: honeycomb quilting, bolsters, seams, belts and buckles. Drawing millimetres."""
import numpy as np

import geo
from geo import plate, smooth
from skin import smin

LIFT = 3.0


def box(x, y, z, c, h, r):
    return np.sqrt(sum(np.maximum(np.abs(a - b) - (k - r), 0) ** 2 for a, b, k in zip((x, y, z), c, h))) - r


def turned(x, z, cx, cz, a):
    c, s = np.cos(a), np.sin(a)
    return cx + (x - cx) * c + (z - cz) * s, cz - (x - cx) * s + (z - cz) * c


class Seat:
    def __init__(self, y, hip, wide, high, lean, sport):
        self.y, self.hip, self.wide, self.high, self.lean, self.sport = y, hip, wide, high, lean, sport

    def field(self, x, y, z):
        (hx, hz), wide, high = self.hip, self.wide, self.high
        y = np.abs(y - self.y)
        u, w = turned(x, z, hx, hz, -.10)
        front = np.clip((hx - 330 - u) / 190, 0, 1)
        cush = box(u, y, w + 22 * front ** 2, (hx - 250, 0, hz - 50), (270, wide, 62), 42)
        side = 1.0 if self.sport else .45
        plain = wide < 200                                   # the middle place has no bolsters
        bol = box(u, y, w, (hx - 215, wide - 36, hz - 50 + 34 * side), (232, 44, 66), 34)
        u, w = turned(x, z, hx, hz, -self.lean)              # a positive lean tilts the back rearwards (x runs to the rear)
        t = np.clip((w - hz) / high, 0, 1)
        wb = wide * (1.02 - .42 * t ** 2.2)
        back = box(u, y / np.maximum(wb / wide, .5), w, (hx + 40, 0, hz + high / 2 - 40), (62, wide, high / 2 + 30), 46)
        wing = box(u, y, w, (hx + 5 - 22 * side * np.sin(np.pi * np.clip(t * 1.25, 0, 1)), wide * .98 - 36 - 34 * t, hz + high * .38), (66, 42, high * .37), 34)
        if self.sport:
            head = box(u, y / (1.05 - .3 * np.clip((w - hz - high + 40) / 190, 0, 1)), w, (hx + 50, 0, hz + high + 45), (46, 132, 105), 40)
        else:
            head = box(u, y, w, (hx + 55, 0, hz + high + 20), (42, 130, 62), 36)
        g = smin(cush, back, 26) if plain else smin(smin(cush, bol, 14), smin(back, wing, 18), 14)
        return smin(g, head, 60 if self.sport else 8)

    def lay(self, q, where, offset=0.0):
        """Flat points (across, along) laid on the back rest (along = up it) or the cushion (along = to the front)."""
        q = np.asarray(q, float)
        (hx, hz), n = self.hip, 48
        if where == 'back':
            a, start = self.lean, (hx - 130, hz + q[:, 1])
            way = np.array([1.0, 0, 0])
        else:
            a, start = .10, (hx - q[:, 1], hz + 90)
            way = np.array([0, 0, -1.0])
        s = np.linspace(0, 190, n)
        X = np.broadcast_to(start[0], len(q))[:, None] + way[0] * s
        Z = np.broadcast_to(start[1], len(q))[:, None] + way[2] * s
        x, z = turned(X, Z, hx, hz, a)
        y = np.repeat((self.y + q[:, 0])[:, None], n, 1)
        f = self.field(x, y, z)
        i = np.argmax(f < 0, 1)
        i = np.where((f < 0).any(1), np.maximum(i, 1), n - 1)
        r = np.arange(len(q))
        t = np.clip(f[r, i - 1] / np.maximum(f[r, i - 1] - f[r, i], 1e-9), 0, 1)
        mix = lambda v: v[r, i - 1] + (v[r, i] - v[r, i - 1]) * t
        p = np.stack([mix(x), y[:, 0], mix(z)], 1)
        e = 2.0
        g = np.stack([self.field(*(p + d).T) - self.field(*(p - d).T) for d in np.eye(3) * e], 1)
        g /= np.maximum(np.linalg.norm(g, axis=1), 1e-9)[:, None]
        return p + g * np.asarray(offset, float).reshape(-1, 1), g


def cut(poly, edge):
    """Part of a convex polygon inside another convex one (both counter-clockwise)."""
    for a, b in zip(edge, np.roll(edge, -1, 0)):
        if len(poly) < 3:
            return poly
        d = (b[0] - a[0]) * (poly[:, 1] - a[1]) - (b[1] - a[1]) * (poly[:, 0] - a[0])
        out = []
        for i in range(len(poly)):
            j = (i + 1) % len(poly)
            if d[i] >= 0:
                out.append(poly[i])
            if (d[i] >= 0) != (d[j] >= 0):
                out.append(poly[i] + (poly[j] - poly[i]) * d[i] / (d[i] - d[j]))
        poly = np.array(out).reshape(-1, 2)
    return poly


def turn_left(q):
    area = (q[:, 0] * np.roll(q[:, 1], -1) - np.roll(q[:, 0], -1) * q[:, 1]).sum()
    return q if area > 0 else q[::-1]


def tidy_ring(q, least=1.6):
    keep = np.linalg.norm(q - np.roll(q, 1, 0), axis=1) > least
    return q[keep]


def quilt(seat, edge, where, w=25.0, h=16.5):
    """Raised hexagons with sunk seams between them, cut off at the edge of the panel."""
    edge = turn_left(np.asarray(edge, float))
    cell = np.array([(w, 0), (w / 2, h), (-w / 2, h), (-w, 0), (-w / 2, -h), (w / 2, -h)])
    lo, hi = edge.min(0), edge.max(0)
    P, T, H, k = [], [], [], 0
    for i in range(int((hi[0] - lo[0]) / (1.5 * w)) + 3):
        for j in range(int((hi[1] - lo[1]) / (2 * h)) + 3):
            c = lo + [(i - .5) * 1.5 * w, (j - .5 + .5 * (i % 2)) * 2 * h]
            q = tidy_ring(cut(turn_left(cell + c), edge)) if len(cell) else cell
            if len(q) < 3:
                continue
            area = .5 * abs((q[:, 0] * np.roll(q[:, 1], -1) - np.roll(q[:, 0], -1) * q[:, 1]).sum())
            if area < 60:
                continue
            q = np.concatenate([np.stack([a, (a + b) / 2]) if np.linalg.norm(b - a) > 12 else a[None] for a, b in zip(q, np.roll(q, -1, 0))])
            m = q.mean(0)
            r = np.maximum(np.linalg.norm(q - m, axis=1), 1e-9)[:, None]
            rings = [(q, 0.0), (m + (q - m) * np.maximum(1 - 1.4 / r, .5), 1.6), (m + (q - m) * np.maximum(1 - 4.2 / r, .4), 4.6)]
            n = len(q)
            for v, z in rings:
                P.append(v)
                H.append(np.full(n, z))
            P.append(m[None])
            H.append(np.array([6.0]))
            a, b = np.arange(n), (np.arange(n) + 1) % n
            for s in range(2):
                T += [np.stack([a + s * n, b + s * n, b + s * n + n], 1) + k, np.stack([a + s * n, b + s * n + n, a + s * n + n], 1) + k]
            T.append(np.stack([a + 2 * n, b + 2 * n, np.full(n, 3 * n)], 1) + k)
            k += 3 * n + 1
    p, g = seat.lay(np.concatenate(P), where, LIFT - 1.5 + np.concatenate(H))
    t = np.concatenate(T)
    n = geo.mesh_normals(p, t)
    n *= np.where((n * g).sum(1) < 0, -1, 1)[:, None]
    return p, t, n


def strip(seat, line, where, half=1.3, rise=1.6, closed=False):
    """A seam: narrow raised band along a line on the seat."""
    q = np.asarray(line, float)
    q = geo.resample(q, 14, closed)
    d = np.gradient(q, axis=0) if not closed else np.roll(q, -1, 0) - np.roll(q, 1, 0)
    d /= np.maximum(np.linalg.norm(d, axis=1), 1e-9)[:, None]
    s = np.stack([-d[:, 1], d[:, 0]], 1)
    rows = [seat.lay(q + s * half * a, where, b) for a, b in ((-1.6, -.6), (-.6, rise), (.6, rise), (1.6, -.6))]
    n = len(q)
    p, g = np.concatenate([r[0] for r in rows]), np.concatenate([r[1] for r in rows])
    i = np.arange(n if closed else n - 1)
    j = (i + 1) % n
    t = np.concatenate([np.concatenate([np.stack([i + a * n, j + a * n, j + a * n + n], 1), np.stack([i + a * n, j + a * n + n, i + a * n + n], 1)]) for a in range(3)])
    m = geo.mesh_normals(p, t)
    m *= np.where((m * g).sum(1) < 0, -1, 1)[:, None]
    return p, t, m


def arched(x0, x1, z0, z1, rise, n=10):
    """Panel outline with an arched top (as seen flat); convex."""
    top = [(x1 + (x0 - x1) * i / n, z1 + rise * (1 - ((x1 + (x0 - x1) * i / n) / max(abs(x0), abs(x1))) ** 2)) for i in range(n + 1)]
    return np.array([(x0, z0), (x1, z0)] + top)


def shape(k, seat, cell):
    """The padded body: leather in front, a dark shell with a seam round it at the back and below."""
    (hx, hz), y0, wide, high, lean = seat.hip, seat.y, seat.wide, seat.high, seat.lean
    lo = (hx - 580, y0 - wide - 40, hz - 150)
    hi = (hx + 420, y0 + wide + 40, hz + high + 210)
    p, t, n = geo.blob(seat.field, lo, hi, cell)

    def rear(p):
        u, w = turned(p[:, 0], p[:, 2], hx, hz, -lean)
        return np.minimum(hx + 66 - u, np.maximum(p[:, 2] - hz + 62, p[:, 0] - hx - 60))
    m = geo.Mesh(p, t)
    i = m.split(rear, .5)
    g = geo.mesh_normals(m.p, m.t)
    g *= np.sign((g[:len(n)] * n).sum())
    k.out.add(m.p, m.t[~i], g, 'Leather', 'Interior', False)
    k.out.add(m.p, m.t[i], g, 'Interior', 'Interior', False)

    def back(q):                                    # the plane of the shell, looking rearwards
        u, w = turned(np.full(len(q), hx + 104.), q[:, 1], hx, hz, lean)
        du, dw = turned(hx + 1., hz, hx, hz, lean)
        n = np.tile([du - hx, 0, dw - hz], (len(q), 1))
        return np.stack([u, q[:, 0], w], 1), n, n
    w = wide * .62
    lo, hi = hz + high * .05, hz + high * .5
    pocket = smooth([(y0 - w, lo + 30), (y0 - w * .8, lo), (y0 + w * .8, lo), (y0 + w, lo + 30), (y0 + w * .96, hi), (y0 - w * .96, hi)], 20)
    k.add('Trim', plate(pocket, back, offset=4, depth=16, bevel=5))
    k.add('Leather', plate(smooth([(y0 - w * .96, hi - 3), (y0 + w * .96, hi - 3), (y0 + w * .96, hi + 6), (y0 - w * .96, hi + 6)], 3), back, offset=6, depth=16, bevel=2))


def dress(k, seat):
    """Quilted panels in two halves, seams round them, stitched bolsters, sign on the back rest."""
    from cabin import stitches, spaced
    wide, high = seat.wide, seat.high
    a = wide * .56                                        # half width between the bolsters
    low, top = (55, high * .60) if seat.sport else (60, high * .66)
    front = 385 if seat.sport else 390
    panels = {'back': arched(-a, a, low, top, 26), 'cushion': np.array([(-a, 60), (a, 60), (a * 1.04, front), (-a * 1.04, front)], float)}
    for where, edge in panels.items():
        edge = turn_left(edge)
        for s in (1, -1):
            half = cut(edge, turn_left(np.array([(s * 6., -900), (s * 900., -900), (s * 900., 900), (s * 6., 900)])))
            k.add('Leather', quilt(seat, half, where, *((25.0, 16.5) if seat.sport else (30.0, 20.0))))
        k.add('LeatherSeam', strip(seat, edge, where, closed=True))
        for s in (4.5, -4.5):
            k.add('LeatherSeam', strip(seat, [(s, edge[:, 1].min() + 2), (s, edge[:, 1].max() - 4)], where, 1.0))

    def sewn(line, where, two=True):
        k.add('LeatherSeam', strip(seat, line, where, 1.2, 1.2))
        q = np.asarray(line, float)
        for d in ((5, -5) if two else (5,)):
            t = np.gradient(q, axis=0)
            t /= np.linalg.norm(t, axis=1)[:, None]
            p, g = seat.lay(geo.resample(q + np.stack([-t[:, 1], t[:, 0]], 1) * d, 4.5, False), where, .8)
            stitches(k, p, g.mean(0), w=.8, mat='LeatherSeam')
    for s in (1, -1):
        z = np.linspace(20, high * .93, 14)
        t = z / high
        sewn(np.stack([s * (wide * .70 - wide * .22 * t ** 2.2), z], 1), 'back')
        x = np.linspace(40, 470, 12)
        sewn(np.stack([s * np.full(12, wide * .715), x], 1), 'cushion')
    y = np.linspace(-a * 1.12, a * 1.12, 9)
    sewn(np.stack([y, np.full(9, front + 16.)], 1), 'cushion', False)
    if seat.sport:
        sewn(np.stack([np.linspace(-a * .80, a * .80, 9), np.full(9, high * .90)], 1), 'back', False)
    v, t = geo.lettering('RS', 30, .25, 1.1, .03)
    p, g = seat.lay(v + [12, high * .755], 'back', 1.2)
    k.add('BadgeSeat', (p, t, g))
    e = np.array([(-16, -15), (3, -15), (11, 15), (-8, 15)], float) + [-36, 0]
    p, g = seat.lay(geo.resample(e + [12, high * .755], 8), 'back', 1.2)
    n = len(p)
    p = np.concatenate([p, p.mean(0)[None]])
    k.add('BadgeSeat', (p, np.stack([np.arange(n), (np.arange(n) + 1) % n, np.full(n, n)], 1), np.concatenate([g, g.mean(0)[None]])))


def buckle(k, x, y, z):
    k.add('Plastic', geo.blob(lambda a, b, c: box(a - (c - z) * .25, b, c, (x, y, z), (17, 12, 40), 6), (x - 40, y - 20, z - 48), (x + 40, y + 20, z + 48), 6))
    from cabin import level
    top = level(z + 40, -.25, x + 10)
    k.add('BeltRed', plate(smooth([(-9 - y, 2), (9 - y, 2), (9 - y, 17), (-9 - y, 17)], 3), top, offset=1.6, depth=5, bevel=1))


def belt(k, a, b, s, half=23):
    """Strap from the pillar to the seat with the tongue on it."""
    a, b = np.array(a, float), np.array(b, float)
    d = (b - a) / np.linalg.norm(b - a)
    n = np.cross(d, [1.0, 0, 0])
    n *= -np.sign(n[1]) * s / np.linalg.norm(n)
    w = np.cross(n, d)

    def at(q):
        return a + q[:, :1] * w + q[:, 1:] * d, np.tile(n, (len(q), 1)), np.tile(n, (len(q), 1))
    l = np.linalg.norm(b - a)
    k.add('Belt', plate(np.array([(-half, 0), (half, 0), (half, l), (-half, l)], float), at, offset=1, depth=2, back=True))
    m = l * .62
    k.add('Plastic', plate(smooth([(-half - 9, m - 14), (half + 9, m - 14), (half + 9, m + 12), (-half - 9, m + 12)], 6), at, offset=6, depth=11, bevel=3, back=True))
    k.add('Inlay', plate(smooth([(-13, m + 10), (13, m + 10), (13, m + 46), (-13, m + 46)], 3), at, [smooth([(-7, m + 24), (7, m + 24), (7, m + 34), (-7, m + 34)], 2)], offset=2.5, depth=3, bevel=.6, back=True))
    k.add('Plastic', plate(smooth([(-half - 12, -34), (half + 12, -34), (half + 12, 12), (-half - 12, 12)], 10), at, offset=8, depth=20, bevel=4))


def build(k):
    front = [Seat(s * 372, (1560, 545), 255, 560, .33, True) for s in (1, -1)]
    rear = [Seat(s * 360, (2450, 600), 285, 480, .38, False) for s in (1, -1)]
    for seat in front + rear:
        shape(k, seat, 19 if seat.sport else 21)
        dress(k, seat)
    shape(k, Seat(0, (2460, 612), 130, 440, .38, False), 24)
    for s in (1, -1):
        buckle(k, 1545, s * 152, 612)
        buckle(k, 2395, s * 82, 668)
        belt(k, (1742, s * 712, 1130), (1655, s * 672, 520), s)
        belt(k, (2700, s * 700, 1120), (2520, s * 660, 640), s)
