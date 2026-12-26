"""Sizes in millimetres. Level body frame: x forward from the middle between the axles, y left, z up from the ground."""
WHEELBASE, TRACK = 1500.0, 1130.0
FRONT, REAR = 1510.0, -1320.0            # platform: 2830 long
HALF = 675.0                             # platform: 1350 wide
MID = 100.0                              # middle of the whole vehicle with its tube guards
R_TYRE, W_TYRE = 288.0, 165.0            # 165-12 cross-country, rim 3.50 x 12
RAIL_Z = (714.0, 782.0)                  # side and front rail
TAIL_Z = (714.0, 814.0)                  # rear rail
DECK = 760.0                             # platform sheet, ribs stand 7 higher
AXLE_Z = 362.0                           # half axles; the hub gears drop to the wheel centre
WS_TOP, WS_BOT = (1047.0, 1640.0), (1149.0, 1204.0)      # windscreen frame, outer face (x, z)
FACE_LOW, FACE_TOP, HOOD_TOP = (1472.0, 772.0), (1451.0, 947.0), (1160.0, 1213.0)
