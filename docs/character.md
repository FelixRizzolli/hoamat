# Character shapes

## How hair and clothes follow the sliders

Every slider end of body and face is one morph target, `<slider>_low` or `<slider>_high`, plus joint
offsets. The character moves the joints itself. A mesh only needs the morph targets, and nobody has to
know which sliders exist.

**Grooms** need nothing: bind them to `Data->Face` and they move with the skin.

**Meshes** (hair cards, hats, glasses, jewellery, clothes):

1. Model the mesh to fit the base shape of the person and skin it to the body skeleton. Make it as a copy
   of an existing skeletal mesh (a mesh made from nothing loses its morph targets when saved).
2. Bake: after all ends are captured, call `baker.follow(mesh)`. It ties each point of every LOD to the
   nearest skin of body or head and adds one morph target per end. Hook your python file into `sculpt()`
   in `bake_character.py`, after `baker.build`, with one line:
   `bake_clothes.bake(baker, settings, person, data, folder)`, then save the mesh and reference it
   from your own data so that it is cooked.
3. Game: in your part, let the component follow the body pose (`SetLeaderPoseComponent(Character.GetBody())`)
   and call `Character.ApplyShape(Component)` in `Apply`.

For your own fitting in C++ (loose cloth that must not cut into a heavy body):
`UHoamatCharacterBaker::GetSkin(End, Out)` gives body and head as one surface for any end (`NAME_None` is
the base), with the same vertex ids in all of them, and `GetEnds()` lists the ends.

## Age

The player has one slider, `skin_age`. The skin part paints wrinkles with it, and the `face_age` shape
(slacker cheeks, jowls, folds) follows the same value. The folds are lines in `shape.json`, in cm as seen
from the front, at the same places as the painted ones in `tools/make_skin_art.py`. Move both together.

The body has the same: the hidden slider `body_age` (stoop, slacker arms and belly) follows `skin_age`.

A `swells` entry of a slider end in `shape.json` pushes the front of the body out as a soft bump around a
bone, after the body measurements. The belly needs it, the measurements only make the middle wider.

## The faces to choose from

Each is a blend of three of the plugin's presets and a character. The women's characters are settings of
the sliders, with age bringing its folds, so that one can be tried out on a finished person before a bake.
A blend much stronger than 1 makes women look like men and cuts a fold under the ear. Their small pictures
come from `tools\make-face-thumbs.ps1`, after a bake.

## The two sides

All sliders come from one table in `tools/make_character_shapes.py`. It writes `shape.json` and the catalog pages
`body.json` and `face.json`, so change them there.

Sliders with `"sides": true` (in `shape.json` and in the catalog) are baked as two morph targets per end,
`<end>_l` and `<end>_r`, with a soft middle of 3 cm, and the joint offsets are shared out the same way. Both
at the same weight give the whole, so memory is almost the same. The look keeps a right side that differs
under `<slider>.r` in `Sliders`. Whoever reads `Look.Sliders` must expect these ids.

## Sculpting with the mouse

`Catalog/Creator/sculpt.json` says which part of the person changes which slider: a part is a soft ball
around bones, `across` and `up` are the sliders for sideways and vertical dragging, `depth` joins in where
its movement can be seen. Editing this file needs no bake. For picking, the data asset keeps a coarse copy
of head and body with all morph targets (`PickFace`, `PickBody`), because the game cannot read the drawn
mesh back. `tools\test-creator.ps1 -Sculpt` drags over the person and takes pictures.
