"""Materials. Slot names are fixed for the engine import."""
import bpy

PAINT = (0.78, 0.78, 0.76)  # alpine white, linear


def make(name, color, roughness=0.5, metallic=0.0, **extra):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes['Principled BSDF']
    bsdf.inputs['Base Color'].default_value = (*color, 1)
    bsdf.inputs['Roughness'].default_value = roughness
    bsdf.inputs['Metallic'].default_value = metallic
    for key, value in extra.items():
        bsdf.inputs[key.replace('_', ' ')].default_value = value
    mat.diffuse_color = (*color, 1)
    return mat


def pane(name, tint):
    """Thin glass: see-through with a mirror-like reflection, no refraction."""
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    nodes.remove(nodes['Principled BSDF'])
    fresnel = nodes.new('ShaderNodeLayerWeight')
    fresnel.inputs['Blend'].default_value = 0.2
    clear = nodes.new('ShaderNodeBsdfTransparent')
    clear.inputs['Color'].default_value = (*tint, 1)
    mirror = nodes.new('ShaderNodeBsdfGlossy')
    mirror.inputs['Roughness'].default_value = 0.0
    mix = nodes.new('ShaderNodeMixShader')
    links.new(fresnel.outputs['Fresnel'], mix.inputs['Fac'])
    links.new(clear.outputs[0], mix.inputs[1])
    links.new(mirror.outputs[0], mix.inputs[2])
    links.new(mix.outputs[0], nodes['Material Output'].inputs['Surface'])
    mat.diffuse_color = (*tint, 0.3)
    return mat


def create():
    return {
        'Paint': make('Paint', PAINT, 0.32, Coat_Weight=1.0, Coat_Roughness=0.03),
        'Glass': pane('Glass', (0.62, 0.72, 0.70)),
        'Lens': make('Lens', (0.9, 0.92, 0.92), 0.04, Alpha=0.2),
        'LensAmber': make('LensAmber', (0.85, 0.22, 0.01), 0.1, Coat_Weight=1.0),
        'LensRed': make('LensRed', (0.35, 0.005, 0.005), 0.1, Coat_Weight=1.0),
        'Chrome': make('Chrome', (0.82, 0.83, 0.85), 0.16, 1.0),
        'Rubber': make('Rubber', (0.012, 0.012, 0.012), 0.75),
        'Plastic': make('Plastic', (0.018, 0.018, 0.019), 0.45),
        'Trim': make('Trim', (0.008, 0.008, 0.008), 0.3),
        'Red': make('Red', (0.45, 0.01, 0.01), 0.3, Coat_Weight=1.0),
        'Interior': make('Interior', (0.012, 0.012, 0.013), 0.8),
        'Rim': make('Rim', (0.52, 0.53, 0.54), 0.33, 0.85),
        'Plate': make('Plate', (0.8, 0.8, 0.8), 0.35),
    }
