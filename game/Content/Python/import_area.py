"""Import build/<area>/ into Unreal. Run with tools/import-area.ps1.

Creates the area's map on the first run. Later runs update the terrain and the generated meshes in
place and leave everything else in the map alone.
"""
import json
import os

import unreal

import road_materials

ROOT = '/Game/Hoamat'
MATERIALS = ROOT + '/Materials'
TAG = 'HoamatGenerated'
assets = unreal.EditorAssetLibrary
edit = unreal.MaterialEditingLibrary


def log(text):
    unreal.log('HOAMAT ' + text)


def colour(material, rgb, x=-600, y=0):
    node = edit.create_material_expression(material, unreal.MaterialExpressionConstant3Vector, x, y)
    node.set_editor_property('constant', unreal.LinearColor(*rgb, 1))
    return node


def scalar(material, value, prop, y):
    node = edit.create_material_expression(material, unreal.MaterialExpressionConstant, -300, y)
    node.set_editor_property('r', value)
    edit.connect_material_property(node, '', prop)


def new_material(name):
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    return tools.create_asset(name, MATERIALS, unreal.Material, unreal.MaterialFactoryNew())


def materials(source):
    out = road_materials.materials(source, MATERIALS)
    path = MATERIALS + '/M_Terrain'
    if not assets.does_asset_exist(path):
        # grass on gentle ground, rock on steep ground
        m = new_material('M_Terrain')
        normal = edit.create_material_expression(m, unreal.MaterialExpressionVertexNormalWS, -1100, 300)
        up = edit.create_material_expression(m, unreal.MaterialExpressionComponentMask, -900, 300)
        for channel, on in zip('rgba', (False, False, True, False)):
            up.set_editor_property(channel, on)
        step = edit.create_material_expression(m, unreal.MaterialExpressionSmoothStep, -700, 300)
        step.set_editor_property('const_min', .62)
        step.set_editor_property('const_max', .82)
        mix = edit.create_material_expression(m, unreal.MaterialExpressionLinearInterpolate, -300, 0)
        edit.connect_material_expressions(normal, '', up, '')
        edit.connect_material_expressions(up, '', step, 'Value')
        edit.connect_material_expressions(colour(m, (.21, .18, .155), y=-200), '', mix, 'A')
        edit.connect_material_expressions(colour(m, (.065, .10, .03)), '', mix, 'B')
        edit.connect_material_expressions(step, '', mix, 'Alpha')
        edit.connect_material_property(mix, '', unreal.MaterialProperty.MP_BASE_COLOR)
        scalar(m, .95, unreal.MaterialProperty.MP_ROUGHNESS, 200)
        edit.recompile_material(m)
        assets.save_loaded_asset(m)
    out['M_Terrain'] = assets.load_asset(path)
    return out


def keep_exact(mesh):
    """Keep UV channels and triangles as built: collision comes from the Nanite fallback mesh."""
    tools = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    build = tools.get_lod_build_settings(mesh, 0)
    build.set_editor_property('generate_lightmap_u_vs', False)    # would overwrite UV1
    build.set_editor_property('use_full_precision_u_vs', True)
    build.set_editor_property('recompute_normals', False)
    tools.set_lod_build_settings(mesh, 0, build)
    # no Nanite: its reduced clusters tear holes into these flat strips, and they have few triangles
    nanite = mesh.get_editor_property('nanite_settings')
    nanite.set_editor_property('enabled', False)
    tools.set_nanite_settings(mesh, nanite, True)


def import_meshes(source, area, mats):
    pipeline = unreal.InterchangeGenericAssetsPipeline()
    pipeline.material_pipeline.set_editor_property('import_materials', False)
    pipeline.material_pipeline.texture_pipeline.set_editor_property('import_textures', False)
    pipeline.mesh_pipeline.set_editor_property('build_nanite', False)
    pipeline.mesh_pipeline.set_editor_property('collision', False)
    stack = unreal.InterchangePipelineStackOverride()
    stack.add_pipeline(pipeline)
    tasks = []
    folders = {}
    for mesh in area['meshes']:
        group = 'Rail' if mesh['kind'] == 'Rail' else 'Roads'
        folders[mesh['name']] = f"{ROOT}/World/{group}/Generated"
        task = unreal.AssetImportTask()
        task.filename = f"{source}/meshes/{mesh['name']}.glb"
        task.destination_path = folders[mesh['name']]
        task.automated = task.replace_existing = True
        task.save = False
        task.options = stack
        tasks.append(task)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    found = {}
    for folder in set(folders.values()):
        for path in assets.list_assets(folder):
            asset = assets.load_asset(path)
            if isinstance(asset, unreal.StaticMesh):
                found[asset.get_name()] = asset
    for mesh in area['meshes']:
        asset = found.get(mesh['name'])
        if not asset:
            raise RuntimeError('mesh was not imported: ' + mesh['name'])
        for i, slot in enumerate(asset.static_materials):
            name = str(slot.material_slot_name)
            if name not in mats:
                raise RuntimeError(f"{mesh['name']}: unknown material slot {name}")
            asset.set_material(i, mats[name])
        keep_exact(asset)
        body = asset.get_editor_property('body_setup')
        body.set_editor_property('collision_trace_flag', unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
        assets.save_loaded_asset(asset, False)
    for name, asset in found.items():
        if name not in folders:
            assets.delete_loaded_asset(asset)
    return found


def add_sky(actors):
    sun = actors.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0, 0, 0), unreal.Rotator(0, -42, 60))
    light = sun.get_component_by_class(unreal.DirectionalLightComponent)
    light.set_editor_property('intensity', 100000)
    light.set_editor_property('atmosphere_sun_light', True)
    actors.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0))
    sky = actors.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 0))
    sky.get_component_by_class(unreal.SkyLightComponent).set_editor_property('real_time_capture', True)
    actors.spawn_actor_from_class(unreal.VolumetricCloud, unreal.Vector(0, 0, 0))
    fog = actors.spawn_actor_from_class(unreal.ExponentialHeightFog, unreal.Vector(0, 0, 20000))
    fog.get_component_by_class(unreal.ExponentialHeightFogComponent).set_editor_property('fog_density', .004)
    volume = actors.spawn_actor_from_class(unreal.PostProcessVolume, unreal.Vector(0, 0, 0))
    volume.set_editor_property('unbound', True)
    s = volume.get_editor_property('settings')
    for key, value in (('auto_exposure_min_brightness', 11.), ('auto_exposure_max_brightness', 15.)):
        s.set_editor_property('override_' + key, True)
        s.set_editor_property(key, value)
    volume.set_editor_property('settings', s)


def run(source):
    area = json.load(open(source + '/area.json'))
    name = 'L_' + ''.join(part.capitalize() for part in area['id'].split('-'))
    path = f'{ROOT}/Maps/{name}'
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    lands = unreal.get_editor_subsystem(unreal.LandscapeEditorSubsystem)
    mats = materials(source)
    meshes = import_meshes(source, area, mats)
    log(f'imported {len(meshes)} meshes')

    if assets.does_asset_exist(path):
        levels.load_level(path)
    else:
        if not levels.new_level(path, True):
            raise RuntimeError('could not create ' + path)
        add_sky(actors)

    w, h = (c * area['quads'] * area['cell'] for c in area['components'])
    land = next((a for a in lands.get_landscapes() if a.actor_has_tag(TAG)), None)
    if not land:
        land = lands.create_landscape(
            unreal.Vector((area['x0'] + w / 2) * 100, (area['z0'] + h / 2) * 100, area['zCentre'] * 100),
            unreal.Rotator(0, 0, 0),
            unreal.Vector(area['cell'] * 100, area['cell'] * 100, area['zScale']),
            unreal.IntPoint(*area['components']), 2, area['quads'] // 2, mats['M_Terrain'], 1)
        land.tags = [TAG]
        land.set_actor_label('Terrain')
    lands.import_heightmap_from_file(land, 'Layer', source + '/heightmap.png')
    # the mountains must stay visible from everywhere, so the terrain is always loaded
    for a in actors.get_all_level_actors():
        if isinstance(a, unreal.LandscapeStreamingProxy) and a.get_editor_property('is_spatially_loaded'):
            a.set_editor_property('is_spatially_loaded', False)

    old = {a.get_actor_label(): a for a in actors.get_all_level_actors()
           if isinstance(a, unreal.StaticMeshActor) and a.actor_has_tag(TAG)}
    for mesh in area['meshes']:
        x, y, z = mesh['origin']
        at = unreal.Vector(x * 100, z * 100, y * 100)
        a = old.pop(mesh['name'], None)
        if a:
            a.modify()    # otherwise the move is not saved
            a.set_actor_location(at, False, False)
        else:
            a = actors.spawn_actor_from_object(meshes[mesh['name']], at)
            a.set_actor_label(mesh['name'])
            a.set_folder_path('Generated/' + mesh['kind'])
            a.tags = [TAG]
            a.set_editor_property('is_spatially_loaded', False)
    for a in old.values():
        actors.destroy_actor(a)

    if not any(isinstance(a, unreal.PlayerStart) for a in actors.get_all_level_actors()):
        x, z = area['start']
        y = area['startHeight'] + 2
        actors.spawn_actor_from_class(unreal.PlayerStart, unreal.Vector(x * 100, z * 100, y * 100))
    return levels, land, lands


class Job:
    """Runs the import, lets the editor merge the terrain for a few frames, then saves and quits."""

    def __init__(self, source):
        self.source, self.frame, self.state = source, 0, None
        self.handle = unreal.register_slate_post_tick_callback(self.tick)

    def tick(self, _):
        self.frame += 1
        try:
            if self.frame == 5:
                self.state = run(self.source)
            elif self.frame == 90:
                levels, land, lands = self.state
                lands.export_heightmap_to_file(land, '', self.source + '/imported.png')
                if not unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True):
                    raise RuntimeError('saving failed')
                log('done')
                self.quit()
        except Exception as error:
            unreal.log_error(f'HOAMAT failed: {error}')
            self.quit()

    def quit(self):
        unreal.unregister_slate_post_tick_callback(self.handle)
        unreal.SystemLibrary.quit_editor()


if __name__ == '__main__':
    job = Job(os.environ['HOAMAT_AREA'])
