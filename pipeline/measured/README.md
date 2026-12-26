# Measured roads

Where a road was surveyed, the survey wins over OpenStreetMap and over the rules of the pipeline. Everything else stays as it was.

    python pipeline/fetch_detail.py                # once: 0.5 m terrain around the measured roads
    python pipeline/build_area.py                  # uses the survey by itself
    python pipeline/build_area.py ss48 --no-far    # small test area (SS48 Auer to San Lugano), build_props.py takes the same names
    python pipeline/build_area.py ss48 --plain     # the same without the survey, into build/ss48-plain
    python pipeline/check_measured.py ss48 --mesh  # compares the result with the survey
    python pipeline/check_measured.py ss48 --lanes # things in a lane, with the true width at every point

Without files in `measured/roads` the build is, byte for byte, the one from the map alone. `measured.py` holds everything about
surveys; `build_area.py` asks it at every stage.

* The line stays on the survey, sampled every metre. Width and cross slope come from the stations.
* The cross slope runs out over 20 m before bridges, tunnels, the one-way halves around islands and the end of a survey. The
  one-way halves keep their line and width from the map, are level, and take their height from the survey.
* Heights are evened out over about 10 m, cross slopes over 5 m.
* `--rock` also builds steep sides as fine meshes with their own materials. `tools/import-area.ps1` does not know these.
* `--leave-rock` (for `build_area.py` and `build_props.py`) builds no stone walls on measured steep sides. Use it only together with a stage that builds the rock there.

## roads/<place>.json

| key | meaning |
|---|---|
| format, place, source | 1, name of the place, origin and licence of the data |
| roads[].id, name | id is written into build/<area>/roads.json as `survey` |
| roads[].classes | OSM classes that may be this road |
| roads[].reach | how far (m) the mapped line may be away |
| roads[].line | `keep`: the mapped centre line stays, only the values are used |
| roads[].stations | rows of s, x, z, y, width, tilt, structure (game coordinates, metres) |
| roads[].sides | land beside the edge: height against the middle of the road at `offsets` metres from the edge, one row per station |
| roads[].barriers | guard_rail (side, start, end, model, basis) and steep_side (side, start, step, offsets, heights: the shape of the land every metre, too steep for the terrain grid; rock_above: a rock face or high wall was found there), rockfall_fence (points, code, model from the official register; height and post distance are ASSUMED), rock_net (side, start, end; ASSUMED by rule: rock over 7 m high right beside the road) |
| roads[].walls | look (`stone` or `concrete`) of the retaining walls and its basis; the look is ASSUMED |

`pads.json`: places where a landmark model needs the ground cut to a level (outline in x, z). With `"way": "inside"` the ground beside a wall stays within 2.5 m of its foot line. Ground is only cut, not filled, except with `"way": "level"`. `y` can also be a list with a height for every corner. With `"way": "wall"` the ground stays at the foot of a wall (`line`: x, z, top, foot) and is back at its measured height 3.3 to 4.7 m behind it; the paving of the model has to cover the slope between.
`feet/<town>.geojson`: lines along the outer walls of the houses with the height of the ground there (EPSG:25832). The terrain in front of a house is cut to 5 cm below them, never filled, and never under a road.
`areas.json`: small areas for trying things out. They use the downloads of `data`, and with `test` they get their own map in `/Game/Hoamat/Test`, which git ignores. More keys, for test areas and for `pipeline/areas.json`:
* `"railway": false` leaves out the railway, its bridges and the levelling below it, for maps with the railway of the valley module.
* `"crossings": "crossings.json"` uses the file below.

`crossings.json`: single ways of the map where railway and river are crossed. `openRoads`: the map says tunnel, really an open cutting below a short bridge; the reason stands beside each. `noPiers`: bridges whose piers and abutments come from elsewhere. `heights`: measured heights of the road surface (x, z, y), also for the road before and after a bridge.
`villages.json`: `level`: villages where the asphalt lies at the measured height, not the lift of the style above it, because the doors of the houses stand there (inside `radius`, running out over `ramp`). `open`: short roads below a bridge or an arch that the map calls tunnels, but no land covers them.


`null` means not known: the pipeline fills it as before. `tilt` is the rise to the right per metre, seen in the direction of the stations. `structure`: 0 open road, 1 bridge, 2 tunnel; a change to or from 2 is a tunnel mouth. The value `basis` says how sure a barrier is; `rule` means nobody has seen it there.

## What comes out

* `roads.json`: roads with a survey have the extra keys `survey`, `at` (s of every point), `widths` (full width at every point) and `tilt` (rise to the right per metre, seen in the direction of the points). `width` is the median.
* Guard rails stand where the survey lists them, on the real edge of the road (`measured_props.py`).
* Small holes between pieces of asphalt (below 6 m2) are closed at the end.
* Lanes are cleared of walls and kerbs of other roads up to 4 m, the height of a lorry (2 m without a survey).
* `props/barriers.json`: every rail beam, post, end piece and wall module with its instance in `placement.json`, its neighbours (`run`, `number`) and what it stands up to (`barriers.json` here). With this the game can swap one instance for a moving or bent piece.
* With `--rock`: steep sides as meshes of the kind `Rock`, nets, fences and the materials `M_Rock`, `M_WallStone`, `M_WallConcrete`, `M_RockNet`.

## Ground at walls and tunnels

The terrain squares are 3.3 m wide, too coarse for walls and portals. With a survey `measured_walls.py` keeps the terrain low up to and behind every stone wall of the props and lays a strip of ground from the crest to the land behind. `ground.png` keeps the ground before that step, so that all props stand where they stood. `measured_portals.py` closes the squares that are cut out behind tunnel mouths. Unreal splits a terrain square from corner (row, column) to (row + 1, column + 1); height checks have to use the same diagonal.
