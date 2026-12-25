"""Imports the things of the jobs: assets/job-things/*.glb to /Game/Hoamat/World/JobThings, one material with the colour of the vertices."""
import glob
import os
import traceback

import unreal

FOLDER = '/Game/Hoamat/World/JobThings'
edit = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def run():
    path = FOLDER + '/M_JobThing'
    m = assets.load_asset(path) if assets.does_asset_exist(path) else tools.create_asset('M_JobThing', FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    edit.delete_all_material_expressions(m)
    edit.connect_material_property(edit.create_material_expression(m, unreal.MaterialExpressionVertexColor, -400, 0), '', unreal.MaterialProperty.MP_BASE_COLOR)
    rough = edit.create_material_expression(m, unreal.MaterialExpressionConstant, -400, 200)
    rough.set_editor_property('r', 0.72)
    edit.connect_material_property(rough, '', unreal.MaterialProperty.MP_ROUGHNESS)
    edit.recompile_material(m)
    tasks = []
    for file in sorted(glob.glob(os.environ['HOAMAT_THINGS'] + '/*.glb')):
        task = unreal.AssetImportTask()
        for key, value in dict(filename=file, destination_path=FOLDER, automated=True, replace_existing=True, save=False).items():
            task.set_editor_property(key, value)
        tasks.append(task)
    tools.import_asset_tasks(tasks)
    names = {os.path.splitext(os.path.basename(t.get_editor_property('filename')))[0] for t in tasks}
    meshes = {}
    for one in assets.list_assets(FOLDER, recursive=True):
        thing = assets.load_asset(one)
        if isinstance(thing, unreal.StaticMesh):
            meshes[thing.get_name()] = thing
    for name in sorted(names):
        mesh = meshes.get(name)
        if not mesh:
            raise RuntimeError(name + ' did not arrive')
        for i in range(len(mesh.get_editor_property('static_materials'))):
            mesh.set_material(i, m)
        want = f'{FOLDER}/{name}'
        if mesh.get_path_name().split('.')[0] != want:
            assets.rename_asset(mesh.get_path_name().split('.')[0], want)
        box = mesh.get_bounding_box()
        unreal.log(f'HOAMAT {name}: {[round(x) for x in (box.max - box.min).to_tuple()]} cm, lowest {box.min.z:.1f}')
    keep = {f'{FOLDER}/{n}' for n in names} | {path}
    for one in assets.list_assets(FOLDER, recursive=True):
        if one.split('.')[0] not in keep:
            assets.delete_asset(one)
    assets.save_directory(FOLDER, only_if_is_dirty=False)
    unreal.log(f'HOAMAT done, {len(names)} things')


try:
    run()
except Exception:
    unreal.log_error('HOAMAT ' + traceback.format_exc())
unreal.SystemLibrary.quit_editor()
