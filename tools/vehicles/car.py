"""Body of a small car: a smooth loft with wheel arches. Windows, lamps and panel gaps are cut out of
that surface, so they sit flush. All sizes come from the "body" entry in vehicles.json."""
import numpy as np
from scipy.interpolate import PchipInterpolator

from mesh import Model, spline
from parts import outline, plate, split, steering_wheel

PER = 5             # samples in every part of the cross section
STATION = 2.5       # distance between cross sections
GAP = .9            # width of the gaps around doors, bonnet and tailgate

X = lambda p: p[:, 0]
AY = lambda p: np.abs(p[:, 1])
Z = lambda p: p[:, 2]


def band(value, low, high):
    """Side functions for low <= value <= high. Bounds are numbers or functions of the points."""
    at = lambda bound, p: bound(p) if callable(bound) else bound
    return [lambda p: value(p) - at(low, p), lambda p: at(high, p) - value(p)]


class Body:
    def __init__(self, spec):
        self.s = spec
        self.half, self.bulge = spec['length'] / 2, spec['bulge']
        curve = lambda key: PchipInterpolator(*np.array(spec[key], float).T, extrapolate=True)
        self.top, self.edge, self.belt, self.sill = (curve(k) for k in ('top', 'edge', 'belt', 'sill'))
        self.edge_width = curve('edgeWidth')
        self.plan = curve('width')
        self.surface = {}      # slot -> triangles of the outer skin

    def section(self, x):
        """Right half of the cross section, from the middle of the floor to the middle of the top."""
        w, zs, zb = float(self.plan(x)), float(self.sill(x)), float(self.belt(x))
        ze, zt = float(self.edge(x)), float(self.top(x))
        we = min(float(self.edge_width(x)), w - 7)
        rise = ze - zb
        points = [(0, zs), (w - 16, zs), (w - 4, zs + 5), (w - .5, zs + 17), (w, zs + 24),
                  (w, (zs + zb) / 2 + 6), (w - 1.2, zb - 9), (w - 3, zb - 2), (w - 6.5, zb + 1.5),
                  ((w - 6.5 + we) / 2 + 1, zb + 1.5 + (rise - 1.5) / 2), (we, ze),
                  (we - 6, ze + (zt - ze) * .55), (we * .55, zt - (zt - ze) * .12), (0, zt)]
        p = spline(points, PER)
        arch = self.arch(x)
        if arch > 0:
            out = p[:, 0] > self.s['wellWidth']
            p[out, 1] = np.maximum(p[out, 1], arch)
        return p

    def arch(self, x):
        r = self.s['archRadius']
        for wheel in self.s['wheelX']:
            if abs(x - wheel) < r:
                return self.s['archCentre'] + np.sqrt(r * r - (x - wheel) ** 2)
        return 0

    def side(self, x, z):
        """Half width of the side surface at height z."""
        p = self.section(x)[2 * PER:10 * PER + 1]
        order = np.argsort(p[:, 1], kind='stable')
        return float(np.interp(z, p[order, 1], p[order, 0]))

    def roof(self, x, y):
        """Height of the top surface at distance y from the middle."""
        p = self.section(x)[10 * PER:]
        order = np.argsort(p[:, 0], kind='stable')
        return float(np.interp(abs(y), p[order, 0], p[order, 1]))

    def shell(self):
        """The closed outer skin, split into paint and the unpainted lower part."""
        end = self.half - self.bulge
        xs = list(np.arange(-end, end, STATION)) + [end]
        xs += list(np.arange(-end, -end + 40, 1.)) + list(np.arange(end - 20, end, 1.))
        r = self.s['archRadius']
        for wheel in self.s['wheelX']:
            xs += list(wheel + r * np.cos(np.linspace(0, np.pi, 45)))
        xs = np.unique(np.round(xs, 2))
        half = np.array([[(x, y, z) for y, z in self.section(x)] for x in xs])
        skin = Model()
        for sign in (1, -1):
            h = half * [1, sign, 1]
            cut = self.s['claddingTo'] * PER
            for a, b, slot in ((0, cut, 'Plastic'), (cut, h.shape[1] - 1, 'Paint')):
                skin.grid(slot, h[:, a:b + 1], flip=sign > 0)
        # both ends bulge out a little
        for out in (1, -1):
            p = self.section(out * end)
            ring = np.array([(out * end, y, z) for y, z in p] + [(out * end, -y, z) for y, z in p[::-1]])
            middle = ring.mean(0)
            rings = []
            for k in np.linspace(1, 0, 9):
                step = middle + (ring - middle) * k
                step[:, 0] = out * (end + self.bulge * (1 - k ** 4))
                rings.append(np.vstack([step, step[:1]]))
            skin.grid('Paint', np.array(rings), lambda c, o=out: np.tile([o, 0, 0], (len(c), 1)))
        self.surface = {slot: np.array(t) for slot, t in skin.tris.items()}

    def panel(self, slot, sides, of=('Paint',)):
        """Give the part of the skin inside all side functions another material."""
        found = []
        for source in of:
            if source in self.surface:
                inside, self.surface[source] = split(self.surface[source], sides)
                found += list(inside)
        if found:
            old = self.surface.get(slot, np.empty((0, 3, 3)))
            self.surface[slot] = np.concatenate([old, np.array(found)])

    def pane(self, corners):
        """Side functions of a window: rear bottom, rear top, front top, front bottom as (x, z).
        A height like "belt 3" follows that body curve."""
        def height(value, x):
            if isinstance(value, str):
                name, offset = value.split()
                return float(getattr(self, name)(x)) + float(offset)
            return value

        def follow(a, b):
            def at(p):
                t = np.clip((X(p) - a[0]) / (b[0] - a[0]), 0, 1)
                if isinstance(a[1], str):
                    name, o0 = a[1].split()
                    o1 = b[1].split()[1]
                    return getattr(self, name)(X(p)) + float(o0) + (float(o1) - float(o0)) * t
                return a[1] + (b[1] - a[1]) * t
            return at

        def edge(low, high):
            z0, z1 = height(low[1], low[0]), height(high[1], high[0])
            return lambda p: low[0] + (high[0] - low[0]) * (Z(p) - z0) / (z1 - z0)

        rb, rt, ft, fb = corners
        return (band(Z, follow(rb, fb), follow(rt, ft)) + band(X, edge(rb, rt), edge(fb, ft))
                + [lambda p: AY(p) - 40])

    def cut(self, spec):
        """Cut windows, lamps, vents and gaps into the skin."""
        half = self.half
        belt = lambda offset: (lambda p: self.belt(X(p)) + offset)
        painted = ('Paint', 'Plastic')

        self.panel('Trim', self.pane(spec['windowFrame']))
        for corners in spec['windows']:
            self.panel('Glass', self.pane(corners), of=('Trim',))

        x0, x1, w0, w1 = spec['windscreen']
        width = lambda p: w0 + (w1 - w0) * np.clip((X(p) - x0) / (x1 - x0), 0, 1)
        for margin, slot, of in ((2.5, 'Trim', ('Paint',)), (0, 'Glass', ('Trim',))):
            self.panel(slot, band(X, x0 - margin, x1 + margin) + [lambda p: width(p) + margin - AY(p),
                       lambda p: Z(p) - self.belt(X(p)) - 2], of=of)
        z0, z1, w0, w1 = spec['rearWindow']
        width = lambda p: w0 + (w1 - w0) * np.clip((Z(p) - z0) / (z1 - z0), 0, 1)
        for margin, slot, of in ((2.5, 'Trim', ('Paint',)), (0, 'Glass', ('Trim',))):
            self.panel(slot, band(Z, z0 - margin, z1 + margin) + [lambda p: width(p) + margin - AY(p),
                       lambda p: -half / 2 - X(p)], of=of)

        for lamp in spec['lamps']:
            end, points = lamp['end'], np.array(lamp['outline'], float)
            near = [lambda p, e=end: e * X(p) - (half - 28)]
            middle = points.mean(0)
            rim = middle + (points - middle) * (1 + 3 / np.linalg.norm(points - middle, axis=1))[:, None]
            self.panel(lamp['rim'], outline(AY, Z, rim) + near, of=painted)
            self.panel(lamp['slot'], outline(AY, Z, points) + near, of=(lamp['rim'],))

        for slot, end, y, low, high in spec['vents']:
            self.panel(slot, band(Z, low, high) + [lambda p: y - AY(p), lambda p, e=end: e * X(p) - (half - 30)],
                       of=painted)

        g = GAP / 2
        for x in spec['doorGaps']:
            low = max(float(self.sill(x)) + 17, float(self.arch(x)) + 3)
            self.panel('Liner', band(X, x - g, x + g) + band(Z, low, belt(-.5)) + [lambda p: AY(p) - 40])
        x0, x1, inset = spec['bonnet']
        line = lambda p: self.edge_width(X(p)) - inset
        above = [lambda p: Z(p) - self.belt(X(p))]
        self.panel('Liner', band(AY, lambda p: line(p) - g, lambda p: line(p) + g) + band(X, x0, x1) + above)
        self.panel('Liner', band(X, x1 - GAP, x1) + [lambda p: line(p) - AY(p)] + above)
        y, low, xtop = spec['tailgate']
        rear = [lambda p: xtop - X(p)]
        self.panel('Liner', band(AY, y - g, y + g) + [lambda p: Z(p) - low] + rear)
        self.panel('Liner', band(Z, low, low + GAP) + [lambda p: y - AY(p), lambda p: -half / 2 - X(p)])
        self.panel('Liner', band(X, xtop - GAP, xtop) + [lambda p: y - AY(p)] + above)

    def place(self, model):
        """Add the skin, its inner lining and the lamp housings."""
        for slot, t in self.surface.items():
            if not len(t):
                continue
            model.add(slot, t)
            if slot == 'Lens':
                for end in (1, -1):
                    lens = t[end * t[:, :, 0].mean(1) > 0]
                    if len(lens):
                        back = lens - [end * 4.5, 0, 0]
                        model.add('Chrome', back)
                        walls = rim_walls(lens, back)
                        model.add('Chrome', walls)
                        model.add('Chrome', walls[:, ::-1])
                        model.add('Interior', (lens - [end * 5, 0, 0])[:, ::-1])
            elif slot != 'Glass':
                # the inside of the skin, 4 mm further in: at the same place it would shine through the paint
                n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
                model.add('Interior', (t - .4 * (n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9))[:, None])[:, ::-1])


def rim_walls(front, back):
    """Join the border of a surface with its copy behind."""
    edges = {}
    for i, tri in enumerate(front):
        for a, b in ((0, 1), (1, 2), (2, 0)):
            key = tuple(sorted((tuple(np.round(tri[a], 1)), tuple(np.round(tri[b], 1)))))
            edges[key] = None if key in edges else (i, a, b)
    walls = []
    for found in edges.values():
        if found:
            i, a, b = found
            walls += [(front[i, a], front[i, b], back[i, b]), (front[i, a], back[i, b], back[i, a])]
    return np.array(walls)


def cabin(m, spec):
    """A simple dark interior, seen through the glass."""
    c = spec['cabin']
    front, rear, dash, width = c['frontSeat'], c['rearSeat'], c['dash'], c['width']
    m.box('Liner', ((dash + rear) / 2, 0, 37), (dash - rear + 30, width, 5), .1)
    for y in (-width / 4, width / 4):
        m.box('Cloth', (front, y, 54), (48, 46, 15), .35)
        m.box('Cloth', (front - 27, y, 86), (15, 46, 62), .35, rotate=(0, 14, 0))
        m.box('Cloth', (front - 36, y, 123), (11, 24, 17), .5, rotate=(0, 10, 0))
    m.box('Cloth', (rear, 0, 56), (46, width - 8, 16), .25)
    m.box('Cloth', (rear - 25, 0, 82), (14, width - 8, 48), .25, rotate=(0, 14, 0))
    m.box('Liner', (rear - 42, 0, 88), (26, width - 6, 4), .15)
    m.box('Cloth', (dash, 0, 84), (30, width + 6, 17), .35)
    m.box('Liner', (dash - 16, -width / 4, 93), (12, 30, 9), .5)
    steering_wheel(m, 'Liner', (dash - 27, -width / 4, 89), 17, 22, (dash - 8, -width / 4, 80))


def build(spec):
    body, m = Body(spec), Model()
    body.shell()
    body.cut(spec)
    body.place(m)
    interior = Model()
    cabin(interior, spec)
    d, half = spec, spec['length'] / 2

    for x in d['handles']:
        z = float(body.belt(x)) - 10
        for sign in (1, -1):
            m.box(d['handleSlot'], (x, sign * (body.side(x, z) + .7), z), (13, 2.2, 3), .5, n=6)
    for a, b in d.get('rubStrip', []):
        path = np.array([(x, body.side(x, 58), 58) for x in np.linspace(a, b, 40)])
        m.tube('Plastic', path, 2.4, 8)
        m.tube('Plastic', path * [1, -1, 1], 2.4, 8)

    # wheel arch edges and dark wells
    r = d['archRadius']
    for wheel in d['wheelX']:
        path = []
        for a in np.linspace(0, np.pi, 40):
            x, z = wheel + r * np.cos(a), d['archCentre'] + r * np.sin(a)
            z = max(z, float(body.sill(x)) + 4)
            path.append((x, body.side(x, z + 1.5) - .6, z))
        path = np.array(path)
        m.tube(d['archSlot'], path, d['archTrim'], 8)
        m.tube(d['archSlot'], path * [1, -1, 1], d['archTrim'], 8)
        for sign in (1, -1):
            m.box('Liner', (wheel, sign * (d['wellWidth'] - 2), d['archCentre'] + 6), (2 * r - 6, 3, r + 4), .3, n=6)

    mx, mz = d['mirror']
    def mirror(side):
        y = body.side(mx, mz - 4)
        side.tube('Plastic', [(mx, y - 3, mz - 6), (mx - 2, y + 7, mz - 1)], 2.2)
        side.box(d['mirrorSlot'], (mx - 3, y + 13, mz + 1), (10, 19, 13), .55, rotate=(12, 0, 0))
        side.box('Chrome', (mx - 7.6, y + 13.3, mz + 1), (2, 15, 9.5), .45, rotate=(12, 0, 0), n=6)
    m.mirrored(mirror)

    # parts are mirrored when they are off the middle
    for slot, (x, y, z), size, round_ in d['parts']:
        for side in ((1, -1) if y else (1,)):
            m.box(slot, (x, side * y, z), size, round_)
    plate(m, d['plate'], (half, 0, d['plateHeight'][0]), 1)
    plate(m, d['plate'], (-half - .1, 0, d['plateHeight'][1]), -1)

    # wipers, antenna, exhaust
    base = d['windscreen'][1]
    for y0, y1 in ((-52, -6), (4, 48)):
        path = [(x, y, body.roof(x, y) + 1.6) for x, y in zip(np.linspace(base - 3, base - 11, 14), np.linspace(y0, y1, 14))]
        m.tube('Trim', path, .9, 6)
    ax = d['antenna']
    m.tube('Plastic', [(ax, 0, body.roof(ax, 0)), (ax - 16, 0, body.roof(ax, 0) + 15)], .7, 6)
    low = float(body.sill(-half + 20))
    m.tube('Chrome', [(-half + 22, 38, low - 1), (-half - 1, 38, low - 1)], 3.4, 16)
    m.tube('Liner', [(-half - 1.1, 38, low - 1), (-half - 1.4, 38, low - 1)], 2.6, 16)
    return m, interior
