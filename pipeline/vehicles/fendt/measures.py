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

# bonnet side view: tables of (x, value)
HOOD_X = (0.035, 0.30, 0.55, 0.735, 0.752, 0.770, 0.86, 0.96, 1.07, 1.18, 1.28)   # cage stations
HOOD_BOTTOM_Z = [(0.0, 1.120), (0.30, 1.080), (0.62, 1.035), (0.90, 0.992), (1.15, 0.978), (1.40, 0.975)]
HOOD_BOTTOM_W = [(0.0, 0.250), (0.90, 0.268), (1.15, 0.268), (1.40, 0.245)]
HOOD_WIDE_W = [(0.0, 0.285), (0.30, 0.302), (0.62, 0.320), (0.90, 0.330), (1.15, 0.322), (1.30, 0.300)]
HOOD_TOP_W = [(0.0, 0.228), (0.62, 0.244), (0.90, 0.254), (1.15, 0.255), (1.30, 0.248)]
HOOD_TOP_Z = [(0.0, 1.578), (0.30, 1.582), (0.62, 1.576), (0.90, 1.553), (1.15, 1.510), (1.30, 1.472)]
CROWN = 0.030                    # height of the centre line above the top edges
# sharp crease along the side below the decal
CREASE = [(0.0, 1.372), (0.50, 1.318), (1.05, 1.228), (1.30, 1.150), (1.40, 1.130)]
# lower edge of the dark panel that sweeps from the top down to the nose
SWOOSH = [(0.0, 1.62), (0.70, 1.580), (0.80, 1.500), (0.88, 1.405), (0.97, 1.330), (1.14, 1.268),
          (1.26, 1.165), (1.34, 1.072), (1.40, 1.055)]
PANEL_START_X = 0.752            # the dark panel begins here

# nose: the mask. Corner line where it meets the bonnet sides, then the centre line, (z, value)
NOSE_HALF = [(0.975, 0.245), (1.05, 0.248), (1.20, 0.264), (1.30, 0.268), (1.40, 0.250)]
NOSE_CORNER_X = [(0.975, 1.335), (1.05, 1.345), (1.20, 1.368), (1.40, 1.402)]
NOSE_CENTRE_X = [(0.975, 1.475), (0.995, 1.512), (1.035, 1.512), (1.048, 1.484), (1.060, 1.468),
                 (1.20, 1.496), (1.29, 1.488), (1.40, 1.500)]
NOSE_TOP_Z = 1.400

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
              (-1.180, 1.345), (-1.400, 1.305), (-1.580, 1.210), (-1.690, 1.085), (-1.735, 0.995)]
REAR_GREEN = [(-0.385, 0.700), (-0.415, 0.860), (-0.495, 1.010), (-0.610, 1.155), (-0.765, 1.305),
              (-0.930, 1.395), (-1.170, 1.448), (-1.440, 1.448), (-1.590, 1.365), (-1.690, 1.200),
              (-1.735, 1.025)]
REAR_FENDER_OUT = 0.700
FRONT_FENDER = [(1.215, 0.995), (1.080, 1.025), (0.900, 1.005), (0.750, 0.930), (0.640, 0.800),
                (0.575, 0.640), (0.548, 0.450)]
FRONT_FENDER_Y = (0.415, 0.685)

# lamps
NOSE_LAMP = (1.512, 0.160, 0.892)   # round lamps below the grille
ROOF_LAMPS = ((0.255, 0.035), (0.362, 0.046))   # y, radius: two in each front corner
