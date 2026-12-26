"""Cuts the body surface into wings, doors, bonnet, tailgate and openings; every moving part is a closed solid."""
import numpy as np

import geo
import outlines as O
import skin
from geo import Mesh, sdf, line, side_of
from measure import MID, SPARE

GAP = 2.1                       # half width of a panel gap
INNER = 46                      # thickness of the walls between outside and cabin
THICK = 38                      # thickness of doors and tailgate


def side(p):
    return np.stack([p[:, 0], p[:, 2]], 1)


def front(p):
    return np.stack([np.abs(p[:, 1]), p[:, 2]], 1)


def across(p):
    """Seen along the car without folding left on right."""
    return p[:, 1:].copy()


def top(p):
    return np.stack([p[:, 0], np.abs(p[:, 1])], 1)


def limit(s, *conditions):
    """Restrict a region to where all conditions (negative = allowed) hold."""
    for c in conditions:
        s = np.maximum(s, c)
    return s


# ---- regions of the outer skin, negative inside
def r_arches(p):
    return limit(np.minimum(sdf(O.ARCH_FRONT, side(p)), sdf(O.ARCH_REAR, side(p))), 420 - np.abs(p[:, 1]))


def r_door(p):
    return limit(sdf(O.DOOR, side(p)), 400 - np.abs(p[:, 1]))


def r_quarter(p):
    return limit(sdf(O.QUARTER_PRESS, side(p)), 400 - np.abs(p[:, 1]))


def r_windscreen(p):
    return limit(sdf(O.WINDSCREEN, across(p)) + 6, p[:, 0] - 1000, 560 - p[:, 0])


def r_boot(p):
    return limit(sdf(O.BOOT, across(p)), 2440 - p[:, 0])


def r_face(p):
    return limit(sdf(O.FACE, across(p)), p[:, 0] + 380)


def r_valance(p):
    return limit(sdf([(-245, 560), (-205, 614), (205, 614), (245, 560)], across(p)), p[:, 0] + 380)


def r_bay(p):
    """Opening under the bonnet."""
    return limit(np.maximum(np.abs(p[:, 1]) - 548 + .10 * np.maximum(-p[:, 0], 0), np.maximum(p[:, 0] - 372, -372 - p[:, 0])), 800 - p[:, 2])


def r_under(p):
    """Front part of the flat underside: open towards the axle."""
    return limit(np.where(p[:, 2] < 625, -1., 1.) * 20, p[:, 0] - 440, np.abs(p[:, 1]) - 640, 599.5 * 0 - 400 - p[:, 0])


def r_gutter(p):
    """Gap behind the bonnet: cut out in full width so that both edges are straight."""
    return limit(np.abs(p[:, 0] - 404.5) - 8.5, 903 - p[:, 2])


REGIONS = (('gutter', r_gutter), ('arches', r_arches), ('door', r_door), ('quarter', r_quarter), ('windscreen', r_windscreen), ('boot', r_boot), ('face', r_face),
           ('valance', r_valance), ('bay', r_bay))


def fold(z, a=392, b=2660):
    x = np.linspace(a, b, 60)
    return np.stack([x, z + skin.rake(x)], 1)


# edges of the surface itself: the mesh follows them, so that they stay crisp
CREASES = [(fold(z), side, 'side') for z in (553, 558, 600, 607, 921, 929, 1024, 1028)]
_y = np.linspace(-700, 700, 30)
_s = np.abs(_y)
_c = np.full(30, 530.)
for _ in range(20):                                                             # foot of the windscreen panel
    _c = skin.ws(skin.cowl_top(_c, _s))
REAR_CREASES = [(np.stack([np.append(_c[15:], _c[-1]), np.append(_s[15:], 760)], 1), lambda p: np.where(p[:, 2:] > 1000, top(p), [[-900, 0]]), None)]
REAR_CREASES[0][0][0, 1] = -5
FOOT = REAR_CREASES[0][0]
for _q in (72, 80, 164, 172):                                                    # channels in the roof
    REAR_CREASES.append((np.array([(1030., _q), (2445., _q)]), lambda p: np.where(p[:, 2:] > 1450, top(p), [[-900, 0]]), 'top'))
for _q in (1035, 1055, 2425, 2440):
    REAR_CREASES.append((np.array([(float(_q), 68.), (float(_q), 176.)]), lambda p: np.where(p[:, 2:] > 1450, top(p), [[-900, 0]]), None))
REAR_CREASES += [(np.stack([_y, 0 * _y + z], 1), lambda p: np.where(p[:, :1] > 2580, p[:, 1:], [[0, -900]]), 'rear') for z in (949, 957)]


def lid_creases():
    x = np.linspace(-385, 420, 60)
    up = lambda p: np.where(p[:, 2:] > np.minimum(890, skin.SHUT(p[:, :1]) + 12), top(p), [[-900, 0]])
    lines = [(np.stack([x, skin.lid_step(x) + d], 1)[x > -330], up, 'top') for d in (-17, -6, 6, 17)]
    lines += [(np.stack([x, skin.LID_Y(x) - np.maximum(skin.lid_top(x, 0 * x + 640) - 1000, 0) * .06 - d], 1), up, 'top') for d in (13, 4)]
    lines += [(np.stack([x, skin.lid_top(x, skin.LID_Y(x)) - d], 1), lambda p: np.where(p[:, 1:2] > 540, side(p), [[-900, 0]]), 'side') for d in (4, 13)]
    return lines


def shut_edge(p):
    """Zero on the middle of the round edge between the walls and the top of the wings, -5 and 5 where it starts."""
    y = np.abs(p[:, 1])
    d = skin.walls(p[:, 0], y, p[:, 2]) - (p[:, 2] - skin.SHUT(p[:, 0]))
    return np.where(p[:, 0] < 394, d, np.abs(d) + 9)


def apron_edge(p):
    """The same for the lower edge of the front panel."""
    d = skin.walls(p[:, 0], np.abs(p[:, 1]), p[:, 2]) - (skin.FLOOR(p[:, 0]) - p[:, 2])
    return np.where(p[:, 0] < -255, d, np.abs(d) + 9)


def shut_creases():
    """Three lines along each round edge: both ends and the middle."""
    return [(None, lambda p, g=g, d=d: g(p) - d, None) for g in (shut_edge, apron_edge) for d in (-4.9, 0, 4.9)]


def coarse(m, cell=26, f=skin.field):
    """Fewer triangles for the back of a panel, which is hardly seen: inner points move together, the border stays."""
    n = skin.normals(m.p, f)
    free = np.ones(len(m.p), bool)
    free[m.border().ravel()] = False
    i = np.nonzero(free)[0]
    key = np.column_stack([np.floor(m.p[i] / cell), np.round(n[i] * 2)])
    _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
    ids = np.arange(len(m.p))
    ids[i] = i[first][inv.reshape(-1)]
    t = ids[m.t]
    r = Mesh(m.p.copy(), t)
    return r.take((t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 2] != t[:, 0]))


def snap(m, creases, f, reach=1.9):
    """Points that lie almost on a crease move onto it, so that the cut leaves no slivers."""
    for poly, view, name in creases:
        if poly is None:                                                       # line given as a function of the point
            d = view(m.p)
            i = np.nonzero((np.abs(d) < 1.3) & (np.abs(d) > 1e-4) & (np.abs(m.p[:, 1]) > 1))[0]
            q = m.p[i].copy()
            for _ in range(3):
                g = np.stack([view(q + e) - view(q - e) for e in np.eye(3) * .02], 1) / .04
                q = q - g * (view(q) / np.maximum((g * g).sum(1), 1e-6))[:, None]
                q = skin.project(q, steps=2, f=f)
            ok = np.linalg.norm(q - m.p[i], axis=1) < 4
            m.p[i[ok]] = q[ok]
        if name is None:
            continue
        uv = view(m.p)
        d = side_of(poly, uv)
        i = np.nonzero((np.abs(d) < reach) & (np.abs(d) > 1e-4))[0]
        if not len(i):
            continue
        g = np.stack([side_of(poly, uv[i] + e) - side_of(poly, uv[i] - e) for e in ([.02, 0], [0, .02])], 1) / .04
        q = uv[i] - d[i, None] * g
        s = geo.drop(name, q, f=f)
        ok = np.linalg.norm(s - m.p[i], axis=1) < 6
        ok &= np.abs(m.p[i][:, 1]) > 1
        m.p[i[ok]] = s[ok]


def base(f, cell, regions, creases=(), lo=(-500, 0, 470), fine=9., bend_at=14, near_at=30):
    """Left half of a surface, fine where it bends and along every outline."""
    p, q = skin.body_mesh(cell, f, lo)
    m = Mesh(p, np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]))
    m = m.take(np.sign(m.p[m.t][:, :, 1]).sum(1) > -3)
    m = m.take(m.split(lambda p: -p[:, 1], 1e-6))
    m.p[np.abs(m.p[:, 1]) < 1e-3, 1] = 0

    def proj(q):
        flat = np.abs(q[:, 1]) < 1e-6
        r = skin.project(q, steps=3, f=f)
        r[flat, 1] = 0
        return r

    def bend(a, b, l):
        i = np.nonzero(l > fine)[0]
        na, nb = skin.normals(a[i], f), skin.normals(b[i], f)
        nm = skin.normals(skin.project((a[i] + b[i]) / 2, steps=2, f=f), f)
        c = np.minimum((na * nb).sum(1), 2 * np.minimum((na * nm).sum(1), (nb * nm).sum(1)) ** 2 - 1)
        hit = np.zeros(len(l), bool)
        hit[i] = c < np.cos(np.radians(np.where(l[i] > 12, bend_at, bend_at + 4)))
        return hit
    m.refine(bend, proj, 6)

    def near(a, b, l):
        i = np.nonzero(l > 5)[0]
        c = (a[i] + b[i]) / 2
        hit = np.zeros(len(l), bool)
        for r in regions:                                                     # finer where the outline turns
            s = r(c)
            k = np.abs(s) < l[i] * .55
            j = i[k]
            hit[j] |= (l[j] > near_at) | (np.abs(s[k] - (r(a[j]) + r(b[j])) / 2) > .3)
        return hit
    m.refine(near, proj, 5)
    m.relax(proj, 2)
    snap(m, creases, f)
    for poly, view, name in creases:
        line = view if poly is None else (lambda p: side_of(poly, view(p)))
        m.split(line, .05)
        d = line(m.p)                                          # the cut lies on chords: back to the surface
        i = np.nonzero((np.abs(d) < .06) & (np.abs(m.p[:, 1]) > 1e-3))[0]
        if len(i):
            s = proj(m.p[i]) if name is None else geo.drop(name, view(m.p[i]), f=f)
            ok = np.linalg.norm(s - m.p[i], axis=1) < 15
            m.p[i[ok]] = s[ok]
    if f is skin.field:                                       # sharp inner corner at the foot of the windscreen
        i = np.nonzero((m.p[:, 2] > 1000) & (np.abs(side_of(FOOT, top(m.p))) < .1) & (m.p[:, 1] < 640))[0]
        m.p[i, 2] = skin.cowl_top(m.p[i, 0], m.p[i, 1])
    return m


def winding(m, f):
    """+1 if the triangles run counter-clockwise seen from outside."""
    k = m.t[::max(1, len(m.t) // 400)]
    a, b, c = (m.p[k[:, i]] for i in range(3))
    return 1.0 if (np.cross(b - a, c - a) * skin.normals((a + b + c) / 3, f)).sum() > 0 else -1.0


def corner_normals(m, f, near=.5):
    """Normals per corner: a point on a fold gets one normal for every side of it. Returns points, triangles, normals."""
    n = skin.normals(m.p, f)
    c = m.p[m.t].mean(1)
    area = np.linalg.norm(np.cross(m.p[m.t[:, 1]] - m.p[m.t[:, 0]], m.p[m.t[:, 2]] - m.p[m.t[:, 0]]), axis=1) / 2
    P, T, N, k = [m.p], m.t.copy(), [n], len(m.p)
    round_ = (np.abs(shut_edge(m.p)) < 6) | (np.abs(apron_edge(m.p)) < 6) if f is skin.field else np.zeros(k, bool)      # round edges, no folds
    for i in range(3):
        a = m.p[m.t[:, i]]
        d = c - a
        l = np.linalg.norm(d, axis=1)
        h = 2 * area / np.maximum(l, 1e-9)                                  # slim triangles are probed further in
        q = skin.normals(a + d * np.clip(near / np.maximum(h, 1e-9), near / np.maximum(l, 1e-9), .5)[:, None], f, .03)
        j = np.nonzero(((q * n[m.t[:, i]]).sum(1) < .99) & ~round_[m.t[:, i]])[0]
        if len(j):
            key = np.column_stack([m.t[j, i], np.round(q[j] * 12)])
            u, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
            P.append(a[j][first])
            N.append(q[j][first])
            T[j, i] = k + inv.reshape(-1)
            k += len(u)
    return np.concatenate(P), T, np.concatenate(N)


def flange(m, depth, f=skin.field, skip=None, inward=None, sink=0.0, turned=None):
    """Turn the open borders of a skin piece inwards: points, triangles, normals. sink: the piece itself lies that deep."""
    e = m.border()
    a, b = m.p[e[:, 0]], m.p[e[:, 1]]
    keep = ~((np.abs(a[:, 1]) < 1e-3) & (np.abs(b[:, 1]) < 1e-3))
    if skip is not None:
        keep &= ~skip(a, b)
    e, a, b = e[keep], a[keep], b[keep]
    if inward is None:
        na, nb = skin.normals(a, f), skin.normals(b, f)
    else:
        na = nb = np.tile(-np.asarray(inward, float), (len(a), 1))
    p = np.concatenate([a - na * sink, b - nb * sink, b - nb * depth, a - na * depth])
    n = len(a)
    i = np.arange(n)
    out = np.cross(b - a, na + nb) * (winding(m, f) if turned is None else turned)
    out /= np.maximum(np.linalg.norm(out, axis=1), 1e-9)[:, None]
    ids = np.concatenate([e[:, 0], e[:, 1]])
    acc = np.zeros((len(m.p), 3))
    np.add.at(acc, ids, np.concatenate([out, out]))
    acc /= np.maximum(np.linalg.norm(acc, axis=1), 1e-9)[:, None]
    va = np.where((acc[e[:, 0]] * out).sum(1)[:, None] > .8, acc[e[:, 0]], out)
    vb = np.where((acc[e[:, 1]] * out).sum(1)[:, None] > .8, acc[e[:, 1]], out)
    t = np.concatenate([np.stack([i, i + 3 * n, i + 2 * n], 1), np.stack([i, i + 2 * n, i + n], 1)])
    return p, t, np.concatenate([va, vb, vb, va])


# origin of the parts that move or come off: hinge line, or the middle for the bumpers (design millimetres, left side)
PIVOT = {'DoorF': (575, 690, 820), 'Bonnet': (404, 0, 1062), 'Boot': (2618, -600, 1020), 'BumperF': (-480, 0, 495), 'BumperR': (2600, 0, 540)}


class Out:
    """Collects raw meshes: points in design millimetres, triangles, normals, material, mesh name.

    both: True = also mirrored, False = as it is, 'left' / 'right' = given on the left, used on one side only.
    The group DoorF... becomes DoorFL... and DoorFR...
    """
    def __init__(self):
        self.items = []

    def add(self, p, t, n, material, group='Body', both=True):
        if len(t):
            self.items.append((np.asarray(p, float), np.asarray(t, np.int64), n, material, group, both))

    def skin(self, m, material, group='Body', offset=0.0, both=True, f=skin.field, turn=False):
        if len(m.t):
            p, t, n = corner_normals(m, f)
            if offset:                                    # move along the averaged normal so that nothing tears
                k = len(m.p)
                v = np.concatenate([np.arange(k), np.zeros(len(p) - k, int)])
                v[t.ravel()] = m.t.ravel()
                p = p + skin.normals(m.p, f)[v] * offset
            self.add(p, t, -n if turn else n, material, group, both)


def panel(out, m, group, depth=THICK, mat='Paint', inside='Paint', f=skin.field, both=True, sink=0.0):
    """A closed sheet part: outside, edges and inside."""
    out.skin(m, mat, group, -sink, both, f)
    out.add(*flange(m, depth, f, sink=sink), mat, group, both)
    out.skin(coarse(m, 20, f), inside, group, -depth, both, f, turn=True)


def sharpen(m, r, f=skin.field, err=.25, least=4):
    """More points where an outline turns, before it is cut."""
    def test(a, b, l):
        s = r((a + b) / 2)
        return (l > least) & (np.abs(s) < l * .55) & (np.abs(s - (r(a) + r(b)) / 2) > err)
    m.refine(test, lambda q: skin.project(q, steps=3, f=f), 6)


def recess(out, m, inner, depth, group='Body', mat='Paint', both=True, f=skin.field):
    """Cut a pressed field out of m; its floor lies deeper, the wall leans. Returns the rest and the floor piece."""
    sharpen(m, inner, f)
    i = m.split(inner, .1)
    q = m.take(i)
    p, t, n = flange(q, 0.0, f, sink=depth)
    out.add(p, t, -n, mat, group, both)                     # the wall looks into the field
    return m.take(~i), q


def mirror(m):
    """Both halves of a piece that was cut at the middle."""
    k = len(m.p)
    r = Mesh(np.concatenate([m.p, m.p * [1, -1, 1]]), np.concatenate([m.t, m.t[:, ::-1] + k]))
    on = np.nonzero(np.abs(m.p[:, 1]) < 1e-3)[0]
    ids = np.arange(2 * k)
    ids[on + k] = on
    r.t = ids[r.t]
    return r.take(np.ones(len(r.t), bool))


def cut(out):
    m = base(skin.field, 44.0, [r for _, r in REGIONS], CREASES + REAR_CREASES + shut_creases())
    print('base', len(m.p), len(m.t), flush=True)
    pieces = {}
    for name, r in REGIONS:
        i = m.split(r)
        pieces[name] = m.take(i)
        m = m.take(~i)
    c = m.p[m.t].mean(1)
    under = m.split(lambda p: np.where(p[:, 0] < -255, apron_edge(p), p[:, 2] - skin.FLOOR(p[:, 0]) - 1.2), .1)
    c = m.p[m.t].mean(1)
    u = m.take(under)
    out.skin(u.take(u.p[u.t].mean(1)[:, 0] > 470), 'Under')
    m = m.take(~under)
    # the body skin: right half with fuel cap and cowl vents, left half without
    low = lambda a, b: (np.minimum(a[:, 2], b[:, 2]) < 505) | (np.minimum(a[:, 0], b[:, 0]) > 2400) & (np.minimum(a[:, 2], b[:, 2]) < 616)
    r = Mesh(m.p.copy(), m.t.copy())
    r = r.take(~r.split(lambda p: limit(np.hypot(p[:, 0] - O.FUEL[0], p[:, 2] - O.FUEL[1]) - O.FUEL[2], 400 - np.abs(p[:, 1])), .1))
    vent = [(476, 146), (549, 146), (549, 412), (476, 412)]
    r.refine(lambda a, b, l: (l > 7) & (limit(sdf(vent, top((a + b) / 2)), 1000 - (a + b)[:, 2] / 2) < l * .5), None, 6)
    for y, a, b in O.COWL_VENT:
        slot = O.rounded([(a, -y - 3, 2.9), (b, -y - 3, 2.9), (b, -y + 3, 2.9), (a, -y + 3, 2.9)])
        near = lambda p: limit(sdf(slot, top(p), 40), 1000 - p[:, 2], p[:, 2] - 1100)
        r = r.take(~r.split(near, .02))
    for q, s in ((m, 'left'), (r, 'right')):
        for a, b, w in O.BONNET_SLOTS:                                      # in the side of the bonnet, see lid()
            pass
        q = seams(out, q, s)
        out.skin(q, 'Paint', both=s)
        rim = lambda a, b: np.abs(r_bay((a + b) / 2)) < 4                     # the rim under the bonnet is only folded over
        out.add(*flange(q, INNER, skip=lambda a, b: low(a, b) | rim(a, b)), 'Paint', both=s)
        out.add(*flange(q, 11, skip=lambda a, b: ~rim(a, b)), 'Paint', both=s)
        c = q.p[q.t].mean(1)                                               # inside of the wings and of the tail
        out.skin(coarse(q.take((c[:, 0] < 600) & (c[:, 2] < 1000) | (c[:, 2] < 620))), 'Under', offset=-7, both=s, turn=True)
    y = np.linspace(-655, 655, 24)                                            # gutter under the gap behind the bonnet
    out.add(*grid(np.array([[(x, k, z) for k in y] for x, z in ((393, 935), (395, 900), (414, 900), (416, 935))]), out=lambda p: np.array([0, 0, 1.])), 'Paint', both=False)
    doors(out, pieces['door'])
    quarter(out, pieces['quarter'])
    boot(out, pieces['boot'])
    lid(out)
    inside(out)
    windscreen(out, pieces['windscreen'])
    return pieces


def seams(out, m, s):
    """Welded joints that show as fine grooves: wing to scuttle, scuttle side, wing to front panel."""
    lines = [(np.array([(557, 1200), (557, 930), (557, 560)]), side, lambda p: limit(p[:, 2] - 1034, 400 - np.abs(p[:, 1]))),
             (np.array([(-600, 638), (900, 638)]), top, lambda p: limit(405 - p[:, 0], p[:, 0] - 640, 1000 - p[:, 2]))]
    for poly, view, where in lines:
        i = m.split(lambda p: limit(line(poly, view(p)) - 1.1, where(p)), .05)
        g = m.take(i)
        m = m.take(~i)
        out.skin(g, 'Liner', offset=-3.5, both=s)
    return m


def grow(poly, d):
    return lambda p: sdf(poly, side(p)) - d


def doors(out, m):
    m = m.take(m.split(lambda p: limit(sdf(O.DOOR, side(p)) + 2 * GAP, 400 - np.abs(p[:, 1]))))
    m, q = recess(out, m, grow(O.DOOR_PRESS, 0), 7, 'DoorF')
    sharpen(q, grow(O.DOOR_GLASS, 4))
    hole = q.split(grow(O.DOOR_GLASS, 4))
    q = q.take(~hole)
    m, h = recess(out, m, grow(O.HANDLE_DISH, 0), 16, 'DoorF')
    # outside with fields for window and handle, one closed solid
    out.skin(m, 'Paint', 'DoorF')
    out.skin(q, 'Paint', 'DoorF', -7)
    out.skin(h, 'Paint', 'DoorF', -16)
    ring = lambda a, b: (sdf(O.DOOR, side((a + b) / 2)) < -2 * GAP - 1.5)
    out.add(*flange(m, THICK, skip=ring), 'Paint', 'DoorF')
    out.add(*flange(q, THICK, sink=7, skip=lambda a, b: sdf(O.DOOR_PRESS, side((a + b) / 2)) > -2), 'Paint', 'DoorF')
    for z in (m, q, h):
        out.skin(coarse(z, 20), 'Paint', 'DoorF', -THICK, turn=True)


def pane(out, poly, view, group, sink, mat='Glass', f=skin.field, cell=60, both=True, thick=4):
    """Glass with thickness, following the body at a depth."""
    out.add(*geo.plate(geo.resample(poly, 40), geo.on_skin(view, f, square=True), offset=-sink, depth=thick, grid=cell), mat, group, both)


def band(a, b, view, h0, h1, f=skin.field, square=True, crown=3.0, step=16):
    """Rubber section between two outlines with equal corners: outer edge at height h0, inner at h1."""
    a, b = geo.resample(a, step), None if b is None else b
    k = geo.arr(b)
    # nearest partner on the inner outline
    q = geo.resample(k, 3)
    j = np.array([np.argmin(((q - x) ** 2).sum(1)) for x in a])
    b = q[j]
    prof = [(0, h0 - 9), (.06, h0 - 1), (.3, h0 + crown), (.6, (h0 + h1) / 2 + crown), (.94, h1), (1, h1 - 7), (.8, h1 - 16), (.2, h0 - 18), (0, h0 - 9)]
    s = geo.on_skin(view, f, square=square)
    P = []
    for t, h in prof:
        p, _, ax = s(a * (1 - t) + b * t)
        P.append(p + ax * h)
    return grid(np.stack(P), wrap=True)


def grid(P, wrap=False, out=None):
    """Surface through rows of points: points, triangles, normals (side chosen by out(points) or by the rows' order)."""
    m, n = P.shape[:2]
    i, j = np.meshgrid(np.arange(m - 1), np.arange(n if wrap else n - 1), indexing='ij')
    i, j = i.ravel(), j.ravel()
    q = lambda a, b: a * n + b % n
    t = np.concatenate([np.stack([q(i, j), q(i + 1, j), q(i + 1, j + 1)], 1), np.stack([q(i, j), q(i + 1, j + 1), q(i, j + 1)], 1)])
    p = P.reshape(-1, 3)
    nn = geo.mesh_normals(p, t)
    if out is not None:
        d = (nn * out(p)).sum(1).sum()
        nn = -nn if d < 0 else nn
    return p, t, nn


def quarter(out, m):
    """Fixed side window behind the door: pressed field, rubber, glass."""
    p, t, n = flange(m, 0, sink=8)
    out.add(p, t, -n, 'Paint')
    q = m.take(~m.split(grow(O.QUARTER_SEAL, -6)))
    out.skin(q, 'Paint', offset=-8)
    out.add(*flange(q, INNER, sink=8, skip=lambda a, b: sdf(O.QUARTER_PRESS, side((a + b) / 2)) > -3), 'Paint')
    p, t, n = band(O.QUARTER_SEAL, O.QUARTER_GLASS, 'side', -6, -8)
    out.add(p, t, face_out(n, p), 'Rubber')
    pane(out, geo.inset(O.QUARTER_GLASS, -5), 'side', 'Glass', 13)
    for x, z in O.QUARTER_SCREWS:
        out.add(*knob('side', (x, z), 11, 8, -13), 'Plastic')


def face_out(n, p, f=skin.field):
    g = skin.normals(p, f)
    return n if (n * g).sum() > 0 else -n


def knob(view, at, r, h, base=0.0, bevel=2.5, n=20, f=skin.field, lo=None, hi=None):
    """Round button on the skin."""
    return geo.plate(geo.superellipse(*at, r, r, n), geo.on_skin(view, f, lo, hi, square=True), offset=base + h, depth=h + 4, bevel=bevel)


def windscreen(out, m):
    p, t, n = flange(m, INNER, sink=0)
    out.add(p, t, -n, 'Paint')                                                # walls of the opening look inwards
    p, t, n = band(O.WINDSCREEN, O.WINDSCREEN_CLEAR, 'front', 5, 1, f=skin.cabin)
    out.add(p, t, face_out(n, p), 'Rubber', both=False)
    pane(out, geo.inset(O.WINDSCREEN_CLEAR, -8), 'front', 'Glass', 6, f=skin.cabin, both=False)


def boot(out, m):
    """Side-hinged rear door with window, pressed panel and handle recess; not symmetrical."""
    m = m.take(m.split(lambda p: limit(sdf(O.BOOT, across(p)) + 2 * GAP, 2440 - p[:, 0])))
    m = mirror(m)
    g = 'Boot'
    ac = lambda poly, d=0.0: (lambda p: sdf(poly, across(p)) - d)
    m, w = recess(out, m, ac(O.REAR_PRESS), 7, g, both=False)
    sharpen(w, ac(O.REAR_SEAL, -6))
    hole = w.split(ac(O.REAR_SEAL, -6))
    w = w.take(~hole)
    m, b = recess(out, m, ac(O.BOOT_PANEL), 7, g, both=False)
    m, h = recess(out, m, ac(O.BOOT_DISH), 18, g, both=False)
    floors = [(m, 0), (w, 7), (b, 7), (h, 18)]
    for poly in O.BOOT_HINGE_DISH:                                            # pressed round the hinges, open to the edge of the door
        m, q = recess(out, m, ac(poly), 9, g, both=False)
        floors[0] = (m, 0)
        floors.append((q, 9))
        out.add(*flange(q, THICK, sink=9, skip=lambda a, b: sdf(O.BOOT, across((a + b) / 2)) < -2 * GAP - 1.5), 'Paint', g, False)
    for z, d in floors:
        out.skin(z, 'Paint', g, -d, False)
        out.skin(coarse(z, 20), 'Paint', g, -THICK, False, turn=True)
    out.add(*flange(m, THICK, skip=lambda a, b: sdf(O.BOOT, across((a + b) / 2)) < -2 * GAP - 1.5), 'Paint', g, False)
    out.add(*flange(w, THICK, sink=7, skip=lambda a, b: sdf(O.REAR_PRESS, across((a + b) / 2)) > -2), 'Paint', g, False)
    p, t, n = band(O.REAR_SEAL, O.REAR_GLASS, 'rear', -4, -6)
    out.add(p, t, face_out(n, p), 'Rubber', g, False)
    pane(out, geo.inset(O.REAR_GLASS, -8), 'rear', 'BootGlass', 11, both=False)
    z = np.linspace(1185, 1480, 12)                                           # heating wires
    for h in z:
        w = np.interp(h, [1167, 1500], [452, 420])
        q = geo.on_skin('rear', square=True)(np.stack([np.linspace(-w, w, 9), np.full(9, h)], 1))
        out.add(*geo.tube(q[0] - q[1] * 16, .7, 4), 'HeatWire', 'BootGlass', False)


def lid_cut(p):
    """Air slot between bonnet and front panel."""
    return limit(sdf([(-345, 820), (-322, 898), (322, 898), (345, 820)], across(p)), p[:, 0] + 330)


def lid(out):
    f = skin.lid
    m = base(f, 40.0, [lid_cut], lid_creases(), lo=(-440, 0, 840), bend_at=12, fine=11)
    m = m.take(~m.split(lid_cut))
    m = m.take(m.split(lambda p: np.maximum(skin.SHUT(p[:, 0]) + 4 - p[:, 2], p[:, 0] - 402), .05))
    n = skin.normals(m.p[m.t].mean(1), f)
    m = m.take(n[:, 2] > -.6)
    for a, b, w in O.BONNET_SLOTS:
        a, b = np.array(a), np.array(b)
        h = w / 2
        slot = O.rounded([(a[0], a[1] - h, h * .97), (b[0], b[1] - h, h * .97), (b[0], b[1] + h, h * .97), (a[0], a[1] + h, h * .97)])
        m.refine(lambda a, b, l: (l > 2.6) & (limit(sdf(slot, side((a + b) / 2), 60), 500 - np.abs(a[:, 1])) < l * .5), None, 9)
        i = m.split(lambda p: limit(sdf(slot, side(p), 60), 500 - np.abs(p[:, 1])), .05)
        q = m.take(i)
        m = m.take(~i)
        out.skin(q, 'Liner', 'Bonnet', -13, f=f)
    panel(out, m, 'Bonnet', 14, f=f)


def inner_field(xa, y, z):
    """Walls, roof and floor as seen from the seats."""
    y = np.abs(y)
    f = np.minimum(np.maximum(skin.tub(xa, y, z), 1e-9 * z), 1e9)
    f = np.minimum(skin.tub(xa, y, z), skin.cabin(xa, y, z)) + INNER
    return np.maximum(np.maximum(f, 512 - z), 505 - xa)


def inside(out):
    """Inner skin: a step behind the doors and the tailgate, headlining, floor."""
    door = lambda p: limit(sdf(O.DOOR, side(p)) + 20, 380 - np.abs(p[:, 1]))
    quart = lambda p: limit(sdf(O.QUARTER_SEAL, side(p)) + 6, 380 - np.abs(p[:, 1]))
    screen = lambda p: limit(sdf(O.WINDSCREEN, across(p)) + 6, p[:, 0] - 1050, 500 - p[:, 0], 1100 - p[:, 2])
    back = lambda p: limit(sdf(O.BOOT, across(p)) + 20, 2400 - p[:, 0])
    def house(p):
        """Open where the wheel arch stands; behind its lower end the wall stays, clear of the tyre."""
        x, z = p[:, 0] - skin.WHEELBASE, p[:, 2] - skin.AXLE_Z
        return limit(np.hypot(x, z) - np.where(z > .95 * x, 438, 372), 380 - np.abs(p[:, 1]))
    # the cuts of the inner skin lie straight behind those of the outer one
    def deep(r, lean, z0, x=0.0):
        return lambda p: r(p + np.stack([np.full(len(p), x), 0 * p[:, 1], INNER * lean * np.clip((p[:, 2] - z0) / 20, 0, 1)], 1))
    door, quart, back = deep(door, .196, 1100), deep(quart, .196, 1100), deep(back, .143, 1040)
    screen = deep(screen, .527, 0)
    m = base(inner_field, 60.0, [door, quart, screen, back, house], bend_at=20, fine=22, near_at=50)
    for r in (door, quart, screen, back, house):
        m = m.take(~m.split(r))
    for h in (1512, 1100):
        m.split(lambda p: p[:, 2] - h, .05)
    c = m.p[m.t].mean(1)
    n = skin.normals(c, inner_field)
    roof = c[:, 2] > 1512
    floor = n[:, 2] < -.6
    low = c[:, 2] < 1100
    for mask, mat in ((roof, 'Headliner'), (floor, 'Carpet'), (~roof & ~floor & low, 'Interior'), (~roof & ~floor & ~low, 'Paint')):
        out.skin(m.take(mask), mat, 'Interior' if mat != 'Paint' else 'Body', f=inner_field, turn=True)
    back = m.take((c[:, 0] > 2150) & (c[:, 2] < 660) & (np.abs(c[:, 1]) > 560) & ~floor)     # the wall is also seen from the wheel
    out.skin(back, 'Under', offset=3, f=inner_field)
    # the step itself, seen through the gap
    s = geo.on_skin('side', square=True)
    ring = geo.resample(O.DOOR, 30)
    out.add(*geo.plate(geo.inset(ring, -4), s, [geo.inset(ring, 19)], offset=-INNER + 1.5, depth=1), 'Paint')
    s = geo.on_skin('rear', square=True)
    ring = geo.resample(O.BOOT, 30)
    out.add(*geo.plate(geo.inset(ring, -4), s, [geo.inset(ring, 19)], offset=-INNER + 1.5, depth=1), 'Paint', both=False)
    # rubber seals on the step
    s = geo.on_skin('side', square=True)
    p, n, _ = s(geo.resample(geo.inset(O.DOOR, 13), 25))
    out.add(*geo.tube(p - n * (THICK + 4.5), 5, 7, True), 'Rubber')
    s = geo.on_skin('rear', square=True)
    p, n, _ = s(geo.resample(geo.inset(O.BOOT, 13), 25))
    out.add(*geo.tube(p - n * (THICK + 4.5), 5, 7, True), 'Rubber', both=False)


def collect(out, world):
    """One raw mesh per name: points (metres), triangles wound outwards, normals, material index, material names, origin."""
    groups = {}
    for p, t, n, mat, group, both in out.items:
        if n is None:
            fn = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
            fn /= np.maximum(np.linalg.norm(fn, axis=1), 1e-9)[:, None]
            p, n, t = p[t].reshape(-1, 3), np.repeat(fn, 3, 0), np.arange(3 * len(t)).reshape(-1, 3)
        for s in {True: (1, -1), False: (1,), 'left': (1,), 'right': (-1,)}[both]:
            name = group.replace('DoorF', 'DoorF' + ('L' if s > 0 else 'R'))
            g = groups.setdefault(name, dict(p=[], t=[], n=[], m=[], k=0, mats=[]))
            if mat not in g['mats']:
                g['mats'].append(mat)
            f = np.array([1, s, 1.0])
            q, m = world(p * f), n * f * [-1, 1, 1]
            fn = np.cross(q[t[:, 1]] - q[t[:, 0]], q[t[:, 2]] - q[t[:, 0]])
            back = (fn * m[t].sum(1)).sum(1) < 0
            size = np.linalg.norm(fn, axis=1)                                  # no slivers, no walls square to their normals
            ok = (size > 1e-8) & (np.abs((fn * m[t].sum(1)).sum(1)) > 1e-5 * size)
            g['p'].append(q)
            g['n'].append(m)
            g['t'].append((np.where(back[:, None], t[:, ::-1], t) + g['k'])[ok])
            g['m'].append(np.full(int(ok.sum()), g['mats'].index(mat)))
            g['k'] += len(p)
    made = {}
    for name, g in groups.items():
        p, t, n, mi = (np.concatenate(g[k]) for k in ('p', 't', 'n', 'm'))
        key = np.sort(np.round(p[t] * 1e5).astype(np.int64) @ np.array([1, 1 << 20, 1 << 40]), axis=1)
        once = np.sort(np.unique(key, axis=0, return_index=True)[1])                                  # no triangle twice
        t, mi = t[once], mi[once]
        base = name.replace('Glass', '').replace('Badges', '') if name not in ('Glass', 'Badges') else name
        at = PIVOT.get(base[:5] if base.startswith('DoorF') else base)
        o = np.zeros(3) if at is None else world(np.array([at], float) * [1, -1 if base == 'DoorFR' else 1, 1])[0]
        made[name] = (p - o, t, n, mi, g['mats'], o)
    return made


def assemble(out, bpy, world, materials, prefix='SM_Suzuki'):
    """Make Blender objects, one per mesh name."""
    made = {}
    for name, (p, t, n, mi, mats, at) in collect(out, world).items():
        me = bpy.data.meshes.new(prefix + name)
        me.from_pydata(p.tolist(), [], t.tolist())
        for mat in mats:
            me.materials.append(materials[mat])
        me.polygons.foreach_set('material_index', mi.astype(np.int32))
        me.shade_smooth()
        me.normals_split_custom_set_from_vertices(n.tolist())
        me.update()
        o = bpy.data.objects.new(prefix + name, me)
        o.location = at
        bpy.context.collection.objects.link(o)
        made[name] = o
    return made
