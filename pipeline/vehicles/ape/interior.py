"""Cabin: floor mat, bench, handlebar, dash with instruments, door pads, pedal, levers, belt."""
import numpy as np

import geo
import skin
from cab import SHEET, WINDOW, logo, on
from kit import arr, bend, box, circle, coil, grid, letters, moved, plane, rod, rot, rrect, slab, soft, turned

G = 'Interior'


def cushion(outline, S, h, r, crown=6, rows=5):
    """Upholstery: soft rounded edge and a slightly domed top."""
    o = geo.resample(outline if geo.area(outline) > 0 else outline[::-1], 16)
    v, t, _ = geo.triangulate(o, grid=16)

    def H(q):
        d = np.maximum(-geo.sdf(o, q, 400), 0)
        k = np.clip(d / r, 0, 1)
        return h - r + r * np.sqrt(1 - (1 - k) ** 2) + crown * (1 - np.exp(-d / 60))
    p = S(v, H(v))
    n = len(o)
    rim = np.stack([S(o, np.full(n, a)) for a in (0, (h - r) * .5, h - r)], 1)
    q, tt = grid(rim, True, False)
    return np.concatenate([p, q]), np.concatenate([t, tt + len(p)]), o, H


def seat(out):
    top = plane((0, 0, 560), (1, 0, 0), (0, 1, 0))
    o = geo.smooth([(150, -352), (330, -372), (470, -230), (500, -150), (500, 150), (470, 230), (330, 372), (150, 352)], 40, 6)
    p, t, ring, H = cushion(o, top, 96, 30, 8)
    out.solid((p, t), 'Cloth', G, angle=50)
    e = geo.inset(ring, 6)
    out.add(*geo.tube(top(e, H(e) + .5), 3.0, 6, closed=True), 'Cloth', G)              # piping
    e = geo.resample(geo.inset(ring, 13), 9)
    a = top(e, H(e) + .7)
    d = np.roll(a, -1, 0) - a
    for i in range(0, len(a)):                                                            # stitches
        out.add(*geo.tube(arr([a[i] + d[i] * .1, a[i] + d[i] * .62]), .8, 4), 'Belt', G)
    out.solid(slab(geo.inset(ring, 8), top, -14, 0), 'Plastic', G)
    # seat box below
    out.solid(box((250, 0, 412), (250, 560, 270), 6, 20), 'Paint', G)
    # back rest on the rear wall
    S = lambda q, h: np.stack([128 + SHEET + np.reshape(h, -1) - 18, q[:, 0], q[:, 1]], 1)
    o = geo.smooth([(-232, 850), (232, 850), (232, 1160), (180, 1184), (-180, 1184), (-232, 1160)], 22, 5)
    p, t, ring, H = cushion(o, S, 46, 16, 3)
    out.solid((p, t), 'Cloth', G, angle=50)
    for z0, z1 in ((875, 995), (1015, 1156)):
        q = geo.smooth([(-190, z0), (190, z0), (190, z1), (60, z1), (46, z1 - 12), (-46, z1 - 12), (-60, z1), (-190, z1)], 12, 3)
        q = geo.resample(q, 10)
        out.add(*geo.tube(S(q, H(q) + .2), 2.4, 6, closed=True), 'Cloth', G)
    # belt on the right with buckle
    b = bend([(150, -300, 1240), (178, -312, 1190), (190, -330, 900), (200, -345, 690), (210, -350, 560)], 60, 6)
    out.add(*geo.tube(b, 23, 8, up=(1, .3, 0), flat=.05), 'Belt', G)
    out.solid(box((150, -300, 1250), (24, 60, 44), 5), 'Plastic', G)
    out.solid(box((184, -318, 1010), (12, 58, 24), 4), 'Plastic', G)
    out.add(*geo.tube(bend([(190, 215, 600), (250, 225, 690), (300, 225, 716)], 40, 5), 6, 8), 'Plastic', G)
    out.solid(moved(box((0, 0, 0), (70, 40, 24), 5, 6, 0, R=rot('y', -25)), (330, 225, 730)), 'Plastic', G)
    out.solid(moved(box((0, 0, 0), (8, 30, 14), 2, R=rot('y', -25)), (362, 225, 745)), 'BuckleRed', G)


BAR = (823.6, 0.0, 932.6)                                         # road frame, on the steering axis of the fork


def handlebar(out):
    """Everything that turns with the front wheel, a mesh of its own; the column cover stays in the cab."""
    out.frame = 'road'
    G = 'Handlebar'
    c = arr(BAR)
    up = arr([-.298, 0, .954])                                    # steering axis
    fw = arr([.954, 0, .298])
    M = np.stack([fw, arr([0, 1., 0]), up], 1)
    P = lambda *q: arr(q) @ M.T + c
    # cover: lofted sections across
    ys = [-150, -146, -128, -95, -55, 0, 55, 95, 128, 146, 150]
    rx = [30, 38, 42, 52, 62, 66, 62, 52, 42, 38, 30]
    rz = [24, 31, 35, 41, 46, 48, 46, 41, 35, 31, 24]
    zc = [0, 0, 1, 4, 8, 10, 8, 4, 1, 0, 0]
    ring = []
    for y, a, b, z in zip(ys, rx, rz, zc):
        q = geo.superellipse(0, 0, a, b, 32, 3.2)
        ring.append(P(*np.zeros(3)) + (np.stack([q[:, 0] + 6, np.full(32, y), q[:, 1] + z], 1)) @ M.T)
    out.solid(grid(np.stack(ring), cv=True, caps=True), 'Plastic', G, angle=45)
    S = lambda q, h: P(0, 0, 0) + (np.stack([q[:, 1] - 4, -q[:, 0], 57.5 + np.reshape(h, -1)], 1)) @ M.T
    script(out, lambda q, h: S(arr(q) * .8, h), 'Plastic', 1.6, 'Handlebar')
    for s in (1, -1):
        out.add(*rod(P(0, s * 145, 0), P(-14, s * 205, 0), 12, 16), 'Zinc', G)
        out.solid(moved(box((0, 0, 0), (62, 52, 58), 8, 16, 1, R=M), P(0, s * 172, 0)), 'Plastic', G)      # switch box
        for dz, w, m in ((14, 12, 'RubberSeal'), (-4, 9, 'BuckleRed' if s < 0 else 'RubberSeal'), (-18, 10, 'RubberSeal')):
            out.solid(moved(box((0, 0, 0), (8, w * 1.6, w), 2, R=M), P(-33, s * 172, dz)), m, G)
        a, b = P(-10, s * 200, 0), P(-34, s * 318, -4)
        t = np.linspace(0, 1, 49)[:, None]
        r = 15 + 1.8 * (np.arange(49) % 4 < 2)
        r[:3], r[-3:] = 21, (19, 18, 13)
        out.add(*geo.tube(a + (b - a) * t, r, 18), 'Rubber', G)
        q = bend([P(26, s * 176, 2), P(44, s * 214, 2), P(30, s * 270, 0), P(16, s * 322, -4)], 26, 5)      # lever
        w = np.interp(np.linspace(0, 1, len(q)), [0, .2, .9, 1], [9, 8, 6.5, 9])
        out.add(*geo.tube(q, w, 10, up=tuple(up), flat=.6), 'Plastic', G)
        out.add(*rod(P(34, s * 186, -12), P(34, s * 186, 14), 6, 12), 'Zinc', G)
    # ignition lock
    out.add(*turned([(13, 0), (13, 4), (9, 6), (0, 6)], P(-58, -60, 20), -fw + up * .4, 20), 'Zinc', G)
    # column cover, narrower towards the floor
    ring = []
    for z, a, b in ((-30, 52, 74), (-70, 48, 64), (-160, 44, 52), (-300, 42, 48), (-440, 46, 54)):
        q = geo.superellipse(0, 0, a, b, 32, 3.5)
        ring.append(P(0, 0, 0) + np.stack([q[:, 0], q[:, 1], np.full(32, z)], 1) @ M.T)
    out.solid(grid(np.stack(ring), cv=True, caps=True), 'Plastic', 'Interior', angle=45)
    out.add(*rod(P(0, 0, -20), P(0, 0, -200), 20, 20), 'Zinc', G)
    # cables run into the column close to the axis, so they may turn with the bar
    for y in (-46, -34, 34, 46):
        out.add(*geo.tube(bend([P(10, y * 3, -24), P(40, y * 1.9, -80), P(38, y * .8, -150), P(16, y * .4, -230)], 40, 6), 4, 8), 'Trim', G)
    out.frame = 'body'


def script(out, S, mat, h, group='Badges'):
    """The word Ape as in the instrument cluster, about 90 wide, centred."""
    def stroke(p, w0, w1=None):
        c = geo.resample(geo.smooth(p, 5, 3, False), 3, False) - [47, 22]
        d = np.gradient(c, axis=0)
        n = np.stack([-d[:, 1], d[:, 0]], 1) / np.maximum(np.hypot(*d.T), 1e-6)[:, None]
        w = np.linspace(w0, w1 or w0, len(c))[:, None] / 2
        out.solid(slab(np.concatenate([c + n * w, (c - n * w)[::-1]]), S, -.5, h), mat, group, angle=40)
    stroke([(0, -4), (34, 14), (66, 28), (96, 42)], 5, 3)
    stroke([(14, 10), (22, 28), (32, 50), (37, 51)], 5, 4)
    stroke([(37, 51), (39, 34), (41, 16)], 5)
    stroke([(20, 27), (32, 30), (44, 35)], 3)
    stroke([(52, 38), (51, 20), (49, 4)], 4.4)
    stroke([(52, 36), (60, 43), (66, 38), (62, 27), (53, 24)], 3.8)
    stroke([(70, 36), (80, 41), (82, 49), (75, 48), (71, 39), (75, 31), (88, 38)], 3.6)


def dash(out):
    # shelf below the wind screen, follows the nose
    ys = np.linspace(-388, 388, 41)
    f = skin.field

    def nose(z, y):
        o = np.stack([np.full(len(y), 1500.), y, np.full(len(y), float(z))], 1)
        p, _ = skin.cast(o, np.tile([-1., 0, 0], (len(y), 1)), 0, 1400, f, 400)
        return p[:, 0]
    back = nose(1066, np.clip(ys, -380, 380)) - 26
    in_ = back - 88
    ring = lambda *q: np.stack([np.stack([np.broadcast_to(x, 41), ys, np.full(41, float(z))], 1) for x, z in q], 1)
    out.solid(grid(ring((back, 1072), (back - 50, 1074), (in_ + 12, 1070), (in_ + 2, 1062), (in_, 1052), (in_ + 5, 1040), (in_ + 14, 1035), (back, 1036)), cv=True, caps=True), 'Interior', G, angle=35)
    for y in (-330, -190, 200, 330):                              # screws of the beam
        k = np.interp(y, ys, in_)
        out.add(*turned([(6, 0), (5, 1.6), (0, 2.2)], (k + .5, y, 1053), (-1, 0, 0), 14), 'Trim', G)
    # tray: bowl with a raised lip, its ends curve towards the doors
    yt = np.linspace(-372, 372, 41)
    ys = yt
    low = nose(905, yt) - 24
    lip = 918 - 62 * (np.abs(yt) / 372) ** 2.4
    out.solid(grid(ring((low, 925), (low - 8, 926), (low - 30, 896), (lip + 34, 884), (lip + 14, 890), (lip + 7, 912), (lip, 915), (lip - 6, 910), (lip - 8, 884), (lip + 2, 866), (low, 868)), cv=True, caps=True), 'Interior', G, angle=35)
    for s in (1, -1):                                             # its brackets
        out.solid(box((1010, s * 300, 850), (70, 16, 50), 4), 'Frame', G)
    # vents and stowage grille in the bottom of the tray, seen from above
    F = lambda q, h: np.stack([1000 + arr(q)[:, 1] - 962, arr(q)[:, 0], 887 + (arr(q)[:, 1] - 962 + 47) * .09 + np.reshape(h, -1)], 1)
    for y in (-215, 235):
        out.solid(slab(rrect(y, 962, 118, 48, 6), F, -2, 5, [rrect(y, 962, 104, 34, 4)], bevel=2, step=8), 'Plastic', G)
        out.solid(slab(rrect(y, 962, 106, 36, 4), F, -1, .6, step=8), 'Liner', G)
        for i in range(-5, 6):
            out.solid(slab(rrect(y + i * 9.4, 962, 2.4, 34, .8), F, 0, 4), 'Plastic', G)
        out.solid(slab(rrect(y, 962, 104, 2.4, .8, 3), F, 0, 4.4, step=8), 'Plastic', G)
    out.add(*turned([(14, 0), (14, 9), (12, 12), (0, 13)], F(arr([[-125, 962]]), [0])[0], (0, 0, 1), 24), 'Plastic', G)
    # loom and hose between beam and tray, on the painted sheet
    x = nose(980, arr([0., 90., 150.]))
    out.add(*geo.tube(bend([(990, 40, 1010), (x[1] - 34, 90, 990), (x[1] - 34, 100, 900), (1000, 110, 800)], 40, 6), 7, 10), 'RubberSeal', G)
    out.add(*geo.tube(bend([(985, -10, 1010), (x[0] - 34, -20, 980), (x[0] - 34, -30, 890)], 30, 6), 5, 8), 'Trim', G)
    cluster(out)


def cluster(out):
    y0 = 22.0
    n = arr([-.86, 0, .51])
    u, w = arr([0, -1., 0]), arr([.51, 0, .86])
    c = arr([925, y0, 1074.])
    S0 = lambda q, h: c + arr(q)[:, :1] * u + arr(q)[:, 1:] * w + np.reshape(h, (-1, 1)) * n
    face = geo.smooth([(-94, -41), (94, -41), (94, 41), (-94, 41)], 40, 9)
    # hood
    rows = []
    for k, h, dz in ((1.03, 0, 0), (1.08, 26, 3), (1.12, 34, 4), (1.18, 35, 4), (1.24, 28, 3), (1.27, 8, 0), (1.24, -30, -4), (1.05, -74, -14)):
        o = face * [k, k + (.10 if k > 1.03 else 0)] + [0, dz]
        rows.append(S0(o, np.full(len(o), float(h)) + np.where(o[:, 1] > 0, 14, 0) * (k > 1.03) * (h > 0)))
    out.solid(grid(np.stack(rows), cv=True, caps=False), 'Plastic', G, angle=50)
    out.solid(slab(face * 1.24, S0, -74, -70), 'Plastic', G)
    out.solid(box((976, y0, 1030), (70, 130, 60), 10), 'Plastic', G)
    out.solid(slab(face * 1.02, S0, -3, 0), 'DialFace', G)
    B = 'Badges'
    # picture coordinates of the dial: photo pixels from the centre, 7.45 px per mm
    k = 1 / 7.45
    S = lambda q, h: S0((arr(q) - [1000, 690]) * [k, -k], h)

    def ring(cx, cy, r0, r1, a0, a1, mat, h=.5, m=None):
        m = m or max(4, int(abs(a1 - a0) / 6))
        a = np.radians(np.linspace(a0, a1, m))
        q = np.concatenate([np.stack([cx + r1 * np.cos(a), cy - r1 * np.sin(a)], 1), np.stack([cx + r0 * np.cos(a), cy - r0 * np.sin(a)], 1)[::-1]])
        flat(q, mat, h)

    def flat(q, mat, h=.5):
        v, t, _ = geo.triangulate(q if geo.area(q) > 0 else q[::-1])
        p = S(v, np.full(len(v), h))
        fn = np.cross(p[t[0, 1]] - p[t[0, 0]], p[t[0, 2]] - p[t[0, 0]])
        out.add(p, t if fn @ n > 0 else t[:, ::-1], np.tile(n, (len(p), 1)), mat, B)

    def text(s, x, y, size, mat, high=.6, **o):
        v, t = geo.lettering(s, size * k, **o)
        p = S0(v + (arr([x, y]) - [1000, 690]) * [k, -k], np.full(len(v), high))
        fn = np.cross(p[t[0, 1]] - p[t[0, 0]], p[t[0, 2]] - p[t[0, 0]])
        out.add(p, t if fn @ n > 0 else t[:, ::-1], np.tile(n, (len(p), 1)), mat, B)
    cx, cy = 598, 735
    ring(cx, cy, 247, 253, -128, 212, 'DialWhite')
    for i in range(16):
        ring(cx, cy, 286, 312, 180 - i * 11.25 - 1.6, 180 - (i + 1) * 11.25 + 1.6, 'DialBlue')
        ring(cx, cy, 262, 312, 180 - i * 11.25 - .5, 180 - i * 11.25 + .5, 'DialWhite', .6, 3)
    ring(cx, cy, 262, 312, -.5, .5, 'DialWhite', .6, 3)
    ring(cx, cy, 300, 314, 0, -56, 'DialBlue')
    ring(cx, cy, 300, 314, 184, 204, 'DialBlue')
    for i in range(9):
        a = np.radians(180 - i * 22.5)
        text(str(i * 10), cx + 212 * np.cos(a), cy - 212 * np.sin(a), 32, 'DialWhite')
    for s, x, y in (('10', 480, 662), ('20', 543, 602), ('30', 640, 592), ('40', 711, 650), ('50', 733, 735), ('mph', 465, 712)):
        text(s, x, y, 25 if s != 'mph' else 16, 'DialBlue')
    text('km/h', 392, 772, 17, 'DialWhite')
    text('km', 597, 887, 15, 'DialWhite')
    flat(arr([(475, 820), (717, 820), (717, 868), (475, 868)]), 'Trim', .4)
    for i, s in enumerate('000086'):
        text(s, 498 + i * 40, 846, 30, 'DialWhite', .85)
    hub = lambda x, y, r: out.add(*turned([(r * k, 0), (r * k, 3.5), (r * k - .6, 4.2), (0, 4.4)], S(arr([[x, y]]), [.3])[0], n, 24), 'Plastic', G)
    needle = lambda a, b, w, mat: out.solid(slab(arr([(a[0] - w * (b[1] - a[1]) / np.hypot(b[0] - a[0], b[1] - a[1]), a[1] + w * (b[0] - a[0]) / np.hypot(b[0] - a[0], b[1] - a[1])), b,
                                                (a[0] + w * (b[1] - a[1]) / np.hypot(b[0] - a[0], b[1] - a[1]), a[1] - w * (b[0] - a[0]) / np.hypot(b[0] - a[0], b[1] - a[1]))]), S, 2, 2.9), mat, G)
    needle((590, 727), (302, 732), 13, 'SpeedNeedle')      # turns about the hub (590, 720)
    hub(590, 720, 50)
    needle((1112, 735), (990, 610), 11, 'FuelNeedle')       # turns about the hub (1112, 735)
    hub(1112, 735, 45)
    fx, fy = 1116, 735
    for a, b in ((142, 118), (112, 88), (82, 56)):
        ring(fx, fy, 160, 184, a, b, 'DialBlue')
    ring(fx, fy, 128, 134, 130, 52, 'DialWhite')
    for a, m in ((144, 'DialRed'), (115, 'DialRed'), (85, 'DialWhite'), (53, 'DialWhite')):
        ring(fx, fy, 146, 184, a + .9, a - .9, m, .6, 3)
    text('E', 1008, 648, 28, 'DialWhite')
    text('F', 1223, 648, 28, 'DialWhite')
    text('Fuel', 1115, 816, 32, 'DialWhite')
    script(out, lambda q, h: S0(arr(q) * .30 + [(1043 - 1000) * k, (690 - 480) * k], h), 'DialWhite', .5)
    for x, y in ((1305, 474), (1455, 490), (1586, 567), (1648, 698), (1591, 828)):
        ring(x, y, 55, 60, 0, 360, 'DialWhite', m=33)
    # blue band from lamp to lamp: outer and inner edge measured on the photo, cut off at the circles
    outer = [(1330, 443), (1362, 446), (1408, 454), (1462, 465), (1516, 488), (1562, 513), (1610, 555), (1639, 603), (1652, 639), (1662, 700), (1655, 758), (1639, 788), (1600, 840), (1557, 874), (1480, 919), (1410, 936), (1325, 941)]
    inner = [(1330, 471), (1368, 475), (1405, 476), (1462, 487), (1515, 508), (1550, 527), (1594, 566), (1628, 614), (1637, 641), (1648, 700), (1642, 758), (1631, 783), (1596, 834), (1552, 868), (1477, 914), (1409, 933), (1325, 940)]

    def curve(q, m=60):
        q = np.concatenate([[2 * arr(q[0]) - q[1]], arr(q), [2 * arr(q[-1]) - q[-2]]])
        a, b, c, d = (q[i:len(q) - 3 + i, None] for i in range(4))
        t = np.linspace(0, 1, m, endpoint=False)[None, :, None]
        return (.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t ** 2 + (3 * b - a - 3 * c + d) * t ** 3)).reshape(-1, 2)
    outer, inner = curve(outer), curve(inner)
    lamps = arr([(1305, 474), (1455, 490), (1586, 567), (1648, 698), (1591, 828)])
    ways = []                                                     # five lines side by side in the band
    for f in np.linspace(0, 1, 5):
        q = outer * (1 - f) + inner * f
        free = np.hypot(*(q[:, None] - lamps).transpose(2, 0, 1)).min(1) > 60.5
        cut = np.flatnonzero(np.diff(free.astype(int)))
        ways.append((q, cut))
    for i in range(5):                                            # after each circle up to the next one
        rows = []
        for q, cut in ways:
            a = cut[2 * i] + 1 if len(cut) else 0
            b = cut[2 * i + 1] if 2 * i + 1 < len(cut) else len(q) - 1
            rows.append(q[np.linspace(a, b, 14).round().astype(int)])
        flat(np.concatenate([rows[0], [r[-1] for r in rows[1:-1]], rows[-1][::-1], [r[0] for r in rows[-2:0:-1]]]), 'DialBlue')
    hx = circle(1425, 682, 58, 6, np.pi / 2)
    flat(hx, 'DialBlue')
    logo(out, lambda q, h: S0(arr(q) * 5.4 + [(1425 - 1000) * k, (690 - 682) * k], np.reshape(h, -1) + 1.2), .3, 'DialWhite', B)
    # signs of the lamps, measured on the photo
    def band(q, w, mat, closed=False):
        q = arr(q)
        a, b = (np.roll(q, 1, 0), np.roll(q, -1, 0)) if closed else (np.vstack([2 * q[0] - q[1], q[:-1]]), np.vstack([q[1:], 2 * q[-1] - q[-2]]))
        d, e = ((v / np.linalg.norm(v, axis=1)[:, None]) for v in (q - a, b - q))
        m = np.stack([-(d + e)[:, 1], (d + e)[:, 0]], 1)
        m /= np.maximum((m * np.stack([-d[:, 1], d[:, 0]], 1)).sum(1), .5)[:, None]
        i = np.arange(len(q) if closed else len(q) - 1)
        j = (i + 1) % len(q)
        p = S(np.concatenate([q + m * w / 2, q - m * w / 2]), np.full(2 * len(q), .5))
        t = np.concatenate([np.stack([i, i + len(q), j + len(q)], 1), np.stack([i, j + len(q), j], 1)])
        fn = np.cross(p[t[0, 1]] - p[t[0, 0]], p[t[0, 2]] - p[t[0, 0]])
        out.add(p, t if fn @ n > 0 else t[:, ::-1], np.tile(n, (len(p), 1)), mat, B)

    def pump(x, y, f, mat):
        at = lambda q: arr(q) * f + [x, y]
        flat(at([(-29, 26), (9, 26), (9, 31), (-29, 31)]), mat)
        flat(at([(-26, -7), (4, -7), (4, 26), (-26, 26)]), mat)
        flat(at([(-26, -31), (4, -31), (4, -26), (-26, -26)]), mat)
        for a in (-26, 0):
            flat(at([(a, -26), (a + 4, -26), (a + 4, -7), (a, -7)]), mat)
        band(at([(4, -8), (9, -7), (13, -1), (14, 16), (17, 22), (22, 24), (27, 21), (28.5, 14), (27.5, -9), (23, -21), (10, -29)]), 3.2 * f, mat)
    pump(1600, 834, 1, 'DialWhite')
    pump(1120, 644, .78, 'DialWhite')
    bx, by = 1592.5, 567
    ring(bx, by, 22.5, 26.5, 0, 360, 'DialAmber', m=33)
    for a in (0, 180):
        ring(bx, by, 34.5, 39, a - 41, a + 41, 'DialAmber', m=14)
    flat(arr([(bx - 1.7, by - 16), (bx + 1.7, by - 16), (bx + 1.7, by + 9), (bx - 1.7, by + 9)]), 'DialAmber')
    flat(circle(bx, by + 14, 2.4, 12), 'DialAmber')
    # oil can: neck, body with spout, lid, drop
    band([(1618.5, 690.5), (1632, 696), (1628.5, 704), (1616, 698.5)], 3, 'DialAmber', True)
    band([(1631, 697), (1666, 699), (1692, 690.5), (1669, 718), (1633, 717.5), (1631, 704)], 3.4, 'DialAmber', True)
    band([(1640, 691.5), (1652, 691.5)], 3.4, 'DialAmber')
    band([(1645.5, 692), (1645, 698)], 3, 'DialAmber')
    flat(arr([(1695.5, 697), (1698, 703), (1696.5, 706.5), (1694, 706.5), (1693, 703)]), 'DialAmber')
    # clear cover
    v, t, _ = geo.triangulate(face * 1.03, grid=12)
    h = 11 + 3 * (1 - (v[:, 0] / 97) ** 2)
    p, tt, nn = soft(S0(v, h), t, 60)
    if (nn @ n).mean() < 0:
        tt, nn = tt[:, ::-1], -nn
    out.add(p, tt, nn, 'Lens', 'Glass')


def doors(out):
    for s in (1, -1):
        S = on('side', side=s)
        D = 'DoorFL' if s > 0 else 'DoorFR'
        I = lambda q, h: S(q, -SHEET - np.reshape(h, -1))
        # upholstered pad with pressed fields
        o = geo.smooth([(318, 470), (806, 470), (806, 900), (760, 958), (640, 975), (318, 1010)], 26, 5)
        out.solid(slab(o, I, 1, 15, bevel=8, seg=4, step=26), 'Cloth', D, angle=45)
        for z0, z1 in ((500, 650), (680, 900)):
            q = geo.resample(rrect(562, (z0 + z1) / 2, 420, z1 - z0, 16), 16)
            out.add(*geo.tube(I(q, np.full(len(q), 15.)), 2.2, 6, closed=True), 'Cloth', D)
        for x in (340, 562, 784):
            for z in (486, 890):
                p = I(arr([[x, z]]), [14.5])[0]
                out.add(*turned([(8, 0), (7, 2), (0, 3)], p, (0, -s, 0), 14), 'Plastic', D)
        # catches of the hinged pane
        for x, z in ((430, 1044), (592, 1008)):
            p = I(arr([[x, z + 26]]), [-14])[0]
            q = I(arr([[x, z - 6]]), [6])[0]
            out.add(*geo.tube(arr([p, (p + q) / 2 + [0, -s * 9, 0], q]), [6, 7, 6], 10), 'Plastic', D)
            out.add(*turned([(12, 0), (12, 12), (9, 15), (0, 15)], (p + q) / 2 + [0, -s * 8, 0], (0, -s, 0), 18), 'Plastic', D)
        # inside latch
        p = I(arr([[345, 850]]), [14])[0]
        out.solid(box(p, (70, 16, 40), 4), 'Zinc', D)
        out.add(*geo.tube(arr([p, p + [20, -s * 20, 0], p + [80, -s * 24, -6]]), [7, 7, 5], 10), 'Plastic', D)


def floor(out):
    out.solid(box((520, 0, 270), (530, 700, 8), 2, 40), 'Carpet', G)
    for s in (1, -1):
        for i in range(9):
            out.solid(box((640 + i * 15, s * 235, 275), (6, 150, 3), 1), 'Carpet', G)
    # foot brake on the right
    out.add(*geo.tube(bend([(860, -190, 330), (800, -190, 330), (765, -190, 370)], 20, 5), 8, 12), 'Frame', G)
    out.solid(moved(box((0, 0, 0), (62, 58, 9), 3, 6, R=rot('y', -42)), (757, -190, 378)), 'Rubber', G)
    for i in range(5):
        d = rot('y', -42) @ arr([-22 + i * 11, 0, 5])
        out.solid(moved(box((0, 0, 0), (4, 50, 3), 1, R=rot('y', -42)), arr([757, -190, 378]) + d), 'Rubber', G)
    # parking brake and choke
    out.add(*geo.tube(bend([(700, 95, 300), (650, 95, 470), (560, 95, 520)], 40, 6), 8, 12), 'Frame', G)
    out.add(*geo.tube(arr([(590, 95, 503), (500, 95, 553)]), 13, 14), 'Rubber', G)
    for y, m in ((-70, 'Plastic'), (-100, 'BuckleRed')):
        out.add(*rod((505, y, 470), (535, y, 470), 5, 10), 'Zinc', G)
        out.add(*rod((527, y, 470), (545, y, 470), 12, 18), m, G)
    out.solid(box((505, -85, 470), (6, 90, 50), 2), 'Plastic', G)
    # washer bottle and interior lamp
    out.solid(box((905, 318, 610), (64, 96, 140), 12, 20), 'Bottle', G)
    out.add(*rod((905, 318, 680), (905, 318, 698), 18, 24), 'DialBlue', G)
    out.solid(box((150, 0, 1486), (22, 90, 34), 5), 'Plastic', G)
    out.solid(box((163, 0, 1486), (8, 70, 24), 3), 'LampClear', G)


def build(out):
    seat(out)
    handlebar(out)
    dash(out)
    doors(out)
    floor(out)
