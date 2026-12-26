"""Build the vehicle assets from vehicles.json and the meshes of tools/vehicles/models.py.

A vehicle with a "model" entry (a .glb or .fbx, path from the repository root) takes its meshes from
that file instead; see docs/asset-guidelines.md. Run with tools/import-vehicles.ps1. Everything is updated
in place: materials, meshes, one data asset per vehicle, the surfaces and the catalog the game reads.
HOAMAT_ONLY=Golf,Ape imports only these and keeps the shared materials. HOAMAT_DATA_ONLY=1 keeps meshes and materials and only writes the numbers.
"""
import glob
import json
import os

import unreal

import vehicle_spec

ROOT = '/Game/Hoamat/Vehicles'
MATERIALS = ROOT + '/Materials'
CONFIG = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'vehicles.json')

assets = unreal.EditorAssetLibrary
edit = unreal.MaterialEditingLibrary

REPOSITORY = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../..'))
SURFACE_CONFIG = os.path.join(os.path.dirname(CONFIG), 'surfaces.json')
# as many as UHoamatVehicleDamageComponent sends
DENTS = 8

# slot name: colour, roughness, metallic, glow
SURFACES = dict(
    Rubber=((.014, .014, .014), .88, 0, 0),
    Plastic=((.011, .011, .012), .65, 0, 0),
    Trim=((.005, .005, .006), .2, 0, 0),
    Liner=((.006, .006, .006), .9, 0, 0),
    Mirror=((.92, .92, .93), 0, 1, 0),
    Chrome=((.72, .72, .73), .12, 1, 0),
    Rim=((.42, .43, .45), .3, 1, 0),
    LampClear=((.8, .82, .85), .08, .35, 0),
    LampRed=((.32, .004, .004), .08, .3, .2),
    LampAmber=((.65, .2, .004), .1, .3, 0),
    Plate=((.72, .72, .70), .4, 0, 0),
    Interior=((.035, .033, .032), .8, 0, 0),
    Cloth=((.028, .03, .034), .95, 0, 0),
)
# what lights up, by the end of the slot name: the uses of lamps.json as instruments, headlamp (reversing lamp at the back),
# tail and brake lamp, indicator; blue light is a parameter of its own
LAMPS = json.load(open(os.path.join(os.path.dirname(CONFIG), 'lamps.json'), encoding='utf-8'))['slots']
SHINE = dict(display=(1, 0, 0, 0), screen=(.15, 0, 0, 0), white=(0, 1, 0, 0), whiteGlass=(0, .2, 0, 0), low=(0, 1, 0, 0), high=(0, 1, 0, 0), park=(0, .03, 0, 0),
             fog=(0, .35, 0, 0), reversing=(0, 1, 0, 0), rear=(0, 0, 1, 0), tail=(0, 0, 1, 0), brake=(0, 0, 1, 0), indicator=(0, 0, 0, 1))
# see-through materials, slot name: colour, roughness, opacity
CLEAR = dict(
    Glass=((.012, .02, .024), .02, .42),
    GlassDark=((.004, .005, .006), .02, .88),     # privacy glass
    Lens=((.55, .6, .65), .02, .16),
)


def log(text):
    unreal.log('HOAMAT ' + text)


def asset(path, factory, kind):
    """Load an asset, or create it."""
    if assets.does_asset_exist(path):
        return assets.load_asset(path)
    folder, name = path.rsplit('/', 1)
    made = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, kind, factory)
    if not made:
        raise RuntimeError('could not create ' + path)
    return made


def parameter(material, kind, name, default, y):
    node = edit.create_material_expression(material, kind, -500, y)
    node.set_editor_property('parameter_name', name)
    node.set_editor_property('default_value', default)
    return node


DENT_SUM = """
float3 Sum = 0;
float Amount = 0;
float3 D; float F;
%s
"""
# a dent: strongest in the middle, with folds that depend on the place
DENT = """
D = P - Dent%(i)d.xyz;
F = saturate(1 - dot(D, D) / max(Dent%(i)d.w * Dent%(i)d.w, 1));
F *= F;
Sum += Push%(i)d.xyz * F * (0.8 + 0.45 * sin(P.x * 0.31 + P.z * 0.23) * sin(P.y * 0.37 - P.z * 0.29) + 0.2 * sin(P.x * 0.9 + P.y * 0.8 + P.z * 1.1));
Amount += F * length(Push%(i)d.xyz);
"""


class Dents:
    """Nodes that bend a vehicle material where it was hit. The numbers come from the damage component."""

    def __init__(self, material):
        self.m = material
        self.inputs = []
        for i in range(DENTS):
            for name, default in ((f'Dent{i}', (0, 0, 0, 1)), (f'Push{i}', (0, 0, 0, 0))):
                node = edit.create_material_expression(material, unreal.MaterialExpressionVectorParameter, -1700, len(self.inputs) * 90)
                node.set_editor_property('parameter_name', name)
                node.set_editor_property('group', 'Damage')
                node.set_editor_property('default_value', unreal.LinearColor(*default))
                self.inputs.append((name, node))
        # where the surface was before it was bent
        self.place = edit.create_material_expression(material, unreal.MaterialExpressionLocalPosition, -1700, -200)
        self.place.set_editor_property('included_offsets', unreal.PositionIncludedOffsets.EXCLUDE_OFFSETS)

    def custom(self, result, kind, y, extra=()):
        node = edit.create_material_expression(self.m, unreal.MaterialExpressionCustom, -1300, y)
        names = ['P'] + [name for name, _ in self.inputs] + [name for name, _ in extra]
        inputs = []
        for name in names:
            entry = unreal.CustomInput()
            entry.set_editor_property('input_name', name)
            inputs.append(entry)
        node.set_editor_property('inputs', inputs)
        node.set_editor_property('output_type', kind)
        node.set_editor_property('code', DENT_SUM % ''.join(DENT % dict(i=i) for i in range(DENTS)) + result)
        edit.connect_material_expressions(self.place, '', node, 'P')
        for name, source in self.inputs:
            edit.connect_material_expressions(source, 'RGBA', node, name)
        for name, source in extra:
            edit.connect_material_expressions(source, '', node, name)
        return node

    def bend(self, needle=False):
        push = self.custom('return Sum;', unreal.CustomMaterialOutputType.CMOT_FLOAT3, 0)
        if needle:
            push = turned(self.m, self.place, push)
        world = edit.create_material_expression(self.m, unreal.MaterialExpressionTransform, -900, 0)
        world.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL)
        world.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
        edit.connect_material_expressions(push, '', world, '')
        edit.connect_material_property(world, '', unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)


def node(material, kind, x, y, **values):
    made = edit.create_material_expression(material, kind, x, y)
    for name, value in values.items():
        made.set_editor_property(name, value)
    return made


def code(material, text, kind, x, y, **sources):
    """Custom node with one input per keyword"""
    made = edit.create_material_expression(material, unreal.MaterialExpressionCustom, x, y)
    inputs = []
    for name in sources:
        entry = unreal.CustomInput()
        entry.set_editor_property('input_name', name)
        inputs.append(entry)
    made.set_editor_property('inputs', inputs)
    made.set_editor_property('output_type', kind)
    made.set_editor_property('code', text)
    for name, source in sources.items():
        source, output = source if isinstance(source, tuple) else (source, '')
        edit.connect_material_expressions(source, output, made, name)
    return made


ONE, THREE = unreal.CustomMaterialOutputType.CMOT_FLOAT1, unreal.CustomMaterialOutputType.CMOT_FLOAT3


def fresh_material(name):
    path = f'{MATERIALS}/{name}'
    m = asset(path, unreal.MaterialFactoryNew(), unreal.Material)
    edit.delete_all_material_expressions(m)
    return m


def lights(m, colour, place, off):
    """Light of lamps and instruments. The numbers are set per vehicle, see AHoamatVehicle::UpdateLights."""
    vector = unreal.MaterialExpressionVectorParameter
    kind = parameter(m, vector, 'Lights', unreal.LinearColor(0, 0, 0, 0), 1000)
    blue = parameter(m, unreal.MaterialExpressionScalarParameter, 'BlueLight', 0., 1400)
    tint = parameter(m, vector, 'Tint', unreal.LinearColor(1, 1, 1, 1), 1450)      # colour of the bulb
    spot = parameter(m, vector, 'Bulb', unreal.LinearColor(0, 0, 0, 0), 1550)      # red lamps: beside the middle, height, reach (cm)
    switched = {}
    for i, name in enumerate(('Lamps', 'Blink', 'Zone')):
        made = switched[name] = parameter(m, vector, 'Switched' + name, unreal.LinearColor(0, 0, 0, 0), 1100 + 100 * i)
        made.set_editor_property('use_custom_primitive_data', True)
        made.set_editor_property('primitive_data_index', 4 * i)
    # red and amber lamps are equally bright on every vehicle, however dark the plastic is painted, and by day and night:
    # they follow the exposure of the camera, because the picture turns every colour white that is far too bright
    eye = node(m, unreal.MaterialExpressionEyeAdaptationInverse, 1000, 1500)
    return code(m, 'float3 L = Kind.x * Lamps.x + Blink.w * (Tint * Kind.y * (P.x > Zone.x ? Lamps.y : P.x < Zone.y ? Lamps.w : 0)'
                   ' + Blue * (P.y < Blink.z ? Zone.z : Zone.w));'
                   'float2 D = float2(abs(P.y) - Bulb.x, P.z - Bulb.y) / max(Bulb.z, 1);'
                   'float Fade = Bulb.z > 0 ? lerp(.3, 1, exp(-dot(D, D))) : 1;'         # brightest before the bulb
                   'float S = Blink.w * (Kind.z * Fade * (P.x < Zone.y ? Lamps.z : 0) + Kind.w * (P.y < Blink.z ? Blink.x : Blink.y));'
                   'return Colour.rgb * (L + S * Eye / max(max(Colour.r, max(Colour.g, Colour.b)), 0.05)) * Off;', THREE, -450, 1000, P=place, Colour=colour, Off=off,
                Kind=(kind, 'RGBA'), Blue=blue, Tint=tint, Eye=eye, Bulb=spot, **{name: (made, 'RGBA') for name, made in switched.items()})


def light_kind(mi, name, own=None):
    """The longest name that ends the slot's name wins. own: exceptions of one vehicle, slot name: use, or a number
    for a display that is weaker than others."""
    ends = {slot: use for use, slots in LAMPS.items() for slot in slots}
    ends.update(own or {})
    use = next((ends[end] for end in sorted(ends, key=len, reverse=True) if name.endswith(end)), 'none')
    edit.set_material_instance_vector_parameter_value(mi, 'Lights', unreal.LinearColor(*(SHINE.get(use, (0, 0, 0, 0)) if isinstance(use, str) else (use, 0, 0, 0))))
    edit.set_material_instance_scalar_parameter_value(mi, 'BlueLight', float(use == 'blue'))
    edit.set_material_instance_vector_parameter_value(mi, 'Tint', unreal.LinearColor(*light_kind.tint, 1))
    edit.set_material_instance_vector_parameter_value(mi, 'Bulb', unreal.LinearColor(*light_kind.bulb, 0))


light_kind.tint = (1, 1, 1)      # of the vehicle that is being made
light_kind.bulb = (0, 0, 0)


def bulb(kelvin):
    """Colour of a white lamp, a little paler than calculated, as the eye sees it"""
    warm = max(0, min(1, (6500 - kelvin) / 3300))
    return 1, 1 - .28 * warm, 1 - .54 * warm


def turned(m, place, push):
    """The needle of a gauge turns about its pivot, as far as AHoamatVehicle::UpdateGauges says. Clockwise for who looks against the axis."""
    vector = unreal.MaterialExpressionVectorParameter
    zero = unreal.LinearColor(0, 0, 0, 0)
    values = parameter(m, vector, 'Gauges', zero, 1700)        # km/h, 1/min, fuel, temperature
    values.set_editor_property('use_custom_primitive_data', True)
    values.set_editor_property('primitive_data_index', 12)
    return code(m, 'float A = radians((clamp(dot(Reads, Values), Scale.x, Scale.y) - Scale.w) * Scale.z);'
                   'float3 K = normalize(Axis + float3(0, 0, 1e-6)), R = P - Pivot;'
                   'return Push + (R - K * dot(K, R)) * (cos(A) - 1) + cross(K, R) * sin(A);', THREE, -1100, -300, P=place, Push=push, Values=(values, 'RGBA'),
                Reads=(parameter(m, vector, 'Reads', zero, 1800), 'RGBA'), Scale=(parameter(m, vector, 'Scale', zero, 1900), 'RGBA'),
                Pivot=parameter(m, vector, 'Pivot', zero, 2000), Axis=parameter(m, vector, 'Axis', zero, 2100))


GAUGES = ('speed', 'rpm', 'fuel', 'temperature', 'gear')
KINDS = ('number', 'sign', 'bar', 'arc')
FIGURES = MATERIALS + '/T_VehicleDigits'


def shown(m, colour, place):
    """The colour of a digital instrument and where it is seen: figures of a number, a sign, or the part of a bar or arc up to the value"""
    vector = unreal.MaterialExpressionVectorParameter
    zero = unreal.LinearColor(0, 0, 0, 0)
    values, more = parameter(m, vector, 'Gauges', zero, 1700), parameter(m, vector, 'MoreGauges', zero, 1750)
    for i, one in enumerate((values, more)):
        one.set_editor_property('use_custom_primitive_data', True)
        one.set_editor_property('primitive_data_index', 12 + 4 * i)
    figures = node(m, unreal.MaterialExpressionTextureObjectParameter, -1500, 2300, parameter_name='Figures', texture=assets.load_asset(FIGURES),
                   sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    lit = code(m, """
float V = dot(Reads, Values) + dot(ReadsMore, More);
float Part = saturate((V - Scale.x) / max(Scale.y - Scale.x, 1e-3));
float3 K = normalize(Axis.xyz + float3(0, 0, 1e-6)), R = P - Pivot.xyz;
if (Kind > 2.5) { return degrees(atan2(dot(R, cross(K, Up.xyz)), dot(R, Up.xyz))) <= lerp(Scale.z, Scale.w, Part) ? 1 : 0; }
if (Kind > 1.5) { return dot(R, Up.xyz) <= Part * Scale.z ? 1 : 0; }
V = clamp(V, Scale.x, Scale.y);
float Tens = Scale.w, Whole = floor(V * pow(10.0, Tens) + 0.5);
float Count = Kind > 0.5 ? 1 : max(Tens + 1, floor(log10(max(Whole, 1)) + 1.0001));
float Point = Tens > 0 ? 0.5 : 0;
float X = (UV.x - 0.5) * Scale.z + (Count + Point) / 2;
if (X < 0 || X >= Count + Point) { return 0; }
float Sign, In, Before = Count - Tens;
if (Point > 0 && X >= Before && X < Before + Point) { Sign = 10; In = X - Before + 0.25; }
else
{
    if (Point > 0 && X >= Before) { X -= Point; }
    In = frac(X);
    Sign = Kind > 0.5 ? V : fmod(floor(Whole / pow(10.0, Count - 1 - floor(X)) + 0.001), 10);
}
float2 Cells = float2(Scale.z / 16, 1);
return Figures.SampleGrad(FiguresSampler, float2((Sign + In) / 16, UV.y), ddx(UV) * Cells, ddy(UV) * Cells).r;""", ONE, -1100, 1800,
               UV=node(m, unreal.MaterialExpressionTextureCoordinate, -1500, 2200), P=place, Values=(values, 'RGBA'), More=(more, 'RGBA'), Figures=figures,
               Kind=parameter(m, unreal.MaterialExpressionScalarParameter, 'Kind', 0., 2350),
               **{name: (parameter(m, vector, name, zero, 1800 + 100 * i), 'RGBA') for i, name in enumerate(('Reads', 'ReadsMore', 'Scale', 'Pivot', 'Axis', 'Up'))})
    rest = parameter(m, vector, 'Rest', zero, 2450)       # colour of the part that is not lit, alpha 0: nothing is drawn there
    mask = code(m, 'return max(Lit, Rest.a);', ONE, -700, 1800, Lit=lit, Rest=(rest, 'RGBA'))
    return code(m, 'return lerp(Colour.rgb, Rest.rgb, step(Lit, 0.5) * step(0.5, Rest.a));', THREE, -700, 1900, Colour=colour, Rest=(rest, 'RGBA'), Lit=lit), mask


def display(mi, spec, shift):
    """spec: value, kind and what vehicle_spec.gauge_faces describes; min, max; "tens" (figures after the comma), "rest" (colour of the unlit part)
    and for a bar in a slot of the model "pivot" (where it begins), "up" (its direction) and "length" """
    colour, kind = unreal.LinearColor, spec['kind']
    up = spec['up']
    size = sum(value * value for value in up) ** .5
    up = [value / size for value in up]
    third, fourth = {'number': (spec.get('cells'), spec.get('tens', 0)), 'sign': (1, 0), 'bar': (spec.get('length'), 0), 'arc': (spec.get('from'), spec.get('to'))}[kind]
    reads = [float(spec['value'] == one) for one in GAUGES] + [0.] * 3
    for name, value in dict(Reads=reads[:4], ReadsMore=reads[4:8], Scale=[spec.get('min', 0), spec['max'], third, fourth],
                            Pivot=[a + b for a, b in zip(spec.get('pivot', (0, 0, 0)), shift)] + [0], Axis=[-up[2], 0, up[0], 0], Up=[*up, 0],
                            Rest=[*spec['rest'], 1] if 'rest' in spec else [0, 0, 0, 0]).items():
        edit.set_material_instance_vector_parameter_value(mi, name, colour(*value))
    edit.set_material_instance_scalar_parameter_value(mi, 'Kind', float(KINDS.index(kind)))
    edit.update_material_instance(mi)
    assets.save_loaded_asset(mi, False)


def figures_picture(source):
    """The figures of tools/vehicles/digits.py as a texture"""
    task = unreal.AssetImportTask()
    task.filename = f'{source}/T_VehicleDigits.png'
    task.destination_path = MATERIALS
    task.automated = task.replace_existing = True
    task.save = False
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    picture = assets.load_asset(FIGURES)
    if not picture:
        raise RuntimeError('the picture of the figures was not imported')
    picture.set_editor_property('srgb', False)
    picture.set_editor_property('never_stream', True)       # small, and unreadable while only its small versions are there
    picture.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
    assets.save_loaded_asset(picture, False)


def moving_materials(source):
    parent_material('M_VehicleNeedle', False, needle=True)
    figures_picture(source)
    parent_material('M_VehicleDisplay', False, digital=True)


def gauge(mi, spec, shift):
    """spec: value, pivot and axis (cm, the axis points to the driver), per (degrees for 1), min, max, drawn (what the needle of the model shows)"""
    colour = unreal.LinearColor
    for name, value in dict(Reads=[float(spec['value'] == one) for one in GAUGES[:4]],
                            Scale=[spec.get('min', 0), spec['max'], spec['per'], spec.get('drawn', 0)],
                            Pivot=[a + b for a, b in zip(spec['pivot'], shift)] + [0], Axis=[*spec['axis'], 0]).items():
        edit.set_material_instance_vector_parameter_value(mi, name, colour(*value))
    edit.update_material_instance(mi)
    assets.save_loaded_asset(mi, False)


def parent_material(name, clear_coat, grain=False, needle=False, digital=False):
    m = fresh_material(name)
    m.set_editor_property('two_sided', True)        # thin strips may face either way, and single skins need a shadow and an inside
    m.set_editor_property('tangent_space_normal', False)
    if clear_coat:
        m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_CLEAR_COAT)
    vector, scalar = unreal.MaterialExpressionVectorParameter, unreal.MaterialExpressionScalarParameter
    colour = parameter(m, vector, 'Color', unreal.LinearColor(.5, .5, .5, 1), 0)
    rough, metal = parameter(m, scalar, 'Roughness', .5, 250), parameter(m, scalar, 'Metallic', 0., 370)
    glow, burnt = parameter(m, scalar, 'Glow', 0., 560), parameter(m, scalar, 'Burnt', 0., 680)
    dents = Dents(m)
    dents.bend(needle)
    if digital:
        m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
        colour, mask = shown(m, colour, dents.place)
        edit.connect_material_property(mask, '', unreal.MaterialProperty.MP_OPACITY_MASK)
    hurt = dents.custom('return saturate(Amount / 9);', ONE, 500)
    whole = code(m, 'return saturate(1 - 2 * Hurt) * (1 - Burnt);', ONE, -700, 900, Hurt=hurt, Burnt=burnt)
    # scratches: bare metal and dirt on the folds. Soot when burnt.
    noise = code(m, 'return frac(sin(dot(floor(P * 3), float3(12.9898, 78.233, 37.719))) * 43758.5453)'
                    ' * 0.4 + 0.6 * (0.5 + 0.5 * sin(P.x * 0.7 + 3 * sin(P.z * 0.21)) * sin(P.y * 0.53 + P.z * 0.8));',
                 ONE, -900, 700, P=dents.place)
    scratch = code(m, 'return smoothstep(1.02 - 0.75 * Hurt, 1.1 - 0.7 * Hurt, Noise) * step(0.05, Hurt);', ONE, -700, 600,
                   Hurt=hurt, Noise=noise)
    # dust of the road and the field, uneven; the place is the one in the mesh, so it turns with a wheel
    dust = code(m, 'float A = sin(P.x * 0.19 + 2.1 * sin(P.z * 0.11 + P.y * 0.07)) * sin(P.z * 0.23 + 1.7 * sin(P.x * 0.13)) * sin(P.y * 0.29 + 1.3);'
                   'float B = sin(P.x * 0.83 + 1.9 * sin(P.y * 0.61)) * sin(P.z * 0.97 + 1.4 * sin(P.x * 0.57));'
                   'float3 Q = floor(P * 2.5); float C = frac(sin(dot(Q, float3(12.9898, 78.233, 37.719))) * 43758.5453);'
                   'return saturate(Dirt * (0.4 + 1.1 * saturate(Up.z)) * saturate(0.62 + 0.14 * A + 0.16 * B + 0.4 * (C - 0.5)));', ONE, -700, 1150, P=dents.place, Dirt=parameter(m, scalar, 'Dirt', 0., 1250),
                Up=node(m, unreal.MaterialExpressionVertexNormalWS, -900, 1350))    # it settles on what faces up
    base = code(m, 'float3 C = lerp(Colour.rgb, float3(0.16, 0.155, 0.15), Scratch * 0.8); C *= 1 - 0.25 * Hurt; C = lerp(C, float3(0.105, 0.088, 0.066), Dust);'
                   'return lerp(C, lerp(float3(0.012, 0.011, 0.01), float3(0.09, 0.045, 0.025), Noise * Noise), Burnt);', THREE, -250, 0,
                Colour=colour, Scratch=scratch, Hurt=hurt, Burnt=burnt, Noise=noise, Dust=dust)
    edit.connect_material_property(base, '', unreal.MaterialProperty.MP_BASE_COLOR)
    edit.connect_material_property(
        code(m, 'return lerp(lerp(R, 0.6, 0.7 * Scratch), 0.95, max(Burnt, Dust));', ONE, -250, 250, R=rough, Scratch=scratch, Burnt=burnt, Dust=dust),
        '', unreal.MaterialProperty.MP_ROUGHNESS)
    edit.connect_material_property(
        code(m, 'return lerp(max(M, 0.6 * Scratch), 0, Burnt);', ONE, -250, 370, M=metal, Scratch=scratch, Burnt=burnt),
        '', unreal.MaterialProperty.MP_METALLIC)
    edit.connect_material_property(
        code(m, 'return Colour.rgb * Glow * Whole + Shine;', THREE, -250, 500, Colour=colour, Glow=glow, Whole=whole,
             Shine=lights(m, colour, dents.place, whole)), '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    if clear_coat:
        edit.connect_material_property(code(m, 'return Coat * (1 - max(0.8 * Scratch, Burnt));', ONE, -250, 760, Coat=parameter(m, scalar, 'Coat', 1., 760), Scratch=scratch, Burnt=burnt),
                                       '', unreal.MaterialProperty.MP_CUSTOM_DATA0)
        edit.connect_material_property(parameter(m, scalar, 'CoatRoughness', .08, 860), '',       # matt paint has a rough coat
                                       unreal.MaterialProperty.MP_CUSTOM_DATA1)
    # the mesh keeps its old normals when it is bent, so take them from the bent surface there
    smooth = node(m, unreal.MaterialExpressionVertexNormalWS, -900, 950)
    if grain:
        picture = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1500, 950, parameter_name='Grain',
                       texture=assets.load_asset('/Engine/EngineMaterials/DefaultNormal'), sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        strength = parameter(m, unreal.MaterialExpressionScalarParameter, 'GrainStrength', 1., 1200)
        smooth = node(m, unreal.MaterialExpressionTransform, -900, 950,
                      transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_TANGENT,
                      transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
        edit.connect_material_expressions(code(m, 'return normalize(float3(T.xy * S, T.z));', THREE, -1200, 950, T=picture, S=strength), '', smooth, '')
    bent = node(m, unreal.MaterialExpressionWorldPosition, -900, 1050)
    edit.connect_material_property(
        code(m, 'float3 F = normalize(cross(ddx(W), ddy(W))); F *= sign(dot(F, N));'
                'return normalize(lerp(N, F, 0.75 * saturate(Hurt * 3)));', THREE, -250, 950, N=smooth, W=bent, Hurt=hurt),
        '', unreal.MaterialProperty.MP_NORMAL)
    edit.set_material_usage(m, unreal.MaterialUsage.MATUSAGE_NANITE)
    edit.set_material_usage(m, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)       # traffic
    edit.recompile_material(m)
    assets.save_loaded_asset(m, False)
    return m


def glass_material(name='M_VehicleGlass', full_reflection=True):
    """With the usual translucent blending the opacity weakens the reflections too, and thin glass shows no sky.
    Alpha composite leaves them at full strength: the colour is multiplied by the opacity here instead."""
    m = fresh_material(name)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ALPHA_COMPOSITE if full_reflection else unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('two_sided', True)
    m.set_editor_property('translucency_lighting_mode',
                          unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    scalar = unreal.MaterialExpressionScalarParameter
    colour = parameter(m, unreal.MaterialExpressionVectorParameter, 'Color', unreal.LinearColor(.1, .1, .1, 1), 0)
    rough, opacity = parameter(m, scalar, 'Roughness', .3, 250), parameter(m, scalar, 'Opacity', .3, 370)
    burnt = parameter(m, scalar, 'Burnt', 0., 490)
    dents = Dents(m)
    # glass does not bend: a hole in the middle of the hit, cracks around it
    cracks = dents.custom("""
Amount /= 5;
float2 Q = float2(P.x * 0.13 + P.y * 0.05, P.z * 0.13 + P.y * 0.12);
float Near = 9, Second = 9;
for (int X = -1; X <= 1; X++) for (int Y = -1; Y <= 1; Y++)
{
    float2 C = floor(Q) + float2(X, Y);
    float2 R = frac(sin(float2(dot(C, float2(127.1, 311.7)), dot(C, float2(269.5, 183.3)))) * 43758.5453);
    float L = length(C + R - Q);
    if (L < Near) { Second = Near; Near = L; } else if (L < Second) { Second = L; }
}
float Crack = 1 - smoothstep(0.0, 0.09, Second - Near);
float Gone = step(1.35, Amount + 0.35 * Near);
return Gone > 0 ? -1 : Crack * smoothstep(0.04, 0.5, Amount);""", ONE, 500)
    edit.connect_material_property(
        code(m, 'return lerp(lerp(Colour.rgb, float3(0.75, 0.8, 0.8), max(Crack, 0)), 0.01, Burnt)'
                + (' * max(O, 0.85 * max(Crack, 0)) * step(0, Crack);' if full_reflection else ';'), THREE, -250, 0,
             Colour=colour, Crack=cracks, Burnt=burnt, O=opacity), '', unreal.MaterialProperty.MP_BASE_COLOR)
    edit.connect_material_property(code(m, 'return max(R, 0.6 * max(Crack, 0));', ONE, -250, 250, R=rough, Crack=cracks), '',
                                   unreal.MaterialProperty.MP_ROUGHNESS)
    # a pane is drawn from both sides, so each reflects like one surface
    edit.connect_material_property(code(m, 'return Crack < 0 ? 0 : Reflect * (1 - Burnt);', ONE, -250, 130, Crack=cracks, Burnt=burnt, Reflect=parameter(m, scalar, 'Reflect', .5, 610)), '',
                                   unreal.MaterialProperty.MP_SPECULAR)
    edit.connect_material_property(code(m, 'return Crack < 0 ? 0 : max(O, 0.85 * Crack);', ONE, -250, 370, O=opacity, Crack=cracks), '',
                                   unreal.MaterialProperty.MP_OPACITY)
    whole = code(m, 'return (1 - Burnt) * step(abs(Crack), 0.3);', ONE, -700, 900, Crack=cracks, Burnt=burnt)
    edit.connect_material_property(lights(m, colour, dents.place, whole), '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    edit.set_material_usage(m, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    edit.recompile_material(m)
    if full_reflection:
        assets.save_loaded_asset(m, False)
    return m


def puff_material():
    """Soft cloud for smoke, fire and dust. Every instance brings colour, opacity and glow."""
    m = fresh_material('M_VehiclePuff')
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('two_sided', True)
    m.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL)
    data = [node(m, unreal.MaterialExpressionPerInstanceCustomData, -900, i * 90, data_index=i, const_default_value=.5)
            for i in range(5)]
    place = node(m, unreal.MaterialExpressionTextureCoordinate, -900, 500)
    seed = node(m, unreal.MaterialExpressionPerInstanceRandom, -900, 600)
    shape = code(m, """
float2 Q = UV * 2 - 1;
float R = length(Q);
float2 S = UV * 3 + Seed * 17;
float N = 0, A = 0.5;
for (int i = 0; i < 4; i++)
{
    float2 C = floor(S), F = frac(S);
    F = F * F * (3 - 2 * F);
    float4 H = frac(sin(float4(dot(C, float2(127.1, 311.7)), dot(C + float2(1, 0), float2(127.1, 311.7)),
        dot(C + float2(0, 1), float2(127.1, 311.7)), dot(C + float2(1, 1), float2(127.1, 311.7)))) * 43758.5453);
    N += A * lerp(lerp(H.x, H.y, F.x), lerp(H.z, H.w, F.x), F.y);
    A *= 0.5; S *= 2.1;
}
return smoothstep(1, 0.15, R + (N - 0.45) * 0.9);""", ONE, -600, 500, UV=place, Seed=seed)
    colour = code(m, 'return float3(R, G, B);', THREE, -300, 0, R=data[0], G=data[1], B=data[2])
    edit.connect_material_property(colour, '', unreal.MaterialProperty.MP_BASE_COLOR)
    edit.connect_material_property(code(m, 'return C * G * S * S * 40;', THREE, -300, 200, C=colour, G=data[4], S=shape), '',
                                   unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    edit.connect_material_property(code(m, 'return A * S;', ONE, -300, 400, A=data[3], S=shape), '', unreal.MaterialProperty.MP_OPACITY)
    edit.set_material_usage(m, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    edit.recompile_material(m)
    assets.save_loaded_asset(m, False)
    return m


def beam_material():
    """Low beam: dark above the cut-off, which rises to the right, brightest just below it, weak in front of the bumper.
    A spot light passes places across its cone of 42 degrees, the first number upwards, the second to the right.
    The engine keeps the square root of the result in 8 bits. In the dark these steps were seen as terraces on the road, so a noise of one step
    is laid over them, new in every frame. It must be in screen pixels: a material that knows places in the world is not drawn into the small
    picture that the engine otherwise makes of it."""
    m = fresh_material('M_VehicleBeam')
    m.set_editor_property('material_domain', unreal.MaterialDomain.MD_LIGHT_FUNCTION)
    place = node(m, unreal.MaterialExpressionTextureCoordinate, -900, 0)
    edit.connect_material_property(code(m, """
float2 A = (UV - 0.5) * 2 * 0.9004 * 57.3;
float Cut = -0.6 + clamp(A.y * 0.27, 0, 2.5);
float Down = max(Cut - A.x, 0);
float Below = 0.93 * exp(-Down / 2.4) + 0.07 * exp(-Down / 8) * smoothstep(18, 9, Down);
float Light = lerp(Below, 0.012, smoothstep(-0.25, 0.45, A.x - Cut)) * exp(-A.y * A.y / 560);
float2 Pixel = Parameters.SvPosition.xy + 5.588238 * View.StateFrameIndexMod8;
float Noise = frac(52.9829189 * frac(dot(Pixel, float2(0.06711056, 0.00583715)))) - 0.5;
float Root = max(sqrt(Light) + Noise / 255, 0);
return Root * Root + 0 * World.x;""", ONE, -500, 0, UV=place, World=node(m, unreal.MaterialExpressionWorldPosition, -900, 200)), '',
                                   unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    edit.recompile_material(m)
    assets.save_loaded_asset(m, False)
    return m


def clear_instance(name, parent, colour, roughness, opacity, reflect=.5, own=None):
    mi = asset(f'{MATERIALS}/{name}', unreal.MaterialInstanceConstantFactoryNew(), unreal.MaterialInstanceConstant)
    edit.set_material_instance_parent(mi, parent)
    edit.set_material_instance_vector_parameter_value(mi, 'Color', unreal.LinearColor(*colour, 1))
    edit.set_material_instance_scalar_parameter_value(mi, 'Roughness', roughness)
    edit.set_material_instance_scalar_parameter_value(mi, 'Opacity', opacity)
    edit.set_material_instance_scalar_parameter_value(mi, 'Reflect', reflect)
    light_kind(mi, name, own)
    edit.update_material_instance(mi)
    assets.save_loaded_asset(mi, False)
    return mi


def instance(name, parent, colour, roughness, metallic, glow=0., own=None):
    mi = asset(f'{MATERIALS}/{name}', unreal.MaterialInstanceConstantFactoryNew(), unreal.MaterialInstanceConstant)
    edit.set_material_instance_parent(mi, parent)
    edit.set_material_instance_vector_parameter_value(mi, 'Color', unreal.LinearColor(*colour, 1))
    for key, value in (('Roughness', roughness), ('Metallic', metallic), ('Glow', glow)):
        edit.set_material_instance_scalar_parameter_value(mi, key, value)
    light_kind(mi, name, own)
    edit.update_material_instance(mi)
    assets.save_loaded_asset(mi, False)
    return mi


def grained(name, colour, roughness, metallic, picture, strength, own=None):
    """Plain colour with the normal map of the model"""
    if picture.get_editor_property('compression_settings') != unreal.TextureCompressionSettings.TC_NORMALMAP:
        raise RuntimeError(f'{picture.get_name()} was not imported as a normal map')
    mi = instance(name, assets.load_asset(MATERIALS + '/M_VehicleGrain'), colour, roughness, metallic, own=own)
    edit.set_material_instance_texture_parameter_value(mi, 'Grain', picture)
    edit.set_material_instance_scalar_parameter_value(mi, 'GrainStrength', strength)
    edit.update_material_instance(mi)
    assets.save_loaded_asset(mi, False)
    return mi


def import_files(files, folder, nanite, materials_too=False):
    pipeline = unreal.InterchangeGenericAssetsPipeline()
    pipeline.material_pipeline.set_editor_property('import_materials', materials_too)
    pipeline.material_pipeline.texture_pipeline.set_editor_property('import_textures', materials_too)
    pipeline.mesh_pipeline.set_editor_property('build_nanite', nanite)
    pipeline.mesh_pipeline.set_editor_property('collision', False)
    stack = unreal.InterchangePipelineStackOverride()
    stack.add_pipeline(pipeline)
    tasks = []
    for name in files:
        task = unreal.AssetImportTask()
        task.filename = name
        task.destination_path = folder
        task.automated = task.replace_existing = True
        task.save = False
        task.options = stack
        tasks.append(task)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    found = {}
    for path in assets.list_assets(folder):
        loaded = assets.load_asset(path)
        if isinstance(loaded, unreal.StaticMesh):
            found[loaded.get_name()] = loaded
    return found


def dress(mesh, materials, keep_others):
    """Give every slot the game material of its name."""
    for i, slot in enumerate(mesh.static_materials):
        name = str(slot.material_slot_name)
        if name in materials:
            mesh.set_material(i, materials[name])
        elif not keep_others:
            raise RuntimeError(f'{mesh.get_name()}: unknown material slot {name}')
    assets.save_loaded_asset(mesh, False)


def use_nanite(mesh):
    """Full detail for shadows and ray tracing costs much without it. Glass cannot have it, and one slot of glass
    is enough that only the coarse fallback of the whole mesh is drawn."""
    solid = all(slot.material_interface.get_blend_mode() in (unreal.BlendMode.BLEND_OPAQUE, unreal.BlendMode.BLEND_MASKED)
        for slot in mesh.static_materials)
    settings = mesh.get_editor_property('nanite_settings')
    settings.set_editor_property('enabled', solid)
    settings.set_editor_property('position_precision', vehicle_spec.NANITE_PRECISION)
    settings.set_editor_property('fallback_target', unreal.NaniteFallbackTarget.PERCENT_TRIANGLES)
    settings.set_editor_property('fallback_percent_triangles', .25)
    unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem).set_nanite_settings(mesh, settings, True)
    if not solid and not mesh.get_name().endswith('Glass'):
        log(f'{mesh.get_name()}: has glass, so no Nanite, {mesh.get_num_triangles(0)} triangles')


def check_triangles(key, mesh, expected):
    """Nothing of the file may be missing after the import: a slot that lost more than 5 % is an error."""
    shape = mesh.get_static_mesh_description(0)
    now = {}
    for i, slot in enumerate(mesh.static_materials):
        group = unreal.PolygonGroupID()
        group.set_editor_property('id_value', i)
        name = str(slot.material_slot_name)
        now[name] = now.get(name, 0) + shape.get_num_polygon_group_polygons(group)
    for name, number in expected.items():
        if now.get(name, 0) < .95 * number:
            raise RuntimeError(f'{key} {mesh.get_name()}: the slot {name} has {now.get(name, 0)} of {number} triangles')
    drawn, whole = mesh.get_num_nanite_triangles() or mesh.get_num_triangles(0), sum(expected.values())
    if drawn < .95 * whole:
        raise RuntimeError(f'{key} {mesh.get_name()}: {drawn} of {whole} triangles are drawn')
    return drawn


def pivot_of(outline, mesh, name):
    """Origin of the object in the vehicle, and where that point is in the imported mesh. The importer
    may keep the origin of an object or move its points into the vehicle's axes, so look."""
    origin, middle = outline.origin[name], outline.middle[name]
    box = mesh.get_bounding_box()
    now = [(a + b) / 2 for a, b in zip((box.min.x, box.min.y, box.min.z), (box.max.x, box.max.y, box.max.z))]
    moved = sum(abs(n - a - b) for n, a, b in zip(now, origin, middle)) < sum(abs(n - b) for n, b in zip(now, middle))
    return origin, origin if moved else (0, 0, 0)


def generated_meshes(key, v, source, folder, materials):
    """Part names with their meshes and hinges, of a model from tools/vehicles"""
    start = f'SM_{key}'
    files = {os.path.basename(path)[len(start):-4]: path.replace('\\', '/') for path in glob.glob(f'{source}/{start}*.glb')}
    files = {part: path for part, path in files.items() if part[:1].isupper()}
    see_through = [part for part in files if part.endswith('Glass')]
    found = {}
    for nanite, parts in ((False, see_through), (True, [p for p in files if p not in see_through])):
        found.update(import_files([files[part] for part in parts], folder + '/Generated', nanite))
    meshes, pivots = {}, {}
    for part in files:
        meshes[part] = found[start + part]
        dress(meshes[part], materials, False)
        use_nanite(meshes[part])
        assets.save_loaded_asset(meshes[part], False)
        pivots[part] = pivot_of(vehicle_spec.Outline(files[part]), meshes[part], (start + part).lower())
    return meshes, pivots


def external_meshes(key, v, folder, materials):
    """The same for a model made elsewhere. The names of its meshes begin like the one of the body.

    Nanite only where "nanite" is set.
    """
    path = f'{REPOSITORY}/build/vehicles/corrected/{os.path.basename(v["model"])}'.replace('\\', '/')       # by tools/vehicles/normals.py
    if not os.path.exists(path):
        path = os.path.join(REPOSITORY, v['model']).replace('\\', '/')
    if v.get('reslot'):
        path = vehicle_spec.reslot(path, v['reslot'], f'{REPOSITORY}/build/vehicles/reslot/{os.path.basename(path)}', vehicle_spec.gauge_faces(v))
    folder += '/Model'
    if assets.does_directory_exist(folder):
        assets.delete_directory(folder)
    found = import_files([path], folder, False, True)
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    corners = 0
    for mesh in found.values():
        build = editor.get_lod_build_settings(mesh, 0)
        if build.get_editor_property('recompute_normals'):
            # normals made anew give ragged reflections on large panels and turn the mirrors back
            build.set_editor_property('recompute_normals', False)
            editor.set_lod_build_settings(mesh, 0, build)
        corners += editor.get_number_verts(mesh, 0)
    log(f'{key}: {corners} corners, normals of the file {not any(editor.get_lod_build_settings(m, 0).get_editor_property("recompute_normals") for m in found.values())}')
    outline = vehicle_spec.Outline(path)
    # plain colours of the file get a game material, so that they can bend and burn too
    materials = dict(materials)
    first = next(iter(v.get('skins', {}).values()), {}).get('colours', {})
    for slot, (colour, roughness, metallic, coat) in outline.colours.items():
        colour = first.get(slot, colour)
        if slot not in materials:
            parent = f'{MATERIALS}/' + ('M_VehiclePaint' if coat else 'M_Vehicle')
            materials[slot] = instance(f'MI_{key}{slot}', assets.load_asset(parent), colour, roughness, metallic, own=v.get('lamps'))
    pictures = [p for p in (assets.load_asset(path) for path in assets.list_assets(folder)) if isinstance(p, unreal.Texture2D)] if outline.grain else []
    for slot, (colour, roughness, metallic, image, strength) in outline.grain.items():
        picture = next((p for p in pictures if image and image.lower() in p.get_name().lower()), None)
        if not picture:
            raise RuntimeError(f'{key}: the normal map {image} of {slot} was not imported, found {[p.get_name() for p in pictures]}')
        colour, roughness, metallic = v.get('materials', {}).get(slot, (first.get(slot, colour), roughness, metallic))[:3]
        materials[slot] = grained(f'MI_{key}{slot}', colour, roughness, metallic, picture, strength, v.get('lamps'))
    for slot, spec in v.get('gauges', {}).items():
        colour, roughness, metallic, *glow = v.get('materials', {}).get(slot) or outline.colours[slot][:3]
        parent = assets.load_asset(f'{MATERIALS}/' + ('M_VehicleDisplay' if 'kind' in spec else 'M_VehicleNeedle'))
        materials[slot] = instance(f'MI_{key}{slot}', parent, colour, roughness, metallic, *glow, own=v.get('lamps'))
    meshes, pivots, drawn = {}, {}, 0
    expected = vehicle_spec.slot_triangles(path)
    start = vehicle_spec.name_start(found)
    for name, mesh in found.items():
        if not name.startswith(start):
            raise RuntimeError(f'{v["model"]}: the mesh {name} does not begin with {start}, so nobody knows what it is')
        dress(mesh, materials, True)
        if v.get('nanite'):
            use_nanite(mesh)
        drawn += check_triangles(key, mesh, expected[name.lower()])
        assets.save_loaded_asset(mesh, False)
        meshes[name[len(start):]] = mesh
        pivots[name[len(start):]] = pivot_of(outline, mesh, name.lower())
    for slot, spec in v.get('gauges', {}).items():
        # the pivot is given in the vehicle, the material works in the mesh
        origin, inside = pivots[spec['mesh']] if 'mesh' in spec else ((0, 0, 0), (0, 0, 0))
        (display if 'kind' in spec else gauge)(materials[slot], spec, [i - o for o, i in zip(origin, inside)])
    log(f'{key}: {drawn} triangles drawn, {sum(sum(s.values()) for s in expected.values())} in the file')
    # materials of the file that a game material replaced stay unsaved, so they never reach the disk
    used = {slot.material_interface.get_path_name().split('.')[0] for mesh in meshes.values() for slot in mesh.static_materials
            if slot.material_interface}
    for path in assets.list_assets(folder):
        if not isinstance(assets.load_asset(path), unreal.MaterialInterface) or path.split('.')[0] in used:
            assets.save_asset(path, True)
    return meshes, pivots


def put(target, values):
    """Set properties by their C++ names. Tuples are vectors."""
    for name, value in values.items():
        if isinstance(value, tuple):
            value = (unreal.Vector2D if len(value) == 2 else unreal.Vector)(*value)
        elif isinstance(value, list) and value and isinstance(value[0], tuple):
            value = [unreal.Vector2D(*p) for p in value]
        target.set_editor_property(name, value)
    return target


def write_numbers(data, key, v):
    """Everything of the data asset except meshes. Also used by the test to try values."""
    values = vehicle_spec.properties(key, v)
    values['Axles'] = [put(unreal.HoamatAxle(), axle) for axle in values['Axles']]
    values['Seats'] = [put(unreal.HoamatSeat(), seat) for seat in values['Seats']]
    values['Gearbox'] = getattr(unreal.HoamatGearbox, values['Gearbox'].upper())
    put(data, dict(values, DisplayName=unreal.Text(v['name']), Key=key))


def dust(key, v):
    """How dusty the slots of this vehicle are, 0 to 1. Only for slots with an own material, after the model has made its own."""
    for slot, amount in v.get('dirt', {}).items():
        own = assets.load_asset(f'{MATERIALS}/MI_{key}{slot}')
        if not own:
            raise RuntimeError(f'{key}: dust on {slot}, but this slot has no material of its own')
        edit.set_material_instance_scalar_parameter_value(own, 'Dirt', amount)
        edit.update_material_instance(own)
        assets.save_loaded_asset(own, False)


def vehicle(key, v, source, materials):
    folder = f'{ROOT}/{key}'
    light_kind.tint = bulb(v.get('headlamps', {}).get('kelvin', 4300))
    light_kind.bulb = v.get('bulb', (0, 0, 0))
    factory = unreal.DataAssetFactory()
    factory.set_editor_property('data_asset_class', unreal.HoamatVehicleData)
    data = asset(f'{folder}/DA_{key}', factory, unreal.HoamatVehicleData)
    # colours are numbers too, so they are written without a new model as well
    skins = v.get('skins', {})
    first = next(iter(skins.values()), {}).get('colours', {})
    paint = instance(f'MI_{key}Paint', assets.load_asset(MATERIALS + '/M_VehiclePaint'), first.get('Paint', v['paint']), .3, v['paintMetallic'])
    coat, matt = v.get('paintCoat', (1., .08))       # how much clear coat and its roughness
    edit.set_material_instance_scalar_parameter_value(paint, 'Coat', coat)
    edit.set_material_instance_scalar_parameter_value(paint, 'CoatRoughness', matt)
    edit.update_material_instance(paint)
    assets.save_loaded_asset(paint, False)
    materials = dict(materials, Paint=paint)
    # own colours of this vehicle for shared slots: colour, roughness, metallic
    own = {slot: SURFACES[slot] for slot in {'LampClear', *v.get('lamps', {})} if slot in SURFACES}       # not the shared one
    for slot, values in {**own, **v.get('materials', {})}.items():
        name = f'{MATERIALS}/MI_{key}{slot}'
        now = assets.load_asset(name).get_editor_property('parent') if not source and assets.does_asset_exist(name) else None
        parent = now if now and now.get_name() in ('M_VehicleGrain', 'M_VehicleNeedle', 'M_VehicleDisplay') else assets.load_asset(MATERIALS + '/M_Vehicle')        # keep the normal map
        materials[slot] = instance(f'MI_{key}{slot}', parent, *values, own=v.get('lamps'))
    # the same for see-through slots: colour, roughness, opacity, how much it mirrors (0.5 = plain glass)
    for slot, values in {'Lens': CLEAR['Lens'], **v.get('clear', {})}.items():
        materials[slot] = clear_instance(f'MI_{key}{slot}', assets.load_asset(MATERIALS + '/M_VehicleGlass'), *values, own=v.get('lamps'))
    if not source:
        dust(key, v)
    if source:
        # meshes of the other kind from an earlier import are not used any more
        stale = folder + ('/Generated' if v.get('model') else '/Model')
        if assets.does_directory_exist(stale):
            assets.delete_directory(stale)
        if v.get('model'):
            meshes, pivots = external_meshes(key, v, folder, materials)
        else:
            meshes, pivots = generated_meshes(key, v, source, folder, materials)
        dust(key, v)
        fixed, own = vehicle_spec.sort_parts(v, meshes)
        described = vehicle_spec.described_parts(v, REPOSITORY)
        parts = []
        extras = vehicle_spec.extras(v, own)
        own = [name for name in own if name not in extras]
        for name in own:
            box = meshes[name].get_bounding_box()
            pivot, mesh_pivot = pivots[name]
            middle = [(a + b) / 2 - c for a, b, c in zip((box.min.x, box.min.y, box.min.z), (box.max.x, box.max.y, box.max.z), mesh_pivot)]
            look, known = vehicle_spec.part(v, name, pivot, middle, described.get(name, {}))
            parts.append(put(unreal.HoamatPartLook(), dict(
                look, Mesh=meshes[name], GlassMesh=meshes.get(name + 'Glass'), BadgesMesh=meshes.get(name + 'Badges'),
                ExtraMeshes=[meshes[extra] for extra, whole in extras.items() if whole == name],
                MeshPivot=tuple(mesh_pivot))))
            log(f'{key} part {vehicle_spec.sentence(look)}')
            if not known:
                unreal.log_warning(f'HOAMAT {key}: nothing is known about the part {name}, so it is fixed and only breaks off. Describe it under "parts".')
        for name in set(described) - set(own):
            unreal.log_warning(f'HOAMAT {key}: the part {name} is described, but the model has no such mesh')
        looks = dict(BodyMesh=fixed['Body'], GlassMesh=fixed['Glass'], InteriorMesh=fixed['Interior'],
                     BadgesMesh=fixed['Badges'], SteerMesh=fixed['Steer'], Parts=parts,
                     PuffMaterial=assets.load_asset(MATERIALS + '/M_VehiclePuff'),
                     BeamMaterial=assets.load_asset(MATERIALS + '/M_VehicleBeam'),
                     WheelMeshes=[fixed[name] for name in vehicle_spec.wheel_parts(v)])
        if fixed['Steer']:
            # the turning point is named in the file or in vehicles.json
            origin, inside = pivots['Steer']
            steer = tuple(v['steer']['pivot'])
            looks['SteerMeshPivot'] = tuple(s - o + i for s, o, i in zip(steer, origin, inside))
        looks['Skins'] = [put(unreal.HoamatVehicleSkin(), dict(
            Name=name, Colours={slot: unreal.LinearColor(*colour, 1) for slot, colour in skin.get('colours', {}).items()},
            HiddenMeshes=[mesh for part, mesh in meshes.items() if vehicle_spec.skin_hides(skin, part)]))
            for name, skin in skins.items()]
        put(data, looks)
    write_numbers(data, key, v)
    assets.save_loaded_asset(data, False)
    # wheel classes of the engine's vehicle component, not used any more
    for end in ('Front', 'Rear'):
        old = f'{folder}/BP_{key}Wheel{end}'
        if assets.does_asset_exist(old):
            assets.delete_asset(old)
    log(f'vehicle {key} done')
    return data


def surfaces():
    factory = unreal.DataAssetFactory()
    factory.set_editor_property('data_asset_class', unreal.HoamatSurfaceTable)
    table = asset(ROOT + '/DA_Surfaces', factory, unreal.HoamatSurfaceTable)
    rows = []
    for name, values in json.load(open(SURFACE_CONFIG, encoding='utf-8')).items():
        rows.append(put(unreal.HoamatSurfaceRow(), dict(
            Surface=getattr(unreal.HoamatSurface, name.upper()), Dry=values['dry'], Wet=values['wet'], Slide=values['slide'],
            Slip=values.get('slip', 1), Rolling=values.get('rolling', 0), bLoose=values.get('loose', False),
            Materials=values['materials'])))
    table.set_editor_property('Rows', rows)
    assets.save_loaded_asset(table, False)


def run(source):
    config = json.load(open(CONFIG, encoding='utf-8'))
    surfaces()
    only = [key for key in os.environ.get('HOAMAT_ONLY', '').split(',') if key]
    materials = {}
    if source and only and not os.environ.get('HOAMAT_MATERIALS') and assets.does_asset_exist(MATERIALS + '/M_VehicleGrain'):
        materials = {name: assets.load_asset(f'{MATERIALS}/MI_Vehicle{name}') for name in (*SURFACES, *CLEAR)}
        if not assets.does_asset_exist(MATERIALS + '/M_VehicleDisplay'):
            moving_materials(source)
    elif source:
        if unreal.find_object(None, ROOT + '/DA_VehicleCatalog.DA_VehicleCatalog'):
            raise RuntimeError('The shared materials cannot be made again while the list of vehicles is loaded, the editor would crash. '
                               'Use tools/import-vehicles.ps1 with -Materials, it puts the list aside before the start.')
        parent = parent_material('M_Vehicle', False)
        parent_material('M_VehiclePaint', True)
        parent_material('M_VehicleGrain', False, True)
        moving_materials(source)
        materials = {name: instance('MI_Vehicle' + name, parent, *values) for name, values in SURFACES.items()}
        glass = glass_material()
        materials.update({name: clear_instance('MI_Vehicle' + name, glass, *values) for name, values in CLEAR.items()})
        puff_material()
        beam_material()
    datas = []
    for key, v in config.items():
        known = assets.does_asset_exist(f'{ROOT}/{key}/DA_{key}')
        if (not only or key in only) and (source or known):
            datas.append(vehicle(key, v, source, materials))
        elif known:
            datas.append(assets.load_asset(f'{ROOT}/{key}/DA_{key}'))
    factory = unreal.DataAssetFactory()
    factory.set_editor_property('data_asset_class', unreal.HoamatVehicleCatalog)
    catalog = asset(ROOT + '/DA_VehicleCatalog', factory, unreal.HoamatVehicleCatalog)
    catalog.set_editor_property('vehicles', datas)
    catalog.set_editor_property('surfaces', unreal.load_asset(ROOT + '/DA_Surfaces'))
    assets.save_loaded_asset(catalog, False)


class Job:
    """Waits for the editor to be ready, imports, and quits."""

    def __init__(self, source):
        self.source, self.frame = source, 0
        self.handle = unreal.register_slate_post_tick_callback(self.tick)

    def tick(self, _):
        self.frame += 1
        if self.frame != 5:
            if self.frame > 60:
                unreal.unregister_slate_post_tick_callback(self.handle)
                unreal.SystemLibrary.quit_editor()
            return
        try:
            run(self.source)
            log('done')
        except Exception as error:
            unreal.log_error(f'HOAMAT failed: {error}')


if __name__ == '__main__':
    job = Job('' if os.environ.get('HOAMAT_DATA_ONLY') else os.environ['HOAMAT_VEHICLES'])
