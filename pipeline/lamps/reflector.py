"""Indirect lamp of the main square in Auer: a spotlight shines up onto a tilted round reflector.

Model space: x towards the road, y up, z right. Metres. Sizes are estimated from street photos.
"""
import numpy as np
from prop_mesh import Model, unit

NAME = 'SM_Prop_LampReflector'

MAST, SEAM = 'MI_PropPaintLightGrey', 'MI_PropPaintDark'
STEEL, LENS = 'MI_PropGalvanised', 'MI_PropLampLens'
GLOW, GRID = 'MI_PropReflectorGlow', 'MI_PropReflectorGrid'

# 'emissive' is the night glow (linear colour). It should follow the Night switch like the lamp lens.
MATERIALS = {
    MAST: dict(colour=(.27, .27, .26), roughness=.42, metallic=.35),
    GLOW: dict(colour=(.30, .30, .28), roughness=.55, metallic=.2, emissive=(1.6, 1.15, .7)),
    GRID: dict(colour=(.13, .13, .125), roughness=.45, metallic=.6),
}

HEIGHT = 5.15           # top of the mast
DISC_RADIUS = .48
DISC_CENTRE = (.40, 4.89, 0.)
DISC_TILT = 8.          # degrees, the road side is higher
GRID_RADIUS = .29
GRID_STEP = .048
CUP_X = .36             # spotlight, under the middle of the reflector
CUP_TIP, CUP_TOP = 4.05, 4.52
ARM_Y = 4.17
SIDES = 40

tilt = np.radians(DISC_TILT)
TILT = np.array([[np.cos(tilt), -np.sin(tilt), 0], [np.sin(tilt), np.cos(tilt), 0], [0, 0, 1]])

# Just below the reflector. Aimed a bit towards the road, which also keeps the near mast from glaring.
LIGHTS = [dict(at=(.45, 4.82, 0), aim=(.3, -.954, 0), lumens=3500, cone=62, radius=15, kelvin=3000)]
COLLISION = [((0, HEIGHT / 2, 0), (.14, HEIGHT, .14))]


def revolve(m, material, profile, at=(0, 0, 0), turn=np.eye(3), sides=SIDES, sharp=35.):
    """Surface of revolution with correct normals. profile: (radius, height) from the bottom centre
    outwards, up and back inwards. Corners sharper than 'sharp' degrees stay hard."""
    p = np.array(profile, float)
    d = unit(np.diff(p, axis=0))
    seg = np.c_[d[:, 1], -d[:, 0]]
    a = np.linspace(0, 2 * np.pi, sides + 1)
    ring = np.c_[np.cos(a), np.zeros(sides + 1), np.sin(a)]
    hard = [i for i in range(1, len(seg)) if seg[i - 1] @ seg[i] < np.cos(np.radians(sharp))]
    k = sides + 1
    # Every smooth run shares its vertices, so it stays smooth even if the import recomputes normals.
    for first, last in zip([0] + hard, hard + [len(seg)]):
        pos, nor = [], []
        for i in range(first, last + 1):
            n = unit(seg[max(i - 1, first):min(i, last - 1) + 1].sum(0))
            pos.append((ring * p[i, 0] + [0, p[i, 1], 0]) @ turn.T + at)
            nor.append((ring * n[0] + [0, n[1], 0]) @ turn.T)
        pos, nor = np.concatenate(pos), np.concatenate(nor)
        tris = np.array([t for i in range(last - first) for j in range(sides)
                         for t in ((i * k + j, i * k + k + j, i * k + j + 1),
                                   (i * k + j + 1, i * k + k + j, i * k + k + j + 1))])
        q = pos[tris]
        face = np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0])
        wrong = (face * nor[tris].sum(1)).sum(1) < 0
        tris[wrong] = tris[wrong][:, ::-1]
        m.add(material, pos, nor, np.c_[pos[:, 0] + pos[:, 2], -pos[:, 1]], tris)


def smooth(points, rounds=2):
    """Corner cutting: turns a few control points into a soft curve with the same end points."""
    p = np.array(points, float)
    for _ in range(rounds):
        cut = np.stack([p[:-1] * .75 + p[1:] * .25, p[:-1] * .25 + p[1:] * .75], 1).reshape(-1, 2)
        p = np.r_[p[:1], cut, p[-1:]]
    return p


def on_disc(x, y, z):
    """Point of the reflector's own frame (origin in its middle) in model space."""
    return TILT @ (x, y, z) + DISC_CENTRE


def mast(m):
    # ground collar, two mast sections with their joint sleeves, thinner top end
    revolve(m, MAST, [(.105, -.05), (.105, .012), (.094, .024), (.076, .03), (.074, .075), (.069, .082)])
    revolve(m, MAST, [(.069, .02), (.0645, 3.63)])
    revolve(m, MAST, [(.0645, 3.63), (.068, 3.64), (.068, 3.70), (.0605, 3.715)])
    revolve(m, MAST, [(.0605, 3.71), (.058, 4.96)])
    for y in (4.93, 4.995):
        revolve(m, MAST, [(.058, y - .016), (.064, y - .011), (.064, y + .011), (.058, y + .016)])
    revolve(m, MAST, [(.052, 4.96), (.052, HEIGHT - .012), (.045, HEIGHT), (0, HEIGHT + .003)])
    revolve(m, SEAM, [(.0655, 3.627), (.0655, 3.634)])
    # inspection door on the side away from the road, with two locks
    for half, grow, material, y0, y1 in ((.66, .0015, SEAM, .547, .953), (.60, .004, MAST, .556, .944)):
        a = np.pi + np.linspace(-half, half, 10)
        ring = np.c_[np.cos(a), np.zeros(10), np.sin(a)]
        r = .0682 + grow
        low, high = ring * r + [0, y0, 0], ring * r + [0, y1, 0]
        pos = np.r_[low, high]
        tris = [t for j in range(9) for t in ((j, j + 1, j + 10), (j + 1, j + 11, j + 10))]
        m.faces(material, pos, np.r_[ring, ring], tris, (0, (y0 + y1) / 2, 0))
    for y in (.60, .90):
        m.tube(SEAM, [(-.069, y, 0), (-.0755, y, 0)], .008, 12)


def reflector(m):
    at, R = DISC_CENTRE, DISC_RADIUS
    # thin outer rim, smooth flat ring below, recess for the perforated field
    under = [(GRID_RADIUS, .014), (GRID_RADIUS + .006, -.004), (GRID_RADIUS + .022, -.006),
             (R - .008, -.008), (R, -.001), (R, .008), (R - .006, .014)]
    dome = smooth([(R - .006, .014), (.40, .033), (.26, .056), (.12, .068), (0, .070)])
    revolve(m, MAST, np.r_[under, dome[1:]], at, TILT, 64)
    revolve(m, GLOW, [(0, .014), (GRID_RADIUS, .014)], at, TILT, 64)
    # diamond grid in front of the glowing field
    for turn in (np.pi / 4, -np.pi / 4):
        u = np.array([np.cos(turn), 0, np.sin(turn)])
        v = np.array([-np.sin(turn), 0, np.cos(turn)])
        for k in np.arange(-5.5, 6) * GRID_STEP:
            if abs(k) >= GRID_RADIUS:
                continue
            half = np.sqrt(GRID_RADIUS ** 2 - k ** 2)
            drop = .007 if turn > 0 else .0085
            c = [on_disc(*(u * (half if i & 1 else -half) + v * (k + (.0025 if i & 4 else -.0025))
                           + [0, drop + (.004 if i & 2 else 0), 0])) for i in range(8)]
            m.block(GRID, c, .001)
    revolve(m, MAST, [(.012, -.004), (.034, .002), (.036, .014)], at, TILT, 24)     # middle cap
    # collar on the mast: the disc rests on it, road side
    y = DISC_CENTRE[1] - DISC_CENTRE[0] * np.tan(tilt)
    revolve(m, MAST, [(.06, y - .095), (.072, y - .085), (.072, y - .02), (.082, y - .012), (.082, y + .004),
                      (.058, y + .012)])
    for z in (-.052, .052):     # two cheek plates reach under the flat ring
        x0, x1 = .03, .115
        top = y + x1 * np.tan(tilt) - .006
        m.block(MAST, [np.array([x1 if i & 1 else x0,
                                 (top if i & 1 else y - .012) if i & 2 else (top - .02 if i & 1 else y - .085),
                                 z + (.006 if i & 4 else -.006)]) for i in range(8)], .002)
    for a in (np.pi / 2, -np.pi / 2, np.pi):        # clamp screws
        d = np.array([np.cos(a), 0, np.sin(a)])
        m.tube(STEEL, [d * .07 + [0, y - .055, 0], d * .08 + [0, y - .055, 0]], .009, 6)
    # small clamp box for the cable, behind the mast
    m.box(MAST, (-.082, y - .12, 0), (.05, .09, .07), .012)


def spotlight(m):
    t = CUP_TIP
    at = (CUP_X, 0, 0)
    # bullet shaped cup with an open top and a recessed lens
    body = smooth([(.006, t + .004), (.043, t + .095), (.052, t + .125), (.072, t + .21),
                   (.085, t + .31), (.090, t + .40), (.090, CUP_TOP - .008)])
    rim = [(.086, CUP_TOP), (.079, CUP_TOP), (.075, CUP_TOP - .035)]
    revolve(m, MAST, np.r_[[(0, t)], body, rim], at, sharp=30)
    revolve(m, SEAM, [(.075, CUP_TOP - .035), (0, CUP_TOP - .035)], at)
    revolve(m, LENS, [(.058, CUP_TOP - .034), (.04, CUP_TOP - .024), (0, CUP_TOP - .020)], at)
    # collar on the mast, flat arm, band around the cup
    revolve(m, MAST, [(.060, ARM_Y + .025), (.069, ARM_Y + .035), (.069, ARM_Y + .105), (.060, ARM_Y + .115)])
    band = ARM_Y - .03
    r = np.interp(band, [t + .095, t + .125], [.043, .052])
    revolve(m, MAST, [(r - .004, band - .022), (r + .006, band - .018), (r + .010, band + .018),
                      (r + .003, band + .022)], at)
    x0, x1 = .055, CUP_X - r
    m.block(MAST, [np.array([x1 if i & 1 else x0,
                             (band if i & 1 else ARM_Y + .07) + (.022 if i & 2 else -.022),
                             .016 if i & 4 else -.016]) for i in range(8)], .006)
    for z in (-.018, .018):
        m.tube(STEEL, [(.085, ARM_Y + .056, z * .6), (.085, ARM_Y + .056, z * 1.25)], .008, 6)


def build():
    m = Model()
    mast(m)
    reflector(m)
    spotlight(m)
    return m


def glass():
    return None
