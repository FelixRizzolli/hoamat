"""Makes the materials of the traffic in /Game/Hoamat/Traffic/Generated.

Models with a source in looks.json are imported from assets/vehicles into /Game/Hoamat/Traffic/Vehicles.
M_TrafficPlain is for the simple models, colour and glow come from each instance. The others are copies of the
vehicles' materials that may be used for instanced meshes. Run it again after an import of the vehicles.
"""
import json
import os
import re
import unreal
from plain_models import colours, dress, load, parent

FOLDER = '/Game/Hoamat/Traffic/Generated'
VEHICLES = '/Game/Hoamat/Vehicles/'
MODELS = '/Game/Hoamat/Traffic/Vehicles'
SOURCE = os.environ.get('HOAMAT_VEHICLES') or os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../assets/vehicles'))
edit = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
done = {}


def fresh(name):
    path = f'{FOLDER}/{name}'
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    return path


def plain():
    fresh('M_TrafficPlain')
    m = unreal.AssetToolsHelpers.get_asset_tools().create_asset('M_TrafficPlain', FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    colour = edit.create_material_expression(m, unreal.MaterialExpressionPerInstanceCustomData3Vector, -700, 0)
    colour.set_editor_property('data_index', 0)
    glow = edit.create_material_expression(m, unreal.MaterialExpressionPerInstanceCustomData, -700, 250)
    glow.set_editor_property('data_index', 3)
    light = edit.create_material_expression(m, unreal.MaterialExpressionMultiply, -400, 200)
    rough = edit.create_material_expression(m, unreal.MaterialExpressionConstant, -400, 400)
    rough.set_editor_property('r', .55)
    edit.connect_material_expressions(colour, '', light, 'A')
    edit.connect_material_expressions(glow, '', light, 'B')
    edit.connect_material_property(colour, '', unreal.MaterialProperty.MP_BASE_COLOR)
    edit.connect_material_property(light, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    edit.connect_material_property(rough, '', unreal.MaterialProperty.MP_ROUGHNESS)
    edit.set_material_usage(m, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    edit.recompile_material(m)
    assets.save_loaded_asset(m)


def copy(material):
    """Copy of a material or instance, with the copies of its parents behind it"""
    path = material.get_path_name().split('.')[0]
    if path in done:
        return done[path]
    if not path.startswith(VEHICLES):
        return material
    new = assets.duplicate_asset(path, fresh(path[len(VEHICLES):].replace('/', '_')))
    done[path] = new
    if isinstance(material, unreal.MaterialInstanceConstant):
        edit.set_material_instance_parent(new, copy(material.get_editor_property('parent')))
        edit.update_material_instance(new)
    else:
        edit.set_material_usage(new, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
        edit.recompile_material(new)
    assets.save_loaded_asset(new)
    return new


def lighter(mesh):
    """Fewer triangles from about 40 m and 110 m on, seen with a field of view of 90 degrees"""
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    if mesh.get_num_triangles(0) < 1500:
        return
    radius = mesh.get_bounds().sphere_radius / 100
    options = unreal.EditorScriptingMeshReductionOptions()
    options.set_editor_property('auto_compute_lod_screen_size', False)
    options.set_editor_property('reduction_settings', [unreal.EditorScriptingMeshReductionSettings(percent_triangles=part, screen_size=size)
                                                       for part, size in ((1., 1.), (.3, min(.9, 1.78 * radius / 40)), (.08, min(.5, 1.78 * radius / 110)))])
    unreal.log(f'HOAMAT {mesh.get_name()}: {mesh.get_num_triangles(0)} triangles, {editor.set_lods(mesh, options)} levels')


def bring(name, path, solid, clear, other):
    """Meshes SM_<name>Body, Glass, LightBar and WheelFL to RR of one glb. other: colours that replace those of the file"""
    folder = f'{MODELS}/{name}'
    materials = {}
    colours(folder, f'MI_{name}', path, solid, clear, {}, materials)
    for slot, colour in other.items():
        if slot in materials:
            edit.set_material_instance_vector_parameter_value(materials[slot], 'Color', unreal.LinearColor(*colour, 1))
            edit.update_material_instance(materials[slot])
            assets.save_loaded_asset(materials[slot], False)
    load(folder, path)
    count = 0
    for asset in assets.list_assets(folder):
        mesh = assets.load_asset(asset)
        if not isinstance(mesh, unreal.StaticMesh):
            continue
        part = re.search('(SteerBadges(?:Own)?$|Body|Interior|Marks$|Rack$|LightBarGlass|LightBar|Glass|Wheel(?:FL|FR|RL|RR|F|R)$|Steer$|Screen|Seat|Mirror[LR]|Badges(?:Own)?$|Plates|PlateText[FR]$)', mesh.get_name())
        if not part:
            unreal.log_warning(f'HOAMAT {name}: {mesh.get_name()} not used')
            continue
        dress(mesh, materials)
        lighter(mesh)
        new = f'{folder}/SM_{name}{part.group(1)}'
        if asset.split('.')[0].lower() != new.lower():
            assets.rename_asset(asset, new)
        assets.save_asset(new, False)
        count += 1
    unreal.log(f'HOAMAT {name}: {count} meshes, {len(materials)} materials')


plain()
with open(os.path.join(unreal.Paths.project_content_dir(), 'Hoamat/Traffic/looks.json'), encoding='utf-8') as file:
    looks = json.load(file)
if assets.does_directory_exist(MODELS):
    assets.delete_directory(MODELS)
solid, clear = parent(MODELS, 'M_TrafficModel', False), parent(MODELS, 'M_TrafficModelGlass', True)
for model in looks['models']:
    if 'source' in model:
        path = os.path.join(SOURCE, model['source'])
        if os.path.exists(path):
            bring(model['name'], path, solid, clear, model.get('colours', {}))
        else:
            unreal.log_warning(f'HOAMAT no file {path}')
meshes = set()
for model in looks['models']:
    meshes.update(model.get('meshes', []))
    meshes.update(p['mesh'] for p in model.get('wheels', []) + model.get('parts', []) if p['mesh'].startswith('/'))
for path in sorted(m for m in meshes if not m.startswith(MODELS)):
    mesh = unreal.load_asset(path) if assets.does_asset_exist(path) else None
    if not mesh:
        unreal.log_warning(f'HOAMAT no mesh {path}')
        continue
    for slot in mesh.static_materials:
        if slot.material_interface:
            copy(slot.material_interface)
unreal.log(f'HOAMAT traffic material done, {len(done)} copies for instances')
