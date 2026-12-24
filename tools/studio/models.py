"""The geometry of the character studio: an old Stube, a place outdoors and a grey sweep.

    blender --background --python models.py -- <out folder>

Coordinates here are Unreal's: cm, the person stands at the origin and looks along +Y, the camera is at +Y.
So screen right is +X. One mesh per room and material: <Room>__<Material>.glb.
"""
import math
import random
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

OUT = sys.argv[sys.argv.index('--') + 1]
random.seed(3)
groups = {}

# the Stube
LEFT, RIGHT, BACK, FRONT, HIGH = -300, 300, -270, 520, 262
WAINSCOT = 232
# openings: (from, to, bottom, top) along the wall
BACK_WINDOW = (-178, -78, 98, 198)
LEFT_WINDOW = (-20, 110, 90, 210)


def place(x, y, z):
    return Vector((x / 100, -y / 100, z / 100))


class Group:
    def __init__(self):
        self.points, self.faces, self.uvs, self.smooth = [], [], [], []

    def add(self, points, faces, uvs, smooth=False):
        base = len(self.points)
        self.points += points
        for face, uv in zip(faces, uvs):
            self.faces.append([base + i for i in face])
            self.uvs.append(uv)
            self.smooth.append(smooth)


def group(room, material):
    return groups.setdefault((room, material), Group())


def take(target, mesh, grain, smooth):
    """Moves a bmesh in Unreal coordinates into a group, with UVs of 1 m per tile and grain along the axis."""
    mesh.normal_update()
    offset = (random.random(), random.random())
    mesh.verts.index_update()
    points = [place(*v.co) for v in mesh.verts]
    faces, uvs = [], []
    for face in mesh.faces:
        normal = face.normal
        flat = max(range(3), key=lambda a: abs(normal[a]))
        axes = [a for a in range(3) if a != flat]
        if axes[1] == grain:
            axes.reverse()
        # y is mirrored in Blender, so the order of the corners turns around
        order = [v.index for v in face.verts][::-1]
        faces.append(order)
        coords = [mesh.verts[i].co if False else None for i in order]
        coords = {v.index: v.co for v in face.verts}
        uvs.append([(coords[i][axes[0]] / 100 + offset[0], coords[i][axes[1]] / 100 + offset[1]) for i in order])
    target.add(points, faces, uvs, smooth)
    mesh.free()


def box(room, material, lo, hi, bevel=0.6, turn=0, grain=None):
    """A box between two corners, edges rounded off. turn: degrees about its own vertical axis."""
    lo, hi = Vector(lo), Vector(hi)
    size = hi - lo
    centre = (lo + hi) / 2
    mesh = bmesh.new()
    bmesh.ops.create_cube(mesh, size=1)
    bmesh.ops.scale(mesh, vec=size, verts=mesh.verts)
    if bevel:
        bmesh.ops.bevel(mesh, geom=list(mesh.edges), offset=min(bevel, min(size) * .45), segments=2,
                        profile=.5, affect='EDGES')
    matrix = Matrix.Translation(centre) @ Matrix.Rotation(math.radians(turn), 4, 'Z')
    bmesh.ops.transform(mesh, matrix=matrix, verts=mesh.verts)
    if grain is None:
        grain = max(range(3), key=lambda a: size[a])
    take(group(room, material), mesh, grain, False)


def revolve(room, material, profile, at, segments=40):
    """A body of revolution about a vertical axis. profile: (radius, height), from bottom to top."""
    points, faces, uvs = [], [], []
    for r, z in profile:
        for i in range(segments + 1):
            a = i / segments * 2 * math.pi
            points.append(place(at[0] + r * math.cos(a), at[1] + r * math.sin(a), at[2] + z))
    row = segments + 1
    radius = max(r for r, _ in profile)
    for j in range(len(profile) - 1):
        for i in range(segments):
            face = [j * row + i, j * row + i + 1, (j + 1) * row + i + 1, (j + 1) * row + i]
            faces.append(face[::-1])
            uv = [(k % row / segments * radius * .0628, profile[k // row][1] / 100) for k in face]
            uvs.append(uv[::-1])
    group(room, material).add(points, faces, uvs, True)


def sheet(room, material, rows, uv, flip=False):
    """A surface through rows of points (Unreal cm); uv(i, j) in tiles."""
    points = [place(*p) for row in rows for p in row]
    wide = len(rows[0])
    faces, uvs = [], []
    for j in range(len(rows) - 1):
        for i in range(wide - 1):
            cells = [(j, i), (j, i + 1), (j + 1, i + 1), (j + 1, i)]
            if flip:
                cells.reverse()
            faces.append([b * wide + a for b, a in cells])
            uvs.append([uv(a, b) for b, a in cells])
    group(room, material).add(points, faces, uvs, True)


# ------------------------------------------------------------------ walls

class Wall:
    """A wall of the Stube. u runs along it, d points into the room."""

    def __init__(self, axis, at, inward, start, end):
        self.axis, self.at, self.inward, self.start, self.end = axis, at, inward, start, end

    def box(self, material, u0, u1, z0, z1, d0, d1, bevel=0.6, grain=None):
        a, b = sorted((self.at + d0 * self.inward, self.at + d1 * self.inward))
        if self.axis == 'x':       # the wall runs along x
            box('Room', material, (u0, a, z0), (u1, b, z1), bevel, grain=grain)
        else:
            if grain is not None:
                grain = {0: 1, 1: 0, 2: 2}[grain]
            box('Room', material, (a, u0, z0), (b, u1, z1), bevel, grain=grain)


def split(u0, u1, z0, z1, hole):
    """The rectangle without the hole"""
    if not hole or hole[1] <= u0 or hole[0] >= u1 or hole[3] <= z0 or hole[2] >= z1:
        return [(u0, u1, z0, z1)]
    a, b, c, d = hole
    out = []
    if u0 < a:
        out.append((u0, a, z0, z1))
    if u1 > b:
        out.append((b, u1, z0, z1))
    if z0 < c:
        out.append((max(u0, a), min(u1, b), z0, c))
    if z1 > d:
        out.append((max(u0, a), min(u1, b), d, z1))
    return out


def panelled_wall(wall, width, hole=None):
    count = max(1, round((wall.end - wall.start) / width))
    step = (wall.end - wall.start) / count
    around = (hole[0] - 8, hole[1] + 8, hole[2] - 8, hole[3] + 8) if hole else None
    # behind everything
    for part in split(wall.start, wall.end, 0, WAINSCOT, hole):
        wall.box('Panel', part[0], part[1], part[2], part[3], -12, 0, 0, grain=2)
    for part in split(wall.start, wall.end, WAINSCOT, HIGH, hole):
        wall.box('Plaster', part[0], part[1], part[2], part[3], -12, 1, 0)
    bands = ((12, 24, 3.2), (92, 103, 4.5), (214, 224, 3.2))
    for z0, z1, depth in bands:
        for part in split(wall.start, wall.end, z0, z1, around):
            wall.box('Panel', part[0], part[1], part[2], part[3], 0, depth, .9, grain=0)
    for i in range(count + 1):
        u = wall.start + i * step
        for z0, z1 in ((24, 92), (103, 214)):
            for part in split(u - 5, u + 5, z0, z1, around):
                wall.box('Panel', part[0], part[1], part[2], part[3], 0, 2.6, .9, grain=2)
    # raised fields
    for i in range(count):
        u = wall.start + i * step
        for z0, z1 in ((29, 87), (108, 209)):
            for part in split(u + 10, u + step - 10, z0, z1, around):
                if part[1] - part[0] > 8 and part[3] - part[2] > 8:
                    wall.box('Panel', part[0], part[1], part[2], part[3], 0, 1.7, 1.6, grain=2)
    # skirting and cornice
    wall.box('Furniture', wall.start, wall.end, 0, 11, 0, 4, .8, grain=0)
    wall.box('Panel', wall.start, wall.end, WAINSCOT - 6, WAINSCOT, 0, 8, 1.5, grain=0)
    wall.box('Furniture', wall.start, wall.end, WAINSCOT, WAINSCOT + 3, 0, 10, 1, grain=0)


def window(wall, hole, curtains=True):
    u0, u1, z0, z1 = hole
    deep = -30
    # reveal and sill
    wall.box('Panel', u0 - 3, u0, z0, z1, deep, 1, .5, grain=2)
    wall.box('Panel', u1, u1 + 3, z0, z1, deep, 1, .5, grain=2)
    wall.box('Panel', u0 - 3, u1 + 3, z1, z1 + 3, deep, 1, .5, grain=0)
    wall.box('Furniture', u0 - 9, u1 + 9, z0 - 5, z0, deep, 10, 1, grain=0)
    # casing
    for a, b in ((u0 - 10, u0 - 2), (u1 + 2, u1 + 10)):
        wall.box('Furniture', a, b, z0, z1 + 10, 0, 4, 1, grain=2)
    wall.box('Furniture', u0 - 12, u1 + 12, z1 + 3, z1 + 14, 0, 6, 1.5, grain=0)
    # two wings with cross bars
    mid = (u0 + u1) / 2
    for a, b in ((u0, mid), (mid, u1)):
        for x0, x1 in ((a, a + 5), (b - 5, b)):
            wall.box('Furniture', x0, x1, z0, z1, deep + 4, deep + 9, .8, grain=2)
        for y0, y1 in ((z0, z0 + 6), (z1 - 5, z1)):
            wall.box('Furniture', a, b, y0, y1, deep + 4, deep + 9, .8, grain=0)
        wall.box('Furniture', (a + b) / 2 - 1.2, (a + b) / 2 + 1.2, z0, z1, deep + 5, deep + 8, .4, grain=2)
        for k in (1, 2):
            z = z0 + (z1 - z0) * k / 3
            wall.box('Furniture', a, b, z - 1.2, z + 1.2, deep + 5, deep + 8, .4, grain=0)
    if curtains:
        for a, b in ((u0 - 16, u0 + 14), (u1 - 14, u1 + 16)):
            rows = []
            for j in range(13):
                t = j / 12
                z = z1 + 2 - (z1 - z0 + 4) * t
                pinch = 1 - .42 * math.exp(-((t - .62) / .16) ** 2)
                outer = a if a < u0 else b
                row = []
                for i in range(41):
                    u = outer + ((a + b) / 2 - outer) * pinch + (i / 40 - .5) * (b - a) * pinch
                    d = 9 + 3.2 * math.sin(i / 40 * math.pi * 9) * (.5 + .5 * t)
                    q = wall.at + d * wall.inward
                    row.append((u, q, z) if wall.axis == 'x' else (q, u, z))
                rows.append(row)
            sheet('Room', 'Linen', rows, lambda i, j: (i / 40 * .55, j / 12 * 1.1),
                  flip=(wall.axis == 'x') != (wall.inward > 0))
        # the pole and a short valance
        wall.box('Furniture', u0 - 22, u1 + 22, z1 + 4, z1 + 7, 9, 12, 1.4, grain=0)


def outside_view(wall, hole):
    """What is seen through a window: a part of the landscape, well behind the wall"""
    u0, u1, z0, z1 = hole
    rows = []
    for j in range(2):
        row = []
        for i in range(2):
            u = u0 - 45 + (u1 - u0 + 90) * i
            z = z1 + 40 - (z1 - z0 + 80) * j
            q = wall.at - 55 * wall.inward
            row.append((u, q, z) if wall.axis == 'x' else (q, u, z))
        rows.append(row)
    start = .1 if wall.axis == 'x' else .55
    sheet('Room', 'View', rows, lambda i, j: (start + i * .13, .56 - j * .34),
          flip=(wall.axis == 'x') != (wall.inward > 0))


def stube():
    back = Wall('x', BACK, 1, LEFT, RIGHT)
    left = Wall('y', LEFT, 1, BACK, FRONT)
    right = Wall('y', RIGHT, -1, BACK, FRONT)
    front = Wall('x', FRONT, -1, LEFT, RIGHT)
    panelled_wall(back, 66, BACK_WINDOW)
    panelled_wall(left, 74, LEFT_WINDOW)
    panelled_wall(right, 74)
    panelled_wall(front, 74)
    for wall, hole in ((back, BACK_WINDOW), (left, LEFT_WINDOW)):
        window(wall, hole)
        outside_view(wall, hole)

    # floor of long boards
    x = LEFT
    while x < RIGHT:
        width = random.uniform(17, 26)
        y = BACK - random.uniform(0, 100)
        while y < FRONT:
            length = random.uniform(150, 330)
            box('Room', 'Floor', (x + .15, max(y, BACK) + .15, -4), (min(x + width, RIGHT) - .15, min(y + length, FRONT) - .15,
                                                                    random.uniform(-.25, 0)), .35, grain=1)
            y += length
        x += width
    box('Room', 'Furniture', (LEFT, BACK, -8), (RIGHT, FRONT, -3.5), 0)
    # ceiling: boards, beams
    box('Room', 'Panel', (LEFT, BACK, HIGH), (RIGHT, FRONT, HIGH + 8), 0, grain=1)
    for x in range(LEFT, RIGHT + 1, 20):
        box('Room', 'Panel', (x - 9.6, BACK, HIGH - 1.2), (x + 9.6, FRONT, HIGH), .5, grain=1)
    for y in range(BACK + 60, FRONT, 130):
        box('Room', 'Furniture', (LEFT, y - 7, HIGH - 12), (RIGHT, y + 7, HIGH), 2, grain=0)


# ------------------------------------------------------------------ furniture

def bench(lo, hi, back_side):
    """A wall bench: seat on boards, cushion. back_side: the wall it stands against, 'back' or 'left'."""
    x0, y0 = lo
    x1, y1 = hi
    box('Room', 'Furniture', (x0, y0, 42), (x1, y1, 47), 1.2)
    box('Room', 'Cushion', (x0 + 3, y0 + 3, 46.5), (x1 - 3, y1 - 3, 53), 3)
    if back_side == 'back':
        for x in (x0 + 4, (x0 + x1) / 2, x1 - 10):
            box('Room', 'Furniture', (x, y0 + 8, 0), (x + 6, y1 - 4, 42), .8)
        box('Room', 'Furniture', (x0, y0 + 3, 66), (x1, y0 + 7, 82), 1.5)
    else:
        for y in (y0 + 4, (y0 + y1) / 2, y1 - 10):
            box('Room', 'Furniture', (x0 + 8, y, 0), (x1 - 4, y + 6, 42), .8)
        box('Room', 'Furniture', (x0 + 3, y0, 66), (x0 + 7, y1, 82), 1.5)


def table(cx, cy):
    box('Room', 'Furniture', (cx - 55, cy - 42, 74), (cx + 55, cy + 42, 79), 1.2)
    box('Room', 'Furniture', (cx - 45, cy - 33, 66), (cx + 45, cy + 33, 74), .8)
    for sx in (-1, 1):
        for sy in (-1, 1):
            x, y = cx + sx * 40, cy + sy * 28
            box('Room', 'Furniture', (x - 4, y - 4, 0), (x + 4, y + 4, 70), 1.6)
    box('Room', 'Furniture', (cx - 40, cy - 3, 16), (cx + 40, cy + 3, 22), 1.2)
    # cloth, jug, bowl and two cups
    box('Room', 'Linen', (cx - 22, cy - 43, 79.05), (cx + 22, cy + 43, 79.5), .2)
    jug('Stoneware', (cx - 14, cy - 8, 79.5), 1)
    revolve('Room', 'Furniture', [(0, 0), (9, 0), (14, 6), (15.5, 8), (13.5, 7.4), (8, 2), (0, 1.6)], (cx + 14, cy + 10, 79.5))
    for x, y in ((cx + 24, cy - 20), (cx - 30, cy + 18)):
        revolve('Room', 'Blue', [(0, 0), (3.6, 0), (4.4, 9), (4.0, 9), (3.3, 1), (0, 1)], (x, y, 79), 24)


def jug(material, at, scale):
    profile = [(0, 0), (7, 0), (10, 5), (10.5, 11), (8, 17), (4.6, 21), (4.6, 24), (6, 26), (5.2, 26), (3.8, 23), (0, 23)]
    revolve('Room', material, [(r * scale, z * scale) for r, z in profile], at)
    x, y, z = at
    box('Room', material, (x + 9 * scale, y - 1.4, z + 9 * scale), (x + 13.5 * scale, y + 1.4, z + 11.5 * scale), 1)
    box('Room', material, (x + 11.5 * scale, y - 1.4, z + 10 * scale), (x + 13.5 * scale, y + 1.4, z + 22 * scale), 1)
    box('Room', material, (x + 4 * scale, y - 1.4, z + 20.5 * scale), (x + 13.5 * scale, y + 1.4, z + 22.5 * scale), 1)


def chair(cx, cy, turn):
    def part(material, lo, hi, bevel=1.2):
        centre = (Vector(lo) + Vector(hi)) / 2
        moved = Matrix.Rotation(math.radians(turn), 3, 'Z') @ centre
        half = (Vector(hi) - Vector(lo)) / 2
        at = Vector((cx, cy, 0)) + moved
        box('Room', material, at - half, at + half, bevel, turn)

    part('Furniture', (-21, -20, 44), (21, 20, 48.5))
    for x in (-17, 17):
        part('Furniture', (x - 2.5, -18.5, 0), (x + 2.5, -13.5, 44))
        part('Furniture', (x - 2.5, 13.5, 0), (x + 2.5, 18.5, 92), 1.8)
    part('Furniture', (-16, 14.5, 76), (16, 17.5, 90), 1.4)
    part('Furniture', (-16, 15, 62), (16, 17, 67), .8)


def stove():
    """A tiled stove in the corner with its stone base and a wooden rail around"""
    x0, x1, y0, y1 = 182, RIGHT - 14, BACK + 14, -140
    box('Room', 'Plaster', (x0 - 4, y0 - 4, 0), (x1 + 4, y1 + 4, 34), 2.5)

    def body(x0, x1, y0, y1, z0, z1, size):
        box('Room', 'Glaze', (x0 + 2, y0 + 2, z0), (x1 - 2, y1 - 2, z1), 0)
        rows = round((z1 - z0) / size)
        high = (z1 - z0) / rows
        for axis, start, end, at, out in ((0, x0, x1, y1, 1), (1, y0, y1, x0, -1)):
            count = round((end - start) / size)
            wide = (end - start) / count
            for i in range(count):
                for j in range(rows):
                    a, b = start + i * wide + .5, start + (i + 1) * wide - .5
                    c, d = z0 + j * high + .5, z0 + (j + 1) * high - .5
                    for inset, depth in ((0, 0), (4, 1.6)):
                        lo, hi = sorted((at + (depth - 2.5) * out, at + depth * out))
                        if axis == 0:
                            box('Room', 'Glaze', (a + inset, lo, c + inset), (b - inset, hi, d - inset), 1.4)
                        else:
                            box('Room', 'Glaze', (lo, a + inset, c + inset), (hi, b - inset, d - inset), 1.4)

    body(x0, x1, y0, y1, 34, 118, 21)
    box('Room', 'Glaze', (x0 - 5, y0 - 2, 118), (x1 + 3, y1 + 5, 126), 2.5)
    body(x0 + 16, x1 - 4, y0 + 2, y1 - 22, 126, 186, 20)
    box('Room', 'Glaze', (x0 + 11, y0, 186), (x1, y1 - 17, 194), 3)
    # the drying rail
    for x, y in ((x0 - 18, y1 + 18), (x0 - 18, y0 + 6), (x1 - 4, y1 + 18)):
        box('Room', 'Furniture', (x - 2.5, y - 2.5, 0), (x + 2.5, y + 2.5, 92), 1.6)
    box('Room', 'Furniture', (x0 - 20, y1 + 15, 86), (x1, y1 + 20, 91), 1.8)
    box('Room', 'Furniture', (x0 - 20, y0 + 6, 86), (x0 - 15, y1 + 20, 91), 1.8)


def shelf():
    x0, x1, z = 32, 148, 176
    box('Room', 'Furniture', (x0, BACK, z), (x1, BACK + 17, z + 3.5), .8)
    for x in (x0 + 8, x1 - 12):
        box('Room', 'Furniture', (x, BACK, z - 16), (x + 4, BACK + 11, z), 1.5)
    jug('Stoneware', (x0 + 20, BACK + 9, z + 3.5), .95)
    jug('Blue', (x0 + 52, BACK + 9, z + 3.5), .7)
    for x, r in ((x0 + 78, 7.5), (x0 + 100, 6)):
        revolve('Room', 'Stoneware', [(0, 0), (r * .7, 0), (r, r * 1.1), (r * .86, r * 1.1), (r * .6, 1.5), (0, 1.5)],
                (x, BACK + 9, z + 3.5))
    # a framed picture of the mountains below
    fx0, fx1, fz0, fz1 = 62, 124, 120, 158
    box('Room', 'Furniture', (fx0 - 4, BACK + 1, fz0 - 4), (fx1 + 4, BACK + 4, fz1 + 4), 1.2)
    rows = [[(x, BACK + 4.2, zz) for x in (fx0, fx1)] for zz in (fz1, fz0)]
    sheet('Room', 'Picture', rows, lambda i, j: (.3 + i * .12, .62 - j * .3), flip=True)


def lamp():
    """A hanging lamp over the table: iron chain, linen shade, glowing inside"""
    x, y = -188, -168
    revolve('Room', 'Iron', [(0, 0), (.6, 0), (.6, HIGH - 182), (0, HIGH - 182)], (x, y, 182), 8)
    revolve('Room', 'Shade', [(21, 0), (20, .2), (9, 17), (3, 19), (0, 19), (0, 18.4), (8.4, 16.4), (20, 0)], (x, y, 163))
    revolve('Room', 'Iron', [(21.4, 0), (21.6, 1.2), (20.4, 1.2), (20.2, 0)], (x, y, 162.6))
    revolve('Room', 'Bulb', [(0, 0), (3, 1), (4.2, 4), (3, 7), (0, 8)], (x, y, 166), 16)


# ------------------------------------------------------------------ outdoors and grey

def dome(room, material, radius, turn):
    """A sphere seen from inside. The picture runs once around, from 30 degrees below to 60 above."""
    rows = []
    for j in range(31):
        e = math.radians(90 - j * 6)
        row = []
        for i in range(97):
            a = math.radians(i / 96 * 360 + turn)
            row.append((radius * math.cos(e) * math.sin(a), radius * math.cos(e) * math.cos(a), radius * math.sin(e)))
        rows.append(row)
    sheet(room, material, rows, lambda i, j: (1 - i / 96, min(max((90 - j * 6 + 30) / 90, .002), .998)), flip=True)


def outdoor():
    dome('Outdoor', 'Sky', 3500, 0)
    rows = [[(r * math.sin(i / 64 * 2 * math.pi), r * math.cos(i / 64 * 2 * math.pi), -.2) for i in range(65)]
            for r in (0, 150, 700, 3200)]
    sheet('Outdoor', 'Gravel', rows, lambda i, j: (
        (0, 150, 700, 3200)[j] / 100 * math.sin(i / 64 * 2 * math.pi), (0, 150, 700, 3200)[j] / 100 * math.cos(i / 64 * 2 * math.pi)), flip=True)
    # a rail fence a few steps behind
    for x in range(-640, 641, 160):
        box('Outdoor', 'Furniture', (x - 6, -386, 0), (x + 6, -374, 105), 3)
    for z in (52, 88):
        for x in range(-640, 640, 160):
            box('Outdoor', 'Furniture', (x, -383, z - 5 + random.uniform(-2, 2)), (x + 160, -377, z + 5), 2)


def grey():
    """A photo sweep: floor that curves up into the wall"""
    profile = [(520, -.2), (-120, -.2)]
    for i in range(1, 13):
        a = i / 12 * math.pi / 2
        profile.append((-120 - 160 * math.sin(a), 160 - 160 * math.cos(a)))
    profile.append((-280, 900))
    rows = [[(x, y, z) for x in (-1600, 1600)] for y, z in profile]
    sheet('Grey', 'Grey', rows, lambda i, j: (i * 32, j / 2))


def export():
    for (room, material), data in groups.items():
        bpy.ops.wm.read_factory_settings(use_empty=True)
        name = f'{room}__{material}'
        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata(data.points, [], data.faces)
        layer = mesh.uv_layers.new()
        loop = 0
        for polygon, uvs, smooth in zip(mesh.polygons, data.uvs, data.smooth):
            polygon.use_smooth = smooth
            for i, uv in zip(polygon.loop_indices, uvs):
                layer.data[i].uv = uv
            loop += 1
        mesh.materials.append(bpy.data.materials.new(material))
        thing = bpy.data.objects.new(name, mesh)
        bpy.context.scene.collection.objects.link(thing)
        bpy.ops.export_scene.gltf(filepath=f'{OUT}/{name}.glb', export_format='GLB', export_materials='PLACEHOLDER')
        print('MODEL', name, len(data.faces))


stube()
bench((LEFT + 14, BACK + 14), (-72, BACK + 56), 'back')
bench((LEFT + 14, BACK + 56), (LEFT + 56, -70), 'left')
table(-188, -170)
chair(-118, -128, 215)
stove()
shelf()
lamp()
outdoor()
grey()
export()
