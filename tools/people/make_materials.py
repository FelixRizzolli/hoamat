"""Makes the two materials of the stand-in people: M_PeopleClothes colours a mannequin by where its skin is at rest, M_PeopleParts
colours the parts of the dolls. Runs inside the Unreal editor, see tools/make-people-materials.ps1."""
import unreal

FOLDER = '/Game/Hoamat/People'
CLOTHES = '''
float side = abs(P.x);
float arm = side > Body.x && P.z > Cut.y;
float3 c = Shirt;
float r = 0.85;
if (arm < 0.5)
{
    if (P.z < Cut.w) c = Trousers;
    if (P.z < Cut.w + 1.5 && P.z > Cut.w - 2.5) c = Trousers * 0.35;
    if (side < 13.5 && P.y > Face.y && P.z > Body.z && P.z < Body.w) c = Apron;
    if (P.z < Cut.y) { c = Skin; r = 0.5; }
    if (P.z < Cut.z) { c = Shoes; r = 0.45; }
    if (P.z > Body.y) { c = Skin; r = 0.5; }
    if (P.z > Body.y && P.z < Body.y + 1.5) c = Shirt * 0.7;
    float up = P.z - Face.x;
    float front = P.y - Face.y;
    if (up > Face.z && (up > -7 || side < 9.5) && (front < 2.0 + max(0.0, up - 9.0) * 2.0) && Face.z < 500) { c = Hair; r = 0.6; }
    if (Face.w > 0.5 && up < 3.0 && up > -4.0 && front > 4.0) { c = Hair; r = 0.7; }
}
else if (side > Cut.x) { c = Skin; r = 0.5; }
if (Bands > 0.5 && ((arm < 0.5 && (abs(P.z - Cut.w - 12.0) < 2.5 || abs(P.z - Cut.y - 18.0) < 2.5)) || (arm > 0.5 && abs(side - (Body.x + Cut.x) * 0.5) < 2.5))) { c = float3(0.75, 0.78, 0.7); r = 0.3; }
return float4(c, r);
'''
lib = unreal.MaterialEditingLibrary


def new(name):
    path = f'{FOLDER}/{name}'
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew())


def done(material):
    lib.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    print('HOAMAT material', material.get_name())


m = new('M_PeopleClothes')
m.set_editor_property('used_with_skeletal_mesh', True)
code = lib.create_material_expression(m, unreal.MaterialExpressionCustom, -400, 0)
names = ['P', 'Shirt', 'Trousers', 'Shoes', 'Skin', 'Hair', 'Apron', 'Cut', 'Body', 'Face', 'Bands']
inputs = []
for n in names:
    i = unreal.CustomInput()
    i.set_editor_property('input_name', n)
    inputs.append(i)
code.set_editor_property('inputs', inputs)
code.set_editor_property('code', CLOTHES)
code.set_editor_property('output_type', unreal.CustomMaterialOutputType.CMOT_FLOAT4)
rest = lib.create_material_expression(m, unreal.MaterialExpressionPreSkinnedPosition, -1000, -300)
over = lib.create_material_expression(m, unreal.MaterialExpressionVertexInterpolator, -800, -300)
assert lib.connect_material_expressions(rest, '', over, '')
assert lib.connect_material_expressions(over, '', code, 'P')
defaults = {'Cut': (55, 9, 11, 99), 'Body': (25, 152, 1000, 134), 'Face': (163, 0, 0, 0)}
for k, n in enumerate(names[1:-1]):
    p = lib.create_material_expression(m, unreal.MaterialExpressionVectorParameter, -900, k * 160)
    p.set_editor_property('parameter_name', n)
    p.set_editor_property('default_value', unreal.LinearColor(*defaults.get(n, (0.3, 0.3, 0.3, 1))))
    four = n in defaults
    assert lib.connect_material_expressions(p, 'RGBA' if four else '', code, n), n
p = lib.create_material_expression(m, unreal.MaterialExpressionScalarParameter, -900, 1500)
p.set_editor_property('parameter_name', 'Bands')
assert lib.connect_material_expressions(p, '', code, 'Bands')
for mask, target in (('rgb', unreal.MaterialProperty.MP_BASE_COLOR), ('a', unreal.MaterialProperty.MP_ROUGHNESS)):
    part = lib.create_material_expression(m, unreal.MaterialExpressionComponentMask, -150, 0 if mask == 'rgb' else 200)
    for c in 'rgba':
        part.set_editor_property(c, c in mask)
    assert lib.connect_material_expressions(code, '', part, '')
    assert lib.connect_material_property(part, '', target)
done(m)

m = new('M_PeopleParts')
m.set_editor_property('used_with_instanced_static_meshes', True)
colour = lib.create_material_expression(m, unreal.MaterialExpressionPerInstanceCustomData3Vector, -400, 0)
assert lib.connect_material_property(colour, '', unreal.MaterialProperty.MP_BASE_COLOR)
rough = lib.create_material_expression(m, unreal.MaterialExpressionConstant, -400, 200)
rough.set_editor_property('r', 0.75)
assert lib.connect_material_property(rough, '', unreal.MaterialProperty.MP_ROUGHNESS)
done(m)
print('HOAMAT done')
