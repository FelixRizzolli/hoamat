"""Bonnet, the dark nose mask with grille and headlamps, and the lower nose."""
import math
import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree
import geo
import bay
from measures import (HOOD_X, HOOD_BOTTOM_Z, HOOD_BOTTOM_W, HOOD_WIDE_W, HOOD_TOP_W, HOOD_TOP_Z, CROWN,
                      CREASE, SWOOSH, PANEL_START_X, NOSE_HALF, NOSE_CORNER_X, NOSE_CENTRE_X, NOSE_TOP_Z,
                      NOSE_LAMP, SEAM)

CREASE_COL, SPLIT, CORNER = 4, 8, 11     # columns of the cage that carry the edges
TOP_F = (1.0, 0.89, 0.70, 0.48, 0.24, 0.0)


def station(x):
    """Half cross section from the lower edge to the centre line."""
    zb, wb = geo.interp(HOOD_BOTTOM_Z, x), geo.interp(HOOD_BOTTOM_W, x)
    wm, wt, zt = geo.interp(HOOD_WIDE_W, x), geo.interp(HOOD_TOP_W, x), geo.interp(HOOD_TOP_Z, x)
    zs = min(max(geo.interp(SWOOSH, x), zb + 0.09), zt - 0.040)
    zc = min(geo.interp(CREASE, x), zs - 0.045)
    zc = max(zc, zb + 0.06)
    zm = (zb + zt) / 2 + 0.04
    outline = [(zb, wb), (zb + 0.05, wb + 0.018), (zm - 0.10, wm - 0.014), (zm, wm), (zt - 0.09, wm - 0.016),
               (zt - 0.02, wt + 0.016), (zt, wt)]
    heights = [zb, zb + 0.022, (zb + zc) / 2, zc - 0.014, zc, zc + 0.016, (zc + zs) / 2, zs - 0.005,
               zs + 0.004, zs + (zt - 0.014 - zs) * 0.45, zt - 0.014]
    step = 0.007 if x > 0.988 else 0.0      # the dark panel sits a little lower than the painted side
    groove = 0.0
    pts = []
    for j, z in enumerate(heights):
        w = geo.interp(outline, z)
        if j == CREASE_COL:
            w += 0.007
        if j >= SPLIT:
            w -= step + groove
        pts.append(Vector((x, w, z)))
    pts.append(Vector((x, wt - step - groove, zt - groove)))        # top corner
    zc_top = zt + CROWN
    pts += [Vector((x, (wt - 0.012) * f, zc_top - (zc_top - zt - 0.012) * f ** 4 - groove))
            for f in (0.93, 0.74, 0.48, 0.24, 0.0)]
    return pts


def nose_point(u, z, depth=0.0):
    """Surface of the mask: u is 0 on the centre line and 1 on the corner line."""
    xc, xr = geo.interp(NOSE_CENTRE_X, z), geo.interp(NOSE_CORNER_X, z)
    return Vector((xc - (xc - xr) * abs(u) ** 3 - depth, u * geo.interp(NOSE_HALF, z), z))


def rim():
    """Last cage row: the line where bonnet and mask meet."""
    zs = (0.975, 0.988, 1.000, 1.010, 1.019, 1.028, 1.034, 1.039, 1.050, 1.18, 1.30)
    pts = [nose_point(1.0, z) for z in zs]
    pts.append(nose_point(1.0, NOSE_TOP_Z))
    for f in (0.93, 0.74, 0.48, 0.24, 0.0):
        p = nose_point(f * 0.985, NOSE_TOP_Z)
        p.z += 0.014 * (1 - f ** 4)
        pts.append(p)
    return pts


def build():
    with geo.part('Bonnet'):
        rows = shell()
        mask()
        ribs_on_top()
        seams()
        bay.bonnet_inside()
    # stays on the tractor: firewall, black rubber gap between bonnet and cab, lower nose
    back = rows[0] + [Vector((rows[0][0].x, 0, rows[0][0].z))]
    geo.obj('hood_back', back, [tuple(range(len(back)))], 'Plastic', mirror=True, solidify=0.004, facing=(-1, 0, 0))
    for s in (1, -1):
        geo.sweep('cab_gap', [Vector((p.x - 0.012, s * p.y, p.z)) for p in rows[0]], geo.rounded(0.018, 0.018, 0.006),
                  'Rubber', side=(1, 0, 0))
    lower_nose()


def shell():
    """Painted sheet of the bonnet; returns the rows of its cage."""
    rows = [station(x) for x in HOOD_X]
    end = rim()
    middle = [a.lerp(b, 0.55) for a, b in zip(rows[-1], end)]
    for j in range(CORNER, len(middle)):        # the top rounds down towards the nose
        middle[j].z += 0.012
    rows += [middle, end]

    def mats(i, j):
        x = (rows[i][j].x + rows[i + 1][j].x) / 2
        return 'HoodGrey' if j >= SPLIT and x > PANEL_START_X else 'Paint'
    geo.grid('hood', rows, mats=mats, mirror=True, subdiv=2, solidify=0.004,
             crease_cols=(0, CREASE_COL, SPLIT, CORNER), crease_rows=(0, len(rows) - 1))
    return rows


def seams():
    """Dark joints between the bonnet panels, laid onto the finished surface."""
    dg = bpy.context.evaluated_depsgraph_get()
    tree = BVHTree.FromObject(bpy.data.objects['hood'], dg)

    def on(line, n):
        out = []
        for p in geo.spline([(x, z, 0) for x, z in line], n):
            hit = tree.ray_cast(Vector((p.x, 1.0, p.y)), Vector((0, -1, 0)))[0]
            if hit:
                out.append(hit)
        return out
    rear_edge = [(x, geo.interp(CREASE, x) - 0.012) for x in (0.045, 0.25, 0.50, 0.70, 0.835)]
    panel = [(x, z) for x, z in SWOOSH if 0.988 < x < 1.36]
    for line, n, size, mat in ((SEAM, 30, 0.010, 'Grille'), (rear_edge, 40, 0.011, 'Grille'),
                               (panel, 40, 0.016, 'Trim')):
        pts = on(line, n)
        for s in (1, -1):
            geo.sweep('joint', [Vector((p.x, s * (p.y - size * 0.32), p.z)) for p in pts],
                      geo.rounded(size, size, size * 0.3, 2), mat, side=(0, 1, 0))
    # joint across the top
    top = [Vector((0.782 + 0.0 * abs(y), y, 0)) for y in [k * 0.026 - 0.234 for k in range(19)]]
    pts = []
    for p in top:
        hit = tree.ray_cast(Vector((p.x, abs(p.y), 2.0)), Vector((0, 0, -1)))[0]
        pts.append(Vector((p.x, p.y, hit.z - 0.003)))
    geo.sweep('joint_top', pts, geo.rounded(0.009, 0.009, 0.003, 2), 'Grille', side=(1, 0, 0))
    # round lock near the cab
    for s in (1, -1):
        hit = on([(0.115, 1.262), (0.116, 1.262)], 2)[0]
        geo.lathe('lock', [(-0.004, 0.020), (0.003, 0.019), (0.003, 0.014), (-0.001, 0.013), (-0.001, 0.0)],
                  (hit.x, s * hit.y, hit.z), (0, s, 0), 'Trim', steps=24)


def mask():
    """Green lip, then one dark textured panel up to the lamp recess below the brow."""
    top = NOSE_TOP_Z
    levels = (0.975, 0.985, 1.000, 1.022, 1.034, 1.042, 1.050, 1.054, 1.10, 1.15, 1.20, 1.250, 1.262, 1.268,
              1.290, 1.31, 1.33, 1.350, 1.356, 1.372, top)
    us = (0.0, 0.14, 0.28, 0.42, 0.56, 0.68, 0.78, 0.84, 0.90, 0.92, 0.945, 0.975, 1.0, 1.02)

    def ledge(u):                       # lower edge of the lamp recess drops towards the corners
        return 1.264 - 0.012 * max(u - 0.6, 0) / 0.4

    def depth(u, z):
        if ledge(u) + 0.004 <= z <= 1.351 and u <= 0.925:
            return 0.030 * (1 - 0.55 * max(u - 0.55, 0) / 0.375)
        return 0.0
    rows = [[nose_point(u, z, depth(u, z)) for u in us] for z in levels]
    geo.grid('mask', rows, mats=lambda i, j: 'Paint' if levels[i + 1] <= 1.0345 else 'HoodGrey', mirror=True)
    # back of the mask, seen when the bonnet is open
    geo.grid('mask_back', [[nose_point(u, z, depth(u, z)) - Vector((0.005, 0, 0)) for u in us[:-1]] for z in levels[3:-1]],
             'Plastic', mirror=True, facing=(-1, 0, 0))

    # fine mesh of the grille, nearly flush
    for k in range(17):
        z = 1.060 + 0.0115 * k
        geo.sweep('mesh_h', [nose_point(u / 6 * 0.88, z, -0.0002) for u in range(-6, 7)],
                  geo.rounded(0.0035, 0.004, 0.001, 1), 'Grille', side=(0, 0, 1))
    for k in range(-19, 20):
        geo.sweep('mesh_v', [nose_point(k / 19 * 0.875, z, -0.0002) for z in (1.056, 1.10, 1.15, 1.20, 1.246)],
                  geo.rounded(0.0035, 0.004, 0.001, 1), 'Grille')
    # fine upright ribs with rounded ends, over the whole width
    for k in range(-11, 12):
        u = k / 11 * 0.965
        if abs(u) < 0.02:
            continue
        geo.sweep('rib', [nose_point(u * (0.95 + 0.05 * (z - 1.05) / 0.2), z, -0.0015)
                          for z in (1.060, 1.064, 1.10, 1.15, 1.20, 1.240, 1.245)],
                  geo.rounded(0.0125, 0.013, 0.005), 'HoodGrey', scale=(0.5, 0.95, 1, 1, 1, 0.95, 0.5))
    # louvres on the side of the mask
    for s in (1, -1):
        for k in range(3):
            p = nose_point(0.99, 1.165 + 0.026 * k, 0.0)
            x = 1.330 + 0.016 * k
            geo.sweep('louvre', [(x - 0.014, s * (geo.interp(HOOD_WIDE_W, x) - 0.024), p.z - 0.012),
                                 (x + 0.016, s * (geo.interp(HOOD_WIDE_W, x) - 0.030), p.z + 0.014)],
                      geo.rounded(0.010, 0.007, 0.002, 1), 'Trim')

    # headlamps: straight from the emblem outwards, then bending down round the corner to a point
    line = [(0.054, 1.313), (0.060, 1.314), (0.100, 1.317), (0.140, 1.320), (0.164, 1.321), (0.176, 1.317),
            (0.205, 1.301), (0.232, 1.286), (0.243, 1.280)]
    grow = [0.60, 0.95, 1.0, 1.05, 1.12, 1.15, 1.0, 0.80, 0.45]
    for s in (1, -1):
        def path(lift, dz=0.0):
            out = []
            for y, z in line:
                u = y / geo.interp(NOSE_HALF, z)
                p = nose_point(u, z, depth(u, 1.30) - lift)
                out.append(Vector((p.x, s * y, z + dz)))
            return out
        geo.sweep('led_case', path(0.004), geo.rounded(0.026, 0.034, 0.008), 'Trim', side=(1, 0, 0), scale=grow)
        geo.sweep('led', path(0.017, 0.001), geo.rounded(0.012, 0.018, 0.004), 'LedOn', side=(1, 0, 0), scale=grow)
        geo.sweep('led_lens', path(0.024, 0.001), geo.rounded(0.005, 0.021, 0.0022), 'Lens', side=(1, 0, 0),
                  scale=grow, group='Glass')
        # mesh of small slots in the outer corner of the recess
        for k in range(5):
            z = 1.312 + 0.0085 * k
            geo.sweep('slot', [Vector((p.x, s * p.y, p.z)) for p in
                               (nose_point(u, z, -0.001) for u in (0.90 + 0.008 * k, 0.99))],
                      geo.rounded(0.004, 0.004, 0.001, 1), 'Trim', side=(0, 0, 1))

    # thick overhanging edge of the bonnet above the lamps, wrapping onto the sides
    brow = [nose_point(k / 24, top, 0.004) + Vector((0, 0, -0.004)) for k in range(-24, 25)]
    ends = [Vector((1.355, y, top + 0.012)) for y in (-0.262, 0.262)]
    geo.sweep('brow', [ends[0]] + brow + [ends[1]], geo.rounded(0.036, 0.030, 0.009), 'HoodGrey', side=(1, 0, 0))
    # key lock and small screws
    p = nose_point(0.50, 1.105, 0)
    geo.lathe('key', [(-0.003, 0.018), (0.008, 0.017), (0.008, 0.012), (0.004, 0.011), (0.004, 0.0)], p, (1, 0, 0),
              'Frame', steps=24)


def ribs_on_top():
    dg = bpy.context.evaluated_depsgraph_get()
    tree = BVHTree.FromObject(bpy.data.objects['hood'], dg)

    def top(x, y):
        hit = tree.ray_cast(Vector((x, y, 2.0)), Vector((0, 0, -1)))[0]
        return Vector((x, y, hit.z))
    for k in range(-5, 6):
        y = abs(k) * 0.041
        end = 1.40 if abs(k) > 2 else 1.27
        path = [top(1.012 + (end - 1.012) * i / 14, y) for i in range(15)]
        geo.sweep('top_rib', [Vector((p.x, p.y * (1 if k >= 0 else -1), p.z + 0.0005)) for p in path],
                  geo.rounded(0.024, 0.013, 0.005), 'HoodGrey', scale=[0.6] + [1] * 13 + [0.6])
    # smooth pad in the middle with the oval cap
    rows = [[top(x, y) + Vector((0, 0, 0.004)) for y in (0.0, 0.03, 0.06, 0.092)] for x in (1.285, 1.33, 1.38, 1.44, 1.49)]
    geo.grid('cap_pad', rows, 'HoodGrey', mirror=True, solidify=-0.004)
    c = top(1.375, 0.0)
    n = (top(1.34, 0.0) - top(1.41, 0.0)).cross(Vector((0, -1, 0))).normalized()
    if n.z < 0:
        n = -n
    geo.lathe('cap', [(0.0, 0.083), (0.012, 0.081), (0.017, 0.073), (0.018, 0.0)], c, n, 'HoodGrey', steps=40)


def lower_nose():
    """Grey carrier below the green lip with the two round lamps."""
    rows = []
    for x, w, z0, z1 in ((0.86, 0.250, 0.930, 0.996), (1.10, 0.268, 0.870, 0.990),
                         (1.30, 0.262, 0.835, 0.982), (1.420, 0.250, 0.832, 0.978),
                         (1.462, 0.215, 0.846, 0.970)):
        zm = (z0 + z1) / 2
        rows.append([Vector((x, y, z)) for y, z in
                     ((0, z0), (w * 0.6, z0), (w - 0.016, z0 + 0.010), (w, zm), (w - 0.004, z1 - 0.008),
                      (w * 0.6, z1), (0, z1))])
    geo.grid('carrier', rows, 'Frame', mirror=True, subdiv=2, crease_cols=(2, 4), crease_rows=(0, 3))
    geo.obj('carrier_end', rows[-1], [tuple(range(7))], 'Frame', mirror=True, facing=(1, 0, 0))
    x, y, z = NOSE_LAMP
    for s in (1, -1):
        c = (x - 0.018, s * y, z)
        geo.lathe('lamp_case', [(-0.055, 0.066), (0.012, 0.064), (0.024, 0.059), (0.016, 0.054)], c, (1, 0, 0), 'Plastic', steps=40)
        geo.lathe('lamp_ring', [(0.016, 0.055), (0.019, 0.053), (0.014, 0.050)], c, (1, 0, 0), 'Chrome', steps=40)
        # stepped reflector, dark collar and the projector lens with a bright core
        geo.lathe('lamp_bowl', [(0.014, 0.050), (0.004, 0.046), (0.005, 0.044), (-0.007, 0.039), (-0.006, 0.037), (-0.018, 0.029)],
                  c, (1, 0, 0), 'Chrome', steps=40, facing=(1, 0, 0))
        geo.lathe('lamp_collar', [(-0.018, 0.030), (0.002, 0.029), (0.004, 0.027), (0.002, 0.024), (-0.010, 0.023), (-0.012, 0.0)],
                  c, (1, 0, 0), 'Grille', steps=32)
        geo.lathe('lamp_core', [(-0.010, 0.0135), (-0.005, 0.012), (-0.001, 0.007), (0.000, 0.0)], c, (1, 0, 0), 'Led', steps=24)
        geo.box('lamp_bar', c[0] - 0.004, c[0] + 0.001, c[1] - 0.046, c[1] - 0.026, z - 0.002, z + 0.002, 'Trim', bevel=0)
        geo.box('lamp_bar', c[0] - 0.004, c[0] + 0.001, c[1] + 0.026, c[1] + 0.046, z - 0.002, z + 0.002, 'Trim', bevel=0)
        geo.lathe('lamp_dome', [(0.002, 0.024), (0.009, 0.019), (0.013, 0.010), (0.014, 0.0)], c, (1, 0, 0), 'Lens', steps=28, group='Glass')
        geo.lathe('lamp_lens', [(0.018, 0.053), (0.022, 0.040), (0.025, 0.020), (0.026, 0.0)], c, (1, 0, 0),
                  'Lens', steps=40, group='Glass')
        for k, zz in enumerate((0.935, 0.905)):      # two small round indicator dots
            geo.lathe('dot', [(0.0, 0.011), (0.008, 0.008), (0.009, 0.0)], (1.440, s * 0.234, zz), (1, 0, 0),
                      'Lens', steps=16, group='Glass')
