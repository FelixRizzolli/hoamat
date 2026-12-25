"""Clothes of the baked people.

The skin of each person is written out, Blender models the garments on it (tools/clothes), and the
result comes back as skeletal meshes with materials. Called by sculpt() of bake_character.py.
"""

import json
import os
import subprocess
from pathlib import Path

import unreal

import clothes_material

GAME = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
ROOT = GAME.parent
WORK = ROOT / 'build/character/clothes'
BLENDER = os.environ.get('HOAMAT_BLENDER', r'C:\Program Files\Blender Foundation\Blender 5.3\blender.exe')


def log(*parts):
    unreal.log('CHARACTER ' + ' '.join(str(p) for p in parts))


def model(body, out):
    """Runs Blender on one exported body"""
    command = [BLENDER, '-b', '--factory-startup', '--python-exit-code', '1',
               '--python', str(ROOT / 'tools/clothes/make.py'), '--', str(body), str(out)]
    done = subprocess.run(command, capture_output=True, text=True, errors='replace')
    for line in done.stdout.splitlines():
        if line.startswith('CLOTHES'):
            log(line)
    if done.returncode:
        raise RuntimeError('Blender failed:\n' + done.stdout[-4000:] + done.stderr[-4000:])


def garment(baker, entry, meshes, materials, folder, calmed):
    mesh = meshes[unreal.Name(entry['key'])]
    slots = list(mesh.materials)
    for slot in slots:
        name = str(slot.material_slot_name)
        slot.material_interface = materials.instance(entry, name, folder)
    mesh.set_editor_property('materials', slots)
    lods = unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem)
    if not lods.regenerate_lod(mesh, 3, True, False):
        raise RuntimeError('no levels of detail for ' + entry['key'])
    # one morph target per slider end, on every level of detail
    if not baker.follow(mesh):
        raise RuntimeError(baker.get_log())
    # loose cloth takes smooth offsets instead of those of the nearest skin, hard things stay in shape
    tools = unreal.HoamatCharacterClothesBaker
    if entry.get('loose'):
        below = meshes.get(unreal.Name(entry.get('calm_from') or ''), mesh)
        if not tools.calm(mesh, below, entry['loose'], entry.get('sigma', 5.0)):
            raise RuntimeError('cannot calm ' + entry['key'])
        calmed.append(entry['key'])
    if entry.get('groups') and not tools.stiffen(mesh, entry['groups'], entry['weights']):
        raise RuntimeError('cannot stiffen ' + entry['key'])
    # written out at once, so that no garment waits in memory for the others
    unreal.EditorAssetLibrary.save_loaded_asset(mesh)
    unreal.HoamatCharacterBaker.tidy(entry['key'])
    result = unreal.HoamatGarment()
    result.set_editor_property('id', entry['id'])
    result.set_editor_property('slot', entry['slot'])
    result.set_editor_property('layer', entry['layer'])
    result.set_editor_property('mesh', mesh)
    result.set_editor_property('lift', entry.get('lift', 0))
    result.set_editor_property('hat', entry.get('hat', 'None'))
    return result


def bake(baker, settings, person, data, folder):
    """The clothes of one person, right after baker.build"""
    WORK.mkdir(parents=True, exist_ok=True)
    name = person['name']
    materials = clothes_material.Materials(f"{settings['folder']}/Clothes", WORK / 'textures')
    materials.sizes = json.loads((ROOT / 'tools/clothes/clothes.json').read_text())['fabrics']
    body = WORK / f'{name}_body.json'
    out = WORK / f'{name}_clothes.json'
    if not unreal.HoamatCharacterClothesBaker.export_body(data, str(body)):
        raise RuntimeError(f'cannot write {body}')
    model(body, out)
    result = unreal.HoamatCharacterClothesBaker.import_(data, str(out), f'{folder}/Clothes')
    if not result:
        raise RuntimeError(f'no clothes for {name}')
    clothes, meshes = result
    unreal.HoamatCharacterBaker.tidy('import of the garments')
    entries = json.loads(out.read_text())['garments']
    calmed = []
    done = [garment(baker, entry, meshes, materials, f'{folder}/Clothes', calmed) for entry in entries]
    log('calmed', ' '.join(calmed))
    clothes.set_editor_property('garments', done)
    for line in baker.get_log()[-len(entries):]:
        log(line)
    unreal.EditorAssetLibrary.save_directory(materials.folder, only_if_is_dirty=False, recursive=True)
