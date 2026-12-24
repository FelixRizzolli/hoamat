"""Procedural textures of the character studio. All tile, colour is sRGB, alpha is roughness.

    python textures.py <out folder>
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

rng = np.random.default_rng(7)


def noise(size, sx, sy):
    """Tileable noise, 0..1. sx, sy: size of the blobs in pixels."""
    h, w = size
    fx = np.fft.fftfreq(w)[None, :]
    fy = np.fft.fftfreq(h)[:, None]
    f = np.fft.fft2(rng.standard_normal((h, w))) * np.exp(-((fx * sx) ** 2 + (fy * sy) ** 2) * 4)
    n = np.real(np.fft.ifft2(f))
    return np.clip((n - n.mean()) / (n.std() * 5) + .5, 0, 1)


def mix(a, b, t):
    return np.asarray(a, float) + (np.asarray(b, float) - np.asarray(a, float)) * t[..., None]


def save(path, colour, rough, height=None, strength=1.0):
    rgba = np.dstack([np.clip(colour, 0, 255), np.clip(rough, 0, 1) * 255])
    Image.fromarray(rgba.astype(np.uint8), 'RGBA').save(f'{path}.png')
    if height is not None:
        dx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) * strength
        dy = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) * strength
        n = np.dstack([-dx, -dy, np.ones_like(dx)])
        n /= np.linalg.norm(n, axis=2)[..., None]
        Image.fromarray(((n * .5 + .5) * 255).astype(np.uint8), 'RGB').save(f'{path}_N.png')


def wood(path, light, dark, rough, knots, wear=0.0, wavy=1.0):
    """Grain runs along U. One tile is 1 m by 1 m."""
    size = (1024, 1024)
    y = np.linspace(0, 1, 1024, endpoint=False)[:, None] * np.ones((1, 1024))
    x = np.linspace(0, 1, 1024, endpoint=False)[None, :] * np.ones((1024, 1))
    warp = ((noise(size, 420, 70) - .5) * .09 + (noise(size, 130, 24) - .5) * .02) * wavy
    bend = np.zeros(size)
    spots = np.zeros(size)
    for _ in range(knots):
        cx, cy, r = rng.random(), rng.random(), rng.uniform(.008, .02)
        dx = (x - cx + .5) % 1 - .5
        dy = (y - cy + .5) % 1 - .5
        d = np.hypot(dx / 2.2, dy)
        bend += np.sign(dy) * r * 1.6 * np.exp(-(d / (r * 2.5)) ** 2)
        spots = np.maximum(spots, np.clip(1.4 - d / r, 0, 1))
    v = y + warp + bend
    # year rings: thin dark late wood, unevenly spaced
    rings = ((v * 34 + np.sin(v * 2 * np.pi * 5) * .9 + np.sin(v * 2 * np.pi * 13) * .4) % 1.0)
    late = np.clip((rings - .55) / .35, 0, 1) * np.clip((1 - rings) / .08, 0, 1)
    fibre = noise(size, 60, 1.6) - .5
    cloud = noise(size, 300, 110) - .5
    tone = np.clip(late * .75 + fibre * .55 + cloud * .9 + .12, 0, 1)
    colour = mix(light, dark, tone)
    colour = colour * (1 - spots[..., None] * .62)
    scuff = np.clip((noise(size, 90, 50) - .55) * 3, 0, 1) * wear
    colour = colour * (1 - scuff[..., None] * .18)
    r = rough + late * -.06 + (noise(size, 160, 90) - .5) * .25 + scuff * .2
    save(path, colour, r, late * .5 + fibre * .35 + spots, 1.6)


def plaster(path):
    size = (1024, 1024)
    big, small = noise(size, 220, 220), noise(size, 12, 12)
    colour = mix([214, 207, 192], [226, 220, 208], big)
    save(path, colour, np.full(size, .9), big * 3 + small, 1.5)


def glaze(path):
    size = (1024, 1024)
    pool = noise(size, 150, 150)
    speck = np.clip((noise(size, 7, 7) - .72) * 6, 0, 1)
    colour = mix([66, 104, 74], [118, 152, 104], pool) * (1 - speck[..., None] * .4)
    save(path, colour, .13 + noise(size, 50, 50) * .12, noise(size, 70, 70), 2.0)


def linen(path, a, b):
    size = (1024, 1024)
    warp, weft = noise(size, 1.5, 26), noise(size, 26, 1.5)
    weave = (warp + weft) / 2
    colour = mix(a, b, np.clip((weave - .5) * 2.5 + .5, 0, 1))
    save(path, colour, np.full(size, .93), weave * 2, 1.2)


def stoneware(path, colour, rough):
    size = (512, 512)
    n = noise(size, 60, 60)
    speck = np.clip((noise(size, 4, 4) - .7) * 5, 0, 1)
    c = mix(np.array(colour) * .85, np.array(colour) * 1.08, n) * (1 - speck[..., None] * .25)
    save(path, c, rough + (n - .5) * .1, n, .8)


def gravel(path):
    size = (1024, 1024)
    stones, big = noise(size, 9, 9), noise(size, 200, 200)
    colour = mix([84, 96, 52], [150, 150, 96], stones) * (.8 + big * .4)[..., None]
    save(path, colour, np.full(size, .95), stones * 2, 0.8)


def ridge(width, base, rough, sharp, seed):
    """A mountain line that closes around the circle"""
    g = np.random.default_rng(seed)
    x = np.linspace(0, 2 * np.pi, width, endpoint=False)
    line = np.zeros(width)
    for k in range(3, 90):
        line += np.sin(x * k + g.uniform(0, 7)) * g.uniform(.4, 1) / k ** sharp
    return base + line / np.abs(line).max() * rough


def panorama(path, night):
    """Around the horizon: u is the compass, v the height from -30 to +60 degrees"""
    w, h = 4096, 1024
    elevation = np.linspace(60, -30, h)[:, None] * np.ones((1, w))
    t = np.clip(elevation / 55, 0, 1)
    sky = mix([196, 210, 226], [104, 144, 196], t ** .7) if not night else mix([42, 52, 82], [10, 16, 34], t)
    cloud = np.clip((noise((h, w), 190, 55) - .52) * 3.2, 0, 1) * np.clip((elevation - 6) / 10, 0, 1)
    sky = sky + (np.array([238, 240, 242] if not night else [40, 46, 66]) - sky) * (cloud * .85)[..., None]
    rock = noise((h, w), 14, 46)
    layers = [
        # height in degrees, roughness, sharpness, colour a, colour b
        (15, 9, 1.25, [128, 142, 168], [186, 184, 186], 3),     # far rock
        (9, 4.5, 1.3, [78, 104, 112], [104, 128, 120], 11),     # wooded hills
        (4.5, 2.5, 1.2, [58, 78, 60], [88, 106, 74], 23),       # forest
        (1.2, .8, 1.0, [112, 126, 78], [150, 156, 100], 31),     # meadow
    ]
    picture = sky
    grain = noise((h, w), 5, 4) - .5
    for base, rough, sharp, a, b, seed in layers:
        line = ridge(w, base, rough, sharp, seed)[None, :]
        inside = np.clip((line - elevation) * 14 + .5, 0, 1)
        fill = mix(a, b, np.clip((noise((h, w), 30, 18) - .5) * 1.6 + .5, 0, 1))
        if seed == 3:
            # snow free dolomite rock with gullies
            fill = mix(a, b, np.clip((rock - .45) * 3 + (elevation - 12) / 12, 0, 1))
        # trees and tufts, so that the near land is not a flat colour
        if seed in (23, 31, 11):
            fill = fill + (grain * (38 if seed == 23 else 24))[..., None]
        if night:
            fill = fill * np.array([.1, .12, .2])
        picture = picture + (fill - picture) * inside[..., None]
    if night:
        g = np.random.default_rng(5)
        for _ in range(70):
            x, y = int(g.integers(0, w)), int(np.interp(g.uniform(1, 6), [-30, 60], [h, 0]))
            picture[y - 2:y + 2, x - 2:x + 2] = [255, 196, 110]
    Image.fromarray(np.clip(picture, 0, 255).astype(np.uint8), 'RGB').save(f'{path}.png')


def main(out):
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    wood(out / 'T_Panel', [160, 122, 84], [108, 78, 50], .5, 5, wavy=.55)
    wood(out / 'T_Floor', [132, 106, 80], [90, 68, 48], .58, 3, wear=1.0, wavy=.3)
    wood(out / 'T_Furniture', [112, 80, 52], [64, 43, 27], .4, 3, wear=.5, wavy=.5)
    plaster(out / 'T_Plaster')
    glaze(out / 'T_Glaze')
    linen(out / 'T_Linen', [205, 196, 176], [228, 221, 204])
    linen(out / 'T_Cushion', [104, 34, 30], [138, 52, 42])
    stoneware(out / 'T_Stoneware', [198, 186, 162], .25)
    stoneware(out / 'T_Blue', [60, 82, 120], .2)
    gravel(out / 'T_Gravel')
    panorama(out / 'T_Day', False)
    panorama(out / 'T_Night', True)


if __name__ == '__main__':
    main(sys.argv[1])
