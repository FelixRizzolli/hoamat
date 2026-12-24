"""Mast of the main road in Auer: a tall grey mast with a flat box head over the road and, in the
double version, a second head clamped lower on the far side that lights the cycle path.

Sizes were fitted to street-level photos. The foot was hidden in them and is a normal buried mast.
"""
import numpy as np
from prop_mesh import Model, rounded_rect, unit

NAME = 'SM_Prop_LampMainRoad'

MAST, BLACK, DARK = 'MI_PropPaintMast', 'MI_PropPlasticBlack', 'MI_PropPaintDark'
STEEL, LENS, GLASS = 'MI_PropGalvanised', 'MI_PropLampLens', 'MI_PropLampGlass'
MIRROR, CONCRETE = 'MI_PropLampReflector', 'MI_PropConcrete'
MATERIALS = {MAST: dict(colour=(.17, .19, .21), roughness=.45, metallic=.35),
             MIRROR: dict(colour=(.2, .21, .2), roughness=.35, metallic=.9),
             CONCRETE: dict(colour=(.22, .21, .19), roughness=.9, metallic=0.),
             GLASS: dict(colour=(.09, .1, .09), roughness=.08, metallic=0., opacity=.65)}

SIDES = 32
TOP = 7.34                                  # end of the mast
RADIUS = ((0, .076), (6.0, .062), (TOP, .055))     # (height, mast radius)
LEAN, LEAN_FROM = .08, 5.0                  # the top bends this far towards the road
HEAD = dict(length=.58, width=.40, height=.11, corner=.018)
WINDOW = dict(start=.23, end=.52, width=.27)       # measured from the mast end of the head
ROAD = dict(bottom=7.20, gap=.12)           # head over the road: underside, mast axis to head
PATH = dict(bottom=5.96, gap=.10)           # head over the cycle path


def lean(y):
    return LEAN * (max(y - LEAN_FROM, 0) / (TOP - LEAN_FROM)) ** 2


def radius(y):
    return float(np.interp(y, *zip(*RADIUS)))


def head_start(head, side):
    """x of the mast end of a head. side is 1 towards the road, -1 away from it."""
    return lean(head['bottom']) + side * head['gap']


def window_centre(head, side):
    return head_start(head, side) + side * (WINDOW['start'] + WINDOW['end']) / 2


def lamp_light(head, side, lumens, cone, radius_, tilt):
    return dict(at=(round(window_centre(head, side), 3), round(head['bottom'] - .02, 3), 0), aim=(side * tilt, -1, 0),
                lumens=lumens, cone=cone, radius=radius_, kelvin=3000)


LIGHTS_SINGLE = [lamp_light(ROAD, 1, 9000, 68, 22, .15)]
LIGHTS = LIGHTS_SINGLE + [lamp_light(PATH, -1, 3500, 65, 14, .1)]
COLLISION = [((0, TOP / 2, 0), (.17, TOP, .17))]


def outline(x0, x1, width, corner):
    """Rounded rectangle in the ground plane as (x, z) points."""
    z_x = rounded_rect(width, x1 - x0, corner, (0, (x0 + x1) / 2))
    return np.array([(x, z) for z, x in z_x])


def ring(points, y):
    return np.c_[points[:, 0], np.full(len(points), y), points[:, 1]]


def band(m, material, a, b, facing):
    """Join two closed rings with the same number of points. facing(mid) gives the outward direction."""
    n = len(a)
    for i in range(n):
        q = np.array([a[i], a[(i + 1) % n], b[(i + 1) % n], b[i]])
        normal = np.cross(q[2] - q[0], q[3] - q[1])
        if np.linalg.norm(normal) < 1e-12:
            continue
        normal = unit(normal)
        mid = q.mean(0)
        if normal @ facing(mid) < 0:
            normal = -normal
        m.faces(material, q, [normal] * 4, [(0, 1, 2), (0, 2, 3)], mid - normal)


def cap(m, material, points, up):
    """Flat convex lid looking up (1) or down (-1)."""
    n = len(points)
    pos = np.r_[points, [points.mean(0)]]
    m.faces(material, pos, [[0, up, 0]] * len(pos), [(n, i, (i + 1) % n) for i in range(n)],
            pos[-1] - [0, up, 0])


def head(m, spec, side):
    """Box head: grey shell, black underside with a window, reflector and lamp behind it."""
    y, start = spec['bottom'], head_start(spec, side)
    length, width, height, corner = (HEAD[k] for k in ('length', 'width', 'height', 'corner'))

    def x_range(a, b):
        return sorted((start + side * a, start + side * b))

    def rect(inset, a=0, b=length, w=width, r=corner):
        x0, x1 = x_range(a, b)
        return outline(x0 + inset, x1 - inset, w - 2 * inset, max(r - inset, .004))
    centre = np.array([start + side * length / 2, y + height / 2, 0])

    def outward(p):
        return p - centre
    # shell, from the bottom edge to the top, with rounded edges
    profile = ((.005, 0), (0, .005), (0, height - .022), (.005, height - .008), (.02, height))
    rings = [ring(rect(inset), y + h) for inset, h in profile]
    for a, b in zip(rings, rings[1:]):
        band(m, MAST, a, b, outward)
    cap(m, MAST, rings[-1], 1)
    # joint between the lid and the body
    band(m, DARK, ring(rect(-.0008), y + height - .034), ring(rect(-.0008), y + height - .032), outward)

    window = rect(0, WINDOW['start'], WINDOW['end'], WINDOW['width'], .012)
    down = lambda p: np.array([0, -1., 0])
    band(m, BLACK, ring(rect(.005), y), ring(rect(.014), y + .004), down)
    band(m, BLACK, ring(rect(.014), y + .004), ring(window, y + .004), down)

    def inward(p):
        return np.array([start + side * (WINDOW['start'] + WINDOW['end']) / 2, y, 0]) - p
    lip = ring(window, y + .016)
    band(m, BLACK, ring(window, y + .004), lip, inward)
    deep = ring(rect(0, WINDOW['start'] + .05, WINDOW['end'] - .05, WINDOW['width'] - .11, .03), y + .085)
    band(m, MIRROR, lip, deep, inward)
    cap(m, MIRROR, deep, -1)
    # lamp with its socket, lying along the head
    mid = start + side * (WINDOW['start'] + WINDOW['end']) / 2
    bulb = [(mid + side * d, y + .05, 0) for d in (-.055, -.042, -.022, .032, .048, .054)]
    m.tube(LENS, bulb, [.01, .016, .021, .021, .013, .005], 16)
    m.tube(DARK, [(mid - side * .09, y + .05, 0), (mid - side * .053, y + .05, 0)], .018, 16)
    # panel joint and screws on the underside
    m.box(DARK, (start + side * .12, y + .0025, 0), (.006, .004, width - .06), .001)
    for a in (.035, length - .03):
        for z in (-width / 2 + .032, width / 2 - .032):
            m.lathe(DARK, [(.008, y + .0005), (.008, y + .006)], 8, (start + side * a, 0, z))


def glass_pane(m, spec, side):
    pane = outline(*sorted(head_start(spec, side) + side * np.array([WINDOW['start'] - .006,
                                                                     WINDOW['end'] + .006])),
                   WINDOW['width'] + .012, .016)
    y = spec['bottom'] + .009
    cap(m, GLASS, ring(pane, y), -1)
    cap(m, GLASS, ring(pane, y + .004), 1)


def collar(m, material, y, height, extra):
    """Short sleeve around the leaning mast, with chamfered edges."""
    r = radius(y)
    ys = (y - height / 2, y - height / 2 + .006, y + height / 2 - .006, y + height / 2)
    m.tube(material, [(lean(h), h, 0) for h in ys], [r, r + extra, r + extra, r], SIDES, caps=False)


def hex_bolt(m, at, axis, size=.01):
    at, axis = np.asarray(at, float), np.asarray(axis, float)
    m.tube(STEEL, [at, at + axis * .004], size * 1.6, 16)
    m.tube(STEEL, [at + axis * .004, at + axis * .014], size, 6)
    m.tube(STEEL, [at + axis * .014, at + axis * .03], size * .5, 8)


def mast(m):
    heights = [-.2, 0, .6, 1.5, 2.5, 3.5, 4.5, LEAN_FROM, 5.4, 5.8, 6.2, 6.6, 7.0, TOP]
    m.tube(MAST, [(lean(y), y, 0) for y in heights], [radius(max(y, 0)) for y in heights], SIDES)
    # concrete collar in the ground and protective sleeve
    m.lathe(CONCRETE, [(.19, -.2), (.19, .012), (.17, .03), (.082, .045)], SIDES)
    collar(m, DARK, .14, .2, .0025)
    # inspection door on the pavement side, facing away from the road
    r = radius(.85)
    m.box(DARK, (-r + .002, .85, 0), (.008, .41, .086), .003)
    m.box(MAST, (-r - .001, .85, 0), (.008, .40, .076), .003)
    for y in (.70, 1.0):
        m.tube(DARK, [(-r - .004, y, 0), (-r - .008, y, 0)], .009, 12)
    # rain cap and the dark seal below it
    x = lean(TOP)
    m.lathe(MAST, [(radius(TOP) + .003, TOP - .012), (radius(TOP) + .003, TOP + .004), (.035, TOP + .018),
                   (.004, TOP + .024)], SIDES, (x, 0, 0))
    collar(m, DARK, TOP - .14, .016, .003)


def road_neck(m):
    """Short spigot that carries the upper head."""
    y = ROAD['bottom'] + .05
    x0, x1 = lean(y), head_start(ROAD, 1)
    m.tube(MAST, [(x0, y, 0), (x1 + .01, y, 0)], .036, 24)
    m.tube(DARK, [(x1 - .012, y, 0), (x1 + .002, y, 0)], .041, 24)


def path_clamp(m):
    """Two half shells bolted around the mast, with the arm of the lower head."""
    y = PATH['bottom'] + .05
    x, r = lean(y), radius(y)
    collar(m, MAST, y, .10, .007)
    collar(m, DARK, y - .02, .008, .009)
    end = head_start(PATH, -1)
    m.box(MAST, ((x - r + .01 + end) / 2, y, 0), (abs(x - r - end) + .02, .075, .085), .008)
    for z in (-1, 1):                          # flanges where the halves are screwed together
        m.box(MAST, (x, y + .012, z * (r + .018)), (.022, .105, .028), .004)
        for dy in (-.022, .046):
            hex_bolt(m, (x - .011, y + dy, z * (r + .019)), (-1, 0, 0))
            hex_bolt(m, (x + .011, y + dy, z * (r + .019)), (1, 0, 0), .007)


def heads(double):
    return [(ROAD, 1), (PATH, -1)] if double else [(ROAD, 1)]


def build(double=True):
    m = Model()
    mast(m)
    road_neck(m)
    if double:
        path_clamp(m)
    for spec, side in heads(double):
        head(m, spec, side)
    return m


def glass(double=True):
    m = Model()
    for spec, side in heads(double):
        glass_pane(m, spec, side)
    return m
