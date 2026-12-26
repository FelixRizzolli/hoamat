"""Fendt 211 F Vario (current generation). Metres. X forward, Y left, Z up, origin on the ground
halfway along and across the tractor.

Sizes from Fendt's data sheet for the 211 F Vario; shape points measured on photos of that model."""

# data sheet
LENGTH = 3.813
WIDTH = 1.367
HEIGHT = 2.470                  # comfort cab, without guidance receiver
WHEELBASE = 2.290
TRACK_F, TRACK_R = 1.064, 1.000
# nominal tyre diameters over the lugs: 508 + 2 x 0.70 x 280 = 900 mm, 711 + 2 x 0.85 x 340 = 1289 mm
FRONT_TYRE = dict(width=0.280, radius=0.450, rim=0.508)     # 280/70 R20
REAR_TYRE = dict(width=0.340, radius=0.6445, rim=0.711)     # 340/85 R28

AXLE_F_X, AXLE_R_X = 1.09, -1.20
AXLE_F_Z, AXLE_R_Z = FRONT_TYRE['radius'], REAR_TYRE['radius']      # the lugs touch the ground
# The data sheet does not say what the length includes. On Fendt's side picture, scaled by the wheelbase,
# it is the distance from the tips of the front linkage to the back of the rear tyre.
FRONT_TIP_X = AXLE_R_X - REAR_TYRE['radius'] + LENGTH

# bonnet side view: tables of (x, value)
HOOD_X = (0.035, 0.30, 0.55, 0.78, 0.92, 0.985, 1.000, 1.022, 1.09, 1.18, 1.27)   # cage stations
HOOD_BOTTOM_Z = [(0.0, 1.120), (0.30, 1.098), (0.62, 1.045), (0.90, 0.995), (1.15, 0.985), (1.40, 0.980)]
HOOD_BOTTOM_W = [(0.0, 0.262), (0.90, 0.285), (1.15, 0.278), (1.40, 0.245)]
HOOD_WIDE_W = [(0.0, 0.285), (0.30, 0.302), (0.62, 0.320), (0.90, 0.328), (1.15, 0.318), (1.30, 0.300)]
HOOD_TOP_W = [(0.0, 0.228), (0.62, 0.244), (0.90, 0.254), (1.15, 0.258), (1.30, 0.254)]
HOOD_TOP_Z = [(0.0, 1.568), (0.30, 1.574), (0.62, 1.568), (0.90, 1.546), (1.15, 1.500), (1.30, 1.452)]
CROWN = 0.026                    # height of the centre line above the top edges
# edge along the side below the decal, then the shoulder of the front panel
CREASE = [(0.0, 1.407), (0.475, 1.368), (0.83, 1.335), (1.05, 1.300), (1.28, 1.155), (1.36, 1.050), (1.40, 1.040)]
# lower edge of the dark panel: down from the top, then along the shoulder to the nose
SWOOSH = [(0.0, 1.62), (0.975, 1.600), (0.990, 1.500), (1.018, 1.410), (1.06, 1.378), (1.26, 1.275),
          (1.33, 1.170), (1.40, 1.065)]
PANEL_START_X = 0.990            # the dark panel begins here
SEAM = [(0.780, 1.550), (0.800, 1.450), (0.835, 1.328), (0.870, 1.160), (0.905, 1.000)]     # between the two bonnet parts

# nose: the mask. Corner line where it meets the bonnet sides, then the centre line, (z, value)
NOSE_HALF = [(0.975, 0.245), (1.05, 0.248), (1.20, 0.262), (1.30, 0.266), (1.40, 0.256)]
NOSE_CORNER_X = [(0.975, 1.350), (1.05, 1.360), (1.20, 1.385), (1.40, 1.405)]
NOSE_CENTRE_X = [(0.975, 1.462), (0.988, 1.492), (1.022, 1.494), (1.036, 1.476), (1.050, 1.462),
                 (1.20, 1.500), (1.29, 1.520), (1.40, 1.540)]
NOSE_TOP_Z = 1.385

# cab: side view lines as (x, z), from the bottom up
A_PILLAR = [(-0.075, 0.775), (-0.068, 1.150), (-0.070, 1.600), (-0.105, 1.900), (-0.165, 2.100), (-0.205, 2.230)]
C_PILLAR = [(-1.440, 1.415), (-1.425, 1.500), (-1.400, 1.720), (-1.355, 2.010), (-1.310, 2.230)]
# lower edge of the door, on top of the rear mudguard, from the front to the back
DOOR_SILL = [(-0.075, 0.775), (-0.300, 0.775), (-0.425, 0.835), (-0.500, 0.975), (-0.610, 1.130),
             (-0.765, 1.285), (-0.930, 1.375), (-1.170, 1.428), (-1.440, 1.432)]
# half width of the cab side at a given height (the sides lean in above the waist)
CAB_Y = [(0.75, 0.470), (1.10, 0.500), (1.45, 0.515), (1.75, 0.508), (2.05, 0.492), (2.25, 0.472)]

# roof
ROOF_X = (-0.090, -1.590)
ROOF_HALF = 0.515
ROOF_TOP = HEIGHT + 0.005        # the smoothed crown ends up exactly at HEIGHT

# mudguards, side view (x, z) from the front end to the back end
REAR_FLARE = [(-0.395, 0.690), (-0.440, 0.880), (-0.540, 1.090), (-0.720, 1.255), (-0.950, 1.335),
              (-1.180, 1.345), (-1.400, 1.305), (-1.580, 1.210), (-1.703, 1.090), (-1.758, 1.000)]
REAR_GREEN = [(-0.385, 0.700), (-0.415, 0.860), (-0.495, 1.010), (-0.610, 1.155), (-0.765, 1.305),
              (-0.930, 1.395), (-1.170, 1.448), (-1.440, 1.448), (-1.590, 1.365), (-1.703, 1.200),
              (-1.758, 1.030)]
REAR_FENDER_OUT = WIDTH / 2       # the mudguards are the widest part without the mirrors
FRONT_FENDER = [(1.085, 1.004), (0.980, 1.008), (0.880, 0.994), (0.775, 0.945), (0.670, 0.858), (0.585, 0.745),
                (0.535, 0.625), (0.514, 0.500), (0.518, 0.400), (0.540, 0.330)]
FRONT_FENDER_Y = (0.415, 0.678)

# lamps
NOSE_LAMP = (1.500, 0.160, 0.892)   # round lamps below the grille
ROOF_LAMPS = ((0.255, 0.035), (0.362, 0.046))   # y, radius: two in each front corner
