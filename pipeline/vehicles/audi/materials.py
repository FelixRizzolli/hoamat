"""Materials. Names the game already knows (import_vehicles.py) keep their meaning."""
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
    Paint=((.15, .154, .16), .34, .85),                 # Daytona grey, matt
    Glass=((.010, .016, .018), .02, 0, 0, .22),
    Lens=((.10, .11, .12), .02, 0, 0, .07),
    LensRear=((.22, .003, .006), .03, 0, 0, .30),
    Plastic=((.011, .011, .012), .65),
    Trim=((.006, .006, .007), .14),
    Liner=((.004, .004, .004), .95),
    Chrome=((.72, .72, .73), .12, 1),
    ChromeMatt=((.60, .61, .62), .32, 1),                 # matt aluminium trim
    Silver=((.52, .53, .54), .38, .9),                    # mirror caps, blades, diffuser frame
    Rim=((.20, .202, .208), .34, .85),
    RimCut=((.80, .81, .82), .34, .55),
    Rubber=((.014, .014, .014), .8),
    TyreText=((.075, .075, .073), .6),                   # raised letters, a little brighter than the wall
    Disc=((.055, .054, .053), .5, .6),
    Caliper=((.52, .008, .01), .3, 0, .6),
    LampBowl=((.02, .021, .023), .25, .4),
    LampClear=((.8, .82, .85), .08, .35),
    LampLight=((.9, .95, 1.0), .3, 0, 0, 1, 1.4),
    LampRed=((.32, .004, .004), .08, .3),
    Reflector=((.095, .003, .004), .12, .3),
    LampRedLight=((.85, .008, .025), .25, 0, 0, 1, .9),
    LampAmber=((.65, .2, .004), .1, .3),
    Interior=((.018, .018, .019), .75),
    Leather=((.37, .175, .07), .55),                     # cognac brown
    Inlay=((.58, .585, .595), .30, .85),                   # brushed aluminium in the cabin, bright also in the shade
    Grain=((.026, .026, .027), .50),                      # grained soft plastic and leather, black
    Alcantara=((.022, .022, .023), .95),
    Perforated=((.022, .022, .022), .48),                 # leather with holes on wheel and selector
    BadgeCabin=((.60, .605, .61), .22, 1.0),
    BadgeCabinRed=((.45, .006, .012), .3),
    BadgeWheel=((.60, .605, .61), .18, 1.0),
    BadgeSeat=((.25, .115, .045), .6),
    DialBadge=((.72, .30, .28), .4, 0, 0, 1, .85),
    LeatherSeam=((.16, .070, .026), .7),
    Belt=((.016, .016, .017), .8),
    BeltRed=((.55, .010, .012), .4),
    ScreenTile=((.020, .026, .036), .12, 0, 0, 1, .5),
    DialDim=((.24, .30, .37), .4, 0, 0, 1, .6),
    Carbon=((.17, .173, .18), .34, .5),                # aluminium race / carbon trim
    Stitch=((.42, .42, .41), .8),
    Dial=((.62, .69, .76), .4, 0, 0, 1, .85),             # lit figures on the displays
    DialRed=((.72, .012, .02), .4, 0, 0, 1, .9),
    Screen=((.009, .012, .017), .10, 0, 0, 1, .5),
    Plate=((.72, .72, .70), .4),
    PlateBlack=((.008, .008, .008), .5),
    PlateYellow=((.75, .50, .02), .4),
    PlateBlue=((.006, .03, .22), .4),
    Exhaust=((.30, .30, .31), .14, 1),                  # black chrome
    Mirror=((.75, .77, .8), .02, 1),
    BadgeRed=((.5, .006, .02), .3),
)


def make():
    return {k: material(k, *v) for k, v in SPEC.items()}
