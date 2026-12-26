"""Measurements of the 1976 Golf GTI in metres. x forward, y left, z up, origin on the ground at mid length.

Factory figures (Volkswagen Newsroom, checked against auto motor und sport): length 3.725, width 1.630, height 1.395, wheelbase 2.400, track 1.405 / 1.372, tyres 175/70 R13.
All other values were fitted to photos (cameras and 3D points solved together).
"""

LENGTH, WIDTH, HEIGHT = 3.725, 1.630, 1.395
WHEELBASE = 2.400
TRACK_FRONT, TRACK_REAR = 1.405, 1.372

FRONT_AXLE = 1.136
REAR_AXLE = FRONT_AXLE - WHEELBASE

TYRE_RADIUS = 0.2876   # 175/70 R13: 13 in rim + 2 x 70 % of 175 mm
TYRE_WIDTH = 0.175
RIM_RADIUS = 0.1778    # outer lip of a 13 in rim
AXLE_HEIGHT = TYRE_RADIUS
