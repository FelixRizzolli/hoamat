"""The roadside objects. Every function returns one Model with its pivot on the ground.

Material names are those of game/Content/Python/import_props.py.
"""
import numpy as np
from prop_mesh import Model, circle, rounded_rect

STEEL, DARK, GREY = 'MI_PropGalvanised', 'MI_PropPaintDark', 'MI_PropPaintGrey'
WHITE, BLACK, BACK = 'MI_PropPlasticWhite', 'MI_PropPlasticBlack', 'MI_PropSignBack'
RED, CLEAR = 'MI_PropReflectorRed', 'MI_PropReflectorWhite'
# dark reddish grey, grey-violet, grey, lichen grey; the numbers are how often each one is used
STONES = ('MI_PropPorphyryRed', 'MI_PropPorphyryViolet', 'MI_PropPorphyryGrey', 'MI_PropPorphyryLichen')
STONE_SHARE, EARTH = (.48, .28, .17, .07), 'MI_PropEarth'
RAIL_STEEL = 'MI_PropRailSteel'     # galvanised with rust in places
WOOD, CERAMIC = 'MI_PropWood', 'MI_PropCeramic'
LENS, GLASS = 'MI_PropLampLens', 'MI_PropLampGlass'

# where the light sits: (forward, height)
LIGHT_AT = {'main': (1.42, 7.33), 'street': (0.0, 3.93)}
BEAM = 2.0      # length of one guard rail module


def bolts(m, radius, y, size=.014, count=4):
    for i in range(count):
        a = (i + .5) * 2 * np.pi / count
        at = (radius * np.cos(a), 0, radius * np.sin(a))
        m.lathe(STEEL, [(size * 1.5, y), (size * 1.5, y + .006)], 12, at)
        m.lathe(STEEL, [(size, y + .006), (size, y + .02), (size * .6, y + .024)], 6, at)
        m.lathe(STEEL, [(size * .5, y + .024), (size * .5, y + .05)], 8, at)


def lamp_main():
    """Galvanised 7 m mast with a flat LED head on a short arm."""
    m = Model()
    m.box(EARTH, (0, -.1, 0), (.55, .24, .55), .03)
    m.box(STEEL, (0, .032, 0), (.36, .025, .36), .007)
    bolts(m, .2, .045)
    m.lathe(STEEL, [(.125, .045), (.125, .07), (.095, .11), (.09, .13)], 24)
    m.lathe(STEEL, [(.09, .13), (.079, 2.5), (.067, 5.0), (.056, 7.0)], 24)
    m.box(STEEL, (.083, .75, 0), (.014, .42, .085), .006)          # inspection door
    for y in (.62, .88):
        m.lathe(BLACK, [(.008, y), (.008, y + .02)], 8, (.091, 0, 0))
    m.lathe(STEEL, [(.064, 6.86), (.064, 7.06), (.05, 7.09)], 24)   # arm collar
    arm = [(0, 7.0, 0), (.03, 7.2, 0), (.14, 7.34, 0), (.36, 7.42, 0), (.7, 7.46, 0), (1.15, 7.45, 0)]
    m.tube(STEEL, arm, [.05, .046, .043, .04, .037, .035], 16)
    m.tube(GREY, [(1.08, 7.45, 0), (1.22, 7.445, 0)], .048, 16)
    # head: tapered body, cooling fins, lens underneath
    body = [np.array([1.2 + .52 * (i & 1), 7.385 + (i >> 1 & 1) * (.11 - .05 * (i & 1)),
                      ((i >> 2 & 1) - .5) * (.24 + .06 * (i & 1))]) for i in range(8)]
    m.block(GREY, body, .025)
    for z in np.linspace(-.09, .09, 7):
        m.box(GREY, (1.37, 7.492, z), (.24, .03, .008), .002)
    m.box(DARK, (1.46, 7.377, 0), (.36, .018, .23), .006)
    m.box(LENS, (1.46, 7.366, 0), (.31, .01, .19), .004)
    m.lathe(DARK, [(.03, 7.49), (.028, 7.53), (.012, 7.545)], 16, (1.27, 0, 0))   # light sensor
    return m


def lamp_street():
    """Traditional village lamp: turned cast iron column with a four-sided lantern."""
    m = Model()
    m.lathe(DARK, [(.2, -.1), (.2, .06), (.17, .09), (.155, .13), (.15, .5), (.165, .53), (.165, .57),
                   (.12, .62), (.09, .72), (.075, .8), (.085, .84), (.06, .9)], 24)
    for i in range(10):        # flutes of the base
        a = i * np.pi / 5
        m.tube(DARK, [(.092 * np.cos(a), .9, .092 * np.sin(a)), (.06 * np.cos(a), 2.0, .06 * np.sin(a))], .011, 8)
    m.lathe(DARK, [(.06, .9), (.047, 2.0), (.062, 2.02), (.062, 2.07), (.045, 2.1), (.036, 3.45),
                   (.055, 3.48), (.055, 3.52), (.035, 3.55), (.03, 3.65)], 24)
    m.tube(DARK, [(0, 3.3, -.28), (0, 3.3, .28)], .012, 10)         # ladder rest
    for z in (-.29, .29):
        m.lathe(DARK, [(.012, 3.28), (.024, 3.3), (.012, 3.32)], 12, (0, 0, z))
    m.lathe(DARK, [(.035, 3.65), (.115, 3.69), (.12, 3.72)], 4)

    def corner(y, half, sx, sz):
        return np.array([sx * half, y, sz * half])
    for sx, sz in ((1, 1), (1, -1), (-1, 1), (-1, -1)):
        m.tube(DARK, [corner(3.72, .105, sx, sz), corner(4.16, .175, sx, sz)], .011, 8)
    for y, half in ((3.72, .108), (4.16, .178)):
        for a, b in (((1, 1), (1, -1)), ((1, -1), (-1, -1)), ((-1, -1), (-1, 1)), ((-1, 1), (1, 1))):
            m.tube(DARK, [corner(y, half, *a), corner(y, half, *b)], .013, 8)
    # LED bulb hanging under the roof
    m.tube(DARK, [(0, 4.18, 0), (0, 4.07, 0)], .008, 8)
    m.lathe(DARK, [(.022, 4.03), (.026, 4.035), (.026, 4.07), (.014, 4.078)], 16)
    m.lathe(LENS, [(.01, 3.925), (.026, 3.937), (.036, 3.965), (.033, 3.995), (.023, 4.03)], 16)
    a = np.pi / 4
    for y0, y1, r0, r1 in ((4.16, 4.19, .29, .29), (4.19, 4.36, .28, .07), (4.36, 4.4, .09, .09)):
        m.tube(DARK, [(0, y0, 0), (0, y1, 0)], [r0, r1], 4, phase=a)
    m.lathe(DARK, [(.05, 4.4), (.03, 4.44), (.045, 4.48), (.02, 4.52), (.006, 4.6)], 16)
    return m


def lamp_glass():
    """The four frosted panes of the village lantern. A separate mesh, because glass cannot use Nanite."""
    m = Model()
    y0, y1, a, b = 3.73, 4.155, .105, .17       # inside the corner bars
    for k in range(4):
        turn = k * np.pi / 2
        c, s = np.cos(turn), np.sin(turn)
        R = np.array([[c, 0, -s], [0, 1, 0], [s, 0, c]])
        pos = np.array([(a, y0, -a), (a, y0, a), (b, y1, b), (b, y1, -b)]) @ R.T
        normal = np.cross(pos[1] - pos[0], pos[3] - pos[0])
        normal /= np.linalg.norm(normal)
        outward = pos.mean(0) * [1, 0, 1]
        if normal @ outward < 0:
            normal = -normal
        m.faces(GLASS, pos, [normal] * 4, [(0, 1, 2), (0, 2, 3)], pos.mean(0) - normal)
    return m


W_PROFILE = [(-.012, -.155), (0, -.15), (.008, -.135), (.075, -.098), (.078, -.075), (.07, -.055),
             (.012, -.022), (.008, 0), (.012, .022), (.07, .055), (.078, .075), (.075, .098),
             (.008, .135), (0, .15), (-.012, .155)]
RAIL_Y = .60    # centre of the beam


def rail_beam():
    m = Model()
    m.sheet(RAIL_STEEL, np.array(W_PROFILE) + [0, RAIL_Y], -BEAM / 2 - .02, BEAM / 2 + .02)
    for z in (-BEAM / 2 + .06, BEAM / 2 - .06, 0):
        m.tube(RAIL_STEEL, [(.006, RAIL_Y, z), (.022, RAIL_Y, z)], [.018, .012], 10)
    return m


def rail_post():
    m = Model()
    x = -.14        # behind the beam
    m.box(RAIL_STEEL, (x, .2, 0), (.09, 1.12, .006), .002)                # web of the I profile
    for flange in (-.047, .047):
        m.box(RAIL_STEEL, (x + flange, .2, 0), (.008, 1.12, .056), .002)
    m.box(RAIL_STEEL, (-.05, RAIL_Y, 0), (.075, .25, .065), .008)        # spacer
    m.box(RED, (-.103, RAIL_Y + .1, .034), (.02, .07, .008), .002)       # small reflector
    m.tube(RAIL_STEEL, [(-.015, RAIL_Y, 0), (.02, RAIL_Y, 0)], .013, 8)
    return m


def rail_end(sign):
    """Terminal: the beam bends down and away from the road into the ground. It starts at z=0."""
    m = Model()
    length = 3.0

    def shift(z):
        t = abs(z) / length
        t = t * t * (3 - 2 * t)
        return (-.2 * t, -(RAIL_Y + .12) * t)
    m.sheet(RAIL_STEEL, np.array(W_PROFILE) + [0, RAIL_Y], min(0, sign * length), max(0, sign * length), shift=shift)
    x, y = shift(sign * length * .5)
    m.box(RAIL_STEEL, (x - .08, (RAIL_Y + y) / 2 - .1, sign * length * .5), (.06, RAIL_Y + y + .3, .1), .006)
    m.tube(RAIL_STEEL, [(.02, RAIL_Y, sign * .03), (.05, RAIL_Y, sign * .03)], .03, 12)
    return m


def delineator():
    """White plastic post with a dark top band; red reflector towards the traffic."""
    m = Model()

    def section(material, y0, y1, grow=0.):
        d0, d1 = (.06 + grow, .06 + grow)
        corners = [np.array([((i & 1) - .5) * (d0 - .012 * (i >> 2 & 1)), y1 if i & 2 else y0,
                             ((i >> 2 & 1) - .5) * 2 * d1]) for i in range(8)]
        m.block(material, corners, .014)
    section(WHITE, -.15, .72)
    section(BLACK, .72, .96, .002)
    section(WHITE, .96, 1.05)
    for side, colour in ((-1, RED), (1, CLEAR)):
        m.box(STEEL, (0, .84, side * .064), (.048, .19, .006), .002)
        m.box(colour, (0, .84, side * .068), (.036, .17, .006), .003)
    return m


def courses(depth):
    """Course heights from the top down, and how far each course sticks out at the ends.

    All wall modules share them, so that neighbours interlock."""
    rng = np.random.default_rng(1)
    y = -.075        # below the cap stones
    while y > -depth:
        h = rng.uniform(.24, .48)
        yield y - h, h, rng.uniform(-.16, .16)
        y -= h


def wall(depth, seed, length=2.0):
    """Porphyry dry-stone wall. The pivot is on the crest; the wall reaches 'depth' below it.

    The face looks to +x. The part below the ground is hidden by the terrain."""
    m, rng = Model(), np.random.default_rng(100 + seed)

    def stone(y0, y1, z0, z1, face, back=-.44):
        gap = .0035
        corners = []
        for i in range(8):
            p = np.array([face if i & 1 else back, y1 - gap if i & 2 else y0 + gap, z1 - gap if i & 4 else z0 + gap])
            p += rng.uniform(-1, 1, 3) * (.012 if i & 1 else 0, .007, .012)
            corners.append(p)
        m.block(STONES[rng.choice(4, p=STONE_SHARE)], corners, rng.uniform(.009, .018))

    def widths(start, end, low, high):
        z = start
        while z < end - 1e-3:
            w = rng.uniform(low, high)
            if end - (z + w) < low:
                w = end - z
            yield z, z + w
            z += w

    for y, h, tooth in courses(depth):
        face_line = -.012 * y - .035       # the wall leans back a little
        for z0, z1 in widths(-length / 2 + tooth, length / 2 + tooth, .28, .55 + 1.1 * h):
            face = face_line + rng.uniform(-.018, .018)
            if h > .34 and z1 - z0 < .46 and rng.random() < .45:      # two small stones on top of each other
                split = y + h * rng.uniform(.4, .6)
                stone(y, split, z0, z1, face)
                stone(split, y + h, z0, z1, face_line + rng.uniform(-.014, .014))
            else:
                stone(y, y + h, z0, z1, face)
    for z0, z1 in widths(-length / 2, length / 2, .45, .95):      # flat cap stones
        stone(-.075, rng.uniform(-.006, .012), z0, z1, rng.uniform(-.03, -.012), -.5)
    m.box(EARTH, (-.31, -(depth + .09) / 2, 0), (.24, depth - .09, length + .2), .005)       # core behind the joints
    # earth bank behind the crest, so that there is no hollow where the terrain is lower
    low = min(depth, 1.1)
    m.block(EARTH, [np.array([-.42 if not i & 1 else -2.3, -depth if not i & 2 else (-low if i & 1 else -.09),
                              (.5 if i & 4 else -.5) * (length + .06)]) for i in range(8)], .02)
    return m


def post(m, z, top, radius=.03, x=-.06):
    m.lathe(STEEL, [(radius, -.3), (radius, top)], 16, (x, 0, z))
    m.lathe(BLACK, [(radius * 1.08, top), (radius * .7, top + .015)], 16, (x, 0, z))


def clamp(m, z, y, x=-.06):
    m.lathe(STEEL, [(.038, y - .02), (.038, y + .02)], 16, (x, 0, z))
    m.box(STEEL, (x + .03, y, z), (.03, .04, .11), .004)


def village_sign(texture):
    m = Model()
    w, h, y = 1.35, .55, 1.45
    for z in (-.45, .45):
        post(m, z, y + h / 2)
        for dy in (-.17, .17):
            clamp(m, z, y + dy)
    m.plate(texture, BACK, rounded_rect(w, h, .04, (0, y)), 0)
    return m


def speed_sign(texture):
    m = Model()
    post(m, 0, 2.35)
    for y in (1.95, 2.25):
        clamp(m, 0, y)
    m.plate(texture, BACK, circle(.3, (0, 2.1)), 0)
    return m


def direction_sign(textures):
    """A stack of direction plates on two posts, the first destination on top."""
    m = Model()
    w, h, base = 1.5, .3, 1.35
    top = base + len(textures) * (h + .015)
    for z in (-.5, .5):
        post(m, z, top, .032)
        for k in range(len(textures)):
            clamp(m, z, base + k * (h + .015) + h / 2)
    for k, t in enumerate(reversed(textures)):
        m.plate(t, BACK, rounded_rect(w, h, .025, (0, base + k * (h + .015) + h / 2)), 0)
    return m


def turned(model, angle, into):
    """Add all parts of a model to another one, turned around the up axis."""
    c, s = np.cos(angle), np.sin(angle)
    R = np.array([[c, 0, -s], [0, 1, 0], [s, 0, c]])
    for material, (pos, uv, nor, idx) in model.parts.items():
        start = 0
        for p, t, n, i in zip(pos, uv, nor, idx):
            into.add(material, p @ R.T, n @ R.T, t, i - start)
            start += len(p)
    return into


def chevron_sign(left, right):
    """Curve board with two faces: they look along the road, the arrows point to +x."""
    faces = [Model(), Model()]
    for side, texture in zip(faces, (right, left)):
        side.plate(texture, BACK, rounded_rect(.6, .6, .03, (0, 1.2)), .052, .02)      # the post fits between
    board = turned(faces[0], 0, Model())
    turned(faces[1], np.pi, board)
    m = turned(board, np.pi / 2, Model())      # faces now look to +z and -z
    post(m, 0, 1.45, .03, 0)
    return m


def pole():
    """Impregnated wooden telephone pole. The cross arm lies across the line, along x."""
    m = Model()
    m.tube(WOOD, [(0, -.5, 0), (.006, 2.5, -.004), (-.004, 5.5, .005), (0, 7.8, 0)], [.135, .12, .105, .09], 16)
    m.lathe(GREY, [(.098, 7.8), (.06, 7.84)], 16)
    m.box(WOOD, (0, 7.5, .1), (.9, .09, .09), .012)
    for x in (-.38, .38):
        m.tube(STEEL, [(x, 7.5, .1), (x, 7.66, .1)], .012, 8)
        m.lathe(CERAMIC, [(.028, 7.62), (.042, 7.65), (.028, 7.68), (.04, 7.7), (.02, 7.74)], 16, (x, 0, .1))
    for s in (-1, 1):
        m.tube(STEEL, [(s * .03, 7.1, .09), (s * .3, 7.46, .1)], .01, 8)
    m.box(STEEL, (.112, 2.2, 0), (.006, .12, .07), .002)
    return m


def wires():
    """Two sagging wires, one metre long: the import stretches them to the distance of the poles."""
    m = Model()
    z = np.linspace(-.5, .5, 17)
    y = 7.69 - .4 * (1 - (2 * z) ** 2)
    for x in (-.38, .38):
        m.tube(BLACK, np.c_[np.full(17, x), y, z], .006, 6, caps=False)
    return m
