"""Head, fog, indicator and tail lamps."""
import math

from mathutils import Vector

from util import box, revolve

HEADLAMP = (1.792, 0.604, 0.640)
HEADLAMP_RADIUS = 0.092


def headlamp(materials, sign):
    x, y, z = HEADLAMP
    c = (x, sign * y, z)
    r = HEADLAMP_RADIUS
    ring = [(r, -0.045), (r, 0.004), (r - 0.004, 0.012), (r - 0.012, 0.012), (r - 0.014, -0.002)]
    bowl = [(r - 0.014, -0.002), (0.055, -0.028), (0.030, -0.040), (0.001, -0.044)]
    lens = [(r - 0.012, 0.006), (0.060, 0.018), (0.035, 0.025), (0.001, 0.028)]
    solid = [revolve('LampRing', ring, materials['Trim'], 56, c, 'x'),
             revolve('Reflector', bowl, materials['Chrome'], 56, c, 'x'),
             revolve('Bulb', [(0.012, -0.044), (0.010, -0.018), (0.001, -0.012)], materials['Chrome'], 16, c, 'x')]
    return solid, [revolve('HeadLens', lens, materials['Lens'], 56, c, 'x')]


def fog_lamp(materials, sign):
    y = sign * 0.405
    solid = [box('FogHousing', (1.790, y, 0.345), (0.060, 0.192, 0.104), materials['Plate'], 0.018),
             box('FogReflector', (1.818, y, 0.345), (0.012, 0.168, 0.080), materials['Chrome'], 0.005),
             box('FogBracket', (1.775, y, 0.408), (0.015, 0.03, 0.06), materials['Trim'], 0.004)]
    return solid, [box('FogLens', (1.829, y, 0.345), (0.010, 0.172, 0.084), materials['Lens'], 0.004)]


def tail_lamp(materials, surface, sign):
    """The small lamps of the first series: amber outside, red, white inside."""
    solid, glass = [], []
    z, height = 0.645, 0.126
    for y0, y1, lens in ((0.630, 0.722, 'LensAmber'), (0.518, 0.628, 'LensRed'), (0.442, 0.516, 'Lens')):
        y = sign * (y0 + y1) / 2
        hit = surface.front(y, z, -1)
        x = hit.x if hit else -1.81
        solid.append(box('TailBase', (x + 0.004, y, z), (0.022, y1 - y0 + 0.006, height + 0.010),
                         materials['Trim'], 0.004))
        if lens == 'Lens':
            solid.append(box('TailReflector', (x - 0.008, y, z), (0.004, y1 - y0 - 0.006, height - 0.008),
                             materials['Chrome'], 0.001))
        (glass if lens == 'Lens' else solid).append(
            box('TailLens', (x - 0.016, y, z), (0.020, y1 - y0 - 0.002, height), materials[lens], 0.007))
    return solid, glass


def indicator(materials, x, sign):
    y = sign * 0.648
    solid = [box('IndicatorSeat', (x - 0.006, y, 0.480), (0.012, 0.196, 0.052), materials['Trim'], 0.003)]
    lens = box('Indicator', (x + 0.002, y, 0.480), (0.012, 0.182, 0.042), materials['LensAmber'], 0.004,
               (0, 0, -sign * math.radians(3)))
    return solid + [lens], []


def build(materials, surface, bumper_front_x):
    solid, glass = [], []
    for sign in (1, -1):
        for part in (headlamp(materials, sign), fog_lamp(materials, sign), tail_lamp(materials, surface, sign),
                     indicator(materials, bumper_front_x(0.648), sign)):
            solid += part[0]
            glass += part[1]
    return solid, glass
