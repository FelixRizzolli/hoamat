"""Materials. Names the game already knows (import_vehicles.py) keep their meaning. Linear colours."""
import bpy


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


# name: colour, roughness, metallic, coat, alpha, glow
SPEC = dict(
    Paint=((.026, .188, .400), .30, .45, .8),              # light blue metallic of the photographed car
    Glass=((.014, .020, .020), .02, 0, 0, .20),
    Lens=((.80, .82, .82), .03, 0, 0, .10),
    LampClear=((.80, .82, .85), .10, .6),                  # reflectors, white lens of the reversing lamp
    Reflector=((.88, .88, .88), .06, 1),
    BadgeSilver=((.62, .63, .64), .35, .5),
    LampLight=((1.0, .97, .90), .3, 0, 0, 1, .4),
    LampBowl=((.45, .46, .47), .25, .7),
    LampRed=((.42, .006, .006), .10, 0, .6),
    LampAmber=((.75, .20, .005), .10, 0, .6),
    Rubber=((.020, .020, .020), .72),
    Plastic=((.016, .016, .017), .55),                     # bumpers, grille, sill covers, mirrors
    Trim=((.008, .008, .009), .25),
    Liner=((.004, .004, .004), .95),
    Under=((.020, .020, .021), .75),                       # chassis black, underseal
    Chrome=((.72, .72, .73), .12, 1),
    Mirror=((.75, .77, .80), .02, 1),
    Rim=((.72, .71, .67), .38, 0, .4),                     # white steel wheels
    Metal=((.30, .30, .30), .42, .9),
    EngineBlack=((.018, .018, .018), .35),
    Exhaust=((.30, .28, .25), .45, .8),
    Brass=((.34, .25, .11), .45, .8),
    Disc=((.16, .15, .145), .40, .9),
    Bottle=((.62, .62, .55), .45),
    Plate=((.78, .78, .76), .45),
    PlateBlack=((.008, .008, .009), .40),
    PlateOrange=((.80, .25, .02), .45),                    # letters of the province on the old black plates
    StripeGrey=((.42, .44, .47), .35, .2, .5),
    StripeWhite=((.76, .76, .74), .35, 0, .5),
    StripeRed=((.55, .012, .018), .35, 0, .5),
    Interior=((.026, .027, .029), .70),
    Dash=((.062, .064, .070), .62),                        # charcoal grey of dash and steering wheel
    DialYellow=((.80, .36, .03), .5, 0, 0, 1, .15),
    Carpet=((.016, .016, .018), .95),
    Headliner=((.52, .51, .47), .85),
    Cloth=((.105, .115, .135), .92),
    DoorCloth=((.33, .31, .28), .92),
    SeatSide=((.045, .048, .055), .88),
    Belt=((.012, .012, .013), .80),
    GearPlate=((.024, .165, .355), .45),
    HeatWire=((.10, .05, .03), .60),
    ClockGreen=((.05, .55, .32), .5, 0, 0, 1, .5),
    Needle=((.85, .10, .02), .5),
)


def make():
    return {k: material(k, *v) for k, v in SPEC.items()}
