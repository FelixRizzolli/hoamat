"""Bonnet with grille, headlamps and the lower nose."""
import math
from mathutils import Vector
import geo
from measures import HOOD, SWOOSH, NOSE_TIP_X, NOSE_BOTTOM_X, NOSE_LAMP

SIDE_N, SPLIT = 9, 6          # points up the side; the column that carries the panel edge


def SWOOSH_CURVE(x):
    fine = [(p.x, p.y) for p in geo.spline(SWOOSH, 80)]
    return geo.interp(fine, x)


def station(x, wb, zb, wm, zm, wt, zt, zc):
    """Half cross section from the lower edge to the centre line."""
    outline = [(zb, wb), (zb + 0.045, wb + 0.012), (zm - 0.135, wm - 0.022), (zm - 0.055, wm - 0.004),
               (zm + 0.010, wm), (zm + 0.058, wm - 0.006), ((zm + zt) / 2 + 0.040, (wm + wt) / 2 + 0.012),
               (zt - 0.024, wt + 0.016), (zt, wt)]
    # a smooth curve through the outline, so that the columns do not kink when they move along it
    outline = [(p.x, p.y) for p in geo.spline(outline, 60)]
    zs = min(max(SWOOSH_CURVE(x), zb + 0.08), zt - 0.065)
    heights = [zb + (zs - zb) * f for f in (0.0, 0.09, 0.30, 0.55, 0.78, 0.93, 1.0)]
    heights += [zs + (zt - 0.020 - zs) * f for f in (0.25, 0.65, 1.0)]
    side = [(geo.interp(outline, z), z) for z in heights]
    top = [(wt, zt), (wt - 0.028, zt + 0.014)]
    top += [(wt * f, zc - (zc - zt - 0.016) * f * f) for f in (0.70, 0.48, 0.24, 0.0)]
    return [Vector((x, y, z)) for y, z in side + top]


def nose_x(y, z, half, z0, z1):
    """Front face: leans back towards the bottom and curves back towards the corners."""
    f = min(max((z - z0) / (z1 - z0), 0), 1)
    return NOSE_BOTTOM_X + (NOSE_TIP_X - NOSE_BOTTOM_X) * f ** 0.8 - 0.075 * min(abs(y) / half, 1) ** 2.6


def build():
    rows = [station(*s) for s in HOOD]
    front = rows[-1]
    half = max(p.y for p in front)
    z0, z1 = front[0].z, front[-1].z
    # a rounding row between the last station and the front face
    edge = [Vector((nose_x(p.y, p.z, half, z0, z1) - 0.014, p.y * 0.985, p.z - 0.004)) for p in front]
    rows.append(edge)
    nr = len(rows)

    def mats(i, j):
        x = (rows[i][j].x + rows[i + 1][j].x) / 2
        return 'HoodGrey' if j >= SPLIT and x > 0.70 else 'Paint'
    geo.grid('hood', rows, mats=mats, mirror=True, subdiv=2, crease_cols=(0, SPLIT), crease_rows=(0,),
             solidify=0.004)

    back = rows[0] + [Vector((rows[0][0].x, 0, rows[0][0].z))]
    geo.obj('hood_back', back, [tuple(range(len(back)))], 'Plastic', mirror=True)

    # front face: the columns run up the face, their boundary is the last row
    last = rows[-1]
    side, top = last[:SIDE_N + 1], last[SIDE_N:][::-1]          # top runs from the centre to the corner
    bottom_y = [side[0].y * k / (len(top) - 1) for k in range(len(top))]
    face = []
    for r in range(len(side)):
        fr = r / (len(side) - 1)
        row = []
        for c in range(len(top)):
            fc = c / (len(top) - 1)
            y = side[r].y * fc
            z = z0 + (top[c].z - z0) * ((side[r].z - z0) / (side[-1].z - z0))
            x = nose_x(y, z, half, z0, z1)
            row.append(Vector((x, y, z)))
        row[-1] = side[r]
        face.append(row)
    face[-1] = top
    face[0] = [Vector((nose_x(y, z0, half, z0, z1), y, z0)) for y in bottom_y]
    face[0][-1] = side[0]

    def fmats(i, j):
        return 'Paint' if i == 0 else 'Grille'
    geo.grid('nose', face, mats=fmats, mirror=True, subdiv=2, crease_rows=(0, 1))

    def surf(y, z, lift):
        return Vector((nose_x(y, z, half, z0, z1) + lift, y, z))
    # grille bars
    for y in (0.030, 0.068, 0.106, 0.144, 0.182, 0.218):
        for s in (1, -1):
            top_z = 1.305 - 0.06 * (y / 0.22) ** 2
            path = [surf(s * y * (0.90 + 0.10 * f), 1.085 + (top_z - 1.085) * f, 0.004)
                    for f in [k / 6 for k in range(7)]]
            geo.sweep('bar', path, geo.rounded(0.010, 0.012, 0.004), 'Plastic')
    # the two LED strips under the upper edge, meeting at the badge
    for s in (1, -1):
        pts = [(0.035, 1.345), (0.10, 1.357), (0.17, 1.356), (0.225, 1.335), (0.252, 1.305)]
        path = [surf(s * y, z, 0.010) for y, z in pts]
        geo.sweep('led_case', path, geo.rounded(0.030, 0.040, 0.010), 'Trim')
        path = [surf(s * y, z + 0.002, 0.027) for y, z in pts]
        geo.sweep('led', path, geo.rounded(0.010, 0.013, 0.004), 'Led')
    # raised cap and ribs on the grey panel
    for k in range(-4, 5):
        y = k * 0.047
        path = []
        for x in [0.93 + 0.05 * i for i in range(13)]:
            x = min(x, 1.50)
            zc = geo.interp([(s[0], s[7]) for s in HOOD], x)
            zt = geo.interp([(s[0], s[6]) for s in HOOD], x)
            wt = geo.interp([(s[0], s[5]) for s in HOOD], x)
            path.append((x, y, zc - (zc - zt - 0.016) * min(y / wt, 1) ** 2 - 0.001))
        geo.sweep('rib', path, geo.rounded(0.016, 0.010, 0.004), 'HoodGrey')
    geo.lathe('cap', [(0.0, 0.085), (0.018, 0.082), (0.026, 0.060), (0.028, 0.0)], (1.33, 0, 1.512),
              (0.20, 0, 1), 'HoodGrey', steps=32)

    lower_nose()


def lower_nose():
    """Grey carrier below the grille with the two round lamps."""
    rows = []
    for x, w, z0, z1 in ((0.98, 0.225, 0.86, 1.075), (1.25, 0.245, 0.83, 1.035),
                         (1.42, 0.250, 0.82, 0.995), (1.475, 0.235, 0.83, 0.985),
                         (1.495, 0.200, 0.85, 0.970)):
        zm = (z0 + z1) / 2
        rows.append([Vector((x, y, z)) for y, z in
                     ((0, z0), (w * 0.6, z0), (w - 0.02, z0 + 0.012), (w, zm), (w - 0.006, z1 - 0.012),
                      (w * 0.6, z1), (0, z1))])
    geo.grid('carrier', rows, 'Frame', mirror=True, subdiv=2, crease_cols=(2, 4), crease_rows=(0,))
    geo.obj('carrier_end', rows[-1] , [tuple(range(7))], 'Frame', mirror=True)
    x, y, z = NOSE_LAMP
    for s in (1, -1):
        c = (x - 0.03, s * y, z)
        geo.lathe('lamp_case', [(-0.04, 0.060), (0.028, 0.062), (0.034, 0.052), (0.020, 0.048)], c,
                  (1, 0, 0), 'Plastic', steps=32)
        geo.lathe('lamp_bowl', [(0.020, 0.048), (-0.010, 0.032), (-0.018, 0.0)], c, (1, 0, 0), 'Chrome', steps=32)
        geo.lathe('lamp_bulb', [(-0.018, 0.010), (0.004, 0.010), (0.008, 0.0)], c, (1, 0, 0), 'Led', steps=16)
        geo.lathe('lamp_lens', [(0.026, 0.049), (0.034, 0.038), (0.040, 0.018), (0.042, 0.0)], c, (1, 0, 0),
                  'Lens', steps=32, group='Glass')
