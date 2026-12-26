"""Import build/sky/ and make the materials of the sky. Run with tools/import-sky.ps1.

Everything lands in /Game/Hoamat/Sky/Generated and is replaced by the next run. /Game/Hoamat/Sky/Test holds copies of
the ground materials with the wet and snowy surface in them, for the pictures of tools/test-sky.ps1 only.
"""
import json
import os

import unreal

import sky_surface

ROOT = '/Game/Hoamat/Sky'
GENERATED, TEST = ROOT + '/Generated', ROOT + '/Test'
assets = unreal.EditorAssetLibrary
edit = unreal.MaterialEditingLibrary
Prop = unreal.MaterialProperty
Out = unreal.CustomMaterialOutputType

VECTORS = ['SnowLow', 'SnowHigh', 'FilmLow', 'FilmHigh', 'PoolLow', 'PoolHigh', 'Wind', 'Falling', 'Sun', 'Moon', 'StarX', 'StarY', 'StarZ', 'Night',
           'Clouds', 'CloudsAt', 'RainFall', 'SnowFall', 'Streak', 'Camera', 'Roofs', 'Flash']
# what a material shows in the editor, where no weather runs
DEFAULTS = dict(Falling=(0, 0, 15, .7), Sun=(.5, .5, .7, 0), Moon=(0, 0, -1, 0), StarX=(1, 0, 0, 0), StarY=(0, 1, 0, 0), StarZ=(0, 0, 1, 0),
                Clouds=(.3, .06, 1, .3), Flash=(0, 0, 0, 0), Streak=(0, 0, -850, 0))


def log(text):
    unreal.log('HOAMAT ' + text)


# ---- code of the materials. WorldPos in cm, all MPC vectors by their names ----

CLOUDS = '''
// Clouds: r cover, g density per metre, b heaped, a on ridges. CloudsAt: xy drift in km, z high clouds, w rain
float3 km = WorldPos * 0.00001;
float2 flow = km.xy - CloudsAt.xy;
float h = saturate(Height);
float4 map = Texture2DSampleLevel(CloudMap, CloudMapSampler, flow / 46.0, 0);
float2 land = float2((km.x + 40.0) / 80.0, (km.y + 20.0) / 60.0);
float ridge = Texture2DSampleLevel(Ridges, RidgesSampler, land, 0).r * 2 - 1;
float field = lerp(map.g, map.r, saturate(Clouds.b * 1.5)) + ridge * Clouds.a;
// the threshold gives the share of the sky; the soft edge makes clouds thin at their rim
float soft = lerp(0.5, 0.22, Clouds.b);
float over = field - (1 - Clouds.r * (1 + soft));
// single heaps on a blue sky have a shape of their own; closed skies and storms are layers
float single = saturate((Clouds.b - 0.7) * 4) * saturate((0.6 - Clouds.r) * 4);
Conservative = saturate((over + 0.06 * single) / soft);
if (Conservative <= 0.001) return 0;

float3 p = float3(flow, km.z) + float3(h * 0.35, h * 0.15, 0);
float4 noise = Texture3DSampleLevel(Shape, ShapeSampler, p / lerp(6.5, 3.4, Clouds.b), 0);
float3 fine = Texture3DSampleLevel(Detail, DetailSampler, p / 0.93 + noise.r * 0.3, 0).rgb;
float d = 0;
[branch] if (single < 1 && over > 0)
{
    // heaped clouds have flat feet and narrow towards their top; wide ones rise higher. Layers are flat on both sides
    float cover = saturate(over / soft);
    float billow = noise.g * 0.55 + noise.b * 0.3 + noise.a * 0.15;
    float wide = saturate(over / (soft * 2.6));
    float top = lerp(0.62 + 0.38 * map.a, lerp(0.2, 1, wide * (0.55 + 0.45 * map.a)), Clouds.b);
    float up = saturate(h / top);
    float feet = smoothstep(0, lerp(0.2, 0.06, Clouds.b), h);
    float flat = 1 - smoothstep(0.7, 1, up);
    // bulges need a heap under them. They push its wall out and in, round at the top and not pointed
    float swell = (billow - 0.45) * 0.9 * saturate(up * 3);
    swell *= swell > 0 ? smoothstep(0.02, 0.3, wide) : 1;
    float heap = saturate((wide + swell - 0.3 * pow(up, 3)) * 4) * (1 - smoothstep(0.8, 1, up - swell * 0.4));
    float shape = feet * lerp(flat, heap, saturate(Clouds.b * 1.6));
    float body = cover * shape;
    if (body > 0.001)
    {
        d = saturate((saturate(noise.r * 0.75 + billow * 0.55) - (1 - body)) / max(body, 0.05));
        float wisps = fine.r * 0.6 + fine.g * 0.28 + fine.b * 0.12;
        // torn at the foot, cauliflower at the top
        float eat = lerp(1 - wisps, 1 - wisps * wisps, saturate(h * 5)) * lerp(0.28, 0.38, Clouds.b);
        d = saturate((d - eat * (1 - d)) / (1 - eat * (1 - d) + 0.001));
        // a closed layer has no holes
        d = max(d, saturate(Clouds.r * 2.2 - 1.3) * shape * (0.35 + 0.4 * noise.r));
    }
    d *= 1 - single;
}
[branch] if (single > 0)
{
    // the map alone gives round discs
    float rough = Texture2DSampleLevel(CloudMap, CloudMapSampler, flow / 9.7 + float2(0.37, 0.11), 0).a - 0.5;
    float rim = over + rough * 0.12 - 0.05;
    if (rim > 0.001)
    {
        // bulges on bulges, from 700 m down to 40 m. They push the wall out and in above the foot
        float puff = dot(noise.gba - 0.5, float3(0.5, 0.34, 0.22)) + dot(fine - 0.5, float3(0.16, 0.1, 0.05));
        float wide = saturate((rim + puff * lerp(0.12, 0.42, saturate(h * 5)) * saturate(rim * 9)) / (soft * 1.9));
        // the height of the heap over this place falls to nothing at the rim, so all stands on one foot and nothing floats
        float top = sqrt(wide * (2 - wide)) * (0.45 + 0.55 * map.a) * lerp(0.16, 1, saturate(rim * 2.6));
        float room = top + puff * 0.55 * min(top, 0.5) - h;
        float shape = saturate(room / 0.07) * smoothstep(0, 0.05, h + (noise.r - 0.5) * 0.05);
        // small clouds are thin and torn, big ones only at their skin
        float thick = saturate(rim * 6);
        float eat = (1 - dot(fine, float3(0.5, 0.3, 0.2))) * lerp(1.1, 0.5, thick);
        float puffy = saturate((shape - eat * (1 - shape)) / (1 - eat * (1 - shape) + 0.001));
        d += puffy * lerp(0.25, 1, thick) * single;
    }
}
Conservative = d;
float flash = Flash.w * exp(-dot(km - Flash.xyz, km - Flash.xyz) / 2.2);
Emissive = flash * d * Clouds.g * float3(5000, 5600, 8000);
// the glow of the night sky is not a light, so the clouds would be black holes in it: they give a fifth of it back, and a little of the villages below
float3 glow = Night.rgb * float3(0.2, 0.18, 0.15) + Sun.w * (1 - h) * float3(0.0008, 0.0006, 0.0004);
Emissive += glow * saturate((-Sun.z - 0.02) * 6) * d * Clouds.g * (0.45 + 0.75 * h);
return d * Clouds.g * (0.45 + 0.75 * h);
'''

DOME = '''
// StarX to StarZ turn the world into the star map. Night: rgb glow, w stars
float3 v = normalize(Dir);
float up = v.z;
float3 sky = SkyView;
float air = exp(-0.16 / (max(up, 0.0) + 0.06));
float3 beyond = 0;
if (up > -0.02 && Night.w > 0.001)
{
    float3 q = float3(dot(v, StarX.xyz), dot(v, StarY.xyz), dot(v, StarZ.xyz));
    // size of a pixel as an angle; a star is about two of them wide and keeps its light
    float px = max(length(fwidth(v)), 0.0002) * 1.1;
    float area = 3.0 * px * px;
    float3 light = 0;
    [loop] for (int i = 0; i < STAR_COUNT; i++)
    {
        float3 off = q - StarList[i].xyz;
        float r2 = dot(off, off);
        [branch] if (r2 < px * px * 16)
        {
            float bv = StarTint[i];
            float3 tint = lerp(float3(0.72, 0.84, 1.15), float3(1.25, 0.95, 0.62), saturate(bv * 0.6 + 0.15));
            // the eye sees bright stars bigger
            light += tint * StarList[i].w * (exp(-r2 / (px * px)) + saturate(StarList[i].w - 0.2) * 0.10 * exp(-r2 / (px * px * 5)));
        }
    }
    // faint stars: one or none in each cell of a cube map
    float3 a = abs(q);
    float side = a.x > a.y && a.x > a.z ? 0 : a.y > a.z ? 1 : 2;
    float2 uv = side == 0 ? q.yz / a.x : side == 1 ? q.xz / a.y : q.xy / a.z;
    float face = side * 2 + (side == 0 ? q.x > 0 : side == 1 ? q.y > 0 : q.z > 0);
    float milky = dot(q, float3(-0.8677, -0.1981, 0.4560));
    float centre = saturate(dot(q, float3(-0.0549, -0.8734, -0.4838)) * 0.5 + 0.5);
    for (int k = 0; k < 2; k++)
    {
        float cells = k == 0 ? 27 : 80;
        float2 cell = floor((uv * 0.5 + 0.5) * cells);
        float3 s = float3(cell, face + k * 17);
        float4 rnd = frac(sin(float4(dot(s, float3(127.1, 311.7, 74.7)), dot(s, float3(269.5, 183.3, 246.1)), dot(s, float3(113.5, 271.9, 124.6)), dot(s, float3(71.7, 97.3, 201.1)))) * 43758.5453);
        // close to the edge of its cell a star would be cut
        float rim = k == 0 ? 0.05 : 0.13;
        float2 at = ((cell + rim + (1 - 2 * rim) * rnd.xy) / cells) * 2 - 1;
        float3 star = normalize(side == 0 ? float3(sign(q.x), at) : side == 1 ? float3(at.x, sign(q.y), at.y) : float3(at, sign(q.z)));
        float3 off = q - star;
        // three times as many stars with every magnitude, as in the real sky: many faint ones, few bright ones
        float mag = k == 0 ? max(2.8, 5.3 + 2.1 * log10(rnd.z + 0.001)) : max(5.0, 6.7 + 2.1 * log10(rnd.z + 0.001));
        // they stand in groups and gaps, not evenly
        float group = Texture2DSampleLevel(CloudMap, CloudMapSampler, uv * 0.9 + face * 0.17, 2).a;
        float few = (k == 0 ? 0.36 : lerp(0.22, 0.85, exp(-milky * milky * 14))) * smoothstep(0.2, 0.75, group) * 1.6;
        light += (rnd.w < few) * pow(10, -0.4 * mag) * lerp(float3(0.8, 0.9, 1.1), float3(1.15, 0.95, 0.7), frac(rnd.w * 37.7)) * exp(-dot(off, off) / (px * px));
    }
    // a star of magnitude 0 gives 2.5 millionths of a lux
    beyond = light * 2.5e-6 / area;
    // Milky Way: brighter towards Sagittarius, with the dark rift
    float cloud = Texture2DSampleLevel(CloudMap, CloudMapSampler, float2(atan2(q.y, q.x) * 0.31831, milky) * 1.5, 1).g;
    float rift = Texture2DSampleLevel(CloudMap, CloudMapSampler, float2(atan2(q.y, q.x) * 0.31831, milky) * 3.0 + 0.3, 1).a;
    float band = exp(-milky * milky * lerp(60, 26, centre)) * (0.35 + 0.95 * centre * centre) * (0.45 + 0.8 * cloud);
    band *= 1 - 0.65 * exp(-milky * milky * 260) * smoothstep(0.35, 0.7, rift) * centre;
    beyond += band * float3(0.00062, 0.0006, 0.00058);
    beyond *= Night.w * air;
}
// moon: a rough grey ball, lit by the sun
float3 m = Moon.xyz;
float c = dot(v, m);
if (c > 0.99990 && up > -0.02)
{
    float3 right = normalize(cross(float3(0, 0, 1), m));
    float3 high = cross(m, right);
    float2 disk = float2(-dot(v, right), dot(v, high)) / 0.00452;
    float r2 = dot(disk, disk);
    float edge = saturate((1 - sqrt(r2)) * 0.00452 / max(length(fwidth(v)), 1e-6) + 0.5);
    if (edge > 0)
    {
        float z = sqrt(saturate(1 - r2));
        float3 n = normalize(-right * disk.x + high * disk.y - m * z);
        // the moon's north leans with its height in the south; near enough: towards the pole of the sky
        float3 pole = float3(StarX.z, StarY.z, StarZ.z);
        pole = normalize(float3(0, -0.6907, 0.7231) - m * dot(m, float3(0, -0.6907, 0.7231)));
        float3 west = cross(pole, m);
        float2 face2 = float2(dot(n, west), dot(n, pole));
        float grey = Texture2DSampleLevel(MoonMap, MoonMapSampler, float2(face2.x, -face2.y) * 0.5 + 0.5, 0).r;
        float lit = saturate(dot(n, Sun.xyz));
        lit = lit / (lit + max(z, 0.02)) * 2;
        // light of the moon on the ground here, spread over its disk; earth shine on the dark side
        float full = 0.32 / 6.4e-5;
        float3 ball = full * MoonAir * grey * 1.25 * (lit + 0.00012);
        beyond = lerp(beyond, ball, edge);
    }
}
// high clouds on a layer 9 km up
float3 high2 = 0;
float veil = 0;
if (up > 0.015)
{
    float2 at = (Camera.xy * 0.00001 + v.xy / (up + 0.02) * 9.0 - CloudsAt.xy * 1.6);
    float4 a1 = Texture2DSampleLevel(CloudMap, CloudMapSampler, at / 74.0, 0);
    float4 a2 = Texture2DSampleLevel(CloudMap, CloudMapSampler, at.yx / 21.0, 0);
    float amount = saturate(CloudsAt.z);
    veil = saturate((a1.b - (1 - amount * 1.15)) / 0.6) * (0.55 + 0.65 * a2.b);
    veil *= smoothstep(0.015, 0.14, up) * 0.62;
    float s = dot(v, Sun.xyz);
    // forward scattering of ice, and the faint ring at 22 degrees
    float g = 0.75;
    float phase = 0.62 * (1 - g * g) / pow(1 + g * g - 2 * g * s, 1.5) / 12.566 + 0.38 / 12.566 * 1.6;
    float ring = (acos(clamp(s, -0.9999, 0.9999)) - 0.384) / 0.018;
    phase += 0.025 * exp(-ring * ring);
    high2 = SunHigh * phase * 0.9 + MoonHigh * 0.1 + SkyFar * 0.9;
}
float3 disk2 = SunDisk * (1 - saturate(veil * 1.4));
return (sky + disk2 + beyond) * (1 - veil) + high2 * veil + Night.rgb * (1.4 - saturate(up)) * saturate((-Sun.z - 0.02) * 6);
'''

SURFACE = '''
// metres above the sea, in bands of 300 m from 200 m on
// the snow line follows no contour: shade, wind and woods move it up and down
float2 P = WorldPos.xy * 0.01;
float4 n3 = Texture2DSample(CloudMap, CloudMapSampler, P / 2300.0);
// south slopes lose their snow first
float band = clamp((WorldPos.z * 0.01 - 200 - VertexN.y * 260 + (n3.g - 0.5) * 240 + (n3.a - 0.5) * 120) / 300, 0, 6.999);
float4 low = saturate(1 - abs(band - float4(0, 1, 2, 3))), high = saturate(1 - abs(band - float4(4, 5, 6, 7)));
float film = saturate((dot(FilmLow, low) + dot(FilmHigh, high)) * 2);
float pool = (dot(PoolLow, low) + dot(PoolHigh, high)) / 8;
float deep = dot(SnowLow, low) + dot(SnowHigh, high);

Wetness = 0;
SnowCover = 0;
float3 n = normalize(Normal);
float3 colour = BaseColor;
Roughness2 = Roughness;
if (film + pool + deep <= 0.001)
{
    Normal2 = n;
    return colour;
}
float4 n1 = Texture2DSample(CloudMap, CloudMapSampler, P / 23.0);
float4 n2 = Texture2DSample(CloudMap, CloudMapSampler, float2(P.y, -P.x) / 7.3);
float4 n4 = Texture2DSample(CloudMap, CloudMapSampler, float2(P.x + P.y, P.x - P.y) / 211.0);

// under roofs it stays dry; the picture from above covers the surroundings of the camera
float open = 1;
if (Roofs.w > 1)
{
    float2 uv = float2((WorldPos.y - Roofs.y) / Roofs.w + 0.5, 0.5 - (WorldPos.x - Roofs.x) / Roofs.w);
    float2 rim = min(uv, 1 - uv);
    float inside = saturate(min(rim.x, rim.y) * 20);
    if (inside > 0)
    {
        // rain is blown a little under the edge, and the edge is soft
        float2 blur = (n2.ga - 0.5) * 0.012;
        float dry = 0;
        for (int i = 0; i < 4; i++)
        {
            float2 o = float2(i & 1, i >> 1) * 0.006 - 0.003;
            float roof = Roofs.z - Texture2DSampleLevel(RoofMap, RoofMapSampler, uv + o + blur, 0).r;
            dry += roof > WorldPos.z + 45;
        }
        open = 1 - dry * 0.25 * inside;
    }
}
film *= open;
pool *= open;

float level = VertexN.z;
// water runs off steep ground
float hold = saturate(level * 1.3 + 0.1);
float wet = saturate(film * 1.35 - (1 - film) * n2.g * 0.7) * hold;
colour *= lerp(1, lerp(0.92, 0.42 + 0.25 * dot(colour, 0.333), saturate(Porosity)), wet);
// a film shines on sealed ground; grass and earth only get darker
Roughness2 = lerp(Roughness, lerp(Roughness * 0.85, max(0.27, Roughness * 0.5), saturate(Puddles * 1.4)), wet * 0.9);

// hollows fill from their deepest places
float hollow = n1.g * 0.42 + n2.a * 0.28 + n4.g * 0.3;
float flat = smoothstep(0.985, 0.998, level);
float water = saturate((hollow - (1.02 - 0.62 * pool * Puddles)) / 0.07) * flat * saturate(Puddles * 3) * saturate(pool * 20);
float rim2 = saturate((hollow - (0.9 - 0.62 * pool * Puddles)) / 0.12) * flat * saturate(Puddles * 3) * saturate(pool * 20);
colour *= 1 - 0.3 * rim2 * Porosity;
Roughness2 = lerp(Roughness2, 0.3, rim2 * 0.6);
if (water > 0)
{
    float2 wave = 0;
    float far = saturate(1 - distance(WorldPos, Camera.xyz) / 3500);
    if (Falling.x > 0.05 && far > 0 && open > 0.1)
    {
        // rings of drops: one drop in each cell and beat
        for (int k = 0; k < 3; k++)
        {
            float2 q = P * (3.1 + k * 1.3) + k * 7.7;
            float2 cell = floor(q);
            float beat = Wind.w * (1.3 + k * 0.23) + frac(sin(dot(cell, float2(12.99, 78.23))) * 43758.5);
            float2 s = cell + floor(beat) * 3.17;
            float2 rnd = frac(sin(float2(dot(s, float2(127.1, 311.7)), dot(s, float2(269.5, 183.3)))) * 43758.5);
            float2 off = frac(q) - 0.3 - 0.4 * rnd;
            float t = frac(beat), r = length(off);
            float ring = sin((r - t * 0.42) * 62) * exp(-(r - t * 0.42) * (r - t * 0.42) * 225) * (1 - t) * (rnd.x * 5 < Falling.x + 0.6);
            wave += off / max(r, 0.01) * ring;
        }
        wave *= 0.22 * far;
    }
    wave += (n2.rg - 0.5) * 0.004 * length(Wind.xy);
    colour = lerp(colour, colour * 0.55, water);
    Roughness2 = lerp(Roughness2, 0.045, water);
    n = normalize(lerp(n, normalize(float3(wave, 1)), water));
}

// snow: first in the hollows and on level ground, at last everywhere but on steep walls
float amount = deep * Snow * saturate(0.25 + open * 0.75);
float stay = smoothstep(0.42, 0.72, lerp(n.z, level, saturate(amount * 0.12)));
float patches = n4.a * 0.45 + n1.a * 0.35 + n2.g * 0.2;
float white = saturate((saturate(amount / 4.5) * 1.6 - patches * 0.95) / 0.4) * stay;
if (white > 0)
{
    float3 fresh = float3(0.80, 0.83, 0.87) * (0.94 + 0.08 * n2.r);
    colour = lerp(colour, fresh, white);
    Roughness2 = lerp(Roughness2, 0.72, white);
    float3 calm = normalize(VertexN + float3((n2.rg - 0.5) * 0.10 + (n1.rg - 0.5) * 0.12, 0));
    n = normalize(lerp(n, calm, white * saturate(0.35 + amount * 0.06)));
}
Wetness = max(wet, water) * (1 - white);
SnowCover = white;
Normal2 = n;
return colour;
'''

DROP = '''
// Box.x side of the box, y layer. Each square finds its place in the box around the camera and follows the fall
float2 corner = UV0;
float4 rnd = float4(UV1, UV2);
rnd = frac(rnd + Box.y * float4(0.37, 0.71, 0.13, 0.53));
float box = Box.x;
float3 fall = FALL.xyz;
float3 place = Camera.xyz + (frac(rnd.xyz + (fall - Camera.xyz) / box) - 0.5) * box;
SWAY
float amount = AMOUNT;
float3 toEye = Camera.xyz - place;
float away = length(toEye);
float keep = rnd.w < amount;
// roofs: nothing falls below them
if (Roofs.w > 1)
{
    float2 uv = float2((place.y - Roofs.y) / Roofs.w + 0.5, 0.5 - (place.x - Roofs.x) / Roofs.w);
    if (all(abs(uv - 0.5) < 0.5))
        keep *= place.z > Roofs.z - Texture2DSampleLevel(RoofMap, RoofMapSampler, uv, 0).r;
}
float rim = saturate((0.5 - away / box) * 6);
Fade = rim * saturate((away - 60) / 90);
SHAPE
float3 target = keep > 0.5 && Fade > 0.001 ? place + across * (corner.x - 0.5) * wide + along * (corner.y - 0.5) * high : Camera.xyz - float3(0, 0, 100000);
return target - WorldPos;
'''

RAIN = DROP.replace('FALL', 'RainFall').replace('SWAY', '').replace('AMOUNT', 'saturate(pow(Falling.x / 14.0, 0.6))').replace('SHAPE', '''
// a drop draws a line as long as it falls while the shutter is open
float3 along = normalize(Streak.xyz);
float high = clamp(length(Streak.xyz) / 60, 8, 45);
float3 across = normalize(cross(along, toEye));
float wide = clamp(away * 0.0011, 0.10, 2.4) * (0.7 + 0.6 * rnd.x);
''')

SNOW = DROP.replace('FALL', 'SnowFall').replace('SWAY', '''
float turn = Wind.w * (0.6 + rnd.w) + rnd.x * 40;
place.xy += float2(sin(turn), cos(turn * 0.83)) * (6 + 14 * rnd.y);
''').replace('AMOUNT', 'saturate(pow(Falling.y / 5.0, 0.55))').replace('SHAPE', '''
float3 look = toEye / max(away, 1);
float3 across = normalize(cross(float3(0, 0, 1), look));
float3 along = cross(look, across);
float wide = max(0.45 + 0.75 * rnd.z * rnd.z, away * 0.0011);
float high = wide;
''')

SPLASH = '''
float4 rnd = float4(UV1, UV2);
float beat = Wind.w * 3.1 + rnd.w * 7;
float life = frac(beat);
float2 s = rnd.xy + floor(beat) * float2(0.618, 0.414);
float2 at = Camera.xy + (frac(s - Camera.xy / Box.x) - 0.5) * Box.x;
float2 uv = float2((at.y - Roofs.y) / Roofs.w + 0.5, 0.5 - (at.x - Roofs.x) / Roofs.w);
float roof = Roofs.z - Texture2DSampleLevel(RoofMap, RoofMapSampler, uv, 0).r;
float3 place = float3(at, roof);
float3 toEye = Camera.xyz - place;
float away = length(toEye);
float keep = rnd.z < saturate(pow(Falling.x / 14.0, 0.6)) && Roofs.w > 1 && all(abs(uv - 0.5) < 0.49) && abs(toEye.z) < 3000;
Fade = (1 - life) * saturate((0.5 - away / Box.x) * 5) * saturate((away - 80) / 100);
float3 look = toEye / max(away, 1);
float3 across = normalize(cross(float3(0, 0, 1), look));
float wide = 1 + 2.5 * life, high = 3 * sin(life * 3.1) + 0.4;
float3 target = keep > 0.5 ? place + across * (UV0.x - 0.5) * wide + float3(0, 0, 1) * UV0.y * high : Camera.xyz - float3(0, 0, 100000);
return target - WorldPos;
'''

# ---- helpers ----


def create(name, folder, cls, factory):
    path = f'{folder}/{name}'
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    asset = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, cls, factory)
    if not asset:
        raise RuntimeError('could not create ' + path)
    return asset


def material(name):
    """An empty material. An old one keeps its place, so that nothing loses its reference."""
    path = f'{GENERATED}/{name}'
    if assets.does_asset_exist(path):
        m = assets.load_asset(path)
        edit.delete_all_material_expressions(m)
        return m
    return create(name, GENERATED, unreal.Material, unreal.MaterialFactoryNew())


class Graph:
    """Makes nodes in a material or a material function."""

    def __init__(self, owner, collection):
        self.owner, self.collection, self.y = owner, collection, 0
        self.function = isinstance(owner, unreal.MaterialFunction)

    def node(self, cls, x=-900, **props):
        self.y += 90
        make = edit.create_material_expression_in_function if self.function else edit.create_material_expression
        n = make(self.owner, cls, x, self.y)
        if not n:
            raise RuntimeError(f'no node {cls}')
        for key, value in props.items():
            n.set_editor_property(key, value)
        return n

    def parameter(self, name):
        return self.node(unreal.MaterialExpressionCollectionParameter, collection=self.collection, parameter_name=name)

    def texture(self, asset, kind=None):
        return self.node(unreal.MaterialExpressionTextureObject, texture=asset, sampler_type=kind or unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)

    def uv(self, index):
        return self.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=index)

    def custom(self, code, inputs, result=Out.CMOT_FLOAT3, extra=()):
        """inputs: name -> node or (node, output). MPC vectors named in the code come by themselves."""
        inputs = dict(inputs)
        for name in VECTORS:
            if name not in inputs and any(c in code for c in (name + '.', name + ',', name + ')', name + ' ')):
                inputs[name] = self.parameter(name)
        pins, extras = [], []
        for name in inputs:
            pin = unreal.CustomInput()
            pin.set_editor_property('input_name', name)
            pins.append(pin)
        for name, kind in extra:
            pin = unreal.CustomOutput()
            pin.set_editor_property('output_name', name)
            pin.set_editor_property('output_type', kind)
            extras.append(pin)
        n = self.node(unreal.MaterialExpressionCustom, -300, code=code, inputs=pins, additional_outputs=extras, output_type=result)
        for name, source in inputs.items():
            source = source if isinstance(source, tuple) else (source, '')
            if not edit.connect_material_expressions(*source, n, name):
                raise RuntimeError(f'cannot connect {name}')
        return n


def finish(m, *usages):
    for usage in usages:
        edit.set_base_material_usage(m, usage)
    errors = edit.recompile_material(m)
    for error in errors or []:
        unreal.log_error(f'HOAMAT {m.get_name()}: {error}')
    assets.save_loaded_asset(m, False)
    log('material ' + m.get_name())


# ---- assets ----

def collection():
    path = GENERATED + '/MPC_Sky'
    mpc = assets.load_asset(path) if assets.does_asset_exist(path) else create(
        'MPC_Sky', GENERATED, unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
    old = {str(p.get_editor_property('parameter_name')): p for p in mpc.get_editor_property('vector_parameters')}
    values = []
    for name in VECTORS:
        # an old entry keeps its id, which other people's materials refer to
        p = old[name].copy() if name in old else unreal.CollectionVectorParameter()
        p.set_editor_property('parameter_name', name)
        p.set_editor_property('default_value', unreal.LinearColor(*DEFAULTS.get(name, (0, 0, 0, 0))))
        values.append(p)
    mpc.set_editor_property('vector_parameters', values)
    assets.save_loaded_asset(mpc, False)
    return mpc


def import_files(source, names, kind, options=None):
    tasks = []
    for name in names:
        task = unreal.AssetImportTask()
        task.filename = f'{source}/{name}.{kind}'
        task.destination_path = GENERATED
        task.automated = task.replace_existing = True
        task.save = False
        if options:
            task.options = options
        tasks.append(task)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    out = {}
    for name in names:
        out[name] = assets.load_asset(f'{GENERATED}/{name}')
        if not out[name]:
            raise RuntimeError(name + ' was not imported')
    return out


def textures(source):
    out = import_files(source, ['T_SkyCloudMap', 'T_SkyRidges', 'T_SkyMoon', 'T_SkyMountains', 'T_SkyShapeTiles', 'T_SkyDetailTiles'], 'png')
    for name, t in out.items():
        t.set_editor_property('srgb', name == 'T_SkyMountains')
        t.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_DEFAULT if name == 'T_SkyMountains' else unreal.TextureCompressionSettings.TC_BC7)
        if name == 'T_SkyRidges' or name == 'T_SkyMountains':
            t.set_editor_property('address_x', unreal.TextureAddress.TA_CLAMP)
            t.set_editor_property('address_y', unreal.TextureAddress.TA_CLAMP)
        if name.endswith('Tiles'):
            t.set_editor_property('mip_gen_settings', unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
        assets.save_loaded_asset(t, False)
    for name, tile, size in (('VT_SkyShape', 'T_SkyShapeTiles', 128), ('VT_SkyDetail', 'T_SkyDetailTiles', 64)):
        path = f'{GENERATED}/{name}'
        v = assets.load_asset(path) if assets.does_asset_exist(path) else create(name, GENERATED, unreal.VolumeTexture, unreal.VolumeTextureFactory())
        v.set_editor_property('srgb', False)
        v.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_BC7)
        v.set_editor_property('mip_gen_settings', unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
        v.set_editor_property('source2d_texture', out[tile])
        v.set_editor_property('source2d_tile_size_x', size)
        v.set_editor_property('source2d_tile_size_y', size)
        assets.save_loaded_asset(v, False)
        log(f'{name} {v.blueprint_get_size_x()} x {v.blueprint_get_size_y()}' if hasattr(v, 'blueprint_get_size_x') else name)
        out[name] = v
    path = GENERATED + '/RT_SkyRoofs'
    rt = assets.load_asset(path) if assets.does_asset_exist(path) else create('RT_SkyRoofs', GENERATED, unreal.TextureRenderTarget2D, unreal.TextureRenderTargetFactoryNew())
    rt.set_editor_property('render_target_format', unreal.TextureRenderTargetFormat.RTF_R32F)
    rt.set_editor_property('size_x', 512)
    rt.set_editor_property('size_y', 512)
    rt.set_editor_property('clear_color', unreal.LinearColor(1e7, 0, 0, 0))
    rt.set_editor_property('address_x', unreal.TextureAddress.TA_CLAMP)
    rt.set_editor_property('address_y', unreal.TextureAddress.TA_CLAMP)
    rt.set_editor_property('filter', unreal.TextureFilter.TF_NEAREST)
    assets.save_loaded_asset(rt, False)
    out['RT_SkyRoofs'] = rt
    return out


def meshes(source):
    pipeline = unreal.InterchangeGenericAssetsPipeline()
    pipeline.material_pipeline.set_editor_property('import_materials', False)
    pipeline.material_pipeline.texture_pipeline.set_editor_property('import_textures', False)
    pipeline.mesh_pipeline.set_editor_property('build_nanite', False)
    pipeline.mesh_pipeline.set_editor_property('collision', False)
    stack = unreal.InterchangePipelineStackOverride()
    stack.add_pipeline(pipeline)
    out = import_files(source, ['SM_SkyMountains', 'SM_SkyDrops'] + [f'SM_SkyBolt{i}' for i in range(4)], 'glb', stack)
    tools = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    for name, mesh in out.items():
        build = tools.get_lod_build_settings(mesh, 0)
        build.set_editor_property('generate_lightmap_u_vs', False)
        build.set_editor_property('use_full_precision_u_vs', True)
        build.set_editor_property('recompute_normals', False)
        # too large or moving, so nothing for the scene of Lumen
        build.set_editor_property('distance_field_resolution_scale', 0)
        build.set_editor_property('max_lumen_mesh_cards', 0)
        tools.set_lod_build_settings(mesh, 0, build)
        nanite = mesh.get_editor_property('nanite_settings')
        nanite.set_editor_property('enabled', name == 'SM_SkyMountains')
        tools.set_nanite_settings(mesh, nanite, True)
        if name == 'SM_SkyDrops':
            # the material moves the squares far away from where they are in the mesh
            mesh.set_editor_property('positive_bounds_extension', unreal.Vector(3800, 3800, 3800))
            mesh.set_editor_property('negative_bounds_extension', unreal.Vector(3800, 3800, 3800))
        assets.save_loaded_asset(mesh, False)
        log(f'mesh {name}: {mesh.get_num_triangles(0)} triangles')
    return out


# ---- materials ----

def clouds(mpc, tex):
    m = material('M_SkyClouds')
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
    m.set_editor_property('material_domain', unreal.MaterialDomain.MD_VOLUME)
    g = Graph(m, mpc)
    sample = g.node(unreal.MaterialExpressionCloudSampleAttribute)
    layer = next(n for n in edit.get_material_expression_output_names(sample) if 'norm' in n.lower())
    volume = unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR
    code = g.custom(CLOUDS, dict(WorldPos=g.node(unreal.MaterialExpressionWorldPosition), Height=(sample, layer), CloudMap=g.texture(tex['T_SkyCloudMap']),
                                 Ridges=g.texture(tex['T_SkyRidges']), Shape=g.texture(tex['VT_SkyShape'], volume), Detail=g.texture(tex['VT_SkyDetail'], volume)),
                    Out.CMOT_FLOAT1, [('Conservative', Out.CMOT_FLOAT1), ('Emissive', Out.CMOT_FLOAT3)])
    white = g.node(unreal.MaterialExpressionConstant3Vector, -300, constant=unreal.LinearColor(.995, .995, .995, 1))
    sky_surface.wire_result(white, '', Prop.MP_BASE_COLOR)
    sky_surface.wire_result(code, 'return', Prop.MP_SUBSURFACE_COLOR)
    sky_surface.wire_result(code, 'Emissive', Prop.MP_EMISSIVE_COLOR)
    more = g.node(unreal.MaterialExpressionVolumetricAdvancedMaterialOutput, 0, const_phase_g=.82, const_phase_g2=-.25, const_phase_blend=.38,
                  multi_scattering_approximation_octave_count=2, const_multi_scattering_contribution=.62, const_multi_scattering_occlusion=.28,
                  const_multi_scattering_eccentricity=.45, ground_contribution=True, gray_scale_material=True, ray_march_volume_shadow=True)
    if not edit.connect_material_expressions(code, 'Conservative', more, 'Conservative Density'):
        names = [str(n) for n in edit.get_material_expression_input_names(more)]
        pin = next(n for n in names if 'onserv' in n)
        sky_surface.wire(code, 'Conservative', more, pin)
    # without this flag the engine leaves out the clouds and puts an unwritten picture over the scene
    finish(m, unreal.MaterialUsage.MATUSAGE_VOLUMETRIC_CLOUD)


def dome(mpc, tex, source):
    stars = json.load(open(source + '/stars.json'))
    lines = f'static const int STAR_COUNT = {len(stars)};\n'
    lines += f'static const float4 StarList[{len(stars)}] = {{' + ', '.join(f'float4({s[0]}, {s[1]}, {s[2]}, {s[3]})' for s in stars) + '};\n'
    lines += f'static const float StarTint[{len(stars)}] = {{' + ', '.join(str(float(s[4])) for s in stars) + '};\n'
    m = material('M_SkyDome')
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('is_sky', True)
    m.set_editor_property('two_sided', True)
    g = Graph(m, mpc)
    world = g.node(unreal.MaterialExpressionWorldPosition)
    eye = g.node(unreal.MaterialExpressionCameraPositionWS)
    direction = g.node(unreal.MaterialExpressionSubtract, -600)
    sky_surface.wire(world, '', direction, 'A')
    sky_surface.wire(eye, '', direction, 'B')
    # sunlight at the height of the ice clouds, over the viewer
    high = g.node(unreal.MaterialExpressionConstant3Vector, constant=unreal.LinearColor(0, 0, 900000, 1))
    lit = [g.node(unreal.MaterialExpressionSkyAtmosphereLightIlluminance, light_index=i) for i in (0, 1)]
    for n in lit:
        sky_surface.wire(high, '', n, edit.get_material_expression_input_names(n)[0])
    ground = g.node(unreal.MaterialExpressionSkyAtmosphereLightIlluminance, light_index=1)
    # share of the moonlight that comes through the air
    share = g.custom('return Light / max(max(Whole.x, max(Whole.y, Whole.z)), 1e-6);', dict(Light=ground, Whole=lit[1]))
    sky_surface.wire(eye, '', ground, edit.get_material_expression_input_names(ground)[0])
    code = g.custom(DOME, dict(Dir=direction, SkyView=g.node(unreal.MaterialExpressionSkyAtmosphereViewLuminance), SunDisk=g.node(unreal.MaterialExpressionSkyAtmosphereLightDiskLuminance, light_index=0),
                               SunHigh=lit[0], MoonHigh=lit[1], MoonAir=share, SkyFar=g.node(unreal.MaterialExpressionSkyAtmosphereDistantLightScatteredLuminance),
                               CloudMap=g.texture(tex['T_SkyCloudMap']), MoonMap=g.texture(tex['T_SkyMoon'])))
    code.set_editor_property('preamble', lines)
    sky_surface.wire_result(code, 'return', Prop.MP_EMISSIVE_COLOR)
    finish(m)


def surface(mpc, tex):
    path = GENERATED + '/MF_SkySurface'
    old = {}
    if assets.does_asset_exist(path):
        f = assets.load_asset(path)
        # the inputs and outputs stay: other materials are connected to them by their ids
        for n in edit.get_material_function_expressions(f):
            if isinstance(n, unreal.MaterialExpressionFunctionInput):
                old[str(n.get_editor_property('input_name'))] = n
            elif isinstance(n, unreal.MaterialExpressionFunctionOutput):
                old['>' + str(n.get_editor_property('output_name'))] = n
            else:
                edit.delete_material_expression_in_function(f, n)
    else:
        f = create('MF_SkySurface', GENERATED, unreal.MaterialFunction, unreal.MaterialFunctionFactoryNew())
    f.set_editor_property('description', 'Makes a surface wet, puts puddles and snow on it. Normal in world space.')
    f.set_editor_property('expose_to_library', True)
    g = Graph(f, mpc)
    kinds = unreal.FunctionInputType
    pins = {}
    normal = g.node(unreal.MaterialExpressionVertexNormalWS)
    for i, (name, kind, default) in enumerate((('BaseColor', kinds.FUNCTION_INPUT_VECTOR3, (.2, .2, .2)), ('Roughness', kinds.FUNCTION_INPUT_SCALAR, (.8, 0, 0)), ('Normal', kinds.FUNCTION_INPUT_VECTOR3, None),
                                               ('Porosity', kinds.FUNCTION_INPUT_SCALAR, (1, 0, 0)), ('Puddles', kinds.FUNCTION_INPUT_SCALAR, (0, 0, 0)), ('Snow', kinds.FUNCTION_INPUT_SCALAR, (1, 0, 0)))):
        n = old.get(name) or g.node(unreal.MaterialExpressionFunctionInput, -1200, input_name=name, input_type=kind, sort_priority=i, use_preview_value_as_default=True)
        if default:
            n.set_editor_property('preview_value', unreal.Vector4f(*default, 0) if hasattr(unreal, 'Vector4f') else unreal.Vector4(*default, 0))
        else:
            sky_surface.wire(normal, '', n, edit.get_material_expression_input_names(n)[0])
        pins[name] = n
    code = g.custom(SURFACE, dict(**pins, WorldPos=g.node(unreal.MaterialExpressionWorldPosition), VertexN=normal, CloudMap=g.texture(tex['T_SkyCloudMap']), RoofMap=g.texture(tex['RT_SkyRoofs'])),
                    Out.CMOT_FLOAT3, [('Roughness2', Out.CMOT_FLOAT1), ('Normal2', Out.CMOT_FLOAT3), ('Wetness', Out.CMOT_FLOAT1), ('SnowCover', Out.CMOT_FLOAT1)])
    for i, (name, pin) in enumerate((('BaseColor', 'return'), ('Roughness', 'Roughness2'), ('Normal', 'Normal2'), ('Wetness', 'Wetness'), ('SnowCover', 'SnowCover'))):
        n = old.get('>' + name) or g.node(unreal.MaterialExpressionFunctionOutput, 100, output_name=name, sort_priority=i)
        if not edit.connect_material_expressions(code, pin, n, ''):
            raise RuntimeError('function output ' + name)
    edit.update_material_function(f)
    assets.save_loaded_asset(f, False)
    log('function MF_SkySurface')


def mountains(mpc, tex):
    m = material('M_SkyMountains')
    m.set_editor_property('tangent_space_normal', False)
    g = Graph(m, mpc)
    picture = g.node(unreal.MaterialExpressionTextureSample, texture=tex['T_SkyMountains'])
    normal = g.node(unreal.MaterialExpressionVertexNormalWS)
    # broad-leaved woods and meadows turn brown in winter; autumn gold of the larches higher up
    code = g.custom('''
float year = Falling.w;
float winter = saturate(1.25 - abs(frac(year + 0.5) - 0.5) * 5.2);
float autumn = saturate(1 - abs(year - 0.82) * 14);
float z = WorldPos.z * 0.01;
float green = saturate((Picture.g - max(Picture.r, Picture.b)) * 30);
float open = smoothstep(0.03, 0.09, Picture.g);
float3 colour = lerp(Picture, dot(Picture, 0.333) * float3(1.35, 1.1, 0.7), green * lerp(0.35, 0.85, open) * winter * smoothstep(1500, 600, z));
float4 spots = Texture2DSample(CloudMap, CloudMapSampler, WorldPos.xy * 0.00001 / 3.0);
float gold = autumn * green * (1 - open) * smoothstep(0.45, 0.8, spots.a) * saturate(1 - abs(z - 1300) / 900);
return lerp(colour, float3(0.13, 0.075, 0.018), gold * 0.75);
''', dict(Picture=(picture, 'RGB'), WorldPos=g.node(unreal.MaterialExpressionWorldPosition), CloudMap=g.texture(tex['T_SkyCloudMap'])))
    # the lights of the villages outside the modelled area; places from memory of the map, right to about 300 m
    places = dict(Bozen=(46.498, 11.345, 2.6), Leifers=(46.428, 11.338, 1.3), Branzoll=(46.405, 11.320, .6), Pfatten=(46.410, 11.303, .4),
                  Eppan=(46.455, 11.262, 1.3), Kaltern=(46.414, 11.246, 1.1), Tramin=(46.340, 11.242, .8), Kurtatsch=(46.313, 11.222, .5),
                  Margreid=(46.288, 11.211, .45), Kurtinig=(46.270, 11.222, .35), Salurn=(46.239, 11.211, .8), Laag=(46.276, 11.240, .4),
                  Truden=(46.323, 11.350, .3), Aldein=(46.369, 11.355, .35), Deutschnofen=(46.413, 11.425, .5), Altenburg=(46.379, 11.238, .25))
    towns = ', '.join(f'float3({(lon - 11.35) * 76.77:.2f}, {(46.5 - lat) * 111.2:.2f}, {r})' for lat, lon, r in places.values())
    glow = g.custom(f"""
static const float3 Towns[{len(places)}] = {{{{ {towns} }}}};
float light = 0;
[branch] if (Sun.w > 0.01)
{{{{
    float2 q = WorldPos.xy * 0.00001;
    float town = 0;
    for (int i = 0; i < {len(places)}; i++)
        town = max(town, saturate(1.25 - length(q - Towns[i].xy) / Towns[i].z));
    if (town > 0)
    {{{{
        float2 at = WorldPos.xy * 0.01 / 36;
        float2 cell = floor(at);
        float3 rnd = frac(sin(float3(dot(cell, float2(127.1, 311.7)), dot(cell, float2(269.5, 183.3)), dot(cell, float2(113.5, 271.9)))) * 43758.5453);
        float2 off = (frac(at) - 0.2 - 0.6 * rnd.xy) * 36;
        light = ((rnd.z < town * 0.7) * exp(-dot(off, off) / 60) * 70 + town * 0.25) * smoothstep(0.88, 0.96, Up.z);
    }}}}
}}}}
return light * Sun.w * float3(1, 0.66, 0.34);
""".replace('{{{{', '{{').replace('}}}}', '}}').replace('{{', '{').replace('}}', '}'), dict(WorldPos=g.node(unreal.MaterialExpressionWorldPosition), Up=normal))
    sky_surface.wire_result(glow, 'return', Prop.MP_EMISSIVE_COLOR)
    rough = g.node(unreal.MaterialExpressionConstant, r=.95)
    sky_surface.wire_result(code, 'return', Prop.MP_BASE_COLOR)
    sky_surface.wire_result(rough, '', Prop.MP_ROUGHNESS)
    sky_surface.wire_result(normal, '', Prop.MP_NORMAL)
    # woods hide most of the snow under them
    sky_surface.add(m, porosity=.6, puddles=0, snow=.45)
    finish(m, unreal.MaterialUsage.MATUSAGE_NANITE)


def falling(mpc, tex):
    for name, code, shape in (('M_SkyRain', RAIN, 'float x = abs(UV0.x - 0.5) * 2; return Fade * (1 - x * x) * sin(UV0.y * 3.1416) * 0.22;'),
                              ('M_SkySnow', SNOW, 'float r = length(UV0 - 0.5) * 2; return Fade * saturate((1 - r) * 2.2) * 0.85;'),
                              ('M_SkySplash', SPLASH, 'float x = abs(UV0.x - 0.5) * 2; float2 d = float2(x, (UV0.y - 0.25) * 1.7); float s = saturate(1 - dot(d, d)); return Fade * s * s * 0.22;')):
        m = material(name)
        m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
        m.set_editor_property('two_sided', True)
        # lit by the light volume of the engine: cheap, and lamps make the drops shine
        m.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL)
        # the pass after the motion blur does not see what stands in front
        m.set_editor_property('translucency_pass', unreal.MaterialTranslucencyPass.MTP_AFTER_DOF)
        g = Graph(m, mpc)
        world = g.node(unreal.MaterialExpressionWorldPosition, world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
        box = g.node(unreal.MaterialExpressionVectorParameter, parameter_name='Box', use_custom_primitive_data=True, primitive_data_index=0,
                                                                                      default_value=unreal.LinearColor(1000, 0, 0, 0))
        inputs = dict(WorldPos=world, UV0=g.uv(0), UV1=g.uv(1), UV2=g.uv(2), Box=box)
        if 'RoofMap' in code:
            inputs['RoofMap'] = g.texture(tex['RT_SkyRoofs'])
        move = g.custom(code, inputs, Out.CMOT_FLOAT3, [('Fade', Out.CMOT_FLOAT1)])
        sky_surface.wire_result(move, 'return', Prop.MP_WORLD_POSITION_OFFSET)
        carry = g.node(unreal.MaterialExpressionVertexInterpolator, 0)
        sky_surface.wire(move, 'Fade', carry, edit.get_material_expression_input_names(carry)[0])
        alpha = g.custom(shape, dict(UV0=g.uv(0), Fade=carry), Out.CMOT_FLOAT1)
        white = g.node(unreal.MaterialExpressionConstant3Vector, constant=unreal.LinearColor(.9, .92, .95, 1))
        sky_surface.wire_result(white, '', Prop.MP_BASE_COLOR)
        sky_surface.wire_result(alpha, 'return', Prop.MP_OPACITY)
        finish(m)

    m = material('M_SkyBolt')
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
    m.set_editor_property('two_sided', True)
    g = Graph(m, mpc)
    code = g.custom('float x = abs(UV0.x - 0.5) * 2; return (exp(-x * x * 30) * 9 + exp(-x * 4) * 0.5 * (1 - x)) * UV0.y * Flash.w * float3(300000, 330000, 420000);', dict(UV0=g.uv(0)))
    sky_surface.wire_result(code, 'return', Prop.MP_EMISSIVE_COLOR)
    finish(m)


def test_copies():
    """The game's ground materials with the surface function, to look at. The originals belong to other scripts."""
    for name, settings in dict(M_Terrain=(1, .12, 1), M_TerrainHole=(1, .12, 1), M_Asphalt=(1, 1, .75), M_Pavement=(.9, .7, .9), M_Kerb=(.6, 0, .8), M_Shoulder=(1, .8, 1),
                               M_Concrete=(.8, .5, 1), M_Ballast=(.8, 0, .9)).items():
        path = f'{TEST}/{name}'
        if assets.does_asset_exist(path):
            assets.delete_asset(path)
        if not assets.does_asset_exist('/Game/Hoamat/Materials/' + name):
            continue
        m = assets.duplicate_asset('/Game/Hoamat/Materials/' + name, path)
        sky_surface.add(m, *settings)
        finish(m)


def generated(*names):
    return {name: assets.load_asset(f'{GENERATED}/{name}') for name in names}


def run(source, parts):
    if 'assets' in parts:
        mpc = collection()
        surface(mpc, textures(source))
        meshes(source)
    mpc = generated('MPC_Sky')['MPC_Sky']
    tex = generated('T_SkyCloudMap', 'T_SkyRidges', 'T_SkyMoon', 'T_SkyMountains', 'VT_SkyShape', 'VT_SkyDetail', 'RT_SkyRoofs')
    if 'materials' in parts:
        clouds(mpc, tex)
        dome(mpc, tex, source)
        mountains(mpc, tex)
        falling(mpc, tex)
    if 'copies' in parts:
        test_copies()


class Job:
    """Runs the import a few frames after start, waits for the shaders, then quits. Maps are never saved."""

    def __init__(self, source):
        self.source, self.frame = source, 0
        self.handle = unreal.register_slate_post_tick_callback(self.tick)

    def tick(self, _):
        self.frame += 1
        try:
            if self.frame == 5:
                run(self.source, os.environ.get('HOAMAT_SKY_PARTS', 'assets materials copies'))
            elif self.frame == 60:
                assets.save_directory(ROOT, True, True)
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
    job = Job(os.environ['HOAMAT_SKY'])
