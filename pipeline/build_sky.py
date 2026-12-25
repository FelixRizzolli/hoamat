"""Make the pictures and meshes of the sky. Needs web/data/base and nothing from outside.

    python pipeline/build_sky.py            writes build/sky/ and game/Content/Hoamat/Sky/Data/horizon.json

Pictures: cloud noise (3D, as tiles), cloud map, ridges, moon, colours of the far mountains. Meshes: far
mountains around the map of areas.json, drops, lightning. Then run tools/import-sky.ps1.
"""
import json, math, os, sys
import numpy as np
from PIL import Image
from scipy import ndimage as nd
from scipy.spatial import cKDTree

from glb import Mesh

HERE = os.path.dirname(os.path.abspath(__file__))
DATA, OUT = HERE + '/../web/data', HERE + '/../build/sky'
JSON = HERE + '/../game/Content/Hoamat/Sky/Data'
AREA = (-6360, 11265, 3840, 25290)                  # the detailed map: west, north, east, south
FAR = (-40000, -20000, 40000, 40000)                # the mountains around it
REGION = json.load(open(DATA + '/region.json', encoding='utf-8'))


def montan():
    """Montan's church hill from latitude and longitude, good to some metres."""
    lat, lon = 46.3318, 11.3042
    return (lon - 11.35) * 111320 * math.cos(math.radians(lat)), -(lat - 46.5) * 111180


# ---- noise ----

def value_noise(size, cells, rng, dims):
    """Smooth random noise that repeats after `size` samples."""
    grid = rng.standard_normal((cells,) * dims)
    at = np.arange(size) * cells / size
    out = grid
    for axis in range(dims):
        i = np.floor(at).astype(int)
        t = at - i
        w = [(-t**3 + 2*t**2 - t) / 2, (3*t**3 - 5*t**2 + 2) / 2, (-3*t**3 + 4*t**2 + t) / 2, (t**3 - t**2) / 2]
        shape = [1] * out.ndim
        shape[axis] = size
        out = sum(np.take(out, (i + k - 1) % cells, axis=axis) * w[k].reshape(shape) for k in range(4))
    return out


def fbm(size, cells, octaves, rng, dims, gain=.5):
    out = sum(value_noise(size, cells * 2**o, rng, dims) * gain**o for o in range(octaves))
    return (out - out.mean()) / out.std()


def worley(size, cells, rng, dims=3):
    """1 at random points, 0 far from them, repeating."""
    grid = np.stack(np.meshgrid(*[np.arange(cells)] * dims, indexing='ij'), -1).reshape(-1, dims)
    points = (grid + rng.random((len(grid), dims))) % cells
    at = np.stack(np.meshgrid(*[np.arange(size) * cells / size] * dims, indexing='ij'), -1).reshape(-1, dims)
    d = cKDTree(points, boxsize=cells).query(at, workers=6)[0].reshape((size,) * dims)
    return np.clip(1 - d, 0, 1)


def even(a):
    """Every value equally often, 0 to 1: a threshold of 0.3 then covers 30 percent."""
    order = np.argsort(a, axis=None)
    out = np.empty(a.size)
    out[order] = np.linspace(0, 1, a.size)
    return out.reshape(a.shape)


def save(name, *channels):
    a = np.stack([np.clip(c, 0, 1) for c in channels], -1)
    Image.fromarray(np.round(a * 255).astype(np.uint8).squeeze()).save(f'{OUT}/{name}.png')


def tiles(volume, across):
    """Slices of a volume side by side, as Unreal reads them."""
    n, down = volume.shape[0], volume.shape[0] // across
    return volume.reshape(down, across, n, n).swapaxes(1, 2).reshape(down * n, across * n)


def cloud_noise():
    rng = np.random.default_rng(46)
    size = 128
    puffs = [worley(size, c, rng) for c in (5, 10, 20, 40)]
    billow = puffs[0] * .55 + puffs[1] * .3 + puffs[2] * .15
    soft = np.clip(fbm(size, 4, 5, rng, 3) * .22 + .5, 0, 1)
    body = np.clip((soft - (1 - billow) * .75) / (1 - (1 - billow) * .75), 0, 1)
    body = (body - body.min()) / (np.percentile(body, 99.8) - body.min())
    save('T_SkyShapeTiles', *(tiles(v, 16) for v in (body, puffs[1], puffs[2], puffs[3])))
    size = 64
    puffs = [worley(size, c, rng) for c in (6, 12, 24)]
    curl = fbm(size, 5, 3, rng, 3) * .2 + .5
    save('T_SkyDetailTiles', *(tiles(v, 8) for v in (*puffs, curl)))
    # mean and spread, to write good thresholds in the material
    print('shape', [(round(float(v.mean()), 2), round(float(v.std()), 2)) for v in (body, *puffs)])


def cloud_map():
    rng = np.random.default_rng(12)
    size = 1024
    groups = fbm(size, 5, 7, rng, 2, .55)
    heaps = worley(size, 34, rng, 2) * 2.2 + worley(size, 70, rng, 2)
    heaps = (heaps - heaps.mean()) / heaps.std()
    cover = even(groups * .75 + heaps * .65)
    layer = even(fbm(size, 7, 6, rng, 2, .55))
    # high clouds: streaks, bent by a slow field
    bend = fbm(size, 3, 3, rng, 2) * 34
    y, x = np.mgrid[0:size, 0:size]
    along = sum(nd.gaussian_filter(value_noise(size, cells, rng, 2), (0, 1400 / cells), mode='wrap') * cells**.45 * .6**o
                for o, cells in enumerate((12, 24, 48, 96, 192)))
    along = nd.map_coordinates(along, [(y + bend) % size, x], order=1, mode='wrap')
    streaks = even(along / along.std() + fbm(size, 4, 3, rng, 2) * .9)
    save('T_SkyCloudMap', cover, layer, streaks, even(fbm(size, 16, 6, rng, 2, .6)))


# ---- land ----

def tile(kind, bx, bz):
    return np.asarray(Image.open(f'{DATA}/base/{kind}_{bx}_{bz}.png'))


def land(box):
    """Heights every 50 m (nodes) and land cover every 25 m (cells) for a box."""
    ox, oz = REGION['origin']
    size, cell, cover = REGION['block'], REGION['cell'], REGION['cover']
    n, m = size // cell, size // cover
    x0, z0, x1, z1 = box
    H = np.zeros(((z1 - z0) // cell + 1, (x1 - x0) // cell + 1), np.float32)
    C = np.zeros(((z1 - z0) // cover, (x1 - x0) // cover), np.uint8)
    for bx in range((x0 - ox) // size, (x1 - ox) // size):
        for bz in range((z0 - oz) // size, (z1 - oz) // size):
            r, c = (oz + bz * size - z0), (ox + bx * size - x0)
            im = tile('h', bx, bz).astype(np.float32)
            H[r // cell:r // cell + n + 1, c // cell:c // cell + n + 1] = (im[..., 0] * 256 + im[..., 1]) / 10
            C[r // cover:r // cover + m, c // cover:c // cover + m] = tile('c', bx, bz)
    return H, C


def height_at(H, x, z):
    return nd.map_coordinates(H, [(np.asarray(z) - FAR[1]) / 50, (np.asarray(x) - FAR[0]) / 50], order=1, mode='nearest')


def ridges(H):
    """How far a place stands out over its surroundings: fair weather clouds grow there first."""
    wide = nd.gaussian_filter(H, 60)
    out = nd.gaussian_filter(np.clip((H - wide) / 700, -1, 1), 12)
    small = nd.zoom(out, (256 / out.shape[0], 256 / out.shape[1]), order=1) * .5 + .5
    save('T_SkyRidges', small)


# colour of each land cover class, linear light
COVER = {0: (.06, .07, .04), 1: (.016, .030, .012), 2: (.045, .06, .025), 3: (.075, .105, .032), 4: (.10, .105, .045), 5: (.16, .145, .125),
         6: (.21, .20, .185), 7: (.62, .65, .70), 8: (.03, .05, .055), 9: (.05, .07, .03), 10: (.10, .105, .06), 11: (.085, .10, .035), 12: (.05, .085, .025)}


def mountain_colours(H, C):
    lut = np.zeros((256, 3))
    for k, v in COVER.items():
        lut[k] = v
    rgb = lut[C]
    # rock is pale dolomite in the east and north, reddish porphyry around the valley
    z, x = np.mgrid[0:C.shape[0], 0:C.shape[1]].astype(np.float32) * 25 + 12
    h = nd.map_coordinates(H, [z / 50, x / 50], order=1)
    gz, gx = np.gradient(nd.gaussian_filter(H, .7), 50)
    steep = nd.map_coordinates(np.hypot(gx, gz), [z / 50, x / 50], order=1)
    rock = np.clip((steep - .85) / .5, 0, 1) * .85
    high = np.clip((h - 1700) / 600, 0, 1)[..., None]
    stone = (1 - high) * np.array([.135, .105, .09]) + high * np.array([.29, .27, .245])
    rgb = rgb * (1 - rock[..., None]) + stone * rock[..., None]
    rng = np.random.default_rng(3)
    grain = fbm(1024, 60, 4, rng, 2, .7)
    grain = np.tile(grain, (3, 4))[:C.shape[0], :C.shape[1]][..., None]
    rgb = np.clip(rgb * (1 + grain * .16), 0, 1)
    out = np.stack([nd.zoom(nd.gaussian_filter(rgb[..., k], .5), (2048 / C.shape[0], 2048 / C.shape[1]), order=1) for k in range(3)], -1)
    srgb = np.where(out <= .0031308, out * 12.92, 1.055 * np.clip(out, 0, 1) ** (1 / 2.4) - .055)
    Image.fromarray(np.round(np.clip(srgb, 0, 1) * 255).astype(np.uint8)).save(f'{OUT}/T_SkyMountains.png')


def mountains(H):
    """A grid that is fine near the map and coarse far away, with a hole where the map is."""
    def lines(a, b, lo, hi):
        out, p = [], a
        while p < b:
            out.append(p)
            d = max(lo - p, p - hi, 0)
            p += 50 if d < 1500 else 100 if d < 8000 else 250
        return np.array(out + [b], float)
    west, north, east, south = AREA
    xs, zs = lines(FAR[0], FAR[2], west, east), lines(FAR[1], FAR[3], north, south)
    gx, gz = np.meshgrid(xs, zs)
    h = height_at(H, gx, gz)
    smooth = height_at(nd.gaussian_filter(H, .8), gx, gz)
    h = np.where(np.maximum.reduce([west - gx, gx - east, north - gz, gz - south, 0 * gx]) > 6000, smooth, h)
    # it dives under the edge of the detailed map, so that no gap opens between the two
    inside = np.minimum.reduce([gx - west, east - gx, gz - north, south - gz])
    h -= np.clip((inside + 60) / 60, 0, 1) * 25
    hz, hx = np.gradient(h, zs, xs)
    n = np.stack([-hx, np.ones_like(h), -hz], -1)
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    r, c = np.mgrid[0:len(zs) - 1, 0:len(xs) - 1]
    # cells well inside the map are left out
    keep = np.minimum.reduce([inside[:-1, :-1], inside[1:, 1:], inside[:-1, 1:], inside[1:, :-1]]) < 120
    a = (r * len(xs) + c)[keep]
    b, d, e = a + 1, a + len(xs), a + len(xs) + 1
    tri = np.concatenate([np.stack([a, d, b], -1), np.stack([b, d, e], -1)])
    pos = np.stack([gx, h, gz], -1).reshape(-1, 3)
    uv = np.stack([(gx - FAR[0]) / (FAR[2] - FAR[0]), (gz - FAR[1]) / (FAR[3] - FAR[1])], -1).reshape(-1, 2)
    m = Mesh()
    m.add('Mountains', pos, n.reshape(-1, 3), [uv], tri)
    m.save(f'{OUT}/SM_SkyMountains.glb')
    print('mountains', len(tri), 'triangles')


def horizon(H):
    """Height of the mountains over the horizon in degrees for 120 directions, seen from 2 m above the ground."""
    out = {}
    for name, (x, z) in (('Montan', montan()), ('Auer', (-4060, 16956))):
        eye = float(height_at(H, [x], [z])[0]) + 2
        r = np.arange(150, 34000, 40.)
        angles = []
        for i in range(120):
            a = math.radians(i * 3)
            px, pz = x + math.sin(a) * r, z - math.cos(a) * r
            ok = (px > FAR[0]) & (px < FAR[2]) & (pz > FAR[1]) & (pz < FAR[3])
            # the earth is round, and the air bends light a little
            drop = r[ok] ** 2 / (2 * 6371000) * .87
            angles.append(round(float(np.degrees(np.arctan2(height_at(H, px[ok], pz[ok]) - drop - eye, r[ok])).max()), 2))
        out[name] = angles
        print(name, 'eye', round(eye), 'east', angles[30], 'south', angles[60], 'west', angles[90], 'north', angles[0])
    os.makedirs(JSON, exist_ok=True)
    with open(JSON + '/horizon.json', 'w') as f:
        json.dump(out, f)


# ---- moon ----

# seas and bright craters: latitude, longitude (east positive), radius in degrees, darkness
SEAS = [(33, -16, 18, .9), (28, 17, 11, 1), (8, 31, 13, 1), (17, 59, 7, 1), (-5, 51, 11, .85), (-15, 35, 6, .85), (-21, -17, 12, .75), (-24, -39, 7, .9),
        (18, -57, 20, .85), (0, -50, 16, .85), (-5, -30, 13, .75), (-10, -23, 8, .7), (13, 4, 5, .75), (56, 0, 7, .5), (57, -25, 6, .5), (56, 25, 6, .45), (2, 2, 5, .5), (2, 87, 7, .5), (45, -45, 9, .7)]
CRATERS = [(-43, -11, 3, .9, 45), (10, -20, 2.2, .7, 14), (8, -38, 1.3, .7, 9), (24, -47, 1.2, 1, 5), (-9, 61, 2, .5, 6), (16, 47, 1, .6, 7), (-20, 60, 1.5, .4, 6), (32, 30, 1, .3, 4), (62, 50, 1.5, .4, 8)]


def moon():
    size = 512
    rng = np.random.default_rng(8)
    y, x = np.mgrid[0:size, 0:size]
    px, py = (x + .5) / size * 2 - 1, 1 - (y + .5) / size * 2
    pz = np.sqrt(np.clip(1 - px * px - py * py, 0, 1))
    p = np.stack([px, py, pz], -1)
    wobble = fbm(size, 6, 6, rng, 2, .6)
    dark = np.zeros((size, size))
    for lat, lon, radius, depth in SEAS:
        la, lo = math.radians(lat), math.radians(lon)
        c = np.array([math.cos(la) * math.sin(lo), math.sin(la), math.cos(la) * math.cos(lo)])
        d = np.degrees(np.arccos(np.clip(p @ c, -1, 1))) + wobble * 2.2
        dark = np.maximum(dark, depth * np.clip((radius + 1.5 - d) / 4, 0, 1))
    albedo = 1 - .52 * dark + wobble * .035
    fine = fbm(size, 40, 4, rng, 2, .7)
    albedo += fine * .035 * (1 - dark * .6)
    for lat, lon, radius, light, rays in CRATERS:
        la, lo = math.radians(lat), math.radians(lon)
        c = np.array([math.cos(la) * math.sin(lo), math.sin(la), math.cos(la) * math.cos(lo)])
        d = np.degrees(np.arccos(np.clip(p @ c, -1, 1)))
        east = np.cross([0, 1, 0], c)
        east /= np.linalg.norm(east)
        turn = np.arctan2(p @ np.cross(c, east), p @ east)
        ray = np.clip(np.cos(turn * 7 + wobble * .5) * .5 + np.cos(turn * 12 + 1) * .5, 0, 1) ** 2
        albedo += light * (.28 * np.exp(-(d / radius) ** 2) + .16 * ray * np.exp(-d / rays * 2))
    save('T_SkyMoon', np.clip(albedo * .72, 0, 1))


# ---- meshes that the materials move ----

def drops():
    """Squares for rain, snow and splashes. The place of each one is in the UVs: corner, random x y, random z and strength."""
    rng = np.random.default_rng(5)
    count = 5000
    seed = rng.random((count, 4))
    corner = np.array([[0, 0], [1, 0], [1, 1], [0, 1]], float)
    centre = seed[:, None, :3] * 2 - 1
    pos = centre + np.concatenate([corner - .5, np.zeros((4, 1))], -1)[None] * .05
    pos = pos.reshape(-1, 3)
    uv0 = np.tile(corner, (count, 1))
    uv1 = np.repeat(seed[:, :2], 4, axis=0)
    uv2 = np.repeat(seed[:, 2:], 4, axis=0)
    first = np.arange(count)[:, None] * 4
    tri = np.concatenate([first + [0, 1, 2], first + [0, 2, 3]])
    m = Mesh()
    m.DIGITS = 5
    m.add('Drops', pos, np.tile([0., 0, 1], (len(pos), 1)), [uv0, uv1, uv2], tri)
    m.save(f'{OUT}/SM_SkyDrops.glb')


def bolt(name, seed):
    """A lightning stroke: 1000 m high, foot at the origin, a flat band that faces +X (glTF z becomes Unreal's y)."""
    rng = np.random.default_rng(seed)

    def path(a, b, rough):
        points = np.array([a, b], float)
        while np.linalg.norm(points[1] - points[0]) > 9:
            mid = (points[:-1] + points[1:]) / 2
            step = np.linalg.norm(points[1:] - points[:-1], axis=1)[:, None]
            mid += rng.normal(0, rough, mid.shape) * step
            out = np.empty((len(points) + len(mid), 2))
            out[::2], out[1::2] = points, mid
            points = out
        return points
    m = Mesh()

    def band(points, wide, bright):
        d = np.gradient(points, axis=0)
        side = np.stack([-d[:, 1], d[:, 0]], -1)
        side /= np.linalg.norm(side, axis=1, keepdims=True) + 1e-9
        w = wide * np.linspace(1, .55, len(points))[:, None]
        left, right = points - side * w, points + side * w
        flat = np.empty((len(points) * 2, 3))
        flat[::2] = np.stack([0 * left[:, 0], left[:, 1], left[:, 0]], -1)
        flat[1::2] = np.stack([0 * right[:, 0], right[:, 1], right[:, 0]], -1)
        uv = np.tile([[0., bright], [1., bright]], (len(points), 1))
        i = np.arange(len(points) - 1)[:, None] * 2
        m.add('Bolt', flat, np.tile([1., 0, 0], (len(flat), 1)), [uv], np.concatenate([i + [0, 1, 2], i + [1, 3, 2]]))
    main = path((rng.normal(0, 120), 1000), (0, 0), .13)
    band(main, 5, 1)
    for _ in range(9):
        i = int(rng.integers(len(main) // 12, int(len(main) * .75)))
        start = main[i]
        length = rng.uniform(.15, .5) * start[1]
        lean = rng.choice([-1, 1]) * rng.uniform(.5, 1.1)
        band(path(start, (start[0] + lean * length, start[1] - length), .15), 2.2, rng.uniform(.15, .45))
    m.save(f'{OUT}/{name}.glb')


def stars():
    """The bright stars as numbers for the material of the dome: direction and light; colour."""
    out = []
    for line in open(HERE + '/bright_stars.txt', encoding='utf-8'):
        if line.strip() and line[0] != '#':
            _, hours, minutes, dec, mag, colour = line.split()
            a, d = math.radians((float(hours) + float(minutes) / 60) * 15), math.radians(float(dec))
            out.append([math.cos(d) * math.cos(a), math.cos(d) * math.sin(a), math.sin(d), 10 ** (-.4 * float(mag)), float(colour)])
    with open(OUT + '/stars.json', 'w') as f:
        json.dump([[round(v, 5) for v in s] for s in out], f)
    print(len(out), 'bright stars')


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    only = sys.argv[1:]
    H, C = land(FAR)
    jobs = dict(cloud_noise=cloud_noise, cloud_map=cloud_map, ridges=lambda: ridges(H), colours=lambda: mountain_colours(H, C), mountains=lambda: mountains(H),
                horizon=lambda: horizon(H), moon=moon, drops=drops, stars=stars, bolts=lambda: [bolt(f'SM_SkyBolt{i}', 20 + i) for i in range(4)])
    for name, job in jobs.items():
        if not only or name in only:
            job()
            print(name, 'done', flush=True)
