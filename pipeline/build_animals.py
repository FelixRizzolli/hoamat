"""Places the animals of the Unterland: reads the nature and building layers and writes Content/Hoamat/Animals/groups.json.
  python build_animals.py <world folder> <folder of the people data> <out> [homes of a town.json ...]
The last ones are the real houses of the people (key = home, pos); without them the places of the people data count.
Measured: borders of pastures, woods, streams, rocks, buildings. Which animals stand there and how many is assumed.
Coordinates: game metres, x east, z south (Unreal cm / 100)."""
import os, hashlib, json, math, sys
from pyproj import Transformer
from shapely.geometry import shape, Point, Polygon
from shapely.ops import transform, unary_union
from shapely.strtree import STRtree

world, people, out = sys.argv[1:4]
_t = Transformer.from_crs(25832, '+proj=tmerc +lat_0=46.5 +lon_0=11.35 +k=1 +x_0=0 +y_0=0 +ellps=WGS84', always_xy=True)
TOWNS = 'montan', 'auer', 'neumarkt'
AREA = (-6400, -1500, 7064, 25428)  # the playable map


def game(g):
    def f(x, y, z=None):
        a, b = _t.transform(x, y)
        return a, [-v for v in b] if hasattr(b, '__iter__') else -b
    return transform(f, g).buffer(0) if 'Polygon' in g.geom_type else transform(f, g)


def layer(town, name):
    r = []
    for f in json.load(open(f'{world}/{town}/{name}.geojson'))['features']:
        if f['geometry']:
            g = game(shape(f['geometry']))
            c = g.centroid
            if not g.is_empty and AREA[0] < c.x < AREA[2] and AREA[1] < c.y < AREA[3]:
                r.append((g, f['properties'], town))
    return r


def chance(*key):
    """0..1, always the same for the same thing"""
    return int(hashlib.md5('|'.join(map(str, key)).encode()).hexdigest()[:8], 16) / 0xffffffff


class Spaced:
    """Keeps things of one kind apart; the municipalities overlap, so this also drops doubles"""
    def __init__(self, d): self.d, self.p = d, []
    def __call__(self, x, y):
        if any(math.hypot(x - a, y - b) < self.d for a, b in self.p): return False
        self.p.append((x, y)); return True


def people_list(name, key):
    d = json.load(open(f'{people}/{name}.json')); return d if isinstance(d, list) else d[key]


places = {p['id']: p for f in ('places', 'places_homes') for p in people_list(f, 'places')}
homes = {i: p['pos'] for i, p in places.items()}
for f in sys.argv[4:]: homes.update({i: p['pos'] for i, p in json.load(open(f)).items() if 'pos' in p})
persons = [p for f in ('persons_main', 'persons_village', 'persons_neumarkt') if os.path.exists(f'{people}/{f}.json') for p in people_list(f, 'persons')]
# who keeps what, best first, and how far from home at most (metres). Only persons of the same town.
FARM = 'farmer', 'fruitgrower', 'winegrower', 'goat_farmer', 'forester'
HOUSE = FARM + ('pensioner', 'gardener', 'innkeeper')
KEEPS = dict(cow=(('farmer', 'fruitgrower'), 9e9), goat=(('goat_farmer', 'farmer'), 9e9), sheep=(('farmer', 'goat_farmer', 'forester'), 9e9),
             haflinger=(('farmer', 'winegrower', 'forester'), 9e9), donkey=(('farmer', 'winegrower', 'forester'), 9e9), bees=(('beekeeper', 'farmer', 'gardener'), 9e9),
             hen=(HOUSE, 1500), farm_dog=(HOUSE, 1500), dachshund=(HOUSE, 1500))


def owner_of(g, town):
    jobs, far = KEEPS.get(g['species'], ((), 0))
    fits = [(math.dist(homes[p['home']], g['at']), p['id']) for p in persons if p.get('job') in jobs and p.get('town') == town and p.get('home') in homes]
    d, who = min(fits, default=(9e9, None))
    return who if d < far else None


groups = []
town = 'montan'  # of the thing that is being placed


def add(species, x, y, count, r, **more):
    n = sum(g['species'] == species for g in groups) + 1
    g = dict(id=f'{species}_{n}', species=species, at=[round(x, 1), round(y, 1)], radius=round(r, 1), count=count)
    g.update({k: v for k, v in more.items() if v})
    g['_town'] = town; groups.append(g); return g


def ring(poly, n=24):
    """Outline with few corners; a pasture does not need more"""
    if poly.geom_type != 'Polygon': poly = max(poly.geoms, key=lambda p: p.area)
    tol = 1.5
    while len(poly.simplify(tol).exterior.coords) - 1 > n: tol *= 1.4
    p = poly.simplify(tol)
    return [[round(x, 1), round(y, 1)] for x, y in list(p.exterior.coords)[:-1]], p


fields = [f for t in TOWNS for f in layer(t, 'nature/fields')]
field_tree = STRtree([f[0].centroid for f in fields])
height = lambda p: fields[field_tree.nearest(p)][1].get('height_m') or 0
buildings = [f for t in TOWNS for f in layer(t, 'architecture/buildings_typed')]
walls = STRtree([b[0] for b in buildings])
free = lambda x, y, r=1.5: len(walls.query(Point(x, y).buffer(r), predicate='intersects')) == 0
open_land = [f for t in TOWNS for f in layer(t, 'nature/open_land')]
forest = unary_union([f[0].simplify(3) for t in TOWNS for f in layer(t, 'nature/forest')])
castel = Point(-4427, 18195).buffer(560)


def beside(b, k=0, d=4):
    """A free place next to a building"""
    c = b.centroid; r = math.sqrt(b.area) / 2 + d
    for i in range(12):
        a = (chance('side', round(c.x), round(c.y), k) + i / 12) * 2 * math.pi
        x, y = c.x + math.cos(a) * r, c.y + math.sin(a) * r
        if free(x, y, 2): return x, y


# --- pastures: cows with calves high up, below that horses, sheep, goats
farm = places['k_meadow']['pos']
apart = Spaced(170)
pastures = sorted((f for f in open_land if f[1]['kind'] == 'pasture' and f[0].area > 3000), key=lambda f: -f[0].area)
for g, p, town in pastures:
    pts, poly = ring(g); c = poly.representative_point()
    if castel.contains(c) or not apart(c.x, c.y): continue
    h, a, k = height(c), poly.area, chance('pasture', round(c.x), round(c.y))
    if h > 900: kind = 'cow' if k < .75 else 'haflinger' if k < .88 else 'sheep'
    else: kind = 'cow' if k < .25 else 'sheep' if k < .5 else 'goat' if k < .7 else 'haflinger' if k < .92 else 'donkey'
    room, most = dict(cow=(3500, 14), haflinger=(5000, 6), sheep=(900, 24), goat=(1100, 14), donkey=(9000, 2))[kind]
    n = max(2, min(most, int(a / room)))
    young = dict(cow='calf').get(kind)
    add(kind, c.x, c.y, n, math.sqrt(a / math.pi), area=pts, young=young, young_count=n // 3 if young else 0,
        bell=kind in ('cow', 'goat', 'sheep'), months=[6, 9] if h > 900 else [4, 10], height=round(h))
town = 'montan'
# Zita Obexer's goats: twenty-six, one opinion (people content)
near = min((f for f in open_land if f[1]['kind'] in ('pasture', 'meadow') and f[0].area > 2500), key=lambda f: f[0].distance(Point(farm)))
pts, poly = ring(near[0] if near[0].distance(Point(farm)) < 60 else Point(farm).buffer(42, 4)); c = poly.representative_point()
groups[:] = [g for g in groups if math.hypot(g['at'][0] - c.x, g['at'][1] - c.y) > 120]
z = add('goat', c.x, c.y, 26, math.sqrt(poly.area / math.pi), area=pts, bell=True, owner='zita_obexer'); z['id'] = 'goats_obexer'
# Castelfeder: grazing is read in summaries, kinds and numbers are assumed
hill = min((f[0] for f in open_land if castel.contains(f[0].centroid) and f[1]['kind'] in ('pasture', 'habitat') and f[0].area > 8000), key=lambda g: g.distance(Point(-4640, 18030)), default=Point(-4600, 18060).buffer(70, 4))
pts, poly = ring(hill); c = poly.representative_point()
town = 'auer'
for kind, n in ('goat', 11), ('sheep', 15), ('donkey', 2):
    g = add(kind, c.x, c.y, n, math.sqrt(poly.area / math.pi), area=pts, bell=kind != 'donkey', months=[3, 11]); g['id'] = 'castelfeder_' + kind

# --- cows that like to stand on the road: the pastures closest to a lane with room for a vehicle
roads = []
for t in ('montan', 'neumarkt'):
    try:
        for f in json.load(open(f'{world}/{t}/streets/streets.geojson'))['features']: roads.append(game(shape(f['geometry'])))
    except (FileNotFoundError, KeyError): pass
if roads:
    tree = STRtree(roads)
    done = 0
    for g in groups:
        if g['species'] == 'cow' and done < 8:
            poly = Polygon(g['area']); line = roads[tree.nearest(poly)]
            if poly.distance(line) < 25:
                q = line.interpolate(line.project(poly.centroid)); g['road'] = [round(q.x, 1), round(q.y, 1)]; done += 1

# --- farms: dog, hens, cats, swallows, sparrows
dog, hens, cat, swallow, sparrow = Spaced(130), Spaced(110), Spaced(70), Spaced(150), Spaced(110)
farms = sorted((b for b in buildings if b[1].get('type') in ('barn', 'barn_modern', 'wine_farm', 'manor')), key=lambda b: -b[0].area)
for b, p, town in farms:
    x, y = b.centroid.x, b.centroid.y; k = lambda s: chance(s, round(x), round(y))
    if k('dog') < .4 and (q := beside(b, 1)) and dog(x, y): add('dachshund' if k('breed') < .15 else 'farm_dog', *q, 1, 14, home=[round(v, 1) for v in q])
    if k('hen') < .45 and (q := beside(b, 2, 7)) and hens(x, y): add('hen', *q, 6 + int(k('n') * 8), 11, young='cockerel', young_count=1, home=[round(v, 1) for v in q])
    if k('cat') < .5 and (q := beside(b, 3)) and cat(x, y): add('cat', *q, 1 + (k('two') < .3), 25, home=[round(v, 1) for v in q])
    if k('swallow') < .5 and swallow(x, y): add('swallow', x, y, 6 + int(k('m') * 8), 45, months=[4, 9])
    if k('sparrow') < .5 and (q := beside(b, 4)) and sparrow(x, y): add('sparrow', *q, 8 + int(k('s') * 10), 9)
for b, p, town in buildings:
    if p.get('type') in ('village_house', 'arcade_house', 'town_house') and chance('vcat', round(b.centroid.x), round(b.centroid.y)) < .12 and (q := beside(b, 5)) and cat(*q):
        add('cat', *q, 1, 30, home=[round(v, 1) for v in q])
for i, t in enumerate(('m_square', 'a_square', 'a_station')):
    town = 'montan' if i == 0 else 'auer'
    x, y = places[t]['pos']; add('pigeon', x, y, 18 - 4 * i, 10)
    if i < 2: add('stray_dog', x + 25, y + 10, 1, 90)
for b, p, town in buildings:
    if p.get('type') == 'church_chapel' and b.area > 250 and (q := beside(b, 6, 9)): add('pigeon', *q, 12, 9)

# --- hives: the beekeeper Elisabeth Ploner, and stands at wood edges near meadows
town = 'montan'; x, y = places['m_trail']['pos']; g = add('bees', x, y, 6, 4, owner='elisabeth_ploner', months=[3, 10]); g['id'] = 'bees_ploner'
hive = Spaced(900)

# --- along the woods: roe deer, foxes, hives, buzzards above, crows in the fields
deer, fox, buzzard, crow = Spaced(650), Spaced(1100), Spaced(1500), Spaced(700)
meadow = [f for f in fields if f[0].area > 2500]
for g, p, town in sorted(meadow, key=lambda f: chance('m', f[1].get('id'))):
    c = g.representative_point(); d = forest.distance(c)
    grass = 'iese' in (p.get('crop_de') or '')
    if d < 60:
        e = forest.boundary.interpolate(forest.boundary.project(c))
        if deer(c.x, c.y): add('roe_deer', c.x, c.y, 2 + int(chance('d', p['id']) * 4), 45, home=[round(e.x, 1), round(e.y, 1)])
        if fox(c.x, c.y): add('fox', c.x, c.y, 1, 160, home=[round(e.x, 1), round(e.y, 1)])
        if grass and free(e.x, e.y, 6) and hive(e.x, e.y): add('bees', e.x, e.y, 3 + int(chance('h', p['id']) * 6), 4, months=[3, 10])
    if buzzard(c.x, c.y): add('buzzard', c.x, c.y, 1 + (chance('b', p['id']) < .4), 160)
    if (p.get('height_m') or 0) < 420 and crow(c.x, c.y): add('crow', c.x, c.y, 5 + int(chance('c', p['id']) * 14), 28)

# --- lizards on rock and ruins, trout where a stream is not too steep
lizard, trout = Spaced(160), Spaced(220)
for g, p, town in open_land:
    if p['kind'] == 'rock' and height(g.centroid) < 800:
        c = g.centroid if g.geom_type != 'Polygon' else g.representative_point()
        if lizard(c.x, c.y): add('lizard', c.x, c.y, 4 + int(chance('l', round(c.x)) * 5), 5, months=[3, 10])
town = 'auer'
for r in json.load(open(f'{world}/auer/nature/castelfeder/site.json'))['ruins']:
    add('lizard', r['game_x'], r['game_z'], 5, 4, months=[3, 10])
for t in TOWNS:
    for g, p, town in layer(t, 'nature/water'):
        if p['kind'] == 'stream' and g.length > 150 and 0.5 < (p.get('mean_gradient_percent') or 99) < 25:
            for i in range(int(g.length // 230) + 1):
                a = min(g.length - 5, 60 + i * 230); q, e = g.interpolate(a), g.interpolate(a + 4)
                if trout(q.x, q.y): add('trout', q.x, q.y, 3 + int(chance('t', i, p.get('code')) * 5), 2.2, flow=round(math.degrees(math.atan2(e.y - q.y, e.x - q.x))))

for g in groups:
    t = g.pop('_town')
    if 'owner' not in g and (who := owner_of(g, t)): g['owner'] = who
groups.sort(key=lambda g: g['id'])
assert len({g['id'] for g in groups}) == len(groups)
with open(out, 'w') as f:
    f.write('{\n"_": "made by pipeline/build_animals.py. Borders are measured (sources: docs/nature), kinds and numbers of animals are assumed.",\n"groups": [\n')
    f.write(',\n'.join(json.dumps(g, ensure_ascii=False, separators=(',', ':')) for g in groups) + '\n]\n}\n')
from collections import Counter
for s in KEEPS: print(s, Counter(g.get('owner') for g in groups if g['species'] == s).most_common(9))
print(len(groups), 'groups', sum(g['count'] + g.get('young_count', 0) for g in groups), 'animals'); print(Counter(g['species'] for g in groups)); print('on the road:', sum('road' in g for g in groups))
