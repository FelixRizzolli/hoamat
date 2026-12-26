"""Puts buildings into a level of their own, from the files that prep.py makes. Started by tools/houses/import-world.ps1.
The level is made new by every run. The game loads it on top of any map with -HoamatLevels=<level>, so no map is changed."""
import glob
import hashlib
import json
import os
import traceback

import unreal
import sky_surface    # Content/Python

MAP = '/Game/Hoamat/World/Houses/' + os.environ.get('HOAMAT_LEVEL', 'L_MontanBuildings')
FOLDER = '/Game/Hoamat/World/Houses'
MESHES = FOLDER + '/Generated'
TAG = 'HoamatWorld'
VERSION = '1'    # another number imports every mesh again
# wall of Castle Enn: thin skim coat over brown coat over bare stone, by its wear picture (castle/out/materials.json)
WORN = """float3 c = Stored.rgb;
float3 s = Skim * 2, r = Rubble * 2;
float rag = (s.g - 1) * 1.6;
float a = smoothstep(0.3, 0.7, Wear.a + rag), b = smoothstep(0.25, 0.75, Wear.b + rag);
Bare = a;
float3 wall = c * lerp(lerp(float3(0.385, 0.305, 0.215), float3(0.3, 0.212, 0.135), b) * s, float3(0.32, 0.237, 0.16) * r, a);
return saturate(wall * lerp(float3(1, 1, 1), float3(0.5, 0.46, 0.4), 0.85 * Wear.r) * lerp(float3(1, 1, 1), float3(0.42, 0.39, 0.35), 0.8 * Wear.g));"""
TWO_SIDED = {'Leaf', 'Flower', 'Cloth'}    # light also shines through
SEE_THROUGH = {'Glass', 'LampGlass', 'LeadGlass'}
# slots that materials.json of the houses does not have: roughness, metal, texture
SLOTS = {'Shingle': (.88, 0, 'stone'), 'Gold': (.3, .9, None), 'LeadGlass': (.12, 0, None), 'WallWorn': (.95, 0, 'rough'), 'RubbleOld': (.92, 0, 'rubble'), 'TileOld': (.88, 0, 'clay'),
    'WoodOiled': (.28, 0, 'wood'), 'Rubber': (.9, 0, None), 'Glow': (.5, 0, None)}
GLOW = {'Glow': 300., 'LampGlass': 60., 'Shade': 8.}    # cd/m2 times its own colour; only seen where it is dark
edit = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()

# Vertex colours of a glb arrive linear: the importer takes back the sRGB of the mesh builder (GLTFMeshFactory.cpp), so nothing may be decoded here.
# The colour of an instance counts only where the vertex colour is grey, and only for the slots that may be tinted.
COLOUR = """float3 c = Stored.rgb;
float grey = max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b)) < 0.02 ? 1 : 0;
c *= lerp(float3(1, 1, 1), Tint, grey * Tintable) * lerp(float3(1, 1, 1), Detail * 2, Textured);
// dirt of the walls: damp foot, dark runs below sills, patches; the grain of the plaster frays their edges
float n = (Detail.r * 2 - 1) * 2.2 * Textured;
float damp = saturate((Wear.r + n - 0.35) / 0.3) * (Wear.r > 0.01), run = saturate(Wear.g * (1 + 2 * n)), patch = saturate((Wear.b + n * 1.5 - 0.45) / 0.12) * (Wear.b > 0.01);
return saturate(c * lerp(float3(1, 1, 1), float3(0.5, 0.46, 0.41), damp * 0.8) * lerp(float3(1, 1, 1), float3(0.42, 0.4, 0.37), run * 0.75) * lerp(float3(1, 1, 1), float3(0.8, 0.77, 0.71), patch));"""
# Some windows are lit after dark, each by its own number; most are warm, one in eight is the blue of a screen. Night comes from the sky.
WINDOW = """float on = step(1 - Share, Random) * Lit;
float own = frac(Random * 37.7), kind = frac(Random * 91.3);
float3 tone = kind < 0.12 ? float3(0.45, 0.62, 1) : lerp(float3(1, 0.5, 0.17), float3(1, 0.66, 0.34), own);
float folds = 0.86 + 0.14 * sin(Place.x * 0.42 + own * 20) * sin(Place.x * 0.17 + 2);
float high = lerp(0.55, 1.1, saturate(Place.z / 130));
return (tone * on * lerp(0.35, 1.3, own) * folds * high * Bright + float3(1, 0.72, 0.42) * Glow) * Night;"""
WINDOW_SHARE, WINDOW_BRIGHT = .38, 3.    # part of the windows, cd/m2 behind the pane
LIGHTS = '/Game/Hoamat/World/Props/Materials/MPC_PropLights'    # the sky switches Night in it


def log(text):
    unreal.log('HOAMAT ' + str(text))


def node(m, kind, x, y, **values):
    n = edit.create_material_expression(m, kind, x, y)
    for key, value in values.items():
        n.set_editor_property(key, value)
    return n


def wire(a, out, b, pin):
    if not edit.connect_material_expressions(a, out, b, pin):
        raise RuntimeError(f'no connection {a.get_name()}.{out} to {b.get_name()}.{pin}')


def result(a, out, prop):
    if not edit.connect_material_property(a, out, prop):
        raise RuntimeError(f'no connection {a.get_name()}.{out} to {prop}')


def custom(m, code, sources, x, y):
    """A node with code; sources = [(name of the pin, node, its output)]"""
    pins = []
    for key, *_ in sources:
        pin = unreal.CustomInput()
        pin.set_editor_property('input_name', key)
        pins.append(pin)
    n = node(m, unreal.MaterialExpressionCustom, x, y, code=code, inputs=pins, output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    for key, source, out in sources:
        wire(source, out, n, key)
    return n


def master(name, glass, leaf=False, wear=None):
    path = f'{FOLDER}/{name}'
    m = assets.load_asset(path) if assets.does_asset_exist(path) else tools.create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    edit.delete_all_material_expressions(m)
    P = unreal.MaterialProperty
    scalar = lambda key, value, y: node(m, unreal.MaterialExpressionScalarParameter, -900, y, parameter_name=key, default_value=value)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    if glass:
        m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
        m.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
        result(node(m, unreal.MaterialExpressionConstant3Vector, -500, 0, constant=unreal.LinearColor(.02, .025, .025, 1)), '', P.MP_BASE_COLOR)
        result(scalar('Roughness', .08, 200), '', P.MP_ROUGHNESS)
        result(scalar('Opacity', .45, 300), '', P.MP_OPACITY)
        lights = assets.load_asset(LIGHTS)
        if not lights:
            raise RuntimeError(LIGHTS + ' is missing')
        night = node(m, unreal.MaterialExpressionCollectionParameter, -900, 950, collection=lights, parameter_name='Night')
        light = custom(m, WINDOW, [('Random', node(m, unreal.MaterialExpressionPerInstanceRandom, -900, 450), ''), ('Place', node(m, unreal.MaterialExpressionLocalPosition, -900, 550), ''),
            ('Lit', scalar('Lit', 0, 650), ''), ('Share', scalar('Share', WINDOW_SHARE, 750), ''), ('Bright', scalar('Bright', WINDOW_BRIGHT, 850), ''), ('Glow', scalar('Glow', 0, 1050), ''), ('Night', night, '')], -500, 500)
        result(light, '', P.MP_EMISSIVE_COLOR)
    else:
        m.set_editor_property('used_with_nanite', True)
        uv = node(m, unreal.MaterialExpressionMultiply, -1300, 500)
        wire(node(m, unreal.MaterialExpressionTextureCoordinate, -1500, 450), '', uv, 'A')
        both = node(m, unreal.MaterialExpressionAppendVector, -1500, 600)
        wire(scalar('RepeatU', 1, 600), '', both, 'A')
        wire(scalar('RepeatV', 1, 700), '', both, 'B')
        wire(both, '', uv, 'B')
        white = '/Engine/EngineResources/WhiteSquareTexture'
        def picture(key, kind, default, y):
            t = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1100, y, parameter_name=key, texture=assets.load_asset(default), sampler_type=kind)
            wire(uv, '', t, 'UVs')
            return t
        detail = picture('Detail', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, white, 100)
        normal = picture('Normal', unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, '/Engine/EngineMaterials/DefaultNormal', 350)
        dirt = (node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1100, 1400, parameter_name='Wear', texture=wear, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR), 'RGB') if wear else (node(m, unreal.MaterialExpressionConstant3Vector, -1100, 1400), '')
        if wear:
            wire(node(m, unreal.MaterialExpressionTextureCoordinate, -1300, 1400, coordinate_index=1), '', dirt[0], 'UVs')
        colour = custom(m, COLOUR, [('Stored', node(m, unreal.MaterialExpressionVertexColor, -900, -200), ''), ('Tint', node(m, unreal.MaterialExpressionPerInstanceCustomData3Vector, -900, -100, data_index=0, const_default_value=unreal.LinearColor(1, 1, 1, 1)), ''),
            ('Detail', detail, 'RGB'), ('Tintable', scalar('Tintable', 0, 800), ''), ('Textured', scalar('Textured', 0, 900), ''), ('Wear', *dirt)], -500, 0)
        result(colour, '', P.MP_BASE_COLOR)
        result(normal, 'RGB', P.MP_NORMAL)
        result(scalar('Roughness', .85, 1000), '', P.MP_ROUGHNESS)
        result(scalar('Metallic', 0, 1100), '', P.MP_METALLIC)
        light = node(m, unreal.MaterialExpressionMultiply, -300, 1200)
        wire(colour, '', light, 'A')
        wire(scalar('Glow', 0, 1200), '', light, 'B')
        result(light, '', P.MP_EMISSIVE_COLOR)
        if leaf:
            m.set_editor_property('two_sided', True)
            m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
            through = node(m, unreal.MaterialExpressionMultiply, -300, 1400, const_b=.6)
            wire(colour, '', through, 'A')
            result(through, '', P.MP_SUBSURFACE_COLOR)
        else:
            sky_surface.add(m, porosity=.4, puddles=0, snow=.9)
    edit.recompile_material(m)
    assets.save_loaded_asset(m, False)
    return m


def worn_wall(source):
    """Returns the material, or nothing if the castle is not among the files."""
    files = glob.glob(source + '/castle/*.png')
    if not files:
        return None
    folder = FOLDER + '/Textures/Castle'
    tasks = []
    for path in files:
        task = unreal.AssetImportTask()
        task.filename, task.destination_path = path.replace('\\', '/'), folder
        task.automated = task.replace_existing = True
        task.save = False
        tasks.append(task)
    tools.import_asset_tasks(tasks)
    t = {}
    for path in assets.list_assets(folder):
        picture = assets.load_asset(path)
        name = picture.get_name()
        if name.endswith('_N') or name == 'T_EnnWear':
            picture.set_editor_property('srgb', False)
            picture.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP if name.endswith('_N') else unreal.TextureCompressionSettings.TC_BC7)
            picture.set_editor_property('flip_green_channel', name.endswith('_N'))
        assets.save_loaded_asset(picture, False)
        t[name] = picture
    path = FOLDER + '/M_WorldWorn'
    m = assets.load_asset(path) if assets.does_asset_exist(path) else tools.create_asset('M_WorldWorn', FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    edit.delete_all_material_expressions(m)
    m.set_editor_property('used_with_nanite', True)
    kinds, P = unreal.MaterialSamplerType, unreal.MaterialProperty
    uv = node(m, unreal.MaterialExpressionTextureCoordinate, -1300, 0, u_tiling=1 / 3, v_tiling=1 / 3)

    def sample(name, kind, y, at):
        n = node(m, unreal.MaterialExpressionTextureSample, -1000, y, texture=t[name], sampler_type=kind)
        wire(at, '', n, 'UVs')
        return n
    skim, rubble = sample('T_EnnSkim_D', kinds.SAMPLERTYPE_COLOR, 0, uv), sample('T_EnnRubble_D', kinds.SAMPLERTYPE_COLOR, 250, uv)
    wear = sample('T_EnnWear', kinds.SAMPLERTYPE_LINEAR_COLOR, 500, node(m, unreal.MaterialExpressionTextureCoordinate, -1300, 500, coordinate_index=1))
    pins = []
    for key in ('Stored', 'Skim', 'Rubble', 'Wear'):
        pin = unreal.CustomInput()
        pin.set_editor_property('input_name', key)
        pins.append(pin)
    more = unreal.CustomOutput()
    more.set_editor_property('output_name', 'Bare')
    more.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    colour = node(m, unreal.MaterialExpressionCustom, -500, 0, code=WORN, inputs=pins, output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, additional_outputs=[more])
    wire(node(m, unreal.MaterialExpressionVertexColor, -800, -200), '', colour, 'Stored')
    wire(skim, 'RGB', colour, 'Skim')
    wire(rubble, 'RGB', colour, 'Rubble')
    wire(wear, 'RGBA', colour, 'Wear')
    result(colour, 'return', P.MP_BASE_COLOR)
    mix = node(m, unreal.MaterialExpressionLinearInterpolate, -300, 700)
    wire(sample('T_EnnSkim_N', kinds.SAMPLERTYPE_NORMAL, 750, uv), 'RGB', mix, 'A')
    wire(sample('T_EnnRubble_N', kinds.SAMPLERTYPE_NORMAL, 1000, uv), 'RGB', mix, 'B')
    wire(colour, 'Bare', mix, 'Alpha')
    result(mix, '', P.MP_NORMAL)
    result(node(m, unreal.MaterialExpressionConstant, -300, 1000, r=.95), '', P.MP_ROUGHNESS)
    edit.recompile_material(m)
    assets.save_loaded_asset(m, False)
    return m


def textures(source):
    tasks = []
    for path in glob.glob(source + '/textures/*_[DN].png'):
        task = unreal.AssetImportTask()
        task.filename, task.destination_path = path.replace('\\', '/'), FOLDER + '/Textures'
        task.automated = task.replace_existing = True
        task.save = False
        tasks.append(task)
    tools.import_asset_tasks(tasks)
    found = {}
    for path in assets.list_assets(FOLDER + '/Textures', False) if assets.does_directory_exist(FOLDER + '/Textures') else []:
        t = assets.load_asset(path)
        name = t.get_name()    # T_HouseWood_D
        if name.endswith('_N'):
            t.set_editor_property('srgb', False)
            t.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
            t.set_editor_property('flip_green_channel', True)    # OpenGL
        assets.save_loaded_asset(t, False)
        found[name[len('T_House'):].lower()] = t
    return found


def wear_picture(source):
    """One picture with the dirt of all walls of a town. Returns (texture of this town or nothing, one for the master)"""
    folder, own = FOLDER + '/Textures/Wear', None
    for path in glob.glob(source + '/wear/T_Wear_*.png'):
        task = unreal.AssetImportTask()
        task.filename, task.destination_path = path.replace('\\', '/'), folder
        task.automated = task.replace_existing = True
        task.save = False
        tools.import_asset_tasks([task])
        own = assets.load_asset(folder + '/' + os.path.basename(path)[:-4])
        own.set_editor_property('srgb', False)
        own.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_BC7)
        own.set_editor_property('address_x', unreal.TextureAddress.TA_CLAMP)
        own.set_editor_property('address_y', unreal.TextureAddress.TA_CLAMP)
        assets.save_loaded_asset(own, False)
    there = sorted(assets.list_assets(folder, False)) if assets.does_directory_exist(folder) else []
    return own, assets.load_asset(there[0]) if there else None


def materials(source, names, look):
    wear, any_wear = wear_picture(source)
    town = wear.get_name()[len('T_Wear_'):] if wear else ''
    solid, glass, leaf = master('M_World', False, wear=any_wear), master('M_WorldGlass', True), master('M_WorldLeaf', False, True)
    pictures, slots, size = textures(source), look.get('slots', {}), look.get('metres_per_texture', {})
    out = {}
    for name in sorted(names):
        # the walls of every town have their own dirt picture
        title = f'MI_World_{name}_{town}' if wear and name in look.get('worn', []) else f'MI_World_{name}'
        path = f'{FOLDER}/{title}'
        mi = assets.load_asset(path) if assets.does_asset_exist(path) else tools.create_asset(title, FOLDER, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        see_through = name in SEE_THROUGH
        edit.set_material_instance_parent(mi, glass if see_through else leaf if name in TWO_SIDED else solid)
        rough, metal, picture = SLOTS.get(name, (.8, 0, None))
        slot = slots.get(name, {})
        rough, metal, picture = slot.get('rough', rough), slot.get('metal', metal), slot.get('tex', picture)
        values = dict(Roughness=max(rough, .08), Glow=GLOW.get(name, 0.))
        if name == 'Glass':
            values.update(Lit=1.)
        if title.endswith('_' + town) and town:
            edit.set_material_instance_texture_parameter_value(mi, 'Wear', wear)
        if not see_through:
            values.update(Metallic=metal, Tintable=1. if name in look.get('tintable', []) + ['TileOld'] else 0.)
            if picture and f'{picture}_d' in pictures:
                u, v = size[picture] if isinstance(size[picture], list) else (size[picture],) * 2
                values.update(Textured=1., RepeatU=1 / u, RepeatV=1 / v)
                edit.set_material_instance_texture_parameter_value(mi, 'Detail', pictures[f'{picture}_d'])
                edit.set_material_instance_texture_parameter_value(mi, 'Normal', pictures[f'{picture}_n'])
        for key, value in values.items():
            edit.set_material_instance_scalar_parameter_value(mi, key, value)
        assets.save_loaded_asset(mi, False)
        out[name] = mi
    if 'WallWorn' in out:
        out['WallWorn'] = worn_wall(source) or out['WallWorn']
    log(f'{len(out)} materials, {len(pictures)} textures')
    return out


def import_meshes(source, rows, mats):
    """In groups that are saved at once. A mesh whose file has not changed is kept, so an import that was stopped goes on where it was."""
    pipeline = unreal.InterchangeGenericAssetsPipeline()
    pipeline.material_pipeline.set_editor_property('import_materials', False)
    pipeline.material_pipeline.texture_pipeline.set_editor_property('import_textures', False)
    stack = unreal.InterchangePipelineStackOverride()
    stack.add_pipeline(pipeline)
    kept, waiting = {}, []
    for row in rows:
        name, path = row['mesh'], f"{source}/glb/{row['mesh']}.glb"
        with open(path, 'rb') as f:
            row['mark'] = hashlib.md5(f.read() + VERSION.encode()).hexdigest()
        old = assets.load_asset(f'{MESHES}/{name}') if assets.does_asset_exist(f'{MESHES}/{name}') else None
        if old and assets.get_metadata_tag(old, 'HoamatSource') == row['mark']:
            row['asset'] = old
            kept[name] = old
        else:
            waiting.append(row)
    log(f'{len(kept)} meshes are up to date, {len(waiting)} to import')
    changed = sum(ray_tracing(row) for row in rows if row['mesh'] in kept)
    if changed:
        log(f'ray tracing switched in {changed} of them')
    # the light meshes for collision first, the others point at them
    waiting.sort(key=lambda row: (row['collision'] != 'own', not row['nanite'], row['collision'] != 'convex'))
    done = 0
    while done < len(waiting):
        first = waiting[done]
        kind = (first['nanite'], first['collision'] == 'convex')
        group = []
        for row in waiting[done:done + 60]:
            if (row['nanite'], row['collision'] == 'convex') != kind:
                break
            group.append(row)
        pipeline.mesh_pipeline.set_editor_property('build_nanite', kind[0])
        pipeline.mesh_pipeline.set_editor_property('collision', kind[1])
        pipeline.mesh_pipeline.set_editor_property('import_collision_according_to_mesh_name', kind[1])
        tasks = []
        for row in group:
            task = unreal.AssetImportTask()
            task.filename, task.destination_path, task.options = f"{source}/glb/{row['mesh']}.glb", MESHES, stack
            task.automated = task.replace_existing = True
            task.save = False
            tasks.append(task)
        tools.import_asset_tasks(tasks)
        for row in group:
            finish(row, mats)
        done += len(group)
        log(f'{done} of {len(waiting)} imported')


def ray_tracing(row):
    """Small parts are not worth their memory in reflections and bounced light; returns whether something changed"""
    box = row['asset'].get_bounding_box()
    large = max(box.max.x - box.min.x, box.max.y - box.min.y, box.max.z - box.min.z) >= 120
    # a building, a large part, or a mesh that is only there for the collision
    want = 'at' in row and (not isinstance(row['at'][0], dict) or large)
    if row['asset'].get_editor_property('support_ray_tracing') == want:
        return False
    row['asset'].set_editor_property('support_ray_tracing', want)
    assets.save_loaded_asset(row['asset'], False)
    return True


def finish(row, mats):
    mesh = assets.load_asset(f"{MESHES}/{row['mesh']}") if assets.does_asset_exist(f"{MESHES}/{row['mesh']}") else None
    if not mesh:
        raise RuntimeError(f"not imported: {row['mesh']}")
    for i, slot in enumerate(mesh.static_materials):
        mesh.set_material(i, mats[str(slot.material_slot_name)])
    # never the Nanite fallback mesh: convex pieces, a light mesh of its own, or nothing
    light = row['collision'].endswith('_Collision')
    if light:
        mesh.set_editor_property('complex_collision_mesh', assets.load_asset(f"{MESHES}/{row['collision']}"))
    mesh.get_editor_property('body_setup').set_editor_property('collision_trace_flag',
        unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE if light or row['collision'] == 'own' else unreal.CollisionTraceFlag.CTF_USE_SIMPLE_AS_COMPLEX)
    if 'low' in row:    # the axes: glb x, y, z has to become x, z, y in centimetres
        box, low, high = mesh.get_bounding_box(), row['low'], row['high']
        want = [low[0], low[2], low[1], high[0], high[2], high[1]]
        have = [v / 100 for v in (box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z)]
        off = max(abs(a - b) for a, b in zip(want, have))
        pieces = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem).get_convex_collision_count(mesh)
        log(f"mesh {mesh.get_name()}: {row['triangles']} triangles in the file, axes off by {off:.3f} m, {pieces} convex pieces")
        if off > .05:
            raise RuntimeError(f"{row['mesh']}: wrong axes, want {want}, have {have}")
    assets.set_metadata_tag(mesh, 'HoamatSource', row['mark'])
    assets.save_loaded_asset(mesh, False)
    row['asset'] = mesh
    ray_tracing(row)


def container(actors, label, at, folder):
    a = actors.spawn_actor_from_class(unreal.StaticMeshActor, at)
    a.set_actor_label(label)
    a.set_folder_path('World/' + folder)
    a.tags = [TAG]
    return a


def add_component(actor, cls):
    system = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    root = system.k2_gather_subobject_data_for_instance(actor)[0]
    handle, reason = system.add_new_subobject(unreal.AddNewSubobjectParams(parent_handle=root, new_class=cls))
    data = unreal.SubobjectDataBlueprintFunctionLibrary.get_data(handle)
    return unreal.SubobjectDataBlueprintFunctionLibrary.get_associated_object(data)


def run(source):
    objects, parts, extra, lamps, indoor, look = [], [], [], [], [], {}
    for path in sorted(glob.glob(source + '/*.json')):
        data = json.load(open(path))
        objects += data.get('objects', [])
        parts += data.get('instances', [])
        extra += data.get('extra', [])
        lamps += data.get('lamps', [])
        indoor += data.get('indoor', [])
        look = data.get('look', look)
    mats = materials(source, {s for row in objects + parts + extra for s in row['slots']}, look)
    import_meshes(source, extra + objects + parts, mats)

    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    if assets.does_asset_exist(MAP):    # a level cannot be made twice: open it and take out what an earlier run put in
        if not levels.load_level(MAP):
            raise RuntimeError('cannot open ' + MAP)
        old = [a for a in actors.get_all_level_actors() if a.actor_has_tag(TAG)]
        if old and not actors.destroy_actors(old):
            raise RuntimeError('cannot empty ' + MAP)
        log(f'took {len(old)} old actors out of {MAP}')
    elif not levels.new_level(MAP, False):
        raise RuntimeError('cannot make ' + MAP)
    here = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world().get_path_name()
    if not here.startswith(MAP + '.'):
        raise RuntimeError(f'this is {here}, not the level of the buildings')
    for row in objects:
        a = container(actors, 'World_' + row['id'], unreal.Vector(*row['at']), 'Buildings')
        a.static_mesh_component.set_static_mesh(row['asset'])
        a.tags = [TAG, 'Building']    # the running game counts these
    total = 0
    for row in parts:
        first = row['at'][0]['m']
        a = container(actors, 'WorldPart_' + row['part'], unreal.Vector(first[3], first[7], first[11]), 'Parts')
        c = add_component(a, unreal.InstancedStaticMeshComponent)
        c.set_editor_property('static_mesh', row['asset'])
        c.set_editor_property('mobility', unreal.ComponentMobility.STATIC)
        c.set_editor_property('num_custom_data_floats', 3)
        c.set_collision_enabled(unreal.CollisionEnabled.QUERY_AND_PHYSICS if row.get('solid') else unreal.CollisionEnabled.NO_COLLISION)
        if row.get('show_m'):    # metres; fades out over the last fifth
            c.set_cull_distances(int(row['show_m'] * 80), int(row['show_m'] * 100))
        c.set_editor_property('cast_shadow', row.get('shadow', True))
        where = []
        for one in row['at']:
            m = one['m']
            t = unreal.Matrix(unreal.Plane(m[0], m[4], m[8], 0), unreal.Plane(m[1], m[5], m[9], 0), unreal.Plane(m[2], m[6], m[10], 0), unreal.Plane(m[3], m[7], m[11], 1))
            where.append(unreal.MathLibrary.conv_matrix_to_transform(t))
        c.add_instances(where, False, True)
        for i, one in enumerate(row['at']):
            for k in range(3):
                c.set_custom_data_value(i, k, float(one['c'][k]), i == len(where) - 1 and k == 2)
        total += c.get_instance_count()
    for lamp in lamps:
        x, y, h = lamp['at']
        a = actors.spawn_actor_from_class(unreal.PointLight, unreal.Vector(x * 100, y * 100, h * 100))
        a.set_actor_label(f"Lamp_{lamp['room']}_{lamp['name']}")
        a.set_folder_path('World/Lamps')
        a.tags = [TAG, 'Lamp', 'Room:' + lamp['room'], 'On:' + lamp['on']]
        c = a.point_light_component
        c.set_mobility(unreal.ComponentMobility.MOVABLE)
        c.set_editor_property('intensity_units', unreal.LightUnits.LUMENS)
        c.set_editor_property('use_temperature', True)
        c.set_editor_property('temperature', float(lamp['kelvin']))
        c.set_editor_property('source_radius', lamp['source_radius'] * 100)
        c.set_editor_property('cast_shadows', lamp['shadow'])
        c.set_attenuation_radius(800. if lamp['lumens'] >= 300 else 300.)
        c.set_editor_property('max_draw_distance', 4000.)
        c.set_editor_property('max_distance_fade_range', 800.)
        c.set_intensity(float(lamp['lumens']))
    for box in indoor:    # for rain, sound and people; the game reads the tag
        ring = box['outline']
        x, y = (sum(p[i] for p in ring) / len(ring) for i in (0, 1))
        a = actors.spawn_actor_from_class(unreal.TargetPoint, unreal.Vector(x * 100, y * 100, box['bottom'] * 100))
        a.set_actor_label('Room_' + box['room'])
        a.set_folder_path('World/Rooms')
        a.tags = [TAG, box['tag'], 'House:' + box['house'], f"Top:{box['top']}"] + [f'{px},{py}' for px, py in ring]
    log(f'placed {len(objects)} buildings, {total} instances of {len(parts)} parts, {len(lamps)} lamps, {len(indoor)} rooms')
    return len(objects), sum(len(row['at']) for row in parts)


def count():
    """Opens the saved level again and counts what is really in it"""
    if not unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).load_level(MAP):
        raise RuntimeError('cannot open the saved ' + MAP)
    buildings = instances = 0
    for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
        if a.actor_has_tag('Building'):
            buildings += a.static_mesh_component.static_mesh is not None
        for c in a.get_components_by_class(unreal.InstancedStaticMeshComponent):
            instances += c.get_instance_count() if c.static_mesh else 0
    return buildings, instances


class Job:
    """Works a few frames after the start, then saves and quits."""

    def __init__(self, source):
        self.source, self.frame = source, 0
        self.handle = unreal.register_slate_post_tick_callback(self.tick)

    def tick(self, _):
        self.frame += 1
        try:
            if self.frame == 5:
                self.expected = run(self.source)
            elif self.frame == 30:
                foreign = [p.get_name() for p in unreal.EditorLoadingAndSavingUtils.get_dirty_map_packages() if not p.get_name().startswith(MAP)]
                if foreign:
                    raise RuntimeError(f'would save other maps: {foreign[:3]}')
                if not unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True):
                    raise RuntimeError('saving failed')
            elif self.frame == 40:
                found = count()
                log(f'counted in the saved level: {found[0]} of {self.expected[0]} buildings, {found[1]} of {self.expected[1]} instances')
                if found != self.expected or not any(found):
                    raise RuntimeError('the saved level is not complete')
                log('done')
                self.quit()
        except Exception as error:
            unreal.log_error(f'HOAMAT failed: {error} {traceback.format_exc()}')
            self.quit()

    def quit(self):
        unreal.unregister_slate_post_tick_callback(self.handle)
        unreal.SystemLibrary.quit_editor()


if __name__ == '__main__':
    job = Job(os.environ['HOAMAT_WORLD'])
