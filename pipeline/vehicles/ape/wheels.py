"""Three wheels 100/90-10 with hub caps. Local axes: y = outwards, wheel centre in the origin."""
import numpy as np

import geo
import skin
from cab import logo
from geo import sdf
from kit import arr, circle, grid, letters, rod, slab, soft, turned
from skin import step

TAU = 2 * np.pi
R0 = 217.0
# half cross-section at the bottom of the tread grooves: axial, radius
HALF = arr([(0, 211), (14, 210.7), (27, 208.4), (37, 203.5), (43.5, 196), (47, 187), (48.6, 177), (48.8, 167), (47.4, 156), (44.4, 146), (40.5, 139), (37.5, 134.5)])
_l = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(HALF, axis=0).T))])
_a = skin.pchip(list(zip(np.concatenate([-_l[:0:-1], _l]), np.concatenate([-HALF[:0:-1, 0], HALF[:, 0]]))))
_r = skin.pchip(list(zip(np.concatenate([-_l[:0:-1], _l]), np.concatenate([HALF[:0:-1, 1], HALF[:, 1]]))))
CIRC = TAU * R0


def T(q, h):
    """Tyre surface: q = (length along the circumference, arc length across), h = height above it."""
    q = arr(q)
    h = np.broadcast_to(np.asarray(h, float).reshape(-1), (len(q),))
    v = q[:, 1]
    a, r = _a(v), _r(v)
    da, dr = _a(v + .5) - _a(v - .5), _r(v + .5) - _r(v - .5)
    k = np.hypot(da, dr)
    r, a = r + h * da / k, a - h * dr / k
    t = q[:, 0] / R0
    return np.stack([r * np.cos(t), a, r * np.sin(t)], 1)


def tyre(add, solid, rear, n=36):
    v = np.unique(np.concatenate([np.linspace(-_l[-1], _l[-1], 25), [-60, 60]]))
    k = 72
    e = .5
    q = np.stack(np.meshgrid(np.arange(k) * CIRC / k, v, indexing='ij'), -1)
    ridge = lambda v: sum(.9 * np.exp(-((np.abs(v) - c) / .9) ** 2) for c in (_l[-1] - 8, _l[-1] - 13, _l[-1] - 40))
    vv = np.unique(np.concatenate([v] + [s * (_l[-1] - c) + arr([-1.5, 0, 1.5]) for s in (-1, 1) for c in (8, 13, 40)]))
    vv = vv[np.abs(vv) <= _l[-1]]
    q = np.stack(np.meshgrid(np.arange(k) * CIRC / k, vv, indexing='ij'), -1)
    P = T(q.reshape(-1, 2), ridge(q[..., 1].ravel())).reshape(k, len(vv), 3)
    solid(grid(P, True, False), 'Rubber', angle=40)
    H = 6.0
    p = CIRC / n
    top = lambda v: np.interp(np.abs(v), [0, 30, 46, 58, 66], [H, H, 4.4, 2.4, .8])

    def S(q, h):
        h = np.broadcast_to(np.asarray(h, float).reshape(-1), (len(q),))
        return T(q, np.where(h < 0, h, h / H * top(arr(q)[:, 1])))
    if rear:
        hexa = arr([(-.47, 0), (-.30, -.40), (.30, -.40), (.47, 0), (.30, .40), (-.30, .40)]) * [p, 27.5]
        for i in range(n):
            for row, off in ((0, 0), (23.6, .5), (-23.6, .5)):
                c = arr([(i + off) * p, row])
                solid(slab(geo.resample(hexa, 13) + c, S, -1, H, bevel=.8, seg=1, back=False), 'Rubber', closed=False)
                for a in (90, 210, 330):
                    a = np.radians(a)
                    d = arr([np.cos(a), np.sin(a)])
                    w = arr([-d[1], d[0]]) * .55
                    solid(slab(arr([c + d * .5 + w, c + d * .5 - w, c + d * 7 - w, c + d * 7 + w]), S, H, H + .12, back=False), 'Liner', closed=False)
            for s in (1, -1):
                o = arr([(-.45, 37.5), (-.30, 33), (.30, 33), (.45, 37.5), (.46, 66), (-.46, 66)]) * [p, 1] * [1, s] + [i * p, 0]
                o = o if s > 0 else o[::-1]
                solid(slab(geo.resample(o, 13), S, -1, H, bevel=.8, seg=1, back=False), 'Rubber', closed=False)
                c = arr([i * p, s * 46])
                for a in (90, 210, 330):
                    a = np.radians(a) * s
                    d = arr([np.cos(a), np.sin(a)])
                    w = arr([-d[1], d[0]]) * .55
                    solid(slab(arr([c + d * .5 + w, c + d * .5 - w, c + d * 6 - w, c + d * 6 + w]), S, H, H + .12, back=False), 'Liner', closed=False)
    else:
        m = n * 6
        u = np.arange(m) * CIRC / m
        zig = lambda ph: np.interp((u / p + ph) % 1, [0, .1667, .5, .6667, 1], [-3.2, -3.2, 3.2, 3.2, -3.2])
        for s in (1, -1):
            ph = 0 if s > 0 else .5
            for lo, hi in ((np.full(m, 1.7), 20 + zig(ph)), (25 + zig(ph), np.full(m, 66))):
                ks = np.concatenate([[0, 0], np.linspace(0, 1, 5), [1, 1]])
                hs = np.concatenate([[-1, H - .7], np.full(5, H), [H - .7, -1]])
                rows = []
                for j, (a, h) in enumerate(zip(ks, hs)):
                    x = lo + (hi - lo) * a
                    if 2 <= j <= 6:
                        x = np.clip(x, lo + .7, hi - .7)
                    rows.append(S(np.stack([u, s * x], 1), h))
                solid(grid(np.stack(rows, 1), True, False), 'Rubber', angle=35, closed=True)
            for i in range(n):
                for v0, v1, off in ((33, 50, .1), (33, 50, .6), (6, 12, .35), (14, 18, .8)):
                    a = (i + off + ph) * p
                    o = arr([(a - 1, s * v0), (a + 1, s * v0), (a + 2.8, s * v1), (a + .8, s * v1)])
                    solid(slab(o if s > 0 else o[::-1], S, H, H + .12, back=False), 'Liner', closed=False)
    # lettering on both walls
    for s in ((1,) if OUT[2] else (1, -1)):
        for text, at, h in (('100/90-10  56J', .0, 9), ('TUBELESS', np.pi, 6), ('REINFORCED', np.pi * .5, 5), ('MADE IN EU', np.pi * 1.5, 5)):
            def W(q, h, at=at, s=s):
                v = _l[-1] - 27 + q[:, 1]
                return T(np.stack([(-q[:, 0] * s / 157 + at) * R0, s * v], 1), h)
            letters(OUT[0], text, W, h, -.3, .7, 'Rubber', OUT[1], spacing=1.12)


OUT = [None, None, False]

PROF = skin.pchip([(-1, 60), (0, 60), (20, 59.7), (38, 58.4), (46, 56.2), (50.5, 52.5), (53, 49), (55, 49.2), (58, 51), (63, 52.8), (72, 53.2), (100, 51.4), (102.2, 51.0), (103, 49.7), (103.8, 50.2),
                   (111, 47.6), (118, 43.5), (124, 41.5), (128, 44.4), (134, 46.2), (140, 44.8), (144.5, 41), (147, 36.5)])


def hubcap(out, group, put):
    ang = np.pi / 2 + np.arange(5) * TAU / 5

    def turn(q, a):
        d, w = arr([np.cos(a), np.sin(a)]), arr([-np.sin(a), np.cos(a)])
        return arr(q)[:, :1] * d + arr(q)[:, 1:] * w
    win = [geo.smooth(turn([(118, -23), (137.5, -18), (137.5, 18), (118, 23)], a), 2.5, 3) for a in ang]
    frame = [turn([(103, -37), (145, -26), (145, 26), (103, 37)], a) for a in ang]
    slits = []
    for a in ang:
        t = np.linspace(np.radians(19.5), np.radians(52.5), 16) + a
        slits.append(np.concatenate([np.stack([123.4 * np.cos(t), 123.4 * np.sin(t)], 1), np.stack([118.6 * np.cos(t), 118.6 * np.sin(t)], 1)[::-1]]))
    dashes = []
    for i in range(18):
        t = np.linspace(-.09, .09, 4) + i * TAU / 18
        dashes.append(np.concatenate([np.stack([54.3 * np.cos(t), 54.3 * np.sin(t)], 1), np.stack([52.4 * np.cos(t), 52.4 * np.sin(t)], 1)[::-1]]))

    def H(q):
        r = np.hypot(*q.T)
        h = PROF(r)
        return h
    v, t, _ = geo.triangulate(circle(0, 0, 147, 120), win + slits + dashes, grid=13)
    m = geo.Mesh(np.c_[v, np.zeros(len(v))], t)
    for r in (20, 38, 46, 50.5, 56, 58, 63, 72, 98, 101, 102, 103, 104, 107, 111, 115, 127.5, 131, 135, 140, 144):
        m.split(lambda p: np.hypot(p[:, 0], p[:, 1]) - r, .5)
    p2 = m.p[:, :2]
    P = lambda q, h: put(np.stack([q[:, 0], h, q[:, 1]], 1))
    e = .4
    g = np.stack([(H(p2 + [e, 0]) - H(p2 - [e, 0])) / 2 / e, (H(p2 + [0, e]) - H(p2 - [0, e])) / 2 / e], 1)
    n = np.stack([-g[:, 0], np.ones(len(g)), -g[:, 1]], 1)
    n /= np.linalg.norm(n, axis=1)[:, None]
    out.add(P(p2, H(p2)), m.t, put(n, True), 'Rim', group)
    # raised frames around the windows
    def F(q, h):
        r = np.hypot(*q.T)
        h = np.broadcast_to(np.reshape(h, -1), r.shape)
        return P(q, np.where(h < 0, PROF(r) - 6, 50 - np.maximum(r - 104, 0) * .11 + h))
    for o, w in zip(frame, win):
        o = geo.smooth(o, 3, 3)
        o = o if geo.area(o) > 0 else o[::-1]
        pt = slab(geo.resample(o, 6), F, -1, 2.6, [geo.resample(w, 6)], bevel=2.2, seg=3, gridsize=12, back=False)
        out.solid(pt, 'Rim', group, angle=50, closed=False)
    # cut edges
    for o in win + slits + dashes + [circle(0, 0, 147, 120)[::-1]]:
        o = o if geo.area(o) > 0 else o[::-1]
        if len(o) > 100:
            o = o[::-1]
        A = np.stack([P(o, H(o)), P(o, H(o) - (6 if len(o) < 40 else 3))], 1)
        pt = grid(A, True, False)
        q, tt = pt
        fn = np.cross(q[tt[0, 1]] - q[tt[0, 0]], q[tt[0, 2]] - q[tt[0, 0]])
        inw = put(np.r_[o.mean(0) - o[0], 0][[0, 2, 1]][None], True)[0] * (1 if len(o) < 100 else -1)
        out.solid((q, tt if fn @ inw > 0 else tt[:, ::-1]), 'Rim', group, closed=False, angle=40)
    # Piaggio hexagon on the centre
    S = lambda q, h: put(np.stack([-q[:, 0], PROF(np.hypot(*arr(q).T)) + np.reshape(h, -1), q[:, 1]], 1))
    hx = circle(0, 0, 25, 6, np.pi / 2)
    out.solid(slab(geo.resample(hx, 7), S, -.5, 1.0, [geo.resample(geo.inset(hx, 2.4), 7)], bevel=.4, seg=1), 'Rim', group)
    logo(out, lambda q, h: S(arr(q) * 18, h), 1.0, 'Rim', group)


def wheel(out, group, centre, side, rear=True, cap=True, axis=None, spare=False):
    """side +1: outside points to +y (left)."""
    if axis is None:
        M = np.diag([1., 1, 1]) if side > 0 else np.diag([-1., -1, 1])
    else:
        M = arr(axis)
    c = arr(centre)
    put = lambda p, vec=False: p @ M.T + (0 if vec else c)

    class Local:
        def solid(self, pt, mat, group=group, both=False, angle=32, closed=True):
            out.solid((put(pt[0]), pt[1]), mat, group, both, angle, closed)

        def add(self, p, t, n, mat):
            out.add(put(p), t, put(n, True), mat, group)
    L = Local()
    OUT[:] = [L, group, spare]
    tyre(L.add, L.solid, rear)
    # split steel rim: outside and inside shell
    Y = (0, 1, 0)
    lat = lambda prof, mat, n=72: L.add(*turned(prof, (0, 0, 0), Y, n), mat)
    lat([(100, 6), (108, 8), (118, 22), (122, 30), (126, 33.5), (134, 35), (140, 37.5), (142.5, 40), (142, 42), (139, 42.4), (134, 39)], 'RimSteel')
    lat([(100, -9), (106, -10), (116, -20), (121, -30), (125, -34.5), (133, -35.5), (139, -37.5), (142.5, -40), (142, -42), (139, -42.6), (133, -39)][::-1], 'RimSteel')
    lat([(133, 39), (124, 36), (120, 31.5), (115, 23.5), (105, 9.5), (99, 8), (92, 3), (30, 3)], 'RimSteel')
    lat([(30, -4), (92, -4), (99, -11), (105, -12), (115, -22), (120, -32), (124, -37), (133, -39)], 'RimSteel')
    for i in range(5):
        a = i * TAU / 5 + .63
        for r, s in ((64, 1), (92, -1)):
            at = arr([r * np.cos(a), 3 * s, r * np.sin(a)])
            L.add(*turned([(9, 0), (9, 2), (7.6, 2), (7.6, 9), (6.5, 10), (0, 10)], at, (0, s, 0), 6 if r else 12, 20), 'Zinc')
    if not spare:
        # brake drum with cooling ribs and hub, both turn with the wheel
        lat([(0, -61), (17, -61), (18, -60), (18, -44), (60, -44), (88, -43.5), (91, -42), (92.5, -38), (92.5, -30), (90, -28), (92.5, -26), (92.5, -20), (90, -18), (92.5, -16), (92.5, -9), (88, -5), (60, -4)], 'Frame', 56)
        lat([(40, 3), (40, 14), (34, 20), (22, 22), (22, 30), (0, 31)], 'Zinc', 32)
    # valve
    a = np.pi / 2 + .1
    L.add(*rod((119 * np.cos(a), 24, 119 * np.sin(a)), (110 * np.cos(a), 40, 110 * np.sin(a)), 4, 10), 'Rubber')
    if cap:
        hubcap(out, group, put)


FRONT, REAR = (1065.0, -10.0, 217.0), (-525.0, 550.0, 217.0)


def build(out):
    out.frame = 'road'
    wheel(out, 'WheelF', FRONT, -1, rear=False)
    wheel(out, 'WheelRL', REAR, 1)
    wheel(out, 'WheelRR', (REAR[0], -REAR[1], REAR[2]), -1)
    out.wheels = {'WheelF': FRONT, 'WheelRL': REAR, 'WheelRR': (REAR[0], -REAR[1], REAR[2]), 'Steer': (1115 - .3125 * 217, 0, 217), 'Handlebar': (823.6, 0, 932.6)}
