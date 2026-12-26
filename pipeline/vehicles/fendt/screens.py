"""Flat drawing on a sheet in space, and the two screens of the cab: dashboard and terminal. Measures on a sheet in mm."""
import math
import bpy
from mathutils import Matrix, Vector
import geo
import materials
from badges import drop_slivers

LIFT = 0.45         # mm between two layers of marks


class Sheet:
    def __init__(self, origin, right, up):
        self.o = Vector(origin)
        self.r = Vector(right).normalized()
        self.n = self.r.cross(Vector(up)).normalized()      # towards the viewer
        self.u = self.n.cross(self.r)

    def at(self, x, y, h=0.0):
        return self.o + (self.r * x + self.u * y + self.n * h) * 0.001

    def poly(self, mat, pts, h=LIFT):
        return geo.obj('mark', [self.at(x, y, h) for x, y in pts], [tuple(range(len(pts)))], mat, group='Interior', recalc=False, facing=self.n)

    def rect(self, mat, x0, x1, y0, y1, h=LIFT, r=0.0):
        if not r:
            return self.poly(mat, [(x0, y0), (x1, y0), (x1, y1), (x0, y1)], h)
        return self.poly(mat, [((x0 + x1) / 2 + a, (y0 + y1) / 2 + b) for a, b in geo.rounded(x1 - x0, y1 - y0, r, 4)], h)

    def band(self, mat, a, b, h=LIFT, closed=False):
        """Quads between two lines of points."""
        n = len(a)
        quads = [(i, (i + 1) % n, (i + 1) % n + n, i + n) for i in range(n if closed else n - 1)]
        return geo.obj('mark', [self.at(x, y, h) for x, y in list(a) + list(b)], quads, mat, group='Interior', recalc=False, facing=self.n)

    def arc(self, mat, c, r, w, a, b, h=LIFT, n=None):
        """From angle a to b, clockwise from the top in degrees; r is the outer radius."""
        n = n or max(2, int(abs(b - a) / 6) + 1)
        k = [math.radians(a + (b - a) * i / (n - 1)) for i in range(n)]
        return self.band(mat, *[[(c[0] + q * math.sin(t), c[1] + q * math.cos(t)) for t in k] for q in (r, r - w)], h)

    def ring(self, mat, c, r, w, h=LIFT, n=32):
        return self.arc(mat, c, r, w, 0, 360, h, n + 1)

    def disc(self, mat, c, r, h=LIFT, n=24):
        return self.poly(mat, [(c[0] + r * math.cos(2 * math.pi * i / n), c[1] + r * math.sin(2 * math.pi * i / n)) for i in range(n)], h)

    def pen(self, mat, pts, w, h=LIFT, closed=False):
        """Line of width w with mitred corners."""
        p = [Vector(q) for q in pts]
        n = len(p)
        left, right = [], []
        for i in range(n):
            a = p[i - 1] if i or closed else p[0] * 2 - p[1]
            b = p[(i + 1) % n] if i < n - 1 or closed else p[-1] * 2 - p[-2]
            d, e = (p[i] - a).normalized(), (b - p[i]).normalized()
            m = Vector((-(d + e).y, (d + e).x)).normalized()
            m /= max(m.dot(Vector((-d.y, d.x))), 0.5)
            left.append(p[i] + m * w / 2)
            right.append(p[i] - m * w / 2)
        return self.band(mat, left, right, h, closed)

    def text(self, mat, body, x, y, size, h=LIFT, align='CENTER', bold=0.0, width=None):
        """size: height of the capitals."""
        cu = bpy.data.curves.new('text', 'FONT')
        cu.body, cu.size = body, size / 0.72
        cu.align_x, cu.align_y = align, 'CENTER'
        cu.offset, cu.resolution_u = size * bold, 3
        o = bpy.data.objects.new('text', cu)
        bpy.context.collection.objects.link(o)
        bpy.context.view_layer.update()
        me = bpy.data.meshes.new_from_object(o.evaluated_get(bpy.context.evaluated_depsgraph_get()))
        bpy.data.objects.remove(o)
        if width:
            xs = [v.co.x for v in me.vertices]
            me.transform(Matrix.Scale(width / (max(xs) - min(xs)), 4, (1, 0, 0)))
        m = Matrix((self.r, self.u, self.n)).transposed().to_4x4()
        m.translation = self.at(x, y, h)
        me.transform(m @ Matrix.Scale(0.001, 4))
        me.materials.clear()
        me.materials.append(materials.get(mat))
        drop_slivers(me)
        if sum(f.normal.dot(self.n) * f.area for f in me.polygons) < 0:
            me.flip_normals()
        ob = bpy.data.objects.new('text', me)
        bpy.context.collection.objects.link(ob)
        geo.put(ob, 'Interior')

    def block(self, mat, outline, layers):
        """Body from an outline; layers: (height, scale)."""
        cx = sum(p[0] for p in outline) / len(outline)
        cy = sum(p[1] for p in outline) / len(outline)
        return geo.loft('block', [[self.at(cx + (x - cx) * k, cy + (y - cy) * k, h) for x, y in outline] for h, k in layers], mat, group='Interior')

    def key(self, mat, x, y, w, h, sign=None, ink='Trim', base=0.0):
        """Key: dark collar, coloured cap and a sign on it."""
        q = lambda a, b, r: [(x + i, y + j) for i, j in geo.rounded(a, b, r, 3)]
        self.block('Trim', q(w, h, 2.0), ((base - 1.0, 1.0), (base + 1.4, 1.0), (base + 1.8, 0.96)))
        self.block(mat, q(w - 2.4, h - 2.4, 1.6), ((base + 1.0, 1.0), (base + 2.4, 1.0), (base + 2.8, 0.94)))
        if sign:
            glyph(self, sign, ink, (x, y), min(w, h) * 0.5, base + 2.8 + LIFT)


def glyph(s, kind, mat, c, g, h=LIFT, w=None):
    """Signs about g wide."""
    k = g / 20
    w = w or g * 0.10
    at = lambda q: [(c[0] + x * k, c[1] + y * k) for x, y in q]
    line = lambda q, closed=False: s.pen(mat, at(q), w, h, closed)
    if kind == 'pump':
        s.poly(mat, at([(-8, -9), (3, -9), (3, 0), (-8, 0)]), h)
        line([(-7.2, 0), (-7.2, 8.4), (2.2, 8.4), (2.2, 0)])
        line([(3, -3), (6, -3), (6, -7), (9, -7), (9, 3), (6, 7)])
    elif kind == 'heat':
        line([(-2, -3), (-2, 9), (2, 9), (2, -3)])
        s.disc(mat, at([(0, -6)])[0], 4 * k, h, 16)
        for y in (0, 4, 8):
            line([(4, y), (8, y)])
    elif kind == 'oil':
        line([(-10, 3), (-5, 1), (-5, -5), (5, -5), (10, 3), (3, 0), (-5, 1)])
        line([(-1, 1), (-1, 5)])
        s.disc(mat, at([(11, -3)])[0], 1.5 * k, h, 8)
    elif kind == 'battery':
        line([(-10, -7), (10, -7), (10, 5), (-10, 5)], True)
        for x in (-6, 6):
            s.poly(mat, at([(x - 2, 6), (x + 2, 6), (x + 2, 8.5), (x - 2, 8.5)]), h)
        line([(-8, -1), (-3, -1)])
        line([(3, -1), (8, -1)])
    elif kind == 'park':
        s.ring(mat, c, 7 * k, w, h, 24)
        s.arc(mat, c, 11 * k, w, 50, 130, h)
        s.arc(mat, c, 11 * k, w, 230, 310, h)
        s.text(mat, 'P', c[0], c[1], 7 * k, h, bold=0.02)
    elif kind in ('beam', 'dip'):
        s.poly(mat, at([(0, -7), (0, 7), (4, 6.5), (8, 4), (9.5, 0), (8, -4), (4, -6.5)]), h)
        for y in (-5, 0, 5):
            line([(-2, y), (-10, y - (3 if kind == 'dip' else 0))])
    elif kind == 'engine':
        line([(-7, -6), (4, -6), (7, -3), (10, -3), (10, 4), (7, 4), (4, 7), (-4, 7), (-7, 4)], True)
        line([(-10, -3), (-10, 4)])
    elif kind == 'coil':
        for x in (-5, 5):
            s.ring(mat, (c[0] + x * k, c[1] + 2 * k), 4.5 * k, w, h, 18)
        line([(-9, -6), (9, -6)])
    elif kind == 'shaft':
        s.ring(mat, c, 5 * k, w, h, 20)
        for a in range(0, 360, 60):
            s.arc(mat, c, 9 * k, 4 * k, a - 10, a + 10, h, 3)
    elif kind == 'up':
        line([(-7, -7), (0, 7), (7, -7)])
    elif kind == 'down':
        line([(-7, 7), (0, -7), (7, 7)])
    elif kind == 'swap':
        line([(-9, 3), (9, 3), (4, 8)])
        line([(9, -3), (-9, -3), (-4, -8)])
    elif kind == 'plus':
        line([(-7, 0), (7, 0)])
        line([(0, 7), (0, -7)])
    elif kind == 'square':
        line([(-7, -7), (7, -7), (7, 7), (-7, 7)], True)
    elif kind == 'field':
        line([(-8, -6), (3, -8), (9, 3), (-3, 8)], True)
        line([(-5.5, 1), (6, -2.5)])
    elif kind == 'road':
        line([(-8, -8), (-3, 8)])
        line([(8, -8), (3, 8)])
        line([(0, -7), (0, -2)])
        line([(0, 2), (0, 7)])
    elif kind == 'drop':
        line([(0, 9), (6, -1), (5, -6), (0, -9), (-5, -6), (-6, -1)], True)
    elif kind == 'menu':
        for y in (-6, 0, 6):
            line([(-8, y), (8, y)])
    elif kind == 'arrow':
        s.poly(mat, at([(-10, 0), (0, 8), (0, 3.5), (9, 3.5), (9, -3.5), (0, -3.5), (0, -8)]), h)
    elif kind == 'arrow2':
        s.poly(mat, at([(10, 0), (0, -8), (0, -3.5), (-9, -3.5), (-9, 3.5), (0, 3.5), (0, 8)]), h)


def dashboard():
    """10 inch display behind the wheel: engine speed left, driving speed right, below temperature, fuel and the lamps."""
    n = Vector((-0.86, 0, 0.51))
    s = Sheet((-0.300, 0, 1.617), (0, -1, 0), Vector((0.51, 0, 0.86)))
    s.block('Trim', geo.rounded(250, 168, 9, 4), ((-24, 0.90), (-16, 0.985), (-2, 1.0), (0, 0.992)))
    for x in (-60, 60):     # foot on the dash top
        s.block('Trim', [(x + a, -74 + b) for a, b in geo.rounded(26, 40, 5, 3)], ((-70, 1.0), (-14, 1.0)))
    s.rect('Screen', -109, 109, -68, 68, 0.45, 2)
    s.rect('ScreenLit', -109, 109, -51, 68, 0.9, 0)
    z = 1.35
    # top row, never hidden by the wheel: lamps and indicators; standing with the engine on, only these are lit
    row = (('oil', 'DialGrey'), ('battery', 'DialGrey'), ('engine', 'DialGrey'), ('park', 'DialRed'),
           ('shaft', 'DialGrey'), ('coil', 'DialGrey'), ('dip', 'DialGreen'), ('beam', 'DialGrey'))
    for i, (sign, mat) in enumerate(row):
        glyph(s, sign, mat, ((-96 + 17 * i) if i < 4 else (45 + 17 * (i - 4)), 60.5), 10.5, z)
    s.text('DialGrey', 'FENDT', 0, 60.5, 4.0, z, bold=0.03, width=20)
    glyph(s, 'arrow', 'DialGrey', (-22, 60.5), 8, z)
    glyph(s, 'arrow2', 'DialGrey', (22, 60.5), 8, z)
    for c, top, step, label, unit, marks in ((-56, 30, 5, '850', 'U/min', 'x100'), (56, 40, 5, '0,0', 'km/h', '')):
        m = (c, 7)
        s.arc('DialGrey', m, 41, 0.6, -135, 135, z)
        for i in range(0, top + 1, step):
            a = -135 + 270 * i / top
            big = i % 10 == 0
            s.arc('DialBlack', m, 41, 5 if big else 3, a - (1.0 if big else 0.6), a + (1.0 if big else 0.6), z + LIFT, 2)
            if big:
                t = math.radians(a)
                s.text('DialBlack', str(i), c + 31.5 * math.sin(t), 7 + 31.5 * math.cos(t), 4.0, z)
        s.text('DialBlack', label, c, 8, 13.5, z)
        s.text('DialBlack', unit, c, -5.5, 4.6, z)
        if marks:
            s.text('DialGrey', marks, c, -13, 3.2, z)
    s.arc('DialGreen', (-56, 7), 46, 3.6, -135, -135 + 270 * 850 / 3000, z)
    s.arc('DialGrey', (-56, 7), 46, 0.5, -135 + 270 * 850 / 3000 + 1, 88, z)
    s.arc('DialRed', (-56, 7), 46, 3.6, 90, 135, z)
    s.arc('DialGrey', (56, 7), 46, 3.6, -135, 135, z)
    # middle: driving direction
    s.text('DialBlack', 'N', 0, 18, 11, z, bold=0.01)
    glyph(s, 'up', 'DialGrey', (0, 32), 7, z)
    glyph(s, 'down', 'DialGrey', (0, 4), 7, z)
    s.text('DialGrey', 'VARIO', 0, -8, 3.4, z)
    # temperature, fuel
    for side, sign, full, words in ((-1, 'heat', 5, '82 °C'), (1, 'pump', 7, '74 %')):
        glyph(s, sign, 'DialBlack', (side * 9, -36), 10, z)
        s.text('DialBlack', words, side * 25, -36, 4.6, z)
        for i in range(10):
            mat = 'DialRed' if i == (9 if sign == 'heat' else 0) else 'DialGreen' if i < full else 'DialGrey'
            x = side * 67 - 27 + 5.4 * i
            s.rect(mat, x, x + 4.4, -38.5, -33.5, z)
    for x, words in ((-88, '4 °C'), (-42, 'HECK 540'), (42, 'HUBWERK 62 %'), (92, '11:07')):
        s.text('Dial', words, x, -59.5, 4.2, 0.9)


def tractor(s, c, k, z):
    """Side view of the tractor, nose to the left."""
    at = lambda q: [(c[0] + x * k, c[1] + y * k) for x, y in q]
    s.poly('DialGreen', at([(-36, 0), (-36, 11), (-31, 15), (-4, 17), (-4, 0)]), z)
    s.poly('DialGreen', at([(-4, 0), (-4, 9), (4, 9), (9, 20), (30, 20), (33, 12), (33, 0)]), z)
    s.pen('DialBlack', at([(-4, 9), (-3, 38), (27, 38), (31, 20)]), 1.8 * k, z)
    s.poly('DialBlack', at([(-7, 38), (30, 38), (28, 42), (-4, 42)]), z)
    s.pen('DialBlack', at([(-16, 17), (-16, 33), (-18, 36)]), 2.2 * k, z)
    for x, y, r in ((-24, -4, 13), (19, 2, 19)):
        s.disc('DialBlack', at([(x, y)])[0], r * k, z + LIFT, 32)
        s.disc('DialRed', at([(x, y)])[0], r * 0.58 * k, z + 2 * LIFT, 28)
        s.disc('DialGrey', at([(x, y)])[0], r * 0.16 * k, z + 3 * LIFT, 14)
    s.pen('DialBlack', at([(36, 6), (54, 0)]), 2.6 * k, z)
    s.pen('DialBlack', at([(36, 15), (54, 11)]), 1.6 * k, z)
    s.poly('DialAmber', at([(54, -12), (70, -12), (70, 6), (60, 14), (54, 14)]), z)


def terminal():
    """Terminal at the right front: tractor with hitch and implement, four values, menu."""
    t = Vector((-0.545, -0.372, 1.772))
    face = Vector((-0.80, 0.55, 0.12)).normalized()
    s = Sheet(t, Vector((0, 0, 1)).cross(face), (0, 0, 1))
    s.block('Trim', geo.rounded(215, 150, 12, 4), ((-26, 0.92), (-14, 1.0), (8, 1.0), (12, 0.98)))
    s.rect('Screen', -92.5, 92.5, -60, 60, 12.45, 2)
    s.rect('ScreenLit', -92.5, 92.5, -42, 48, 12.9)
    z = 13.35
    s.rect('DialGreen', -92.5, 92.5, 48, 49.2, z)
    s.text('Dial', 'FENDT', 0, 54.5, 4.6, z, bold=0.03, width=26)
    s.text('Dial', '11:07', 80, 54.5, 4.2, z)
    s.text('Dial', 'Traktor', -88, 54.5, 4.2, z, 'LEFT')
    tractor(s, (-54, 4), 0.76, z)
    s.text('DialBlack', 'Hubwerk hinten', -88, -24, 4.0, z, 'LEFT')
    s.pen('DialGrey', [(-88, -36), (-20, -36), (-20, -30), (-88, -30)], 0.5, z + LIFT, True)
    s.rect('DialGreen', -87.4, -87.4 + 66.8 * 0.62, -35.4, -30.6, z)
    s.text('DialBlack', '62 %', -10, -33, 4.2, z)
    for i, (name, value, unit) in enumerate((('Geschwindigkeit', '0,0', 'km/h'), ('Drehzahl', '850', 'U/min'),
                                             ('Hubwerk', '62', '%'), ('Zapfwelle', '540', 'U/min'))):
        x, y = 7 + 42 * (i % 2), 25 - 41 * (i // 2)
        s.pen('DialGrey', [(x, y - 19), (x + 40, y - 19), (x + 40, y + 19), (x, y + 19)], 0.6, z, True)
        s.text('DialBlack', name, x + 20, y + 13, 3.6, z)
        s.text('DialBlack', value, x + 20, y - 0.5, 10.5, z)
        s.text('DialGrey' if i != 3 else 'DialAmber', unit if i != 3 else 'AUS', x + 20, y - 13, 4.0, z, bold=0.02 if i == 3 else 0)
    for i, (sign, name) in enumerate((('field', 'Arbeit'), ('road', 'Straße'), ('drop', 'Hydraulik'), ('dip', 'Licht'), ('menu', 'Menü'))):
        x = -74 + 37 * i
        s.rect('ScreenTile', x - 17, x + 17, -58.5, -43.5, 12.9, 1.5)
        glyph(s, sign, 'Dial', (x - 10.5, -51), 8, z)
        s.text('Dial', name, x + 4.5, -51, 3.6, z)
