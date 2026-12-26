"""Mechanics below the platform: central tube, portal axles, springs, steering, brakes, engine, gearbox, exhaust, pipes."""
import numpy as np

import kit as k
from kit import A, XZ, YZ, bar, bolt, box, cyl, lathe, plate, rect, rounded, tube
from measure import *

H = WHEELBASE / 2


def housing(o, x, front, mat='Cast'):
    """Final drive case with cooling ribs, split flange and drain plug."""
    f = .74 if front else 1.0                                 # the front one is hidden behind the belly pan
    q = [(0, -128), (62, -126), (78, -112), (92, -78), (106, -40), (108, -12), (124, -10), (124, 10), (108, 12), (106, 40), (92, 78), (78, 112), (62, 126), (0, 128)]
    q = [(r * f, y) for r, y in q]
    o.add(mat, lathe(q, (x, 0, 353), (0, 1, 0), 36), angle=30)
    for i in range(12):
        a = i * np.pi / 6 + .2
        o.add('Steel', bolt((x + 116 * f * np.cos(a), 10, 353 + 116 * f * np.sin(a)), (0, 1, 0), 6, 5, stud=3))
    for y in (-72, -54, -36, 36, 54, 72):
        r = (113 - .2 * abs(y)) * f
        o.add(mat, lathe([(r - 34, -2.5), (r, -2), (r, 2), (r - 34, 2.5)], (x, y, 353), (0, 1, 0), 28, True))
    if not front:
        o.add('Steel', bolt((x + 20, 0, 353 - 123 * f), (0, 0, -1), 11, 9))
    o.add('Steel', bolt((x + 104 * f, 40, 380), (1, 0, .2), 10, 8))


def axle(o, x, front):
    housing(o, x, front)
    e = 1 if front else -1
    # pedestal and cross member that carry the body
    o.add('Chassis', plate(rounded([(-92, 440), (92, 440), (66, 590), (-66, 590)], 10), YZ(x + 34, 1), 68, 5, back_bevel=5))
    for s in (1, -1):
        o.add('Chassis', bar([(x, 0, 604), (x, s * 120, 604), (x, s * 330, 634)], 84, 38, 60, r=8))
        for y in (150, 220):
            o.add('Liner', plate(k.circle(x, s * y, 11, 14), lambda q, h=0, s=s: np.stack([A(q)[:, 0], A(q)[:, 1], 604.5 + 19 + np.maximum(np.abs(A(q)[:, 1]) - 120, 0) * .143 + np.broadcast_to(h, len(q))], 1), 1))
        o.add('Rubber', lathe([(0, 0), (34, 0), (38, 8), (30, 20), (38, 32), (34, 42), (0, 42)], (x, s * 340, 650), (0, 0, 1), 28))
        o.add('Steel', bolt((x, s * 340, 650), (0, 0, -1), 10, 9))
        o.add('Chassis', box((x - 60, min(s * 300, s * 385), 692), (x + 60, max(s * 300, s * 385), 716), 4))
        # swinging half axle: ball flange, rubber boot, tube, hub gear case
        ax = lambda y, z=AXLE_Z: A((x, s * y, z))
        o.add('Cast', lathe([(0, 0), (74, 0), (78, 6), (78, 16), (60, 24), (52, 40), (0, 40)], ax(118), (0, s, 0), 32))
        o.add('Rubber', lathe([(0, 0), (54, 0), (56, 6), (44, 11), (52, 18), (40, 24), (47, 31), (36, 37), (41, 44), (32, 50), (0, 50)], ax(156), (0, s, 0), 28))
        o.add('Trim', lathe([(33, 0), (35, 0), (35, 8), (33, 8)], ax(198), (0, s, 0), 24, True))
        o.add('Chassis', lathe([(0, 0), (30, 0), (31, 60), (33, 170), (42, 236), (46, 250), (0, 250)], ax(200), (0, s, 0), 28))
        for i in range(3):
            o.add('Chassis', lathe([(32, 0), (35, 2), (35, 5), (32, 7)], ax(300 + 9 * i), (0, s, 0), 24, True))
        # reduction gear case: two wheels one above the other
        t = np.linspace(0, np.pi, 13)
        egg = np.concatenate([np.stack([x + 68 * np.cos(t), AXLE_Z + 62 * np.sin(t)], 1), np.stack([x - 84 * np.cos(t), R_TYRE - 80 * np.sin(t)], 1)])
        o.add('Chassis', plate(egg, XZ(s * 500, s), 48, 8, back_bevel=10), angle=30)
        o.add('Chassis', plate(k.inset(egg, -9), XZ(s * 488, s), 10, 2, back_bevel=2))
        ring = k.inset(egg, -3)
        for i in range(0, len(ring), 3):
            o.add('Steel', bolt((ring[i][0], s * 488, ring[i][1]), (0, s, 0), 5, 5))
        o.add('Steel', bolt((x + 30, s * 452, 226), (0, -s, 0), 8, 6))
        # brake back plate and drum behind the wheel dish
        o.add('Chassis', lathe([(0, 0), (112, 0), (118, 5), (118, 10), (100, 14), (0, 14)], (x, s * 500, R_TYRE), (0, s, 0), 44))
        o.add('Cast', lathe([(0, 0), (107, 0), (110, 3), (110, 36), (104, 41), (0, 41)], (x, s * 511, R_TYRE), (0, s, 0), 48))
        for y in (522, 532, 542):
            o.add('Cast', lathe([(109, 0), (114, .6), (114, 3), (109, 3.6)], (x, s * y, R_TYRE), (0, s, 0), 44, True))
        o.add('Chassis', cyl((x - 20, s * 505, R_TYRE + 88), (x + 20, s * 505, R_TYRE + 88), 14, 14))      # brake cylinder
        # spring with rubber hollow spring inside
        lo, hi = A((x, s * 407, 446)), A((x, s * 350, 628))
        o.add('Chassis', k.coil(lo, hi, 60, 6.8, 6.2, 9, 20), angle=60)
        d = k.unit(hi - lo)
        L = np.linalg.norm(hi - lo)
        o.add('Rubber', lathe([(0, 0), (40, 0), (44, 14), (32, 30), (43, 48), (32, 66), (42, 84), (31, 102), (40, 120), (30, 138), (34, L), (0, L)], lo, d, 26))
        o.add('Chassis', lathe([(0, -10), (74, -10), (74, -6), (44, -4), (40, 2), (0, 2)], lo, d, 32))
        o.add('Chassis', lathe([(0, -2), (70, -2), (74, 2), (74, 12), (0, 12)], hi, d, 32))
        o.add('Chassis', box((x - 34, min(s * 380, s * 436), 384), (x + 34, max(s * 380, s * 436), 446), 6))
        # shock absorber, limit strap
        a, b = A((x - e * 78, s * 420, 372)), A((x - e * 84, s * 300, 640))
        d2 = k.unit(b - a)
        o.add('Chassis', lathe([(0, 0), (22, 0), (24, 5), (24, 150), (20, 156), (0, 156)], a + d2 * 16, d2, 24))
        o.add('Trim', lathe([(0, 130), (28, 130), (29, 134), (29, 250), (24, 256), (0, 256)], a + d2 * 16, d2, 24))
        for q in (a, b):
            o.add('Rubber', cyl(q - [22, 0, 0], q + [22, 0, 0], 17, 18, 3))
            o.add('Steel', cyl(q - [30, 0, 0], q + [30, 0, 0], 7, 10))
        o.add('Belt', bar([(x + e * 62, s * 300, 636), (x + e * 66, s * 330, 520), (x + e * 58, s * 420, 412)], 42, 6, 60, up=(0, 1, 0)))
        o.add('Steel', bar([(x + e * 58, s * 398, 420), (x + e * 58, s * 446, 398), (x + e * 58, s * 452, 372)], 48, 4, 8, up=(0, 1, 0)))
        # thrust strut from the central tube to the axle end
        q0, q1 = A((x - e * 395, s * 78, 372)), A((x - e * 40, s * 402, 340))
        o.add('Chassis', tube([q0, q1], 17, 16))
        for q in (q0, q1):
            o.add('Rubber', cyl(q - [0, 0, 26], q + [0, 0, 26], 25, 20, 3))
            o.add('Steel', bolt(q - [0, 0, 26], (0, 0, -1), 10, 8))
        # brake hose and pipe
        o.add('Rubber', tube([(x - e * 30, s * 498, 396), (x - e * 46, s * 440, 418), (x - e * 110, s * 340, 402), (x - e * 130, s * 220, 380)], 5, 8, 50))
        o.add('Steel', tube([(x - e * 130, s * 220, 380), (x - e * 150, s * 80, 402), (x - e * 230, 0, 442)], 2.4, 6, 24))


def tunnel(o):
    """Torsion tube between the two final drives, with propeller shaft covers and gear rods."""
    o.add('Chassis', lathe([(0, 0), (92, 0), (92, 14), (70, 24), (55, 70), (55, 900), (70, 946), (96, 956), (96, 970), (0, 970)], (H - 110, 0, 372), (-1, 0, 0), 40), name='central tube')
    for x in (H - 118, -319):
        for i in range(8):
            a = i * np.pi / 4 + .2
            o.add('Steel', bolt((x, 82 * np.cos(a), 372 + 82 * np.sin(a)), (1, 0, 0), 6, 5))
    for x in (340, 40, -240):
        o.add('Chassis', lathe([(54, 0), (60, 2), (60, 20), (54, 22)], (x, 0, 372), (1, 0, 0), 32, True))
    for y, z, r in ((62, 420, 8), (86, 402, 7), (-66, 418, 7), (-86, 396, 5), (100, 380, 4)):
        o.add('Steel' if r > 6 else 'Trim', tube([(560, y, z + 60), (470, y, z), (-280, y, z), (-360, y * .8, z + 20)], r, 9, 40))
    for x in (420, 120, -180):
        o.add('Chassis', plate(rounded(rect(-104, 384, 104, 442), 12), YZ(x, 1), 4, 1, [k.circle(y, z, 10, 12) for y, z in ((62, 420), (86, 402), (-66, 418), (-86, 402))]))
    # pillars of the lever block on the tube
    o.add('Cast', plate(rounded([(300, 420), (560, 420), (540, 600), (470, 690), (360, 690), (310, 560)], 24), XZ(58, 1), 116, 8, back_bevel=8))
    for i in range(6):
        o.add('Steel', bolt((330 + i * 40, 58, 436), (0, 1, 0), 6, 5), mirror=True)


def steering(o):
    o.add('Chassis', plate(rounded([(980, 470), (1084, 470), (1084, 590), (1040, 640), (980, 610)], 20), XZ(352, 1), 94, 8, back_bevel=8))
    o.add('Steel', bolt((1030, 352, 540), (0, 1, 0), 15, 9))
    o.add('Chassis', bar([(1030, 300, 482), (1030, 300, 430), (930, 270, 418)], 30, 16, 20, up=(0, 1, 0)))
    o.add('Chassis', tube([(930, 460, 372), (930, 240, 410), (930, -240, 410), (930, -460, 372)], 13, 14, 60))
    for s in (1, -1):
        o.add('Rubber', lathe([(0, 0), (20, 0), (23, 8), (14, 22), (0, 24)], (930, s * 462, 368), (0, 0, 1), 18))
        o.add('Chassis', bar([(930, s * 462, 362), (850, s * 470, 350), (H + 40, s * 486, 330)], 30, 14, 40))
        o.add('Steel', bolt((930, s * 462, 354), (0, 0, -1), 10, 8, stud=5))
        o.add('Rubber', lathe([(0, 0), (18, 0), (20, 6), (12, 18), (0, 20)], (930, s * 236, 412), (0, 0, 1), 18))


def engine(o):
    """Air cooled flat twin: crankcase, finned cylinders, fan in its shroud, belt drives, ignition, air filter."""
    x0, x1, zc = -878, -1190, 363
    o.add('Cast', plate(rounded([(-112, 262), (112, 262), (128, 330), (128, 420), (92, 470), (-92, 470), (-128, 420), (-128, 330)], 16), YZ(x1, -1), x0 - x1, 8, back_bevel=8))
    for i in range(9):                                        # ribs of the oil sump
        o.add('Cast', box((x1 + 24 + i * 32, -106, 244), (x1 + 30 + i * 32, 106, 266), 1.5))
    o.add('Cast', lathe([(0, 0), (88, 0), (90, 3), (90, 6), (60, 7), (52, 10), (0, 10)], (-1035, 0, 249), (0, 0, -1), 40))
    for i in range(6):
        o.add('Steel', bolt((-1035 + 78 * np.cos(i * 1.047), 78 * np.sin(i * 1.047), 243), (0, 0, -1), 6, 5))
    # gearbox between engine and final drive
    o.add('Cast', lathe([(0, 0), (150, 0), (154, 6), (154, 20), (134, 30), (108, 70), (100, 100), (0, 100)], (x0 - 14, 0, 372), (1, 0, 0), 40))
    o.add('Cast', lathe([(0, 0), (112, 0), (112, 12), (94, 20), (86, 210), (96, 222), (96, 236), (0, 236)], (-552, 0, 372), (1, 0, 0), 36))
    for i in range(10):
        a = i * np.pi / 5
        o.add('Steel', bolt((x0 + 6, 144 * np.cos(a), 372 + 144 * np.sin(a)), (1, 0, 0), 6, 6))
    for i in range(5):
        o.add('Cast', lathe([(88, 0), (102, 1), (102, 4), (88, 5)], (-520 + i * 34, 0, 372), (1, 0, 0), 28, True))
    for s in (1, -1):
        cx = -1010 + 24 * s
        for i in range(11):                                   # cylinder fins
            o.add('Cast', plate(k.circle(cx, zc, 74, 30), XZ(s * (136 + i * 10.5), s), 3, .8))
        o.add('Cast', cyl((cx, s * 120, zc), (cx, s * 256, zc), 50, 28))
        for i in range(6):
            o.add('Cast', plate(rounded(rect(cx - 86, zc - 78, cx + 86, zc + 78), 14), XZ(s * (256 + i * 11), s), 3.4, .8))
        o.add('Cast', box((cx - 66, min(s * 250, s * 318), zc - 62), (cx + 66, max(s * 250, s * 318), zc + 62), 5))
        o.add('Trim', plate(rounded(rect(cx - 78, zc - 58, cx + 78, zc + 58), 18), XZ(s * 352, s), 38, 10), angle=40)
        for z in (zc - 34, zc + 34):
            o.add('Steel', bolt((cx, s * 352, z), (0, s, 0), 8, 6))
        o.add('Rubber', tube([(cx - 60, s * 300, zc + 62), (cx - 70, s * 300, zc + 120), (-1190, s * 210, 560), (-1200, 90, 500)], 4, 7, 40))
    # shroud with fan opening
    sh = [(-352, 452), (352, 452), (344, 560), (300, 660), (200, 716), (-200, 716), (-300, 660), (-344, 560)]
    fan = k.circle(-20, 582, 116, 48)
    o.add('Trim', plate(rounded(sh, [6, 6, 50, 60, 60, 60, 60, 50], 6), YZ(-1150, -1), 170, 10, back_bevel=6), name='shroud')
    o.add('Trim', plate(k.circle(-20, 582, 132, 48), YZ(-1174, -1), 26, 6, [fan]))
    o.add('Liner', plate(k.circle(-20, 582, 115, 36), YZ(-1151.5, -1), 2))
    for i in range(11):
        a = i * 2 * np.pi / 11
        r, t = A((0, np.cos(a), np.sin(a))), A((0, -np.sin(a), np.cos(a)))
        c = A((-1163, -20, 582))
        p = [c + r * 40 - t * 14 + [8, 0, 0], c + r * 112 - t * 26 + [9, 0, 0], c + r * 112 + t * 20 - [9, 0, 0], c + r * 40 + t * 14 - [8, 0, 0]]
        n = k.unit(np.cross(p[1] - p[0], p[3] - p[0])) * 1.6
        P = np.concatenate([A(p) + n, A(p) - n])
        T = [(0, 1, 2), (0, 2, 3), (4, 6, 5), (4, 7, 6)] + [q for i in range(4) for q in ((i, i + 4, (i + 1) % 4 + 4), (i, (i + 1) % 4 + 4, (i + 1) % 4))]
        o.add('FanRed', (P, np.array(T)))
    o.add('FanRed', cyl((-1150, -20, 582), (-1180, -20, 582), 46, 28))

    def pulley(x, y, z, R, w=22, mat='Trim'):
        o.add(mat, lathe([(0, -w / 2), (R, -w / 2), (R + 1, -w / 2 + 2), (R - 10, -1.5), (R - 10, 1.5), (R + 1, w / 2 - 2), (R, w / 2), (R - 8, w / 2 + 1), (R - 14, w / 2 - 6), (18, w / 2 - 6), (16, w / 2 + 6), (0, w / 2 + 6)], (x, y, z), (-1, 0, 0), 44), angle=30)
        o.add('Steel', bolt((x - w / 2 - 6.6, y, z), (-1, 0, 0), 13, 10, stud=5))
    pulley(-1206, -20, 582, 74)
    pulley(-1206, 0, zc, 82, 24, 'Cast')
    pulley(-1206, -168, 516, 36)

    def belt(a, ra, b, rb):
        a, b = A(a), A(b)
        d = b - a
        L = np.linalg.norm(d)
        th, ph = np.arctan2(d[1], d[0]), np.arccos((ra - rb) / L)
        t1, t2 = np.linspace(th + ph, th + 2 * np.pi - ph, 22), np.linspace(th - ph, th + ph, 22)
        q = np.concatenate([a + ra * np.stack([np.cos(t1), np.sin(t1)], 1), b + rb * np.stack([np.cos(t2), np.sin(t2)], 1)])
        o.add('Belt', plate(k.inset(ccw(q), -4), YZ(-1210, -1), 9, 1.5, [k.inset(ccw(q), 5)]))
    ccw = k.ccw
    belt((0, zc), 74, (-20, 582), 66)
    belt((0, zc), 74, (-168, 516), 29)
    o.add('Cast', cyl((-1080, -168, 516), (-1192, -168, 516), 52, 28, 6))       # generator
    # ignition distributor, coil, oil filter, filler
    d = k.unit([-.55, .25, .8])
    c = A((-1196, 150, 448))
    o.add('Cast', lathe([(0, -30), (28, -30), (28, 14), (36, 18), (36, 26), (0, 26)], c, d, 24))
    o.add('Distributor', lathe([(0, 26), (36, 26), (37, 40), (30, 58), (12, 62), (10, 76), (0, 76)], c, d, 24))
    for i in range(4):
        a = i * np.pi / 2
        u, v = k.unit(np.cross(d, (0, 1, 0))), None
        v = np.cross(d, u)
        q = c + d * 54 + 22 * (np.cos(a) * u + np.sin(a) * v)
        o.add('Distributor', cyl(q, q + d * 20, 8, 12))
        o.add('Rubber', tube([q + d * 14, q + d * 52, q + d * 60 + A((30, 40 + 20 * i, 10)), A((-1120, 250, 560))], 4, 7, 22))
    o.add('FanRed', lathe([(0, 0), (40, 0), (42, 6), (42, 60), (34, 72), (16, 74), (14, 92), (0, 92)], (-1214, 226, 424), k.unit([-.2, .3, .9]), 28))
    o.add('Trim', cyl((-1180, -300, 640), (-1180, -300, 540), 27, 24, 3))         # coil
    o.add('Plastic', box((-1276, -412, 610), (-1256, -340, 690), 3))              # regulator with its cables
    for i in range(4):
        o.add('FanRed' if i % 2 else 'Trim', tube([(-1262, -400 + i * 16, 612), (-1240, -400 + i * 20, 570), (-1200, -330 + i * 10, 540)], 2.2, 6, 20))
    # oil bath air filter on the left
    c = A((-1130, 390, 520))
    o.add('Trim', lathe([(0, 0), (70, 0), (76, 8), (76, 88), (70, 94), (80, 98), (80, 108), (60, 122), (18, 128), (14, 138), (0, 138)], c, (0, 0, 1), 40))
    for a in (.4, 2.5, 4.6):
        o.add('Steel', tube([c + [78 * np.cos(a), 78 * np.sin(a), 60], c + [86 * np.cos(a), 86 * np.sin(a), 84], c + [82 * np.cos(a), 82 * np.sin(a), 112], c + [64 * np.cos(a), 64 * np.sin(a), 122]], 2, 6, 6))
    o.add('Rubber', tube([c + [40, -40, 100], c + [90, -130, 150], c + [110, -260, 130]], 26, 18, 70))
    o.add('Cast', cyl((-1020, 60, 470), (-1020, 60, 520), 30, 20))                # carburettor
    o.add('Cast', box((-1056, 24, 520), (-984, 96, 590), 8))
    for s in (1, -1):
        o.add('Cast', tube([(-1020, 60, 500), (-1000, s * 150, 505), (-1010 + 24 * s, s * 280, 470), (-1010 + 24 * s, s * 290, 420)], 20, 16, 50))


def exhaust(o):
    o.add('Rust', lathe([(0, 0), (84, 0), (90, 6), (90, 26), (87, 28), (87, 222), (90, 224), (90, 244), (84, 250), (0, 250)], (-590, -262, 452), (0, 0, 1), 44), name='muffler')
    for dx in (-22, 26):
        o.add('Rust', tube([(-590 + dx, -262, 456), (-590 + dx, -262, 392), (-650 + dx, -250, 330), (-860, -230 + dx, 262), (-990, -252, 256), (-1000 - dx, -288, 300)], 19, 16, 60))
    o.add('Rust', tube([(-986, 288, 300), (-960, 270, 236), (-900, 100, 222), (-820, -190, 250), (-700, -246, 300)], 19, 16, 60))
    o.add('Rust', tube([(-590, -262, 470), (-520, -320, 420), (-560, -470, 400), (-700, -520, 398)], 21, 18, 60))
    o.add('Steel', bar([(-590, -176, 690), (-590, -168, 590), (-590, -174, 480)], 34, 4, 30, up=(0, 1, 0)))
    o.add('Rust', lathe([(20, 0), (28, 2), (28, 10), (20, 12)], (-612, -262, 420), (0, 0, 1), 20, True))


def skid(o):
    """Tapered bars that protect the engine from below."""
    o.add('Paint', plate(rounded(rect(-218, 404, 192, 446), 6), YZ(-1386, -1), 6, 1.5, [k.slot(-160, -140, 425, 7), k.slot(120, 140, 425, 7)]))
    for i in range(6):
        y = -198 + i * 74
        p = k.fillet([(-1372, y, 424), (-1330, y, 392), (-1235, y, 325), (-1090, y, 240), (-990, y, 224), (-820, y, 224), (-740, y * .8, 250)], 60, 5)
        o.add('Paint', tube(p, 13, 16, scale=np.interp(p[:, 0], [-1240, -1000, -740], [.8, 1.0, 1.75][::-1])))
    o.add('Paint', bar([(-1100, -230, 236), (-1100, 230, 236)], 40, 6))
    o.add('Paint', bar([(-800, -190, 244), (-800, 190, 244)], 40, 6))


def build(o):
    axle(o, H, True)
    axle(o, -H, False)
    for f in (tunnel, steering, engine, exhaust, skid):
        f(o)
