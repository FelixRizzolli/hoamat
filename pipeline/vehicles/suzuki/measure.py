"""Suzuki Samurai 1.3 JX hardtop (JA51, SJ413 wide track), 1987. All sizes in millimetres.

Design frame: xa behind the front axle, y left of the middle, z above the ground.
Read off seven photos of one car whose cameras were fitted together (measurements.md).
"""
LENGTH, WIDTH, HEIGHT = 3430, 1530, 1665
WHEELBASE, TRACK_FRONT, TRACK_REAR = 2030, 1300, 1310
TYRE_WIDTH, TYRE_ASPECT, RIM_INCH = 205, 70, 15                       # 205/70 R15
TYRE_RADIUS = RIM_INCH * 25.4 / 2 + TYRE_WIDTH * TYRE_ASPECT / 100    # 334
AXLE_Z = 334.0
NOSE_X = -565                                                         # front of the bumper
TAIL_X = NOSE_X + LENGTH                                              # back of the spare tyre; the photos give 39 mm less
MID = (NOSE_X + TAIL_X) / 2                                           # xa at half length
SPARE = (2762, -136, 976)                                             # middle of the spare tyre, carrier 39 mm longer than in the photos
