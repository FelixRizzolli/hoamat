"""Roads, railways and rivers of one area from raw/osm_<area>.json (see fetch_osm.py).

Ways are cut wherever they meet, so that every junction is a common end point.
"""
import collections, json, os
import numpy as np
from pyproj import Transformer

from roadnet import RAIL, RIVER

CRS = '+proj=tmerc +lat_0=46.5 +lon_0=11.35 +k=1 +x_0=0 +y_0=0 +ellps=WGS84'
# class number and usual width in metres
KINDS = {'motorway': (0, 11.), 'trunk': (1, 10.), 'primary': (2, 8.5), 'secondary': (3, 7.5), 'tertiary': (4, 6.5),
         'unclassified': (5, 5.), 'residential': (6, 5.5), 'living_street': (6, 5.), 'service': (7, 4.5)}
RIVERS = {'Etsch': 46., 'Eisack': 34., 'Talfer': 32.}
LANE = 3.25


def number(text):
    try:
        return float(str(text).split(';')[0].replace('m', '').replace(',', '.'))
    except ValueError:
        return None


def name_of(t):
    de, it, name = t.get('name:de'), t.get('name:it'), t.get('name', '')
    return f'{de} - {it}' if de and it and de != it else name or de or it or ''


def road_kind(t):
    """Class number, width, link and one-way of a road, or None."""
    h = t.get('highway', '')
    link = h.endswith('_link')
    base = KINDS.get(h.removesuffix('_link'))
    if not base or t.get('area') == 'yes':
        return None
    cls, width = base
    oneway = t.get('oneway') in ('yes', '-1') or t.get('junction') == 'roundabout' or h == 'motorway'
    lanes = int(number(t.get('lanes', '')) or 0)
    if link:
        width = 5.5 if lanes < 2 else 8.
    elif cls <= 4:
        if lanes == 1:
            width = 5.
        elif lanes > 2:
            width += (lanes - 2) * LANE
        elif oneway and cls:
            width = 7.5
    elif oneway:
        width = min(width, 4.5)
    own = number(t.get('width', ''))
    if own and cls > 0 and 3 <= own <= 20:
        width = own
    return cls, float(width), link, oneway


def in_circles(p, circles):
    return any(np.hypot(*(p - c[:2]).T).min() < c[2] for c in circles)


def load(area, raw):
    """Lines with cls, name, width, p (metres, x east and z south), bridge, tunnel, layer, link and oneway.

    "railway": false in the area leaves the railway out. "crossings" names a file in measured/ with single ways of the map:
    openRoads are open although the map says tunnel, noPiers are bridges whose piers come from elsewhere, heights are measured."""
    special = dict(openRoads={}, noPiers={}, heights={})
    if area.get('crossings'):
        with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'measured', area['crossings']), encoding='utf-8') as f:
            special.update(json.load(f))
    data = json.load(open(f"{raw}/osm_{area.get('data', area['id'])}.json", encoding='utf-8'))['elements']
    to_local = Transformer.from_crs('EPSG:4326', CRS, always_xy=True)
    x0, z0 = area['x0'] + 15, area['z0'] + 15
    x1, z1 = (a + c * area['quads'] * area['cell'] - 30 for a, c in zip((x0, z0), area['components']))
    ways, uses = [], collections.Counter()
    for e in data:
        t = e.get('tags', {})
        if e['type'] != 'way' or not ('highway' in t or 'railway' in t or 'waterway' in t):
            continue
        tunnel = t.get('tunnel') in ('yes', 'avalanche_protector', 'building_passage') or t.get('covered') == 'yes'
        o = dict(name=name_of(t), bridge=t.get('bridge', 'no') != 'no', tunnel=tunnel, link=False, oneway=False)
        if t.get('waterway') == 'river':
            width = next((w for key, w in RIVERS.items() if key in o['name']), 12.)
            o.update(cls=RIVER, width=width, tunnel=False, bridge=False)
        elif 'railway' in t and 'highway' not in t:
            if t.get('service') or tunnel or not area.get('railway', True):
                continue
            o.update(cls=RAIL, width=3.6)
        else:
            kind = road_kind(t)
            if not kind:
                continue
            o.update(zip(('cls', 'width', 'link', 'oneway'), kind))
            if t.get('tunnel') == 'building_passage':
                o['tunnel'] = False
        x, y = to_local.transform([g['lon'] for g in e['geometry']], [g['lat'] for g in e['geometry']])
        p = np.c_[x, -np.array(y)]
        if o['cls'] == 7 and not in_circles(p, area.get('service', [])):
            continue
        layer = number(t.get('layer', ''))
        o['layer'] = int(layer) if layer is not None else 1 if o['bridge'] else -1 if o['tunnel'] else 0
        way = str(e['id'])
        o.update({k: v for k, v in dict(open=way in special['openRoads'], bare=way in special['noPiers'],
                                        fixed=special['heights'].get(way)).items() if v})
        if t.get('oneway') == '-1':
            p, e['nodes'] = p[::-1], e['nodes'][::-1]
        group = min(o['cls'], RAIL) if o['cls'] >= RAIL else 0
        ways.append((o, p, [(group, o['cls'] == RIVER, n) for n in e['nodes']]))
        for n in set(ways[-1][2]):
            uses[n] += 1
        for n in (ways[-1][2][0], ways[-1][2][-1]):
            uses[n] += 1
    lines = []
    for o, p, ids in ways:
        inside = (p[:, 0] > x0) & (p[:, 0] < x1) & (p[:, 1] > z0) & (p[:, 1] < z1)
        a = 0
        for b in range(1, len(p)):
            if uses[ids[b]] > 1 or b == len(p) - 1 or not inside[b]:
                part, keep = p[a:b + 1], inside[a:b + 1]
                part = part[keep]
                if len(part) > 1:
                    part = part[np.r_[True, np.hypot(*np.diff(part, axis=0).T) > .05]]
                if len(part) > 1 and np.hypot(*np.diff(part, axis=0).T).sum() > .6:
                    lines.append(dict(o, p=part))
                a = b
    return connected(lines)


def connected(lines):
    """Without tunnels and bridges that join no ordinary road, such as garage ramps."""
    key = lambda q: tuple(np.round(q, 1))
    reached = {key(l['p'][k]) for l in lines if not (l['bridge'] or l['tunnel']) for k in (0, -1)}
    loose = [l for l in lines if l['bridge'] or l['tunnel']]
    while True:
        joined = [l for l in loose if key(l['p'][0]) in reached or key(l['p'][-1]) in reached]
        if not joined:
            break
        reached |= {key(l['p'][k]) for l in joined for k in (0, -1)}
        loose = [l for l in loose if not any(l is j for j in joined)]
    return [l for l in lines if not any(l is j for j in loose)]


def polygon(area, raw, way):
    """Corner points of one mapped area, for example a car park."""
    data = json.load(open(f"{raw}/osm_{area.get('data', area['id'])}.json", encoding='utf-8'))['elements']
    e = next(e for e in data if e['type'] == 'way' and e['id'] == way)
    x, y = Transformer.from_crs('EPSG:4326', CRS, always_xy=True).transform(
        [g['lon'] for g in e['geometry']], [g['lat'] for g in e['geometry']])
    return np.c_[x, -np.array(y)]
