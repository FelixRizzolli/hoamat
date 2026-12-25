"""Rear and front mudguards."""
import math
from mathutils import Vector
import geo
from measures import REAR_FLARE, REAR_GREEN, REAR_FENDER_OUT, FRONT_FENDER, FRONT_FENDER_Y, AXLE_F_X, AXLE_F_Z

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
            rows.append([p(0.232, 0, 0.060), p(0.248, 0, 0.004), p(0.380, 0), p(0.512, 0), p(0.522, 0.02, 0.001),
                         p(0.525, 0.04, 0.006), p(0.578, 0.38, 0.003), p(0.630, 0.71, 0.002), p(out - 0.004, 1.0),
                         p(out, 1.0, 0.010), p(out, 1.0, 0.030)])

        def mats(i, j, rows=rows):
            end = rows[i][2].x < -1.45 and rows[i][2].z < 1.215      # the lower end is all plastic
            return 'Frame' if j >= 4 or end else 'Paint'
        geo.grid('rear_fender', rows, mats=mats, subdiv=2, crease_cols=(1, 3, 4, 5, 8, 9),
                 crease_rows=(0, N - 1), solidify=0.008)
        geo.box('reflector_case', -1.785, -1.745, s * 0.355, s * 0.575, 0.978, 1.030, 'Plastic')
        geo.box('reflector', -1.792, -1.781, s * 0.362, s * 0.568, 0.984, 1.024, 'LensRed', bevel=0.004,
                group='Glass')
        for y in (0.28, 0.51):          # screws of the end plate
            geo.cyl('screw', (-1.713, s * y, 1.150), (-1.728, s * y, 1.143), 0.006, 'Cast', steps=8)

    front_mudguards()


def front_mudguards():
    """Flat folded strips with a chamfered outer edge, a perforated bracket and clips."""
    line = geo.spline(FRONT_FENDER, 72)
    y0, y1 = FRONT_FENDER_Y
    n = len(line)

    def up_at(i):                       # normal of the line, pointing away from the wheel
        t = (line[min(i + 1, n - 1)] - line[max(i - 1, 0)]).normalized()
        up = Vector((t.y, -t.x))
        away = Vector((line[i].x - AXLE_F_X, line[i].y - AXLE_F_Z))
        return up if up.dot(away) > 0 else -up
    for s in (1, -1):
        with geo.part('FenderF' + ('L' if s > 0 else 'R')):
            def at(i, y, lift):
                p, up = line[i], up_at(i)
                slope = -0.030 * (y - y0) / (y1 - y0)
                q = Vector((p.x, p.y)) + up * (lift + slope + 0.014)
                return Vector((q.x, s * y, q.y))
            rows = []
            for i in range(n):
                # the front end is cut at an angle, the lower end gets a little narrower
                t = i / (n - 1)
                a, b = y0, y1 - 0.045 * max(t - 0.80, 0) / 0.20
                rows.append([at(i, a, -0.030), at(i, a, -0.004), at(i, a + 0.006, 0.0), at(i, a + 0.070, 0.0), at(i, a + 0.076, 0.004),
                             at(i, b - 0.080, 0.004), at(i, b - 0.074, 0.0), at(i, b - 0.034, 0.0), at(i, b, -0.014), at(i, b, -0.034)])
            o = geo.grid('front_fender', rows, 'Frame', solidify=0.006)
            o.data.set_sharp_from_angle(angle=math.radians(14))
            # perforated bracket
            i = 32
            pts = [at(i - 4, y1 - 0.105, 0.0075), at(i - 4, y1 - 0.030, 0.0075), at(i + 4, y1 - 0.030, 0.0075), at(i + 4, y1 - 0.105, 0.0075)]
            geo.plate('fender_bracket', pts, 0.006, 'Cast', bevel=0.002)
            for u in (0.2, 0.5, 0.8):
                for v in (0.2, 0.5, 0.8):
                    c = pts[0].lerp(pts[3], u).lerp(pts[1].lerp(pts[2], u), v)
                    nrm = (pts[1] - pts[0]).cross(pts[3] - pts[0]).normalized()
                    geo.cyl('bracket_hole', c - nrm * 0.0042, c + nrm * 0.0042, 0.0052, 'Grille', steps=12, bevel=0)
            for i in (19, 52):              # moulded clips
                pts = [at(i - 1, y1 - 0.075, 0.006), at(i - 1, y1 - 0.040, 0.006), at(i + 2, y1 - 0.040, 0.006), at(i + 2, y1 - 0.075, 0.006)]
                geo.plate('fender_clip', pts, 0.012, 'Trim', bevel=0.003)
            # embossed frame at the front end
            ring = [at(2, y0 + 0.035, 0.002), at(2, y1 - 0.050, 0.002), at(7, y1 - 0.050, 0.002), at(7, y0 + 0.035, 0.002), at(2, y0 + 0.035, 0.002)]
            geo.sweep('fender_emboss', ring, geo.rounded(0.005, 0.005, 0.0015, 1), 'Frame', side=(0, 0, 1))
            for i in (10, 24, 38, 50, 62):      # ribs across the underside
                geo.sweep('fender_rib', [at(i, y0 + 0.010, -0.014), at(i, (y0 + y1) / 2, -0.014), at(i, y1 - 0.020, -0.020)],
                          geo.rounded(0.010, 0.016, 0.003), 'Frame', side=(0, 0, 1) if i > 40 else (1, 0, 0))
            geo.sweep('fender_stay', [(0.90, s * 0.19, 0.760), (0.84, s * 0.34, 0.870), (0.80, s * 0.50, 0.935)],
                      geo.rounded(0.05, 0.022, 0.008), 'Frame', side=(1, 0, 0))
            geo.sweep('fender_stay', [(0.74, s * 0.18, 0.560), (0.62, s * 0.32, 0.600), (0.560, s * 0.50, 0.640)],
                      geo.rounded(0.04, 0.020, 0.008), 'Frame', side=(0, 0, 1))
