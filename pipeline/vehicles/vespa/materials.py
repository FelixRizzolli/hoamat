"""Materials (linear colours). Names the game already knows keep their meaning."""
import bpy

# name: colour, roughness, metallic, coat, alpha
SPEC = dict(
    Paint=((.66, .50, .010), .26, 0, 1),                 # Piaggio yellow of the early eighties; estimate from the photos
    Underside=((.030, .030, .029), .8),
    Liner=((.004, .004, .004), .95),
    Rubber=((.013, .013, .013), .78),
    Plastic=((.012, .012, .013), .55),
    Trim=((.008, .008, .009), .3),
    Grey=((.13, .14, .155), .62),                         # grey rubber: mudguard strip, bumper, link cover
    Seat=((.022, .022, .024), .62),
    Alloy=((.62, .63, .64), .3, 1),
    Chrome=((.72, .72, .73), .1, 1),
    Mirror=((.75, .77, .8), .02, 1),
    Silver=((.44, .45, .46), .38, .6),                    # painted wheels and covers
    Rim=((.42, .43, .44), .38, .6),
    Drum=((.36, .365, .37), .45, .7),
    Cast=((.15, .15, .147), .6, .7),
    Exhaust=((.020, .018, .016), .7, .3),
    Blue=((.008, .045, .30), .35),
    Dial=((.035, .042, .055), .5),
    Letter=((.80, .80, .78), .45),
    LampClear=((.80, .82, .84), .05, .95),
    LampRed=((.22, .003, .003), .12, .2),
    LampAmber=((.55, .13, .003), .14, .2),
    Lens=((.92, .94, .95), .03, 0, 0, .07),
    LensRed=((.34, .002, .004), .05, 0, 0, .6),
    LensAmber=((.74, .13, .003), .06, 0, 0, .45),
    Plate=((.72, .72, .70), .4),
    PlateBlack=((.008, .008, .009), .5),
)


def material(name, colour, roughness=.5, metallic=0.0, coat=0.0, alpha=1.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    n = m.node_tree.nodes['Principled BSDF']
    n.inputs['Base Color'].default_value = (*colour, 1)
    n.inputs['Roughness'].default_value = roughness
    n.inputs['Metallic'].default_value = metallic
    n.inputs['Coat Weight'].default_value = coat
    n.inputs['Coat Roughness'].default_value = .04
    n.inputs['Alpha'].default_value = alpha
    m.diffuse_color = (*colour, alpha)
    return m


def make():
    return {k: material(k, *v) for k, v in SPEC.items()}
