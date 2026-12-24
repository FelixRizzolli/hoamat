"""Rear and front mudguards."""
from mathutils import Vector
import geo
from measures import REAR_FLARE, REAR_GREEN, REAR_FENDER_OUT, FRONT_FENDER, FRONT_FENDER_Y

N = 30


def build():
    green = geo.spline(REAR_GREEN, N)
    flare = geo.spline(REAR_FLARE, N)
    out = REAR_FENDER_OUT
    for s in (1, -1):
        rows = []
        for g, f in zip(green, flare):
            def p(y, a, drop=0.0, step=0.0):
                q = g.lerp(f, a)
                return Vector((q.x, s * y, q.y - drop + step))
            # painted part flat on top, then the plastic band that rolls over the tyre
            rows.append([p(0.232, 0, 0.060), p(0.248, 0, 0.004), p(0.380, 0), p(0.522, 0), p(0.534, 0, 0.014),
                         p(0.546, 0.75), p(0.575, 1.0, -0.006), p(0.645, 1.0), p(out - 0.020, 1.0, 0.018),
                         p(out, 1.0, 0.070)])

        def mats(i, j, rows=rows):
            end = rows[i][2].x < -1.45 and rows[i][2].z < 1.215      # the lower end is all plastic
            return 'Plastic' if j >= 4 or end else 'Paint'
        geo.grid('rear_fender', rows, mats=mats, subdiv=2, crease_cols=(1, 3, 4),
                 crease_rows=(0, N - 1), solidify=0.014)
        geo.box('reflector_case', -1.750, -1.712, s * 0.34, s * 0.54, 0.950, 1.000, 'Plastic')
        geo.box('reflector', -1.760, -1.748, s * 0.36, s * 0.52, 0.960, 0.990, 'LensRed', bevel=0.004,
                group='Glass')
        for y in (0.28, 0.51):          # screws of the end plate
            geo.cyl('screw', (-1.700, s * y, 1.150), (-1.722, s * y, 1.140), 0.009, 'Chrome', steps=8)
        # tail lamp blocks on the rear posts
        geo.box('tail_case', -1.500, -1.415, s * 0.455, s * 0.545, 1.455, 1.625, 'Plastic', bevel=0.020)
        geo.box('tail_lens', -1.512, -1.498, s * 0.475, s * 0.530, 1.475, 1.605, 'Lens', bevel=0.006,
                group='Glass')

    front = geo.spline(FRONT_FENDER, 24)
    y0, y1 = FRONT_FENDER_Y
    for s in (1, -1):
        rows = []
        for i, q in enumerate(front):
            t = i / (len(front) - 1)
            a, b = y0, y1 - 0.03 * max(t - 0.6, 0) / 0.4
            rows.append([Vector((q.x, s * y, q.y - d)) for y, d in
                         ((a, 0.040), (a + 0.012, 0.008), ((a + b) / 2 - 0.04, 0.0), ((a + b) / 2 + 0.04, 0.0),
                          (b - 0.022, 0.006), (b, 0.030), (b + 0.002, 0.075))])
        geo.grid('front_fender', rows, 'Plastic', subdiv=2, crease_rows=(0, len(front) - 1), solidify=0.014)
        geo.sweep('fender_stay', [(0.84, s * 0.19, 0.74), (0.80, s * 0.36, 0.86), (0.82, s * 0.46, 0.955)],
                  geo.rounded(0.05, 0.035, 0.012), 'Frame', side=(1, 0, 0))
