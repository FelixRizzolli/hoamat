"""Build the vehicle assets from vehicles.json and the meshes of tools/vehicles/models.py.

A vehicle with a "model" entry (a .glb or .fbx, path from the repository root) takes its meshes from
that file instead; see docs/asset-guidelines.md. Run with tools/import-vehicles.ps1. Everything is updated in place: materials, meshes, wheel
classes, one data asset per vehicle and the catalog the game reads.
"""
import json
import math
import os

import unreal

ROOT = '/Game/Hoamat/Vehicles'
MATERIALS = ROOT + '/Materials'
CONFIG = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'vehicles.json')

assets = unreal.EditorAssetLibrary
edit = unreal.MaterialEditingLibrary

REPOSITORY = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../..'))
# mesh names a model may hold, and whether each is needed
PARTS = dict(Body=True, Glass=False, Interior=False, Badges=False, WheelFL=True, WheelFR=True, WheelRL=True, WheelRR=True)

# slot name: colour, roughness, metallic, glow
SURFACES = dict(
    Rubber=((.014, .014, .014), .88, 0, 0),
    Plastic=((.011, .011, .012), .65, 0, 0),
    Trim=((.005, .005, .006), .2, 0, 0),
    Liner=((.006, .006, .006), .9, 0, 0),
    Chrome=((.72, .72, .73), .12, 1, 0),
    Rim=((.42, .43, .45), .3, 1, 0),
    LampClear=((.8, .82, .85), .08, .35, 0),
    LampRed=((.32, .004, .004), .08, .3, .2),
    LampAmber=((.65, .2, .004), .1, .3, 0),
    Plate=((.72, .72, .70), .4, 0, 0),
    Interior=((.035, .033, .032), .8, 0, 0),
    Cloth=((.028, .03, .034), .95, 0, 0),
)
# see-through materials, slot name: colour, roughness, opacity
CLEAR = dict(
    Glass=((.012, .02, .024), .02, .42),
    Lens=((.55, .6, .65), .02, .16),
)


def log(text):
    unreal.log('HOAMAT ' + text)


def asset(path, factory, kind):
    """Load an asset, or create it."""
    if assets.does_asset_exist(path):
        return assets.load_asset(path)
    folder, name = path.rsplit('/', 1)
    made = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, kind, factory)
    if not made:
        raise RuntimeError('could not create ' + path)
    return made


def parameter(material, kind, name, default, y):
    node = edit.create_material_expression(material, kind, -500, y)
    node.set_editor_property('parameter_name', name)
    node.set_editor_property('default_value', default)
    return node


def parent_material(name, clear_coat):
    path = f'{MATERIALS}/{name}'
    if assets.does_asset_exist(path):
        return assets.load_asset(path)
    m = asset(path, unreal.MaterialFactoryNew(), unreal.Material)
    if clear_coat:
        m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_CLEAR_COAT)
    vector, scalar = unreal.MaterialExpressionVectorParameter, unreal.MaterialExpressionScalarParameter
    colour = parameter(m, vector, 'Color', unreal.LinearColor(.5, .5, .5, 1), 0)
    edit.connect_material_property(colour, '', unreal.MaterialProperty.MP_BASE_COLOR)
    for i, (key, value, to) in enumerate((('Roughness', .5, unreal.MaterialProperty.MP_ROUGHNESS),
                                          ('Metallic', 0., unreal.MaterialProperty.MP_METALLIC))):
        edit.connect_material_property(parameter(m, scalar, key, value, 250 + i * 120), '', to)
    glow = edit.create_material_expression(m, unreal.MaterialExpressionMultiply, -200, 500)
    edit.connect_material_expressions(colour, '', glow, 'A')
    edit.connect_material_expressions(parameter(m, scalar, 'Glow', 0., 560), '', glow, 'B')
    edit.connect_material_property(glow, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    edit.set_material_usage(m, unreal.MaterialUsage.MATUSAGE_NANITE)
    edit.recompile_material(m)
    assets.save_loaded_asset(m)
    return m


def glass_material():
    path = MATERIALS + '/M_VehicleGlass'
    if assets.does_asset_exist(path):
        return assets.load_asset(path)
    m = asset(path, unreal.MaterialFactoryNew(), unreal.Material)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('two_sided', True)
    m.set_editor_property('translucency_lighting_mode',
                          unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    colour = parameter(m, unreal.MaterialExpressionVectorParameter, 'Color', unreal.LinearColor(.1, .1, .1, 1), 0)
    edit.connect_material_property(colour, '', unreal.MaterialProperty.MP_BASE_COLOR)
    for i, (key, to) in enumerate((('Roughness', unreal.MaterialProperty.MP_ROUGHNESS),
                                   ('Opacity', unreal.MaterialProperty.MP_OPACITY))):
        node = parameter(m, unreal.MaterialExpressionScalarParameter, key, .3, 250 + i * 120)
        edit.connect_material_property(node, '', to)
    edit.recompile_material(m)
    assets.save_loaded_asset(m)
    return m


def clear_instance(name, parent, colour, roughness, opacity):
    mi = asset(f'{MATERIALS}/{name}', unreal.MaterialInstanceConstantFactoryNew(), unreal.MaterialInstanceConstant)
    edit.set_material_instance_parent(mi, parent)
    edit.set_material_instance_vector_parameter_value(mi, 'Color', unreal.LinearColor(*colour, 1))
    edit.set_material_instance_scalar_parameter_value(mi, 'Roughness', roughness)
    edit.set_material_instance_scalar_parameter_value(mi, 'Opacity', opacity)
    edit.update_material_instance(mi)
    assets.save_loaded_asset(mi, False)
    return mi


def instance(name, parent, colour, roughness, metallic, glow=0.):
    mi = asset(f'{MATERIALS}/{name}', unreal.MaterialInstanceConstantFactoryNew(), unreal.MaterialInstanceConstant)
    edit.set_material_instance_parent(mi, parent)
    edit.set_material_instance_vector_parameter_value(mi, 'Color', unreal.LinearColor(*colour, 1))
    for key, value in (('Roughness', roughness), ('Metallic', metallic), ('Glow', glow)):
        edit.set_material_instance_scalar_parameter_value(mi, key, value)
    edit.update_material_instance(mi)
    assets.save_loaded_asset(mi, False)
    return mi


def import_files(files, folder, nanite, materials_too=False):
    pipeline = unreal.InterchangeGenericAssetsPipeline()
    pipeline.material_pipeline.set_editor_property('import_materials', materials_too)
    pipeline.material_pipeline.texture_pipeline.set_editor_property('import_textures', materials_too)
    pipeline.mesh_pipeline.set_editor_property('build_nanite', nanite)
    pipeline.mesh_pipeline.set_editor_property('collision', False)
    stack = unreal.InterchangePipelineStackOverride()
    stack.add_pipeline(pipeline)
    tasks = []
    for name in files:
        task = unreal.AssetImportTask()
        task.filename = name
        task.destination_path = folder
        task.automated = task.replace_existing = True
        task.save = False
        task.options = stack
        tasks.append(task)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    found = {}
    for path in assets.list_assets(folder):
        loaded = assets.load_asset(path)
        if isinstance(loaded, unreal.StaticMesh):
            found[loaded.get_name()] = loaded
    return found


def dress(mesh, materials, keep_others):
    """Give every slot the game material of its name."""
    for i, slot in enumerate(mesh.static_materials):
        name = str(slot.material_slot_name)
        if name in materials:
            mesh.set_material(i, materials[name])
        elif not keep_others:
            raise RuntimeError(f'{mesh.get_name()}: unknown material slot {name}')
    assets.save_loaded_asset(mesh, False)


def generated_meshes(key, source, folder, materials):
    found = {}
    for nanite, parts in ((False, ['Glass']), (True, [p for p in PARTS if p not in ('Glass', 'Badges')])):
        found.update(import_files([f'{source}/SM_{key}{part}.glb' for part in parts],
                                  folder + '/Generated', nanite))
    meshes = {}
    for part, needed in PARTS.items():
        meshes[part] = found.get(f'SM_{key}{part}')
        if meshes[part]:
            dress(meshes[part], materials, False)
        elif needed:
            raise RuntimeError(f'mesh was not imported: SM_{key}{part}')
    return meshes


def external_meshes(file, folder, materials):
    """Meshes of a model made elsewhere. Their names end in the part names.

    Without Nanite: its simplified fallback was drawn instead and lost the round edges and the seats.
    """
    folder += '/Model'
    if assets.does_directory_exist(folder):
        assets.delete_directory(folder)
    found = import_files([os.path.join(REPOSITORY, file).replace('\\', '/')], folder, False, True)
    meshes = {}
    for part, needed in PARTS.items():
        match = [m for name, m in found.items() if name.lower().endswith(part.lower())]
        if len(match) > 1 or (needed and not match):
            raise RuntimeError(f'{file}: need one mesh named {part}, found {sorted(found)}')
        meshes[part] = match[0] if match else None
        if not match:
            log(f'{file}: no {part}')
        if match:
            dress(match[0], materials, True)
    for path in assets.list_assets(folder):
        assets.save_asset(path, True)
    return meshes


def wheel_class(path, parent, spec, sprung_mass):
    factory = unreal.BlueprintFactory()
    factory.set_editor_property('parent_class', parent)
    blueprint = asset(path, factory, unreal.Blueprint)
    unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
    cdo = unreal.get_default_object(assets.load_blueprint_class(path))
    # spring rate and travel from the natural frequency: the weight compresses the spring by sag
    omega = 2 * math.pi * spec['hz']
    sag = 981 / omega ** 2
    for key, value in dict(
            wheel_radius=spec['radius'], wheel_width=spec['width'],
            spring_rate=sprung_mass * omega ** 2 / 100, spring_preload=0,
            suspension_max_drop=sag, suspension_max_raise=spec['bump'],
            suspension_damping_ratio=spec['damping'], rollbar_scaling=spec['rollbar'],
            friction_force_multiplier=spec['friction'], cornering_stiffness=spec['cornering'],
            max_brake_torque=spec['brake'], max_hand_brake_torque=spec['handbrake'],
            max_steer_angle=spec['steer']).items():
        cdo.set_editor_property(key, float(value))
    assets.save_loaded_asset(blueprint, False)
    return assets.load_blueprint_class(path)


def vehicle(key, v, source, materials):
    folder = f'{ROOT}/{key}'
    paint = instance(f'MI_{key}Paint', parent_material('M_VehiclePaint', True), v['paint'], .3, v['paintMetallic'])
    materials = dict(materials, Paint=paint)
    # own colours of this vehicle for shared slots: colour, roughness, metallic
    for slot, values in v.get('materials', {}).items():
        materials[slot] = instance(f'MI_{key}{slot}', parent_material('M_Vehicle', False), *values)
    # meshes of the other kind from an earlier import are not used any more
    stale = folder + ('/Generated' if v.get('model') else '/Model')
    if assets.does_directory_exist(stale):
        assets.delete_directory(stale)
    if v.get('model'):
        meshes = external_meshes(v['model'], folder, materials)
    else:
        meshes = generated_meshes(key, source, folder, materials)

    chassis, wheels, drive, camera = v['chassis'], v['wheels'], v['drive'], v['camera']
    front, rear = wheels['front']['position'], wheels['rear']['position']
    front_share = (chassis['centreOfMass'][0] - rear[0]) / (front[0] - rear[0])
    classes = [wheel_class(f'{folder}/BP_{key}Wheel{end.capitalize()}', parent, wheels[end],
                           chassis['mass'] * share / 2)
               for end, parent, share in (('front', unreal.HoamatFrontWheel, front_share),
                                          ('rear', unreal.HoamatRearWheel, 1 - front_share))]

    factory = unreal.DataAssetFactory()
    factory.set_editor_property('data_asset_class', unreal.HoamatVehicleData)
    data = asset(f'{folder}/DA_{key}', factory, unreal.HoamatVehicleData)
    layout = dict(front=unreal.VehicleDifferential.FRONT_WHEEL_DRIVE,
                  rear=unreal.VehicleDifferential.REAR_WHEEL_DRIVE,
                  all=unreal.VehicleDifferential.ALL_WHEEL_DRIVE)[drive['layout']]
    points = lambda list_: [unreal.Vector2D(a, b) for a, b in list_]
    for name, value in dict(
            display_name=unreal.Text(v['name']), body_mesh=meshes['Body'], glass_mesh=meshes['Glass'],
            interior_mesh=meshes['Interior'], badges_mesh=meshes['Badges'], wheel_front_left_mesh=meshes['WheelFL'],
            wheel_front_right_mesh=meshes['WheelFR'], wheel_rear_left_mesh=meshes['WheelRL'],
            wheel_rear_right_mesh=meshes['WheelRR'],
            box_size=unreal.Vector(*chassis['box']), box_centre=unreal.Vector(*chassis['centre']),
            mass=chassis['mass'], centre_of_mass=unreal.Vector(*chassis['centreOfMass']),
            inertia_scale=unreal.Vector(*chassis['inertia']), drag_coefficient=chassis['drag'],
            frontal_size=unreal.Vector2D(*chassis['frontal']),
            front_wheel=classes[0], rear_wheel=classes[1],
            front_wheel_position=unreal.Vector(*front), rear_wheel_position=unreal.Vector(*rear),
            torque_curve=points(drive['torque']), max_rpm=drive['maxRpm'], idle_rpm=drive['idleRpm'],
            shift_up_rpm=drive['shiftUp'], shift_down_rpm=drive['shiftDown'], gear_ratios=drive['gears'],
            reverse_ratio=drive['reverse'], final_ratio=drive['final'], drive=layout,
            speed_limit_kmh=drive['speedLimit'], steering_curve=points(drive['steering']),
            chase_distance=camera['distance'], chase_height=camera['height'],
            driver_eye=unreal.Vector(*camera['eye'])).items():
        data.set_editor_property(name, value)
    assets.save_loaded_asset(data, False)
    log(f'vehicle {key} done')
    return data


def run(source):
    config = json.load(open(CONFIG, encoding='utf-8'))
    parent = parent_material('M_Vehicle', False)
    if not parent.get_editor_property('two_sided'):      # thin strips and trims may face either way
        parent.set_editor_property('two_sided', True)
        edit.recompile_material(parent)
        assets.save_loaded_asset(parent, False)
    materials = {name: instance('MI_Vehicle' + name, parent, *values) for name, values in SURFACES.items()}
    glass = glass_material()
    materials.update({name: clear_instance('MI_Vehicle' + name, glass, *values) for name, values in CLEAR.items()})
    datas = [vehicle(key, v, source, materials) for key, v in config.items()]
    factory = unreal.DataAssetFactory()
    factory.set_editor_property('data_asset_class', unreal.HoamatVehicleCatalog)
    catalog = asset(ROOT + '/DA_VehicleCatalog', factory, unreal.HoamatVehicleCatalog)
    catalog.set_editor_property('vehicles', datas)
    assets.save_loaded_asset(catalog, False)


class Job:
    """Waits for the editor to be ready, imports, and quits."""

    def __init__(self, source):
        self.source, self.frame = source, 0
        self.handle = unreal.register_slate_post_tick_callback(self.tick)

    def tick(self, _):
        self.frame += 1
        if self.frame != 5:
            if self.frame > 60:
                unreal.unregister_slate_post_tick_callback(self.handle)
                unreal.SystemLibrary.quit_editor()
            return
        try:
            run(self.source)
            log('done')
        except Exception as error:
            unreal.log_error(f'HOAMAT failed: {error}')


if __name__ == '__main__':
    job = Job(os.environ['HOAMAT_VEHICLES'])
