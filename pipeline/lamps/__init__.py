"""The street lamps of Auer and Montan. Which one stands where is set in props.json, "lamp"."""
import collections
from lamps import lantern, mainroad, montan, reflector, residential, wall

Lamp = collections.namedtuple('Lamp', 'build glass lights collision')

LAMPS = {
    'lamp_reflector': Lamp(reflector.build, reflector.glass, reflector.LIGHTS, reflector.COLLISION),
    'lamp_main_road': Lamp(lambda: mainroad.build(False), lambda: mainroad.glass(False), mainroad.LIGHTS_SINGLE,
                           mainroad.COLLISION),
    'lamp_main_road_double': Lamp(mainroad.build, mainroad.glass, mainroad.LIGHTS, mainroad.COLLISION),
    'lamp_lantern': Lamp(lantern.build, lantern.glass, lantern.LIGHTS, lantern.COLLISION),
    'lamp_residential': Lamp(residential.build, residential.glass, residential.LIGHTS, residential.COLLISION),
    'lamp_montan': Lamp(montan.build, montan.glass, montan.LIGHTS, montan.COLLISION),
    # stands on a low wall
    'lamp_montan_short': Lamp(lambda: montan.build(True), montan.glass, montan.LIGHTS_SHORT, montan.COLLISION_SHORT),
    # hangs on a house, so it is not placed before there are houses
    'lamp_wall': Lamp(wall.build, wall.glass, wall.LIGHTS, wall.COLLISION),
}

# surfaces that the lamps add to those of import_props.py; the glass has its own material there
MATERIALS = {name: spec for lamp in (reflector, mainroad, lantern, residential, montan, wall)
             for name, spec in lamp.MATERIALS.items() if name != 'MI_PropLampGlass'}
