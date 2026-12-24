# Hoamat

An original open-world game set in South Tyrol. Early stage: there is no playable version yet.

The map is split so that players only download the towns they want:

- **Base pack:** all of South Tyrol, infrastructure only (terrain, roads, railways, rivers, lakes).
- **Town packs:** one per municipality, using its official border (buildings, small streets, trees).

## Contents

| Path | What it is | Status |
|---|---|---|
| `pipeline/fetch.py` | Downloads the open source data into `raw/` (about 500 MB, not in Git) | Works |
| `pipeline/build.py` | Generates the base pack and the town packs | Works |
| `pipeline/towns.json` | The towns to build: currently Bozen/Bolzano and Meran/Merano | |
| `web/data/` | The generated packs | Generated, not yet checked in a game |
| `web/js/` | Browser preview: pack downloads, map streaming, materials | Unfinished; syntax-checked only, never run |
| `web/vendor/` | three.js 0.170.0 | |

Missing from the preview: the car, the controls, the town menu and the game page.

## Regenerate the map

```bash
python3 -m venv .venv
.venv/bin/pip install -r pipeline/requirements.txt
.venv/bin/python pipeline/fetch.py
.venv/bin/python pipeline/build.py
```

To add a town, add its id (listed in `web/data/region.json`) to `pipeline/towns.json`, then run
`pipeline/build.py --towns`. When a town changes, raise its `version`.

## Known limits

- Tunnels are left out, so roads stop at the tunnel entrance.
- Many buildings have no recorded height; theirs is estimated from neighbours or building type.

Data sources and licences: [CREDITS.md](CREDITS.md)
