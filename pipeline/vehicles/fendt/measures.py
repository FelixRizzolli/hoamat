"""Fendt 211 F Vario (current generation). Metres. X forward, Y left, Z up, origin on the ground
halfway along and across the tractor.

Sizes from Fendt's data sheet for the 211 F Vario; shape points measured on photos of that model."""

# data sheet
LENGTH = 3.813
WIDTH = 1.367
HEIGHT = 2.470                  # comfort cab, without guidance receiver
WHEELBASE = 2.290
TRACK_F, TRACK_R = 1.064, 1.000
FRONT_TYRE = dict(width=0.280, radius=0.450, rim=0.508)     # 280/70 R20
REAR_TYRE = dict(width=0.340, radius=0.644, rim=0.711)      # 340/85 R28

AXLE_F_X, AXLE_R_X = 1.09, -1.20
AXLE_F_Z, AXLE_R_Z = 0.443, 0.637   # tyre radius less a little squash

# hood: stations from the cab to the nose.
# x, half width at the bottom, bottom z, half width at the widest, its z, top edge (y, z), centre z
HOOD = [
    (0.02, 0.250, 1.120, 0.285, 1.385, 0.215, 1.575, 1.612),
    (0.30, 0.255, 1.100, 0.300, 1.400, 0.225, 1.580, 1.618),
    (0.62, 0.262, 1.075, 0.318, 1.420, 0.238, 1.575, 1.618),
    (0.76, 0.266, 1.060, 0.324, 1.422, 0.244, 1.567, 1.611),
    (0.90, 0.270, 1.045, 0.328, 1.420, 0.250, 1.555, 1.600),
    (1.03, 0.272, 1.037, 0.327, 1.405, 0.251, 1.537, 1.584),
    (1.15, 0.272, 1.030, 0.322, 1.385, 0.250, 1.515, 1.565),
    (1.26, 0.269, 1.022, 0.313, 1.360, 0.246, 1.492, 1.542),
    (1.36, 0.265, 1.015, 0.300, 1.330, 0.240, 1.465, 1.515),
    (1.49, 0.245, 1.000, 0.272, 1.300, 0.225, 1.415, 1.465),
]
# lower edge of the dark panel that sweeps from the top of the hood down to the nose, (x, z)
SWOOSH = [(0.02, 1.640), (0.70, 1.600), (0.90, 1.530), (1.05, 1.450), (1.22, 1.345),
          (1.36, 1.215), (1.49, 1.085)]
NOSE_TIP_X = 1.585               # front-most point of the hood (top of the grille)
NOSE_BOTTOM_X = 1.485            # front of the grille at its lower edge

# cab: side view lines as (x, z), from the bottom up
A_PILLAR = [(-0.075, 0.775), (-0.068, 1.150), (-0.070, 1.600), (-0.105, 1.900), (-0.165, 2.100), (-0.205, 2.230)]
C_PILLAR = [(-1.440, 1.415), (-1.425, 1.500), (-1.400, 1.720), (-1.355, 2.010), (-1.310, 2.230)]
# lower edge of the door, on top of the rear mudguard, from the front to the back
DOOR_SILL = [(-0.075, 0.775), (-0.300, 0.775), (-0.425, 0.835), (-0.500, 0.975), (-0.610, 1.130),
             (-0.765, 1.285), (-0.930, 1.375), (-1.170, 1.428), (-1.440, 1.432)]
# half width of the cab side at a given height (the sides lean in above the waist)
CAB_Y = [(0.75, 0.470), (1.10, 0.500), (1.45, 0.515), (1.75, 0.508), (2.05, 0.492), (2.25, 0.472)]

# roof
ROOF_X = (-0.045, -1.650)
ROOF_HALF = 0.515
ROOF_Z = (2.232, 2.450)          # lower edge, crown

# mudguards, side view (x, z) from the front end to the back end
REAR_FLARE = [(-0.395, 0.690), (-0.440, 0.880), (-0.540, 1.090), (-0.720, 1.255), (-0.950, 1.335),
              (-1.180, 1.345), (-1.400, 1.305), (-1.580, 1.210), (-1.735, 1.020)]
REAR_GREEN = [(-0.385, 0.700), (-0.415, 0.860), (-0.495, 1.010), (-0.610, 1.155), (-0.765, 1.305),
              (-0.930, 1.395), (-1.170, 1.448), (-1.440, 1.450), (-1.590, 1.360), (-1.690, 1.170)]
REAR_FENDER_OUT = 0.700
FRONT_FENDER = [(1.215, 0.995), (1.080, 1.025), (0.900, 1.005), (0.750, 0.930), (0.640, 0.800),
                (0.575, 0.640), (0.548, 0.450)]
FRONT_FENDER_Y = (0.415, 0.685)

# lamps
NOSE_LAMP = (1.512, 0.160, 0.892)   # round lamps below the grille
ROOF_LAMP_Y = (0.300, 0.425)        # two in each corner of the roof
