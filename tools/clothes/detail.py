"""The textures that belong to one garment: seams, stitches, creases and wear, painted on its panels.

<person>_<key>_d.png: red stitches, green wear, blue shade. <person>_<key>_n.png: normal map.
The panels lie in the atlas the way their fabric lies, only moved and scaled, so that the tangents of the
fabric coordinates hold for both.
"""

import numpy as np
from mathutils import Vector

from shape import noise
from textures import png

SIZE = 2048
PAD = 0.8


def pack(boxes):
    """Places boxes (width, height) into a square; returns its side and the corners"""
    side = max(np.sqrt(sum((w + PAD) * (h + PAD) for w, h in boxes)), max(max(b) for b in boxes) + PAD)
    order = sorted(range(len(boxes)), key=lambda i: -boxes[i][1])
    while True:
        places, x, y, row = {}, 0, 0, 0
        for i in order:
            w, h = boxes[i][0] + PAD, boxes[i][1] + PAD
            if x + w > side:
                x, y, row = 0, y + row, 0
            places[i] = (x + PAD / 2, y + PAD / 2)
            x += w
            row = max(row, h)
        if y + row <= side:
            return side, places
        side *= 1.03


def panel_edges(pieces):
    """Per panel the edges where it ends, in fabric coordinates: kind 'hem', 'patch' or 'seam'"""
    out = {}
    for index, piece in enumerate(pieces):
        triangles = piece.cloth.triangles.tolist()
        edges = {}
        for t, (a, b, c) in enumerate(triangles):
            for k, edge in enumerate(((a, b), (b, c), (c, a))):
                edges.setdefault((min(edge), max(edge)), []).append((t, k))
        for users in edges.values():
            panels = {piece.panel[t] for t, _ in users}
            if len(users) == 2 and len(panels) == 1:
                continue
            for t, k in users:
                kind = 'seam' if len(users) == 2 else 'patch' if piece.over else 'hem'
                out.setdefault((index, piece.panel[t]), []).append((kind, piece.uv[t][k], piece.uv[t][(k + 1) % 3]))
    return out


def straighten(edges, times=8):
    """Borders of panels follow triangle edges; their seams should not zigzag"""
    where, around = {}, {}
    name = lambda uv: (round(float(uv[0]), 3), round(float(uv[1]), 3))
    for _kind, a, b in edges:
        ka, kb = name(a), name(b)
        where[ka], where[kb] = a, b
        around.setdefault(ka, set()).add(kb)
        around.setdefault(kb, set()).add(ka)
    for _ in range(times):
        where = {k: (where[k] * 2 + sum(where[n] for n in around[k])) / 4 if len(around[k]) == 2 else where[k] for k in where}
    return [(kind, where[name(a)], where[name(b)]) for kind, a, b in edges]


def project(piece, tree, points):
    """Points on the surface of a piece to (panel, uv)"""
    cloth = piece.cloth
    out = []
    for p in points:
        near, _n, t, distance = tree.find_nearest(Vector(p))
        a, b, c = cloth.points[cloth.triangles[t]]
        v0, v1, v2 = b - a, c - a, np.array(near) - a
        d00, d01, d11, d20, d21 = v0 @ v0, v0 @ v1, v1 @ v1, v2 @ v0, v2 @ v1
        den = d00 * d11 - d01 * d01 or 1e-9
        v, w = (d11 * d20 - d01 * d21) / den, (d00 * d21 - d01 * d20) / den
        out.append((piece.panel[t], piece.uv[t][0] * (1 - v - w) + piece.uv[t][1] * v + piece.uv[t][2] * w))
    return out


class Field:
    """Distance to a set of strokes in the atlas, and the length along the nearest"""

    def __init__(self, scale, reach):
        self.scale = scale
        self.reach = reach
        self.distance = np.full((SIZE, SIZE), 99.0, np.float32)
        self.along = np.zeros((SIZE, SIZE), np.float32)

    def stroke(self, a, b, start):
        """a, b in atlas cm"""
        low = np.clip(((np.minimum(a, b) - self.reach) * self.scale).astype(int), 0, SIZE - 1)
        high = np.clip(((np.maximum(a, b) + self.reach) * self.scale).astype(int) + 2, 0, SIZE)
        x = (np.arange(low[0], high[0]) + 0.5) / self.scale - a[0]
        y = (np.arange(low[1], high[1]) + 0.5) / self.scale - a[1]
        x, y = x[None, :], y[:, None]
        edge = b - a
        length = float(np.linalg.norm(edge))
        t = np.clip((x * edge[0] + y * edge[1]) / max(length ** 2, 1e-9), 0, 1)
        distance = np.hypot(x - t * edge[0], y - t * edge[1])
        area = (slice(low[1], high[1]), slice(low[0], high[0]))
        closer = distance < self.distance[area]
        self.distance[area] = np.where(closer, distance, self.distance[area])
        self.along[area] = np.where(closer, start + t * length, self.along[area])
        return start + length


def rasterise(pieces, offsets, scale):
    """3D position of every texel that a triangle covers"""
    place = np.zeros((SIZE, SIZE, 3), np.float32)
    used = np.zeros((SIZE, SIZE), bool)
    for index, piece in enumerate(pieces):
        points = piece.cloth.points[piece.cloth.triangles]
        for t in range(len(points)):
            uv = (piece.uv[t] + offsets[(index, piece.panel[t])]) * scale
            low = np.maximum(np.floor(uv.min(0)).astype(int) - 1, 0)
            high = np.minimum(np.ceil(uv.max(0)).astype(int) + 1, SIZE)
            (ax, ay), (bx, by), (cx, cy) = uv
            den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
            if abs(den) < 1e-6:
                continue
            x = np.arange(low[0], high[0])[None, :] + 0.5
            y = np.arange(low[1], high[1])[:, None] + 0.5
            u = ((by - cy) * (x - cx) + (cx - bx) * (y - cy)) / den
            v = ((cy - ay) * (x - cx) + (ax - cx) * (y - cy)) / den
            w = 1 - u - v
            inside = (u >= -0.02) & (v >= -0.02) & (w >= -0.02)
            if not inside.any():
                continue
            area = (slice(low[1], high[1]), slice(low[0], high[0]))
            value = u[..., None] * points[t][0] + v[..., None] * points[t][1] + w[..., None] * points[t][2]
            place[area][inside] = value[inside]
            used[area][inside] = True
    return place, used


def spread(image, used, times=6):
    """Grows the painted parts outwards, so that no edge of a panel shows"""
    used = used.copy()
    for _ in range(times):
        for axis, shift in ((0, 1), (0, -1), (1, 1), (1, -1)):
            take = np.roll(used, shift, axis) & ~used
            image[take] = np.roll(image, shift, axis)[take]
            used |= take
    return image, used


def paint(garment, stitch, trees, folder, name):
    """Writes the two textures and returns the second texture coordinates of every piece"""
    pieces = garment.pieces
    keys = sorted({(i, panel) for i, piece in enumerate(pieces) for panel in piece.panel})
    lows, boxes = {}, []
    for index, panel in keys:
        uv = pieces[index].uv[pieces[index].panel == panel].reshape(-1, 2)
        lows[(index, panel)] = uv.min(0)
        boxes.append(tuple(np.ptp(uv, axis=0)))
    side, places = pack(boxes)
    offsets = {key: np.array(places[i]) - lows[key] for i, key in enumerate(keys)}
    scale = SIZE / side

    reach = 2.8
    seam, hem, patch, extra = (Field(scale, reach) for _ in range(4))
    edges = panel_edges([p for p in pieces])
    length = {'seam': 0.0, 'hem': 0.0, 'patch': 0.0}
    fields = {'seam': seam, 'hem': hem, 'patch': patch}
    for key, list_ in edges.items():
        if key not in offsets:
            continue
        for kind, a, b in straighten(list_):
            length[kind] = fields[kind].stroke(a + offsets[key], b + offsets[key], length[kind])
    doubles = Field(scale, reach)
    along = {'seam': 0.0, 'stitch': 0.0, 'double': 0.0}
    for points, kind in garment.lines:
        if len(points) < 2:
            continue
        target = {'seam': seam, 'stitch': extra, 'double': doubles}[kind]
        marks = project(pieces[0], trees[0], points)
        for (pa, a), (pb, b) in zip(marks, marks[1:]):
            if pa == pb and (0, pa) in offsets and np.linalg.norm(a - b) < 4:
                along[kind] = target.stroke(a + offsets[(0, pa)], b + offsets[(0, pa)], along[kind])

    place, used = rasterise(pieces, offsets, scale)
    place, grown = spread(place, used)
    points = place[grown].astype(float)

    height = np.zeros((SIZE, SIZE), np.float32)
    height[grown] = garment.folds(points, True) - 0.5 * garment.folds(points, False)
    wear = np.zeros((SIZE, SIZE), np.float32)
    wear[grown] = garment.wear(points)
    fray = np.zeros((SIZE, SIZE), np.float32)
    fray[grown] = noise(points, 0.7, 8) * 0.5 + 0.5
    stitches = np.zeros((SIZE, SIZE), np.float32)
    shade = np.ones((SIZE, SIZE), np.float32)

    def bell(x, width):
        return np.exp(-(x / width) ** 2)

    def sew(field, distances):
        for at in distances:
            off = np.abs(field.distance - at)
            line = np.clip((0.085 - off) * scale + 0.5, 0, 1)
            dash = np.clip(2.2 - np.abs((field.along / 0.5) % 1 - 0.4) * 5.5, 0, 1)
            stitches[:] = np.maximum(stitches, line * dash)
            # the thread pulls the cloth together
            height[:] += -0.045 * bell(field.distance - at, 0.16) * (0.75 + 0.25 * np.sin(field.along * 13))
            shade[:] *= 1 - 0.18 * bell(field.distance - at, 0.11) * (1 - line)

    sew(seam, stitch.get('seam', []))
    sew(hem, stitch.get('hem', []))
    sew(patch, stitch.get('patch', []))
    sew(extra, [0.0])
    sew(doubles, [0.0, 0.42])
    # seams are a groove with a little ridge beside it
    height += -0.09 * bell(seam.distance, 0.16) + 0.04 * bell(seam.distance - 0.5, 0.25)
    shade *= 1 - 0.3 * bell(seam.distance, 0.14)
    height += 0.05 * bell(hem.distance - 0.3, 0.3)
    shade *= 1 - 0.22 * bell(patch.distance, 0.1)
    # edges and seams fade first
    for field, amount in ((seam, 0.45), (hem, 0.5), (patch, 0.4), (doubles, 0.3)):
        wear += amount * bell(field.distance - 0.15, 0.35) * fray

    gu = np.gradient(height, axis=1) * scale
    gv = np.gradient(height, axis=0) * scale
    n = np.stack([-gu, -gv, np.ones_like(gu)], 2)
    n = n / np.linalg.norm(n, axis=2, keepdims=True) * 0.5 + 0.5
    png(folder / f'{name}_n.png', n)
    png(folder / f'{name}_d.png', np.stack([stitches, np.clip(wear, 0, 1), shade], 2))

    return [(piece.uv + np.array([[offsets[(i, piece.panel[t])]] for t in range(len(piece.uv))]).reshape(-1, 1, 2)) / side
            for i, piece in enumerate(pieces)]
