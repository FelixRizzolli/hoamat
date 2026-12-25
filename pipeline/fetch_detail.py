"""Download the province's 0.5 m terrain model around the measured roads into raw/ground_detail.npz.

    python pipeline/fetch_detail.py        after fetch_dtm.py

The file holds the difference to the 2.5 m model in centimetres, on a 1.65 m grid in game coordinates (-32768: unknown).
measured.py adds it to the terrain. About 0.5 GB to download for the SS48 and two towns.
"""
import glob, io, json, os
import numpy as np, tifffile, urllib.parse, urllib.request
from pyproj import Transformer
from scipy import ndimage as nd
from scipy.spatial import cKDTree

from fetch_dtm import CRS, HERE, RAW, URL

COVERAGE = 'p_bz-Elevation__DigitalTerrainModel-0.5m'
E0, N0, RES = 610544.75, 5121880.25, .5       # corner and pixel size of the coverage in EPSG:25832
CELL, AROUND, TILE = 1.65, 500., 500          # grid of the result, metres beside a road, size of a download


def tile(e, n):
    """Heights of the square TILE metres from (e, n), smoothed over 1.5 m. The edges are those of the source pixels."""
    e, n = e + (E0 - e) % RES, n + (N0 - n) % RES
    q = [('service', 'WCS'), ('version', '2.0.1'), ('request', 'GetCoverage'), ('coverageId', COVERAGE), ('format', 'image/tiff'),
         ('subset', f'E({e + RES / 4},{e + TILE - RES / 4})'), ('subset', f'N({n + RES / 4},{n + TILE - RES / 4})')]
    with urllib.request.urlopen(URL + '?' + urllib.parse.urlencode(q), timeout=180) as r:
        page = tifffile.TiffFile(io.BytesIO(r.read())).pages[0]
    a, m = page.asarray().astype(np.float32), page.tags['ModelTransformationTag'].value
    bad = nd.binary_dilation((a < -100) | (a > 5000), np.ones((3, 3)))
    a = nd.uniform_filter(np.where(bad, 0, a), 3, mode='nearest')
    a[bad] = np.nan
    return a, m[3], m[7]


def main():
    points = [[s[1], s[2]] for path in glob.glob(HERE + '/measured/roads/*.json')
              for r in json.load(open(path, encoding='utf-8'))['roads'] for s in r['stations']]
    tree, p = cKDTree(points), np.array(points)
    x0, z0 = np.floor((p.min(0) - AROUND) / 100) * 100
    nx, nz = np.ceil((p.max(0) + AROUND - [x0, z0]) / CELL).astype(int)
    out = np.full((nz, nx), -32768, np.int16)
    to_utm = Transformer.from_crs(CRS, 'EPSG:25832', always_xy=True)
    d = np.load(RAW + '/' + sorted(f for f in os.listdir(RAW) if f.startswith('dtm_'))[0])
    coarse = np.nan_to_num(d['h'].astype(np.float32), nan=-9e3)
    step = int((TILE - 20) / CELL)              # the squares are turned a little against the game grid
    todo = [(r, c) for r in range(0, nz, step) for c in range(0, nx, step)
            if tree.query([x0 + (c + step / 2) * CELL, z0 + (r + step / 2) * CELL])[0] < AROUND + step * CELL * .71]
    for k, (r, c) in enumerate(todo):
        x, z = np.meshgrid(x0 + np.arange(c, min(c + step, nx)) * CELL, z0 + np.arange(r, min(r + step, nz)) * CELL)
        e, n = to_utm.transform(x, -z)
        a, left, top = tile(np.floor(e.mean() - TILE / 2), np.floor(n.mean() - TILE / 2))
        fine = nd.map_coordinates(a, [(top - n) / RES - .5, (e - left) / RES - .5], order=1, cval=np.nan)
        rough = nd.map_coordinates(coarse, [(float(d['n0']) - n) / float(d['res']), (e - float(d['e0'])) / float(d['res'])], order=1)
        diff = fine - rough
        ok = np.isfinite(diff) & (np.abs(diff) < 60) & (rough > 0)
        out[r:r + step, c:c + step][ok] = np.round(diff[ok] * 100)
        if k % 20 == 0:
            print('tile', k, 'of', len(todo), flush=True)
    np.savez_compressed(RAW + '/ground_detail.npz', diff=out, x0=x0, z0=z0, cell=CELL)
    print('known', f'{(out > -32768).mean():.0%}')


if __name__ == '__main__':
    main()
