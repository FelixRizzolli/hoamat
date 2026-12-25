"""One material for all fabrics, and its instances for the garments.

The weave tiles in centimetres on the first texture coordinates; seams, stitches, creases and wear of one
garment lie on the second. Fuzz comes from the cloth shading model.
"""

from pathlib import Path

import unreal

BASE = r"""
float3 base = Colour;
float2 p = UV / PatternSize;
float2 f = max(fwidth(p), 0.0001);
// a band over half of each period, sharp close by and its mean far away
float2 band = saturate((0.25 - abs(frac(p) - 0.5)) / f + 0.5);
band = lerp(band, 0.5, saturate(f * 2 - 0.5));
if (Pattern > 1.5)
{
    base = lerp(base, PatternColour, band.x);
}
else if (Pattern > 0.5)
{
    base = lerp(base, PatternColour, (band.x + band.y) * 0.5);
    float2 thin = saturate((0.035 - abs(frac(p + 0.5) - 0.5)) / f + 0.5) * saturate(1 - f * 8);
    base = lerp(base, saturate(PatternColour * 1.7 + 0.04), max(thin.x, thin.y) * 0.4);
}
base = lerp(base, Thread, Weave.b * Threads);
base *= 1 + (Weave.r - 0.5) * 1.3;
base *= 1 + (Big - 0.5) * 0.35;
float worn = saturate(Detail.g * (WearBase + Wear) * (0.55 + Big * 0.9));
base = lerp(base, Worn * (1 + (Weave.r - 0.5)), worn);
base = lerp(base, Stitch * (0.8 + Weave.r * 0.4), Detail.r);
base *= Detail.b;
base *= lerp(1, Vertex.g, 0.65);
float dirt = saturate((Wear - 0.35) * 1.5) * Vertex.b * saturate(Big * 3 - 1);
return lerp(base, float3(0.085, 0.062, 0.04), dirt * 0.75);
"""

NORMAL = r"""
return normalize(float3(Weave.xy * Strength + Detail.xy, Detail.z));
"""

VECTORS = ['Colour', 'PatternColour', 'Thread', 'Worn', 'Stitch']
SCALARS = {'Pattern': 0, 'PatternSize': 6, 'Tile': 4, 'Rough': 0.85, 'Cloth': 0.5, 'Threads': 0, 'Wear': 0.3,
           'WearBase': 0.4, 'Metal': 0, 'Strength': 1, 'Fuzz': 0.3}


class Materials:
    def __init__(self, folder, textures):
        self.folder = folder
        self.textures = Path(textures)
        self.imported = {}
        self.master = None
        self.tools = unreal.AssetToolsHelpers.get_asset_tools()
        self.library = unreal.MaterialEditingLibrary

    def texture(self, name, normal, stream=True):
        if name in self.imported:
            return self.imported[name]
        task = unreal.AssetImportTask()
        task.filename = str(self.textures / f'{name}.png')
        task.destination_path = self.folder
        task.destination_name = f'T_{name}'
        task.automated = True
        task.replace_existing = True
        self.tools.import_asset_tasks([task])
        texture = unreal.load_asset(f'{self.folder}/T_{name}')
        if not texture:
            raise RuntimeError(f'cannot import {task.filename}')
        texture.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP if normal
                                    else unreal.TextureCompressionSettings.TC_MASKS)
        texture.set_editor_property('srgb', False)
        # stitches and seams of a garment turn into blotches when a low mip level is shown
        texture.set_editor_property('never_stream', not stream)
        unreal.EditorAssetLibrary.save_loaded_asset(texture)
        self.imported[name] = texture
        return texture

    def build_master(self, weave, weave_normal, detail, detail_normal):
        path = f'{self.folder}/M_Cloth'
        if unreal.EditorAssetLibrary.does_asset_exist(path):
            return unreal.load_asset(path)
        library = self.library
        material = self.tools.create_asset('M_Cloth', self.folder, unreal.Material, unreal.MaterialFactoryNew())
        material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_CLOTH)
        material.set_editor_property('two_sided', True)
        library.set_material_usage(material, unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH)
        library.set_material_usage(material, unreal.MaterialUsage.MATUSAGE_MORPH_TARGETS)

        def node(kind, x, y, **properties):
            made = library.create_material_expression(material, getattr(unreal, 'MaterialExpression' + kind), x, y)
            for key, value in properties.items():
                made.set_editor_property(key, value)
            return made

        def link(source, target, pin, output=''):
            if not library.connect_material_expressions(source, output, target, pin):
                raise RuntimeError(f'cannot connect {pin}')

        def custom(code, names, x, y, kind=unreal.CustomMaterialOutputType.CMOT_FLOAT3):
            pins = []
            for name in names:
                pin = unreal.CustomInput()
                pin.set_editor_property('input_name', name)
                pins.append(pin)
            return node('Custom', x, y, code=code, inputs=pins, output_type=kind)

        values = {}
        for i, name in enumerate(VECTORS):
            values[name] = node('VectorParameter', -900, i * 180, parameter_name=name)
        for i, (name, default) in enumerate(SCALARS.items()):
            values[name] = node('ScalarParameter', -1200, i * 90, parameter_name=name, default_value=default)
        uv = node('TextureCoordinate', -1800, 0, coordinate_index=0)
        uv1 = node('TextureCoordinate', -1800, 800, coordinate_index=1)
        tiled = node('Divide', -1600, 200)
        link(uv, tiled, 'A')
        link(values['Tile'], tiled, 'B')
        wide = node('Multiply', -1500, 300, const_b=0.23)
        link(tiled, wide, 'A')

        masks, normals = unreal.MaterialSamplerType.SAMPLERTYPE_MASKS, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL

        def sample(name, texture, kind, coordinates, y):
            made = node('TextureSampleParameter2D', -700, y, parameter_name=name, texture=texture, sampler_type=kind)
            link(coordinates, made, 'UVs')
            return made

        woven = sample('Weave', weave, masks, tiled, 900)
        big = node('TextureSample', -700, 1150, texture=weave, sampler_type=masks)
        link(wide, big, 'UVs')
        painted = sample('Detail', detail, masks, uv1, 1400)
        woven_normal = sample('WeaveNormal', weave_normal, normals, tiled, 1650)
        painted_normal = sample('DetailNormal', detail_normal, normals, uv1, 1900)
        vertex = node('VertexColor', -700, 2150)

        base = custom(BASE, VECTORS + ['Pattern', 'PatternSize', 'Threads', 'Wear', 'WearBase', 'UV', 'Weave', 'Big',
                                       'Detail', 'Vertex'], -250, 0)
        for name in VECTORS + ['Pattern', 'PatternSize', 'Threads', 'Wear', 'WearBase']:
            link(values[name], base, name)
        link(uv, base, 'UV')
        link(woven, base, 'Weave')
        link(big, base, 'Big', 'R')
        link(painted, base, 'Detail')
        link(vertex, base, 'Vertex')
        normal = custom(NORMAL, ['Weave', 'Detail', 'Strength'], -250, 500)
        link(woven_normal, normal, 'Weave')
        link(painted_normal, normal, 'Detail')
        link(values['Strength'], normal, 'Strength')
        rough = custom('return saturate(Rough + (Weave.g - 0.5) * 0.35);', ['Rough', 'Weave'], -250, 700,
                       unreal.CustomMaterialOutputType.CMOT_FLOAT1)
        link(values['Rough'], rough, 'Rough')
        link(woven, rough, 'Weave')
        fuzz = custom('return saturate(Base * (1 + Fuzz * 2) + Fuzz * 0.03);', ['Base', 'Fuzz'], 100, 200)
        link(base, fuzz, 'Base')
        link(values['Fuzz'], fuzz, 'Fuzz')

        def out(source, wanted):
            if not library.connect_material_property(source, '', getattr(unreal.MaterialProperty, wanted)):
                raise RuntimeError(f'cannot connect {wanted}')

        out(base, 'MP_BASE_COLOR')
        out(normal, 'MP_NORMAL')
        out(rough, 'MP_ROUGHNESS')
        out(values['Metal'], 'MP_METALLIC')
        out(fuzz, 'MP_SUBSURFACE_COLOR')
        out(values['Cloth'], 'MP_CUSTOM_DATA0')
        library.recompile_material(material)
        unreal.EditorAssetLibrary.save_loaded_asset(material)
        return material

    def glass(self, look, name, folder):
        """The lens of a pair of glasses: see-through, tinted, mirroring a little"""
        master = self.glass_master()
        instance = self.tools.create_asset(name, folder, unreal.MaterialInstanceConstant,
                                           unreal.MaterialInstanceConstantFactoryNew())
        library = self.library
        library.set_material_instance_parent(instance, master)
        library.set_material_instance_vector_parameter_value(instance, 'Colour', unreal.LinearColor(*look['colour'], 1))
        library.set_material_instance_scalar_parameter_value(instance, 'Opacity', look['opacity'])
        library.set_material_instance_scalar_parameter_value(instance, 'Rough', look['rough'])
        library.update_material_instance(instance)
        return instance

    def glass_master(self):
        path = f'{self.folder}/M_Lens'
        if unreal.EditorAssetLibrary.does_asset_exist(path):
            return unreal.load_asset(path)
        library = self.library
        material = self.tools.create_asset('M_Lens', self.folder, unreal.Material, unreal.MaterialFactoryNew())
        material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
        material.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE)
        material.set_editor_property('two_sided', True)
        library.set_material_usage(material, unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH)
        library.set_material_usage(material, unreal.MaterialUsage.MATUSAGE_MORPH_TARGETS)
        for kind, name, value, output, y in (
                ('VectorParameter', 'Colour', unreal.LinearColor(0.02, 0.02, 0.03, 1), unreal.MaterialProperty.MP_BASE_COLOR, 0),
                ('ScalarParameter', 'Opacity', 0.1, unreal.MaterialProperty.MP_OPACITY, 200),
                ('ScalarParameter', 'Rough', 0.04, unreal.MaterialProperty.MP_ROUGHNESS, 300)):
            made = library.create_material_expression(material, getattr(unreal, 'MaterialExpression' + kind), -300, y)
            made.set_editor_property('parameter_name', name)
            made.set_editor_property('default_value', value)
            library.connect_material_property(made, '', output)
        library.recompile_material(material)
        unreal.EditorAssetLibrary.save_loaded_asset(material)
        return material

    def instance(self, entry, slot, folder):
        """The material of one slot of one garment"""
        look = entry['looks'][slot]
        fabric = look['fabric']
        if fabric == 'glass':
            return self.glass(look, f"MI_{entry['key']}_{slot}", folder)
        weave = self.texture(f'{fabric}_w', False)
        weave_normal = self.texture(f'{fabric}_n', True)
        detail = self.texture(f"{entry['detail']}_d", False, False)
        detail_normal = self.texture(f"{entry['detail']}_n", True, False)
        master = self.build_master(weave, weave_normal, detail, detail_normal)
        name = f"MI_{entry['key']}_{slot}"
        instance = self.tools.create_asset(name, folder, unreal.MaterialInstanceConstant,
                                           unreal.MaterialInstanceConstantFactoryNew())
        library = self.library
        library.set_material_instance_parent(instance, master)
        for parameter, texture in (('Weave', weave), ('WeaveNormal', weave_normal), ('Detail', detail),
                                   ('DetailNormal', detail_normal)):
            library.set_material_instance_texture_parameter_value(instance, parameter, texture)
        colour = look['colour']
        vectors = {'Colour': colour, 'PatternColour': look.get('pattern_colour', [c * 0.4 + 0.2 for c in colour]),
                   'Thread': look.get('thread', colour), 'Worn': look.get('worn', [c * 1.5 + 0.02 for c in colour]),
                   'Stitch': look.get('stitch', [c * 0.6 for c in colour])}
        for parameter, value in vectors.items():
            library.set_material_instance_vector_parameter_value(instance, parameter, unreal.LinearColor(*value, 1))
        scalars = {'Pattern': look.get('pattern', 0), 'PatternSize': look.get('pattern_size', 6),
                   'Tile': look.get('tile', self.sizes[fabric]), 'Rough': look.get('rough', 0.85),
                   'Cloth': look.get('cloth', 0.5), 'Threads': look.get('threads', 0), 'WearBase': look.get('wear', 0.3),
                   'Metal': look.get('metal', 0), 'Strength': look.get('strength', 1), 'Fuzz': look.get('fuzz', 0.25)}
        for parameter, value in scalars.items():
            library.set_material_instance_scalar_parameter_value(instance, parameter, value)
        library.update_material_instance(instance)
        return instance
