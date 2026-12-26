"""Check renders of audi.blend.

    blender --background --factory-startup --python render.py -- <out dir> <shot> [<shot> ...]

Shots: ortho_side ortho_front ortho_rear ortho_top (same frame as the dimension drawing, rendered
with alpha), the studio views in VIEWS, and match:<json file> for a camera fitted to a photo.
"""
import json
import math
import os
import sys

import bpy
from mathutils import Matrix, Vector

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
from measure import MID, DROP

BLEND = os.path.join(HERE, '..', '..', '..', 'assets', 'vehicles', 'audi', 'audi.blend')


def setup():
    bpy.ops.wm.open_mainfile(filepath=BLEND)
    sc = bpy.context.scene
    sc.render.engine = 'CYCLES'
    prefs = bpy.context.preferences.addons['cycles'].preferences
    prefs.compute_device_type = 'OPTIX'
    prefs.get_devices()
    for d in prefs.devices:
        d.use = d.type == 'OPTIX'
    sc.cycles.device = 'GPU'
    sc.cycles.samples = 160
    sc.cycles.use_denoising = True
    sc.view_settings.view_transform = 'Khronos PBR Neutral'
    world = bpy.data.worlds.new('w')
    sc.world = world
    world.use_nodes = True
    # evening sky: bright horizon, darker above, and a low soft sun behind the camera side
    n, l = world.node_tree.nodes, world.node_tree.links
    co, sep, ramp = n.new('ShaderNodeTexCoord'), n.new('ShaderNodeSeparateXYZ'), n.new('ShaderNodeValToRGB')
    l.new(co.outputs['Generated'], sep.inputs[0])
    l.new(sep.outputs['Z'], ramp.inputs[0])
    e = ramp.color_ramp.elements
    e[0].position, e[0].color = 0.0, (1.0, .97, .92, 1)
    e[1].position, e[1].color = 1.0, (.20, .23, .26, 1)
    m = e.new(.30)
    m.color = (.74, .80, .82, 1)
    l.new(ramp.outputs[0], n['Background'].inputs['Color'])
    n['Background'].inputs['Strength'].default_value = .9
    sun = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN'))
    sun.data.energy, sun.data.angle, sun.data.color = 2.6, .35, (1, .93, .84)
    sun.rotation_euler = (math.radians(62), 0, math.radians(150))
    sc.collection.objects.link(sun)
    cam = bpy.data.cameras.new('cam')
    ob = bpy.data.objects.new('cam', cam)
    sc.collection.objects.link(ob)
    sc.camera = ob
    return sc, ob


def flat(name, colour, rough, metal=0.0, emit=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    n = m.node_tree.nodes['Principled BSDF']
    n.inputs['Base Color'].default_value = (*colour, 1)
    n.inputs['Roughness'].default_value = rough
    n.inputs['Metallic'].default_value = metal
    if emit:
        n.inputs['Emission Color'].default_value = (1, 1, 1, 1)
        n.inputs['Emission Strength'].default_value = emit
    return m


def ground_and_strips(sc, strips):
    bpy.ops.mesh.primitive_plane_add(size=80, location=(0, 0, 0))
    g = bpy.context.object
    m = flat('ground', (0.085, 0.085, 0.088), 0.85)
    n = m.node_tree.nodes
    noise, bump = n.new('ShaderNodeTexNoise'), n.new('ShaderNodeBump')
    noise.inputs['Scale'].default_value = 3000
    bump.inputs['Strength'].default_value = .5
    bump.inputs['Distance'].default_value = .01
    m.node_tree.links.new(noise.outputs[0], bump.inputs['Height'])
    m.node_tree.links.new(bump.outputs[0], n['Principled BSDF'].inputs['Normal'])
    g.data.materials.append(m)
    if strips:
        for loc, size, rot in (((0, 4.0, 1.9), (9, 0.14), (math.radians(90), 0, 0)),
                               ((0, -4.0, 1.9), (9, 0.14), (math.radians(90), 0, 0)),
                               ((0, 0, 4.0), (9, 0.3), (0, 0, 0)),
                               ((0, 1.6, 3.6), (9, 0.12), (math.radians(35), 0, 0))):
            bpy.ops.mesh.primitive_plane_add(size=1, location=loc, rotation=rot)
            p = bpy.context.object
            p.scale = (size[0], size[1], 1)
            p.data.materials.append(flat('strip', (0, 0, 0), 1, emit=2.5))
            p.visible_camera = False


def look(ob, pos, target, lens):
    ob.location = pos
    ob.rotation_euler = (Vector(target) - Vector(pos)).to_track_quat('-Z', 'Y').to_euler()
    ob.data.type = 'PERSP'
    ob.data.lens = lens


def ortho(sc, ob, view):
    """The frame of views.py: millimetres of the drawing mapped to pixels."""
    boxes = {'side': (-1000, 4050, -60, 1520), 'front': (-1070, 1070, -60, 1520),
             'rear': (-1070, 1070, -60, 1520), 'top': (-1000, 4050, -1070, 1070)}
    u0, u1, v0, v1 = boxes[view]
    w = 2400
    h = int(round((v1 - v0) * w / (u1 - u0)))
    sc.render.resolution_x, sc.render.resolution_y = w, h
    ob.data.type = 'ORTHO'
    ob.data.ortho_scale = max(u1 - u0, (v1 - v0)) / 1000 if w >= h else (v1 - v0) / 1000
    um, vm = (u0 + u1) / 2000, (v0 + v1) / 2000
    z = vm - DROP / 1000
    if view == 'side':
        x = MID / 1000 - um
        ob.location, ob.rotation_euler = (x, 20, z), (math.radians(90), 0, math.radians(180))
    elif view == 'front':
        ob.location, ob.rotation_euler = (20, um, z), (math.radians(90), 0, math.radians(90))
    elif view == 'rear':
        ob.location, ob.rotation_euler = (-20, -um, z), (math.radians(90), 0, math.radians(-90))
    else:
        ob.location, ob.rotation_euler = (MID / 1000 - um, -vm, 20), (0, 0, math.radians(180))
    sc.render.film_transparent = True


VIEWS = {'hero_front': ((6.6, 4.3, 1.5), (0.2, 0, 0.66), 70), 'hero_rear': ((-6.6, 4.3, 1.6), (-0.2, 0, 0.68), 70),
         'hero_side': ((0, 9.5, 1.1), (0, 0, 0.7), 70), 'high': ((5.2, 5.0, 3.8), (0, 0, 0.5), 65),
         'nose': ((5.4, 1.9, 1.05), (1.9, 0.2, 0.62), 70), 'corner': ((4.3, 2.6, 1.35), (2.0, 0.75, 0.68), 85),
         'tail': ((-5.6, 2.6, 1.3), (-2.1, 0.3, 0.7), 70), 'wheel': ((2.2, 3.6, .75), (1.46, .9, .37), 85),
         'door': ((1.2, 4.2, 1.5), (0, .8, .8), 60), 'cabin': ((2.2, 2.4, 1.75), (0, .1, .95), 45),
         'tailclose': ((-4.2, 1.7, 1.15), (-2.3, .62, .65), 75), 'lampclose': ((3.6, 1.9, 1.0), (2.25, .75, .68), 85), 'mirror': ((.2, 2.3, 1.35), (.85, .95, 1.0), 70), 'frontlow': ((4.6, 0.6, .5), (2.4, .25, .45), 70), 'roof': ((-4.5, 3.2, 3.0), (-1.2, 0, 1.1), 65)}


VIEWS.update(open_front=((4.8, 3.6, 2.0), (.3, 0, .75), 50), open_rear=((-5.2, 3.4, 1.9), (-.5, 0, .8), 50), bay=((3.7, .9, 2.0), (1.6, 0, .75), 45),
             doors=((.5, 3.6, 1.3), (.1, .5, .7), 38), trunk=((-4.3, .5, 1.6), (-1.6, 0, .75), 45), card=((-1.2, 1.55, 1.15), (.7, 1.45, .62), 26),
             lost_front=((4.8, 2.6, 1.1), (1.6, 0, .5), 60), lost_rear=((-5.0, 2.6, 1.1), (-1.8, 0, .55), 60), seatback=((-.95, .05, 1.25), (.1, .45, .75), 28),
             under=((3.6, 1.6, .12), (1.6, .1, .3), 40))

# the driver's eye as in the game (90 degrees wide), the same further back where a head would be, and two views of the press photos
VIEWS.update(door_open=((3.6, 4.3, 1.55), (.05, .25, .72), 46), door_in=((-.55, 2.6, 1.35), (.25, .2, .78), 32), driver=((.06, .37, 1.19), (1.06, .37, 0.9420), 18), driver2=((-.06, .37, 1.19), (.94, .37, 0.9420), 18),
             press_mid=((-.42, 0, 1.27), (.58, 0, .93), 21), press_left=((.02, 1.02, 1.33), (.52, .2, .93), 24), lamp=((4.0, -3.1, 1.25), (1.95, -.55, .62), 42), seats=((.30, -.05, 1.22), (-.15, .42, .62), 26), rearseat=((-.35, -.75, 1.15), (-1.05, .25, .72), 22), console=((-.10, .06, 1.22), (.36, -.02, .66), 28), press_dash=((-.10, .30, 1.18), (.55, .20, .86), 24))

# the four wheel arches from about 1 m
for _n, _x, _s in (('arch_fl', 1.54, 1), ('arch_fr', 1.54, -1), ('arch_rl', -1.39, 1), ('arch_rr', -1.39, -1)):
    VIEWS[_n] = ((_x + (.35 if _n[5] == 'f' else -.35), _s * 1.95, .62), (_x, _s * .93, .42), 27)


def cabin_lamp(at, power):
    """A soft photographer's lamp under the roof, only for pictures of the cabin (exposure stays at 0)."""
    lamp = bpy.data.objects.get('CabinLamp')
    if lamp is None:
        lamp = bpy.data.objects.new('CabinLamp', bpy.data.lights.new('CabinLamp', 'AREA'))
        lamp.data.shape, lamp.data.size, lamp.data.size_y = 'RECTANGLE', .7, .9
        lamp.visible_camera = lamp.visible_glossy = False
        bpy.context.scene.collection.objects.link(lamp)
    lamp.location, lamp.data.energy = at, power
    lamp.hide_render = power == 0


def move_parts(state):
    """'open' turns the parts about their hinges, 'lost' takes them away, 'closed' puts them back."""
    parts = json.load(open(os.path.join(HERE, 'parts.json')))['parts']
    for name, row in parts.items():
        turned = state == 'open' or state == name
        for k in row['meshes']:
            o = bpy.data.objects[k]
            o.hide_render = state == 'lost'
            o.rotation_mode = 'AXIS_ANGLE'
            o.rotation_axis_angle = (math.radians(row['blenderOpen']) if turned else 0, *row['blenderAxis'])


def main():
    args = sys.argv[sys.argv.index('--') + 1:]
    out = args[0]
    os.makedirs(out, exist_ok=True)
    sc, ob = setup()
    ground = False
    for shot in args[1:]:
        sc.render.resolution_x, sc.render.resolution_y = (1920, 1080) if shot.startswith('arch_') else (1600, 900)
        name = shot
        if shot.startswith('ortho_'):
            ortho(sc, ob, shot[6:])
        else:
            if not ground:
                ground_and_strips(sc, False)
                ground = True
            sc.render.film_transparent = False
            if shot.startswith('match:'):
                cfg = json.load(open(shot[6:]))
                name = 'm_' + os.path.splitext(os.path.basename(shot[6:]))[0]
                sc.render.resolution_x, sc.render.resolution_y = cfg['size']
                ob.data.type = 'PERSP'
                ob.data.sensor_width = 36
                ob.data.sensor_fit = 'HORIZONTAL'
                ob.data.lens = cfg['lens']
                ob.data.shift_x, ob.data.shift_y = cfg.get('shift', (0, 0))
                ob.matrix_world = Matrix.Translation(cfg['position']) @ Matrix(cfg['rotation']).to_4x4()
            else:
                ob.data.shift_x = ob.data.shift_y = 0
                look(ob, *VIEWS[shot])
                move_parts('DoorFL' if shot in ('door_open', 'door_in') else 'lost' if shot[:4] == 'lost' else 'open' if shot in ('open_front', 'open_rear', 'bay', 'doors', 'trunk', 'card') else 'closed')
        sc.view_settings.exposure = 0.0
        inside = name in ('driver', 'driver2', 'press_mid', 'press_left', 'press_dash', 'seats', 'rearseat', 'console')
        cabin_lamp((0, 0, 1.36), 14 if inside else 0)
        sc.render.filepath = os.path.join(out, f'{name}.png')
        bpy.ops.render.render(write_still=True)


main()
