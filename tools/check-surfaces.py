"""Lists the materials that do not react to rain and snow, see docs/realism.md.

    python tools/check-surfaces.py

Fails on a material that is neither connected nor named here. Take a name out of OPEN when it is connected.
"""
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent / 'game/Content/Hoamat'
# never get wet: light, sky, effects, indoors, under a roof, water itself
NEVER = {'M_Water', 'M_TunnelWall', 'M_TunnelLamp', 'M_Backdrop', 'M_PropLamp', 'M_PropLampFunction',
         'M_VehicleBeam', 'M_VehicleDisplay', 'M_VehicleNeedle', 'M_VehiclePuff',
         'M_BreakDust', 'M_BreakFire', 'M_SkyBolt', 'M_SkyClouds', 'M_SkyDome', 'M_SkyRain', 'M_SkySnow', 'M_SkySplash'}
# should react, but do not yet
OPEN = {'M_AnimalFar', 'M_AnimalHair', 'M_AnimalPart', 'M_AnimalPlain', 'M_AnimalSkin',
        'M_BreakGlass', 'M_BreakLeaves', 'M_BreakSolid', 'M_FieldCards', 'M_FieldStrips',
        'M_RockNet', 'M_Steel', 'M_PeopleClothes', 'M_PeopleParts', 'M_TrafficPlain', 'M_TrafficModel', 'M_TrafficModelGlass',
        'M_Vehicle', 'M_VehicleGlass', 'M_VehicleGrain', 'M_VehiclePaint', 'M_WorldGlass', 'M_WorldLeaf', 'M_WorldWorn', 'M_JobThing',
        'M_PlantFar', 'M_PlantLeaf', 'M_PlantPart', 'M_PlantWood', 'M_PropGlass', 'M_PropSign', 'M_PropSurface'}

bad = 0
connected, waiting = [], []
for path in sorted(ROOT.rglob('M_*.uasset')):
    if '/Sky/Test/' in path.as_posix():
        continue
    data, name = path.read_bytes(), path.stem
    if data.startswith(b'version https://git-lfs'):
        sys.exit(f'{path}: only a pointer. Run git lfs pull first.')
    if b'MF_SkySurface' in data:
        connected.append(name)
        if name in OPEN:
            print(f'{name} reacts now, take it out of OPEN')
            bad += 1
    elif name in OPEN:
        waiting.append(name)
    elif name not in NEVER:
        print(f'{name} does not react to the weather: {path.relative_to(ROOT)}')
        bad += 1
print(f'{len(connected)} materials react to the weather, {len(waiting)} should but do not yet: {", ".join(waiting)}')
sys.exit(1 if bad else 0)
