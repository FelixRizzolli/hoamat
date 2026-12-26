"""Outlines in millimetres: side = (xa, z), front and rear = (|y|, z), top = (xa, |y|)."""
import numpy as np

from geo import smooth, resample, arr


def rounded(points):
    """Closed outline from corners (u, v, radius)."""
    out = []
    p = [arr(q[:2]) for q in points]
    for i, (a, b, c) in enumerate(zip(p[-1:] + p[:-1], p, p[1:] + p[:1])):
        r = points[i][2]
        u, v = (a - b) / np.hypot(*(a - b)), (c - b) / np.hypot(*(c - b))
        t = np.arccos(np.clip(u @ v, -1, 1))
        if r <= 0 or t > 3.1:
            out.append(b)
            continue
        d = r / np.tan(t / 2)
        m = b + (u + v) / np.hypot(*(u + v)) * r / np.sin(t / 2)
        s, e = b + u * d - m, b + v * d - m
        a0 = np.arctan2(s[1], s[0])
        da = (np.arctan2(e[1], e[0]) - a0 + np.pi) % (2 * np.pi) - np.pi
        n = max(3, int(abs(da) * np.sqrt(r) / .75))
        out += [m + r * np.array([np.cos(a0 + da * k / n), np.sin(a0 + da * k / n)]) for k in range(n + 1)]
    return np.array(out)


# ---- side
DOOR = rounded([(581, 505, 55), (579, 1050, 200), (604, 1108, 200), (868, 1545, 80), (1541, 1556, 14), (1530, 1040, 0), (1531, 940, 40),
                (1446, 620, 200), (1419, 512, 62)])
DOOR_PRESS = rounded([(618, 1087, 0), (852, 1522, 48), (1496, 1535, 30), (1464, 1103, 0)])       # recess around the pane
DOOR_GLASS = rounded([(678, 1100, 0), (678, 1186, 4), (854, 1488, 22), (1478, 1511, 22), (1441, 1114, 0)])
CORNER_PLATE = [(622, 1099), (678, 1099), (678, 1192)]                                            # painted triangle in front of the pane
QUARTER_PRESS = rounded([(1630, 1537, 78), (2352, 1552, 80), (2392, 1134, 82), (1640, 1117, 82)])
QUARTER_SEAL = rounded([(1655, 1511, 58), (2331, 1523, 55), (2371, 1154, 52), (1671, 1137, 58)])
QUARTER_GLASS = rounded([(1667, 1501, 50), (2322, 1512, 47), (2359, 1165, 44), (1681, 1148, 50)])
QUARTER_SCREWS = [(1685, 1428), (1692, 1201), (2318, 1313)]
VENTS = [(2402 + i * 2.5, 1132 - i * 25, 110) for i in range(3)]                                  # pressed slots behind the quarter window
BONNET_SLOTS = [((213, 966), (330, 973), 11), ((213, 940), (330, 947), 11)]
HINGE_UP, HINGE_LOW = (580, 984), (580, 664)
HINGE_UP_DISH = None
HINGE_LOW_DISH = rounded([(500, 712, 26), (640, 712, 30), (684, 690, 26), (684, 640, 26), (640, 622, 30), (500, 618, 26)])
HANDLE_DISH = rounded([(1277, 1022, 20), (1467, 1026, 20), (1467, 950, 20), (1277, 946, 20)])
HANDLE = rounded([(1304, 1003, 4), (1433, 1005, 4), (1433, 979, 5), (1304, 977, 5)])
LOCK = (1407, 911)
SIDE_LAMP = rounded([(-334, 838, 6), (-272, 840, 6), (-272, 807, 6), (-334, 804, 6)])                    # small repeater of the European cars
FUEL = (2447, 843, 42)                                                                            # right side only: centre, radius
STRIPE = [(-352, 0), (572, 0), (590, 0), (1518, 0), (1532, 0), (2618, 0)]

# wheel arches: seam of the flare on the body, and its lower edge
SEAM_FRONT = arr([(-392, 603), (-372, 652), (-300, 727), (-200, 789), (-100, 824), (0, 836), (50, 837), (110, 834), (200, 815), (300, 767), (380, 703), (440, 626), (470, 555), (482, 493)])
LIP_FRONT = arr([(-306, 609), (-296, 632), (-245, 675), (-180, 712), (-100, 739), (0, 748), (50, 750), (110, 746), (200, 719), (290, 655), (345, 592), (385, 530), (403, 492)])
SEAM_REAR = arr([(1551, 497), (1562, 565), (1585, 625), (1640, 705), (1720, 780), (1800, 825), (1900, 857), (2000, 867), (2050, 867), (2130, 856), (2200, 836), (2300, 780), (2380, 714), (2436, 652)])
LIP_REAR = arr([(1613, 497), (1628, 553), (1662, 617), (1705, 667), (1762, 713), (1830, 748), (1900, 768), (2000, 777), (2060, 777), (2130, 768), (2200, 743), (2270, 698), (2333, 652)])


def spline(p, step=14):
    """Even points along a smooth curve through p."""
    import skin
    p = arr(p)
    s = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(p, axis=0).T))])
    n = int(s[-1] / step) + 1
    q = np.linspace(0, s[-1], n)
    c = np.stack([catmull(s, p[:, i], q) for i in (0, 1)], 1)
    return c


def catmull(s, v, q):
    i = np.clip(np.searchsorted(s, q, side='right') - 1, 0, len(s) - 2)
    m = np.gradient(v, s)
    h = s[i + 1] - s[i]
    t = (q - s[i]) / h
    t2, t3 = t * t, t * t * t
    return (2 * t3 - 3 * t2 + 1) * v[i] + (t3 - 2 * t2 + t) * h * m[i] + (3 * t2 - 2 * t3) * v[i + 1] + (t3 - t2) * h * m[i + 1]


def flare(seam, lip, n=72):
    """Matching points along seam and lip."""
    a, b = spline(seam, 4), spline(lip, 4)
    k = np.linspace(0, 1, n)
    f = lambda c: np.stack([np.interp(k * (len(c) - 1), np.arange(len(c)), c[:, i]) for i in (0, 1)], 1)
    return f(a), f(b)


def arch(seam, lip, low):
    """Cut in the body skin, hidden under the middle of the flare, closed below the sill."""
    a, b = flare(seam, lip)
    c = a * .55 + b * .45
    return np.concatenate([[(c[0, 0], low)], c, [(c[-1, 0], low)]])


ARCH_FRONT = arch(SEAM_FRONT, LIP_FRONT, 380)
ARCH_REAR = arch(SEAM_REAR, LIP_REAR, 380)

# ---- front
WINDSCREEN = rounded([(-603, 1153, 66), (-557, 1548, 66), (0, 1568, 2600), (557, 1548, 66), (603, 1153, 66)])     # outer edge of the rubber
WINDSCREEN_CLEAR = rounded([(-572, 1183, 44), (-531, 1521, 44), (0, 1541, 2600), (531, 1521, 44), (572, 1183, 44)])
FACE = rounded([(-594, 657, 14), (-594, 851, 14), (594, 851, 14), (594, 657, 14)])                             # opening for lamps and grille
BEZEL = rounded([(352, 658, 8), (352, 850, 8), (593, 850, 12), (597, 658, 12)])
BEZEL_IN = rounded([(364, 671, 9), (364, 843, 9), (575, 843, 9), (577, 671, 9)])
LAMP = (474, 752, 84)
GRILLE = rounded([(-347, 657, 8), (-347, 850, 8), (347, 850, 8), (347, 657, 8)])
GRILLE_ROWS = [(803, 844), (754, 796), (706, 748), (662, 700)]
VALANCE_CUT = [(-245, 590), (-205, 614), (205, 614), (245, 590)]
BUMPER_LAMP = rounded([(396, 480, 6), (396, 546, 6), (570, 546, 6), (570, 480, 6)])
BUMPER_LAMP_SPLIT = 482                                                                           # inside white position light, outside amber indicator
BUMPER_DISH = rounded([(384, 471, 12), (384, 554, 12), (586, 554, 12), (586, 471, 12)])

# ---- rear
BOOT = rounded([(-594, 612, 8), (-592, 945, 60), (-575, 1190, 200), (-527, 1575, 60), (0, 1604, 2600), (527, 1575, 60), (575, 1190, 200), (592, 945, 60), (594, 612, 8)])
REAR_PRESS = rounded([(-507, 1130, 72), (-466, 1536, 72), (0, 1552, 2600), (466, 1536, 72), (507, 1130, 72)])
REAR_SEAL = rounded([(-497, 1140, 60), (-457, 1526, 60), (0, 1541, 2600), (457, 1526, 60), (497, 1140, 60)])
REAR_GLASS = rounded([(-468, 1167, 36), (-433, 1500, 36), (0, 1514, 2600), (433, 1500, 36), (468, 1167, 36)])
BOOT_PANEL = rounded([(-481, 691, 26), (-481, 820, 26), (529, 820, 26), (529, 691, 26)])                      # y positive = left
BOOT_HANDLE = rounded([(402, 1003, 4), (402, 1031, 4), (531, 1031, 4), (531, 1003, 4)])
BOOT_DISH = rounded([(402, 973, 14), (402, 1033, 6), (531, 1033, 6), (531, 973, 14)])
BOOT_LOCK = (520, 853)
BOOT_HINGES = [(-566, 1318), (-592, 729)]
BOOT_HINGE_DISH = [rounded([(y - 60, z - h, 0), (y - 60, z + h, 0), (y + 38, z + h, 34), (y + 76, z + 12, 44), (y + 76, z - 12, 44), (y + 38, z - h, 34)]) for (y, z), h in zip(BOOT_HINGES, (62, 62))]
REAR_LAMP = rounded([(333, 502, 9), (333, 587, 9), (657, 587, 9), (657, 502, 9)])
REAR_LAMP_SPLITS = (400, 566)

# ---- top
BONNET_GAP_X = 404
BAY = rounded([(-385, 560, 40), (330, 600, 20), (330, 0, 0), (-385, 0, 0)])
COWL_VENT = [(-150 - i * 11.2, 480, 545) for i in range(24)]                                      # right half: y, xa from, xa to
