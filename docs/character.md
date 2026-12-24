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
