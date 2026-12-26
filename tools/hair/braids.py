"""Makes the plaited styles of one person: hair combed over the head plus braids or a tail. Run by Blender:

    blender -b --factory-startup --python tools/hair/braids.py -- <Man_body.json> <out folder>

The body file is the skin of the person as the clothes baker writes it (Z up, the face looks along +Y).
Writes one Alembic file of hairs per style, and one with the suffix _hat that keeps only what a hat leaves free.
Numbers are in braids.json.
"""

import json
import math
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

SETTINGS = json.loads((Path(__file__).parent / 'braids.json').read_text())
RANDOM = np.random.default_rng(7)


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


class Head:
    def __init__(self, file):
        data = json.loads(Path(file).read_text())
        points = np.array(data['verts'], float).reshape(-1, 3)
        triangles = np.array(data['tris'], int).reshape(-1, 3)
        head = points[np.array(data['head'], bool)]
        # the normals have to point out of the body, whichever way round the triangles came
        a, b, c = (points[triangles[:, k]] - points.mean(0) for k in range(3))
        if (a * np.cross(b, c)).sum() < 0:
            triangles = triangles[:, ::-1]
        self.tree = BVHTree.FromPolygons(points.tolist(), triangles.tolist())
        top = head[:, 2].max()
        # the nose tip is the point furthest forward, the eyes are a little above it
        upper = head[head[:, 2] > top - 22]
        nose = upper[upper[:, 1].argmax()]
        self.eyes = nose[2] + SETTINGS['eyesAboveNose']
        band = head[np.abs(head[:, 2] - (self.eyes + 3)) < 1.0]
        self.centre = np.array([0, (band[:, 1].max() + band[:, 1].min()) / 2, self.eyes + 1.5])
        self.top = top

    def direction(self, azimuth, elevation):
        """azimuth 0 is the front, +-180 the back"""
        # one elevation may go with many azimuths
        a, e = np.broadcast_arrays(np.radians(azimuth), np.radians(elevation))
        return np.stack([np.sin(a) * np.cos(e), np.cos(a) * np.cos(e), np.sin(e)], -1)

    def surface(self, directions, lift=0.0):
        """Points on the outermost skin seen from the middle of the head, lifted off it"""
        out = np.empty_like(directions)
        lift = np.broadcast_to(lift, len(directions))
        centre = Vector(self.centre)
        for i, d in enumerate(directions):
            ray = Vector(d)
            # from outside towards the middle, so that the skin found is the outer one
            hit = self.tree.ray_cast(centre + ray * 30, -ray, 30)
            distance = 30 - hit[3] if hit[0] is not None else 9.0
            out[i] = self.centre + d * (distance + lift[i])
        return out

    def clear(self, points, gap):
        """Pushes points that are inside the body or too close to it outwards"""
        out = points.copy()
        for i, p in enumerate(points):
            where = Vector(p)
            near, normal, _, distance = self.tree.find_nearest(where, 6.0)
            if near is None:
                continue
            side = (where - near).dot(normal)
            if side < gap:
                out[i] = np.array(near + normal * gap)
        return out


def hairline(azimuth):
    """Lowest elevation that carries hair, over the angle from the front"""
    at, low = zip(*SETTINGS['hairline'])
    return np.interp(np.abs(azimuth), at, low)


def roots(head, count):
    """Evenly spread directions on the scalp"""
    out = np.empty((0, 3))
    while len(out) < count:
        d = unit(RANDOM.standard_normal((count, 3)))
        azimuth = np.degrees(np.arctan2(d[:, 0], d[:, 1]))
        elevation = np.degrees(np.arcsin(d[:, 2]))
        ragged = RANDOM.normal(0, SETTINGS['hairlineRagged'], len(d))
        out = np.concatenate([out, d[elevation > hairline(azimuth) + ragged]])
    return out[:count]


def combed(head, start, target, steps, lift, spread):
    """Hairs lying on the head from their roots to their targets: (hairs, steps, 3)"""
    t = np.linspace(0, 1, steps)[None, :, None]
    angle = np.arccos(np.clip((start * target).sum(1), -1, 1))[:, None, None]
    angle = np.maximum(angle, 1e-3)
    directions = (np.sin((1 - t) * angle) * start[:, None] + np.sin(t * angle) * target[:, None]) / np.sin(angle)
    directions = unit(directions)
    # hairs rise from the skin, lie on each other and cross a little
    height = 0.05 + (lift[:, None] - 0.05) * np.minimum(t[..., 0] * 3, 1)
    points = head.surface(directions.reshape(-1, 3), height.ravel()).reshape(len(start), steps, 3)
    wave = RANDOM.normal(0, spread, (len(start), 1, 3))
    return points + wave * np.sin(np.pi * t)


def resample(line, count):
    length = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(line, axis=0), axis=1))])
    at = np.linspace(0, length[-1], count)
    return np.stack([np.interp(at, length, line[:, k]) for k in range(3)], 1), length[-1]


def smooth(line, rounds=12, closed=False):
    for _ in range(rounds):
        if closed:
            line = (np.roll(line, 1, 0) + 2 * line + np.roll(line, -1, 0)) / 4
        else:
            line = np.concatenate([line[:1], (line[:-2] + 2 * line[1:-1] + line[2:]) / 4, line[-1:]])
    return line


def frames(line, outward, closed=False):
    tangent = unit(np.roll(line, -1, 0) - np.roll(line, 1, 0) if closed else np.gradient(line, axis=0))
    normal = unit(outward - (outward * tangent).sum(1, keepdims=True) * tangent)
    return tangent, normal, np.cross(tangent, normal)


def braid(line, outward, hairs, width, period, taper=0.6, closed=False):
    """Three bundles that cross each other along a line"""
    count = int(np.linalg.norm(np.diff(line, axis=0), axis=1).sum() / period * 10) + 2
    line, length = resample(np.concatenate([line, line[:1]]) if closed else line, count)
    outward = resample(np.concatenate([outward, outward[:1]]) if closed else outward, count)[0]
    _, normal, side = frames(line, outward, closed)
    s = np.linspace(0, length, count)
    if closed:
        # a whole number of crossings, so that the ends meet
        period = length / max(round(length / period), 1)
    scale = np.ones(count) if closed else np.interp(s / length, [0, 0.08, 0.75, 1], [0.8, 1, 0.85, taper])
    out = []
    for bundle in range(3):
        phase = 2 * np.pi * (s / period + bundle / 3)
        centre = line + side * (width * 0.30 * scale * np.sin(phase))[:, None] \
            + normal * (width * 0.13 * scale * np.sin(2 * phase))[:, None]
        tangent = unit(np.gradient(centre, axis=0))
        across = unit(np.cross(tangent, normal))
        over = np.cross(across, tangent)
        radius = np.sqrt(RANDOM.random(hairs))[:, None]
        angle = RANDOM.random(hairs)[:, None] * 2 * np.pi
        x = radius * np.cos(angle) * width * 0.24
        y = radius * np.sin(angle) * width * 0.17
        stray = RANDOM.normal(0, 0.03, (hairs, 1, 3)) * np.sin(s / 1.7 + RANDOM.random((hairs, 1)) * 7)[..., None]
        out.append(centre[None] + across[None] * (x * scale)[..., None] + over[None] * (y * scale)[..., None] + stray)
    return np.concatenate(out)


def tuft(line, hairs, radius, profile, curl=0.15, locks=1):
    """A loose bundle along a line, radius given over its length as (where, factor). With several locks the
    hairs gather into strands of their own, which part a little towards the end."""
    line, length = resample(line, max(int(length_of(line) / 0.8), 8))
    tangent = unit(np.gradient(line, axis=0))
    a = unit(np.cross(tangent, np.array([0.0, 1.0, 0.2])))
    b = np.cross(tangent, a)
    t = np.linspace(0, 1, len(line))
    at, factor = zip(*profile)
    r = radius * np.interp(t, at, factor)
    rho = np.sqrt(RANDOM.random(hairs))[:, None]
    angle = RANDOM.random(hairs)[:, None] * 2 * np.pi + t[None] * RANDOM.normal(0, 1.2, (hairs, 1))
    out = line[None] + a[None] * (rho * np.cos(angle) * r)[..., None] + b[None] * (rho * np.sin(angle) * r)[..., None]
    wave = np.sin(t[None] * length / 2.2 + RANDOM.random((hairs, 1)) * 7)
    out = out + a[None] * (wave * curl * t)[..., None]
    if locks > 1:
        which = RANDOM.integers(0, locks, hairs)
        spot = np.sqrt(RANDOM.random(locks)) * np.exp(2j * np.pi * RANDOM.random(locks))
        phase = RANDOM.random(locks) * 7
        sway = np.sin(t[None] * length / 4.5 + phase[which][:, None]) * 0.8 * t
        here = a[None] * (spot.real[which][:, None] * r + sway)[..., None] + b[None] * (spot.imag[which][:, None] * r)[..., None]
        # half way between the even bundle and the lock
        out = line[None] + (out - line[None]) * 0.5 + here * 0.65
    # not all hairs are of one length
    reach = RANDOM.uniform(0.8, 1.0, (hairs, 1))
    where = np.minimum(t[None], reach)
    index = where * (len(line) - 1)
    low = np.floor(index).astype(int)
    high = np.minimum(low + 1, len(line) - 1)
    rows = np.arange(hairs)[:, None]
    return out[rows, low] + (out[rows, high] - out[rows, low]) * (index - low)[..., None]


def length_of(line):
    return np.linalg.norm(np.diff(line, axis=0), axis=1).sum()


def tie(at, along, radius, hairs):
    """A band around a bundle"""
    along = unit(along)
    a = unit(np.cross(along, np.array([0.0, 1.0, 0.2])))
    b = np.cross(along, a)
    angle = np.linspace(0, 2 * np.pi, 20)[None] + RANDOM.random((hairs, 1)) * 7
    height = RANDOM.uniform(-0.45, 0.45, (hairs, 1, 1))
    return at + along * height + (a * np.cos(angle)[..., None] + b * np.sin(angle)[..., None]) * radius


def hang(head, start, way, gap):
    """A line from a point through further points, kept off the body"""
    line = np.array([start, *way], float)
    line, _ = resample(line, 60)
    line = smooth(line, 30)
    for _ in range(3):
        line = smooth(head.clear(line, gap), 4)
    return line


def cap(head, start, targets, style):
    lift = RANDOM.uniform(*style['lift'], len(start))
    return combed(head, start, targets, SETTINGS['capSteps'], lift, style['cross'])


def ponytail(head, hat):
    style = SETTINGS['tail']
    start = roots(head, SETTINGS['capHairs'])
    knot = head.direction(180, style['hatElevation'] if hat else style['elevation'])
    target = unit(knot + RANDOM.normal(0, 0.035, (len(start), 3)))
    strands = [cap(head, start, target, style)]
    base = head.surface(knot[None], style['lift'][1])[0]
    back = head.centre + [0, -12.5, 0]
    way = [base + [0, -3.0, 0.3], [0, back[1] - 2, head.eyes - 7], [0, back[1] + 1, head.eyes - 17],
           [0, back[1] + 0.5, head.eyes - style['length']]]
    line = hang(head, base, way, style['gap'])
    strands.append(tuft(line, style['hairs'], style['radius'],
                        [(0, 0.45), (0.12, 1.0), (0.6, 0.85), (1, 0.15)], 0.35, style['locks']))
    at = int(len(line) * 0.05)
    strands.append(tie(line[at], line[at + 1] - line[at], style['radius'] * 0.55, 250))
    return strands


def plaits(head, hat):
    style = SETTINGS['plaits']
    start = roots(head, SETTINGS['capHairs'])
    side = np.where(start[:, 0] > 0, 1.0, -1.0)
    knots = {s: head.direction(s * style['azimuth'], style['elevation']) for s in (-1.0, 1.0)}
    target = unit(np.array([knots[s] for s in side]) + RANDOM.normal(0, 0.05, (len(start), 3)))
    strands = [cap(head, start, target, style)]
    for s, knot in knots.items():
        base = head.surface(knot[None], style['lift'][1])[0]
        way = [[s * x, head.centre[1] + y, head.eyes + z] for x, y, z in style['way']]
        line = hang(head, base, way, style['gap'])
        outward = unit(line - np.stack([np.zeros(len(line)), np.full(len(line), head.centre[1] - 3), line[:, 2]], 1))
        strands.append(braid(line, outward, style['hairs'], style['width'], style['period']))
        end = unit(line[-1] - line[-3])
        strands.append(tie(line[-1], end, style['width'] * 0.27, 200))
        brush = np.stack([line[-1] + end * d - [0, 0, 0.04 * d * d] for d in np.linspace(0, style['brush'], 8)])
        strands.append(tuft(brush, style['hairs'] // 2, style['width'] * 0.42, [(0, 0.5), (0.4, 1), (1, 0.45)], 0.1))
    return strands


def crown(head, hat):
    style = SETTINGS['crown']
    around = np.linspace(-180, 180, 240, endpoint=False)
    # a ring that is high over the forehead and low at the back of the head
    at, height = zip(*style['ring'])
    elevation = np.interp(np.abs(around), at, height)
    ring = head.direction(around, elevation)
    ring = unit(smooth(ring, 40, closed=True))
    start = roots(head, SETTINGS['capHairs'])
    # every hair is combed to the braid, a little towards the back
    nearest = (start @ ring.T).argmax(1)
    azimuth = np.degrees(np.arctan2(ring[nearest, 0], ring[nearest, 1]))
    azimuth = azimuth + np.sign(azimuth) * style['combBack'] * (1 - np.abs(azimuth) / 180)
    target = head.direction(azimuth, np.interp(np.abs(azimuth), at, height))
    target = unit(target + RANDOM.normal(0, 0.03, target.shape))
    strands = [cap(head, start, target, style)]
    # under a hat the low part at the back of the head stays to be seen
    line = head.surface(ring, style['offset'])
    line = smooth(line, 20, closed=True)
    outward = unit(line - head.centre)
    strands.append(braid(line, outward, style['hairs'], style['width'], style['period'], closed=True))
    return strands


def short(head, hat):
    """Short hair combed flat downwards, worn in place of bulky styles under a hat"""
    style = SETTINGS['short']
    start = roots(head, SETTINGS['capHairs'])
    azimuth = np.degrees(np.arctan2(start[:, 0], start[:, 1]))
    elevation = np.degrees(np.arcsin(start[:, 2]))
    reach = RANDOM.uniform(*style['length'], len(start))
    target = head.direction(azimuth + RANDOM.normal(0, 5, len(start)), elevation - reach)
    strands = [cap(head, start, target, style)]
    locks = style['locks'].get(head.person)
    if locks:
        # locks over the ears and the nape, so that a woman under a hat does not look bald
        for around in np.linspace(locks['from'], 360 - locks['from'], locks['count']):
            top = head.surface(head.direction(np.array([around]), locks['elevation']), 0.5)[0]
            drop = locks['length'] * RANDOM.uniform(0.85, 1.1)
            line = hang(head, top, [top - [0, 0, drop / 2], top - [0, 0, drop]], 0.6)
            strands.append(tuft(line, locks['hairs'], locks['radius'], [(0, 0.8), (0.5, 1), (1, 0.3)], 0.15))
    return strands


def under_rim(head, strands):
    """Only what is below the rim of a hat: a plane from over the forehead to the back of the head"""
    front = np.array([0, head.centre[1] + 9, head.eyes + SETTINGS['rim'][0]])
    back = np.array([0, head.centre[1] - 9, head.eyes + SETTINGS['rim'][1]])
    normal = unit(np.cross(front - back, np.array([-1.0, 0, 0])))
    if normal[2] < 0:
        normal = -normal
    out = []
    for group in strands:
        above = ((group - back) @ normal) > 0
        kept = [hair[~a] for hair, a in zip(group, above) if (~a).sum() > 2]
        out.append(kept)
    return out


def write(file, strands):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    curve = bpy.data.curves.new('hair', 'CURVE')
    curve.dimensions = '3D'
    curve.bevel_depth = SETTINGS['width'] / 2
    for group in strands:
        for hair in group:
            spline = curve.splines.new('POLY')
            spline.points.add(len(hair) - 1)
            co = np.ones((len(hair), 4), np.float32)
            co[:, :3] = hair
            spline.points.foreach_set('co', co.ravel())
            radius = np.full(len(hair), SETTINGS['width'] / 2, np.float32)
            radius[-2:] *= (0.6, 0.25)
            spline.points.foreach_set('radius', radius)
    item = bpy.data.objects.new('hair', curve)
    bpy.context.collection.objects.link(item)
    bpy.ops.wm.alembic_export(filepath=str(file), global_scale=1.0, curves_as_mesh=False, export_hair=False)


def main():
    body, out = sys.argv[sys.argv.index('--') + 1:][:2]
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    head = Head(body)
    # the folder is named after the person
    head.person = out.name
    print('BRAIDS head: eyes', round(head.eyes, 1), 'top', round(head.top, 1), 'middle y', round(head.centre[1], 1))
    for name, make, variants in (('crown', crown, (False, True)), ('plaits', plaits, (False, True)),
                                 ('tail', ponytail, (False, True)), ('short', short, (True,))):
        for hat in variants:
            strands = make(head, hat)
            if hat:
                strands = under_rim(head, strands)
            file = out / f'{name}{"_hat" if hat else ""}.abc'
            write(file, strands)
            print('BRAIDS', file.name, sum(len(g) for g in strands), 'hairs',
                  sum(len(h) for g in strands for h in g), 'points')


main()
