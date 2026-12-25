"""Makes courses.json (checkpoints along real roads) and, for the test, distances by road between the places of the tasks.

    python make_courses.py <roads.json> <people data folder> <content folder> [<distances.json>]

Run it again when places or roads move. courses_src.json says which courses there are.
"""
import collections, heapq, json, math, os, sys

SPEED = {'primary': 80, 'secondary': 60, 'tertiary': 50, 'unclassified': 35, 'residential': 30, 'trunk': 80, 'motorway': 110}


class Roads:
    def __init__(self, path):
        self.points, self.cells, self.next = [], collections.defaultdict(list), collections.defaultdict(list)
        self.lines = []
        for road in json.load(open(path)):
            if road['cls'] not in SPEED:
                continue
            line = [(p[0], p[2]) for p in road['points']]
            line = line[:-1:4] + [line[-1]]
            nodes = [self.node(line[0], 4)] + [self.node(p, 0) for p in line[1:-1]] + [self.node(line[-1], 4)]
            self.lines.append(nodes)
            for a, b in zip(nodes, nodes[1:]):
                d = math.dist(self.points[a], self.points[b])
                self.next[a].append((b, d))
                # one-way streets: the way back is allowed for the estimate, a village always has a parallel lane
                self.next[b].append((a, d))
        # ends that stop beside another road instead of on a common point
        for nodes in self.lines:
            for end in (nodes[0], nodes[-1]):
                other = self.nearest(self.points[end], 9, set(nodes))
                if other is not None:
                    d = math.dist(self.points[end], self.points[other])
                    self.next[end].append((other, d))
                    self.next[other].append((end, d))

    def node(self, p, join):
        cell = (int(p[0] // 10), int(p[1] // 10))
        if join:
            best = self.nearest(p, join, ())
            if best is not None:
                return best
        self.points.append(p)
        self.cells[cell].append(len(self.points) - 1)
        return len(self.points) - 1

    def nearest(self, p, reach, without=()):
        best, at = reach, None
        r = int(reach // 10) + 1
        cx, cy = int(p[0] // 10), int(p[1] // 10)
        for x in range(cx - r, cx + r + 1):
            for y in range(cy - r, cy + r + 1):
                for i in self.cells.get((x, y), ()):
                    d = math.dist(p, self.points[i])
                    if d < best and i not in without:
                        best, at = d, i
        return at

    def start(self, p):
        for reach in (50, 200, 600, 2000):
            i = self.nearest(p, reach)
            if i is not None:
                return i
        return None

    def ways(self, start):
        """Metres to every point and where from"""
        far, back, heap = {start: 0.0}, {}, [(0.0, start)]
        while heap:
            d, a = heapq.heappop(heap)
            if d > far[a]:
                continue
            for b, l in self.next[a]:
                if d + l < far.get(b, 1e18):
                    far[b], back[b] = d + l, a
                    heapq.heappush(heap, (d + l, b))
        return far, back

    def way(self, p, q):
        a, b = self.start(p), self.start(q)
        far, back = self.ways(a)
        if b not in far:
            return None
        line = [b]
        while line[-1] != a:
            line.append(back[line[-1]])
        return [self.points[i] for i in reversed(line)]


def every(line, metres):
    """Points along a line, the last one is always in"""
    out, left = [], metres
    for a, b in zip(line, line[1:]):
        d = math.dist(a, b)
        at = 0
        while d - at >= left:
            at += left
            left = metres
            out.append((a[0] + (b[0] - a[0]) * at / d, a[1] + (b[1] - a[1]) * at / d))
        left -= d - at
    if not out or math.dist(out[-1], line[-1]) > metres / 3:
        out.append(line[-1])
    else:
        out[-1] = line[-1]
    return out


def main():
    roads, people, content = Roads(sys.argv[1]), sys.argv[2], sys.argv[3]
    places = {}
    for name in sorted(os.listdir(people)):
        for p in json.load(open(os.path.join(people, name), encoding='utf-8')).get('places', []):
            places[p['id']] = p['pos']
    source = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'courses_src.json'), encoding='utf-8'))
    at = lambda v: places[v] if isinstance(v, str) else v
    courses = {}
    for name, c in source.items():
        if 'rows' in c:  # up and down between vineyard posts, in straight lines
            x, y = at(c['at'])
            n, long, gap = c['rows'], c['long'], c['gap']
            points = []
            for i in range(n):
                ends = [(x + i * gap, y - long / 2), (x + i * gap, y), (x + i * gap, y + long / 2)]
                points += ends if i % 2 == 0 else ends[::-1]
            length = sum(math.dist(a, b) for a, b in zip(points, points[1:]))
        else:
            line = []
            for a, b in zip(c['via'], c['via'][1:]):
                part = roads.way(at(a), at(b))
                if part is None:
                    sys.exit(f'{name}: no road from {a} to {b}')
                line += part
            if 'metres' in c:
                total, cut = 0, [line[0]]
                for a, b in zip(line, line[1:]):
                    total += math.dist(a, b)
                    cut.append(b)
                    if total >= c['metres']:
                        break
                line = cut
            length = sum(math.dist(a, b) for a, b in zip(line, line[1:]))
            points = [line[0]] + every(line, c['every'])
        courses[name] = {'length': round(length), 'radius': c['radius'], 'points': [[round(x, 1), round(y, 1)] for x, y in points]}
        print(f'{name}: {length:.0f} m, {len(points)} points')
    with open(os.path.join(content, 'courses.json'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('{\n"_made_by": "tools/tasks/make_courses.py, do not edit",\n"courses": {\n')
        f.write(',\n'.join(f'"{k}": {json.dumps(v)}' for k, v in courses.items()))
        f.write('\n}\n}\n')
    if len(sys.argv) > 4:
        use = {k: v for k, v in places.items() if not k.startswith('home_')}
        use = {k: roads.start(v) for k, v in use.items()}
        table = {}
        for a, i in use.items():
            far, _ = roads.ways(i)
            table[a] = {b: round(far[j]) if j in far else -1 for b, j in use.items()}
        json.dump(table, open(sys.argv[4], 'w'))
        lost = [k for k in table if sum(v < 0 for v in table[k].values()) > len(table) / 2]
        print('without a road:', lost)


main()
