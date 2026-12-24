"""Narrow orchard tractor: bonnet, engine, cab, mudguards and attachments."""
import numpy as np
from scipy.interpolate import PchipInterpolator

from mesh import Model, spline
from parts import plate, steering_wheel


def loft(m, slot, xs, half_width, low, high, soft=.35, n=40):
    """Bonnet like shape: rounded rectangle cross sections along X."""
    w, a, b = (PchipInterpolator(*np.array(v, float).T) for v in (half_width, low, high))
    t = np.linspace(-np.pi, np.pi, n + 1)
    f = lambda v: np.sign(v) * np.abs(v) ** soft
    rings = []
    for x in np.linspace(xs[0], xs[1], 60):
        mid, half = (a(x) + b(x)) / 2, (b(x) - a(x)) / 2
        rings.append(np.stack([np.full(n + 1, x), w(x) * f(np.cos(t)), mid + half * f(np.sin(t))], -1))
    rings = np.array(rings)
    m.grid(slot, rings, lambda c: c - np.c_[c[:, 0], np.zeros(len(c)), (a(c[:, 0]) + b(c[:, 0])) / 2])
    for ring, out in ((rings[0], -1), (rings[-1], 1)):
        m.fan(slot, ring, ring[:-1].mean(0), np.array([out, 0, 0.]))


def mudguard(m, slot, centre, radius, y0, y1, a0, a1, thick=3):
    """A curved sheet over a wheel, from angle a0 to a1 (0 = forward)."""
    cx, cz = centre
    a = np.radians(np.linspace(a0, a1, 30))
    lip = 5
    section = [(y0, -thick), (y0, 0), (y1 - lip, 0), (y1 - 1, -1.5), (y1, -lip), (y1 - 2, -lip),
               (y1 - lip, -thick), (y0, -thick)]
    for sign in (1, -1):
        p = np.array([[(cx + (radius + dr) * np.cos(t), sign * y, cz + (radius + dr) * np.sin(t))
                       for y, dr in section] for t in a])
        m.grid(slot, p, flip=sign > 0)
        for ring, out in ((p[0], 1), (p[-1], -1)):
            tangent = np.array([np.sin(a[0]), 0, -np.cos(a[0])]) if out > 0 else np.array([-np.sin(a[-1]), 0, np.cos(a[-1])])
            m.fan(slot, ring, ring[:-1].mean(0), tangent)


def build(spec):
    m, interior = Model(), Model()
    front_x, rear_x = spec['wheelX']
    front_r, rear_r = spec['wheelRadius']

    # drive train between and under the body
    m.box('Liner', (20, 0, 55), (210, 34, 36), .25)
    m.box('Liner', (80, 0, 76), (70, 44, 34), .2)
    for x, z, w in ((front_x, front_r, 76), (rear_x, rear_r, 74)):
        m.tube('Liner', [(x, -w / 2, z), (x, w / 2, z)], 8, 16)
    m.box('Rim', (rear_x + 5, 0, rear_r - 4), (48, 44, 44), .45)
    for k in range(9):
        m.box('Liner', (58 + k * 6, 0, 78), (2.4, 50, 26), .2, n=6)

    # bonnet: rounded, falling towards the front
    loft(m, 'Paint', (30, 160), [(30, 33), (90, 30), (140, 27), (153, 24), (160, 17)],
         [(30, 92), (140, 88), (160, 92)], [(30, 138), (90, 132), (140, 121), (153, 112), (160, 104)])
    m.box('Plastic', (160.5, 0, 101), (3, 30, 22), .2)
    for z in (94, 99, 104, 109):
        m.box('Chrome', (162, 0, z), (1.4, 26, 1.3), .4, n=6)
    for y in (-15, 15):
        m.box('LampClear', (156, y, 113), (6, 9, 6), .5, rotate=(0, 20, 0))
    for y in (-31, 31):
        for x in range(62, 122, 8):
            m.box('Liner', (x, y * .985, 112), (4, 1.6, 15), .3, rotate=(0, -18, 0), n=6)
    m.box('Liner', (30, 0, 120), (6, 70, 40), .2)

    # front weights
    for k in range(5):
        m.box('Plastic', (174, -20 + k * 10, 72), (26, 8.6, 30), .3)
    m.box('Liner', (158, 0, 70), (14, 46, 14), .2)

    # exhaust in front of the right cab pillar
    m.tube('Liner', [(62, 27, 90), (56, 33, 100), (46, 35, 108), (46, 35, 165)], 4.2, 16)
    m.tube('Chrome', [(46, 35, 165), (46, 35, 214), (43, 35, 222)], 3.6, 16)

    # cab floor, steps and tank
    m.box('Liner', (-42, 0, 80), (125, 76, 8), .15)
    for y in (-48, 48):
        for z, x in ((42, -20), (61, -18)):
            m.box('Plastic', (x, y, z), (34, 16, 3.5), .2, n=6)
        m.tube('Plastic', [(-4, y, 40), (-4, y, 80)], 1.6)
        m.tube('Plastic', [(-37, y, 40), (-37, y, 80)], 1.6)
    m.box('Plastic', (25, -38, 72), (50, 20, 30), .35)
    m.box('Plastic', (25, 38, 72), (50, 20, 30), .35)

    # cab: pillars, roof and framed windows
    a0, a1, b1, c0, c1 = (28, 82), (14, 205), (-48, 207), (-110, 112), (-92, 205)
    def cab(side):
        side.tube('Plastic', spline([(a0[0], 40, a0[1]), (24, 41, 140), (a1[0], 42, a1[1])]), 3, 10)
        side.tube('Plastic', [(-46, 47, 82), (b1[0], 44, b1[1])], 2.6, 10)
        side.tube('Plastic', spline([(c0[0], 30, c0[1]), (-106, 43, 150), (c1[0], 43, c1[1])]), 3, 10)
        side.tube('Plastic', [(a1[0], 42, a1[1]), (b1[0], 44, b1[1]), (c1[0], 43, c1[1])], 3, 10)
        side.tube('Plastic', [(a0[0], 40, 84), (-46, 47, 84), (-80, 33, 100)], 2.6, 8)
        side.tube('Chrome', [(6, 46, 124), (6, 46.5, 146)], 1.2, 8)
    m.mirrored(cab)
    for a, b in (((a0[0], 40, a0[1]), (a1[0], 42, a1[1])), ((c0[0], 30, c0[1]), (c1[0], 43, c1[1]))):
        m.tube('Plastic', [(a[0], -a[1], a[2]), a], 2.4, 8)
        m.tube('Plastic', [(b[0], -b[1], b[2]), b], 3, 8)
    loft(m, 'Paint', (-103, 27), [(-103, 42), (-90, 52), (0, 52), (18, 49), (27, 40)],
         [(-103, 208), (-40, 209), (27, 207)], [(-103, 214), (-85, 226), (-30, 230), (10, 227), (27, 214)], .3)
    m.box('Plastic', (-40, 0, 208), (112, 94, 5), .12)
    for x, y in ((22, 36), (22, -36), (-99, 36), (-99, -36)):
        m.box('LampClear' if x > 0 else 'LampRed', (x, y, 213), (8, 14, 7), .5, n=6)
    m.box('LampAmber', (-60, 34, 234), (9, 9, 9), .9)

    # seat, steering wheel and dashboard, seen through the open sides
    interior.box('Interior', (-66, 0, 104), (40, 44, 12), .35)
    interior.box('Interior', (-86, 0, 134), (13, 44, 56), .35, rotate=(0, 14, 0))
    interior.box('Liner', (-66, 0, 90), (24, 24, 18), .3)
    interior.box('Interior', (16, 0, 112), (22, 58, 26), .35)
    steering_wheel(interior, 'Interior', (-12, 0, 132), 17, 35, (8, 0, 116))

    # glass between the pillars; the sides stay open below the door handles
    def pane(side_, corners):
        p = np.array(corners, float)
        side_.add('Glass', [p[[0, 1, 2]], p[[0, 2, 3]]])
    pane(m, [(26, -39, 126), (26, 39, 126), (15, 40, 203), (15, -40, 203)])
    pane(m, [(-107, -40, 124), (-107, 40, 124), (-93, 41, 203), (-93, -41, 203)])
    m.mirrored(lambda side: pane(side, [(-47, 46.5, 100), (-48, 44, 204), (14, 42, 203), (25, 41, 104)]))
    m.mirrored(lambda side: pane(side, [(-103, 43, 138), (-92, 43, 203), (-50, 44, 204), (-48, 46, 138)]))

    # mudguards
    mudguard(m, 'Paint', (rear_x, rear_r), rear_r + 7, 28, 63, 15, 160)
    mudguard(m, 'Paint', (front_x, front_r), front_r + 6, 31, 58, 35, 140, 2)
    for y in (-40, 40):
        m.tube('Liner', [(front_x, y, front_r + 10), (front_x, y * 1.25, front_r * 2 + 4)], 2, 8)
    for y in (-52, 52):
        m.box('LampRed', (rear_x - 68, y, 108), (5, 12, 8), .4, rotate=(0, -40, 0), n=6)
        m.box('LampAmber', (rear_x + 56, y * 1.1, 130), (6, 8, 7), .5, n=6)

    # mirrors
    def mirror(side):
        side.tube('Plastic', [(20, 42, 158), (30, 60, 165), (30, 63, 178)], 1.3, 8)
        side.box('Plastic', (30, 64, 188), (6, 13, 22), .4)
        side.box('Chrome', (26.8, 64, 188), (1.2, 10, 18), .3, n=6)
    m.mirrored(mirror)

    # rear linkage, hitch and plate
    for y in (-26, 26):
        m.tube('Liner', [(rear_x + 10, y * .7, 52), (rear_x - 62, y, 46)], 3, 8)
        m.tube('Liner', [(rear_x - 8, y * .7, 92), (rear_x - 45, y, 48)], 2.2, 8)
    m.tube('Chrome', [(rear_x - 6, 0, 96), (rear_x - 56, 0, 80)], 2.6, 8)
    m.box('Liner', (rear_x - 38, 0, 52), (26, 10, 7), .3, n=6)
    plate(m, spec['plate'], (rear_x - 40, 0, 114), -1)
    return m, interior
