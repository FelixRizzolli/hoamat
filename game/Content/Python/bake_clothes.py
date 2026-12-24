"""Clothes of the baked people.

The skin of each person is written out, Blender models the garments on it (tools/clothes), and the
result comes back as skeletal meshes with materials. Called by bake_character.py, or alone:
tools/build-clothes.ps1
"""

import json
import os
import subprocess
import sys
import traceback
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


def garment(entry, meshes, materials, folder):
    mesh = meshes[unreal.Name(entry['key'])]
    slots = list(mesh.materials)
    for slot in slots:
        name = str(slot.material_slot_name)
        slot.material_interface = materials.instance(entry, name, folder)
    mesh.set_editor_property('materials', slots)
    lods = unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem)
    if not lods.regenerate_lod(mesh, 3, True, False):
        raise RuntimeError('no levels of detail for ' + entry['key'])
    result = unreal.HoamatGarment()
    result.set_editor_property('id', entry['id'])
    result.set_editor_property('slot', entry['slot'])
    result.set_editor_property('layer', entry['layer'])
    result.set_editor_property('mesh', mesh)
    result.set_editor_property('lift', entry.get('lift', 0))
    result.set_editor_property('hat', entry.get('hat', 'None'))
    return result


def bake(settings):
    WORK.mkdir(parents=True, exist_ok=True)
    materials = clothes_material.Materials(f"{settings['folder']}/Clothes", WORK / 'textures')
    for person in settings['people']:
        name = person['name']
        folder = f"{settings['folder']}/{name}"
        data = unreal.load_asset(f'{folder}/DA_Person')
        body = WORK / f'{name}_body.json'
        out = WORK / f'{name}_clothes.json'
        if not unreal.HoamatCharacterClothesBaker.export_body(data, str(body)):
            raise RuntimeError(f'cannot write {body}')
        model(body, out)
        result = unreal.HoamatCharacterClothesBaker.import_(data, str(out), f'{folder}/Clothes')
        if not result:
            raise RuntimeError(f'no clothes for {name}')
        clothes, meshes = result
        entries = json.loads(out.read_text())['garments']
        clothes.set_editor_property('garments', [garment(entry, meshes, materials, f'{folder}/Clothes') for entry in entries])
        unreal.EditorAssetLibrary.save_directory(folder, only_if_is_dirty=False, recursive=True)
    unreal.EditorAssetLibrary.save_directory(materials.folder, only_if_is_dirty=False, recursive=True)


def alone():
    ticks = [0]

    def tick(_delta):
        ticks[0] += 1
        if ticks[0] != 20:
            return
        try:
            bake(json.loads((GAME / 'Content/Python/character.json').read_text()))
            log('done')
        except Exception:
            unreal.log_error('CHARACTER failed: ' + traceback.format_exc())
        unreal.unregister_slate_post_tick_callback(handle)
        unreal.SystemLibrary.quit_editor()

    handle = unreal.register_slate_post_tick_callback(tick)


if __name__ == '__main__':
    alone()
