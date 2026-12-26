"""Dashboard, instruments, steering wheel, pedals and inside mirror of the first GTI, after photos.

Metres, x forward, y left. Flat things that face the driver are drawn as (to his right, up) round a middle.
"""
import math

import bpy
import numpy as np
from mathutils import Matrix, Vector

from soft import mould, smin
from util import add_object, box, recalc_normals, revolve, round_profile, spline, sweep, text

BACK_FACE = (math.pi / 2, 0, -math.pi / 2)
SANS = 'arialbd.ttf'
WHEEL, WHEEL_LEAN = (0.372, 0.345, 0.832), 24
FRONT, FACE = 0.462, 0.505                       # front edge of the hood, face of the instruments
BROW = 0.034                                     # the hood stands out further at the top
LEAN = 0.10                                      # the panel leans away from the driver at the top


def deep(z, x):
    return x + LEAN * (z - 0.86)


def rounded_rect(y0, y1, z0, z1, r, n=5):
    out = []
    for cy, cz, start in ((y1 - r, z1 - r, 0), (y0 + r, z1 - r, 90), (y0 + r, z0 + r, 180), (y1 - r, z0 + r, 270)):
        for i in range(n + 1):
            a = math.radians(start + 90 * i / n)
            out.append((cy + r * math.cos(a), cz + r * math.sin(a)))
    return out


def loft(name, rings, material, cap=False, inward=False, sharp=35, brow=0.0):
    """Skin over rings of equal count: [(x, [(y, z), ...]), ...]."""
    m = len(rings[0][1])
    # brow: the upper edge of the first (or last) rings stands out towards the driver
    out = lambda x, z: brow * min(1, max(0, (z - 0.80) / 0.12)) * min(1, max(0, (FRONT + 0.11 - x) / 0.10)) if x != FRONT + 0.012 else 0.0
    verts = [(deep(z, x) - out(x, z), y, z) for x, ring in rings for y, z in ring]
    faces = [(i * m + k, i * m + (k + 1) % m, (i + 1) * m + (k + 1) % m, (i + 1) * m + k)
             for i in range(len(rings) - 1) for k in range(m)]
    if cap:
        faces.append(tuple((len(rings) - 1) * m + k for k in range(m)))
    obj = add_object(name, verts, faces, material, sharp_angle=sharp)
    # the way out: away from the middle for a hood, towards it for a recess
    p = obj.data.polygons[0]
    middle = sum((Vector(v) for v in verts), Vector()) / len(verts)
    d = p.center - middle
    if (p.normal.y * d.y + p.normal.z * d.z > 0) == inward:
        obj.data.flip_normals()
    return obj


def plate(name, y0, y1, z0, z1, r, x, material, thick=0.004, edge=0.001):
    """A raised plate facing the driver."""
    a = rounded_rect(y0, y1, z0, z1, r, 3)
    b = rounded_rect(y0 + edge, y1 - edge, z0 + edge, z1 - edge, max(r - edge, edge / 2), 3)
    obj = loft(name, [(x + thick, a), (x + edge, a), (x, b)], material, cap=True)
    if obj.data.polygons[-1].normal.x > 0:
        obj.data.polygons[-1].flip()
    return obj


def strip(name, quads, material):
    """Flat marks facing the driver: lists of (y, z, x) corners."""
    verts, faces = [], []
    for q in quads:
        faces.append(tuple(range(len(verts), len(verts) + len(q))))
        verts += [(deep(z, x), y, z) for y, z, x in q]
    obj = add_object(name, verts, faces, material, smooth=False)
    for p in obj.data.polygons:
        if p.normal.x > 0:
            p.flip()
    return obj


def label(s, y, z, x, size, material, width=None):
    return text('Text', s, (deep(z, x), y, z), size, material, BACK_FACE, 0.0, SANS, width, 0.0, 2)


def instrument(m, y, z, r, marks, longs, a0, a1, value, red=None, size=0.0085, x=FACE):
    """Scale from angle a0 to a1 (degrees clockwise from the top); value: 0..1 for the needle."""
    dial, quads, reds, out = m['Dial'], [], [], []

    def at(a, d):
        a = math.radians(a)
        return y - d * math.sin(a), z + d * math.cos(a)

    def mark(a, d0, d1, w):
        s, c = math.sin(math.radians(a)), math.cos(math.radians(a))
        (ya, za), (yb, zb) = at(a, d0), at(a, d1)
        return [(ya - w * c, za - w * s, x - 0.0004), (ya + w * c, za + w * s, x - 0.0004),
                (yb + w * c, zb + w * s, x - 0.0004), (yb - w * c, zb - w * s, x - 0.0004)]
    n = (len(marks) - 1) * longs
    for i in range(n + 1):
        long = i % longs == 0
        quads.append(mark(a0 + (a1 - a0) * i / n, r * (0.86 if long else 0.93), r, 0.0009 if long else 0.0005))
    for i, s in enumerate(marks):
        a = a0 + (a1 - a0) * i / (len(marks) - 1)
        ty, tz = at(a, r * 0.70)
        out.append(label(s, ty, tz, x - 0.0004, size, dial))
    if red:
        for i in range(6):
            a = a0 + (a1 - a0) * (red[0] + (red[1] - red[0]) * i / 6)
            b = a0 + (a1 - a0) * (red[0] + (red[1] - red[0]) * (i + 0.86) / 6)
            (p, q), (s, t) = (at(a, r * 0.90), at(b, r * 0.90)), (at(b, r), at(a, r))
            reds.append([(*k, x - 0.0006) for k in (p, q, s, t)])
        out.append(strip('RedZone', reds, m['DialRed']))
    a = a0 + (a1 - a0) * value
    ty, tz = at(a, r * 0.86)
    s, c = math.sin(math.radians(a)), math.cos(math.radians(a))
    by, bz = at(a, -r * 0.16)
    quads.append([(by - .0014 * c, bz - .0014 * s, x - 0.004), (by + .0014 * c, bz + .0014 * s, x - 0.004),
                  (ty + .0007 * c, tz + .0007 * s, x - 0.003), (ty - .0007 * c, tz - .0007 * s, x - 0.003)])
    out.append(strip('Scale', quads, dial))
    out.append(revolve('Hub', [(0.0062, 0.002), (0.0060, -0.0030), (0.0050, -0.0036), (0.0, -0.0036)], m['Plastic'], 20,
                       (deep(z, x), y, z), 'x'))
    return out


def cluster(m):
    """Both big instruments, warning lights and clock behind one window."""
    dial, red, black, trim = m['Dial'], m['DialRed'], m['Plastic'], m['Trim']
    y0, y1, z0, z1 = 0.212, 0.502, 0.806, 0.938
    out = [loft('InstrumentWell', [(FRONT + 0.012, rounded_rect(y0, y1, z0, z1, 0.012)),
                                   (FACE, rounded_rect(y0 + 0.022, y1 - 0.022, z0 + 0.014, z1 - 0.006, 0.010))], black, inward=True),
           strip('InstrumentFace', [[(y, z, FACE) for y, z in rounded_rect(y0 + 0.02, y1 - 0.02, z0 + 0.012, z1 - 0.004, 0.010)]], trim)]
    z, r = 0.876, 0.0500
    left, right, mid = 0.427, 0.289, 0.358
    out += instrument(m, left, z, r, [str(20 * i) for i in range(1, 12)], 2, -122, 122, 0.0, None, 0.0075)
    out += instrument(m, right, z, r, [str(10 * i) for i in range(8)], 2, -118, 118, 0.0, (6.3 / 7, 1.0), 0.0085)
    x = FACE - 0.0005
    out += [label('km/h', left, z - 0.028, x, 0.0070, dial), label('1/min x100', right, z + 0.020, x, 0.0052, dial)]
    for y, z2, s in ((left, z + 0.014, '076193'), (left, z - 0.015, '4120')):
        k = len(s)
        for i, c in enumerate(s):
            out.append(label(c, y - (i - (k - 1) / 2) * 0.0060, z2, x, 0.0066, red if k == 4 and i == 3 else dial))
    # fine cross lines, temperature and fuel in the rev counter
    lines = [[(right - 0.026, z - 0.0002, x), (right + 0.026, z - 0.0002, x), (right + 0.026, z + 0.0002, x), (right - 0.026, z + 0.0002, x)]]
    for y, warm in ((right + 0.019, 0), (right - 0.019, 1)):
        lines += [[(y + 0.011, z - 0.043, x), (y + 0.013, z - 0.043, x), (y + 0.009, z - 0.035, x), (y + 0.007, z - 0.035, x)],
                  [(y - 0.0006, z - 0.044, x - .001), (y + 0.0006, z - 0.044, x - .001), (y + 0.0010, z - 0.030, x - .001), (y, z - 0.030, x - .001)],
                  [(y - 0.012, z - 0.0436, x), (y + 0.012, z - 0.0436, x), (y + 0.012, z - 0.0430, x), (y - 0.012, z - 0.0430, x)]]
        q = [(y - 0.013, z - 0.043, x), (y - 0.009, z - 0.043, x), (y - 0.006, z - 0.035, x), (y - 0.009, z - 0.035, x)]
        out.append(strip('GaugeEnd', [q], dial if warm else red))
    out.append(strip('Lines', lines, dial))
    # warning lights: two rows of five in square wells, the clock below
    out.append(plate('MiddlePanel', mid - 0.0165, mid + 0.0165, 0.826, 0.927, 0.003, FACE - 0.003, black))
    lit = {(0, 0): 'LensGreen', (0, 1): 'DialRed', (0, 3): 'DialRed', (0, 4): 'LensAmber'}
    for row in range(2):
        for i in range(5):
            y, zz = mid + 0.0120 - i * 0.0060, 0.893 - row * 0.0068
            out.append(revolve('Warning', [(0.0022, 0.0), (0.0020, -0.0012), (0.0010, -0.0020), (0.0, -0.0022)],
                               m[lit.get((row, i), 'Trim')], 12, (deep(zz, FACE - 0.003), y, zz), 'x'))
    x = FACE - 0.0034
    for i, s in enumerate(('<>', '+-', 'O', 'D')):
        out.append(label(s, mid + 0.0115 - i * 0.0077, 0.9005, x, 0.0042, dial))
    out += [strip('ClockGlass', [[(y, zz, x) for y, zz in rounded_rect(mid - 0.0135, mid + 0.0135, 0.846, 0.860, 0.002)]], m['Screen']),
            label('10:24', mid, 0.853, x - 0.0003, 0.0105, dial, 0.021),
            label('GTI', mid, 0.914, x - 0.0003, 0.0085, m['DialBadge']), label('km  h', mid, 0.866, x, 0.0042, dial)]
    out.append(strip('ClusterGlass', [[(y, zz, FRONT + 0.014) for y, zz in rounded_rect(y0 + 0.001, y1 - 0.001, z0 + 0.001, z1 - 0.001, 0.011)]], m['Lens']))
    return out


def sign(kind, y, z, x, size, material):
    """Symbols of the switches, drawn with thin lines."""
    w = 0.10
    lines = {'lamp': [([(-.1, -.5), (-.1, .5), (-.45, .35), (-.55, 0), (-.45, -.35)], True)] + [([(.12, v), (.6, v)], False) for v in (-.36, -.12, .12, .36)],
             'heat': [([(-.6, -.4), (.6, -.4), (.5, .45), (-.5, .45)], True)] + [([(u, -.25), (u + .06, -.05), (u - .06, .1), (u, .3)], False) for u in (-.25, 0, .25)],
             'fog': [([(-.05, -.5), (-.05, .5), (-.4, .35), (-.5, 0), (-.4, -.35)], True)] + [([(.12, v), (.6, v - .12)], False) for v in (-.24, .06, .36)] + [([(.36, -.5), (.42, 0), (.36, .5)], False)],
             'warn': [([(-.6, -.45), (.6, -.45), (0, .6)], True), ([(-.27, -.26), (.27, -.26), (0, .22)], True)],
             'fan': [([(0, 0), (.3, .5), (-.1, .55)], True), ([(0, 0), (.3, -.5), (.55, -.1)], True), ([(0, 0), (-.55, .1), (-.4, -.35)], True)]}[kind]
    quads = []
    for pts, closed in lines:
        pts = [np.array(p) * size for p in pts]
        for a, b in zip(pts, pts[1:] + pts[:1] if closed else pts[1:]):
            d = (b - a) / np.linalg.norm(b - a) * w * size / 2
            n = np.array([-d[1], d[0]])
            quads.append([(y - p[0], z + p[1], x) for p in (a - d - n, b + d - n, b + d + n, a - d + n)])
    return strip('Sign', quads, material)


def switches(m):
    black, trim, dial = m['Plastic'], m['Trim'], m['Dial']
    out = []
    x = FRONT + 0.010
    for y0, y1, marks in ((0.512, 0.566, ('', 'lamp', 'fog', '')), (0.150, 0.204, ('heat', 'warn', 'fan', ''))):
        out.append(loft('SwitchWell', [(x, rounded_rect(y0, y1, 0.806, 0.938, 0.005, 3)), (x + 0.010, rounded_rect(y0 + 0.002, y1 - 0.002, 0.808, 0.936, 0.004, 3))],
                        black, cap=False, inward=True))
        out.append(strip('SwitchBack', [[(y, z, x + 0.0098) for y, z in rounded_rect(y0, y1, 0.806, 0.938, 0.005, 3)]], trim))
        for i, s in enumerate(marks):
            z = 0.921 - i * 0.0325
            hot = s == 'warn'
            out.append(plate('SwitchFrame', y0 + 0.004, y1 - 0.004, z - 0.0145, z + 0.0145, 0.003, x + 0.003, black, 0.007))
            if s:
                out.append(plate('Switch', y0 + 0.010, y1 - 0.010, z - 0.0085, z + 0.0085, 0.002, x - 0.002, m['Red'] if hot else black, 0.006))
                out.append(sign(s, (y0 + y1) / 2, z, x - 0.0024, 0.0112, dial))
                out.append(strip('SwitchLamp', [[(y0 + 0.0135 - u * 0.0016, z + v * 0.0040 - 0.0020, x - 0.0023) for u, v in ((0, 0), (1, 0), (1, 1), (0, 1))]], m['LensAmber' if s != 'lamp' else 'LensGreen']))
    return out


def radio(m):
    """Radio above the heater levers."""
    black, trim, dial, red = m['Plastic'], m['Trim'], m['Dial'], m['DialRed']
    x, y0, y1 = FRONT + 0.012, -0.052, 0.140
    mid = (y0 + y1) / 2
    out = [loft('RadioWell', [(x - 0.003, rounded_rect(y0, y1, 0.806, 0.938, 0.005, 3)), (x + 0.010, rounded_rect(y0 + 0.001, y1 - 0.001, 0.807, 0.937, 0.005, 3))], black, inward=True),
           strip('RadioBack', [[(y, z, x + 0.0098) for y, z in rounded_rect(y0, y1, 0.806, 0.938, 0.005, 3)]], trim),
           plate('Radio', y0 + 0.004, y1 - 0.004, 0.878, 0.934, 0.003, x, trim, 0.010),
           strip('RadioScale', [[(y, z, x - 0.0004) for y, z in rounded_rect(mid - 0.052, mid + 0.052, 0.909, 0.927, 0.002, 3)]], m['Screen']),
           plate('Cassette', mid - 0.052, mid + 0.052, 0.885, 0.900, 0.002, x - 0.0015, black, 0.003)]
    out += [label('88  92  96  100  104  108', mid, 0.9225, x - 0.0008, 0.0050, dial), label('6   7   8   10   12   16', mid, 0.9135, x - 0.0008, 0.0050, dial),
            strip('Pointer', [[(mid + 0.0145, 0.910, x - .001), (mid + 0.0155, 0.910, x - .001), (mid + 0.0155, 0.926, x - .001), (mid + 0.0145, 0.926, x - .001)]], red)]
    for y in (y0 + 0.021, y1 - 0.021):
        out.append(revolve('RadioKnob', [(0.0115, 0.0), (0.0110, -0.012), (0.0095, -0.0140), (0.0, -0.0140)], black, 28, (deep(0.906, x), y, 0.906), 'x'))
        out.append(revolve('KnobRing', [(0.0128, 0.0), (0.0128, -0.0025), (0.0114, -0.0030)], m['Chrome'], 28, (deep(0.906, x), y, 0.906), 'x'))
    out.append(plate('Heater', y0 + 0.004, y1 - 0.004, 0.810, 0.872, 0.003, x, black, 0.010))
    knob = (y1 - 0.025, 0.848)
    out.append(revolve('FanKnob', [(0.0135, 0.0), (0.0125, -0.013), (0.0110, -0.0145), (0.0, -0.0145)], trim, 28, (deep(knob[1], x), *knob), 'x'))
    q = []
    for i in range(4):
        a = math.radians(-60 + 40 * i)
        y, z = knob[0] - 0.0175 * math.sin(a), knob[1] + 0.0175 * math.cos(a)
        q.append([(y - .0012, z - .0012, x - .0004), (y + .0012, z - .0012, x - .0004), (y + .0012, z + .0012, x - .0004), (y - .0012, z + .0012, x - .0004)])
    out.append(strip('FanMarks', q, dial))
    for z, y in ((0.857, mid - 0.040), (0.840, mid - 0.055), (0.823, mid - 0.020)):
        out.append(strip('HeaterSlot', [[(y0 + 0.012, z - .0016, x - .0004), (mid + 0.028, z - .0016, x - .0004), (mid + 0.028, z + .0016, x - .0004), (y0 + 0.012, z + .0016, x - .0004)]], trim))
        out.append(plate('HeaterKnob', y - 0.010, y + 0.010, z - 0.0045, z + 0.0045, 0.002, x - 0.016, black, 0.016))
        out.append(strip('HeaterMark', [[(y - .0005, z - .003, x - .0164), (y + .0005, z - .003, x - .0164), (y + .0005, z + .003, x - .0164), (y - .0005, z + .003, x - .0164)]], dial))
    out += [strip('Cold', [[(y0 + .006, .846, x - .0004), (y0 + .010, .846, x - .0004), (y0 + .010, .851, x - .0004), (y0 + .006, .851, x - .0004)]], red)]
    return out


def vent(m, y, z, x, w=0.100, h=0.074):
    """Side vent: frame, cross blades and a knurled wheel."""
    black, trim = m['Plastic'], m['Trim']
    a = rounded_rect(y - w / 2, y + w / 2, z - h / 2, z + h / 2, 0.004, 3)
    b = rounded_rect(y - w / 2 + 0.005, y + w / 2 - 0.005, z - h / 2 + 0.005, z + h / 2 - 0.005, 0.003, 3)
    c = rounded_rect(y - w / 2 + 0.006, y + w / 2 - 0.006, z - h / 2 + 0.006, z + h / 2 - 0.006, 0.003, 3)
    out = [loft('VentFrame', [(x + 0.012, a), (x - 0.003, a), (x - 0.004, b)], black), loft('VentWell', [(x - 0.004, b), (x + 0.022, c)], black, inward=True),
           strip('VentBack', [[(p, q, x + 0.021) for p, q in b]], m['Rubber'])]
    for i in range(4):
        zz = z - h / 2 + 0.015 + i * (h - 0.030) / 3
        out.append(box('VentBlade', (deep(zz, x + 0.006), y, zz), (0.014, w - 0.012, 0.0034), black, 0.0010, (0, 0.2, 0), 1))
    for i in range(5):
        yy = y - w / 2 + 0.018 + i * (w - 0.036) / 4
        out.append(box('VentBlade', (deep(z, x + 0.016), yy, z), (0.008, 0.0028, h - 0.014), black, 0, (0, 0, 0)))
    out.append(box('VentTab', (deep(z, x - 0.003), y, z), (0.012, 0.012, 0.008), black, 0.002))
    side = -1 if y > 0 else 1                    # knurled wheel at the inner edge
    for i in range(9):
        out.append(box('VentWheel', (deep(z, x - 0.005 + 0.0006 * (i - 4) ** 2 / 2), y + side * (w / 2 + 0.006), z - 0.016 + 0.004 * i), (0.008, 0.007, 0.0026), black, 0.0006, (0, 0, 0), 1))
    return out


def dashboard(m):
    black, soft, trim = m['Plastic'], m['Interior'], m['Trim']
    # body: reaches the glass in front and the pillars at both ends, curved like the windscreen
    outline = [(0.846, 0.926), (0.820, 0.944), (0.760, 0.956), (0.660, 0.958), (0.580, 0.950), (0.548, 0.934), (0.530, 0.905), (0.518, 0.850),
               (0.505, 0.800), (0.500, 0.778), (0.510, 0.764), (0.560, 0.752), (0.600, 0.735), (0.640, 0.700), (0.846, 0.700)]
    line = []
    for (x0, z0), (x1, z1) in zip(outline, outline[1:]):
        n = max(1, round(math.hypot(x1 - x0, z1 - z0) / 0.045))
        line += [(x0 + (x1 - x0) * i / n, z0 + (z1 - z0) * i / n) for i in range(n)]
    line.append(outline[-1])
    ys = [-1, -0.985, -0.94, -0.82, -0.65, -0.44, -0.21, 0, 0.21, 0.44, 0.65, 0.82, 0.94, 0.985, 1]
    verts = []
    for s in ys:
        for x, z in line:                       # narrower on top in front, where the pillars stand
            t = min(1, max(0, (z - 0.89) / 0.05)) * min(1, max(0, (x - 0.52) / 0.12))
            x -= 0.045 * s * s
            if -0.05 < s < 0.85 and 0.79 < z < 0.94:    # room for the instruments
                x = max(x, 0.545)
            verts.append((x, s * (0.700 - 0.028 * t), z))
    n = len(line)
    faces = [(i * n + k, i * n + k + 1, (i + 1) * n + k + 1, (i + 1) * n + k) for i in range(len(ys) - 1) for k in range(n - 1)]
    body = add_object('Dashboard', verts, faces, soft, sharp_angle=50)
    if max(body.data.polygons, key=lambda p: p.center.z).normal.z < 0:
        body.data.flip_normals()
    out = [body]
    for e in (0, len(ys) - 1):                  # closed ends
        out.append(add_object('DashEnd', verts[e * n:(e + 1) * n], [tuple(range(n))], soft, smooth=False))
        if out[-1].data.polygons[0].normal.y * (1 if e else -1) < 0:
            out[-1].data.flip_normals()
    # demister slots along the glass
    for y0, y1 in ((-0.52, -0.34), (-0.29, -0.11), (0.11, 0.29), (0.34, 0.52)):
        y = (y0 + y1) / 2
        out.append(box('Demister', (0.752 - 0.045 * (y / 0.705) ** 2, y, 0.9572), (0.010, y1 - y0, 0.003), m['Rubber'], 0.001, (0, 0.03, -y * 0.17), 1))
    # hooded instrument panel, one piece from the light switch to the radio
    y0, y1, z0, z1 = -0.072, 0.586, 0.782, 0.956
    hood = [(FRONT + 0.120, rounded_rect(y0 - 0.020, y1 + 0.020, z0 - 0.022, z1 + 0.003, 0.034)),
            (FRONT + 0.050, rounded_rect(y0 - 0.010, y1 + 0.010, z0 - 0.010, z1 + 0.004, 0.030)),
            (FRONT + 0.006, rounded_rect(y0, y1, z0, z1, 0.026)), (FRONT, rounded_rect(y0 + 0.004, y1 - 0.004, z0 + 0.004, z1 - 0.004, 0.023)),
            (FRONT + 0.002, rounded_rect(y0 + 0.009, y1 - 0.009, z0 + 0.010, z1 - 0.010, 0.019))]
    out.append(loft('Hood', hood, soft, sharp=60, brow=BROW))
    inner = [(FRONT + 0.002, rounded_rect(y0 + 0.009, y1 - 0.009, z0 + 0.010, z1 - 0.010, 0.019)),
             (FRONT + 0.012, rounded_rect(y0 + 0.012, y1 - 0.012, z0 + 0.013, z1 - 0.012, 0.016))]
    out.append(loft('HoodInside', inner, black, inward=True, brow=BROW))
    # bars between the fields
    x = FRONT + 0.011
    cuts = [(y0 + 0.010, -0.052), (0.140, 0.150), (0.204, 0.212), (0.502, 0.512), (0.566, y1 - 0.010)]
    for a, b in cuts:
        out.append(plate('Bar', a, b, z0 + 0.012, z1 - 0.011, 0.001, x - 0.001, black, 0.010, 0.0006))
    for a, b in ((z0 + 0.010, 0.806), (0.938, z1 - 0.009)):
        out.append(plate('Bar', y0 + 0.010, y1 - 0.010, a, b, 0.001, x, black, 0.010, 0.0006))
    out += cluster(m) + switches(m) + radio(m)
    # passenger side: lid, lock, bright line, open shelf below
    out.append(box('GloveLid', (0.506, -0.350, 0.852), (0.016, 0.440, 0.112), soft, 0.007, (0, 0.13, -0.06)))
    lid = [(0.4985 + 0.13 * (z - 0.852) + 0.06 * (y + 0.350) * -1, y, z) for y, z in rounded_rect(-0.574, -0.126, 0.792, 0.912, 0.008)]
    out.append(sweep('GloveJoint', [(x + 0.004, y, z) for x, y, z in lid], round_profile(0.006, 0.003, 0.001, 1), m['Rubber'], (1, 0, 0), closed=True))
    out.append(box('GloveRecess', (0.4965, -0.350, 0.822), (0.006, 0.060, 0.026), trim, 0.003, (0, 0.13, -0.06)))
    out.append(revolve('GloveLock', [(0.0085, 0.0), (0.0080, -0.005), (0.0, -0.0055)], m['Chrome'], 20, (0.4925, -0.350, 0.822), 'x'))
    out.append(box('Shelf', (0.600, -0.300, 0.690), (0.200, 0.760, 0.014), black, 0.005))
    out.append(box('ShelfLip', (0.505, -0.300, 0.702), (0.012, 0.760, 0.034), soft, 0.005))
    out.append(box('KneePanel', (0.560, 0.365, 0.716), (0.050, 0.560, 0.090), soft, 0.012, (0, 0.55, 0)))
    for y in (0.642, -0.632):
        out += vent(m, y, 0.822, 0.452)
    for s in (1, -1):                           # footwell sides
        out.append(box('KickPanel', (0.7060, s * 0.715, 0.470), (0.188, 0.012, 0.400), soft, 0.002))
    # centre console with three small gauges
    out.append(box('Console', (0.560, 0.0, 0.600), (0.170, 0.200, 0.250), soft, 0.012, (0, 0.18, 0)))
    turn = Matrix.Translation((0.468, 0, 0.640)) @ Matrix.Rotation(0.30, 4, 'Y')
    parts = [box('GaugePanel', (0, 0, 0), (0.008, 0.180, 0.066), m['PlateSilver'], 0.003)]
    for y, s, v in ((0.056, 'OIL', -20), (0.0, 'VOLT', 10), (-0.056, 'BAR', -5)):
        parts.append(revolve('GaugeRing', [(0.0255, 0.0), (0.0255, -0.0080), (0.0235, -0.0085), (0.0228, -0.0050)], black, 32, (0, y, 0), 'x'))
        parts.append(revolve('GaugeFace', [(0.0232, -0.0050), (0.0, -0.0050)], trim, 32, (0, y, 0), 'x'))
        parts.append(text('Text', s, (-0.0054, y, -0.009), 0.0068, m['Dial'], BACK_FACE, 0.0, SANS, None, 0.0, 2))
        for a in range(-60, 61, 30):
            parts.append(box('GaugeTick', (-0.0053, y - 0.018 * math.sin(math.radians(a)), 0.018 * math.cos(math.radians(a))), (0.0004, 0.0010, 0.0050), m['Dial'], 0, (math.radians(a), 0, 0)))
        parts.append(box('GaugeNeedle', (-0.0060, y - 0.007 * math.sin(math.radians(v)), 0.007 * math.cos(math.radians(v))), (0.0005, 0.0012, 0.0170), m['Dial'], 0, (math.radians(v), 0, 0)))
    for p in parts:
        p.data.transform(turn @ p.matrix_basis)
        p.matrix_basis = Matrix()
    return out + parts


def wheel_field(x, y, z):
    """Foam body: wide block whose four corners run out into the rim, dished towards the column. x to the front, middle of the rim at 0."""
    a, r = np.abs(y), np.hypot(y, z)

    def bar(p, q, w0, w1):                               # tapered arm, width at both ends
        d = np.array(q) - p
        t = np.clip(((a - p[0]) * d[0] + (z - p[1]) * d[1]) / (d @ d), 0, 1)
        return np.hypot(a - p[0] - t * d[0], z - p[1] - t * d[1]) - (w0 + (w1 - w0) * t * t)
    block = np.hypot(np.maximum(a - .078, 0), np.maximum(np.abs(z + .002) - .034, 0)) - .026
    f = smin(block, bar((.078, .030), (.184, .046), .025, .022), .020)
    f = smin(f, bar((.080, -.036), (.150, -.112), .025, .023), .022)
    f = smin(f, np.abs(r - .1865) - .009, .034)          # flares where it meets the rim
    f = np.maximum(f, r - .1885)
    t = np.clip((r - .06) / .115, 0, 1)
    middle = -.004 + .006 * t * t * (3 - 2 * t)
    half = .0135 - .0035 * t
    e = .0085
    return np.hypot(np.maximum(f + e, 0), np.maximum(np.abs(x - middle) - half + e, 0)) + np.minimum(np.maximum(f + e, np.abs(x - middle) - half + e), 0) - e


def steering_wheel(m):
    """Foam wheel with a wide padded block, four round horn buttons on its corners."""
    soft, black = m['WheelFoam'], m['Plastic']
    # rim with the shallow groove towards the driver
    rim = []
    for i in range(25):
        a = 2 * math.pi * i / 24
        d = 0.0014 * math.exp(-((math.degrees(a) - 215) / 9) ** 2) + 0.0014 * math.exp(-((math.degrees(a) - 145) / 9) ** 2)
        rim.append((0.1865 + (0.0145 - d) * math.cos(a), (0.0160 - d) * math.sin(a)))
    out = [revolve('SteeringRim', rim, soft, 96, (0, 0, 0), 'x'),
           mould('SteeringCross', wheel_field, (-.020, -.192, -.192), (.016, .192, .192), 0.0036, soft)]
    # sunk joint and raised plate across the block
    out.append(box('SteeringJoint', (-0.0168, 0, -0.002), (0.0024, 0.1290, 0.0500), m['Trim'], 0.0008, (0, 0, 0), 1))
    out.append(box('SteeringPad', (-0.0165, 0, -0.002), (0.0052, 0.1262, 0.0472), soft, 0.0016))
    out.append(text('Gti', 'GTI', (-0.0191, -0.022, -0.002), 0.017, m['BadgeWheel'], BACK_FACE, 0.0005, 'rockb.ttf', 0.027))
    for sy in (1, -1):
        for sz in (1, -1):
            c = (0, sy * 0.081, sz * 0.030)
            out.append(revolve('HornRing', [(0.0232, -0.008), (0.0232, -0.0160), (0.0212, -0.0175), (0.0205, -0.0150)], soft, 36, c, 'x'))
            out.append(revolve('HornButton', [(0.0205, -0.0130), (0.0205, -0.0190), (0.0190, -0.0208), (0.0120, -0.0200), (0.0, -0.0194)], m['Trim'], 36, c, 'x'))
    out.append(revolve('Column', [(0.032, 0.004), (0.032, 0.090), (0.044, 0.100), (0.044, 0.200)], black, 28, (0, 0, 0), 'x'))
    for sy in (1, -1):
        out.append(sweep('Stalk', [(0.075, sy * 0.030, 0.0), (0.054, sy * 0.120, 0.016), (0.042, sy * 0.196, 0.030)], round_profile(0.013, 0.011, 0.004, 2), black, (1, 0, 0)))
        out.append(box('StalkEnd', (0.036, sy * 0.222, 0.035), (0.012, 0.056, 0.022), black, 0.004, (sy * 0.18, 0, 0)))
        if sy < 0:
            out.append(sign('heat', -0.222, 0.035, 0.0296, 0.0085, m['Dial']))
        for k in ((-1, 1) if sy > 0 else ()):
            verts = [(0.0296, 0.222 - (u + k * 0.009), 0.035 + v) for u, v in ((-k * .003, -.0024), (-k * .003, .0024), (k * .003, 0))]
            out.append(add_object('StalkSign', verts, [(0, 1, 2)], m['Dial'], smooth=False))
            if out[-1].data.polygons[0].normal.x > 0:
                out[-1].data.flip_normals()
    turn = Matrix.Translation(WHEEL) @ Matrix.Rotation(math.radians(WHEEL_LEAN), 4, 'Y')
    for obj in out:
        obj.data.transform(turn @ obj.matrix_basis)
        obj.matrix_basis = Matrix()
    return out


def pedals(m):
    """Rubber pads with ribs on dark arms, close above the floor."""
    out = []
    for y, w, h, z in ((0.470, 0.062, 0.056, 0.445), (0.375, 0.062, 0.056, 0.445), (0.265, 0.042, 0.120, 0.425)):
        lean = Matrix.Translation((0.690, y, z)) @ Matrix.Rotation(0.55, 4, 'Y')
        parts = [box('Pedal', (0.002, 0, 0), (0.010, w, h), m['PlateSilver'], 0.003), box('PedalPad', (-0.003, 0, 0), (0.006, w - 0.014, h - 0.014), m['Rubber'], 0.002)]
        for i in range(int(h / 0.012)):
            parts.append(box('PedalRib', (-0.0068, 0, -h / 2 + 0.010 + i * 0.012), (0.004, w - 0.018, 0.005), m['Rubber'], 0.0012, (0, 0, 0), 1))
        for p in parts:
            p.data.transform(lean @ p.matrix_basis)
            p.matrix_basis = Matrix()
        out += parts
        out.append(sweep('PedalArm', [(0.700, y, z), (0.745, y, 0.560), (0.755, y, 0.720)], round_profile(0.010, 0.010, 0.003, 1), m['PlateSilver'], (0, 1, 0)))
    return out


def mirror(m):
    out = [box('MirrorInside', (0, 0, 0), (0.024, 0.230, 0.064), m['Plastic'], 0.010), box('MirrorInsideGlass', (-0.0122, 0, 0), (0.0016, 0.214, 0.050), m['Mirror'], 0.0004, (0, 0, 0), 1)]
    turn = Matrix.Translation((0.330, 0, 1.262)) @ Matrix.Rotation(-0.30, 4, 'Z') @ Matrix.Rotation(0.12, 4, 'Y')
    for p in out:
        p.data.transform(turn @ p.matrix_basis)
        p.matrix_basis = Matrix()
    out.append(sweep('MirrorStem', [(0.336, 0, 1.265), (0.360, 0, 1.335)], round_profile(0.012, 0.012, 0.004, 2), m['Plastic'], (0, 1, 0)))
    return out


def build(m):
    return dashboard(m) + steering_wheel(m) + pedals(m) + mirror(m)
