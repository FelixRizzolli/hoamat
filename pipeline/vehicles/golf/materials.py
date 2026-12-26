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


def create():
    return {
        'Paint': make('Paint', PAINT, 0.32, Coat_Weight=1.0, Coat_Roughness=0.03),
        'Glass': make('Glass', (0.020, 0.030, 0.028), 0.02, Alpha=0.22),
        'Lens': make('Lens', (0.9, 0.92, 0.92), 0.04, Alpha=0.09),
        'LensAmber': make('LensAmber', (0.62, 0.070, 0.001), 0.16),
        'LampAmberRear': make('LampAmberRear', (0.66, 0.19, 0.003), 0.14, Coat_Weight=1.0),      # the rear ones are more yellow
        'LensRed': make('LensRed', (0.34, 0.004, 0.004), 0.1, Coat_Weight=1.0),
        'Chrome': make('Chrome', (0.82, 0.83, 0.85), 0.16, 1.0),
        'Rubber': make('Rubber', (0.012, 0.012, 0.012), 0.75),
        'Plastic': make('Plastic', (0.018, 0.018, 0.019), 0.45),
        'Trim': make('Trim', (0.008, 0.008, 0.008), 0.3),
        'Red': make('Red', (0.45, 0.01, 0.01), 0.3, Coat_Weight=1.0),
        'Interior': make('Interior', (0.030, 0.030, 0.031), 0.46),                       # grained vinyl with a slight shine
        'WheelFoam': make('WheelFoam', (0.026, 0.026, 0.027), 0.42),
        'BadgeWheel': make('BadgeWheel', (0.012, 0.012, 0.012), 0.35),
        'DialBadge': make('DialBadge', (0.80, 0.045, 0.010), 0.5, Emission_Color=(0.80, 0.045, 0.010, 1), Emission_Strength=0.5),
        'TyreText': make('TyreText', (0.012, 0.012, 0.012), 0.75),
        'Carpet': make('Carpet', (0.075, 0.073, 0.074), 0.97),
        'Rim': make('Rim', (0.52, 0.53, 0.54), 0.33, 0.85),
        'SeatCloth': make('SeatCloth', (0.014, 0.014, 0.015), 0.9),
        'SeatRed': make('SeatRed', (0.46, 0.026, 0.018), 0.9),
        'SeatCheck': make('SeatCheck', (0.20, 0.013, 0.011), 0.9),
        'SeatLine': make('SeatLine', (0.26, 0.050, 0.022), 0.9),
        'Headliner': make('Headliner', (0.055, 0.055, 0.056), 0.95),      # the GTI had a black one
        'Mirror': make('Mirror', (0.86, 0.87, 0.88), 0.03, 1.0),
        'Dial': make('Dial', (0.80, 0.78, 0.70), 0.5, Emission_Color=(0.80, 0.78, 0.70, 1), Emission_Strength=0.5),
        'DialRed': make('DialRed', (0.80, 0.045, 0.010), 0.5, Emission_Color=(0.80, 0.045, 0.010, 1), Emission_Strength=0.5),
        'LensGreen': make('LensGreen', (0.01, 0.30, 0.06), 0.2),
        'Screen': make('Screen', (0.010, 0.013, 0.012), 0.12),
        'PlateBlack': make('PlateBlack', (0.008, 0.008, 0.009), 0.4),
        'PlateOrange': make('PlateOrange', (0.80, 0.25, 0.02), 0.45),
        'PlateWhite': make('PlateWhite', (0.72, 0.72, 0.70), 0.4),
        'Plate': make('Plate', (0.8, 0.8, 0.8), 0.35),
        'PlateSilver': make('PlateSilver', (0.30, 0.305, 0.315), 0.38),
        'HeaterWire': make('HeaterWire', (0.030, 0.014, 0.007), 0.7),
    }
