"""Bonnet, the dark nose mask with grille and headlamps, and the lower nose."""
import math
from mathutils import Vector
import geo
from measures import (HOOD_X, HOOD_BOTTOM_Z, HOOD_BOTTOM_W, HOOD_WIDE_W, HOOD_TOP_W, HOOD_TOP_Z, CROWN,
                      CREASE, SWOOSH, PANEL_START_X, NOSE_HALF, NOSE_CORNER_X, NOSE_CENTRE_X, NOSE_TOP_Z,
                      NOSE_LAMP)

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
    step = 0.009 if x > 0.80 else 0.0      # the dark panel sits a little lower than the painted side
    groove = 0.007 if abs(x - 0.752) < 0.001 else 0.0
    pts = []
    for j, z in enumerate(heights):
        w = geo.interp(outline, z)
        if j == CREASE_COL:
            w += 0.009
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
    zs = (0.975, 0.993, 1.008, 1.022, 1.032, 1.041, 1.047, 1.051, 1.060, 1.19, 1.31)
    pts = [nose_point(1.0, z) for z in zs]
    pts.append(nose_point(1.0, NOSE_TOP_Z))
    for f in (0.93, 0.74, 0.48, 0.24, 0.0):
        p = nose_point(f * 0.985, NOSE_TOP_Z)
        p.z += 0.014 * (1 - f ** 4)
        pts.append(p)
    return pts


def build():
    rows = [station(x) for x in HOOD_X]
    end = rim()
    middle = [a.lerp(b, 0.55) for a, b in zip(rows[-1], end)]
    for j in range(CORNER, len(middle)):        # the top rounds down towards the nose
        middle[j].z += 0.020
    rows += [middle, end]

    def mats(i, j):
        x = (rows[i][j].x + rows[i + 1][j].x) / 2
        return 'HoodGrey' if j >= SPLIT and x > PANEL_START_X else 'Paint'
    geo.grid('hood', rows, mats=mats, mirror=True, subdiv=2, solidify=0.004,
             crease_cols=(0, CREASE_COL, SPLIT, CORNER), crease_rows=(0, len(rows) - 1))
    back = rows[0] + [Vector((rows[0][0].x, 0, rows[0][0].z))]
    geo.obj('hood_back', back, [tuple(range(len(back)))], 'Plastic', mirror=True)
    # black rubber gap between bonnet and cab
    geo.sweep('cab_gap', [p + Vector((-0.012, 0, 0)) for p in rows[0][:]] , geo.rounded(0.018, 0.018, 0.006),
              'Rubber', side=(1, 0, 0))
    geo.sweep('cab_gap', [Vector((p.x - 0.012, -p.y, p.z)) for p in rows[0]], geo.rounded(0.018, 0.018, 0.006),
              'Rubber', side=(1, 0, 0))
    mask()
    ribs_on_top()
    lower_nose()


def mask():
    # rows: green lip, then the black mask with the grille recess and the lamp recess
    levels = (0.975, 0.993, 1.012, 1.036, 1.048, 1.060, 1.074, 1.076, 1.12, 1.17, 1.22, 1.264, 1.266,
              1.286, 1.291, 1.31, 1.33, 1.35, 1.376, 1.381, NOSE_TOP_Z)
    us = (0.0, 0.14, 0.28, 0.42, 0.56, 0.70, 0.80, 0.86, 0.875, 0.92, 0.935, 0.97, 1.0, 1.025)

    def depth(u, z):
        if 1.075 <= z <= 1.265 and u <= 0.865:
            return 0.026
        if 1.290 <= z <= 1.377 and u <= 0.925:
            return 0.048 * (1 - 0.6 * max(u - 0.55, 0) / 0.375)
        return 0.0
    rows = [[nose_point(u, z, depth(u, z)) for u in us] for z in levels]
    geo.grid('mask', rows, mats=lambda i, j: 'Paint' if levels[i + 1] <= 1.049 else 'Grille', mirror=True)

    # fine dark mesh in the grille recess
    for k in range(15):
        z = 1.082 + 0.0125 * k
        geo.sweep('mesh_h', [nose_point(u / 10 * 0.86, z, 0.023) for u in range(-10, 11)],
                  geo.rounded(0.003, 0.003, 0.001, 1), 'Trim', side=(0, 0, 1))
    for k in range(-16, 17):
        u = k / 16 * 0.855
        geo.sweep('mesh_v', [nose_point(u, z, 0.022) for z in (1.078, 1.12, 1.17, 1.22, 1.262)],
                  geo.rounded(0.003, 0.003, 0.001, 1), 'Trim')
    # upright ribs, flush with the face
    for k in range(-6, 7):
        u = (k + (0.5 if k < 0 else -0.5 if k > 0 else 0)) / 6.2 * 0.86
        if k == 0:
            continue
        geo.sweep('rib', [nose_point(u * (0.93 + 0.07 * (z - 1.078) / 0.184), z, 0.010)
                          for z in (1.080, 1.12, 1.17, 1.22, 1.260)],
                  geo.rounded(0.011, 0.015, 0.003), 'Grille')

    # headlamps: from the emblem outwards, with a kink round the corner, growing wider
    line = [(0.052, 1.333), (0.085, 1.334), (0.120, 1.331), (0.155, 1.321), (0.188, 1.308), (0.212, 1.296),
            (0.232, 1.287)]
    for s in (1, -1):
        def path(lift, dz=0.0):
            out = []
            for y, z in line:
                u = y / geo.interp(NOSE_HALF, z)
                p = nose_point(u, z, depth(u, z) - lift)
                out.append(Vector((p.x, s * y, z + dz)))
            return out
        grow = [0.62, 0.72, 0.84, 1.0, 1.16, 1.22, 1.05]
        geo.sweep('led_case', path(0.004), geo.rounded(0.022, 0.040, 0.008), 'Trim', side=(1, 0, 0), scale=grow)
        geo.sweep('led', path(0.020, 0.001), geo.rounded(0.010, 0.026, 0.004), 'Led', side=(1, 0, 0), scale=grow)
        geo.sweep('led_lens', path(0.030, 0.001), geo.rounded(0.006, 0.030, 0.0025), 'Lens', side=(1, 0, 0),
                  scale=grow, group='Glass')
        # small slots in the outer corner of the lamp recess
        for k in range(4):
            z = 1.313 + 0.013 * k
            geo.sweep('slot', [Vector((p.x, s * p.y, p.z)) for p in
                               (nose_point(u, z, -0.001) for u in (0.90 + 0.01 * k, 0.99))],
                      geo.rounded(0.005, 0.005, 0.002, 1), 'Trim', side=(0, 0, 1))

    # overhanging edge of the bonnet above the lamps
    brow = []
    for k in range(-20, 21):
        u = k / 20 * 1.0
        p = nose_point(u, NOSE_TOP_Z, 0.004)
        brow.append(p + Vector((0, 0, 0.004)))
    geo.sweep('brow', brow, geo.rounded(0.030, 0.024, 0.008), 'HoodGrey', side=(1, 0, 0))
    # edge of the mask against the paint
    for s in (1, -1):
        geo.sweep('mask_edge', [Vector((p.x, s * p.y, p.z)) for p in
                                (nose_point(1.0, z, -0.001) for z in (1.052, 1.10, 1.16, 1.22, 1.30, 1.385))],
                  geo.rounded(0.012, 0.012, 0.004), 'Trim', side=(1, 0, 0))


def ribs_on_top():
    centre = [(x, geo.interp(HOOD_TOP_Z, x) + CROWN) for x in (0.80, 0.90, 1.07, 1.18)]
    centre += [(1.28, 1.502), (1.36, 1.478), (1.42, 1.452)]
    for k in range(-5, 6):
        y = k * 0.040
        path = []
        for i in range(13):
            x = 0.86 + 0.042 * i
            f = min(abs(y) / (geo.interp(HOOD_TOP_W, x) - 0.012), 1)
            path.append((x, y, geo.interp(centre, x) - (CROWN - 0.012) * f ** 4 - 0.0045))
        geo.sweep('top_rib', path, geo.rounded(0.017, 0.010, 0.003), 'HoodGrey')
    geo.lathe('cap', [(0.0, 0.082), (0.014, 0.080), (0.020, 0.070), (0.021, 0.0)], (1.30, 0, 1.488),
              (0.22, 0, 1), 'HoodGrey', steps=40)


def lower_nose():
    """Grey carrier below the green lip with the two round lamps."""
    rows = []
    for x, w, z0, z1 in ((0.98, 0.225, 0.860, 0.990), (1.25, 0.248, 0.830, 0.982),
                         (1.40, 0.255, 0.820, 0.977), (1.455, 0.245, 0.828, 0.975),
                         (1.478, 0.215, 0.845, 0.965)):
        zm = (z0 + z1) / 2
        rows.append([Vector((x, y, z)) for y, z in
                     ((0, z0), (w * 0.6, z0), (w - 0.016, z0 + 0.010), (w, zm), (w - 0.004, z1 - 0.008),
                      (w * 0.6, z1), (0, z1))])
    geo.grid('carrier', rows, 'Frame', mirror=True, subdiv=2, crease_cols=(2, 4), crease_rows=(0, 3))
    geo.obj('carrier_end', rows[-1], [tuple(range(7))], 'Frame', mirror=True)
    x, y, z = NOSE_LAMP
    for s in (1, -1):
        c = (x - 0.04, s * y, z)
        geo.lathe('lamp_case', [(-0.04, 0.056), (0.030, 0.058), (0.036, 0.050), (0.022, 0.046)], c,
                  (1, 0, 0), 'Plastic', steps=32)
        geo.lathe('lamp_bowl', [(0.022, 0.046), (-0.008, 0.030), (-0.016, 0.0)], c, (1, 0, 0), 'Chrome', steps=32)
        geo.lathe('lamp_bulb', [(-0.016, 0.010), (0.006, 0.010), (0.010, 0.0)], c, (1, 0, 0), 'Led', steps=16)
        geo.lathe('lamp_lens', [(0.028, 0.047), (0.036, 0.036), (0.041, 0.018), (0.043, 0.0)], c, (1, 0, 0),
                  'Lens', steps=32, group='Glass')
        for k, zz in enumerate((0.935, 0.905)):      # two small round indicator dots
            geo.lathe('dot', [(0.0, 0.011), (0.008, 0.008), (0.009, 0.0)], (1.462, s * 0.228, zz), (1, 0, 0),
                      'Lens', steps=16, group='Glass')
