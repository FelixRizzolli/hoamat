"""Materials. Names the game already knows (import_vehicles.py) keep their meaning. Colours are linear, no pictures."""
import bpy

# name: colour, roughness, metallic, coat, alpha, glow
SPEC = dict(
    Paint=((.078, .070, .045), .54),                      # Swiss army olive, matt
    Rim=((.070, .062, .042), .62),
    Rubber=((.023, .023, .0235), .82),
    Plastic=((.012, .012, .013), .55),
    Trim=((.010, .010, .011), .42),
    Liner=((.004, .004, .004), .95),
    Chrome=((.72, .72, .73), .14, 1),
    Steel=((.42, .41, .39), .42, .9),                     # zinc plated bolts
    Cast=((.17, .165, .155), .6, .5),                     # aluminium castings
    Chassis=((.020, .019, .018), .6),                     # black axle paint
    Rust=((.075, .036, .023), .85),                       # muffler, pipes, handrail
    FanRed=((.46, .022, .012), .45),
    Distributor=((.62, .10, .018), .45),
    Belt=((.018, .018, .020), .8),
    LampBowl=((.78, .78, .77), .12, 1),
    LampClear=((.85, .87, .88), .06, .2),
    LampRed=((.26, .005, .005), .10),
    LampAmber=((.50, .10, .004), .10),
    PlateBlack=((.008, .008, .008), .45),
    PlateWhite=((.74, .74, .70), .45),
    LeverYellow=((.72, .52, .02), .35),
    LeverGreen=((.015, .30, .10), .35),
    Cloth=((.042, .037, .028), .46),                      # olive artificial leather
    Mirror=((.80, .82, .84), .02, 1),
    Glass=((.012, .017, .015), .02, 0, 0, .16),
    Lens=((.42, .42, .38), .04, 0, 0, .20),
)


def material(name, colour, roughness=.5, metallic=0.0, coat=0.0, alpha=1.0, glow=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    n = m.node_tree.nodes['Principled BSDF']
    n.inputs['Base Color'].default_value = (*colour, 1)
    n.inputs['Roughness'].default_value = roughness
    n.inputs['Metallic'].default_value = metallic
    n.inputs['Coat Weight'].default_value = coat
    n.inputs['Alpha'].default_value = alpha
    if glow:
        n.inputs['Emission Color'].default_value = (*colour, 1)
        n.inputs['Emission Strength'].default_value = glow
    m.diffuse_color = (*colour, alpha)
    return m


def make():
    return {k: material(k, *v) for k, v in SPEC.items()}
