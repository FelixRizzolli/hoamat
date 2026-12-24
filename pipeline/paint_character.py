"""Paint the skin maps of the test character from the UV layout of its meshes.

Run by game/Content/Python/bake_character.py. A map holds two times less than the colour factor that is
multiplied with the skin tone (so 0.5 leaves the tone as it is), and the roughness in the alpha channel.
The same map therefore works for every skin tone.

    python paint_character.py <uvs.txt> <character.json> <out folder>
"""

import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image
from scipy import ndimage

SIZE = {'face': 2048, 'body': 2048}


def noise(points, cell, seed):
    """Smooth 3D value noise in -1..1, the same on both sides of a UV seam"""
    grid = points / cell
    base = np.floor(grid).astype(np.int64)
    part = grid - base
    part = part * part * (3 - 2 * part)
    out = np.zeros(len(points))
    for corner in range(8):
        offset = np.array([(corner >> axis) & 1 for axis in range(3)])
        cells = base + offset
        value = (cells[:, 0] * 73856093) ^ (cells[:, 1] * 19349663) ^ (cells[:, 2] * 83492791) ^ (seed * 2654435761)
        value = (value ^ (value >> 13)) * 1274126177
        value = ((value ^ (value >> 16)) & 0xffff) / 32767.5 - 1
        weight = np.prod(np.where(offset, part, 1 - part), axis=1)
        out += value * weight
    return out


def rasterize(triangles, size):
    """Position of the surface under every texel"""
    position = np.zeros((size, size, 3))
    used = np.zeros((size, size), bool)
    for uv, points in triangles:
        pixel = uv * size - 0.5
        low = np.maximum(np.floor(pixel.min(0)).astype(int), 0)
        high = np.minimum(np.ceil(pixel.max(0)).astype(int), size - 1)
        if np.any(high < low):
            continue
        x, y = np.meshgrid(np.arange(low[0], high[0] + 1), np.arange(low[1], high[1] + 1))
        a, b, c = pixel
        area = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
        if abs(area) < 1e-9:
            continue
        wa = ((b[1] - c[1]) * (x - c[0]) + (c[0] - b[0]) * (y - c[1])) / area
        wb = ((c[1] - a[1]) * (x - c[0]) + (a[0] - c[0]) * (y - c[1])) / area
        wc = 1 - wa - wb
        inside = (wa >= -0.01) & (wb >= -0.01) & (wc >= -0.01)
        weights = np.stack([wa[inside], wb[inside], wc[inside]], axis=1)
        position[y[inside], x[inside]] = weights @ points
        used[y[inside], x[inside]] = True
    return position, used


def blob(points, centre, radius):
    """Soft spot, mirrored on both sides of the face"""
    delta = points.copy()
    delta[:, 0] = np.abs(delta[:, 0])
    delta -= centre
    return np.exp(-np.sum((delta / radius) ** 2, axis=1))


def tint(colour, mask, factor):
    colour *= 1 + mask[:, None] * (np.array(factor) - 1)


def paint_face(points, eyes, settings):
    colour = np.ones((len(points), 3))
    rough = np.full(len(points), 0.57)
    x = np.abs(points[:, 0])
    z = points[:, 2] - eyes[2]
    front = points[:, 1] - eyes[1]          # 0 at the eyes, positive to the nose

    # uneven skin: blotches of redness and pigment, then fine grain
    red = noise(points, 1.1, 1) * 0.6 + noise(points, 0.4, 2) * 0.4
    colour *= 1 + red[:, None] * np.array([0.02, -0.05, -0.05])
    colour *= (1 + noise(points, 0.13, 3) * 0.07 + noise(points, 0.055, 4) * 0.05)[:, None]
    spots = np.clip((noise(points, 0.16, 5) - 0.6) * 3, 0, 1) * np.clip(noise(points, 2.5, 6), 0, 1)
    tint(colour, spots, (0.82, 0.73, 0.68))

    tint(colour, blob(points, (4.6, eyes[1] - 1.5, eyes[2] - 3.5), (2.2, 3.0, 2.0)), (1.01, 0.93, 0.93))
    tint(colour, blob(points, (0, eyes[1] + 3.5, eyes[2] - 3.6), (1.6, 1.8, 1.2)), (1.0, 0.94, 0.94))
    tint(colour, blob(points, (3.2, eyes[1] + 0.3, eyes[2] - 1.4), (1.4, 1.6, 0.6)), (0.88, 0.80, 0.84))
    tint(colour, blob(points, (3.2, eyes[1] + 1.0, eyes[2] + 0.9), (1.5, 1.5, 0.6)), (0.92, 0.82, 0.82))
    tint(colour, blob(points, (0, eyes[1] - 1, eyes[2] + 5.5), (5, 4, 2.5)), (1.03, 1.01, 0.96))
    rough -= 0.08 * blob(points, (0, eyes[1] + 3.5, eyes[2] - 3.0), (1.8, 2.5, 2.0))
    rough -= 0.05 * blob(points, (0, eyes[1] - 1, eyes[2] + 5.5), (5, 4, 2.5))

    # lips: a soft outline around the mouth, fuller below
    across = x / 2.55
    middle = -7.0 + 0.15 * np.clip(across, 0, 1) ** 2
    half = np.where(z > middle, 0.85, 1.05) * np.clip(1 - across ** 2, 0.05, 1) ** 0.6
    lips = np.clip(1.5 - 1.5 * np.sqrt(across ** 8 + ((z - middle) / half) ** 2), 0, 1) * (front > -1.0)
    grain = 1 + noise(points * np.array([3.0, 1, 1]), 0.2, 7) * 0.08
    tint(colour, lips, (0.93, 0.63, 0.66))
    colour *= (1 + (grain - 1) * lips)[:, None]
    rough = rough * (1 - lips) + 0.36 * lips
    # the line where the lips meet
    tint(colour, np.exp(-((z - middle) / 0.12) ** 2) * lips, (0.62, 0.55, 0.55))

    # shaved beard: a cool shadow with dots
    beard = np.clip((-4.6 - z) / 1.5, 0, 1) * np.clip((front + 9) / 3, 0, 1) * (1 - lips) * np.clip((z + 15) / 2, 0, 1)
    tint(colour, beard * 0.8, (0.88, 0.90, 0.93))
    dots = np.clip((noise(points, 0.075, 8) - 0.25) * 3, 0, 1) * beard
    tint(colour, dots * 0.55, (0.6, 0.6, 0.63))
    rough += 0.04 * beard

    # skin under the hair, so that thin places do not look bald
    line = np.array(settings['hair']['hairline'], float)
    around = np.degrees(np.arctan2(x, points[:, 1] - (eyes[1] - 9)))
    scalp = np.clip((z - np.interp(around, line[:, 0], line[:, 1]) + noise(points, 0.3, 9) * 0.3) / 0.6, 0, 1)
    tint(colour, scalp, (0.55, 0.52, 0.50))
    tint(colour, scalp * np.clip(noise(points, 0.11, 10) * 2, 0, 1), (0.55, 0.52, 0.50))
    rough += 0.1 * scalp

    # shadow of the brows under the brow hair
    curve = np.array(settings['brows']['curve'], float)
    brow = np.exp(-((z - np.interp(x, curve[:, 0], curve[:, 1])) / 0.45) ** 2)
    brow *= np.clip((x - 0.9) / 0.6, 0, 1) * np.clip((6.3 - x) / 0.6, 0, 1) * (front > -4)
    tint(colour, brow, (0.72, 0.68, 0.66))
    return colour, rough


def paint_body(points, eyes):
    colour = np.ones((len(points), 3))
    rough = np.full(len(points), 0.62)
    red = noise(points, 3.0, 11) * 0.6 + noise(points, 1.0, 12) * 0.4
    colour *= 1 + red[:, None] * np.array([0.02, -0.04, -0.04])
    colour *= (1 + noise(points, 0.3, 13) * 0.05 + noise(points, 0.1, 14) * 0.04)[:, None]
    spots = np.clip((noise(points, 0.3, 15) - 0.68) * 3, 0, 1)
    tint(colour, spots, (0.82, 0.72, 0.68))
    # nipples, on the foremost point of the chest at their height
    chest = (np.abs(points[:, 2] - (eyes[2] - 33)) < 1) & (np.abs(np.abs(points[:, 0]) - 9.5) < 1)
    if chest.any():
        depth = points[chest, 1].max()
        tint(colour, np.clip(blob(points, (9.5, depth, eyes[2] - 33), (1.2, 2.5, 1.2)) * 2, 0, 1), (0.8, 0.58, 0.55))
    return colour, rough


def save(colour, rough, used, path):
    size = used.shape[0]
    image = np.zeros((size, size, 4))
    image[..., :3] = 0.5
    image[..., 3] = 0.5
    image[used, :3] = np.clip(colour / 2, 0, 1)
    image[used, 3] = np.clip(rough, 0, 1)
    # fill around the UV islands, so that no seam shows in the distance
    nearest = ndimage.distance_transform_edt(~used, return_distances=False, return_indices=True)
    image = image[nearest[0], nearest[1]]
    Image.fromarray((image * 255 + 0.5).astype(np.uint8), 'RGBA').save(path)


def main(uv_file, settings_file, out):
    settings = json.loads(Path(settings_file).read_text())
    triangles = {'face': [], 'body': []}
    eyes = None
    with open(uv_file) as file:
        for line in file:
            parts = line.split()
            if parts[0] == 'eyes':
                eyes = np.array(parts[1:], float)
                continue
            part, slot = parts[0], parts[1]
            if part == 'face' and not slot.startswith('head_'):
                continue
            values = np.array(parts[2:], float).reshape(3, 8)
            triangles[part].append((values[:, :2], values[:, 2:5]))
    for part, size in SIZE.items():
        uv = np.concatenate([u for u, _ in triangles[part]])
        print(part, len(triangles[part]), 'triangles, uv', uv.min(0).round(3), uv.max(0).round(3))
        position, used = rasterize(triangles[part], size)
        points = position[used]
        colour, rough = paint_face(points, eyes, settings) if part == 'face' else paint_body(points, eyes)
        save(colour, rough, used, Path(out) / f'T_Person{part.title()}_D.png')


if __name__ == '__main__':
    main(*sys.argv[1:])
