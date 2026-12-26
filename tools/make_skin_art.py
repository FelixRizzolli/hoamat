"""Draw the own tattoo, face paint and skin mark masks of the character.

    python make_skin_art.py <out folder> [sheet.png]

White is ink. Every design is drawn here from code, without letters or symbols of any movement or
brand, so the pictures can be rebuilt at any time and are not kept in git.
"""

import math
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter

SIZE = 512
OVER = 4
BIG = SIZE * OVER


class Art:
    """A square drawing with coordinates from -1 to 1, y down"""

    def __init__(self, seed):
        self.image = Image.new('L', (BIG, BIG), 0)
        self.draw = ImageDraw.Draw(self.image)
        self.random = np.random.default_rng(seed)

    def p(self, x, y):
        return ((x * 0.5 + 0.5) * BIG, (y * 0.5 + 0.5) * BIG)

    def poly(self, points, value=255):
        self.draw.polygon([self.p(*q) for q in points], fill=value)

    def dot(self, x, y, r, value=255):
        cx, cy = self.p(x, y)
        r *= BIG / 2
        self.draw.ellipse([cx - r, cy - r, cx + r, cy + r], fill=value)

    def line(self, points, width, end=None, value=255):
        """A stroke through the points, whose width goes from width to end"""
        end = width if end is None else end
        lengths = [math.dist(a, b) for a, b in zip(points, points[1:])]
        total, done = sum(lengths) or 1, 0
        for (a, b), length in zip(zip(points, points[1:]), lengths):
            steps = max(int(length * BIG / 3), 1)
            for i in range(steps + 1):
                t = i / steps
                w = width + (end - width) * (done + length * t) / total
                self.dot(a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, w / 2, value)
            done += length

    def needle(self, points, width, value=255):
        """A stroke that runs out to a fine point at both ends"""
        half = len(points) // 2
        self.line(points[:half + 1], width * 0.25, width, value)
        self.line(points[half:], width, width * 0.2, value)

    def curve(self, p0, p1, p2, p3, width, end=None, value=255):
        self.line(bezier(p0, p1, p2, p3), width, end, value)

    def circle(self, x, y, r, width, start=0, stop=360, value=255):
        self.line([(x + r * math.cos(math.radians(a)), y + r * math.sin(math.radians(a)))
                   for a in np.linspace(start, stop, int(abs(stop - start) / 3) + 2)], width, value=value)

    def stipple(self, points, shade, count, radius=0.006):
        """Dot work inside a polygon; shade(x, y) from 0 to 1 is how dense it is"""
        mask = Image.new('L', (BIG, BIG), 0)
        ImageDraw.Draw(mask).polygon([self.p(*q) for q in points], fill=255)
        inside = np.asarray(mask)
        xs, ys = [q[0] for q in points], [q[1] for q in points]
        for _ in range(count):
            x, y = self.random.uniform(min(xs), max(xs)), self.random.uniform(min(ys), max(ys))
            px, py = self.p(x, y)
            if 0 <= px < BIG and 0 <= py < BIG and inside[int(py), int(px)] and self.random.random() < shade(x, y):
                self.dot(x, y, radius * self.random.uniform(0.7, 1.25))

    def shade_fill(self, points, shade, strength=200):
        """Soft grey wash inside a polygon; shade(x, y) takes arrays"""
        mask = Image.new('L', (BIG, BIG), 0)
        ImageDraw.Draw(mask).polygon([self.p(*q) for q in points], fill=255)
        axis = np.linspace(-1, 1, BIG)
        x, y = np.meshgrid(axis, axis)
        wash = np.clip(shade(x, y), 0, 1) * strength * (np.asarray(mask) > 0)
        self.image = ImageChops.lighter(self.image, Image.fromarray(wash.astype(np.uint8)))
        self.draw = ImageDraw.Draw(self.image)

    def done(self):
        return self.image.resize((SIZE, SIZE), Image.LANCZOS)


def bezier(p0, p1, p2, p3, steps=40):
    t = np.linspace(0, 1, steps)[:, None]
    p = [np.array(q, float) for q in (p0, p1, p2, p3)]
    out = (1 - t) ** 3 * p[0] + 3 * (1 - t) ** 2 * t * p[1] + 3 * (1 - t) * t ** 2 * p[2] + t ** 3 * p[3]
    return [tuple(q) for q in out]


def turn(points, angle, centre=(0, 0), scale=1.0):
    c, s = math.cos(angle), math.sin(angle)
    return [(centre[0] + scale * (x * c - y * s), centre[1] + scale * (x * s + y * c)) for x, y in points]


def mirror(points):
    return [(-x, y) for x, y in points]


def leaf(art, base, tip, width, vein=True, shade=True, line=0.012):
    """A pointed leaf from base to tip"""
    bx, by = base
    dx, dy = tip[0] - bx, tip[1] - by
    nx, ny = -dy * width, dx * width
    one = bezier(base, (bx + dx * 0.3 + nx, by + dy * 0.3 + ny), (bx + dx * 0.7 + nx * 0.7, by + dy * 0.7 + ny * 0.7), tip)
    two = bezier(base, (bx + dx * 0.3 - nx, by + dy * 0.3 - ny), (bx + dx * 0.7 - nx * 0.7, by + dy * 0.7 - ny * 0.7), tip)
    if shade:
        art.stipple(two + [base], lambda x, y: 0.75 - 0.6 * math.dist((x, y), base) / math.hypot(dx, dy), int(9000 * math.hypot(dx, dy) ** 2 * width * 4) + 60)
    art.line(one, line, line * 0.5)
    art.line(two, line, line * 0.5)
    if vein:
        art.line([base, (bx + dx * 0.85, by + dy * 0.85)], line * 0.8, 0.003)
        for t in (0.25, 0.45, 0.65):
            for side in (1, -1):
                art.line([(bx + dx * t, by + dy * t),
                          (bx + dx * (t + 0.16) + side * nx * 0.55 * (1 - t * 0.5), by + dy * (t + 0.16) + side * ny * 0.55 * (1 - t * 0.5))],
                         line * 0.55, 0.002)


# ---------------------------------------------------------------- mountains and plants

def ridge(art, base, peaks, shade=2600):
    """Peaks as (x, y) with their slopes down to a base line, shaded on the right"""
    for x, y, half in peaks:
        left, right = (x - half, base), (x + half, base)
        face_l = [(x, y), (x - half * 0.22, y + (base - y) * 0.2), (x - half * 0.35, y + (base - y) * 0.42),
                  (x - half * 0.7, y + (base - y) * 0.68), left]
        face_r = [(x, y), (x + half * 0.18, y + (base - y) * 0.25), (x + half * 0.42, y + (base - y) * 0.4),
                  (x + half * 0.62, y + (base - y) * 0.7), right]
        art.poly(face_l + face_r[::-1], 0)
        crest = [(x, y), (x + half * 0.04, y + (base - y) * 0.22), (x - half * 0.1, y + (base - y) * 0.45),
                 (x + half * 0.08, y + (base - y) * 0.68), (x - half * 0.02, base)]
        art.stipple(face_r + crest[::-1], lambda px, py: 0.95 - 0.7 * (py - y) / (base - y), shade)
        for i in range(7):
            t = art.random.uniform(0.12, 0.7)
            sx = x + half * art.random.uniform(-0.6, 0.1) * t
            art.line([(sx, y + (base - y) * t), (sx - half * 0.1, y + (base - y) * (t + 0.18))], 0.008, 0.002)
        art.line(face_l, 0.02, 0.008)
        art.line(face_r, 0.02, 0.008)
        art.line(crest, 0.012, 0.003)


def peaks(a):
    ridge(a, 0.42, [(-0.45, -0.18, 0.5), (0.45, -0.1, 0.5), (0.0, -0.52, 0.6)])
    for i, y in enumerate((0.5, 0.58, 0.65)):
        a.line([(-0.75 + i * 0.16, y), (0.75 - i * 0.16, y)], 0.014 - i * 0.003)


def peak_sun(a):
    a.circle(0, 0, 0.82, 0.03)
    a.circle(0, 0, 0.74, 0.008)
    for angle in range(200, 341, 10):
        r = math.radians(angle)
        a.line([(0.28 + 0.2 * math.cos(r), -0.34 + 0.2 * math.sin(r)), (0.28 + 0.3 * math.cos(r), -0.34 + 0.3 * math.sin(r))], 0.014, 0.004)
    a.circle(0.28, -0.34, 0.15, 0.015)
    ridge(a, 0.36, [(-0.3, -0.24, 0.42), (0.28, -0.05, 0.4)], 1800)
    a.line([(-0.72, 0.36), (0.72, 0.36)], 0.02)
    for i, y in enumerate((0.45, 0.53, 0.61)):
        half = math.sqrt(0.7 ** 2 - y ** 2) - 0.06 - i * 0.03
        a.line([(-half, y), (half, y)], 0.012)


def pine(a, x, base, height):
    a.line([(x, base), (x, base - height)], 0.014, 0.004)
    for i in range(11):
        t = i / 11
        y = base - height * (0.12 + 0.86 * t)
        w = height * 0.24 * (1 - t) + 0.015
        for side in (-1, 1):
            tip = (x + side * w * a.random.uniform(0.8, 1.15), y + w * 0.45)
            a.curve((x, y - 0.01), (x + side * w * 0.4, y), (x + side * w * 0.7, y + w * 0.3), tip, 0.028 * (1 - t * 0.6), 0.003)
            a.line([(x, y + 0.012), (x + side * w * 0.6, y + w * 0.42)], 0.012, 0.002)


def pines(a):
    for x, h in ((-0.55, 0.7), (-0.25, 1.05), (0.08, 1.35), (0.4, 0.9), (0.66, 0.6)):
        pine(a, x, 0.6, h)
    a.line([(-0.82, 0.63), (0.86, 0.63)], 0.016, 0.006)
    a.line([(-0.55, 0.7), (0.55, 0.7)], 0.008, 0.003)


def edelweiss_head(a, x, y, size, turn_by=0.0):
    for count, reach, width, offset in ((9, 1.0, 0.16, 0.0), (7, 0.66, 0.2, 0.4)):
        for i in range(count):
            angle = turn_by + offset + i * 2 * math.pi / count
            length = size * reach * (1 + 0.12 * math.sin(i * 2.7))
            base = (x + math.cos(angle) * size * 0.17, y + math.sin(angle) * size * 0.17)
            tip = (x + math.cos(angle) * length, y + math.sin(angle) * length)
            dx, dy = tip[0] - base[0], tip[1] - base[1]
            nx, ny = -dy * width * 1.3, dx * width * 1.3
            one = bezier(base, (base[0] + dx * 0.2 + nx, base[1] + dy * 0.2 + ny), (base[0] + dx * 0.75 + nx, base[1] + dy * 0.75 + ny), tip)
            two = bezier(base, (base[0] + dx * 0.2 - nx, base[1] + dy * 0.2 - ny), (base[0] + dx * 0.75 - nx, base[1] + dy * 0.75 - ny), tip)
            a.poly(one + two[::-1], 0)
            a.stipple(one + two[::-1], lambda px, py: max(0.0, 0.85 - 2.0 * math.dist((px, py), base) / length), int(4500 * size * size) + 40, 0.0055)
            a.line(one, 0.012, 0.006)
            a.line(two, 0.012, 0.006)
            # the woolly hairs
            for k in (-0.45, 0.45):
                a.line([(base[0] + dx * 0.25 + nx * k, base[1] + dy * 0.25 + ny * k), (base[0] + dx * 0.62 + nx * k * 0.7, base[1] + dy * 0.62 + ny * k * 0.7)], 0.006, 0.002)
    a.dot(x, y, size * 0.22, 0)
    for i in range(7):
        angle = i * 2 * math.pi / 6 + turn_by
        r = 0 if i == 6 else size * 0.13
        cx, cy = x + math.cos(angle) * r, y + math.sin(angle) * r
        a.circle(cx, cy, size * 0.065, 0.009)
        for _ in range(9):
            a.dot(cx + a.random.uniform(-1, 1) * size * 0.04, cy + a.random.uniform(-1, 1) * size * 0.04, 0.006)


def edelweiss(a):
    edelweiss_head(a, 0, 0, 0.82, 0.2)


def edelweiss_branch(a):
    a.curve((-0.1, 0.88), (0.0, 0.5), (-0.05, 0.2), (0.02, -0.32), 0.03, 0.018)
    a.curve((-0.03, 0.45), (0.2, 0.35), (0.35, 0.2), (0.45, 0.06), 0.02, 0.012)
    a.curve((-0.04, 0.62), (-0.2, 0.5), (-0.36, 0.45), (-0.46, 0.34), 0.02, 0.012)
    leaf(a, (-0.05, 0.75), (-0.55, 0.62), 0.22)
    leaf(a, (0.0, 0.6), (0.52, 0.55), 0.2)
    leaf(a, (-0.02, 0.28), (-0.38, 0.0), 0.2)
    edelweiss_head(a, 0.02, -0.45, 0.46, 0.1)
    edelweiss_head(a, 0.52, -0.02, 0.28, 0.6)
    edelweiss_head(a, -0.52, 0.26, 0.24, 1.1)


def gentian_bell(a, x, y, size, angle):
    def at(points):
        return turn(points, angle, (x, y), size)
    lobes = [(-0.28, -0.55), (-0.34, -0.86), (-0.14, -0.66), (0.0, -0.98), (0.14, -0.66), (0.34, -0.86), (0.28, -0.55)]
    left = bezier((-0.06, 0.35), (-0.32, 0.15), (-0.18, -0.3), (-0.28, -0.55))
    right = bezier((0.28, -0.55), (0.18, -0.3), (0.32, 0.15), (0.06, 0.35))
    shape = at(left + lobes + right)
    a.poly(shape, 0)
    a.stipple(shape, lambda px, py: 0.25 + 0.7 * max(0, math.dist((px, py), at([(0.3, -0.5)])[0]) < size * 0.75), int(9000 * size * size))
    a.line(shape + [shape[0]], 0.016)
    for k in (-0.12, 0.0, 0.12):
        a.line(at(bezier((k * 0.4, 0.3), (k * 1.6, 0.0), (k, -0.35), (k * 1.3, -0.62))), 0.01, 0.003)
    for side in (-1, 1):
        a.line(at([(side * 0.05, 0.35), (side * 0.2, 0.12), (side * 0.26, -0.02)]), 0.018, 0.003)


def gentian(a):
    a.curve((0.0, 0.92), (0.05, 0.6), (-0.05, 0.4), (0.0, 0.25), 0.03, 0.022)
    a.curve((0.01, 0.6), (0.2, 0.5), (0.34, 0.35), (0.38, 0.18), 0.02, 0.016)
    leaf(a, (0.0, 0.88), (-0.55, 0.45), 0.22)
    leaf(a, (0.02, 0.86), (0.55, 0.55), 0.22)
    leaf(a, (-0.01, 0.55), (-0.35, 0.28), 0.18)
    gentian_bell(a, -0.04, -0.06, 0.82, -0.12)
    gentian_bell(a, 0.45, -0.02, 0.48, 0.45)


def vine_leaf_shape(a, x, y, size, angle):
    half = [(0.0, 0.62), (0.22, 0.78), (0.52, 0.66), (0.5, 0.42), (0.82, 0.3), (0.95, 0.02), (0.66, -0.02),
            (0.7, -0.34), (0.45, -0.3), (0.34, -0.62), (0.16, -0.58), (0.0, -0.92)]
    ragged = []
    for (x0, y0), (x1, y1) in zip(half, half[1:]):
        for i in range(4):
            t = i / 4
            jag = 0.035 * (i % 2)
            ragged.append((x0 + (x1 - x0) * t + jag, y0 + (y1 - y0) * t))
    ragged.append(half[-1])
    outline = turn([(0, 0.45)] + ragged + mirror(ragged)[::-1] + [(0, 0.45)], angle, (x, y), size)
    a.poly(outline, 0)
    heart = turn([(0, 0.45)], angle, (x, y), size)[0]
    a.stipple(outline, lambda px, py: 0.8 - 1.5 * math.dist((px, py), heart) / size, int(8000 * size * size))
    a.line(outline, 0.013)
    for tip in ((0.0, -0.75), (0.62, -0.22), (-0.62, -0.22), (0.78, 0.15), (-0.78, 0.15), (0.4, 0.62), (-0.4, 0.62)):
        points = turn([(0, 0.45), (tip[0] * 0.45, 0.45 + (tip[1] - 0.45) * 0.55), tip], angle, (x, y), size)
        a.line(points, 0.012, 0.003)
    a.line(turn([(0, 0.45), (0.02, 0.75), (-0.08, 0.98)], angle, (x, y), size), 0.022, 0.012)


def bunch(a, x, y, size):
    a.line([(x, y - size * 0.95), (x + size * 0.05, y - size * 0.62)], 0.022, 0.016)
    rows = [[-0.42, -0.14, 0.14, 0.42], [-0.3, 0.0, 0.3], [-0.42, -0.14, 0.14, 0.42], [-0.28, 0.02, 0.3], [-0.14, 0.14], [0.0, 0.22], [0.08]]
    for row, offsets in enumerate(rows):
        for offset in offsets[::-1]:
            cx = x + size * (offset + a.random.uniform(-0.03, 0.03))
            cy = y + size * (-0.55 + row * 0.24 + a.random.uniform(-0.03, 0.03))
            r = size * 0.155
            a.dot(cx, cy, r, 0)
            ring = [(cx + r * math.cos(t), cy + r * math.sin(t)) for t in np.linspace(0, 2 * math.pi, 24)]
            a.stipple(ring, lambda px, py: math.dist((px, py), (cx - r * 0.45, cy - r * 0.45)) / r - 0.55, int(12000 * r * r * 4) + 30, 0.0055)
            a.circle(cx, cy, r, 0.01)
            a.circle(cx, cy, r * 0.62, 0.008, 195, 250)


def tendril(a, x, y, size, direction):
    points = []
    for i in range(70):
        t = i / 69
        r = size * (1 - t) * 0.55
        angle = direction + t * 9
        points.append((x + size * t * math.cos(direction) + r * math.cos(angle), y + size * t * math.sin(direction) + r * math.sin(angle)))
    a.line([(x, y)] + points, 0.012, 0.004)


def grapes(a):
    a.curve((-0.85, -0.62), (-0.3, -0.85), (0.3, -0.5), (0.85, -0.66), 0.045, 0.025)
    vine_leaf_shape(a, -0.45, -0.3, 0.4, -0.5)
    vine_leaf_shape(a, 0.5, -0.28, 0.36, 0.55)
    bunch(a, 0.02, 0.18, 0.68)
    tendril(a, 0.3, -0.6, 0.34, 0.9)
    tendril(a, -0.2, -0.68, 0.3, 2.3)


def vine_leaf(a):
    vine_leaf_shape(a, 0, -0.04, 0.86, 0)


def grapevine_band(a):
    """A wreath for round the arm or leg: it tiles left to right"""
    y = [0.14 * math.sin(math.pi * (x + 1) * 2) for x in np.linspace(-1, 1, 120)]
    a.line(list(zip(np.linspace(-1, 1, 120), y)), 0.035)
    a.line(list(zip(np.linspace(-1, 1, 120), [-v for v in y])), 0.014)
    for i, x in enumerate((-0.75, -0.25, 0.25, 0.75)):
        up = 1 if i % 2 == 0 else -1
        vine_leaf_shape(a, x - 0.08, up * -0.24, 0.19, 0.4 * up + (math.pi if up < 0 else 0))
        bunch(a, x + 0.17, up * 0.25, 0.17)
        tendril(a, x + 0.08, up * -0.1, 0.16, -up * 1.1)


# ---------------------------------------------------------------- animals

def horn(a, side):
    outer = bezier((0.13 * side, -0.22), (0.24 * side, -0.85), (0.8 * side, -1.0), (0.9 * side, -0.3), 60)
    inner = bezier((0.03 * side, -0.2), (0.08 * side, -0.62), (0.62 * side, -0.86), (0.9 * side, -0.3), 60)
    shape = outer + inner[::-1]
    a.poly(shape, 0)
    a.stipple(shape, lambda x, y: 0.55, 2600)
    a.line(outer, 0.02, 0.008)
    a.line(inner, 0.018, 0.008)
    for i in range(3, 54, 4):
        o, n = outer[i], inner[i]
        mid = ((o[0] + n[0]) / 2 + 0.01 * side, (o[1] + n[1]) / 2 - 0.035)
        width = max(0.038 * (1 - i / 60), 0.012)
        a.line([n, mid, o], width * 0.6, width)
        a.dot(o[0], o[1], width * 0.75)


def ibex_head(a):
    horn(a, 1)
    horn(a, -1)
    ear = [(0.19, -0.1), (0.46, -0.17), (0.56, -0.08), (0.36, 0.04), (0.21, 0.04)]
    for points in (ear, mirror(ear)):
        a.line(points, 0.02, 0.008)
        a.stipple(points, lambda x, y: 0.8 - abs(x) , 700)
    half = [(0.0, -0.26), (0.14, -0.24), (0.23, -0.08), (0.21, 0.12), (0.13, 0.32), (0.12, 0.47), (0.07, 0.55), (0.0, 0.56)]
    face = half + mirror(half)[::-1]
    a.poly(face, 0)
    a.stipple(face, lambda x, y: abs(x) * 3.2 - 0.15 + 0.25 * (y < -0.12), 6500, 0.0055)
    a.line(face + [face[0]], 0.02)
    for s in (1, -1):
        a.poly([(s * 0.09, -0.02), (s * 0.16, -0.045), (s * 0.2, -0.005), (s * 0.14, 0.015)])
        a.curve((s * 0.05, -0.06), (s * 0.12, -0.1), (s * 0.19, -0.09), (s * 0.23, -0.03), 0.018, 0.006)
        a.curve((s * 0.035, -0.02), (s * 0.05, 0.14), (s * 0.04, 0.28), (s * 0.035, 0.4), 0.01, 0.006)
        a.poly([(s * 0.02, 0.43), (s * 0.075, 0.39), (s * 0.085, 0.43), (s * 0.04, 0.465)])
        for k in range(5):
            x = s * (0.12 - k * 0.022)
            a.curve((x, 0.5 + k * 0.012), (x * 1.3, 0.62), (x * 1.1, 0.7), (x * 0.55, 0.84 - k * 0.012), 0.018, 0.002)
    a.line([(0, 0.47), (0, 0.53)], 0.01)
    a.line([(-0.05, 0.53), (0.0, 0.515), (0.05, 0.53)], 0.012)


def ibex_rock(a):
    """An ibex standing on a crag, as a solid silhouette"""
    body = [(-0.52, -0.02), (-0.3, -0.12), (0.0, -0.08), (0.18, -0.14), (0.27, -0.3), (0.33, -0.43), (0.45, -0.46),
            (0.62, -0.35), (0.6, -0.29), (0.47, -0.3), (0.44, -0.24), (0.46, -0.12), (0.4, 0.04), (0.33, 0.12),
            (0.34, 0.3), (0.38, 0.45), (0.3, 0.46), (0.26, 0.3), (0.2, 0.17), (0.02, 0.18), (-0.22, 0.14),
            (-0.3, 0.2), (-0.26, 0.34), (-0.32, 0.47), (-0.39, 0.46), (-0.35, 0.33), (-0.42, 0.22), (-0.5, 0.1)]
    a.poly(body)
    a.poly([(-0.5, -0.02), (-0.6, -0.1), (-0.55, 0.05)])
    a.line([(0.2, 0.14), (0.14, 0.32), (0.18, 0.46)], 0.05, 0.035)
    a.line([(-0.18, 0.12), (-0.12, 0.3), (-0.2, 0.46)], 0.06, 0.035)
    horns = bezier((0.4, -0.45), (0.36, -0.88), (-0.02, -0.92), (-0.16, -0.56))
    a.line(horns, 0.06, 0.012)
    a.curve((0.34, -0.44), (0.24, -0.74), (0.02, -0.76), (-0.06, -0.58), 0.04, 0.01)
    for i in range(3, 34, 4):
        x, y = horns[i]
        a.dot(x, y - 0.022 * (1 - i / 45), 0.03 * (1 - i / 45))
    a.line([(0.52, -0.3), (0.5, -0.16)], 0.03, 0.004)
    a.dot(0.45, -0.39, 0.014, 0)
    rock = [(-0.85, 0.9), (-0.6, 0.62), (-0.45, 0.5), (-0.12, 0.47), (0.12, 0.52), (0.28, 0.45), (0.46, 0.47), (0.56, 0.62), (0.66, 0.6), (0.85, 0.9)]
    a.stipple(rock, lambda x, y: 0.85 - 1.8 * (y - 0.47), 5200)
    a.line(rock, 0.02, 0.008)
    for points in ([(-0.4, 0.55), (-0.3, 0.68), (-0.42, 0.82)], [(0.1, 0.55), (0.0, 0.7), (0.08, 0.86)], [(0.42, 0.52), (0.36, 0.66), (0.5, 0.8)]):
        a.line(points, 0.012, 0.003)


def feather_shape(a, root, tip, width, bend=0.08, line=0.008, dark=0.5):
    """One wing or tail feather with its shaft and barbs"""
    dx, dy = tip[0] - root[0], tip[1] - root[1]
    nx, ny = -dy, dx
    spine = bezier(root, (root[0] + dx * 0.35 + nx * bend, root[1] + dy * 0.35 + ny * bend),
                   (root[0] + dx * 0.7 + nx * bend, root[1] + dy * 0.7 + ny * bend), tip, 30)
    sides = []
    for s in (1, -1):
        length = math.hypot(dx, dy)
        sides.append([(x + s * nx / length * width * math.sin(math.pi * min(i / 29 * 0.92 + 0.06, 1)) ** 0.6,
                       y + s * ny / length * width * math.sin(math.pi * min(i / 29 * 0.92 + 0.06, 1)) ** 0.6)
                      for i, (x, y) in enumerate(spine)])
    shape = sides[0] + sides[1][::-1]
    a.poly(shape, 0)
    a.stipple(shape, lambda x, y: dark * (0.25 + 0.95 * math.dist((x, y), root) / math.hypot(dx, dy)), int(30000 * math.hypot(dx, dy) * width) + 30, 0.0052)
    a.line(sides[0], line, line * 0.6)
    a.line(sides[1], line, line * 0.6)
    a.line(spine, line * 1.3, line * 0.3)
    for i in range(4, 27, 3):
        for side in sides:
            a.line([spine[i - 2], side[i]], line * 0.45, 0.002)
    return spine


def feather(a):
    feather_shape(a, (-0.5, 0.75), (0.55, -0.82), 0.24, 0.1, 0.012, 0.75)
    a.curve((-0.5, 0.75), (-0.58, 0.85), (-0.62, 0.9), (-0.68, 0.93), 0.016, 0.008)


def eagle(a):
    for s in (1, -1):
        # primaries spread like fingers, then secondaries along the arm
        for i, (tip, width) in enumerate((((0.62, -0.78), 0.05), ((0.8, -0.66), 0.055), ((0.93, -0.5), 0.06), ((0.98, -0.3), 0.06), ((0.96, -0.1), 0.06), ((0.88, 0.07), 0.058))):
            feather_shape(a, (s * (0.42 + i * 0.015), -0.24 + i * 0.025), (s * tip[0], tip[1]), width, 0.08 * s, 0.009, 0.8)
        for i in range(5):
            x = 0.4 - i * 0.068
            feather_shape(a, (s * x, -0.17 + i * 0.012), (s * (x + 0.2 - i * 0.035), 0.24 + i * 0.012), 0.047, 0.02 * s, 0.008, 0.6)
        arm = bezier((s * 0.08, -0.12), (s * 0.18, -0.34), (s * 0.34, -0.44), (s * 0.54, -0.38))
        cover = arm + [(s * 0.46, -0.16), (s * 0.32, -0.06), (s * 0.1, 0.02)]
        a.poly(cover, 0)
        a.stipple(cover, lambda x, y: 0.75, 2800)
        a.line(arm, 0.028, 0.012)
        for row, y in enumerate((-0.2, -0.11)):
            for k in range(6 - row):
                x = 0.13 + k * 0.065 + row * 0.03
                a.circle(s * x, y - k * 0.022 - 0.005, 0.038, 0.009, 20, 160)
    for i, x in enumerate((-0.2, -0.1, 0.1, 0.2, 0.0)):
        feather_shape(a, (x * 0.25, 0.26), (x, 0.78 + 0.08 * (x == 0)), 0.052, 0, 0.009, 0.85)
    body = [(-0.09, -0.3), (0.09, -0.3), (0.14, -0.05), (0.11, 0.24), (0.0, 0.34), (-0.11, 0.24), (-0.14, -0.05)]
    a.poly(body, 0)
    a.stipple(body, lambda x, y: 0.25 + abs(x) * 5, 1900)
    a.line(body[1:-0 or None], 0.016)
    for row in range(5):
        for k in range(-1, 2):
            a.circle(k * 0.06 + (row % 2) * 0.03, -0.1 + row * 0.072, 0.034, 0.008, 25, 155)
    head = [(-0.085, -0.28), (-0.1, -0.45), (-0.04, -0.56), (0.08, -0.56), (0.15, -0.49), (0.11, -0.44), (0.07, -0.38), (0.09, -0.28)]
    a.poly(head, 0)
    a.line(head, 0.02)
    a.poly([(0.1, -0.53), (0.21, -0.48), (0.22, -0.38), (0.18, -0.43), (0.11, -0.44)])
    a.dot(0.045, -0.49, 0.019)
    a.line([(-0.0, -0.52), (0.1, -0.515)], 0.014, 0.006)
    a.stipple(head, lambda x, y: (y + 0.45) * 3, 500)
    for s in (1, -1):
        a.line([(s * 0.07, 0.24), (s * 0.13, 0.36)], 0.035, 0.022)
        for dx in (-0.05, 0.02, 0.07):
            a.curve((s * 0.13, 0.36), (s * (0.13 + dx), 0.38), (s * (0.13 + dx * 1.2), 0.42), (s * (0.12 + dx), 0.46), 0.018, 0.003)


def antlers(a):
    for s in (1, -1):
        beam = bezier((s * 0.1, 0.45), (s * 0.45, 0.3), (s * 0.8, -0.15), (s * 0.55, -0.85), 60)
        a.line(beam, 0.085, 0.012)
        for at, end, c in ((6, (0.34, 0.62), (0.3, 0.45)), (20, (0.16, -0.14), (0.3, 0.14)), (34, (0.32, -0.55), (0.45, -0.3)), (47, (0.95, -0.68), (0.82, -0.4))):
            x, y = beam[at]
            a.curve((x, y), (s * c[0], c[1]), (s * end[0], end[1] + 0.08), (s * end[0], end[1]), 0.055, 0.008)
        a.line(beam[4:44], 0.016, 0.004, value=0)
    a.circle(0.0, 0.5, 0.11, 0.022)
    edelweiss_head(a, 0.0, 0.5, 0.22)


def chough(a):
    """Two mountain birds over a far ridge"""
    def bird(x, y, size, angle):
        wing = [(0.0, -0.02), (0.18, -0.2), (0.45, -0.3), (0.95, -0.28), (0.82, -0.22), (0.92, -0.17), (0.76, -0.14),
                (0.85, -0.08), (0.62, -0.07), (0.4, 0.02), (0.18, 0.08), (0.08, 0.14), (0.14, 0.38), (0.0, 0.3)]
        a.poly(turn(wing + mirror(wing)[::-1], angle, (x, y), size))
        head = turn([(0, -0.1)], angle, (x, y), size)[0]
        a.dot(head[0], head[1], size * 0.1)
        a.poly(turn([(-0.04, -0.18), (0.0, -0.3), (0.04, -0.18)], angle, (x, y), size))
    bird(-0.16, -0.28, 0.66, -0.2)
    bird(0.45, 0.14, 0.34, 0.35)
    a.line([(-0.9, 0.72), (-0.55, 0.45), (-0.4, 0.55), (-0.12, 0.33), (0.1, 0.6), (0.36, 0.48), (0.62, 0.66), (0.9, 0.55)], 0.018, 0.008)


def butterfly(a):
    for s in (1, -1):
        upper = bezier((s * 0.05, -0.1), (s * 0.3, -0.75), (s * 0.95, -0.85), (s * 0.85, -0.42)) + bezier((s * 0.85, -0.42), (s * 0.75, -0.05), (s * 0.4, 0.02), (s * 0.05, 0.0))
        lower = bezier((s * 0.05, 0.04), (s * 0.55, 0.02), (s * 0.75, 0.3), (s * 0.52, 0.55)) + bezier((s * 0.52, 0.55), (s * 0.3, 0.75), (s * 0.12, 0.4), (s * 0.04, 0.2))
        for shape, ends in ((upper, ((0.72, -0.62), (0.8, -0.38), (0.62, -0.18), (0.5, -0.55))), (lower, ((0.55, 0.22), (0.5, 0.48), (0.28, 0.52)))):
            a.stipple(shape, lambda x, y: math.hypot(x, y) * 1.5 - 0.55, 5000)
            a.line(shape + [shape[0]], 0.022)
            for end in ends:
                a.curve((s * 0.05, 0.0), (s * end[0] * 0.3, end[1] * 0.3), (s * end[0] * 0.7, end[1] * 0.75), (s * end[0], end[1]), 0.016, 0.004)
                a.circle(s * end[0] * 0.92, end[1] * 0.92, 0.035, 0.01)
        a.curve((s * 0.02, -0.32), (s * 0.08, -0.55), (s * 0.18, -0.65), (s * 0.26, -0.68), 0.014, 0.008)
        a.dot(s * 0.27, -0.685, 0.025)
    a.dot(0, -0.3, 0.055)
    a.line([(0, -0.24), (0, -0.02)], 0.09, 0.075)
    a.line([(0, 0.0), (0, 0.45)], 0.07, 0.015)


def snake(a):
    spine = []
    for i in range(400):
        t = i / 399
        spine.append((0.45 * math.sin(t * math.pi * 3.0) * (0.55 + 0.45 * t), -0.62 + 1.5 * t))
    width = [0.075 * min(1, 0.55 + i / 60) * (1 - max(0, i - 180) / 225) + 0.006 for i in range(400)]
    left, right = [], []
    for i, (x, y) in enumerate(spine):
        x0, y0 = spine[max(i - 1, 0)]
        x1, y1 = spine[min(i + 1, 399)]
        n = math.hypot(x1 - x0, y1 - y0)
        nx, ny = -(y1 - y0) / n, (x1 - x0) / n
        left.append((x + nx * width[i], y + ny * width[i]))
        right.append((x - nx * width[i], y - ny * width[i]))
    a.line(left, 0.016, 0.006)
    a.line(right, 0.016, 0.006)
    for i in range(10, 380, 11):
        x, y = spine[i]
        w = width[i]
        a.line([left[i - 6], (x, y + w * 0.1), right[i - 6]], 0.009)
        a.line([left[i], (x, y + w * 0.5)], 0.007, 0.003)
        a.dot(x, y - w * 0.15, w * 0.24)
    hx, hy = spine[0]
    head = [(hx - 0.075, hy), (hx - 0.11, hy - 0.11), (hx - 0.05, hy - 0.23), (hx + 0.02, hy - 0.25), (hx + 0.08, hy - 0.13), (hx + 0.07, hy)]
    a.poly(head, 0)
    a.line(head, 0.018)
    a.dot(hx - 0.045, hy - 0.12, 0.022)
    a.dot(hx + 0.035, hy - 0.125, 0.022)
    a.line([(hx - 0.01, hy - 0.25), (hx - 0.02, hy - 0.33), (hx - 0.07, hy - 0.37)], 0.012, 0.004)
    a.line([(hx - 0.02, hy - 0.33), (hx + 0.02, hy - 0.39)], 0.01, 0.004)


def lizard(a):
    spine = bezier((0.0, -0.55), (0.04, -0.2), (-0.1, 0.1), (0.0, 0.3)) + bezier((0.0, 0.3), (0.12, 0.6), (0.45, 0.62), (0.4, 0.38)) + bezier((0.4, 0.38), (0.36, 0.22), (0.2, 0.24), (0.2, 0.34))
    widths = np.interp(np.arange(len(spine)), [0, 10, 25, 40, 75, 119], [0.1, 0.17, 0.2, 0.1, 0.045, 0.008])
    for (x, y), w in zip(spine, widths):
        a.dot(x, y, w / 2)
    a.poly([(-0.07, -0.56), (-0.085, -0.66), (0.0, -0.8), (0.085, -0.66), (0.07, -0.56)])
    for s in (1, -1):
        for y, out, up in ((-0.34, 0.3, -0.2), (0.14, 0.3, 0.2)):
            elbow = (s * out * 0.8, y - up * 0.1)
            foot = (s * out, y + up)
            a.line([(s * 0.05, y), elbow], 0.085, 0.055)
            a.line([elbow, foot], 0.055, 0.035)
            for k in range(4):
                angle = math.atan2(up, s * 0.6) + (k - 1.5) * 0.55
                toe = (foot[0] + 0.11 * math.cos(angle), foot[1] + 0.11 * math.sin(angle))
                a.line([foot, toe], 0.026, 0.012)
                a.dot(toe[0], toe[1], 0.014)
        a.dot(s * 0.04, -0.66, 0.016, 0)
    a.line(spine[2:80], 0.016, 0.008, value=0)
    for i in range(8, 60, 7):
        x, y = spine[i]
        a.line([(x - 0.06, y - 0.012), (x, y + 0.02), (x + 0.06, y - 0.012)], 0.012, value=0)


# ---------------------------------------------------------------- ornaments

def compass(a):
    """A rose of the winds, without letters"""
    for i in range(8):
        angle = i * math.pi / 4 - math.pi / 2
        length = 0.92 if i % 2 == 0 else 0.55
        tip = (math.cos(angle) * length, math.sin(angle) * length)
        for s in (1, -1):
            side = (math.cos(angle + s * math.pi / 4) * 0.15, math.sin(angle + s * math.pi / 4) * 0.15)
            a.poly([(0, 0), side, tip], 0)
            if s > 0:
                a.poly([(0, 0), side, tip])
            a.line([(0, 0), side, tip, (0, 0)], 0.01)
    a.circle(0, 0, 0.62, 0.012)
    a.circle(0, 0, 0.68, 0.006)
    for i in range(72):
        angle = i * math.pi / 36
        if i % 9:
            a.line([(math.cos(angle) * 0.62, math.sin(angle) * 0.62), (math.cos(angle) * (0.66 if i % 3 else 0.68), math.sin(angle) * (0.66 if i % 3 else 0.68))], 0.006)
    a.dot(0, 0, 0.08, 0)
    a.circle(0, 0, 0.075, 0.016)
    a.dot(0, 0, 0.025)


def rose(a):
    leaf(a, (-0.2, 0.3), (-0.9, 0.62), 0.3)
    leaf(a, (0.25, 0.28), (0.9, 0.55), 0.3)
    leaf(a, (0.0, 0.38), (0.1, 0.95), 0.28)

    def petal(r, start, stop, deep, shade=True):
        outer = []
        for t in np.linspace(start, stop, 50):
            u = (t - start) / (stop - start)
            rr = r * (1 + 0.1 * math.sin(u * math.pi * 3) ** 2)
            outer.append((rr * math.cos(t), rr * math.sin(t) * 0.9 - 0.12))
        inner = []
        for t in np.linspace(stop, start, 40):
            u = (t - start) / (stop - start)
            rr = r * (1 - deep * math.sin(u * math.pi))
            inner.append((rr * math.cos(t), rr * math.sin(t) * 0.9 - 0.12))
        a.poly(outer + inner, 0)
        if shade:
            a.stipple(outer + inner, lambda x, y: 1.5 * (1 - math.hypot(x, (y + 0.12) / 0.9) / r / 1.02) / max(deep, 0.05), int(14000 * r * r * deep) + 80)
        a.line(outer, 0.015, 0.008)
        a.line(inner, 0.01, 0.003)

    for k in range(5):
        petal(0.66, k * 1.257 + 0.3, k * 1.257 + 1.85, 0.36)
    for k in range(4):
        petal(0.46, k * 1.571 + 1.0, k * 1.571 + 2.85, 0.38)
    for k in range(3):
        petal(0.3, k * 2.094 + 0.2, k * 2.094 + 2.6, 0.42)
    for k, r in enumerate((0.17, 0.11, 0.06)):
        a.circle(0.01 * k, -0.12, r, 0.014, 60 + k * 130, 310 + k * 130)


def mandala(a):
    for r, w in ((0.94, 0.008), (0.9, 0.018), (0.6, 0.01), (0.34, 0.014), (0.14, 0.012)):
        a.circle(0, 0, r, w)
    for i in range(16):
        angle = i * math.pi / 8
        leaf(a, turn([(0, 0.62)], angle)[0], turn([(0, 0.89)], angle)[0], 0.33, False, True, 0.01)
        a.dot(*turn([(0, 0.95)], angle + math.pi / 16)[0], 0.012)
    for i in range(8):
        angle = i * math.pi / 4 + math.pi / 8
        leaf(a, turn([(0, 0.15)], angle)[0], turn([(0, 0.57)], angle)[0], 0.4, True, True, 0.011)
        for k in range(3):
            a.dot(*turn([(0, 0.4 + k * 0.07)], angle + math.pi / 8)[0], 0.022 - k * 0.005)
    for i in range(10):
        a.circle(*turn([(0, 0.24)], i * math.pi / 5)[0], 0.055, 0.008)
    edelweiss_head(a, 0, 0, 0.13)


def geometric(a):
    a.line([(0, -0.9), (0.82, 0.52), (-0.82, 0.52), (0, -0.9)], 0.018)
    a.line([(0, -0.72), (0.66, 0.43)], 0.007)
    a.line([(0, -0.72), (-0.66, 0.43)], 0.007)
    for x, y, half in ((-0.25, -0.05, 0.36), (0.2, -0.22, 0.45)):
        a.poly([(x, y), (x + half, 0.4), (x - half, 0.4)], 0)
        a.stipple([(x, y), (x + half, 0.4), (x + half * 0.1, 0.4)], lambda px, py: 1.0 - 1.3 * (py - y) / (0.4 - y), 2400)
        a.line([(x - half, 0.4), (x, y), (x + half, 0.4)], 0.016)
        a.line([(x, y), (x + half * 0.1, 0.4)], 0.009)
    a.line([(-0.66, 0.4), (0.66, 0.4)], 0.014)
    a.circle(-0.14, -0.3, 0.09, 0.012)
    for i, y in enumerate((0.64, 0.72, 0.79)):
        a.line([(-0.6 + i * 0.18, y), (0.6 - i * 0.18, y)], 0.012 - i * 0.002)


def wave_band(a):
    """Mountains as a band, tiles left to right"""
    xs = np.linspace(-1, 1, 17)
    ys = [0.05, -0.14, -0.05, -0.3, -0.08, -0.18, 0.02, -0.24, -0.1, -0.34, -0.06, -0.2, 0.0, -0.26, -0.04, -0.15, 0.05]
    top = list(zip(xs, ys))
    a.stipple(top + [(1, 0.16), (-1, 0.16)], lambda x, y: (0.16 - y) * 2.2, 9000)
    a.line(top, 0.024)
    for y, w in ((0.19, 0.035), (0.27, 0.014), (-0.42, 0.012)):
        a.line([(-1, y), (1, y)], w)
    for i in range(24):
        x = -1 + (i + 0.5) / 12
        a.dot(x, -0.48, 0.011)
        a.poly([(x - 0.035, 0.31), (x + 0.035, 0.31), (x, 0.39)])


def braid_band(a):
    """A plait of three strands, tiles left to right"""
    xs = np.linspace(-1, 1, 400)
    strands = [[0.19 * math.sin(math.pi * 3 * (x + 1) + k * 2 * math.pi / 3) for x in xs] for k in range(3)]
    depth = [[math.cos(math.pi * 3 * (x + 1) + k * 2 * math.pi / 3) for x in xs] for k in range(3)]
    for level in (-1, 0, 1):
        for k in range(3):
            run = []
            for i, x in enumerate(xs):
                if min(2, int((depth[k][i] + 1) * 1.5)) - 1 == level:
                    run.append((x, strands[k][i]))
                elif run:
                    a.line(run, 0.13, value=0)
                    a.line([(px, py - 0.052) for px, py in run], 0.016)
                    a.line([(px, py + 0.052) for px, py in run], 0.016)
                    a.line(run, 0.008)
                    run = []
            if run:
                a.line(run, 0.13, value=0)
                a.line([(px, py - 0.052) for px, py in run], 0.016)
                a.line([(px, py + 0.052) for px, py in run], 0.016)
                a.line(run, 0.008)
    for y in (-0.33, 0.33):
        a.line([(-1, y), (1, y)], 0.03)


def fern(a):
    stem = bezier((-0.35, 0.92), (-0.05, 0.45), (0.12, -0.2), (0.1, -0.9), 60)
    a.line(stem, 0.028, 0.004)
    for i in range(3, 57, 4):
        x, y = stem[i]
        size = 0.42 * (1 - i / 64)
        for s in (-1, 1):
            leaf(a, (x, y), (x + s * size, y - size * 0.55), 0.22, False, True, 0.008)
            a.line([(x, y), (x + s * size * 0.8, y - size * 0.44)], 0.006, 0.002)


def moons(a):
    for i, x in enumerate(np.linspace(-0.78, 0.78, 5)):
        y = 0.16 * (x / 0.78) ** 2 - 0.08
        r = 0.19 if i == 2 else 0.14 if i in (1, 3) else 0.12
        ring = [(x + r * math.cos(t), y + r * math.sin(t)) for t in np.linspace(0, 2 * math.pi, 50)]
        if i == 2:
            a.circle(x, y, r, 0.016)
            a.stipple(ring, lambda px, py: math.dist((px, py), (x - r * 0.3, y - r * 0.3)) / r - 0.35, 1500)
            for dx, dy, rr in ((-0.05, -0.02, 0.035), (0.06, 0.05, 0.026), (0.02, -0.09, 0.018)):
                a.circle(x + dx, y + dy, rr, 0.007)
        else:
            a.dot(x, y, r)
            shift = (0.085 if i < 2 else -0.085) * (1.4 if i in (0, 4) else 1.0) * (-1 if i < 2 else 1) * -1
            a.dot(x + shift, y - 0.02, r * 0.95, 0)
            a.circle(x, y, r, 0.008)
    for x, y, r in ((-0.45, -0.38, 0.05), (0.02, -0.46, 0.07), (0.52, -0.33, 0.04), (-0.2, 0.34, 0.035), (0.3, 0.36, 0.05)):
        a.poly([(x, y - r), (x + r * 0.18, y - r * 0.18), (x + r, y), (x + r * 0.18, y + r * 0.18), (x, y + r), (x - r * 0.18, y + r * 0.18), (x - r, y), (x - r * 0.18, y - r * 0.18)])


def stars(a):
    points = [(-0.72, 0.42), (-0.42, 0.12), (-0.1, 0.2), (0.16, -0.12), (0.12, -0.48), (0.5, -0.6), (0.68, -0.22), (0.16, -0.12)]
    for p, q in zip(points, points[1:]):
        d = math.dist(p, q)
        a.line([(p[0] + (q[0] - p[0]) * 0.09 / d, p[1] + (q[1] - p[1]) * 0.09 / d),
                (q[0] - (q[0] - p[0]) * 0.09 / d, q[1] - (q[1] - p[1]) * 0.09 / d)], 0.009)
    for i, (x, y) in enumerate(points[:-1]):
        r = (0.09, 0.06, 0.05, 0.11, 0.06, 0.08, 0.07)[i]
        a.poly([(x, y - r), (x + r * 0.2, y - r * 0.2), (x + r, y), (x + r * 0.2, y + r * 0.2), (x, y + r), (x - r * 0.2, y + r * 0.2), (x - r, y), (x - r * 0.2, y - r * 0.2)])
    for _ in range(70):
        a.dot(a.random.uniform(-0.9, 0.9), a.random.uniform(-0.85, 0.75), a.random.uniform(0.004, 0.012))


DESIGNS = [peaks, peak_sun, pines, edelweiss, edelweiss_branch, gentian, grapes, vine_leaf, grapevine_band,
           ibex_head, ibex_rock, eagle, feather, antlers, chough, butterfly, snake, lizard, compass, rose,
           mandala, geometric, wave_band, braid_band, fern, moons, stars]


# ---------------------------------------------------------------- face paint

def paint_bands(a):
    """Two stripes on each cheek"""
    for s in (1, -1):
        for i, y in enumerate((0.04, 0.2)):
            a.needle([(s * x, y + 0.14 * (x - 0.3) * 0.4 + 0.02 * x * x) for x in np.linspace(0.2, 0.82, 30)], 0.1 - i * 0.01)


def paint_mask(a):
    """A band over the eyes"""
    top = [(x, -0.3 - 0.07 * math.cos(x * 3)) for x in np.linspace(-0.98, 0.98, 60)]
    bottom = [(x, -0.02 + 0.1 * (abs(x) > 0.18) * min(1, (abs(x) - 0.18) * 3) - 0.1 * x * x) for x in np.linspace(0.98, -0.98, 60)]
    a.poly(top + bottom)
    for s in (1, -1):
        a.dot(s * 0.34, -0.17, 0.001)


def paint_half(a):
    """One half of the face: a clean stroke down the middle, the lower end follows the jaw"""
    edge = [(0.012 * math.sin(y * 2.3) + 0.006 * math.sin(y * 6.1), y) for y in np.linspace(-1, 0.6, 120)]
    jaw = bezier(edge[-1], (0.3, 0.62), (0.62, 0.42), (1.0, 0.02), 60)
    a.poly(edge + jaw + [(1, -1)])
    # the brush leaves the colour a little uneven, most along its strokes
    streaks = np.asarray(Image.fromarray((a.random.random((12, 90)) * 255).astype(np.uint8)).resize((BIG, BIG), Image.BICUBIC), float) / 255
    a.image = Image.fromarray((np.asarray(a.image, float) * (0.86 + 0.14 * streaks)).astype(np.uint8))
    a.draw = ImageDraw.Draw(a.image)


def paint_flower(a):
    """A painted blossom with two leaves on one cheek, in solid strokes so that it reads from afar"""
    cx, cy, size = 0.45, 0.16, 0.23

    def petal(angle, length, width, centre=(cx, cy), start=0.2):
        along = (math.cos(angle), math.sin(angle))
        across = (-along[1], along[0])

        def at(u, v):
            return (centre[0] + along[0] * u * length + across[0] * v * width, centre[1] + along[1] * u * length + across[1] * v * width)

        return (bezier(at(start, 0), at(0.45, 0.75), at(1.12, 0.7), at(1.0, 0))
                + bezier(at(1.0, 0), at(1.12, -0.7), at(0.45, -0.75), at(start, 0))), at

    for turn_by, reach in ((2.35, 1.55), (0.95, 1.4)):
        shape, at = petal(turn_by, size * reach, size * 0.55, start=0.5)
        a.poly(shape)
        a.line([at(0.55, 0), at(0.9, 0)], 0.012, 0.003, 0)
    for i in range(5):
        shape, at = petal(-math.pi / 2 + i * 2 * math.pi / 5, size, size * 0.78)
        # a bare rim keeps the petals apart and apart from the leaves
        a.line(shape + shape[:1], 0.03, value=0)
        a.poly(shape)
        a.line([at(0.34, 0), at(0.68, 0)], 0.016, 0.004, 0)
    a.dot(cx, cy, size * 0.3, 0)
    a.dot(cx, cy, size * 0.2)
    for i in range(8):
        angle = i * math.pi / 4
        a.dot(cx + math.cos(angle) * size * 0.11, cy + math.sin(angle) * size * 0.11, 0.008, 0)


def paint_dots(a):
    for s in (1, -1):
        for i in range(7):
            x = 0.16 + i * 0.1
            a.dot(s * x, 0.02 - 0.16 * math.sin(i / 6 * 2.2) + 0.08, 0.035 - abs(i - 3) * 0.004)
    a.needle([(0, y) for y in np.linspace(-0.8, -0.42, 20)], 0.07)


PAINTS = [paint_bands, paint_mask, paint_half, paint_flower, paint_dots]


def noise(rng, cells):
    small = Image.fromarray((rng.random((cells, cells)) * 255).astype(np.uint8))
    return np.asarray(small.resize((BIG, BIG), Image.BICUBIC), float) / 255


# ---------------------------------------------------------------- scars: coverage and height

def scar(kind, seed):
    """Returns (colour mask, height). Height 0.5 is the skin, higher stands up."""
    rng = np.random.default_rng(seed)
    colour, height = Art(seed), Art(seed + 1)

    def ridge_line(points, width, up):
        height.needle(points, width, up)
        colour.needle(points, width * 0.9, 255)

    if kind == 'cut':
        points = [(x, 0.04 * math.sin(x * 7) + rng.uniform(-0.012, 0.012)) for x in np.linspace(-0.85, 0.85, 40)]
        ridge_line(points, 0.13, 255)
    elif kind == 'stitched':
        points = [(x, 0.05 * math.sin(x * 4)) for x in np.linspace(-0.85, 0.85, 40)]
        ridge_line(points, 0.1, 235)
        for x in np.linspace(-0.68, 0.68, 8):
            y = 0.05 * math.sin(x * 4)
            tick = [(x + 0.02 * k, y + 0.19 * k) for k in np.linspace(-1, 1, 12)]
            ridge_line(tick, 0.055, 190)
    elif kind == 'claws':
        for k in (-1, 0, 1):
            points = [(x + k * 0.12, k * 0.34 + 0.18 * x * x - 0.1 * x + rng.uniform(-0.01, 0.01)) for x in np.linspace(-0.7, 0.7, 30)]
            ridge_line(points, 0.11 - abs(k) * 0.02, 240)
    elif kind == 'burn':
        axis = np.linspace(-1, 1, BIG)
        x, y = np.meshgrid(axis, axis)
        reach = np.hypot(x, y * 1.3) + (noise(rng, 9) - 0.5) * 0.55 + (noise(rng, 23) - 0.5) * 0.2
        mask = np.clip((0.68 - reach) * 7, 0, 1)
        wrinkle = (noise(rng, 34) * 0.6 + noise(rng, 70) * 0.4 - 0.5) * 1.8
        colour.image = Image.fromarray((mask * (0.65 + 0.35 * noise(rng, 17)) * 255).astype(np.uint8))
        height.image = Image.fromarray((np.clip(0.5 + mask * wrinkle * 0.55, 0, 1) * 255).astype(np.uint8))
    elif kind == 'pox':
        for _ in range(70):
            x, y = rng.normal(0, 0.34, 2)
            r = rng.uniform(0.018, 0.05)
            height.dot(x, y, r, 40)
            colour.dot(x, y, r * 0.8, 120)
    elif kind == 'nick':
        ridge_line([(x, -x * 0.25) for x in np.linspace(-0.45, 0.45, 20)], 0.2, 225)

    mask = colour.done().filter(ImageFilter.GaussianBlur(2.2))
    if kind == 'burn' or kind == 'pox':
        relief = height.done()
        if kind == 'pox':
            relief = Image.fromarray(np.where(np.asarray(relief) == 0, 128, np.asarray(relief)).astype(np.uint8))
    else:
        raw = np.asarray(height.done().filter(ImageFilter.GaussianBlur(5)), float) / 255
        relief = Image.fromarray(((0.5 + raw * 0.5) * 255).astype(np.uint8))
    return mask, relief.filter(ImageFilter.GaussianBlur(1.5))


SCARS = ['cut', 'stitched', 'claws', 'burn', 'pox', 'nick']


# ---------------------------------------------------------------- moles, stubble, sun

def moles(seed, count):
    """Irregular small spots, spread over the whole square"""
    rng = np.random.default_rng(seed)
    colour = Art(seed)
    height = Art(seed + 1)
    height.image.paste(128, (0, 0, BIG, BIG))
    placed = []
    while len(placed) < count:
        x, y = rng.uniform(-0.9, 0.9, 2)
        if any(math.dist((x, y), q) < 0.12 for q in placed):
            continue
        placed.append((x, y))
        r = 0.006 + 0.014 * rng.random() ** 3
        value = int(rng.uniform(40, 255))
        colour.dot(x, y, r, value)
        for _ in range(3):
            colour.dot(x + rng.uniform(-0.6, 0.6) * r, y + rng.uniform(-0.6, 0.6) * r, r * 0.6, value)
        if r > 0.012:
            height.dot(x, y, r, 255)
    return colour.done().filter(ImageFilter.GaussianBlur(0.7)), height.done().filter(ImageFilter.GaussianBlur(2))


def stubble(seed=5):
    """Short cut hairs, about 3.5 cm square and tiling both ways: each at its own place, of its own length,
    thickness and direction, thicker in some patches than in others"""
    rng = np.random.default_rng(seed)
    big = Image.new('L', (BIG, BIG), 0)
    draw = ImageDraw.Draw(big)
    cells = 26
    step = BIG / cells
    waves = [(rng.integers(1, 4), rng.integers(1, 4), rng.uniform(0, 6.3)) for _ in range(4)]
    for i in range(cells):
        for k in range(cells):
            x, y = (i + rng.uniform(-0.2, 1.2)) * step, (k + rng.uniform(-0.2, 1.2)) * step
            # waves that fit the tile a whole number of times keep it seamless
            dense = sum(math.sin(math.tau * (m * x + n * y) / BIG + phase) for m, n, phase in waves) / 4
            if rng.random() > 0.72 + dense * 0.45:
                continue
            length = step * rng.uniform(0.12, 0.85) ** 1.0
            angle = rng.normal(0.0, 0.45)
            dx, dy = math.sin(angle) * length, math.cos(angle) * length
            width = step * rng.uniform(0.13, 0.25)
            value = int(rng.uniform(110, 255))
            for ox in (-BIG, 0, BIG):
                for oy in (-BIG, 0, BIG):
                    px, py = x + ox, y + oy
                    # the root is thicker than the cut end
                    draw.line([px, py, px + dx * 0.6, py + dy * 0.6], fill=value, width=max(int(width), 1))
                    draw.line([px + dx * 0.5, py + dy * 0.5, px + dx, py + dy], fill=int(value * 0.8),
                              width=max(int(width * 0.6), 1))
    return big.resize((SIZE, SIZE), Image.LANCZOS)


def stubble_region():
    """Where a beard grows, seen round the head: 31.5 cm wide, 16 cm high from 1.5 cm under the eyes.
    It has no edge: it thins out over a good centimetre, unevenly, towards the cheeks and down the neck."""
    scale = 64  # pixels of a centimetre, the same both ways, so that the soft rim is as wide up as across
    wide, high = int(31.5 * scale), 16 * scale

    def p(x, y):
        return ((x + 31.5 / 2) * scale, (y - 1.5) * scale)

    big = Image.new('L', (wide, high), 0)
    draw = ImageDraw.Draw(big)
    # cheeks and jaw with the sideburns, then the throat
    half = [(0, 9.0), (3.4, 8.6), (4.4, 7.6), (6.5, 7.4), (8.5, 6.0), (9.6, 2.6), (10.8, 2.6), (10.6, 7.5),
            (8.5, 10.8), (5.0, 12.6), (4.2, 14.4), (0, 15.0)]
    draw.polygon([p(x, y) for x, y in half + [(-x, y) for x, y in reversed(half)]], fill=235)
    # upper lip and chin around the mouth, which stays bare
    draw.polygon([p(x, y) for x, y in [(0, 5.7), (1.6, 5.5), (3.4, 6.6), (3.8, 9.0), (-3.8, 9.0), (-3.4, 6.6), (-1.6, 5.5)]], fill=255)
    values = np.asarray(big.filter(ImageFilter.GaussianBlur(0.6 * scale)), float) / 255
    bare = Image.new('L', (wide, high), 0)
    ImageDraw.Draw(bare).ellipse([*p(-2.9, 6.25), *p(2.9, 8.35)], fill=255)
    values *= 1 - np.asarray(bare.filter(ImageFilter.GaussianBlur(0.25 * scale)), float) / 255
    values = np.asarray(Image.fromarray((values * 255).astype(np.uint8)).resize((SIZE, SIZE), Image.LANCZOS), float) / 255

    # the rim wanders, and nowhere does a beard grow evenly
    across, down = mottle(seed=41, cells=14, octaves=3), mottle(seed=42, cells=14, octaves=3)
    row, column = np.mgrid[0:SIZE, 0:SIZE]
    moved_column = np.clip(column + (across - 0.5) * 2.2 * SIZE / 31.5, 0, SIZE - 1).astype(int)
    moved_row = np.clip(row + (down - 0.5) * 2.2 * SIZE / 16, 0, SIZE - 1).astype(int)
    values = values[moved_row, moved_column]
    x = (column / SIZE - 0.5) * 31.5
    y = row / SIZE * 16 + 1.5
    # thinner high on the cheek, but not at the sideburns, and fading down the neck
    cheek = 0.55 + 0.45 * np.maximum(smooth(5.5, 9.5, y), smooth(8.0, 9.5, np.abs(x)))
    neck = 1 - 0.8 * smooth(11.5, 15.5, y)
    patches = 0.55 + 0.9 * mottle(seed=43, cells=22, octaves=3)
    return grey(values * cheek * neck * patches)


def wrinkles(seed=21):
    """The folds of an old face seen from the front, 20 cm wide and 22.7 cm high around a point 2.8 cm under
    the eyes. Returns the height (grey is level, darker is a groove) and the shade in the grooves."""
    rng = np.random.default_rng(seed)
    big = BIG * 1
    groove = Image.new('L', (big, big), 0)

    def p(x, y):
        return ((x / 20 + 0.5) * big, (y / 22.7 + 0.5) * big)

    def fold(points, width, depth, waver=0.05):
        """A line through points in cm that runs out at both ends, wavers and is deeper in some places"""
        layer = Image.new('L', (big, big), 0)
        draw = ImageDraw.Draw(layer)
        path = []
        for (ax, ay), (bx, by) in zip(points, points[1:]):
            for t in np.linspace(0, 1, 40, endpoint=False):
                path.append((ax + (bx - ax) * t, ay + (by - ay) * t))
        path.append(points[-1])
        phase = rng.uniform(0, 6.3, 3)
        for i, (x, y) in enumerate(path):
            t = i / (len(path) - 1)
            wave = math.sin(t * 7 + phase[0]) * 0.6 + math.sin(t * 17 + phase[1]) * 0.4
            strength = 0.72 + 0.28 * math.sin(t * 11 + phase[2])
            w = width * (0.25 + 0.75 * math.sin(math.pi * (0.04 + 0.92 * t))) * (0.75 + 0.25 * strength) / 20 * big
            y += waver * wave
            cx, cy = p(x, y)
            draw.ellipse([cx - w / 2, cy - w / 2, cx + w / 2, cy + w / 2],
                         fill=int(255 * min(1, depth * strength * (0.45 + 0.55 * math.sin(math.pi * (0.06 + 0.88 * t))))))
        nonlocal groove
        groove = ImageChops.lighter(groove, layer.filter(ImageFilter.GaussianBlur(width / 20 * big * 0.33)))

    # forehead: broken pieces of different length and depth, none quite level, not the same on both sides
    for y, pieces in ((-9.6, ((-1.6, 0.7),)), (-8.6, ((-4.1, -1.3), (-0.6, 1.9), (2.5, 3.9))),
                      (-7.45, ((-4.7, -2.9), (-2.4, 1.2), (1.7, 4.5))), (-6.35, ((-3.3, -1.2), (0.4, 3.0)))):
        for left, right in pieces:
            xs = np.linspace(left, right, 5)
            tilt = rng.uniform(-0.09, 0.09)
            fold([(x, y + tilt * (x - left) + rng.uniform(-0.16, 0.16) + 0.04 * x * x / 2) for x in xs],
                 rng.uniform(0.2, 0.3), rng.uniform(0.35, 0.85), 0.09)
    for _ in range(14):
        x, y = rng.uniform(-4.2, 4.2), rng.uniform(-9.6, -6.0)
        fold([(x, y), (x + rng.uniform(0.4, 1.2), y + rng.uniform(-0.18, 0.18))], 0.12, rng.uniform(0.25, 0.45))
    for side in (-1, 1):
        def vary(amount):
            return 1 + rng.uniform(-amount, amount)
        # between the brows
        fold([(side * 0.55, -5.7), (side * 0.75, -4.5), (side * 0.85, -3.5)], 0.3, 0.85 if side < 0 else 0.65)
        # crow's feet
        for angle, length, depth in ((-36, 1.5, 0.85), (-17, 1.1, 0.6), (-2, 2.0, 1.0), (20, 1.7, 1.0), (40, 1.4, 0.8), (62, 0.9, 0.55)):
            a = math.radians(angle + rng.uniform(-6, 6))
            x, y = side * 4.75, -2.75 + angle * 0.008
            length *= vary(0.2)
            fold([(x, y), (x + side * math.cos(a) * length * 0.55, y + math.sin(a) * length * 0.55),
                  (x + side * math.cos(a) * length, y + math.sin(a) * length + 0.12)], 0.24, depth * vary(0.1))
        # under the eyes
        fold([(side * 1.5, -2.05), (side * 2.8, -1.3), (side * 4.0, -1.45), (side * 4.75, -2.05)], 0.34, 0.85)
        fold([(side * 1.9, -1.35), (side * 3.2, -0.55), (side * 4.4, -0.85)], 0.3, 0.6)
        fold([(side * 2.6, -0.45), (side * 3.5, 0.1), (side * 4.5, 0.15)], 0.22, 0.4)
        # from the nose past the mouth, and on down to the chin
        # a broad soft valley with a narrow crease at its bottom
        nose = [(side * 1.85, 0.45), (side * 2.7, 1.75), (side * 3.15, 3.1), (side * 3.3, 4.5 * vary(0.05))]
        fold(nose, 0.7, 0.85, 0.03)
        fold(nose, 0.28, 1.0, 0.03)
        mouth = [(side * 2.85, 4.1), (side * 3.15, 5.3), (side * 3.0, 6.9)]
        fold(mouth, 0.45, 0.7)
        fold(mouth, 0.2, 0.95)
        fold([(side * 4.3, 2.0), (side * 4.9, 3.6), (side * 4.7, 5.2)], 0.3, 0.5)
        # fine lines into the lips and on the cheek
        for x in (0.35, 0.8, 1.25, 1.75):
            fold([(side * x * vary(0.08), 2.55), (side * (x + 0.1), 3.4)], 0.11, rng.uniform(0.25, 0.4))
            fold([(side * x * vary(0.1), 4.55), (side * (x + 0.08), 5.2 * vary(0.04))], 0.11, rng.uniform(0.18, 0.32))
        for _ in range(9):
            x, y = side * rng.uniform(3.6, 5.6), rng.uniform(0.4, 4.0)
            fold([(x, y), (x + side * rng.uniform(0.3, 0.9), y + rng.uniform(0.2, 0.8))], 0.13, rng.uniform(0.2, 0.4))
    depth = np.asarray(groove.resize((SIZE * 2, SIZE * 2), Image.LANCZOS), dtype=np.float32) / 255
    # the skin beside a fold bulges a little
    ridge = np.asarray(Image.fromarray((depth * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(9)), dtype=np.float32) / 255
    height = 128 + np.clip(ridge * 1.4 - depth, -1, 1) * 120
    return Image.fromarray(np.clip(height, 0, 255).astype(np.uint8)), Image.fromarray((depth * 255).astype(np.uint8))


def mottle(seed, cells, octaves=4):
    """Smooth random field from 0 to 1 with finer detail on top"""
    rng = np.random.default_rng(seed)
    total, weight = np.zeros((SIZE, SIZE)), 0
    for octave in range(octaves):
        grid = rng.random((cells * 2 ** octave, cells * 2 ** octave))
        layer = Image.fromarray((grid * 255).astype(np.uint8)).resize((SIZE, SIZE), Image.BICUBIC)
        total += np.asarray(layer, float) / 255 * 0.55 ** octave
        weight += 0.55 ** octave
    return total / weight


def square():
    axis = np.linspace(-1, 1, SIZE)
    return np.meshgrid(axis, axis)


def grey(values):
    return Image.fromarray((np.clip(values, 0, 1) * 255).astype(np.uint8))


def smooth(low, high, value):
    t = np.clip((value - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def vitiligo(seed):
    """Not the patch itself but the order in which skin loses its colour: the game shows all of the
    picture above a level that falls as the amount grows. Highest in the middle, with coves and islands."""
    rng = np.random.default_rng(seed)
    x, y = square()
    r = np.sqrt(x * x + y * y)
    coarse, fine = mottle(seed + 1, 5, 4), mottle(seed + 2, 24, 3)
    field = 1.02 - r * 0.95 + (coarse - 0.5) * 1.25 + (fine - 0.5) * 0.28
    # small islands that show before the large patch reaches them
    for _ in range(26):
        angle, far = rng.uniform(0, 6.3), rng.uniform(0.3, 0.85)
        radius = rng.uniform(0.025, 0.085)
        d = np.sqrt((x - far * math.cos(angle)) ** 2 + (y - far * math.sin(angle)) ** 2) + (fine - 0.5) * 0.09
        field = np.maximum(field, np.where(d < radius, rng.uniform(0.35, 0.75) + (radius - d), 0))
    return grey(field * smooth(1.0, 0.82, r))


def birthmark(kind, seed):
    """How strong the mark's colour is at each point"""
    x, y = square()
    coarse, fine = mottle(seed, 5, 4), mottle(seed + 1, 32, 3)
    wavy = np.sqrt(x * x + (y * 1.35) ** 2) + (coarse - 0.5) * 0.9 + (fine - 0.5) * 0.12
    if kind == 'port_wine':
        # patchy inside, with a torn edge
        inside = smooth(0.74, 0.66, wavy)
        value = inside * np.clip(0.72 + (mottle(seed + 2, 11) - 0.5) * 1.1 + (fine - 0.5) * 0.35, 0.25, 1)
        value = np.maximum(value, smooth(0.95, 0.72, wavy) * smooth(0.62, 0.72, mottle(seed + 3, 22)) * 0.6)
    elif kind == 'cafe':
        smoother = np.sqrt(x * x + (y * 1.5) ** 2) + (coarse - 0.5) * 0.35 + (fine - 0.5) * 0.05
        value = smooth(0.72, 0.66, smoother) * np.clip(0.85 + (fine - 0.5) * 0.35, 0, 1)
    elif kind == 'nevus':
        oval = np.sqrt(x * x + (y * 1.3) ** 2) + (coarse - 0.5) * 0.3 + (fine - 0.5) * 0.14
        value = smooth(0.74, 0.62, oval) * np.clip(0.85 + (mottle(seed + 2, 19, 3) - 0.5) * 0.6, 0.4, 1)
    else:  # speckled: a faint ground with many darker dots
        value = smooth(0.74, 0.62, wavy) * 0.3
        rng = np.random.default_rng(seed)
        for _ in range(90):
            angle, far = rng.uniform(0, 6.3), math.sqrt(rng.random()) * 0.62
            d = np.sqrt((x - far * math.cos(angle)) ** 2 + (y - far * math.sin(angle) * 0.7) ** 2) + (fine - 0.5) * 0.02
            value = np.maximum(value, smooth(1.0, 0.7, d / rng.uniform(0.012, 0.045)) * rng.uniform(0.6, 1.0))
    return grey(value * smooth(1.0, 0.9, np.maximum(np.abs(x), np.abs(y))))


def hair_strands(seed=61):
    """Single body hairs, tiling in both directions; 8 cm of skin. Three sets in red, green and blue:
    the game shows one, two or all of them, so that more hair comes strand by strand."""
    size = 2048
    channels = []
    for channel in range(3):
        rng = np.random.default_rng(seed + channel)
        big = Image.new('L', (size, size), 0)
        draw = ImageDraw.Draw(big)
        for _ in range(720):
            x, y = rng.uniform(0, size, 2)
            angle = math.pi / 2 + rng.normal(0, 0.55)
            bend = rng.normal(0, 0.11)
            length = rng.uniform(100, 330)
            points = [(x, y)]
            for _ in range(10):
                angle += bend + rng.normal(0, 0.07)
                x, y = x + math.cos(angle) * length / 10, y + math.sin(angle) * length / 10
                points.append((x, y))
            dark = rng.uniform(150, 255)
            xs, ys = [q[0] for q in points], [q[1] for q in points]
            for ox in (-size, 0, size):
                for oy in (-size, 0, size):
                    if min(xs) + ox > size or max(xs) + ox < 0 or min(ys) + oy > size or max(ys) + oy < 0:
                        continue
                    # thick at the root, running out to a fine tip
                    for i in range(10):
                        width = max(1, round(5.0 * (1 - i / 11)))
                        draw.line([points[i][0] + ox, points[i][1] + oy, points[i + 1][0] + ox, points[i + 1][1] + oy],
                                  fill=int(dark * (1 - i * 0.04)), width=width)
                    r = 3.2
                    draw.ellipse([points[0][0] + ox - r, points[0][1] + oy - r, points[0][0] + ox + r, points[0][1] + oy + r], fill=int(dark))
        channels.append(big.resize((SIZE * 2, SIZE * 2), Image.LANCZOS))
    return Image.merge('RGB', channels)


def hair_region(kind, seed):
    """Where body hair grows and how much of it"""
    x, y = square()
    patchy = 0.75 + (mottle(seed, 7) - 0.5) * 1.4
    ragged = (mottle(seed + 1, 12) - 0.5) * 0.35
    def blob(cx, cy, rx, ry, soft=0.55):
        return smooth(1.0 + soft / 2, 1.0 - soft, np.sqrt(((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2) + ragged)
    if kind == 'chest':
        # both breast muscles, thicker towards the middle, and up towards the throat
        value = np.maximum.reduce([blob(-0.36, 0.0, 0.42, 0.34), blob(0.36, 0.0, 0.42, 0.34),
                                   blob(0, 0.05, 0.3, 0.6), blob(0, -0.45, 0.45, 0.28) * 0.6, blob(0, 0.7, 0.14, 0.4) * 0.8])
        value *= 1 - 0.75 * (blob(-0.46, 0.14, 0.11, 0.11) + blob(0.46, 0.14, 0.11, 0.11))
    elif kind == 'belly':
        # a line up from the waistband with a thinner field round it
        # the line stays whole, only the field round it is patchy
        line = blob(0, 0.2, 0.085, 0.8, 0.7) * 1.3
        field = np.maximum(blob(0, 0.3, 0.45, 0.55, 0.8) * 0.45, blob(0, 0.78, 0.28, 0.32))
        value = np.maximum(line / np.clip(patchy, 0.35, 1.15), field)
    else:  # a limb, all the way round: x goes round it, y along it
        value = smooth(1.0, 0.6, np.abs(y)) * (0.72 + 0.28 * np.cos(x * math.pi))
    return grey(value * np.clip(patchy, 0.35, 1.15))


def knuckles(seed=71):
    """The creased skin over the joints of the back of a hand, seen in a square 16 cm wide around a point
    two thirds down the hand: fingers point down"""
    x, y = square()
    rng = np.random.default_rng(seed)
    fine, waver = mottle(seed, 28, 3), mottle(seed + 1, 12, 2)
    value = np.zeros_like(x)
    # the knuckles at the root of the fingers, then the middle joints: a faint soft shade that is carried
    # mostly by short folds across the finger, so that no round spot shows
    for row, spots, rx, ry, strength, folds in ((0.25, (-0.33, -0.11, 0.11, 0.32), 0.11, 0.09, 0.75, 2),
                                                (0.66, (-0.36, -0.12, 0.13, 0.36), 0.075, 0.1, 1.0, 3)):
        for at in spots:
            centre = row + abs(at) * 0.12
            d = np.sqrt(((x - at) / rx) ** 2 + ((y - centre) / ry) ** 2)
            soft = smooth(1.3, 0.0, d)
            lines = np.zeros_like(x)
            for fold in range(folds):
                offset = (fold - (folds - 1) / 2) * ry * 0.55 + rng.uniform(-0.008, 0.008)
                bend = ((x - at) / rx) ** 2 * ry * 0.25 + (waver - 0.5) * 0.05
                lines = np.maximum(lines, np.exp(-((y - centre - offset - bend) / 0.011) ** 2))
            value = np.maximum(value, soft * strength * rng.uniform(0.85, 1.0) * (0.3 + 0.6 * lines))
    return grey(value * np.clip(0.75 + fine * 0.5, 0, 1))


def joint(seed=73):
    """The rougher skin of an elbow or a knee: a soft blotch with a grain of fine creases across"""
    x, y = square()
    coarse, fine = mottle(seed, 6, 4), mottle(seed + 1, 36, 2)
    d = np.sqrt((x / 0.75) ** 2 + (y / 0.6) ** 2) + (coarse - 0.5) * 1.1
    creases = 0.75 + 0.25 * np.sin(y * 42 + coarse * 14 + x * 5)
    return grey(smooth(1.15, 0.2, d) * np.clip(0.4 + fine * 1.1, 0, 1) * creases)


def make(out):
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    pictures = {}
    for index, design in enumerate(DESIGNS):
        art = Art(100 + index)
        design(art)
        pictures[f'tattoo_{design.__name__}'] = art.done()
    for index, design in enumerate(PAINTS):
        art = Art(300 + index)
        design(art)
        # paint covers a whole face, it gets twice the pixels of the other masks
        pictures[design.__name__] = art.image.resize((SIZE * 2, SIZE * 2), Image.LANCZOS).filter(ImageFilter.GaussianBlur(1.0))
    for index, kind in enumerate(SCARS):
        pictures[f'scar_{kind}'], pictures[f'scarh_{kind}'] = scar(kind, 500 + index * 10)
    pictures['moles'], pictures['molesh'] = moles(700, 26)
    pictures['stubble'] = stubble()
    pictures['stubble_region'] = stubble_region()
    pictures['wrinkles'], pictures['wrinkle_shade'] = wrinkles()
    for index in range(3):
        pictures[f'vitiligo_{index + 1}'] = vitiligo(800 + index * 10)
    for index, kind in enumerate(('port_wine', 'cafe', 'nevus', 'speckled')):
        pictures[f'birthmark_{kind}'] = birthmark(kind, 850 + index * 10)
    # the large mole stands a little out of the skin; grey is level
    raised = np.asarray(pictures['birthmark_nevus'].filter(ImageFilter.GaussianBlur(4)), float) / 255
    pictures['birthmarkh_nevus'] = grey((128 + raised * 110) / 255)
    pictures['bodyhair_strands'] = hair_strands()
    for index, kind in enumerate(('chest', 'belly', 'limb')):
        pictures[f'bodyhair_{kind}'] = hair_region(kind, 900 + index * 10)
    pictures['knuckles'], pictures['joint'] = knuckles(), joint()
    for name, picture in pictures.items():
        picture.save(out / f'{name}.png')
    return pictures


def sheet(pictures, path):
    """All designs side by side, dark on a skin colour, to look at"""
    names = sorted(pictures)
    cell, columns = 256, 8
    board = Image.new('RGB', (cell * columns, cell * math.ceil(len(names) / columns)), (214, 170, 146))
    ink = Image.new('RGB', (cell, cell), (30, 34, 40))
    for index, name in enumerate(names):
        at = (index % columns * cell, index // columns * cell)
        board.paste(ink, at, pictures[name].resize((cell, cell), Image.LANCZOS))
        ImageDraw.Draw(board).text((at[0] + 4, at[1] + 4), name, fill=(60, 40, 30))
    board.save(path)


if __name__ == '__main__':
    made = make(sys.argv[1])
    print(len(made), 'masks')
    if len(sys.argv) > 2:
        sheet(made, sys.argv[2])
