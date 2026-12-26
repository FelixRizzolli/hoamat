"""Import build/<area>/ into Unreal. Run with tools/import-area.ps1.

An area with "test" in areas.json gets its map and meshes in /Game/Hoamat/Test/<area>, which git ignores.
Creates the area's map on the first run. Later runs update the terrain and the generated meshes in
place and leave everything else in the map alone.
"""
import json
import math
import os

import unreal

import road_materials

ROOT = '/Game/Hoamat'
MATERIALS = ROOT + '/Materials'
TAG = 'HoamatGenerated'
LAMP_TAG = 'HoamatTunnelLamp'
LAMP_LUMENS = 120000.     # bright enough for the camera's daylight exposure
assets = unreal.EditorAssetLibrary


def log(text):
    unreal.log('HOAMAT ' + text)


def far(a, b):
    return max(abs(a.x - b.x), abs(a.y - b.y), abs(a.z - b.z)) > .01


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


def home(area):
    """The folder for the map and the meshes of an area."""
    return f"{ROOT}/Test/{area['id']}" if area.get('test') else ROOT


def import_meshes(source, area, mats, only=None):
    """Imports all meshes, or with only the named ones; the others must be in the project."""
    wanted = [m for m in area['meshes'] if only is None or m['name'] in only]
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
        folders[mesh['name']] = f"{home(area)}/World/{group}/Generated"
    for mesh in wanted:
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
        if mesh['name'] not in found:
            raise RuntimeError('mesh was not imported: ' + mesh['name'])
    for mesh in wanted:
        asset = found[mesh['name']]
        for i, slot in enumerate(asset.static_materials):
            name = str(slot.material_slot_name)
            if name not in mats:
                raise RuntimeError(f"{mesh['name']}: unknown material slot {name}")
            asset.set_material(i, mats[name])
        keep_exact(asset)
        # flat road tiles cost much memory in ray tracing (291 -> 137 MB measured) and show no difference without it
        asset.set_editor_property('support_ray_tracing', mesh['kind'] != 'Road')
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


def set_exposure(actors):
    """The range the eye adapts to: from a lit tunnel to snow in the sun."""
    for volume in actors.get_all_level_actors():
        if isinstance(volume, unreal.PostProcessVolume) and volume.get_editor_property('unbound'):
            volume.modify()
            s = volume.get_editor_property('settings')
            for key, value in (('auto_exposure_min_brightness', 8.5), ('auto_exposure_max_brightness', 15.)):
                s.set_editor_property('override_' + key, True)
                s.set_editor_property(key, value)
            volume.set_editor_property('settings', s)


def tunnel_lights(actors, area):
    """One light below every tunnel lamp, without shadows and only near the camera."""
    old = [a for a in actors.get_all_level_actors() if a.actor_has_tag(LAMP_TAG)]
    want = [unreal.Vector(x * 100, z * 100, y * 100 - 30) for x, y, z in area['tunnelLamps']]
    place = lambda v: (round(v.x), round(v.y), round(v.z))
    if sorted(place(a.get_actor_location()) for a in old) == sorted(map(place, want)):
        return len(old)
    for a in old:
        actors.destroy_actor(a)
    for at in want:
        a = actors.spawn_actor_from_class(unreal.PointLight, at)
        c = a.get_component_by_class(unreal.PointLightComponent)
        for key, value in (('mobility', unreal.ComponentMobility.MOVABLE), ('intensity_units', unreal.LightUnits.LUMENS),
                           ('intensity', LAMP_LUMENS), ('attenuation_radius', 2200.), ('cast_shadows', False),
                           ('source_length', 150.), ('max_draw_distance', 26000.), ('max_distance_fade_range', 5000.)):
            c.set_editor_property(key, value)
        c.set_light_color(unreal.LinearColor(1, .84, .62, 1), False)
        a.tags = [LAMP_TAG]
        a.set_folder_path('Generated/TunnelLights')
        a.set_actor_label('TunnelLight')
    return len(area['tunnelLamps'])


def run(source, only=None):
    area = json.load(open(source + '/area.json'))
    name = 'L_' + ''.join(part.capitalize() for part in area['id'].split('-'))
    path = f'{home(area)}/Maps/{name}'
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    lands = unreal.get_editor_subsystem(unreal.LandscapeEditorSubsystem)
    mats = road_materials.materials(source, MATERIALS)
    meshes = import_meshes(source, area, mats, only)
    log(f'imported {len(meshes) if only is None else len(only)} of {len(meshes)} meshes')

    if assets.does_asset_exist(path):
        levels.load_level(path)
    else:
        if not levels.new_level(path, True):
            raise RuntimeError('could not create ' + path)
        add_sky(actors)
    set_exposure(actors)

    w, h = (c * area['quads'] * area['cell'] for c in area['components'])
    land = next((a for a in lands.get_landscapes() if a.actor_has_tag(TAG)), None)
    size = [c * area['quads'] + 1 for c in area['components']]
    if land:
        at, scale, has = land.get_actor_location(), land.get_actor_scale3d(), lands.get_landscape_resolution(land)
        same = [has.x, has.y] == size and abs(at.x - area['x0'] * 100) < 1 and abs(at.y - area['z0'] * 100) < 1 and \
            abs(at.z - area['zCentre'] * 100) < 1 and abs(scale.x - area['cell'] * 100) < .01 and abs(scale.z - area['zScale']) < .01
        if not same:
            log('the area has a new size: new terrain')
            lands.delete_landscape(land)
            land = None
    if not land:
        land = lands.create_landscape(
            unreal.Vector((area['x0'] + w / 2) * 100, (area['z0'] + h / 2) * 100, area['zCentre'] * 100),
            unreal.Rotator(0, 0, 0),
            unreal.Vector(area['cell'] * 100, area['cell'] * 100, area['zScale']),
            unreal.IntPoint(*area['components']), 2, area['quads'] // 2, mats['M_Terrain'], 1)
        land.tags = [TAG]
        land.set_actor_label('Terrain')
    land.set_editor_property('landscape_material', mats['M_Terrain'])
    land.set_editor_property('landscape_hole_material', mats['M_TerrainHole'])
    lands.import_heightmap_from_file(land, 'Layer', source + '/heightmap.png')
    holes = unreal.HoamatTerrainTools.import_holes(land, 'Layer', source + '/holes.png')
    log(f'terrain holes: {holes} points')
    if holes < 0:
        raise RuntimeError('could not cut the tunnel mouths')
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
            if far(a.get_actor_location(), at):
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

    (x, z), (tx, tz) = area['start'], area['startTowards']
    at = unreal.Vector(x * 100, z * 100, area['startHeight'] * 100 + 200)
    facing = unreal.Rotator(0, 0, math.degrees(math.atan2(tz - z, tx - x)))
    starts = [a for a in actors.get_all_level_actors() if isinstance(a, unreal.PlayerStart)]
    if len(starts) != 1 or far(starts[0].get_actor_location(), at) \
            or abs(starts[0].get_actor_rotation().yaw - facing.yaw) > .01:
        for a in starts:
            actors.destroy_actor(a)
        start = actors.spawn_actor_from_class(unreal.PlayerStart, at, facing)
        start.set_editor_property('player_start_tag', 'Exact')      # the game must not move it onto a road
    log(f'tunnel lights: {tunnel_lights(actors, area)}')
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
                only = os.environ.get('HOAMAT_ONLY')
                self.state = run(self.source, set(json.load(open(only))) if only else None)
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
