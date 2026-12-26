"""Engine on the right, exhaust, rear damper, underside of the floor, and the folded centre stand (own mesh)."""
import numpy as np

import geo
from items import box, nut, screw, spline, strip, turned, unit
from measure import AXLE_Z, WHEELBASE
from skin import smax, smin

FAN = np.array([-1112.0, -172, 270])
STAND = np.array([-745.0, 0, 246])


def block(out):
    def case(x, y, z):
        a = np.hypot(x + WHEELBASE, z - AXLE_Z) - 66
        b = np.hypot(x + 1120, z - 232) - 84
        c = smax(np.abs(z - 232 - (x + 1000) * .08) - 32, np.abs(x + 1010) - 150, 20)
        f = smin(smin(a, b, 60), c, 40)
        f = smax(f, 108 - z, 14)
        seam = 1.8 * np.exp(-((y + 112) / 3.0) ** 2)                 # flange where the two halves meet
        return smax(f - seam, np.abs(y + 112) - 56, 16)
    out.add(*geo.blob(case, (-1310, -172, 100), (-850, -52, 330), 8), 'Cast')
    for x, z in ((-1196, 152), (-1140, 156), (-1080, 160), (-1283, 196), (-960, 224), (-900, 224)):
        out.add(*nut((x, -168, z), (0, -1, 0), 6.5, 6), 'Chrome')
        out.add(*turned([(10, -14), (10, 0), (0, 0)], (x, -168, z), (0, -1, 0), 20), 'Cast')
    # brake drum side of the rear axle: fixed plate
    o = np.array([-WHEELBASE, 0, AXLE_Z], float)
    out.add(*turned([(90, 25), (90, 30), (82, 36), (70, 56), (66, 60)], o, (0, -1, 0), 72, 32), 'Cast')
    # chrome cover of the gear selector and clutch
    def cover(x, y, z):
        return smax(smax(np.hypot((x + 1118) * .62, z - 176) - 40, np.abs(y + 180) - 24, 10), z - 184, 6)
    out.add(*geo.blob(cover, (-1190, -208, 130), (-1045, -154, 190), 3.6), 'Silver')


def cooling(out):
    """Fan cover: domed ring and a face with slots, black behind."""
    c = FAN + [0, -34, 0]
    out.add(*turned([(112, -34), (112, 6), (109, 16), (100, 25), (88, 30)], c, (0, -1, 0), 96, 50), 'Silver')
    slots = []
    for i in range(5):
        z = 52 - i * 19
        w = np.sqrt(80 ** 2 - (abs(z) + 6) ** 2)
        a, b = -min(w, 44), min(w, 76)
        slots.append(geo.smooth([(a, z - 5.5), (b, z - 5.5), (b, z + 5.5), (a, z + 5.5)], 5, 3))
    surf = geo.on_plane(c + [0, -30, 0], (1, 0, 0), (0, 0, 1))        # normal looks to the right
    out.plate(geo.superellipse(0, 0, 88, 88, 80), surf, 'Silver', holes=slots, depth=7, bevel=1.4)
    out.add(*turned([(86, 0), (0, 0)], c + [0, -8, 0], (0, -1, 0), 48), 'Liner')
    for i in range(18):                                                # fan blades behind the slots
        a = 2 * np.pi * i / 18
        d = np.array([np.cos(a), 0, np.sin(a)])
        out.add(*strip(c + [0, -10, 0] + d * np.linspace(30, 82, 4)[:, None], np.tile([0, -1., 0], (4, 1)), 5, 6), 'Plastic')
    def cowl(x, y, z):                                                 # air duct over the cylinder, under the side panel
        f = smax(np.abs(y + 170) - 48, np.abs(x + 985) - 92, 30)
        return smax(f, np.abs(z - 365 - (x + 985) * -.12) - 62, 34)
    out.add(*geo.blob(cowl, (-1080, -222, 285), (-890, -118, 442), 7), 'Plastic')
    out.add(*turned([(26, 0), (26, 8), (12, 12), (12, 34), (8, 40), (0, 40)], (-950, -170, 425), (0, 0, 1), 32), 'Trim')
    def carb(x, y, z):                                                 # carburettor box
        return smax(smax(np.abs(x + 1170) - 72, np.abs(y + 98) - 48, 18), np.abs(z - 372) - 42, 18)
    out.add(*geo.blob(carb, (-1245, -150, 325), (-1095, -46, 418), 7), 'Plastic')
    out.add(*box((-1215, -196, 318), (26, 16, 22), None, 4, 5), 'Blue')      # electronic ignition box
    out.add(*geo.tube(spline([(-1200, -210, 304), (-1180, -222, 280), (-1192, -214, 256), (-1210, -190, 262)], 6), 2.2, 6), 'LampAmber')


def kickstart(out):
    p = spline([(-1118, -214, 188), (-1096, -232, 198), (-1040, -252, 236), (-985, -268, 268), (-925, -284, 288), (-874, -290, 302)], 7)
    r = np.interp(np.linspace(0, 1, len(p)), [0, .1, .6, 1], [14, 11, 9.5, 8.5])
    out.add(*geo.tube(p, r, 16, flat=.8), 'Silver')
    out.add(*turned([(17, -20), (17, 14), (14, 18), (0, 18)], (-1118, -206, 188), (0, -1, 0), 32), 'Silver')
    out.add(*nut((-1108, -214, 166), (1, 0, -.4), 6, 5), 'Chrome')
    a, n = np.array([-870., -282, 303]), 7
    prof = [(0, -4), (12, -4)]
    for i in range(n):
        y = i * 8
        prof += [(14.5, y - 3), (14.5, y + 2), (12, y + 3), (12, y + 4)]
    prof += [(12, n * 8), (0, n * 8)]
    out.add(*turned(prof, a + [0, 16, 0], (.12, -1, .05), 28, 40), 'Rubber')


def damper(out):
    top, low = np.array([-1300., -98, 478]), np.array([-1318., -104, 196])
    d = low - top
    L = np.linalg.norm(d)
    out.add(*turned([(0, 0), (30, 0), (31, 4), (31, 110), (24, 112)], top, d, 40), 'Trim')
    out.add(*turned([(18, 100), (18, L - 20), (14, L - 10), (0, L - 10)], top, d, 32), 'Cast')
    a = np.linspace(0, 2 * np.pi * 5, 120)
    u = np.cross(unit(d), [0, 1., 0])
    u = unit(u)
    w = np.cross(unit(d), u)
    s = top + unit(d) * np.linspace(105, L - 30, 120)[:, None] + 25 * (np.cos(a)[:, None] * u + np.sin(a)[:, None] * w)
    out.add(*geo.tube(s, 4, 8), 'Trim')
    out.add(*nut(low + [0, -16, -4], (0, -1, 0), 9, 8), 'Chrome')
    out.add(*box(low + [14, 0, -2], (30, 14, 14), None, 5, 5), 'Cast')


def exhaust(out):
    def pot(x, y, z):
        f = smax(np.abs(x + 945) - 116, np.abs(y - 22) - 82, 46)
        return smax(f, np.abs(z - 148 - (x + 945) * .03) - 39 + 6 * ((y - 22) / 82) ** 2, 40)
    m = geo.blob(pot, (-1070, -66, 100), (-825, 108, 198), 6)
    out.add(*m, 'Exhaust')
    a = np.linspace(0, 2 * np.pi, 80, endpoint=False)
    c, d = np.cos(a), np.sin(a)
    seam = np.stack([-945 + 117.5 * np.sign(c) * np.abs(c) ** .5, 22 + 83.5 * np.sign(d) * np.abs(d) ** .5, np.full(80, 149.)], 1)
    out.add(*geo.tube(seam, 2.6, 6, True), 'Exhaust')
    out.add(*geo.tube(spline([(-985, -196, 300), (-930, -190, 236), (-888, -150, 186), (-890, -90, 160), (-905, -52, 152)], 8), 14, 18), 'Exhaust')
    tail = spline([(-1052, 66, 140), (-1090, 84, 132), (-1150, 98, 124), (-1196, 104, 118)], 7)
    out.add(*geo.tube(tail, 11, 18), 'Exhaust')
    d = unit(tail[-1] - tail[-2])
    out.add(*turned([(9.5, .6), (0, .6)], tail[-1], d, 18), "Liner")


def underside(out):
    for y in (-88, 88):                                                # floor carriers and cross member
        out.add(*box((-640, y, 252), (235, 13, 14), None, 6, 14), 'Paint')
    for x in (-470, -780):
        out.add(*box((x, 0, 254), (17, 190, 11), None, 5, 13), 'Paint')
    for s in (1, -1):                                                  # bearing brackets of the stand
        out.add(*box(STAND + [6, 76 * s, 0], (20, 9, 17), None, 4, 4), 'Trim')
        out.add(*nut(STAND + [0, 86 * s, -2], (0, s, 0), 8, 6), 'Chrome')
    for y in (-40, -31, 34):
        out.add(*geo.tube(spline([(-330, y * .6, 330), (-420, y, 266), (-600, y, 256), (-860, y - 8, 262), (-960, y - 30, 268)], 8), 3.4, 8), 'Rubber')
    out.add(*geo.tube(spline([(-470, -112, 262), (-560, -104, 250), (-900, -98, 226), (-1170, -120, 156), (-1262, -96, 164)], 8), 3.2, 8), 'Rubber')


def stand(out):
    """Centre stand folded back under the floor; the mesh turns around y through STAND."""
    G = 'Stand'
    out.add(*geo.tube([STAND + [0, y, -4] for y in np.linspace(-70, 70, 9)], 11, 20), 'Trim', G)
    for s in (1, -1):
        leg = spline([STAND + [0, 56 * s, -4], STAND + [-22, 88 * s, -8], STAND + [-62, 116 * s, -16], STAND + [-140, 140 * s, -32], STAND + [-214, 160 * s, -47]], 7)
        out.add(*geo.tube(leg, 10.5, 18), 'Trim', G)
        d = unit(leg[-1] - leg[-2])
        out.add(*turned([(13, -34), (14, -30), (14.5, -8), (18, 2), (18, 8), (15, 11), (0, 11)], leg[-1], d, 28, 35), 'Rubber', G)
    out.add(*geo.tube(spline([STAND + [-20, 60, -8], STAND + [-60, 40, 4], STAND + [-105, 34, 8]], 6), 4.5, 10), 'Trim', G)


def build(out):
    block(out)
    cooling(out)
    kickstart(out)
    damper(out)
    exhaust(out)
    underside(out)
    stand(out)
