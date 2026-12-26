"""For models that have plain colours and no pictures: imports the meshes of a glb and makes one material for each colour."""
import json
import os
import struct
import unreal

edit = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def parent(folder, name, clear):
    """Material for solid things or for glass, for single meshes and for instances"""
    m = tools.create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
    if clear:
        m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
        m.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    m.set_editor_property('two_sided', clear)

    def node(kind, key, value, y):
        n = edit.create_material_expression(m, kind, -500, y)
        n.set_editor_property('parameter_name', key)
        n.set_editor_property('default_value', value)
        return n
    colour = node(unreal.MaterialExpressionVectorParameter, 'Color', unreal.LinearColor(.5, .5, .5, 1), 0)
    edit.connect_material_property(colour, '', unreal.MaterialProperty.MP_BASE_COLOR)
    scalars = [('Roughness', .5, unreal.MaterialProperty.MP_ROUGHNESS), ('Metallic', 0., unreal.MaterialProperty.MP_METALLIC)]
    if clear:
        scalars.append(('Opacity', .4, unreal.MaterialProperty.MP_OPACITY))
    for i, (key, value, to) in enumerate(scalars):
        edit.connect_material_property(node(unreal.MaterialExpressionScalarParameter, key, value, 250 + 120 * i), '', to)
    if not clear:
        glow = edit.create_material_expression(m, unreal.MaterialExpressionMultiply, -200, 600)
        edit.connect_material_expressions(colour, '', glow, 'A')
        edit.connect_material_expressions(node(unreal.MaterialExpressionScalarParameter, 'Glow', 0., 650), '', glow, 'B')
        edit.connect_material_property(glow, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    edit.set_material_usage(m, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    edit.recompile_material(m)
    assets.save_loaded_asset(m)
    return m


def surfaces(path):
    with open(path, 'rb') as file:
        head = file.read(20)
        return json.loads(file.read(struct.unpack('<I', head[12:16])[0]))['materials']


def load(folder, path):
    pipeline = unreal.InterchangeGenericAssetsPipeline()
    pipeline.material_pipeline.set_editor_property('import_materials', False)
    pipeline.material_pipeline.texture_pipeline.set_editor_property('import_textures', False)
    pipeline.mesh_pipeline.set_editor_property('build_nanite', False)
    pipeline.mesh_pipeline.set_editor_property('collision', False)
    stack = unreal.InterchangePipelineStackOverride()
    stack.add_pipeline(pipeline)
    task = unreal.AssetImportTask()
    task.filename, task.destination_path, task.options = path.replace('\\', '/'), folder, stack
    task.automated = task.replace_existing = True
    task.save = False
    tools.import_asset_tasks([task])


def colours(folder, prefix, path, plain, clear, glow, materials):
    """Adds a material for every colour of the glb to materials"""
    for m in surfaces(path):
        if m['name'] in materials:
            continue
        see = m.get('alphaMode') == 'BLEND'
        look = m.get('pbrMetallicRoughness', {})
        colour = look.get('baseColorFactor', [1, 1, 1, 1])
        mi = tools.create_asset(prefix + m['name'], folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        edit.set_material_instance_parent(mi, clear if see else plain)
        edit.set_material_instance_vector_parameter_value(mi, 'Color', unreal.LinearColor(*colour[:3], 1))
        for key, value in dict(Roughness=look.get('roughnessFactor', 1.), Metallic=look.get('metallicFactor', 1.),
                               **({'Opacity': colour[3]} if see else {'Glow': glow.get(m['name'], 0.)})).items():
            edit.set_material_instance_scalar_parameter_value(mi, key, float(value))
        edit.update_material_instance(mi)
        assets.save_loaded_asset(mi, False)
        materials[m['name']] = mi


def dress(mesh, materials):
    """Gives each slot of the mesh the material with its name"""
    for i, slot in enumerate(mesh.static_materials):
        name = str(slot.get_editor_property('imported_material_slot_name'))
        name = name if name in materials else str(slot.get_editor_property('material_slot_name'))
        if name in materials:
            mesh.set_material(i, materials[name])
        else:
            unreal.log_error(f'HOAMAT {mesh.get_name()}: no material {name}')
