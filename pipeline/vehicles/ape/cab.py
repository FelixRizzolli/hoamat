"""Cab: sheet metal, doors, glass, lamp surround, nose cowl, sill mouldings, roof and fittings."""
import numpy as np

import geo
import skin
from geo import sdf, line
from kit import (arr, base, bend, box, moved, circle, cut, flange, grad, grid, letters, plane, relief, rod, rot, rrect, slab, soft, turned, frame_to)
from skin import field, fascia, cowl, step, smax

DOORS = 'DoorF#'                                   # left and right door are meshes of their own
SHEET = 20                                         # distance of the inner skin
S2 = lambda p: np.stack([p[:, 0], p[:, 2]], 1)
F2 = lambda p: np.stack([np.abs(p[:, 1]), p[:, 2]], 1)

WINDOW = geo.smooth([(306, 1476), (305, 1072), (655, 997), (706, 1003), (742, 1042), (791, 1122), (789, 1150), (591, 1479)], 26, 5)
SCREEN = arr([(0, 1085), (419, 1083), (394, 1315), (371, 1520), (0, 1545), (-371, 1520), (-394, 1315), (-419, 1083)])
REARWIN = rrect(-15, 1339, 470, 226, 44, 7)
DOOR = arr([(291, 1520), (291, 1083), (282, 832), (281, 472), (280, 254), (854, 254), (854, 300), (857, 486), (861, 667), (865, 847), (866, 1025), (840, 1118), (813, 1177), (601, 1500), (590, 1520)])
SILL_DOOR = arr([(285, 405), (285, 249), (851, 244), (853, 397)])
SILL_NOSE = geo.smooth([(872, 402), (872, 246), (912, 247), (978, 268), (1040, 299), (1090, 320), (1130, 334), (1200, 352), (1200, 399)], 10)
FASCIA = arr([(886, 817), (886, 763), (938, 756), (962, 747), (982, 731), (1000, 704), (1014, 676), (1030, 655), (1052, 640), (1085, 631), (1156, 627), (1300, 627), (1300, 823), (1100, 821)])
AMBER = geo.smooth([(576, 775), (577, 752), (601, 726), (644, 684), (690, 654), (735, 654), (760, 676), (758, 757), (744, 777)], 19, 6)
LAMP = rrect(281, 714, 188, 112, 15, 5)
GRILLE = geo.smooth([(-149, 641), (149, 641), (142, 702), (126, 726), (0, 733), (-126, 726), (-142, 702)], 7, 3)
rim = lambda y: 1522 - 14 * np.minimum(np.abs(y) / 405, 1.05) ** 2


def lim(s, *c):
    for k in c:
        s = np.maximum(s, k)
    return s


r_window = lambda p: lim(sdf(WINDOW, S2(p)), 330 - p[:, 1])
r_screen = lambda p: lim(sdf(SCREEN, F2(p)), 560 - p[:, 0])
r_rear = lambda p: lim(sdf(REARWIN, p[:, 1:]), p[:, 0] - 210)
r_top = lambda p: rim(p[:, 1]) - 4 - p[:, 2]
g_door = lambda p: lim(np.abs(sdf(DOOR, S2(p))) - np.where(p[:, 0] < 400, 4.5, 2.6), 330 - p[:, 1])
r_door = lambda p: lim(sdf(DOOR, S2(p)), 330 - p[:, 1])
r_sill = lambda p: lim(sdf(SILL_DOOR, S2(p)), 330 - p[:, 1])
r_nose = lambda p: lim(sdf(SILL_NOSE, S2(p)), 262 - p[:, 1])
r_fascia = lambda p: sdf(FASCIA, S2(p))
r_amber = lambda p: lim(sdf(AMBER, np.stack([p[:, 0] - np.abs(p[:, 1]), p[:, 2]], 1)), 300 - p[:, 1])
r_lamp = lambda p: lim(sdf(LAMP, F2(p)), 1080 - p[:, 0])
r_grille = lambda p: lim(sdf(GRILLE, F2(p)), 1100 - p[:, 0])


def on(view, f=field, side=1):
    """S for slab: 2D points (x, z) on the flank, (y, z) on the front, or (y, z) on the rear wall."""
    def S(q, h):
        q, h = arr(q), np.reshape(h, (-1, 1))
        n = len(q)
        if view == 'side':
            o, d = np.stack([q[:, 0], np.full(n, 700. * side), q[:, 1]], 1), arr([0, -side, 0])
        elif view == 'front':
            o, d = np.stack([np.full(n, 1500.), q[:, 0], q[:, 1]], 1), arr([-1, 0, 0])
        else:
            o, d = np.stack([np.full(n, -200.), q[:, 0], q[:, 1]], 1), arr([1, 0, 0])
        p, _ = skin.cast(o, np.tile(d, (n, 1)), 0, 1000, f, 400)
        k = skin.normals(p, f)
        if view == 'side':
            k *= [1, 1, 1]
        return p + k * h
    return S


def half(m):
    """Left half, cut exactly along the middle."""
    a, _ = cut(m, lambda p: -p[:, 1], 1e-6)
    a.p[np.abs(a.p[:, 1]) < 1e-3, 1] = 0
    return a


def shell(out):
    near = [r_window, r_screen, r_rear, g_door, r_sill, r_nose, lambda p: p[:, 2] - skin.BELT, r_top]
    m = half(base(field, (90, -40, 225), (1260, 520, 1575), 38, near, 19, bends=3))
    # vertices along both edges of every pressed shape
    only = lambda c, l: np.where(c, l, 99 * np.sign(l + 1e-9))
    for a in [v for r in skin.RIBS for v in r]:
        for d in (-5, 0, 5):
            m.split(lambda p: only((p[:, 0] < 125) & (p[:, 1] < 275), p[:, 2] - a - d), .2)
    for d in (-5, 0, 5):
        m.split(lambda p: only(p[:, 0] < 125, p[:, 1] - 250 - d), .2)
        for x in (147, 199):
            m.split(lambda p: only((p[:, 1] > 300) & (p[:, 0] < 215) & (p[:, 2] < 1465), p[:, 0] - x - d), .2)
        m.split(lambda p: only((p[:, 1] > 300) & (p[:, 0] < 215), p[:, 2] - 1455 - d), .2)
    door = lambda p: (p[:, 1] > 380) & (p[:, 2] < 1010) & (p[:, 0] > 295) & (p[:, 0] < 840)
    for d in (-2.5, 0, 2.5):
        m.split(lambda p: only(door(p), 319 + (p[:, 2] - 420) * .012 - p[:, 0] - d), .2)
        m.split(lambda p: only(door(p), p[:, 0] - 818 - d), .2)
        m.split(lambda p: only(door(p), 418 - p[:, 2] - d), .2)
    for z in (992, 996, 1000):
        m.split(lambda p: np.where(p[:, 0] > 900, p[:, 2] - z, 99.), .3)
    mid = np.abs(m.p[:, 1]) < 1e-6
    m.p = skin.project(m.p, steps=4, f=field)              # the new points belong on the pressed surface
    m.p[mid, 1] = 0
    top, m = cut(m, r_top)
    win, m = cut(m, r_window)
    scr, m = cut(m, r_screen)
    rear, m = cut(m, r_rear)
    sill, m = cut(m, r_sill)
    m.split(lambda p: np.where(p[:, 1] > 330, sdf(DOOR, S2(p)), 99.), .1)
    gap, m = cut(m, g_door)
    door, m = cut(m, r_door)
    # room for the headlamps
    behind = lambda p: r_lamp(p) - 26
    m.split(behind)
    _, m = cut(m, behind)
    # the floor from below and the wheel housing carry road dirt
    low = lambda p: np.where(p[:, 2] < 520, np.minimum(np.maximum(skin.normals(p)[:, 2] * 30 + 21, p[:, 2] - 420), np.abs(skin.wheelbox(*(p * [1, 1, 1]).T)) - 9), 99.)
    dirt, clean = cut(geo.Mesh(m.p.copy(), m.t.copy()), low)
    for part, mat in ((clean, 'Paint'), (dirt, 'PaintUnder')):
        out.add(part.p, part.t, skin.normals(part.p), mat, both=True)
    out.add(door.p, door.t, skin.normals(door.p), 'Paint', DOORS, True)
    flange(out, door, field, 0, -SHEET, 'Paint', DOORS)
    # the inside of the sheet, painted as well, from a coarser mesh
    plain = lambda x, y, z: field(x, y, z, False)
    i = half(base(plain, (90, -40, 225), (1260, 520, 1575), 44, [r_window, r_screen, r_rear], 26, bends=2))
    for r in (r_top, r_window, r_screen, r_rear, behind):
        _, i = cut(i, r)
    i.split(lambda p: np.where(p[:, 1] > 330, sdf(DOOR, S2(p)), 99.), .1)
    _, i = cut(i, g_door)
    d, i = cut(i, r_door)
    for part, group in ((i, 'Interior'), (d, DOORS)):
        n = skin.normals(part.p, plain)
        out.add(part.p - n * SHEET, part.t, -n, 'Paint', group, True)
    flange(out, m, field, 0, -SHEET, 'Paint')
    k = skin.normals(gap.p)
    out.add(gap.p - k * 9, gap.t, k, 'Liner', both=True)
    out.add(gap.p - k * 15, gap.t, -k, 'Liner', both=True)
    # sill mouldings with a groove
    pad = [(0, 3), (1.2, 7.5), (3.5, 9.6), (7, 10), (999, 10)]
    up, low = cut(sill, lambda p: 345 - p[:, 2])
    relief(out, up, field, lambda p: lim(r_sill(p), 346.5 - p[:, 2]), pad, 'Plastic', DOORS, wall=-2)
    relief(out, low, field, lambda p: lim(r_sill(p), p[:, 2] - 343.5), pad, 'Plastic', DOORS, wall=-2)
    nose, _ = cut(geo.Mesh(m.p.copy(), m.t.copy()), r_nose)
    up, low = cut(nose, lambda p: 345 - p[:, 2])
    relief(out, up, field, lambda p: lim(r_nose(p), 346.5 - p[:, 2]), [(0, 4), (1.5, 9), (4, 11.4), (8, 12), (999, 12)], 'Plastic', wall=-2)
    relief(out, low, field, lambda p: lim(r_nose(p), p[:, 2] - 343.5), [(0, 4), (1.5, 9), (4, 11.4), (8, 12), (999, 12)], 'Plastic', wall=-2)
    # windows: rubber, then glass
    for w, r, wid, glass, part in ((win, r_window, 11, -2, DOORS), (scr, r_screen, 21, -1, ''), (rear, r_rear, 15, -2, '')):
        g, rub = cut(w, lambda p: r(p) + wid)
        prof = [(0, 0), (1, 3.5), (3, 5.5), (wid * .5, 6), (wid - 3, 5), (wid - 1, 3), (wid, glass)]
        relief(out, rub, field, r, prof, 'RubberSeal', part or 'Body', wall=-SHEET)
        k = skin.normals(rub.p)                                # the seal from inside
        out.add(rub.p + k * np.interp(-r(rub.p), [0, wid], [-SHEET - 3, -SHEET + 6])[:, None], rub.t, -k, 'RubberSeal', part or 'Interior', True)
        k = skin.normals(g.p)
        out.add(g.p + k * glass, g.t, k, 'Glass', part + 'Glass', True)
        # black printed edge of the pane
        e, _ = cut(geo.Mesh(g.p.copy(), g.t.copy()), lambda p: -(r(p) + wid + 5))
        k = skin.normals(e.p)
        out.add(e.p + k * (glass + .25), e.t, k, 'Trim', part or 'Body', True)
        out.add(e.p + k * (glass - .25), e.t, -k, 'Trim', part or 'Body', True)


def lamps(out):
    """The black surround with lamps, indicators and grille."""
    near = [r_fascia, r_amber, r_lamp, r_grille]
    m = half(base(fascia, (870, -30, 600), (1270, 500, 845), 18, near, 9, lambda c: field(*c.T) > -30, bends=3))
    m, _ = cut(m, r_fascia)
    amb, m = cut(m, r_amber)
    lam, m = cut(m, r_lamp)
    gri, m = cut(m, r_grille)
    relief(out, m, fascia, r_fascia, [(0, -5), (1.5, -2), (3.5, -.5), (6, 0), (999, 0)], 'Plastic', wall=-60, thick=2.5)
    # indicator
    pr = [(0, .5), (1, 2.6), (3, 3.8), (12, 5), (999, 5.4)]
    relief(out, amb, fascia, r_amber, pr, 'LensAmber', 'Glass', wall=-2)
    prisms(out, amb)
    for z in (672, 764):
        q = skin.project(arr([[1105 if z < 700 else 1100, 428, z]]), steps=8, f=fascia)
        kk = skin.normals(q, fascia)[0]
        out.add(*turned([(0, 0), (4.5, 0), (4.5, 2), (2, 2.6), (0, 2.6)], q[0] + kk * 4.6, kk, 14), 'ScrewRed', both=True)
    # headlamps: silver frame in its pocket
    a, b = arr([1150, 374, 714.]), arr([1196, 188, 714.])
    u = (a - b) / np.linalg.norm(a - b)
    L = np.linalg.norm(a - b)
    c = (a + b) / 2
    u = -u if np.cross(u, (0, 0, 1))[0] < 0 else u
    S, N = plane(c - arr([2.8, .7, 0]), u, (0, 0, 1)), np.cross(u, (0, 0, 1))
    out.solid(slab(rrect(-14, 0, L + 36, 136, 15), S, -44, -13), 'Liner', both=True)
    hc = arr([1172, 298, 713.])
    ho = arr([(hc - c) @ u, -1.0])
    out.solid(slab(rrect(0, 0, L - 5, 106, 12, 6), S, -12, 2, [circle(*ho, 47, 56)], 3, 3), 'LampSilver', both=True)
    at = S(ho[None], [0])[0]
    d = arr([1, .10, 0])
    out.add(*turned([(56, 0), (54, 3.5), (51, 6.5), (47.5, 8.5), (45, 8), (44, 5), (44, -4)], at, N, 56), 'LampSilver', both=True)
    out.add(*turned([(46.5, 5), (46, 9), (44, 10.5), (41.8, 9.5), (41.5, 5)], at, N, 56), 'Trim', both=True)
    out.add(*turned([(41.8, 7), (39.5, -1), (34, -7), (24, -10), (0, -11)], at, N, 56, 40), 'LampClear', both=True)
    # vertical facets of the LED reflector in the upper half, plain below
    R = frame_to(N)
    ax = arr([0, 0, 1.])
    r = np.cross(ax, N)
    for i in range(-7, 8):
        y = i * 4.7
        h = np.sqrt(max(38 ** 2 - y * y, 0))
        lo = 3 if abs(i) > 2 else -8
        if h - 4 > lo:
            q = at + r * y + ax * (lo + h) / 2 + N * -5
            M = np.stack([r, ax, np.cross(r, ax)], 1) @ rot('y', 28 if i % 2 else -28)
            out.solid(moved(box((0, 0, 0), (4.4, h - lo - 2, 7), .8, R=M), q), 'LampClear', both=True)
    M = np.stack([r, ax, np.cross(r, ax)], 1)
    out.solid(moved(box((0, 0, 0), (52, 3, 12), 1, R=M), at - ax * 9 - N * 3), 'LampClear', both=True)
    for i in (-1, 0, 1):
        out.solid(moved(box((0, 0, 0), (9, 7, 3), 1, R=M), at - ax * 4 + r * i * 15 - N * 2), 'LampLight', both=True)
    out.add(*turned([(0, 13.5), (15, 13), (28, 11.4), (37, 8.8), (42, 6)][::-1], at, N, 48, 50), 'Lens', 'Glass', True)
    # grille: slats and zigzag webs in front of the red panel
    f3 = lambda y: 1262 - skin.FASCIA_DROP(np.abs(y))
    ys = np.linspace(-147, 147, 60)
    for z in (660, 679, 698, 715):
        q = np.stack([f3(ys) - 6, ys, np.full(60, z)], 1)
        q = q[np.abs(ys) < np.interp(z, [641, 702, 726], [149, 142, 124])]
        out.add(*geo.tube(q, 5.2, 8, flat=.42), 'Plastic')
    wv = np.linspace(-146, 146, 146 * 2 // 2 * 2 + 1)
    for z0 in (650, 669.5, 688.5, 706.5, 722):
        for s in (-1, 1):
            z = z0 + s * 3.6 * np.abs((wv / 7.3) % 2 - 1) - s * 5.0
            q = np.stack([f3(wv) - 20, wv, z], 1)
            q = q[np.abs(wv) < np.interp(z0, [641, 702, 726], [148, 141, 120])]
            out.add(*geo.tube(q, 1.7, 5), 'Plastic')
    v, t, _ = geo.triangulate(geo.inset(GRILLE, -6))
    q = np.c_[f3(v[:, 0]) - 23, v]
    out.solid((q, t if np.cross(q[t[0, 1]] - q[t[0, 0]], q[t[0, 2]] - q[t[0, 0]])[0] > 0 else t[:, ::-1]), 'PaintDark', closed=False)
    S = on('front', fascia)
    letters(out, 'PIAGGIO', lambda q, h: S(q * [1.55, 1] + [64, 749], h), 13, -.5, .9, 'Plastic', 'Badges', bold=.012)


def prisms(out, m):
    """Inside of the indicator lens: horizontal ribs all over, fine upright prisms on the outer two thirds."""
    m, _ = cut(geo.Mesh(m.p.copy(), m.t.copy()), lambda p: r_amber(p) + 1.5)
    u = lambda p: p[:, 0] - np.abs(p[:, 1])
    Z, U = 5.8, 8.4
    fine = lambda p: np.where(u(p) < 82 * U, 1., 0.)
    for k in range(int(640 / Z), int(790 / Z) + 1):
        for d in (-.17, 0, .17):
            m.split(lambda p: p[:, 2] - (k + d) * Z, .05)
    for k in range(int(570 / U * 2), 2 * 82 + 1):
        m.split(lambda p: u(p) - k * U / 2, .05)
    tri = lambda a: np.abs((a % 1) * 2 - 1)
    f = np.abs((m.p[:, 2] / Z + .5) % 1 - .5)                    # distance from a groove
    h = -2.0 - 2.6 * np.clip(1 - f / .17, 0, 1) - 1.6 * (1 - tri(u(m.p) / U)) * fine(m.p)
    n = skin.normals(m.p, fascia)
    p = m.p + n * h[:, None]
    t = m.t
    f = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
    t = np.where(((f * n[t[:, 0]]).sum(1) < 0)[:, None], t[:, ::-1], t)
    c = p[t].mean(1)
    hot = np.hypot((u(c) - 652) / 1.5, c[:, 2] - 716) < 17          # where the bulb shines through
    for k, mat in ((~hot, 'LampPrism'), (hot, 'LampPrismHot')):
        out.solid((p, t[k]), mat, both=True, angle=22, closed=False)


def nose_cowl(out):
    slots = []
    for i in range(8):
        o = (i - 3.5) * 6.6
        l = np.sqrt(max(27 ** 2 - o * o, 0)) - 1
        q = rrect(0, 0, 2 * l, 3.3, 1.6, 3)
        a = np.radians(42)
        slots.append(geo.arr([(-147 + x * np.cos(a) - (y + o) * np.sin(a), 545 + x * np.sin(a) + (y + o) * np.cos(a)) for x, y in q]))
    r_slots = lambda p: lim(np.min([sdf(s, p[:, 1:], 40) for s in slots], 0), 1210 - p[:, 0])
    r_low = lambda p: 392 - (1330 - p[:, 0]) * .27 + 1 - p[:, 2]
    tilt = lambda p: -(p[:, 1] + 147) * np.sin(np.radians(42)) + (p[:, 2] - 545) * np.cos(np.radians(42))
    m = base(cowl, (1080, -330, 330), (1340, 330, 620), 18, [r_low, r_slots], 7, bends=3)
    m, _ = cut(m, lambda p: -field(*p.T) - 3)
    m, _ = cut(m, r_low)
    m, _ = cut(m, lambda p: 1120 - p[:, 0])
    for i in range(8):                                      # straight edges of the slots first
        for d in (-1.65, 1.65):
            m.split(lambda p: tilt(p) - (i - 3.5) * 6.6 - d, .1)
    m.split(lambda p: np.hypot(p[:, 1] + 147, p[:, 2] - 545) - 26, .1)
    c = m.p[m.t].mean(1)
    k = (np.abs((tilt(c) + 26.4) % 6.6 - 3.3) < 1.65) & (np.hypot(c[:, 1] + 147, c[:, 2] - 545) < 26) & (c[:, 0] > 1190)
    hole, m = m.take(k), m.take(~k)
    n = skin.normals(m.p, cowl)
    out.add(m.p, m.t, n, 'Plastic')
    out.add(m.p - n * 4, m.t, -n, 'Plastic')
    flange(out, m, cowl, 0, -4, 'Plastic', both=False)
    k = skin.normals(hole.p, cowl)
    out.add(hole.p - k * 9, hole.t, k, 'Silver')


def roof(out):
    edge = geo.smooth([(738, 0), (735, 90), (725, 200), (712, 250), (694, 300), (674, 345), (650, 384), (636, 406), (600, 410), (222, 425), (106, 312), (106, 0)], 16, 4, closed=False)
    edge = np.concatenate([edge, (edge * [1, -1])[::-1][1:-1]])
    edge = geo.resample(edge, 14)
    v, t, _ = geo.triangulate(edge, grid=16)
    m = geo.Mesh(np.c_[v, np.zeros(len(v))], t)
    for d in (3, 8, 15, 26):                                   # rings where the edge bends
        m.split(lambda p: np.maximum(-sdf(edge, p[:, :2], 900), 0) - d, .3)
    for d in (-7, 0, 7):
        for f in (lambda p: np.abs(p[:, 1]) - 236, lambda p: 175 - p[:, 0], lambda p: p[:, 0] - 655):
            m.split(lambda p: f(p) - d, .3)
    v, t = m.p[:, :2], m.t
    Zc = skin.pchip([(107, 1531), (125, 1541), (149, 1552), (180, 1561), (310, 1572), (400, 1573), (480, 1570), (611, 1554), (700, 1538), (738, 1530)])

    def Z(q):
        x, y = q.T
        d = np.maximum(-sdf(edge, q, 900), 0)
        k = np.clip(d / 26, 0, 1)
        dome = np.maximum(Zc(x) - 31 * (y / 357) ** 2, rim(y))
        panel = np.maximum(np.maximum(np.abs(y) - 236, 175 - x), x - 655)
        return rim(y) + (dome - rim(y)) * np.sqrt(1 - (1 - k) ** 2) - 3 + 5 * step(panel, 7, -7) - 5
    e = .8
    z = Z(v)
    n = np.stack([-(Z(v + [e, 0]) - Z(v - [e, 0])) / 2 / e, -(Z(v + [0, e]) - Z(v - [0, e])) / 2 / e, np.ones(len(v))], 1)
    n[:, :2] = np.clip(n[:, :2], -1.5, 1.5)
    n /= np.linalg.norm(n, axis=1)[:, None]
    p = np.c_[v, z]
    out.add(p, t, n, 'Paint')
    # head lining
    d = np.maximum(-sdf(edge, v, 900), 0)
    out.add(p - np.c_[0 * v, 2.5 + 11.5 * np.clip((d - 8) / 20, 0, 1)], t[d[t].mean(1) > 8], -n, 'Paint', 'Interior')
    # black drip rail around the edge
    ring = geo.inset(edge, 1)
    q = np.c_[ring, rim(ring[:, 1])]
    rail = [(-9, -6), (3, -7), (5.5, -5), (6, 0), (4.5, 3), (1, 4), (-3, 3), (-9, 2)]
    d = np.roll(q, -1, 0) - np.roll(q, 1, 0)
    nn = np.stack([d[:, 1], -d[:, 0]], 1)
    if ((nn * (q[:, :2] - [400, 0])).sum(1)).mean() < 0:
        nn = -nn
    nn /= np.linalg.norm(nn, axis=1)[:, None]
    P = np.stack([np.c_[q[:, :2] + nn * a, q[:, 2] + b] for a, b in rail], 1)
    out.solid(grid(P, True, True), 'RubberSeal', angle=50)


def fittings(out):
    hinge = []
    for s in (1, -1):
        S = on('side', side=s)
        D = 'DoorFL' if s > 0 else 'DoorFR'
        # rail that holds the top-hinged pane
        out.solid(slab([(309, 1449), (595, 1449), (592, 1475), (309, 1476)], S, -1, 9, bevel=2, step=40), 'Trim', D)
        for x, z in ((346, 1460), (558, 1460)):
            p = S(arr([[x, z]]), [9])[0]
            out.add(*turned([(6, 0), (5.4, 2), (3, 3.4), (0, 3.8)], p, (0, s, .1), 16, 50), 'Chrome', D)
        # vertical beads behind the door and the hinge post
        for x, w, h, z0, z1 in ((262, 8, 7, 250, 1500), (873, 7, 7, 250, 1022)):
            zz = np.linspace(z0, z1, 40)
            xx = x + np.where(zz > 815, (zz - 815) * (.012 if x < 400 else .0), 0)
            q = S(np.stack([xx, zz], 1), np.zeros(40))
            out.add(*geo.tube(q, w, 12, up=(0, 1, 0), flat=h / w), 'Paint')
        # door handle: recess, bow lever
        out.solid(slab(geo.smooth([(331, 760), (374, 760), (375, 925), (331, 925)], 7), S, -2, 1.6, bevel=1.2, step=30), 'Paint', D)
        lev = geo.smooth([(341, 768), (358, 768), (363, 800), (368, 870), (370, 905), (362, 919), (340, 919), (333, 905), (335, 870), (339, 800)], 9)
        q = S(arr([(349, 772), (349, 780), (350, 800), (351, 830), (351, 856), (351, 880)]), [7, 15, 23, 27, 25, 17])
        w = arr([8, 9, 9.5, 11, 13.5, 15])
        out.add(*geo.tube(q, w, 14, up=(0, 1, 0), flat=.55), 'Plastic', D)
        out.solid(slab(geo.smooth([(334, 872), (368, 872), (370, 905), (362, 920), (340, 920), (333, 905)], 8), S, 0, 17, [geo.smooth([(341, 884), (361, 884), (361, 908), (341, 908)], 3)], 4, 3), 'Plastic', D)
        out.solid(slab(rrect(351, 896, 22, 26, 3), S, 1, 6, back=False), 'Trim', D, closed=False)
        out.solid(slab(rrect(351, 899, 11, 13, 2), S, 5, 14, bevel=1.5), 'Plastic', D)
        out.solid(slab(geo.smooth([(341, 764), (357, 764), (357, 790), (341, 790)], 5), S, 0, 12, bevel=3), 'Plastic', D)
        p = S(arr([[334, 974]]), [0])[0]
        out.add(*turned([(13, 0), (13, 3), (11.5, 5), (8.5, 5.5), (8, 4), (0, 4)], p, (0, s, .12), 28), 'Chrome', D)
        out.solid(slab(rrect(334, 974, 2, 9, .8), S, 4, 4.8), 'Liner', D)
        # hinges with their covers; the upper one carries the mirror
        for z, h in ((1000, 22), (424, 19)):
            out.solid(slab(rrect(862, z, 32, h, 3), S, 0, 12, bevel=2, step=20), 'Paint', D)
            a, b = S(arr([(872, z - 18), (872, z + 16)]), [14, 14])
            out.add(*rod(a, b, 9, 16), 'Paint')
            hinge.append((a + b) / 2)
            out.add(*rod(a - [0, 0, 8], a, 9.6, 16), 'Plastic')
        out.solid(slab(geo.smooth([(883, 977), (946, 983), (954, 1000), (940, 1026), (883, 1026)], 5, 3), S, -6, 21, bevel=5, seg=3, step=14), 'Plastic')
        p = S(arr([[925, 1004]]), [21])[0]
        out.add(*turned([(4.4, 0), (4.4, .6), (0, .6)], p, skin.normals(p[None])[0], 14), 'Liner')
        out.solid(slab(geo.smooth([(880, 398), (906, 398), (922, 408), (922, 430), (912, 439), (880, 439)], 7), S, 2, 24, bevel=8, seg=4, step=14), 'Plastic')
        # mirror
        a = S(arr([[874, 1012]]), [14])[0]
        path = bend([a, (868, s * 471, 1062), (858, s * 476, 1074), (795, s * 612, 1094), (786, s * 652, 1101), (781, s * 668, 1116), (783, s * 670, 1132)], 14, 5)
        out.add(*geo.tube(path, 5.2, 12), 'Plastic')
        head = []
        R = rot('z', s * 24)
        for x, k in ((-13, .93), (-12, .97), (-9, 1), (-2, 1), (6, .95), (13, .82), (18, .6), (20.5, .3), (21, .05)):
            o = geo.superellipse(0, 0, 57.5 * k, 49 * k, 44, 3.6)
            o[:, 1] += -5 * o[:, 0] / 57 * k * s
            head.append(np.stack([np.full(44, x), o[:, 0], o[:, 1]], 1) @ R.T + [788, s * 676.5, 1147])
        out.solid(grid(np.stack(head), cv=True, caps=True), 'Plastic', angle=40)
        o = geo.superellipse(0, 0, 53, 45, 44, 3.6)
        o[:, 1] += -5 * o[:, 0] / 57 * s
        S1 = plane(arr([-13.4, 0, 0]) @ R.T + [788, s * 676.5, 1147], R @ arr([0, -1, 0]), (0, 0, 1))
        out.solid(slab(o * [-1, 1], S1, -1, .4, bevel=.4, seg=1), 'Mirror')
        out.add(*turned([(9, 0), (9, 10), (6, 13), (0, 14)], (797, s * 671, 1128), (.9, 0, .3), 16), 'Plastic')
        for dy in (-12, 12):
            out.add(*turned([(3, 0), (2.6, 2), (0, 2.6)], (806.5, s * (674 + dy), 1132), (1, 0, 0), 10), 'Liner')
    for s, a, b in ((1, *hinge[:2]), (-1, *hinge[2:])):
        out.pivots['DoorFL' if s > 0 else 'DoorFR'] = (a + b) / 2
    print('door hinges', np.round(hinge, 1).tolist())
    # wiper
    S = on('front')
    c = S(arr([[0, 1028]]), [0])[0]
    n = skin.normals(c[None])[0]
    out.add(*turned([(15, 0), (15, 7), (12, 11), (9, 12), (9, 24), (7, 27), (0, 27)], c, n, 24), 'Plastic')
    P = lambda y, z, h: S(arr([[y, z]]), [h])[0]
    Q = lambda t, h: P(-226 * t, 1034 + 222 * t, h)
    out.add(*geo.tube([Q(-.02, 20), Q(.08, 25), Q(.2, 27), Q(.45, 28)], [10, 10, 8, 6.5], 10, flat=.55, up=n), 'Plastic')
    out.add(*geo.tube([Q(.42, 28), Q(.7, 27), Q(.9, 26), Q(1, 22)], [4.5, 3.8, 3.4, 3.4], 8, up=n), 'Plastic')
    e0, e1 = arr([-107, 1165]), arr([-334, 1342])
    line3 = lambda t, h: S(arr([e0 + (e1 - e0) * k for k in np.atleast_1d(t)]), np.broadcast_to(h, np.size(t)))
    tt = np.linspace(0, 1, 26)
    out.add(*geo.tube(line3(tt, 7), 2.4, 6, up=n, flat=1.7), 'RubberSeal')
    out.add(*geo.tube(line3(tt, 11.5), 3.2, 6, up=n, flat=.4), 'Trim')
    for a, b, h in ((.12, .88, 21), (.02, .3, 14), (.7, .98, 14)):
        m = (a + b) / 2
        out.add(*geo.tube(line3([a, (a + m) / 2, m, (b + m) / 2, b], [12, h - 1, h, h - 1, 12]), [2.5, 4, 5, 4, 2.5], 8, up=n, flat=.55), 'Plastic')
    # washer jet
    c = S(arr([[78, 1049]]), [0])[0]
    out.add(*turned([(8, 0), (8, 5), (5.5, 9), (0, 10)], c, n, 16), 'Plastic')
    # badges
    hx = circle(0, 915, 24, 6, np.pi / 2)
    out.solid(slab(hx, S, 0, 3.2, bevel=1, seg=2), 'Chrome', 'Badges')
    out.solid(slab(geo.inset(hx, 2.8), S, 2.5, 3.9, bevel=.3, seg=1), 'BadgeBlue', 'Badges')
    logo(out, lambda q, h: S(q * 18 + [0, 915], np.asarray(h) + 3.6), .8, 'BadgeWhite', 'Badges')
    ape_script(out, S)


def logo(out, S, h, mat, group='Badges'):
    """Piaggio sign: an arrow head on a stem with a bow to each side, in unit size."""
    w = .13
    a = np.linspace(np.pi * .78, -np.pi * .62, 14)
    for s in (1, -1):
        c = np.stack([s * (.33 + .27 * np.cos(a)), .02 + .27 * np.sin(a)], 1)
        d = np.gradient(c, axis=0)
        n = np.stack([-d[:, 1], d[:, 0]], 1) / np.hypot(*d.T)[:, None]
        out.solid(slab(np.concatenate([c + n * w / 2, (c - n * w / 2)[::-1]]), S, -.2, h), mat, group, angle=40)
    out.solid(slab([(-w / 2, -.62), (w / 2, -.62), (w / 2, .5), (-w / 2, .5)], S, -.2, h), mat, group)
    out.solid(slab([(-.24, .36), (.24, .36), (0, .70)], S, -.2, h), mat, group)


def ape_script(out, S):
    """The 'Ape 50' script on the right front of the hood, drawn as strokes."""
    o, k = arr([-347, 1013]), 1.0

    def stroke(pts, w=4.6):
        c = geo.resample(geo.smooth(pts, 5, 3, False), 3, False)
        d = np.gradient(c, axis=0)
        n = np.stack([-d[:, 1], d[:, 0]], 1) / np.maximum(np.hypot(*d.T), 1e-6)[:, None]
        W = np.broadcast_to(w, (2,)) if np.ndim(w) else arr([w, w])
        ww = np.linspace(W[0], W[1], len(c))[:, None] / 2
        poly = np.concatenate([c + n * ww, (c - n * ww)[::-1]])
        out.solid(slab(poly * k + o, S, -.5, 2.6, bevel=.6, seg=1), 'Chrome', 'Badges', angle=40)
    stroke([(0, 2), (34, 14), (66, 25), (90, 33)], (5, 3))            # long foot line
    stroke([(16, 10), (24, 28), (34, 50), (38, 51)], (5, 4))           # A
    stroke([(38, 51), (40, 34), (42, 17)], 5)
    stroke([(22, 26), (34, 29), (44, 34)], 3)
    stroke([(50, 34), (49, 18), (47, 6)], 4.2)                         # p
    stroke([(50, 32), (58, 40), (64, 36), (60, 25), (51, 22)], 3.8)
    stroke([(68, 33), (78, 38), (80, 46), (73, 45), (69, 36), (73, 28), (84, 33), (100, 43)], 3.6)   # e with its flourish
    stroke([(44, -14), (62, -8), (86, 0)], (4.5, 3))                     # line under 50
    stroke([(74, 17), (64, 13), (61, 6), (69, 7), (70, 0), (59, -3)], 3.4)
    stroke([(84, 20), (77, 12), (77, 4), (84, 6), (91, 15), (89, 22), (83, 20)], 3.2)


def build(out):
    shell(out)
    lamps(out)
    nose_cowl(out)
    roof(out)
    fittings(out)
