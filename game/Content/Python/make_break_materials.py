"""Makes the materials of the breakable things in /Game/Hoamat/Destruction/Materials. Run with tools/make-break-materials.ps1.

Every instance brings its colour in data 0 to 2; data 3 is glow (solid) or opacity (dust).
"""
import unreal

FOLDER = '/Game/Hoamat/Destruction/Materials'
edit = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
ONE, THREE = unreal.CustomMaterialOutputType.CMOT_FLOAT1, unreal.CustomMaterialOutputType.CMOT_FLOAT3
PIN = unreal.MaterialProperty

NOISE = """
struct FBreak
{
    float Hash(float3 p) { return frac(sin(dot(p, float3(127.1, 311.7, 74.7))) * 43758.5453); }
    float Noise(float3 p)
    {
        float3 c = floor(p), f = frac(p);
        f = f * f * (3 - 2 * f);
        float4 a = float4(Hash(c), Hash(c + float3(1, 0, 0)), Hash(c + float3(0, 1, 0)), Hash(c + float3(1, 1, 0)));
        float4 b = float4(Hash(c + float3(0, 0, 1)), Hash(c + float3(1, 0, 1)), Hash(c + float3(0, 1, 1)), Hash(c + float3(1, 1, 1)));
        float4 m = lerp(a, b, f.z);
        return lerp(lerp(m.x, m.y, f.x), lerp(m.z, m.w, f.x), f.y);
    }
};
FBreak N;
"""


def fresh(name):
    path = f'{FOLDER}/{name}'
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew())


def node(m, cls, x, y, **values):
    n = edit.create_material_expression(m, cls, x, y)
    for key, value in values.items():
        n.set_editor_property(key, value)
    return n


def code(m, text, kind, x, y, **inputs):
    n = node(m, unreal.MaterialExpressionCustom, x, y, code=text, output_type=kind)
    pins = []
    for key in inputs:
        pin = unreal.CustomInput()
        pin.set_editor_property('input_name', key)
        pins.append(pin)
    n.set_editor_property('inputs', pins)
    for key, source in inputs.items():
        edit.connect_material_expressions(source, '', n, key)
    return n


def data(m):
    colour = node(m, unreal.MaterialExpressionPerInstanceCustomData3Vector, -900, 0, data_index=0, const_default_value=unreal.LinearColor(.5, .5, .5))
    return colour, node(m, unreal.MaterialExpressionPerInstanceCustomData, -900, 200, data_index=3)


def finish(m):
    edit.set_material_usage(m, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    edit.recompile_material(m)
    assets.save_loaded_asset(m, False)
    unreal.log(f'HOAMAT made {m.get_name()}')


def solid():
    m = fresh('M_BreakSolid')
    colour, glow = data(m)
    place = node(m, unreal.MaterialExpressionWorldPosition, -900, 400)
    edit.connect_material_property(code(m, NOISE + 'float g = N.Noise(P * 0.09) * 0.5 + N.Noise(P * 0.4) * 0.3 + N.Noise(P * 0.011) * 0.4; return C * (0.62 + 0.62 * g);', THREE, -400, 0, C=colour, P=place), '', PIN.MP_BASE_COLOR)
    edit.connect_material_property(code(m, 'return C * G;', THREE, -400, 200, C=colour, G=glow), '', PIN.MP_EMISSIVE_COLOR)
    edit.connect_material_property(node(m, unreal.MaterialExpressionConstant, -400, 400, r=.78), '', PIN.MP_ROUGHNESS)
    finish(m)


def glass():
    m = fresh('M_BreakGlass')
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE)
    colour, _ = data(m)
    edit.connect_material_property(code(m, 'return C * 0.5;', THREE, -400, 0, C=colour), '', PIN.MP_BASE_COLOR)
    edit.connect_material_property(node(m, unreal.MaterialExpressionConstant, -400, 200, r=.06), '', PIN.MP_ROUGHNESS)
    edge = node(m, unreal.MaterialExpressionFresnel, -700, 350)
    edit.connect_material_property(code(m, 'return 0.24 + 0.6 * F;', ONE, -400, 350, F=edge), '', PIN.MP_OPACITY)
    finish(m)


def leaves():
    m = fresh('M_BreakLeaves')
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    m.set_editor_property('two_sided', True)
    colour, _ = data(m)
    place = node(m, unreal.MaterialExpressionWorldPosition, -900, 400)
    edit.connect_material_property(code(m, NOISE + 'return C * (0.35 + 1.1 * N.Noise(P * 0.16) * (0.5 + N.Noise(P * 0.03))) * 0.7;', THREE, -400, 0, C=colour, P=place), '', PIN.MP_BASE_COLOR)
    edit.connect_material_property(node(m, unreal.MaterialExpressionConstant, -400, 200, r=.7), '', PIN.MP_ROUGHNESS)
    # leaves and nets have gaps, cloth and flowers have none
    edit.connect_material_property(code(m, NOISE + """
bool bGreen = C.g > C.r * 1.2;
bool bNet = max(C.r, max(C.g, C.b)) < 0.15;
if (bNet) { float3 q = abs(frac(P / 5) - 0.5); return max(q.x, max(q.y, q.z)) > 0.44 ? 1 : 0; }
return bGreen ? (N.Noise(P * 0.13) * 0.6 + N.Noise(P * 0.31) * 0.4 > 0.43 ? 1 : 0) : 1;""", ONE, -400, 400, C=colour, P=place), '', PIN.MP_OPACITY_MASK)
    finish(m)


def dust():
    m = fresh('M_BreakDust')
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('two_sided', True)
    m.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL)
    colour, opacity = data(m)
    uv = node(m, unreal.MaterialExpressionTextureCoordinate, -900, 400)
    seed = node(m, unreal.MaterialExpressionPerInstanceRandom, -900, 500)
    shape = code(m, NOISE + """
float r = length(UV * 2 - 1);
float3 p = float3(UV * 3.2, Seed * 40);
float n = N.Noise(p) * 0.55 + N.Noise(p * 2.3) * 0.3 + N.Noise(p * 5.1) * 0.15;
return O * smoothstep(1.0, 0.1, r + (n - 0.45) * 1.1);""", ONE, -400, 400, UV=uv, Seed=seed, O=opacity)
    edit.connect_material_property(colour, '', PIN.MP_BASE_COLOR)
    edit.connect_material_property(shape, '', PIN.MP_OPACITY)
    finish(m)


def fire():
    """Flames and embers: they only add light. Data 3 is the strength; above 1 it is an ember, a plain bright dot."""
    m = fresh('M_BreakFire')
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('two_sided', True)
    colour, strength = data(m)
    uv = node(m, unreal.MaterialExpressionTextureCoordinate, -900, 400)
    seed = node(m, unreal.MaterialExpressionPerInstanceRandom, -900, 500)
    time = node(m, unreal.MaterialExpressionTime, -900, 600)
    edit.connect_material_property(code(m, NOISE + """
float2 p = float2(UV.x * 2 - 1, 1 - UV.y);
if (S > 1.01) return C * S * 14 * smoothstep(1, 0.2, length(UV * 2 - 1));
float n = N.Noise(float3(UV.x * 3.5, UV.y * 2.6 + T * 2.6, Seed * 50)) * 0.65 + N.Noise(float3(UV.x * 8, UV.y * 6 + T * 4.4, Seed * 90)) * 0.35;
float wide = 0.72 * sqrt(saturate(p.y * 5)) * pow(saturate(1 - p.y), 0.75);
float body = smoothstep(0.0, 0.34, wide * (0.45 + 1.1 * n) - abs(p.x + (n - 0.5) * 0.5 * p.y));
body *= smoothstep(0.0, 0.25, p.y);
float hot = saturate(body * (1.25 - p.y));
return (C * body * 0.7 + float3(1.0, 0.62, 0.20) * hot * hot * 0.35) * S;""", THREE, -400, 0, C=colour, S=strength, UV=uv, Seed=seed, T=time), '', PIN.MP_EMISSIVE_COLOR)
    finish(m)


solid()
fire()
glass()
leaves()
dust()
