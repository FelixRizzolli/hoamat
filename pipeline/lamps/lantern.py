"""Path and street lamp with a modern lantern head, as along the Fleimstalstrasse in Auer / Ora.

A tapered round mast on a small concrete foot carries a wide, square, gently curved roof on four flat
arms. The arms are open (no glass) and the flat LED module under the roof shines only downwards.

Model space: x towards the road, y up, z right, metres, origin on the ground at the centre of the foot.
"""
import numpy as np
from prop_mesh import Model, unit

NAME = 'SM_Prop_LampLantern'

# sizes in metres
HEIGHT = 4.5                        # top of the roof
BASE_R, TOP_R = .064, .040          # mast radius at the ground and below the sleeve
SLEEVE_R, SLEEVE_LOW = .060, 3.82   # light grey sleeve on top of the mast
COLLAR_Y = 4.00                     # where the arms leave the collar
ROOF_Y = 4.40                       # underside rim of the roof
ROOF_HALF = .27                     # half side of the square roof, at the middle of an edge
ROOF_BOW = .025                     # the sides bulge outwards by this much
ROOF_CAMBER = .015                  # the edges rise in the middle by this much
CORNER_R = .03
FOOT_R = .22
SIDES = 32

MAST, ROOF = 'MI_PropLampMast', 'MI_PropLampRoof'
SLEEVE, CONCRETE = 'MI_PropLampSleeve', 'MI_PropConcrete'
DARK, BLACK = 'MI_PropPaintDark', 'MI_PropPlasticBlack'
LENS, LABEL, STEEL = 'MI_PropLampLens', 'MI_PropPlasticWhite', 'MI_PropGalvanised'

MATERIALS = {
    MAST: dict(colour=(.19, .21, .22), roughness=.5, metallic=.45),
    ROOF: dict(colour=(.23, .28, .25), roughness=.45, metallic=.45),
    SLEEVE: dict(colour=(.36, .39, .40), roughness=.45, metallic=.45),
    CONCRETE: dict(colour=(.22, .212, .19), roughness=.9, metallic=0.),
}

LIGHTS = [dict(at=(0, ROOF_Y - .02, 0), aim=(0, -1, 0), lumens=3000, cone=75, radius=14, kelvin=3000)]

COLLISION = [((0, COLLAR_Y / 2, 0), (.13, COLLAR_Y, .13)),
             ((0, (COLLAR_Y + HEIGHT) / 2, 0), (.56, HEIGHT - COLLAR_Y, .56))]


def grid(m, material, rows, closed=True):
    """Smooth surface through rows of points (rows x points x 3).

    The front side is the one of cross(next row - row, next point - point)."""
    p = np.asarray(rows, float)
    if closed:
        p = np.concatenate([p, p[:, :1]], axis=1)
    du = np.gradient(p, axis=1)
    if closed:
        du[:, 0] = du[:, -1] = (p[:, 1] - p[:, -2]) / 2
    n = unit(np.cross(np.gradient(p, axis=0), du))
    r, c = p.shape[:2]
    i = (np.arange(r - 1)[:, None] * c + np.arange(c - 1)).ravel()
    tris = np.r_[np.c_[i, i + c, i + 1], np.c_[i + 1, i + c, i + c + 1]]
    u = np.r_[0, np.cumsum(np.linalg.norm(np.diff(p[0], axis=0), axis=1))]
    uv = np.c_[np.tile(u, r), -p.reshape(-1, 3)[:, 1]]
    m.add(material, p.reshape(-1, 3), n.reshape(-1, 3), uv, tris)


def turn(radius_heights, sides=SIDES):
    """Rows for a turned part: a list of (radius, height), bottom to top."""
    a = np.linspace(0, 2 * np.pi, sides, endpoint=False)
    return [np.c_[r * np.cos(a), np.full(sides, y), r * np.sin(a)] for r, y in radius_heights]


def turned(m, material, *bands):
    """Each band is shaded smooth; between two bands there is a hard edge."""
    for band in bands:
        grid(m, material, turn(band))


def outline(half, y):
    """One ring of the roof: a square with bowed sides and rounded corners, `half` wide at mid side."""
    k = half / ROOF_HALF
    bow, r = ROOF_BOW * k, CORNER_R * k
    a = half - bow - r
    side = []
    for s in np.linspace(-1, 1, 13)[:-1]:
        side.append((half - bow * s * s, a * s, s))
    for t in np.linspace(0, np.pi / 2, 7)[:-1]:
        side.append((a + r * np.cos(t), a + r * np.sin(t), 1))
    x, z, s = np.array(side).T
    lift = y + ROOF_CAMBER * k * (1 - s ** 2)
    ring = np.c_[x, lift, z]
    quarters = []
    for _ in range(4):
        quarters.append(ring)
        ring = ring[:, [2, 1, 0]] * [-1, 1, 1]       # quarter turn from +x towards +z
    return np.concatenate(quarters)


def roof(m):
    def band(material, *half_y):
        grid(m, material, [outline(h, ROOF_Y + y) for h, y in half_y])
    h = ROOF_HALF
    # underside: dark reflector ceiling, the wall of the recess and the flange around it
    band(BLACK, (.001, .024), (h * .5, .024), (h - .055, .024))
    band(ROOF, (h - .055, .024), (h - .05, 0))
    band(ROOF, (h - .05, 0), (h - .008, 0))
    band(ROOF, (h - .008, 0), (h - .002, .003), (h, .009))
    band(ROOF, (h, .009), (h, .036))
    band(ROOF, (h, .036), (h - .003, .043), (h - .012, .047))
    # shadow gap, then the low dome
    band(DARK, (h - .012, .047), (h - .014, .051))
    band(ROOF, (h - .014, .051), (h - .045, .060), (h * .66, .078), (h * .42, .092), (h * .2, .098), (.001, .100))


def led_module(m):
    y = ROOF_Y + .024
    m.box(DARK, (0, y - .005, 0), (.215, .012, .195), .004)
    m.box(LENS, (0, y - .013, 0), (.185, .006, .165), .002)
    for x in np.linspace(-.066, .066, 5):
        for z in np.linspace(-.056, .056, 4):
            m.lathe(LENS, [(.012, y - .016), (.009, y - .020), (.002, y - .022)], 10, (x, 0, z))
    for x in (-.098, .098):
        for z in (-.088, .088):
            m.lathe(STEEL, [(.004, y - .014), (.005, y - .010)], 8, (x, 0, z))
    m.box(LABEL, (.165, y - .002, .03), (.022, .002, .065), .0005)      # type label
    for x in (-.238, .238):                                             # screws of the flange
        for z in (-.11, .11):
            m.lathe(STEEL, [(.005, ROOF_Y - .004), (.007, ROOF_Y + .001)], 10, (x, 0, z))
            m.lathe(STEEL, [(.005, ROOF_Y - .004), (.007, ROOF_Y + .001)], 10, (z, 0, x))


def blade(m, angle):
    """One flat arm from the collar to a corner of the roof, wider at the top."""
    out = np.array([np.cos(angle), 0, np.sin(angle)])
    across = np.array([-np.sin(angle), 0, np.cos(angle)])
    corner = ROOF_HALF - ROOF_BOW - CORNER_R * (1 - np.sqrt(.5))       # per axis
    far = corner * np.sqrt(2)
    # distance from the mast axis, height, width, thickness
    path = [(.040, COLLAR_Y - .02, .036, .020), (.058, COLLAR_Y + .045, .036, .016),
            (.088, COLLAR_Y + .100, .039, .014), (.135, COLLAR_Y + .163, .044, .013),
            (far - .055, ROOF_Y - .070, .058, .013), (far - .014, ROOF_Y - .015, .064, .015),
            (far - .002, ROOF_Y + .014, .060, .018), (far - .006, ROOF_Y + .040, .046, .016)]
    p = np.array([out * r + [0, y, 0] for r, y, _, _ in path])
    along = unit(np.gradient(p, axis=0))
    rings = []
    for point, t, (_, _, w, d) in zip(p, along, path):
        normal = unit(np.cross(across, t))
        b = .004
        section = [(w / 2 - b, d / 2), (-w / 2 + b, d / 2), (-w / 2, d / 2 - b), (-w / 2, -d / 2 + b),
                   (-w / 2 + b, -d / 2), (w / 2 - b, -d / 2), (w / 2, -d / 2 + b), (w / 2, d / 2 - b)]
        rings.append([point + across * u + normal * v for u, v in section])
    rings = np.array(rings)
    mid = rings.mean(1)
    for j in range(8):            # every face of the section by itself, so its edges stay sharp
        strip = rings[:, [j, (j + 1) % 8]]
        face = strip.mean((0, 1)) - mid.mean(0)
        normal = np.cross(strip[1, 0] - strip[0, 0], strip[0, 1] - strip[0, 0])
        if normal @ face < 0:
            strip = strip[:, ::-1]
        grid(m, ROOF, strip, closed=False)
    for k, sign in ((0, -1), (len(path) - 1, 1)):
        tris = [(0, j, j + 1) for j in range(1, 7)]
        m.faces(ROOF, rings[k], [along[k] * sign] * 8, tris, mid[k] - along[k] * sign)


def collar(m):
    """Round collar that holds the arms, and the light grey sleeve below it."""
    turned(m, ROOF, [(SLEEVE_R - .004, COLLAR_Y - .045), (SLEEVE_R + .002, COLLAR_Y - .038)],
           [(SLEEVE_R + .002, COLLAR_Y - .038), (SLEEVE_R + .002, COLLAR_Y)],
           [(SLEEVE_R + .002, COLLAR_Y), (.052, COLLAR_Y + .022), (.040, COLLAR_Y + .034)],
           [(.040, COLLAR_Y + .034), (.012, COLLAR_Y + .046), (.001, COLLAR_Y + .048)])
    turned(m, DARK, [(SLEEVE_R - .006, COLLAR_Y - .055), (SLEEVE_R - .006, COLLAR_Y - .042)])
    low, high = SLEEVE_LOW, COLLAR_Y - .052
    turned(m, SLEEVE, [(TOP_R, low - .006), (SLEEVE_R - .004, low)],
           [(SLEEVE_R - .004, low), (SLEEVE_R, low + .006)],
           [(SLEEVE_R, low + .006), (SLEEVE_R, high - .006)],
           [(SLEEVE_R, high - .006), (SLEEVE_R - .006, high)],
           [(SLEEVE_R - .006, high), (.001, high)])
    turned(m, DARK, [(TOP_R + .006, low - .032), (TOP_R + .009, low - .026)],       # rubber ring
           [(TOP_R + .009, low - .026), (TOP_R + .009, low - .008)],
           [(TOP_R + .009, low - .008), (TOP_R + .003, low - .002)])
    for a in (.6, .6 + np.pi):      # grub screws
        d = np.array([np.cos(a), 0, np.sin(a)])
        at = d * (SLEEVE_R - .002) + [0, low + .035, 0]
        m.tube(STEEL, [at, at + d * .006], .007, 10)


def mast_radius(y):
    return float(np.interp(y, [0, SLEEVE_LOW], [BASE_R, TOP_R]))


def patch(m, material, y0, y1, half_angle, proud, angle=0.):
    """A thin curved plate that lies on the mast, centred on `angle` (0 faces the road)."""
    def row(y, grow, a_half):
        a = np.linspace(angle - a_half, angle + a_half, 9)
        r = mast_radius(y) + grow
        return np.c_[r * np.cos(a), np.full(9, y), r * np.sin(a)]
    edge = .004
    inner = half_angle - edge / mast_radius(y0)
    grid(m, material, [row(y0 + edge, proud, inner), row(y1 - edge, proud, inner)], closed=False)
    grid(m, material, [row(y0, 0, half_angle), row(y0 + edge, proud, inner)], closed=False)
    grid(m, material, [row(y1 - edge, proud, inner), row(y1, 0, half_angle)], closed=False)
    for sign in (-1, 1):
        a = [angle + sign * half_angle, angle + sign * inner]
        side = [[(mast_radius(y) + g) * np.cos(t), y, (mast_radius(y) + g) * np.sin(t)]
                for t, g, y in ((a[0], 0, y0), (a[1], proud, y0 + edge))]
        top = [[(mast_radius(y) + g) * np.cos(t), y, (mast_radius(y) + g) * np.sin(t)]
               for t, g, y in ((a[0], 0, y1), (a[1], proud, y1 - edge))]
        strip = np.array([side, top])
        grid(m, material, strip if sign < 0 else strip[:, ::-1], closed=False)


def mast(m):
    heights = np.linspace(-.1, SLEEVE_LOW, 9)
    turned(m, MAST, [(mast_radius(y), y) for y in heights])
    # inspection door with its seam and lock, facing the road
    patch(m, DARK, .892, 1.288, .80, .0015)
    patch(m, MAST, .90, 1.28, .74, .006)
    for y in (.95, 1.23):
        r = mast_radius(y)
        m.tube(DARK, [(r, y, 0), (r + .0085, y, 0)], .009, 12)
    patch(m, LABEL, 2.16, 2.23, .42, .0012, -.25)      # pole number
    for y, a in ((.24, -.3), (1.62, 1.9)):
        d = np.array([np.cos(a), 0, np.sin(a)])
        at = d * (mast_radius(y) - .002) + [0, y, 0]
        m.tube(DARK, [at, at + d * .008], .011, 12)


def foot(m):
    """Flat round concrete footing, almost flush with the pavement, and the grout ring around the mast."""
    turned(m, CONCRETE, [(FOOT_R, -.12), (FOOT_R, .006)],
           [(FOOT_R, .006), (FOOT_R - .005, .011), (FOOT_R - .014, .013)],
           [(FOOT_R - .014, .013), (.11, .018), (BASE_R + .022, .020)],
           [(BASE_R + .022, .020), (BASE_R + .008, .030), (BASE_R - .004, .034)])


def build():
    m = Model()
    foot(m)
    mast(m)
    collar(m)
    for k in range(4):
        blade(m, np.pi / 4 + k * np.pi / 2)
    roof(m)
    led_module(m)
    return m


def glass():
    """The close-up shows sky and leaves between the arms without reflections: the lantern is open."""
    return None
