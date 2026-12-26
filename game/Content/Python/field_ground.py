"""The ground of vineyards and orchards: open soil under the rows, grass lanes, wheel tracks.

HoamatFields paints the ground classes around the viewer into RT_FieldGround and tells the materials where that is
(MPC_HoamatFields: FieldsWindow = x and y of the viewer in cm, radius in cm, 1 = on). A terrain material gets them with

    import field_ground
    field_ground.make()              # once: the assets in /Game/Hoamat/Fields
    field_ground.add(material)       # after the material is built, before sky_surface.add and recompile_material

Calling add twice does nothing the second time. As long as FieldsWindow is off, the material looks exactly as before.
"""
import unreal

FOLDER = '/Game/Hoamat/Fields'
edit = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
Prop = unreal.MaterialProperty
F1, F3 = unreal.CustomMaterialOutputType.CMOT_FLOAT1, unreal.CustomMaterialOutputType.CMOT_FLOAT3

NOISE = """
struct FFieldNoise
{
    // whole numbers up to 1024: with the coordinates of the map themselves the digits run out and the ground gets a grid
    float Hash(float2 p) { p -= 1024 * floor(p / 1024); p = frac(p * float2(0.1031, 0.1030)); p += dot(p, p.yx + 33.33); return frac((p.x + p.y) * p.x); }
    float At(float2 p)
    {
        float2 c = floor(p), f = frac(p);
        f = f * f * (3 - 2 * f);
        return lerp(lerp(Hash(c), Hash(c + float2(1, 0)), f.x), lerp(Hash(c + float2(0, 1)), Hash(c + float2(1, 1)), f.x), f.y);
    }
};
FFieldNoise N;
"""

GROUND = NOISE + """
Roughness = OldRoughness;
Normal = OldNormal;
float fade = Window.w * (1 - smoothstep(0.72, 1.0, length(Place.xy - Window.xy) / max(Window.z, 1)));
if (fade <= 0) return OldColour;
float2 p = Place.xy * 0.01;
// the picture has 0.5 m for each point: ragged edges hide its steps
float2 ragged = (float2(N.At(p * 3.1), N.At(p * 3.1 + 71.0)) - 0.5) * 0.45;
float3 w = Texture2DSampleLevel(Picture, PictureSampler, (p + ragged) / 1024.0, 0).rgb * fade;
float all = saturate(w.r + w.g + w.b);
if (all <= 0.004) return OldColour;
float fine = N.At(p * 23.0), mid = N.At(p * 4.7), wide = N.At(p * 0.21);
float winter = saturate(1 - abs(Season) * 1.4) + saturate((Season - 2.7) * 2.0) * 0.4;
float3 soil = lerp(float3(0.125, 0.092, 0.062), float3(0.205, 0.160, 0.112), fine * 0.6 + mid * 0.4);
soil = lerp(soil, float3(0.085, 0.105, 0.035), smoothstep(0.62, 0.85, mid) * 0.6 * (1 - winter));
float3 grass = lerp(float3(0.052, 0.090, 0.022), float3(0.115, 0.135, 0.044), saturate(wide * 0.6 + mid * 0.4)) * (0.72 + 0.56 * fine);
grass = lerp(grass, float3(0.165, 0.140, 0.075) * (0.75 + 0.5 * fine), winter * 0.65);
float3 field = lerp(soil, grass, smoothstep(0.35, 0.7, wide * 0.5 + mid * 0.5));
float3 ground = (soil * w.r + grass * w.g + field * w.b) / max(w.r + w.g + w.b, 0.001);
float e = 0.06;
float2 bump = float2(N.At((p + float2(e, 0)) * 11.0) - N.At((p - float2(e, 0)) * 11.0), N.At((p + float2(0, e)) * 11.0) - N.At((p - float2(0, e)) * 11.0));
Roughness = lerp(OldRoughness, 0.95, all);
Normal = normalize(OldNormal + float3(-bump * 0.35 * all * (0.4 + 0.6 * w.r), 0));
return lerp(OldColour, ground, all);
"""

# every field has its own tone: a little in summer, much in autumn, when one is still green and the next one red
TONE = """
struct FFieldTone
{
    float3 Of(float field, float late, float apples)
    {
        if (field < 0.002) return float3(1, 1, 1);
        float h = frac(field * 7.13 + 0.31);
        float3 autumn = lerp(float3(0.58, 0.80, 0.55), lerp(float3(0.98, 0.60, 0.45), float3(0.90, 0.74, 0.50), apples), smoothstep(0.15, 0.95, h));
        return lerp(float3(1, 1, 1), autumn, late) * (0.80 + 0.30 * field) * lerp(float3(0.94, 1, 1.02), float3(1.08, 1, 0.9), h);
    }
};
FFieldTone T;
"""

# far cards of the plants (vertex colour: height in the plant, number, field, 1 for rows). Without the dark foot of the rows
# a field becomes one flat bright area as soon as the lanes are too narrow to see.
CARDS = TONE + """
float b = saturate((Season - 2.12) / 0.3), c = saturate((Season - 2.6) / 0.3);
float4 k = lerp(lerp(A * TA, B * TB, b), C * TC, c);
float up = saturate((normalize(Eye).z - 0.35) * 5.0);
float cut = CutFar > 0.0 ? lerp(Cut, CutFar, saturate((distance(Place, Camera) - 600.0) / 2400.0)) : Cut;
Mask = (Season >= From && Season <= To ? 1.0 : 0.0) * lerp(1.0, up, Top) * (k.a > cut ? 1.0 : 0.0);
float high = Colour.r, row = Colour.a;
float shade = lerp(lerp(0.55, 1.05, high), lerp(0.22, 1.06, smoothstep(0.05, 0.95, high)), row);
float3 near = lerp(float3(0.84, 1.0, 0.80), float3(1, 1, 1), max(saturate((Season - 2.3) * 3.0), 1 - row));   // the texture of the cards is more yellow than the leaves
return k.rgb * near * shade * (0.88 + 0.24 * Colour.g) * T.Of(Colour.b, saturate((Season - 2.45) * 2.4), 0);
"""

STRIPS = NOISE + TONE + """
// red: 0 vines, 0.5 pergola, 1 apples; green: another number for each row; blue: the field
float row = Colour.g, apples = Colour.r;
float2 p = Place.xy * 0.01;
float light = (0.72 + 0.56 * N.At(p * 0.9 + Place.z * 0.013)) * lerp(0.35, 1.0, Up);
float3 summer = lerp(float3(0.060, 0.105, 0.022), float3(0.045, 0.085, 0.024), apples) * (0.88 + 0.24 * row);
float3 autumn = lerp(float3(0.310, 0.190, 0.030), float3(0.200, 0.160, 0.035), apples) * (0.80 + 0.40 * row);
float3 bare = float3(0.105, 0.085, 0.065);
float3 spring = lerp(float3(0.100, 0.140, 0.035), float3(0.300, 0.290, 0.250), apples);
float3 c = lerp(bare, spring, saturate(Season * 1.6));
c = lerp(c, summer, saturate((Season - 1.1) * 2.0));
float late = saturate((Season - 2.45) * 2.4);
return lerp(c, autumn, late) * light * T.Of(Colour.b, late, apples);
"""


def log(text):
    unreal.log('HOAMAT ' + text)


def node(owner, kind, x, y, function=False, **values):
    maker = edit.create_material_expression_in_function if function else edit.create_material_expression
    n = maker(owner, kind, x, y)
    for key, value in values.items():
        n.set_editor_property(key, value)
    return n


def wire(source, target, pin, output=''):
    if not edit.connect_material_expressions(source, output, target, pin):
        raise RuntimeError(f'no connection {source.get_name()}.{output} to {target.get_name()}.{pin}')


def custom(owner, code, inputs, extras, x, y, function=False):
    pins, outs = [], []
    for name in inputs:
        pin = unreal.CustomInput()
        pin.set_editor_property('input_name', name)
        pins.append(pin)
    for name, kind in extras:
        out = unreal.CustomOutput()
        out.set_editor_property('output_name', name)
        out.set_editor_property('output_type', kind)
        outs.append(out)
    n = node(owner, unreal.MaterialExpressionCustom, x, y, function, code=code, inputs=pins, additional_outputs=outs, output_type=F3)
    for name, source in inputs.items():
        source, output = source if isinstance(source, tuple) else (source, '')
        wire(source, n, name, output)
    return n


def new(name, kind, factory):
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, FOLDER, kind, factory)


def make():
    """The assets; the ones that are there stay the same assets, so that nothing that uses them breaks."""
    path = f'{FOLDER}/MPC_HoamatFields'
    if assets.does_asset_exist(path):
        values = assets.load_asset(path)
    else:
        values = new('MPC_HoamatFields', unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
        window, season = unreal.CollectionVectorParameter(), unreal.CollectionScalarParameter()
        window.set_editor_property('parameter_name', 'FieldsWindow')
        window.set_editor_property('default_value', unreal.LinearColor(0, 0, 1, 0))
        season.set_editor_property('parameter_name', 'Season')
        season.set_editor_property('default_value', 2.)
        values.set_editor_property('vector_parameters', [window])
        values.set_editor_property('scalar_parameters', [season])
        assets.save_loaded_asset(values, False)
        log('made MPC_HoamatFields')
    path = f'{FOLDER}/RT_FieldGround'
    picture = assets.load_asset(path) if assets.does_asset_exist(path) else new('RT_FieldGround', unreal.TextureRenderTarget2D, unreal.TextureRenderTargetFactoryNew())
    wrap = unreal.TextureAddress.TA_WRAP
    for key, value in (('render_target_format', unreal.TextureRenderTargetFormat.RTF_RGBA8), ('size_x', 2048), ('size_y', 2048), ('address_x', wrap), ('address_y', wrap),
                       ('clear_color', unreal.LinearColor(0, 0, 0, 1)), ('target_gamma', 1.), ('auto_generate_mips', False)):
        picture.set_editor_property(key, value)
    assets.save_loaded_asset(picture, False)
    log('made RT_FieldGround')

    path = f'{FOLDER}/MF_FieldGround'
    f = assets.load_asset(path) if assets.does_asset_exist(path) else new('MF_FieldGround', unreal.MaterialFunction, unreal.MaterialFunctionFactoryNew())
    edit.delete_all_material_expressions_in_function(f)
    old = {}
    kinds = unreal.FunctionInputType
    for i, (name, kind) in enumerate((('BaseColor', kinds.FUNCTION_INPUT_VECTOR3), ('Roughness', kinds.FUNCTION_INPUT_SCALAR), ('Normal', kinds.FUNCTION_INPUT_VECTOR3))):
        old[name] = node(f, unreal.MaterialExpressionFunctionInput, -900, i * 120, True, input_name=name, input_type=kind, sort_priority=i)
    inputs = dict(OldColour=old['BaseColor'], OldRoughness=old['Roughness'], OldNormal=old['Normal'],
                  Place=node(f, unreal.MaterialExpressionWorldPosition, -900, 400, True),
                  Window=node(f, unreal.MaterialExpressionCollectionParameter, -900, 500, True, collection=values, parameter_name='FieldsWindow'),
                  Season=node(f, unreal.MaterialExpressionCollectionParameter, -900, 600, True, collection=values, parameter_name='Season'),
                  Picture=node(f, unreal.MaterialExpressionTextureObject, -900, 700, True, texture=picture, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR))
    main = custom(f, GROUND, inputs, (('Roughness', F1), ('Normal', F3)), -400, 200, True)
    for i, (name, output) in enumerate((('BaseColor', 'return'), ('Roughness', 'Roughness'), ('Normal', 'Normal'))):
        wire(main, node(f, unreal.MaterialExpressionFunctionOutput, 0, i * 120, True, output_name=name, sort_priority=i), '', output)
    edit.update_material_function(f)
    assets.save_loaded_asset(f, False)
    log('made MF_FieldGround')

    path = f'{FOLDER}/M_FieldCards'
    m = assets.load_asset(path) if assets.does_asset_exist(path) else new('M_FieldCards', unreal.Material, unreal.MaterialFactoryNew())
    edit.delete_all_material_expressions(m)
    for key, value in (('two_sided', True), ('blend_mode', unreal.BlendMode.BLEND_MASKED), ('shading_model', unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE), ('tangent_space_normal', False)):
        m.set_editor_property(key, value)
    white = assets.load_asset('/Engine/EngineResources/WhiteSquareTexture')
    pins = dict(Colour=(node(m, unreal.MaterialExpressionVertexColor, -900, -200), None), Place=(node(m, unreal.MaterialExpressionWorldPosition, -900, -100), ''),
                Eye=(node(m, unreal.MaterialExpressionCameraVectorWS, -900, 0), ''), Camera=(node(m, unreal.MaterialExpressionCameraPositionWS, -900, 100), ''),
                Season=(node(m, unreal.MaterialExpressionCollectionParameter, -900, 200, collection=values, parameter_name='Season'), ''))
    colour4 = node(m, unreal.MaterialExpressionAppendVector, -700, -200)
    wire(pins['Colour'][0], colour4, 'A', '')
    wire(pins['Colour'][0], colour4, 'B', 'A')
    pins['Colour'] = (colour4, '')
    for i, k in enumerate('ABC'):
        pins[k] = (node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1300, i * 250, parameter_name='Tex' + k, texture=white), 'RGBA')
        pins['T' + k] = (node(m, unreal.MaterialExpressionVectorParameter, -1100, i * 250, parameter_name='Tint' + k, default_value=unreal.LinearColor(1, 1, 1, 1)), 'RGBA')
    for i, (name, value) in enumerate((('From', -1.), ('To', 9.), ('Top', 0.), ('Cut', .35), ('CutFar', -1.))):
        pins[name] = (node(m, unreal.MaterialExpressionScalarParameter, -900, 300 + i * 80, parameter_name=name, default_value=value), '')
    colour = custom(m, CARDS, pins, (('Mask', F1),), -400, 0)
    edit.connect_material_property(colour, 'return', Prop.MP_BASE_COLOR)
    edit.connect_material_property(colour, 'Mask', Prop.MP_OPACITY_MASK)
    glow, through = node(m, unreal.MaterialExpressionVectorParameter, -400, 300, parameter_name='Through', default_value=unreal.LinearColor(.34, .42, .16, 1)), node(m, unreal.MaterialExpressionMultiply, -200, 300)
    wire(colour, through, 'A', 'return')
    wire(glow, through, 'B')
    edit.connect_material_property(through, '', Prop.MP_SUBSURFACE_COLOR)
    edit.connect_material_property(node(m, unreal.MaterialExpressionVertexNormalWS, -400, 450), '', Prop.MP_NORMAL)
    for value, prop, y in ((.85, Prop.MP_ROUGHNESS, 550), (.15, Prop.MP_SPECULAR, 600)):
        edit.connect_material_property(node(m, unreal.MaterialExpressionConstant, -400, y, r=value), '', prop)
    edit.recompile_material(m)
    assets.save_loaded_asset(m, False)
    log('made M_FieldCards')

    path = f'{FOLDER}/M_FieldStrips'
    m = assets.load_asset(path) if assets.does_asset_exist(path) else new('M_FieldStrips', unreal.Material, unreal.MaterialFactoryNew())
    edit.delete_all_material_expressions(m)
    m.set_editor_property('two_sided', True)
    up = node(m, unreal.MaterialExpressionComponentMask, -700, 300, r=False, g=True, b=False, a=False)
    wire(node(m, unreal.MaterialExpressionTextureCoordinate, -900, 300), up, '')
    colour = custom(m, STRIPS, dict(Colour=node(m, unreal.MaterialExpressionVertexColor, -900, 0), Place=node(m, unreal.MaterialExpressionWorldPosition, -900, 150), Up=up,
                                    Season=node(m, unreal.MaterialExpressionCollectionParameter, -900, 450, collection=values, parameter_name='Season')), (), -400, 0)
    edit.connect_material_property(colour, '', Prop.MP_BASE_COLOR)
    for value, prop, y in ((.85, Prop.MP_ROUGHNESS, 200), (.2, Prop.MP_SPECULAR, 300)):
        edit.connect_material_property(node(m, unreal.MaterialExpressionConstant, -400, y, r=value), '', prop)
    edit.recompile_material(m)
    assets.save_loaded_asset(m, False)
    log('made M_FieldStrips')


def has(material, n, seen):
    """The function is somewhere before this node"""
    if not n or n.get_name() in seen:
        return False
    seen.add(n.get_name())
    if isinstance(n, unreal.MaterialExpressionMaterialFunctionCall):
        function = n.get_editor_property('material_function')
        if function and function.get_name() == 'MF_FieldGround':
            return True
    return any(has(material, i, seen) for i in edit.get_inputs_for_material_expression(material, n))


def add(material):
    """Puts the ground of the fields between the nodes of a terrain material and its result. True if it was not there yet."""
    function = unreal.load_asset(f'{FOLDER}/MF_FieldGround')
    if not function:
        raise RuntimeError('MF_FieldGround is missing. Run field_ground.make() first.')
    if has(material, edit.get_material_property_input_node(material, Prop.MP_BASE_COLOR), set()):
        log(f'{material.get_name()} has the ground of the fields already')
        return False
    if material.get_editor_property('tangent_space_normal'):
        raise RuntimeError(f'{material.get_name()}: normals have to be in world space')
    call = node(material, unreal.MaterialExpressionMaterialFunctionCall, 100, 0, material_function=function)
    for name, prop in (('BaseColor', Prop.MP_BASE_COLOR), ('Roughness', Prop.MP_ROUGHNESS), ('Normal', Prop.MP_NORMAL)):
        source = edit.get_material_property_input_node(material, prop)
        if not source:
            raise RuntimeError(f'{material.get_name()} has no {name}. If it had the ground of the fields before, take the file from before that: a new function loses its connections.')
        wire(source, call, name, edit.get_material_property_input_node_output_name(material, prop))
    for name, prop in (('BaseColor', Prop.MP_BASE_COLOR), ('Roughness', Prop.MP_ROUGHNESS), ('Normal', Prop.MP_NORMAL)):
        if not edit.connect_material_property(call, name, prop):
            raise RuntimeError(f'{material.get_name()}: no connection to {name}')
    log(f'{material.get_name()} has the ground of the fields')
    return True


def terrain(folder='/Game/Hoamat/Materials'):
    """Both terrain materials, for a start by hand: they are changed, compiled and saved"""
    make()
    for name in ('M_Terrain', 'M_TerrainHole'):
        material = assets.load_asset(f'{folder}/{name}')
        if material and add(material):
            edit.recompile_material(material)
            assets.save_loaded_asset(material, False)


if __name__ == '__main__':
    terrain()
    log('fields done')
