"""Tileable textures for the road materials, made from noise (no downloads).

    T_RoadStones   R brightness of the aggregate, G roughness, B fine noise   (covers about 1.6 m)
    T_RoadStonesN  normal map of the same stones
    T_RoadNoise    R and A soft noise, G cracks, B blotches                   (stretched to many metres)
"""
import os
import numpy as np
from PIL import Image
from scipy.spatial import cKDTree

SIZE = 1024


def soft(rng, low, high):
    """Seamless noise with features between SIZE / high and SIZE / low texels, scaled to 0..1."""
    f = np.hypot(*np.meshgrid(np.fft.fftfreq(SIZE) * SIZE, np.fft.fftfreq(SIZE) * SIZE))
    spectrum = np.fft.fft2(rng.standard_normal((SIZE, SIZE)))
    spectrum *= np.where((f >= low) & (f <= high), 1 / np.maximum(f, 1), 0)
    n = np.real(np.fft.ifft2(spectrum))
    return np.clip((n - n.mean()) / n.std() / 5 + .5, 0, 1)


def cells(rng, count, warp=None):
    """Distance to the nearest and second nearest of count random points, and which one is nearest."""
    points = rng.uniform(0, SIZE, (count, 2))
    y, x = np.mgrid[0:SIZE, 0:SIZE].astype(float)
    if warp is not None:
        x, y = x + warp[0], y + warp[1]
    d, i = cKDTree(points, boxsize=SIZE).query(np.c_[x.ravel() % SIZE, y.ravel() % SIZE], k=2)
    return d[:, 0].reshape(SIZE, SIZE), d[:, 1].reshape(SIZE, SIZE), i[:, 0].reshape(SIZE, SIZE)


def save(path, channels):
    a = np.stack([np.round(np.clip(c, 0, 1) * 255) for c in channels], -1).astype(np.uint8)
    Image.fromarray(a).save(path)


def write(out):
    os.makedirs(out, exist_ok=True)
    rng = np.random.default_rng(3)
    # stones of about 8 mm in a binder
    near, second, stone = cells(rng, 26000)
    tone = rng.uniform(0, 1, stone.max() + 1)[stone]
    inside = np.clip((second - near) / 2.5, 0, 1)
    fine = soft(rng, 180, 500)
    bright = .5 + (tone - .5) * .9 * inside + (fine - .5) * .5 - .12 * (1 - inside)
    height = inside * (.6 + .4 * tone) + (fine - .5) * .6
    save(out + '/T_RoadStones.png', [bright, .5 + (fine - .5) - (tone - .5) * .5, soft(rng, 40, 200)])
    dx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) * 1.3
    dy = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) * 1.3
    n = np.stack([-dx, -dy, np.ones_like(dx)], -1)
    n /= np.linalg.norm(n, axis=-1)[..., None]
    save(out + '/T_RoadStonesN.png', [n[..., i] * .5 + .5 for i in range(3)])
    # cracks: borders of large irregular cells, only some of them visible
    warp = [(soft(rng, 4, 60) - .5) * 90, (soft(rng, 4, 60) - .5) * 90]
    near, second, _ = cells(rng, 40, warp)
    cracks = np.clip(1 - (second - near) / 3.0, 0, 1) * np.clip((soft(rng, 2, 12) - .42) * 4, 0, 1)
    save(out + '/T_RoadNoise.png', [soft(rng, 1, 24), cracks, soft(rng, 6, 60), soft(rng, 3, 100)])
