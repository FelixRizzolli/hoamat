"""Ladder frame, leaf springs, solid axles, drive line, exhaust, tank, steering."""
import numpy as np

import geo
import outlines as O
from geo import box, spin, tube, prism, rect
from measure import WHEELBASE, AXLE_Z, TRACK_FRONT, TRACK_REAR
from parts import add, curve3, hexbolt, X, Y, Z


def frame(out):
    # rails: height of the middle line along the car; they rise over both axles
    x = np.array([-500, -330, -180, 0, 180, 330, 520, 1000, 1480, 1660, 1850, 2030, 2210, 2400, 2640.])
    z = np.array([505, 510, 535, 545, 530, 440, 345, 340, 345, 440, 560, 580, 570, 535, 525.])
    s = np.linspace(-500, 2640, 90)
    k = np.interp(s, x, z)
    k = np.convolve(np.pad(k, 3, 'edge'), np.ones(7) / 7, 'valid')
    h, w = np.interp(s, [-500, 400, 1600, 2640], [80, 105, 105, 75]) / 2, 28
    P = np.stack([np.stack([s, np.full(len(s), 392. + dy * w), k + dz * h], 1) for dy, dz in ((-1, -.94), (-.9, -1), (.9, -1), (1, -.94), (1, .94), (.9, 1), (-.9, 1), (-1, .94), (-1, -.94))])
    mid = np.stack([s, np.full(len(s), 392.), k], 1)
    from shell import grid
    add(out, grid(P, out=lambda p: p - np.tile(mid, (9, 1))), 'Under')
    for e, sg in ((0, -1), (-1, 1)):
        q = P[:8, e]
        add(out, (q, np.array([(0, i, i + 1) for i in range(1, 7)]), np.tile([float(sg), 0, 0], (8, 1))), 'Under')
    for x0, z0, r in ((-470, 505, 32), (330, 415, 30), (820, 345, 34), (1420, 345, 34), (2230, 560, 30), (2600, 525, 34)):
        add(out, tube([(x0, -366, z0), (x0, 366, z0)], r, 14), 'Under', both=False)
    for x0, z0 in ((560, 400), (1430, 400), (2380, 560)):                      # body mounts
        add(out, box((x0 - 40, 418, z0 - 6), (x0 + 40, 520, z0 + 2), 1), 'Under')
        add(out, spin([(0, 45), (32, 45), (32, 0), (0, 0)], (x0, 480, z0 + 2), Z, 20), 'Rubber')
    for x0 in (473, 1500):                                                    # spring hangers seen below the sills
        add(out, prism(rect(-45, 45, -28, 34, 12), (x0, 430, 340), X, Z, 7, 1), 'Paint')


def springs(out):
    """Leaf packs with eyes, shackles, clips, U bolts and dampers."""
    for xa, front, half in ((0, -470, 460), (WHEELBASE, 1545, 480)):
        y = 415.
        eye0, eye1 = xa - half, xa + half
        for i in range(4 if xa == 0 else 5):
            l = half * (1 - .19 * i) if i else half
            x = np.linspace(-l, l, 22)
            z = AXLE_Z - 52 - i * 7.5 + 62 * (x / half) ** 2 if xa == 0 else AXLE_Z + 52 - i * 7.5 + 40 * (x / half) ** 2
            top = np.stack([xa + x, np.full(22, y), z], 1)
            P = np.stack([top + [0, dy * 27, dz * 3.2] for dy, dz in ((-1, -1), (1, -1), (1, 1), (-1, 1), (-1, -1))])
            from shell import grid
            add(out, grid(P, out=lambda p: p - np.tile(top, (5, 1))), 'Under')
            for e, sg in ((0, -1), (-1, 1)):
                add(out, (P[:4, e], np.array([(0, 1, 2), (0, 2, 3)]), np.tile([float(sg), 0, 0], (4, 1))), 'Under')
        zz = (AXLE_Z - 52 + 62) if xa == 0 else AXLE_Z + 92
        for e in (eye0, eye1):
            add(out, tube([(e, y - 32, zz), (e, y + 32, zz)], 20, 18), 'Under')
            add(out, tube([(e, y - 40, zz), (e, y + 40, zz)], 8, 10), 'Metal')
        e = eye0 if xa == 0 else eye1                                         # shackle end
        for s in (-1, 1):
            add(out, prism(O.rounded([(-17, -18, 14), (-17, 112, 14), (17, 112, 14), (17, -18, 14)]), (e, y + s * 36, zz), X, Z, 6, 1), 'Under')
        add(out, tube([(e, y - 42, zz + 95), (e, y + 42, zz + 95)], 16, 14), 'Rubber')
        e = eye1 if xa == 0 else eye0
        for s in (-1, 1):
            add(out, prism(O.rounded([(-22, -24, 16), (-30, 110, 5), (30, 110, 5), (22, -24, 16)]), (e, y + s * 36, zz), X, Z, 6, 1), 'Under')
        for dx in (-34, 34):
            zc = AXLE_Z - 90 if xa == 0 else AXLE_Z + 66
            zt = AXLE_Z + 48 if xa == 0 else AXLE_Z - 52
            for dy in (-34, 34):
                add(out, tube([(xa + dx, y + dy, zc), (xa + dx, y + dy, zt)], 5, 8), 'Metal')
            add(out, tube([(xa + dx, y - 34, zt), (xa + dx, y + 34, zt)], 5, 8), 'Metal')
        zc = AXLE_Z - 86 if xa == 0 else AXLE_Z - 48
        add(out, box((xa - 55, y - 45, zc - 5), (xa + 55, y + 45, zc + 5), 2), 'Under')
        # damper
        a, b = np.array([xa + (62 if xa == 0 else -58), y + 8, AXLE_Z - 70]), np.array([xa + (110 if xa == 0 else -190), y - 35, 640 if xa == 0 else 600])
        m = a + (b - a) * .55
        add(out, tube([a, a + (b - a) * .08, m], [13, 24, 24], 14), 'EngineBlack')
        add(out, tube([m - (b - a) * .08, b], [28, 28], 14), 'EngineBlack')


def axles(out):
    for xa, half in ((0, TRACK_FRONT / 2), (WHEELBASE, TRACK_REAR / 2)):
        d = -110.
        end = half - 60 if xa else half - 110
        add(out, tube([(xa, -end, AXLE_Z), (xa, d - 120, AXLE_Z), (xa, d + 120, AXLE_Z), (xa, end, AXLE_Z)], [33, 38, 38, 33], 20), 'Under', both=False)
        s = -1 if xa else 1                                                   # pinion looks towards the transfer case
        prof = [(0, 86), (40, 84), (86, 66), (112, 34), (118, 10), (124, 8), (124, -4), (116, -6), (108, -40), (70, -72), (46, -88), (42, -150), (30, -152)]
        add(out, spin([(r, h) for r, h in prof], (xa, d, AXLE_Z), (-s, 0, 0), 32), 'Under', both=False)
        for i in range(10):
            w = i * np.pi / 5
            add(out, hexbolt((xa - s * 8, d + 117 * np.cos(w), AXLE_Z + 117 * np.sin(w)), (-s, 0, 0), 4.5, 5), 'Under', both=False)
    # steering knuckles, track rod, link, anti-roll bar in front
    add(out, spin([(0, 60), (30, 58), (56, 40), (66, 10), (62, -20), (45, -40)], (0, TRACK_FRONT / 2 - 95, AXLE_Z), Y, 28), 'Under')
    for z in (75, -75):
        add(out, spin([(0, 14), (20, 14), (24, 8), (24, -8)], (0, TRACK_FRONT / 2 - 78, AXLE_Z + z), Z * np.sign(z), 18), 'Under')
    add(out, tube([(135, -545, 330), (135, 545, 330)], 11, 12), 'Metal', both=False)
    add(out, tube([(0, 555, 345), (70, 556, 332), (135, 548, 330)], [16, 14, 14], 10), 'Under')
    add(out, tube(curve3([(-150, 340, 470), (-160, 120, 440), (-140, -200, 420), (90, -520, 350)]), 10, 12), 'Metal', both=False)
    add(out, spin([(0, 70), (34, 70), (40, 60), (40, -50), (28, -60), (0, -60)], (-220, 360, 500), Z, 24), 'Under', both=False)
    q = curve3([(60, 470, 330), (-120, 462, 345), (-300, 430, 372), (-352, 380, 386), (-356, 200, 388), (-356, 0, 388)], 24)
    q = np.vstack([q, q[::-1][1:] * [1, -1, 1]])
    add(out, tube(q, 10.5, 12), 'Under', both=False)
    add(out, box((-376, 214, 370), (-336, 250, 404), 3), 'Brass')
    add(out, box((-362, 222, 400), (-350, 242, 470), 2), 'Under')


def drive(out):
    # sump, clutch housing, gearbox, separate transfer case, three shafts
    add(out, box((-170, -110, 385), (230, 95, 475), 14, 20), 'Under', both=False)
    add(out, box((-215, -190, 480), (-205, 200, 520), 3), 'Under', both=False)
    add(out, spin([(0, 0), (165, 0), (165, 40), (120, 130), (85, 160), (80, 420), (55, 430), (0, 430)], (270, 0, 540), X, 36), 'Metal', both=False)
    add(out, box((905, -215, 390), (1090, 60, 560), 22, 40, axis=1), 'Metal', both=False)
    for y, x0, x1 in ((-10, 890, 1110), (-150, 870, 1120)):
        add(out, spin([(0, x1 - x0), (38, x1 - x0), (46, x1 - x0 - 14), (62, x1 - x0 - 40), (62, 40), (46, 14), (38, 0), (0, 0)], (x0, y, 500 if y > -50 else 455), X, 24), 'Metal', both=False)
    for a, b in (((700, 0, 535), (890, -10, 505)), ((870, -150, 455), (160, -110, 350)), ((1120, -150, 455), (WHEELBASE - 160, -110, 350))):
        a, b = np.array(a, float), np.array(b, float)
        d = (b - a) / np.linalg.norm(b - a)
        add(out, tube([a + d * 55, b - d * 55], 25, 18), 'Under', both=False)
        for e, s in ((a, 1), (b, -1)):
            add(out, tube([e, e + d * s * 8], 42, 20), 'Under', both=False)
            add(out, tube([e + d * s * 8, e + d * s * 60], [30, 26], 12), 'Under', both=False)
            add(out, tube([e + d * s * 32 - Y * 36, e + d * s * 32 + Y * 36], 11, 10), 'Metal', both=False)


def exhaust(out):
    path = curve3([(-60, 130, 640), (-20, 170, 520), (120, 190, 400), (420, 215, 330), (640, 235, 318)], 24)
    add(out, tube(path, 21, 14), 'Exhaust', both=False)
    add(out, tube([(620, 235, 318), (650, 236, 318), (820, 240, 318), (850, 241, 318)], [24, 62, 62, 24], 24, flat=.7), 'Exhaust', both=False)
    add(out, tube(curve3([(845, 241, 318), (1050, 245, 318), (1220, 250, 325)]), 21, 14), 'Exhaust', both=False)
    add(out, tube([(1200, 250, 325), (1222, 250, 325), (1660, 262, 340), (1682, 262, 340)], [24, 78, 78, 24], 28, flat=.72), 'Exhaust', both=False)
    add(out, tube(curve3([(1675, 262, 342), (1780, 285, 420), (1900, 300, 480), (2080, 300, 482), (2230, 296, 430), (2420, 330, 388), (2530, 470, 350), (2600, 590, 318), (2655, 646, 298)], 44), 19, 14), 'Exhaust', both=False)
    add(out, tube([(2652, 643, 299.5), (2655.5, 646.6, 298)], [16.5, 16.5], 14), 'Liner', both=False)
    for x, y, z in ((1240, 250, 385), (2240, 296, 460), (2560, 520, 345)):
        add(out, tube([(x, y, z - 30), (x, y + 10, z + 90)], 6, 8), 'Rubber', both=False)


def tank(out):
    add(out, box((2150, -330, 318 + 60), (2560, 250, 520), 18, 40), 'EngineBlack', both=False)
    add(out, box((2140, -345, 445), (2570, 265, 452), 1), 'EngineBlack', both=False)
    for y in (-200, 130):
        add(out, box((2160, y - 14, 372), (2550, y + 14, 378), 1), 'Under', both=False)
    add(out, tube(curve3([(2447, -640, 838), (2440, -560, 760), (2430, -470, 620), (2400, -330, 500)]), 24, 12), 'Rubber', both=False)
    # towing eyes, brake lines
    for x in (-505, 2672):
        a = np.linspace(-.5, np.pi + .5, 14)
        q = np.stack([np.full(14, float(x)), 392 + 26 * np.cos(a), 448 - 30 * np.sin(a)], 1)
        add(out, tube(q, 8, 10, up=(1, 0, 0)), 'Under')
    add(out, tube(curve3([(-100, 360, 600), (300, 356, 480), (520, 355, 400), (1500, 355, 400), (1800, 356, 600), (2030, 340, 640)]), 3, 6), 'Metal', both=False)
    add(out, tube(curve3([(2030, 340, 640), (2020, 200, 520), (2030, 60, 390)]), 6, 8), 'Rubber', both=False)


def steps(out):
    for f in (frame, springs, axles, drive, exhaust, tank):
        f(out)
