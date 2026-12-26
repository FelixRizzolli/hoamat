"""Sheet metal: platform, rail, cowl, front skirt, boards, windscreen, hoop, boxes, lamps, guards, badges."""
import numpy as np

import kit as k
from kit import A, XY, XZ, YZ, bar, bolt, box, cyl, lathe, plate, rect, rounded, sheet, soft, steps, tube
from measure import *


def along(path, side=1):
    """Sheet guide along a line of (x, z): u = length along it, v = y, height = to the left of the running direction."""
    p = A(path)
    s = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(p, axis=0), axis=1))])
    d = k.unit(np.diff(p, axis=0))
    n = np.stack([-d[:, 1], d[:, 0]], 1) * side
    m = k.unit(np.concatenate([n[:1], n[:-1] + n[1:], n[-1:]]))
    m[1:-1] /= np.maximum((m[1:-1] * n[1:]).sum(1), .5)[:, None]

    def at(u, v, h):
        x, z = np.interp(u, s, p[:, 0]), np.interp(u, s, p[:, 1])
        nx, nz = np.interp(u, s, m[:, 0]), np.interp(u, s, m[:, 1])
        return np.stack([x + nx * h, v, z + nz * h], -1)
    return at, s


def disc(at, R, h, nr=8, nt=48, thick=3.0):
    """Closed round shell: h(a, b) is the front height over the disc; at(points, height) places it."""
    a = np.arange(nt) * 2 * np.pi / nt
    r = R * np.arange(1, nr + 1) / nr
    q = np.concatenate([[(0, 0)], np.stack([np.outer(r, np.cos(a)).ravel(), np.outer(r, np.sin(a)).ravel()], 1)])
    z = h(q[:, 0], q[:, 1])
    m = len(q)
    T = []
    i = np.arange(nt)
    j = (i + 1) % nt
    T.append(np.stack([np.zeros(nt, int), 1 + i, 1 + j], 1))
    for c in range(nr - 1):
        u, v = 1 + c * nt, 1 + (c + 1) * nt
        T += [np.stack([u + i, v + i, v + j], 1), np.stack([u + i, v + j, u + j], 1)]
    f = np.concatenate(T)
    e = 1 + (nr - 1) * nt
    side = [np.stack([e + i, e + i + m, e + j + m], 1), np.stack([e + i, e + j + m, e + j], 1)]
    return np.concatenate([at(q, z), at(q, z - thick)]), np.concatenate([f, f[:, ::-1] + m] + side)


def narrow(at):
    """The nose below z 530 gets narrower towards the bottom edge."""
    def f(*q):
        p = np.array(at(*q))
        p[..., 1] *= 1 - .135 * np.clip((530 - p[..., 2]) / 85, 0, 1) * (p[..., 0] > 1000)
        return p
    return f


# ---- platform
FLOOR = [(1466, 716), (1463, 692), (1457, 640), (1449, 612), (1430, 594), (1156, 459), (1120, 456), (1097, 499), (1050, 592), (1000, 640), (945, 682), (870, 728), (800, 752), (760, DECK)]


def platform(o):
    at, s = along(FLOOR, -1)                                 # height towards outside and below
    ribs = [y for y in (45, 145, 245, 345, 445)]
    ribs = sorted([-y for y in ribs] + ribs)

    def h(u, v):
        z = np.zeros_like(u)
        for y in ribs:
            z = np.maximum(z, 8 * soft(k.box_d(u, v, 34, y - 13, s[5] - 40, y + 13, 8), 4))
        for y in (-520, -300, -100, 100, 300, 520):           # beads of the arch over the wheels, seen in the cabin
            z = np.maximum(z, 5 * soft(k.box_d(u, v, s[7] + 25, y - 16, s[11] - 20, y + 16, 10), 4))
        return z
    vs = steps(-650.5, 650.5, [y + e for y in ribs for e in (-13, 13)] + [y + e for y in (-520, -300, -100, 100, 300, 520) for e in (-16, 16)], 4, 120)
    us = np.unique(np.concatenate([s, steps(0, s[-1], [34, s[5] - 40, s[7] + 25, s[11] - 20], 4, 60)]))
    us = us[np.concatenate([[True], np.diff(us) > .5])]
    o.add('Paint', sheet(us, vs, narrow(at), h, 1.6), name='floor')
    # belly pan under the front differential
    prof = [(1330, 552), (1180, 462), (1120, 372), (1040, 316), (900, 296), (640, 300), (560, 318)]
    ap, sp = along(prof, -1)
    pan = lambda u, v, h: ap(u, v * (1 - .25 * np.clip((u - sp[1]) / sp[-1], 0, 1)), h) + np.stack([0 * u, 0 * u, 118 * np.abs(v / 340) ** 4], -1)
    pr = (-210, -105, 0, 105, 210)
    o.add('Paint', sheet(np.unique(np.concatenate([sp, steps(0, sp[-1], [30, sp[-1] - 30], 4, 70)])), steps(-340, 340, [y + e for y in pr for e in (-14, 14)], 4, 40), pan,
                         lambda u, v: sum(9 * soft(k.box_d(u, v, 30, y - 14, sp[-1] - 30, y + 14, 10), 4) for y in pr), 2), name='pan')
    for y in (-300, -157, -52, 52, 157, 300):
        o.add('Steel', bolt((1185, y, 464 + 118 * abs(y / 340) ** 4), (.5, 0, -.86), 7, 5))
    # deck with cross ribs in three fields
    pitch, xs = 64.0, []
    x = 726.0
    while x > -1290:
        xs.append(x)
        x -= pitch

    def dh(u, v):
        z = np.zeros_like(u)
        near = np.min([np.abs(u - c) for c in xs], 0) - 17
        for a, b in ((-638, -216), (-194, 194), (216, 638)):
            z = np.maximum(z, 7 * soft(np.maximum(near, np.maximum(a - v, v - b)), 4))
        return z
    us = steps(-1312, 760, [c + e for c in xs for e in (-17, 17)] + [PIT[0], PIT[1]], 4)
    vs = steps(-650, 650, (-638, -216, -194, 194, 216, 638, -PIT[3], -PIT[2], PIT[2], PIT[3]), 4, 140)
    near = lambda a, v: a[np.argmin(np.abs(a - v))]
    u, v = np.meshgrid(us, vs, indexing='ij')
    z = DECK + dh(u, v)
    cu, cv = (us[1:] + us[:-1])[:, None] / 2, np.abs(vs[1:] + vs[:-1])[None] / 2
    keep = ~((cu > near(us, PIT[0])) & (cu < near(us, PIT[1])) & (cv > PIT[2]) & (cv < PIT[3]))
    o.add('Paint', k.masked(np.stack([u, v, z], -1), np.stack([u, v, z - 1.6], -1), keep), name='deck')
    # rail: channel round the front, rear beam with the cut-out over the engine lid
    c = [(0, 4), (4, 0), (40, 0), (40, 3), (6, 3), (3, 6), (3, 63), (6, 65), (54, 65), (54, 68), (4, 68), (0, 64)]
    path = k.fillet([(REAR + 4, HALF, RAIL_Z[0]), (FRONT, HALF, RAIL_Z[0]), (FRONT, -HALF, RAIL_Z[0]), (REAR + 4, -HALF, RAIL_Z[0])], 58, 9)
    o.add('Paint', k.sweep(c, path), name='rail')
    z0, z1 = TAIL_Z
    out = rounded([(-HALF, z0), (-405, z0), (-360, z0 + 48), (360, z0 + 48), (405, z0), (HALF, z0), (HALF, z1), (-HALF, z1)], [3, 12, 12, 12, 12, 3, 5, 5])
    o.add('Paint', plate(out, YZ(REAR, -1), 3, .8), name='tail rail')
    o.add('Paint', box((REAR + 1, -HALF, z1 - 3), (REAR + 58, HALF, z1), 1))
    o.add('Paint', plate([(REAR + 1, z0), (REAR + 40, z0), (REAR + 40, RAIL_Z[1]), (REAR + 58, z1), (REAR + 1, z1)], XZ(HALF, 1), 3, .8), mirror=True)
    for y in (600, 640):
        o.add('Steel', bolt((REAR, y, 735), (-1, 0, 0), 5, 3), mirror=True)
    # hat sections under the deck and rubber-mounted cross members
    for y, x0, x1 in [(y, *q) for y in (-330, 330) for q in ((740, 172), (-174, -1290))]:
        o.add('Paint', plate([(y - 34, DECK - 2), (y - 22, 716), (y + 22, 716), (y + 34, DECK - 2)], lambda q, h=0: np.stack([np.broadcast_to(x0 + h, len(q)), A(q)[:, 0], A(q)[:, 1]], 1), x0 - x1, 1))
    for x in (610, 208, -200, -420, -1080):
        o.add('Paint', box((x - 22, -640, 722), (x + 22, 640, DECK - 2), 2))
    for x in (560, 250, -60, -450, -640, -900, -1150):           # tarpaulin and lashing loops under the rail
        o.add('Paint', tube([(x - 22, 662, 716), (x - 22, 662, 698), (x + 22, 662, 698), (x + 22, 662, 716)], 2.6, 7, 6), mirror=True)


def hump(o):
    """Raised lid over the engine."""
    x0, x1, w, h = -1262, -806, 392, 58
    hx = lambda u, v: np.minimum(h * soft(k.box_d(u, v, x0, -w, x1, w, 40) + 14, 16), h) + sum(
        5 * soft(k.box_d(u, v, a, b, a + 176, b + 330, 14), 4) for a in (x0 + 46, x0 + 240) for b in (-348, 18)) + .3
    e = [x0 + 14, x1 - 14, x0 + 46, x0 + 222, x0 + 240, x0 + 416]
    o.add('Paint', sheet(steps(x0 - 2, x1 + 2, e + [x0 + 4, x0 + 24, x1 - 4, x1 - 24], 5, 40), steps(-w - 2, w + 2, [-w + 4, -w + 14, -w + 24, w - 24, w - 14, w - 4, -348, -18, 18, 348], 5, 40),
                         lambda u, v, z: np.stack([u, v, DECK + 6 + z], -1), hx, 4), name='hump')
    o.add('Liner', plate(k.slot(-262, -210, 0, 15), lambda q, z=0: np.stack([A(q)[:, 1] + x1 - 60, A(q)[:, 0], np.broadcast_to(DECK + h + 7.2 + z, len(q))], 1), 1))
    for y in (-250, 250):
        o.add('Paint', cyl((x1 + 8, y - 24, DECK + 10), (x1 + 8, y + 24, DECK + 10), 5, 10))


PIT = (-165.0, 165.0, 146.0, 608.0)                          # opening of the rear foot wells: x from, to; |y| from, to


def rear_seats(o):
    """Foot wells behind the front seats; their lids stand upright as back rests of the rear seats."""
    x0, x1, y0, y1 = PIT
    for s in (1, -1):
        a, b = sorted((s * y0, s * y1))
        o.add('Paint', plate(rect(x0 - 5, a - 5, x1 + 5, b + 5), XY(DECK - 2.2), 156, 0, [rect(x0 + 1, a + 1, x1 - 1, b - 1)]), name='foot well')
        rib = [x0 + 45 + i * 60 for i in range(5)]
        o.add('Paint', sheet(steps(x0 - 1, x1 + 1, [c + e for c in rib for e in (-12, 12)], 4), steps(a - 1, b + 1, (a + 14, b - 14), 4), lambda u, v, h: np.stack([u, v, 606 + h], -1),
                             lambda u, v, a=a, b=b: np.max([6 * soft(k.box_d(u, v, c - 12, a + 14, c + 12, b - 14, 6), 4) for c in rib], 0), 3))
        o.add('Liner', plate(k.circle(x1 - 40, s * 300, 7, 14), XY(607), 1))
        # seat ledge round the opening
        o.add('Paint', plate(rect(x0 - 26, a - 20, x1 + 24, b + 22), XY(DECK + 9.4), 11, 1, [rect(x0, a, x1, b)]))
        c = s * (y0 + y1) / 2 + s * 1
        L = lambda q, h=0.0, c=c: np.stack([np.broadcast_to(-222 + np.asarray(h), len(q)), c + A(q)[:, 0], DECK + 16 + A(q)[:, 1]], 1)      # height = forward
        B = lambda q, h=0.0, c=c: np.stack([np.broadcast_to(-222 - np.asarray(h), len(q)), c + A(q)[:, 0], DECK + 16 + A(q)[:, 1]], 1)
        W, H = 247, 384
        grip = k.slot(-26, 26, H - 52, 17)
        o.add('Paint', plate(rounded(rect(-W, 0, W, H), 14), B, 3, .8, [grip]), name='rear seat back')
        o.add('Paint', plate(rounded(rect(-W, 0, W, H), 14), lambda q, h=0: L(q, np.asarray(h) + 27), 25, 1.5, [rounded(rect(-W + 3, 3, W - 3, H - 3), 12)]))
        o.add('Paint', plate(rounded(rect(-W + 2, 2, W - 2, H - 2), 12), lambda q, h=0: L(q, np.asarray(h) + 24), 21.5, 2, [rounded(rect(-W + 62, 34, W - 62, H - 104), 8), rounded(rect(-88, H - 90, 88, H - 26), 18)]))
        o.add('Paint', plate(rounded(rect(-W + 60, 32, W - 60, H - 102), 8), lambda q, h=0: L(q, np.asarray(h) + 9), 6.5, 1))
        for z in (118, 196):
            o.add('Paint', plate(rect(-W + 61, z - 6, W - 61, z + 6), lambda q, h=0: L(q, np.asarray(h) + 14), 7, 3))
        for e in (-1, 1):
            o.add('Paint', plate(rounded(rect(e * (W - 32) - 13, 18, e * (W - 32) + 13, H - 30), 6), lambda q, h=0: L(q, np.asarray(h) + 30), 8, 2))
            o.add('Paint', cyl((-229, c + e * 170 - 34, DECK + 14), (-229, c + e * 170 + 34, DECK + 14), 6, 12))
            o.add('Paint', plate(rounded(rect(c + e * 170 - 30, -258, c + e * 170 + 30, -230), 4), lambda q, h=0: XY(DECK + 11.5)(A(q)[:, ::-1], h), 4, 1))
            o.add('Trim', plate(rounded(rect(e * (W + 5) - 4, 150, e * (W + 5) + 4, 220), 2), lambda q, h=0: L(q, np.asarray(h) + 22), 16, 1))
        for z in range(5):
            zz = 40 + z * 62
            o.add('Paint', plate(rounded(rect(-W + 22, zz - 15, W - 22, zz + 15), 12), lambda q, h=0: B(q, np.asarray(h) + 6.5), 6.8, 5))
        o.add('Paint', plate(k.slot(-30, 30, H - 52, 23), lambda q, h=0: B(q, np.asarray(h) + 3), 3.4, 1.5, [grip]))


# ---- cowl
def cowl(o):
    ax, az = FACE_LOW
    bx, bz = FACE_TOP
    cx, cz = HOOD_TOP
    face = k.frame((ax, 0, az), (0, 1, 0), (bx - ax, 0, bz - az))      # height = forward
    H = np.hypot(bx - ax, bz - az)
    v = lambda z: (z - az) / (bz - az) * H
    lamps = [k.circle(s * 540, v(845), 70, 40) for s in (1, -1)]
    amber = [k.circle(s * 407, v(834), 31, 24) for s in (1, -1)]
    horn, intake = k.circle(-260, v(834), 41, 32), k.circle(279, v(838), 62, 36)
    o.add('Paint', plate(rect(-646, 0, 646, H), face, 1.6, .5, lamps + amber + [horn, intake]), name='face')
    o.add('Paint', cyl((bx - 3.5, -647, bz - 3.5), (bx - 3.5, 647, bz - 3.5), 5, 14, .5))
    o.add('Paint', plate(rounded(rect(-207, v(778), 207, v(906)), 16), lambda q, h=0: face(q, np.asarray(h) + 2.4), 3, 1.6, [rounded(rect(-200, v(785), 200, v(899)), 12)]))
    for s in (-1, 1):
        o.add('Paint', plate(rounded(rect(min(s * 53, s * 182), v(778), max(s * 53, s * 182), v(876)), 9), lambda q, h=0: face(q, np.asarray(h) + 3), 4, 2))
        o.add('Steel', bolt(face(A([(s * 170, v(838))]), 3)[0], (1, 0, .12), 3.5, 2, False))
    # head lamps
    for s in (1, -1):
        L = lambda q, h=0.0, s=s: face(A(q) + [s * 540, v(845)], h)
        o.add('Rubber', lathe([(74, -2), (75, 5), (78, 7), (81, 4), (82, 0), (82, -2)], L([(0, 0)])[0], (1, 0, .12), 56, True))
        o.add('Paint', lathe([(65.5, 1), (65.6, 14), (67, 17), (70, 16.5), (74, 11), (76, 5), (76, 1)], L([(0, 0)])[0], (1, 0, .12), 56, True))
        for t in (-1.9, -1.57, -1.2):
            q = L([(73 * np.cos(t), 73 * np.sin(t))], 12)[0]
            o.add('Steel', lathe([(3, 0), (2.6, 1.4), (0, 2)], q, (1, 0, .12), 10))
        o.add('LampBowl', lathe([(65, 2), (60, -14), (52, -27), (44, -36), (32, -45), (20, -50), (3, -52), (3, -54), (22, -52), (46, -38), (63, -15), (67, 2)], L([(0, 0)])[0], (1, 0, .12), 48, True))
        o.add('Paint', lathe([(73, -1.7), (73, -20), (52, -48), (26, -62), (2, -64), (2, -58), (24, -57), (48, -44), (68, -18), (68, -1.7)], L([(0, 0)])[0], (1, 0, .12), 32, True))      # pot behind the lamp
        o.add('LampClear', lathe([(0, -50), (13, -50), (13, -42), (9, -38), (11, -28), (9, -18), (0, -13)], L([(0, 0)])[0], (1, 0, .12), 16))
        o.add('LampBowl', lathe([(0, -12), (14, -13), (16, -20), (14, -20), (12, -14.5), (0, -13.5)], L([(0, 0)])[0], (1, 0, .12), 20))
        g, w = np.meshgrid(np.linspace(-1, 1, 65), np.linspace(-1, 1, 33), indexing='ij')
        a, b = 65.5 * g * np.sqrt(1 - w * w / 2), 65.5 * w * np.sqrt(1 - g * g / 2)
        hh = 20 - 13 * (a * a + b * b) / 65.5 ** 2
        flute = 1.1 * np.cos(np.pi * np.arange(65))[:, None] * (np.hypot(a, b) < 58) * (np.abs(b) < 46)      # upright flutes in the pressed glass
        G3 = lambda z: L(np.stack([a.ravel(), b.ravel()], 1), z.ravel()).reshape(a.shape + (3,))
        o.add('Lens', k.slab(G3(hh - .55 * flute), G3(hh - 3 + flute)), 'Glass', angle=50)
        o.add('Paint', tube([L([(s * 78, 58)], 4)[0], L([(s * 96, 62)], 46)[0], L([(s * 96, -62)], 46)[0], L([(s * 78, -58)], 4)[0]], 6, 10, 22))
        M = lambda q, h=0.0, s=s: face(A(q) + [s * 407, v(834)], h)
        o.add('Rubber', lathe([(37, -2), (38, 5), (41, 5), (42, 0), (42, -2)], M([(0, 0)])[0], (1, 0, .12), 40, True))
        o.add('Chrome', lathe([(35, -3), (35.5, 7), (37.5, 7), (38.5, 3), (38.5, -3)], M([(0, 0)])[0], (1, 0, .12), 40, True))
        o.add('LampBowl', lathe([(35, 1), (24, -3), (22, -4), (22, -6), (35.5, -1)], M([(0, 0)])[0], (1, 0, .12), 40, True))
        g, w = np.meshgrid(np.linspace(0, 1, 8), np.linspace(0, 2 * np.pi, 72, endpoint=False), indexing='ij')
        o.add('Lens', lathe([(35, 5), (31, 10), (25, 13), (25, 11), (30, 8), (34, 4)], M([(0, 0)])[0], (1, 0, .12), 40, True), 'Glass')
        o.add('LampAmber', disc(M, 26, lambda a, b: 9 + 12 * np.sqrt(np.maximum(1 - (a * a + b * b) / 27 ** 2, 0)) + .9 * np.cos(18 * np.arctan2(b, a)) * (np.hypot(a, b) > 14) + 1.6 * (np.hypot(a, b) < 9), 10, 72, 5), angle=30)
        # small clip with rubber below the turn lamp, holds the folded windscreen
        N = lambda q, h=0.0, s=s: face(A(q) + [s * 434, v(790)], h)
        o.add('Paint', plate(rounded(rect(-26, -6, 26, 8), 5), lambda q, h=0: N(q, np.asarray(h) + 2), 2.5, .8))
        o.add('Paint', tube([N([(-12, 4)], 2)[0], N([(-12, 16)], 10)[0], N([(12, 16)], 10)[0], N([(12, 4)], 2)[0]], 3, 8, 6))
        o.add('Rubber', plate(rounded(rect(-15, -13, 15, 1), 3), lambda q, h=0: N(q, np.asarray(h) + 14), 12, 2))
    # horn grille, heater intake with its flap
    J = lambda q, h=0.0: face(A(q) + [-260, v(834)], h)
    o.add('Paint', lathe([(40, -3), (40, 2), (43, 3), (46, 1), (46, -2)], J([(0, 0)])[0], (1, 0, .12), 36, True))
    o.add('Paint', k.mesh_wires(lambda q: np.hypot(*q.T) < 42, -42, -42, 42, 42, lambda q, h=0: J(q, np.asarray(h) - 1), 4.6, 1.1, 1), angle=20)
    o.add('Trim', plate(k.circle(r=36), lambda q, h=0: J(q, np.asarray(h) - 16), 6, 3))
    o.add('Paint', plate(k.circle(r=7), lambda q, h=0: J(q, np.asarray(h) + 1), 3, 1))
    G = lambda q, h=0.0: face(A(q) + [279, v(838)], h)
    o.add('Rubber', lathe([(58, -10), (59, 4), (63, 8), (70, 6), (73, 0), (73, -2)], G([(0, 0)])[0], (1, 0, .12), 44, True))
    o.add('Liner', plate(k.circle(r=62), lambda q, h=0: G(q, np.asarray(h) - 40), 2))
    o.add('Paint', plate(k.circle(r=58.5, n=44), lambda q, h=0: G(q, np.asarray(h) - 9), 2))
    a, b = np.meshgrid(np.linspace(-1, 1, 41), np.linspace(0, 1, 14), indexing='ij')      # hood shaped flap over the upper half
    yy, zz = a * np.sqrt(57 ** 2 - (63 * b - 6.0) ** 2 * (63 * b - 6 > 0) * .999), 63 * b - 6
    top = 17 * np.sqrt(np.maximum(1 - (yy / 60) ** 2 - (np.maximum(zz, 0) / 60) ** 2, 0)) + 1
    Q = lambda h: G(np.stack([yy.ravel(), zz.ravel()], 1), h.ravel()).reshape(a.shape + (3,))
    o.add('Paint', k.slab(Q(top), Q(top - 2)), angle=50, name='flap')
    for a in (-18, 0, 18):
        o.add('Liner', cyl(G([(a, -28)], -8)[0], G([(a, -28)], -4)[0], 5, 10))
    for f, r, d in ((J, 47, 34), (G, 70, 52)):                # covers behind horn and intake
        o.add('Paint', lathe([(r, -1.7), (r, -d), (r - 8, -d - 6), (1, -d - 6), (1, -d), (r - 10, -d), (r - 3, -d + 4), (r - 3, -1.7)], f([(0, 0)])[0], (1, 0, .12), 32, True))
    # sloping front plate with its ribs, badge panel
    at, s = along([FACE_TOP, HOOD_TOP], -1)
    S = s[-1]
    ribs = [y * q for y in (82, 210, 335, 458) for q in (-1, 1)]
    o.add('Paint', sheet(steps(0, S, (34, S - 34), 4, 60), steps(-646, 646, [y + e for y in ribs for e in (-12, 12)], 4, 90), at,
                         lambda u, w: np.max([6 * soft(k.box_d(u, w, 34, y - 12, S - 34, y + 12, 9), 4) for y in ribs], 0), 1.6), name='hood')
    d = k.unit([cx - bx, 0, cz - bz])
    hood = lambda o_: k.frame((bx + d[0] * o_, 0, bz + d[2] * o_), (0, 1, 0), d)      # (y, up the slope)
    badge(o, hood(198), hood(122), None)
    for y in (-548, 0, 548):                                  # rubber rests for the folded windscreen
        q = hood(46)
        o.add('Paint', plate(rounded(rect(y - 44, -20, y + 44, 20), 5), lambda p, h=0, q=q: q(p, np.asarray(h) + 20), 22, 2))
        o.add('Rubber', plate(rounded(rect(y - 38, -15, y + 38, 15), 5), lambda p, h=0, q=q: q(p, np.asarray(h) + 36), 17, 3))
        for e in (-16, 16):
            o.add('Liner', plate(k.circle(y + e, 0, 5, 12), lambda p, h=0, q=q: q(p, np.asarray(h) + 36.4), 1))
    # side plates
    side = [(1474, 770), (1452, 948), HOOD_TOP, (1161, 1169), (1180, 1122), (1225, 921), (1258, 770)]
    o.add('Paint', plate(rounded(side, [2, 6, 3, 4, 10, 30, 2]), XZ(649), 2, .6), mirror=True, name='cowl side')
    o.add('Paint', bar([(1161, 640, 1172), (1180, 640, 1122), (1225, 640, 921), (1258, 640, 768)], 20, 14, up=(0, 1, 0)), mirror=True)
    o.add('Paint', bar([(1160, -640, 1189), (1160, 640, 1189)], 30, 22), name='cowl top beam')
    o.add('Paint', plate(rounded([(1236, 1130), (1192, 1236), (1160, 1240), (1160, 1160), (1186, 1118)], 8), XZ(652.5), 3.5, 1), mirror=True)
    for x, z in ((1206, 1140), (1184, 1190)):
        o.add('Steel', bolt((x, 652.5, z), (0, 1, 0), 6, 4), mirror=True)
    # skirt sides below the rail
    sk = [(1462, 716), (1462, 692), (1449, 612), (1430, 594), (1156, 459), (1120, 455), (1104, 482), (1050, 592), (945, 682), (900, 716)]
    beads = [slotted((1371, 617), (1082, 611), 9), slotted((1290, 555), (1138, 545), 9)]
    o.add('Paint', plate(rounded(sk, [0, 6, 22, 22, 26, 26, 30, 60, 60, 0]), narrow(XZ(651)), 2, .7, [k.circle(1130, 485, 15, 20)]), mirror=True, name='skirt side')
    for b in beads:
        o.add('Paint', plate(b, narrow(XZ(655)), 5, 4), mirror=True)
    o.add('Paint', lathe([(15, -40), (15, 1), (20, 2), (20, -1), (17, -3), (17, -40)], (1130, 606, 485), (0, 1, -.9), 24, True), mirror=True)
    # towing bracket in the middle
    o.add('Paint', bar([(1512, 0, 768), (1520, 0, 740), (1516, 0, 690), (1474, 0, 610)], 24, 10, 20, up=(1, 0, 0)))
    o.add('Paint', bar([(1470, 0, 770), (1516, 0, 770)], 40, 6))


def slotted(a, b, r):
    a, b = A(a), A(b)
    d = k.unit(b - a)
    n = np.array([-d[1], d[0]])
    t = np.linspace(-np.pi / 2, np.pi / 2, 7)
    return np.concatenate([b + r * (np.cos(t)[:, None] * d + np.sin(t)[:, None] * n), a - r * (np.cos(t)[:, None] * d + np.sin(t)[:, None] * n)])


def badge(o, rings, name, _):
    """Two round emblems, painted over like on the army car, and the name plate below."""
    big, low = rings, name                                    # drawn 192 wide, 148 on the car
    rings, name = (lambda q, h=0.0: big(A(q) * .77, h)), (lambda q, h=0.0: low(A(q) * [.9, .8], h))
    for y, kind in ((-47, 'S'), (47, 'P')):                   # seen from ahead the Steyr ring is on the left
        o.add('Paint', plate(k.circle(y, 0, 49, 48), lambda q, h=0: rings(q, np.asarray(h) + 5), 6, 1.2), 'Badges')
        L = lambda q, h=0.0, y=y: rings(np.stack([y + A(q)[:, 0], A(q)[:, 1]], 1), np.asarray(h) + 6.8)
        if kind == 'S':
            for r in (47, 41, 35, 29):
                for a in range(4):                            # target rings, open at the cross
                    t = np.radians(a * 90 + 5 + np.linspace(0, 80, 9))
                    q = np.concatenate([np.stack([r * np.cos(t), r * np.sin(t)], 1), np.stack([(r - 3) * np.cos(t[::-1]), (r - 3) * np.sin(t[::-1])], 1)])
                    o.add('Paint', plate(q, L, 2.2, .6), 'Badges')
            o.add('Paint', k.text('STEYR', 22, L, 1.0, 2.2, 1.2, .58), 'Badges')
        else:
            o.add('Paint', plate(k.circle(r=47, n=48), L, 2.2, .6, [k.circle(r=44, n=48)]), 'Badges')
            o.add('Paint', k.text('PUCH', 15, lambda q, h=0: L(A(q) + [0, 19], h), 1.2, 2.2, 1.5, 1.1), 'Badges')
            sh = rounded([(-29, 9), (29, 9), (29, -12), (18, -28), (0, -38), (-18, -28), (-29, -12)], 4)
            o.add('Paint', plate(sh, L, 2.2, .5, [k.inset(sh, 2)]), 'Badges')
            o.add('Paint', plate(rect(-1, -36, 1, 8), L, 2, .3), 'Badges')
            o.add('Paint', plate(rect(-28, -13, 28, -11), L, 2, .3), 'Badges')
            for i in range(6):
                for q in ([(-27 + i * 4.4, 7), (-25.4 + i * 4.4, 7), (-25.4 + i * 4.4, -9.5), (-27 + i * 4.4, -9.5)], [(3 + i * 3.6, -14), (4.4 + i * 3.6, -14), (4.4 + i * 3.6, -31 + i * 3), (3 + i * 3.6, -31 + i * 3)]):
                    o.add('Paint', plate(q, L, 2, .3), 'Badges')
    N = lambda q, h=0.0: name(q, np.asarray(h) + 5)
    o.add('Paint', plate(rounded(rect(-82, -15, 82, 15), 3), N, 6, 1), 'Badges')
    o.add('Paint', k.text('HAFLINGER', 20, lambda q, h=0: N(q, np.asarray(h) + 1.8), 1.3, 2.2, 1.9, .95), 'Badges')


# ---- windscreen, folds forward on its lower edge
def windscreen(o):
    d = k.unit([WS_TOP[0] - WS_BOT[0], 0, WS_TOP[1] - WS_BOT[1]])
    W = k.frame((WS_BOT[0], 0, WS_BOT[1]), (0, 1, 0), d)
    H = np.hypot(WS_TOP[0] - WS_BOT[0], WS_TOP[1] - WS_BOT[1])
    panes = [rounded([(s * 21, 43), (s * 594, 43), (s * 555, 406), (s * 21, 406)], 9) for s in (1, -1)]
    o.add('Paint', plate(rounded([(-632, 0), (632, 0), (590, H), (-590, H)], 5), W, 27, 2.5, panes, 2.5), 'Windscreen', name='windscreen')
    for q in panes:
        o.add('Rubber', plate(k.inset(q, -5), lambda p, h=0: W(p, np.asarray(h) + 2), 31, 2, [k.inset(q, 9)], 2), 'Windscreen')
        o.add('Glass', plate(k.inset(q, 5), lambda p, h=0: W(p, np.asarray(h) - 10), 5), 'WindscreenGlass')
    for y in (-562, -375, -187, 0, 187, 375, 562):            # loops for the canvas
        o.add('Paint', tube([W([(y - 14, H - 1)], -10)[0], W([(y - 14, H + 11)], -10)[0], W([(y + 14, H + 11)], -10)[0], W([(y + 14, H - 1)], -10)[0]], 2.4, 7, 5), 'Windscreen')
    for s in (1, -1):
        w = lambda y, z, h, s=s: W([(s * y, z)], h)[0]
        o.add('Trim', lathe([(12, 0), (12, 8), (8, 18), (0, 20)], w(212, 12, 0), k.unit([d[2], 0, -d[0]]), 16), 'Windscreen')
        o.add('Trim', bar([w(212, 12, 14), w(260, 32, 20), w(330, 60, 18), w(412, 88, 13)], 10, 5, 20, up=(1, 0, .2)), 'Windscreen')
        o.add('Trim', bar([w(556, 96, 10), w(412, 84, 11), w(264, 58, 10)], 8, 6, 60, up=(1, 0, .2)), 'Windscreen')
        o.add('Rubber', bar([w(560, 95, 4), w(412, 82, 4), w(260, 56, 4)], 3, 9, 60, up=(1, 0, .2)), 'Windscreen')
        o.add('Paint', cyl((1158, s * 560, 1203), (1158, s * 640, 1203), 9, 14), 'Windscreen')
    o.add('Rubber', bar([(1152, -628, 1203), (1152, 628, 1203)], 34, 7), 'Body')
    # wiper motor on the left of the middle, seen from the seats
    o.add('Plastic', plate(rounded(rect(-50, -30, 22, 40), 12), lambda q, h=0: W(A(q) + [-20, 40], np.asarray(h) - 30), 66, 6, back_bevel=8), 'Windscreen')
    # round mirrors on the hinge posts
    for s in (1, -1):
        c = A((1117, s * 735, 1281))
        n = k.unit([-1, -s * .6, .05])
        o.add('Paint', lathe([(66, 0), (67, 5), (60, 16), (40, 28), (12, 35), (0, 36)], c, -n, 40), 'Body')
        o.add('Mirror', lathe([(62, 0), (62, 1.5), (0, 3)], c, n, 40), 'Body')
        o.add('Rubber', lathe([(61, 0), (64, 3), (68, 1), (68, -3), (64, -4)], c, n, 40, True), 'Body')
        o.add('Trim', tube([c - n * 34, c - n * 52 + [0, -s * 12, -8], (1158, s * 700, 1216), (1168, s * 676, 1186), (1172, s * 676, 1100)], 6, 10, 26), 'Body')
        o.add('Paint', cyl((1172, s * 676, 1090), (1172, s * 676, 1176), 14, 18, 3), 'Body')
        for z in (1105, 1160):
            o.add('Paint', box((1160, min(s * 650, s * 676), z - 8), (1184, max(s * 650, s * 676), z + 8), 2), 'Body')


# ---- folding boards
def latch(o, at, group, mirror=False):
    """Toggle fastener: riveted base, ring, hook. at(u, v, height)."""
    small = at
    at = lambda q, h=0.0: small(A(q) * 1.3, np.asarray(h) * 1.45)
    g = lambda q: [at(A([p[:2]]), p[2])[0] for p in q]
    o.add('Paint', plate(rounded(rect(-15, -26, 15, 30), 5), lambda q, h=0: at(q, np.asarray(h) + 2.5), 3, 1), group, mirror)
    for a, b in ((-10, -20), (10, -20), (-10, 24), (10, 24)):
        o.add('Paint', disc(lambda q, h=0, a=a, b=b: at(A(q) + [a, b], np.asarray(h) + 2.4), 3, lambda x, y: 1.8 - .16 * (x * x + y * y), 2, 8, 2), group, mirror)
    o.add('Paint', tube(g([(0, 26, 2), (0, 32, 12), (1, 24, 21), (2, 2, 23), (1, -16, 17), (0, -30, 7), (0, -42, 9)]), 5.4, 10, 12, seg=4), group, mirror)
    a = np.linspace(0, 2 * np.pi, 16, endpoint=False)
    o.add('Paint', tube(g([(10 * np.cos(t), -12 + 9 * np.sin(t), 13 + 4 * np.cos(t)) for t in a]), 2.6, 7, closed=True), group, mirror)
    for a in (-6, 6):
        o.add('Paint', plate(rounded([(2, -24), (12, -20), (15, -6), (10, 4), (2, 6)], 3), k.frame(at([(a, 0)], 0)[0], at([(a, 0)], 1)[0] - at([(a, 0)], 0)[0], at([(a, 1)], 0)[0] - at([(a, 0)], 0)[0]), 3, .5), group, mirror)


def board(o, at, u0, u1, v0, v1, centres, half, zc, latches, group, mirror):
    """Pressed board: raised rim, row of raised fields. at(points, height) with points (u, v)."""
    def h(u, v):
        z = 9 * (1 - soft(k.box_d(u, v, u0 + 15, v0 + 22, u1 - 15, v1 - 17, 4), 3))
        for c in centres:
            z = np.maximum(z, 7 * soft(k.box_d(u, v, c - half[0], zc - half[1], c + half[0], zc + half[1], 14), 4.5))
        return z
    us = steps(u0, u1, [u0 + 15, u1 - 15] + [c + e for c in centres for e in (-half[0], -half[0] + 9, half[0] - 9, half[0])], 4)
    vs = steps(v0, v1, [v0 + 22, v1 - 17, zc - half[1], zc - half[1] + 9, zc + half[1] - 9, zc + half[1]], 4)
    o.add('Paint', sheet(us, vs, lambda u, v, z: at(np.stack([u.ravel(), v.ravel()], 1), z.ravel()).reshape(u.shape + (3,)), h, 1.8), group, mirror, name='board')
    P = lambda q: [at(A([p[:2]]), p[2])[0] for p in q]
    o.add('Paint', tube(P([(u0, v1 - 4, 2), (u1, v1 - 4, 2)]), 7.5, 10), group, mirror)
    o.add('Paint', plate(rect(u0, v0 - 13, u1, v0 + 9), lambda q, z=0: at(q, np.asarray(z) + 14), 20, 3), group, mirror)
    for i in latches:
        latch(o, lambda q, z=0, c=centres[i]: at(A(q) + [c, zc], np.asarray(z) + 7), group, mirror)
        I = lambda q, z=0, c=centres[i]: at(A(q) + [c, zc + 4], 5.1 - np.asarray(z))      # backing plate on the inside
        o.add('Paint', plate(rounded(rect(-27, -24, 27, 24), 4), lambda q, z=0: I(q, np.asarray(z) + 3), 4, .8), group, mirror)
        for a, b in ((-17, -14), (17, -14), (-17, 14), (17, 14)):
            o.add('Paint', bolt(I([(a, b)], 3)[0], I([(a, b)], 4)[0] - I([(a, b)], 3)[0], 5, 4, False), group, mirror)
    for u in (u0 + 120, (u0 + u1) / 2, u1 - 120):
        o.add('Paint', cyl(at(A([(u - 26, v0 - 7)]), 8)[0], at(A([(u + 26, v0 - 7)]), 8)[0], 6, 12), group, mirror)
        o.add('Steel', cyl(at(A([(u - 30, v0 - 7)]), 8)[0], at(A([(u + 30, v0 - 7)]), 8)[0], 2.6, 8), group, mirror)


def boards(o):
    board(o, XZ(650), -1284, 230, 798, 983, [146 - 102 * i for i in range(14)], (45, 53), 868, (0, 2, 5, 8, 11, 13), 'BoardL', 'LR')
    board(o, YZ(-1304, -1), -650, 650, 830, 988, [558 - 101.5 * i for i in range(12)], (38, 39), 910, (0, 3, 8, 11), 'Boot', False)
    for y in (662, -662):                                     # corner pins that hold the boards
        o.add('Paint', bar([(-1296, y * .985, 800), (-1296, y * .985, 984)], 16, 14, up=(1, 0, 0)))
        o.add('Paint', bar([(236, y * .985, 782), (236, y * .985, 960)], 8, 22, up=(1, 0, 0)))


def hoop(o):
    side = [(640, 762), (657, 1198), (604, 1680), (580, 1712)]
    pts = [(270, y, z) for y, z in [(640, 762), (657, 1198), (600, 1708), (0, 1720)]]
    o.add('Paint', bar(pts + [(270, -y, z) for _, y, z in pts[-2::-1]], 36, 40, [0, 50, 48, 0, 48, 50, 0], up=(1, 0, 0), r=5, seg=7), name='hoop')
    o.add('Paint', box((236, 618, DECK), (304, 660, DECK + 12), 2), mirror=True)
    o.add('Paint', tube([(243, -655, 1142), (243, 655, 1142)], 14, 14))
    o.add('Paint', tube([(247, 520, 1138), (252, 34, 748)], 13, 14), mirror=True)
    o.add('Paint', plate(rounded(rect(228, -70, 276, 70), 8), XY(DECK + 13), 6, 1.5))
    o.add('Paint', tube([(270, 388, 1696), (270, 610, 1486)], 11, 12), mirror=True)
    o.add('Paint', tube([(288, 645, 1296), (380, 645, 1030), (466, 645, 776)], 13, 14, 60), mirror=True)
    o.add('Paint', tube([(262, 628, 1240), (205, 628, 1276), (168, 628, 1262), (168, 628, 1160), (250, 628, 1146)], 10, 12, 22), mirror=True)
    # canvas bow folded on top
    o.add('Paint', tube([(262, 560, 1668), (252, 180, 1716), (250, 60, 1738), (252, -70, 1730)], 8, 10, 60), mirror=True)
    o.add('Paint', bar([(256, -44, 1742), (256, 44, 1734)], 26, 12))
    o.add('Steel', bolt((256, 0, 1744), (0, 0, 1), 7, 6))


# ---- boxes below the platform
def lid(o, x0, x1, z0, z1, y=645, mirror=False):
    r = rounded(rect(x0, z0, x1, z1), 20)
    o.add('Paint', box((x0 + 4, 330, z0 + 4), (x1 - 4, y - 14, z1), 3), mirror=mirror)
    f = lambda u, v: 7 * soft(k.box_d(u, v, x0 + 18, z0 + 18, x1 - 18, z1 - 18, 14), 4)
    o.add('Paint', plate(r, XZ(y), 12, 4), mirror=mirror)
    o.add('Paint', plate(k.inset(r, 16), XZ(y + 3), 5, 3), mirror=mirror)
    for x in (x0 + 45, x1 - 45):
        o.add('Paint', cyl((x - 18, y - 2, z0 - 2), (x + 18, y - 2, z0 - 2), 5, 10), mirror=mirror)


def strap(o, x, z0, z1, y):
    """Flat hasp with pin and chain."""
    o.add('Paint', bar([(x, y + 6, z1), (x, y + 9, (z0 + z1) / 2), (x, y + 5, z0)], 40, 4, 40, up=(0, 1, 0)))
    o.add('Steel', cyl((x, y, z1 - 40), (x, y + 24, z1 - 40), 5, 10))
    for i in range(9):
        a = i / 8
        c = A((x - 8 - 14 * np.sin(a * 3.1), y + 16, z1 - 44 - 62 * a))
        d = A((0, .5, .86)) if i % 2 else A((.5, .5, .8))
        o.add('Steel', tube([c + 7 * (np.cos(t) * k.unit(d) * 1.2 + np.sin(t) * k.unit(np.cross(d, (1, .3, 0))) * .7) for t in np.linspace(0, 2 * np.pi, 8, endpoint=False)], 1.5, 5, closed=True))


def boxes(o):
    # wheel arch panel behind the front wheel, with two posts; the fuel tank stands behind it
    arc = [(530, 716), (503, 689), (447, 619), (412, 520), (405, 424), (232, 422), (232, 716)]
    o.add('Paint', plate(rounded(arc, [0, 30, 60, 60, 4, 4, 0]), XZ(648), 2, .7), name='arch')
    at, s = along([(540, 724), (503, 689), (447, 619), (412, 520), (405, 424)])
    o.add('Paint', sheet(np.unique(np.concatenate([s, steps(0, s[-1], (), 3, 30)])), steps(330, 648, (), 3, 110), at, 0, 2))
    for x in (352, 262):
        o.add('Paint', bar([(x, 652, 430), (x, 652, 716)], 22, 12, up=(0, 1, 0)))
    o.add('Paint', box((236, 300, 430), (398, 640, 712), 14))
    # open tool rack with its tube guard
    o.add('Paint', box((-134, 612.5, 598), (206, 640, 712), 4))
    o.add('Paint', plate(rounded(rect(-134, 598, 206, 712), 6), XZ(645), 6, 2))
    o.add('Paint', plate(k.slot(-104, 176, 617, 13), XZ(650), 6, 5))
    o.add('Paint', tube([(70, 652, 690), (70, 662, 676), (120, 662, 676), (120, 652, 690)], 3.5, 8, 6))
    for z in (560, 504, 448):
        o.add('Rust', tube([(-118, 560, z), (180, 560, z), (196, 610, z), (180, 626, z), (-118, 626, z)], 15, 12, 18))
    o.add('Rust', tube([(186, 600, 575), (186, 600, 434)], 15, 12))
    o.add('Paint', box((-136, 340, 420), (208, 640, 428), 2))
    strap(o, -36, 410, 646, 640)
    lid(o, -412, -158, 440, 708)
    strap(o, -285, 600, 700, 646)
    # right side: two lockers above, spare wheel lying below them
    for x0, x1 in ((-420, -196), (127, 411)):
        o.add('Paint', box((x0, -640, 598), (x1, -330, 712), 4))
        o.add('Paint', plate(rounded(rect(x0, 600, x1, 712), 10), XZ(-645, -1), 6, 3))
    o.add('Chassis', bar([(200, -655, 600), (200, -668, 580), (200, -668, 420), (200, -380, 410), (200, -90, 414), (200, -78, 700)], 5, 40, 20, up=(1, 0, 0)), name='spare carrier')
    o.add('Steel', bolt((200, -380, 416), (0, 0, 1), 12, 18))
    # engine room: rear wall round the lid, sides, lamp plates
    hole = rounded(rect(-357, 474, 357, 760), 10)
    o.add('Paint', plate(rounded([(-418, 418), (418, 418), (430, 470), (430, 768), (-430, 768), (-430, 470)], [16, 16, 30, 0, 0, 30]), YZ(-1290, -1), 2, .8, [rounded(rect(-357, 474, 357, 756), 10)]), name='rear wall')
    o.add('Paint', plate(rounded([(-1291, 420), (-1200, 388), (-1108, 417), (-1084, 560), (-1084, 758), (-1291, 758)], [20, 40, 40, 30, 0, 0]), XZ(428), 2, .7), mirror=True)
    for s in (1, -1):                                        # dark inner walls of the engine room
        o.add('Chassis', box((-1284, min(s * 418, s * 424), 446), (-826, max(s * 418, s * 424), 757), 1))
    o.add('Chassis', box((-832, -424, 520), (-826, 424, 757), 1))
    o.add('Paint', bar([(-1291, -412, 424), (-1291, 412, 424)], 20, 24, r=6))
    o.add('Paint', plate(rounded(rect(-62, 416, 62, 458), 6), YZ(-1304, -1), 6, 1.5, [k.slot(-10, 10, 437, 7)]))      # towing jaw
    for y in (-42, 42):
        o.add('Paint', bolt((-1304, y, 437), (-1, 0, 0), 8, 6))
    o.add('Paint', plate(rounded([(430, 714), (640, 714), (640, 632), (566, 524), (430, 500)], [0, 0, 20, 30, 0]), YZ(-1286, -1), 2.5, .8), mirror=True)


def engine_lid(o):
    G = 'Bonnet'
    at = YZ(-1294, -1)
    win = [rounded(rect(27, 636, 320, 738), 10), rounded(rect(-319, 636, -23, 738), 10)]
    o.add('Paint', plate(rounded(rect(-352, 480, 352, 752), 8), at, 2, .8, win), G, name='engine lid')
    o.add('Paint', plate(rounded(rect(-352, 480, 352, 752), 8), at, 14, 1, [rounded(rect(-340, 492, 340, 740), 8)]), G)
    for w in win:
        lo, hi = w.min(0), w.max(0)
        o.add('Paint', k.mesh_wires(lambda q, w=w: k.box_d(q[:, 0], q[:, 1], lo[0], lo[1], hi[0], hi[1], 10) < 2, *lo, *hi, lambda q, h=0: at(q, np.asarray(h) - 2), 8, 1.6, 1), G, angle=20)
        o.add('Paint', plate(k.inset(w, -5), lambda q, h=0: at(q, np.asarray(h) + 2.5), 3, 1.5, [k.inset(w, 2)]), G)
    o.add('Paint', plate(rounded(rect(30, 505, 215, 615), 12), lambda q, h=0: at(q, np.asarray(h) + 5), 6, 4), G)
    o.add('Paint', plate(rounded(rect(232, 540, 330, 640), 12), lambda q, h=0: at(q, np.asarray(h) + 5), 6, 4), G)
    o.add('Paint', bar([(-1300, 252, 676), (-1312, 252, 640), (-1312, 252, 510), (-1300, 252, 478)], 26, 4, 12, up=(1, 0, 0)), G)
    o.add('Paint', bar([(-1300, -4, 716), (-1322, -4, 712), (-1332, 4, 664), (-1318, 12, 612), (-1300, 14, 606)], 27, 6, 14, up=(1, 0, 0)), G)
    for y in (-230, 180):
        o.add('Paint', cyl((-1300, y - 34, 474), (-1300, y + 34, 474), 6, 12), G)
    # licence plate, black on white, two lines, period South Tyrol
    c = lambda q, h=0.0: YZ(-1322, -1)(A(q) * [-1, 1] + [-178, 562], h)
    o.add('PlateBlack', plate(rounded(rect(-137, -80, 137, 80), 8), c, 2, .6), 'BonnetBadges')
    o.add('PlateWhite', k.text('BZ', 52, lambda q, h=0: c(A(q) + [0, 40], np.asarray(h) + .8), .85, 1.2, 1.9), 'BonnetBadges')
    o.add('PlateWhite', k.text('134726', 52, lambda q, h=0: c(A(q) + [0, -34], np.asarray(h) + .8), .85, 1.2, 1.35, .82), 'BonnetBadges')
    for y in (-250, -106):
        o.add('Paint', bar([(-1294, y, 610), (-1320.8, y, 610)], 14, 14), G)


def tail_lamps(o):
    for s in (1, -1):
        c = lambda q, h=0.0, s=s: YZ(-1300, -1)(A(q) + [s * 558, 640], h)
        o.add('Rubber', lathe([(0, 16), (54, 16), (58, 12), (58, -6), (52, -12), (0, -12)], c([(0, 0)])[0], (-1, 0, 0), 40))
        dome = lambda a, b: 30 - 14 * ((a * a + b * b) / 52 ** 2) + .8 * np.abs(np.sin(b * .5))
        for up, mat in ((1, 'LampAmber'), (-1, 'LampRed')):
            t = np.linspace(0, np.pi, 25)
            us, vs = np.linspace(0, 1, 13), np.linspace(-1, 1, 25)

            def at(u, v, h, up=up):
                b = up * (1 + 51 * u)
                a = v * np.sqrt(np.maximum(52.0 ** 2 - b * b, 4))
                q = c(np.stack([a.ravel(), b.ravel()], 1), (dome(a, b) + h).ravel())
                return q.reshape(u.shape + (3,))
            o.add(mat, sheet(us, vs, at, 0.0, 12), angle=30)
        e = lambda q, h=0.0, s=s: YZ(-1290, -1)(A(q) + [s * 495, 571], h)
        o.add('Trim', lathe([(0, 10), (27, 10), (29, 7), (29, 0), (0, 0)], e([(0, 0)])[0], (-1, 0, 0), 28))
        o.add('LampAmber' if s > 0 else 'LampRed', disc(e, 25, lambda a, b: 16 - 4 * (a * a + b * b) / 625 + .7 * np.sin(a) * np.sin(b), 8, 32, 5), angle=20)


def guards(o):
    f = 'BumperF'
    o.add('Paint', tube([(1558, -606, 722), (1558, 606, 722)], 22, 18), f)
    for s in (1, -1):
        o.add('Paint', k.lathe([(22, 0), (21, 8), (14, 16), (0, 20)], (1558, s * 606, 722), (0, s, 0), 18), f)
        o.add('Paint', tube([(1474, s * 334, 868), (1560, s * 342, 868), (1586, s * 354, 800), (1586, s * 356, 660), (1560, s * 350, 590), (1452, s * 344, 604)], 17, 16, 44, seg=7), f)
        o.add('Paint', plate(k.circle(0, 0, 27, 20), k.frame((1467, s * 334, 868), (0, 1, 0), (-.12, 0, 1)), 5, 1.5), f)
        for y in (250, 520):
            o.add('Paint', bar([(1508, s * y, 740), (1540, s * y, 728)], 40, 24), f)
    r = 'BumperR'
    for s in (1, -1):
        o.add('Paint', tube([(-1322, s * 404, 880 - 90), (-1360, s * 418, 866), (-1376, s * 432, 820), (-1376, s * 434, 548), (-1360, s * 436, 500), (-1292, s * 436, 494)], 18, 16, 36, seg=7), r)
        o.add('Paint', tube([(-1310, s * 636, 712), (-1346, s * 634, 690), (-1346, s * 634, 620), (-1346, s * 560, 510), (-1370, s * 440, 505)], 10, 12, 26), r)
        o.add('Paint', plate(k.circle(0, 0, 27, 20), k.frame((-1324, s * 404, 790), (0, 1, 0), (0, 0, 1)), 5, 1.5), r)


def label(o, at, w, h, rows, dark='PlateBlack'):
    """Small data plate: light rim, rows of short strokes as writing."""
    o.add('PlateWhite', plate(rounded(rect(-w / 2, -h / 2, w / 2, h / 2), 2), at, 1), 'Badges')
    o.add(dark, plate(rounded(rect(-w / 2 + 1.5, -h / 2 + 1.5, w / 2 - 1.5, h / 2 - 1.5), 1.5), lambda q, z=0: at(q, np.asarray(z) + .4), .8), 'Badges')
    rng = np.random.default_rng(int(w * 7 + h))
    for i in range(rows):
        b = h / 2 - 5 - i * (h - 9) / max(rows - 1, 1)
        x = -w / 2 + 5
        while x < w / 2 - 8:
            l = min(rng.uniform(4, 13), w / 2 - 5 - x)
            o.add('PlateWhite', plate(rect(x, b - .7, x + l, b + .7), lambda q, z=0: at(q, np.asarray(z) + .7), .6), 'Badges')
            x += l + 2.5


def labels(o):
    label(o, lambda q, h=0: XZ(650.6)(A(q) * [-1, 1] + [1351, 809], h), 68, 44, 4)


def build(o):
    for f in (platform, hump, rear_seats, cowl, windscreen, boards, hoop, boxes, engine_lid, tail_lamps, guards, labels):
        f(o)


HINGES = dict(BoardL=(-527, 668, 788), BoardR=(-527, -668, 788), Boot=(-1318, 0, 820), Windscreen=(1158, 0, 1203), WindscreenGlass=(1158, 0, 1203),
              Bonnet=(-1300, 0, 474), BonnetBadges=(-1300, 0, 474), BumperF=(1545, 0, 730), BumperR=(-1350, 0, 690))
