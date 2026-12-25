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
| `pipeline/fetch_dtm.py`, `pipeline/build_area.py` | Build a detailed area for Unreal (listed in `pipeline/areas.json`) | Works |
| `pipeline/fetch_detail.py`, `pipeline/measured/` | Surveyed roads (SS48, Auer, Montan): line, height, width and cross slope from measurements instead of the map, see its README | Works |
| `pipeline/towns.json` | The towns to build: currently Bozen/Bolzano and Meran/Merano | |
| `game/` | The game: Unreal Engine 5.9 C++ project | Auer/Ora and Montan/Montagna: terrain, roads, railway, rivers, three drivable vehicles. No buildings yet |
| `pipeline/build_animals.py` | Places herds, pets, birds and other animals of an area from the nature and house data | Works |
| `tools/test-animals.ps1` | Tests the animals without a window; `-Look` takes pictures of real herds | Works |
| `tools/import-animals.ps1` | Imports the model of an animal with its motions into Unreal, so far the cow | Works |
| `pipeline/lanes.py` | Works out lanes, junctions, foot paths and parking places of an area for the traffic | Works |
| `tools/test-traffic.ps1` | Simulates an hour of traffic at several places, without a window | Works |
| `tools/look-traffic.ps1` | Visits the traffic in the game without a window, measures it and takes pictures | Works |
| `game/Content/Hoamat/Fields/` | Vineyards, orchards and trees of Montan, Auer and Neumarkt in tiles, made by `tools/mk_fields.py` from field data that is not in Git | In test; the plant models are not in the repo yet |
| `tools/test-fields.ps1` | Tests the fields without a window; `tools/look-fields.ps1` takes pictures in the real map | In test |
| `tools/import-area.ps1` | Imports a detailed area into Unreal | Works |
| `tools/run-job.ps1`, `tools/jobs.ps1` | One queue for all heavy jobs on the PC, see [docs/job-queue.md](docs/job-queue.md) | Works |
| `web/data/` | The generated packs. Their pictures are not in Git: `pipeline/fetch.py` and `pipeline/build.py` make them | Generated, not yet checked in a game |
| `web/js/` | Browser preview: pack downloads, map streaming, materials | Unfinished; syntax-checked only, never run |
| `web/vendor/` | three.js 0.170.0 | |

Missing from the preview: the car, the controls, the town menu and the game page.

## Set up the game project (Windows)

1. Install Unreal Engine 5.9 and Visual Studio 2026 with the "Game development with C++" workload
   and the MSVC 14.50 build tools (the version Epic recommends for 5.9).
2. Install [Git LFS](https://git-lfs.com) and run `git lfs install`. Unreal assets are stored in LFS.
3. Right-click `game/Hoamat.uproject` and choose "Generate Visual Studio project files".
4. Open `game/Hoamat.uproject`.

## Drive

Build the project (`tools\build-game.ps1`), open `L_AuerMontan` and press Play. You start in a car on the road in Auer.

| Action | Keyboard | Gamepad |
|---|---|---|
| Throttle | W or Up | right trigger |
| Brake, then reverse | S or Down | left trigger |
| Steer | A and D, Left and Right | left stick |
| Handbrake | Space | A |
| Look around | mouse | right stick |
| Camera | C | right shoulder |
| Back on the wheels | R | Y |
| Next vehicle | V | D-pad up |
| Quick save, quick load | F5, F9 | |
| Front axle on or off, where the car has a switch for it | X | X / square |

The vehicles are described in `game/Content/Python/vehicles.json`. After changing it or the models in
`tools/vehicles/`, close the editor and run `tools\import-vehicles.ps1`. Models made elsewhere are described in `docs/asset-guidelines.md`. `tools\test-vehicles.ps1` drives
every vehicle without a window and logs speeds and wheel contact. `tools\test-physics.ps1` measures acceleration, braking,
bends, hills, crashes and trailers in a small test world.

All sounds are generated while the game runs. Engines, grounds, breaking things, animals and bells are
described in `game/Content/Hoamat/Sound/*.json`. `tools\test-sound.ps1` checks them without a window and
writes every sound to `build\sound-test` for listening. The vehicle radio plays the scores in `music.json` and
shows the spoken items of `radio.json` as subtitles.

The settings and keys are described in `game/Content/Hoamat/Save/settings.json` and `controls.json`, the
numbers for saving in `save.json`. `tools\test-save.ps1` checks saving, loading and the settings.

The game starts with the title screen; in the editor, Play starts in the open map. Pause, map, notebook, help and photo mode:
Escape, M, N, F1 and P. How the interface looks and how to add to it: [docs/interface.md](docs/interface.md).
`tools\test-ui.ps1` checks it, with `-Shots` it takes a picture of every screen.

## Walk

Press F to get out of the vehicle and again to get in. In a parked vehicle you take the wheel; from a
standing one with a driver you pull the driver out. Out of a fast one you jump and roll.
All keys can be changed in the settings, and the help shows them.

| Action | Keyboard | Gamepad |
|---|---|---|
| Walk, look | W A S D, mouse | left stick, right stick |
| Sprint | Left Shift | press left stick |
| Stroll on and off | Caps Lock | D-pad down |
| Jump, climb over or onto something | Space | A |
| Crouch | Left Ctrl | B |
| Use, pick up, put down, stand up | E | X |
| Get into a vehicle | F | Y |
| Get out | F | B |
| Punch; throw what you carry (hold for more) | left mouse button | right trigger |
| Shove | right mouse button | left trigger |
| First person | C | right shoulder |
| Other shoulder | Q | press right stick |

The module `HoamatPlayer` reads `game/Content/Hoamat/Player/`: `player.json` (speeds, ground, health,
camera, poses), `rides.json` (seats and ways of getting in), `interactions.json` (kinds of things to
use) and `texts.csv`. The body is the mannequin of the engine; `tools\get-mannequin.ps1` copies it from the installed engine, run it once. Most of it is not in the repo because of its licence.
Another body goes to `AHoamatPerson::SetBody`, see `HoamatPersonBody.h`.
`tools\test-walking.ps1` walks a test course without a window, `-Look` adds screenshots.

## People

Persons, day plans and texts are JSON files in `game/Content/Hoamat/People/Data`, all persons are invented. Check them with
`tools/people/validate_people.py <folder>`. `tools\test-people.ps1` simulates a week with 300 test persons without a window; with `-Look` it takes
pictures of a village square and of the poses. The places are measured on the map (building ids, doors, ways, seats).
The bodies are stand-ins: adults are Epic's mannequin in coloured clothes (`tools\get-mannequin.ps1`, then
`tools\make-people-materials.ps1`), children are simple dolls. In the game the console commands `Hoamat.People.Stats` and `Hoamat.People.Where <id>` help.

## Time, light and weather

`HoamatSky` moves the sun, the moon and the stars as they stand over Montan, and makes a weather that fits the month. It starts
by itself in every map with a sky atmosphere and hides the light of the map while the game runs.

Everything to tune is in `game/Content/Hoamat/Sky/Data/`: `climate.json` (place, temperatures, wind, drying, grip, start time),
`weather.json` (kinds of weather, their share of each month and their look), `presets.json` (golden hour, first snow, ...),
`look.json` (light and exposure) and `quality.json` (levels and their cost). `horizon.json` holds the height of the mountains.

The clock runs 10 times as fast as real time, so a day takes 2.4 hours of play; the settings offer 4, 10 and 20
(`SetPreferredTimeScale`). Clouds, wind and rain keep their real speed at each of them.
For a time-lapse stay at 600 or below: at 3600 far fields still glow in the dark for a moment, because the engine keeps the old
light. To pass more time at once, jump (`SkipHours`, `SetLocalTime`): then the light is renewed at once.

In the console: `Hoamat.Sky.Time 2026-10-17T18:05`, `Hoamat.Sky.TimeScale 600`, `Hoamat.Sky.Weather Rain`,
`Hoamat.Sky.Preset GoldenHour`, `Hoamat.Sky.Quality 2`.

Clouds and rain follow the effects quality of the graphics settings, fog and cloud shadows the shadow quality.

To rebuild the noise, the far mountains and the materials, close the editor and run:

```powershell
python pipeline\build_sky.py
powershell -ExecutionPolicy Bypass -File tools\import-sky.ps1
```

A ground material gets wet and snowy with one line at the end of the script that builds it, see
`game/Content/Python/sky_surface.py`. `tools\test-sky.ps1` checks sun, moon, climate and wet ground; with `-Pictures look` it takes
screenshots of many times and weathers, with `-Pictures cost` it measures the GPU time of each quality level.

## Rebuild a detailed area

Road widths, smoothing, pavements and bridges are tuned in `pipeline/road_style.json`.
The imported map is in the repo, so this is only needed after changing the pipeline. Close the Unreal
editor first. The import updates the terrain and generated meshes and keeps everything else in the map.
`check_lanes.py` lists everything that stands in a lane, and holes and steps in the roads. To drive whole routes,
run `python pipeline\routes.py` and then `tools\test-vehicles.ps1 -Runs routes`, or only a stretch in metres with
`-Runs routes:bozen@3000-3500`. The game starts at the car park of the sports ground in Montan (`pipeline/places.json`).

```powershell
py -3 -m venv .venv
.venv\Scripts\pip install -r pipeline\requirements.txt
.venv\Scripts\python pipeline\fetch.py
.venv\Scripts\python pipeline\build.py
.venv\Scripts\python pipeline\fetch_dtm.py
.venv\Scripts\python pipeline\fetch_osm.py
.venv\Scripts\python pipeline\fetch_detail.py
.venv\Scripts\python pipeline\build_area.py
.venv\Scripts\python pipeline\check_lanes.py
powershell -ExecutionPolicy Bypass -File tools\import-area.ps1 auer-montan
```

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

Rules for assets, names and modules: [docs/asset-guidelines.md](docs/asset-guidelines.md)

Data sources and licences: [CREDITS.md](CREDITS.md)
