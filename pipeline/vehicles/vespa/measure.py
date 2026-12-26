"""Sizes of the Vespa PX 125 E (1983) in millimetres.

Working frame of all scripts: x forward from the front axle, y left, z up. The photos show the scooter resting on its tyres,
so the hubs lie at z = 209; the finished model stands on round tyres and is lifted by LIFT.
"""
WHEELBASE = 1235
LENGTH, WIDTH, HEIGHT = 1760, 695, 1110
AXLE_Z = 209
TYRE_RADIUS = 215.0
TYRE_WIDTH = 94.0
LIFT = TYRE_RADIUS - AXLE_Z
MID = -665.0                      # middle of the length in the working frame
AXIS_X, AXIS_Z, RAKE = -331.0, 900.0, 25.6      # a point on the steering axis and its angle, from the turned handlebars in five photos


def axis(z):
    """x of the steering axis at a height."""
    import math
    return AXIS_X + (AXIS_Z - z) * math.tan(math.radians(RAKE))
