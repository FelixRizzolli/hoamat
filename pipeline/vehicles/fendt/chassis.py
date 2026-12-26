"""Engine block, gearbox and axles: cast parts with bevelled edges. The attached parts are in details.py."""
from mathutils import Vector
import geo
from measures import AXLE_F_X, AXLE_R_X, AXLE_F_Z, AXLE_R_Z


def build():
    # gearbox and rear final drives
    geo.prism('gearbox', [(-1.42, 0.46), (-1.05, 0.38), (-0.55, 0.38), (-0.25, 0.44), (0.12, 0.46),
                          (0.12, 0.76), (-0.40, 0.80), (-1.38, 0.82)], -0.205, 0.205, bevel=0.035)
    geo.cyl('rear_axle', (AXLE_R_X, -0.36, AXLE_R_Z), (AXLE_R_X, 0.36, AXLE_R_Z), 0.125, bevel=0.02)
    for s in (1, -1):
        geo.cyl('drive', (AXLE_R_X, s * 0.19, AXLE_R_Z), (AXLE_R_X, s * 0.29, AXLE_R_Z), 0.215, bevel=0.03)
        geo.cyl('drive_flange', (AXLE_R_X, s * 0.34, AXLE_R_Z), (AXLE_R_X, s * 0.385, AXLE_R_Z), 0.165)
    geo.prism('rear_housing', [(-1.56, 0.50), (-1.38, 0.44), (-1.38, 0.86), (-1.50, 0.88), (-1.56, 0.78)],
              -0.15, 0.15, bevel=0.025)
    # engine: block, head, sump and the parts on its sides
    geo.box('block', 0.14, 0.86, -0.15, 0.15, 0.55, 0.93, bevel=0.03)
    geo.box('head', 0.20, 0.82, -0.12, 0.12, 0.92, 1.05, bevel=0.025)
    geo.prism('sump', [(0.18, 0.56), (0.30, 0.42), (0.78, 0.45), (0.84, 0.56)], -0.12, 0.12, bevel=0.025)
    geo.box('engine_cover', 0.08, 0.95, -0.19, 0.19, 1.04, 1.13, 'Plastic', bevel=0.03)
    geo.box('radiator', 1.00, 1.13, -0.225, 0.225, 0.72, 1.06, 'Plastic', bevel=0.02)
    for s in (1, -1):
        geo.box('side_casting', 0.55, 0.95, s * 0.14, s * 0.18, 0.56, 0.74, bevel=0.015)
        geo.cyl('pulley', (0.90, s * 0.05, 0.68), (0.97, s * 0.05, 0.68), 0.085, 'Frame')
    # front axle carrier, axle and the steering pivots
    geo.prism('front_frame', [(0.80, 0.54), (1.45, 0.60), (1.50, 0.86), (1.02, 0.90), (0.80, 0.72)],
              -0.16, 0.16, bevel=0.03)
    geo.cyl('front_axle', (AXLE_F_X, -0.34, AXLE_F_Z), (AXLE_F_X, 0.34, AXLE_F_Z), 0.072, bevel=0.015)
    geo.cyl('front_diff', (AXLE_F_X - 0.13, 0, AXLE_F_Z), (AXLE_F_X + 0.13, 0, AXLE_F_Z), 0.135, bevel=0.04)
    geo.prism('axle_pivot', [(0.95, 0.46), (1.23, 0.46), (1.18, 0.62), (1.00, 0.62)], -0.11, 0.11, bevel=0.025)
    for s in (1, -1):
        geo.cyl('kingpin', (AXLE_F_X, s * 0.335, AXLE_F_Z - 0.12), (AXLE_F_X, s * 0.335, AXLE_F_Z + 0.12),
                0.068, bevel=0.02)
        geo.cyl('hub_carrier', (AXLE_F_X, s * 0.33, AXLE_F_Z), (AXLE_F_X, s * 0.43, AXLE_F_Z), 0.105, bevel=0.02)
    geo.cyl('shaft', (-0.20, 0.03, 0.44), (AXLE_F_X - 0.1, 0, AXLE_F_Z), 0.033, steps=16)
