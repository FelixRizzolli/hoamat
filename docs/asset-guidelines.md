# Asset guidelines

Every asset follows these rules, so that work done in parallel fits together.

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
| `Hoamat` | Game rules, player | `HoamatWorld`, `HoamatVehicles`, `HoamatPlayer`, `HoamatSave`, `HoamatUI` |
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
  get those; all others keep what the file brings.
- Set wheel positions, radius and width, and the collision box (`chassis.box` and `centre`) in
  `vehicles.json` to match the model, then run `tools/import-vehicles.ps1`.

## Brands and licences

- Shops and signs use fictional brands. The Golf, Fendt and Audi are real models for private testing: keep
  logos and lettering in the `Badges` mesh, and get permission from the makers before any release.
- Record every external asset or data source in `CREDITS.md` with its licence.

## Working in parallel

- One branch per topic, for example `feat/street-lamps`.
- Only one person or agent changes a map at a time. Unreal's binary files cannot be merged.
- Put tunable values such as spacing, widths and speeds in data, not in code.
- A branch reaches `main` only when the editor and game targets build.
