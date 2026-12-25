"""Build the test character: sculpt it to every slider end and store the result as runtime assets.

Run with tools/build-character.ps1. Everything it writes lives in the Generated folder of
character.json and is replaced by the next run.
"""

import hashlib
import json
import os
import traceback
from pathlib import Path

import unreal

import bake_clothes
import bake_hair
import bake_skin

GAME = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
SETTINGS_FILE = GAME / 'Content/Python/character.json'
# the sliders of body and face and the face presets
SHAPE_FILE = GAME / 'Content/Python/shape.json'
# the shape of every slider end, for making clothes again without sculpting
ENDS = GAME.parent / 'build/character/ends'
LEVEL = '/Game/Hoamat/Characters/Test/L_CharacterTest'
CONTENT = '/MetaHumanCharacter/Optional'


def log(*parts):
    unreal.log('CHARACTER ' + ' '.join(str(p) for p in parts))


# ---------------------------------------------------------------- sculpting

def measures(subsystem, character):
    return {str(c.name): c.target_measurement for c in subsystem.get_body_constraints(character, False)}


def set_body(subsystem, character, values, base=None):
    """Sets body measurements, as they are or, with a base, as a change to it"""
    constraints = subsystem.get_body_constraints(character, False)
    names = {str(c.name) for c in constraints}
    for name in values:
        if name not in names:
            raise RuntimeError(f'no body constraint {name}: {sorted(names)}')
    changed = []
    for constraint in constraints:
        name = str(constraint.name)
        if name in values:
            constraint.is_active = True
            constraint.target_measurement = values[name] + (base[name] if base else 0)
        changed.append(constraint)
    subsystem.set_body_constraints(character, changed)
    subsystem.commit_body_state(character)


def sculpt_face(character, operations):
    """Moves handles and landmarks of the face, see HoamatCharacterBaker::SculptFace"""
    if operations and not unreal.HoamatCharacterBaker.sculpt_face(character, json.dumps(operations)):
        raise RuntimeError(f'cannot sculpt {operations}')


def blend_face(subsystem, character, weights, strength=None):
    """Gives the face the weighted mean shape of some presets, so that it is nobody in particular.
    With a strength, the face moves that far from what it is towards the mean; above 1 it goes beyond."""
    before = list(subsystem.get_face_model_coefficients(character))
    total = [0.0] * len(subsystem.get_face_model_coefficients(character))
    for name, weight in weights.items():
        preset = unreal.load_asset(f'{CONTENT}/Presets/{name}')
        if not preset or not subsystem.try_add_object_to_edit(preset):
            raise RuntimeError(f'no preset {name}')
        for index, value in enumerate(subsystem.get_face_model_coefficients(preset)):
            total[index] += value * weight / sum(weights.values())
        subsystem.remove_object_to_edit(preset)
    if strength is not None:
        total = [old + (new - old) * strength for old, new in zip(before, total)]
    subsystem.set_face_model_coefficients(character, total)
    subsystem.commit_face_state(character)




def garments(settings, shape):
    base = f'{CONTENT}/Clothing/DefaultGarment/ClothAssets/bodyShape{shape}/Meshes'
    model = f'{base}/DG_bodyShape{shape}_LOD0.DG_bodyShape{shape}_LOD0'
    made_on = f'{base}/bodyShape{shape}_CombinedSkelMesh.bodyShape{shape}_CombinedSkelMesh'
    return [dict(garment, model=model, madeOn=made_on) for garment in settings['garments']]


def cloth_materials(settings, data, folder):
    """The garment materials of the plugin are made for cloth simulation. To be worn by a mesh with
    morph targets, their base material needs one more switch, so a copy of it is made with that."""
    assets = unreal.EditorAssetLibrary
    library = unreal.MaterialEditingLibrary
    shared = f"{settings['folder']}/Shared"
    for garment in settings['garments']:
        colour = garment['colour']
        mesh = data.get_editor_property(garment['name'])
        materials = list(mesh.materials)
        original = materials[0].material_interface
        master = original.get_base_material()
        copy = f'{shared}/{master.get_name()}'
        if not assets.does_asset_exist(copy):
            material = assets.duplicate_asset(master.get_path_name(), copy)
            library.set_material_usage(material, unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH)
            library.set_material_usage(material, unreal.MaterialUsage.MATUSAGE_MORPH_TARGETS)
            library.recompile_material(material)
        instance = assets.duplicate_asset(original.get_path_name(), f"{folder}/MI_{garment['name']}")
        library.set_material_instance_parent(instance, unreal.load_asset(copy))
        for name in ('diffuse_color_1', 'diffuse_color_2', 'B_diffuse_color_1'):
            library.set_material_instance_vector_parameter_value(instance, name, unreal.LinearColor(*colour, 1))
        library.update_material_instance(instance)
        materials[0].material_interface = instance
        mesh.set_editor_property('materials', materials)
    assets.save_directory(shared, only_if_is_dirty=False)


def capture_ends(baker, subsystem, character, sliders, base):
    """Sculpts the character to every slider end and remembers the shapes"""
    for slider in sliders:
        for side in ('low', 'high'):
            end = slider.get(side, {})
            name = f"{slider['id']}_{side}"
            if 'grow' in end:
                if not baker.grow(name, end['grow']['bones'], end['grow']['factor']):
                    raise RuntimeError(baker.get_log())
            if not any(key in end for key in ('body', 'face', 'blend')):
                continue
            baker.reset()
            if 'blend' in end:
                blend_face(subsystem, character, end['blend'], end.get('strength'))
            if 'body' in end:
                set_body(subsystem, character, end['body'], base)
            sculpt_face(character, end.get('face'))
            if not baker.capture(name):
                raise RuntimeError(baker.get_log())
            for swell in end.get('swells', []):
                if not baker.swell(name, swell['bone'], unreal.Vector(*swell['offset']), swell['radius'][0], swell['radius'][1], swell['depth']):
                    raise RuntimeError(f'cannot swell {name}')
            # folds, in cm as seen from the front: to the side of the middle, down from a point 2.8 cm under the eyes.
            # The painted wrinkles of the skin use the same places, so that paint and shape agree
            marks = subsystem.get_face_landmarks(character)
            middle = marks[18].z - 2.8
            for crease in end.get('creases', []):
                line = [unreal.Vector(side, 0, middle - down) for side, down in crease['line']]
                if not baker.crease(name, line, crease['depth'], crease['width']):
                    raise RuntimeError(f'cannot crease {name}')
    baker.reset()
    unreal.HoamatCharacterBaker.tidy('capture')


def ends_stamp(settings, person):
    """Changes with everything the shapes of a person come from"""
    own = {key: value for key, value in person.items() if key in ('name', 'body', 'faceBlend', 'face', 'sliders', 'skin')}
    text = json.dumps([own, settings['sliders'], json.loads(SHAPE_FILE.read_text(encoding='utf-8'))], sort_keys=True)
    return hashlib.sha1(text.encode()).hexdigest()


def clothes_again(settings, person):
    """New clothes for a person that is there already, with the shapes kept by the last full run"""
    name = person['name']
    folder = f"{settings['folder']}/{name}"
    stamp = ENDS / f'{name}.txt'
    if not stamp.exists() or stamp.read_text() != ends_stamp(settings, person):
        raise RuntimeError(f'the shapes of {name} are missing or have changed, bake the person without -ClothesOnly')
    data = unreal.load_asset(f'{folder}/DA_Person')
    baker = unreal.HoamatCharacterBaker()
    if not baker.load_ends(data, str(ENDS / f'{name}.bin')):
        raise RuntimeError(baker.get_log())
    bake_clothes.bake(baker, settings, person, data, folder)
    unreal.EditorAssetLibrary.save_directory(folder, only_if_is_dirty=True, recursive=True)


def sculpt(settings, person):
    """Sculpts one base body to every slider end and writes its assets"""
    name = person['name']
    folder = f"{settings['folder']}/{name}"
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    character = tools.create_asset(f'MHC_{name}', '/Game/Hoamat/Characters/Test/Transient', unreal.MetaHumanCharacter,
                                   unreal.new_object(unreal.MetaHumanCharacterFactoryNew))
    subsystem = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)
    if not subsystem.try_add_object_to_edit(character):
        raise RuntimeError('cannot edit the character')
    set_body(subsystem, character, person['body'])
    blend_face(subsystem, character, person['faceBlend'])
    sculpt_face(character, person['face'])
    base = measures(subsystem, character)
    log(name, 'after the base:', {key: round(value, 1) for key, value in base.items()})
    # the skin decides a little of the head shape, so it comes before the shapes are read
    skin = bake_skin.prepare(subsystem, character, person, folder)

    shape = json.loads(SHAPE_FILE.read_text(encoding='utf-8'))
    sliders = shape['sliders'] + settings['sliders']
    sliders += [{'id': f'face_preset_p{index}', 'label': f'Face {index}', 'min': 0, 'max': 1, 'default': 0, 'high': end}
                for index, end in enumerate(shape['presets'][name], 1)]
    sliders = [dict(slider, **person.get('sliders', {}).get(slider['id'], {})) for slider in sliders]
    baker = unreal.HoamatCharacterBaker()
    if not baker.start(character, folder):
        raise RuntimeError(baker.get_log())
    baker.split([slider['id'] for slider in sliders if slider.get('sides')])
    capture_ends(baker, subsystem, character, sliders, base)
    ENDS.mkdir(parents=True, exist_ok=True)
    (ENDS / f'{name}.txt').unlink(missing_ok=True)
    if not baker.save_ends(str(ENDS / f'{name}.bin')):
        raise RuntimeError(f'cannot keep the shapes of {name}')
    (ENDS / f'{name}.txt').write_text(ends_stamp(settings, person))
    data = baker.build(json.dumps({'sliders': sliders, 'garments': garments(settings, person['garmentShape'])}))
    for line in baker.get_log():
        log(line)
    if not data:
        raise RuntimeError('no data asset')
    unreal.HoamatCharacterBaker.tidy('head and body')
    bake_clothes.bake(baker, settings, person, data, folder)

    unreal.HoamatCharacterBaker.tidy('clothes')
    cloth_materials(settings, data, folder)
    face = data.get_editor_property('face')
    bake_skin.finish(data, skin, settings, folder)
    bake_hair.bake(settings, person, data, face)
    data.set_editor_property('id', person['name'])
    data.set_editor_property('idle', unreal.load_asset(settings['animations']['idle']))
    data.set_editor_property('walk', unreal.load_asset(settings['animations']['walk']))
    unreal.EditorAssetLibrary.save_directory(folder, only_if_is_dirty=False, recursive=True)


# ---------------------------------------------------------------- test level

def backdrop_material():
    folder, name = '/Game/Hoamat/Characters/Test', 'M_Backdrop'
    if unreal.EditorAssetLibrary.does_asset_exist(f'{folder}/{name}'):
        return unreal.load_asset(f'{folder}/{name}')
    library = unreal.MaterialEditingLibrary
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property('two_sided', True)
    colour = library.create_material_expression(material, unreal.MaterialExpressionConstant3Vector, -400, 0)
    colour.set_editor_property('constant', unreal.LinearColor(0.62, 0.64, 0.66, 1))
    library.connect_material_property(colour, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    library.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    return material


def make_level():
    """A small photo studio"""
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if unreal.EditorAssetLibrary.does_asset_exist(LEVEL):
        levels.load_level(LEVEL)
    else:
        levels.new_level(LEVEL)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for actor in actors.get_all_level_actors():
        actors.destroy_actor(actor)

    def rect(position, intensity, width, height, temperature):
        rotation = unreal.MathLibrary.find_look_at_rotation(position, unreal.Vector(0, 0, 130))
        light = actors.spawn_actor_from_class(unreal.RectLight, position, rotation)
        component = light.get_component_by_class(unreal.RectLightComponent)
        component.set_mobility(unreal.ComponentMobility.MOVABLE)
        component.set_editor_property('intensity_units', unreal.LightUnits.CANDELAS)
        component.set_editor_property('intensity', intensity)
        component.set_editor_property('source_width', width)
        component.set_editor_property('source_height', height)
        component.set_editor_property('attenuation_radius', 2000)
        component.set_editor_property('use_temperature', True)
        component.set_editor_property('temperature', temperature)

    # a large soft key from the front left, a weak fill from the right, two rims from behind
    rect(unreal.Vector(-130, 210, 205), 55, 150, 150, 5600)
    rect(unreal.Vector(190, 210, 150), 22, 200, 200, 6500)
    rect(unreal.Vector(150, -130, 215), 16, 50, 110, 6500)
    rect(unreal.Vector(-170, -110, 190), 9, 50, 110, 5200)

    # an even grey all around, which is also the soft light from every other side
    backdrop = actors.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, 0), unreal.Rotator())
    component = backdrop.static_mesh_component
    component.set_static_mesh(unreal.load_asset('/Engine/BasicShapes/Sphere'))
    component.set_material(0, backdrop_material())
    component.set_editor_property('cast_shadow', False)
    backdrop.set_actor_scale3d(unreal.Vector(40, 40, 40))

    volume = actors.spawn_actor_from_class(unreal.PostProcessVolume, unreal.Vector())
    volume.set_editor_property('unbound', True)
    settings = volume.get_editor_property('settings')
    for key, value in (('auto_exposure_min_brightness', 2.4), ('auto_exposure_max_brightness', 2.4),
                       ('auto_exposure_bias', 0.0), ('motion_blur_amount', 0.0), ('vignette_intensity', 0.0)):
        settings.set_editor_property('override_' + key, True)
        settings.set_editor_property(key, value)
    volume.set_editor_property('settings', settings)

    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    mode = unreal.load_class(None, '/Script/HoamatCharacter.HoamatCharacterTestMode')
    world.get_world_settings().set_editor_property('default_game_mode', mode)
    levels.save_current_level()


def main():
    settings = json.loads(SETTINGS_FILE.read_text(encoding='utf-8'))
    # tools/build-character.ps1 starts one editor for each person and one for the level: what a person
    # leaves in memory is only gone with the process. Without the variable all is done in one go.
    step = os.environ.get('HOAMAT_BAKE', '')
    # sys.argv holds only what follows the script's name, not the switches of the editor
    switches = unreal.SystemLibrary.get_command_line().split()
    # tools/build-character.ps1 starts one editor for each person and one for the level: what a person
    # leaves in memory is only gone with the process. Without the variable all is done in one go.
    step = os.environ.get('HOAMAT_BAKE', '')
    if '-HairOnly' in switches:
        for person in settings['people']:
            if step in ('', person['name']):
                folder = f"{settings['folder']}/{person['name']}"
                data = unreal.load_asset(f'{folder}/DA_Person')
                bake_hair.bake(settings, person, data, data.get_editor_property('face'))
                unreal.EditorAssetLibrary.save_directory(folder, only_if_is_dirty=True, recursive=True)
    elif '-ClothesOnly' in switches:
        for person in settings['people']:
            if step in ('', person['name']):
                clothes_again(settings, person)
    elif step != 'level':
        for person in settings['people']:
            if step in ('', person['name']):
                sculpt(settings, person)
                unreal.HoamatCharacterBaker.tidy(person['name'])
    if step in ('', 'level'):
        make_level()
    log('done')


ticks = [0]


def tick(_delta):
    ticks[0] += 1
    if ticks[0] != 20:
        return
    try:
        main()
    except Exception:
        unreal.log_error('CHARACTER failed: ' + traceback.format_exc())
    unreal.unregister_slate_post_tick_callback(handle)
    unreal.SystemLibrary.quit_editor()


handle = unreal.register_slate_post_tick_callback(tick)
