"""Pieces shared by cars and tractor: splitting a surface into panels, steering wheel, plate text."""
import numpy as np

# letters and digits as strokes on a 2 x 4 grid, only those the plates use
FONT = {
    'H': ['00 04', '20 24', '02 22'], 'K': ['00 04', '24 02 20'], 'M': ['00 04 12 24 20'], 'T': ['04 24', '14 10'],
    '1': ['03 14 10'], '2': ['04 24 22 00 20'], '4': ['20 24 01 21'], '7': ['04 24 10'],
    '8': ['00 04 24 20 00', '02 22'], '9': ['22 02 04 24 20 00'],
}


def plate(m, text, centre, out):
    """Number plate facing along +X (out=1) or -X (out=-1)."""
    x, y, z = centre
    m.box('Plate', centre, (1.2, 52, 11), .1)
    step = 5.6
    for i, char in enumerate(text):
        left = (i - len(text) / 2) * step + .8
        for stroke in FONT.get(char, []):
            # seen from outside, the text runs towards +Y on the back and towards -Y on the front
            path = [(x + out * .75, y - out * (left + int(p[0]) * 1.9), z - 3.4 + int(p[1]) * 1.7)
                    for p in stroke.split()]
            for a, b in zip(path, path[1:]):
                m.tube('Trim', [a, b], .5, 5)


def steering_wheel(m, slot, centre, radius, tilt, column):
    centre, t = np.asarray(centre, float), np.radians(tilt)
    ring = [centre + radius * np.array([np.sin(a) * np.sin(t), np.cos(a), np.sin(a) * np.cos(t)])
            for a in np.linspace(0, 2 * np.pi, 33)]
    m.tube(slot, ring, 1.7, 8, caps=False)
    for p in (ring[0], ring[16], ring[24]):
        m.tube(slot, [centre, p], 1, 6)
    m.tube(slot, [centre, column], 2.4, 8)


def split(triangles, sides):
    """Cut triangles into the part where every side function is positive or zero, and the rest."""
    inside, outside = np.asarray(triangles, float).reshape(-1, 3, 3), []
    for side in sides:
        if not len(inside):
            break
        value = side(inside.reshape(-1, 3)).reshape(-1, 3)
        whole, gone = (value >= 0).all(1), (value < 0).all(1)
        outside += list(inside[gone])
        cut = []
        for tri, v in zip(inside[~whole & ~gone], value[~whole & ~gone]):
            keep, drop = [], []
            for i in range(3):
                p, q, a, b = tri[i], tri[(i + 1) % 3], v[i], v[(i + 1) % 3]
                (keep if a >= 0 else drop).append(p)
                if (a >= 0) != (b >= 0):
                    middle = p + (q - p) * a / (a - b)
                    keep.append(middle)
                    drop.append(middle)
            cut += [(keep[0], keep[i], keep[i + 1]) for i in range(1, len(keep) - 1)]
            outside += [(drop[0], drop[i], drop[i + 1]) for i in range(1, len(drop) - 1)]
        inside = np.concatenate([inside[whole], np.array(cut, float).reshape(-1, 3, 3)])
    return inside, np.array(outside, float).reshape(-1, 3, 3)


def outline(a, b, points):
    """Side functions of a convex polygon in the plane of the coordinates a and b (functions)."""
    points = np.asarray(points, float)
    middle = points.mean(0)
    sides = []
    for p, q in zip(points, np.roll(points, -1, 0)):
        n = np.array([p[1] - q[1], q[0] - p[0]])
        n = n if n @ (middle - p) > 0 else -n
        sides.append(lambda v, p=p, n=n: (a(v) - p[0]) * n[0] + (b(v) - p[1]) * n[1])
    return sides
