# Asset guidelines

Every asset follows these rules, so that work done in parallel fits together. How things should look is in
[realism.md](realism.md).

## World

- Units: 1 Unreal unit = 1 cm. Source data is in metres.
- Axes: X = east, Y = south, Z = height above sea level.
- Origin: 46.5° N, 11.35° E, shared by the whole map. Never move it.

## Modules

| Module | Contains | May use |
|---|---|---|
| `HoamatWorld` | Terrain, roads, streaming | Engine only |
| `HoamatVehicles` | Vehicle physics | Engine only |
| `HoamatSound` | Generated sound: engines, tyres, steps, breaking, animals, bells, volume groups | Engine only |
| `HoamatPeople` | The people of the villages: day plans, reactions, talks | Engine only |
| `HoamatPlayer` | Persons on foot: movement, camera, hands, getting into vehicles, using things | Engine only |
| `HoamatSave` | Saved games, settings, keys, playtime, what is broken, police attention | Engine only |
| `HoamatUI` | All screens, driving display, map, photo mode | `HoamatVehicles`, `HoamatSave` |
| `HoamatTogether` | Links between the modules, one file per link; compiled only for modules that are there | `HoamatVehicles` |
| `HoamatTraffic` | Lanes, traffic, passers-by, trips, units | Engine only |
| `Hoamat` | Game rules, player | `HoamatWorld`, `HoamatVehicles`, `HoamatPlayer`, `HoamatSave`, `HoamatUI` |
| `HoamatSky` | Time, light, weather, wet and snowy surfaces | Engine only |
| `HoamatEditor` | Import tools, never shipped | `HoamatWorld` |

## Folders

```
game/Content/Hoamat/
  Maps/
  Player/          (JSON and texts of HoamatPlayer)
  Materials/
  World/Roads/  World/Rail/  World/Props/
  Vehicles/<VehicleName>/
```

Assets that a script generates go in a `Generated/` folder. Never edit those by hand: the next import
replaces them.

## Names

| Prefix | Type | Prefix | Type |
|---|---|---|---|
| `SM_` | Static mesh | `T_` | Texture |
| `SK_` | Skeletal mesh | `BP_` | Blueprint |
| `M_` | Material | `DA_` | Data asset |
| `MI_` | Material instance | `L_` | Map |

Use PascalCase after the prefix, for example `SM_StreetLampSingle`. Texture suffixes: `_D` base colour,
`_N` normal, `_ORM` occlusion, roughness and metallic in one texture.

## Models

- Pivot: on the ground, at the centre of the base. Roadside props face the road along +X. Vehicles drive along +X.
- Real-world size. Apply scale and rotation before export.
- Nanite on for solid meshes, off for glass and other translucent parts.
- Simple collision for props and vehicles. Roads and bridges use their own triangles, without Nanite
  (its reduced clusters tear holes into thin flat strips).
- One material per surface type. Share materials from `Materials/` before adding new ones.
- Props that repeat, such as lamps and guard rails, must work as instances.

## Vehicle models

A model made outside the pipeline replaces a generated one through `"model": "path/to/car.glb"` (or
`.fbx`, path from the repository root) in `game/Content/Python/vehicles.json`.

- Scale and axes: real size, 1 unit = 1 cm in Unreal (glTF is in metres). After import: X forward,
  Y right, Z up. Apply scale and rotation before export.
- Mesh names: `Body`, `WheelFL`, `WheelFR`, `WheelRL`, `WheelRR`, and optionally `Glass`,
  `Interior` and `Badges`. Use a prefix, for example `SM_GolfBody`:
  a mesh called `Glass` is overwritten by a material of that name.
- Pivots: body, glass, interior and badges share the origin, on the ground halfway along and across the car.
  Wheels turn around the centre of their bounds, so keep only round parts in them (no brake caliper).
  Each wheel is modelled as it is mounted, outer face outwards.
- Glass and lamp lenses belong in `Glass`. These models are imported without Nanite, in full detail.
- Material slots named like the game's materials (`Paint`, `Glass`, `Lens`, `Chrome`, `Rubber`, ...)
  get those; all others keep what the file brings. A vehicle can override them:
  `"materials"` (colour, roughness, metallic) and `"clear"` for see-through ones (colour, roughness, opacity).
  Plain colours of the file become game materials too, so that they can show dents and soot; slots with
  textures or own light stay as they are.
  `"reslot"` gives triangles of the file another slot at the import, for example rear windows as privacy glass
  or a darker back of a seat: `{"mesh": "Glass", "from": "Glass", "to": "GlassDark", "behind": -24}` (cm) or
  `{"mesh": "Interior", "from": "Leather", "to": "Interior", "facing": [-1, 0, 0]}`. `"inside"` (two corners of a
  box) and `"island"` (a point and a reach: everything that hangs together there) pick single needles and figures;
  an empty `"to"` removes them. All rules are described at `reslot` in `vehicle_spec.py`.
- `"gauges"` makes instruments move. The key is a slot of its own with an entry in `materials`, `value` is `speed`, `rpm`,
  `fuel`, `temperature` or `gear`. A needle of the model needs `pivot`, `axis` (to the driver), `per` (degrees for 1)
  and `drawn` (what it shows in the model). On a screen `kind` is `number`, `sign`, `arc` or `bar`: remove the
  figures of the model with `reslot`, the importer draws new faces for them (see `gauge_faces`).
- `camera.eye` is the eye of the driver: about 65 cm above the seat cushion, 10 to 15 cm in front of the headrest.
- Set wheel positions, radius and width, and the collision box (`chassis.box` and `centre`) in
  `vehicles.json` to match the model, then run `tools/import-vehicles.ps1`.
- A single wheel in the middle (scooter, three-wheeler) is `WheelF` or `WheelR`, with `"single": true` at its axle.
  Fork, handlebar and front mudguard are `Steer`; `"steer": {"pivot": [x, y, z], "rake": degrees}` names a point
  on the steering axis and how far it leans back.
- Every other mesh is a part of its own that can open or break off, for example `DoorFL`, `DoorRR`, `Bonnet`, `Boot`,
  `BootL`, `BumperF`, `MirrorL`, `FenderFL`, `BoardL`, `Handlebar`; its panes and lettering are `DoorFLGlass` and
  `DoorFLBadges`. The origin lies on the hinge, for bumpers in the middle. Close the part and the body behind it.
- For the names above the importer finds hinge axis and angle from the shape. Everything can be given in
  `"parts": {"DoorRR": {"slide": [-90, 6, 0], "mass": 25}}` of the vehicle, or in `parts.json` in the folder
  of the model scripts (`pipeline/vehicles/<model>/`): `axis` and `open` (degrees), `slide` (cm), `mass` (kg),
  `on` (`Steer` or `WheelFL`: moves with it), `hangs`, `loose` and `lost` (hits in km/h that open it and tear it off).
  A part nobody described is fixed and only breaks off, and the import log warns about it.

## Driving values

`tools/import-vehicles.ps1 -DataOnly` writes changed numbers without importing models again, and
`tools/test-physics.ps1` measures them without an import. Lengths in cm, torque in Nm. Mass includes the driver.
Needed: everything the Golf has. Optional, `vehicle_spec.py` has the defaults:

Lamps and instruments light up by the name of the material slot, only in the last 45 cm at the front and the rear (indicators anywhere), and in the mesh `Interior` only instruments: `Dial`, `DialRed`, `DialYellow`, `ClockGreen`, `Screen` (engine on and somebody on the driver's seat); `LampClear`, `LampLight`, `Bulb`, `LensWhite`, `Lens` (headlamp, at the back the reversing lamp); `LampRed`, `LampRedBright`, `LampRedLight`, `LensRed`, `LensRear` (tail and brake lamp); `LampAmber`, `LampAmberRear`, `LensAmber`, `LensAmberFront`, `LampPrism` (indicator, left or right by its place). Reflectors that must stay dark need another name, for example `LampRedDark`. `Mirror` is a clean mirror.

| Where | Fields |
|---|---|
| `chassis` | `area` (m2), `gyration` (cm around X, Y, Z), `inertia` (factors on the default) |
| `wheels.<axle>` | `tyre` (classic, road, sport, winter, offroad, agri, moped, scooter), or `grip`, `peakSlip`, `peakAngle`, `loose`, `rolling`; `single`, `rollCentre`, `inertia`, `lsd` and `preload` (limited slip), `lock` (can be locked), `steer` at the rear for rear axle steering (negative) |
| `drive` | `layout` (front, rear, all, none), `gearbox` (manual, automatic, stepless), `shiftTime`, `launch` (rpm), `clutch`, `turbo` (seconds), `engineInertia`, `engineBrake` [idle, max rpm], `efficiency`, `split` (front part of four-wheel drive, or [front, rear]), `centreLsd`, `centrePreload`, `centreLock`, `frontAxle` ("switchable": part-time four-wheel drive, starts with the rear wheels only, no differential between the axles; `layout` is then "rear"), `rearAxle` ("switchable": the same for a front-driven car, `layout` "front"), `maxPull`, `reverseLimit`, `abs`, `tc`, `at` (place of the engine) |
| vehicle | `seats` (`at`, `exit`, `door`, `yaw`, `saddle`; the first one drives), `hitch`, `drawbar`, `lean` (`max`, `stand`) |

`friction`, `cornering` and `steering` of older entries are not used any more. Grip on each kind of ground is in
`surfaces.json`. A ground is found by the SurfaceType of its physical material (number in `EHoamatSurface` plus 1),
otherwise by a word in the name of its material, so call a gravel material `M_Gravel...`.
- A wheel feels the ground with five rays, in its middle, 0.5 and 0.95 radius before and behind it, and looks for
  the exact place of an edge between two of them. An edge above the hub is a wall. Kerbs of 8 to 30 cm are checked:
  every vehicle must get up 15 cm at walking speed (scooter and three-wheeler 12 cm, and 15 cm with a run-up of
  15 km/h) and must come free again from all others. Keep the bottom of the collision box above 30 cm where the
  real vehicle does not touch, or it hangs on kerbs. `Hoamat.WheelRays 3` is the old, cheap way.
- Displays: a number instead of a use under `lamps` makes a display weaker than others, and `cabinLight` (cd, 0.35 by default) is the light in the cabin with lamps on. Large light displays need less of both, or they are white at night.

## Brands and licences

- Shops and signs use fictional brands. The Golf, Fendt and Audi are real models for private testing: keep
  logos and lettering in the `Badges` mesh, and get permission from the makers before any release.
- Record every external asset or data source in `CREDITS.md` with its licence.

## Working in parallel

- One branch per topic, for example `feat/street-lamps`.
- Only one person or agent changes a map at a time. Unreal's binary files cannot be merged.
- Put tunable values such as spacing, widths and speeds in data, not in code.
- A branch reaches `main` only when the editor and game targets build.
