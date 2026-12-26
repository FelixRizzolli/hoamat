"""Lamps, mouldings, floor strips, mat, pedal, locks, badges, number plate."""
import numpy as np

import forms
import geo
from shell import even, iso
import skin
from items import box, cast, letters, nut, screw, spline, strip, text, turned, unit
from skin import smax, smin

PLATE = ('BZ', '48291')


def inner_shield(x, y, z):
    """The rider's side of the legshield as a body that begins behind the sheet."""
    return (forms.shield_x(y, z) - 2.8 - x) * .85


def deck(x, y, z):
    return smin(forms.body_full(x, y, z), inner_shield(x, y, z), 12)


def floor_strips(out):
    """Three mouldings on each side: alloy rail with a black rubber core, running up the inside of the shield."""
    a = np.radians(np.concatenate([np.linspace(231, 280, 26), np.linspace(282, 322, 26)]))
    for y0, y1, grow in ((128, 170, 0), (170, 214, 0)):
        d = np.stack([np.cos(a), 0 * a, np.sin(a)], 1)
        o = np.array([-640., 0, 590])
        p = cast(np.tile(o + [0, y0, 0], (len(a), 1)), d, deck)
        y = np.interp(p[:, 0], [-880, -400], [y1, y0])
        o2 = np.tile(o, (len(a), 1))
        o2[:, 1] = y
        p = cast(o2, d, deck)
        p = p[(p[:, 2] < 410) & ((p[:, 2] < 288) | (p[:, 0] > -600))]
        p = np.array(geo_line(p, 9))
        n = skin.normals(p, deck)
        for s in (1, -1):
            m = np.array([1., s, 1])
            out.add(*strip(p * m, n * m, 19, 4.5, .3), 'Alloy')
            out.add(*strip(p * m + n * m * 4, n * m, 10, 3.6, .4), 'Rubber')
            for e in (0, -1):
                out.add(*screw((p + n * 7)[[2, -3][e]] * m, n[e] * m, 3.6, 2.2), 'Chrome')
    # outer moulding along the edge of the floor board and around its rear corner
    x = np.linspace(-405, -905, 60)
    side = np.stack([x, forms.W_FLOOR(x) - 1.5, np.full(60, 0.)], 1)
    r = np.linspace(0, np.pi / 2, 12)[1:]
    corner = np.stack([-905 - 38 * np.sin(r), forms.W_FLOOR(-905.) - 1.5 - 60 * (1 - np.cos(r)), 0 * r], 1)
    q = np.concatenate([side, corner])
    q[:, 2] = forms.FLOOR_Z - 6 + 60 * forms.step(q[:, 0], -470, -330) ** 1.5 - 7 * (np.abs(q[:, 1]) / 250) ** 4
    start = np.array([[-318, 207, 372], [-338, 209, 340], [-368, 214, 312]], float)
    q = np.array(geo_line(np.concatenate([start, q]), 9))
    for s in (1, -1):
        m = np.array([1., s, 1])
        out.add(*geo.tube(q * m, 7.5, 14, up=(0, 0, 1)), 'Alloy')
        out.add(*geo.tube(q * m + [0, -2.5 * s, 5.2], 4.6, 10), 'Rubber')
        out.add(*turned([(8.5, -8), (8.5, 2), (0, 4)], q[-1] * m, (q[-1] - q[-2]) * m, 20), 'Alloy')


def geo_line(p, step):
    from shell import even_line
    return even_line(p, step, False, 2)


def mat(out):
    """Rubber mat on the tunnel with lengthwise ribs, and the brake pedal beside it."""
    o = geo.smooth([(-756, -98), (-756, 98), (-418, 42), (-418, -42)], 12)
    surf = geo.on_skin('top', forms.body_full, 300, 470)
    out.plate(o, surf, 'Rubber', offset=5, depth=9, bevel=1.5, grid=16, step=14)
    for i in np.linspace(-.86, .86, 15):
        x = np.linspace(-744, -432, 18)
        y = i * np.interp(x, [-756, -418], [96, 40])
        p, n, _ = surf(np.stack([x, y], 1))
        out.add(*strip(p + n * 4.6, n, 3.4, 1.8, .5), 'Rubber')
    for x, y in ((-738, 62), (-738, -62), (-436, 20), (-436, -20), (-590, 0)):
        p, n, _ = surf(np.array([[x, y]], float))
        out.add(*screw(p[0] + n[0] * 5.5, n[0], 6, 3), 'Chrome')
    c = np.array([-472., -116, 346])
    out.add(*geo.tube(spline([c + [36, 0, -78], c + [34, 0, -40], c + [16, 0, -12], c], 6), 6.5, 12), 'Cast')
    ax = ([1., 0, .55], [0, 1., 0], [-.55, 0, 1.])
    out.add(*box(c + [-3, 0, 6], (15, 27, 7), ax, 3.5, 3), 'Rubber')
    for i in range(-3, 4):
        out.add(*box(c + [-6.5 , i * 7.4, 13.2], (12.5, 1.3, 1.6), ax, 1, 1), 'Rubber')
    out.add(*box(c + [36, 0, -72], (20, 12, 4), None, 2.5, 2.5), 'Rubber')
    # frame number plate on the right of the tunnel
    out.add(*box((-618, -126, 280), (34, 14, 2), None, 1.2, 1.6), 'Alloy', 'Badges')
    for x in (-646, -590):
        out.add(*screw((x, -128, 281), (0, 0, 1), 2.6, 1.6), 'Chrome', 'Badges')


def knobs(out):
    f = forms.glovebox
    k = geo.on_skin('rear', f, -460, -260)
    out.plate(geo.smooth([(-16, 660), (16, 660), (16, 700), (-16, 700)], 4), k, 'Plastic', offset=3, depth=6, bevel=1.2, step=6)
    p, n, _ = k(np.array([[0, 682.]]))
    out.add(*turned([(9, 0), (9, 5), (7.5, 6.5), (0, 6.5)], p[0] + n[0] * 2.5, n[0], 28), 'Chrome')
    out.add(*box(p[0] + n[0] * 9.4, (.7, 1, 4.6), None, .4, .7), 'Liner')
    # ignition lock and key on the right of the column
    c = np.array([-292., -34, 812])
    d = unit([-.75, -.62, .2])
    out.add(*turned([(15, -16), (15, 4), (13, 7), (9, 8), (0, 8)], c, d, 32), 'Trim')
    out.add(*box(c + d * 20, (13, 1.4, 9), (d, np.cross(d, [0, 0, 1.]), [0, 0, 1.]), 1, 1.4), 'Chrome')
    out.add(*geo.tube(spline([c + d * 30 + [0, 0, -4], c + d * 34 + [2, -2, -26], c + d * 30 + [4, 0, -52]], 6), 2.2, 6), 'Rubber')
    # fuel tap and choke on the front of the hump
    s = geo.on_skin('front', forms.body, -900, -690)
    (p, q), (a, b), _ = s(np.array([[0, 522.], [0, 474.]]))
    out.add(*turned([(13, 0), (13, 4), (6, 5), (6, 14), (14, 16), (15, 22), (12, 27), (0, 28)], p, a, 36), 'Plastic')
    out.add(*turned([(12, 0), (12, 5), (7, 7), (7, 16), (0, 17)], q, b, 32), 'Trim')
    out.add(*geo.tube([q + b * 12, q + b * 13 + [0, 16, 3], q + b * 15 + [0, 34, 4]], [4.4, 3.8, 5], 12), 'Trim')
    # bag hook under the seat
    h = np.array([-712., 0, 640])
    out.add(*geo.tube(spline([h + [-8, 0, 16], h + [4, 0, 2], h + [15, 0, -18], h + [8, 0, -40], h + [24, 0, -44], h + [32, 0, -28]], 6), 3.6, 10), 'Chrome')


def seat_parts(out):
    f = forms.seat
    x0 = -986.0
    a = np.radians(np.linspace(-22, 202, 70))
    d = np.stack([0 * a, np.cos(a), np.sin(a)], 1)
    o = np.array([x0, 0, 742])
    # from inside to outside: look for the change of sign on each ray
    t0, t1 = np.zeros(70), np.full(70, 260.)
    for _ in range(26):
        m = (t0 + t1) / 2
        s = f(*(o + d * m[:, None]).T) < 0
        t0, t1 = np.where(s, m, t0), np.where(s, t1, m)
    p = o + d * t0[:, None]
    out.add(*strip(p, skin.normals(p, f), 27, 3.2, .4), 'Rubber', 'Seat')
    b = np.linspace(0, 2 * np.pi, 150, endpoint=False)
    for drop, r in ((0, 1.2), (150, 2.2)):               # welt under the top edge and along the bottom
        o2 = np.array([-975., 0, 0])
        q = np.stack([o2[0] + 300 * np.cos(b), 100 * np.sin(b), 0 * b], 1)
        for _ in range(3):
            z = np.maximum(forms.Z_SEAT(q[:, 0]) - (drop or np.interp(q[:, 0], [-1322, -1270, -1160, -960, -640], [46, 52, 74, 74, 48])), forms.Z_SEATLOW(q[:, 0]) + 17)
            d = np.stack([345 * np.cos(b), 145 * np.sin(b), 0 * b], 1)
            t0, t1 = np.zeros(150), np.full(150, 1.6)
            for _ in range(24):
                m = (t0 + t1) / 2
                s = f(*(o2 + d * m[:, None] + np.stack([0 * z, 0 * z, z], 1)).T) < 0
                t0, t1 = np.where(s, m, t0), np.where(s, t1, m)
            q = o2 + d * t0[:, None] + np.stack([0 * z, 0 * z, z], 1)
        out.add(*geo.tube(q, r, 6, True), 'Seat', 'Seat')
    for s in (1, -1):
        out.add(*screw((x0, s * 148.5, 700), (0, s, 0), 7, 4), 'Chrome', 'Seat')
    k = geo.on_skin('rear', f, -1340, -1200)
    p, n, _ = k(np.array([[0, 706.]]))
    out.plate(geo.smooth([(-17, 690), (17, 690), (17, 722), (-17, 722)], 4), k, 'Trim', 'Seat', offset=3, depth=7, bevel=1.2, step=6)
    out.add(*turned([(8.5, 0), (8.5, 6), (7, 7.5), (0, 7.5)], p[0] + n[0] * 2, n[0], 28), 'Chrome', 'Seat')
    base = geo.smooth([(-1230, -78), (-690, -78), (-690, 78), (-1230, 78)], 14)
    out.plate(base, geo.on_plane((0, 0, 676), (1, 0, 0), (0, 1, 0)), 'Plastic', depth=14)
    # fuel filler with its lid, seen when the seat is off
    out.add(*turned([(34, 0), (34, 6), (31, 8), (30, 8), (30, 14), (28, 16), (0, 17)], (-880, 0, 676), (0, 0, 1), 48, 32), 'Chrome')
    out.add(*box((-880, 0, 695), (30, 7, 3), None, 2.5, 5), 'Chrome')
    out.add(*box((-917, 0, 684), (7, 10, 8), None, 2, 5), 'Trim')


def lamp_block(out, outline, surf, lens, back, height, group='Body', step=0, low=3.0, deep=43, lens_group='Glass'):
    """Lamp on a surface: black frame, bright back, clear shell with ribs inside."""
    o = np.asarray(outline, float)
    out.plate(geo.inset(o, -3), surf, 'Plastic', group, offset=low, depth=deep + low, bevel=1.5, step=step)       # black base reaching into the sheet
    out.plate(geo.inset(o, 3), surf, back, group, offset=low + .6, depth=1, step=step, grid=12)
    inner = o
    out.plate(inner, surf, lens, lens_group, offset=height, depth=height - low + .4, bevel=4, step=step, grid=12)
    lo, hi = inner.min(0), inner.max(0)
    for v in np.arange(lo[1] + 4, hi[1] - 3, 5.0):                    # fluted glass
        u = np.linspace(lo[0], hi[0], 40)
        q = np.stack([u, np.full(40, v)], 1)
        q = q[geo.inside(geo.inset(inner, 4), q)]
        if len(q) > 3:
            p, n, a = surf(q)
            out.add(*geo.tube(p + a * (height - 2.6), 1.5, 5), lens, lens_group)
    c = inner.mean(0)[None]
    p, n, a = surf(c)
    out.add(*turned([(6, 0), (7.5, 4), (6, 8), (3, 10), (0, 10.5)], p[0] + a[0] * (low + .6), a[0], 24, 60), 'LampClear' if back == 'LampAmber' else 'Chrome', group)
    return a[0]


def lamps(out):
    # front indicators at the edge of the legshield
    for s in (1, -1):
        o = np.array([(154, 553), (209, 550), (210, 664), (154, 660)], float) * [s, 1]
        o = geo.smooth(o if s > 0 else o[::-1], 5)

        # flat face, just clear of the curved sheet
        c = np.zeros(3)
        top = (forms.X_EDGE(664.) - forms.X_EDGE(550.)) / 114
        c[0] = max(forms.shield_x(q[0], q[1]) + .34 * (abs(q[0]) - 194) - top * (q[1] - 607)
                   for q in [(s * u, v) for u in np.linspace(156, 208, 8) for v in np.linspace(552, 662, 9)]) - 2.4

        def surf(q):
            x = c[0] - .34 * (np.abs(q[:, 0]) - 194) + top * (q[:, 1] - 607)
            n = np.tile(unit([1, .34 * s, -top]), (len(q), 1))
            return np.stack([x, q[:, 0], q[:, 1]], 1), n, n
        lamp_block(out, o, surf, 'LensAmber', 'LampAmber', 17, step=12)
        q = surf(np.array([[190. * s, 566]]))
        out.add(*screw(q[0][0] + q[1][0] * 16.5, q[1][0], 3.6, 1.6), 'Chrome')
    # rear indicators on the back corner of the side panels
    o = geo.smooth([(-1480, 354), (-1384, 350), (-1382, 428), (-1462, 430)], 6)
    f = forms.panel
    side = geo.on_skin('left', f, 60, 300)
    for s, name in ((1, 'SidePanelL'), (-1, 'SidePanelR')):
        from shell import Out
        g = Out()

        bend = skin.pchip([(-1494, 104), (-1480, 130), (-1464, 159), (-1447, 187), (-1431, 205), (-1411, 221), (-1385, 235), (-1370, 242)])     # follows the corner

        def surf(q):
            x = np.asarray(q, float)[:, 0]
            k = (bend(x + 1) - bend(x - 1)) / 2
            n = np.stack([-k, 1 + 0 * k, 0 * k], 1) / np.hypot(k, 1)[:, None]
            return np.stack([x, bend(x), np.asarray(q, float)[:, 1]], 1), n, n
        lamp_block(g, o, surf, 'LensAmber', 'LampAmber', 14, step=9, low=1.5, deep=18, lens_group='x')
        p, n, _ = surf(np.array([[-1397, 390.]]))
        dirn = n[0]
        g.add(*screw(p[0] + dirn * 13.6, dirn, 3.6, 1.6), 'Chrome')
        for p, t, n, m, _, _ in g.items:
            out.add(p * [1, s, 1], t, None if n is None else n * [1, s, 1], m, name + ('Glass' if m.startswith('Lens') else ''))
    # tail lamp: a wedge that stands out far at the top, on a black gasket
    side_line = np.array([(-1286, 668), (-1404, 638), (-1460, 547), (-1461, 526), (-1408, 493), (-1300, 560)], float)

    def wedge(x, y, z, d=0.0):
        f = np.full(np.shape(x), -1e3)
        m = side_line.mean(0)
        for a, b in zip(side_line, np.roll(side_line, -1, 0)):
            n = np.array([b[1] - a[1], a[0] - b[0]]) / np.hypot(*(b - a))
            n *= -np.sign(n @ (m - a))
            f = smax(f, (x - a[0]) * n[0] + (z - a[1]) * n[1] + d, 9)
        w = 63 + 13 * (z - 500) / 185 - d
        return smax(f, np.abs(y) - w, 9)
    box_ = ((-1475, -88, 484), (-1276, 88, 682))
    for field, cell, angle, name, group in (
            (lambda x, y, z: smax(wedge(x, y, z), 1 - forms.body(x, y, z), 3), 9, 14, 'LensRed', 'Glass'),
            (lambda x, y, z: wedge(x, y, z, 4.0), 13, 30, 'LampRed', 'Body'),
            (lambda x, y, z: smax(wedge(x, y, z, -5.0), np.abs(forms.body(x, y, z) + 3) - 8, 3), 7, 30, 'Rubber', 'Body')):
        m = iso(field, *box_, cell)
        even(m, field, angle, 1.8 if group == 'Glass' else 3, 3 if group == 'Glass' else 2)
        out.skin(m, field, name, group)
    for y in np.arange(-60, 59, 5.0):                    # ribs behind the glass: down the back and over the top
        q = np.array([(-1318, y, 654), (-1399, y, 633), (-1454, y, 546), (-1455, y, 530)], float)
        out.add(*geo.tube(geo_line(q, 12), 1.5, 5), 'LensRed', 'Glass')
    for s in (1, -1):
        out.add(*screw((-1431, 52. * s, 592.5), unit([-.85, 0, .53]), 4.5, 2.4), 'Chrome')


def tail_end(out):
    # grey rubber bumper at the end of the tail
    def f(x, y, z):
        b = forms.body(x, y, z)
        return smax(smax(b - 11, np.abs(z - 348) - 32 + 6 * (np.abs(y) / 90) ** 2, 9), smax(-6 - b, x + 1405, 6), 5)
    out.add(*geo.blob(f, (-1555, -125, 312), (-1395, 125, 396), 6), 'Grey')
    # number plate on a black carrier
    v = unit([.42, 0, 1.])
    c = np.array([-1511., 0, 440])
    n = np.cross([0, -1, 0], v)
    W, Hh = 165, 165
    surf = geo.on_plane(c, (0, -1, 0), v)
    rect = lambda w, h, r: geo.smooth([(-w / 2, -h / 2), (w / 2, -h / 2), (w / 2, h / 2), (-w / 2, h / 2)], r)
    out.plate(rect(W + 6, Hh + 6, 8), surf, 'Plastic', back='Plastic', depth=4, bevel=1)
    out.plate(rect(W, Hh, 7), surf, 'Plate', 'Badges', offset=1.4, depth=1.4, bevel=.5)
    out.add(*letters(PLATE[0], 45, c + v * 38 + n * 1.4, (0, -1, 0), v, .5, bold=.012), 'PlateBlack', 'Badges')
    out.add(*letters(PLATE[1], 45, c - v * 32 + n * 1.4, (0, -1, 0), v, .5, bold=.012), 'PlateBlack', 'Badges')
    for y in (-60, 60):
        out.add(*screw(c + v * 71 + np.array([0, y, 0]) + n * 1.2, n, 5, 2.6), 'Chrome', 'Badges')
        out.add(*box(c - n * 24 + np.array([0, y * .8, 0]) + v * 30, (24, 5, 14), (n, [0, 1, 0], v), 2, 3), 'Trim')


# "Vespa" as one written line: units of the x height, start of every new stroke on its own
SCRIPT = [
    [(-.15, 1.55), (.05, 1.75), (.22, 1.55), (.28, .7), (.36, .02), (.62, .8), (.95, 1.72), (1.12, 1.8)],
    [(.86, .42), (1.12, .52), (1.30, .82), (1.18, 1.0), (.98, .82), (.94, .35), (1.12, .04), (1.42, .18), (1.72, .72), (1.86, 1.02), (1.92, .7), (2.02, .3), (1.86, .03), (1.62, .12)],
    [(1.62, .12), (1.98, .02), (2.28, .3), (2.55, .95), (2.48, .4), (2.34, -.75)],
    [(2.52, .68), (2.72, 1.0), (2.98, .92), (3.04, .5), (2.86, .08), (2.58, .1)],
    [(2.86, .08), (3.12, .1), (3.36, .4)],
    [(3.98, .86), (3.74, 1.02), (3.46, .74), (3.42, .24), (3.62, .02), (3.86, .3), (4.0, .95), (3.96, .3), (4.1, .03), (4.5, .22), (5.0, .5)],
]


def badges(out):
    # chrome script on the left side panel; it comes off with the panel
    f = forms.panel
    side = geo.on_skin('left', f, 60, 300)
    size = 27.0
    for st in SCRIPT:
        q = spline(np.array([(-x, z, 0) for x, z in st]), 7)[:, :2] * size + [-1176, 378]
        q[:, 1] += (q[:, 0] + 1176) * -.05
        p, n, _ = side(q)
        w = .75 + .45 * np.abs(np.gradient(p[:, 2])) / np.maximum(np.linalg.norm(np.gradient(p, axis=0), axis=1), 1e-6)
        out.add(*geo.tube(p + n * 2.2, 2.7 * w, 8, up=(0, 1, 0)), 'Chrome', 'SidePanelLBadges')
    # black plate "vespa" on the right half of the legshield (seen from the front on the left)
    surf = forms.shield
    a, b = -78., -188.
    o = geo.smooth([(b, 753), (a, 753), (a, 783), (b, 783)], 3)
    out.plate(o, surf, 'Trim', 'Badges', offset=3, depth=5, bevel=1, step=8)
    word(out, 'vespa', 21, ((a + b) / 2, 768), surf, 3.4, 'Letter', font=r'C:\Windows\Fonts\ariblk.ttf', bold=0)
    # strip PIAGGIO on the horn cover, blue hexagon above
    g = geo.on_skin('front', forms.nose, -330, -80)
    o = geo.smooth([(-45, 716), (45, 716), (45, 730), (-45, 730)], 2)
    out.plate(o, g, 'Trim', 'Badges', offset=2, depth=4, bevel=.6, step=8)
    word(out, 'PIAGGIO', 8, (0, 723), g, 2.4, 'Letter')
    h = np.array([(16.5 * np.sin(t), 872 + 16.5 * np.cos(t)) for t in np.arange(6) * np.pi / 3])
    out.plate(geo.smooth(h, 2), g, 'Chrome', 'Badges', offset=2.6, depth=4, bevel=.8)
    out.plate(geo.smooth(geo.inset(h if geo.area(h) > 0 else h[::-1], 2.2), 1.5), g, 'Blue', 'Badges', offset=3.1, depth=.6)
    word(out, 'P', 12, (0, 872), g, 3.5, 'Letter')


def word(out, string, height, at, surf, lift, material, **k):
    """Letters laid on the front of the scooter, readable from ahead."""
    q, t = text(string, height, **{'bold': .02, **k})
    p, n, a = surf(q * [1, 1] + np.asarray(at, float))
    out.add(p + n * lift, t, n, material, 'Badges')


def build(out):
    floor_strips(out)
    mat(out)
    knobs(out)
    seat_parts(out)
    lamps(out)
    tail_end(out)
    badges(out)
