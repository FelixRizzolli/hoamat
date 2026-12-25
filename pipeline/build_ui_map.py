"""Build what the interface shows of the world: map, route graph, places and the skyline of the title.

Reads build/<area>/roads.json, heightmap.png and area.json (from build_area.py) and web/data/. Settings are in
ui_map.json. Writes into game/Content/Hoamat/UI/:
  map.json      places, road names and roads, cut at every junction so that they are also the route graph
  heights.r16   terrain heights in decimetres, little endian, for the relief
  skyline.json  the horizon seen from one point, in layers from near to far

  python pipeline/build_ui_map.py [--build <folder with the area>]
"""
import argparse
import array
import collections
import json
import math
import os
import sys

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
OUT = ROOT + '/game/Content/Hoamat/UI'
CLASSES = ['motorway', 'trunk', 'primary', 'secondary', 'tertiary', 'unclassified', 'residential', 'rail', 'river']
DRIVABLE = 7
EARTH = 7.4e6    # radius with the usual bending of light, for the curvature


def simplify(points, tolerance):
    """Douglas-Peucker on (x, y, z), judged in the plane"""
    keep = [False] * len(points)
    keep[0] = keep[-1] = True
    stack = [(0, len(points) - 1)]
    while stack:
        a, b = stack.pop()
        (ax, _, az), (bx, _, bz) = points[a], points[b]
        dx, dz = bx - ax, bz - az
        length = dx * dx + dz * dz
        worst, at = tolerance, -1
        for i in range(a + 1, b):
            x, _, z = points[i]
            t = max(0, min(1, ((x - ax) * dx + (z - az) * dz) / length)) if length else 0
            d = math.hypot(x - ax - dx * t, z - az - dz * t)
            if d > worst:
                worst, at = d, i
        if at >= 0:
            keep[at] = True
            stack += [(a, at), (at, b)]
    return [p for p, k in zip(points, keep) if k]


def cut_at_junctions(lines, reach):
    """Every end of a road that lies on another road becomes a node there. Returns pieces (line, points, node, node)."""
    grid = collections.defaultdict(list)
    for li, line in enumerate(lines):
        if line['kind'] < DRIVABLE:
            for pi, (x, y, z) in enumerate(line['points']):
                grid[int(x // reach), int(z // reach)].append((li, pi))
    nodes = []
    cuts = collections.defaultdict(dict)

    def near(x, y, z):
        found = {}
        for i in range(int(x // reach) - 1, int(x // reach) + 2):
            for j in range(int(z // reach) - 1, int(z // reach) + 2):
                for li, pi in grid.get((i, j), ()):
                    p = lines[li]['points'][pi]
                    d = math.hypot(p[0] - x, p[2] - z)
                    # a road that passes above or below is no junction
                    if d <= reach and abs(p[1] - y) < 2.5 and d < found.get(li, (1e9,))[0]:
                        found[li] = (d, pi)
        return found

    for li, line in enumerate(lines):
        if line['kind'] >= DRIVABLE:
            continue
        for end in (0, len(line['points']) - 1):
            if end in cuts[li]:
                continue
            node = len(nodes)
            x, y, z = line['points'][end]
            nodes.append((x, z))
            cuts[li][end] = node
            for other, (_, pi) in near(x, y, z).items():
                last = len(lines[other]['points']) - 1
                pi = 0 if pi <= 1 else last if pi >= last - 1 else pi
                if other != li and pi not in cuts[other]:
                    cuts[other][pi] = node
                elif other != li:
                    # both are nodes already, so they are the same one
                    old = cuts[other][pi]
                    for table in cuts.values():
                        for key, value in table.items():
                            if value == node:
                                table[key] = old
                    node = old
    pieces = []
    for li, line in enumerate(lines):
        if line['kind'] >= DRIVABLE:
            pieces.append((line, line['points'], -1, -1))
            continue
        at = sorted(cuts[li].items())
        for (a, na), (b, nb) in zip(at, at[1:]):
            points = list(line['points'][a:b + 1])
            for i, n in ((0, na), (-1, nb)):
                points[i] = (nodes[n][0], points[i][1], nodes[n][1])
            pieces.append((line, points, na, nb))
    return pieces


def both(name):
    """German and Italian part of a road name"""
    parts = [p.strip() for p in name.split(' - ')]
    return (parts[0], parts[1]) if len(parts) == 2 else (name, name)


def places(lines, towns, area, hamlets):
    out = []
    x0, z0, x1, z1 = area
    for t in towns:
        x, z = t['start'][:2]
        if x0 < x < x1 and z0 < z < z1:
            out.append(dict(id=t['id'], kind='town', de=t['de'], it=t['it'], x=round(x), z=round(z)))
    for wanted in hamlets:
        points = [p for l in lines if both(l['name'])[0] == wanted for p in l['points']]
        if not points:
            sys.exit('no road is named after the hamlet ' + wanted)
        names = collections.Counter(both(l['name']) for l in lines if both(l['name'])[0] == wanted).most_common(1)[0][0]
        mx = sum(p[0] for p in points) / len(points)
        mz = sum(p[2] for p in points) / len(points)
        x, _, z = min(points, key=lambda p: math.hypot(p[0] - mx, p[2] - mz))
        out.append(dict(id=wanted.lower().replace('ü', 'ue'), kind='hamlet', de=names[0], it=names[1], x=round(x), z=round(z)))
    return out


class Region:
    """Heights of the base pack, 50 m cells"""

    def __init__(self):
        with open(ROOT + '/web/data/region.json', encoding='utf-8') as f:
            data = json.load(f)
        self.origin, self.block, self.cell, self.towns = data['origin'], data['block'], data['cell'], data['towns']
        self.tiles = {}

    def tile(self, i, j):
        if (i, j) not in self.tiles:
            path = f'{ROOT}/web/data/base/h_{i}_{j}.png'
            self.tiles[i, j] = Image.open(path).convert('RGB').load() if os.path.exists(path) else None
        return self.tiles[i, j]

    def height(self, x, z):
        x, z = x - self.origin[0], z - self.origin[1]
        tile = self.tile(int(x // self.block), int(z // self.block))
        if not tile:
            return None
        u, v = (x % self.block) / self.cell, (z % self.block) / self.cell
        a, c = int(u), int(v)
        u, v = u - a, v - c
        q = [(p[0] * 256 + p[1]) / 10 for p in (tile[a, c], tile[a + 1, c], tile[a, c + 1], tile[a + 1, c + 1])]
        if min(q) <= 1:
            return None    # outside the province
        return (q[0] * (1 - u) + q[1] * u) * (1 - v) + (q[2] * (1 - u) + q[3] * u) * v


def skyline(region, s):
    x, z = s['from']
    eye = region.height(x, z) + s['eye']
    layers = []
    for near, far in s['bands']:
        layer = []
        for k in range(s['points']):
            a = math.radians(s['angles'][0] + (s['angles'][1] - s['angles'][0]) * k / (s['points'] - 1))
            best, d = -.2, near
            while d < far:
                h = region.height(x + math.sin(a) * d, z - math.cos(a) * d)
                if h is not None:
                    best = max(best, (h - eye - d * d / 2 / EARTH) / d)
                d += 20 if d < 5000 else 40
            layer.append(round(best * 10000))
        layers.append(layer)
    # slope times 10000, from left to right
    return dict(angles=s['angles'], layers=layers)


def main():
    args = argparse.ArgumentParser()
    with open(HERE + '/ui_map.json', encoding='utf-8') as f:
        settings = json.load(f)
    args.add_argument('--build', default=f"{ROOT}/build/{settings['area']}")
    build = args.parse_args().build
    os.makedirs(OUT, exist_ok=True)

    with open(build + '/area.json', encoding='utf-8') as f:
        area = json.load(f)
    with open(build + '/roads.json', encoding='utf-8') as f:
        roads = json.load(f)
    image = Image.open(build + '/heightmap.png')
    step = settings['heightStep']
    size = ((image.width - 1) // step + 1, (image.height - 1) // step + 1)
    x0, z0 = area['x0'], area['z0']
    x1, z1 = x0 + (image.width - 1) * area['cell'], z0 + (image.height - 1) * area['cell']

    pixels = image.load()
    # the scale of an Unreal landscape: 128 units per metre at a z scale of 100
    heights = array.array('H', (max(0, round(((pixels[i * step, j * step] - 32768) / 128 * area['zScale'] / 100 + area['zCentre']) * 10))
                                for j in range(size[1]) for i in range(size[0])))
    if sys.byteorder == 'big':
        heights.byteswap()
    with open(OUT + '/heights.r16', 'wb') as f:
        heights.tofile(f)

    lines = [dict(kind=CLASSES.index(r['cls']), name=r['name'], bridge=r['bridge'], width=r['width'],
                  points=[tuple(p) for p in r['points']]) for r in roads if r['cls'] in CLASSES and len(r['points']) > 1]
    names = sorted({l['name'] for l in lines})
    out = []
    count = 0
    for line, points, a, b in cut_at_junctions(lines, settings['joinDistance']):
        length = sum(math.hypot(q[0] - p[0], q[2] - p[2]) for p, q in zip(points, points[1:]))
        points = simplify(points, settings['tolerance'])
        count += len(points)
        flat = [round(v * 10) for p in points for v in (p[0] - x0, p[2] - z0)]
        out.append([line['kind'], names.index(line['name']), round(line['width'] * 10), int(line['bridge']), a, b, round(length), flat])

    region = Region()
    data = dict(x0=x0, z0=z0, x1=x1, z1=z1, cell=area['cell'] * step, columns=size[0], rows=size[1], classes=CLASSES,
                places=places(lines, region.towns, (x0, z0, x1, z1), settings['hamlets']),
                names=[both(n) for n in names], roads=out)
    with open(OUT + '/map.json', 'w', encoding='utf-8') as f:
        json.dump(data, f, ensure_ascii=False, separators=(',', ':'))
    with open(OUT + '/skyline.json', 'w', encoding='utf-8') as f:
        json.dump(skyline(region, settings['skyline']), f, separators=(',', ':'))

    # how much of the road net hangs together
    links = collections.defaultdict(set)
    for r in out:
        if r[4] >= 0:
            links[r[4]].add(r[5])
            links[r[5]].add(r[4])
    left, largest = set(links), 0
    while left:
        stack, seen = [left.pop()], 1
        while stack:
            for n in links[stack.pop()] & left:
                left.remove(n)
                stack.append(n)
                seen += 1
        largest = max(largest, seen)
    print(f'{len(out)} road pieces, {count} points, {len(links)} nodes, {largest} of them connected, heights {size[0]} x {size[1]},'
          f' {min(heights) / 10:.0f} to {max(heights) / 10:.0f} m')


if __name__ == '__main__':
    main()
