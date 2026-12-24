"""Residential street lamp as in Passeyder Weg, Auer: slim galvanised mast with a flat LED head on top."""
import numpy as np
from prop_mesh import Model, unit

NAME = 'SM_Prop_LampResidential'

STEEL, DARK, BLACK = 'MI_PropGalvanised', 'MI_PropPaintDark', 'MI_PropPlasticBlack'
WHITE, LENS, GLASS = 'MI_PropPlasticWhite', 'MI_PropLampLens', 'MI_PropLampGlass'
HOUSING, CONCRETE = 'MI_PropPaintAluminium', 'MI_PropConcrete'
MATERIALS = {HOUSING: dict(colour=(.46, .47, .48), roughness=.4, metallic=.35),
             CONCRETE: dict(colour=(.23, .22, .2), roughness=.92, metallic=0.)}

MAST_TOP = 5.50                     # end of the mast spigot
FOOT_RADIUS, TOP_RADIUS = .051, .039
PIVOT = np.array([0., 5.548, 0.])   # tilt joint of the head
TILT = np.radians(5.)               # nose up

# head in its own frame: (forward, half width, underside, top), forward from the tilt joint
BODY = [(-.105, .085, .016, .050), (-.092, .110, .004, .068), (-.070, .120, .000, .078),
        (.105, .132, .000, .076), (.130, .135, .006, .060), (.150, .135, .010, .058), (.300, .134, .010, .053),
        (.440, .126, .010, .044), (.470, .115, .014, .038), (.482, .095, .018, .032)]
WINDOW = (.145, .445, .108)         # LED window: from, to, half width

LUMENS, CONE, RADIUS, KELVIN = 3600, 75, 16, 3000


def tilted(point):
    u, v, z = point
    c, s = np.cos(TILT), np.sin(TILT)
    return PIVOT + [u * c - v * s, u * s + v * c, z]


def add_tilted(target, head):
    """Turn a part built in the head frame around the tilt joint and add it."""
    c, s = np.cos(TILT), np.sin(TILT)
    R = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])
    for material, (pos, uv, nor, idx) in head.parts.items():
        p, n, t = np.concatenate(pos), np.concatenate(nor), np.concatenate(uv)
        target.add(material, p @ R.T + PIVOT, n @ R.T, t, np.concatenate(idx))


def ring(half, low, high, radius=.014, steps=5):
    """Rounded rectangle cross section as (z, v) points."""
    radius = min(radius, (high - low) * .45)
    out = []
    for k, (sz, sv) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
        centre = np.array([sz * (half - radius), high - radius if sv > 0 else low + radius])
        for a in np.linspace(k * np.pi / 2, (k + 1) * np.pi / 2, steps):
            out.append(centre + radius * np.array([np.cos(a), np.sin(a)]))
    return np.array(out)


def loft(m, material, stations):
    """Closed body through cross sections. Sharp between sections, smooth around each one."""
    rings = [np.c_[np.full(len(r), u), r[:, 1], r[:, 0]] for u, r in
             ((s[0], ring(*s[1:])) for s in stations)]
    n = len(rings[0])
    for a, b in zip(rings, rings[1:]):
        pos = np.r_[a, b]
        nor = []
        for edge in (a, b):
            around = np.roll(edge, -1, 0) - np.roll(edge, 1, 0)
            normal = unit(np.cross(b - a, around))
            inner = edge - [edge[0, 0], edge[:, 1].mean(), 0]
            normal[(normal * inner).sum(1) < 0] *= -1
            nor.append(normal)
        tris = [t for j in range(n) for t in ((j, (j + 1) % n, n + j), ((j + 1) % n, n + (j + 1) % n, n + j))]
        m.faces(material, pos, np.r_[nor[0], nor[1]], tris, pos.mean(0))
    for end, out in ((rings[0], -1), (rings[-1], 1)):
        pos = np.r_[end, [end.mean(0)]]
        tris = [(j, (j + 1) % n, n) for j in range(n)]
        m.faces(material, pos, [[out, 0, 0]] * len(pos), tris, end.mean(0) - [out, 0, 0])


def shell(m, material, radius_at, y0, y1, middle, half, thick=.004, grow=0.):
    """Curved plate that follows the mast, for the inspection door. Angles from +x towards +z."""
    angle = np.linspace(middle - half, middle + half, 13)
    n = np.c_[np.cos(angle), np.zeros(13), np.sin(angle)]
    inner = [n * (radius_at(y) + grow - .001) + [0, y, 0] for y in (y0, y1)]
    outer = [n * (radius_at(y) + grow + thick) + [0, y, 0] for y in (y0, y1)]
    tris = [t for j in range(12) for t in ((j, j + 1, 13 + j), (j + 1, 14 + j, 13 + j))]
    axis = np.array([0, (y0 + y1) / 2, 0])
    pos = np.r_[outer[0], outer[1]]
    m.faces(material, pos, np.r_[n, n], tris, axis)
    centre = (outer[0][6] + inner[1][6]) / 2
    for k, up in ((0, -1), (1, 1)):
        m.faces(material, np.r_[inner[k], outer[k]], [[0, up, 0]] * 26, tris, centre)
    for j in (0, 12):
        quad = [inner[0][j], outer[0][j], outer[1][j], inner[1][j]]
        normal = unit(np.cross(quad[1] - quad[0], quad[3] - quad[0]))
        if normal @ (quad[0] - centre) < 0:
            normal = -normal
        m.faces(material, quad, [normal] * 4, [(0, 1, 2), (0, 2, 3)], centre)


def screw(m, at, towards, size=.007, material=STEEL):
    """Washer and hex head on a surface."""
    at, d = np.asarray(at, float), unit(towards)
    m.tube(material, [at - d * .002, at + d * .002], size * 1.4, 12)
    m.tube(material, [at + d * .002, at + d * .008], size, 6)


def mast_radius(y):
    return FOOT_RADIUS + (TOP_RADIUS - FOOT_RADIUS) * y / (MAST_TOP - .16)


def foot(m):
    m.lathe(CONCRETE, [(.175, -.12), (.175, .012), (.163, .024), (.072, .032)], 32)
    m.lathe(CONCRETE, [(.072, .032), (.058, .048), (.052, .05)], 32)         # mortar fillet
    m.lathe(BLACK, [(mast_radius(0) + .0015, .045), (mast_radius(.16) + .0015, .16)], 32)   # anti rust sleeve


def door(m):
    """Flush door of the terminal box on the pavement side."""
    back = np.pi
    shell(m, DARK, mast_radius, .552, .928, back, .66, thick=.001)          # shadow gap
    shell(m, STEEL, mast_radius, .558, .922, back, .61, thick=.0035)
    for y in (.60, .88):
        r = mast_radius(y) + .0035
        screw(m, (-r, y, 0), (-1, 0, 0), .006)
        m.tube(BLACK, [(-r - .008, y, 0), (-r - .0086, y, 0)], .003, 3)     # triangular key
    screw(m, (-mast_radius(.45), .45, 0), (-1, 0, 0), .005)                 # earth bolt


def mast(m):
    top = MAST_TOP - .16
    m.lathe(STEEL, [(FOOT_RADIUS, -.12), (FOOT_RADIUS, 0)], 32)
    m.lathe(STEEL, [(mast_radius(y), y) for y in np.linspace(0, top, 9)], 32)
    m.lathe(STEEL, [(TOP_RADIUS, top), (TOP_RADIUS + .002, top + .004), (TOP_RADIUS + .002, top + .012),
                    (.030, top + .03), (.030, MAST_TOP - .02)], 32)         # weld ring and spigot


def joint(m):
    """Cast socket over the spigot with clamp screws, and the tilt knuckle on top."""
    m.lathe(HOUSING, [(.034, 5.415), (.041, 5.425), (.041, 5.505), (.036, 5.52), (.03, 5.53)], 32)
    for y in (5.443, 5.482):
        for d in (-1, 1):
            screw(m, (0, y, d * .041), (0, 0, d), .0065)
    m.box(HOUSING, (0, 5.535, 0), (.052, .03, .066), .008)
    m.tube(HOUSING, [(0, PIVOT[1], -.047), (0, PIVOT[1], .047)], .019, 24)
    for d in (-1, 1):
        screw(m, (0, PIVOT[1], d * .047), (0, 0, d), .008)


def head_solid():
    m = Model()
    loft(m, HOUSING, BODY)
    m.box(BLACK, (.118, .040, 0), (.004, .046, .236), .001)                 # gasket between the two parts
    for z in np.linspace(-.095, .095, 9):                                    # cooling fins
        fin = [np.array([.150 + .215 * (i & 1) + (.012 if i & 2 and not i & 1 else 0),
                         (.050 if not i & 1 else .044) + (.015 - .005 * (i & 1) if i & 2 else 0),
                         z + ((i >> 2 & 1) - .5) * .005]) for i in range(8)]
        m.block(HOUSING, fin, .0015)
    for z in (-.075, .075):                                                  # screws of the driver cover
        screw(m, (-.045, .078, z), (0, 1, 0), .005)
        screw(m, (-.045, .0, z), (0, -1, 0), .005)
    m.box(DARK, (.035, -.0005, 0), (.085, .004, .15), .001)                  # underside hatch
    screw(m, (.07, -.002, 0), (0, -1, 0), .006)

    start, end, half = WINDOW
    mid, length = (start + end) / 2, end - start
    for z in (-half, half):                                                  # window frame
        m.box(HOUSING, (mid, .005, z), (length + .022, .012, .018), .004)
    for u in (start, end):
        m.box(HOUSING, (u, .005, 0), (.018, .012, 2 * half - .016), .004)
    for u in (start + .014, end - .014):
        for z in (-half, half):
            screw(m, (u, -.001, z), (0, -1, 0), .0035)
    m.box(DARK, (mid, .0105, 0), (length - .014, .004, 2 * half - .016), .001)
    for u0 in (mid - .068, mid + .068):                                      # two LED modules
        m.box(WHITE, (u0, .0075, 0), (.122, .004, .176), .001)
        for u in np.linspace(u0 - .043, u0 + .043, 4):
            for z in np.linspace(-.068, .068, 6):
                m.lathe(LENS, [(.003, .002), (.0068, .0035), (.0085, .0058)], 12, (u, 0, z))
    return m


def head_glass():
    m = Model()
    start, end, half = WINDOW
    m.box(GLASS, ((start + end) / 2, .0003, 0), (end - start - .016, .003, 2 * half - .016), .001)
    return m


def build():
    m = Model()
    foot(m)
    mast(m)
    door(m)
    joint(m)
    add_tilted(m, head_solid())
    return m


def glass():
    m = Model()
    add_tilted(m, head_glass())
    return m


LIGHTS = [dict(at=tuple(tilted(((WINDOW[0] + WINDOW[1]) / 2, -.02, 0)).round(3).tolist()),
               aim=(round(float(np.sin(TILT)), 3), round(float(-np.cos(TILT)), 3), 0.),
               lumens=LUMENS, cone=CONE, radius=RADIUS, kelvin=KELVIN)]

COLLISION = [((0., MAST_TOP / 2, 0.), (.11, MAST_TOP, .11))]
