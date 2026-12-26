# Realism

The game should look like South Tyrol on a normal day, not like a film set. These rules hold for everything that is seen.

## Rules

1. **Compare with reality.** Put a daylight photo of the real thing next to the picture from the game, before and after the
   work. Photos of other people stay outside the repository and never become textures.
2. **No surface is one plain colour with one roughness**, except new glass and new paint. Colour, roughness and small bumps
   vary, by a texture or by noise.
3. **Wear needs a reason.** Dust on field tracks and tyres, rust on old iron, cracks in old asphalt, dirt below sills, damp at
   the foot of a wall. Not everywhere, and never on new things.
4. **Everything outdoors knows the weather.** A material calls `sky_surface.add` or is in `sky_surface.GROUND`.
   `tools/check-surfaces.py` lists what is missing.
5. **Big shapes are geometry, small ones are normal maps.** A normal map does not replace a dent that changes the outline.
6. **Light comes from the engine.** Lamps have their real size, so that shadows are soft. No painted shadows over large
   areas: they double the ones of the engine. Small gaps may be darker.
7. **Weather decides.** Puddles mirror after rain, fog follows the forecast. No mirror on a dry day.
8. **Colours stay natural.** The film curve of the engine is used as it is. No strong grain, colour fringes, dark corners or
   lens flares.
9. **Somebody who did not build it judges the picture.**

## Weaker PCs

- Every new effect has a value for Low, Medium, High and Epic, and follows the settings page.
- Low shows the same shapes, roads and dangers. It may lose fine detail, distance and mirrors, never something a player needs.
- Measure an effect with and without it, in the same view, with `tools\run-job.ps1 benchmark`. Write the cost in the merge note.
