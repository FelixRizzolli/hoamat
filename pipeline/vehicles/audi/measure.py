"""All measurements of the Audi RS 6 Avant (C8, 2019).

Units: millimetres, in the frame of the maker's dimension drawing (08/19):
  xa  distance behind the front axle
  y   distance from the centre line (positive = left side of the car)
  z   height as drawn (the car sits DROP lower on its real, loaded tyres)
"""

LENGTH, WIDTH, HEIGHT, WIDTH_MIRRORS = 4995, 1951, 1460, 2120
WHEELBASE, TRACK_FRONT, TRACK_REAR = 2929, 1668, 1650
OVERHANG_FRONT = 959
TYRE_WIDTH, TYRE_ASPECT, RIM_INCH = 285, 30, 22          # 285/30 R22
TYRE_RADIUS = RIM_INCH * 25.4 / 2 + TYRE_WIDTH * TYRE_ASPECT / 100
DROP = 22
MID = -OVERHANG_FRONT + LENGTH / 2                        # xa at half length


def to_world(xa, y, z):
    """Drawing frame to Blender metres: +X forward, +Y left, Z up, origin on the ground."""
    return ((MID - xa) / 1000, y / 1000, (z - DROP) / 1000)


def curve(points):
    """Smooth monotone cubic through (x, value) pairs; constant beyond both ends."""
    xs = [p[0] for p in points]
    ys = [p[1] for p in points]
    n = len(xs)
    d = [(ys[i + 1] - ys[i]) / (xs[i + 1] - xs[i]) for i in range(n - 1)]
    m = [d[0]] + [0.0] * (n - 2) + [d[-1]]
    for i in range(1, n - 1):
        if d[i - 1] * d[i] > 0:
            h0, h1 = xs[i] - xs[i - 1], xs[i + 1] - xs[i]
            w0, w1 = 2 * h1 + h0, h1 + 2 * h0
            m[i] = (w0 + w1) / (w0 / d[i - 1] + w1 / d[i])

    def f(x):
        if x <= xs[0]:
            return ys[0]
        if x >= xs[-1]:
            return ys[-1]
        i = next(k for k in range(n - 1) if x <= xs[k + 1])
        h = xs[i + 1] - xs[i]
        t = (x - xs[i]) / h
        t2, t3 = t * t, t * t * t
        return ((2 * t3 - 3 * t2 + 1) * ys[i] + (t3 - 2 * t2 + t) * h * m[i]
                + (-2 * t3 + 3 * t2) * ys[i + 1] + (t3 - t2) * h * m[i + 1])
    return f


# ---- side view -------------------------------------------------------------
# front-most x of the nose and rear-most x of the tail at a given height
NOSE = curve([(190, -905), (250, -952), (300, -948), (450, -953), (580, -945),
              (660, -925), (720, -885), (800, -840)])
TAIL = curve([(280, 3970), (380, 4022), (500, 4036), (590, 4012), (640, 3968),
              (720, 3955), (850, 3952), (950, 3935), (1060, 3862)])
# centre line over bonnet, windscreen, roof and rear window
CENTRE = curve([(-855, 738), (-700, 828), (-500, 895), (-200, 955), (0, 988), (200, 1010),
                (310, 1022), (600, 1128), (850, 1262), (1130, 1402), (1400, 1470),
                (1700, 1488), (2100, 1489), (2500, 1476), (2900, 1453), (3230, 1425),
                (3420, 1385), (3600, 1270), (3800, 1125), (3870, 1075)])
# character lines
SILL = curve([(-600, 205), (500, 186), (1500, 198), (2500, 214), (3400, 270), (3800, 300)])
LOWER_CREASE = curve([(500, 335), (1500, 362), (2500, 405), (3300, 455)])
SHOULDER = curve([(-640, 700), (-380, 790), (0, 885), (500, 918), (1200, 928), (2000, 955),
                  (2929, 990), (3400, 995), (3800, 975)])
BELT = curve([(-640, 735), (-380, 815), (0, 932), (500, 992), (800, 1008), (1500, 1038),
              (2300, 1058), (3000, 1070), (3420, 1085), (3800, 1045)])
FRAME = curve([(-640, 770), (-380, 835), (0, 952), (520, 1002), (650, 1052), (850, 1160),
               (1100, 1275), (1400, 1362), (1700, 1402), (2100, 1412), (2500, 1394),
               (2900, 1340), (3100, 1275), (3300, 1172), (3420, 1098), (3520, 1112),
               (3800, 1060)])
ROOF_EDGE = curve([(-640, 790), (-380, 862), (0, 966), (520, 1012), (650, 1085), (850, 1195),
                   (1100, 1315), (1400, 1405), (1700, 1442), (2100, 1450), (2500, 1432),
                   (2900, 1402), (3230, 1372), (3420, 1315), (3520, 1255), (3800, 1068)])

# ---- half widths ----------------------------------------------------------
# body side without arch flares, by height
SIDE = curve([(180, 862), (260, 892), (380, 915), (550, 932), (700, 934), (820, 928),
              (900, 918), (1000, 885)])
BELT_Y = curve([(-640, 858), (-380, 875), (0, 872), (500, 858), (900, 838), (1500, 838),
                (2500, 828), (3000, 812), (3420, 778), (3800, 735)])
FRAME_Y = curve([(-640, 835), (-380, 848), (0, 848), (520, 830), (850, 762), (1100, 712),
                 (1400, 672), (2000, 655), (2600, 635), (3000, 615), (3420, 655),
                 (3800, 705)])
ROOF_Y = curve([(-640, 800), (-380, 805), (0, 802), (520, 795), (650, 755), (850, 715),
                (1100, 662), (1400, 615), (2000, 600), (2600, 578), (3200, 548),
                (3520, 598), (3800, 660)])
# plan view of both ends: half width by distance from the nose / from the tail
NOSE_PLAN = [(0, 0), (6, 200), (30, 430), (62, 560), (112, 640), (180, 720), (255, 800),
             (325, 862), (420, 915), (560, 950), (900, 975)]
TAIL_PLAN = [(0, 0), (8, 200), (35, 430), (80, 620), (135, 735), (200, 805), (290, 855),
             (440, 900), (640, 935), (900, 975)]

# ---- wheel arches ----------------------------------------------------------
AXLE_Z = 367                                             # arch centre as drawn
ARCH_R = 418                                             # opening radius
LIP = 40                                                 # width of the flare band
FLARE = 42                                               # how far the flare stands out
