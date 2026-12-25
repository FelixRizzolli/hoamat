"""Download the OpenStreetMap ways for every area in areas.json into raw/ (roads with tunnels, bridges
and lanes, railways, rivers, car parks and sports grounds).

    python pipeline/fetch_osm.py
"""
import json, os, time, urllib.parse, urllib.request
from pyproj import Transformer

HERE = os.path.dirname(os.path.abspath(__file__))
RAW = HERE + '/../raw'
CRS = '+proj=tmerc +lat_0=46.5 +lon_0=11.35 +k=1 +x_0=0 +y_0=0 +ellps=WGS84'
SERVERS = ['https://overpass-api.de/api/interpreter', 'https://overpass.kumi.systems/api/interpreter']
QUERY = '''[out:json][timeout:300][bbox:{s:.5f},{w:.5f},{n:.5f},{e:.5f}];
(way["highway"];way["railway"~"^(rail|narrow_gauge)$"];way["waterway"="river"];
 way["amenity"="parking"];way["leisure"~"^(pitch|sports_centre|stadium|track)$"];
 relation["amenity"="parking"];relation["leisure"~"^(sports_centre|stadium)$"];node["highway"~"^(traffic_signals|stop|give_way)$"];);
out body geom;'''


def fetch(area):
    w, h = (c * area['quads'] * area['cell'] for c in area['components'])
    inv = Transformer.from_crs(CRS, 'EPSG:4326', always_xy=True)
    lon, lat = inv.transform([area['x0'], area['x0'] + w] * 2, [-area['z0']] * 2 + [-area['z0'] - h] * 2)
    q = QUERY.format(s=min(lat), w=min(lon), n=max(lat), e=max(lon))
    for attempt in range(6):
        try:
            request = urllib.request.Request(SERVERS[attempt % 2], urllib.parse.urlencode({'data': q}).encode(),
                                             {'User-Agent': 'map-pipeline/1.0'})
            data = json.load(urllib.request.urlopen(request, timeout=400))
            if data.get('remark'):
                raise RuntimeError(data['remark'])
            break
        except Exception as error:
            if attempt == 5:
                raise
            print('retry', error, flush=True)
            time.sleep(15)
    with open(f"{RAW}/osm_{area['id']}.json", 'w', encoding='utf-8') as f:
        json.dump(data, f, ensure_ascii=False)
    print(area['id'], len(data['elements']), 'elements', data['osm3s']['timestamp_osm_base'])


if __name__ == '__main__':
    os.makedirs(RAW, exist_ok=True)
    for area in json.load(open(HERE + '/areas.json')):
        fetch(area)
