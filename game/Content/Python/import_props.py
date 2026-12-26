"""Import build/<area>/props/ into the area's map. Run with tools/import-props.ps1.

Run it after import_area.py. A second run replaces only the actors with the tag HoamatProps and the
generated prop assets. Materials are created once and then kept.

Night switch: the parameter "Night" of MPC_PropLights (0 day, 1 night) turns all street lamps on and off.
At runtime set it with "Set Scalar Parameter Value" on that collection.
"""
import json
import os

import unreal

ROOT = '/Game/Hoamat/World/Props'
MATERIALS, GENERATED = ROOT + '/Materials', ROOT + '/Generated'
TEXTURES = GENERATED + '/Textures'
TAG = 'HoamatProps'
assets = unreal.EditorAssetLibrary
edit = unreal.MaterialEditingLibrary
Prop = unreal.MaterialProperty

# colour (linear), roughness, metallic, colour variation, noise size in cm
SURFACES = dict(
    MI_PropGalvanised=((.48, .5, .51), .48, 1, .3, 6),
    MI_PropPaintDark=((.022, .028, .027), .4, .3, .25, 12),
    MI_PropPaintGrey=((.11, .12, .13), .35, .4, .1, 20),
    MI_PropPlasticWhite=((.68, .68, .66), .45, 0, .15, 9),
    MI_PropPlasticBlack=((.014, .014, .015), .5, 0, .2, 9),
    MI_PropReflectorRed=((.55, .015, .01), .16, .7, .1, 1),
    MI_PropReflectorWhite=((.75, .76, .74), .14, .8, .1, 1),
    MI_PropSignBack=((.22, .23, .24), .4, .8, .15, 15),
    MI_PropPorphyryRed=((.064, .042, .040), .9, 0, .8, 16),
    MI_PropPorphyryViolet=((.060, .050, .057), .9, 0, .75, 13),
    MI_PropPorphyryGrey=((.066, .061, .060), .92, 0, .7, 15),
    MI_PropPorphyryLichen=((.12, .125, .10), .95, 0, .9, 6),
    MI_PropRailSteel=((.42, .44, .45), .5, 1, .3, 6),
    MI_PropEarth=((.05, .045, .022), .97, 0, .8, 14),
    MI_PropWood=((.085, .052, .03), .8, 0, .7, 4),
    MI_PropCeramic=((.09, .05, .03), .15, 0, .1, 5))

# simple collision: boxes as (centre, size) in cm; x to the road, y along the road, z up
POSTS = {'SM_Prop_Pole': [((0, 0, 390), (24, 24, 780))],
         'SM_Prop_Delineator': [((0, 0, 52), (12, 13, 105))],
         'SM_Prop_RailBeam': [((3, 0, 60), (11, 200, 31))],
         'SM_Prop_RailPost': [((-11, 0, 35), (6, 10, 76))]}


def log(text):
    unreal.log('HOAMAT ' + text)


def create(name, folder, cls, factory):
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, cls, factory)


def node(material, cls, x=-600, y=0, **props):
    n = edit.create_material_expression(material, cls, x, y)
    for key, value in props.items():
        n.set_editor_property(key, value)
    return n


def link(a, b, pin=''):
    edit.connect_material_expressions(a, '', b, pin)


def finish(material, instanced=True):
    if instanced:
        for usage in (unreal.MaterialUsage.MATUSAGE_NANITE, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES):
            edit.set_material_usage(material, usage)
    edit.recompile_material(material)
    assets.save_loaded_asset(material)
    return material


def night_collection():
    path = MATERIALS + '/MPC_PropLights'
    if assets.does_asset_exist(path):
        return assets.load_asset(path)
    mpc = create('MPC_PropLights', MATERIALS, unreal.MaterialParameterCollection,
                 unreal.MaterialParameterCollectionFactoryNew())
    p = unreal.CollectionScalarParameter()
    p.set_editor_property('parameter_name', 'Night')
    p.set_editor_property('default_value', 0.)
    mpc.set_editor_property('scalar_parameters', [p])
    assets.save_loaded_asset(mpc)
    return mpc


def master_surface():
    path = MATERIALS + '/M_PropSurface'
    if assets.does_asset_exist(path):
        return assets.load_asset(path)
    m = create('M_PropSurface', MATERIALS, unreal.Material, unreal.MaterialFactoryNew())
    colour = node(m, unreal.MaterialExpressionVectorParameter, -900, -200, parameter_name='Color')
    params = {}
    for i, name in enumerate(('Roughness', 'Metallic', 'Variation', 'Grain')):
        params[name] = node(m, unreal.MaterialExpressionScalarParameter, -900, i * 120,
                            parameter_name=name, default_value=.5)
    world = node(m, unreal.MaterialExpressionWorldPosition, -1400, 500)
    fine = node(m, unreal.MaterialExpressionDivide, -1150, 500)
    link(world, fine, 'A')
    link(params['Grain'], fine, 'B')
    noise = node(m, unreal.MaterialExpressionNoise, -900, 500, scale=1., levels=4, output_min=-.5, output_max=.5,
                 noise_function=unreal.NoiseFunction.NOISEFUNCTION_GRADIENT_ALU)
    link(fine, noise, 'Position')
    swing = node(m, unreal.MaterialExpressionMultiply, -600, 400)
    link(noise, swing, 'A')
    link(params['Variation'], swing, 'B')
    one = node(m, unreal.MaterialExpressionAdd, -450, 400, const_b=1.)
    link(swing, one, 'A')
    base = node(m, unreal.MaterialExpressionMultiply, -250, -200)
    link(colour, base, 'A')
    link(one, base, 'B')
    wear = node(m, unreal.MaterialExpressionMultiply, -600, 650, const_b=.3)
    link(noise, wear, 'A')
    rough = node(m, unreal.MaterialExpressionAdd, -250, 50)
    link(params['Roughness'], rough, 'A')
    link(wear, rough, 'B')
    # patches of rust: large noise, only where the parameter Rust is above 0
    amount = node(m, unreal.MaterialExpressionScalarParameter, -900, 800, parameter_name='Rust', default_value=0.)
    wide = node(m, unreal.MaterialExpressionDivide, -1150, 900, const_b=55.)
    link(world, wide, 'A')
    patches = node(m, unreal.MaterialExpressionNoise, -900, 900, scale=1., levels=3, output_min=0., output_max=1.,
                   noise_function=unreal.NoiseFunction.NOISEFUNCTION_GRADIENT_ALU)
    link(wide, patches, 'Position')
    edge = node(m, unreal.MaterialExpressionSmoothStep, -600, 900, const_min=.56, const_max=.78)
    link(patches, edge, 'Value')
    rust = node(m, unreal.MaterialExpressionMultiply, -450, 850)
    link(edge, rust, 'A')
    link(amount, rust, 'B')
    brown = node(m, unreal.MaterialExpressionConstant3Vector, -450, 700,
                 constant=unreal.LinearColor(.13, .048, .018, 1))
    for before, after, prop, y in ((base, brown, Prop.MP_BASE_COLOR, -200),
                                   (rough, node(m, unreal.MaterialExpressionConstant, -450, 1000, r=.85),
                                    Prop.MP_ROUGHNESS, 50),
                                   (params['Metallic'], node(m, unreal.MaterialExpressionConstant, -450, 1100, r=.15),
                                    Prop.MP_METALLIC, 250)):
        mix = node(m, unreal.MaterialExpressionLinearInterpolate, -100, y)
        link(before, mix, 'A')
        link(after, mix, 'B')
        link(rust, mix, 'Alpha')
        edit.connect_material_property(mix, '', prop)
    return finish(m)


def master_sign():
    path = MATERIALS + '/M_PropSign'
    if assets.does_asset_exist(path):
        return assets.load_asset(path)
    m = create('M_PropSign', MATERIALS, unreal.Material, unreal.MaterialFactoryNew())
    face = node(m, unreal.MaterialExpressionTextureSampleParameter2D, parameter_name='Face',
                texture=assets.load_asset('/Engine/EngineResources/WhiteSquareTexture'))
    rough = node(m, unreal.MaterialExpressionConstant, -300, 300, r=.32)
    edit.connect_material_property(face, 'RGB', Prop.MP_BASE_COLOR)
    edit.connect_material_property(rough, '', Prop.MP_ROUGHNESS)
    return finish(m)


def glow_material(name, spec, mpc):
    """A surface that shines at night, for example the reflector of an indirect lamp."""
    path = f'{MATERIALS}/{name}'
    if not assets.does_asset_exist(path):
        m = create(name, MATERIALS, unreal.Material, unreal.MaterialFactoryNew())
        base = node(m, unreal.MaterialExpressionConstant3Vector, constant=unreal.LinearColor(*spec['colour'], 1))
        night = node(m, unreal.MaterialExpressionCollectionParameter, -900, 300, collection=mpc, parameter_name='Night')
        glow = node(m, unreal.MaterialExpressionConstant3Vector, -900, 450,
                    constant=unreal.LinearColor(*spec['emissive'], 1))
        light = node(m, unreal.MaterialExpressionMultiply, -500, 300)
        link(night, light, 'A')
        link(glow, light, 'B')
        edit.connect_material_property(base, '', Prop.MP_BASE_COLOR)
        edit.connect_material_property(light, '', Prop.MP_EMISSIVE_COLOR)
        for key, prop, y in (('roughness', Prop.MP_ROUGHNESS, 150), ('metallic', Prop.MP_METALLIC, 600)):
            edit.connect_material_property(node(m, unreal.MaterialExpressionConstant, -300, y, r=spec[key]), '', prop)
        finish(m)
    return assets.load_asset(path)


def lamp_materials(mpc):
    lens_path, function_path = MATERIALS + '/MI_PropLampLens', MATERIALS + '/M_PropLampFunction'
    if not assets.does_asset_exist(MATERIALS + '/M_PropLamp'):
        m = create('M_PropLamp', MATERIALS, unreal.Material, unreal.MaterialFactoryNew())
        base = node(m, unreal.MaterialExpressionConstant3Vector, constant=unreal.LinearColor(.55, .55, .5, 1))
        night = node(m, unreal.MaterialExpressionCollectionParameter, -900, 300, collection=mpc,
                     parameter_name='Night')
        glow = node(m, unreal.MaterialExpressionConstant3Vector, -900, 450,
                    constant=unreal.LinearColor(9, 7.2, 5.2, 1))
        light = node(m, unreal.MaterialExpressionMultiply, -500, 300)
        link(night, light, 'A')
        link(glow, light, 'B')
        rough = node(m, unreal.MaterialExpressionConstant, -300, 150, r=.2)
        edit.connect_material_property(base, '', Prop.MP_BASE_COLOR)
        edit.connect_material_property(rough, '', Prop.MP_ROUGHNESS)
        edit.connect_material_property(light, '', Prop.MP_EMISSIVE_COLOR)
        finish(m)
    if not assets.does_asset_exist(lens_path):
        instance('MI_PropLampLens', MATERIALS, assets.load_asset(MATERIALS + '/M_PropLamp'))
    if not assets.does_asset_exist(function_path):
        m = create('M_PropLampFunction', MATERIALS, unreal.Material, unreal.MaterialFactoryNew())
        m.set_editor_property('material_domain', unreal.MaterialDomain.MD_LIGHT_FUNCTION)
        night = node(m, unreal.MaterialExpressionCollectionParameter, collection=mpc, parameter_name='Night')
        edit.connect_material_property(night, '', Prop.MP_EMISSIVE_COLOR)
        finish(m, instanced=False)
    return assets.load_asset(function_path)


def glass_material(mpc):
    """Lightly frosted lantern glass that glows a little at night."""
    path = MATERIALS + '/MI_PropLampGlass'
    if not assets.does_asset_exist(path):
        m = create('M_PropGlass', MATERIALS, unreal.Material, unreal.MaterialFactoryNew())
        m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
        m.set_editor_property('translucency_lighting_mode',
                              unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
        m.set_editor_property('two_sided', True)
        base = node(m, unreal.MaterialExpressionConstant3Vector, constant=unreal.LinearColor(.7, .72, .72, 1))
        night = node(m, unreal.MaterialExpressionCollectionParameter, -900, 300, collection=mpc,
                     parameter_name='Night')
        glow = node(m, unreal.MaterialExpressionConstant3Vector, -900, 450,
                    constant=unreal.LinearColor(.9, .72, .52, 1))
        light = node(m, unreal.MaterialExpressionMultiply, -500, 300)
        link(night, light, 'A')
        link(glow, light, 'B')
        edit.connect_material_property(base, '', Prop.MP_BASE_COLOR)
        edit.connect_material_property(light, '', Prop.MP_EMISSIVE_COLOR)
        for value, prop, y in ((.28, Prop.MP_OPACITY, 600), (.32, Prop.MP_ROUGHNESS, 150)):
            edit.connect_material_property(node(m, unreal.MaterialExpressionConstant, -300, y, r=value), '', prop)
        edit.set_material_usage(m, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
        edit.recompile_material(m)
        assets.save_loaded_asset(m)
        assets.save_loaded_asset(instance('MI_PropLampGlass', MATERIALS, m))
    return assets.load_asset(path)


def instance(name, folder, parent):
    path = f'{folder}/{name}'
    mi = assets.load_asset(path) if assets.does_asset_exist(path) else create(
        name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    edit.set_material_instance_parent(mi, parent)
    return mi


def materials(source, extra):
    """All materials by the slot names of the meshes."""
    mpc = night_collection()
    function = lamp_materials(mpc)
    surface = master_surface()
    out = {'MI_PropLampLens': assets.load_asset(MATERIALS + '/MI_PropLampLens'),
           'MI_PropLampGlass': glass_material(mpc)}
    surfaces = dict(SURFACES)
    for name, spec in extra.items():
        if 'emissive' in spec:
            out[name] = glow_material(name, spec, mpc)
        else:
            surfaces[name] = (spec['colour'], spec['roughness'], spec['metallic'], .1, 20)
    for name, (rgb, rough, metal, variation, grain) in surfaces.items():
        path = f'{MATERIALS}/{name}'
        if not assets.does_asset_exist(path):
            mi = instance(name, MATERIALS, surface)
            edit.set_material_instance_vector_parameter_value(mi, 'Color', unreal.LinearColor(*rgb, 1))
            for key, value in zip(('Roughness', 'Metallic', 'Variation', 'Grain'), (rough, metal, variation, grain)):
                edit.set_material_instance_scalar_parameter_value(mi, key, value)
            if name == 'MI_PropRailSteel':
                edit.set_material_instance_scalar_parameter_value(mi, 'Rust', .75)
            assets.save_loaded_asset(mi)
        out[name] = assets.load_asset(path)
    sign = master_sign()
    tasks = []
    for file in sorted(os.listdir(source + '/textures')):
        tasks.append(task(f'{source}/textures/{file}', TEXTURES))
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    for t in tasks:
        name = os.path.splitext(os.path.basename(t.filename))[0]
        texture = assets.load_asset(f'{TEXTURES}/{name}')
        key = 'MI_PropSign_' + name[len('T_PropSign_'):]
        mi = instance(key, GENERATED, sign)
        edit.set_material_instance_texture_parameter_value(mi, 'Face', texture)
        assets.save_loaded_asset(mi)
        out[key] = mi
    return out, mpc, function


def task(filename, folder, options=None):
    t = unreal.AssetImportTask()
    t.filename, t.destination_path = filename, folder
    t.automated = t.replace_existing = True
    t.save = True
    if options:
        t.options = options
    return t


def collision(mesh, name, data):
    depths = data['wallDepths']
    boxes = POSTS.get(name, [])
    if name in data['collision']:       # from metres with y up
        boxes = [[[v[i] * 100 for i in (0, 2, 1)] for v in box] for box in data['collision'][name]]
    if name.startswith('SM_Prop_Wall'):
        d = depths[int(name[len('SM_Prop_Wall')])] * 100      # the pivot is on the crest
        boxes = [((-24, 0, -d / 2), (55, 200, d))]
    elif name.startswith('SM_Prop_Sign'):      # the posts
        across = 45 if 'Town' in name else 50 if 'Dir' in name else 0
        boxes = [((0 if 'Chevron' in name else -6, y, 100), (8, 8, 200)) for y in sorted({-across, across})]
    elements = []
    for centre, size in boxes:
        box = unreal.KBoxElem()
        box.set_editor_property('center', unreal.Vector(*centre))
        for axis, length in zip('xyz', size):
            box.set_editor_property(axis, length)
        elements.append(box)
    body = mesh.get_editor_property('body_setup')
    agg = body.get_editor_property('agg_geom')
    agg.set_editor_property('box_elems', elements)
    body.set_editor_property('agg_geom', agg)


def import_meshes(source, data, mats):
    names = data['meshes']
    pipeline = unreal.InterchangeGenericAssetsPipeline()
    pipeline.material_pipeline.set_editor_property('import_materials', False)
    pipeline.material_pipeline.texture_pipeline.set_editor_property('import_textures', False)
    pipeline.mesh_pipeline.set_editor_property('collision', False)
    stack = unreal.InterchangePipelineStackOverride()
    stack.add_pipeline(pipeline)
    for nanite in (True, False):      # glass cannot use Nanite
        pipeline.mesh_pipeline.set_editor_property('build_nanite', nanite)
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(
            [task(f'{source}/meshes/{name}.glb', GENERATED, stack) for name in names if name.endswith('Glass') != nanite])
    found = {}
    for path in assets.list_assets(GENERATED):
        asset = assets.load_asset(path)
        if isinstance(asset, unreal.StaticMesh):
            found[asset.get_name()] = asset
    for name in names:
        mesh = found.get(name)
        if not mesh:
            raise RuntimeError('mesh was not imported: ' + name)
        for i, slot in enumerate(mesh.get_editor_property('static_materials')):
            key = str(slot.get_editor_property('imported_material_slot_name'))
            if key not in mats:
                key = str(slot.get_editor_property('material_slot_name'))
            mesh.set_material(i, mats[key])
        if name.endswith('Glass'):
            settings = mesh.get_editor_property('nanite_settings')
            settings.set_editor_property('enabled', False)
            mesh.set_editor_property('nanite_settings', settings)
        collision(mesh, name, data)
        assets.save_loaded_asset(mesh)
    return found


def remove_old(actors, tiles=None):
    """Destroy the props of the last run, or of the named tiles, also those that World Partition has not loaded."""
    def mine(label):
        return label.startswith(('Props_', 'PropLights_')) and (tiles is None or label.split('_', 1)[1] in tiles)

    partition = unreal.WorldPartitionBlueprintLibrary
    descs = partition.get_actor_descs()
    if isinstance(descs, tuple):
        descs = descs[-1]
    ours = [d.guid for d in descs or [] if mine(str(d.label))]
    if ours:
        partition.load_actors(ours)
    old = [a for a in actors.get_all_level_actors() if a.actor_has_tag(TAG) and (tiles is None or mine(a.get_actor_label()))]
    for a in old:
        actors.destroy_actor(a)
    log(f'removed {len(old)} old prop actors')


def remove_unused(used):
    """Delete generated meshes, sign materials and textures that this run did not make."""
    used |= {name.replace('MI_PropSign_', 'T_PropSign_') for name in used}
    for asset in assets.list_assets(GENERATED):
        path, name = asset.split('.')
        if name not in used:
            assets.delete_asset(path)


def container(actors, label, at):
    a = actors.spawn_actor_from_class(unreal.StaticMeshActor, at)
    a.set_actor_label(label)
    a.set_folder_path('Generated/Props')
    a.tags = [TAG]
    return a


def add_component(actor, cls):
    system = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    root = system.k2_gather_subobject_data_for_instance(actor)[0]
    handle, reason = system.add_new_subobject(unreal.AddNewSubobjectParams(parent_handle=root, new_class=cls))
    data = unreal.SubobjectDataBlueprintFunctionLibrary.get_data(handle)
    component = unreal.SubobjectDataBlueprintFunctionLibrary.get_associated_object(data)
    if not component:
        raise RuntimeError(f'could not add a component: {reason}')
    return component


def transform(item):
    x, y, z, fx, fz, lx, ly, lz, scale = item
    rotation = unreal.MathLibrary.make_rot_from_xy(unreal.Vector(fx, fz, 0), unreal.Vector(lx, lz, ly))
    return unreal.Transform(unreal.Vector(x * 100, z * 100, y * 100), rotation, unreal.Vector(1, scale, 1))


def place(actors, data, meshes):
    total = 0
    for tile, groups in sorted(data['tiles'].items()):
        first = next(iter(groups.values()))[0]
        actor = container(actors, 'Props_' + tile, unreal.Vector(first[0] * 100, first[2] * 100, first[1] * 100))
        for name, items in sorted(groups.items()):
            c = add_component(actor, unreal.InstancedStaticMeshComponent)
            c.set_editor_property('static_mesh', meshes[name])
            c.set_editor_property('mobility', unreal.ComponentMobility.STATIC)
            c.add_instances([transform(i) for i in items], False, True)
            total += c.get_instance_count()
    return total


def lights(actors, data, function):
    total = 0
    for tile, items in sorted(data['lights'].items()):
        first = items[0]
        actor = container(actors, 'PropLights_' + tile, unreal.Vector(first[1] * 100, first[3] * 100, first[2] * 100))
        for kind, x, y, z, ax, ay, az in items:
            k = data['lightKinds'][kind]
            c = add_component(actor, unreal.SpotLightComponent)
            for key, value in (('mobility', unreal.ComponentMobility.MOVABLE),
                               ('intensity_units', unreal.LightUnits.LUMENS), ('intensity', float(k['lumens'])),
                               ('attenuation_radius', k['radius'] * 100.), ('outer_cone_angle', float(k['cone'])),
                               ('inner_cone_angle', k['cone'] * .5), ('cast_shadows', False),
                               ('source_radius', 10.), ('light_function_material', function),
                               ('max_draw_distance', data['lamp']['drawDistance'] * 100.),
                               ('max_distance_fade_range', 4000.)):
                c.set_editor_property(key, value)
            c.set_light_color(unreal.LinearColor(*data['lamp']['colour'], 1), False)
            c.set_world_location_and_rotation(unreal.Vector(x * 100, z * 100, y * 100),
                                              unreal.MathLibrary.make_rot_from_x(unreal.Vector(ax, az, ay)), False, False)
            total += 1
    return total


def place_again(path, data, tiles):
    """Places only the named tiles again, with the meshes and materials that are in the project."""
    meshes = {name: assets.load_asset(f'{GENERATED}/{name}') for name in data['meshes']}
    function = assets.load_asset(MATERIALS + '/M_PropLampFunction')
    if not function or not all(meshes.values()):
        raise RuntimeError('a mesh or material is missing. Import all props first.')
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).load_level(path)
    remove_old(actors, tiles)
    part = dict(data, **{key: {k: v for k, v in data[key].items() if k in tiles} for key in ('tiles', 'lights')})
    log(f'placed {place(actors, part, meshes)} instances in {len(part["tiles"])} tiles')
    log(f'placed {lights(actors, part, function)} lights in {len(part["lights"])} tiles')


def run(source, night, tiles=None):
    data = json.load(open(source + '/placement.json', encoding='utf-8'))
    area = json.load(open(source + '/../area.json'))
    home = f"/Game/Hoamat/Test/{area['id']}" if area.get('test') else '/Game/Hoamat'
    global GENERATED, TEXTURES
    if area.get('test'):
        GENERATED = home + '/World/Props/Generated'
        TEXTURES = GENERATED + '/Textures'
    path = home + '/Maps/L_' + ''.join(part.capitalize() for part in area['id'].split('-'))
    if not assets.does_asset_exist(path):
        raise RuntimeError(path + ' is missing. Run tools/import-area.ps1 first.')
    if tiles is not None:
        return place_again(path, data, tiles)
    mats, mpc, function = materials(source, data['materials'])
    meshes = import_meshes(source, data, mats)
    log(f'imported {len(data["meshes"])} meshes')
    value = data['lamp']['nightAtImport'] or night
    parameters = mpc.get_editor_property('scalar_parameters')
    night_value = parameters[0].copy()
    night_value.set_editor_property('default_value', 1. if value else 0.)
    mpc.set_editor_property('scalar_parameters', [night_value])
    assets.save_loaded_asset(mpc)

    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    levels.load_level(path)
    remove_old(actors)
    remove_unused(set(data['meshes']) | set(mats))
    log(f'placed {place(actors, data, meshes)} instances')
    log(f'placed {lights(actors, data, function)} lights')


class Job:
    """Runs the import a few frames after start, then saves and quits."""

    def __init__(self, source):
        self.source, self.frame = source, 0
        self.handle = unreal.register_slate_post_tick_callback(self.tick)

    def tick(self, _):
        self.frame += 1
        try:
            if self.frame == 5:
                only = os.environ.get('HOAMAT_ONLY')
                run(self.source, os.environ.get('HOAMAT_NIGHT') == '1', set(json.load(open(only))) if only else None)
            elif self.frame == 60:
                if not unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True):
                    raise RuntimeError('saving failed')
                log('done')
                self.quit()
        except Exception as error:
            import traceback
            unreal.log_error(f'HOAMAT failed: {error} {traceback.format_exc()}')
            self.quit()

    def quit(self):
        unreal.unregister_slate_post_tick_callback(self.handle)
        unreal.SystemLibrary.quit_editor()


if __name__ == '__main__':
    job = Job(os.environ['HOAMAT_PROPS'])
