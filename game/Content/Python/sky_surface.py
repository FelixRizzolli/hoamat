"""Rain, puddles and snow on the ground, for any material.

The function MF_SkySurface (made by import_sky.py) takes the dry colour, roughness and normal of a surface and
gives them back wet or under snow, as the weather wants it at that height above the sea. It costs nothing to set up:

    import sky_surface
    sky_surface.add(material, porosity=1, puddles=1, snow=.8)

Call it at the end of the code that builds a material, before recompile_material. Settings:

- porosity: how much darker the surface gets when wet. 1 asphalt, earth, bark; 0.5 concrete, stone; 0 paint, metal, glass
- puddles: how much of the hollows fills with water. 1 for roads, 0.5 for fields and gravel, 0 for walls and roofs
- snow: how much snow stays. 1 for meadows and roofs, 0.6 for roads with traffic, 0 for water

By hand in the material editor: place MF_SkySurface between the last nodes and the result, normal in world space.
"""
import unreal

FUNCTION = '/Game/Hoamat/Sky/Generated/MF_SkySurface'
edit = unreal.MaterialEditingLibrary
Prop = unreal.MaterialProperty
# the ground of the game in /Game/Hoamat/Materials: porosity, puddles, snow
GROUND = dict(M_Terrain=(1, .12, 1), M_TerrainHole=(1, .12, 1), M_Asphalt=(1, 1, .75), M_Pavement=(.9, .7, .9), M_Kerb=(.6, 0, .8), M_Shoulder=(1, .8, 1),
              M_Concrete=(.8, .5, 1), M_Ballast=(.8, 0, .9), M_Pitch=(1, .3, 1), M_Paint=(.2, 0, .8), M_Rock=(.6, 0, .7))


def wire(source, output, target, pin):
    """Connects two nodes. A wrong name of a pin would otherwise go unnoticed; the only output of a node has no name."""
    if not (edit.connect_material_expressions(source, output, target, pin) or edit.connect_material_expressions(source, '', target, pin)):
        raise RuntimeError(f'no connection {source.get_name()}.{output} to {target.get_name()}.{pin}')


def wire_result(source, output, prop):
    if not (edit.connect_material_property(source, output, prop) or edit.connect_material_property(source, '', prop)):
        raise RuntimeError(f'no connection {source.get_name()}.{output} to {prop}')


def constant(material, value, x, y):
    n = edit.create_material_expression(material, unreal.MaterialExpressionConstant, x, y)
    n.set_editor_property('r', value)
    return n


def add(material, porosity=1., puddles=0., snow=1.):
    """Puts the function between the nodes of a material and its result."""
    function = unreal.load_asset(FUNCTION)
    if not function:
        raise RuntimeError(FUNCTION + ' is missing. Run tools/import-sky.ps1 first.')
    sources = {}
    for name, prop in (('BaseColor', Prop.MP_BASE_COLOR), ('Roughness', Prop.MP_ROUGHNESS), ('Normal', Prop.MP_NORMAL)):
        node = edit.get_material_property_input_node(material, prop)
        if node:
            sources[name] = (node, edit.get_material_property_input_node_output_name(material, prop))
    call = edit.create_material_expression(material, unreal.MaterialExpressionMaterialFunctionCall, 300, 0)
    call.set_editor_property('material_function', function)
    # node tangents: a normal map has to be turned to world space first and back afterwards
    tangent = material.get_editor_property('tangent_space_normal')
    if 'Normal' in sources and tangent:
        turn = edit.create_material_expression(material, unreal.MaterialExpressionTransform, 150, 200)
        turn.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_TANGENT)
        turn.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
        wire(*sources['Normal'], turn, '')
        sources['Normal'] = (turn, '')
    for name, (node, output) in sources.items():
        wire(node, output, call, name)
    for i, (name, value) in enumerate((('Porosity', porosity), ('Puddles', puddles), ('Snow', snow))):
        wire(constant(material, value, 100, 300 + i * 60), '', call, name)
    wire_result(call, 'BaseColor', Prop.MP_BASE_COLOR)
    wire_result(call, 'Roughness', Prop.MP_ROUGHNESS)
    if tangent:
        back = edit.create_material_expression(material, unreal.MaterialExpressionTransform, 550, 200)
        back.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
        back.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
        wire(call, 'Normal', back, '')
        wire_result(back, '', Prop.MP_NORMAL)
    else:
        wire_result(call, 'Normal', Prop.MP_NORMAL)
    return call


def has(material):
    """The function is already the last thing before the result"""
    last = edit.get_material_property_input_node(material, Prop.MP_BASE_COLOR)
    function = last.get_editor_property('material_function') if isinstance(last, unreal.MaterialExpressionMaterialFunctionCall) else None
    return bool(function) and function.get_name() == 'MF_SkySurface'


def ground(material):
    """Puts the function on a material of GROUND that does not have it. True if something changed."""
    if material.get_name() not in GROUND or has(material):
        return False
    add(material, *GROUND[material.get_name()])
    return True


def connect(folder='/Game/Hoamat/Materials'):
    """All of GROUND, on top of what the materials have now: they are changed, compiled and saved"""
    for name in GROUND:
        material = unreal.load_asset(f'{folder}/{name}')
        if not material:
            raise RuntimeError(f'{folder}/{name} is missing')
        if ground(material):
            errors = edit.recompile_material(material)
            if errors:
                raise RuntimeError(f'{name}: {errors}')
            unreal.EditorAssetLibrary.save_loaded_asset(material, False)
            unreal.log(f'HOAMAT {name} reacts to the weather')
        else:
            unreal.log(f'HOAMAT {name} did already')


if __name__ == '__main__':
    connect()
    unreal.log('HOAMAT weather done')
