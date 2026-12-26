"""Cuts the openings, shut lines, recesses and stripes of the Golf into its smooth shell.

Outlines were measured in a side and rear elevation of the early GTI and checked in photos with fitted cameras.
"""
import numpy as np

import dims
from cut import Shell, circle, front, panel_object, polygon_field, rounded, side, tilted, top

DOOR_WINDOW = [(0.593, 0.913, 0.045), (-0.444, 0.913, 0.022), (-0.508, 1.318, 0.022), (0.222, 1.311, 0.09)]
QUARTER_WINDOW = [(-0.516, 0.913, 0.022), (-0.565, 1.314, 0.022), (-1.092, 1.290, 0.045), (-1.338, 1.040, 0.070),
                  (-1.290, 0.913, 0.085)]
DOOR = [(0.656, 0.332, 0.020), (0.671, 0.560, 0.6), (0.671, 0.740, 0.4), (0.652, 0.940, 0.06),
        (0.250, 1.322, 0.10), (-0.538, 1.337, 0.020), (-0.480, 0.905, 0.25), (-0.500, 0.730, 0.5),
        (-0.474, 0.332, 0.020)]
SCREEN_SLOPE = tilted(0.858, 0.975, -0.784, 0.621)
WINDSCREEN = [(0.0, -0.012, 0), (0.45, -0.004, 0.5), (0.690, 0.030, 0.050), (0.536, 0.584, 0.050), (0.0, 0.589, 0)]
HATCH_SLOPE = tilted(-1.714, 0.988, 0.674, 0.738)
HATCH_GLASS = [(0.0, -0.062, 0), (0.558, -0.062, 0.060), (0.462, 0.456, 0.050), (0.0, 0.452, 0)]
HATCH_BLACK = [(0.0, -0.135, 0), (0.664, -0.135, 0.012), (0.502, 0.489, 0.035), (0.0, 0.487, 0)]
HATCH = [(0.0, -0.330, 0), (0.708, -0.330, 0), (0.690, -0.120, 0.1), (0.538, 0.478, 0.03), (0.516, 0.506, 0.03),
         (0.0, 0.506, 0)]
GRILLE = [(0.0, 0.567, 0), (0.722, 0.567, 0.012), (0.722, 0.739, 0.012), (0.0, 0.739, 0)]
LAMP_Y, LAMP_Z, LAMP_CUT = 0.605, 0.640, 0.1035
FUEL_CAP = (-1.462, 0.818)


def mirror_outline(half):
    """Half outline from the centre line, closed over the other side of |y| = 0."""
    pts = rounded(half)
    return [(-0.5, half[0][1])] + pts[0:] + [(-0.5, half[-1][1])]


def smooth(t):
    t = np.clip(t, 0, 1)
    return t * t * (3 - 2 * t)


def flank(co):
    return np.abs(co[:, 1]) > 0.42


def corners(outline, count=8):
    """Sample points of the rounded corners, where the mesh needs to be finer."""
    out = []
    for i, (u, v, r) in enumerate(outline):
        if 0 < r < 0.12:
            single = rounded(outline, count)
            out += [p for p in single if (p[0] - u) ** 2 + (p[1] - v) ** 2 < (2.6 * r + 0.004) ** 2]
    return out


def dense(points, step=0.012):
    out = []
    for (u0, v0), (u1, v1) in zip(points, list(points[1:]) + [points[0]]):
        n = max(1, int(((u1 - u0) ** 2 + (v1 - v0) ** 2) ** 0.5 / step))
        out += [(u0 + (u1 - u0) * i / n, v0 + (v1 - v0) * i / n) for i in range(n)]
    return out


def soft_shapes(shell):
    # Raised middle of the bonnet, fading towards the nose.
    def crease(co):
        return np.abs(co[:, 1]) - (0.400 - 0.030 * (1.62 - co[:, 0]) / 0.65)

    def bonnet(co):
        return (co[:, 0] > 0.90) & (co[:, 0] < 1.80) & (co[:, 2] > 0.74) & (np.abs(co[:, 1]) < 0.56)

    def lift(f, co):
        fade = smooth((1.70 - co[:, 0]) / 0.42) * smooth((co[:, 0] - 0.90) / 0.06)
        return -0.0105 * fade * (1 - smooth((f + 0.007) / 0.014))
    shell.push(crease, bonnet, lift, (-0.05, -0.012, -0.007, -0.0035, 0.0, 0.0035, 0.007, 0.012, 0.05))

    # The plate sits in a hollow below the lip of the tailgate.
    def tail(co):
        return (co[:, 0] < -1.72) & (co[:, 2] < 0.80) & (np.abs(co[:, 1]) < 0.60)
    hollow = polygon_field([(-0.5, 0.548), (0.437, 0.548), (0.437, 0.727), (-0.5, 0.727)], front)

    def sink(f, co):
        slope = np.clip((co[:, 2] - 0.548) / 0.155, 0, 1)
        return 0.046 * slope * smooth(-f / 0.012)
    shell.push(hollow, tail, sink, (0.0, -0.0025, -0.006, -0.012), direction=(-1, 0, 0))

    # Pressed line across the valance: the panel steps in below it.
    def valance(co):
        return (co[:, 0] < -1.62) & (co[:, 2] < 0.375)

    def step(f, co):
        return 0.007 * smooth(-f / 0.010) * smooth((0.665 - np.abs(co[:, 1])) / 0.05)
    shell.push(lambda co: co[:, 2] - 0.318, valance, step, (0.004, 0.0, -0.0025, -0.005, -0.0075, -0.010))

    # Black surround of the rear window, falling towards the glass.
    def hatch(co):
        return (co[:, 0] < -1.30) & (co[:, 2] > 0.80)
    black = polygon_field(mirror_outline(HATCH_BLACK), HATCH_SLOPE)
    glass = polygon_field(mirror_outline(HATCH_GLASS), HATCH_SLOPE)
    shell.refine(corners(HATCH_GLASS) + corners(HATCH_BLACK), HATCH_SLOPE, hatch)

    def share(co):
        b, g = -black(co), glass(co)
        t = b / np.maximum(b + np.maximum(g, 0), 1e-6)
        return np.where(b <= 0, np.maximum(b, -0.05) * 20, t)
    shell.contour(black, hatch, 0.0)
    shell.push(share, hatch, lambda f, co: 0.037 * np.clip(f, 0, 1) ** 0.75, (0.12, 0.3, 0.55, 0.8))
    shell.paint(black, hatch, 'Plastic')


def bottom_edge(co):
    x = co[:, 0]
    low = np.interp(x, [-1.60, -1.56, 1.44, 1.456, 1.64, 1.72, 1.80], [0.24, 0.20, 0.20, 0.254, 0.258, 0.275, 0.275])
    y = np.abs(co[:, 1])
    corner = np.interp(y, [0.560, 0.610, 0.655, 0.690, 0.715, 0.735, 0.760, 0.80],
                       [0.240, 0.246, 0.262, 0.284, 0.304, 0.316, 0.320, 0.320])
    return co[:, 2] - np.where(x < -1.60, corner, low)


def build(body, liner, materials):
    """Returns the glass panes and the border loops {name: [[(point, normal), ...], ...]}."""
    shell = Shell(body)
    soft_shapes(shell)
    loops, glass = {}, []

    grille_rect = polygon_field(mirror_outline(GRILLE), front)
    lamp_hole = polygon_field(circle(LAMP_Y, LAMP_Z, LAMP_CUT), front)

    def grille(co):
        return np.minimum(grille_rect(co), lamp_hole(co))

    def nose(co):
        return (co[:, 0] > 1.72) & (co[:, 2] > 0.48) & (co[:, 2] < 0.765)

    def screen(co):
        return (co[:, 0] > 0.20) & (co[:, 0] < 0.95) & (co[:, 2] > 0.90)

    def hatch(co):
        return (co[:, 0] < -1.27) & (co[:, 2] > 0.70)

    def bonnet(co):
        return (co[:, 0] > 0.70) & (co[:, 2] > 0.735) & (np.abs(co[:, 1]) < 0.735)

    # Bonnet: side gaps, closed behind just before the windscreen. The front runs over the nose.
    shut = [(1.90, 0.660), (1.60, 0.672), (1.20, 0.692), (0.90, 0.706), (0.855, 0.708), (0.850, 0.690),
            (0.898, 0.450), (0.924, 0.20), (0.931, 0.0), (0.931, -0.5), (1.90, -0.5)]
    shell.refine([p for p in dense(shut) if p[0] < 1.86 and p[1] > 0], top, bonnet, 0.010, 0.014)
    # dark down to the edge: painted walls hide the gap on a white car
    shell.groove(polygon_field(shut, top), bonnet, half=0.0030, wall='Rubber')

    # Air intake in front of the windscreen.
    intake = [(0.956, 0.022, 0.003), (0.992, 0.022, 0.003), (0.988, 0.335, 0.003), (0.952, 0.335, 0.003)]
    shell.pocket(polygon_field(rounded(intake, 3), top), bonnet, 0.012, 0.001, 'Rubber')

    shell.refine(corners(DOOR_WINDOW) + corners(QUARTER_WINDOW), side, flank)
    shell.refine(dense(rounded(DOOR)), side, flank, 0.010, 0.014)
    shell.groove(polygon_field(rounded(DOOR), side), flank, half=0.0028, wall='Rubber')
    shell.refine(corners(HATCH), HATCH_SLOPE, hatch)
    # Below, the black strip across the tail covers the gap.
    shell.groove(polygon_field(mirror_outline(HATCH), HATCH_SLOPE), lambda co: hatch(co) & (co[:, 2] > 0.733), half=0.0028, wall='Rubber')

    # Fuel filler on the right, pressed hollows behind the door handles.
    def right(co):
        return (co[:, 1] < -0.42) & (co[:, 0] < -1.30)
    ring = circle(*FUEL_CAP, 0.045)
    shell.refine(ring, side, right, 0.012, 0.006)
    shell.opening(polygon_field(ring, side), right, 0)    # the bowl is a part of its own
    dish = [(-0.2727, 0.7867, 0.020), (-0.2727, 0.8683, 0.020), (-0.3893, 0.8683, 0.020), (-0.3893, 0.7867, 0.020)]
    grid = [(-0.2527 - 0.1566 * i / 13, 0.7667 + 0.1216 * k / 10) for i in range(14) for k in range(11)]
    shell.refine(grid, side, flank, 0.010, 0.0075)
    shell.push(polygon_field(rounded(dish), side), flank, lambda f, co: 0.013 * smooth(-f / 0.014),
               (0.0, -0.002, -0.0045, -0.007, -0.0095, -0.014))

    # Painted stripes.
    front_end, rear_end = dims.FRONT_AXLE - 0.34, dims.REAR_AXLE + 0.34
    for z0, z1 in ((0.434, 0.476), (0.409, 0.418)):
        for z in (z0, z1):    # a thin band would slip between the vertices of an outline
            shell.contour(lambda co, z=z: co[:, 2] - z,
                          lambda co, z=z: flank(co) & (np.abs(co[:, 2] - z) < 0.06) & (np.abs(co[:, 0]) < 1.2))
        shell.paint(polygon_field([(rear_end, z0), (front_end, z0), (front_end, z1), (rear_end, z1)], side), flank,
                    'Trim')

    # Openings.
    shell.refine(corners(WINDSCREEN), SCREEN_SLOPE, screen)
    shell.refine(circle(LAMP_Y, LAMP_Z, LAMP_CUT), front, nose, 0.012, 0.010)
    for name, field, region, inset in (
            ('door', polygon_field(rounded(DOOR_WINDOW), side), flank, 0.007),
            ('quarter', polygon_field(rounded(QUARTER_WINDOW), side), flank, 0.004),
            ('screen', polygon_field(mirror_outline(WINDSCREEN), SCREEN_SLOPE), screen, 0.003),
            ('hatch', polygon_field(mirror_outline(HATCH_GLASS), HATCH_SLOPE), hatch, 0.002)):
        panel, loops[name] = shell.opening(field, region)
        glass.append(panel_object('Glass', panel, materials['Glass'], inset))
    _, loops['grille'] = shell.opening(grille, nose, 0.030)
    shell.cut_below(bottom_edge, lambda co: np.ones(len(co), bool))
    shell.finish()

    # Inner skin: the same windows, no nose, no floor.
    inner = Shell(liner)
    everywhere = lambda co: np.ones(len(co), bool)
    inner.cut_below(lambda co: 0.90 - co[:, 0], everywhere)
    inner.cut_below(lambda co: co[:, 2] - 0.27, everywhere)
    inner.cut_below(lambda co: co[:, 2] - 0.80, lambda co: co[:, 0] < -1.40)
    for field, region in ((polygon_field(rounded(DOOR_WINDOW), side), flank),
                          (polygon_field(rounded(QUARTER_WINDOW), side), flank),
                          (polygon_field(mirror_outline(WINDSCREEN), SCREEN_SLOPE), screen),
                          (polygon_field(mirror_outline(HATCH_BLACK), HATCH_SLOPE), hatch)):
        inner.opening(field, region, 0)
    inner.cut_below(polygon_field(circle(*FUEL_CAP, 0.06), side), lambda co: right(co))
    inner.paint(lambda co: 1.25 - co[:, 2], everywhere, 'Headliner', 'Interior')
    inner.finish()
    return glass, loops
