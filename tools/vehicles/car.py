"""Body of a five door hatchback: a smooth loft with wheel arches, plus glass, lights and trim
laid onto its surface. All sizes come from the "body" entry in vehicles.json."""
import numpy as np
from scipy.interpolate import PchipInterpolator

from mesh import Model, spline

PER = 7             # samples in every part of the cross section
STATION = 1.5       # distance between cross sections


class Body:
    def __init__(self, spec):
        self.s = spec
        half = spec['length'] / 2
        curve = lambda key: PchipInterpolator(*np.array(spec[key], float).T, extrapolate=True)
        self.top, self.edge, self.belt, self.sill = (curve(k) for k in ('top', 'edge', 'belt', 'sill'))
        self.edge_width = curve('edgeWidth')
        self.plan = curve('width')
        self.front, self.rear = half, -half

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

    def shell(self, model):
        s = self.s
        xs = list(np.arange(self.rear, self.front, STATION)) + [self.front]
        r = s['archRadius']
        for wheel in s['wheelX']:
            xs += list(wheel + r * np.cos(np.linspace(0, np.pi, 45)))
        xs = np.unique(np.round(xs, 2))
        half = np.array([[(x, y, z) for y, z in self.section(x)] for x in xs])
        # below the sill line everything is unpainted plastic
        cuts = [(0, 3 * PER, 'Plastic'), (3 * PER, half.shape[1] - 1, 'Paint')]
        for sign in (1, -1):
            h = half * [1, sign, 1]
            for a, b, slot in cuts:
                part = h[:, a:b + 1]
                model.grid(slot, part, flip=sign > 0)
        # close both ends
        for x, out in ((self.front, 1), (self.rear, -1)):
            p = self.section(x)
            ring = np.array([(x, y, z) for y, z in p] + [(x, -y, z) for y, z in p[::-1]])
            middle = ring.mean(0)
            model.fan('Paint', np.vstack([ring, ring[:1]]), middle, np.array([out, 0, 0.]))

    def side_patch(self, model, slot, outline, lift=.5, n=28):
        """Lay a four cornered piece onto the side. outline: rear bottom, rear top, front top,
        front bottom, each (x, z). Bottom and top edges follow the body curves when z is a name."""
        (rb, rt, ft, fb) = outline
        rows = np.linspace(0, 1, n // 2 + 1)
        cols = np.linspace(0, 1, n + 1)

        def height(value, x):
            if isinstance(value, str):
                curve, offset = value.split()
                return float(getattr(self, curve)(x)) + float(offset)
            return value

        def patch(sign):
            grid = []
            for v in rows:
                row = []
                for u in cols:
                    xb = rb[0] + (fb[0] - rb[0]) * u
                    xt = rt[0] + (ft[0] - rt[0]) * u
                    x = xb + (xt - xb) * v
                    low = height(rb[1], x) * (1 - u) + height(fb[1], x) * u
                    high = height(rt[1], x) * (1 - u) + height(ft[1], x) * u
                    z = low + (high - low) * v
                    row.append((x, sign * (self.side(x, z) + lift), z))
                grid.append(row)
            return np.array(grid)
        for sign in (1, -1):
            model.grid(slot, patch(sign), lambda c, s=sign: np.tile([0, s, 0], (len(c), 1)))

    def top_patch(self, model, slot, x0, x1, width0, width1, lift=.5, n=30):
        """Lay a piece onto the top surface, between x0 and x1, with a half width at each end."""
        rows = []
        for u in np.linspace(0, 1, n + 1):
            x = x0 + (x1 - x0) * u
            w = width0 + (width1 - width0) * u
            w = min(w, float(self.edge_width(x)), float(self.plan(x)) - 8)
            row = []
            for v in np.linspace(-1, 1, n + 1):
                # rounded corners
                shrink = 1 - .08 * abs(2 * u - 1) ** 8
                y = v * w * shrink
                row.append((x, y, self.roof(x, y) + lift))
            rows.append(row)
        model.grid(slot, rows, lambda c: np.tile([0, 0, 1], (len(c), 1)))

    def line(self, model, slot, xz, radius=.45, both=True):
        """A thin bar along the side surface through (x, z) points."""
        path = []
        for (x0, z0), (x1, z1) in zip(xz[:-1], xz[1:]):
            for u in np.linspace(0, 1, 16):
                x, z = x0 + (x1 - x0) * u, z0 + (z1 - z0) * u
                path.append((x, self.side(x, z) + .1, z))
        path = np.array(path)
        path = path[np.r_[True, np.linalg.norm(np.diff(path, axis=0), axis=1) > .1]]
        model.tube(slot, path, radius, 6)
        if both:
            model.tube(slot, path * [1, -1, 1], radius, 6)


def build(spec):
    body, m = Body(spec), Model()
    body.shell(m)
    d, half = spec, spec['length'] / 2

    # side windows: a black surround and the panes on top of it
    body.side_patch(m, 'Trim', d['windowFrame'], .35, 70)
    for pane in d['windows']:
        body.side_patch(m, 'Glass', pane, .7)
    # windscreen and rear window
    for x0, x1, w0, w1 in (d['windscreen'], d['rearWindow']):
        body.top_patch(m, 'Trim', x0 - 2.5, x1 + 2.5, w0 + 3, w1 + 3, .7)
        body.top_patch(m, 'Glass', x0, x1, w0, w1, 1.2)

    # lamps that follow the side surface around the corners
    for slot, outline in d.get('sidePanels', []):
        body.side_patch(m, slot, outline, .9, 24)

    # door gaps and handles
    for x in d['doorGaps']:
        body.line(m, 'Liner', [(x, float(body.sill(x)) + 18), (x, float(body.belt(x)) - 1)])
    for x in d['handles']:
        z = float(body.belt(x)) - 10
        for sign in (1, -1):
            m.box(d['handleSlot'], (x, sign * (body.side(x, z) + 1), z), (13, 2.4, 3), .5, n=6)
    if d.get('rubStrip'):
        for a, b in d['rubStrip']:
            body.line(m, 'Plastic', [(a, 58), (b, 58)], 2.6)

    # wheel arch edges and dark wells
    r = d['archRadius']
    for wheel in d['wheelX']:
        angles = np.linspace(0, np.pi, 40)
        path = []
        for a in angles:
            x, z = wheel + r * np.cos(a), d['archCentre'] + r * np.sin(a)
            z = max(z, float(body.sill(x)) + 4)
            path.append((x, body.side(x, z + 1.5) - .6, z))
        path = np.array(path)
        m.tube(d['archSlot'], path, d['archTrim'], 8)
        m.tube(d['archSlot'], path * [1, -1, 1], d['archTrim'], 8)
        for sign in (1, -1):
            m.box('Liner', (wheel, sign * (d['wellWidth'] - 2), d['archCentre'] + 6), (2 * r - 6, 3, r + 4), .3, n=6)

    # mirrors
    mx, mz = d['mirror']
    def mirror(side):
        y = body.side(mx, mz - 4)
        side.tube('Plastic', [(mx, y - 3, mz - 6), (mx - 2, y + 7, mz - 1)], 2.2)
        side.box(d['mirrorSlot'], (mx - 3, y + 13, mz + 1), (10, 19, 13), .55, rotate=(12, 0, 0))
        side.box('Chrome', (mx - 7.6, y + 13.3, mz + 1), (2, 15, 9.5), .45, rotate=(12, 0, 0), n=6)
    m.mirrored(mirror)

    # lamps, grille, bumpers, plates: boxes that stick a little out of both ends
    for part in d['parts']:
        slot, (x, y, z), size, round_ = part[:4]
        angle = part[4] if len(part) > 4 else (0, 0, 0)
        m.box(slot, (x, y, z), size, round_, rotate=angle)
        if y:
            m.box(slot, (x, -y, z), size, round_, rotate=(-angle[0], angle[1], -angle[2]))

    # wipers, antenna, exhaust
    x0, x1 = d['windscreen'][0], d['windscreen'][1]
    base = max(x0, x1)
    for y0, y1 in ((-52, -6), (4, 48)):
        path = [(x, y, body.roof(x, y) + 2) for x, y in zip(np.linspace(base - 3, base - 12, 14), np.linspace(y0, y1, 14))]
        m.tube('Trim', path, .9, 6)
    ax = d['antenna']
    m.tube('Plastic', [(ax, 0, body.roof(ax, 0)), (ax - 16, 0, body.roof(ax, 0) + 17)], .7, 6)
    m.tube('Chrome', [(-half + 22, 38, 31), (-half - 1, 38, 31)], 3.4, 16)
    m.tube('Liner', [(-half - 1.1, 38, 31), (-half - 1.4, 38, 31)], 2.6, 16)
    return m
