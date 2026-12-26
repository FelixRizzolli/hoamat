"""The skin, eyes, make-up and tattoo part of the character bake, called by bake_character.py.

prepare() runs while the character can still be sculpted: it makes the face textures of every face
and tone. finish() runs after the runtime meshes exist: it writes DA_Skin with the materials, the
textures to draw with and the skin surfaces to place tattoos on. The values are in bake_skin.json,
the own pictures come from tools/make_skin_art.py.
"""

import json
from pathlib import Path

import unreal

GAME = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
SETTINGS_FILE = GAME / 'Content/Python/bake_skin.json'
ART = GAME.parent / 'build/character/skin_art'
PLUGIN = '/MetaHumanCharacter'


def log(*parts):
    unreal.log('CHARACTER ' + ' '.join(str(p) for p in parts))


def commit(subsystem, character, person, u, face):
    settings = character.get_editor_property('skin_settings')
    skin = settings.skin
    skin.u = u
    skin.v = 0.5
    skin.face_texture_index = face
    skin.body_texture_index = person['bodyTexture']
    skin.show_top_underwear = person['topUnderwear']
    settings.skin = skin
    subsystem.commit_skin_settings(character, settings)


def prepare(subsystem, character, person, folder):
    values = json.loads(SETTINGS_FILE.read_text())
    faces = values['faces'][person['name']]
    textures = f'{folder}/Skin'
    baker = unreal.HoamatSkinBaker
    unreal.HoamatCharacterBaker.show_skin(character)
    tones = []
    for u in values['tones']:
        commit(subsystem, character, person, u, faces[0])
        tones.append(baker.read_tone(character, u, u))
    variants = []
    for face in faces:
        variant = unreal.HoamatFaceVariant()
        commit(subsystem, character, person, values['tones'][3], face)
        variant.set_editor_property('maps', baker.save_face_maps(character, textures, False))
        colours = []
        for u in values['tones']:
            commit(subsystem, character, person, u, face)
            colours.append(list(baker.save_face_maps(character, textures, True).values())[0])
        variant.set_editor_property('colours', colours)
        variant.set_editor_property('relief', values['faceRelief'].get(str(face), 1.0))
        variants.append(variant)
        log(person['name'], 'face texture', face, 'done')
    # the first face is the one the head shape is read with
    commit(subsystem, character, person, values['tones'][values['defaultTone']], faces[0])
    materials = unreal.HoamatCharacterBaker.save_skin(character, textures, 'skin')
    return {'values': values, 'tones': tones, 'faces': variants, 'materials': materials}


# ---------------------------------------------------------------- the materials that draw the own textures

def custom(library, material, code, inputs):
    """A node with this code; inputs are (name, kind, default) with kind texture, scalar, vector or uv"""
    node = library.create_material_expression(material, unreal.MaterialExpressionCustom, -300, 0)
    pins = []
    for name, _, _ in inputs:
        pin = unreal.CustomInput()
        pin.set_editor_property('input_name', name)
        pins.append(pin)
    node.set_editor_property('inputs', pins)
    node.set_editor_property('code', code)
    node.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT4)
    for row, (name, kind, default) in enumerate(inputs):
        classes = {'texture': unreal.MaterialExpressionTextureObjectParameter, 'scalar': unreal.MaterialExpressionScalarParameter,
                   'vector': unreal.MaterialExpressionVectorParameter, 'uv': unreal.MaterialExpressionTextureCoordinate}
        source = library.create_material_expression(material, classes[kind], -700, row * 120)
        if kind != 'uv':
            source.set_editor_property('parameter_name', name)
        if kind == 'texture':
            source.set_editor_property('texture', unreal.load_asset(default))
            source.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
        elif kind == 'scalar':
            source.set_editor_property('default_value', default)
        elif kind == 'vector':
            source.set_editor_property('default_value', unreal.LinearColor(*default))
        library.connect_material_expressions(source, '', node, name)
    return node


def tool_material(folder, name, blend, code, inputs):
    if unreal.EditorAssetLibrary.does_asset_exist(f'{folder}/{name}'):
        return unreal.load_asset(f'{folder}/{name}')
    library = unreal.MaterialEditingLibrary
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property('material_domain', unreal.MaterialDomain.MD_UI)
    material.set_editor_property('blend_mode', blend)
    node = custom(library, material, code, inputs)
    for channels, target, x in (('rgb', unreal.MaterialProperty.MP_EMISSIVE_COLOR, 0), ('a', unreal.MaterialProperty.MP_OPACITY, 200)):
        mask = library.create_material_expression(material, unreal.MaterialExpressionComponentMask, -100, x)
        for channel in 'rgba':
            mask.set_editor_property(channel, channel in channels)
        library.connect_material_expressions(node, '', mask, '')
        library.connect_material_property(mask, '', target)
    library.recompile_material(material)
    return material


BLEND = 'return float4(lerp(Texture2DSample(A, ASampler, UV).rgb, Texture2DSample(B, BSampler, UV).rgb, Alpha), 1);'

EYEMASK = '''return float4(Texture2DSample(Shadow, ShadowSampler, UV).r * ShadowOn,
    Texture2DSample(Liner, LinerSampler, UV).g * LinerOn, 0, 1);'''

# Picture is tiled or goes round a tube; Shape cuts it out; Cut hides the faintest spots of Shape
PLACE = '''float2 at = UV * Tiles.xy;
float2 dx = ddx(at) * exp2(Blur), dy = ddy(at) * exp2(Blur);
float2 wrapped = (Tiles.x > 1.5 || Band > 0.5) ? frac(at) : at;
float inside = (Band > 0.5 || (UV.x >= 0 && UV.x <= 1)) && UV.y >= 0 && UV.y <= 1;
float picture = Picture.SampleGrad(PictureSampler, wrapped, dx, dy).r;
float shape = Texture2DSample(Shape, ShapeSampler, UV).r;
float keep = Cut > 0 ? smoothstep(Cut - 0.02, Cut + 0.02, shape) : 1;
keep *= inside * lerp(1, shape, Shaped);
'''

STAMP = PLACE + '''float cover = saturate(picture * Boost) * Strength * keep;
return float4(Ink.rgb * cover, cover);'''

RELIEF = PLACE + '''float rest = 128.0 / 255.0;
float cover = saturate(abs(picture - rest) * 6) * keep;
return float4(lerp(rest, picture, Strength) * cover, 0, 0, cover);'''

# What changes the colour of the skin itself, one channel each: added up where marks meet
PIGMENT = PLACE + '''return float4(Ink.rgb * saturate(picture * Boost) * Strength * keep, 1);'''

LINER = '''float low = 1, high = 0;
for (int i = 0; i < 9; ++i)
{
    float turn = i * 0.785398;
    float2 step_ = i < 8 ? float2(cos(turn), sin(turn)) * 0.0013 : float2(0, 0);
    float lips = Texture2DSample(Lips, LipsSampler, UV + step_).r;
    low = min(low, lips);
    high = max(high, lips);
}
float cover = saturate((high - low) * 1.1) * Strength * 0.55;
return float4(Ink.rgb * cover, cover);'''


def tools(folder):
    black = '/Engine/EngineResources/Black'
    opaque, over = unreal.BlendMode.BLEND_OPAQUE, unreal.BlendMode.BLEND_ALPHA_COMPOSITE
    uv = ('UV', 'uv', None)
    ink = ('Ink', 'vector', (0, 0, 0, 1))
    stamp = [uv, ('Picture', 'texture', black), ('Shape', 'texture', black), ink, ('Strength', 'scalar', 1.0),
             ('Blur', 'scalar', 0.0), ('Cut', 'scalar', 0.0), ('Shaped', 'scalar', 0.0), ('Boost', 'scalar', 1.0),
             ('Band', 'scalar', 0.0), ('Tiles', 'vector', (1, 1, 0, 0))]
    return {
        'blend': tool_material(folder, 'M_SkinBlend', opaque, BLEND, [uv, ('A', 'texture', black), ('B', 'texture', black), ('Alpha', 'scalar', 0.0)]),
        'eyemask': tool_material(folder, 'M_SkinEyeMask', opaque, EYEMASK, [uv, ('Shadow', 'texture', black), ('Liner', 'texture', black),
                                                                      ('ShadowOn', 'scalar', 1.0), ('LinerOn', 'scalar', 1.0)]),
        'stamp': tool_material(folder, 'M_SkinStamp', over, STAMP, stamp),
        'relief': tool_material(folder, 'M_SkinRelief', over, RELIEF, stamp),
        'pigment': tool_material(folder, 'M_SkinPigment', unreal.BlendMode.BLEND_ADDITIVE, PIGMENT, stamp),
        'liner': tool_material(folder, 'M_SkinLipLiner', over, LINER, [uv, ('Lips', 'texture', black), ink, ('Strength', 'scalar', 1.0)]),
    }


def textures(values, folder):
    """The own pictures and those of the plugin that the game picks by name"""
    if not ART.is_dir():
        raise RuntimeError(f'no pictures in {ART}, run tools/make_skin_art.py')
    found = {}
    tasks = []
    # always anew: the pictures may have been drawn differently since the last bake
    for path in sorted(ART.glob('*.png')):
        task = unreal.AssetImportTask()
        task.filename = str(path)
        task.destination_path = folder
        task.destination_name = f'T_{path.stem}'
        task.automated = True
        task.replace_existing = True
        tasks.append(task)
    if tasks:
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    for path in sorted(ART.glob('*.png')):
        texture = unreal.load_asset(f'{folder}/T_{path.stem}')
        texture.set_editor_property('srgb', False)
        # they are drawn from once after loading, the small mips of a texture still streaming in would stay
        texture.set_editor_property('never_stream', True)
        # the hair strands come in three sets, one per channel, and are seen through their smaller mips
        texture.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS
                                    if path.stem == 'bodyhair_strands' else unreal.TextureCompressionSettings.TC_GRAYSCALE)
        if path.stem == 'bodyhair_strands':
            texture.set_editor_property('address_x', unreal.TextureAddress.TA_WRAP)
            texture.set_editor_property('address_y', unreal.TextureAddress.TA_WRAP)
        found[path.stem] = texture

    def plugin(name, asset):
        found[name] = unreal.load_asset(f'{PLUGIN}/{asset}')
        if not found[name]:
            raise RuntimeError(f'no texture {asset}')

    delights = 'Textures/ArtistDelights'
    for number in (1, 2, 3):
        plugin(f'freckles_{number}', f'{delights}/Freckles/T_Freckles_00{number}')
    for shape in values['eyeShapes']:
        plugin(f'eye_{shape}', f'{delights}/EyeMakeup/T_EyeMakeup_{shape}')
    for shape in values['blushShapes']:
        plugin(f'blush_{shape}', f'{delights}/BlushMakeup/T_BlushMakeup_{shape}')
    plugin('lips_Natural', f'{delights}/LipsMakeup/T_LipsMakeup_Natural')
    plugin('foundation', f'{delights}/Foundation/T_FoundationConcealer_001')
    for index, letter in enumerate(values['irisPatterns']):
        iris = 'Lookdev_UHM/Eye/Textures/Iris'
        plugin(f'iris_m_{index}', f'{iris}/T_Iris_{letter}_M')
        plugin(f'iris_n_{index}', f'{iris}/T_iris_{letter}_N' if letter != 'A' else f'{iris}/T_Iris_A_N')
    return found


def finish(data, state, settings, folder):
    """Writes DA_Skin of one person and hands it to the character data"""
    shared = f"{settings['folder']}/Shared/Skin"
    factory = unreal.DataAssetFactory()
    factory.set_editor_property('data_asset_class', unreal.HoamatSkinData)
    skin = unreal.AssetToolsHelpers.get_asset_tools().create_asset('DA_Skin', f'{folder}/Skin', unreal.HoamatSkinData, factory)

    library = unreal.MaterialEditingLibrary
    face, body = {}, None
    for slot, material in state['materials'].items():
        name = str(slot)
        if name.startswith('eyelashes'):
            # the lashes are a groom
            face[slot] = unreal.load_asset(f'{PLUGIN}/Materials/M_Hide')
            continue
        if name == 'body' or name.startswith('head'):
            unreal.HoamatSkinBaker.add_overlay(material, shared)
            library.set_material_instance_static_switch_parameter_value(material, 'Basecolor Region Adjustments', True)
            library.update_material_instance(material)
        if name.startswith('teeth'):
            unreal.HoamatSkinBaker.add_teeth(material, data.get_editor_property('face'), shared)
        if name == 'body':
            body = material
        else:
            face[slot] = material
    skin.set_editor_property('tones', state['tones'])
    skin.set_editor_property('faces', state['faces'])
    skin.set_editor_property('face_materials', face)
    skin.set_editor_property('body_material', body)
    skin.set_editor_property('tools', tools(shared))
    skin.set_editor_property('textures', textures(state['values'], shared))
    unreal.HoamatSkinBaker.save_surfaces(skin, data.get_editor_property('face'), data.get_editor_property('body'))
    data.set_editor_property('skin_data', skin)
    unreal.EditorAssetLibrary.save_directory(shared, only_if_is_dirty=False, recursive=True)
