"""Painted sheet metal that does not steer: legshield, floor, hump, side panels, horn cover, glove box, and the seat."""
import numpy as np

import forms
import geo
import skin
from shell import Out, even, even_line, flange, iso, loops, rows


def cut_gap(m, s, f, out, material, group='Body', width=3.6, depth=9.0):
    """A shut line: a narrow open strip along s = 0 with walls going inwards and a dark floor."""
    near = lambda a, b, l: (l > 4) & (np.minimum(np.abs(s(a)), np.abs(s(b))) < l)
    m.refine(near, lambda q: skin.project(q, f, steps=3), 4)
    m.split(lambda p: s(p) - width / 2, .05)
    m.split(lambda p: s(p) + width / 2, .05)
    inside = np.abs(s(m.p[m.t].mean(1))) < width / 2
    gap, rest = m.take(inside), m.take(~inside)
    out.skin(gap, f, 'Liner', group, -depth + 1)
    edge = lambda p: np.abs(np.abs(s(p)) - width / 2) > .6
    out.add(*flange(rest, f, depth, edge), material, group)
    return rest


def legshield(out):
    o = forms.shield_outline()
    out.plate(o, forms.shield, 'Paint', back='Paint', depth=2.6, bevel=.6, grid=14)
    # bright alloy moulding around the edge, open below where the floor begins
    line = geo.resample(o, 7.5, False)
    keep = line[:, 1] > 300
    i = np.nonzero(keep)[0]
    line = line[i[0]:i[-1] + 1]
    p, n, _ = forms.shield(line)
    mid = p - n * 1.3
    out.add(*geo.tube(mid, 5.4, 12, up=(1, 0, 0)), 'Alloy')


def main_body(out):
    f = forms.body_full
    m = iso(f, (-1540, -280, 255), (-270, 280, 690), 13)
    even(m, f, 19, 4)
    under = m.split(lambda p: np.where((p[:, 2] < 330) & (p[:, 0] < -470), skin.normals(p, f)[:, 2] + .8, 1.0), .02)
    c = m.p[m.t].mean(1)
    # everything that looks into the wheel arch or the engine room is dark
    r = np.hypot(c[:, 0] + 1235, c[:, 2] - 209)
    dark = ((r < 268) & (np.abs(c[:, 1]) < 84)) | ((np.abs(c[:, 0] + 1090) < 222) & (np.abs(c[:, 1]) < 124) & (c[:, 2] < 552) & (c[:, 2] > 262))
    dark |= under
    # the opening behind the side panel: skin set inwards, with a wall
    s = lambda p: np.where(np.abs(p[:, 1]) > 100, np.maximum(forms.side_recess(p) + 18, p[:, 0] + 868), 50.)
    out.skin(m.take(dark), f, 'Underside')
    light = m.take(~dark)
    inner = light.split(s, .05)
    a, b = light.take(inner), light.take(~inner)
    edge = lambda p: np.abs(s(p)) > 1.0
    out.skin(b, f, 'Paint')
    out.add(*flange(b, f, 26, edge), 'Paint')
    out.skin(a, f, 'Underside', offset=-26)


def side_panels(out):
    f = forms.panel
    m = iso(f, (-1500, 60, 280), (-830, 300, 655), 9)
    even(m, f, 15, 3, 2)
    rows(m, f, lambda p: p[:, 2] - 447 - 10 * forms.step(p[:, 0], -1130, -900), (-6, -2, 2, 6))
    rows(m, f, lambda p: p[:, 2] - 356 - 12 * forms.step(p[:, 0], -1100, -890), (-10, -5, 0, 5, 10))

    def s(p):                                          # outside the central body, 5 mm of room for the seal
        d = 5.0 - forms.body(*np.stack([p[:, 0], p[:, 1], np.clip(p[:, 2], 345, 640)], 1).T)
        return np.maximum(d, p[:, 0] + 840)
    m = m.take(m.split(s, .05))
    floor = m.split(lambda p: np.where(p[:, 2] < 330, skin.normals(p, f)[:, 2] + .86, 1.0), .02)
    seal = max(loops(m), key=len)
    outer, under = m.take(~floor), m.take(floor)
    line = even_line(seal, 7)
    for name, k in (('SidePanelL', 1), ('SidePanelR', -1)):
        for part, mat in ((outer, 'Paint'), (under, 'Underside')):
            g = Out()
            g.sheet(part, f, 1.6, mat, 'Underside')
            for p, t, n, mm, _, _ in g.items:
                out.add(p * [1, k, 1], t, n * [1, k, 1], mm, name)
        # black rubber seal along the joint stays on the body
        q = line * [1, k, 1]
        out.add(*geo.tube(q - [0, 2.0 * k, 0], 5.0, 10, True, up=(0, 1, 0)), 'Rubber')


def horn_cover(out):
    f = forms.nose
    m = iso(f, (-330, -72, 470), (-90, 72, 912), 8)
    even(m, f, 12, 2)
    rows(m, f, lambda p: np.where(np.abs(p[:, 1]) > 40, p[:, 2] - 597 - (p[:, 0] + 99) * -.12, 50.), (-3, -1, 1, 3))
    # opening of the grille on the front of the snout
    def g(p):
        q = geo.sdf(geo.smooth([(-52, 575), (52, 575), (53, 622), (-53, 622)], 6), p[:, 1:], 40)
        return np.where(p[:, 0] > -150, q, 50.)
    hole = m.split(g, .05)
    rest = m.take(~hole)
    out.skin(rest, f, 'Paint')
    edge = lambda p: np.abs(g(p)) > .6
    out.add(*flange(rest, f, 22, edge), 'Plastic')
    out.skin(m.take(hole), f, 'Liner', offset=-24)
    for i in range(6):                                 # horizontal slats, each a flat bar
        z = 579.5 + i * 7.7
        y = np.linspace(-53, 53, 9)
        x = forms.X_NOSE(np.full(9, z)) - 3.5 - 9 * (y / 53) ** 2
        out.add(*geo.tube(np.stack([x, y, np.full(9, z)], 1), 4.6, 10, flat=.5), 'Grey')
    for y in (-17, 17):
        z = np.linspace(575, 622, 8)
        out.add(*geo.tube(np.stack([forms.X_NOSE(z) - 9, np.full(8, y), z], 1), 2.6, 8, up=(1, 0, 0)), 'Plastic')

    for s in (1, -1):                                  # shadow joint along the legshield
        z = np.linspace(518, 902, 34)
        y = np.full(34, 58.)
        for _ in range(4):                             # where the cover meets the sheet
            x = forms.shield_x(y, z)
            y = y - (f(x + 1, y, z)) * .9
        out.add(*geo.tube(np.stack([forms.shield_x(y, z) + .6, s * (y + .6), z], 1), np.minimum(1.2, (903.5 - z) / 12), 6), 'Liner')


DOOR = geo.smooth([(-185, 692), (185, 692), (187, 541), (-187, 541)], 16)


def glove_box(out):
    f = forms.glovebox
    m = iso(f, (-420, -212, 425), (-250, 212, 790), 11)
    even(m, f, 13, 3)
    s = lambda p: np.where(p[:, 0] < -318, geo.sdf(DOOR, p[:, 1:], 60), 50.)
    m = cut_gap(m, s, f, out, 'Paint')
    out.skin(m, f, 'Paint')
    # rubber moulding on the front edge, where the box meets the legshield
    z = np.concatenate([np.full(1, 440), np.linspace(460, 700, 20)])
    for k in (1, -1):
        q = np.stack([forms.X_EDGE(z) - 5, k * (forms.W_BOX(z) + 1.5), z], 1)
        out.add(*geo.tube(q, 3.2, 8, up=(0, 1, 0)), 'Rubber')
    # thin seal along the top, where the box touches the sheet
    a = np.radians(np.linspace(18, 162, 60))
    lo, hi = np.zeros(60), np.full(60, 320.)
    for _ in range(24):
        r = (lo + hi) / 2
        y, z = r * np.cos(a), 600 + r * np.sin(a)
        s = f(forms.shield_x(y, z) - 9, y, z) < 0
        lo, hi = np.where(s, r, lo), np.where(s, hi, r)
    y, z = lo * np.cos(a), 600 + lo * np.sin(a)
    out.add(*geo.tube(np.stack([forms.shield_x(y, z) - 4, y, z], 1), 2.2, 6), 'Rubber')
    # collar around the steering column
    c = np.array([-279, 0, 784.0])
    a = np.linspace(0, 2 * np.pi, 48, endpoint=False)
    ring = np.stack([c[0] + 40 * np.cos(a), 41 * np.sin(a), c[2] + 0 * a], 1)
    out.add(*geo.tube(ring, 6, 10, True), 'Rubber')


def seat(out):
    f = forms.seat
    m = iso(f, (-1330, -155, 660), (-615, 155, 812), 9)
    even(m, f, 18, 3)
    out.skin(m, f, 'Seat', 'Seat')


def build(out):
    legshield(out)
    main_body(out)
    side_panels(out)
    horn_cover(out)
    glove_box(out)
    seat(out)
