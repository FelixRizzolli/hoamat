"""Doors, bonnet, tailgate and bumpers as meshes of their own, with what they hide when they are closed.

The seams are the panel gaps of shell.py. distribute() deals the finished pieces out to the parts and cuts
those that reach over a seam; frames(), bay() and structure() add the inner sides. Names with a star stand for
a left and a right mesh: 'DoorF*' becomes DoorFL and DoorFR, 'DoorF*Glass' DoorFLGlass and DoorFRGlass.
"""
import json

import numpy as np

import geo
import outlines as O
import shell
import skin
from geo import line, plate, sdf
from shell import front, side, top

BELT = 1040
DEEP = 95                                       # thickness of the doors below the windows


def lining_depth(p):
    """How far the inner lining lies behind the skin."""
    x, z = p[:, 0], p[:, 2]
    return 16 + skin.step(z, 1015, 950) * (79 - 27 * skin.step(x, 3700, 3950))


# ---- seams, negative inside the part
def _outline(xs, lower, start, end):
    """Door outline: along the top of the window outline and down the given lines."""
    w = O.WINDOWS
    k = np.argsort(w[:, 0])
    w = w[k]
    w = w[(w[:, 0] > xs[0]) & (w[:, 0] < xs[1]) & (w[:, 1] > np.interp(w[:, 0], [600, 1810, 3420], [985, 1180, 1100]))]
    return np.array(list(start) + [tuple(q) for q in w] + list(end) + list(lower), float)


_bottom = O.DOOR_REAR_EDGE[::-1]                # from the front edge along the sill and up the rear edge
DOOR_F = _outline((622, 1829), [O.DOOR_SPLIT[-1]] + [q for q in O.DOOR_REAR_EDGE if q[0] < 1679][:1] + [(576, 275)],
                  O.DOOR_FRONT_EDGE[::-1], O.PILLAR_SPLIT[::-1] + O.DOOR_SPLIT[:-1])
DOOR_R = _outline((1833, 2452), [q for q in O.DOOR_REAR_EDGE if q[0] > 1680],
                  O.DOOR_SPLIT[::-1] + O.PILLAR_SPLIT, O.PILLAR_REAR[::-1])
TAIL = np.array([(-400, 602)] + [tuple(q) for q in O.TAILGATE if 0 < q[0] < 680] + [(700, 1090), (700, 1101)]
                + sorted((tuple(q) for q in O.REAR_WINDOW if q[0] > 0 and q[1] > 1104), key=lambda q: q[1]) + [(-400, 1411)], float)
BONNET = np.array(O.BONNET_SIDE, float)
SEAM_F, SEAM_R = np.array(O.BUMPER_FRONT_SEAM, float), np.array(O.BUMPER_REAR_SEAM, float)


def r_door_f(p):
    return np.maximum(sdf(DOOR_F, side(p)), 500 - np.abs(p[:, 1]))


def r_door_r(p):
    return np.maximum(sdf(DOOR_R, side(p)), 500 - np.abs(p[:, 1]))


def nose_line(p):
    """Height of the seam between the bonnet and the front bumper: through the slot, the headlamps, then the wings."""
    y = np.abs(p[:, 1])
    z = np.interp(y, [0, 425, 446, 461, 520, 640, 840, 868], [713, 713, 718.5, 717, 700, 695, 720, 712])
    return np.where(y > 868, np.interp(p[:, 0], SEAM_F[:, 0], SEAM_F[:, 1]), z)


def r_bonnet(p):
    y = np.abs(p[:, 1])
    wing = y - np.interp(p[:, 0], BONNET[:, 0], BONNET[:, 1])
    cowl = np.array([q for q in O.COWL if q[0] < 610], float)
    back = p[:, 0] - np.interp(y, cowl[:, 1], cowl[:, 0])
    return np.maximum.reduce([wing, back, nose_line(p) - p[:, 2]])


def r_boot(p):
    return np.maximum(sdf(TAIL, front(p)), 3000 - p[:, 0])


def r_bump_f(p):
    return np.maximum(p[:, 2] - nose_line(p), p[:, 0] + 200)


def r_bump_r(p):
    below = p[:, 2] - np.interp(p[:, 0], SEAM_R[:4, 0], SEAM_R[:4, 1])
    behind = np.interp(p[:, 2], SEAM_R[3:, 1], SEAM_R[3:, 0]) - p[:, 0]          # the seam turns up to the lamps
    return np.maximum(np.maximum(np.minimum(below, behind), p[:, 2] - 860), 3200 - p[:, 0])


REGIONS = (('DoorF*', r_door_f), ('DoorR*', r_door_r), ('Bonnet', r_bonnet), ('Boot', r_boot), ('BumperF', r_bump_f), ('BumperR', r_bump_r))
HIDDEN = {'DoorF*': r_door_f, 'DoorR*': r_door_r, 'Boot': r_boot}


# ---- cutting finished pieces
def clip(p, t, n, at, f, tol=.3):
    """Cut a piece along the zero line of f(at). Returns points, normals, at and the triangles inside and outside."""
    m = geo.Mesh(p, t)
    v = f(at)
    v = np.where(np.abs(v) < tol, 0, v)
    more = [np.concatenate([n, at], 1)]

    def mark(e):
        return v[e[:, 0]] * v[e[:, 1]] < 0

    def point(e):
        a, b = v[e[:, 0]], v[e[:, 1]]
        k = (a / (a - b))[:, None]
        more.append(more[0][e[:, 0]] * (1 - k) + more[0][e[:, 1]] * k)
        return m.p[e[:, 0]] * (1 - k) + m.p[e[:, 1]] * k
    m._cut_edges(mark, point)
    w = np.concatenate(more)
    v = np.concatenate([v, np.zeros(len(m.p) - len(v))])[m.t]
    d = v[np.arange(len(v)), np.abs(v).argmax(1)]
    flat = d == 0
    if flat.any():
        d[flat] = f(w[:, 3:][m.t[flat]].mean(1))
    k = w[:, :3] / np.maximum(np.linalg.norm(w[:, :3], axis=1), 1e-9)[:, None]
    return m.p, k, w[:, 3:], m.t[d < 0], m.t[d >= 0]


def deal(item, at, regions, suffix=''):
    """One piece cut along the seams: yields the new items."""
    p, t, n, mat, group, both = item
    for name, f in regions:
        if not len(t):
            return
        lo, hi = at[t].reshape(-1, 3).min(0), at[t].reshape(-1, 3).max(0)
        box = {'D': (540, 2760), 'Bo': (-960, 640), 'T': (3000, 4100), 'F': (-990, -200), 'R': (3200, 4100)}
        lim = box['D' if name[0] == 'D' else 'Bo' if name == 'Bonnet' else 'T' if name == 'Boot' else name[-1]]
        if hi[0] < lim[0] or lo[0] > lim[1]:
            continue
        p, n, at, a, t = clip(p, t, n, at, f)
        if len(a):
            yield (p, a, n, mat, name + suffix, both)
    if len(t):
        yield (p, t, n, mat, group, both)


def distribute(out):
    """Deal all pieces out to the parts. out.tags holds the function each piece came from."""
    new = []
    for i, (item, tag) in enumerate(zip(out.items, out.tags)):
        p, t, n, mat, group, both = item
        if n is None:
            fn = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
            fn /= np.maximum(np.linalg.norm(fn, axis=1), 1e-9)[:, None]
            p, n, t = p[t].reshape(-1, 3), np.repeat(fn, 3, 0), np.arange(3 * len(t)).reshape(-1, 3)
            item = (p, t, n, mat, group, both)
        q = p[t].reshape(-1, 3)
        x = (q[:, 0].min() + q[:, 0].max()) / 2
        suffix = group if group in ('Glass', 'Badges', 'Plates') else ''
        name = None
        if tag in ('cut', 'glazing'):
            at = out.at.get(i)
            if at is None:
                at = p.copy()
                d = np.abs(at[:, 1]) < 1e-6
                at = skin.project(at, steps=4)
                at[d, 1] = 0
            if mat == 'Liner' and tag == 'cut' and q[:, 0].max() < -600:
                new.append((p, t, n, mat, 'BumperF', both))    # round the headlamp washers
            elif mat == 'Liner' and tag == 'cut' or mat == 'Liner' and q[:, 1].min() > 500:
                # the floor of the gaps stays with the body; between the doors it goes with the rear one
                f = lambda p: np.maximum(np.minimum(line(O.DOOR_SPLIT, side(p)), line(O.PILLAR_SPLIT, side(p))) - 5, 500 - np.abs(p[:, 1]))
                new += deal(item, at, [('DoorR*', f)])
            elif mat == 'Liner':
                new.append((p, t, n, mat, 'BumperF', both))    # the slot over the grille
            else:
                new += deal(item, at, REGIONS if tag == 'cut' else [r for r in REGIONS if r[0][0] == 'D' or r[0] == 'Boot'], suffix)
            continue
        if tag == 'grille':
            name = 'BumperF'
        elif tag in ('rings', 'rs_badge', 'script', 'number_plate'):
            name = 'BumperF' if x < 0 else 'Boot'
        elif tag == 'lamps' and x > 0:
            new += deal(item, p, [('Boot', r_boot)], suffix)
            continue
        elif tag == 'rear':
            name = 'Body' if mat == 'Exhaust' or (mat == 'Liner' and len(t) < 200) else 'BumperR'
        elif tag == 'sides':
            name = 'BumperF' if x < 0 else 'BumperR' if x > 3000 else 'Body' if mat == 'Silver' else 'DoorF*' if x < 1700 else 'DoorR*'
        elif tag == 'mirrors':
            name = 'DoorF*'
        elif tag == 'roof' and x > 3100:
            name = 'Boot'
        elif tag == 'wipers' and x > 3000:
            name = 'Boot'
        elif tag == 'cabin' and i in out.at:
            new += deal(item, out.at[i], list(HIDDEN.items()))
            continue
        new.append((p, t, n, mat, name + suffix if name and name != 'Body' else group, both))
    out.items = new


# ---- inner sides
def gradient(f, p):
    return np.stack([f(p + e) - f(p - e) for e in np.eye(3) * .8], 1)


def walls(m, f, d0, d1, level=0.0, turn=1, skip=None, normals=skin.normals):
    """Walls along the zero line of f - level, from depth d0 to d1 behind the skin. turn = 1: they look out of the region."""
    e = m.border()
    a, b = m.p[e[:, 0]], m.p[e[:, 1]]
    ok = (np.abs(f(a) - level) < 5) & (np.abs(f(b) - level) < 5) & (np.linalg.norm(a - b, axis=1) > .5)
    ok &= ~((np.abs(a[:, 1]) < 1e-3) & (np.abs(b[:, 1]) < 1e-3))
    if skip is not None:
        ok &= ~skip((a + b) / 2)
    a, b = a[ok], b[ok]
    na, nb = normals(a), normals(b)
    D = [np.broadcast_to(d(q) if callable(d) else d, len(q))[:, None] for d in (d0, d1) for q in (a, b)]
    p = np.concatenate([a - na * D[0], b - nb * D[1], b - nb * D[3], a - na * D[2]])
    k = len(a)
    i = np.arange(k)
    o = np.cross(b - a, na + nb)
    o /= np.maximum(np.linalg.norm(o, axis=1), 1e-9)[:, None]
    o *= np.sign((o * gradient(f, (a + b) / 2)).sum(1))[:, None] * turn
    return p, np.concatenate([np.stack([i, i + k, i + 2 * k], 1), np.stack([i, i + 2 * k, i + 3 * k], 1)]), np.tile(o, (4, 1))


def sheet(m, depth, way=1, normals=skin.normals):
    """The piece moved behind the skin; way = -1 looks inwards."""
    n = normals(m.p)
    d = depth(m.p) if callable(depth) else np.full(len(m.p), float(depth))
    p = m.p - n * d[:, None]
    k = geo.mesh_normals(p, m.t)
    k *= np.sign((k * n).sum(1))[:, None]
    return p, m.t, k * way


def tail_way(p):
    """Straight forward and a little inwards round the corners of the tail, where the normals of the skin fan out."""
    y = p[:, 1]
    n = np.stack([np.ones(len(p)), .5 * skin.step(np.abs(y), 250, 620) * np.sign(y), 0 * y], 1)
    n /= np.linalg.norm(n, axis=1)[:, None]
    k = skin.step(p[:, 2], 1040, 1130)[:, None]
    n = n * (1 - k) + skin.normals(p) * k
    return n / np.linalg.norm(n, axis=1)[:, None]


def piece(m, f, fine=0):
    """The part of a coarse skin mesh where f < 0."""
    m = geo.Mesh(m.p.copy(), m.t.copy())
    if fine:
        m.refine(lambda a, b, l: (l > fine) & (np.abs(f((a + b) / 2)) < l * .6), skin.project, 5)
    m = m.take(m.split(f, .4))
    return m


def door_width(p):
    x, z = p[:, 0], p[:, 2]
    w = np.interp(z, [380, 450], [150, 46])
    pillar = np.minimum(line(O.PILLAR_SPLIT, side(p)), line(O.PILLAR_REAR, side(p)))
    top_ = np.interp(pillar, [48, 66], [47, 21])
    k = skin.step(z, BELT - 20, BELT + 20)
    return w * (1 - k) + top_ * k


def tidy_mirror(m):
    m.p[np.abs(m.p[:, 1]) < 1e-3, 1] = 0
    return m


def frames(out):
    """What an open part shows: its own edges and the frame of the body behind it."""
    from details import shellmesh
    base = shellmesh()
    base = geo.Mesh(base.p.copy(), base.t.copy())
    add = lambda s, mat, group='Body': out.add(*s, mat, group)
    behind = lambda p: lining_depth(p) + 6
    between = lambda p: np.minimum(line(O.DOOR_SPLIT, side(p)), line(O.PILLAR_SPLIT, side(p))) < 3
    for name, f in (('DoorF*', r_door_f), ('DoorR*', r_door_r)):
        s = piece(base, f, 30)
        add(walls(s, f, 11.5, lining_depth, skip=lambda q: q[:, 2] > 990), 'Paint', name)
        add(walls(s, f, 2.5, lining_depth, skip=lambda q: q[:, 2] <= 990), 'Trim', name)
        low = piece(s, lambda p: p[:, 2] - 325, 0)                                # under the lining
        add(sheet(low, DEEP, -1), 'Paint', name)
        inner = lambda p: -f(p) - door_width(p)
        s = piece(s, inner, 22)
        add(sheet(s, behind), 'Paint')
        add(sheet(s, lambda p: behind(p) + 4, -1), 'Interior')
        add(walls(s, f, 11, behind, turn=-1, skip=between), 'Paint')
        add(walls(s, inner, behind, lambda p: behind(p) + 4), 'Rubber')
    # tailgate
    s = piece(base, r_boot, 30)
    tail = lambda p: np.maximum(lining_depth(p), 30)
    add(walls(s, r_boot, 11.5, tail), 'Paint', 'Boot')
    width = lambda p: np.where(p[:, 2] > 1090, 22, np.interp(p[:, 2], [640, 700], [20, 46]))
    behind_tail = lambda p: tail(p) + 6
    s = piece(s, lambda p: -r_boot(p) - width(p), 22)
    add(sheet(s, behind_tail, 1, tail_way), 'Paint')
    add(sheet(s, lambda p: behind_tail(p) + 4, -1, tail_way), 'Interior')
    add(walls(s, r_boot, 11, behind_tail, turn=-1, normals=tail_way), 'Paint')
    add(walls(s, lambda p: -r_boot(p) - width(p), behind_tail, lambda p: behind_tail(p) + 4, normals=tail_way), 'Rubber')
    # bonnet: inner panel with a mat, and the edge of the bay it lies on
    s = piece(base, r_bonnet, 34)
    add(walls(s, r_bonnet, 11.5, 30), 'Paint', 'Bonnet')
    add(sheet(s, 30, -1), 'Paint', 'Bonnet')
    mat = piece(s, lambda p: r_bonnet(p) + 85, 34)
    add(sheet(mat, 40, -1), 'Liner', 'Bonnet')
    add(walls(mat, lambda p: r_bonnet(p) + 85, 30, 40), 'Liner', 'Bonnet')
    s = piece(s, lambda p: -r_bonnet(p) - 52, 40)
    s = s.take(~s.split(lambda p: np.maximum(p[:, 0] + 700, np.abs(p[:, 1]) - 640), .4))     # the slam panel lies there
    add(sheet(s, 37), 'Paint')
    add(walls(s, r_bonnet, 11, 37, turn=-1), 'Paint')
    # walls of the engine bay, straight down from the inner edge
    e = s.border()
    a, b = s.p[e[:, 0]], s.p[e[:, 1]]
    ok = (np.abs(r_bonnet(a) + 52) < 6) & (np.abs(r_bonnet(b) + 52) < 6)
    a, b = (q - skin.normals(q) * 37 for q in (a[ok], b[ok]))
    k, i = len(a), np.arange(len(a))

    def low(q):                                                              # down to the floor or onto the wheel housing
        return np.stack([q[:, 0], q[:, 1], np.where(np.abs(q[:, 0]) < 480, np.maximum(372 + np.sqrt(np.maximum(420 ** 2 - q[:, 0] ** 2, 0)), 540), 205)], 1)
    o = np.stack([b[:, 1] - a[:, 1], a[:, 0] - b[:, 0], 0 * a[:, 0]], 1)
    o /= np.maximum(np.linalg.norm(o, axis=1), 1e-9)[:, None]
    mid = (a + b) / 2 - [-150, 0, 0]
    o *= -np.sign((o[:, :2] * (mid[:, :2] * [1, 1])).sum(1))[:, None]
    P, T = np.concatenate([a, b, low(b), low(a)]), np.concatenate([np.stack([i, i + k, i + 2 * k], 1), np.stack([i, i + 2 * k, i + 3 * k], 1)])
    out.add(P, T, np.tile(o, (4, 1)), 'Paint')
    # bumpers: inner side and the edge of the wings
    for name, f, holes in (('BumperF', r_bump_f, ('lamp', 'slot', 'grille', 'intake', 'low', 'arches')), ('BumperR', r_bump_r, ('tail', 'diffuser', 'arches'))):
        s = piece(base, f, 40)
        if name == 'BumperR':
            s = s.take(~s.split(r_boot, .4))
        s = s.take(~s.split(lambda p: shell.r_arch_cut(p), .4))               # the seam ends at the wheel arch
        add(walls(s, f, 11.5, 24, skip=lambda q: np.abs(q[:, 1]) < 640), 'Paint', name)
        add(walls(s, f, 11, 40, turn=-1, skip=lambda q: np.abs(q[:, 1]) < 640), 'Paint')
        for k, r in shell.REGIONS:
            if k in holes:
                s.refine(lambda a, b, l: (l > 40) & (np.abs(r((a + b) / 2)) < l * .6), skin.project, 3)
                s = s.take(~s.split(lambda p: r(p) - 3, .4))
        add(sheet(s, 24, -1), 'Plastic', name)


# ---- things behind the panels
def flat(axis, at, way):
    """surf for plate: a plane across the given axis (0 = x, 1 = y, 2 = z), looking way."""
    i, j = [(1, 2), (0, 2), (0, 1)][axis]

    def surf(q):
        p, n = np.zeros((len(q), 3)), np.zeros((len(q), 3))
        p[:, i], p[:, j], p[:, axis], n[:, axis] = q[:, 0], q[:, 1], at, way
        return p, n, n
    return surf


def slab(out, mat, axis, at, way, pts, depth, bevel=3, r=10, both=False, group='Body', back=False):
    out.add(*plate(geo.smooth(pts, r) if r else np.array(pts, float), flat(axis, at, way), depth=depth, bevel=bevel, back=back), mat, group, both)


def rect(a, b, c, d):
    return [(a, c), (b, c), (b, d), (a, d)]


def turned(profile, o, way=(0, 0, 1), n=28):
    """Lathe body: profile (radius, distance along way)."""
    p, t, k = geo.lathe(np.array(profile, float), n)
    p, k = p[:, [0, 2, 1]], k[:, [0, 2, 1]] * (-1 if profile[-1][1] < profile[0][1] else 1)
    w = np.array(way, float) / np.linalg.norm(way)
    u = np.cross([0, 1, 0] if abs(w[1]) < .9 else [1, 0, 0], w)
    u /= np.linalg.norm(u)
    M = np.stack([u, np.cross(w, u), w])
    return p @ M + o, t, k @ M


def bay(out):
    """Engine bay of the V8: cover, intake pipes, strut towers, tanks, battery box, cooler pack."""
    add = lambda s, mat, both=False: out.add(*s, mat, 'Body', both)
    z = lambda x, y, d: float(geo.drop('top', [(x, abs(y))])[0, 2]) - d
    slab(out, 'Plastic', 2, 780, 1, [(-560, -300), (90, -300), (130, -260), (130, 260), (90, 300), (-560, 300), (-590, 250), (-590, -250)], 90, 16, 30)
    slab(out, 'Trim', 2, 800, 1, [(-500, -215), (40, -215), (40, 215), (-500, 215)], 24, 8, 30)
    slab(out, 'Plastic', 2, 810, 1, [(-470, -150), (10, -150), (10, 150), (-470, 150)], 14, 5, 24)
    for y in (-180, 180):
        for x in range(-460, 21, 60):
            slab(out, 'Plastic', 2, 805, 1, rect(x, x + 34, y - 14, y + 14), 8, 2, 4)
    slab(out, 'Silver', 2, 813, 1, rect(-260, -190, -70, 70), 5, 1.5, 6)
    slab(out, 'BadgeRed', 2, 814.5, 1, [(-250, -52), (-200, -40), (-200, -28), (-250, -40)], 4, .5, 0)
    # block and heads below the cover
    slab(out, 'Liner', 2, 700, 1, rect(-540, 100, -330, 330), 420, 10, 20)
    # air boxes, pipes and hoses
    for s in (1, -1):
        slab(out, 'Plastic', 2, 760, 1, [(-690, s * 330), (-470, s * 330), (-440, s * 420), (-460, s * 560), (-640, s * 560), (-690, s * 480)], 260, 14, 24)
        for x in range(-650, -480, 34):
            slab(out, 'Plastic', 2, 766, 1, rect(x, x + 14, *sorted((s * 370, s * 520))), 9, 2, 3)
        add(geo.tube([(-480, s * 400, 700), (-420, s * 385, 725), (-330, s * 372, 728), (-200, s * 350, 715), (-120, s * 320, 690)], 38, 18), 'Rubber')
        for x in (-400, -230):
            add(turned([(40, 0), (43, 0), (43, 14), (40, 14)], (x, s * 379 if x < -300 else s * 356, 727 if x < -300 else 718), (1, -.05 * s, 0)), 'Silver')
        # strut tower in the wheel housing
        add(turned([(0, 26), (30, 26), (34, 22), (34, 6), (70, 4), (74, 0), (118, -8), (128, -20), (132, -120)], (40, s * 560, 800), (0, 0, 1), 36), 'Paint')
        for a in np.radians([30, 150, 270]):
            add(turned([(0, 16), (8, 16), (9, 12), (9, 0), (13, 0), (13, -4)], (40 + 54 * np.cos(a), s * 560 + 54 * np.sin(a), 805), n=6), 'Silver')
    add(geo.tube([(40, -545, 834), (70, -470, 842), (128, -330, 842), (128, 330, 842), (70, 470, 842), (40, 545, 834)], 17, 12), 'Silver')
    # tanks and caps
    slab(out, 'Plate', 2, 770, 1, rect(190, 330, 400, 520), 150, 14, 24)
    add(turned([(0, 34), (30, 34), (34, 30), (34, 0)], (260, 460, 770)), 'Liner')
    slab(out, 'Plastic', 2, 800, 1, rect(150, 340, -600, -380), 200, 10, 20)
    slab(out, 'Trim', 2, 808, 1, rect(180, 310, -570, -410), 10, 3, 12)
    add(turned([(0, 30), (24, 30), (27, 26), (27, 0)], (-600, 500, 760)), 'PlateBlue')
    add(turned([(0, 26), (20, 26), (24, 22), (24, 0)], (-60, 262, 780)), 'BadgeRed')
    add(geo.tube([(200, 420, 720), (120, 380, 760), (20, 345, 742), (-40, 335, 700)], 14, 10), 'Rubber')
    add(geo.tube([(150, -480, 740), (80, -400, 768), (-60, -345, 760), (-300, -335, 735), (-480, -330, 700)], 11, 8), 'Rubber')
    add(geo.tube([(-720, 250, 660), (-660, 240, 700), (-600, 200, 700), (-560, 180, 660)], 24, 12), 'Rubber')
    # slam panel over the coolers
    slab(out, 'Plastic', 2, 706, 1, [(-812, -430), (-812, 430), (-740, 640), (-670, 640), (-670, -640), (-740, -640)], 26, 5, 14)
    for y in (-330, 330):
        slab(out, 'Silver', 2, 716, 1, rect(-765, -715, y - 28, y + 28), 12, 3, 8)
    # dampers that hold the bonnet
    for s in (1, -1):
        add(geo.tube([(420, s * 640, z(420, 640, 75)), (140, s * 660, z(140, 660, 72))], 9, 10), 'Trim')


def structure(out):
    """Beams and panels behind the bumpers."""
    slab(out, 'Liner', 0, -786, -1, rect(-556, 556, 206, 690), 60, 0, 0)
    for z in range(230, 680, 18):
        slab(out, 'Trim', 0, -790, -1, rect(-520, 520, z, z + 5), 3, 0, 0)
    slab(out, 'Silver', 0, -804, -1, rect(-552, 552, 470, 560), 22, 5, 0)
    for pts, z0, z1, way in (([(-786, 556), (-620, 742), (-530, 850), (-425, 905)], 200, 640, -1), ([(3352, 905), (3420, 840), (3640, 765), (3774, 694), (3782, -1)], 225, 648, 1),
                            ([(3600, 765), (3660, 725), (3730, 665), (3765, 600), (3772, 560)], 640, 856, 1)):
        q = np.array(pts, float)
        for a, b in zip(q[:-1], q[1:]):
            o = np.array([b[1] - a[1], a[0] - b[0], 0])
            o *= way * np.sign(o[0] if abs(o[0]) > 1 else o[1] * way) / np.linalg.norm(o)
            P = np.array([(*a, z0), (*b, z0), (*b, z1), (*a, z1)])
            for up in (1, -1):
                out.add(P - o * (up < 0) * 2, np.array([[0, 1, 2], [0, 2, 3]]), np.tile(o * up, (4, 1)), 'Paint')
    slab(out, 'Silver', 0, 3850, 1, rect(-560, 560, 545, 625), 66, 6, 0)
    # soft trim along the inner edge of the tailgate opening
    way = np.array([(3812, 494, 648), (3782, 512, 740), (3772, 522, 850), (3776, 530, 940), (3770, 542, 1012), (3732, 562, 1058), (3650, 600, 1080), (3574, 640, 1098), (3500, 624, 1148), (3440, 600, 1196)], float)
    t = np.linspace(0, len(way) - 1, 46)
    way = np.stack([np.interp(t, range(len(way)), way[:, i]) for i in range(3)], 1)
    for _ in range(12):
        way[1:-1] = (way[:-2] + 2 * way[1:-1] + way[2:]) / 4
    out.add(*geo.tube(way, np.interp(t, [0, 1, 6.5, 9], [20, 24, 24, 8]), 14, up=(0, 1, 0)), 'Plastic')
    # floor of the boot up to the edge, over the beam
    slab(out, 'Plastic', 2, 641, 1, [(3640, -735), (3800, -600), (3880, -560), (3880, 560), (3800, 600), (3640, 735)], 10, 3, 0)


def door_cards(out):
    """Arm rests, pockets, openers and loudspeakers on the inner side of the doors."""
    inner = lambda x, z: float(geo.drop('side', [(x, z)])[0, 1]) - 95
    for name, x0, x1 in (('DoorF*', 860, 1600), ('DoorR*', 1790, 2480)):
        add = lambda s, mat: out.add(*s, mat, name)
        y = inner((x0 + x1) / 2, 700)
        w = x1 - x0
        surf = lambda d: flat(1, y - d, -1)
        # carbon wedge with a lit line, opener in its recess, bright strip and the leather arm rest hanging from it
        add(plate(geo.smooth([(x0 - 40, 912), (x1 + 30, 918), (x1 + 34, 900), (x1 - .22 * w, 832), (x0 + .1 * w, 826), (x0 - 36, 850)], 16), surf(8), depth=24, bevel=3), 'Carbon')
        add(plate(geo.smooth([(x0 - 40, 916), (x1 + 30, 922), (x1 + 30, 925), (x0 - 40, 919)], 1), surf(9), depth=12, bevel=.8), 'DialRed')
        add(plate(geo.smooth([(x0 + .06 * w, 892), (x0 + .34 * w, 890), (x0 + .28 * w, 846), (x0 + .1 * w, 848)], 12), surf(9), depth=5, bevel=1.5), 'Trim')
        add(plate(geo.smooth([(x0 + .13 * w, 878), (x0 + .32 * w, 876), (x0 + .30 * w, 862), (x0 + .14 * w, 864)], 6), surf(20), depth=12, bevel=4), 'Inlay')
        for u in (.02, .045):
            add(plate(geo.smooth(rect(x0 + (u - .01) * w, x0 + (u + .01) * w, 862, 882), 3), surf(9.6), depth=3, bevel=1), 'Inlay')
        add(plate(geo.smooth([(x0 - 6, 800), (x0 + .5 * w, 808), (x1 + 10, 806), (x1 + 10, 799), (x0 + .5 * w, 799), (x0 + 4, 784)], 6), surf(26), depth=42, bevel=5), 'Inlay')
        add(plate(geo.smooth([(x0 + .3 * w, 795), (x1 - 20, 796), (x1 - 20, 793), (x0 + .3 * w, 792)], 1), surf(24), depth=30, bevel=.8), 'DialRed')
        arm = geo.resample(geo.smooth([(x0 + 6, 786), (x0 + .07 * w, 735), (x0 + .16 * w, 692), (x0 + .3 * w, 682), (x1 - 10, 700), (x1 + 8, 704)], 40, closed=False), 26, False)
        r = np.interp(arm[:, 0], [x0, x0 + .2 * w, x0 + .4 * w, x1], [17, 21, 30, 32])
        add(geo.tube(np.stack([arm[:, 0], y - 22 - r, arm[:, 1]], 1), r, 16, flat=.8, up=(0, 1, 0)), 'Leather')
        for i in range(4 if name == 'DoorF*' else 1):
            add(plate(geo.smooth(rect(x0 + (.42 + .07 * i) * w, x0 + (.47 + .07 * i) * w, y - 80, y - 52), 3), flat(2, 731, 1), depth=8, bevel=2), 'Inlay')
        add(plate(geo.smooth([(x0 + .3 * w, 520), (x1 - 20, 530), (x1 - 30, 405), (x0 + .33 * w, 400)], 26), surf(46), depth=60, bevel=10), 'Interior')
        add(turned([(0, 12), (62, 12), (70, 8), (72, 0), (72, -14)], (x0 + .13 * w, y, 500), (0, -1, 0), 32), 'Trim')
        add(turned([(0, 16), (26, 15), (30, 11)], (x0 + .13 * w, y, 500), (0, -1, 0), 24), 'Inlay')


# ---- hinges: point on the left side in drawing millimetres, axis and angle in Blender (right hand), mass
HINGES = {'DoorF*': ((604, 893, 640), (0, 0, 1), -66, 34, 'hinged at its front edge'),
          'DoorR*': ((1706, 905, 640), (0, 0, 1), -66, 28, 'hinged at its front edge'),
          'Bonnet': ((520, 0, 985), (0, 1, 0), -48, 20, 'hinged at the windscreen, nose goes up'),
          'Boot': ((3085, 0, 1428), (0, 1, 0), 72, 34, 'tailgate with window and spoiler, hinged at the roof'),
          'BumperF': (None, (0, 1, 0), 0, 14, 'comes off; origin in its middle'),
          'BumperR': (None, (0, 1, 0), 0, 12, 'comes off; origin in its middle')}


def table():
    """name: (point or None, axis, angle, mass, note) for every mesh that moves."""
    t = {}
    for name, (o, axis, angle, mass, note) in HINGES.items():
        for s, k in ((1, 'L'), (-1, 'R')) if name.endswith('*') else ((1, ''),):
            t[name.replace('*', k)] = (None if o is None else np.array(o, float) * [1, s, 1], axis, angle * s if name.endswith('*') else angle, mass, note)
    return t


def base_name(group):
    for k in ('Glass', 'Badges', 'Plates'):
        if group.endswith(k) and group != k:
            return group[:-len(k)]
    return group


def write(path, made, model, prefix):
    data = {'model': model,
            'units': 'origin in metres, Blender axes (X forward, Y left, Z up); axis + open are for vehicles.json "parts" '
                     '(X forward, Y right, Z up, signs as in import_vehicles.py); blenderAxis + blenderOpen: right-hand rotation in Blender',
            'parts': {}}
    for name, (_, axis, angle, mass, note) in table().items():
        way = 1 if angle >= 0 else -1
        data['parts'][name] = dict(origin=[round(v, 4) for v in made[name].location], axis=[way * a + 0.0 for a in (-axis[0], axis[1], -axis[2])],
                                   open=abs(angle), mass=mass, blenderAxis=list(axis), blenderOpen=angle,
                                   meshes=[prefix + n for n in made if base_name(n) == name], note=note)
    with open(path, 'w', newline='\n') as f:
        json.dump(data, f, indent=1)
        f.write('\n')


def build(out):
    distribute(out)
    frames(out)
    door_cards(out)
    bay(out)
    structure(out)
