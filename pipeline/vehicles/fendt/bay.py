"""What the open bonnet shows: engine top, radiator pack with fan, air filter, tanks, hoses, firewall. Stays inside the bonnet."""
import math
from mathutils import Vector
import geo
from measures import HOOD_X
import hood


def clamp(p, d, r):
    p, d = Vector(p), Vector(d).normalized()
    geo.lathe('hose_clamp', [(-0.006, r), (-0.006, r + 0.0025), (0.006, r + 0.0025), (0.006, r), (-0.006, r)], p, d, 'Chrome', steps=24)
    side = d.orthogonal().normalized()
    geo.cyl('clamp_screw', p + side * (r + 0.004) - d.cross(side) * 0.008, p + side * (r + 0.004) + d.cross(side) * 0.008, 0.0035, 'Chrome', steps=6, bevel=0)


def duct(points, r, mat, sleeves=(), steps=20, sleeve_mat='Stripe'):
    """Large pipe with rubber sleeves and hose clamps at the given fractions."""
    geo.tube('duct', points, r, mat, n=36, steps=steps)
    path = geo.spline(points, 61)
    for f in sleeves:
        i = min(max(int(f * 60), 2), 58)
        geo.tube('sleeve', [path[i - 2], path[i], path[i + 2]], r + 0.003, sleeve_mat, n=4, steps=steps)
        for k in (i - 2, i + 2):
            clamp(path[k].lerp(path[i], 0.25), path[min(k + 1, 60)] - path[max(k - 1, 0)], r + 0.003)


def build():
    engine_top()
    pack()
    front()
    rear()


def engine_top():
    geo.box('rocker', 0.215, 0.755, -0.098, 0.098, 1.120, 1.186, 'Frame', bevel=0.016)
    geo.box('rocker_flange', 0.200, 0.770, -0.112, 0.112, 1.124, 1.138, 'Frame', bevel=0.003)
    for k in range(9):
        x = 0.255 + 0.058 * k
        geo.box('rocker_rib', x, x + 0.008, -0.080, 0.080, 1.182, 1.193, 'Frame', bevel=0.002)
    for x in (0.215, 0.350, 0.485, 0.620, 0.755):
        for s in (1, -1):
            geo.cyl('rocker_bolt', (x, s * 0.105, 1.134), (x, s * 0.105, 1.146), 0.009, 'Alu', steps=6, bevel=0.001)
    geo.cyl('oil_cap', (0.700, 0.040, 1.186), (0.700, 0.040, 1.218), 0.030, 'Trim', steps=24)
    geo.box('oil_cap_grip', 0.676, 0.724, 0.034, 0.046, 1.214, 1.230, 'Plate', bevel=0.003)
    # rail, injectors and their lines on the left
    geo.cyl('rail', (0.230, 0.135, 1.165), (0.720, 0.135, 1.165), 0.015, 'Alu', steps=18)
    for k in range(3):
        x = 0.300 + 0.165 * k
        geo.cyl('injector', (x, 0.045, 1.180), (x, 0.045, 1.236), 0.013, 'Alu', steps=14, bevel=0.002)
        geo.box('injector_plug', x - 0.013, x + 0.013, 0.032, 0.058, 1.232, 1.250, 'Trim', bevel=0.004)
        geo.tube('injector_line', [(x + 0.030, 0.135, 1.178), (x + 0.032, 0.125, 1.225), (x + 0.018, 0.085, 1.238), (x, 0.056, 1.215)], 0.0045, 'Alu', steps=8)
        geo.tube('injector_wire', [(x, 0.040, 1.250), (x + 0.02, 0.010, 1.268), (x + 0.07, -0.008, 1.255)], 0.005, 'Rubber', steps=8)
    geo.tube('loom', [(0.170, -0.010, 1.270), (0.330, -0.010, 1.256), (0.560, -0.006, 1.254), (0.800, 0.010, 1.262), (0.900, 0.070, 1.320)], 0.010, 'Rubber', steps=10)
    # exhaust after-treatment along the right, wrapped canister with clamps
    a, b = Vector((0.150, -0.135, 1.318)), Vector((0.690, -0.135, 1.318))
    geo.lathe('catalyst', [(0.0, 0.0), (0.0, 0.034), (0.030, 0.070), (0.290, 0.070), (0.295, 0.076), (0.312, 0.076), (0.317, 0.070), (0.510, 0.070), (0.540, 0.036), (0.540, 0.0)],
              a, (1, 0, 0), 'Alu', steps=36)
    for x in (0.215, 0.410, 0.630):
        geo.lathe('catalyst_band', [(-0.010, 0.070), (-0.010, 0.0735), (0.010, 0.0735), (0.010, 0.070), (-0.010, 0.070)], (x, -0.135, 1.318), (1, 0, 0), 'Trim', steps=36)
        geo.box('catalyst_foot', x - 0.012, x + 0.012, -0.150, -0.096, 1.150, 1.256, 'Frame', bevel=0.004)
    for x in (0.330, 0.560):
        geo.cyl('sensor', (x, -0.112, 1.380), (x, -0.095, 1.416), 0.010, 'Alu', steps=6, bevel=0.001)
        geo.tube('sensor_wire', [(x, -0.095, 1.414), (x - 0.02, -0.070, 1.430), (x - 0.06, -0.030, 1.390), (x - 0.07, -0.015, 1.280)], 0.004, 'Rubber', steps=8)
    geo.tube('down_pipe', [b, (0.750, -0.140, 1.310), (0.790, -0.165, 1.240), (0.780, -0.185, 1.120), (0.700, -0.195, 1.000)], 0.034, 'Frame', steps=18)
    # intake manifold with cooler on the left
    geo.cyl('manifold', (0.230, 0.178, 1.105), (0.740, 0.178, 1.105), 0.032, 'Cast', steps=20)
    geo.lathe('egr', [(0.0, 0.0), (0.0, 0.024), (0.018, 0.037), (0.330, 0.037), (0.350, 0.024), (0.350, 0.0)], (0.300, 0.168, 1.235), (1, 0, 0), 'Alu', steps=24)
    for x in (0.340, 0.620):
        geo.box('egr_foot', x - 0.010, x + 0.010, 0.150, 0.186, 1.125, 1.205, 'Frame', bevel=0.003)


def pack():
    """Water and charge air cooler in an aluminium frame, shroud and fan behind it."""
    z0, z1 = 1.040, 1.400
    geo.box('core', 1.000, 1.050, -0.200, 0.200, z0, z1, 'Grille', bevel=0.002)
    geo.box('core_front', 1.070, 1.112, -0.188, 0.188, z0, z1 - 0.012, 'Grille', bevel=0.002)
    for k in range(21):
        z = z0 + 0.012 + 0.0168 * k
        geo.box('core_fin', 1.110, 1.116, -0.186, 0.186, z, z + 0.006, 'Alu', bevel=0)
    for s in (1, -1):
        geo.box('core_tank', 1.062, 1.122, s * 0.184, s * 0.216, z0, z1 - 0.004, 'Alu', bevel=0.008)
        for k in range(7):
            geo.box('tank_rib', 1.066, 1.118, s * 0.214, s * 0.219, z0 + 0.030 + 0.048 * k, z0 + 0.036 + 0.048 * k, 'Alu', bevel=0.001)
        geo.box('core_side', 0.994, 1.056, s * 0.198, s * 0.222, z0, z1, 'Trim', bevel=0.005)
        for z in (1.12, 1.25, 1.36):
            geo.cyl('core_bolt', (1.028, s * 0.220, z), (1.028, s * 0.229, z), 0.010, 'Alu', steps=6, bevel=0.001)
    geo.box('core_top', 0.992, 1.124, -0.218, 0.218, z1 - 0.004, z1 + 0.012, 'Trim', bevel=0.005)
    geo.cyl('radiator_cap', (1.022, -0.120, z1 + 0.010), (1.022, -0.120, z1 + 0.032), 0.024, 'Trim', steps=20)
    # shroud: square frame that narrows to the fan ring
    c, ring = Vector((0.0, 0.0, 1.190)), []
    n = 48
    for x, square, r in ((0.994, 1.0, 0), (0.968, 0.85, 0.172), (0.950, 0.0, 0.176), (0.905, 0.0, 0.176), (0.905, 0.0, 0.170), (0.954, 0.0, 0.170), (0.973, 0.85, 0.166), (0.994, 1.0, -0.006)):
        row = []
        for k in range(n):
            an = 2 * math.pi * k / n
            y, z = math.cos(an), math.sin(an)
            m = max(abs(y) / (0.200 + min(r, 0)), abs(z) / (0.188 + min(r, 0)))
            q = Vector((y / m, z / m)) * square + Vector((y, z)) * max(r, 0) * (1 - square)
            row.append(Vector((x, q.x, c.z + q.y)))
        ring.append(row)
    verts = [p for r in ring for p in r]
    m = len(ring)
    faces = [(i * n + k, i * n + (k + 1) % n, ((i + 1) % m) * n + (k + 1) % n, ((i + 1) % m) * n + k) for i in range(m) for k in range(n)]
    geo.obj('shroud', verts, faces, 'Plastic')
    # fan with eight twisted blades, coupling and belt
    for k in range(8):
        an = 2 * math.pi * k / 8
        rows = []
        for r, tw, w in ((0.040, 0.95, 0.050), (0.090, 0.75, 0.066), (0.160, 0.55, 0.074)):
            e, f = Vector((0, math.cos(an), math.sin(an))), Vector((0, -math.sin(an), math.cos(an)))
            d = f * math.cos(tw) + Vector((1, 0, 0)) * math.sin(tw)
            rows.append([c + Vector((0.930, 0, 0)) + e * r + d * w * u for u in (-0.5, 0.0, 0.5)])
        geo.grid('fan_blade', rows, 'Trim', solidify=0.004)
    geo.lathe('fan_hub', [(0.0, 0.0), (0.0, 0.052), (0.022, 0.056), (0.050, 0.050), (0.062, 0.030), (0.062, 0.0)], c + Vector((0.890, 0, 0)), (1, 0, 0), 'Cast', steps=32)
    geo.cyl('fan_shaft', c + Vector((0.800, 0, 0)), c + Vector((0.892, 0, 0)), 0.026, 'Frame', steps=20)
    geo.cyl('fan_pulley', c + Vector((0.848, 0, 0)), c + Vector((0.876, 0, 0)), 0.060, 'Cast', steps=32)
    geo.prism('fan_carrier', [(0.780, 1.080), (0.840, 1.080), (0.840, 1.230), (0.780, 1.200)], -0.045, 0.045, 'Frame', bevel=0.010)
    belt = [(0.862, 0.060, 1.190), (0.862, 0.040, 1.236), (0.862, 0.0, 1.252), (0.862, -0.040, 1.236), (0.862, -0.062, 1.190),
            (0.862, -0.075, 1.000), (0.862, -0.085, 0.800), (0.862, 0.0, 0.740), (0.862, 0.085, 0.800), (0.862, 0.075, 1.000), (0.862, 0.060, 1.190)]
    geo.sweep('belt', geo.spline(belt, 41), geo.rounded(0.020, 0.006, 0.002, 1), 'Rubber', side=(1, 0, 0))
    # charge air duct (grey, red sleeves), water hoses, aluminium air conditioning lines
    duct([(0.560, 0.176, 1.115), (0.660, 0.196, 1.180), (0.760, 0.198, 1.290), (0.880, 0.196, 1.352), (0.985, 0.196, 1.362), (1.075, 0.196, 1.340)], 0.029, 'Cast', (0.22, 0.80))
    duct([(0.640, -0.185, 1.050), (0.760, -0.205, 1.110), (0.860, -0.205, 1.200), (0.960, -0.205, 1.240), (1.075, -0.198, 1.230)], 0.025, 'Cast', (0.25, 0.78))
    duct([(0.770, 0.060, 1.110), (0.810, 0.085, 1.250), (0.880, 0.100, 1.370), (0.960, 0.100, 1.405), (1.025, 0.085, 1.385)], 0.021, 'Rubber', (0.10, 0.90), 16, 'Rubber')
    for k in range(2):
        d = 0.018 * k
        geo.tube('ac_line', [(0.180, 0.205 - d, 1.330), (0.420, 0.214 - d, 1.345), (0.700, 0.218 - d, 1.392 + d * 0.5), (0.940, 0.210 - d, 1.418), (1.060, 0.150 - d, 1.422), (1.128, 0.120 - d, 1.390)],
                 0.0065, 'Alu', n=36, steps=10)


def front():
    """Ahead of the coolers: base plate, tanks and the air filter with its duct to the engine."""
    geo.box('base', 1.130, 1.400, -0.205, 0.205, 0.994, 1.004, 'Frame', bevel=0.003)
    # AdBlue tank on the right, blue cap
    outl = []
    for z, k in ((1.004, 0.92), (1.020, 1.0), (1.190, 1.0), (1.225, 0.86)):
        outl.append([Vector((1.262 + a * k, -0.112 + b * k, z)) for a, b in geo.rounded(0.200, 0.180, 0.028, 4)])
    geo.loft('adblue', outl, 'Plastic')
    for z in (1.060, 1.110, 1.160):
        geo.sweep('adblue_rib', [(1.262 + a, -0.112 + b, z) for a, b in geo.rounded(0.202, 0.182, 0.029, 4)] + [(1.262 + 0.101, -0.112 + 0.062, z)], geo.rounded(0.004, 0.008, 0.001, 1), 'Plastic', side=(0, 0, 1))
    geo.cyl('adblue_neck', (1.215, -0.150, 1.215), (1.215, -0.150, 1.240), 0.026, 'Plastic', steps=20)
    geo.cyl('adblue_cap', (1.215, -0.150, 1.238), (1.215, -0.150, 1.262), 0.031, 'CapBlue', steps=24)
    # coolant reservoir on the left
    outl = []
    for z, k in ((1.004, 0.90), (1.018, 1.0), (1.165, 1.0), (1.205, 0.80)):
        outl.append([Vector((1.245 + a * k, 0.118 + b * k, z)) for a, b in geo.rounded(0.165, 0.150, 0.034, 4)])
    geo.loft('reservoir', outl, 'White')
    geo.cyl('reservoir_cap', (1.225, 0.135, 1.200), (1.225, 0.135, 1.236), 0.027, 'Trim', steps=20)
    geo.tube('reservoir_hose', [(1.200, 0.100, 1.195), (1.150, 0.060, 1.260), (1.128, -0.030, 1.390), (1.090, -0.100, 1.428), (1.030, -0.118, 1.420)], 0.009, 'Rubber', steps=10)
    geo.cyl('horn', (1.392, -0.030, 1.060), (1.418, -0.030, 1.060), 0.038, 'Trim', steps=28)
    geo.box('horn_foot', 1.370, 1.394, -0.040, -0.020, 1.000, 1.066, 'Alu', bevel=0.002)
    # air filter across the front, held by two bands
    a = Vector((1.245, -0.170, 1.322))
    geo.lathe('air_filter', [(0.0, 0.0), (0.0, 0.052), (0.008, 0.060), (0.060, 0.060), (0.064, 0.066), (0.074, 0.066), (0.078, 0.058), (0.285, 0.058), (0.300, 0.044), (0.300, 0.0)],
              a, (0, 1, 0), 'Trim', steps=40)
    for y in (-0.050, 0.080):
        geo.lathe('filter_band', [(-0.009, 0.058), (-0.009, 0.061), (0.009, 0.061), (0.009, 0.058), (-0.009, 0.058)], (1.245, y, 1.322), (0, 1, 0), 'Alu', steps=40)
        geo.box('filter_foot', 1.128, 1.200, y - 0.010, y + 0.010, 1.270, 1.282, 'Frame', bevel=0.003)
    for k in range(4):
        an = math.pi * (0.25 + k / 2)
        p = Vector((1.245 + 0.064 * math.cos(an), -0.104, 1.322 + 0.064 * math.sin(an)))
        geo.box('filter_clip', p.x - 0.006, p.x + 0.006, -0.120, -0.086, p.z - 0.005, p.z + 0.005, 'Alu', bevel=0.001)
    duct([(1.245, 0.125, 1.322), (1.235, 0.165, 1.350), (1.165, 0.170, 1.440), (1.060, 0.140, 1.462), (0.850, 0.080, 1.458), (0.600, 0.030, 1.440),
          (0.400, 0.020, 1.425), (0.250, 0.020, 1.380), (0.190, 0.030, 1.290), (0.190, 0.090, 1.180)], 0.032, 'Cast', (0.16, 0.86), 20, 'Rubber')
    geo.box('lock_post', 1.398, 1.412, -0.022, 0.022, 0.996, 1.050, 'Alu', bevel=0.003)
    geo.tube('lock_bow', [(1.405, -0.016, 1.045), (1.405, -0.014, 1.072), (1.405, 0.014, 1.072), (1.405, 0.016, 1.045)], 0.004, 'Chrome', steps=8)


def rear():
    """Firewall with insulation, fuse box, battery pole, looms and the bonnet brackets."""
    pad = [(-0.205, 1.170), (0.205, 1.170), (0.215, 1.480), (0.190, 1.530), (-0.190, 1.530), (-0.215, 1.480)]
    geo.loft('insulation', [[Vector((x, y * k, 1.35 + (z - 1.35) * k)) for y, z in pad] for x, k in ((0.034, 1.0), (0.046, 1.0), (0.052, 0.97))], 'Trim')
    for y in (-0.150, 0.0, 0.150):
        for z in (1.220, 1.350, 1.480):
            geo.cyl('pad_clip', (0.050, y, z), (0.056, y, z), 0.011, 'Alu', steps=14, bevel=0.002)
    geo.box('fuse_box', 0.060, 0.135, 0.030, 0.185, 1.190, 1.290, 'Trim', bevel=0.010)
    geo.box('fuse_lid', 0.056, 0.139, 0.026, 0.189, 1.284, 1.304, 'Plastic', bevel=0.006)
    geo.box('fuse_label', 0.075, 0.120, 0.070, 0.145, 1.3035, 1.3050, 'Label', bevel=0)
    geo.cyl('pole', (0.090, -0.110, 1.200), (0.090, -0.110, 1.262), 0.016, 'Stripe', steps=16)
    geo.box('pole_foot', 0.060, 0.120, -0.140, -0.080, 1.185, 1.205, 'Trim', bevel=0.004)
    geo.tube('pole_cable', [(0.090, -0.110, 1.215), (0.120, -0.135, 1.180), (0.160, -0.170, 1.080), (0.180, -0.160, 0.960)], 0.009, 'Stripe', steps=10)
    for k in range(4):
        geo.tube('fuse_loom', [(0.100, 0.050 + 0.030 * k, 1.195), (0.125, 0.060 + 0.030 * k, 1.150), (0.180, 0.110 + 0.018 * k, 1.110), (0.230, 0.150 + 0.012 * k, 1.040)], 0.006, 'Rubber', steps=8)
    geo.tube('heater_hose', [(0.052, -0.050, 1.300), (0.110, -0.050, 1.300), (0.150, -0.030, 1.240), (0.210, -0.060, 1.160)], 0.013, 'Rubber', steps=12)
    geo.tube('heater_hose', [(0.052, -0.015, 1.330), (0.115, -0.015, 1.325), (0.160, 0.000, 1.260), (0.215, 0.030, 1.165)], 0.013, 'Rubber', steps=12)
    for s in (1, -1):
        geo.prism('bonnet_bracket', [(0.034, 1.440), (0.050, 1.430), (0.066, 1.545), (0.060, 1.578), (0.042, 1.578), (0.034, 1.560)], s * 0.150, s * 0.162, 'Frame', bevel=0.002)
        geo.cyl('bonnet_pin', (0.050, s * 0.142, 1.565), (0.050, s * 0.186, 1.565), 0.007, 'Chrome', steps=14)


def bonnet_inside():
    """Inner frame of the bonnet: cross bows, edge rubber, lamp backs. Part of the bonnet itself."""
    for x in (0.300, 0.620, 0.930):
        half = [p for p in hood.station(x)][5:]
        path = [Vector((p.x, max(p.y - 0.018, 0), p.z - (0.016 if j > 4 else 0.0))) for j, p in enumerate(half)]
        path = path + [Vector((p.x, -p.y, p.z)) for p in path[-2::-1]]
        geo.sweep('bow', geo.spline(path, 33), geo.rounded(0.045, 0.012, 0.004, 1), 'Paint', side=(1, 0, 0))
    for s in (1, -1):
        edge = [hood.station(x)[0] for x in HOOD_X]
        geo.sweep('edge_rubber', [Vector((p.x, s * (p.y - 0.012), p.z + 0.012)) for p in edge], geo.rounded(0.010, 0.014, 0.004, 1), 'Rubber', side=(0, 1, 0))
        geo.box('lamp_back', 1.352, 1.402, s * 0.055, s * 0.205, 1.276, 1.352, 'Plastic', bevel=0.008)
        geo.box('hinge_arm', 0.044, 0.200, s * 0.166, s * 0.178, 1.552, 1.572, 'Frame', bevel=0.003)
        geo.tube('lamp_loom', [(1.355, s * 0.130, 1.310), (1.300, s * 0.200, 1.385), (1.150, s * 0.222, 1.440), (0.800, s * 0.215, 1.500), (0.300, s * 0.210, 1.525)], 0.006, 'Rubber', steps=8)
