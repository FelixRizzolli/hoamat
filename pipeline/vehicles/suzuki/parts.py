"""Everything fixed to the body: flares, bumpers, lamps, grille, hinges, handles, mirrors, wipers, trims, badges, engine bay."""
import numpy as np

import geo
import outlines as O
import skin
import wheels
from geo import plate, on_plane, on_skin, drop, tube, spin, box, prism, letters, resample, rect, sdf
from measure import SPARE, WHEELBASE, AXLE_Z
from shell import grid, face_out, across, flange, winding
from geo import Mesh

X, Y, Z = np.eye(3)


def add(out, s, mat, group='Body', both=True):
    out.add(*s, mat, group, both)


# ---- sheet metal around the wheels
def flares(out):
    """Wide arches: domed from the seam on the body to a rolled lip."""
    for seam, lip, ends in ((O.SEAM_FRONT, O.LIP_FRONT, (722, 736)), (O.SEAM_REAR, O.LIP_REAR, (736, 744))):
        a, b = O.flare(seam, lip, 72)
        k = np.linspace(0, 1, len(a))
        y0 = drop('side', a)[:, 1]
        ym = np.interp(k, [0, .3, .75, 1], [ends[0], 765, 765, ends[1]])
        rows = [np.stack([a[:, 0], y0 - 6, a[:, 1]], 1)]
        for t in np.linspace(0, 1, 10):
            w = t * np.pi / 2
            c = a + (b - a) * ((1 - np.cos(w)) * .93)[None].T if np.ndim(t) else a + (b - a) * (1 - np.cos(w)) * .95
            rows.append(np.stack([c[:, 0], y0 + 1 + (ym - y0 - 1) * np.sin(w) ** .85, c[:, 1]], 1))
        for f, d in ((.985, -1.5), (1.0, -5), (1.0, -22), (.97, -23), (.95, -7)):
            c = a + (b - a) * f
            rows.append(np.stack([c[:, 0], ym + d, c[:, 1]], 1))
        for f, d in ((.6, 0), (.45, 0)):                                      # inside, back to the body
            c = a + (b - a) * f
            rows.append(np.stack([c[:, 0], y0 + (ym - y0) * f * .8 - 12, c[:, 1]], 1))
        P = np.array(rows)
        s = grid(P)
        n = s[2]
        mid = len(a) // 2 + len(a) * 4
        add(out, (s[0], s[1], n if n[mid, 1] > 0 else -n), 'Paint')
        for e in (0, -1):                                                     # closed ends
            q = P[:, e]
            t = np.array([(0, i, i + 1) for i in range(1, len(q) - 1)])
            add(out, (q, t, np.tile([0, 0, -1.], (len(q), 1))), 'Paint')
    for x0, z0 in ((430, 560), (1600, 560)):                                  # screws of the flares
        pass


def housings(out):
    """Inner wheel arches: seen from the wheel and, at the back, from the load space."""
    for xa, r, y0, a0, a1 in ((0, 432, 452, 21, 142), (WHEELBASE, 447, 470, 42, 159)):
        a = np.radians(np.linspace(a0, a1, 40))
        for d, mat, sg in ((0, 'Under', -1), (6, 'Interior', 1)):
            c, s = np.cos(a), np.sin(a)
            ring = lambda y, q: np.stack([xa + q * c, np.full(len(a), y), AXLE_Z + q * s], 1)
            P = np.stack(([ring(672, r + 80), ring(672, r + 4)] if mat == 'Under' else []) + [ring(676 - d, r + d), ring(600, r + d), ring(y0 + 30 - d, r + d), ring(y0 + 8 - d, r - 8 + d), ring(y0 - d, r - 30 + d), ring(y0 - d, 300)])
            mid = np.array([xa, 600, AXLE_Z])
            P[:, :, 1] = np.minimum(P[:, :, 1], skin.side(P[:, :, 0], P[:, :, 2]) - 14 - d)   # stay inside the narrower nose
            add(out, grid(P, out=lambda p: sg * (p - mid)), mat, 'Body' if mat == 'Under' else 'Interior')


def sills(out):
    """Plastic covers below the doors, in three pieces."""
    pr = geo.smooth([(674, 508), (690, 500), (716, 495), (727, 486), (728, 406), (720, 394), (684, 391)], 5, 3)
    for a, b in ((410, 524), (526, 1499), (1501, 1626)):
        s = prism(pr, ((a + b) / 2, 0, 0), Y, Z, b - a, 2)
        p = s[0].copy()
        if a == 410:
            p[:, 0] += np.where(p[:, 0] < 430, (490 - p[:, 2]) * .12, 0)
        if b == 1626:
            p[:, 0] -= np.where(p[:, 0] > 1600, (490 - p[:, 2]) * .24, 0)
        add(out, (p, s[1], s[2]), 'Plastic')


# ---- bumpers
def sweep(path, profile, caps=True):
    """Profile (outward, z) along a level path (xa, y); outward is the side the path's normal points to (forward-left)."""
    p = geo.arr(path)
    d = np.gradient(p, axis=0)
    d /= np.hypot(*d.T)[:, None]
    n = np.stack([-d[:, 1], d[:, 0]], 1)
    pr = geo.arr(profile)
    P = np.stack([np.column_stack([p + n * o, np.full(len(p), z)]) for o, z in np.vstack([pr, pr[:1]])])
    s = grid(P)
    c = np.array([*p.mean(0), pr[:, 1].mean()])
    k = len(p) // 2
    q = np.array([*(p[k] + n[k] * 60), pr[:, 1].mean()])
    probe = s[0] - q
    near = np.linalg.norm(probe, axis=1).argmin()
    s = s if s[2][near, :2] @ n[k] > 0 else (s[0], s[1], -s[2])
    parts = [s]
    if caps:
        for e, sg in ((0, -1), (-1, 1)):
            u = np.array([*n[e], 0])
            parts.append(plate(pr, on_plane([*p[e], 0], u, Z), depth=.01))
            pp, tt, nn = parts[-1]
            parts[-1] = (pp, tt, np.tile(np.array([*d[e], 0]) * sg, (len(pp), 1)))
    return parts


def curve(points, step=14):
    return O.spline(points, step)


BUMPER_F = [(-12, 398), (-3, 400), (4, 406), (7, 416), (8, 430), (7, 440), (3, 446), (-3, 448), (-3, 537), (3, 539), (7, 544), (8, 552), (6, 563), (1, 574), (-7, 583), (-18, 589), (-30, 591), (-46, 591), (-46, 398)]
BUMPER_F = [(d, 422 + (z - 398) * .85) for d, z in BUMPER_F]
BUMPER_R = [(-10, 480), (-1, 484), (4, 492), (4, 594), (-1, 602), (-10, 606), (-52, 606), (-52, 480)]


def bumpers(out):
    # front: middle piece and two end caps with a joint at y 650
    mid = np.array([(-553 + 16 * (y / 632) ** 2, y) for y in np.linspace(-630, 630, 91)])
    end = curve([(-537, 634), (-532, 660), (-515, 690), (-484, 710), (-440, 717), (-395, 718), (-348, 717)], 9)
    dish = lambda p: np.maximum(np.minimum(sdf(O.BUMPER_DISH, across(p)), sdf(O.BUMPER_DISH * [-1, 1], across(p))), p[:, 0] + 520)
    for path, both in ((mid, False), (end, True)):
        parts = sweep(path, BUMPER_F)
        p, t, n = parts[0]
        if not both:
            m = Mesh(p, t)
            m = m.take(~m.split(dish))
            k = geo.mesh_normals(m.p, m.t)
            c = m.p[m.t].mean(1)
            fr = np.abs(k[m.t].mean(1)[:, 0]) > .8
            sign = 1 if (k[m.t].mean(1)[fr & (c[:, 0] < -535)][:, 0]).mean() < 0 else -1
            w = sign
            add(out, flange(m, 16, inward=X, turned=w, skip=lambda a, b: np.abs(dish((a + b) / 2)) > 3), 'Plastic', 'BumperF', False)
            parts[0] = (m.p, m.t, k * sign)
        for s in parts:
            add(out, s, 'Plastic', 'BumperF', both)
    for x0 in (1,):
        lamp(out, O.BUMPER_LAMP, -548, -1, [('LampClear', O.BUMPER_LAMP_SPLIT), ('LampAmber', None)], 'BumperF', deep=20)
        add(out, plate(O.BUMPER_DISH, on_plane((-527, 0, 0), -Y, Z)), 'Plastic', 'BumperF') if False else None
        add(out, plate(geo.arr(O.BUMPER_DISH) * [-1, 1], on_plane((-528, 0, 0), -Y, Z), depth=2), 'Plastic', 'BumperF')
    # brackets to the frame
    add(out, box((-512, 380, 440), (-430, 392, 520), 1), 'Under', 'BumperF')
    # rear: one piece round both corners, lamps set in
    half = curve([(2700, 0), (2700, 300), (2699, 600), (2694, 672), (2680, 712), (2652, 737), (2610, 745), (2500, 746), (2335, 744)], 12)
    path = np.vstack([half[::-1], half[1:] * [1, -1]])
    parts = sweep(path, BUMPER_R)
    cutout = lambda p: np.maximum(np.minimum(sdf(geo.inset(O.REAR_LAMP, -3), across(p)), sdf(geo.inset(O.REAR_LAMP, -3) * [-1, 1], across(p))), 2670 - p[:, 0])
    p, t, n = parts[0]
    m = Mesh(p, t)
    m.refine(lambda a, b, l: (l > 12) & (cutout((a + b) / 2) < l * .6), None, 5)
    m = m.take(~m.split(cutout))
    k = geo.mesh_normals(m.p, m.t)
    f = m.p[m.t].mean(1)
    fr = (f[:, 0] > 2698) & (np.abs(k[m.t].mean(1)[:, 0]) > .8)
    sign = 1 if k[m.t].mean(1)[fr][:, 0].mean() > 0 else -1
    add(out, flange(m, 30, inward=-X, turned=sign, skip=lambda a, b: np.abs(cutout((a + b) / 2)) > 3), 'Plastic', 'BumperR', False)
    parts[0] = (m.p, m.t, k * sign)
    for i, s in enumerate(parts):
        add(out, s, 'Plastic', 'BumperR', False)
    lamp(out, O.REAR_LAMP, 2702, 1, [('LampClear', O.REAR_LAMP_SPLITS[0]), ('LampRed', O.REAR_LAMP_SPLITS[1]), ('LampAmber', None)], 'BumperR', deep=26)
    # flat bar that carries the plate, and its brackets
    q = curve([(330, 486), (322, 455), (285, 372), (240, 318), (190, 302), (90, 300)], 12)
    q = np.vstack([q, q[::-1] * [-1, 1]])
    add(out, tube(np.column_stack([np.full(len(q), 2650), q]), 13, 10, flat=1.0, up=(1, 0, 0)), 'Plastic', 'BumperR', False)
    for y in (125, 78):
        add(out, box((2626, y - 45, 560), (2690, y - 20, 612), 2), 'Plastic', 'BumperR')


def lamp(out, poly, x, sg, sections, group, deep=22, wall=2.5):
    """Lamp unit seen along the car: lens in sections with flutes, reflector, bulbs, screws. sg: -1 looks forward, 1 back."""
    poly = geo.arr(poly)
    lo, hi = poly.min(0), poly.max(0)
    u, v = (Y, Z) if sg > 0 else (-Y, Z)
    fl = (lambda q: q) if sg > 0 else (lambda q: geo.arr(q) * [-1, 1])
    glass = group + 'Glass' if group != 'Body' else 'Glass'
    add(out, plate(fl(geo.inset(poly, 3)), on_plane((x - sg * deep, 0, 0), u, v), depth=2), 'LampBowl', group)
    prev = lo[0]
    for mat, end in sections:
        end = hi[0] if end is None else end
        a, b = max(prev, lo[0]) + .3, min(end, hi[0]) - .3
        q = rect(a, b, lo[1], hi[1], 6 if a < lo[0] + 1 or b > hi[0] - 1 else 1.2, 3)
        add(out, plate(fl(q), on_plane((x, 0, 0), u, v), depth=deep - 2, bevel=2.0), mat, glass)
        reflex = a + (b - a) * .38 if mat == 'LampRed' else a                 # the inner part of the red field is a finer reflector
        for p0, p1, pitch in ((a, reflex, 3.2), (reflex, b, 5.2)):            # raised grid of the lens
            if p1 - p0 < 5:
                continue
            n = int((p1 - p0) / pitch)
            for y in p0 + (np.arange(n) + .5) * (p1 - p0) / n:
                add(out, tube([(x - sg * .9, y, lo[1] + 5), (x - sg * .9, y, hi[1] - 5)], 1.5, 5, up=(1, 0, 0)), mat, glass)
            n = int((hi[1] - lo[1] - 8) / pitch)
            for z in lo[1] + 4 + (np.arange(n) + .5) * (hi[1] - lo[1] - 8) / n:
                add(out, tube([(x - sg * .95, p0 + 2, z), (x - sg * .95, p1 - 2, z)], 1.5, 5, up=(1, 0, 0)), mat, glass)
        if b - a > 45:
            c = ((a + b) / 2, (lo[1] + hi[1]) / 2)
            add(out, spin([(0, 11), (5, 10), (8.5, 5), (8.5, 0), (5, -6), (5, -9)], (x - sg * (deep - 9), *c), (sg, 0, 0), 16), 'LampLight' if mat == 'LampClear' else 'Lens' if False else 'LampClear', group)
            add(out, spin([(4, 0), (24, 5)], (x - sg * (deep - 2.5), *c), (sg, 0, 0), 24, 30, True), 'Chrome', group)
        prev = end
    zc = (lo[1] + hi[1]) / 2
    for y in ((lo[0] + 7, hi[0] - 7) if group == 'BumperF' else ((lo[0] + hi[0]) / 2,)):
        for z in ((zc,) if group == 'BumperF' else (lo[1] + 6, hi[1] - 6)):
            add(out, screw((x + sg * .2, y, z), (sg, 0, 0), 3.4), 'Chrome', group)


def screw(at, axis, r=4.5, h=2.4, n=12):
    return spin([(0, h * .55), (r * .35, h * .55), (r * .36, h), (r * .8, h * .8), (r, 0)], at, axis, n)


def hexbolt(at, axis, r=6.5, h=5):
    return geo.join(spin([(0, h), (r * .8, h), (r, h * .8), (r, 0)], at, axis, 6, 10), spin([(r * 1.45, 0), (r * 1.4, 1.4), (0, 1.5)], at, axis, 18))


# ---- front
def nose(c=0.0, sg=-1):
    """surf for plate: follows the front panel; points are (-y, z) so that they are seen from ahead."""
    def surf(q):
        y, z = -q[:, 0], q[:, 1]
        p = np.stack([skin.NOSE(z) + skin.NOSE_PLAN(np.abs(y)) + c, y, z], 1)
        n = np.tile([-1., 0, 0], (len(q), 1))
        return p, n, n
    return surf


def face(out):
    cy, cz, r = O.LAMP
    fl = np.array([-1, 1])
    # headlamp frames: outer frame, sunk field with the round hole
    add(out, plate(geo.arr(O.BEZEL) * fl, nose(8), [geo.arr(O.BEZEL_IN) * fl], depth=26, bevel=2, step=30), 'Plastic')
    hole = geo.superellipse(-cy, cz, r + 7, r + 7, 56)
    add(out, plate(geo.inset(geo.arr(O.BEZEL_IN), -3) * fl, nose(26), [hole], depth=30, bevel=1.5), 'Plastic')
    x = float(skin.NOSE(cz) + skin.NOSE_PLAN(np.array(cy))) + 14                      # the sunk field leans, the lamp stands upright in front of it
    at = (x, cy, cz)
    add(out, spin([(r - 1, 2), (r + 1, 6), (r + 5, 6), (r + 7, 1), (r + 7, -32)], at, -X, 64, ring=True), 'Chrome')
    add(out, spin([(r - 1, 0), (r - 6, -14), (62, -52), (30, -74), (0, -80)], at, -X, 56, 60, True), 'Reflector')
    th = np.linspace(0, 1, 8)
    add(out, spin([(r * t, 17 * (1 - t * t) + 2) for t in th], at, -X, 56, 60), 'Lens', 'Glass')
    for i in range(27):                                                       # flutes of the lens
        y = (i - 13) * 6.2
        h = np.sqrt(max(82 ** 2 - y * y, 0))
        if h > 14:
            z = np.linspace(-h, h, 7)
            add(out, tube(np.stack([x - (17 * (1 - (y * y + z * z) / r ** 2)) + 1.6, cy + y + 0 * z, cz + z], 1), 1.0, 5, up=(1, 0, 0)), 'Lens', 'Glass')
    add(out, spin([(0, 14), (9, 12), (13, 4), (13, -14), (16, -30)], (x + 42, cy, cz), -X, 20), 'LampLight')
    for a in (35, 145, 270):
        c, s = np.cos(np.radians(a)), np.sin(np.radians(a))
        add(out, screw((x - 5, cy + (r + 3) * c, cz + (r + 3) * s), -X, 3.2), 'Chrome')
    # grille: frame with four long openings, thin bars and uprights set back, wire mesh
    slots = [rect(-332, 332, a, b, 3) for a, b in O.GRILLE_ROWS]
    add(out, plate(geo.arr(O.GRILLE), nose(6), slots, depth=22, bevel=1.6, step=40), 'Plastic', both=False)
    for a, b in O.GRILLE_ROWS:
        add(out, plate(rect(-336, 336, (a + b) / 2 - 2.2, (a + b) / 2 + 2.2), nose(9), depth=16, bevel=1, step=60), 'Plastic', both=False)
    for y in (-165, 0, 165):
        add(out, plate(rect(y - 2, y + 2, 655, 850), nose(12), depth=12, bevel=.8), 'Plastic', both=False)
    for i in range(-46, 47):                                                  # expanded metal behind
        for k in (1, -1):
            y0 = i * 15.0
            pts = np.array([(y0, 655), (y0 + k * 195 * .9, 850)])
            s = np.linspace(0, 1, 9)[:, None]
            q = pts[0] * (1 - s) + pts[1] * s
            q = q[np.abs(q[:, 0]) < 340]
            if len(q) > 1:
                add(out, tube(np.column_stack([skin.NOSE(q[:, 1]) + skin.NOSE_PLAN(np.abs(q[:, 0])) + 34, q]), 1.1, 3), 'Under', both=False)
    for y, z in ((-318, 839), (318, 839), (-318, 667), (318, 667), (0, 839), (0, 667)):
        add(out, screw((float(skin.NOSE(z)) + 5.5, y, z), -X, 4.5), 'Plastic', both=False)
    for i, q in enumerate(letters('SUZUKI', 33, 294, stroke=.29)):
        add(out, plate(q * [-1, 1] + [0, 777], nose(5.5), offset=7 + i % 4 * .05, depth=9, bevel=1.4), 'Chrome', 'Badges', False)
    # mesh behind the lower cut-out, wing screws
    add(out, hexbolt(tuple(drop('front', [(581, 611)])[0]), -X, 6, 4), 'Paint')


# ---- doors: hinges, handles, mirrors
def leaf(poly, h, d=0.0):
    return plate(poly, on_skin('side', square=True), offset=h, depth=h + 3, bevel=1.4, step=30)


def on_side(x, z, h=0.0):
    p = drop('side', [(x, z)])
    return p[0] + skin.normals(p)[0] * h


def hinges(out):
    for zc, h, back in ((980, 60, 516), (664, 62, 508)):
        rk = 0
        body = O.rounded([(back, zc - h * .42, 12), (back, zc + h * .42, 12), (572, zc + h * .5, 5), (572, zc - h * .5, 5)])
        door = O.rounded([(588, zc - h * .5, 5), (588, zc + h * .5, 5), (640, zc + h * .46, 14), (674, zc + h * .28, 14), (674, zc - h * .28, 14), (640, zc - h * .46, 14)])
        add(out, leaf(body, 5), 'Paint')
        add(out, leaf(door, 5), 'Paint', 'DoorF')
        y = on_side(580, zc)[1] + 8
        add(out, spin([(0, h * .55), (6, h * .55), (8, h * .5), (8, -h * .5), (6, -h * .55), (0, -h * .55)], (580, y, zc), Z, 18), 'Paint', 'DoorF')
        for x, dz in ((536, .24), (536, -.24)):
            add(out, screw(on_side(x, zc + dz * h, 5), Y, 7, 3.6, 16), 'Paint')
        for x in (614, 652):
            add(out, screw(on_side(x, zc, 5), Y, 7, 3.6, 16), 'Paint', 'DoorF')


def handles(out):
    s = on_skin('side', square=True)
    add(out, plate(O.HANDLE, s, offset=-1, depth=12, bevel=3), 'Plastic', 'DoorF')
    add(out, plate(rect(1300, 1437, 965, 976, 3), s, offset=-6, depth=9, bevel=2), 'Plastic', 'DoorF')
    p = on_side(*O.LOCK)
    add(out, spin([(0, 5), (8, 5), (12, 4), (14, 0)], p, Y, 28), 'Chrome', 'DoorF')
    add(out, box(p + [-1, 4, -5], p + [1, 5.4, 5], .2), 'Liner', 'DoorF')
    # triangle plate and mirror
    add(out, plate(O.CORNER_PLATE, s, offset=-9, depth=5, bevel=.8), 'Plastic', 'DoorF')
    arm = O.rounded([(716, 986, 8), (716, 1010, 12), (736, 1096, 8), (776, 1100, 8), (786, 1006, 14), (782, 986, 8)])
    add(out, plate(arm, s, offset=9, depth=12, bevel=4), 'Plastic', 'DoorF')
    add(out, tube(curve([(676, 1060), (706, 1082), (742, 1108), (752, 1130)], 8) @ np.array([[0, 1, 0], [0, 0, 1]]) + [758, 0, 0], 13, 14), 'Plastic', 'DoorF')
    shell = O.rounded([(690, 1096, 16), (683, 1206, 20), (829, 1216, 20), (831, 1092, 20)])
    add(out, prism(shell, (762, 0, 0), Y, Z, 62, 14, grid=0), 'Plastic', 'DoorF')
    add(out, plate(geo.inset(shell, 9), on_plane((794, 0, 0), Y, Z), depth=4, bevel=.5), 'Mirror', 'DoorFBadges' if False else 'DoorF')
    # window: rubber lip along the waist, frame rubber
    a, b = O.DOOR_GLASS[-1], O.DOOR_GLASS[0]
    q = drop('side', geo.resample([(674, 1102), (1448, 1116)], 40, False))
    add(out, tube(q + [0, -7, 0], 7, 8, up=(1, 0, 0)), 'Rubber', 'DoorF')
    ring = geo.resample(geo.inset(O.DOOR_GLASS, 1), 24)
    p, n, _ = s(ring)
    add(out, tube(p - n * 17, 7, 7, True), 'Rubber', 'DoorF')
    from shell import pane
    pane(out, geo.inset(O.DOOR_GLASS, 1), 'side', 'DoorFGlass', 16)


def boot_parts(out):
    g = 'Boot'
    s = on_skin('rear', square=True)
    add(out, plate(O.BOOT_HANDLE, s, offset=-3, depth=12, bevel=3), 'Plastic', g, False)
    at = drop('rear', [O.BOOT_LOCK])[0]
    add(out, spin([(0, 5), (8, 5), (12, 4), (14, 0)], at, X, 28), 'Chrome', g, False)
    for y, z in O.BOOT_HINGES:
        door = O.rounded([(y - 8, z - 37, 2), (y - 8, z + 37, 2), (y + 26, z + 37, 26), (y + 48, z + 10, 30), (y + 48, z - 10, 30), (y + 26, z - 37, 26)])
        add(out, plate(door, s, offset=-3, depth=8, bevel=1.4), 'Paint', g, False)
        c = drop('rear', [(y - 12, z)])[0]
        for a, b in ((44, 15.5), (14.5, -28.5), (-29.5, -44)):                # knuckles
            add(out, spin([(0, a), (7, a), (8.5, a - 2), (8.5, b + 1), (8, b), (0, b)], c + [3, 0, 0], Z, 20), 'Paint', g, False)
        for dy, dz in ((14, 23), (14, -23), (31, 0)):
            add(out, hexbolt(drop('rear', [(y + dy, z + dz)])[0] + [-3, 0, 0], X, 7, 6), 'Paint', g, False)
    # bracket of the spare wheel, wheel, nuts
    x, y, z = SPARE
    for dy, dz in ((-70, -60), (70, -60), (-70, 70), (70, 70)):
        b = drop('rear', [(y + dy, z + dz)])[0]
        add(out, tube([b, (x - 18, y + dy * .55, z + dz * .55)], 9, 10), 'Paint', g, False)
        add(out, box(b + [-1, -20, -20], b + [5, 20, 20], 1), 'Paint', g, False)
    add(out, prism(geo.superellipse(0, 0, 88, 88, 32), (x - 16, y, z), Y, Z, 6, 1), 'Paint', g, False)
    for p, t, n, mat in wheels.wheel_items(spare=True):
        q = np.stack([p[:, 1], -p[:, 0], p[:, 2]], 1) + [x, y, z]
        add(out, (q, t, np.stack([n[:, 1], -n[:, 0], n[:, 2]], 1)), mat, g, False)
    for i in (0, 2, 3):
        a = np.radians(270 + 72 * i)
        add(out, hexbolt((x + 28, y + 69.85 * np.cos(a), z + 69.85 * np.sin(a)), X, 9, 16), 'Chrome', g, False)
    # lettering
    st = on_skin('rear', square=True)
    for i, q in enumerate(letters('SUZUKI', 43, 359, stroke=.31)):
        add(out, plate(q * [-1, 1] + [319, 731], st, offset=-6.2 + i % 4 * .04, depth=.6, step=30), 'StripeGrey', 'BootBadges', False)
    add(out, plate(rect(366, 505, 629, 651, 2), st, offset=2, depth=3, bevel=.6), 'PlateBlack', 'BootBadges', False)
    for i, q in enumerate(letters('5 SPEED', 13, 122)):
        add(out, plate(q * [-1, 1] + [435.5, 640], st, offset=2.8 + i % 3 * .04, depth=1), 'Plate', 'BootBadges', False)
    # washer nozzle, high wiper is not fitted on this version
    add(out, box((2618, -40, 1096), (2634, -20, 1108), 3), 'Plastic', g, False)


# ---- roof, screen, small things
def trims(out):
    x = np.linspace(852, 2500, 60)                                           # ends where the bead of the back begins
    z = np.interp(x, [852, 1700, 2500], [1557, 1581, 1586])
    p = drop('side', np.stack([x, z], 1))
    add(out, tube(p + [0, 3, 0], np.where((x < 870) | (x > 2490), 4, 7), 8, flat=.8), 'Paint')
    y = np.linspace(-545, 545, 40)
    zz = 1626 - 42 * (y / 545) ** 2                                           # parallel to the edge of the roof
    p = drop('rear', np.stack([y, zz], 1))
    add(out, tube(p + [2, 0, 0], 5, 8, flat=.8, up=(1, 0, 0)), 'Paint', both=False)
    # vents behind the side window
    for x0, z0, w in O.VENTS:
        s = on_skin('side', square=True)
        add(out, plate(O.rounded([(x0 + 2, z0 - 5, 2), (x0 + w - 2, z0 - 5, 2), (x0 + w - 2, z0 + 1, 2), (x0 + 2, z0 + 1, 2)]), s, offset=.6, depth=2), 'Liner')
        add(out, plate(O.rounded([(x0 - 1, z0 - 2, 3), (x0 + w + 1, z0 - 2, 3), (x0 + w + 1, z0 + 9, 3), (x0 - 1, z0 + 9, 3)]), s, offset=6, depth=8, bevel=2), 'Paint')
    # side repeater on the wing
    s = on_skin('side', square=True)
    add(out, plate(geo.inset(O.SIDE_LAMP, -4), s, offset=3, depth=5, bevel=1.5), 'Plastic')
    add(out, plate(O.SIDE_LAMP, s, offset=13, depth=11, bevel=3), 'LampAmber', 'Glass')
    for i in range(10):
        q = drop('side', [(-330 + i * 6, 809), (-330 + i * 6, 834)]) + [0, 12.5, 0]
        add(out, tube(q, 1.4, 5, up=(1, 0, 0)), 'LampAmber', 'Glass')
    # wipers: arm, blade, clips
    W = lambda y, z, h: np.array([skin.ws(z) - h * .85, y, z + h * .52])
    for piv, tip, a, b in (((439, 1141), (178, 1212), (5, 1207), (332, 1198)), ((-31, 1143), (-290, 1214), (-470, 1208), (-150, 1201))):
        base = W(*piv, 0)
        add(out, spin([(0, 24), (11, 24), (14, 20), (14, 2), (18, 0)], base, W(0, 0, 1) - W(0, 0, 0), 20), 'Plastic', both=False)
        arm = np.array([W(piv[0], piv[1], 20), W(piv[0] - 60, piv[1] + 17, 26), W((piv[0] + tip[0]) / 2, (piv[1] + tip[1]) / 2 + 3, 30), W(*tip, 26)])
        add(out, tube(arm, [11, 9, 6, 5], 8, flat=.55, up=(-.85, 0, .52)), 'Plastic', both=False)
        yy = np.linspace(a[0], b[0], 9)
        zz = np.linspace(a[1], b[1], 9)
        top = [W(y, z + 4, 15 + 6 * (1 - ((y - tip[0]) / 170) ** 2)) for y, z in zip(yy, zz)]
        add(out, tube(top, 3.5, 6), 'Plastic', both=False)
        add(out, tube([W(y, z, 9) for y, z in zip(yy, zz)], 4.5, 6, flat=1.0), 'Rubber', both=False)
    add(out, spin([(0, 14), (6, 14), (9, 8), (9, 0)], W(57, 1141, 0), (-.85, 0, .52), 16), 'Plastic', both=False)
    # raised bead across the scuttle below the screen
    y = np.linspace(-570, 570, 30)
    add(out, tube([W(k, 1117, -2.5) for k in y], np.where(np.abs(y) > 560, 2, 7), 8), 'Paint', both=False)
    # aerial, pushed in
    f = np.array([593, 634, 1180.])
    add(out, tube([f + [-8, 4, -22], f + [0, 4, 0], f + [16, 2, 28]], [9, 9, 6], 10), 'Plastic', both='left')
    rod = np.array([f + [8, 4, 10], (722, 601, 1405), (812, 578, 1556)])
    add(out, tube(rod, 3.2, 8), 'Chrome', both='left')
    add(out, tube([rod[-1], rod[-1] + [4, -1, 8]], 4.5, 8), 'Chrome', both='left')
    c = rod[1]
    add(out, box(c + [-10, -14, -12], c + [8, 6, 12], 2), 'Plastic', both='left')
    # hinges of the bonnet and slots of the scuttle vent
    for y in (330,):
        add(out, tube([(404, y - 34, 1056), (404, y + 34, 1055)], 9, 14, up=(0, 0, 1)), 'Paint', 'Bonnet')
        for q in (-12, 12):
            add(out, tube([(404, y + q - .8, 1056), (404, y + q + .8, 1056)], 9.5, 14), 'Liner', 'Bonnet')
    add(out, box((468, 140, 995), (556, 425, 1015), 1), 'Liner', both='right')
    # rear cross panel under the tailgate
    add(out, box((2606, -640, 470), (2634, 640, 612), 1), 'Paint', both=False)
    add(out, box((2380, -596, 530), (2606, 596, 609), 2), 'Carpet', 'Interior', False)       # load floor and its sill
    add(out, box((2560, -588, 604), (2636, 588, 613), 1.5), 'Metal', both=False)
    # rubber stops of the bonnet
    for y in (520,):
        add(out, spin([(0, 12), (9, 11), (11, 0)], (-350, y, skin.SHUT(-350) - 2), Z, 14), 'Rubber')


def stripes(out):
    x = np.array([-352., -200, 0, 200, 400, 572, 590, 1000, 1518, 1532, 2000, 2612])
    top = np.where(x < 405, skin.SHUT(x) - 4, 920 + skin.rake(x) - 1)
    total = np.interp(x, [-352, 560, 2618], [27, 50, 66])
    red = np.interp(x, [-352, 560, 2618], [8, 17, 28])
    grey = np.interp(x, [-352, 560, 2618], [5, 9, 13])
    s = on_skin('side', square=True)
    for a, b, g in ((0, 6, 'Badges'), (6, 9, 'DoorFBadges'), (9, 12, 'Badges')):
        i = slice(a, b)
        for hi, lo, mat in ((0 * grey, grey, 'StripeGrey'), (grey, total - red, 'StripeWhite'), (total - red, total, 'StripeRed')):
            xx = np.arange(x[i][0], x[i][-1], 24)
            xx = np.concatenate([xx[xx < 2530], np.arange(2530, x[i][-1], 5) if b == 12 else [], [x[i][-1]]])
            rows = [np.stack([xx, np.interp(xx, x, top - lo + (lo - hi) * k)], 1) for k in (0, .5, 1)]
            pts, nn, _ = s(np.concatenate(rows))
            p, t, _ = grid((pts + nn * 1.2).reshape(3, -1, 3))
            add(out, (p, t, nn), mat, g)
    for i, q in enumerate(letters('SAMURAI', 8, 58, stroke=.2)):                 # small name at the end of the stripe
        for side, k in (('left', 1), ('right', -1)):
            add(out, plate(q * [k, 1] + [2500, 920 + skin.rake(2500) - 16], s, offset=1.7 + i % 3 * .03, depth=.6), 'StripeRed', 'Badges', side)
    # model name on the wing
    c, z = 452, 888
    add(out, plate(rect(352, 556, z - 15, z + 13, 2), s, offset=2.4, depth=3, bevel=.6), 'PlateBlack', 'Badges')
    for text, xm, w, mat in (('samurai', 432, 146, 'BadgeSilver'), ('JX', 532, 38, 'StripeRed')):
        for i, q in enumerate(letters(text, 21, w, stroke=.19, gap=.12)):
            q = q[::-1] * [1, 1]
            for side, k in (('left', 1), ('right', -1)):                      # readable on both sides
                add(out, plate(q * [k, 1] + ([xm, z] if k > 0 else [908 - xm, z]), s, offset=3.2 + i % 3 * .04, depth=1), mat, 'Badges', side)


def plates(out):
    def number(o, u, w, h, g):
        n = -np.cross(u, Z)
        add(out, prism(rect(-w / 2, w / 2, -h / 2, h / 2, 6), o, u, Z, 3, .8), 'PlateBlack', g, False)
        f = geo.sheet(np.array(o, float) + n * 1.6, u, Z)
        for text, c, ww, mat in (('BZ', -w * .345, w * .2, 'PlateOrange'), ('482913', w * .13, w * .62, 'Plate')):
            for i, q in enumerate(letters(text, h * .56, ww, stroke=.15, gap=.2)):
                add(out, plate(q + [c, 0], f, offset=.9 + i % 3 * .04, depth=1.2), mat, g, False)
        for s in (-1, 1):
            add(out, screw(np.array(o, float) + np.array(u) * s * (w / 2 - 9) + n * 1.6 + Z * h * .4, n, 4), 'Chrome', g, False)
    number((-560.6, 0, 494), Y, 330, 88, 'BumperFBadges')
    number((2652, 5, 424), -Y, 330, 88, 'BumperRBadges')
    add(out, box((2634, -150, 372), (2649, 160, 478), 2), 'Plastic', 'BumperR', False)
    add(out, box((2640, -30, 474), (2668, 40, 490), 3), 'Plastic', 'BumperR', False)
    add(out, box((2644, -22, 470), (2664, 32, 475), .5), 'LampClear', 'BumperRGlass', False)


def fuel(out):
    x, z, r = O.FUEL
    y = drop('side', [(x, z)])[0, 1]
    at = (x, y - 1, z)
    s = spin([(r, 0), (r, -34), (0, -34)], at, Y, 40)
    add(out, (s[0], s[1], -s[2] * [1, -1, 1] if False else np.where((np.abs(s[2][:, 1]) > .5)[:, None], [0, 1., 0], -s[2])), 'Paint', both='right')
    add(out, spin([(0, -4), (24, -4), (32, -7), (34, -12), (34, -32)], at, Y, 36), 'Plastic', both='right')
    add(out, box((x - 22, y - 9, z - 5), (x + 22, y + 2, z + 5), 2.5), 'Plastic', both='right')
    add(out, spin([(0, 3.4), (7, 3.2), (8, 2)], at, Y, 18), 'Chrome', both='right')


def flaps(out):
    """Mud flaps with the maker's name."""
    for x, y0, y1, z0, z1, lean in ((478, 548, 742, 172, 396, .16), (2478, 540, 743, 149, 468, .08)):
        p, t, n = prism(rect(-(y1 - y0) / 2, (y1 - y0) / 2, z0, z1, 10), (0, (y0 + y1) / 2, 0), Y, Z, 6, 1.5)
        p = p + np.stack([x + (z1 - p[:, 2]) * lean, 0 * p[:, 0], 0 * p[:, 0]], 1)
        add(out, (p, t, n), 'Rubber')
        mark = geo.pen([(.98, .66), (.55, .95), (.13, .62), (.87, .38), (.45, .05), (.02, .34)], .17)
        for q in letters('SUZUKI', 20, 118) + [(mark - [.5, -1.5]) * 78]:
            q = q * [-1, 1] + [0, z0 + 26]
            for side, k in (('left', 1), ('right', -1)):
                pp, tt, nn = plate(q * [k, 1], on_plane((3, (y0 + y1) / 2, 0), Y, Z), offset=1.6, depth=2, bevel=.4)
                add(out, (pp + np.stack([x + (z1 - pp[:, 2]) * lean, 0 * pp[:, 0], 0 * pp[:, 0]], 1), tt, nn), 'Rubber', 'Badges', side)


# ---- under the bonnet
def bay(out):
    """Closed engine bay: aprons, bulkhead, cross member, engine, radiator, battery, air cleaner, bottles."""
    a = lambda *k: add(out, *k[:2], *(k[2:] or ('Body', False)))
    ap = np.array([[(x, y, z) for x in np.linspace(-385, 430, 12)] for y, z in ((548, 880), (500, 872), (468, 850), (462, 700), (455, 560), (430, 470))])
    x = ap[0, :, 0]                                                           # upper edge right under the rim of the wings
    ap[0] = np.stack([x, 549 - .1 * np.maximum(-x, 0), skin.SHUT(x) - 8], 1)
    add(out, grid(ap, out=lambda p: -p * [0, 1, 0] + [0, 0, 1]), 'Paint')
    add(out, grid(ap + [0, 3, -1], out=lambda p: p * [0, 1, 0] - [0, 0, 1]), 'Under')
    add(out, box((432, -660, 470), (440, 660, 985), 1), 'Paint', both=False)            # bulkhead
    add(out, box((-405, -560, 590), (-385, 560, 640), 2), 'Paint', both=False)
    add(out, box((-398, -345, 850), (-378, 345, 862), 2), 'Paint', both=False)
    add(out, box((-325, 345, 640), (-315, 600, 870), 1), 'Paint')
    # radiator with fins, cowl, fan
    a(box((-362, -250, 560), (-322, 250, 850), 3), 'Under')
    for i in range(24):
        add(out, box((-366, -240, 575 + i * 11), (-361, 240, 577 + i * 11), .3), 'Metal', both=False)
    a(spin([(180, 0), (185, 40), (150, 70)], (-318, 0, 705), X, 36, ring=True), 'Plastic')
    a(spin([(178, 0), (183, 38), (148, 68)], (-318, 0, 705), X, 36, 30, True), 'Plastic')
    a(spin([(0, 14), (45, 12), (50, 0)], (-262, 0, 705), X, 24), 'Plastic')
    for i in range(6):
        w = i * np.pi / 3
        u, v = np.array([0, np.cos(w), np.sin(w)]), np.array([.35, -np.sin(w), np.cos(w)])
        a(prism(rect(40, 150, -26, 26, 10), (-255, 0, 705), u, v, 2.5, .6), 'Plastic')
    a(spin([(0, 18), (16, 18), (20, 12), (26, 10), (26, 0)], (-342, 60, 850), Z, 20), 'Metal')
    # engine block, head cover, air cleaner, manifold, alternator, distributor
    a(box((-200, -120, 470), (270, 130, 690), 8), 'Metal')
    a(box((-190, -95, 690), (260, 105, 775), 6), 'Metal')
    a(box((-195, -70, 772), (262, 70, 832), 14, 18, axis=0), 'EngineBlack')
    a(spin([(0, 20), (17, 20), (20, 14), (20, 0)], (120, 0, 832), Z, 20), 'Plastic')
    a(spin([(0, 52), (150, 52), (166, 44), (168, 6), (160, 0), (60, 0)], (20, -185, 836), Z, 48), 'EngineBlack')
    a(spin([(0, 14), (8, 14), (10, 8), (22, 4), (22, 0)], (20, -185, 888), Z, 16), 'Chrome')
    a(tube(curve3([(-120, -200, 860), (-240, -250, 855), (-330, -360, 840), (-360, -400, 800)]), 34, 16), 'EngineBlack')
    a(spin([(0, 40), (50, 40), (66, 30), (66, -60), (50, -72), (0, -72)], (-150, 190, 640), X, 28), 'Metal')
    a(tube(curve3([(-320, 200, 830), (-250, 180, 840), (-190, 90, 800), (-185, 40, 760)]), 19, 14), 'Rubber')
    a(tube(curve3([(-320, -200, 590), (-250, -170, 560), (-200, -90, 560)]), 19, 14), 'Rubber')
    a(tube([(-215, 0, 600), (-215, 185, 640), (-215, 192, 700), (-215, 0, 720)], 6, 6, True), 'Rubber')
    a(spin([(0, 60), (28, 60), (40, 30), (40, 0)], (262, 60, 740), X, 24), 'Plastic')
    for i in range(4):
        a(tube(curve3([(355, 60 + 14 * np.cos(i * 1.6), 740 + 14 * np.sin(i * 1.6)), (330, 100, 850), (200 - i * 100, 110, 830), (190 - i * 105, 88, 740)]), 4, 6), 'Rubber')
    # battery, bottles, brake servo, wiper motor, coil, wiring
    a(box((-300, 270, 640), (-60, 440, 830), 4), 'Plastic')
    for x, y in ((-270, 300), (-90, 300)):
        a(spin([(0, 16), (8, 16), (9, 0)], (x, y, 830), Z, 14), 'Metal')
    a(box((-310, 262, 625), (-50, 448, 645), 2), 'Under')
    a(tube(curve3([(-270, 300, 846), (-200, 230, 850), (-150, 150, 760)]), 7, 8), 'Rubber')
    a(box((-330, -450, 700), (-215, -340, 860), 12, 14), 'Bottle')
    a(spin([(0, 12), (22, 12), (24, 0)], (-272, -395, 860), Z, 20), 'Plastic')
    a(spin([(0, 100), (60, 98), (98, 70), (105, 40), (98, 8), (0, 0)], (430, 300, 800), -X, 32), 'EngineBlack')
    a(spin([(0, 130), (17, 130), (19, 0)], (330, 300, 800), -X, 18), 'Metal')
    a(box((215, 272, 818), (300, 328, 868), 8), 'Bottle')
    a(spin([(0, 90), (26, 88), (28, 0)], (430, -260, 880), -X, 18), 'Metal')
    a(tube(curve3([(430, 180, 900), (380, 430, 860), (0, 455, 840), (-330, 450, 800)]), 9, 8), 'Rubber')
    a(tube(curve3([(-370, -330, 868), (-200, -400, 866), (-140, -440, 868)]), 3.5, 6), 'Under')      # stay, folded


def curve3(p, n=22):
    p = np.asarray(p, float)
    s = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(p, axis=0), axis=1))])
    q = np.linspace(0, s[-1], n)
    return np.stack([O.catmull(s, p[:, i], q) for i in range(3)], 1)


def steps(out):
    for f in (flares, housings, sills, bumpers, face, hinges, handles, boot_parts, trims, stripes, plates, fuel, flaps, bay):
        f(out)
