"""Build the character studio: /Game/Hoamat/Characters/Creator/L_CharacterCreator.

Run with tools/build-character-studio.ps1, which makes the pictures and meshes first (tools/studio/) and passes
their folder in HOAMAT_STUDIO. Needs the built test character. Everything it writes is replaced by the next run.
"""
import os
import traceback

import unreal

ROOT = '/Game/Hoamat/Characters/Creator'
LEVEL = ROOT + '/L_CharacterCreator'
PEOPLE = ('Man', 'Woman')
assets = unreal.EditorAssetLibrary
edit = unreal.MaterialEditingLibrary
Prop = unreal.MaterialProperty
Kind = unreal.MaterialExpressionTextureSampleParameter2D


def log(*parts):
    unreal.log('STUDIO ' + ' '.join(str(p) for p in parts))


def create(name, cls, factory):
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, ROOT, cls, factory)


def node(material, cls, x=-600, y=0, **props):
    n = edit.create_material_expression(material, cls, x, y)
    for key, value in props.items():
        n.set_editor_property(key, value)
    return n


def task(filename, options=None):
    t = unreal.AssetImportTask()
    t.filename, t.destination_path = filename, ROOT
    t.automated = t.replace_existing = True
    t.save = True
    if options:
        t.options = options
    return t


def textures(folder):
    files = sorted(f for f in os.listdir(folder) if f.endswith('.png'))
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task(f'{folder}/{f}') for f in files])
    found = {}
    for file in files:
        name = file[:-4]
        texture = assets.load_asset(f'{ROOT}/{name}')
        if name.endswith('_N'):
            texture.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
            texture.set_editor_property('srgb', False)
            # our height pictures grow downwards, as Unreal expects
        assets.save_loaded_asset(texture)
        found[name] = texture
    return found


def surface_master(found):
    """Colour and roughness from one picture, a normal map, a tint"""
    m = create('M_StudioSurface', unreal.Material, unreal.MaterialFactoryNew())
    colour = node(m, Kind, -700, -200, parameter_name='Colour', texture=found['T_Panel'])
    normal = node(m, Kind, -700, 200, parameter_name='Normal', texture=found['T_Panel_N'],
                  sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    tint = node(m, unreal.MaterialExpressionVectorParameter, -700, -450, parameter_name='Tint',
                default_value=unreal.LinearColor(1, 1, 1, 1))
    base = node(m, unreal.MaterialExpressionMultiply, -300, -250)
    edit.connect_material_expressions(colour, 'RGB', base, 'A')
    edit.connect_material_expressions(tint, '', base, 'B')
    edit.connect_material_property(base, '', Prop.MP_BASE_COLOR)
    edit.connect_material_property(colour, 'A', Prop.MP_ROUGHNESS)
    edit.connect_material_property(normal, 'RGB', Prop.MP_NORMAL)
    specular = node(m, unreal.MaterialExpressionConstant, -300, 100, r=.35)
    edit.connect_material_property(specular, '', Prop.MP_SPECULAR)
    edit.recompile_material(m)
    assets.save_loaded_asset(m)
    return m


def view_master(found):
    """A picture that shines by itself: the view through a window, the sky"""
    m = create('M_StudioView', unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('two_sided', True)
    picture = node(m, Kind, -700, 0, parameter_name='Picture', texture=found['T_Day'])
    strength = node(m, unreal.MaterialExpressionScalarParameter, -700, 250, parameter_name='Brightness', default_value=4.)
    out = node(m, unreal.MaterialExpressionMultiply, -300, 0)
    edit.connect_material_expressions(picture, 'RGB', out, 'A')
    edit.connect_material_expressions(strength, '', out, 'B')
    edit.connect_material_property(out, '', Prop.MP_EMISSIVE_COLOR)
    edit.recompile_material(m)
    assets.save_loaded_asset(m)
    return m


def plain_master():
    """One colour, roughness, metal, and a glow that the light preset switches"""
    m = create('M_StudioPlain', unreal.Material, unreal.MaterialFactoryNew())
    colour = node(m, unreal.MaterialExpressionVectorParameter, -700, -200, parameter_name='Colour',
                  default_value=unreal.LinearColor(.18, .18, .18, 1))
    edit.connect_material_property(colour, '', Prop.MP_BASE_COLOR)
    for name, prop, y in (('Roughness', Prop.MP_ROUGHNESS, 0), ('Metallic', Prop.MP_METALLIC, 150)):
        value = node(m, unreal.MaterialExpressionScalarParameter, -700, y, parameter_name=name, default_value=0.)
        edit.connect_material_property(value, '', prop)
    glow = node(m, unreal.MaterialExpressionVectorParameter, -700, 300, parameter_name='GlowColour',
                default_value=unreal.LinearColor(0, 0, 0, 1))
    strength = node(m, unreal.MaterialExpressionScalarParameter, -700, 500, parameter_name='Glow', default_value=0.)
    out = node(m, unreal.MaterialExpressionMultiply, -300, 300)
    edit.connect_material_expressions(glow, '', out, 'A')
    edit.connect_material_expressions(strength, '', out, 'B')
    edit.connect_material_property(out, '', Prop.MP_EMISSIVE_COLOR)
    edit.recompile_material(m)
    assets.save_loaded_asset(m)
    return m


def instance(name, parent, textures_=None, vectors=None, scalars=None):
    mi = create(f'MI_{name}', unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    edit.set_material_instance_parent(mi, parent)
    for key, value in (textures_ or {}).items():
        edit.set_material_instance_texture_parameter_value(mi, key, value)
    for key, value in (vectors or {}).items():
        edit.set_material_instance_vector_parameter_value(mi, key, unreal.LinearColor(*value, 1))
    for key, value in (scalars or {}).items():
        edit.set_material_instance_scalar_parameter_value(mi, key, value)
    edit.update_material_instance(mi)
    assets.save_loaded_asset(mi)
    return mi


def materials(found):
    surface, view, plain = surface_master(found), view_master(found), plain_master()

    def textured(name, picture, tint=(1, 1, 1)):
        return instance(name, surface, {'Colour': found[picture], 'Normal': found[picture + '_N']}, {'Tint': tint})

    def flat(name, colour, rough, metal=0, glow=(0, 0, 0)):
        return instance(name, plain, vectors={'Colour': colour, 'GlowColour': glow},
                        scalars={'Roughness': rough, 'Metallic': metal})

    return {
        'Panel': textured('Panel', 'T_Panel'), 'Floor': textured('Floor', 'T_Floor'),
        'Furniture': textured('Furniture', 'T_Furniture'), 'Plaster': textured('Plaster', 'T_Plaster'),
        'Glaze': textured('Glaze', 'T_Glaze'), 'Linen': textured('Linen', 'T_Linen'),
        'Cushion': textured('Cushion', 'T_Cushion'), 'Stoneware': textured('Stoneware', 'T_Stoneware'),
        'Blue': textured('Blue', 'T_Blue'), 'Gravel': textured('Gravel', 'T_Gravel'),
        'View': instance('View', view, {'Picture': found['T_Day']}),
        'Sky': instance('Sky', view, {'Picture': found['T_Day']}),
        'Picture': instance('Picture', surface, {'Colour': found['T_Day'], 'Normal': found['T_Plaster_N']}),
        'Iron': flat('Iron', (.02, .018, .016), .5, .8),
        'Shade': flat('Shade', (.45, .35, .2), .9, glow=(.6, .33, .12)),
        'Bulb': flat('Bulb', (.5, .5, .45), .3, glow=(7, 4.2, 1.8)),
        'Grey': flat('Grey', (.16, .16, .16), .85),
    }


def meshes(folder, mats):
    pipeline = unreal.InterchangeGenericAssetsPipeline()
    pipeline.material_pipeline.set_editor_property('import_materials', False)
    pipeline.material_pipeline.texture_pipeline.set_editor_property('import_textures', False)
    pipeline.mesh_pipeline.set_editor_property('collision', False)
    pipeline.mesh_pipeline.set_editor_property('build_nanite', False)
    stack = unreal.InterchangePipelineStackOverride()
    stack.add_pipeline(pipeline)
    names = sorted(f[:-4] for f in os.listdir(folder) if f.endswith('.glb'))
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task(f'{folder}/{n}.glb', stack) for n in names])
    found = {}
    for path in assets.list_assets(ROOT, recursive=True):
        asset = assets.load_asset(path)
        if isinstance(asset, unreal.StaticMesh):
            found[asset.get_name()] = asset
    out = {}
    for name in names:
        mesh = found.get(name)
        if not mesh:
            raise RuntimeError(f'mesh was not imported: {name}, have {sorted(found)}')
        mesh.set_material(0, mats[name.split('__')[1]])
        assets.save_loaded_asset(mesh)
        box = mesh.get_bounding_box()
        log(name, 'from', box.min.to_tuple(), 'to', box.max.to_tuple())
        out[name] = mesh
    return out


def level(found, meshes_):
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    levels.new_level(LEVEL)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

    for name, mesh in meshes_.items():
        room, material = name.split('__')
        actor = actors.spawn_actor_from_object(mesh, unreal.Vector())
        actor.set_actor_label(name)
        tags = [f'Studio{room}']
        if material in ('View', 'Sky'):
            tags.append('StudioView')
        if material in ('Shade', 'Bulb'):
            tags.append('StudioLamp')
        actor.tags = tags
        component = actor.static_mesh_component
        # the sky and the view shine, they neither block the sun nor the window light
        if material in ('View', 'Sky', 'Bulb', 'Shade'):
            component.set_editor_property('cast_shadow', False)

    studio = actors.spawn_actor_from_class(unreal.load_class(None, '/Script/HoamatCharacter.HoamatCreatorStudio'),
                                           unreal.Vector())
    people = [unreal.load_asset(f'/Game/Hoamat/Characters/Test/Generated/{p}/DA_Person') for p in PEOPLE]
    if not all(people):
        raise RuntimeError('build the character first: tools/build-character.ps1')
    studio.set_editor_property('people', people)
    studio.set_editor_property('day', found['T_Day'])
    studio.set_editor_property('night', found['T_Night'])

    camera = actors.spawn_actor_from_class(unreal.load_class(None, '/Script/HoamatCharacter.HoamatCreatorCamera'),
                                           unreal.Vector(0, 420, 120), unreal.Rotator(0, 0, -90))
    camera.set_editor_property('auto_activate_for_player', unreal.AutoReceiveInput.PLAYER0)

    volume = actors.spawn_actor_from_class(unreal.PostProcessVolume, unreal.Vector())
    volume.set_editor_property('unbound', True)
    settings = volume.get_editor_property('settings')
    for key, value in (('motion_blur_amount', 0.0), ('bloom_intensity', 0.4), ('lumen_scene_detail', 2.0),
                       ('lumen_final_gather_quality', 1.0)):
        settings.set_editor_property('override_' + key, True)
        settings.set_editor_property(key, value)
    volume.set_editor_property('settings', settings)

    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    mode = unreal.load_class(None, '/Script/HoamatCharacter.HoamatCreatorTestMode')
    world.get_world_settings().set_editor_property('default_game_mode', mode)
    levels.save_current_level()


def main():
    source = os.environ['HOAMAT_STUDIO']
    found = textures(source + '/textures')
    mats = materials(found)
    level(found, meshes(source + '/meshes', mats))
    log('done')


ticks = [0]


def tick(_delta):
    ticks[0] += 1
    if ticks[0] != 20:
        return
    try:
        main()
    except Exception:
        unreal.log_error('STUDIO failed: ' + traceback.format_exc())
    unreal.unregister_slate_post_tick_callback(handle)
    unreal.SystemLibrary.quit_editor()


handle = unreal.register_slate_post_tick_callback(tick)
