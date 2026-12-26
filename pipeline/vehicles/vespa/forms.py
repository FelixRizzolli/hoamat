"""The pressed steel bodies as implicit functions f(x, y, z), negative inside; tables read off the photos (see measurements.md)."""
import numpy as np

import geo
from measure import AXLE_Z, WHEELBASE, axis
from skin import pchip, smax, smin, step

# ---- legshield: one curved sheet; x of the outer edge and of the middle over the height
X_EDGE = pchip([(255, -430), (270, -395), (290, -368), (350, -335), (400, -306), (475, -280), (550, -262), (620, -258), (690, -268), (752, -285), (823, -298), (880, -304), (920, -308)])
X_MID = pchip([(255, -395), (290, -340), (350, -300), (400, -276), (482, -238), (568, -213), (647, -209), (704, -217), (769, -236), (842, -262), (898, -284), (920, -292)])
W_SHIELD = pchip([(255, 208), (317, 207), (352, 211), (440, 214), (558, 219), (649, 221), (697, 220.5), (745, 219), (769, 215), (798, 209), (826, 200), (854, 184), (876, 162),
                  (893, 132), (905, 85), (909, 0)])


def shield_x(y, z):
    """The front face of the legshield."""
    k = np.clip(1 - (np.abs(y) / 220.) ** 2.3, -.4, 1)
    return X_EDGE(z) + (X_MID(z) - X_EDGE(z)) * k


def shield(q):
    """surf for geo.plate over (y, z): the front face of the legshield."""
    def at(q):
        y, z = q[:, 0], q[:, 1]
        return np.stack([shield_x(y, z), y, z], 1)
    p = at(q)
    a, b = at(q + [1., 0]) - at(q - [1., 0]), at(q + [0, 1.]) - at(q - [0, 1.])
    n = np.cross(a, b)
    n *= np.sign(n[:, :1])
    n /= np.linalg.norm(n, axis=1)[:, None]
    return p, n, n


def shield_outline(n=40):
    z = np.concatenate([np.linspace(262, 760, n), np.linspace(772, 895, n // 2)])
    r = np.stack([W_SHIELD(z), z], 1)
    a = np.linspace(1, -1, 25)
    y = 125 * a
    top = np.stack([y, 909 - 15.5 * np.abs(a) ** 2.4], 1)
    p = geo.resample(np.concatenate([r, top, r[::-1] * [-1, 1]]), 6, False)
    for _ in range(25):                                 # no kink where the arc begins
        p[1:-1] = (p[:-2] + 2 * p[1:-1] + p[2:]) / 4
    return p


# ---- floor, tunnel
W_FLOOR = pchip([(-960, 205), (-935, 238), (-900, 256), (-850, 264), (-650, 256), (-500, 240), (-400, 221), (-330, 210)])
Z_TUNNEL = pchip([(-860, 470), (-820, 432), (-794, 404), (-758, 374), (-713, 359), (-550, 356), (-460, 358), (-433, 369), (-406, 390), (-384, 416), (-350, 455), (-300, 500)])
W_TUNNEL = pchip([(-860, 128), (-750, 112), (-550, 78), (-400, 56), (-300, 56)])
FLOOR_Z = 275.0


def floor(x, y, z):
    """Floor board with a rolled edge; its front end runs up into the legshield."""
    top = FLOOR_Z + 60 * step(x, -470, -330) ** 1.5 + (-7) * (np.abs(y) / 250) ** 4
    f = smax((np.abs(y) - W_FLOOR(x)) * .97, smax((z - top) * .82, 254 - 9 * (np.abs(y) / 250) ** 4 - z, 3), 8)
    return smax(smax(f, -945 - x, 8), x - shield_x(y, z) + 2.7, 1)


def tunnel(x, y, z):
    h = Z_TUNNEL(x)
    side = (np.abs(y) - W_TUNNEL(x) - np.maximum(h - z, 0) * .28) * .94
    f = smax(side, (z - h) * .8, 34)
    return smax(smax(smax(f, 262 - z, 4), -862 - x, 6), x - shield_x(y, z) + 2.7, 1)


# ---- body under the seat
SEAL = np.array([(-949, 286), (-895, 292), (-868, 320), (-849, 362), (-841, 427), (-842, 482), (-854, 519), (-881, 559), (-925, 597), (-986, 621), (-1074, 630), (-1163, 622),
                 (-1234, 600), (-1306, 560), (-1361, 514), (-1399, 468), (-1427, 422), (-1448, 380), (-1457, 342), (-1446, 310), (-1429, 288)], float)
B_BODY = pchip([(-1545, 62), (-1500, 84), (-1440, 104), (-1380, 124), (-1300, 143), (-1200, 155), (-1080, 159), (-960, 156), (-880, 150), (-800, 140), (-720, 122), (-680, 112)])
Z_TOP = pchip([(-1300, 640), (-1200, 668), (-700, 668)])
X_FRONT = pchip([(380, -822), (429, -821), (476, -830), (513, -825), (560, -801), (606, -765), (640, -729), (668, -692)])      # concave face under the seat
X_REAR = pchip([(320, -1520), (361, -1521), (399, -1508), (465, -1469), (530, -1424), (601, -1328), (650, -1262), (668, -1232)])


def body(x, y, z):
    side = (np.abs(y) - B_BODY(x)) * .98
    f = smax(side, z - 666, 46)
    f = smax(f, (x - X_FRONT(z)) * .85, 40)
    f = smax(f, (X_REAR(z) - x) * .78, 28)
    return smax(f, 324 - z, 14)


def body_full(x, y, z):
    """Hump, tunnel and floor welded together, hollow around wheel and engine."""
    f = smin(body(x, y, z), tunnel(x, y, z), 46)
    f = smin(f, floor(x, y, z), 22)
    r = np.hypot(x + WHEELBASE, z - AXLE_Z)
    well = smax(np.maximum(r - 262, np.abs(y) - 78), -(x + 1498), 20)                    # wheel arch, the tail closes it
    engine = smax(smax(np.abs(x + 1085) - 185, np.abs(y) - 106, 20), z - 545, 40)        # engine room
    f = smax(f, -smin(well, engine, 20), 5)
    return f


def side_recess(p):
    """How far a point of the body side lies inside the seal of the side panel (negative inside), in side view."""
    return geo.sdf(SEAL, p[:, [0, 2]], 80.0)


# ---- side panels (left one; the right one is mirrored)
W_PANEL = pchip([(-1492, 100), (-1470, 150), (-1440, 194), (-1400, 224), (-1340, 249), (-1277, 270), (-1181, 283), (-1072, 288), (-990, 283), (-943, 272), (-905, 247), (-875, 212), (-852, 160), (-838, 110)])
ZC_PANEL = pchip([(-1470, 330), (-1400, 372), (-1300, 412), (-1200, 428), (-840, 432)])
H_PANEL = pchip([(-1480, 40), (-1457, 62), (-1427, 84), (-1399, 112), (-1361, 142), (-1306, 172), (-1234, 192), (-1163, 206), (-1074, 212), (-986, 206), (-925, 183), (-881, 146), (-854, 104), (-838, 58)])
Z_LOW = pchip([(-1475, 392), (-1455, 352), (-1427, 330), (-1394, 313), (-1324, 304), (-1129, 300), (-950, 302), (-898, 309), (-870, 326), (-852, 362), (-840, 410)])


def panel(x, y, z):
    zc = ZC_PANEL(x)
    crease = 5.5 * step(-(z - 447 - 10 * step(x, -1130, -900)), -7, 7) * step(x, -1475, -1380) * step(-x, 845, 915)      # the lower half is set back
    bead = 3.0 * np.exp(-((z - 356 - 12 * step(x, -1100, -890)) / 6.0) ** 2) * step(x, -1440, -1350) * step(-x, 860, 920)
    w = np.maximum(W_PANEL(x) - crease + bead - 14 * step(-z, -345, -290), 20)
    h = np.maximum(H_PANEL(x), 20)
    a, b = np.maximum(y, 0) / w, np.maximum(z - zc, 0) / h
    r = (a ** 3.4 + b ** 3.4 + 1e-9) ** (1 / 3.4)
    f = (r - 1) * np.minimum(w, h * 1.15) * .9
    return smax(f, (Z_LOW(x) - z) * .9, 20)


# ---- front mudguard: rings around a point inside
FC = np.array([-52.0, 318.0])
_T = np.array([(200, 372), (193, 414), (182, 438), (151, 470), (127, 494), (96, 516), (60, 535), (24, 549), (-21, 559), (-66, 562), (-101, 560), (-145, 552), (-190, 528), (-228, 494),
               (-258, 452), (-285, 385), (-306, 320), (-318, 280), (-322, 240)], float)
_A = np.degrees(np.arctan2(_T[:, 1] - FC[1], _T[:, 0] - FC[0]))
_A = np.where(_A < -90, _A + 360, _A)
R_FENDER = pchip(list(zip(_A, np.hypot(*(_T - FC).T))))
W_FENDER = pchip([(5, 76), (20, 94), (35, 105), (60, 111), (90, 112), (120, 111), (150, 113), (180, 119), (200, 121)])
Z_FENDER = pchip([(-322, 268), (-309, 269), (-186, 270), (-165, 298), (-138, 330), (-112, 358), (-85, 378), (-50, 388), (0, 390), (136, 391), (163, 396), (180, 408), (200, 414)])


def fender(x, y, z):
    dx, dz = x - FC[0], z - FC[1]
    a = np.degrees(np.arctan2(dz, dx))
    a = np.where(a < -90, a + 360, a)
    r, w = R_FENDER(a), W_FENDER(a)
    crease = 1.8 * step(-(z - (432 + .33 * (x + 60) * 0) + 20), -4, 4)                      # line along the side, falling to the front
    bulge = 7 * np.exp(-(((x + 95) / 58) ** 2 + ((z - 470) / 58) ** 2) ** 1.5) * (y < 0)          # room for the spring on the right
    w = w + crease + bulge
    q = ((np.hypot(dx, dz) / r) ** 6.4 + (np.abs(y) / w) ** 6.4 + 1e-12) ** (1 / 6.4)
    return (q - 1) * 105


# ---- horn cover
_n = np.array([(520, -93), (560, -95), (616, -96), (627, -99), (634, -107), (702, -193), (710, -200), (721, -205), (765, -221), (819, -243), (865, -259), (901, -275), (925, -285)], float)
X_NOSE = lambda z: np.interp(z, _n[:, 0], _n[:, 1])


def nose(x, y, z):
    w = 57 + 1.5 * step(z, 640, 900) - 3 * step(-z, -640, -545) + 1.6 * step(-(z - 597 + (x + 99) * .12), -3, 3) + 6 * step(-x, 110, 250) * step(-z, -720, -640)
    f = smax((x - X_NOSE(z) + 9 * (y / 57) ** 2 * step(-z, -745, -670)) * .86, np.abs(y) - w, 11)
    f = smax(f, ((x + 99) * .42 + 566 - z) * .9, 10)
    f = smax(f, z - 906, 12)
    return smax(f, shield_x(y, z) - 1.5 - x, 1)                # ends inside the sheet of the legshield


# ---- glove box
X_BOX = pchip([(425, -345), (450, -378), (496, -395), (541, -403), (587, -396), (642, -385), (714, -361), (764, -340), (790, -314)])
W_BOX = pchip([(425, 196), (523, 206), (640, 208), (718, 205), (790, 200)])


def glovebox(x, y, z):
    f = smax(np.abs(y) - W_BOX(z), z - (781 - 10 * (y / 200) ** 2), 74)
    f = smax(f, (X_BOX(z) - 12 * (np.abs(y) / 200) ** 4 * -1 - x) * .93, 30)
    f = smax(f, 430 - z, 16)
    return smax(f, x - shield_x(y, z) + 2.7, 1)


# ---- handlebar housing
def headset(x, y, z):
    ay = np.abs(y)
    zc = 1003 - (x + 212) * .06
    lamp = smax(np.hypot(ay, z - zc) - 78 - 4 * step(-x, 215, 300), np.abs(x + 264) - 52, 9)
    top = pchip([(-437, 991), (-424, 997), (-344, 1036), (-330, 1050), (-318, 1056), (-291, 1062), (-240, 1062)])(x)
    low = pchip([(-430, 966), (-402, 962), (-380, 942), (-330, 930), (-240, 930)])(x)
    wide = 60 + 8 * step(x, -400, -290)
    mid = smax(smax(ay - wide, z - top, 38), smax(low - z, np.abs(x + 328) - 109, 12), 16)
    f = smin(lamp, mid, 34)
    cx, cz = -322 - .17 * ay, 994 - .13 * ay                                            # arms to the grips: boxes with soft edges
    r = 43 - .155 * ay
    a, b = np.abs(x - cx) * .84, np.abs(z - cz + (x - cx) * .25)
    arm = smax((a ** 3.4 + b ** 3.4 + 1e-9) ** (1 / 3.4) - r, ay - 152, 6)
    f = smin(f, arm, 40)
    c, s = np.cos(np.radians(25.6)), np.sin(np.radians(25.6))
    u, h = (x - axis(z)) * c, z
    neck = smax(np.hypot(u + 5, y) - (34 + 13 * step(h, 885, 960)), 868 + 46 * step(x, -345, -305) - h, 4)
    f = smin(f, smax(neck, h - 985, 4), 26)
    dial = smax(np.hypot((x + 384) / np.cos(.42), y) - 47, -(z - (1003 + (x + 384) * .45)), 3)       # tilted recess of the speedometer
    bowl = smax(np.hypot(ay, z - zc) - 68, -(x + 262), 6)                               # room for the head lamp
    return smax(smax(f, -dial, 5), -bowl, 4)


# ---- seat
W_SEAT = pchip([(-1322, 100), (-1300, 110), (-1270, 118), (-1230, 128), (-1150, 139), (-1050, 147), (-960, 146), (-900, 135), (-836, 118), (-760, 108), (-700, 101), (-660, 98), (-634, 92), (-624, 88)])
Z_SEAT = pchip([(-1322, 770), (-1290, 795), (-1250, 800), (-1200, 798), (-1124, 792), (-966, 787), (-800, 790), (-700, 797), (-655, 801), (-624, 800)])
Z_SEATLOW = pchip([(-1300, 652), (-1263, 650), (-1128, 650), (-969, 656), (-792, 670), (-660, 680), (-624, 684)])


def seat(x, y, z):
    ay = np.abs(y)
    f = smax(ay - W_SEAT(x), z - Z_SEAT(x) + 11 * (ay / 140) ** 2, 34)
    f = smax(f, Z_SEATLOW(x) + 11 - z, 12)
    f = smax(f, np.maximum(x + 628, -1318 - x), 17)
    return f
