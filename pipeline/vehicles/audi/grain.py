"""Grain for the cabin: small tiling normal maps made here (no photos) and box projected texture coordinates.

One tile is 100 mm. The files lie beside the model as grain_*.png; the glb carries them too.
"""
import os

import numpy as np

SIZE = 512
MAPS = dict(leather=('Leather', 'Grain'), alcantara=('Alcantara',), perforated=('Perforated',), twill=('Carbon',))
STRENGTH = dict(leather=.55, alcantara=.9, perforated=1.0, twill=.8)


def heights(kind, rng):
    y, x = np.mgrid[0:SIZE, 0:SIZE] / SIZE

    def cells(n):                                         # distance to the two nearest of n x n scattered points, tiling
        c = (np.stack(np.meshgrid(np.arange(n), np.arange(n), indexing='ij'), -1).reshape(-1, 2) + rng.random((n * n, 2)) * .85) / n
        grid = c.reshape(n, n, 2)
        i, j = (x * n).astype(int), (y * n).astype(int)
        best = np.full((2, SIZE, SIZE), 9.0)
        for a in (-1, 0, 1):
            for b in (-1, 0, 1):
                q = grid[(i + a) % n, (j + b) % n]
                dx, dy = q[..., 0] - x, q[..., 1] - y
                d = np.hypot(dx - np.round(dx), dy - np.round(dy)) * n
                best = np.where(d < best[0], np.stack([d, best[0]]), np.where(d < best[1], np.stack([best[0], d]), best))
        return best
    if kind == 'leather':
        a, b = cells(46)
        c, d = cells(17)
        return .16 * np.clip((b - a) * 2.2, 0, 1) + .05 * np.clip((d - c) * 2, 0, 1)
    if kind == 'alcantara':
        f = np.fft.fftfreq(SIZE) * SIZE
        r = np.hypot(*np.meshgrid(f, f))
        s = np.fft.ifft2(np.fft.fft2(rng.standard_normal((SIZE, SIZE))) * np.exp(-((r - 70) / 45) ** 2)).real
        return .07 * s / s.std()
    if kind == 'perforated':
        n = 20                                            # holes every 5 mm, rows offset
        row = np.floor(y * 2 * n)
        u, v = (x * n + .5 * (row % 2)) % 1 - .5, (y * 2 * n) % 1 - .5
        d = np.hypot(u / n * 100, v / (2 * n) * 100)
        a, b = cells(46)
        return -.55 * np.clip((1.05 - d) / .45, 0, 1) + .07 * np.clip((b - a) * 2.2, 0, 1)
    n = 24                                                # twill, about 4 mm repeat
    u, v = x * n, y * n
    over = ((np.floor(u) + np.floor(v)) % 4) < 2
    return .22 * np.where(over, np.sin(np.pi * (u % 1)), np.sin(np.pi * (v % 1))) ** .6


def normal_map(kind):
    h = heights(kind, np.random.default_rng(6)) * SIZE / 100          # millimetres -> pixels
    gx, gy = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) / 2, (np.roll(h, -1, 0) - np.roll(h, 1, 0)) / 2
    n = np.stack([-gx, -gy, np.ones_like(h)], -1)
    n /= np.linalg.norm(n, axis=-1)[..., None]
    return n * .5 + .5


def apply(bpy, mats, folder):
    """Hang the maps into the materials."""
    os.makedirs(folder, exist_ok=True)
    for kind, names in MAPS.items():
        im = bpy.data.images.new('grain_' + kind, SIZE, SIZE, alpha=False)
        im.colorspace_settings.name = 'Non-Color'
        im.pixels.foreach_set(np.concatenate([normal_map(kind), np.ones((SIZE, SIZE, 1))], -1).astype(np.float32).ravel())
        im.filepath_raw, im.file_format = os.path.join(folder, f'grain_{kind}.png'), 'PNG'
        im.save()
        im.pack()
        for name in names:
            if name not in mats:
                continue
            tree = mats[name].node_tree
            tex, bump = tree.nodes.new('ShaderNodeTexImage'), tree.nodes.new('ShaderNodeNormalMap')
            tex.image = im
            bump.inputs['Strength'].default_value = STRENGTH[kind]
            tree.links.new(tex.outputs['Color'], bump.inputs['Color'])
            tree.links.new(bump.outputs['Normal'], tree.nodes['Principled BSDF'].inputs['Normal'])


def unwrap(ob, scale=10.0):
    """Texture coordinates from the side that each face looks to; scale: tiles per metre."""
    me = ob.data
    if not any(m and m.name in sum(MAPS.values(), ()) for m in me.materials):
        return
    co = np.empty(len(me.vertices) * 3)
    me.vertices.foreach_get('co', co)
    co = co.reshape(-1, 3)
    v = np.empty(len(me.loops), np.int64)
    me.loops.foreach_get('vertex_index', v)
    n = np.empty(len(me.polygons) * 3)
    me.polygons.foreach_get('normal', n)
    many = np.empty(len(me.polygons), np.int64)
    me.polygons.foreach_get('loop_total', many)
    axis = np.repeat(np.abs(n.reshape(-1, 3)).argmax(1), many)
    pick = np.array([(1, 2), (0, 2), (0, 1)])[axis]
    uv = np.take_along_axis(co[v], pick, 1) * scale
    while me.uv_layers:                                    # joined parts may bring empty layers along
        me.uv_layers.remove(me.uv_layers[0])
    layer = me.uv_layers.new(name='UVMap')
    layer.active = layer.active_render = True
    layer.data.foreach_set('uv', uv.astype(np.float32).ravel())
