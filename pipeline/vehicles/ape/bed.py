"""Load bed: alloy drop sides with corner caps and latches, pressed front wall and floor, tail lamps, bumper."""
import os

import numpy as np

import geo
import skin
from kit import arr, bend, box, circle, grid, letters, plane, rod, rot, rrect, slab, turned
from skin import step

X0, X1, Y0 = -1290.0, 120.0, 630.0                  # official outer size 1410 x 1260
SERIF = [r'C:\Windows\Fonts\ROCKB.TTF', r'C:\Windows\Fonts\rockb.ttf', r'C:\Windows\Fonts\georgiab.ttf', r'C:\Windows\Fonts\timesbd.ttf']

# profile of the extruded sides: distance outwards from the inner face, height
PROFILE = arr([(0, 531), (24, 531), (25, 532), (25, 550), (24, 551.5), (17.5, 554), (17, 555.5), (17, 567), (17.5, 568.5), (25.5, 572), (26.4, 574), (27.4, 588.5), (26.4, 589.4), (26.4, 590.6), (27.6, 591.5),
               (28.6, 612), (28.7, 630), (28.2, 652), (26.9, 672), (25.2, 688), (24.2, 689.6), (24.0, 690.6), (24.8, 691.6), (23.0, 702), (20.6, 713), (18.5, 718), (12.5, 729), (11.8, 731), (11.6, 778), (12.2, 780), (28, 782), (29.4, 783.4),
               (30, 786), (30, 814), (29.2, 816), (27.5, 817), (2.5, 817), (0, 815)])


def panel(out, a, b, n, group):
    """Side board from a to b (ground points of the inner face), n points outwards."""
    a, b, n = arr([*a, 0]), arr([*b, 0]), arr([*n, 0])
    k = 14
    P = np.stack([a + (b - a) * t + n * PROFILE[:, :1] + PROFILE[:, 1:] * arr([0, 0, 1]) for t in np.linspace(0, 1, k)])
    out.solid(grid(P, cv=True, caps=False), 'Alu', group, angle=28)
    for e, s in ((0, 1), (-1, -1)):
        v, t, _ = geo.triangulate(PROFILE)
        p = (a if e == 0 else b) + n * v[:, :1] + v[:, 1:] * arr([0, 0, 1])
        out.solid((p, t if np.cross(n, (0, 0, 1)) @ (a - b) * s > 0 else t[:, ::-1]), 'Alu', group, closed=False)
    # rubber strip on the top edge
    m = (a + b) / 2 + n * 15 + [0, 0, 818]
    d = np.abs(b - a)
    out.solid(box(m, (d[0] + abs(n[0]) * 26, d[1] + abs(n[1]) * 26, 2.4), .6), 'RubberSeal', group)
    # inner side: two shallow ribs of the hollow section
    for z in (640, 742):
        out.solid(box((a + b) / 2 - n * .4 + [0, 0, z], (d[0] - 8 + abs(n[0]) * 9, d[1] - 8 + abs(n[1]) * 9, 5), .3), 'Alu', group)


def corner(out, x, y, sx, sy, group):
    """Rubber end of a side board: a cap on the rail and a strip that follows the profile below, pointed at the top."""
    r = skin.pchip([(531, 25), (550, 25), (556, 18), (567, 18), (573, 26.5), (590, 28.6), (612, 29.6), (640, 29.8), (672, 28.2), (690, 26), (703, 24.4), (714, 21.4), (722, 18.4)])
    z = np.unique(np.concatenate([[531, 550, 554, 568, 573], np.arange(580, 712, 11.), np.arange(712, 723, 3.)]))
    P = []
    for h in z:
        q = r(h)
        c = geo.smooth([(sx * -3, sy * 16.5), (sx * q, sy * 16.5), (sx * q, sy * q), (sx * -3, sy * q)], min(8, (q - 16.5) * .45), 4)
        P.append([(x + u, y + v, h) for u, v in c])
    out.solid(grid(arr(P), cv=True, caps=True), 'Plastic', group, angle=50)
    c = geo.smooth([(sx * -6, sy * 18.5), (sx * 27, sy * 18.5), (sx * 27, sy * 31.6), (sx * -6, sy * 31.6)], 5, 4)
    out.solid(slab(c + arr([x, y]), plane((0, 0, 0), (1, 0, 0), (0, 1, 0)), 777, 820, bevel=2.5), 'Plastic', group, angle=40)


def pressed(out, us, vs, h, S, thick, mat, below=None):
    """Sheet with pressed shapes: height function on grid lines us x vs, both faces."""
    U, V = np.meshgrid(us, vs, indexing='ij')
    q = np.stack([U.ravel(), V.ravel()], 1)
    H = h(U, V)
    for d, flip in ((0, False), (-thick, True)):
        p, t = grid(S(q, (H + d).ravel()).reshape(*U.shape, 3))
        fn = np.cross(p[t[0, 1]] - p[t[0, 0]], p[t[0, 2]] - p[t[0, 0]])
        up = S(arr([[0, 0]]), [1])[0] - S(arr([[0, 0]]), [0])[0]
        out.solid((p, t if (fn @ up > 0) != flip else t[:, ::-1]), below if flip and below else mat, closed=False, angle=50)


def lines(lo, hi, marks, gap):
    """Grid coordinates that contain all marks and no step larger than gap."""
    m = np.unique(np.round(np.concatenate([[lo, hi], [v for v in marks if lo < v < hi]]), 3))
    r = [np.linspace(a, b, max(2, int(np.ceil((b - a) / gap)) + 1))[:-1] for a, b in zip(m[:-1], m[1:])]
    return np.concatenate(r + [[hi]])


def body(out):
    y = Y0 - 30
    for s in (1, -1):
        B = 'BoardL' if s > 0 else 'BoardR'
        panel(out, (X0 + 33, s * y), (X1 - 24, s * y), (0, s), B)
        corner(out, X0 + 30, s * y, -1, s, B)
        corner(out, X1 - 26, s * y, 1, s, B)
        out.pivots[B] = (-585, s * 606, 524)
    panel(out, (X0 + 30, -y - 15), (X0 + 30, y + 15), (-1, 0), 'Boot')
    out.pivots['Boot'] = (X0 + 14, 0, 522)
    # tailgate lettering, pressed out of the sheet
    font = next((f for f in SERIF if os.path.exists(f)), SERIF[-1])
    print('tailgate font', font)
    bulge = skin.pchip([(588, 27.4), (612, 28.6), (630, 28.7), (652, 28.2), (672, 26.9), (688, 25.2)])
    S = lambda q, h: np.stack([X0 + 30 - bulge(q[:, 1]) - np.reshape(h, -1), -q[:, 0], q[:, 1]], 1)
    v, t = geo.pressed_text('PIAGGIO', 88, 5.5, 1.1, font)
    v[:, 0] *= 700 / np.ptp(v[:, 0])
    out.solid((S(v[:, :2] + [-12, 637], v[:, 2] * 1.9 - .1), t), 'Alu', 'BootBadges', closed=False, angle=65)
    # front wall
    f = lambda y, z: (-7 * step(np.maximum(np.abs(y) - 548, np.abs(z - 682) - 112), 6, -6)
                      + 6 * step(np.maximum(np.abs(y) - 520, np.abs(z - 746) - 30), 5, -5)
                      + 6 * step(np.maximum(np.abs(y) - 520, np.abs(z - 665) - 30), 5, -5)
                      - 5 * step(np.maximum(np.abs(y) - 535, np.abs(z - 600) - 14), 5, -5))
    mk = lambda c, w: [c + i for i in np.linspace(-w, w, 5)]
    ys = lines(-604, 604, [s * v for s in (1, -1) for c, w in ((548, 6), (520, 5), (535, 5)) for v in mk(c, w)], 60)
    zs = lines(532, 814, sum([mk(c, 6) for c in (794, 570, 776, 716, 695, 635, 614, 586)], []), 60)
    S = lambda q, h: np.stack([X1 - 1 + np.reshape(h, -1), q[:, 0], q[:, 1]], 1)
    pressed(out, ys, zs, f, S, 2, 'Paint')
    out.solid(box((X1 - 10, 0, 815), (20, 1196, 4), 1.5), 'Paint')
    out.solid(box((X1 - 10, 0, 533), (20, 1208, 4), 1), 'Paint')
    for s in (1, -1):
        out.solid(box((X1 - 9, s * 603, 673), (18, 3, 280), .5), 'Paint')
        out.add(*turned([(5, 0), (5, .5), (0, .5)], (X1 - .6, s * 553, 804), (1, 0, 0), 14), 'Liner')
        for z in (560, 640, 700, 760):
            out.add(*turned([(4, 0), (3.4, .8), (0, 1)], (X1 - .8, s * 586, z), (1, 0, 0), 12), 'Paint')
    # floor with lengthwise ribs
    c = np.arange(-5, 6) * 104.0
    g = lambda x, y: 7 * step(np.maximum(np.min(np.abs(y[..., None] - c), -1) - 25, np.abs(x + 585) - 640), 6, -6)
    xs = lines(X0 + 30, X1 - 4, [-585 + s * (640 + w) for s in (1, -1) for w in (-6, -3, 0, 3, 6)], 90)
    ys = lines(-600, 600, [a + s * (25 + w) for a in c for s in (1, -1) for w in (-6, -3, 0, 3, 6)], 60)
    pressed(out, xs, ys, g, lambda q, h: np.stack([q[:, 0], q[:, 1], 581 + np.reshape(h, -1)], 1), 2, 'Paint', 'PaintUnder')
    # frame below the floor
    for y in (-330, 330):
        out.solid(box((-585, y, 556), (1380, 44, 46), 2), 'PaintUnder')
    for x in (-1235, -930, -620, -240, 80):
        out.solid(box((x, 0, 560), (40, 1190, 38), 2), 'PaintUnder')
    out.solid(box((X0 + 36, 0, 556), (6, 1196, 46), 1), 'PaintUnder')
    for s in (1, -1):
        out.solid(box((-585, s * 594, 562), (1360, 6, 34), 1), 'PaintUnder')
    # drop side hinges
    for y in (232, -232):
        out.solid(box((X0 + 14, y, 524), (30, 46, 9), 2.5), 'Alu', 'Boot')
        out.add(*rod((X0 + 14, y - 23, 519), (X0 + 14, y - 62, 519), 6, 14), 'Paint')
        out.solid(box((X0 + 32, y - 40, 526), (34, 42, 10), 2), 'Paint')
    for s in (1, -1):
        for x in (-985, -160):
            out.solid(box((x, s * 606, 524), (46, 28, 9), 2.5), 'Alu', 'BoardL' if s > 0 else 'BoardR')
            out.solid(box((x + 44, s * 592, 522), (44, 26, 26), 3), 'Paint')
            out.add(*turned([(7, 0), (7, 1), (0, 1)], (x + 44, s * 605.4, 520), (0, s, 0), 14), 'Liner')


def latches(out):
    for s in (1, -1):
        B = 'BoardL' if s > 0 else 'BoardR'
        # hook plate that wraps around the corner
        out.solid(box((X0 + 21, s * 613.5, 757), (56, 4, 34), 1), 'Paper', B)
        out.solid(box((X0 + 62, s * 613, 757), (40, 3, 17), 1), 'Zinc', B)
        out.solid(box((X0 + 4, s * 606, 757), (16, 18, 40), 2, 3, 1), 'Paper', B)
        out.solid(box((X0 + 13, s * 606, 757), (5, 26, 26), 1), 'Zinc', B)
        # body, lever with rubber grip, wire bow
        out.solid(box((X0 + 7, s * 584, 756), (17, 34, 23), 2.5, 4, 1), 'Trim', 'Boot')
        out.solid(box((X0 + 2, s * 520, 756), (9, 96, 13), 2, 3, 1), 'Trim', 'Boot')
        out.solid(box((X0 - 1, s * 494, 757), (13, 58, 15), 3, 4, 1), 'RubberSeal', 'Boot')
        out.solid(box((X0 + 15, s * 530, 748), (4, 130, 20), 1), 'Zinc', 'Boot')
        for z in (742, 772):
            out.add(*geo.tube(bend([(X0 + 2, s * 556, 757 + (z - 757) * .55), (X0 + 1, s * 560, z), (X0 - 1, s * 604, z), (X0 - 2, s * 616, z - (z - 757) * .5), (X0 - 2, s * 616, 757)], 5, 4), 1.9, 8), 'Trim', 'Boot')
        for z in (746, 768):
            out.add(*turned([(3.6, 0), (3, 1.8), (0, 2.4)], (X0 + 34, s * 615.4, z), (0, s, 0), 12), 'Chrome', B)


def tail(out):
    x = -1284.0
    for s in (1, -1):
        # housing: face plate and side wing
        S = plane((x, 0, 0), (0, -1, 0), (0, 0, 1))
        face = geo.smooth([(-s * 432, 377), (-s * 432, 526), (-s * 602, 526), (-s * 602, 350), (-s * 588, 334), (-s * 432, 334)], 8)
        hole = rrect(-s * 511, 442, 142, 124, 9)
        out.solid(slab(face, S, -3, 0, [hole], bevel=1.2), 'Paint')
        S1 = plane((0, s * 599, 0), (1, 0, 0), (0, 0, 1))
        wing = geo.smooth([(x - 2, 345), (x, 526), (-1150, 526), (-1156, 480), (-1172, 420), (-1192, 372), (-1212, 350), (-1240, 335), (x + 8, 334)], 14, 4)
        out.solid(slab(wing, lambda q, h: S1(q, np.reshape(h, -1)), -2, 2, bevel=1), 'Paint')
        out.solid(box((x + 38, s * 515, 336), (60, 166, 3), 1), 'Paint')
        # lamp: black tray behind, lens in three fields
        out.solid(box((x + 24, s * 511, 442), (46, 148, 130), 4), 'Plastic')
        out.solid(slab(rrect(-s * 511, 442, 146, 128, 10), S, -1, 5, [rrect(-s * 511, 442, 136, 118, 6)], bevel=1.5), 'Trim')
        for z0, z1, lens, back in ((454, 501, 'LensAmber', 'LampAmber'), (408, 453, 'LensRed', 'LampRed'), (383, 407, 'LensRed', 'LampRed')):
            q = rrect(-s * 511, (z0 + z1) / 2, 135.6, z1 - z0, 3)
            out.solid(slab(q, S, 6, 14, bevel=4, seg=3), lens, 'Glass', angle=50)
            out.solid(slab(q, S, 0, 3), back)
            n = 20
            for i in range(n):                                # fluted inside of the lens
                yy = -s * 511 + (i - n / 2 + .5) * 6.5
                if z1 - z0 > 30:
                    out.solid(slab(rrect(yy, (z0 + z1) / 2, 3.4, z1 - z0 - 8, 1), S, 2.5, 6.2, bevel=1.5, seg=1), back)
        out.solid(slab(rrect(-s * 511 + s * 40, 395, 42, 19, 2), S, 13, 14.8, bevel=.6), 'LampRedBright', 'Glass')
        for a, z in ((-1, 453.5), (1, 453.5)):
            out.add(*turned([(4, 0), (3.6, 1.4), (0, 2)], S(arr([[-s * 511 + a * 61, z]]), [13.6])[0], (-1, 0, 0), 12), 'ScrewRed')
        # side reflector
        out.solid(slab(rrect(-1206, 503, 92, 24, 7), S1, *((1, 8) if s < 0 else (-8, -1))), 'LampAmber')
        q = rrect(-1206, 503, 88, 20, 6)
        S2 = lambda q, h: np.stack([q[:, 0], s * (600.8 + np.reshape(h, -1)), q[:, 1]], 1)
        out.solid(slab(q, S2, 0, 9, bevel=2.5), 'LensAmber', 'Glass')
        # cable of the lamp
        out.add(*geo.tube(bend([(x + 46, s * 440, 455), (x + 70, s * 400, 440), (x + 80, s * 330, 500), (x + 90, s * 300, 540)], 30, 6), 4, 8), 'RubberSeal')
        out.solid(box((x + 40, s * 436, 455), (26, 14, 34), 4), 'Plastic')
    # bumper: folded channel, set back at the ends
    c = arr([(x + 9, -600, 356), (x + 9, -470, 356), (x + 5, -420, 355), (-1307, -330, 350), (-1316, -215, 349), (-1318, 0, 348)])
    c = np.concatenate([c, (c * [1, -1, 1])[::-1][1:]])
    c = bend(c, 40, 4)
    h = np.where(np.abs(c[:, 1]) > 400, 21, 18)
    ring = arr([(-12, -1), (-11, -.94), (0, -1), (9, -.98), (12, -.82), (12, .82), (9, .98), (-11, 1), (-12, .94)])
    P = np.stack([np.stack([a[0] - ring[:, 0], np.full(9, a[1]), a[2] + ring[:, 1] * k], 1) for a, k in zip(c, h)])
    out.solid(grid(P, cv=True, caps=True), 'Paint', angle=30)
    S = plane((-1329.4, 0, 0), (0, -1, 0), (0, 0, 1))
    out.solid(slab(rrect(0, 348, 330, 19, 9.4, 6), S, -2, 0.0, bevel=.0), 'RubberSeal')
    out.solid(slab(rrect(0, 348, 326, 15, 7.4, 6), S, -1, .6, bevel=.5), 'RubberSeal')
    for y in (-205, 205, -340, 340):
        out.add(*turned([(4, 0), (3.4, 1.4), (0, 2)], (-1304, y, 368 + (abs(y) > 300)), (0, 0, 1), 12), 'Chrome')
    # carrier of the number plate with its lamp
    S = plane((-1238, 0, 0), (0, -1, 0), (0, 0, 1))
    out.solid(slab(geo.smooth([(-72, 340), (72, 340), (62, 400), (88, 500), (88, 540), (-88, 540), (-88, 500), (-62, 400)], 8), S, -3, 0, [geo.smooth([(-42, 385), (42, 385), (36, 458), (-36, 458)], 6)], bevel=.8), 'Frame')
    out.solid(slab(rrect(0, 424, 140, 120, 7), S, 3, 4.6, bevel=.5), 'Plate')
    T = lambda q, h: S(q, h)
    letters(out, 'X4', lambda q, h: S(q + [-26, 451], h), 38, 4, 5.2, 'PlateBlack', 'Badges', spacing=1.08)
    letters(out, 'BZ7K', lambda q, h: S(q + [0, 397], h), 38, 4, 5.2, 'PlateBlack', 'Badges', spacing=1.04)
    out.solid(slab(circle(38, 451, 11, 24), S, 4, 5, [circle(38, 451, 8.6, 24)]), 'PlateBlack', 'Badges')
    out.solid(slab(arr([(38 + r * np.sin(a), 451 + r * np.cos(a)) for a, r in zip(np.arange(10) * np.pi / 5, [6.6, 2.7] * 5)]), S, 4, 5), 'PlateBlack', 'Badges')
    out.solid(box((-1246, 0, 497), (24, 64, 14), 4), 'Plastic')
    out.solid(box((-1252, 0, 490), (12, 40, 4), 1.5), 'Lens', 'Glass')
    out.solid(box((-1300, 0, 320), (34, 96, 22), 6), 'Plastic')
    out.add(*rod((-1300, 30, 312), (-1300, 30, 300), 6), 'LampRed')


def build(out):
    body(out)
    latches(out)
    tail(out)
