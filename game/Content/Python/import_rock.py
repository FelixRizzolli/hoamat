"""Import build/<area>/rock/ (made by pipeline/build_rock.py) into the map that import_area.py made. Run with
tools/import-rock.ps1. Can be repeated at any time; it only touches its own meshes, materials and the terrain heights.
"""
import hashlib
import json

import unreal

import import_area
import road_materials
import sky_surface
from import_area import log
from road_materials import COMMON, TAG, assets, edit, node

MINE = 'HoamatRock'
TEXTURES = ('T_Rock', 'T_RockN', 'T_RockNet')
FAR = dict(L1=140., L2=450.)        # from here on (metres from the edge of a piece) the coarser meshes are drawn
NET_FAR = 40000.                    # nets are drawn up to this distance (cm)

ROCK = '''
// Quartz porphyry, laid on from the two sides that the face looks to most, so that cliffs are not drawn out.
// Two copies of different size, mixed by noise, and colours that change over tens of metres hide the repetition.
struct FSide
{
    float2 uv(float3 p, int i) { return i == 0 ? float2(p.y, -p.z) : i == 1 ? float2(p.x, -p.z) : p.xy; }
    float3 turn(float2 n, int i) { return i == 0 ? float3(0, n.x, n.y) : i == 1 ? float3(n.x, 0, n.y) : float3(n.x, -n.y, 0); }
    float4 get(Texture2D T, SamplerState S, float3 p, float3 dx, float3 dy, int i, float size, float2 shift)
    {
        return Texture2DSampleGrad(T, S, uv(p, i) / size + shift, uv(dx, i) / size, uv(dy, i) / size);
    }
};
FSide side;
float3 q = WorldPos * 0.01, dx = ddx(q), dy = ddy(q);
float3 a = abs(normalize(VertexN));       // shorter than 1 between two corners: the shares below would both be 0 (black)
int one = a.x > a.y && a.x > a.z ? 0 : a.y > a.z ? 1 : 2;
int low = a.x < a.y && a.x < a.z ? 0 : a.y < a.z ? 1 : 2;
int two = clamp(3 - one - low, 0, 2);
float2 w = saturate((float2(a[one], a[two]) - 0.5773) / 0.4227 + float2(0.02, 0));
w.x = max(w.x, 0.02);
w = pow(w, 0.6);
w /= w.x + w.y;
float4 mid = side.get(Noise, NoiseSampler, q, dx, dy, one, 31.0, 0) * w.x + side.get(Noise, NoiseSampler, q, dx, dy, two, 31.0, 0) * w.y;
float4 wide = side.get(Noise, NoiseSampler, q, dx, dy, one, 173.0, 0.37);
float4 small = Texture2DSample(Noise, NoiseSampler, q.xy / 4.3 + q.z * 0.11);
float pick = smoothstep(0.42, 0.58, mid.a + (small.r - 0.5) * 0.25);
float2 other = float2(0.31, 0.57);
float4 c1 = side.get(Colour, ColourSampler, q, dx, dy, one, 6.0, 0) * w.x + side.get(Colour, ColourSampler, q, dx, dy, two, 6.0, 0) * w.y;
float4 c2 = side.get(Colour, ColourSampler, q, dx, dy, one, 9.7, other) * w.x + side.get(Colour, ColourSampler, q, dx, dy, two, 9.7, other) * w.y;
float3 colour = lerp(c1.rgb, c2.rgb, pick) * 0.5;
float3 n1 = side.turn(side.get(Bump, BumpSampler, q, dx, dy, one, 6.0, 0).xy * 2 - 1, one) * w.x
          + side.turn(side.get(Bump, BumpSampler, q, dx, dy, two, 6.0, 0).xy * 2 - 1, two) * w.y;
float3 n2 = side.turn(side.get(Bump, BumpSampler, q, dx, dy, one, 9.7, other).xy * 2 - 1, one) * w.x
          + side.turn(side.get(Bump, BumpSampler, q, dx, dy, two, 9.7, other).xy * 2 - 1, two) * w.y;
float3 bump = lerp(n1, n2, pick);
// redder and greyer parts, darker where water runs
colour *= lerp(float3(0.84, 0.88, 0.95), float3(1.16, 1.03, 0.96), smoothstep(0.3, 0.7, wide.a)) * (0.8 + 0.4 * mid.r);
// grass and moss on the ledges
float green = smoothstep(0.56, 0.68, VertexN.z + (small.a - 0.5) * 0.5 + (mid.a - 0.5) * 0.4);
float3 grass = lerp(float3(0.050, 0.080, 0.022), float3(0.130, 0.120, 0.048), small.r);
colour = lerp(colour, grass * (0.6 + 0.8 * small.a), green);
Roughness = lerp(0.86, 0.97, green);
Normal = normalize(VertexN + bump * (1 - 0.7 * green));
return colour;
'''

NET = '''
float4 t = Texture2DSample(Colour, ColourSampler, UV0);
// thin wire far away: a share of the pixels, not all or nothing
float dither = frac(52.9829189 * frac(dot(Parameters.SvPosition.xy + 5.588238 * View.StateFrameIndexMod8, float2(0.06711056, 0.00583715))));
Mask = t.a > lerp(0.5, dither, saturate(max(fwidth(UV0.x), fwidth(UV0.y)) * 400)) ? 1 : 0;
Roughness = 0.45;
Normal = VertexN;
return t.rgb * 0.5;
'''


def build(m, code, colour, bump, noise):
    masked = 'Mask =' in code
    sources = dict(WorldPos=node(m, unreal.MaterialExpressionWorldPosition, -900, -300),
                   VertexN=node(m, unreal.MaterialExpressionVertexNormalWS, -900, -200),
                   UV0=node(m, unreal.MaterialExpressionTextureCoordinate, -900, 0, coordinate_index=0))
    for i, (name, texture) in enumerate((('Colour', colour), ('Bump', bump), ('Noise', noise))):
        if name in code:
            sources[name] = node(m, unreal.MaterialExpressionTextureObject, -900, 200 + i * 150, texture=texture,
                                 sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    inputs, extras = [], []
    for name in sources:
        pin = unreal.CustomInput()
        pin.set_editor_property('input_name', name)
        inputs.append(pin)
    one, three = unreal.CustomMaterialOutputType.CMOT_FLOAT1, unreal.CustomMaterialOutputType.CMOT_FLOAT3
    for name, kind in (('Roughness', one), ('Normal', three), *((('Mask', one),) if masked else ())):
        pin = unreal.CustomOutput()
        pin.set_editor_property('output_name', name)
        pin.set_editor_property('output_type', kind)
        extras.append(pin)
    custom = node(m, unreal.MaterialExpressionCustom, -350, 0, code=COMMON + code, inputs=inputs, additional_outputs=extras,
                  output_type=three)
    for name, source in sources.items():
        edit.connect_material_expressions(source, '', custom, name)
    prop = unreal.MaterialProperty
    edit.connect_material_property(custom, 'return', prop.MP_BASE_COLOR)
    edit.connect_material_property(custom, 'Roughness', prop.MP_ROUGHNESS)
    edit.connect_material_property(custom, 'Normal', prop.MP_NORMAL)
    if masked:
        m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
        m.set_editor_property('two_sided', True)
        edit.connect_material_property(custom, 'Mask', prop.MP_OPACITY_MASK)


def materials(source, folder):
    names, road_materials.TEXTURES = road_materials.TEXTURES, TEXTURES
    try:
        textures = road_materials.import_textures(source, folder)
    finally:
        road_materials.TEXTURES = names
    noise, steel = (assets.load_asset(f'{import_area.MATERIALS}/{n}') for n in ('T_RoadNoise', 'M_Steel'))
    if not noise or not steel:
        raise RuntimeError('import the area first: its materials are missing')
    out = dict(M_Steel=steel)
    for name, code, colour in (('M_Rock', ROCK, 'T_Rock'), ('M_RockNet', NET, 'T_RockNet')):
        path, version = f'{folder}/{name}', hashlib.sha1((COMMON + code).encode()).hexdigest()[:12]
        if assets.does_asset_exist(path):
            m = assets.load_asset(path)
        else:
            m = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
        if assets.get_metadata_tag(m, TAG) != version:
            edit.delete_all_material_expressions(m)
            m.set_editor_property('tangent_space_normal', False)
            build(m, code, textures[colour], textures['T_RockN'], noise)
            if assets.does_asset_exist(sky_surface.FUNCTION):
                sky_surface.ground(m)
            edit.recompile_material(m)
            assets.set_metadata_tag(m, TAG, version)
            assets.save_loaded_asset(m, False)
        out[name] = m
    out['M_Concrete'] = assets.load_asset(f'{import_area.MATERIALS}/M_Concrete')
    return out


def import_glbs(source, pieces, folder):
    pipeline = unreal.InterchangeGenericAssetsPipeline()
    pipeline.material_pipeline.set_editor_property('import_materials', False)
    pipeline.material_pipeline.texture_pipeline.set_editor_property('import_textures', False)
    pipeline.mesh_pipeline.set_editor_property('build_nanite', False)
    pipeline.mesh_pipeline.set_editor_property('collision', False)
    stack = unreal.InterchangePipelineStackOverride()
    stack.add_pipeline(pipeline)
    tasks = []
    for p in pieces:
        task = unreal.AssetImportTask()
        task.filename, task.destination_path = f"{source}/meshes/{p['name']}.glb", folder
        task.automated = task.replace_existing = True
        task.save = False
        task.options = stack
        tasks.append(task)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    found = {}
    for p in pieces:
        found[p['name']] = assets.load_asset(f"{folder}/{p['name']}")
        if not isinstance(found[p['name']], unreal.StaticMesh):
            raise RuntimeError('mesh was not imported: ' + p['name'])
    return found


def meshes(source, pieces, folder, mats):
    tools = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    for path in assets.list_assets(folder) if assets.does_directory_exist(folder) else ():
        assets.delete_asset(path)       # with their levels from last time
    found, out = import_glbs(source, pieces, folder), {}
    for p in pieces:
        mesh = found[p['name']]
        for i, slot in enumerate(mesh.static_materials):
            mesh.set_material(i, mats[str(slot.material_slot_name)])
        import_area.keep_exact(mesh)
    for p in pieces:
        if p['level'] != 'L0':
            continue
        name, mesh, body = p['name'], found[p['name']], found[p['name']].get_editor_property('body_setup')
        if p['kind'] == 'Rock':
            radius, sizes = mesh.get_bounds().sphere_radius / 100, [1.]
            for i, level in enumerate(('L1', 'L2'), 1):
                part = found.get(f'{name}_{level}')
                if part and tools.set_lod_from_static_mesh(mesh, i, part, 0, True) == i:
                    sizes.append(1.78 * radius / (radius + FAR[level]))
            tools.set_lod_screen_sizes(mesh, sizes)
            hit = found.get(f'{name}_Hit')
            if hit:
                hit.get_editor_property('body_setup').set_editor_property('collision_trace_flag', unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
                mesh.set_editor_property('complex_collision_mesh', hit)
                assets.save_loaded_asset(hit, False)
            body.set_editor_property('collision_trace_flag', unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
        else:
            for i, slot in enumerate(mesh.static_materials):
                tools.enable_section_cast_shadow(mesh, str(slot.material_slot_name) != 'M_RockNet', 0, i)
        assets.save_loaded_asset(mesh, False)
        out[name] = mesh
        log(f"rock mesh {name}: {tools.get_lod_count(mesh)} levels, {[mesh.get_num_triangles(i) for i in range(tools.get_lod_count(mesh))]} triangles")
    for p in pieces:
        if p['level'] in ('L1', 'L2'):
            assets.delete_loaded_asset(found[p['name']])
    return out


def run(source):
    area, rock = json.load(open(source + '/area.json')), json.load(open(source + '/rock/rock.json'))
    home = import_area.home(area)
    path = f"{home}/Maps/L_{''.join(part.capitalize() for part in area['id'].split('-'))}"
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    lands = unreal.get_editor_subsystem(unreal.LandscapeEditorSubsystem)
    if not assets.does_asset_exist(path):
        raise RuntimeError(path + ' is missing: import the area first')
    mats = materials(source + '/rock', f'{home}/Materials')
    # a new map, so that nothing holds the meshes that are replaced
    levels.load_level('/Engine/Maps/Templates/Template_Default')
    done = meshes(source + '/rock', rock['meshes'], f'{home}/World/Rock/Generated', mats)
    levels.load_level(path)
    for a in actors.get_all_level_actors():
        if a.actor_has_tag(MINE):
            actors.destroy_actor(a)
    for p in rock['meshes']:
        if p['level'] != 'L0':
            continue
        x, y, z = p['origin']
        a = actors.spawn_actor_from_object(done[p['name']], unreal.Vector(x * 100, z * 100, y * 100))
        a.set_actor_label(p['name'])
        a.set_folder_path('Generated/Rock')
        a.tags = [MINE]
        a.set_editor_property('is_spatially_loaded', False)
        if p['kind'] == 'Net':
            c = a.static_mesh_component
            c.set_collision_profile_name('NoCollision')
            c.set_editor_property('ld_max_draw_distance', NET_FAR)
    land = next(a for a in lands.get_landscapes() if a.actor_has_tag(import_area.TAG))
    lands.import_heightmap_from_file(land, 'Layer', source + '/rock/heightmap.png')
    log(f"rock: {len(done)} pieces placed")
    return levels, land, lands


if __name__ == '__main__':
    import os
    import_area.run = run
    job = import_area.Job(os.environ['HOAMAT_AREA'])
