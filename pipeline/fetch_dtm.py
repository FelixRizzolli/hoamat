"""Download the province's 2.5 m terrain model for every area in areas.json into raw/.

    python pipeline/fetch_dtm.py
"""
import io, json, os, time, urllib.parse, urllib.request
import numpy as np, tifffile
from pyproj import Transformer

HERE = os.path.dirname(os.path.abspath(__file__))
RAW = HERE + '/../raw'
CRS = '+proj=tmerc +lat_0=46.5 +lon_0=11.35 +k=1 +x_0=0 +y_0=0 +ellps=WGS84'
URL = 'https://geoservices9.civis.bz.it/geoserver/ows'
COVERAGE = 'p_bz-Elevation__DigitalTerrainModel-2.5m'
# Grid of the coverage in EPSG:25832: first pixel centre, pixel size.
E0, N0, RES = 605000.0, 5220800.0, 2.5
TILE = 1600


def window(area):
    """Pixel window (col0, row0, col1, row1) that covers the area with a small margin."""
    to_utm = Transformer.from_crs(CRS, 'EPSG:25832', always_xy=True)
    w = area['components'][0] * area['quads'] * area['cell']
    h = area['components'][1] * area['quads'] * area['cell']
    xs = [area['x0'], area['x0'] + w]
    zs = [area['z0'], area['z0'] + h]
    e, n = to_utm.transform([x for x in xs for _ in zs], [-z for _ in xs for z in zs])
    return (int((min(e) - E0) / RES) - 8, int((N0 - max(n)) / RES) - 8,
            int((max(e) - E0) / RES) + 9, int((N0 - min(n)) / RES) + 9)


def get(c0, r0, c1, r1):
    q = [('service', 'WCS'), ('version', '2.0.1'), ('request', 'GetCoverage'), ('coverageId', COVERAGE),
         ('format', 'image/tiff'),
         ('subset', f'E({E0 + (c0 - .5) * RES},{E0 + (c1 - .5) * RES})'),
         ('subset', f'N({N0 - (r1 - .5) * RES},{N0 - (r0 - .5) * RES})')]
    for attempt in range(4):
        try:
            with urllib.request.urlopen(URL + '?' + urllib.parse.urlencode(q), timeout=180) as r:
                a = tifffile.imread(io.BytesIO(r.read()))
            break
        except Exception as error:
            if attempt == 3:
                raise
            print('retry', error)
            time.sleep(5)
    if a.shape != (r1 - r0, c1 - c0):
        raise SystemExit(f'unexpected tile size {a.shape}, wanted {(r1 - r0, c1 - c0)}')
    return a.astype(np.float32)


if __name__ == '__main__':
    os.makedirs(RAW, exist_ok=True)
    for area in json.load(open(HERE + '/areas.json')):
        c0, r0, c1, r1 = window(area)
        out = np.empty((r1 - r0, c1 - c0), np.float32)
        for r in range(r0, r1, TILE):
            for c in range(c0, c1, TILE):
                re, ce = min(r + TILE, r1), min(c + TILE, c1)
                out[r - r0:re - r0, c - c0:ce - c0] = get(c, r, ce, re)
                print(area['id'], 'tile', r - r0, c - c0, flush=True)
        out[out < -100] = np.nan
        np.savez_compressed(f"{RAW}/dtm_{area['id']}.npz", h=out, e0=E0 + c0 * RES, n0=N0 - r0 * RES, res=RES)
        print(area['id'], out.shape, 'height', np.nanmin(out), np.nanmax(out), 'missing', f'{np.isnan(out).mean():.2%}')
