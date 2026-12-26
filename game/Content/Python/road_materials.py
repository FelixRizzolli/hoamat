"""Materials of the road, rail and river meshes. All detail comes from the textures that
pipeline/road_textures.py makes, sampled by world position, so nothing repeats along a road.

A material is rebuilt only when its code here changes. The meaning of the UVs is in
pipeline/roadmesh.py.
"""
import hashlib

import field_ground
import sky_surface
import unreal

assets = unreal.EditorAssetLibrary
edit = unreal.MaterialEditingLibrary

TEXTURES = ('T_RoadStones', 'T_RoadStonesN', 'T_RoadNoise')
TAG = 'HoamatVersion'

# helpers, available in every material as f.Name()
COMMON = '''
struct FRoad
{
    float2 Turn(float2 p, float a) { return float2(p.x * cos(a) - p.y * sin(a), p.x * sin(a) + p.y * cos(a)); }
    // share of a pixel inside [centre - hw, centre + hw], so that thin lines never flicker
    float Band(float x, float centre, float hw)
    {
        float w = max(fwidth(x), 0.0005);
        return saturate((min(x + w * 0.5, centre + hw) - max(x - w * 0.5, centre - hw)) / w);
    }
    float Pulses(float x, float on, float period) { return floor(x / period) * on + min(frac(x / period) * period, on); }
    float Dash(float x, float on, float period)
    {
        float w = max(fwidth(x), 0.0005);
        return saturate((Pulses(x + w * 0.5, on, period) - Pulses(x - w * 0.5, on, period)) / w);
    }
    float Hash(float2 p) { return frac(sin(dot(p, float2(12.9898, 78.233))) * 43758.5453); }
};
FRoad f;
float2 P = WorldPos.xy * 0.01;
'''

ASPHALT = '''
float u = UV0.x, v = UV0.y;
float W = UV1.x, style = round(UV1.y);
float stop = UV2.x, code = round(UV2.y);
int flags = (int)round(UV3.x);
float age = UV3.y;

float4 big = Texture2DSample(Noise, NoiseSampler, f.Turn(P, 0.4) / 143.0);
float4 mid = Texture2DSample(Noise, NoiseSampler, P / 37.0);
float4 low = Texture2DSample(Noise, NoiseSampler, f.Turn(P, 1.9) / 11.3);
// two turned copies of the stones, mixed by noise, hide the repetition
float pick = smoothstep(0.4, 0.6, low.a);
float2 st1 = P / 1.6, st2 = f.Turn(P, 0.65) / 2.3;
float3 stones = lerp(Texture2DSample(Stones, StonesSampler, st1).rgb, Texture2DSample(Stones, StonesSampler, st2).rgb, pick);
float2 n1 = Texture2DSample(StonesN, StonesNSampler, st1).xy * 2 - 1;
float2 n2 = f.Turn(Texture2DSample(StonesN, StonesNSampler, st2).xy * 2 - 1, -0.65);
float2 bump = lerp(n1, n2, pick);

float3 colour = lerp(float3(0.032, 0.034, 0.038), float3(0.108, 0.103, 0.095), age);
colour *= 1 + (stones.r - 0.5) * 0.9;
colour *= 1 + (big.a - 0.5) * 0.35 + (mid.r - 0.5) * 0.35 + (low.a - 0.5) * 0.2;
float rough = 0.86 + (stones.g - 0.5) * 0.3 + (mid.r - 0.5) * 0.1;

float lanes = W >= 4.6 ? 2 : 1;
float lane = W / lanes;
float x = u - (floor(clamp(u / lane, 0, lanes - 1)) + 0.5) * lane;
if (style >= 0)
{
    // polished wheel tracks and the oil drip between them
    float track = exp(-pow((abs(x) - 0.85) / 0.33, 2)) * (0.6 + 0.8 * low.r);
    float oil = exp(-pow(x / 0.3, 2)) * low.a;
    colour *= 1 - 0.17 * track - 0.14 * oil;
    rough -= 0.13 * track;
    // repaired patches
    float cell = floor(v / 12.0);
    float2 id = float2(cell + floor(P.x / 240.0) * 17, floor(u / lane) + floor(P.y / 240.0) * 31);
    if (f.Hash(id) < 0.05 + 0.2 * age)
    {
        float v0 = cell * 12 + 0.5 + f.Hash(id + 1) * 5, v1 = v0 + 1.2 + f.Hash(id + 2) * 5;
        float c = (floor(u / lane) + 0.5) * lane, hw = lane * (0.2 + 0.3 * f.Hash(id + 3));
        float inside = f.Band(v, (v0 + v1) * 0.5, (v1 - v0) * 0.5) * f.Band(u, c, hw);
        float seam = f.Band(v, (v0 + v1) * 0.5, (v1 - v0) * 0.5 + 0.03) * f.Band(u, c, hw + 0.03) - inside;
        colour = lerp(colour, colour * (f.Hash(id + 4) < 0.6 ? 0.76 : 1.15), inside);
        colour *= 1 - 0.5 * saturate(seam);
        rough -= 0.06 * inside;
    }
}

// cracks, more of them on old asphalt
float crack = Texture2DSample(Noise, NoiseSampler, P / 9.0).g * smoothstep(0.62 - 0.22 * age, 0.72 - 0.2 * age, mid.a);
colour *= 1 - 0.6 * crack;
if (style == 0 || style >= 3)
{
    // the joint between the two halves of the paving
    float joint = f.Band(u + (low.r - 0.5) * 0.12, W * 0.5 + 0.11, 0.012) * smoothstep(0.45, 0.6, mid.r);
    colour *= 1 - 0.5 * joint;
}
if (style >= 0)
{
    // dust and loose grit at the edges
    float edge = min(u, W - u) + (low.r - 0.5) * 0.6;
    float dust = (1 - smoothstep(0.0, 0.5, edge)) * 0.7;
    colour = lerp(colour, float3(0.17, 0.145, 0.11) * (0.4 + 1.2 * stones.r), dust);
    rough = lerp(rough, 0.96, dust);
}

float paint = 0;
if (style > 0)
{
    float inset = style == 1 ? 0.9 : style == 2 ? 0.3 : 0.28;
    float hw = style == 1 ? 0.125 : 0.075;
    float left = f.Band(u, inset, hw), right = f.Band(u, W - inset, hw);
    float mouth = f.Dash(v, 1.0, 2.0);
    if (flags & 2) left *= mouth;
    if (flags & 4) right *= mouth;
    paint = left + right;
    if (style != 2)
    {
        float on = style == 1 ? 4.5 : 3.0;
        float period = style == 1 ? 12.0 : style == 3 ? 7.5 : 6.0;
        float dashes = f.Dash(v, on, period);
        if ((flags & 1) && style != 1) dashes = 1;
        if (abs(code) > 0 && stop < 20) dashes = 1;
        paint += f.Band(u, W * 0.5, 0.07) * dashes;
    }
}
if (abs(code) > 0)
{
    // only the lane that drives toward the junction
    float wu = max(fwidth(u), 0.001);
    float hw = code > 0 ? saturate((u - W * 0.5 - 0.1) / wu + 0.5) * saturate((W - 0.25 - u) / wu + 0.5)
                          : saturate((W * 0.5 - 0.1 - u) / wu + 0.5) * saturate((u - 0.25) / wu + 0.5);
    if (abs(code) > 1.5)
        paint += f.Band(stop, 0.25, 0.25) * hw;
    else
    {
        float tooth = 0.27 * saturate(1 - stop / 0.7) - abs(frac(u / 0.6) - 0.5) * 0.6;
        float teeth = lerp(saturate(tooth / wu + 0.5), 0.45 * saturate(1 - stop / 0.7), saturate(wu * 3 - 0.5));
        paint += f.Band(stop, 0.35, 0.35) * teeth * hw;
    }
}
float worn = saturate(0.95 - age * 0.35 * mid.a + (stones.r - 0.55) * 0.9 - crack);
paint = saturate(paint) * worn;
colour = lerp(colour, float3(0.62, 0.61, 0.56) * (0.85 + 0.3 * low.a), paint);
rough = lerp(rough, 0.6, paint);

Roughness = saturate(rough);
Normal = normalize(VertexN + float3(bump * (0.55 - 0.3 * paint), 0));
return colour;
'''

PAVEMENT = '''
float u = UV0.x, v = UV0.y;
float4 low = Texture2DSample(Noise, NoiseSampler, P / 7.0);
float4 big = Texture2DSample(Noise, NoiseSampler, P / 53.0);
float3 stones = Texture2DSample(Stones, StonesSampler, f.Turn(P, 0.3) / 1.1).rgb;
float2 bump = f.Turn(Texture2DSample(StonesN, StonesNSampler, f.Turn(P, 0.3) / 1.1).xy * 2 - 1, -0.3);
float3 colour = float3(0.175, 0.162, 0.148) * (1 + (stones.r - 0.5) * 0.6 + (low.a - 0.5) * 0.35 + (big.r - 0.5) * 0.3);
colour *= 1 - 0.45 * Texture2DSample(Noise, NoiseSampler, P / 6.0).g;
// the top of the kerb stones along the road
float kerb = 1 - saturate((u - 0.15) / max(fwidth(u), 0.001) + 0.5);
float joint = f.Dash(v, 0.012, 1.0);
float3 stone = float3(0.27, 0.225, 0.20) * (0.75 + 0.6 * stones.r) * (1 - 0.6 * joint);
colour = lerp(colour, stone, kerb);
colour *= 1 - 0.5 * f.Band(u, 0.16, 0.008);
Roughness = saturate(lerp(0.9, 0.75, kerb) + (stones.g - 0.5) * 0.2);
Normal = normalize(VertexN + float3(bump * 0.35, 0));
return colour;
'''

KERB = '''
// UV0: height, metres along the road
float3 stones = Texture2DSample(Stones, StonesSampler, float2(UV0.y, UV0.x) / 1.1).rgb;
float3 colour = float3(0.25, 0.21, 0.19) * (0.75 + 0.6 * stones.r) * (1 - 0.6 * f.Dash(UV0.y, 0.012, 1.0));
colour *= 0.65 + 0.35 * smoothstep(0.0, 0.1, UV0.x);
Roughness = 0.8;
Normal = VertexN;
return colour;
'''

SHOULDER = '''
float u = UV0.x;
float4 low = Texture2DSample(Noise, NoiseSampler, P / 6.0);
float4 big = Texture2DSample(Noise, NoiseSampler, f.Turn(P, 1.1) / 41.0);
float2 st = P / 3.1;
float3 stones = Texture2DSample(Stones, StonesSampler, st).rgb;
float2 bump = Texture2DSample(StonesN, StonesNSampler, st).xy * 2 - 1;
float3 gravel = float3(0.205, 0.175, 0.135) * (0.35 + 1.3 * stones.r) * (1 + (big.a - 0.5) * 0.4);
float3 grass = lerp(float3(0.055, 0.085, 0.022), float3(0.14, 0.125, 0.05), low.a) * (0.5 + stones.b);
float green = smoothstep(0.3, 0.7, u + (low.r - 0.5) * 1.3 + (stones.b - 0.5) * 0.4);
Roughness = 0.97;
Normal = normalize(VertexN + float3(bump * 0.9, 0));
return lerp(gravel, grass, green);
'''

CONCRETE = '''
float3 pos = WorldPos * 0.01;
float2 side = float2(pos.x + pos.y, pos.z);
float4 low = Texture2DSample(Noise, NoiseSampler, side / 6.0);
float4 streak = Texture2DSample(Noise, NoiseSampler, float2(side.x / 3.0, side.y / 29.0));
float3 stones = Texture2DSample(Stones, StonesSampler, abs(VertexN.z) > 0.7 ? P / 2.0 : side / 2.0).rgb;
float3 colour = float3(0.33, 0.315, 0.29) * (1 + (low.a - 0.5) * 0.45 + (stones.r - 0.5) * 0.3);
colour *= 1 - (1 - abs(VertexN.z)) * smoothstep(0.55, 0.8, streak.r) * 0.45;
colour *= 1 - 0.4 * f.Dash(UV0.y, 0.015, 4.0);
colour *= 1 - 0.3 * Texture2DSample(Noise, NoiseSampler, side / 7.0).g;
Roughness = saturate(0.82 + (stones.g - 0.5) * 0.3);
Normal = VertexN;
return colour;
'''

BALLAST = '''
float2 st = P / 7.0;
float3 stones = Texture2DSample(Stones, StonesSampler, st).rgb;
float2 bump = Texture2DSample(StonesN, StonesNSampler, st).xy * 2 - 1;
float4 low = Texture2DSample(Noise, NoiseSampler, P / 13.0);
Roughness = 0.95;
Normal = normalize(VertexN + float3(bump * 1.2, 0));
return float3(0.17, 0.145, 0.125) * (0.2 + 1.6 * stones.r) * (1 + (low.a - 0.5) * 0.4);
'''

WATER = '''
// the Etsch: cold, turbid green, pale gravel shallows at the banks
float u = UV0.x, v = UV0.y, W = UV1.x;
float bank = min(u, W - u);
float4 slow = Texture2DSample(Noise, NoiseSampler, float2(u / 48.0, (v - Time * 0.6) / 120.0));
float depth = smoothstep(0.0, 11.0, bank + (slow.r - 0.5) * 9);
float3 colour = lerp(float3(0.100, 0.102, 0.072), float3(0.047, 0.082, 0.064), smoothstep(0.0, 0.5, depth));
colour = lerp(colour, float3(0.026, 0.053, 0.046), smoothstep(0.5, 1.0, depth));
colour *= 1 + (slow.a - 0.5) * 0.35;
// ripples: the slope of two layers of noise that drift downstream
float2 slope = 0;
float2 size[2] = { float2(24.0, 48.0), float2(12.0, 16.0) };
float speed[2] = { 1.1, 1.6 };
for (int i = 0; i < 2; i++)
{
    float2 q = float2(u / size[i].x, (v - Time * speed[i]) / size[i].y);
    float e = 1.0 / 256.0;
    float h = Texture2DSample(Noise, NoiseSampler, q).r;
    slope += float2(Texture2DSample(Noise, NoiseSampler, q + float2(e, 0)).r - h,
                    Texture2DSample(Noise, NoiseSampler, q + float2(0, e)).r - h) * (i == 0 ? 1.6 : 0.9);
}
float foam = (1 - smoothstep(0.2, 1.3, bank + (slow.a - 0.5) * 3)) * smoothstep(0.55, 0.75, slow.r);
colour = lerp(colour, float3(0.3, 0.32, 0.29), foam * 0.6);
Roughness = lerp(0.07, 0.5, foam);
Normal = normalize(VertexN + float3(slope, 0));
return colour;
'''

TUNNEL_WALL = '''
// painted light up to about 3 m, dirty at the foot
float h = UV0.x, v = UV0.y;
float4 low = Texture2DSample(Noise, NoiseSampler, float2(v / 9.0, WorldPos.z * 0.01 / 9.0));
float4 fine = Texture2DSample(Noise, NoiseSampler, float2(v / 2.3, WorldPos.z * 0.01 / 2.3));
float3 colour = float3(0.50, 0.49, 0.44) * (1 + (low.a - 0.5) * 0.3);
colour *= lerp(1, 0.45, smoothstep(0.45, 0.75, low.r) * 0.7);
colour *= 1 - 0.35 * f.Dash(v, 0.03, 6.0) - 0.2 * (fine.g);
Roughness = 0.55;
Normal = VertexN;
return colour;
'''

TUNNEL_LAMP = '''
Roughness = 0.4;
Normal = VertexN;
Glow = float3(1.0, 0.86, 0.66) * 14000;
return float3(0.8, 0.8, 0.8);
'''

PAINT = '''
float4 low = Texture2DSample(Noise, NoiseSampler, P / 3.0);
Roughness = 0.6;
Normal = VertexN;
return float3(0.62, 0.62, 0.60) * (0.8 + 0.35 * low.a);
'''

STEEL = '''
Roughness = 0.5;
Normal = VertexN;
return float3(0.20, 0.23, 0.22);
'''

PITCH = '''
// UV0 metres from a corner along the short and the long side, UV1 size, UV2.x 1 football, 2 tennis, 3 sand
float2 q = UV0, S = UV1;
int kind = (int)round(UV2.x);
float4 big = Texture2DSample(Noise, NoiseSampler, P / 23.0);
float3 stones = Texture2DSample(Stones, StonesSampler, P / 1.1).rgb;
float3 colour = float3(0.045, 0.115, 0.028) * (frac(q.y / 8.0) > 0.5 ? 1.12 : 0.92);
float white = 0;
Roughness = 0.95;
if (kind == 1)
{
    float2 m = 1.5;
    float2 c = q - S * 0.5;
    float2 e = S * 0.5 - m;
    float2 a = abs(c);
    float inX = step(a.x, e.x + 0.05), inY = step(a.y, e.y + 0.05);
    white = max(f.Band(a.x, e.x, 0.05) * inY, f.Band(a.y, e.y, 0.05) * inX);
    white = max(white, f.Band(c.y, 0, 0.05) * inX);
    white = max(white, f.Band(length(c), 5.0, 0.05));
    float box = e.y - 7.5;
    white = max(white, f.Band(a.y, box, 0.05) * step(a.x, 8.0));
    white = max(white, f.Band(a.x, 8.0, 0.05) * step(box, a.y) * inY);
}
else if (kind == 2)
{
    colour = float3(0.27, 0.085, 0.04);
    float2 c = float2((frac(q.x / (S.x * 0.5)) - 0.5) * S.x * 0.5, q.y - S.y * 0.5);
    float2 a = abs(c);
    float inX = step(a.x, 5.5), inY = step(a.y, 11.9);
    white = max(f.Band(a.x, 5.485, 0.03), f.Band(a.x, 4.115, 0.03)) * inY;
    white = max(white, f.Band(a.y, 11.885, 0.04) * inX);
    white = max(white, f.Band(a.y, 6.4, 0.03) * step(a.x, 4.13));
    white = max(white, f.Band(c.x, 0, 0.03) * step(a.y, 6.4));
}
else if (kind == 3)
{
    colour = float3(0.42, 0.35, 0.24);
}
colour *= (0.75 + 0.5 * stones.r) * (1 + (big.a - 0.5) * 0.35);
Normal = VertexN;
return lerp(colour, float3(0.6, 0.6, 0.58), white * 0.9);
'''

# the land: meadows, forest floor on steeper ground, rock on cliffs
TERRAIN = '''
float up = VertexN.z;
// patterns come from above on flat land and from the side on cliffs, otherwise they would be drawn out there
float3 w = pow(abs(VertexN), 4);
w /= w.x + w.y + w.z;
#define SIDES(T, S, size) (w.z * Texture2DSample(T, S, P / (size)) + w.x * Texture2DSample(T, S, WorldPos.yz * 0.01 / (size)) + w.y * Texture2DSample(T, S, WorldPos.xz * 0.01 / (size)))
float4 huge = Texture2DSample(Noise, NoiseSampler, f.Turn(P, 0.7) / 910.0);
float4 big = Texture2DSample(Noise, NoiseSampler, P / 170.0);
float4 mid = SIDES(Noise, NoiseSampler, 31.0);
float4 small = SIDES(Noise, NoiseSampler, 4.3);
float3 stones = SIDES(Stones, StonesSampler, 1.7).rgb;
float2 bump = (Texture2DSample(StonesN, StonesNSampler, P / 1.7).xy * 2 - 1) * w.z;
float3 meadow = lerp(float3(0.060, 0.095, 0.026), float3(0.120, 0.125, 0.045), saturate(huge.r * 0.9 + (mid.a - 0.5) * 0.8));
meadow = lerp(meadow, float3(0.040, 0.075, 0.020), smoothstep(0.5, 0.75, big.a) * 0.7);
float3 wood = lerp(float3(0.036, 0.050, 0.020), float3(0.075, 0.062, 0.036), saturate(mid.r + (small.a - 0.5)));
float layers = Texture2DSample(Noise, NoiseSampler, float2((P.x + P.y) / 60.0, WorldPos.z * 0.01 / 14.0)).r;
float3 rock = lerp(float3(0.150, 0.110, 0.095), float3(0.270, 0.225, 0.195), saturate(layers * 0.8 + (small.r - 0.5) * 0.8));
float edge = (mid.a - 0.5) * 0.16 + (small.a - 0.5) * 0.10;
float3 colour = lerp(wood, meadow, smoothstep(0.86, 0.95, up + edge));
colour = lerp(rock, colour, smoothstep(0.66, 0.76, up + edge));
colour *= (0.72 + 0.56 * stones.r) * (0.75 + 0.5 * small.a);
Roughness = 0.96;
Normal = normalize(VertexN + float3(bump * 0.55, 0));
return colour;
'''

MATERIALS = dict(M_TunnelWall=TUNNEL_WALL, M_TunnelLamp=TUNNEL_LAMP, M_Paint=PAINT, M_Steel=STEEL, M_Pitch=PITCH,
                 M_Terrain=TERRAIN, M_TerrainHole=TERRAIN, M_Asphalt=ASPHALT, M_Pavement=PAVEMENT, M_Kerb=KERB, M_Shoulder=SHOULDER,
                 M_Concrete=CONCRETE, M_Ballast=BALLAST, M_Water=WATER)


def import_textures(source, folder):
    out = {}
    for name in TEXTURES:
        task = unreal.AssetImportTask()
        task.filename = f'{source}/textures/{name}.png'
        task.destination_path = folder
        task.automated = task.replace_existing = True
        task.save = False
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
        t = assets.load_asset(f'{folder}/{name}')
        t.set_editor_property('srgb', False)
        t.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_BC7)
        assets.save_loaded_asset(t, False)
        out[name] = t
    return out


def node(material, kind, x, y, **props):
    n = edit.create_material_expression(material, kind, x, y)
    for key, value in props.items():
        n.set_editor_property(key, value)
    return n


def build_material(m, code, textures, hole=False):
    glow = 'Glow =' in code
    sources = dict(
        WorldPos=node(m, unreal.MaterialExpressionWorldPosition, -900, -300),
        VertexN=node(m, unreal.MaterialExpressionVertexNormalWS, -900, -200),
        Time=node(m, unreal.MaterialExpressionTime, -900, -100))
    for i in range(4):
        sources[f'UV{i}'] = node(m, unreal.MaterialExpressionTextureCoordinate, -900, i * 80, coordinate_index=i)
    for i, (name, texture) in enumerate((('Stones', textures['T_RoadStones']), ('StonesN', textures['T_RoadStonesN']),
                                         ('Noise', textures['T_RoadNoise']))):
        sources[name] = node(m, unreal.MaterialExpressionTextureObject, -900, 350 + i * 150, texture=texture,
                             sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    inputs = []
    for name in sources:
        pin = unreal.CustomInput()
        pin.set_editor_property('input_name', name)
        inputs.append(pin)
    extras = []
    for name, kind in (('Roughness', unreal.CustomMaterialOutputType.CMOT_FLOAT1),
                       ('Normal', unreal.CustomMaterialOutputType.CMOT_FLOAT3),
                       *((('Glow', unreal.CustomMaterialOutputType.CMOT_FLOAT3),) if glow else ())):
        pin = unreal.CustomOutput()
        pin.set_editor_property('output_name', name)
        pin.set_editor_property('output_type', kind)
        extras.append(pin)
    custom = node(m, unreal.MaterialExpressionCustom, -350, 0, code=COMMON + code, inputs=inputs,
                  additional_outputs=extras, output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    for name, source in sources.items():
        edit.connect_material_expressions(source, '', custom, name)
    edit.connect_material_property(custom, 'return', unreal.MaterialProperty.MP_BASE_COLOR)
    edit.connect_material_property(custom, 'Roughness', unreal.MaterialProperty.MP_ROUGHNESS)
    edit.connect_material_property(custom, 'Normal', unreal.MaterialProperty.MP_NORMAL)
    if glow:
        edit.connect_material_property(custom, 'Glow', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    if hole:
        m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
        mask = node(m, unreal.MaterialExpressionLandscapeVisibilityMask, -350, 400)
        edit.connect_material_property(mask, '', unreal.MaterialProperty.MP_OPACITY_MASK)


def materials(source, folder):
    textures = import_textures(source, folder)
    out = {}
    for name, code in MATERIALS.items():
        path = f'{folder}/{name}'
        version = hashlib.sha1((COMMON + code).encode()).hexdigest()[:12]
        if assets.does_asset_exist(path):
            m = assets.load_asset(path)
        else:
            tools = unreal.AssetToolsHelpers.get_asset_tools()
            m = tools.create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
        if assets.get_metadata_tag(m, TAG) != version:
            edit.delete_all_material_expressions(m)
            m.set_editor_property('tangent_space_normal', False)
            build_material(m, code, textures, name == 'M_TerrainHole')
            # the ground of the fields lies on the terrain, and the weather on everything
            if name.startswith('M_Terrain') and assets.does_asset_exist(f'{field_ground.FOLDER}/MF_FieldGround'):
                field_ground.add(m)
            if assets.does_asset_exist(sky_surface.FUNCTION):
                sky_surface.ground(m)
            edit.set_material_usage(m, unreal.MaterialUsage.MATUSAGE_NANITE)
            edit.recompile_material(m)
            assets.set_metadata_tag(m, TAG, version)
            assets.save_loaded_asset(m, False)
        out[name] = m
    return out
