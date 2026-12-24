"""The standard village lamp of Montan: slim dark post with a flat box head that points to one side.

Two meshes: build() stands on the ground, build(short=True) stands on a low wall.
"""
import numpy as np
from prop_mesh import Model, unit

NAME = 'SM_Prop_LampMontan'

PAINT, STEEL, BLACK, LENS = 'MI_PropPaintMontan', 'MI_PropGalvanised', 'MI_PropPlasticBlack', 'MI_PropLampLens'
MATERIALS = {PAINT: dict(colour=(.062, .076, .076), roughness=.45, metallic=.3)}

HEIGHT, HEIGHT_SHORT = 4.8, 3.8     # to the top of the head
R_FOOT, R_TOP = .057, .050          # post radius
SLEEVE = .24                        # length of the slightly wider spigot at the top
HEAD_START, HEAD_LENGTH = .085, .50
HEAD_HEIGHT, HEAD_WIDTH = .135, .27
CUT_LENGTH, CUT_HEIGHT = .11, .055  # slanted underside next to the post
RIM = .012                          # depth of the recess under the head
MODULES, MODULE_SIZE, MODULE_PITCH = 4, .060, .082
BANDS = (.68, 1.45)                 # steel straps, distance below the top
DOOR = dict(bottom=.32, height=.30, angle=38)
SIDES = 64

END = HEAD_START + HEAD_LENGTH
FLAT = HEAD_START + CUT_LENGTH      # where the flat underside begins
LED_X = (FLAT + END) / 2 - .012


def _lights(height):
    return [dict(at=(LED_X, height - HEAD_HEIGHT - .02, 0), aim=(.18, -1, 0),
                 lumens=3600, cone=70, radius=16, kelvin=3000)]


LIGHTS, LIGHTS_SHORT = _lights(HEIGHT), _lights(HEIGHT_SHORT)


def _collision(height):
    return [((0, (height - HEAD_HEIGHT) / 2, 0), (.11, height - HEAD_HEIGHT, .11)),
            ((HEAD_START + HEAD_LENGTH / 2, height - HEAD_HEIGHT / 2, 0), (HEAD_LENGTH, HEAD_HEIGHT, HEAD_WIDTH))]


COLLISION, COLLISION_SHORT = _collision(HEIGHT), _collision(HEIGHT_SHORT)


def _prism(m, material, outline, width, bevel=.007, z=0.):
    """Convex (x, y) outline pulled out along z, with a small bevel on every edge."""
    p = np.asarray(outline, float)
    n = len(p)
    mid = p.mean(0)
    d = unit(np.roll(p, -1, 0) - p)                     # direction of edge i
    out = np.c_[d[:, 1], -d[:, 0]]
    out *= np.sign((out * (p - mid)).sum(1))[:, None]
    start, end = p + d * bevel, np.roll(p, -1, 0) - d * bevel
    cap = []
    for i in range(n):                                  # corners of the inset outline
        a, b = out[i - 1], out[i]
        cap.append(p[i] - bevel * (a + b) / (1 + a @ b))
    inside = np.r_[mid, z]
    half = width / 2

    def point(q, side):
        return np.r_[q, z + side]

    def face(points, normals):
        tris = [(0, k, k + 1) for k in range(1, len(points) - 1)]
        m.faces(material, points, normals, tris, inside)
    for i in range(n):
        j, normal, before = (i + 1) % n, np.r_[out[i], 0], np.r_[out[i - 1], 0]
        inner = half - bevel
        face([point(start[i], -inner), point(end[i], -inner), point(end[i], inner), point(start[i], inner)],
             [normal] * 4)
        face([point(end[i - 1], -inner), point(start[i], -inner), point(start[i], inner), point(end[i - 1], inner)],
             [before, normal, normal, before])
        for s in (-1, 1):
            flat = np.array([0, 0, s])
            face([point(cap[i], s * half), point(cap[j], s * half), point(end[i], s * inner),
                  point(start[i], s * inner)], [flat, flat, normal, normal])
            face([point(cap[i], s * half), point(start[i], s * inner), point(end[i - 1], s * inner)],
                 [flat, normal, before])
    for s in (-1, 1):
        face([point(q, s * half) for q in cap], [[0, 0, s]] * n)


def _shell(m, material, radius, y0, y1, half_angle, steps=10):
    """Curved plate lying on the post, facing +x. radius(y) gives the post radius."""
    a = np.linspace(-half_angle, half_angle, steps)
    normals = np.c_[np.cos(a), np.zeros(steps), np.sin(a)]
    rings = [normals * radius(y) + [0, y, 0] for y in (y0, y1)]
    tris = [x for k in range(steps - 1) for x in ((k, k + 1, steps + k), (k + 1, steps + k + 1, steps + k))]
    m.faces(material, np.r_[rings[0], rings[1]], np.r_[normals, normals], tris, (0, (y0 + y1) / 2, 0))


def _post(m, height):
    top = height - .016                                 # the cap sits just under the top of the head
    joint = top - SLEEVE

    def radius(y):
        return R_FOOT + (R_TOP - R_FOOT) * y / joint
    # plain foot: the post goes straight into the ground, with a low painted collar
    m.lathe(PAINT, [(R_FOOT + .006, -.06), (R_FOOT + .006, .004), (R_FOOT + .002, .008)], SIDES)
    m.lathe(PAINT, [(R_FOOT, -.25), (radius(joint), joint)], SIDES)
    m.lathe(PAINT, [(R_TOP + .001, joint - .006), (R_TOP + .0055, joint), (R_TOP + .0055, top - .006),
                    (R_TOP + .001, top)], SIDES)
    return radius


def _door(m, radius):
    y0, y1 = DOOR['bottom'], DOOR['bottom'] + DOOR['height']
    half = np.radians(DOOR['angle'])
    _shell(m, BLACK, lambda y: radius(y) + .0006, y0 - .004, y1 + .004, half + .07)     # shadow gap
    _shell(m, PAINT, lambda y: radius(y) + .0022, y0, y1, half)
    for y in (y0 + .035, y1 - .035):                                                    # screw locks
        r = radius(y)
        m.tube(BLACK, [(r, y, 0), (r + .006, y, 0)], .008, 12)
        m.tube(STEEL, [(r + .005, y, 0), (r + .007, y, 0)], .003, 6)


def _band(m, radius, y):
    r = radius(y)
    m.lathe(STEEL, [(r + .0025, y - .008), (r + .0025, y + .008)], SIDES)
    m.box(STEEL, (0, y, r + .011), (.022, .02, .018), .003)


def _head(m, top):
    bottom = top - HEAD_HEIGHT
    body = bottom + RIM                                 # ceiling of the recess
    _prism(m, PAINT, [(HEAD_START, top), (END, top), (END, body - .001), (FLAT, body - .001),
                      (HEAD_START, bottom + CUT_HEIGHT)], HEAD_WIDTH)
    # frame around the recess
    edge, rear = .022, .032
    for side in (-1, 1):
        _prism(m, PAINT, [(FLAT, bottom), (END, bottom), (END, body + .004), (FLAT - .02, body + .004)],
               edge, .003, side * (HEAD_WIDTH - edge) / 2)
    for x, w in ((FLAT + rear / 2, rear), (END - edge / 2, edge)):
        m.box(PAINT, (x, bottom + RIM / 2 + .002, 0), (w, RIM + .004, HEAD_WIDTH - 2 * edge + .006), .003)
    m.box(BLACK, (LED_X + .004, body - .002, 0), (END - FLAT - rear - edge, .003, HEAD_WIDTH - 2 * edge), .001)
    for i in range(MODULES):
        x = LED_X + (i - (MODULES - 1) / 2) * MODULE_PITCH
        m.box(STEEL, (x, body - .004, 0), (MODULE_SIZE + .012, .004, MODULE_SIZE + .012), .0015)
        m.box(LENS, (x, body - .0075, 0), (MODULE_SIZE, .005, MODULE_SIZE), .002)
    # seam of the lid and two screws on the far end
    for z in (-1, 1):
        m.box(BLACK, (HEAD_START + HEAD_LENGTH / 2, top - .032, z * HEAD_WIDTH / 2),
              (HEAD_LENGTH - .03, .0025, .0012), .0004)
    for z in (-.08, .08):
        m.tube(STEEL, [(END - .002, bottom + .045, z), (END + .002, bottom + .045, z)], .006, 10)
    # neck to the post
    m.box(PAINT, ((R_TOP + HEAD_START) / 2, top - .052, 0), (HEAD_START - R_TOP + .02, .066, .075), .006)


def build(short=False):
    height = HEIGHT_SHORT if short else HEIGHT
    m = Model()
    radius = _post(m, height)
    _door(m, radius)
    for below in BANDS:
        _band(m, radius, height - below)
    _head(m, height)
    return m


def glass():
    """No glass pane: the LED lenses are bare."""
    return None
