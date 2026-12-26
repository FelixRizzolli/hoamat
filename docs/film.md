# Filming the game

`tools\film.ps1 -Plan plan.json` starts the game, films every shot of the plan and writes one picture per frame. The world moves
with a fixed step, so the film is smooth however long a picture takes.

```json
{ "out": "C:/film/one", "shots": [ {
  "name": "church", "seconds": 5, "settle": 12,
  "eyes": [[-3680, 18880, 519], [-3600, 18840, 510]], "looks": [[-3515, 18765, 496]], "fov": 45, "ease": 1,
  "commands": ["Hoamat.Sky.Weather Fair", "Hoamat.Sky.Time 2026-09-12T16:30"], "season": 2.5
} ] }
```

- `eyes`, `looks`: the camera flies smoothly through these points. Metres east, south, above the ground; from 100 on above the sea.
- `ease` 1: begins and ends softly. `fov`, `fovTo`, `shake` (degrees), `blur`, `fstop` with `focus` in metres.
- `car` `[x, y]` or `[x, y, yaw]`, `vehicle` (`DA_Golf`), `kmh`: the car of the player drives along the road. `turn`: the other way,
  `beside`: metres right of the middle, `lamps`.
- `follow`: the points are metres ahead of the car, to its right and up. `rigid`: the same, fixed to the body. `watch`: a camera in
  the world turns after the car.
- `animal` (`cow`) with `near` `[[x, y, 0]]`: the points are metres east, south and up from an animal near there.
- `season` as in `Hoamat.Fields.Season`; `people`: show passers-by; `every`: only each n-th picture.
- `screen` (`Title`, `Map`, `Garage`, `Loading` ...) with `ui`: a screen of the game instead of `eyes`. Use `-RealTime`, and `-Title` for the title.
