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
            def p(y, a, t, drop=0.0):
                q = a.lerp(f, t)
                return Vector((q.x, s * y, q.y - drop))
            # painted inner part: flat on top, then a shoulder down to the plastic flare
            rows.append([p(0.270, g, 0, 0.030), p(0.380, g, 0, 0.004), p(0.500, g, 0, 0.002), p(0.540, g, 0.12),
                         p(0.562, g, 0.60), p(0.575, f, 0), p(0.640, f, 0, 0.006), p(out - 0.015, f, 0, 0.028),
                         p(out, f, 0, 0.070)])
        geo.grid('rear_fender', rows, mats=lambda i, j: 'Paint' if j < 5 else 'Plastic', subdiv=1,
                 crease_cols=(5,), crease_rows=(0, N - 1), solidify=0.012)
        # grey end plate of the painted part, then the red reflector below it
        geo.prism('end_plate', [(-1.742, 0.995), (-1.712, 0.995), (-1.662, 1.180), (-1.694, 1.190)],
                  s * 0.300, s * (out - 0.140), 'Plastic', bevel=0.010)
        geo.box('reflector_case', -1.742, -1.700, s * 0.50, s * 0.66, 0.950, 1.010, 'Plastic')
        geo.box('reflector', -1.752, -1.740, s * 0.52, s * 0.64, 0.964, 0.996, 'LensRed', bevel=0.004,
                group='Glass')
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
