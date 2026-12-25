"""Tileable textures for rock, walls and nets beside measured roads, made from noise (no downloads, no photos).

    T_Rock, T_RockN              quartz porphyry: colour + height in alpha, normals             6 m
    T_WallStone, T_WallStoneN    rough courses with mortar and drain holes                      4 m
    T_WallConcrete, T_WallConcreteN  form boards, joints, tie holes, drain holes with stains    5 m
    T_RockNet                    grey 0.75, alpha: diamond wire 8 cm and ropes every 3 m        3 m

Colours are linear values times 2, stored without gamma, so that dark rock keeps its steps.
"""
import os
import numpy as np
from PIL import Image
from scipy import ndimage as nd
from scipy.spatial import cKDTree


def soft(rng, size, low, high, power=1.):
    f = np.hypot(*np.meshgrid(np.fft.fftfreq(size) * size, np.fft.fftfreq(size) * size))
    s = np.fft.fft2(rng.standard_normal((size, size))) * np.where((f >= low) & (f <= high), 1 / np.maximum(f, 1) ** power, 0)
    n = np.real(np.fft.ifft2(s))
    return np.clip((n - n.mean()) / n.std() / 5 + .5, 0, 1)


def cells(rng, size, count, warp, squash=1.):
    """Voronoi cells that repeat: distance to the border in pixels, cell number, offset from the cell's point."""
    p = rng.uniform(0, 1, (count, 2)) * [size, size * squash]
    y, x = np.mgrid[0:size, 0:size].astype(float)
    q = np.c_[((x + warp[0]) % size).ravel(), (((y + warp[1]) * squash) % (size * squash)).ravel()]
    q = np.minimum(q, np.nextafter([size, size * squash], 0))
    d, i = cKDTree(p, boxsize=[size, size * squash]).query(q, k=2)
    off = q - p[i[:, 0]]
    box = np.array([size, size * squash])
    off -= box * np.round(off / box)
    return ((d[:, 1] - d[:, 0]) / 2).reshape(size, size), i[:, 0].reshape(size, size), off.reshape(size, size, 2)


def save(path, channels):
    Image.fromarray(np.stack([np.round(np.clip(c, 0, 1) * 255) for c in channels], -1).astype(np.uint8)).save(path)


def normal(h, metre):
    """Normal map from heights in metres; metre: pixels per metre."""
    dx, dy = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) * metre / 2, (np.roll(h, -1, 0) - np.roll(h, 1, 0)) * metre / 2
    n = np.stack([-dx, dy, np.ones_like(h)], -1)        # rows run downwards
    n /= np.linalg.norm(n, axis=-1)[..., None]
    return [n[..., k] * .5 + .5 for k in range(3)]


mix = lambda a, b, t: np.asarray(a) * (1 - t[..., None]) + np.asarray(b) * t[..., None]


def rock(rng, out, size=2048, metres=6.):
    warp = [(soft(rng, size, 1, 6, 2.) - .5) * 260, (soft(rng, size, 1, 6, 2.) - .5) * 260]
    fine = [(soft(rng, size, 10, 60, 2.) - .5) * 12, (soft(rng, size, 10, 60, 2.) - .5) * 12]
    h, tone, crack = np.zeros((size, size)), np.zeros((size, size)), np.zeros((size, size))
    # blocks in three sizes, higher than wide, each with its own tilted face: this makes the sharp edges
    for count, squash, deep, share, wide in ((26, .5, .13, 1., 4.), (210, .55, .055, .8, 2.), (1500, .7, .016, .45, 1.3)):
        edge, cell, off = cells(rng, size, count, [warp[0] * share + fine[0], warp[1] * share + fine[1]], squash)
        r = rng.uniform(-1, 1, (count, 4))
        reach = size / np.sqrt(count)
        h += deep * (r[cell, 0] + .7 * (off[..., 0] * r[cell, 1] + off[..., 1] * r[cell, 2]) / reach)
        # most borders are only an edge between two faces; the open cracks come in patches
        line = np.clip(1 - edge / wide, 0, 1) * np.clip((soft(rng, size, 2, 16) - (.5 if count < 100 else .56)) * 9, 0, 1)
        h -= deep * .5 * line + deep * .1 * np.clip(1 - edge / (wide * 6), 0, 1)
        tone += share * r[cell, 3] * .34
        crack = np.maximum(crack, line * min(1., share + .1))
    # joints that run through many blocks: steep ones and flat ones
    y, x = np.mgrid[0:size, 0:size] / size
    for n, (a, b) in enumerate(((3, 1), (4, -1), (1, 3), (5, 1))):
        wave = x * a + y * b + (soft(rng, size, 1, 10, 1.8) - .5) * .32 + rng.uniform()
        far = np.abs(wave - np.round(wave)) / np.hypot(a, b) * size
        line = np.clip(1 - far / (2.6 if n < 3 else 1.6), 0, 1) * np.clip((soft(rng, size, 1, 9) - .45) * 8, 0, 1)
        h -= .05 * line + .03 * np.clip(1 - far / 30, 0, 1) * np.clip((soft(rng, size, 1, 9) - .4) * 5, 0, 1)
        crack = np.maximum(crack, line)
    grain = soft(rng, size, 60, 900, .6)
    h += .010 * (grain - .5) + .02 * (soft(rng, size, 6, 80) - .5)
    c = mix([.150, .092, .078], [.262, .182, .158], np.clip(.5 + tone + (soft(rng, size, 2, 20) - .5) * .8, 0, 1))
    c = mix(c, np.array([.205, .185, .185]), np.clip((soft(rng, size, 1, 9) - .5) * 3, 0, 1) * .6)      # violet grey
    c = mix(c, np.array([.30, .255, .19]), np.clip((soft(rng, size, 4, 60) - .62) * 6, 0, 1) * .5)      # lichen
    run = nd.gaussian_filter1d(soft(rng, size, 8, 120), 90, axis=0, mode='wrap')      # water stains run down
    c = c * (1 - .45 * np.clip((run - .5) * 7, 0, 1))[..., None]
    c = c * (.7 + .6 * grain)[..., None] * (1 - .62 * crack)[..., None]
    save(out + '/T_Rock.png', [*(c * 2).transpose(2, 0, 1), (h - h.min()) / np.ptp(h)])
    save(out + '/T_RockN.png', normal(h, size / metres))


def holes(size, metres, at, radius):
    y, x = np.mgrid[0:size, 0:size] * metres / size
    d, stain = np.full((size, size), 9.), np.zeros((size, size))
    for hx, hy in at:
        dx, dy = (x - hx + metres / 2) % metres - metres / 2, (y - hy + metres / 2) % metres - metres / 2
        d = np.minimum(d, np.hypot(dx, dy) / radius)
        stain = np.maximum(stain, np.exp(-(dx / (radius * 1.6)) ** 2) * np.clip(1 - dy / 1.1, 0, 1) * (dy > 0))
    return np.clip((1.1 - d) / .15, 0, 1), stain


def wall_stone(rng, out, size=2048, metres=4.):
    k = size / metres
    y, x = np.mgrid[0:size, 0:size].astype(float)
    x = x + (soft(rng, size, 3, 22, 1.6) - .5) * 60
    y = y + (soft(rng, size, 3, 22, 1.6) - .5) * 50
    rows = np.array([.31, .22, .27, .36, .20, .29, .24, .33, .21, .30, .25, .28, .37, .37])
    rows = np.r_[0, np.cumsum(rows / rows.sum())] * size
    row = np.clip(np.searchsorted(rows, y % size, side='right') - 1, 0, len(rows) - 2)
    dy = np.minimum(y % size - rows[row], rows[row + 1] - y % size)
    cell, dx = np.zeros((size, size), int), np.zeros((size, size))
    for r in range(len(rows) - 1):
        w = rng.uniform(.24, .62, 9 if r % 2 else 8)
        ends = np.r_[0, np.cumsum(w / w.sum())] * size
        m = row == r
        q = (x[m] + 137 * r) % size
        i = np.clip(np.searchsorted(ends, q, side='right') - 1, 0, len(w) - 1)
        cell[m], dx[m] = r * 10 + i, np.minimum(q - ends[i], ends[i + 1] - q)
    corner = .035 * k
    edge = np.where((dx < corner) & (dy < corner), corner - np.hypot(corner - np.minimum(dx, corner), corner - np.minimum(dy, corner)), np.minimum(dx, dy))
    stone = np.clip((edge / k - .012) / .012, 0, 1)
    r = rng.uniform(-1, 1, (len(rows) * 10, 3))
    grain = soft(rng, size, 50, 900, .6)
    bulge = np.clip(edge / k / .07, 0, 1) ** .5
    h = stone * (.035 * bulge + .018 * r[cell, 0]) + .022 * (soft(rng, size, 10, 90) - .5) * stone + .006 * (grain - .5)
    hole, stain = holes(size, metres, [(.9, 2.9), (2.95, 2.75), (1.9, .9), (3.9, .95)], .05)
    h -= .12 * hole
    c = mix([.165, .115, .10], [.31, .235, .205], np.clip(.5 + r[cell, 1] * .45 + (grain - .5) * .4, 0, 1))
    c = mix(c, np.array([.235, .225, .215]), np.clip(r[cell, 2] - .35, 0, 1) * 1.1)
    mortar = np.array([.29, .28, .26]) * (.7 + .5 * grain)[..., None]
    c = c * stone[..., None] + mortar * (1 - stone)[..., None]
    c = c * (1 - .45 * stain * (soft(rng, size, 20, 200) + .4).clip(0, 1))[..., None] * (1 - .93 * hole)[..., None]
    save(out + '/T_WallStone.png', [*(c * 2).transpose(2, 0, 1), (h - h.min()) / np.ptp(h)])
    save(out + '/T_WallStoneN.png', normal(h, k))


def wall_concrete(rng, out, size=2048, metres=5.):
    k = size / metres
    y, x = np.mgrid[0:size, 0:size] / k
    grain = soft(rng, size, 60, 900, .6)
    joint = np.minimum(x % 5., 5 - x % 5.) < .012
    board = np.minimum(x % 2.5, 2.5 - x % 2.5) < .004
    layer = np.minimum(y % 1.25, 1.25 - y % 1.25) < .004
    ties, _ = holes(size, metres, [(a, b) for a in (.6, 1.9, 3.1, 4.4) for b in (.62, 1.87, 3.12, 4.37)], .014)
    hole, stain = holes(size, metres, [(1.25, 1.6), (3.75, 1.6), (1.25, 4.1), (3.75, 4.1)], .05)
    h = .004 * (grain - .5) + .006 * (soft(rng, size, 2, 20) - .5) - .02 * joint - .003 * (board | layer) - .02 * ties - .12 * hole
    panel = rng.uniform(-1, 1, (4, 2))[(y / 1.25).astype(int) % 4, (x / 2.5).astype(int) % 2]
    c = np.array([.34, .325, .30]) * (1 + .1 * panel + .35 * (soft(rng, size, 1, 30) - .5) + .3 * (grain - .5))[..., None]
    streak = nd.gaussian_filter1d(np.repeat(soft(rng, size, 6, 200)[:1], size, 0), 3, axis=1) * soft(rng, size, 1, 6)
    c = c * (1 - .9 * np.clip(streak - .28, 0, 1))[..., None] * (1 - .5 * stain)[..., None]
    c = c * (1 - .75 * joint - .3 * (board | layer) * ~joint)[..., None] * (1 - .6 * ties)[..., None] * (1 - .93 * hole)[..., None]
    save(out + '/T_WallConcrete.png', [*(c * 2).transpose(2, 0, 1), (h - h.min()) / np.ptp(h)])
    save(out + '/T_WallConcreteN.png', normal(h, k))


def net(out, size=2048, metres=3.):
    y, x = np.mgrid[0:size, 0:size] * metres / size
    a = metres / round(metres / .083)
    # diamonds, a little higher than wide, wire 3.5 mm (drawn 5 mm: thinner lines vanish)
    u, v = (x / a + y / (a * 1.25)) % 1, (x / a - y / (a * 1.25)) % 1
    v = (x / a - y * round(metres / (a * 1.25)) / metres) % 1
    u = (x / a + y * round(metres / (a * 1.25)) / metres) % 1
    wire = np.maximum(1 - np.minimum(u, 1 - u) * a / .0032, 1 - np.minimum(v, 1 - v) * a / .0032)
    rope = 1 - np.minimum(np.minimum(x, metres - x), np.minimum(y, metres - y)) / .012
    plate = 1 - (np.hypot(np.minimum(x, metres - x), np.minimum(y, metres - y)) - .1) / .004
    alpha = np.clip(np.maximum(np.maximum(wire, rope), plate) * 2, 0, 1)
    grey = np.where(plate > 0, .17, np.where(rope > 0, .14, .105))      # weathered zinc
    save(out + '/T_RockNet.png', [grey * 2, grey * 2.02, grey * 2.04, alpha])


def write(out):
    os.makedirs(out, exist_ok=True)
    rng = np.random.default_rng(48)
    rock(rng, out)
    wall_stone(rng, out)
    wall_concrete(rng, out)
    net(out)


if __name__ == '__main__':
    import sys
    write(sys.argv[1])
