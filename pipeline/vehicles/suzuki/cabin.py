"""Cabin of the 1987 JX: angular dash with binnacle, three-spoke wheel, cloth seats, levers, door cards, rear bench."""
import numpy as np

import geo
import outlines as O
import skin
from geo import box, spin, tube, prism, rect, plate, letters, superellipse
from parts import add as _add, curve3, screw, X, Y, Z
from shell import grid, THICK, side, limit


def add(out, s, mat, group='Interior', both=False):
    _add(out, s, mat, group, both)


def rounded_block(lo, hi, r):
    """Cushion-like body: rounded box as an implicit surface."""
    lo, hi = geo.arr(lo), geo.arr(hi)
    c, h = (lo + hi) / 2, (hi - lo) / 2

    def f(x, y, z):
        q = np.stack([np.abs(x - c[0]) - h[0] + r, np.abs(y - c[1]) - h[1] + r, np.abs(z - c[2]) - h[2] + r])
        return np.linalg.norm(np.maximum(q, 0), axis=0) + np.minimum(q.max(0), 0) - r
    return f, lo, hi


def turn_y(s, at, deg):
    """Turn around a cross axis: positive leans back."""
    a = np.radians(deg)
    M = np.array([[np.cos(a), 0, np.sin(a)], [0, 1, 0], [-np.sin(a), 0, np.cos(a)]])
    o = np.asarray(at, float)
    return (s[0] - o) @ M.T + o, s[1], s[2] @ M.T


def cushion(lo, hi, r, cell=16, seams=(), axis=0, depth=4, wide=7):
    """Padding with stitched channels across: seams are positions along the axis."""
    f, lo, hi = rounded_block(lo, hi, r)

    def g(x, y, z):
        d = f(x, y, z)
        v = (x, y, z)[axis]
        for s in seams:
            d = d + depth * np.exp(-((v - s) / wide) ** 2)
        return d
    return geo.blob(g, lo, hi, cell)


def seat(out, cy):
    """Front seat: base, back, bolsters, piping, headrest, runners. cy: middle; the driver sits on the left."""
    w = 245
    x0, x1 = 1010, 1480
    parts = []
    base = cushion((x0, cy - 150, 690), (x1, cy + 150, 800), 34, 15.5, [1105, 1190, 1275, 1360], 0)
    parts.append((turn_y(base, (x1, 0, 700), 5), 'Cloth'))
    for s in (-1, 1):
        a, b = sorted((cy + s * 140, cy + s * w))
        parts.append((turn_y(cushion((x0 - 5, a, 680), (x1, b, 822), 32, 19), (x1, 0, 700), 5), 'SeatSide'))
    at = (1455, 0, 760)
    back = cushion((1410, cy - 150, 770), (1500, cy + 150, 1290), 32, 15, [890, 985, 1080, 1175], 2)
    parts.append((turn_y(back, at, 17), 'Cloth'))
    for s in (-1, 1):
        a, b = sorted((cy + s * 138, cy + s * 235))
        parts.append((turn_y(cushion((1385, a, 770), (1512, b, 1270), 34, 15), at, 17), 'SeatSide'))
    parts.append((turn_y(cushion((1470, cy - 215, 770), (1530, cy + 215, 1300), 28, 26), at, 17), 'SeatSide'))
    parts.append((turn_y(cushion((1412, cy - 130, 1345), (1502, cy + 130, 1500), 42, 13), at, 17), 'Cloth'))
    for y in (-55, 55):
        parts.append((turn_y(tube([(1462, cy + y, 1270), (1462, cy + y, 1360)], 6, 10), at, 17), 'Chrome'))
    for y in (-205, 205):                                                     # piping
        q = np.array([(1392, cy + y * .7, 800), (1386, cy + y * .7, 1050), (1398, cy + y * .7, 1255)])
        parts.append((turn_y(tube(q, 3, 6), at, 17), 'Interior'))
    for s, m in parts:
        add(out, s, m)
    for y in (-180, 180):
        add(out, box((1020, cy + y - 14, 572), (1500, cy + y + 14, 592), 2), 'Metal')
        add(out, box((1060, cy + y - 5, 592), (1090, cy + y + 5, 690), 1), 'Interior')
        add(out, box((1400, cy + y - 5, 592), (1430, cy + y + 5, 690), 1), 'Interior')
    add(out, tube([(1030, cy - 150, 640), (1000, cy - 100, 630), (1000, cy + 60, 630)], 6, 8), 'Metal')
    s = 1 if cy > 0 else -1
    add(out, spin([(0, 16), (24, 16), (28, 10), (28, 0)], (1480, cy + s * 236, 735), Y * s, 20), 'Plastic')
    add(out, tube([(1480, cy + s * 248, 735), (1400, cy + s * 252, 760)], [9, 7], 8), 'Plastic')


def bench(out):
    add(out, cushion((1900, -430, 760), (2230, 430, 850), 32, 24, [2010, 2110], 0), 'Cloth')
    b = cushion((2225, -430, 850), (2300, 430, 1230), 28, 24, [960, 1060, 1150], 2)
    add(out, turn_y(b, (2260, 0, 850), 14), 'Cloth')
    add(out, box((1920, -420, 560), (1935, 420, 765), 2), 'Interior')
    for y in (-300, 300):
        add(out, tube([(1925, y, 552), (1925, y, 770)], 11, 10), 'Metal')
        add(out, tube([(2220, y, 552), (2235, y, 860), (2300, y, 1150)], 11, 10), 'Metal')


def dash(out):
    """Flat padded box over the whole width with the dials, round vents and a clock; heater, radio, glove box and switches below."""
    pr = [(560, 1098), (700, 1112), (786, 1110), (804, 1098), (811, 1075), (806, 975), (796, 960), (768, 950), (766, 868), (752, 856), (560, 856)]
    n = np.linspace(-598, 598, 25)
    width = lambda y, z: y * (1 - max(z - 1000, 0) * .00012)
    P = np.array([[(x, width(y, z), z) for y in n] for x, z in pr + pr[:1]])
    add(out, grid(P, out=lambda p: p - np.array([680, 0, 980])), 'Dash')
    for s in (-1, 1):
        end = lambda k: (np.column_stack([k[:, 0], np.full(len(k), s * 592.), k[:, 1]]), *[np.tile([0, float(s), 0], (len(k), 1))] * 2)
        add(out, plate(np.array(pr), end, depth=1), 'Dash')
    f = lambda x, y, z: geo.sheet((x, y, z), -Y, Z)                            # faces the seats; u to the driver's right

    # instrument panel: speed left, revs right, two small gauges between
    cy, cz = 318, 1042
    hood = O.rounded([(-166, -76, 10), (-166, 84, 16), (166, 84, 16), (166, -76, 10)])
    c = f(830, cy, cz)
    big = [superellipse(u, 6, 60, 60, 48) for u in (-94, 94)]
    small = [rect(-19, 19, v - 20, v + 20, 3) for v in (32, -20)]
    add(out, plate(hood, c, big + small, depth=96, bevel=4), 'Dash')
    add(out, plate(rect(-126, 126, -66, -58, 2), c, offset=.8, depth=1), 'Trim')
    for u in (-154, 154):
        for v in (-64, 70):
            add(out, plate(superellipse(u, v, 5, 5, 14), c, offset=1.6, depth=2, bevel=.6), 'Plastic')
    g = f(814, cy, cz)                                                        # in front of the pad
    add(out, plate(geo.inset(hood, 12), g, depth=2), 'PlateBlack')
    for u, marks, sweep, step, text, red in ((-94, 9, 270, 20, 'KM/H', 99), (94, 9, 250, 1, 'RPM', 6)):
        o = np.array([u, 6.])
        add(out, plate(superellipse(*o, 60, 60, 48), c, [superellipse(*o, 55, 55, 48)], offset=1.5, depth=16, bevel=1.5), 'Dash')
        for i in range(marks * 2 - 1):
            a = np.radians(225 - sweep * i / (marks * 2 - 2))
            d, e = np.array([np.cos(a), np.sin(a)]), np.array([-np.sin(a), np.cos(a)])
            l, w = (9, 1.0) if i % 2 == 0 else (5, .7)
            mat = 'Needle' if i / 2 >= red else 'DialYellow'
            add(out, plate(np.array([o + d * (51 - l) - e * w, o + d * 51 - e * w, o + d * 51 + e * w, o + d * (51 - l) + e * w]), g, offset=.7, depth=.5), mat)
            if i % 2 == 0:
                for q in letters(str(i // 2 * step), 7, stroke=.18):
                    add(out, plate(q + o + d * 33, g, offset=.7, depth=.5), mat)
        for q in letters(text, 6, stroke=.2):
            add(out, plate(q + o + [0, -36], g, offset=.7, depth=.5), 'DialYellow')
        a = np.radians(218)
        d, e = np.array([np.cos(a), np.sin(a)]), np.array([-np.sin(a), np.cos(a)])
        add(out, plate(np.array([o - d * 8 - e * 1.6, o + d * 43 - e * .6, o + d * 43 + e * .6, o - d * 8 + e * 1.6]), g, offset=5, depth=1), 'Plate')
        add(out, plate(superellipse(*o, 8, 8, 20), g, offset=7, depth=5, bevel=1), 'Plastic')
    for v in (32, -20):                                                       # temperature and fuel
        b = np.array([-8., v - 12])
        for i in range(4):
            a = np.radians(88 - 26 * i)
            d, e = np.array([np.cos(a), np.sin(a)]), np.array([-np.sin(a), np.cos(a)])
            add(out, plate(np.array([b + d * 18 - e * .7, b + d * 23 - e * .7, b + d * 23 + e * .7, b + d * 18 + e * .7]), g, offset=.7, depth=.5), 'DialYellow')
        d, e = np.array([.6, .8]), np.array([-.8, .6])
        add(out, plate(np.array([b - e, b + d * 21 - e * .5, b + d * 21 + e * .5, b + e]), g, offset=3, depth=.8), 'Plate')
    add(out, plate(geo.inset(hood, 5), f(826, cy, cz), depth=1), 'Lens', 'Glass')

    # round vents, clock, name
    pad = f(812.5, 0, 0)
    for u in (-540, -92, 150, 540):
        ring = superellipse(u, 1034, 37, 37, 40)
        add(out, plate(ring, pad, [geo.inset(ring, 6)], offset=4, depth=9, bevel=2.5), 'Dash')
        add(out, plate(geo.inset(ring, 5), pad, offset=.4, depth=1), 'Liner')
        for k in (-13, 0, 13):
            h = np.sqrt(30 ** 2 - k * k)
            add(out, plate(rect(u - h, u + h, 1034 + k - 1, 1034 + k + 1), pad, offset=2.6, depth=2), 'Plastic')
            add(out, plate(rect(u + k - 1, u + k + 1, 1034 - h, 1034 + h), pad, offset=2.2, depth=1.6), 'Plastic')
    ring = superellipse(30, 1034, 33, 33, 40)
    add(out, plate(ring, pad, offset=6, depth=9, bevel=3), 'Plastic')
    add(out, plate(rect(10, 50, 1026, 1045, 2), pad, offset=6.6, depth=1), 'PlateBlack')
    for q in letters('10-28', 11, 32, stroke=.15):
        add(out, plate(q + [30, 1035.5], pad, offset=7.2, depth=.6), 'ClockGreen')
    add(out, plate(rect(432, 502, 993, 1009, 2), pad, offset=.4, depth=3), 'PlateBlack')
    for q in letters('samurai', 9, 60, stroke=.19):
        add(out, plate(q + [467, 1001], pad, offset=1.1, depth=.7), 'Plate')

    # grab rail under the pad, glove box with lock, ashtray
    add(out, tube(curve3([(770, -176, 948), (818, -186, 940), (822, -230, 938), (822, -420, 938), (822, -596, 938)]), 12, 14), 'Dash')
    c = f(768, 0, 0)
    add(out, plate(rect(205, 588, 862, 924, 6), c, offset=9, depth=12, bevel=2), 'Dash')
    add(out, plate(superellipse(396, 900, 13, 13, 28), c, offset=13, depth=6, bevel=2), 'Plastic')
    add(out, plate(superellipse(396, 900, 6, 6, 18), c, offset=14, depth=3), 'Metal')
    add(out, plate(rect(112, 196, 896, 938, 4), c, offset=9, depth=12, bevel=2), 'Dash')
    add(out, plate(rect(118, 190, 914, 917), c, offset=9.6, depth=1), 'Liner')
    # heater levers
    add(out, plate(rect(-118, 104, 888, 942, 6), c, offset=4, depth=6, bevel=2), 'Dash')
    add(out, plate(rect(-108, 94, 895, 935, 3), c, offset=5, depth=1), 'PlateBlack')
    for v, k in ((924, -40), (907, 34)):
        add(out, plate(rect(-94, 80, v - 1.5, v + 1.5, 1), c, offset=5.6, depth=.8), 'DialYellow' if v < 910 else 'StripeGrey')
        add(out, plate(rect(k - 9, k + 9, v - 6, v + 6, 2), c, offset=17, depth=14, bevel=2), 'Plastic')
    # radio in its own box
    add(out, box((640, -138, 790), (806, 112, 858), 5, 6), 'Dash')
    r = f(806, 0, 0)
    add(out, plate(rect(-104, 78, 798, 850, 3), r, offset=2, depth=3, bevel=.8), 'Trim')
    add(out, plate(rect(-58, 34, 822, 844, 2), r, offset=2.8, depth=1), 'PlateBlack')
    add(out, plate(rect(-52, 28, 830, 838, 1), r, offset=3.4, depth=.7), 'StripeGrey')
    for u in (-82, 56):
        add(out, spin([(0, 15), (10, 15), (12, 13), (12, 0)], (808, -u, 824), X, 20), 'Plastic')
    for i in range(5):
        add(out, plate(rect(-54 + i * 18, -40 + i * 18, 803, 811, 1), r, offset=9, depth=8, bevel=1), 'Plastic')
    add(out, spin([(0, 18), (11, 18), (11, 10), (14, 10), (17, 8), (17, 0)], (806, -106, 824), X, 24), 'Chrome')
    # switches left of the wheel
    for i in range(4):
        u, v = -556 + 46 * (i % 2), 912 - 40 * (i // 2)
        add(out, plate(rect(u - 19, u + 19, v - 17, v + 17, 3), c, offset=3, depth=4, bevel=1.5), 'Dash')
        if i == 0:
            add(out, plate(rect(u - 12, u + 12, v - 12, v + 12, 2), c, offset=8, depth=6, bevel=2), 'Plastic')
            add(out, plate(rect(u - 8, u + 8, v - 9, v - 5), c, offset=8.6, depth=.8), 'Needle')
        if i == 2:
            add(out, spin([(0, 16), (10, 16), (12, 14), (12, 0)], (770, -u, v), X, 20), 'Plastic')


def steering(out):
    """Wheel with three broad spokes and a round pad, column, two levers."""
    c = np.array([905., 318, 1010])
    ax = np.array([.87, 0, .49])                                              # points at the driver
    ax /= np.linalg.norm(ax)
    u, v = Y, np.cross(ax, Y)
    v = v if v[2] > 0 else -v
    a = np.linspace(0, 2 * np.pi, 72, endpoint=False)
    ring = c + 190 * (np.cos(a)[:, None] * u + np.sin(a)[:, None] * v)
    add(out, tube(ring, 14, 14, True, up=ax), 'Dash')
    for w in (0, np.pi, -np.pi / 2):
        d = np.cos(w) * u + np.sin(w) * v
        s = np.cross(ax, d)
        add(out, tube([c - ax * 14 + d * 40, c - ax * 13 + d * 84, c - ax * 9 + d * 120, c + d * 182], [44, 33, 28, 29], 14, flat=.26, up=ax), 'Dash')
        for k in (84, 94, 104):                                               # three ribs across every spoke
            m = c - ax * 6 + d * k
            add(out, tube([m - s * 31 - ax * 7, m - s * 24, m + s * 24, m + s * 31 - ax * 7], [3, 5, 5, 3], 8), 'Dash')
    add(out, spin([(0, 18), (40, 17), (60, 13), (70, 6), (73, -4), (70, -20), (60, -34)], c, ax, 40, 60), 'Dash')
    f = lambda q: (c + ax * 17.2 + q[:, :1] * -u + q[:, 1:] * v, np.tile(ax, (len(q), 1)), np.tile(ax, (len(q), 1)))
    add(out, plate(rect(-33, 33, 6, 20, 1.5), f, offset=1.2, depth=3, bevel=.4), 'PlateBlack')
    for i, q in enumerate(letters('SUZUKI', 9, 58, stroke=.2)):
        add(out, plate(q + [0, 13], f, offset=1.9 + i % 3 * .03, depth=.7), 'Plate')
    add(out, tube([c - ax * 30, c - ax * 95], [44, 50], 20), 'Plastic')
    add(out, tube([c - ax * 90, c - ax * 230], [40, 40], 16), 'Interior')
    add(out, tube([c - ax * 220, (480, 313, 720)], 14, 12), 'Metal')
    for s in (-1, 1):
        add(out, tube([c - ax * 62 + u * s * 40, c - ax * 56 + u * s * 120 + v * 12, c - ax * 48 + u * s * 172 + v * 16], [8, 7, 9], 10), 'Plastic')
    add(out, spin([(0, 14), (14, 12), (14, 0)], c - ax * 110 - u * 44, -Y, 16), 'Metal')


def controls(out):
    # tunnel with gear lever, transfer lever, handbrake, pedals
    sec = [(-150, 552), (-140, 600), (-105, 640), (0, 655), (105, 640), (140, 600), (150, 552)]
    xs = np.linspace(520, 1350, 10)
    P = np.array([[(x, y * np.interp(x, [520, 1350], [1.3, .75]), 552 + (z - 552) * np.interp(x, [520, 900, 1350], [1.6, 1, .45])) for x in xs] for y, z in sec])
    add(out, grid(P, out=lambda p: np.array([0, 0, 1.]) + p * [0, .004, 0]), 'Carpet')
    for x, y, h, knob, lean in ((905, 10, 250, 25, .28), (1070, -20, 150, 20, .1)):
        z = 552 + 103 * np.interp(x, [520, 900, 1350], [1.6, 1, .45]) - 4
        tilt = .163 if x < 1000 else .126                                     # lies on the falling tunnel
        U = np.array([1, 0, -tilt]) / np.hypot(1, tilt)
        add(out, prism(rect(-78, 78, -62, 62, 10), (x, y, z + 8), U, Y, 10, 2), 'GearPlate')
        for a in (-68, 68):
            for b in (-52, 52):
                add(out, spin([(0, 5), (6, 4), (6, 0)], np.array([x, y + b, z + 13]) + U * a, (tilt, 0, 1), 10), 'Rubber')
        add(out, spin([(52, 0), (50, 10), (44, 12), (46, 22), (36, 25), (37, 36), (26, 40), (26, 52), (13, 60), (9, 74)], (x, y, z + 10), (tilt, 0, 1), 28, 60), 'Rubber')
        top = np.array([x + h * lean, y + 6, z + h])
        add(out, tube(curve3([(x, y, z + 60), (x + h * lean * .5, y, z + h * .55), top], 10), [7] * 10, 10), 'Metal')
        s = spin([(0, 24), (12, 22), (knob * .85, 10), (knob * .9, -6), (12, -30), (8, -38)], top, (lean, 0, 1), 24, 60)
        add(out, s, 'Plastic')
    add(out, tube(curve3([(1330, 25, 610), (1240, 25, 650), (1130, 25, 690), (1070, 25, 712)]), [15] * 21 + [12], 12), 'Interior')
    add(out, spin([(0, 8), (6, 8), (7, 0)], (1066, 25, 714), (-1, 0, .3), 12), 'Chrome')
    for y, w, zz in ((235, 34, 690), (330, 40, 690), (420, 26, 680)):
        add(out, tube([(545, y, 900), (600, y, 800), (668, y, zz)], 7, 8), 'Interior')
        add(out, prism(rect(-w, w, -26 if w > 30 else -60, 26, 5), (676, y, zz), Y, np.array([-.35, 0, .94]), 9, 2), 'Rubber')
    # mirror, sun visors, lamp, belts, grab handles
    m = np.array([820., -10, 1492])
    add(out, tube([(840, 0, 1560), (838, 0, 1515), m + [0, 5, 0]], [10, 8, 8], 10), 'Plastic')
    add(out, prism(O.rounded([(-112, -28, 14), (-105, 30, 18), (105, 30, 18), (112, -28, 14)]), m, Y, np.array([.2, 0, .98]), 24, 5), 'Plastic')
    add(out, prism(O.rounded([(-105, -22, 10), (-98, 24, 14), (98, 24, 14), (105, -22, 10)]), m + [12.4, 0, 0], Y, np.array([.2, 0, .98]), 1.2, .2), 'Mirror')
    for s in (-1, 1):
        q = O.rounded([(-190, -75, 20), (-190, 75, 20), (190, 75, 20), (190, -75, 20)])
        add(out, prism(q, (928, s * 290, 1545), Y, np.array([.97, 0, .16]), 14, 5), 'Headliner')
        add(out, tube([(866, s * 90, 1530), (862, s * 470, 1530)], 4, 8), 'Plastic')
        x = 1560                                                              # belts at the pillar
        add(out, spin([(0, 14), (17, 12), (20, 0)], (x, s * 552, 1390), -Y * s, 20), 'Plastic')
        q = curve3([(x, s * 536, 1385), (x - 4, s * 560, 1100), (x + 6, s * 612, 800), (x + 10, s * 618, 620)], 16)
        add(out, tube(q, 23, 6, flat=.06, up=(0, 1, 0)), 'Belt')
        add(out, box((x - 20, min(s * 600, s * 640), 570), (x + 50, max(s * 600, s * 640), 680), 4), 'Plastic')
        add(out, box((x - 18, min(s * 534, s * 548), 900), (x + 14, max(s * 534, s * 548), 965), 3), 'Plastic')
        add(out, tube([(1390, s * 85, 590), (1370, s * 85, 730)], 9, 8), 'Interior')
        add(out, box((1355, s * 85 - 14, 725), (1385, s * 85 + 14, 780), 3), 'Plastic')
    add(out, box((1300, -55, 1602), (1390, 55, 1622), 4, 8), 'Plastic')
    add(out, box((1310, -45, 1597), (1380, 45, 1604), 2, 6), 'Lens', 'Glass')


def door_cards(out):
    """Inside of the doors: black card with two cloth fields and the pull between them, crank, lever; ribbed sheet below."""
    f = skin.field
    lean = np.array([0, -30, 433]) / np.hypot(30, 433)                         # flat card in front of the folded sheet
    face = np.cross(X, lean) * -np.sign(np.cross(X, lean)[1])
    at = lambda q: np.array([(612 + u * 868, 625 + v * 430) for u, v in q])
    c = O.rounded([(626, 640, 26), (612, 1040, 20), (1482, 1058, 20), (1412, 628, 40)])

    def inside(q):
        p = np.column_stack([q[:, 0], 650 - (q[:, 1] - 625) * 30 / 433, q[:, 1]])
        return p, np.tile(face, (len(q), 1)), np.tile(face, (len(q), 1))
    add(out, plate(c, inside, offset=5, depth=26, bevel=2.5), 'Interior', 'DoorF', True)
    upper = [(.20, .77), (.23, .85), (.91, .875), (.925, .68), (.84, .49), (.53, .51), (.27, .73)]
    lower = [(.04, .36), (.07, .74), (.17, .76), (.30, .60), (.50, .42), (.86, .33), (.83, .12), (.40, .12)]
    for q in (upper, lower):
        m = O.rounded([(*p, 18) for p in at(q)])
        add(out, plate(m, inside, offset=8, depth=4, bevel=2), 'DoorCloth', 'DoorF', True)
        m = m if geo.area(m) > 0 else m[::-1]
        p, n, _ = inside(geo.resample(m, 20))
        add(out, tube(p + n * 6.5, 2.6, 6, True), 'Interior', 'DoorF', True)
    k = lambda x, z, h=0.0: (lambda r: r[0][0] + r[1][0] * h)(inside(np.array([[x, z]], float)))
    sk = geo.on_skin('side', square=True)
    w = lambda x, z: (lambda r: r[0][0] - r[1][0] * (THICK + .6))(sk(np.array([[x, z]], float)))      # on the sheet itself
    g = at([(.27, .67), (.33, .61), (.41, .52), (.49, .455)])
    add(out, tube([k(*g[0], 6), k(*g[1], 34), k(*g[2], 36), k(*g[3], 6)], [13, 14, 14, 13], 12), 'Plastic', 'DoorF', True)
    o, e = (k(*q, 8) for q in at([(.17, .60), (.125, .36)]))
    add(out, spin([(0, 14), (22, 12), (26, 0)], o, -Y, 24), 'Plastic', 'DoorF', True)
    add(out, tube([o + [0, -16, 0], e + [0, -18, 0]], [9, 7], 10), 'Plastic', 'DoorF', True)
    add(out, spin([(0, 38), (12, 36), (13, 12), (8, 8)], e, -Y, 18), 'Plastic', 'DoorF', True)
    x, z = at([(.285, .85)])[0]
    add(out, plate(rect(x - 46, x + 46, z - 31, z + 31, 8), inside, offset=14, depth=12, bevel=3), 'Plastic', 'DoorF', True)
    add(out, tube([k(x - 26, z, 17), k(x + 30, z + 4, 22)], 8, 8), 'Chrome', 'DoorF', True)
    for i in range(5):                                                       # ribs pressed into the sheet
        z = 541 + i * 15
        add(out, tube([w(660, z), w(1000, z + 1), w(1372 + i * 6, z + 2)], 4.5, 6), 'Paint', 'DoorF', True)
    add(out, spin([(0, 10), (5, 10), (6, 0)], w(1420, 1085), Z, 12), 'Plastic', 'DoorF', True)


def boot_card(out):
    s = geo.on_skin('rear', square=True)

    def inside(q):
        p, n, a = s(q)
        return p - n * (THICK + .6), -n, -n
    c = O.rounded([(-520, 660, 30), (-505, 1100, 30), (505, 1100, 30), (520, 660, 30)])
    _add(out, plate(c, inside, offset=5, depth=6, bevel=2.5, step=50, grid=70), 'Interior', 'Boot', False)
    _add(out, plate(rect(410, 500, 985, 1025, 6), inside, offset=9, depth=6, bevel=2), 'Plastic', 'Boot', False)


def steps(out):
    for cy in (310, -310):
        seat(out, cy)
    for f in (bench, dash, steering, controls, door_cards, boot_card):
        f(out)
