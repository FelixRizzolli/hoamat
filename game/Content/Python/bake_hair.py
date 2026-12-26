"""Hair, beards, brows, lashes and fuzz of the characters, called from bake_character.py.

Every groom of hair.json gets a binding to the face of the person. The data asset DA_Hair refers to them
softly, so that all of them are cooked but only the chosen ones are loaded.
"""

import json
import os
import subprocess
from pathlib import Path

import unreal

GAME = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
SETTINGS = json.loads((GAME / 'Content/Python/hair.json').read_text())
GROOMS = '/MetaHumanCharacter/Optional/Grooms'
MATERIALS = '/MetaHumanCharacter/Materials'
FOLDERS = {'Hair': 'Hair', 'Beard': 'Beards', 'Goatee': 'Beards', 'Mustache': 'Mustaches', 'Eyebrows': 'Eyebrows',
           'Eyelashes': 'Eyelashes', 'Peachfuzz': 'Peachfuzz'}
# grooms named "own:x" are not from the plugin: tools/hair/braids.py makes them for each head
OWN = 'own:'
BLENDER = os.environ.get('HOAMAT_BLENDER', r'C:\Program Files\Blender Foundation\Blender 5.3\blender.exe')


def asset(path):
    found = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    return found


def make_braids(data, folder, person):
    """The plaited styles on the head of this person, imported as grooms"""
    root = GAME.parent
    work = root / 'build/character/hair' / person
    work.mkdir(parents=True, exist_ok=True)
    # a style that the script no longer makes must not be imported again
    for old in work.glob('*.abc'):
        old.unlink()
    body = work / 'body.json'
    if not unreal.HoamatCharacterClothesBaker.export_body(data, str(body)):
        raise RuntimeError(f'cannot write {body}')
    command = [BLENDER, '-b', '--factory-startup', '--python-exit-code', '1',
               '--python', str(root / 'tools/hair/braids.py'), '--', str(body), str(work)]
    done = subprocess.run(command, capture_output=True, text=True, errors='replace')
    for line in done.stdout.splitlines():
        if line.startswith('BRAIDS'):
            unreal.log('CHARACTER ' + line)
    if done.returncode:
        raise RuntimeError('Blender failed:\n' + done.stdout[-4000:] + done.stderr[-4000:])
    # the material of the plugin's hairstyles; a groom without slot names takes the first one
    model = unreal.load_asset(f'{GROOMS}/GroomAssets/Hair/Hair_M_Layered/Hair_M_Layered')
    for file in sorted(work.glob('*.abc')):
        options = unreal.GroomImportOptions()
        conversion = SETTINGS['ownImport']
        options.set_editor_property('conversion_settings', unreal.GroomConversionSettings(
            rotation=unreal.Vector(*conversion['rotation']), scale=unreal.Vector(*conversion['scale'])))
        task = unreal.AssetImportTask()
        for key, value in (('filename', str(file)), ('destination_path', f'{folder}/Grooms'),
                           ('destination_name', f'G_{file.stem}'), ('automated', True), ('replace_existing', True),
                           ('options', options), ('factory', unreal.HairStrandsFactory())):
            task.set_editor_property(key, value)
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
        groom = asset(f'{folder}/Grooms/G_{file.stem}')
        if not groom:
            raise RuntimeError(f'cannot import {file}')
        groom.set_editor_property('hair_groups_materials', model.get_editor_property('hair_groups_materials'))
        # fewer hairs are drawn when the head is small on screen; our grooms have no levels of detail of their own
        try:
            groom.set_editor_property('lod_mode', unreal.GroomLODMode.AUTO)
        except Exception as error:
            # only a saving: the hair must still be built if the engine names this differently
            unreal.log_warning(f'CHARACTER no automatic level of detail for {file.stem}: {error}')
        unreal.EditorAssetLibrary.save_loaded_asset(groom)


def bind(folder, name, face):
    """A groom of the plugin on our face. The plugin's binding tells which head it was made on.
    Our own grooms are made on the face itself."""
    if name.startswith(OWN):
        name = name[len(OWN):]
        groom = unreal.load_asset(f'{folder}/Grooms/G_{name}')
        binding = unreal.GroomLibrary.create_new_groom_binding_asset_with_path(
            f'{folder}/Grooms/GB_{name}', groom, face, 100, None, 0)
        if not binding:
            raise RuntimeError(f'no binding for {name}')
        return groom, binding
    kind = FOLDERS[name.split('_')[0]]
    # "folder/asset" where the plugin names the two differently
    folder_name, name = name.split('/') if '/' in name else (name, name)
    groom = unreal.load_asset(f'{GROOMS}/GroomAssets/{kind}/{folder_name}/{name}')
    bindings = f'{GROOMS}/Bindings/{kind}'
    theirs = asset(f'{bindings}/{name}_Binding') or asset(f'{bindings}/{name}')
    if not groom or not theirs:
        raise RuntimeError(f'no groom {name}')
    binding = unreal.GroomLibrary.create_new_groom_binding_asset_with_path(
        f'{folder}/Grooms/GB_{name}', groom, face, 100, theirs.get_editor_property('source_skeletal_mesh'), 0)
    if not binding:
        raise RuntimeError(f'no binding for {name}')
    return groom, binding


def highlights(name):
    """The mask that says which strands of a groom become highlights, as the plugin has it"""
    if name.startswith(OWN):
        return None, 0.0
    name = name.split('/')[-1]
    kind = FOLDERS[name.split('_')[0]]
    item = asset(f'{GROOMS}/Bindings/{kind}/WI_{name}')
    if not item:
        return None, 0.0
    pipeline = item.get_editor_property('pipeline')
    return pipeline.get_editor_property('highlights_mask'), pipeline.get_editor_property('highlights_root_distance')


def hat_materials(folder):
    """A copy of the material of the hair cards that leaves out everything above the rim of a hat"""
    library = unreal.MaterialEditingLibrary
    assets = unreal.EditorAssetLibrary
    cards = unreal.load_asset(f'{MATERIALS}/MI_Hair_Cards')
    master = f'{folder}/M_HairCardsHat'
    if not asset(master):
        material = assets.duplicate_asset(cards.get_base_material().get_path_name(), master)
        node = lambda kind, x, y: library.create_material_expression(material, kind, x, y)
        world = node(unreal.MaterialExpressionWorldPosition, -900, 900)
        point = node(unreal.MaterialExpressionVectorParameter, -900, 1050)
        point.set_editor_property('parameter_name', 'HatPoint')
        up = node(unreal.MaterialExpressionVectorParameter, -900, 1200)
        up.set_editor_property('parameter_name', 'HatUp')
        # without a hat HatUp is zero and everything stays
        up.set_editor_property('default_value', unreal.LinearColor(0, 0, 0, 0))
        below = node(unreal.MaterialExpressionCustom, -500, 1000)
        inputs = []
        for name in ('World', 'Point', 'Up', 'Mask'):
            entry = unreal.CustomInput()
            entry.set_editor_property('input_name', name)
            inputs.append(entry)
        below.set_editor_property('inputs', inputs)
        below.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT1)
        below.set_editor_property('code', 'return dot(Up, Up) < 0.5 || dot(World - Point, Up) < 0 ? Mask : 0;')
        # the material works with attributes: the mask goes into both nodes that set them, one per feature level
        attributes = library.get_material_property_input_node(material, unreal.MaterialProperty.MP_MATERIAL_ATTRIBUTES)
        setters = [s for s in library.get_inputs_for_material_expression(material, attributes) if s]
        inputs_of = lambda s: library.get_inputs_for_material_expression(material, s)
        # the only node that feeds both of them is the opacity mask; their pin names depend on the language
        shared = [n for n in inputs_of(setters[0]) if n and all(n in inputs_of(s) for s in setters)]
        if len(shared) != 1:
            raise RuntimeError('cannot find the opacity mask of the cards material')
        old = shared[0]
        output = library.get_input_node_output_name_for_material_expression(setters[0], old)
        library.connect_material_expressions(world, '', below, 'World')
        library.connect_material_expressions(point, '', below, 'Point')
        library.connect_material_expressions(up, '', below, 'Up')
        library.connect_material_expressions(old, output, below, 'Mask')
        for setter in setters:
            pin = library.get_material_expression_input_names(setter)[list(inputs_of(setter)).index(old)]
            if not library.connect_material_expressions(below, '', setter, pin):
                raise RuntimeError(f'cannot connect the hat cut to {pin}')
        library.recompile_material(material)
    instance = f'{folder}/MI_HairCardsHat'
    if not asset(instance):
        copy = assets.duplicate_asset(cards.get_path_name(), instance)
        library.set_material_instance_parent(copy, unreal.load_asset(master))
        library.update_material_instance(copy)
    assets.save_directory(folder, only_if_is_dirty=False)
    return {str(cards.get_name()): unreal.load_asset(instance)}


def entry(slot, option, name, folder, face):
    groom, binding = bind(folder, name, face)
    mask, distance = highlights(name)
    # what holds for a whole slot, then what one of its grooms needs
    tune = dict(SETTINGS['groomTune'].get(f'{slot}/*', {}), **SETTINGS['groomTune'].get(f'{slot}/{option}', {}))
    result = unreal.HoamatHairAsset()
    for key, value in (('slot', slot), ('id', option), ('groom', groom), ('binding', binding),
                       ('highlight_mask', mask), ('highlight_root_distance', distance),
                       ('width_scale', tune.get('width', 1.0)), ('length_scale', tune.get('length', 1.0)),
                       ('shadow_density', tune.get('shadow', 0.0))):
        result.set_editor_property(key, value)
    return result


def bake(settings, person, data, face):
    name = person['name']
    folder = f"{settings['folder']}/{name}"
    mine = SETTINGS['people'][name]
    make_braids(data, folder, name)
    entries = []
    for slot, options in SETTINGS['grooms'].items():
        if slot not in mine['slots']:
            continue
        for option, groom in options.items():
            entries.append(entry(slot, option, groom, folder, face))
    factory = unreal.DataAssetFactory()
    factory.set_editor_property('data_asset_class', unreal.HoamatHairData)
    hair = unreal.AssetToolsHelpers.get_asset_tools().create_asset('DA_Hair', folder, unreal.HoamatHairData, factory)
    hair.set_editor_property('assets', entries)
    hair.set_editor_property('defaults', mine['defaults'])
    hair.set_editor_property('first_styles', mine['firstStyles'])
    hair.set_editor_property('look', SETTINGS['material'])
    hair.set_editor_property('light_look', SETTINGS['materialLight'])
    hair.set_editor_property('hat_materials', hat_materials(f"{settings['folder']}/Shared"))
    hats = []
    for option, rim in SETTINGS['hats'].items():
        shape = unreal.HoamatHatShape()
        shape.set_editor_property('id', option)
        shape.set_editor_property('front', rim['front'])
        shape.set_editor_property('back', rim['back'])
        hats.append(shape)
    hair.set_editor_property('hats', hats)
    hair.set_editor_property('under_hat', SETTINGS['underHat'])
    hair.set_editor_property('tune', SETTINGS['tune'])
    data.set_editor_property('hair', hair)
