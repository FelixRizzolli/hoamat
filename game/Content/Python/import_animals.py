"""Import the model of an animal: skeletal mesh with its middle version, motions, far version, materials.

Run with tools/import-animals.ps1. Everything goes to /Game/Hoamat/AnimalModels/<Name>. The far version is one static
mesh; its motions are in a texture: one column per point, one row per picture, moved by the material.
"""
import json
import os

import unreal

ROOT = '/Game/Hoamat/AnimalModels'
SHARED = ROOT + '/Materials'
# sRGB: pale hair at the ears is lit on both sides and would shine like a ring against the sky
PALE_HAIR = (.7, .7, .7)
assets = unreal.EditorAssetLibrary
edit = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
E = unreal.MaterialProperty


def log(text):
    unreal.log('HOAMAT ' + text)


def asset(path, factory, kind):
    if assets.does_asset_exist(path):
        return assets.load_asset(path)
    folder, name = path.rsplit('/', 1)
    made = tools.create_asset(name, folder, kind, factory)
    if not made:
        raise RuntimeError('could not create ' + path)
    return made


def linear(c):
    return c / 12.92 if c < .04045 else ((c + .055) / 1.055) ** 2.4


def import_task(file, folder, name='', options=None):
    task = unreal.AssetImportTask()
    task.filename, task.destination_path, task.destination_name = file, folder, name
    task.automated = task.replace_existing = True
    task.save = False
    if options:
        task.options = options
    tools.import_asset_tasks([task])


def texture(file, folder, kind):
    """kind: colour, hair, number, normal, move (16 bit), turn"""
    name = os.path.splitext(os.path.basename(file))[0]
    name = name[0:2] + name[2:3].upper() + name[3:]
    import_task(file, folder, name)
    t = assets.load_asset(f'{folder}/{name}')
    if not isinstance(t, unreal.Texture2D):
        raise RuntimeError('texture was not imported: ' + file)
    c = unreal.TextureCompressionSettings
    t.set_editor_property('srgb', kind in ('colour', 'hair'))
    t.set_editor_property('compression_settings', dict(number=c.TC_MASKS, normal=c.TC_NORMALMAP, move=c.TC_HDR,
                                                       turn=c.TC_VECTOR_DISPLACEMENTMAP).get(kind, c.TC_DEFAULT))
    if kind == 'normal':                                    # green of the source points up
        t.set_editor_property('flip_green_channel', True)
    if kind in ('move', 'turn'):
        t.set_editor_property('mip_gen_settings', unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
        t.set_editor_property('filter', unreal.TextureFilter.TF_NEAREST)
        t.set_editor_property('never_stream', True)
        t.set_editor_property('address_x', unreal.TextureAddress.TA_CLAMP)
        t.set_editor_property('address_y', unreal.TextureAddress.TA_CLAMP)
    assets.save_loaded_asset(t, False)
    return t


class Graph:
    def __init__(self, material):
        self.m, self.y = material, 0

    def node(self, kind, **values):
        self.y += 90
        n = edit.create_material_expression(self.m, getattr(unreal, 'MaterialExpression' + kind), -900 + self.y % 7 * 90, self.y)
        for key, value in values.items():
            n.set_editor_property(key, value)
        return n

    def link(self, a, b, to='', out=''):
        if not edit.connect_material_expressions(a, out, b, to):
            raise RuntimeError(f'{a.get_name()} {out} does not fit to {b.get_name()} {to}')
        return b

    def two(self, kind, a, b, **values):
        n = self.node(kind, **values)
        self.link(a, n, 'A')
        self.link(b, n, 'B')
        return n

    def out(self, a, to, out=''):
        if not edit.connect_material_property(a, out, to):
            raise RuntimeError(f'{a.get_name()} {out} does not fit to {to}')

    def number(self, name, value):
        return self.node('ScalarParameter', parameter_name=name, default_value=value)

    def colour(self, name, value):
        return self.node('VectorParameter', parameter_name=name, default_value=unreal.LinearColor(*value, 1))

    def picture(self, name, tex, kind):
        s = unreal.MaterialSamplerType
        return self.node('TextureSampleParameter2D', parameter_name=name, texture=tex, sampler_type=dict(
            number=s.SAMPLERTYPE_MASKS, normal=s.SAMPLERTYPE_NORMAL, move=s.SAMPLERTYPE_LINEAR_COLOR,
            turn=s.SAMPLERTYPE_LINEAR_COLOR).get(kind, s.SAMPLERTYPE_COLOR))


def parent(name, textures, two_sided=False, cut=False):
    """Material with the parameters Tint, Rough, Metal and the given textures."""
    path = f'{SHARED}/{name}'
    if assets.does_asset_exist(path):
        return assets.load_asset(path)
    m = asset(path, unreal.MaterialFactoryNew(), unreal.Material)
    m.set_editor_property('two_sided', two_sided)
    if cut:
        m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    g = Graph(m)
    tint, rough = g.colour('Tint', (1, 1, 1)), g.number('Rough', 1)
    if 'Color' in textures:
        t = g.picture('Color', textures['Color'], 'colour')
        g.out(g.two('Multiply', t, tint), E.MP_BASE_COLOR)
        if cut:
            # noise that the temporal smoothing turns into soft hair; a hard edge makes thick white spikes of it
            dither = g.node('MaterialFunctionCall')
            dither.set_material_function(unreal.load_asset('/Engine/Functions/Engine_MaterialFunctions02/Utility/DitherTemporalAA'))
            g.out(g.link(t, dither, 'Alpha Threshold', 'A'), E.MP_OPACITY_MASK)
    else:
        g.out(tint, E.MP_BASE_COLOR)
    if 'RoughMap' in textures:
        t = g.picture('RoughMap', textures['RoughMap'], 'number')
        n = g.node('Multiply')
        g.link(t, n, 'A', 'R')
        g.link(rough, n, 'B')
        g.out(n, E.MP_ROUGHNESS)
    else:
        g.out(rough, E.MP_ROUGHNESS)
    if 'Normal' in textures:
        g.out(g.picture('Normal', textures['Normal'], 'normal'), E.MP_NORMAL)
    g.out(g.number('Metal', 0), E.MP_METALLIC)
    edit.set_material_usage(m, unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH)
    edit.recompile_material(m)
    assets.save_loaded_asset(m, False)
    return m


def far_parent(move, turn, colour):
    path = SHARED + '/M_AnimalFar'
    if assets.does_asset_exist(path):
        return assets.load_asset(path)
    m = asset(path, unreal.MaterialFactoryNew(), unreal.Material)
    m.set_editor_property('tangent_space_normal', False)
    g = Graph(m)
    g.out(g.picture('Color', colour, 'colour'), E.MP_BASE_COLOR)
    g.out(g.number('Rough', .75), E.MP_ROUGHNESS)
    column = g.link(g.node('TextureCoordinate', coordinate_index=1), g.node('ComponentMask', r=True, g=False, b=False, a=False))
    # from the game: two rows and how far it is between them
    rows = [g.node('PerInstanceCustomData', data_index=i, const_default_value=v) for i, v in enumerate((.001, .001, 0))]
    first, second = (g.two('AppendVector', column, r) for r in rows[:2])

    def between(name, tex, kind):
        a, b = g.picture(name, tex, kind), g.picture(name, tex, kind)
        for t, uv in ((a, first), (b, second)):
            t.set_editor_property('mip_value_mode', unreal.TextureMipValueMode.TMVM_MIP_LEVEL)
            t.set_editor_property('const_mip_value', 0)
            g.link(uv, t, 'UVs')
        n = g.node('LinearInterpolate')
        g.link(a, n, 'A')
        g.link(b, n, 'B')
        return g.link(rows[2], n, 'Alpha')

    def to_world(n):
        return g.link(n, g.node('Transform', transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE,
                                transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD))
    low, high = g.number('MoveMin', -1), g.number('MoveMax', 1)
    metres = g.two('Add', g.two('Multiply', between('Move', move, 'move'), g.two('Subtract', high, low)), low)
    # metres with Y to the left -> centimetres with Y to the right
    g.out(to_world(g.two('Multiply', metres, g.node('Constant3Vector', constant=unreal.LinearColor(100, -100, 100, 0)))), E.MP_WORLD_POSITION_OFFSET)
    turned = g.two('Multiply', g.two('Subtract', between('Turn', turn, 'turn'), g.node('Constant', r=.5)),
                   g.node('Constant3Vector', constant=unreal.LinearColor(2, -2, 2, 0)))
    g.out(g.link(g.link(to_world(turned), g.node('VertexInterpolator')), g.node('Normalize')), E.MP_NORMAL)
    edit.set_material_usage(m, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    edit.recompile_material(m)
    assets.save_loaded_asset(m, False)
    return m


def instance(folder, name, parent_, textures, numbers, tint=None):
    mi = asset(f'{folder}/{name}', unreal.MaterialInstanceConstantFactoryNew(), unreal.MaterialInstanceConstant)
    edit.set_material_instance_parent(mi, parent_)
    for key, value in textures.items():
        edit.set_material_instance_texture_parameter_value(mi, key, value)
    for key, value in numbers.items():
        edit.set_material_instance_scalar_parameter_value(mi, key, value)
    if tint:
        edit.set_material_instance_vector_parameter_value(mi, 'Tint', unreal.LinearColor(*[linear(c) for c in tint], 1))
    edit.update_material_instance(mi)
    assets.save_loaded_asset(mi, False)
    return mi


def options():
    p = unreal.InterchangeGenericAssetsPipeline()
    p.material_pipeline.set_editor_property('import_materials', False)
    p.material_pipeline.texture_pipeline.set_editor_property('import_textures', False)
    p.mesh_pipeline.set_editor_property('build_nanite', False)
    p.mesh_pipeline.set_editor_property('collision', False)
    p.mesh_pipeline.set_editor_property('create_physics_asset', False)
    p.common_meshes_properties.set_editor_property('recompute_normals', False)
    p.common_meshes_properties.set_editor_property('use_full_precision_u_vs', True)
    p.animation_pipeline.set_editor_property('animation_range', unreal.InterchangeAnimationRange.ANIMATED)
    s = unreal.InterchangePipelineStackOverride()
    s.add_pipeline(p)
    return s


def of_kind(folder, kind):
    return [a for a in (assets.load_asset(p) for p in assets.list_assets(folder)) if isinstance(a, kind)]


def only(folder, kind, path):
    """The one asset of this kind, with our name."""
    found = of_kind(folder, kind)
    if len(found) != 1:
        raise RuntimeError(f'{folder}: need one {kind.__name__}, found {[a.get_name() for a in found]}')
    old = found[0].get_path_name().split('.')[0]
    if old != path and not assets.rename_asset(old, path):
        raise RuntimeError(f'could not rename {old} to {path}')
    return assets.load_asset(path)


def run(models, textures, name):
    low = name.lower()
    info = json.load(open(f'{textures}/info.json', encoding='utf-8'))
    folder = f'{ROOT}/{name}'
    # textures and materials are updated in place: the shared materials refer to them
    if assets.does_directory_exist(folder):
        for path in assets.list_assets(folder, recursive=False):
            if path.rsplit('/', 1)[1].startswith(('A_', 'SK_', 'SM_', 'SKEL_')):
                assets.delete_asset(path)
    if assets.does_directory_exist(folder + '/Import'):
        assets.delete_directory(folder + '/Import')

    kinds = dict(Normal='normal', Rough='number', Far_VATpos='move', Far_VATnrm='turn')
    pictures = {}
    for file in sorted(os.listdir(textures)):
        if file.startswith(f'T_{low}_') and file.endswith('.png'):
            key = file[len(f'T_{low}_'):-4]
            pictures[file] = texture(f'{textures}/{file}', folder + '/Textures', kinds.get(key, 'hair' if 'Hair' in key else 'colour'))
    log(f'{len(pictures)} textures')

    slots, variants = info['slots'], info['variants']
    skin = parent('M_AnimalSkin', dict(Color=pictures[slots['Fur']['color']], RoughMap=pictures[slots['Fur']['rough_map']],
                                       Normal=pictures[slots['Fur']['normal_map']]))
    some = pictures[slots['Eye']['color']]
    hair = parent('M_AnimalHair', dict(Color=pictures[slots['Hair']['color']]), True, True)
    plain, flat = parent('M_AnimalPart', dict(Color=some), True), parent('M_AnimalPlain', {}, True)

    def coat(slot, q, label):
        numbers = dict(Rough=1 if 'rough_map' in q else q.get('rough', .6), Metal=q.get('metal', 0))
        if 'rough_map' in q:
            return instance(folder, label, skin, dict(Color=pictures[q['color']], RoughMap=pictures[q['rough_map']], Normal=pictures[q['normal_map']]), numbers)
        if 'color' in q:
            return instance(folder, label, hair if q.get('alpha') else plain, dict(Color=pictures[q['color']]), numbers,
                            PALE_HAIR if slot == 'HairPale' else None)
        return instance(folder, label, flat, {}, numbers, q['rgb'])

    far = info['far']
    base = far_parent(pictures[f'T_{low}_Far_VATpos.png'], pictures[f'T_{low}_Far_VATnrm.png'], pictures[f'T_{low}_{list(variants)[0]}_Far.png'])
    coats, fars = {}, []
    for number, (variant, own) in enumerate(variants.items()):
        for slot, q in slots.items():
            if slot in own or slot == 'Skin':
                q = dict(q, color=own[slot]) if slot in own else dict(q, rgb=info['skin_rgb'][variant])
                mi = coat(slot, q, f'MI_{name}_{variant}_{slot}')
            elif number == 0:
                mi = coat(slot, q, f'MI_{name}_{slot}')
            else:
                continue
            coats.setdefault(slot, mi)
        fars.append(instance(folder, f'MI_{name}_{variant}_Far', base, dict(
            Color=pictures[f'T_{low}_{variant}_Far.png'], Move=pictures[f'T_{low}_Far_VATpos.png'], Turn=pictures[f'T_{low}_Far_VATnrm.png']),
            dict(MoveMin=far['offset_min'], MoveMax=far['offset_max'], Rough=.75)))

    # near version, motions, middle version
    import_task(f'{models}/{low}.glb', folder + '/Import', '', options())
    for clip in of_kind(folder + '/Import', unreal.AnimSequence):
        key = next((k for k in info['motions'] if clip.get_name().endswith('_' + k)), None)
        if not key:
            raise RuntimeError('unknown motion ' + clip.get_name())
        seconds = clip.get_play_length()
        log(f'motion {key}: {seconds:.3f} s, wanted {info["motions"][key]["seconds"]}')
        assets.rename_asset(clip.get_path_name().split('.')[0], f'{folder}/A_{name}_{key}')
    only(folder + '/Import', unreal.Skeleton, f'{folder}/SKEL_{name}')
    mesh = only(folder + '/Import', unreal.SkeletalMesh, f'{folder}/SK_{name}')
    sub = unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem)
    log(f'middle version: LOD {sub.import_lod(mesh, 1, f"{models}/{low}_mid.glb")}')

    def slot_of(material):
        label = str(material.get_editor_property('material_slot_name')).split('_')
        return next((p for p in reversed(label) if p in slots), None)
    materials = []
    for material in mesh.get_editor_property('materials'):
        slot = slot_of(material)
        if not slot:
            raise RuntimeError(f'unknown material slot {material.get_editor_property("material_slot_name")}')
        materials.append(unreal.SkeletalMaterial(material_interface=coats[slot], material_slot_name=slot))
    mesh.set_editor_property('materials', materials)
    bounds = mesh.get_bounds()
    log(f'near: slots {[str(m.get_editor_property("material_slot_name")) for m in materials]}, LODs {sub.get_lod_count(mesh)}, '
        f'points {[sub.get_num_verts(mesh, i) for i in range(sub.get_lod_count(mesh))]}, middle {bounds.origin}, half {bounds.box_extent}')

    # far version
    import_task(f'{models}/{low}_far.glb', folder + '/Import', '', options())
    mesh = only(folder + '/Import', unreal.StaticMesh, f'{folder}/SM_{name}Far')
    mesh.set_material(0, fars[0])
    for side in ('positive_bounds_extension', 'negative_bounds_extension'):
        mesh.set_editor_property(side, unreal.Vector(60, 60, 60))
    box = mesh.get_bounding_box()
    log(f'far: {mesh.get_num_triangles(0)} triangles, UV sets {unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem).get_num_uv_channels(mesh, 0)}, from {box.min} to {box.max}')
    for path in assets.list_assets(folder):
        assets.save_asset(path, False)
    left = assets.list_assets(folder + '/Import')
    log(f'left over: {list(left)}')
    if assets.does_directory_exist(folder + '/Import') and not [a for a in left if not isinstance(assets.load_asset(a), unreal.ObjectRedirector)]:
        assets.delete_directory(folder + '/Import')


class Job:
    """Waits for the editor to be ready, imports, and quits."""

    def __init__(self, *what):
        self.what, self.frame = what, 0
        self.handle = unreal.register_slate_post_tick_callback(self.tick)

    def tick(self, _):
        self.frame += 1
        if self.frame != 5:
            if self.frame > 60:
                unreal.unregister_slate_post_tick_callback(self.handle)
                unreal.SystemLibrary.quit_editor()
            return
        try:
            run(*self.what)
            log('done')
        except Exception as error:
            unreal.log_error(f'HOAMAT failed: {error}')


if __name__ == '__main__':
    job = Job(os.environ['HOAMAT_ANIMAL_MODELS'], os.environ['HOAMAT_ANIMAL_TEXTURES'], os.environ['HOAMAT_ANIMAL'])
