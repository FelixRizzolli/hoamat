"""Wheels: cross-country tyre 165-12 on a 3.50 x 12 steel rim. Only turning parts; axle housings are in chassis.py."""
import numpy as np

import kit as k
from kit import A, lathe, plate, rounded
from measure import *

Y = TRACK / 2
# tyre outside: (radius, distance from the wheel middle), bead to shoulder
SIDE = [(153, 46), (158, 52), (168, 57), (176, 60), (179, 62), (182, 62.5), (185, 63), (200, 70), (215, 76), (228, 79), (240, 80), (243, 82), (247, 82), (250, 79), (258, 77), (266, 73), (272, 66)]
CROWN = [(279, 52), (281, 30), (281.5, 0)]


def wheel(o, name, x, s):
    c = A((x, s * Y, R_TYRE))
    up = lambda q: A(q) * [1, s]
    ring = SIDE + CROWN + [(r, -y) for r, y in (SIDE + CROWN[:-1])[::-1]]
    inner = [(153, -40), (170, -52), (215, -66), (262, -58), (267, 0), (262, 58), (215, 66), (170, 52), (153, 40)]
    o.add('Rubber', lathe(up(ring + inner), c, (0, 1, 0), 96, True), name, angle=32)
    rs, ys = A(SIDE).T

    def ground(a, y, h):                                      # a = arc length on the tread
        a = np.asarray(a) / R_TYRE
        fall = 4.5 * np.clip((np.abs(y) - 40) / 42, 0, 1) ** 2
        r = R_TYRE - fall + h
        return np.stack([c[0] + r * np.sin(a), c[1] + np.asarray(y), c[2] - r * np.cos(a)], 1)
    n = 30
    p = 2 * np.pi * R_TYRE / n
    lug = [(-24, 82), (20, 82), (22, 56), (25, 40), (22, 27), (6, 28), (-10, 40), (-24, 56)]      # shoulder lug, arrow shaped
    mid = [(-20, 1.5), (4, 1.5), (13, 14), (4, 24), (-12, 34), (-24, 22)]
    for i in range(n):
        for t, sh in ((1, 0.0), (-1, .5)):
            a0 = (i + sh) * p
            for poly in (lug, mid):
                q = A(poly) * [1, t] + [a0, 0]
                o.add('Rubber', plate(rounded(q, 2, 1), lambda w, h=0: ground(w[:, 0], w[:, 1], np.asarray(h)), 15, 1.2), name, angle=30)
            # the lug runs down over the shoulder
            f = lambda q, h=0.0, t=t, a0=a0: _side(c, a0 / R_TYRE + A(q)[:, 0] / 262, A(q)[:, 1], np.interp(A(q)[:, 1], rs, ys) + np.asarray(h) - 1, t)
            o.add('Rubber', plate(rounded([(-14, 252), (10, 252), (18, 268), (20, 282.5), (-24, 282.5), (-21, 268)], 1.5, 1), f, 6, 1), name, angle=30)
    # lettering and rib marks on both side walls
    for t in (1, -1):
        def wall(q, h=0.0, a0=0.0, r0=212, t=t):
            q = A(q)
            r = r0 + q[:, 1]
            return _side(c, a0 - t * -1 * q[:, 0] / r0, r, np.interp(r, rs, ys) + h, t)
        for a0 in (0, np.pi):
            o.add('Rubber', k.text('MALOYA', 20, lambda q, h=0, a0=a0: wall(q, np.asarray(h) + 1.6, a0), 1.1, 3, 1.9), name)
        for a0 in (np.pi / 2, -np.pi / 2):
            o.add('Rubber', k.text('165-12 M S', 14, lambda q, h=0, a0=a0: wall(q, np.asarray(h) + 1.4, a0), 1.0, 3, 1.8), name)
        for j in range(4):
            sh = rounded([(-7, 8), (7, 8), (7, -3), (0, -9), (-7, -3)], 2, 1)
            o.add('Rubber', plate(sh, lambda q, h=0, j=j: wall(q, np.asarray(h) + 1.4, np.pi / 4 + j * np.pi / 2), 3, .6, [k.inset(sh, 1.6)]), name)
    # rim: rolled flanges, well, dish
    rim = [(173, 50), (176, 53.5), (174, 57), (169, 57), (164, 53), (155, 46), (151, 42), (149, 22), (134, 14), (133, -10), (149, -22), (151, -42), (155, -46), (164, -53), (169, -57), (174, -57), (176, -53.5), (173, -50),
           (168, -49), (156, -42), (154, -20), (138, -8), (138, 11), (154, 25), (156, 42), (168, 49)]
    o.add('Rim', lathe(up(rim), c, (0, 1, 0), 72, True), name, angle=30)
    disc = [(133.5, -2), (124, -4), (108, -4), (101, 0), (97, 9), (94, 21), (88, 28), (78, 31), (40, 31), (30, 29), (29, 20), (35, 24), (76, 26), (85, 23), (89, 17), (92, 5), (98, -6), (108, -9), (133.5, -9)]
    o.add('Rim', lathe(up(disc), c, (0, 1, 0), 72, True), name, angle=40)
    out = A((0, s, 0))
    for i in range(10):                                       # rivets joining rim and centre
        a = i * np.pi / 5 + .1
        o.add('Rim', lathe([(6, 0), (5, 2), (0, 3)], c + [116 * np.cos(a), 0, 116 * np.sin(a)] - out * 4.3, out, 12), name)
    # turning hub inside, star shaped pad with five studs on the raised centre
    hub = [(0, -26), (70, -26), (72, -11), (72, -10.4), (44, -10.4), (30, -9), (27, 22), (22, 27), (0, 28)]
    o.add('Chassis', lathe(up(hub), c, (0, 1, 0), 40), name, angle=30)
    F = lambda q, h=0.0: np.stack([c[0] + A(q)[:, 0], np.broadcast_to(c[1] + s * (31 + np.asarray(h)), len(q)), c[2] + A(q)[:, 1]], 1)
    t = np.linspace(0, 2 * np.pi, 80, endpoint=False)
    r = 52 + 13 * np.cos(5 * (t - np.pi / 2))
    o.add('Rim', plate(np.stack([r * np.cos(t), r * np.sin(t)], 1), lambda q, h=0: F(q, np.asarray(h) + 5), 7, 3.5, [k.circle(r=30.5, n=36)]), name, angle=50)
    for i in range(5):
        a = i * 2 * np.pi / 5 + np.pi / 2
        b = c + [48 * np.cos(a), s * 36, 48 * np.sin(a)]
        o.add('Rim', lathe([(12, -1), (12, 1.5), (10.5, 3)], b, out, 16), name)
        o.add('Rim', lathe([(9.8, 2), (9.8, 12), (8, 14)], b, out, 6), name)
        o.add('Rust', lathe([(6, 13.5), (6, 17), (5, 18)], b, out, 10), name)
    v = A((np.cos(.9), 0, np.sin(.9)))                        # valve
    o.add('Plastic', k.tube([c + v * 146 + out * 18, c + v * 136 + out * 40, c + v * 134 + out * 62], 4.5, 8, 6), name)


def _side(c, a, r, y, t):
    a, r = np.broadcast_to(a, len(r)), np.asarray(r)
    return np.stack([c[0] + r * np.sin(a), c[1] + t * y, c[2] - r * np.cos(a)], 1)


def spare(o):
    """Fifth wheel lying flat below the platform on the right."""
    s = k.Out()
    wheel(s, 'Body', 0, 1)
    c0, c1 = A((0, Y, R_TYRE)), A((66, -372, 503))
    m = k.turn('x', -90)                                      # outside faces down
    for q, n, mat, g in s.items:
        o.items.append(((q - c0) @ m.T + c1, n @ m.T, mat, g))
    o.bad += s.bad


def build(o):
    h = WHEELBASE / 2
    for name, x, s in (('WheelFL', h, 1), ('WheelFR', h, -1), ('WheelRL', -h, 1), ('WheelRR', -h, -1)):
        wheel(o, name, x, s)
    spare(o)


CENTRES = {n: (x * WHEELBASE / 2, s * Y, R_TYRE) for n, x, s in (('WheelFL', 1, 1), ('WheelFR', 1, -1), ('WheelRL', -1, 1), ('WheelRR', -1, -1))}
