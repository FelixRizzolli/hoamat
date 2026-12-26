"""Everything that sits on or in the cut body: grille, lamps, trim, mirrors, cabin."""
import json
import os

import numpy as np

import cabin as dashboard
import geo
import outlines as O
import shell
import skin
from geo import shear as F, on_skin, plate, sdf
from skin import smax, smin

D = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'lines.json')))


def full(half):
    """Close a half outline that starts and ends at the middle."""
    h = np.array([p for p in half if p[0] > 0])
    return np.concatenate([h, h[::-1] * [-1, 1]])


def add(out, material, shape, group='Body', both=True):
    out.add(*shape, material, group, both)


def honeycomb(outline, w=75, h=30, gap=7, margin=5):
    """Long hexagons with small diamonds between them, as in the drawing; only whole ones."""
    lo, hi = np.min(outline, 0), np.max(outline, 0)
    cells = []
    for j in range(int((hi[1] - lo[1]) / h * 2) + 3):
        for i in range(-1, int((hi[0] - lo[0]) / w) + 2):
            c = np.array([lo[0] + i * w + (j % 2) * w / 2, lo[1] + j * h / 2])
            a, b, s = w * .5 - gap, h * .5 - gap / 2, h * .42
            hexa = c + np.array([[-a * .98, 0], [-a + s, -b], [a - s, -b], [a * .98, 0], [a - s, b], [-a + s, b]]) * [.62, .62]
            if geo.inside(outline, hexa).all() and geo.distance(outline, hexa).min() > margin:
                cells.append(hexa)
    return cells


def grille(out, pieces):
    ring = full(O.GRILLE)
    hole = full(O.GRILLE_HOLE)
    nose = on_skin('front', hi=-500)
    add(out, 'Paint', plate(geo.inset(ring, 1), nose, [hole], offset=-3, depth=22, bevel=3, step=30), both=False)
    cells = [F(c) for c in D['grille']]
    outer = geo.inset(hole, -6)
    add(out, 'Trim', plate(outer, nose, cells, offset=-20, depth=26, bevel=2.2, grid=60, step=40, taper=1.5), both=False)
    out.well(pieces['grille'], 'Liner', 62)
    # sensor boxes left and right of the rings
    box = F(geo.smooth([(258, 584), (350, 584), (350, 640), (258, 640)], 5))
    add(out, 'Trim', plate(box, nose, offset=-10, depth=14, bevel=4, grid=40))
    frame = F(geo.smooth([(240, 570), (368, 570), (376, 652), (232, 652)], 8))
    add(out, 'Trim', plate(frame, nose, [box], offset=-17, depth=12, bevel=3, step=30))
    # lower air slot
    out.well(pieces['low'], 'Liner', 38)
    lip = full(geo.smooth([(-5, 239), (497, 236), (640, 229), (772, 200), (779, 192), (772, 186), (612, 212), (512, 221), (-5, 225)], 3))
    lipsurf = on_skin('front', lambda x, y, z: skin.field(x, y, np.maximum(z, 246)), hi=-300)
    add(out, 'Silver', plate(lip, lipsurf, offset=3, depth=46, bevel=3, step=25, grid=60), both=False)
    # side intakes with the bright blade
    cells = [F(c) for c in D['intake']]
    at = on_skin('front', hi=-300)
    add(out, 'Plastic', plate(geo.inset(O.INTAKE, 1), at, cells, offset=-34, depth=22, bevel=2, grid=50, step=25), both=True)
    out.well(pieces['intake'], 'Liner', 64)
    add(out, 'Silver', plate(O.BLADE, at, offset=1, depth=30, bevel=3, step=25, grid=40))
    for y, z in ((183, 352),):
        add(out, 'Trim', plate(geo.superellipse(y, z, 9, 9, 16), nose, offset=1.0 if y > 400 else -14, depth=8, bevel=1.5))


def lamps(out, pieces):
    at = on_skin('front', hi=-300, square=True)
    out.well(pieces['lamp'], 'LampBowl', 62)
    low = lambda y: np.interp(y, [497, 553, 775, 853], [722, 692, 714, 726])
    up = lambda y: np.interp(y, [502, 603, 667, 790, 800, 860], [721, 735, 716, 732, 768, 778])
    band = [(y, low(y)) for y in (505, 553, 660, 775, 850)] + [(y, up(y)) for y in (856, 802, 792, 667, 603, 508)]
    add(out, 'LampBowl', plate(F(band), at, offset=-30, depth=20, step=20))
    y = 520
    while y < 846:                                  # the light signature: slanted bars
        l, u = low(y) + 2, up(y + 8) - 2
        if u - l > 6:
            s = (u - l) * .42
            bar = [(y, l), (y + 11, l), (y + 11 + s, u), (y + s, u)]
            add(out, 'LampLight', plate(F(bar), at, offset=-20, depth=12, bevel=1.2))
        y += 23
    turn = np.linspace(530, 846, 22)                 # indicator: a narrow strip under the bars
    add(out, 'LampAmber', plate(F(np.concatenate([np.stack([turn, low(turn) - 3.5], 1), np.stack([turn, low(turn) + .5], 1)[::-1]])), at, offset=-18, depth=12, bevel=.8, step=20))
    chrome = [(515, 717), (555, 689), (775, 710), (853, 722), (853, 718), (775, 706), (553, 684), (508, 715)]
    add(out, 'Chrome', plate(F(chrome), at, offset=-15, depth=25, step=20))
    for k, poly in enumerate(D['lamp'][:4]):
        lo, hi = np.min(poly, 0), np.max(poly, 0)
        q = geo.smooth([(lo[0], lo[1]), (hi[0], lo[1]), (hi[0], hi[1]), (lo[0], hi[1])], 7)
        add(out, 'Chrome', plate(F(q), at, [F(geo.inset(q, 3))], offset=-26, depth=20))
        add(out, 'Trim', plate(F(geo.inset(q, 3)), at, offset=-36, depth=6, bevel=2))
        c = (lo + hi) / 2
        r = min(hi - lo) * .40
        add(out, 'LampClear', plate(F(geo.superellipse(*c, r, r, 24)), at, offset=-27, depth=9, bevel=r * .45))
    for q in ([(600, 700), (640, 703), (640, 662), (622, 660), (596, 672)],):
        add(out, 'LampBowl', plate(F(q), at, offset=-24, depth=20, bevel=4))
    edge = geo.inset(O.LENS_FRONT, 5)
    add(out, 'Plastic', plate(edge, at, [geo.inset(edge, 6)], offset=-6, depth=54, step=25))
    # rear lamps
    at = on_skin('rear', square=True)
    out.well(pieces['tail'], 'LampBowl', 34)
    tail = lambda pts, off, mat='LampRedLight', d=8: add(out, mat, plate(F(geo.smooth(pts, 3)), at, offset=off, depth=d, bevel=1.5, step=18))
    for y in range(428, 745, 37):                    # row of light blocks between dark cells
        tail([(y, 836), (y + 17, 836), (y + 17, 873), (y, 873)], -10, d=10)
    tail([(350, 890), (372, 874), (752, 871), (752, 889)], -8)
    tail([(424, 838), (612, 833), (750, 828), (750, 833), (612, 839), (424, 843)], -8)
    tail([(430, 824), (612, 820), (750, 815), (750, 822), (612, 827), (430, 831)], -8, 'LampAmber')     # indicator
    tail([(420, 922), (612, 931), (735, 938), (735, 943), (612, 937), (430, 927)], -8)
    tail([(354, 871), (412, 871), (412, 848)], -9, 'LampClear')
    tail([(318, 912), (318, 893), (742, 892), (712, 910)], 1.5, 'Trim', 10)
    # the thick bright bow at the outer end, seen from the side
    at = on_skin('side', square=True)
    bow = [(3592, 957), (3642, 957), (3700, 893), (3790, 890), (3790, 874), (3722, 872), (3752, 838), (3800, 836), (3800, 826), (3700, 824)]
    add(out, 'LampRedLight', plate(geo.smooth(bow, 5), at, offset=-9, depth=10, bevel=2, step=20, grid=20))


def rings(out, view, z, pitch, radius, width, x_off):
    s = 1 if view == 'front' else -1
    for k in range(4):
        c = (k - 1.5) * pitch
        o = geo.superellipse(c, z, radius, radius, 56)
        lift = 0.5 if k % 2 else 0
        add(out, 'Chrome', plate(o, on_skin(view, hi=-500 if s > 0 else None),
                                 [geo.superellipse(c, z, radius - width, radius - width, 56)], offset=x_off + lift, depth=9 + lift, bevel=2.6),
            'Badges', both=False)


def script(out, material, text, surf, at, height, offset, mirror=1, group='Badges', shear=0.0, spacing=1.0, bold=0.0, stretch=1.0):
    v, t = geo.lettering(text, height, shear, spacing, bold)
    p, n, ax = surf(v * [mirror * stretch, 1] + at)
    out.add(p + ax * offset, t, n, material, group, False)


def rs_badge(out, view, at, h):
    """Red slanted field and the letters RS 6. The drawing's y runs to the car's left."""
    s = on_skin(view, hi=-500 if view == 'front' else None)
    m = 1 if view == 'front' else -1                  # text runs to the right for the person in front of it
    y, z = at
    q = np.array([(-1.15, -.5), (.1, -.5), (.62, .5), (-.6, .5)]) * h * [m, 1] + [y - m * 2.0 * h, z]
    add(out, 'BadgeRed', plate(q, s, offset=4, depth=6, bevel=.8), 'Badges', both=False)
    script(out, 'Chrome', 'RS 6', s, (y + m * h * .55, z), h * .92, 4.3, m, shear=.35, bold=.02, stretch=1.35)


def number_plate(out, surf, mirror, front, text='XC 582 RN'):
    """Italian plate of today with an invented number of a series far from being issued. mirror: 1 = front."""
    w, h, band, k = (180, 55, 34, .62) if front else (260, 55, 40, .88)
    put = lambda mat, s: add(out, mat, s, 'Plates', both=False)
    write = lambda mat, s, at, high, off, wide=1.0: script(out, mat, s, surf, at, high, off, mirror, 'Plates', stretch=wide)
    q = geo.smooth([(-w, -h), (w, -h), (w, h), (-w, h)], 9)
    put('PlateBlack', plate(geo.inset(q, -5), surf, offset=2, depth=14, bevel=2))
    put('Plate', plate(q, surf, offset=4, depth=5, bevel=1))
    left, right = -mirror * (w - 5 - band / 2), mirror * (w - 5 - band / 2)
    for x in (left, right):
        put('PlateBlue', plate(geo.smooth([(x - band / 2, -h + 5), (x + band / 2, -h + 5), (x + band / 2, h - 5), (x - band / 2, h - 5)], 4), surf, offset=4.4, depth=1))
    for i in range(12):                              # ring of stars, country, year, province
        put('PlateYellow', plate(geo.superellipse(left + 11.5 * np.cos(i * np.pi / 6), 22 + 11.5 * np.sin(i * np.pi / 6), 1.9, 1.9, 6), surf, offset=4.8, depth=.3))
    ring = geo.superellipse(right, 22, 14, 14, 28)
    put('PlateYellow', plate(ring, surf, [geo.superellipse(right, 22, 12.4, 12.4, 28)], offset=4.8, depth=.3))
    write('Plate', 'I', (left, -28), 22, 4.8)
    write('PlateYellow', '19', (right, 22), 11, 4.8)
    write('Plate', 'BZ', (right, -28), 17, 4.8)
    x = np.array([-118, -82, -40, -4, 32, 76, 112]) * .98 if front else np.array([-186, -132, -62, -9, 44, 111, 168]) + 9.
    for c, u in zip(text.replace(' ', ''), x):
        write('PlateBlack', c, (mirror * u, 0), 77, 4.7, k)


def badges(out):
    rings(out, 'front', geo.shear([(0, 633)])[0][1], 61, 45, 8.5, 6)
    rings(out, 'rear', geo.shear([(0, 975.5)])[0][1], 44.5, 32, 5.5, 5)
    rs_badge(out, 'front', (-452, 634), 21)
    rs_badge(out, 'rear', (500, 758), 26)
    x = skin.NOSE(460.0) - 6
    number_plate(out, plane(x, 452, 0, -1), 1, True)
    number_plate(out, plane(float(skin.TAIL(800.0) - skin.PLATE(800.0)) + 19, 800, -.12, 1), -1, False)


def plane(x, z, lean, facing):
    """Upright sheet at xa = x whose top leans by lean; facing -1 looks forward, 1 backward."""
    n = np.array([facing, 0, -facing * lean]) / np.hypot(1, lean)

    def surf(q):
        k = np.tile(n, (len(q), 1))
        return np.stack([x + q[:, 1] * lean, q[:, 0], z + q[:, 1]], 1), k, k
    return surf


def rear(out, pieces):
    f = lambda x, y, z: skin.field(x, y, np.maximum(z, 345))
    at = on_skin('rear', f)
    inner = O.DIFFUSER_IN
    # one band from the left foot over both exhausts to the right foot
    top_l, bot_l = O.DIFFUSER_OUT[1:], inner[1:]
    band = np.concatenate([(top_l * [-1, 1])[::-1], top_l, bot_l[::-1], bot_l * [-1, 1]])
    add(out, 'Silver', plate(band, at, offset=6, depth=70, bevel=5, step=25, grid=45), both=False)
    mesh = geo.inset(full(O.MESH_CENTRE), -6)
    add(out, 'Trim', plate(mesh, at, honeycomb(mesh, 74, 34, 5), offset=-22, depth=20, bevel=1.5, grid=60, step=30), both=False)
    bay = O.DIFFUSER_IN[2:]
    bay = np.concatenate([bay, [(816, 255), (330, 255), (330, 344)]])
    ex, ez, a, b = O.EXHAUST
    ez = geo.shear([(ex, ez)])[0][1]
    pipe = geo.superellipse(ex, ez, a + 13, b + 13, 64, 2.2)
    cells = [c for c in honeycomb(bay, 74, 34, 5) if geo.sdf(pipe, c, 300).min() > 7]
    add(out, 'Trim', plate(geo.inset(bay, -5), at, [pipe] + cells, offset=-24, depth=20, bevel=1.5, grid=60, step=30))
    add(out, 'Reflector', plate(O.REFLECTOR, at, offset=-8, depth=18, bevel=2, step=30))
    out.well(pieces['diffuser'], 'Liner', 95)
    # oval tail pipes
    x0 = float(geo.drop('rear', [(ex, 345.)], f=f)[0, 0])

    def ring(x, k):
        q = geo.superellipse(0, 0, a - 3 + k, b - 3 + k, 64, 2.2)
        return np.stack([np.full(64, x) - q[:, 1] * .12, ex + q[:, 0], ez + q[:, 1]], 1)
    prof = [(-170, 0), (-6, 0), (0, -2), (2, -5), (0, -8), (-10, -10), (-160, -14)]
    R = [ring(x0 - 40 + x, k) for x, k in prof]
    P, T, N, k = [], [], [], 0
    c = np.array([0, ex, ez])
    for i in range(len(R) - 1):
        for r in (R[i], R[i + 1]):
            d = (r - c) * [0, 1, 1] / [1, a * a, b * b]
            d /= np.linalg.norm(d, axis=1)[:, None]
            dx, dk = prof[i + 1][0] - prof[i][0], prof[i + 1][1] - prof[i][1]
            m = d * dx + np.array([1, 0, 0]) * -dk
            P.append(r)
            N.append(m / np.linalg.norm(m, axis=1)[:, None])
        j, j2 = np.arange(64), (np.arange(64) + 1) % 64
        T.append(np.concatenate([np.stack([j, j2, j2 + 64], 1), np.stack([j, j2 + 64, j + 64], 1)]) + k)
        k += 128
    add(out, 'Exhaust', (np.concatenate(P), np.concatenate(T), np.concatenate(N)))
    q = geo.superellipse(ex, ez, a - 12, b - 12, 40, 2.2)
    add(out, 'Liner', plate(q, plane(x0 - 120, 0, 0, 1), depth=2))
    # black lower edge between and around the pipes
    low = [(-1, 338), (322, 338), (400, 330), (500, 318), (516, 300), (560, 264), (690, 262), (745, 292), (790, 268), (840, 236), (803, 249), (-1, 247)]
    low = full(F(low))

    def lean(q):
        p, n, ax = at(q)
        p = p.copy()
        p[:, 0] -= np.maximum(345 - p[:, 2], 0) * 1.5
        n = np.tile([.55, 0, -.83], (len(q), 1))
        return p, n, ax
    add(out, 'Plastic', plate(low, lean, offset=-26, depth=90, bevel=4, step=40, grid=70, back=True), both=False)
    for y in (100, 235):
        fin = [(y, 250), (y + 7, 250), (y + 7, 336), (y, 336)]
        add(out, 'Plastic', plate(fin, lean, offset=-10, depth=40, bevel=1.5))


def sides(out):
    flat = lambda q: (np.stack([q[:, 0], np.full(len(q), 925.0), q[:, 1]], 1), np.tile([0, 1., 0], (len(q), 1)), np.tile([0, 1., 0], (len(q), 1)))
    add(out, 'Silver', plate(O.SILL_BLADE, flat, offset=15, depth=60, bevel=4, step=80))
    at = on_skin('side')
    for h in (O.HANDLE_FRONT, O.HANDLE_REAR):
        cup = geo.superellipse(h[:, 0].mean() + 5, h[:, 1].mean() - 13, 78, 32, 40, 2.4)
        # finely divided and clear of the skin, which is round here and came through
        add(out, 'Trim', plate(cup, at, offset=1.6, depth=3, step=8, grid=10))
        base = at

        def surf(q, h=h):
            p, n, ax = base(q)
            lo, hi = h[:, 0].min(), h[:, 0].max()
            t = np.clip((q[:, 0] - lo) / (hi - lo), 0, 1)
            p = p.copy()
            p[:, 1] += 10 * (1 - (2 * t - 1) ** 2)
            return p, n, ax
        add(out, 'Paint', plate(h, surf, offset=21, depth=15, bevel=7, step=16, grid=24, back=True))
        mid = h[:, 1].mean() - 6
        q = [(h[:, 0].min() + 25, mid - 4), (h[:, 0].max() - 25, mid), (h[:, 0].max() - 25, mid + 4), (h[:, 0].min() + 25, mid)]
        add(out, 'ChromeMatt', plate(q, surf, offset=21.6, depth=4, step=20))
    # small lamp in the front bumper corner, sensors
    for x, z in ((-560, 560),):
        add(out, 'Trim', plate(geo.superellipse(x, z, 8, 10, 14), at, offset=1, depth=4, bevel=1))
    for y in (250, 720):
        add(out, 'Trim', plate(geo.superellipse(y, 562, 10, 10, 16), on_skin('rear'), offset=1, depth=4, bevel=1))


def under(out):
    """Closed underside and wheel housings, so that nobody looks through the car."""
    slab = np.array(shell.SLAB[1:-1])
    slab = np.concatenate([slab, slab[::-1] * [1, -1]])
    q, t, _ = geo.triangulate(slab)
    zf = lambda x: np.interp(x, [-900, -400, 2500, 3400, 3860], [205, 178, 172, 215, 262])
    for up, sign in ((0, -1.), (.5, 1.)):
        out.add(np.stack([q[:, 0], q[:, 1], zf(q[:, 0]) + up], 1), t, np.tile([0, 0, sign], (len(q), 1)), 'Plastic', 'Body', False)
    for wheel in (0, 2929):
        a = np.radians(np.linspace(0, 180, 41))
        r = 419 if wheel == 0 else 423
        x, z = wheel + r * np.cos(a), 367 + r * np.sin(a)
        s = geo.drop('side', np.stack([x, z], 1))[:, 1]
        s = np.minimum(np.interp(np.arange(41), np.nonzero(s > 800)[0], s[s > 800]) - 5, 948)      # up to the skin, not through it
        foot = {}
        for end in (1, -1):                               # down behind the edge of the body, then inwards to the floor
            at, y = wheel + end * r, np.arange(600, 1000, 2.)
            rows = []
            for h in np.arange(330., 170, -10):
                q = np.stack([np.full(len(y), float(at)), y, np.full(len(y), h - 14)], 1)
                hit = y[skin.field(*q.T) < 0]
                if not len(hit):
                    break
                rows.append((at, min(hit.max() - 14, 940), h))
            slab_x = wheel + end * (440 if wheel == 0 or end < 0 else 451)
            rows.append((slab_x, 785. if wheel and end > 0 else 835., float(zf(slab_x))))
            foot[end] = np.array(rows)
        x, s, z = (np.concatenate([foot[1][::-1, k], v, foot[-1][:, k]]) for k, v in ((0, x), (1, s), (2, z)))
        m = len(x)
        j, a = np.arange(m - 1), np.arctan2(np.maximum(z - 367, 0), x - wheel)
        for d, side, sign in ((0, 610, 1.), (.5, 609.5, -1.)):       # seen from the wheel and from the cabin
            n = np.stack([-np.cos(a), 0 * a, -np.sin(a)], 1) * sign
            X, Z = x + d * np.cos(a), z + d * np.sin(a)
            P = np.concatenate([np.stack([X, np.full(m, float(side)), Z], 1), np.stack([X, s, Z], 1)])
            out.add(P, np.concatenate([np.stack([j, j + 1, j + m + 1], 1), np.stack([j, j + m + 1, j + m], 1)]), np.concatenate([n, n]), 'Liner')
            c = np.concatenate([[[wheel, side, 367]], np.stack([X, np.full(m, float(side)), Z], 1)])
            f = np.concatenate([np.stack([0 * j, j + 1, j + 2], 1), [[0, m, 1]]])
            out.add(c, f, np.tile([0, sign, 0], (m + 1, 1)), 'Liner')


def mirrors(out):
    front = F([(836, 1052), (838, 1097), (846, 1113), (860, 1123), (892, 1122), (936, 1116), (970, 1108), (1011, 1094), (1055, 1067), (1062, 1056),
               (1058, 1036), (1040, 1022), (990, 1008), (930, 1000), (870, 998), (842, 1014)])
    sil = np.array([(790, 1052), (800, 1066), (868, 1111), (922, 1131), (940, 1130), (958, 1121), (980, 1099), (995, 1072), (1003, 1024), (994, 994),
                    (890, 990), (819, 1002), (795, 1026)])

    def f(x, y, z):
        s = np.shape(x)
        q = np.stack([np.ravel(y), np.ravel(z)], 1)
        r = np.stack([np.ravel(x) - np.clip((np.ravel(y) - 850) * .22, 0, 60) * np.clip((960 - np.ravel(x)) / 150, 0, 1), np.ravel(z)], 1)
        a, b = sdf(geo.smooth(front, 10), q, 400).reshape(s), sdf(geo.smooth(sil, 10), r, 400).reshape(s)
        g = smax(a, b, 34)
        return smax(g, x - 990, 6)
    p, t, n = geo.blob(f, (780, 825, 980), (1010, 1070, 1140), 7, relax=8)
    m = geo.Mesh(p, t)
    back = m.split(lambda q: 986.5 - q[:, 0])
    low = m.split(lambda q: q[:, 2] - 1050 - (q[:, 0] - 800) * .02)
    back = m.p[m.t].mean(1)[:, 0] > 986.5
    k = geo.mesh_normals(m.p, m.t)
    k = k * np.sign((k[:len(n)] * n).sum())
    for mat, i in (('Silver', ~low & ~back), ('Trim', low | back)):
        out.add(m.p, m.t[i], k, mat)
    q = geo.smooth([(862, 1022), (1026, 1034), (1038, 1060), (995, 1086), (935, 1103), (872, 1106), (858, 1094)], 14)
    add(out, 'Mirror', plate(F(q), plane(991, 0, 0, 1), offset=1.5, depth=5, bevel=1, back=True))
    foot = [(870, 800, 1000), (880, 822, 1006), (892, 850, 1016), (900, 885, 1026)]
    add(out, 'Trim', geo.tube(foot, [46, 40, 36, 34], 14, flat=.5))
    # black triangle where the mirror meets the window
    add(out, 'Trim', plate(geo.smooth([(640, 1008), (730, 1012), (800, 1016), (800, 1086), (770, 1066)], 5), on_skin('side'), offset=0, depth=4, bevel=1.5, step=30))


def roof(out):
    x = np.linspace(1428, 3044, 46)
    lo = np.interp(x, [1420, 1454, 1542, 1665, 1870, 2076, 2325, 2589, 2857, 2968, 3051], [1424, 1426, 1447, 1460, 1470, 1472, 1468, 1457, 1438, 1425, 1414])
    hi = np.interp(x, [1420, 1448, 1493, 1609, 1827, 2073, 2423, 2807, 2929, 2994, 3051], [1430, 1443, 1458, 1475, 1489, 1493, 1485, 1465, 1453, 1441, 1420])
    y = np.interp(x, [1420, 1669, 1995, 3002, 3051], [584, 564, 552, 536, 534])
    end = np.minimum(1, np.minimum(x - 1415, 3058 - x) / 60) ** .5
    path = np.stack([x, y, (lo + hi) / 2 + 2], 1)
    P, T, N = geo.tube(path, 1.0, 14)
    k = len(x)
    a = np.linspace(0, 2 * np.pi, 14, endpoint=False)
    # own section: wide foot, rounded top
    rows = []
    for i in range(k):
        c, s = np.cos(a), np.sin(a)
        w, h = 17 * end[i], (hi[i] - lo[i]) / 2 + 2
        rows.append(path[i] + np.stack([0 * a, np.sign(c) * np.abs(c) ** .7 * w - s * h * .35, np.sign(s) * np.abs(s) ** .7 * h], 1))
    P[:k * 14] = np.concatenate(rows)
    P[k * 14:k * 14 + 14], P[k * 14 + 14:k * 14 + 28] = rows[0], rows[-1]
    N = geo.mesh_normals(P, T)
    c = np.repeat(path, 14, 0)
    s = np.sign(((P[:k * 14] - c) * N[:k * 14]).sum())
    add(out, 'ChromeMatt', (P, T, N * s))

    # roof spoiler
    prof = np.array([(3060, 1452), (3166, 1447), (3300, 1431), (3418, 1414), (3434, 1398), (3414, 1383), (3300, 1356), (3190, 1334), (3060, 1390)])
    prof = geo.smooth(prof, 6)
    tipz = lambda y: np.interp(np.abs(y), [0, 283, 520, 561, 588, 620], [0, 8, 27, 42, 74, 125]) * .8

    def f(x, y, z):
        s = np.shape(x)
        bow = np.interp(np.abs(y), [0, 200, 400, 520, 590, 640], [0, 7, 28, 52, 95, 170])
        q = np.stack([np.ravel(x + bow * np.clip((x - 3060) / 200, 0, 1)), np.ravel(z + tipz(y) * .55)], 1)
        a = sdf(prof, q, 400).reshape(s)
        b = np.abs(y) - (612 - (z - 1340) * .32 - np.clip(x - 3166, 0, 300) * .06)
        return smax(a, b, 22)
    p, t, n = geo.blob(f, (3055, -640, 1310), (3440, 640, 1455), 13, relax=20)
    c = p[t].mean(1)
    lower = (n[t].mean(1)[:, 2] < -.5)
    out.add(p, t[~lower & (c[:, 0] > 3095)], n, 'Paint', both=False)
    out.add(p, t[lower], n, 'Trim', both=False)
    add(out, 'LampRed', plate(geo.smooth([(-150, 1384), (150, 1384), (150, 1394), (-150, 1394)], 3), plane(3426, 0, 0, 1), depth=8), both=False)
    # aerial
    z0 = float(geo.drop('top', [(2950, 0.)])[0, 2])

    def fin(x, y, z):
        u = (x - 2890) / 125
        h = np.interp(u, [0, .15, .45, .75, .93, 1, 1.05], [0, 12, 34, 56, 64, 58, 0])
        v = np.clip((z - z0 + 8) / 72, 0, 1)
        w = 19 * np.sqrt(np.clip(u * 1.02, 0, 1)) * (1 - v) ** .8 + 3.2
        return smax(smax((np.abs(y) - w) * .9, (z - z0 - h) * .8, 6), np.maximum(x - 3014 + (z - z0) * .12, 2888 - x), 5)
    add(out, 'Paint', geo.blob(fin, (2880, -26, z0 - 8), (3020, 26, z0 + 70), 3.5, relax=5), both=False)


def wipers(out):
    glass = on_skin('front', lo=300, hi=1500)

    def arm(pts, w, mat='Plastic', off=7, view=glass):
        p, n, ax = view(F(geo.resample(pts, 40, False)))
        add(out, mat, geo.tube(p + n * off, w, 6, flat=.7), both=False)
    for a, b, c in (((660, 1004), (400, 1020), (-60, 1022)), ((60, 1004), (-250, 1020), (-640, 1014))):
        arm([a, b], 8, off=12)
        arm([b, ((b[0] + c[0]) / 2, (b[1] + c[1]) / 2)], 5, off=12)
        arm([(b[0] + 190, b[1] - 10), b, c], 5.5, 'Rubber', 5)
    back = on_skin('rear')
    p, n, ax = back(F(geo.resample([(4, 1108), (150, 1106), (314, 1104)], 30, False)))
    add(out, 'Plastic', geo.tube(p + n * 13, np.linspace(14, 6, len(p)), 8, flat=.6), both=False)
    add(out, 'Plastic', plate(F(geo.superellipse(2, 1108, 24, 24, 24)), back, offset=26, depth=26, bevel=5), both=False)


def cabin(out):
    """Simple but complete interior: seen through tinted glass."""
    box = lambda x, y, z, c, h, r: np.sqrt(sum(np.maximum(np.abs(a - b) - (k - r), 0) ** 2 for a, b, k in zip((x, y, z), c, h))) - r
    dashboard.build(out)
    # inner lining: a copy of the body skin further in
    # Thin behind pillars and roof, thick in the doors and the tail; open at the glass and round the wheel housings.
    m = shellmesh()
    m = geo.Mesh(m.p.copy(), m.t.copy())
    m.refine(lambda a, b, l: (l > 36) & (np.abs(shell.r_clear((a + b) / 2) + 6) < l * .6), skin.project, 5)      # a clean edge round the glass
    m = m.take(~m.split(lambda p: shell.r_clear(p) + 6, .5))
    m = m.take(~m.split(lambda p: np.where(p[:, 0] < 1500, 1e3, np.hypot(p[:, 0] - skin.WHEELBASE, p[:, 2] - 367) - 424)))
    m = m.take(~m.split(lambda p: p[:, 2] - np.where(p[:, 0] < 2512, 325, np.where(p[:, 0] < 3345, 625, 692))))
    m = m.take(~m.split(lambda p: np.where(p[:, 2] > 985, 1e3, p[:, 0] - 540)))
    m = m.take(~m.split(lambda p: shell.r_cowl(p) - 12))
    c = m.p[m.t].mean(1)
    m = m.take(((skin.normals(c)[:, 2] > -.5) | (c[:, 2] > 640)) & (c[:, 0] > 440))
    n = skin.normals(m.p)
    x, z = m.p[:, 0], m.p[:, 2]
    # in the doors straight across, so that the edges of the lining follow the outline of the door
    level = (skin.step(z, 1015, 950) * (1 - skin.step(x, 3480, 3700)))[:, None]
    way = n * (1 - level) + np.array([0, 1.0, 0]) * level
    p = m.p - way * (16 + skin.step(z, 1015, 950) * (79 - 27 * skin.step(x, 3700, 3950)))[:, None]
    q, t, k = shell.flange(m, 24, top=5, skip=lambda a, b: (shell.r_clear((a + b) / 2) > -3) | ((a[:, 1] < 40) & (np.abs(a - b)[:, 1] < np.abs(a - b)[:, 0])))
    out.add(q, t, k, 'Interior', at=skin.project(q, steps=5))     # closes the edge round the glass
    k = geo.mesh_normals(p, m.t)
    k = -k * np.sign((k * n).sum())
    high = m.p[m.t][:, :, 2].mean(1) > 985              # pillars and roof in soft suede
    for part, mat in ((high, 'Alcantara'), (~high, 'Interior')):
        i, t = np.unique(m.t[part], return_inverse=True)
        out.add(p[i], t.reshape(-1, 3), k[i], mat, at=m.p[i])
    for z, pts in ((330., [(480, 835), (2512, 835)]), (640., [(2512, 700), (2512, 640), (3345, 640), (3345, 800), (3640, 740), (3800, 600)])):
        q, t, _ = geo.triangulate(np.concatenate([pts, np.array(pts)[::-1] * [1, -1]]))
        out.add(np.stack([q[:, 0], q[:, 1], np.full(len(q), z)], 1), t, np.tile([0, 0, 1.], (len(q), 1)), 'Interior', 'Body', False)
    add(out, 'Interior', plate([(-835, 330), (835, 330), (835, 640), (-835, 640)], plane(2512, 0, 0, -1), depth=0), both=False)
    # firewall under the windscreen and inner mirror
    q = [(-760, 300), (760, 300), (760, 985), (-760, 985)]
    add(out, 'Interior', plate(q, plane(520, 0, 0, 1), depth=4), both=False)
    add(out, 'Plastic', plate(geo.smooth([(-85, 1310), (85, 1310), (110, 1372), (-110, 1372)], 14), on_skin('front', lo=500, hi=1500), offset=-8, depth=40, bevel=4, grid=50), both=False)


_cache = []


def shellmesh():
    if not _cache:
        p, q = skin.body_mesh(84.0)
        m = geo.Mesh(p, np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]))
        _cache.append(m.take(p[m.t][:, :, 1].min(1) > -1))
    return _cache[0]


def steps(out, pieces):
    import time
    for f, a in ((grille, 1), (lamps, 1), (badges, 0), (rear, 1), (sides, 0), (under, 0), (mirrors, 0), (roof, 0), (wipers, 0), (cabin, 0)):
        t, n = time.time(), len(out.items)
        f(out, pieces) if a else f(out)
        if f is cabin:
            out.items[n:] = [(*i[:4], 'Interior', i[5]) for i in out.items[n:]]
        print(f'cut {f.__name__}: {time.time() - t:.1f} s, {sum(len(i[1]) for i in out.items[n:])} triangles', flush=True)
