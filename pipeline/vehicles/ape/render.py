"""Check renders of ape.blend.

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

BLEND = os.path.join(HERE, '..', '..', '..', 'assets', 'vehicles', 'ape', 'ape.blend')


def setup():
    global BLEND
    if '--blend' in sys.argv:
        BLEND = sys.argv[sys.argv.index('--blend') + 1]
    bpy.ops.wm.open_mainfile(filepath=BLEND)
    sc = bpy.context.scene
    sc.render.engine = 'CYCLES'
    prefs = bpy.context.preferences.addons['cycles'].preferences
    prefs.compute_device_type = 'OPTIX'
    prefs.get_devices()
    for d in prefs.devices:
        d.use = d.type == 'OPTIX'
    sc.cycles.device = 'GPU'
    sc.cycles.samples = 128
    sc.cycles.use_denoising = True
    sc.view_settings.view_transform = 'Khronos PBR Neutral'
    sc.view_settings.exposure = 2.6 if '--bright' in sys.argv else 0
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
    m = flat('ground', (0.11, 0.11, 0.112), 0.85)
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
    boxes = {'side': (2.9, 1.7, .78), 'front': (1.6, 1.7, .78), 'rear': (1.6, 1.7, .78), 'top': (2.9, 1.6, 0)}
    w, h, z = boxes[view]
    sc.render.resolution_x, sc.render.resolution_y = int(w * 800), int(h * 800)
    ob.data.type = 'ORTHO'
    ob.data.ortho_scale = max(w, h)
    r = math.radians
    ob.location, ob.rotation_euler = {'side': ((0, 20, z), (r(90), 0, r(180))), 'front': ((20, 0, z), (r(90), 0, r(90))),
                                      'rear': ((-20, 0, z), (r(90), 0, r(-90))), 'top': ((0, 0, 20), (0, 0, r(180)))}[view]


VIEWS = {'hero_front': ((4.6, -3.4, 1.45), (0.05, 0, .72), 70), 'hero_left': ((4.4, 3.6, 1.3), (0.05, 0, .72), 70), 'hero_rear': ((-4.6, 3.6, 1.5), (0, 0, .68), 70),
         'hero_side': ((0, -6.6, 1.0), (0, 0, .72), 70), 'high': ((-3.4, -3.2, 3.2), (-.2, 0, .6), 60), 'nose': ((3.6, -1.6, .95), (1.0, -.1, .66), 80),
         'lamp': ((2.5, -1.3, .85), (1.1, -.28, .68), 85), 'screen': ((2.8, -1.4, 1.7), (.75, 0, 1.2), 70), 'door': ((.8, -3.0, 1.2), (.5, -.4, .85), 60),
         'handle': ((.7, -1.7, 1.0), (.45, -.45, .93), 75), 'roof': ((2.2, 2.0, 2.7), (.4, 0, 1.45), 65), 'rearwall': ((-2.2, -1.3, 1.6), (.1, 0, 1.1), 60),
         'tail': ((-3.4, -1.3, .8), (-1.1, -.1, .55), 75), 'latch': ((-2.0, -1.2, .95), (-1.27, -.55, .72), 85), 'wheel': ((-.75, -2.3, .5), (-.5, -.5, .3), 75),
         'wheelf': ((2.4, -1.5, .5), (1.05, 0, .3), 75), 'fork': ((2.3, 1.3, .4), (1.05, .05, .3), 75), 'under': ((-1.6, -2.0, .12), (-.4, 0, .4), 45), 'underl': ((.6, 2.4, .5), (-.2, .3, .45), 45),
         'bed': ((-2.6, -1.0, 2.1), (-.5, 0, .65), 50), 'cabin': ((1.05, .02, 1.42), (.2, 0, .8), 20), 'dash': ((.30, .12, 1.36), (.95, 0, .92), 20), 'cabside': ((.5, -1.5, 1.4), (.55, 0, 1.0), 38),
         'cluster': ((.45, 0, 1.25), (.95, 0, 1.07), 50), 'seat': ((.95, -.25, 1.35), (.2, .05, .75), 22), 'mirror': ((1.6, -1.5, 1.2), (.82, -.6, 1.1), 85), 'below': ((.3, -1.2, -1.6), (-.1, 0, .3), 35),
         'frontwall': ((1.5, -2.6, .8), (.15, -.5, .65), 85), 'bedin': ((-.9, .5, 1.3), (.1, -.1, .7), 28), 'roofin': ((.35, 0, .9), (.55, .1, 1.5), 20)}


HOME = {}


def pose(shot):
    """open_*: doors, tailgate and side boards open; lost_*: without them."""
    turn = {'DoorFL': (0, 0, -68), 'DoorFR': (0, 0, 68), 'Boot': (0, -100, 0), 'BoardL': (-100, 0, 0), 'BoardR': (100, 0, 0)}
    from mathutils import Quaternion
    q = Quaternion((-.298, 0, .954), math.radians({'steerl': 35, 'steerr': -35}.get(shot.split('_')[0], 0)))
    pivot = Vector((1115 - .3125 * 217, 0, 217)) / 1000                 # steering axis
    for k, at in HOME.items():
        o = bpy.data.objects.get('SM_Ape' + k)
        if o:
            o.rotation_mode = 'QUATERNION'
            o.rotation_quaternion = q
            o.location = pivot + q @ (at - pivot)
    for o in bpy.data.objects:
        if o.type == 'MESH' and not o.name.startswith('SM_'):
            o.hide_render = shot.startswith('below')                     # look through the ground
        for k, r in turn.items():
            if o.name.startswith('SM_Ape' + k):
                o.rotation_euler = [math.radians(a) if shot.startswith('open_') else 0 for a in r]
                o.hide_render = shot.startswith('lost_')


VIEWS.update({f'{s}_{k}': v for s in ('open', 'lost') for k, v in {
    'front': ((3.6, -3.6, 1.7), (.1, 0, .7), 55), 'rear': ((-3.8, 2.9, 1.7), (0, 0, .7), 55), 'door': ((.9, -2.2, 1.25), (.55, 0, .85), 40), 'in': ((1.0, 1.9, 1.5), (.45, 0, .85), 40)}.items()})


VIEWS.update({f'steer{s}_{k}': v for s in 'lr' for k, v in {'dash': ((.30, .12, 1.42), (.95, 0, .90), 18), 'top': ((.72, 0, 1.5), (.9, 0, .9), 20), 'front': ((3.4, 1.5, .5), (1.0, 0, .4), 60)}.items()})
VIEWS.update({'belowf': ((.55, -.5, -1.2), (.55, 0, .25), 40), 'belowr': ((-.6, .7, -1.3), (-.5, 0, .3), 35), 'spring': ((2.3, .5, .28), (1.05, .06, .32), 95), 'amber': ((1.9, -1.25, .75), (1.08, -.42, .70), 110)})


def main():
    args = sys.argv[sys.argv.index('--') + 1:]
    args = [a for i, a in enumerate(args) if not a.startswith('--') and args[i - 1] != '--blend']
    out = args[0]
    os.makedirs(out, exist_ok=True)
    sc, ob = setup()
    HOME.update({k: bpy.data.objects['SM_Ape' + k].location.copy() for k in ('WheelF', 'Steer', 'Handlebar')})
    ground = False
    for shot in args[1:]:
        sc.render.resolution_x, sc.render.resolution_y = 1600, 900
        name = shot
        if shot.startswith('ortho_'):
            pose(shot)
            ortho(sc, ob, shot[6:])
        else:
            if not ground:
                ground_and_strips(sc, False)
                ground = True
            sc.render.film_transparent = False
            pose(shot)
            if shot.startswith('match:'):
                cfg = json.load(open(shot[6:]))
                name = 'm_' + os.path.splitext(os.path.basename(shot[6:]))[0]
                sc.render.resolution_x, sc.render.resolution_y = cfg['size']
                ob.data.type = 'PERSP'
                ob.data.sensor_width = 36
                ob.data.sensor_fit = 'HORIZONTAL'
                ob.data.lens = cfg['lens']
                ob.data.shift_x, ob.data.shift_y = cfg.get('shift', (0, 0))
                sun = bpy.data.objects['sun']
                sun.rotation_euler = cfg.get('sun', (math.radians(62), 0, math.radians(150)))
                ob.matrix_world = Matrix.Translation(cfg['position']) @ Matrix(cfg['rotation']).to_4x4()
            else:
                ob.data.shift_x = ob.data.shift_y = 0
                look(ob, *VIEWS[shot])
        sc.render.filepath = os.path.join(out, f'{name}.png')
        bpy.ops.render.render(write_still=True)


main()
