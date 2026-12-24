"""Wall lantern of the old village lanes in Auer: black iron, four-sided, on a short wall bracket.

Origin is the centre of the wall plate. The wall is at x = 0 and the lantern reaches out along +x.
"""
import numpy as np
from prop_mesh import Model

NAME = 'SM_Prop_LampWall'

IRON, STEEL = 'MI_PropPaintDark', 'MI_PropGalvanised'
BLACK, LENS = 'MI_PropPlasticBlack', 'MI_PropLampLens'
GLASS = 'MI_PropLampGlass'
# lightly frosted pane; the translucent material should use an opacity of about 0.25
MATERIALS = {GLASS: dict(colour=(.55, .6, .6), roughness=.25, metallic=0.)}

SIZE = 1.2                      # the photo shows a lantern of about 1.1 m, the numbers below give 0.9 m

# sizes in metres before scaling. Heights are measured from the arm, which is also the centre of the wall plate.
AXIS = .25                      # distance from the wall to the middle of the lantern
CAGE_Y0, CAGE_Y1 = .175, .505   # lower and upper end of the panes
CAGE_B, CAGE_T = .038, .140     # half width of the cage at these ends
BAR = .016                      # corner bars
LID_HALF, LID_Y = .155, .555    # half width and top of the flat lid
TAIL_Y = -.340                  # lower end of the post under the arm
CROSS_HALF = .18                # half length of the cross piece

CORNERS = ((1, 1), (1, -1), (-1, -1), (-1, 1))
SIDES = tuple(zip(CORNERS, CORNERS[1:] + CORNERS[:1]))

LIGHTS = [dict(at=(SIZE * AXIS, SIZE * (CAGE_Y1 - .06), 0), aim=(0, -1, 0), lumens=1500, cone=75, radius=9, kelvin=2700)]
COLLISION = []                  # high up on a house, nothing can hit it


def corner(y, half, sx, sz):
    return np.array([AXIS + sx * half, y, sz * half])


def bar(m, a, b, width):
    """Square iron bar between two points, leaning at most 45 degrees from upright."""
    h = width / 2
    m.block(IRON, [(b if i & 2 else a) + np.array([h if i & 1 else -h, 0, h if i & 4 else -h])
                   for i in range(8)], .003)


def frame(m, y, half, height, width):
    """Square ring around the lantern."""
    for sx, sz in ((1, 0), (-1, 0)):
        m.box(IRON, (AXIS + sx * half, y, 0), (width, height, 2 * half + width), .003)
    for sz in (1, -1):
        m.box(IRON, (AXIS, y, sz * half), (2 * half - width, height, width), .003)


def screw(m, at, radius=.008):
    """Hex screw head on a washer, looking to +x."""
    x, y, z = at
    m.tube(STEEL, [(x, y, z), (x + .002, y, z)], radius * 1.5, 16)
    m.tube(STEEL, [(x + .002, y, z), (x + .008, y, z)], radius, 6)


def bracket(m):
    """Wall plate, arm, cross piece and the post under the arm."""
    m.box(IRON, (.004, 0, 0), (.008, .17, .09), .003)
    for y in (-.062, .062):
        for z in (-.026, .026):
            screw(m, (.008, y, z))
    m.box(IRON, ((AXIS + .008) / 2, 0, 0), (AXIS - .008, .034, .022), .004)
    for side in (1, -1):        # small stiffeners at the wall
        m.tube(IRON, [(.008, side * .062, 0), (.07, side * .014, 0)], .008, 12)
    # cross piece along the wall, with an upturned end on both sides
    m.box(IRON, (AXIS, 0, 0), (.036, .044, 2 * CROSS_HALF), .008)
    for side in (1, -1):
        z = side * CROSS_HALF
        m.box(IRON, (AXIS, 0, z), (.052, .056, .038), .01)
        m.lathe(IRON, [(.009, .022), (.009, .052), (.014, .056), (.014, .064), (.006, .073)], 24, (AXIS, 0, z - side * .03))
    # post below the arm, closed by a cap with the cable gland
    at = (AXIS, 0, 0)
    m.lathe(IRON, [(.036, -.04), (.042, -.03), (.042, .03), (.036, .04)], 32, at)
    m.lathe(IRON, [(.031, TAIL_Y + .03), (.031, -.035)], 32, at)
    m.lathe(IRON, [(.035, -.07), (.035, -.055)], 32, at)
    m.lathe(IRON, [(.015, TAIL_Y), (.028, TAIL_Y + .006), (.039, TAIL_Y + .016), (.039, TAIL_Y + .03),
                   (.033, TAIL_Y + .038)], 32, at)
    screw(m, (AXIS + .03, TAIL_Y + .08, 0), .005)
    m.tube(BLACK, [(AXIS - .025, -.05, 0), (AXIS - .048, -.025, 0), (AXIS - .08, -.022, 0),
                   (.05, -.022, 0), (.008, -.028, 0)], .006, 10)


def neck(m):
    """Round holder between the arm and the cage."""
    m.lathe(IRON, [(.036, .04), (.031, .055), (.031, .085), (.041, .09), (.041, .105), (.033, .11),
                   (.038, .145), (.045, .152), (.045, .16)], 32, (AXIS, 0, 0))
    half = CAGE_B + BAR / 2
    m.box(IRON, (AXIS, CAGE_Y0 - .008, 0), (2 * half + .006, .022, 2 * half + .006), .005)


def cage(m):
    for sx, sz in CORNERS:
        bar(m, corner(CAGE_Y0, CAGE_B, sx, sz), corner(CAGE_Y1, CAGE_T, sx, sz), BAR)
    frame(m, CAGE_Y0 + .008, CAGE_B + .002, .014, BAR)
    frame(m, CAGE_Y1, CAGE_T, .024, BAR + .004)


def lid(m):
    """Flat top with a small raised middle. It closes the lantern, so no light goes upwards."""
    m.box(IRON, (AXIS, LID_Y - .029, 0), (2 * LID_HALF - .016, .014, 2 * LID_HALF - .016), .004)
    m.box(IRON, (AXIS, LID_Y - .013, 0), (2 * LID_HALF, .02, 2 * LID_HALF), .006)
    m.box(IRON, (AXIS, LID_Y, 0), (.15, .012, .15), .004)
    for sx, sz in CORNERS:
        m.lathe(IRON, [(.007, LID_Y - .004), (.007, LID_Y + .001), (.003, LID_Y + .004)], 12,
                (AXIS + sx * (LID_HALF - .025), 0, sz * (LID_HALF - .025)))


def led(m):
    """LED module under the lid, facing down."""
    y = CAGE_Y1 - .02
    m.box(BLACK, (AXIS, y, 0), (.15, .028, .15), .006)
    for z in np.linspace(-.05, .05, 5):
        m.box(STEEL, (AXIS, y - .016, z), (.12, .004, .012), .001)
    for x in (-.04, 0, .04):
        for z in (-.05, -.025, 0, .025, .05):
            m.lathe(LENS, [(.008, y - .024), (.008, y - .018)], 12, (AXIS + x, 0, z))


def scaled(m):
    for part in m.parts.values():
        part['pos'] = [p * SIZE for p in part['pos']]
    return m


def build():
    m = Model()
    bracket(m)
    neck(m)
    cage(m)
    lid(m)
    led(m)
    return scaled(m)


def glass():
    m = Model()
    inside = np.array([AXIS, (CAGE_Y0 + CAGE_Y1) / 2, 0])
    for a, b in SIDES:
        pos = [corner(CAGE_Y0 + .012, CAGE_B, *a), corner(CAGE_Y0 + .012, CAGE_B, *b),
               corner(CAGE_Y1 - .008, CAGE_T, *b), corner(CAGE_Y1 - .008, CAGE_T, *a)]
        n = np.cross(pos[1] - pos[0], pos[3] - pos[0])
        n /= np.linalg.norm(n)
        if n @ (np.mean(pos, 0) - inside) < 0:
            n = -n
        m.faces(GLASS, pos, [n] * 4, [(0, 1, 2), (0, 2, 3)], inside)
    return scaled(m)
