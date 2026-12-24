"""Car and tractor wheels. The axle is along Y, the outer face towards +Y."""
import numpy as np

from mesh import Model, spline


def tyre(m, radius, rim, width, grooves):
    h = width / 2
    side = [(rim, -h + 2), (rim + 2.5, -h + .8), ((rim + radius) / 2, -h - .9), (radius - 3, -h + .2),
            (radius - .8, -h + 2), (radius, -h + 4)]
    profile = list(spline(side, 5))
    for g in np.linspace(-h + 4, h - 4, grooves + 2)[1:-1]:
        profile += [(radius, g - 1), (radius - .9, g - .6), (radius - .9, g + .6), (radius, g + 1)]
    profile += [(r, -o) for r, o in list(spline(side, 5))[::-1]]
    m.revolve('Rubber', profile, (0, 0, 0), n=72)


def car(radius, width, rim, spokes):
    """Alloy wheel with spokes, or a steel wheel with a hub cap when spokes is 0."""
    m = Model()
    h = width / 2
    tyre(m, radius, rim, width, 3)
    # rim: inner barrel, lip and a dished back
    m.revolve('Rim', [(rim - 2, -h + 1), (rim - 2, h - 5), (rim - .8, h - 2.5), (rim + .6, h - 1.6),
                      (rim - .3, h - .8), (rim - 1.8, h - 1.2), (rim - 3.2, h - 3), (rim - 3.4, -h + 1)],
              (0, 0, 0))
    m.revolve('Liner', [(0, -3), (rim - 3.4, -3)], (0, 0, 0))
    m.revolve('Chrome', [(5, -1), (rim * .68, -.5), (rim * .68, .8), (5, 1)], (0, 0, 0), n=40)
    if spokes:
        for k in range(spokes):
            a = 360 * k / spokes
            c, s = np.cos(np.radians(a)), np.sin(np.radians(a))
            for twist in (-9, 9):
                t = np.radians(a + twist)
                inner = np.array([c * 4, h - 3.4, s * 4])
                mid = np.array([np.cos(t) * rim * .55, h - 4.2, np.sin(t) * rim * .55])
                outer = np.array([np.cos(t) * (rim - 2.4), h - 2.4, np.sin(t) * (rim - 2.4)])
                m.tube('Rim', spline([inner, mid, outer], 6), 1.5, 8, caps=False)
        m.revolve('Rim', [(7.5, h - 8), (7, h - 2.6), (5, h - 1.8), (0, h - 1.5)], (0, 0, 0), n=40)
        for k in range(5):
            a = 2 * np.pi * (k + .5) / 5
            m.box('Chrome', (5 * np.cos(a), h - 1.9, 5 * np.sin(a)), (1.6, 1.4, 1.6), 1, n=6)
    else:
        m.revolve('Rim', [(rim - 3, h - 4.5), (rim - 5, h - 2.2), (rim * .55, h - 4), (rim * .42, h - 2),
                          (rim * .3, h - .8), (0, h - .4)], (0, 0, 0))
        for k in range(10):
            a = 2 * np.pi * k / 10
            m.box('Liner', (np.cos(a) * rim * .68, h - 3.1, np.sin(a) * rim * .68), (3.4, 1.6, 3.4), .9, n=6)
    return m


def tractor(radius, width, rim, lugs):
    """Agricultural wheel: V shaped tread lugs and a pressed steel disc."""
    m = Model()
    h = width / 2
    carcass = radius - 4.5
    tyre(m, carcass, rim, width, 0)
    for k in range(lugs):
        a = 360 * k / lugs
        for sign in (1, -1):
            t = np.radians(a + sign * 180 / lugs * .9)
            yaw = -sign * 38
            centre = (np.cos(t) * (carcass + 1.6), sign * h * .46, np.sin(t) * (carcass + 1.6))
            # a lug lies along the axle and leans into the rolling direction
            spin = np.degrees(t)
            lug = Model()
            lug.box('Rubber', (0, 0, 0), (6, h * 1.08, 5.6), .25, rotate=(yaw * .0, 0, 0), n=6)
            c, s = np.cos(np.radians(yaw)), np.sin(np.radians(yaw))
            for tri in lug.tris['Rubber']:
                # local: x along the wheel circle, y along the axle, z outwards
                p = tri @ np.array([[c, s, 0], [-s, c, 0], [0, 0, 1]]).T
                ang = t + p[:, 0] / (carcass + 1.6)
                r = carcass + 1.6 + p[:, 2]
                m.add('Rubber', np.stack([np.cos(ang) * r, p[:, 1] + centre[1], np.sin(ang) * r], 1)[::-1])
    m.revolve('Rim', [(rim - 2.5, -h + 2), (rim - 2.5, h - 4), (rim + .5, h - 1.5), (rim - .8, h - .6),
                      (rim - 3.5, h - 2.5), (rim - 4, -h + 2)], (0, 0, 0))
    m.revolve('Rim', [(rim - 3, h - 9), (rim * .62, h - 6), (rim * .5, h - 11), (rim * .3, h - 11),
                      (rim * .26, h - 6), (rim * .16, h - 3), (0, h - 2.5)], (0, 0, 0))
    m.revolve('Liner', [(0, -h + 6), (rim - 4, -h + 6)], (0, 0, 0))
    for k in range(8):
        a = 2 * np.pi * k / 8
        m.box('Chrome', (np.cos(a) * rim * .4, h - 10, np.sin(a) * rim * .4), (3, 3, 3), .8, n=6)
    return m
