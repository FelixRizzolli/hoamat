"""Materials by slot name. Colours are linear."""
import bpy

GREEN = (0.030, 0.096, 0.006)    # Fendt nature green
RED = (0.520, 0.008, 0.004)      # Fendt red rims

# name: colour, roughness, metallic, clear coat
TABLE = {
    'Paint': (GREEN, 0.32, 0.0, 0.8),
    'Rim': (RED, 0.34, 0.0, 0.5),
    'Stripe': ((0.45, 0.010, 0.012), 0.35, 0.0, 0.3),
    'RoofWhite': ((0.72, 0.72, 0.69), 0.38, 0.0, 0.3),
    'HoodGrey': ((0.050, 0.054, 0.060), 0.36, 0.6, 0.2),
    'Plastic': ((0.012, 0.012, 0.013), 0.55, 0.0, 0.0),
    'Grille': ((0.006, 0.006, 0.007), 0.40, 0.2, 0.0),
    'Frame': ((0.050, 0.052, 0.055), 0.48, 0.5, 0.0),     # dark grey cast parts
    'Trim': ((0.018, 0.018, 0.020), 0.35, 0.0, 0.0),
    'Chrome': ((0.75, 0.75, 0.76), 0.18, 1.0, 0.0),
    'Rubber': ((0.011, 0.011, 0.011), 0.78, 0.0, 0.0),
    'Lens': ((0.85, 0.87, 0.90), 0.05, 0.0, 0.0),
    'LensRed': ((0.30, 0.004, 0.004), 0.12, 0.0, 0.5),
    'Led': ((0.80, 0.82, 0.85), 0.22, 0.6, 0.0),
    'Letter': ((0.70, 0.71, 0.72), 0.25, 0.9, 0.0),
    'Glass': ((0.76, 0.93, 0.84), 0.01, 0.0, 0.0),
    'LensAmber': ((0.75, 0.25, 0.005), 0.10, 0.0, 0.5),
    'Plate': ((0.80, 0.62, 0.02), 0.35, 0.0, 0.3),
}


def get(name):
    mat = bpy.data.materials.get(name)
    if mat:
        return mat
    colour, rough, metal, coat = TABLE[name]
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    node = mat.node_tree.nodes['Principled BSDF']
    node.inputs['Base Color'].default_value = (*colour, 1)
    node.inputs['Roughness'].default_value = rough
    node.inputs['Metallic'].default_value = metal
    node.inputs['Coat Weight'].default_value = coat
    node.inputs['Coat Roughness'].default_value = 0.04
    if name in ('Glass', 'Lens'):
        node.inputs['Transmission Weight'].default_value = 0.98 if name == 'Glass' else 0.85
        node.inputs['IOR'].default_value = 1.05 if name == 'Glass' else 1.45
    mat.diffuse_color = (*colour, 1)
    return mat
