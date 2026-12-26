"""Dashboard, instruments, screens, steering wheel and console of the RS 6 (C8), after press photos of the cabin.

Drawing millimetres: x to the rear, y to the left, z up. Shapes that face the driver are drawn as he sees them:
first value to his right, second up.
"""
import numpy as np

import geo
import seats
import skin
from geo import plate, smooth
from skin import smax, smin, step

WHEEL = np.array([1165., 370., 905.])          # middle of the steering wheel
CLUSTER_X = 985.                               # face of the instruments
EDGE = smooth([(-196, -50), (-150, -66), (150, -66), (196, -50), (212, -8), (186, 44), (128, 72), (0, 80), (-128, 72), (-186, 44), (-212, -8)], 40)


def sheet(o, lean=0.0, bend=0.0):
    """surf for plate: a sheet at o facing the driver, its top leaning by lean (negative = away from him)."""
    o = np.array(o, float)
    v = np.array([lean, 0, 1.]) / np.hypot(lean, 1)
    n = np.array([1., 0, -lean]) / np.hypot(lean, 1)

    def surf(q):
        k = np.tile(n, (len(q), 1))
        p = o + q[:, :1] * [0, -1., 0] + q[:, 1:] * v
        p[:, 0] -= bend * (p[:, 1] / 700) ** 2
        return p, k, k
    return surf


def level(z, tilt=0.0, x0=1200.0):
    """surf for plate: a sheet looking up; first value to the right, second forward from x0; tilt = fall per millimetre."""
    n = np.array([-tilt, 0, 1.]) / np.hypot(tilt, 1)

    def surf(q):
        k = np.tile(n, (len(q), 1))
        return np.stack([x0 - q[:, 1], -q[:, 0], z - tilt * q[:, 1]], 1), k, k
    return surf


def rect(a, b, c, d, r=0):
    q = [(a, c), (b, c), (b, d), (a, d)]
    return smooth(q, r) if r else np.array(q, float)


class Kit:
    def __init__(self, out):
        self.out = out

    def add(self, mat, shape, both=False):
        self.out.add(*shape, mat, 'Interior', both)

    def text(self, mat, s, surf, at, height, offset, stretch=1.0, bold=0.0, shear=0.0):
        v, t = geo.lettering(s, height, shear, 1.0, bold)
        p, n, ax = surf(v * [stretch, 1] + at)
        self.add(mat, (p + ax * offset, t, n))

    def flat(self, mat, poly, surf, offset, holes=()):
        self.add(mat, plate(poly, surf, holes, offset=offset, depth=0))

    def ring(self, mat, surf, c, r, w, offset, n=40):
        self.flat(mat, geo.superellipse(*c, r, r, n), surf, offset, [geo.superellipse(*c, r - w, r - w, n)])

    def arc(self, mat, surf, c, r, w, a, b, offset, n=24):
        """A band from angle a to b, clockwise from the top in degrees."""
        k = np.radians(np.linspace(a, b, n))
        d = np.stack([np.sin(k), np.cos(k)], 1)
        self.flat(mat, np.concatenate([c + d * r, c + d[::-1] * (r - w)]), surf, offset)

    def frame(self, mat, poly, surf, width, offset, depth, bevel=2.0):
        self.add(mat, plate(poly, surf, [geo.inset(poly, width)], offset=offset, depth=depth, bevel=bevel))


# ---- dashboard
def side_limit(x, z, gap=10.0):
    """How far out the cabin reaches: the lining of doors and pillars."""
    q = np.stack([x, z], 1)
    return geo.drop('side', q)[:, 1] - 16 - 79 * step(z, 1015, 950) - gap


def lofted(k, mat, profile, xs, limit=True, roof=True):
    """A profile (x, z) drawn across the car; its ends follow the lining, its front edge stays below the windscreen."""
    q = geo.resample(np.array(profile, float), 26, False)
    m, n = len(q), len(xs)
    wide = np.clip(side_limit(np.maximum(q[:, 0], 470), q[:, 1]), 300, 800) if limit else np.full(m, 1.0)
    P = np.zeros((m, n, 3))
    P[..., 0] = q[:, :1]
    P[..., 1] = wide[:, None] * np.array(xs)[None]
    P[..., 2] = q[:, 1:]
    P[..., 0] -= 26 * (P[..., 1] / 700) ** 2 * step(P[..., 0], 700, 1000)
    if roof:
        i = P[..., 0] < 900
        r = P[i]
        r[:, 2] = np.minimum(r[:, 2], geo.drop('top', r[:, :2])[:, 2] - 15)
        P[i] = r
    p = P.reshape(-1, 3)
    i, j = np.meshgrid(np.arange(m - 1), np.arange(n - 1), indexing='ij')
    a = (i * n + j).ravel()
    t = np.concatenate([np.stack([a, a + 1, a + n + 1], 1), np.stack([a, a + n + 1, a + n], 1)])
    grid = p.reshape(m, n, 3)
    body = geo.Mesh(p.copy(), t)                          # the opening of the instruments
    body = body.take(~body.split(lambda p: np.maximum(geo.sdf(EDGE, np.stack([WHEEL[1] - p[:, 1], p[:, 2] - 925], 1)) + 3, 960 - p[:, 0]), .3))
    p, t = body.p, body.t
    nn = geo.mesh_normals(p, t)
    c = p.mean(0) * [1, 0, 1]
    nn *= np.sign((nn * (p - c) * [1, 0, 1]).sum())
    # a crease stays a crease: faces that turn sharply get their own points
    fn = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
    fn /= np.maximum(np.linalg.norm(fn, axis=1), 1e-9)[:, None]
    fn *= np.sign((fn * nn[t].sum(1)).sum(1))[:, None]
    N = nn[t]
    N = np.where(((N * fn[:, None]).sum(2) < .86)[..., None], fn[:, None], N)
    k.add(mat, (p[t].reshape(-1, 3), np.arange(3 * len(t)).reshape(-1, 3), N.reshape(-1, 3)))
    return grid


BEND = 26.0


def dash(k):
    ys = np.sin(np.linspace(-1, 1, 41) * np.pi / 2 * .92) / np.sin(np.pi / 2 * .92)
    top = [(440, 1050), (470, 1060), (505, 1062), (560, 1046), (660, 1022), (780, 1006), (900, 993), (1000, 982), (1030, 976), (1040, 968)]
    P = lofted(k, 'Grain', top, ys)
    lofted(k, 'Interior', [(1040, 968), (1036, 960), (1012, 956), (1010, 906), (1066, 900), (1074, 893)], ys, roof=False)
    lofted(k, 'Grain', [(1074, 893), (1078, 880), (1070, 790), (1050, 778), (985, 740), (900, 640), (760, 560), (540, 520)], ys, roof=False)
    # seam across the top
    for d in (0, 9):
        i = np.argmin(np.abs(P[:, 20, 0] - 960)) - (d > 0)
        q = P[i, 2:-2] + [d and 14, 0, .8]
        stitches(k, spaced(q, 3.2), (0, 0, 1))
    band = sheet((1012, 0, 930), 0, BEND)
    # vents: a bright line, dark blades over the whole width, two adjusters
    for a, b in ((-775, -575), (-165, 775)):
        k.add('Plastic', plate(rect(a, b, -24, 24, 4), band, offset=1, depth=8, step=60))
        for z in (-16, -7, 2, 11):
            k.add('Trim', plate(rect(a + 4, b - 4, z - 1.6, z + 1.6), band, offset=22, depth=21, bevel=.8, step=60))
        k.add('Inlay', plate(rect(a, b, 18, 24, 1), band, offset=25, depth=22, bevel=.8, step=60))
    for c in (2, 20, 745, -745, -600):
        k.add('Trim', plate(rect(c - 6, c + 6, -18, 16, 3), band, offset=27, depth=16, bevel=2))
        for z in (-9, -1, 7):
            k.flat('Inlay', rect(c - 4, c + 4, z - .7, z + .7), band, 27.3)
    # the bright framed field with the upper screen, drawn from the photo
    f = sheet((1078, 0, 838), -.05, BEND)
    field = smooth([(-172, 50), (-120, 78), (150, 82), (232, 66), (300, 52), (752, 50), (762, 16), (700, 8), (390, 2), (262, -26), (170, -50), (-98, -44), (-124, -30)], 14)
    k.frame('Inlay', field, f, 9.5, 13, 27, 3)
    k.add('Trim', plate(geo.inset(field, 5), f, offset=5, depth=8, step=60))
    k.add('Inlay', plate(rect(420, 735, 26, 30), f, offset=6.4, depth=3, bevel=.6, step=60))
    k.frame('DialRed', smooth([(292, 20), (386, 22), (394, 37), (300, 35)], 3), f, 1.3, 5.6, 1, 0)
    k.text('DialBadge', 'quattro', f, (343, 28.6), 8, 5.8, 1.1)
    screen(k, f)
    # small field with the lamp switches on the left
    small = smooth([(-745, 44), (-590, 40), (-578, -8), (-600, -20), (-722, -16), (-748, 0)], 12)
    k.frame('Inlay', small, f, 8, 13, 27, 3)
    k.add('Trim', plate(geo.inset(small, 5), f, offset=5, depth=8))
    for i, s in enumerate(('AUTO', 'D', 'O')):
        k.text('Dial' if i else 'DialRed', s, f, (-705 + 44 * i, 12), 7, 5.6)
    # carbon strip between vents and field
    k.add('Carbon', plate(rect(-165, 760, -1, 11, 3), sheet((1068, 0, 895), -1.2, BEND), offset=3, depth=5, bevel=1, step=60))
    # glove box joint and handle
    g = sheet((1064, 0, 760), .55, BEND)
    k.add('Inlay', plate(smooth([(330, -22), (430, -20), (436, -10), (322, -11)], 4), g, offset=5, depth=12, bevel=2))


def spaced(q, d):
    """Points at equal distances along a line in space."""
    q = np.asarray(q, float)
    s = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(q, axis=0), axis=1))])
    u = np.linspace(0, s[-1], max(int(s[-1] / d), 1) + 1)
    return np.stack([np.interp(u, s, q[:, i]) for i in range(3)], 1)


def stitches(k, q, up, every=2, w=.9, mat='Stitch'):
    """Thread: short raised dashes along a line of points."""
    q = np.asarray(q, float)
    a, b = q[:-1:every], q[1::every]
    m = min(len(a), len(b))
    a, b = a[:m], b[:m]
    d = b - a
    d /= np.maximum(np.linalg.norm(d, axis=1), 1e-9)[:, None]
    s = np.cross(d, up)
    s *= w / np.maximum(np.linalg.norm(s, axis=1), 1e-9)[:, None]
    n = np.cross(s, d)
    n /= np.maximum(np.linalg.norm(n, axis=1), 1e-9)[:, None]
    n *= np.where((n @ np.asarray(up, float)) < 0, -1, 1)[:, None]
    p = np.concatenate([a - s, a + s, b + s, b - s]) + np.tile(n * .5, (4, 1))
    i = np.arange(m)
    k.add(mat, (p, np.concatenate([np.stack([i, i + m, i + 2 * m], 1), np.stack([i, i + 2 * m, i + 3 * m], 1)]), np.tile(n, (4, 1))))


def screen(k, f):
    """Upper display: eight tiles with labels."""
    k.flat('Screen', rect(-104, 128, -36, 68, 5), f, 5.6)
    z = 6.0
    k.text('Dial', '11:07', f, (108, 61), 4.0, z)
    for i, y in enumerate((52, 34, 16, -2, -20)):
        k.ring('DialDim', f, (-93, y), 2.8, .45, z, 16)
    k.flat('DialDim', rect(-82, -81.7, -32, 64), f, z)
    names = ('RADIO', 'MEDIA', 'TELEPHONE', 'NAVIGATION', 'PHONE APPS', 'CAR', 'SETTINGS', 'HELP')
    for i, s in enumerate(names):
        c = np.array([-54 + 51 * (i % 4), 30 - 46 * (i // 4)])
        k.flat('ScreenTile', rect(c[0] - 23, c[0] + 23, c[1] - 20, c[1] + 19, 1.5), f, z - .2)
        k.flat('DialDim', rect(c[0] - 23, c[0] + 23, c[1] - 20, c[1] - 19.7), f, z)
        k.text('Dial', s, f, c + [0, -14], 3.0, z)
        mat = 'DialRed' if i == 5 else 'Dial'
        glyph(k, i, mat, f, c + [0, 3], z)


def glyph(k, i, mat, f, c, z, g=.74, w=.65):
    """Fine line signs for the eight tiles; g = size, w = width of the lines."""
    at = lambda q: np.array(q, float) * g + c
    line = lambda q, closed=False: k.add(mat, pen(at(q), w, f, z, closed))
    if i == 0:                                            # waves
        for r in (3, 7, 11):
            k.arc(mat, f, c + [0, -7 * g], r * g, w, -50, 50, z)
    elif i == 1:                                          # note
        k.ring(mat, f, at((-4, -7)), 3.4 * g, w, z, 16)
        line([(-1, -7), (-1, 9), (7, 6), (7, 1)])
    elif i == 2:                                          # receiver
        line([(-10, 6), (-7, 9), (-3, 4), (-5, 1), (1, -5), (4, -3), (9, -7), (6, -10), (-2, -7), (-8, 0)], True)
    elif i == 3:                                          # arrow
        line([(0, 10), (8, -9), (0, -4.5), (-8, -9)], True)
    elif i == 4:                                          # telephone
        line(rect(-6, 6, -10, 10, 2), True)
        line([(-2, -7), (2, -7)])
    elif i == 5:                                          # car from the front
        line([(-13, -6), (13, -6), (13, 1), (8, 8), (-8, 8), (-13, 1)], True)
        line([(-12, 1), (12, 1)])
    elif i == 6:                                          # wheel with teeth
        k.ring(mat, f, c, 6.5 * g, w, z, 28)
        for a in range(0, 360, 45):
            k.arc(mat, f, c, 9.5 * g, 2 * g, a - 9, a + 9, z, 4)
    else:
        k.ring(mat, f, c, 10 * g, w, z, 32)
        k.text(mat, '?', f, c, 8 * g, z)


def pen(q, w, surf, z, closed=False):
    """A thin flat line on a sheet, with mitred corners."""
    q = np.asarray(q, float)
    n = len(q)
    a, b = (np.roll(q, 1, 0), np.roll(q, -1, 0)) if closed else (np.vstack([2 * q[0] - q[1], q[:-1]]), np.vstack([q[1:], 2 * q[-1] - q[-2]]))
    d, e = q - a, b - q
    d /= np.linalg.norm(d, axis=1)[:, None]
    e /= np.linalg.norm(e, axis=1)[:, None]
    m = np.stack([-(d + e)[:, 1], (d + e)[:, 0]], 1)
    m /= np.maximum((m * np.stack([-d[:, 1], d[:, 0]], 1)).sum(1), .5)[:, None]
    p, k, ax = surf(np.concatenate([q + m * w / 2, q - m * w / 2]))
    i = np.arange(n if closed else n - 1)
    j = (i + 1) % n
    t = np.concatenate([np.stack([i, i + n, j + n], 1), np.stack([i, j + n, j], 1)])
    return p + ax * z, t, k


def cluster(k):
    """Instruments: a hood with a bright edge, set back in it the display."""
    y, x1 = WHEEL[1], 1052.
    f = sheet((x1, y, 925), -.18)
    edge = EDGE
    k.frame('Inlay', edge, f, 4.5, 6, 14, 1.8)
    # hood: from the edge forward into the dashboard
    e = geo.resample(geo.inset(edge, -3), 14)
    n = len(e)
    rows = []
    for d, w, dz in ((2, 1.0, 0), (-8, 1.03, 3), (-60, 1.05, 2), (-150, 1.06, -10), (-260, 1.05, -34)):
        p, _, _ = f(e * [w, w])
        rows.append(p + [d, 0, dz])
    p = np.concatenate(rows)
    a = np.concatenate([np.arange(n) + n * i for i in range(len(rows) - 1)])
    b = np.concatenate([(np.arange(n) + 1) % n + n * i for i in range(len(rows) - 1)])
    t = np.concatenate([np.stack([a, b, b + n], 1), np.stack([a, b + n, a + n], 1)])
    nn = geo.mesh_normals(p, t)
    k.add('Interior', (p, t, nn * np.sign((nn * (p - [0, y, 925]) * [0, 1, 1]).sum())))
    i = geo.resample(geo.inset(edge, 4), 14)
    p0, _, _ = f(i)
    p1, _, _ = sheet((CLUSTER_X, y, 925), -.18)(i * .97)
    n = len(i)
    p = np.concatenate([p0, p1])
    a, b = np.arange(n), (np.arange(n) + 1) % n
    t = np.concatenate([np.stack([a, b, b + n], 1), np.stack([a, b + n, a + n], 1)])
    nn = geo.mesh_normals(p, t)
    k.add('Interior', (p, t, -nn * np.sign((nn * (p - [0, y, 925]) * [0, 1, 1]).sum())))
    s = sheet((CLUSTER_X, y, 925), -.18)
    k.flat('Trim', geo.inset(edge, 2), s, 0)
    k.flat('Screen', rect(-150, 150, -52, 58, 8), s, .8)
    z = 1.3
    # left: engine data
    k.text('Dial', 'Engine data', s, (-104, 27), 7.5, z)
    for c, a in ((-124, 'Power'), (-84, 'Torque')):
        k.text('Dial', a, s, (c, 14), 4.6, z)
        k.ring('Dial', s, (c, -9), 16, 1.6, z)
        k.arc('DialRed', s, (c, -9), 13, 2, -130, -60, z)
        k.text('Dial', '0', s, (c, -9), 8, z)
    # middle: revolutions as a rising band, speed, gear
    k.flat('Dial', [(-52, -4), (-34, 28), (46, 28), (46, 26), (-32.6, 26), (-50, -5)], s, z)
    k.flat('DialRed', [(16, 24), (46, 24), (46, 16), (12, 16)], s, z)
    for i in range(1, 9):
        u = (-52 + 5 * i, 2 + 9 * i) if i < 3 else (-34 + 11.5 * (i - 2), 35)
        k.text('DialRed' if i > 5 else 'Dial', str(i), s, u, 6.5, z)
    k.text('Dial', '0', s, (0, 5), 21, z, 1.0, .01)
    k.text('Dial', 'km/h', s, (0, -13), 5, z)
    k.flat('DialRed', rect(-9, 9, -33, -19, 2), s, z)
    k.text('Dial', 'P', s, (0, -26), 10, z + .3)
    k.flat('Dial', rect(-60, 60, -38.4, -37.6), s, z)
    k.text('Dial', '0.7 km', s, (-32, -44), 5.4, z)
    k.text('Dial', '+22.5 C', s, (32, -44), 5.4, z)
    # right: g-meter
    for r in (30, 20, 10):
        k.ring('Dial', s, (104, -4), r, .9, z)
    k.flat('Dial', rect(73, 135, -4.3, -3.7), s, z)
    k.flat('Dial', rect(103.7, 104.3, -35, 27), s, z)
    k.flat('DialRed', geo.superellipse(108, -9, 4, 4, 16), s, z + .3)
    k.text('DialRed', '0.34', s, (68, 4), 6, z)
    k.text('DialRed', '0.38', s, (104, 35), 6, z)
    k.flat('DialRed', rect(-60, 60, 42.4, 43.2), s, z)
    # fuel and temperature beside the display
    for c in (-172, 172):
        for i in range(5):
            k.flat('DialRed' if (i == 4) == (c < 0) and i in (0, 4) else 'Dial', rect(c - 5, c + 5, -30 + 11 * i, -27.5 + 11 * i), s, z)
        k.text('Dial', 'C' if c < 0 else 'E', s, (c, -40), 7, z)


# ---- steering wheel
def steering(k):
    V = np.array([-.40, 0, .9165])
    N = np.array([.9165, 0, .40])
    R = np.array([0, -1., 0])

    def face(q, dome=0.0):
        n = np.tile(N, (len(q), 1))
        h = dome * (1 - np.minimum((q[:, :1] / 92) ** 2 + ((q[:, 1:] + 12) / 80) ** 2, 1))
        if dome:
            n = n + (q[:, :1] * R / 92 ** 2 + (q[:, 1:] + 12) * V / 80 ** 2) * 2 * dome
            n /= np.linalg.norm(n, axis=1)[:, None]
        return WHEEL + q[:, :1] * R + q[:, 1:] * V + h * N, n, np.tile(N, (len(q), 1))
    dome = lambda q: face(q, 13)
    # rim, flat at the bottom
    a = np.linspace(0, 2 * np.pi, 84, endpoint=False)
    q = 171 * np.stack([np.sin(a), np.cos(a)], 1)
    q[:, 1] = np.maximum(q[:, 1], -146)
    q = geo.resample(q, 11)
    for _ in range(3):
        q = (np.roll(q, 1, 0) + 2 * q + np.roll(q, -1, 0)) / 4
    path, _, _ = face(q)
    ang = np.degrees(np.arctan2(q[:, 0], q[:, 1]))
    thick = 15.5 + 2.2 * np.exp(-((np.abs(ang) - 62) / 16) ** 2)
    k.add('Perforated', geo.tube(path - N * 4, thick, 18, True, up=N))
    inner, _, _ = face(geo.resample(q * (1 - 13.5 / np.hypot(*q.T))[:, None], 3.6))
    stitches(k, np.concatenate([inner, inner[:1]]) + N * 5, N)
    for s in (-1, 1):                                     # seams where the perforated leather begins
        for w in (38, 118):
            c = q[np.argmin(np.abs(ang - s * w))]
            u = np.append(c, 0) / np.hypot(*c)
            r = u[0] * R + u[1] * V
            b = np.linspace(-.5, np.pi + .5, 16)[:, None]
            k.add('Trim', geo.tube(face(c[None])[0] - N * 4 + 17.4 * (np.cos(b) * r + np.sin(b) * N), .8, 5))
    # airbag cover with bright edge
    pad = smooth([(-52, 40), (0, 45), (52, 40), (80, 25), (83, 4), (60, -62), (38, -78), (-38, -78), (-60, -62), (-83, 4), (-80, 25)], 14)
    k.add('Grain', plate(geo.inset(pad, 3), dome, offset=12, depth=40, bevel=5, grid=14))
    k.frame('Inlay', pad, face, 3.6, 13, 12, 1.4)
    badge = smooth([(-46, 6), (-36, 20), (36, 20), (46, 6), (32, -17), (-32, -17)], 5)
    k.frame('Chrome', badge, dome, 1.9, 14.6, 4, .7)
    k.flat('Trim', geo.inset(badge, 1.5), dome, 13.2)
    for i in range(4):
        c = ((i - 1.5) * 13, 1.5)
        k.add('BadgeCabin', plate(geo.superellipse(*c, 9.4, 9.4, 30), dome, [geo.superellipse(*c, 7.4, 7.4, 30)], offset=15.6 + (i % 2) * .3, depth=3, bevel=.6))
    k.text('Plastic', 'AIRBAG', dome, (0, -40), 6, 12.6)
    # side spokes with keys
    for s in (-1, 1):
        sp = smooth(np.array([(78, 28), (130, 30), (158, 16), (160, 0), (146, -16), (74, -20)]) * [s, 1], 7)
        k.add('Inlay', plate(sp, face, offset=9, depth=20, bevel=3))
        key = smooth(np.array([(88, 20), (127, 22), (144, 10), (144, 1), (136, -9), (82, -12)]) * [s, 1], 4)
        k.add('Trim', plate(key, face, offset=11, depth=5, bevel=1.2))
        k.flat('Plastic', rect(*sorted((s * 86, s * 140)), 4.6, 5.4), face, 11.2)
        k.flat('Plastic', rect(*sorted((s * 104.6, s * 105.4)), -10, 20), face, 11.2)
        k.add('Inlay', plate(rect(*sorted((s * 116, s * 124)), -8, 4, 2), face, offset=15, depth=6, bevel=1.5))
        k.text('Dial' if s < 0 else 'DialBadge', 'VIEW' if s < 0 else 'RS', face, (s * 94, -3), 5, 11.5)
        k.text('Dial', '<  >' if s < 0 else '+  -', face, (s * 118, 13), 5, 11.5)
        k.text('Dial', 'OK' if s < 0 else '>>', face, (s * 134, -2), 4.6, 11.5)
        # shift paddle behind the wheel
        k.add('Inlay', plate(smooth(np.array([(92, 34), (150, 44), (158, 30), (150, 4), (110, 6)]) * [s, 1], 7), face, offset=-30, depth=5, bevel=1.5, back=True))
        # stalks
        k.add('Trim', geo.tube([WHEEL - N * 62 + R * s * 40, WHEEL - N * 58 + R * s * 120 + V * 12, WHEEL - N * 50 + R * s * 176 + V * 20], [9, 8, 9], 10, flat=.7, up=N))
    # lower spoke: a bright V round a black field, open in the middle
    v = smooth([(-60, -74), (60, -74), (36, -140), (28, -150), (-28, -150), (-36, -140)], 6)
    hole = smooth([(-35, -80), (35, -80), (24, -122), (-24, -122)], 5)
    k.add('Inlay', plate(v, face, [geo.inset(v, 6)], offset=9, depth=18, bevel=2))
    k.add('Trim', plate(geo.inset(v, 5), face, [hole], offset=6, depth=14, bevel=1.5))
    k.flat('BadgeCabinRed', [(-20, -141), (-7, -141), (-3, -131), (-16, -131)], face, 6.6)
    k.text('BadgeCabin', 'RS', face, (8, -136), 9, 6.7, 1.3, .02, .3)
    # column
    k.add('Interior', geo.tube([WHEEL - N * 10, WHEEL - N * 40, WHEEL - N * 170 - [0, 0, 30]], [42, 40, 48], 20, up=(0, 1, 0)))


# ---- console
def box(x, y, z, c, h, r):
    return np.sqrt(sum(np.maximum(np.abs(a - b) - (q - r), 0) ** 2 for a, b, q in zip((x, y, z), c, h))) - r


def console(k):
    # climate screen on a slope between dashboard and console
    s = sheet((1112, 0, 728), -.62)
    k.add('Interior', geo.blob(lambda x, y, z: smax(box(x, y, z, (1010, 0, 690), (190, 138, 110), 12), ((x - 1112) + (z - 728) * .62) / 1.177 + 4, 6),
                               (815, -142, 575), (1200, 142, 805), 18))
    k.add('Trim', plate(rect(-126, 126, -78, 60, 7), s, offset=4, depth=10, bevel=1.5))
    k.flat('Screen', rect(-118, 118, -46, 54, 4), s, 4.6)
    z = 5.0
    for c in (-94, 94):
        k.text('Dial', '22', s, (c, 42), 7.5, z)
        k.ring('Dial', s, (c + 7.5, 45), 1.2, .4, z, 12)
        k.flat('DialRed' if c > 0 else 'Dial', rect(c * 1.18 - .6, c * 1.18 + .6, -8, 30), s, z)
        # seat seen from the side, and the air
        e = np.sign(c)
        for shape in ([(50, 25), (54, 26), (58, 6), (56, 0), (53, 0), (50, 8)], [(57, 3), (60, 6), (80, 8), (82, 4), (80, 1), (60, -1)]):
            k.frame('DialDim', smooth(np.array(shape, float) * [e, 1], 1.4), s, .45, z, 0, 0)
        k.text('Dial', 'AUTO', s, (e * 20, -12), 5.2, z)
        k.flat('DialRed', rect(e * 20 - 11, e * 20 + 11, -6.4, -5.6), s, z)
    for c in (-16, 16):
        for i in range(3):
            k.arc('Dial', s, (c, 14), 4.6, .6, i * 120, i * 120 + 85, z, 8)
    k.flat('DialDim', rect(-114, 114, -20.3, -20), s, z)
    for i, t in enumerate(('HEAT', 'SEAT', 'A/C', 'MAX', '...', 'OFF', 'AIR', 'SEAT', 'HEAT')):
        k.text('Dial', t, s, (-102 + 25.5 * i, -32), 3.6, z)
    k.flat('DialRed', rect(-63, -39, -25, -23.8), s, z)
    k.add('Inlay', plate(rect(-112, 112, -52, -50), s, offset=6, depth=2, bevel=.5))
    k.text('Dial', 'drive select', s, (-82, -64), 3.8, z)
    k.text('Dial', 'OFF', s, (-34, -64), 3.8, z)
    k.flat('DialRed', [(-5, -68), (5, -68), (0, -59.5)], s, z)
    k.text('Dial', 'MAX', s, (38, -64), 3.8, z)
    k.text('Dial', 'REAR', s, (82, -64), 3.8, z)
    # body of the console
    k.add('Interior', geo.blob(lambda x, y, z: box(x, y, z, (1430, 0, 500), (330, 136, 152), 16), (1090, -140, 340), (1770, 140, 660), 24))
    d = level(652, 0, 1400)
    outline = smooth([(-140, -140), (140, -140), (140, 216), (-140, 216)], 8)
    k.add('Inlay', plate(outline, d, offset=2, depth=6, bevel=2))
    k.add('Carbon', plate(smooth([(-131, -136), (131, -136), (131, 172), (-131, 172)], 6), d, offset=4, depth=5, bevel=1))
    for e in (-1, 1):
        rail = np.array([(1090, 806), (1108, 768), (1140, 708), (1170, 672), (1205, 659), (1300, 656), (1560, 655)], float)
        rail = geo.resample(smooth(rail, 26, closed=False), 24, False)
        r = np.stack([rail[:, 0], np.full(len(rail), e * 139.), rail[:, 1]], 1)
        k.add('Inlay', geo.tube(r, 6.5, 10, up=(0, 1, 0)))
        k.add('DialRed', geo.tube(r + [0, e * 5.5, -4.5], 1.5, 6, up=(0, 1, 0)))
        # leather side with two seams
        y = e * 137.

        def side(q, y=y, e=e):
            n = np.tile([0, e, 0.], (len(q), 1))
            return np.stack([q[:, 0], np.full(len(q), y), q[:, 1]], 1), n, n
        k.add('Leather', plate(smooth([(1120, 470), (1720, 470), (1720, 640), (1200, 640), (1150, 655)], 14), side, offset=5, depth=8, bevel=3))
        for z0 in (596, 590):
            stitches(k, [(x, y + e * 5.4, z0) for x in np.arange(1165., 1715., 3.4)], (0, e, 0))
    # row of keys, start button, volume knob
    for i, c in enumerate((-46, 0, 46)):
        k.add('Inlay', plate(rect(c - 21, c + 21, 180, 204, 3), d, offset=6, depth=6, bevel=1.5))
    k.add('Inlay', plate(geo.superellipse(-105, 188, 15, 15, 32), d, offset=8, depth=8, bevel=2))
    k.add('DialRed', plate(geo.superellipse(-105, 188, 18, 18, 36), d, [geo.superellipse(-105, 188, 15.4, 15.4, 36)], offset=7, depth=6, bevel=.8))
    for t, z0 in (('START', 193), ('ENGINE', 187.5), ('STOP', 182)):
        k.text('DialRed', t, d, (-105, z0), 3.6, 8.3)
    k.add('Inlay', plate(geo.superellipse(105, 188, 16, 16, 32), d, offset=8, depth=8, bevel=2))
    k.add('Trim', plate(geo.superellipse(105, 188, 12, 12, 32), d, offset=26, depth=20, bevel=2))
    k.add('Inlay', plate(geo.superellipse(105, 188, 12.6, 12.6, 32), d, offset=16, depth=5, bevel=1))
    # selector: a leather grip with bright front on a short stalk
    k.frame('Inlay', rect(-88, -18, -120, 150, 6), d, 4, 6, 3, 1)
    k.flat('Trim', rect(-85, -21, 66, 146, 4), d, 5)
    k.add('Interior', geo.blob(lambda x, y, z: box(x, y - 53, z, (1292, 0, 676), (26 - (z - 660) * .25, 22 - (z - 660) * .2, 26), 8), (1255, 20, 648), (1330, 86, 712), 6))
    k.add('Perforated', geo.blob(lambda x, y, z: smax(box(x, y - 53, z - (x - 1290) * .10, (1288, 0, 722), (52, 34, 17), 14), 1254 - x, 4), (1230, 14, 695), (1346, 92, 748), 5))
    k.add('Inlay', geo.blob(lambda x, y, z: smax(box(x, y - 53, z - (x - 1290) * .10, (1288, 0, 718), (54, 36, 16), 14), x - 1262, 3), (1226, 12, 692), (1268, 94, 744), 5))
    k.add('Inlay', geo.blob(lambda x, y, z: smax(box(x, y - 53, z - (x - 1290) * .10, (1288, 0, 716), (53.5, 35.5, 16), 14), z - 716 - (x - 1290) * .10, 2), (1230, 12, 692), (1346, 94, 735), 5))
    k.flat('Dial', rect(-61, -59.4, 160, 170), d, 60)
    # gear display
    k.add('Trim', plate(rect(-82, -24, 6, 60, 3), d, offset=5.5, depth=3, bevel=.6))
    for t, q in (('R', (-53, 50)), ('N', (-53, 38)), ('D/S', (-53, 26)), ('+', (-36, 34)), ('-', (-36, 18))):
        k.text('Dial', t, d, q, 7, 6)
    k.text('DialRed', 'P', d, (-72, 38), 7, 6)
    k.add('Inlay', plate(rect(-82, -24, -58, 0, 3), d, offset=6, depth=4, bevel=1))
    k.add('Inlay', plate(rect(-82, -24, -116, -62, 3), d, offset=6, depth=4, bevel=1))
    # lid over the cup holders
    k.add('Carbon', plate(smooth([(0, -128), (122, -128), (122, 128), (16, 128), (0, 108)], 7), d, offset=8, depth=5, bevel=1.6))
    k.add('Inlay', plate(rect(112, 114, -110, 100), d, offset=8.8, depth=2, bevel=.4))
    # arm rest
    k.add('Leather', geo.blob(lambda x, y, z: box(x, y, z, (1690, 0, 668), (150, 126, 42), 24), (1535, -130, 622), (1845, 130, 714), 14))
    k.add('Inlay', plate(smooth([(-48, -10), (48, -10), (40, 8), (-40, 8)], 4), level(700, .25, 1552), offset=6, depth=14, bevel=2))
    for y in (-108., 108.):
        stitches(k, [(x, y, 710.6) for x in np.arange(1565., 1818., 3.4)], (0, 0, 1))


def pedals(k):
    f = sheet((745, 0, 520), -.45)
    for c, w, a, b in ((-216, 27, -70, 85), (-360, 46, -34, 34), (-590, 32, -95, 95)):
        k.add('Inlay', plate(rect(c - w, c + w, a, b, 8), f, offset=6, depth=8, bevel=2, back=True))
        for z in np.arange(a + 13, b - 8, 17):
            k.add('Rubber', plate(rect(c - w + 8, c + w - 8, z - 4, z + 4, 3), f, offset=8.5, depth=3, bevel=1))
    for c in (-216, -360):
        k.add('Interior', geo.tube([(740, -c, 540), (700, -c, 640), (640, -c, 760)], 9, 8, up=(0, 1, 0)))


def roof(k):
    """Inside mirror on its foot, roof console and sun visors."""
    c = np.array([1180., 0, 1262])
    tilt = sheet((1192, 0, 1262), .16)
    shape = smooth([(-126, 26), (126, 26), (130, -8), (112, -30), (-112, -30), (-130, -8)], 16)
    first = len(k.out.items)
    k.add('Plastic', plate(shape, tilt, offset=8, depth=26, bevel=6, back=True))
    k.add('Mirror', plate(geo.inset(shape, 5), tilt, offset=8.8, depth=1))
    a = np.radians(19)                                    # turned towards the driver
    M = np.array([[np.cos(a), np.sin(a), 0], [-np.sin(a), np.cos(a), 0], [0, 0, 1]])
    for i in range(first, len(k.out.items)):
        p, t, n, *rest = k.out.items[i]
        k.out.items[i] = ((p - c) @ M + c, t, n @ M, *rest)
    k.add('Interior', geo.tube([c + [-8, 0, 10], c + [-30, 0, 60], c + [-40, 0, 110]], [15, 19, 30], 12, up=(0, 1, 0)))
    s = geo.on_skin('top', square=True)
    q = smooth([(1105, -92), (1105, 92), (1180, 112), (1420, 104), (1420, -104), (1180, -112)], 22)
    k.add('Alcantara', plate(q, s, offset=-12, depth=34, grid=60, step=30))
    under = lambda d: (lambda p: (lambda a, n, ax: (a - n * d, -n, -n))(*s(p)))
    k.add('Interior', plate(q, under(44), offset=2, depth=6, bevel=4, grid=60))
    k.add('Trim', plate(smooth([(1210, -70), (1210, 70), (1370, 62), (1370, -62)], 14), under(46), offset=3, depth=4, bevel=1.5, grid=60))
    for y in (-46., 46.):
        k.add('LampClear', plate(geo.superellipse(1235, y, 9, 9, 20), under(46), offset=4, depth=2, bevel=.8))
    for e in (-1, 1):
        v = smooth(np.array([(1190, 150), (1205, 500), (1345, 540), (1345, 140)]) * [1, e], 18)
        k.add('Alcantara', plate(v, under(20), offset=12, depth=12, bevel=4, grid=70))


def build(out):
    k = Kit(out)
    for f in (dash, cluster, steering, console, pedals, roof, seats.build):
        n = len(out.items)
        f(k)
        print('cabin', f.__name__, sum(len(i[1]) for i in out.items[n:]), flush=True)
