"""Simple stand-ins for the small three- and two-wheeler, until the detailed models are there."""
import numpy as np

import wheel
from mesh import Model, spline
from tractor import loft


def small_wheel(radius, width, rim):
    m = Model()
    wheel.tyre(m, radius, rim, width, 2)
    h = width / 2
    for side in (1, -1):
        m.revolve('Rim', [(rim - .5, side * (h - 1.5)), (rim * .7, side * (h - 3)), (rim * .35, side * (h - 1.5)), (0, side * (h - 1))][::side],
                  (0, 0, 0), n=40)
    return m


def fork(m, pivot, rake, wheel_centre, radius, width, bar):
    """Column along the steering axis, one arm to the wheel, mudguard and handlebar."""
    r = np.radians(rake)
    axis = np.array([-np.sin(r), 0, np.cos(r)])
    pivot, hub = np.asarray(pivot, float), np.asarray(wheel_centre, float)
    low = pivot + axis * ((hub[2] + radius + 5 - pivot[2]) / axis[2])
    top = pivot + axis * ((bar - pivot[2]) / axis[2])
    m.tube('Trim', [low, top], 2.2, 12)
    side = np.array([0, width / 2 + 3.5, 0])
    m.tube('Trim', spline([low, low + side * .9 - [0, 0, 3], hub + side + [0, 0, 8], hub + side], 6), 2, 10)
    m.tube('Chrome', [hub, hub + side * 1.2], 2.4, 12)
    a = np.radians(np.linspace(20, 170, 26))
    section = [(-width / 2 - 2, -7), (-width / 2, -1), (0, 0), (width / 2, -1), (width / 2 + 2, -7)]
    for lift in (0, -.8):
        m.grid('Paint', [[(hub[0] + (radius + 5 + lift + z) * np.cos(t), y, hub[2] + (radius + 5 + lift + z) * np.sin(t))
                          for y, z in section] for t in a], flip=lift == 0)
    m.tube('Plastic', spline([top + [-9, -31, -3], top + [0, -16, 1], top, top + [0, 16, 1], top + [-9, 31, -3]], 6), 1.5, 10)
    for y in (-31, 31):
        m.tube('Rubber', [top + [-6, y * .75, -1.5], top + [-10, y * 1.05, -3.3]], 2.1, 10)
    return top


def ape(v):
    m, interior, glass, steer = Model(), Model(), Model(), Model()
    front, rear = v['wheels']['front'], v['wheels']['rear']
    fx, rx, track, radius = front['position'][0], rear['position'][0], rear['position'][1], rear['radius']
    # cab: front, back wall, roof, floor and the frames of the doors
    m.box('Plastic', (28, 0, 31), (92, 112, 5), .15)
    m.box('Paint', (-17, 0, 72), (4, 116, 80), .12)
    m.box('Paint', (20, 0, 151), (84, 114, 7), .4)
    for sign in (1, -1):
        m.box('Paint', (57, sign * 40, 62), (22, 40, 62), .45, rotate=(-sign * 14, 0, 0))
        m.tube('Paint', [(56, sign * 56, 88), (42, sign * 55, 149)], 2.4, 8)
        m.tube('Paint', [(-16, sign * 57, 34), (-16, sign * 55, 149)], 2.4, 8)
        m.box('Paint', (20, sign * 57, 33), (76, 3, 6), .3)
        m.box('LampClear', (74, sign * 24, 74), (5, 14, 14), .8)
        m.box('LampRed', (-131, sign * 52, 44), (4, 9, 15), .4)
    m.box('Paint', (70, 0, 62), (14, 52, 60), .5)
    m.tube('Paint', [(-16, -55, 149), (-16, 55, 149)], 2.4, 8)
    # load bed: floor, headboard and sides. The tailgate opens.
    m.box('Paint', (-76, 0, 54), (112, 122, 4), .1)
    m.box('Paint', (-22, 0, 67), (3, 122, 26), .15)
    for sign in (1, -1):
        m.box('Paint', (-76, sign * 60, 67), (110, 3, 24), .15)
        m.box('Plastic', (rx, sign * track, 2 * radius + 6), (54, 15, 4), .5)
        m.tube('Trim', [(rx, 0, radius + 4), (rx, sign * (track - 5), radius)], 3, 10)
    m.box('Trim', (rx, 0, radius + 8), (40, 34, 24), .4)
    m.tube('Trim', [(60, 0, 34), (-120, 0, 44)], 4, 10)
    # seat
    interior.box('Interior', (18, 0, 52), (34, 74, 12), .4)
    interior.box('Interior', (-6, 0, 76), (9, 74, 40), .4)
    glass.add('Glass', quad([(57, -54, 90), (57, 54, 90), (43, 53, 147), (43, -53, 147)]))
    glass.add('Glass', quad([(-15.5, -50, 114), (-15.5, 50, 114), (-15.5, 50, 145), (-15.5, -50, 145)]))
    fork(steer, v['steer']['pivot'], v['steer']['rake'], front['position'], front['radius'], front['width'], 98)
    parts = dict(Body=m, Interior=interior, Glass=glass, Steer=steer)
    for side, sign in (('L', -1), ('R', 1)):
        door, pane = Model(), Model()
        door.box('Paint', (20, sign * 57, 62), (70, 3.2, 52), .15)
        door.box('Interior', (20, sign * 55, 62), (62, 1.5, 44), .2)
        door.tube('Paint', [(54, sign * 57, 88), (42, sign * 55.5, 146), (-13, sign * 55.5, 146), (-13, sign * 57, 88)], 1.8, 8)
        door.box('Trim', (-6, sign * 59.5, 76), (10, 2, 3), .5, n=6)
        pane.add('Glass', quad([(52, sign * 57, 89), (41, sign * 55.5, 144), (-12, sign * 55.5, 144), (-12, sign * 57, 89)]))
        parts['DoorF' + side], parts[f'DoorF{side}Glass'] = (door, (55, sign * 57, 60)), (pane, (55, sign * 57, 60))
    gate = Model()
    gate.box('Paint', (-133, 0, 67), (3, 118, 24), .15)
    parts['Boot'] = gate, (-133, 0, 56)
    parts['WheelF'] = small_wheel(front['radius'], front['width'], 12.5)
    parts['WheelRR'] = small_wheel(radius, rear['width'], 12.5)
    parts['WheelRL'] = parts['WheelRR'].flipped()
    return parts


def scooter(v):
    m, steer = Model(), Model()
    front, rear = v['wheels']['front'], v['wheels']['rear']
    rx = rear['position'][0]
    # leg shield, floor, seat tunnel, side covers
    path = spline([(46, 0, 78), (40, 0, 52), (32, 0, 31), (14, 0, 24), (-12, 0, 24)], 8)
    for lift in (0, -1.2):
        m.grid('Paint', [[(p[0] - abs(y) * .09 * (p[2] > 30), y * (1 if p[2] < 60 else 1 - (p[2] - 60) * .012), p[2] + lift)
                          for y in np.linspace(-23, 23, 13)] for p in path], flip=lift < 0)
    loft(m, 'Paint', (-86, -10), [(-86, 7), (-70, 13), (-35, 14), (-10, 11)], [(-86, 40), (-60, 36), (-10, 26)],
         [(-86, 60), (-60, 72), (-30, 74), (-10, 62)], .5)
    for sign in (1, -1):
        m.box('Paint', (-56, sign * 17, 47), (56, 13, 27), .75)
        m.box('Rubber', (8, sign * 9, 25), (40, 2, 1.6), .4, n=6)
    m.box('Interior', (-38, 0, 79), (66, 25, 9), .5)
    m.box('LampRed', (-89, 0, 56), (4, 9, 7), .6)
    m.box('Trim', (rx + 20, 8, 27), (34, 12, 14), .5)
    m.tube('Trim', [(rx + 18, 12, 18), (rx - 6, 13, 16)], 4, 12)
    # side stand
    m.tube('Trim', [(-14, -9, 22), (-18, -21, 3)], 1.2, 8)
    top = fork(steer, v['steer']['pivot'], v['steer']['rake'], front['position'], front['radius'], front['width'], 101)
    steer.box('Paint', top + [3, 0, -1], (17, 20, 12), .8)
    steer.box('LampClear', top + [11, 0, 0], (4, 12, 11), .9)
    for sign in (1, -1):
        steer.tube('Chrome', [top + [-3, sign * 22, 0], top + [-6, sign * 28, 18]], .6, 6)
        steer.box('Chrome', top + [-6, sign * 30, 20], (2, 10, 7), .7, n=6)
    return dict(Body=m, Steer=steer, WheelF=small_wheel(front['radius'], front['width'], 13),
                WheelR=small_wheel(rear['radius'], rear['width'], 13))


def quad(corners):
    p = np.array(corners, float)
    return [p[[0, 1, 2]], p[[0, 2, 3]]]
