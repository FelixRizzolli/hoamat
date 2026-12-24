"""The mountains around the area, from the coarse 50 m terrain. They are only there to be looked at."""
import numpy as np
from scipy import ndimage as nd

from glb import Mesh

NEAR, FINE, COARSE, REACH, TILE = 2000., 50., 250., 32000., 16000.


def sheet(tiles, origin, area, heights, G, cell, inner, outer, sink, name):
    """Grid of one cell size in the ring between two distances from the edge of the area."""
    x0, z0 = area['x0'], area['z0']
    w, h = (c * area['quads'] * area['cell'] for c in area['components'])
    # the grid runs through the edges of the area
    axis = lambda a, size: np.unique(np.r_[a - np.arange(0, outer + 1, cell), a + size + np.arange(0, outer + 1, cell),
                                           np.linspace(a, a + size, int(round(size / cell)) + 1),
                                           a + cell, a + size - cell])
    X, Z = np.meshgrid(axis(x0, w), axis(z0, h))
    away = lambda x, z: np.maximum(np.maximum(x0 - x, x - x0 - w), np.maximum(z0 - z, z - z0 - h))
    gap = away(X, Z)
    near = np.clip(X, x0, x0 + w), np.clip(Z, z0, z0 + h)
    edge = nd.map_coordinates(G, [(near[1] - z0) / area['cell'], (near[0] - x0) / area['cell']], order=1, mode='nearest')
    # it meets the detailed terrain at the edge and turns into the coarse one farther out
    Y = heights(X, Z)
    Y += (edge - heights(*near)) * np.exp(-np.maximum(gap, 0) / 500)
    Y -= np.where(gap < -1, 40, 0) + sink
    normal = np.dstack([-np.gradient(Y, X[0], axis=1), np.ones(X.shape), -np.gradient(Y, Z[:, 0], axis=0)])
    normal /= np.linalg.norm(normal, axis=2)[..., None]
    middle = (gap[:-1, :-1] + gap[1:, 1:]) / 2
    use = (middle > inner) & (middle < outer) & np.isfinite(Y[:-1, :-1] + Y[1:, :-1] + Y[:-1, 1:] + Y[1:, 1:])
    ti = ((X[:-1, :-1] - x0) // TILE).astype(int)
    tj = ((Z[:-1, :-1] - z0) // TILE).astype(int)
    for i, j in sorted(set(zip(ti[use].tolist(), tj[use].tolist()))):
        r, c = np.nonzero(use & (ti == i) & (tj == j))
        n = X.shape[1]
        quad = np.stack([r * n + c, r * n + c + 1, (r + 1) * n + c, (r + 1) * n + c + 1], 1)
        ids, tri = np.unique(quad[:, [0, 1, 2, 1, 3, 2]].reshape(-1, 3), return_inverse=True)
        at = np.array([x0 + i * TILE, 0., z0 + j * TILE])
        pos = np.c_[X.ravel()[ids], Y.ravel()[ids], Z.ravel()[ids]] - at
        key = (name, i + 20, j + 20)
        tiles[key], origin[key] = Mesh(), at
        tiles[key].add('M_Terrain', pos, normal.reshape(-1, 3)[ids], [pos[:, [0, 2]] / 100], tri.reshape(-1, 3))


def build(tiles, origin, area, heights, G):
    sheet(tiles, origin, area, heights, G, FINE, -FINE, NEAR, 0, 'Border')
    sheet(tiles, origin, area, heights, G, COARSE, NEAR - COARSE, REACH, 12, 'Far')
