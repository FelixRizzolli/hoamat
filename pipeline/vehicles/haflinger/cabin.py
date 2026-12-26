"""Driver's place: panel, steering, pedals, levers, seats, holders, belts. The panel plane is seen from behind: a to the right."""
import numpy as np

import kit as k
from kit import A, XY, bar, bolt, box, cyl, lathe, plate, rect, rounded, soft, steps, tube
from measure import *

G = 'Interior'
PANEL = k.frame((1140, 0, 1060), (0, -1, 0), (.12, 0, 1))      # (a, b): a = -y, b up


def dial(o, a, b, R):
    P = lambda q, h=0.0: PANEL(A(q) + [a, b], h)
    o.add('Chrome', lathe([(R, -2), (R + 1, 6), (R + 5, 8), (R + 8, 4), (R + 8, -2)], P([(0, 0)])[0], P([(0, 0)], 1)[0] - P([(0, 0)])[0], 48, True), G)
    o.add('PlateBlack', plate(k.circle(r=R + 1, n=48), lambda q, h=0: P(q, np.asarray(h) + 1), 2), G)
    ang = lambda v: np.radians(215 - v / 80 * 250)
    for v in range(0, 81, 5):
        t, big = ang(v), v % 20 == 0
        c = k.frame(P([(0, 0)], 1)[0], P([(np.cos(t), np.sin(t))])[0] - P([(0, 0)])[0], P([(-np.sin(t), np.cos(t))])[0] - P([(0, 0)])[0])
        o.add('PlateWhite', plate(rect(R * (.72 if big else .79), -(1.1 if big else .6), R * .86, 1.1 if big else .6), lambda q, h=0, c=c: c(q, np.asarray(h) + 1.6), .6), G)
        if big:
            o.add('PlateWhite', k.text(str(v), 7.5, lambda q, h=0, t=t: P(A(q) + [R * .57 * np.cos(t), R * .57 * np.sin(t)], np.asarray(h) + 1.6), 1.0, .6), G)
    o.add('PlateWhite', k.text('km', 7, lambda q, h=0: P(A(q) + [0, 11], np.asarray(h) + 1.6), .8, .6), G)
    o.add('PlateBlack', plate(rect(-14, -26, 14, -19), lambda q, h=0: P(q, np.asarray(h) + 1.6), 1.4, .4), G)
    o.add('PlateWhite', k.text('38264', 4.2, lambda q, h=0: P(A(q) + [0, -22.5], np.asarray(h) + 2.1), .8, .5, 3), G)
    t = ang(0)
    d = A((np.cos(t), np.sin(t)))
    nrm = A((-d[1], d[0]))
    o.add('PlateWhite', plate(A([-d * 6 + nrm * 1.6, -d * 6 - nrm * 1.6, d * R * .74 - nrm * .5, d * R * .74 + nrm * .5]), lambda q, h=0: P(q, np.asarray(h) + 4), 1), G)
    o.add('PlateWhite', plate(k.circle(r=6, n=20), lambda q, h=0: P(q, np.asarray(h) + 5), 4, .6), G)
    o.add('Lens', plate(k.circle(r=R, n=48), lambda q, h=0: P(q, np.asarray(h) + 7.5), 1.5), 'Glass')


def knob(o, a, b, profile, mat, n=22):
    c = PANEL([(a, b)])[0]
    o.add(mat, lathe(profile, c, PANEL([(a, b)], 1)[0] - c, n), G)


def plaque(o, at, w, h, rows, seed, mat='PlateBlack', group=G):
    o.add(mat, plate(rounded(rect(-w / 2, -h / 2, w / 2, h / 2), 3), at, 1.2, .3), group)
    rng = np.random.default_rng(seed)
    for i in range(rows):
        y, x = h / 2 - 6 - i * (h - 11) / max(rows - 1, 1), -w / 2 + 6
        while x < w / 2 - 9:
            l = min(rng.uniform(3, 12), w / 2 - 6 - x)
            if rng.random() > .18:
                o.add('PlateWhite', plate(rect(x, y - .65, x + l, y + .65), lambda q, z=0: at(q, np.asarray(z) + .4), .5), group)
            x += l + 2.4
    for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
        o.add('Steel', plate(k.circle(a * (w / 2 - 3.5), b * (h / 2 - 3.5), 1.8, 8), lambda q, z=0: at(q, np.asarray(z) + 1), 1.2), group)


def panel(o):
    o.add('Paint', plate(rounded([(-585, 6), (-10, 6), (-10, 146), (-585, 146)], 10), PANEL, 3, 1), G)
    o.add('Paint', bar([(1148, -630, 1188), (1148, 630, 1188)], 26, 26), G)
    o.add('Rust', tube([(1120, 600, 1052), (1112, 0, 1052), (1120, -600, 1052)], 8, 10), G)
    plaque(o, lambda q, h=0: PANEL(A(q) + [-480, 76], np.asarray(h) + 2), 118, 132, 16, 3)
    dial(o, -214, 78, 46)
    for i in range(6):                                        # fuses
        for a in (-318, -296):
            knob(o, a, 118 - i * 17, [(7.5, 0), (7.5, 9), (6, 11), (5, 12)], 'LampRed', 12)
    knob(o, -140, 116, [(15, 0), (15, 6), (12, 8)], 'Trim')
    knob(o, -140, 116, [(11, 7), (10, 12), (5, 15)], 'LampAmber')
    knob(o, -140, 76, [(8, 0), (8, 4), (6, 5)], 'Chrome')
    knob(o, -140, 76, [(5, 4), (4, 7), (0, 8)], 'LampRed')
    plaque(o, lambda q, h=0: PANEL(A(q) + [-140, 96], np.asarray(h) + 1.2), 30, 9, 1, 5)
    plaque(o, lambda q, h=0: PANEL(A(q) + [-140, 60], np.asarray(h) + 1.2), 30, 9, 1, 6)
    knob(o, -140, 32, [(6, 0), (6, 12), (14, 15), (16, 22), (13, 28), (4, 30)], 'PlateWhite')
    knob(o, -92, 116, [(12, 0), (12, 5), (7, 7), (7, 20), (10, 22), (10, 30), (6, 33)], 'Trim')
    knob(o, -92, 78, [(12, 0), (12, 5), (7, 7), (7, 18), (4, 20)], 'Trim')
    knob(o, -92, 36, [(17, 0), (17, 4), (13, 6), (13, 9), (3, 9)], 'Steel')
    c = PANEL([(-92, 36)], 9)[0]
    o.add('Steel', plate(k.circle(r=11, n=18), k.frame(c - [22, 0, 0], (1, 0, 0), (0, 0, 1)), 2.2, .4, [k.circle(-6, 0, 2.6, 10)]), G)
    o.add('Steel', box(c - [14, 1, 4], c + [2, 1, 4], .4), G)
    o.add('FanRed', bar([c - [30, 0, 6], c - [32, 2, 50], c - [30, 0, 92]], 16, 3, 20, up=(1, 0, 0)), G)      # key fob
    knob(o, -40, 116, [(13, 0), (13, 4), (9, 6), (9, 12), (4, 13)], 'Chrome')
    knob(o, -562, 104, [(9, 0), (9, 18), (13, 20), (13, 26), (8, 28)], 'Steel')
    for a, b in ((-575, 16), (-575, 136), (-392, 14), (-268, 14), (-20, 14), (-20, 136), (-340, 136), (-245, 14)):
        q = PANEL([(a, b)])[0]
        o.add('Steel', lathe([(6.5, 0), (6, 2), (3, 3.2)], q, (-1, 0, .12), 12), G)
    # lamp switch box, two holders for rifles, handrail and map pocket on the right
    o.add('Paint', plate(rounded(rect(-44, -34, 44, 34), 16), k.frame((1076, -50, 1150), (0, -1, 0), (0, 0, 1)), 62, 8, back_bevel=5), G)
    for y in (-140, -232):
        c = A((1092, y, 1130))
        for z in (-14, 16):
            o.add('Paint', tube([c + [50, -34, z], c + [-10, -34, z], c + [-28, -12, z], c + [-28, 12, z], c + [-10, 34, z], c + [50, 34, z]], 6, 9, 10), G)
        o.add('Rubber', box(c + [-6, -26, -20], c + [44, 26, 22], 5), G)
        o.add('Steel', cyl(c + [-22, -26, -24], c + [-22, -26, 28], 4, 8), G)
        o.add('Paint', bar([c + [48, 0, -26], c + [48, 0, 30]], 84, 5, up=(1, 0, 0)), G)
    o.add('Paint', tube([(1130, -262, 1168), (1062, -276, 1166), (1062, -590, 1166), (1128, -606, 1166)], 13, 14, 34), G)
    o.add('Cloth', plate(rounded(rect(272, 868, 606, 1044), 12), k.frame((1098, 0, 0), (0, -1, 0), (.06, 0, 1)), 24, 7, back_bevel=7), G)
    o.add('Cloth', plate(rounded(rect(268, 968, 610, 1050), 10), k.frame((1094, 0, 0), (0, -1, 0), (.06, 0, 1)), 4, 1.5), G)
    for a in (340, 440, 540):
        o.add('Steel', lathe([(7, 0), (6, 2), (0, 3)], (1100 + 58, -a, 978)[:0] or A((1094 + .06 * 978, -a, 978)) + [-.5, 0, 0], (-1, 0, 0), 12), G)


def steering(o):
    top, joint, low = A((902, 398, 1190)), A((1276, 398, 800)), A((1296, 398, 700))
    ax = k.unit(top - joint)
    u = k.unit(np.cross((0, 1, 0), ax))
    v = np.cross(ax, u)
    a = np.linspace(0, 2 * np.pi, 72, endpoint=False)
    R = 198
    o.add('Plastic', tube([top + R * (np.cos(t) * u + np.sin(t) * v) for t in a], 11, 14, closed=True), G, angle=60)
    for i in range(72):                                       # finger grips on the underside
        t = a[i]
        o.add('Plastic', lathe([(6, 0), (5, 3), (0, 4)], top + (R - 4) * (np.cos(t) * u + np.sin(t) * v) - ax * 10, -ax, 6), G)
    for t in (np.pi / 2 + .0, np.pi * 7 / 6, np.pi * 11 / 6):
        d = np.cos(t) * u + np.sin(t) * v
        o.add('Plastic', tube([top - ax * 34 + d * 28, top - ax * 16 + d * 90, top + d * (R - 6)], 6, 10, 60, scale=None), G)
    o.add('Plastic', lathe([(0, -62), (30, -62), (38, -44), (38, -14), (32, -6), (24, 0), (0, 4)], top, ax, 32), G)
    o.add('Plastic', lathe([(0, 0), (21, 0), (20, 5), (0, 8)], top + ax * 1, ax, 28), G)
    o.add('Paint', cyl(top - ax * 60, joint + ax * 60, 24, 24), G)
    o.add('Trim', cyl(joint + ax * 62, joint + ax * 6, 13, 18), G)
    dn = k.unit(joint - low)
    for e, d in ((ax, 1), (dn, -1)):                          # universal joint: two forks and the cross
        for y in (-13, 13):
            o.add('Steel', plate(rounded(rect(-9, -7, 34, 9), 6), k.frame(joint + [0, y, 0], e * d, np.cross(e * d, (0, 1, 0))), 5, 1), G)
    o.add('Steel', cyl(joint - [0, 22, 0], joint + [0, 22, 0], 6, 12), G)
    o.add('Trim', cyl(joint - dn * 8, joint - dn * 40, 13, 18), G)
    foot = A((1122, 398, 478))                                # steering tube, runs back down to the gear on the floor
    tb = k.unit(foot - joint)
    o.add('Chassis', lathe([(0, 22), (30, 22), (36, 28), (36, 62), (28, 70), (0, 70)], joint, tb, 24), G)
    o.add('Chassis', cyl(joint + tb * 60, foot, 25, 26), G)
    o.add('Trim', lathe([(25, 0), (31, 1), (31, 15), (25, 16)], joint + tb * 84, tb, 26, True), G)
    o.add('Rubber', lathe([(0, 0), (32, 0), (34, 6), (29, 12), (31, 20), (27, 27), (26, 40), (0, 40)], foot - tb * 8, -tb, 28), G)
    o.add('Trim', lathe([(24, 0), (32, 2), (32, 24), (24, 26)], top - ax * 206, ax, 28, True), G)
    o.add('Paint', bar([top - ax * 192 + [0, 0, 24], (1112, 398, 1072), (1140, 398, 1070)], 60, 8, 12), G)
    c = top - ax * 80                                          # indicator stalk
    o.add('Trim', cyl(c - ax * 14, c + ax * 14, 29, 24), G)
    o.add('Trim', tube([c, c + v * 60 + ax * 8, c + v * 128 + ax * 20], 4, 9, 40), G)
    o.add('Trim', lathe([(0, 0), (8, 0), (9, 5), (9, 20), (5, 25), (0, 26)], c + v * 122 + ax * 19, v, 14), G)


def floor_z(x):
    from body import FLOOR
    p = A(FLOOR)[::-1]
    return float(np.interp(x, p[:, 0], p[:, 1]))


def pedals(o):
    for y, x in ((496, 1062), (322, 1062)):
        o.add('Trim', bar([(x + 60, y, 520), (x + 6, y, 640), (x - 10, y, 742)], 14, 12, 50, up=(0, 1, 0)), G)
        f = k.frame((x - 14, y, 744), (0, -1, 0), (.35, 0, 1))
        o.add('Rubber', plate(rounded(rect(-32, -26, 32, 26), 8), f, 12, 3), G)
        for i in range(5):
            for j in range(4):
                o.add('Rubber', plate(k.circle(-24 + 12 * i, -17 + 11.5 * j, 3.6, 6), lambda q, h=0, f=f: f(q, np.asarray(h) + 2.4), 3), G)
        o.add('Rubber', lathe([(0, 0), (26, 0), (22, 10), (12, 16), (0, 16)], (x + 34, y, 560), (-.5, 0, .85), 18), G)
    o.add('Trim', bar([(1128, 226, 506), (1056, 226, 610), (1000, 232, 676), (938, 236, 716)], 52, 7, 60, up=(-1, 0, 1)), G)
    for s in (0, 1):                                        # wire foot rests on the passenger's side
        y = -95 - s * 66
        q = [(1275 - 58 * np.cos(t), y + 22 * np.sin(t)) for t in np.linspace(0, 2 * np.pi, 20, endpoint=False)]
        o.add('Paint', tube([(a, b, floor_z(a) + 12) for a, b in q], 3.4, 7, closed=True), G)


def levers(o):
    base = DECK + 8
    o.add('Cast', plate(rounded(rect(738, -58, 880, 64), 20), XY(base + 6), 8, 3), G)
    c = A((806, 4, base + 6))      # knob measured at x 893, z 978 in the photo with the lever pushed forward
    o.add('Rubber', lathe([(0, 0), (54, 0), (54, 6), (44, 12), (46, 20), (36, 26), (38, 34), (28, 40), (30, 48), (20, 54), (20, 64), (12, 70), (0, 70)], c, (0, 0, 1), 32), G)
    o.add('Steel', tube([c + [0, 0, 60], c + [8, 0, 160], c + [16, 0, 262]], 8, 12, 60), G)
    o.add('Plastic', lathe([(0, 0), (11, 0), (13, 10), (18, 18), (31, 26), (33, 33), (30, 40), (18, 45), (0, 46)], c + [16, 0, 252], (.07, 0, 1), 28), G)
    # differential locks and front drive: bent levers between the seats
    for x, y, d, mat in ((690, 40, 1, 'LeverYellow'), (600, 34, 1, 'LeverYellow'), (616, -40, -1, 'LeverGreen')):
        c = A((x, y, base))
        o.add('Rubber', lathe([(0, 0), (26, 0), (28, 4), (24, 14), (16, 18), (0, 18)], c, (0, 0, 1), 24), G)
        o.add(mat, tube([c + [0, 0, 10], c + [0, 0, 52], c + [-36 * d, 10 * d, 70], c + [-130 * d, 16 * d, 70]], 9.5, 14, 26), G)
    for x, y, s in ((560, 0, 1), (660, 0, 2)):
        plaque(o, lambda q, h=0, x=x, y=y: np.stack([x + A(q)[:, 1], y - A(q)[:, 0], np.broadcast_to(base + 3 + h, len(q))], 1), 92, 26, 2, s)
    # hand brake
    o.add('Trim', bar([(420, 74, base + 30), (560, 70, base + 78), (760, 66, base + 168)], 12, 26, 60), G)
    o.add('Plastic', tube([(700, 68, base + 141), (800, 65, base + 186)], 14, 14), G)
    o.add('Steel', cyl((796, 65, base + 184), (806, 65, base + 189), 5, 10), G)
    o.add('Trim', plate(rounded([(390, base), (520, base), (500, base + 62), (400, base + 50)], 10), k.XZ(88), 5, 1), G)
    o.add('Plastic', cyl((520, -10, base), (520, -10, base + 34), 19, 20, 3), G)


def cushion(at, a, b, h, r=46):
    """Upholstery: crowned top, piping round the edge. at(u, v, height)."""
    f = lambda u, v: h * (1 - np.clip((k.box_d(u, v, -a, -b, a, b, r) + 30) / 30, 0, 1) ** 2.4) + 7 * (1 - (u / a) ** 2) * (1 - (v / b) ** 2)
    return f


def seats(o):
    base = DECK + 8
    for s in (1, -1):
        cy, a, b = s * 336, 226, 222
        cx, ztop = 543, 902
        tilt = lambda x: 16 * np.sin(np.clip((x + a) / a / 1.5, 0, 1) * np.pi / 2) - 8 - 34 * np.clip((x - 120) / (a - 120), 0, 1) ** 2      # highest behind the knees
        for piece in (0,):

            def at(u, v, z, q=None):                           # square grid pressed into a rounded outline
                w = np.maximum(np.abs(u), np.abs(v))
                k4 = (np.abs(u) ** 7 + np.abs(v) ** 7) ** (1 / 7) / np.maximum(w, 1e-9)
                x, y = u * a / np.maximum(k4, 1), v * b / np.maximum(k4, 1)
                wob = 1.3 * np.sin(u * 9 + v * 4 + s) * np.cos(v * 7 - u * 3) * (1 - w ** 6)
                return np.stack([cx + x, cy + y, ztop - 88 + z * (1 - np.clip((w - .72) / .28, 0, 1) ** 3 * .32) + wob + 9 * (1 - u * u) * (1 - v * v) + tilt(x) * z / 80], -1)
            g = np.sin(np.linspace(-np.pi / 2, np.pi / 2, 30))
            u, v = np.meshgrid(g, g, indexing='ij')
            o.add('Cloth', k.slab(at(u, v, 80.0), at(u, v, 0.0)), G, angle=70, name='cushion')
        pip = lambda z, d=0: [(cx + x, cy + y, z + tilt(x) * .65) for x, y in k.inset(rounded(rect(-a, -b, a, b), 40, 6), d)]
        o.add('Cloth', tube(pip(ztop - 30, 1), 3.2, 7, closed=True), G)
        o.add('Trim', plate(rounded(rect(cx - a + 8, cy - b + 8, cx + a - 8, cy + b - 8), 36), XY(ztop - 84), 6, 1), G)
        for dx, dy in ((-160, -170), (-160, 170), (160, -170), (160, 170)):
            o.add('Trim', bar([(cx + dx, cy + dy, base), (cx + dx, cy + dy, ztop - 86)], 26, 6, up=(1, 0, 0)), G)
        for dy in (-170, 170):
            o.add('Trim', bar([(cx - 190, cy + dy, base + 5), (cx + 190, cy + dy, base + 5)], 30, 10), G)
        # back rest, slightly reclined
        d = k.unit([-.16, 0, 1])
        f = k.frame((360, cy, 1046), (0, 1, 0), d)
        g = np.sin(np.linspace(-np.pi / 2, np.pi / 2, 28))
        u, v = np.meshgrid(g, g, indexing='ij')
        w = np.maximum(np.abs(u), np.abs(v))
        k4 = np.maximum((np.abs(u) ** 6 + np.abs(v) ** 6) ** (1 / 6) / np.maximum(w, 1e-9), 1)
        y, z = u * 222 / k4, v * 128 / k4
        th = 34 * (1 - np.clip((w - .7) / .3, 0, 1) ** 3 * .55) + 6 * (1 - u * u) * (1 - v * v)
        fr = f(np.stack([y.ravel(), z.ravel()], 1), th.ravel()).reshape(u.shape + (3,))
        bk = f(np.stack([y.ravel(), z.ravel()], 1), (-12 * (1 - w ** 4)).ravel()).reshape(u.shape + (3,))
        o.add('Cloth', k.slab(fr, bk), G, angle=70, name='back rest')
        fx = lambda a_, b_, h=0.0, f=f: f([(a_, b_)], h)[0]
        o.add('Paint', tube([fx(-190, -232, -8), fx(-190, 84, -22), fx(190, 84, -22), fx(190, -232, -8)], 10, 12, 44), G)
        o.add('Paint', tube([fx(-190, -40, -20), fx(190, -40, -20)], 7, 10), G)
        for e in (-190, 190):
            o.add('Steel', bolt(fx(e, -226, 2), (1, 0, .1), 8, 6), G)
        # belt: over the cushion with buckle, anchored on the platform
        z = lambda x: ztop + 4 + 7 * (1 - ((x - cx) / a) ** 2)
        run = [(cx - 40, cy + s * 236, base + 6), (cx - 38, cy + s * 226, 862), (cx - 30, cy + s * 190, z(cx - 30) + 2), (cx - 10, cy + s * 90, z(cx) + 4), (cx - 6, cy - s * 80, z(cx) + 4), (cx - 20, cy - s * 190, z(cx - 20) + 2), (cx - 36, cy - s * 228, 860), (cx - 40, cy - s * 238, base + 10)]
        o.add('Belt', bar(run, 47, 2.4, 14), G)
        o.add('Plastic', plate(rounded(rect(cx - 36, cy + s * 14 - 36, cx + 20, cy + s * 14 + 36), 8), XY(ztop + 27), 14, 3), G)
        o.add('FanRed', plate(rounded(rect(cx - 22, cy + s * 14 - 28, cx + 6, cy + s * 14 - 12), 3), XY(ztop + 28.5), 3, .8), G)
        for q in (s * 236, -s * 238):
            o.add('Steel', plate(rounded(rect(cx - 74, cy + q - 20, cx - 6, cy + q + 20), 6), XY(base + 7), 5, 1), G)
            o.add('Steel', bolt((cx - 40, cy + q, base + 7), (0, 0, 1), 11, 8), G)
    plaque(o, lambda q, h=0: np.stack([862 + A(q)[:, 1] * .9, -250 - A(q)[:, 0], np.interp(862 + A(q)[:, 1] * .9, [800, 870, 945], [752, 728, 682]) + 9 + h], 1), 76, 48, 5, 9)


def build(o):
    for f in (panel, steering, pedals, levers, seats):
        f(o)
