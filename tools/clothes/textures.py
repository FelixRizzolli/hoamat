"""Tiling fabric textures made from nothing: weave, grain and fluff.

For every fabric two files: <fabric>_w.png (red: shade, 0.5 is neutral; green: roughness, 0.5 is neutral;
blue: where the second thread shows) and <fabric>_n.png (normal map).
"""

import struct
import zlib

import numpy as np

SIZE = 512


def png(file, image):
    """image: height x width x 3 from 0 to 1"""
    data = (np.clip(image, 0, 1) * 255 + 0.5).astype(np.uint8)
    height, width, _ = data.shape
    raw = np.zeros((height, width * 3 + 1), np.uint8)
    raw[:, 1:] = data.reshape(height, -1)

    def chunk(kind, body):
        return struct.pack('>I', len(body)) + kind + body + struct.pack('>I', zlib.crc32(kind + body))

    with open(file, 'wb') as out:
        out.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0))
                  + chunk(b'IDAT', zlib.compress(raw.tobytes(), 6)) + chunk(b'IEND', b''))


def normal_map(height, cm_per_texel):
    du = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) / (2 * cm_per_texel)
    dv = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) / (2 * cm_per_texel)
    n = np.stack([-du, -dv, np.ones_like(du)], 2)
    return n / np.linalg.norm(n, axis=2, keepdims=True) * 0.5 + 0.5


def grain(cells, seed, stretch=(1, 1)):
    """Noise that tiles, with about `cells` bumps across, from -1 to 1"""
    random = np.random.default_rng(seed).standard_normal((SIZE, SIZE))
    fx = np.fft.fftfreq(SIZE)[None, :] * SIZE * stretch[0]
    fy = np.fft.fftfreq(SIZE)[:, None] * SIZE * stretch[1]
    r = np.hypot(fx, fy)
    out = np.fft.ifft2(np.fft.fft2(random) * np.exp(-((r - cells) / (cells * 0.45)) ** 2)).real
    return np.clip(out / (2.5 * out.std()), -1, 1)


def cells(count, seed):
    """Tiling cells as in leather: distance to the two nearest of count^2 jittered points"""
    random = np.random.default_rng(seed)
    y, x = np.mgrid[0:SIZE, 0:SIZE] / SIZE * count
    wobble = 0.25
    x = x + wobble * grain(count, seed + 1)
    y = y + wobble * grain(count, seed + 2)
    jitter = random.uniform(0.1, 0.9, (count, count, 2))
    first = np.full((SIZE, SIZE), 9.0)
    second = first.copy()
    for i in (-1, 0, 1):
        for j in (-1, 0, 1):
            cx, cy = np.floor(x).astype(int) + i, np.floor(y).astype(int) + j
            px = cx + jitter[cy % count, cx % count, 0]
            py = cy + jitter[cy % count, cx % count, 1]
            d = np.hypot(x - px, y - py)
            second = np.where(d < first, first, np.minimum(second, d))
            first = np.minimum(first, d)
    return first, second


def fabric(name, size):
    """shade, roughness, second thread, height in cm"""
    y, x = np.mgrid[0:SIZE, 0:SIZE] / SIZE
    wave = lambda v: np.sin(2 * np.pi * v)
    flat = np.zeros((SIZE, SIZE))
    shade, rough, thread, height = flat + 0.5, flat + 0.5, flat.copy(), flat.copy()
    if name in ('denim', 'twill'):
        ribs = 22 if name == 'denim' else 30
        slub = grain(60, 1, (1, 6))
        twill = wave((x + y * 2) * ribs / 2 + 0.25 * grain(14, 2))
        along = wave(x * ribs * 1.5 + 0.3 * slub)
        height = 0.018 * twill + 0.008 * along + 0.006 * grain(90, 3)
        shade = 0.5 + 0.09 * twill + 0.05 * along + 0.11 * slub * (1.0 if name == 'denim' else 0.3) + 0.05 * grain(160, 4)
        thread = np.clip((-twill - 0.15) * 1.4, 0, 1) * np.clip(0.55 + 0.9 * grain(110, 5), 0, 1)
        rough = 0.5 - 0.1 * twill
    elif name == 'jersey':
        columns = wave(x * 34 + 0.15 * grain(20, 2))
        loops = wave(y * 46 + 0.25 * np.abs(wave(x * 17)))
        height = 0.008 * columns + 0.004 * loops + 0.004 * grain(100, 3)
        shade = 0.5 + 0.05 * columns + 0.03 * loops + 0.05 * grain(150, 4)
        thread = np.clip(grain(120, 5, (1, 2)) * 2 - 0.5, 0, 1)
    elif name in ('poplin', 'canvas'):
        count = 36 if name == 'poplin' else 24
        warp, weft = np.abs(wave(x * count / 2)), np.abs(wave(y * count / 2))
        over = (np.floor(x * count) + np.floor(y * count)) % 2
        weave = np.where(over > 0, warp, weft)
        height = (0.006 if name == 'poplin' else 0.03) * weave + 0.004 * grain(90, 3)
        shade = 0.46 + 0.07 * weave + 0.05 * grain(150, 4) + 0.04 * grain(40, 6, (1, 6))
        thread = over * 0.7
    elif name == 'rib':
        rib = wave(x * 12)
        loops = wave(y * 30 + 0.3 * np.abs(wave(x * 12)))
        height = 0.07 * rib + 0.012 * loops
        shade = 0.5 + 0.13 * rib + 0.04 * loops + 0.05 * grain(130, 4)
    elif name == 'knit':
        column = x * 16
        chevron = np.abs((column % 1) - 0.5)
        stitch = wave(y * 20 + chevron * 1.6 + 0.1 * grain(20, 2))
        gutter = np.abs(wave(column / 2)) ** 0.5
        height = 0.09 * gutter + 0.045 * stitch * gutter + 0.012 * grain(90, 3)
        shade = 0.44 + 0.07 * gutter + 0.06 * stitch + 0.07 * grain(110, 4)
        thread = np.clip(grain(70, 5, (1, 3)) * 2 - 0.6, 0, 1)
    elif name == 'fleece':
        fluff = grain(55, 1)
        fine = grain(130, 2)
        height = 0.05 * fluff + 0.02 * fine
        shade = 0.5 + 0.12 * fluff + 0.09 * fine
        rough = flat + 0.65
        thread = np.clip(grain(90, 5) * 2 - 0.8, 0, 1)
    elif name == 'felt':
        height = 0.015 * grain(80, 1) + 0.01 * grain(160, 2)
        shade = 0.5 + 0.08 * grain(40, 3) + 0.08 * grain(150, 4)
    elif name == 'leather':
        first, second = cells(56, 7)
        edge = np.clip((second - first) * 3, 0, 1)
        height = 0.035 * edge + 0.012 * grain(60, 3)
        shade = 0.44 + 0.08 * edge + 0.07 * grain(14, 4) + 0.03 * grain(120, 5)
        rough = 0.56 - 0.12 * edge + 0.08 * grain(20, 6)
    else:
        shade = 0.5 + 0.03 * grain(60, 1)
        rough = 0.5 + 0.08 * grain(30, 2)
        height = 0.003 * grain(60, 3)
    return shade, rough, thread, height


def write(folder, fabrics):
    folder.mkdir(parents=True, exist_ok=True)
    for name, size in fabrics.items():
        shade, rough, thread, height = fabric(name, size)
        png(folder / f'{name}_w.png', np.stack([shade, rough, thread], 2))
        png(folder / f'{name}_n.png', normal_map(height, size / SIZE))
