"""Materials by slot name. Colours are linear."""
import bpy

GREEN = (0.034, 0.132, 0.010)    # Fendt nature green
RED = (0.400, 0.004, 0.007)      # Fendt red rims

# name: colour, roughness, metallic, clear coat
TABLE = {
    'Paint': (GREEN, 0.32, 0.0, 0.8),
    'Rim': (RED, 0.34, 0.0, 0.5),
    'Stripe': ((0.45, 0.010, 0.012), 0.35, 0.0, 0.3),
    'RoofWhite': ((0.72, 0.72, 0.69), 0.38, 0.0, 0.3),
    'HoodGrey': ((0.042, 0.044, 0.046), 0.55, 0.15, 0.0),
    'Plastic': ((0.012, 0.012, 0.013), 0.55, 0.0, 0.0),
    'Grille': ((0.006, 0.006, 0.007), 0.40, 0.2, 0.0),
    'Frame': ((0.055, 0.058, 0.062), 0.52, 0.25, 0.0),     # dark grey cast parts
    'Trim': ((0.018, 0.018, 0.020), 0.35, 0.0, 0.0),
    'Chrome': ((0.75, 0.75, 0.76), 0.18, 1.0, 0.0),
    'Rubber': ((0.008, 0.008, 0.009), 0.52, 0.0, 0.0),
    'RubberWorn': ((0.028, 0.027, 0.026), 0.80, 0.0, 0.0),     # tops of the tread lugs
    'Cast': ((0.090, 0.094, 0.099), 0.50, 0.25, 0.0),          # lighter grey of the linkages
    'Alu': ((0.42, 0.43, 0.44), 0.42, 0.85, 0.0),              # bare aluminium in the engine bay
    'Label': ((0.66, 0.47, 0.001), 0.85, 0.0, 0.0),            # yellow warning labels
    'Lens': ((0.90, 0.92, 0.94), 0.02, 0.0, 0.7),
    'LensRed': ((0.36, 0.004, 0.005), 0.12, 0.0, 0.5),
    'Led': ((0.80, 0.82, 0.85), 0.22, 0.6, 0.0),
    'LedOn': ((0.90, 0.92, 0.85), 0.20, 0.0, 0.0),        # daytime running light, glowing
    'Letter': ((0.70, 0.71, 0.72), 0.25, 0.9, 0.0),
    'Glass': ((0.58, 0.85, 0.73), 0.01, 0.0, 1.0),
    'LensAmber': ((0.75, 0.25, 0.005), 0.10, 0.0, 0.5),
    'Beige': ((0.24, 0.185, 0.115), 0.62, 0.0, 0.0),        # cab lining
    'Fabric': ((0.016, 0.017, 0.019), 0.92, 0.0, 0.0),    # seat
    'CapBlue': ((0.010, 0.090, 0.420), 0.40, 0.0, 0.0),   # coupling caps, strip on the number plate
    'CapOrange': ((0.560, 0.120, 0.010), 0.40, 0.0, 0.0),
    'White': ((0.70, 0.70, 0.68), 0.35, 0.0, 0.2),        # number plate, labels, oil bottle
    'CapTeal': ((0.010, 0.330, 0.330), 0.40, 0.0, 0.0),   # keys of the rear hitch
    # screens, named so that the game lights them at night
    'Screen': ((0.009, 0.012, 0.017), 0.10, 0.0, 0.0),
    'ScreenTile': ((0.020, 0.026, 0.036), 0.12, 0.0, 0.0),
    'ScreenLit': ((0.420, 0.450, 0.470), 0.20, 0.0, 0.0),
    'Dial': ((0.620, 0.690, 0.760), 0.40, 0.0, 0.0),
    'DialBlack': ((0.012, 0.014, 0.017), 0.40, 0.0, 0.0),
    'DialGrey': ((0.170, 0.190, 0.210), 0.40, 0.0, 0.0),
    'DialGreen': ((0.050, 0.330, 0.030), 0.40, 0.0, 0.0),
    'DialRed': ((0.620, 0.015, 0.012), 0.40, 0.0, 0.0),
    'DialAmber': ((0.720, 0.250, 0.010), 0.40, 0.0, 0.0),
    'DialBlue': ((0.030, 0.140, 0.720), 0.40, 0.0, 0.0),
    'Plate': ((0.56, 0.32, 0.003), 0.60, 0.0, 0.0),
}

GLOW = 0.5       # screens by day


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
        node.inputs['Transmission Weight'].default_value = 0.98
        node.inputs['IOR'].default_value = 1.05         # thin panes: no bending of light
        node.inputs['Coat IOR'].default_value = 1.75 if name == 'Glass' else 1.5
        node.inputs['Coat Roughness'].default_value = 0.0
    if name == 'Label':
        node.inputs['Specular IOR Level'].default_value = 0.1
    if name.startswith(('Dial', 'Screen')):
        node.inputs['Emission Color'].default_value = (*colour, 1)
        node.inputs['Emission Strength'].default_value = 0.0 if name in ('Screen', 'DialBlack') else GLOW
    if name == 'LedOn':
        node.inputs['Emission Color'].default_value = (1.0, 0.98, 0.84, 1)
        node.inputs['Emission Strength'].default_value = 1.3
    mat.diffuse_color = (*colour, 1)
    return mat
