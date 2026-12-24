"""Engine, gearbox, axles, tank and steps: cast and welded parts with bevelled edges."""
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
        for i in range(4):
            x = 0.28 + 0.15 * i
            geo.cyl('runner', (x, s * 0.13, 0.93), (x + 0.02, s * 0.20, 0.84), 0.032, 'Frame', steps=16)
        geo.cyl('rail', (0.20, s * 0.185, 0.84), (0.82, s * 0.185, 0.86), 0.040, 'Frame')
        geo.cyl('filter', (0.42, s * 0.200, 0.60), (0.42, s * 0.200, 0.80), 0.050, 'Plastic')
        geo.cyl('pipe', (0.12, s * 0.20, 0.70), (1.02, s * 0.20, 0.99), 0.026, 'Plastic', steps=16)
        geo.cyl('hose', (0.55, s * 0.17, 0.62), (1.00, s * 0.19, 0.90), 0.030, 'Rubber', steps=16)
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
    front_bumper()
    tanks_and_steps()


def front_bumper():
    """Carrier of the front linkage (the linkage itself comes with the details)."""
    geo.prism('linkage_carrier', [(1.45, 0.42), (1.66, 0.45), (1.64, 0.66), (1.50, 0.80), (1.40, 0.62)],
              -0.12, 0.12, bevel=0.025)
    for s in (1, -1):
        geo.box('lift_cheek', 1.46, 1.68, s * 0.14, s * 0.18, 0.44, 0.72, 'Frame', bevel=0.015)
    geo.box('pto_cover', 1.64, 1.70, -0.07, 0.07, 0.50, 0.66, 'Frame', bevel=0.02)


def tank_side(name, s, mat):
    """Tall moulded tank between engine and cab, with its ribs."""
    geo.prism(name, [(-0.015, 0.385), (0.170, 0.385), (0.170, 1.035), (0.130, 1.125), (0.020, 1.135),
                     (-0.015, 1.080)], s * 0.215, s * 0.500, mat, bevel=0.035)
    for z in (0.56, 0.72, 0.88):
        geo.box('rib', 0.000, 0.155, s * 0.490, s * 0.512, z, z + 0.035, mat, bevel=0.009)


def tanks_and_steps():
    for s in (1, -1):
        tank_side('tank', s, 'Plastic')
        geo.cyl('filler', (0.07, s * 0.40, 1.12), (0.07, s * 0.40, 1.17), 0.048, 'Plastic')
        # box under the door and the two steps
        geo.prism('underbox', [(-0.420, 0.430), (-0.020, 0.400), (-0.020, 0.730), (-0.420, 0.730)],
                  s * 0.200, s * 0.455, 'Plastic', bevel=0.04)
        for z, y1 in ((0.565, 0.580), (0.375, 0.610)):
            geo.box('tread', -0.420, -0.095, s * 0.455, s * y1, z, z + 0.030, 'Frame', bevel=0.008)
            for k in range(6):
                x = -0.40 + 0.055 * k
                geo.box('tooth', x, x + 0.025, s * 0.465, s * (y1 - 0.01), z + 0.028, z + 0.040, 'Chrome',
                        bevel=0.003)
        for x in (-0.425, -0.095):
            geo.box('step_side', x, x + 0.016, s * 0.45, s * 0.57, 0.375, 0.715, 'Plastic', bevel=0.004)
