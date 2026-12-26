"""Materials. Names the game already knows (import_vehicles.py) keep their meaning."""
import bpy

# name: colour (linear), roughness, metallic, coat, alpha, glow
SPEC = dict(
    PaintDark=((.10, .0006, .001), .5),
    Paint=((.68, .0035, .005), .26, 0, 1),                # Red Sprint
    Glass=((.012, .018, .017), .02, 0, 0, .16),
    Lens=((.75, .80, .82), .02, 0, 0, .10),
    LensAmber=((.88, .25, .004), .05, 0, 0, .20),
    LensRed=((.55, .004, .010), .08, 0, 0, .70),
    Plastic=((.030, .031, .032), .56),
    Trim=((.010, .010, .011), .30),
    RubberSeal=((.016, .016, .016), .55),
    Rubber=((.030, .030, .030), .74),
    Liner=((.004, .004, .004), .95),
    Chrome=((.72, .72, .73), .14, 1),
    Silver=((.42, .43, .44), .36, .9),
    Alu=((.62, .64, .65), .36, .75),                      # anodised drop sides
    Zinc=((.36, .37, .38), .45, .9),
    Exhaust=((.085, .080, .072), .5, .6),
    CastAlu=((.46, .45, .42), .5, .7),
    LampSilver=((.66, .67, .68), .32, .25, .3),
    Rim=((.42, .43, .45), .36, .45, .15),
    RimSteel=((.40, .41, .42), .4, .7),
    SpringBlack=((.10, .10, .105), .26, .3, .3),
    PaintUnder=((.135, .012, .008), .72),                 # floor from below: red under road dirt
    Underseal=((.020, .017, .014), .88),
    LampPrismHot=((1.0, .34, .012), .14, .3, .4),
    LampPrism=((.80, .20, .004), .14, .45, .4),           # ribbed inside of the indicator lens
    Frame=((.012, .012, .013), .42, 0, .3),
    LampClear=((.80, .82, .85), .09, .85),
    LampLight=((.9, .95, 1.0), .3, 0, 0, 1, 1.0),
    LampRed=((.42, .004, .006), .18, 0, .3),
    LampRedBright=((.80, .03, .015), .2, 0, .3),
    LampAmber=((.42, .075, .001), .22, .3, .2),
    ScrewRed=((.60, .05, .004), .4),
    Interior=((.016, .016, .017), .62),
    Cloth=((.020, .020, .021), .55),                      # black artificial leather
    Carpet=((.012, .012, .013), .95),
    BeltTag=((.75, .62, .01), .5),
    Belt=((.010, .010, .011), .8),
    BuckleRed=((.65, .03, .008), .4),
    DialFace=((.004, .004, .005), .5),
    DialWhite=((.80, .80, .80), .5),
    DialBlue=((.02, .42, .55), .5),
    DialAmber=((.35, .20, .08), .5),
    DialRed=((.85, .10, .01), .5),
    SpeedNeedle=((.85, .10, .01), .5),     # own slots, so that the game can turn the needles
    FuelNeedle=((.85, .10, .01), .5),
    Mirror=((.75, .77, .8), .02, 1),
    Plate=((.72, .72, .70), .4),
    PlateBlack=((.008, .008, .008), .5),
    BadgeBlue=((.012, .20, .52), .25, 0, .6),
    BadgeWhite=((.65, .75, .80), .3, .3),
    Bottle=((.30, .31, .30), .45),
    Paper=((.70, .70, .68), .6),
)


def material(name, colour, roughness=0.5, metallic=0.0, coat=0.0, alpha=1.0, glow=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    n = m.node_tree.nodes['Principled BSDF']
    n.inputs['Base Color'].default_value = (*colour, 1)
    n.inputs['Roughness'].default_value = roughness
    n.inputs['Metallic'].default_value = metallic
    n.inputs['Coat Weight'].default_value = coat
    n.inputs['Coat Roughness'].default_value = 0.04
    n.inputs['Alpha'].default_value = alpha
    if glow:
        n.inputs['Emission Color'].default_value = (*colour, 1)
        n.inputs['Emission Strength'].default_value = glow
    m.diffuse_color = (*colour, alpha)
    return m


def make():
    return {k: material(k, *v) for k, v in SPEC.items()}
