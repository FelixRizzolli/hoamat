"""Everything below bed and cab: frame, engine, rear and front suspension, mudguards, tanks, spare wheel, cables."""
import numpy as np

import geo
import skin
from cab import logo
from kit import arr, bend, box, circle, coil, frame_to, grid, letters, moved, plane, rod, rot, rrect, slab, turned
from wheels import wheel


def bellows(a, b, r0, r1, n, depth=5):
    """Rubber boot from a (radius r0) to b (radius r1)."""
    a, b = arr(a), arr(b)
    l = np.linalg.norm(b - a)
    s = np.linspace(0, 1, n * 6 + 1)
    r = r0 + (r1 - r0) * s + depth * np.abs(np.sin(s * n * np.pi)) ** .8
    prof = [(0, 0)] + [(u, v * l) for u, v in zip(r, s)] + [(0, l)]
    return turned(prof, a, b - a, 28, 75)


def cable(out, pts, r, mat='RubberSeal', group='Body', n=7, both=False):
    out.add(*geo.tube(bend(pts, 90, 7), r, n), mat, group, both)


def frame(out):
    out.solid(box((-150, 0, 312), (560, 256, 164), 8), 'PaintUnder')
    for s in (1, -1):                                             # pressed stiffeners on the beam
        for x in (-330, -120, 40):
            out.solid(box((x, s * 128, 312), (120, 7, 100), 3, 18, 1), 'PaintUnder')
        out.solid(box((-150, s * 128, 398), (560, 40, 5), 1.5), 'PaintUnder')
        out.solid(box((-150, s * 128, 233), (560, 40, 5), 1.5), 'PaintUnder')
        # rails up to the bed and the rear frame around the engine
        out.solid(slab([(-430, 235), (-300, 235), (-300, 392), (-560, 530), (-660, 530)], lambda q, h: np.stack([q[:, 0], s * (170 + np.reshape(h, -1)), q[:, 1]], 1), 0, 5, bevel=1), 'Frame')
        out.solid(box((-700, s * 262, 508), (1040, 40, 50), 3), 'Frame')
        for x in (-900, -975):
            out.solid(box((x, s * 262, 380), (26, 34, 250), 3), 'PaintUnder' if x == -900 else 'Frame')
            for z in (300, 350, 400, 450):
                out.add(*turned([(5, 0), (5, .4), (0, .4)], (x - 13.1, s * 262, z), (-1, 0, 0), 12), 'Liner')
        out.solid(box((-937, s * 262, 262), (110, 36, 26), 3), 'Frame')
        out.solid(box((-1130, s * 300, 505), (240, 30, 40), 3), 'Frame')
        # stays of the bumper
        out.solid(slab([(-1100, 500), (-1040, 500), (-1230, 335), (-1306, 335), (-1306, 352)], lambda q, h: np.stack([q[:, 0], s * (322 + np.reshape(h, -1)), q[:, 1]], 1), 0, 4, bevel=.8), 'Frame')
    out.solid(box((-937, 0, 262), (44, 530, 26), 3), 'Frame')
    out.solid(box((-420, 0, 512), (60, 540, 40), 3), 'PaintUnder')


def engine(out):
    A = 'CastAlu'
    # differential and gearbox
    out.solid(box((-560, 0, 232), (190, 150, 128), 16, 26, 1), A)
    out.solid(box((-600, -10, 180), (150, 110, 34), 9, 16), A)
    for x in (-660, -630, -600, -570, -540):
        out.solid(box((x, 0, 236), (5, 164, 118), 1.5), A)
    out.add(*rod((-600, 10, 166), (-600, 10, 152), 11, 6), 'Zinc')
    for y in (-52, 52):
        for x in (-650, -480):
            out.add(*rod((x, y, 200), (x, y, 160), 9, 14), A)
            out.add(*rod((x, y, 161), (x, y, 153), 7, 6), 'Zinc')
    # crankcase and clutch cover
    out.solid(box((-745, 10, 285), (230, 150, 170), 14, 40, 1), A)
    out.add(*turned([(0, 0), (92, 0), (95, 3), (95, 20), (88, 30), (60, 38), (30, 40), (0, 40)], (-760, 84, 290), (0, 1, 0), 44), A)
    for i in range(8):
        a = i * np.pi / 4
        p = arr([-760 + 86 * np.cos(a), 106, 290 + 86 * np.sin(a)])
        out.add(*rod(p, p + [0, 8, 0], 6, 6), 'Zinc')
    # fan housing, black, with its intake grille
    out.add(*turned([(0, 0), (108, 0), (112, 4), (112, 48), (104, 58), (64, 62), (62, 56), (0, 56)], (-760, -66, 300), (0, -1, 0), 48), 'Plastic')
    for i in range(14):
        a = i * TAU14
        d = arr([np.cos(a), 0, np.sin(a)])
        out.solid(moved(box((0, 0, 0), (44, 5, 3), .8, R=rot('y', -np.degrees(a))), arr([-760, -126, 300]) + d * 38), 'Plastic')
    out.add(*rod((-760, -120, 300), (-760, -130, 300), 18, 24), 'Plastic')
    # cylinder with fins below its shroud
    for i in range(9):
        out.solid(box((-860 - i * 11, -10, 330 + i * 4), (4, 118, 112), 1, 16, 0), A)
    out.add(*rod((-840, -10, 322), (-972, -10, 370), 36, 24), A)
    out.solid(box((-905, -28, 392), (150, 150, 34), 10, 18), 'Plastic')
    out.solid(box((-905, -98, 342), (150, 16, 130), 6, 18, 1), 'Plastic')
    out.add(*rod((-970, -10, 370), (-1006, -10, 382), 9, 6), 'Paper')
    cable(out, [(-1006, -10, 382), (-1040, -10, 395), (-1040, 60, 450), (-960, 110, 510)], 4.5)
    # carburettor, corrugated intake hose, air box
    out.solid(box((-840, 78, 408), (70, 56, 70), 8, 12), A)
    out.add(*rod((-840, 78, 440), (-840, 78, 468), 17, 20), 'Zinc')
    h = bend([(-868, 92, 410), (-960, 130, 400), (-1040, 200, 420), (-1030, 215, 520)], 60, 10)
    s = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(h, axis=0), axis=1))])
    t = np.arange(0, s[-1], 3.2)
    h = np.stack([np.interp(t, s, h[:, i]) for i in range(3)], 1)
    out.add(*geo.tube(h, 30 + 4.5 * (np.arange(len(t)) % 4 < 2), 18, up=(0, 1, .3)), 'RubberSeal')
    out.solid(box((-960, 215, 528), (240, 130, 40), 10, 20), 'Plastic')
    # exhaust: pipe with heat shield and flat muffler, its tail pointing down
    out.add(*geo.tube(bend([(-905, -30, 300), (-930, -40, 250), (-920, -120, 240), (-970, -170, 270), (-1040, -118, 330)], 45, 6), 14, 14), 'Frame')
    m = arr([[-1100, -165, 298], [-1100, -160, 298], [-1100, -120, 298], [-1100, 90, 298], [-1100, 135, 298], [-1100, 140, 298]])
    r = arr([28, 44, 52, 52, 44, 28])
    out.add(*geo.tube(m, r, 28, flat=.86), 'Exhaust')
    for y in (-88, 55):
        out.add(*geo.tube(arr([[-1070, y, 338], [-1070, y + 9, 338]]), 54, 28, flat=.86), 'Exhaust')
    out.add(*geo.tube(bend([(-1080, -60, 302), (-1095, -60, 276), (-1135, -60, 264)], 14, 4), 10, 12), 'Zinc')
    for y in (-88, 55):
        out.solid(box((-1048, y + 4, 420), (5, 22, 110), 1.5), 'Frame')
    # mounting arms with rubber blocks
    for s in (1, -1):
        out.solid(box((-760, s * 185, 402), (60, 130, 20), 4), 'Frame')
        out.add(*rod((-760, s * 235, 392), (-760, s * 235, 440), 24, 20), 'RubberSeal')
        out.add(*rod((-760, s * 235, 440), (-760, s * 235, 486), 14, 16), 'Frame')
    out.solid(box((-430, 0, 262), (90, 60, 44), 6), 'Frame')
    # gear cables
    for y, z in ((40, 300), (24, 292), (-30, 306)):
        cable(out, [(-520, y, 262), (-440, y * 1.4, z + 60), (-380, y * 3, z + 112), (-100, y * 4.4, 420), (118, y * 5, 440)], 3.4)


TAU14 = 2 * np.pi / 14


def rear(out):
    out.frame = 'road'
    for s in (1, -1):
        side = lambda y: (lambda q, h: np.stack([q[:, 0], s * (y - .22 * (q[:, 0] + 525) + np.reshape(h, -1)), q[:, 1]], 1))
        o = geo.smooth([(-590, 170), (-500, 150), (-300, 172), (60, 236), (90, 246), (90, 318), (60, 324), (-300, 284), (-500, 272), (-590, 255)], 16, 4)
        out.solid(slab(o, side(452), 0, 32, bevel=5, step=40), 'Frame')
        out.solid(slab(geo.inset(o, 11), side(484), -1, 3, bevel=2, step=40), 'Frame')
        p = side(452)(arr([[-10, 278]]), [0])[0]
        out.add(*rod(p - [0, s * 40, 0], p + [0, s * 34, 0], 20, 24), 'Frame')
        out.add(*rod(p + [0, s * 32, 0], p + [0, s * 42, 0], 9, 6), 'Zinc')
        for x in (-140, -410):
            q = side(486)(arr([[x, 215]]), [0])[0]
            out.add(*turned([(6, 0), (6, .5), (0, .5)], q, (0, s, 0), 12), 'Liner')
        # brake plate, hub, cable
        y = 550 - 46
        out.add(*turned([(20, 8), (60, 8), (84, 5), (94, 1), (95, -4), (95, -10), (90, -10)][::-1], (-525, s * y, 217), (0, -s, 0), 48), 'Frame')
        out.add(*rod((-525, s * (y - 6), 217), (-525, s * (y - 62), 217), 34, 28), 'Frame')
        out.solid(moved(box((0, 0, 0), (66, 7, 16), 2, R=rot('y', 35)), (-556, s * (y - 14), 268)), 'Zinc')
        out.add(*rod((-532, s * (y - 8), 284), (-532, s * (y - 22), 284), 8, 12), 'Zinc')
        for i in range(5):
            a = i * 2 * np.pi / 5
            out.add(*rod((-525 + 58 * np.cos(a), s * (y - 7), 217 + 58 * np.sin(a)), (-525 + 58 * np.cos(a), s * (y - 14), 217 + 58 * np.sin(a)), 6, 6), 'Zinc')
        c = [side(488)(arr([[x, z]]), [6])[0] for x, z in ((30, 330), (-60, 312), (-230, 254), (-420, 178), (-560, 190))]
        out.add(*geo.tube(bend(c + [arr([-590, s * (y - 14), 246])], 40, 5), 4.4, 8), 'Zinc')
        q = side(488)(arr([[-225, 252]]), [4])[0]
        out.solid(moved(box((0, 0, 0), (8, 14, 46), 2), q + [0, 0, 10]), 'Zinc')
        # spring and damper
        a, b = arr([-440, s * 416, 262]), arr([-405, s * 372, 520])
        out.add(*rod(a, a + (b - a) * .55, 17, 20), 'Zinc')
        out.add(*rod(a, b, 8, 14), 'Chrome')
        out.add(*coil(a + (b - a) * .18, a + (b - a) * .96, 40, 6.2, 6.5), 'Frame')
        out.add(*rod(a + (b - a) * .14, a + (b - a) * .18, 47, 28), 'Frame')
        out.solid(box(b, (90, 90, 14), 3), 'Paint')
        # drive shaft and boots
        k0, k1 = arr([-560, s * 74, 238]), arr([-526, s * 440, 218])
        u = (k1 - k0) / np.linalg.norm(k1 - k0)
        out.add(*rod(k0, k1, 11.5, 16), 'Zinc')
        out.add(*rod(k0 - u * 6, k0 + u * 34, 44, 28), 'CastAlu')
        out.add(*bellows(k0 + u * 34, k0 + u * 104, 34, 16, 4), 'RubberSeal')
        out.add(*bellows(k1, k1 - u * 60, 32, 16, 4), 'RubberSeal')
    out.frame = 'body'


ARC = arr([(-767, 338), (-742, 403), (-703, 458), (-671, 495), (-644, 510), (-528, 519), (-403, 517), (-367, 495), (-331, 443), (-304, 400), (-272, 346)])


def guards(out):
    c = geo.resample(geo.smooth(ARC, 26, 5, False), 16, False)
    d = np.gradient(c, axis=0)
    n = np.stack([d[:, 1], -d[:, 0]], 1) / np.hypot(*d.T)[:, None]
    n = n if n[len(n) // 2, 1] > 0 else -n
    # cross-section: distance from the middle, height above the arc
    sec = [(392, 0), (560, 0), (596, -2), (610, -8), (617, -17), (619, -30), (615.5, -30), (613, -18), (607, -11), (595, -5.5), (560, -3.5), (392, -3.5)]
    P = np.stack([np.stack([c[:, 0] + n[:, 0] * h, np.full(len(c), float(y)), c[:, 1] + n[:, 1] * h], 1) for y, h in sec], 1)
    out.solid(grid(P, cv=True), 'Plastic', both=True, angle=40)
    v, t, _ = geo.triangulate(sec)
    for i, s in ((0, -1), (-1, 1)):                               # ends of the thin sheet
        q = np.stack([c[i, 0] + n[i, 0] * v[:, 1], v[:, 0], c[i, 1] + n[i, 1] * v[:, 1]], 1)
        e = arr([d[i, 0], 0, d[i, 1]]) * s
        out.solid((q, t if np.cross(q[t[0, 1]] - q[t[0, 0]], q[t[0, 2]] - q[t[0, 0]]) @ e > 0 else t[:, ::-1]), 'Plastic', both=True, closed=False)
    # fine step along the crease
    e = np.stack([c[:, 0] - n[:, 0] * 28, np.full(len(c), 619.), c[:, 1] - n[:, 1] * 28], 1)
    out.add(*geo.tube(e, 2.6, 8), 'Plastic', both=True)
    # inner wall, closed towards the engine
    w = np.concatenate([c, [(-300, 330), (-330, 360), (-420, 455), (-525, 478), (-640, 455), (-720, 370), (-740, 330)]])
    out.solid(slab(w, plane((0, 392, 0), (1, 0, 0), (0, 0, 1)), 0, 3), 'Plastic', both=True)
    for s in (1, -1):
        a, b = arr([-756, 0, 380]), arr([-836, 0, 172])
        u, h = arr([0, -1., 0]), (a - b) / np.linalg.norm(a - b)
        S = plane(b, u, h)
        L = np.linalg.norm(a - b)
        y = -s * 558
        out.solid(slab(rrect(y, L / 2, 132, L, 6), S, -3, 3, bevel=1.5), 'Plastic')
        out.solid(slab(rrect(y, L / 2 - 16, 106, L - 62, 7), S, 2, 4.4, [rrect(y, L / 2 - 16, 98, L - 70, 5)], bevel=1), 'Plastic')
        hx = circle(y, L / 2 - 18, 46, 6, np.pi / 2)
        out.solid(slab(hx, S, 2, 4.4, [geo.inset(hx, 4)], bevel=.8, seg=1), 'Plastic', 'Badges')
        logo(out, lambda q, h: S(arr(q) * 33 + [y, L / 2 - 18], np.reshape(h, -1) + 2.6), 1.6, 'Plastic', 'Badges')
        for i in range(4):
            out.add(*turned([(5, 0), (4.4, 1.6), (0, 2.4)], S(arr([[y - 48 + i * 32, L - 14]]), [3])[0], np.cross(u, h), 14), 'Chrome')
        for x in (-660, -400):
            out.solid(box((x, s * 480, 528), (36, 180, 6), 1.5), 'Frame')
            out.add(*rod((x, s * 560, 516), (x, s * 560, 540), 6, 6), 'Zinc')


def tanks(out):
    # spare wheel, lying flat
    wheel(out, 'Body', (-142, -232, 440), 1, cap=False, axis=[[1, 0, 0], [0, 0, 1], [0, -1, 0]], spare=True)
    out.solid(box((-142, -232, 398), (470, 34, 6), 2), 'Frame')
    out.add(*rod((-142, -232, 390), (-142, -232, 520), 9, 14), 'Zinc')
    # fuel tank with filler
    out.solid(box((-150, 250, 468), (400, 300, 118), 34, 60), 'Plastic')
    out.solid(box((-150, 250, 470), (408, 308, 7), 2.5, 62), 'Plastic')
    out.add(*geo.tube(bend([(20, 330, 470), (100, 430, 470), (172, 505, 490), (172, 520, 655)], 60, 8), 27, 22, up=(1, .3, 0)), 'Plastic')
    out.add(*turned([(31, 0), (31, 8), (36, 10), (37, 13), (37, 34), (34, 38), (0, 39)], (172, 520, 652), (0, 0, 1), 36), 'Plastic')
    for i in range(12):
        a = i * np.pi / 6
        out.add(*rod((172 + 37 * np.cos(a), 520 + 37 * np.sin(a), 666), (172 + 37 * np.cos(a), 520 + 37 * np.sin(a), 686), 2.6, 8), 'Plastic')
    out.add(*rod((-120, 392, 420), (-120, 392, 400), 11, 14), 'Zinc')
    cable(out, [(-120, 392, 402), (-150, 380, 370), (-330, 300, 372), (-700, 120, 430), (-820, 90, 420)], 5, 'Trim')
    # oil tank
    o = geo.smooth([(94, 452), (206, 452), (222, 478), (222, 585), (196, 602), (150, 612), (94, 606)], 14, 4)
    out.solid(slab(o, lambda q, h: np.stack([q[:, 0], -492 - np.reshape(h, -1), q[:, 1]], 1), 0, 62, bevel=9, seg=4), 'Plastic')
    out.solid(slab(geo.inset(o, 26), lambda q, h: np.stack([q[:, 0], -492 - np.reshape(h, -1), q[:, 1]], 1), 60, 65, bevel=3), 'Plastic')
    out.add(*rod((168, -524, 600), (168, -524, 640), 19, 24), 'Plastic')
    out.add(*turned([(24, 0), (25, 2), (25, 20), (22, 24), (0, 25)], (168, -524, 638), (0, 0, 1), 28), 'Plastic')
    out.solid(box((92, -520, 560), (12, 40, 60), 3), 'Plastic')
    cable(out, [(110, -500, 460), (70, -470, 420), (-60, -330, 385), (-420, -180, 400), (-800, -90, 430)], 3.5, 'Trim')
    # brake hoses and looms between cab and beam
    for i, (y, z, d) in enumerate(((-300, 330, 0), (-250, 350, 40), (-200, 300, -30), (240, 330, 20), (300, 300, -20))):
        cable(out, [(118, y, z + 40), (30, y * 1.05, z + 60 + d), (-120, y * 1.1, z - 10 + d), (-330, y * 1.2, z - 10)], 4, 'Trim' if i % 2 else 'Zinc')
    out.solid(box((-20, -262, 372), (60, 14, 40), 5), 'Paper')


def underside(out):
    """The cab floor from below: pressed ribs, cross members, seams, plugs, brake lines and the wiring loom."""
    z0 = skin.BOTTOM
    F = lambda q, h: np.stack([arr(q)[:, 0], arr(q)[:, 1], z0(arr(q)[:, 0]) - np.reshape(h, -1)], 1)          # height = downwards
    U = 'PaintUnder'
    for s in (1, -1):
        # lengthwise ribs between the cross members
        for y in (150, 226, 302, 378):
            for x0, x1 in ((136 if y < 300 else 152, 236), (318, 508), (590, 790 if y < 300 else 836)):
                if y == 150 and x0 == 590:
                    x1 = 760
                if y == 378 and x1 == 236:                       # chamfered corner of the cab
                    continue
                out.solid(slab(rrect((x0 + x1) / 2, s * y, x1 - x0, 34, 15, 5), F, -3, 7, bevel=6, seg=3, step=60), U, angle=50)
        # cross members, hat section with spot welded feet
        for x in (277, 549):
            out.solid(slab(rrect(x, s * 258, 62, 336, 5, 3), F, -3, 2.2, bevel=.8, seg=1, step=80), U)
            out.solid(slab(rrect(x, s * 256, 40, 326, 8, 3), F, 0, 14, bevel=6, seg=3, step=80), U, angle=50)
            for y in np.arange(110, 425, 39):
                for d in (-25.5, 25.5):
                    out.add(*turned([(3.6, 0), (3, .7), (0, .4)], F(arr([[x + d, s * y]]), [2.1])[0], (0, 0, -1), 8), 'Underseal')
            out.add(*turned([(9, 0), (9, .5), (0, .5)], F(arr([[x, s * 330]]), [13.9])[0], (0, 0, -1), 16), 'Liner')
        # seam along the sill with spot welds, sealed on its inner side
        out.solid(slab(rrect(530, s * 432, 600, 17, 3, 3), F, -3, 3.2, bevel=1, seg=1, step=90), U)
        out.add(*geo.tube(F(np.stack([np.linspace(234, 826, 40), np.full(40, s * 422.5) + 1.2 * np.sin(np.arange(40) * 2.3)], 1), np.full(40, .6)), 3.4, 6), 'Underseal')
        for x in np.arange(246, 826, 40):
            out.add(*turned([(3.4, 0), (2.8, .6), (0, .3)], F(arr([[x, s * 433]]), [3.1])[0], (0, 0, -1), 8), 'Underseal')
        # drain plugs of rubber
        for x, y in ((188, 264), (412, 264), (412, 340), (690, 264), (690, 340)):
            out.add(*turned([(17, 0), (17, 1.5), (15, 3), (11, 3.4), (10, 2), (0, 2)], F(arr([[x, s * y]]), [-.5])[0], (0, 0, -1), 20), 'RubberSeal')
        # jacking plate
        out.solid(slab(rrect(208, s * 372, 56, 40, 5), F, -2, 4.5, [circle(208, s * 372, 11, 16)], bevel=1), U)
    # beam under the middle, joined to the box girder behind the cab
    out.solid(slab(geo.smooth([(112, -96), (770, -78), (792, -40), (792, 40), (770, 78), (112, 96)], 12), F, -3, 15, bevel=6, seg=3, step=80), U, angle=50)
    for x in np.arange(170, 760, 98):
        out.solid(slab(rrect(x, 0, 58, 96, 14, 4), F, 14, 18, bevel=3, seg=2), U, angle=50)
    for x in (220, 612):
        out.add(*turned([(13, 0), (13, 5), (11, 7), (0, 7)], F(arr([[x, 62]]), [14.5])[0], (0, 0, -1), 6), 'Zinc')
    # box girder: ribs, seam and access holes in its lower side at z = 230
    G = lambda q, h: np.stack([arr(q)[:, 0], arr(q)[:, 1], 230 - np.reshape(h, -1)], 1)
    for x in (-372, -286, -200, -114, -28, 58):
        out.solid(slab(rrect(x, 0, 46, 168, 16, 4), G, -2, 5, bevel=4, seg=2), U, angle=50)
    for x in (-329, -157, 15):
        out.add(*turned([(21, 0), (21, 1.6), (18, 2.4), (17, .5), (0, .5)], (x, 0, 230), (0, 0, -1), 24), 'Liner')
    for s in (1, -1):
        out.add(*geo.tube(arr([(x, s * (118 + .8 * np.sin(i * 1.9)), 229.6) for i, x in enumerate(np.linspace(-420, 116, 34))]), 3.2, 6), 'Underseal')
        for x in np.arange(-410, 110, 47):
            out.add(*turned([(3.4, 0), (2.8, .7), (0, .4)], (x, s * 142, 230.4), (0, 0, -1), 8), 'Underseal')
    # brake lines, hand brake cable and loom with their clips
    down = lambda pts, h: F(arr(pts), np.full(len(pts), float(h)))
    for y, r, h, m in ((-106, 2.7, 6, 'Zinc'), (-115, 2.7, 6, 'Zinc'), (107, 4.2, 7, 'Trim'), (120, 7, 9, 'RubberSeal')):
        o = np.sign(y) * 30
        a = down([(772, y), (604, y), (120, y + o * .1)], h + 14 if abs(y) < 120 else h + 12)
        k = np.stack([np.interp(np.linspace(772, 120, 14)[::-1], a[::-1, 0], a[::-1, i])[::-1] for i in range(3)], 1)
        k[:, 2] = z0(k[:, 0]) - h - (14 if abs(y) < 120 else 12)
        out.add(*geo.tube(np.concatenate([k, bend([k[-1], (60, y + o * 1.0, 252), (-60, y + o * 1.1, 262), (-330, y + o * 1.1, 262), (-420, y + o * 3.4, 300)], 40, 6)[1:]]), r, 8), m)
    for x in (180, 372, 470, 690):
        for y in (-110, 113):
            out.solid(slab(rrect(x, y, 13, 40 if y > 0 else 32, 3), F, 12, 23 + (y > 0) * 2, bevel=2, seg=1), 'Zinc')
    out.solid(box((-60, -141, 262), (15, 20, 28), 2), 'Zinc')
    out.solid(box((-240, -141, 262), (15, 20, 28), 2), 'Zinc')


def front(out):
    out.frame = 'road'
    G = 'Steer'
    ax = lambda z, y=0: arr([1115 - .3125 * z, y, z])
    # stem, bent to the left of the wheel and down to the pivot
    path = bend([ax(640), ax(500), (948, 40, 455), (925, 88, 380), (905, 96, 226)], 60, 8)
    out.add(*geo.tube(path, 23, 20, up=(1, 0, .1)), 'Frame', G)
    out.add(*rod((905, 66, 226), (905, 126, 226), 27, 26), 'Frame', G)
    out.add(*rod((905, 126, 226), (905, 131, 226), 20, 24), 'RubberSeal', G)
    out.add(*rod((905, 131, 226), (905, 137, 226), 9, 6), 'Zinc', G)
    # swing arm with axle
    out.add(*geo.tube(arr([(905, 94, 226), (985, 96, 221), (1065, 98, 217)]), [22, 19, 23], 18), 'Frame', G)
    out.add(*rod((1065, 52, 217), (1065, 122, 217), 26, 28), 'Frame', G)
    out.add(*turned([(20, 0), (20, 3), (15, 3), (15, 12), (13, 14), (7, 14), (7, 22), (0, 22)], (1065, 122, 217), (0, 1, 0), 24), 'Zinc', G)
    # spring leg
    a, b = arr([1068, 96, 228]), arr([1012, 90, 500])
    u = b - a
    l = np.linalg.norm(u)
    out.add(*rod(a - [2, 21, -8], a + [-2, 21, 8], 21, 24), 'SpringBlack', G)                       # lower eye on the axle
    out.add(*turned([(0, 0), (15, 0), (17, 10), (17, 22), (23, 30), (24, 34), (24, 38), (37, 41), (39, 43), (39, 47), (36, 49), (27, 50), (26, 55), (22, 57), (21, 62), (21, l * .60), (18, l * .62), (0, l * .62)], a, u, 32), 'SpringBlack', G)
    out.add(*rod(a, b, 7, 14), 'Chrome', G)
    out.add(*turned([(20, 0), (22, 4), (22, 26), (17, 34), (0, 35)], b - u / l * 2, -u, 24), 'RubberSeal', G)   # bump stop
    e = u / l
    out.add(*coil(a + e * 53, a + e * 58, 31, 5.6, 1), 'SpringBlack', G)
    out.add(*coil(a + e * 58, a + u * .97, 31, 5.6, 9.5, 10), 'SpringBlack', G)
    out.add(*rod(b, b + u * .06, 34, 28), 'Frame', G)
    out.add(*geo.tube(arr([b + u * .05, (985, 60, 520), ax(530)]), 18, 14), 'Frame', G)
    # brake plate with lever, return spring and cable
    out.add(*turned([(20, 8), (60, 8), (84, 5), (94, 1), (95, -4), (95, -10), (90, -10)][::-1], (1065, 46, 217), (0, 1, 0), 48), 'Frame', G)
    for i in range(8):
        a = i * np.pi / 4 + .3
        out.solid(moved(box((0, 0, 0), (34, 6, 5), 1.5, R=rot('y', -np.degrees(a))), (1065 + 58 * np.cos(a), 54, 217 + 58 * np.sin(a))), 'Frame', G)
    out.add(*rod((1112, 52, 262), (1112, 66, 262), 8, 14), 'Zinc', G)
    out.solid(moved(box((0, 0, 0), (62, 6, 14), 2, R=rot('y', 62)), (1100, 64, 236)), 'Zinc', G)
    out.add(*coil((1090, 66, 210), (1040, 62, 178), 5, 1.2, 9, 6), 'Zinc', G)
    cable(out, [(1088, 66, 208), (1040, 70, 160), (960, 92, 142), (920, 126, 200), (925, 118, 330), (940, 70, 500)], 4, 'Trim', G)
    out.solid(moved(box((0, 0, 0), (46, 4, 8), 1.5, R=rot('y', 30)), (1015, 74, 152)), 'BeltTag', G)
    out.frame = 'body'
    # fixed: bearing tube in the wheel housing
    out.add(*geo.tube(arr([ax(640), ax(520)]), 32, 24), 'Paint')


def build(out):
    frame(out)
    engine(out)
    rear(out)
    guards(out)
    tanks(out)
    underside(out)
    front(out)
