"""Build the test character: sculpt it to every slider end and store the result as runtime assets.

Run with tools/build-character.ps1. Everything it writes lives in the Generated folder of
character.json and is replaced by the next run.
"""

import json
import os
import subprocess
import sys
import traceback
from pathlib import Path

import unreal

GAME = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
ROOT = GAME.parent
SETTINGS_FILE = GAME / 'Content/Python/character.json'
WORK = ROOT / 'build/character'
LEVEL = '/Game/Hoamat/Characters/Test/L_CharacterTest'
PLUGIN = '/MetaHumanCharacter'

# material of the face and body slots, by the start of the slot name
PLUGIN_MATERIALS = {
    'teeth': PLUGIN + '/Materials/MI_Teeth_MHC_UI',
    'eyeLeft': PLUGIN + '/Materials/MI_Eye_Left_MHC',
    'eyeRight': PLUGIN + '/Materials/MI_Eye_Right_MHC',
    'eyelashes_HiLOD': PLUGIN + '/Materials/MI_Eyelashes_HigherLODs',
    # the close-up lash material of the plugin expects lash hair, which is not installed
    'eyelashes': PLUGIN + '/Materials/MI_Eyelashes_HigherLODs',
}
HIDDEN = ('saliva', 'eyeshell', 'eyeEdge', 'cartilage')


def log(*parts):
    unreal.log('CHARACTER ' + ' '.join(str(p) for p in parts))


# ---------------------------------------------------------------- sculpting

def set_body(subsystem, character, values):
    constraints = subsystem.get_body_constraints(character, False)
    names = {str(c.name) for c in constraints}
    for name in values:
        if name not in names:
            raise RuntimeError(f'no body constraint {name}: {sorted(names)}')
    changed = []
    for constraint in constraints:
        if str(constraint.name) in values:
            constraint.is_active = True
            constraint.target_measurement = values[str(constraint.name)]
        changed.append(constraint)
    subsystem.set_body_constraints(character, changed)
    subsystem.commit_body_state(character)


def move_landmarks(subsystem, character, operations):
    """'widen' moves landmarks away from the middle of the face, 'move' shifts them all"""
    for operation in operations:
        indices = operation['landmarks']
        landmarks = subsystem.get_face_landmarks(character)
        deltas = []
        for index in indices:
            x, y, z = operation.get('move', (0, 0, 0))
            position = landmarks[index]
            if abs(position.x) > 0.1:
                x += operation.get('widen', 0) * (1 if position.x > 0 else -1)
            deltas.append(unreal.Vector(x, y, z))
        subsystem.translate_face_landmarks(character, indices, deltas)
    subsystem.commit_face_state(character)


def sculpt(settings):
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    character = tools.create_asset('MHC_TestPerson', '/Game/Hoamat/Characters/Test/Transient', unreal.MetaHumanCharacter,
                                   unreal.new_object(unreal.MetaHumanCharacterFactoryNew))
    subsystem = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)
    if not subsystem.try_add_object_to_edit(character):
        raise RuntimeError('cannot edit the character')
    set_body(subsystem, character, settings['base']['body'])
    move_landmarks(subsystem, character, settings['base']['face'])
    log('body after the base:', {str(c.name): round(c.target_measurement, 1) for c in subsystem.get_body_constraints(character, False)
                                 if str(c.name) in ('Height', 'Fat', 'Waist', 'Masculine/Feminine')})

    baker = unreal.HoamatCharacterBaker()
    folder = settings['folder']
    if not baker.start(character, folder):
        raise RuntimeError(baker.get_log())
    for slider in settings['sliders']:
        for side in ('low', 'high'):
            if side not in slider:
                continue
            baker.reset()
            if 'body' in slider[side]:
                set_body(subsystem, character, slider[side]['body'])
            if 'face' in slider[side]:
                move_landmarks(subsystem, character, slider[side]['face'])
            if not baker.capture(f"{slider['id']}_{side}"):
                raise RuntimeError(baker.get_log())
    baker.reset()
    data = baker.build(json.dumps(settings))
    WORK.mkdir(parents=True, exist_ok=True)
    baker.export_uvs(str(WORK / 'uvs.txt'))
    for line in baker.get_log():
        log(line)
    if not data:
        raise RuntimeError('no data asset')
    return data


# ---------------------------------------------------------------- textures and materials

def paint():
    python = os.environ.get('HOAMAT_PYTHON', str(ROOT / '.venv/Scripts/python.exe'))
    result = subprocess.run([python, str(ROOT / 'pipeline/paint_character.py'), str(WORK / 'uvs.txt'),
                             str(SETTINGS_FILE), str(WORK)], capture_output=True, text=True)
    log(result.stdout)
    if result.returncode:
        raise RuntimeError(result.stderr)


def import_texture(folder, name):
    task = unreal.AssetImportTask()
    task.filename = str(WORK / f'{name}.png')
    task.destination_path = folder
    task.destination_name = name
    task.automated = True
    task.replace_existing = True
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    texture = unreal.load_asset(f'{folder}/{name}')
    # the values are factors, not colours
    texture.set_editor_property('srgb', False)
    texture.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_BC7)
    return texture


class Graph:
    """A new material and the few node kinds used here"""

    def __init__(self, folder, name):
        self.material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            name, folder, unreal.Material, unreal.MaterialFactoryNew())

    def node(self, kind, **properties):
        node = unreal.MaterialEditingLibrary.create_material_expression(self.material, kind, -600, 0)
        for key, value in properties.items():
            node.set_editor_property(key, value)
        return node

    def join(self, source, output, target, pin):
        unreal.MaterialEditingLibrary.connect_material_expressions(source, output, target, pin)

    def out(self, source, output, pin):
        unreal.MaterialEditingLibrary.connect_material_property(source, output, pin)

    def scalar(self, value, pin=None):
        node = self.node(unreal.MaterialExpressionConstant, r=value)
        if pin:
            self.out(node, '', pin)
        return node

    def colour(self, name, value):
        return self.node(unreal.MaterialExpressionVectorParameter, parameter_name=name,
                         default_value=unreal.LinearColor(*value, 1))

    def multiply(self, a, a_output, b, b_output):
        node = self.node(unreal.MaterialExpressionMultiply)
        self.join(a, a_output, node, 'A')
        self.join(b, b_output, node, 'B')
        return node

    def detail_normal(self, texture_path, tiling, strength):
        coordinates = self.node(unreal.MaterialExpressionTextureCoordinate, u_tiling=tiling, v_tiling=tiling)
        sample = self.node(unreal.MaterialExpressionTextureSample, texture=unreal.load_asset(texture_path),
                           sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        self.join(coordinates, '', sample, 'UVs')
        flat = self.node(unreal.MaterialExpressionConstant3Vector, constant=unreal.LinearColor(0, 0, 1, 1))
        lerp = self.node(unreal.MaterialExpressionLinearInterpolate, const_alpha=strength)
        self.join(flat, '', lerp, 'A')
        self.join(sample, 'RGB', lerp, 'B')
        self.out(lerp, '', unreal.MaterialProperty.MP_NORMAL)

    def finish(self):
        unreal.MaterialEditingLibrary.recompile_material(self.material)
        return self.material


def skin_material(folder, name, texture, profile, tiling, tone):
    graph = Graph(folder, name)
    material = graph.material
    material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_SUBSURFACE_PROFILE)
    material.set_editor_property('subsurface_profile', profile)
    unreal.MaterialEditingLibrary.set_material_usage(material, unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH)
    unreal.MaterialEditingLibrary.set_material_usage(material, unreal.MaterialUsage.MATUSAGE_MORPH_TARGETS)
    sample = graph.node(unreal.MaterialExpressionTextureSample, texture=texture,
                        sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    base = graph.multiply(graph.multiply(graph.colour('Tone', tone), '', sample, 'RGB'), '', graph.scalar(2), '')
    graph.out(base, '', unreal.MaterialProperty.MP_BASE_COLOR)
    graph.out(sample, 'A', unreal.MaterialProperty.MP_ROUGHNESS)
    graph.scalar(0.28, unreal.MaterialProperty.MP_SPECULAR)
    graph.scalar(1, unreal.MaterialProperty.MP_OPACITY)
    graph.detail_normal(PLUGIN + '/Textures/T_SkinMicroNormal', tiling, 0.55)
    return graph.finish()


def cloth_material(folder, garment):
    name = 'M_Person' + garment['name'].title()
    graph = Graph(folder, name)
    graph.material.set_editor_property('two_sided', True)
    unreal.MaterialEditingLibrary.set_material_usage(graph.material, unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH)
    unreal.MaterialEditingLibrary.set_material_usage(graph.material, unreal.MaterialUsage.MATUSAGE_MORPH_TARGETS)
    graph.out(graph.colour('Colour', garment['colour']), '', unreal.MaterialProperty.MP_BASE_COLOR)
    graph.scalar(garment['roughness'], unreal.MaterialProperty.MP_ROUGHNESS)
    graph.scalar(0.3, unreal.MaterialProperty.MP_SPECULAR)
    graph.detail_normal(PLUGIN + '/Textures/T_SkinMicroNormal', 45, 1.0)
    return graph.finish()


def hair_material(folder):
    graph = Graph(folder, 'M_PersonHair')
    graph.material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_HAIR)
    unreal.MaterialEditingLibrary.set_material_usage(graph.material, unreal.MaterialUsage.MATUSAGE_HAIR_STRANDS)
    attributes = graph.node(unreal.MaterialExpressionHairAttributes)
    # every strand a little lighter or darker than its neighbour
    spread = graph.node(unreal.MaterialExpressionLinearInterpolate, const_a=0.6, const_b=1.5)
    graph.join(attributes, 'Seed', spread, 'Alpha')
    graph.out(graph.multiply(graph.colour('Colour', (0.055, 0.03, 0.017)), '', spread, ''), '',
              unreal.MaterialProperty.MP_BASE_COLOR)
    graph.scalar(0.45, unreal.MaterialProperty.MP_ROUGHNESS)
    graph.scalar(0.4, unreal.MaterialProperty.MP_SPECULAR)
    tangent = graph.node(unreal.MaterialExpressionHairTangent) if hasattr(unreal, 'MaterialExpressionHairTangent') else None
    if tangent:
        graph.out(tangent, '', unreal.MaterialProperty.MP_NORMAL)
    return graph.finish()


def assign(mesh, choose):
    materials = list(mesh.materials)
    for material in materials:
        chosen = choose(str(material.material_slot_name))
        if chosen:
            material.material_interface = chosen
    mesh.set_editor_property('materials', materials)


def finish(settings, data):
    folder = settings['folder']
    paint()
    face_texture = import_texture(folder, 'T_PersonFace_D')
    body_texture = import_texture(folder, 'T_PersonBody_D')
    profile = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        'SSP_PersonSkin', folder, unreal.SubsurfaceProfile, unreal.SubsurfaceProfileFactory())
    # the default profile bleeds red through everything thin and dark
    scatter = profile.get_editor_property('settings')
    scatter.set_editor_property('mean_free_path_distance', 1.2)
    scatter.set_editor_property('mean_free_path_color', unreal.LinearColor(0.75, 0.48, 0.34, 1))
    profile.set_editor_property('settings', scatter)
    tone = settings['skinTones'][1]
    head = skin_material(folder, 'M_PersonHead', face_texture, profile, 34, tone)
    body = skin_material(folder, 'M_PersonBodySkin', body_texture, profile, 60, tone)
    hide = unreal.load_asset(PLUGIN + '/Materials/M_Hide')

    def face_slot(slot):
        if slot.startswith('head_'):
            return head
        if slot.startswith(HIDDEN):
            return hide
        for prefix, path in PLUGIN_MATERIALS.items():
            if slot.startswith(prefix):
                return unreal.load_asset(path)
        return None

    face = data.get_editor_property('face')
    assign(face, face_slot)
    assign(data.get_editor_property('body'), lambda slot: body)
    for garment in settings['garments']:
        mesh = data.get_editor_property(garment['name'])
        material = cloth_material(folder, garment)
        assign(mesh, lambda slot: material)

    hair = hair_material(folder)
    for groom_name, binding_name in (('hair', 'hair_binding'), ('brows', 'brow_binding')):
        groom = data.get_editor_property(groom_name)
        if not groom:
            continue
        unreal.HoamatCharacterBaker.set_groom_material(groom, hair)
        binding = unreal.GroomLibrary.create_new_groom_binding_asset_with_path(
            f'{folder}/GB_Person{groom_name.title()}', groom, face, 100, None, 0)
        if not binding:
            raise RuntimeError(f'no binding for {groom_name}')
        data.set_editor_property(binding_name, binding)

    data.set_editor_property('idle', unreal.load_asset(settings['animations']['idle']))
    data.set_editor_property('walk', unreal.load_asset(settings['animations']['walk']))
    data.set_editor_property('skin_tones', [unreal.LinearColor(*c, 1) for c in settings['skinTones']])


# ---------------------------------------------------------------- test level

def make_level():
    """A small studio: grey floor and wall, a soft key light, a fill and a light from behind"""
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

    rect(unreal.Vector(-170, 220, 220), 60, 90, 90, 5800)
    rect(unreal.Vector(230, 190, 140), 14, 150, 150, 7000)
    rect(unreal.Vector(130, -160, 240), 45, 40, 90, 6500)

    sky = actors.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 300))
    component = sky.get_component_by_class(unreal.SkyLightComponent)
    component.set_mobility(unreal.ComponentMobility.MOVABLE)
    component.set_editor_property('source_type', unreal.SkyLightSourceType.SLS_SPECIFIED_CUBEMAP)
    component.set_editor_property('cubemap', unreal.load_asset('/Engine/MapTemplates/Sky/DaylightAmbientCubemap'))
    component.set_editor_property('intensity', 0.35)

    plane = unreal.load_asset('/Engine/BasicShapes/Plane')
    grey = unreal.load_asset('/Engine/BasicShapes/BasicShapeMaterial')
    for position, rotation in ((unreal.Vector(0, 0, 0), unreal.Rotator()),
                               (unreal.Vector(0, -250, 0), unreal.Rotator(roll=90, pitch=0, yaw=0))):
        floor = actors.spawn_actor_from_class(unreal.StaticMeshActor, position, rotation)
        floor.static_mesh_component.set_static_mesh(plane)
        floor.static_mesh_component.set_material(0, grey)
        floor.set_actor_scale3d(unreal.Vector(12, 12, 1))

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
    settings = json.loads(SETTINGS_FILE.read_text())
    folder = settings['folder']
    if '-LevelOnly' not in sys.argv:
        data = sculpt(settings)
        finish(settings, data)
        unreal.EditorAssetLibrary.save_directory(folder, only_if_is_dirty=False, recursive=True)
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
