"""Check renders of haflinger.blend. Not tested yet: needs Blender.

    blender --background --factory-startup --python render.py -- <out dir> <shot> [<shot> ...]

Shots: ortho_side ortho_front ortho_rear ortho_top (with alpha), the views in VIEWS, and match:cam_A.json for a camera
fitted to a photo (cam_A side, B front left, C rear right, D rear, E front, F front right).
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
from measure import MID

BLEND = os.path.join(HERE, '..', '..', '..', 'assets', 'vehicles', 'haflinger', 'haflinger.blend')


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
    sc.cycles.samples = 96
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
    n['Background'].inputs['Strength'].default_value = 1.0
    sun = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN'))
    sun.data.energy, sun.data.angle, sun.data.color = 4.2, .03, (1, .94, .86)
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
    m = flat('ground', (0.36, 0.34, 0.31), 0.9)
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
    """Views without perspective, 1 pixel = 1.5 mm, for the dimension drawing."""
    w, h = dict(side=(3300, 1900), front=(1800, 1900), rear=(1800, 1900), top=(3300, 1800))[view]
    sc.render.resolution_x, sc.render.resolution_y = int(w / 1.5), int(h / 1.5)
    ob.data.type, ob.data.sensor_fit, ob.data.ortho_scale = 'ORTHO', 'HORIZONTAL', w / 1000
    r = math.radians
    ob.location, ob.rotation_euler = dict(side=((0, 20, .9), (r(90), 0, r(180))), front=((20, 0, .9), (r(90), 0, r(90))),
                                          rear=((-20, 0, .9), (r(90), 0, r(-90))), top=((0, 0, 20), (0, 0, r(180))))[view]
    sc.render.film_transparent = True


VIEWS = {'hero_front': ((5.0, 3.6, 1.6), (0, 0, .82), 54), 'hero_rear': ((-5.0, 3.6, 1.7), (0, 0, .82), 54), 'hero_side': ((0, 7.4, 1.2), (0, 0, .85), 62),
         'high': ((3.6, 3.6, 3.6), (0, 0, .6), 60), 'nose': ((3.6, .9, 1.1), (1.2, .1, .8), 70), 'badge': ((2.6, .3, 1.5), (1.25, 0, 1.05), 85), 'lamp': ((2.4, 1.2, 1.0), (1.36, .5, .84), 85),
         'wheel': ((1.4, 2.4, .6), (.65, .56, .32), 80), 'cabin': ((-.6, 1.5, 2.0), (.75, .1, 1.0), 40), 'panel': ((.35, .35, 1.5), (1.04, .3, 1.1), 40), 'levers': ((.1, -.5, 1.6), (.6, 0, .85), 40),
         'deck': ((-2.6, 1.6, 2.4), (-.5, 0, .8), 50), 'tail': ((-3.6, 1.2, 1.1), (-1.3, 0, .7), 60), 'engine': ((-2.5, .5, .6), (-1.2, 0, .5), 55), 'boxes': ((0, 2.6, .7), (-.1, .6, .55), 60),
         'under_front': ((1.9, .9, .12), (.6, 0, .42), 35), 'under_rear': ((-1.7, -1.0, .12), (-.8, 0, .4), 35), 'under_middle': ((0, -1.6, .10), (0, 0, .45), 32), 'spring': ((1.4, .55, .3), (.65, .38, .5), 45)}


OPEN = dict(BoardL=('x', -178), BoardR=('x', 178), Boot=('y', -42), Windscreen=('y', 139), WindscreenGlass=('y', 139), Bonnet=('y', -112), BonnetBadges=('y', -112))


def pose(on):
    """Fold all moving parts, to look for holes behind them."""
    for part, (axis, deg) in OPEN.items():
        o = bpy.data.objects['SM_Haflinger' + part]
        setattr(o.rotation_euler, axis, math.radians(deg) if on else 0)


def main():
    args = sys.argv[sys.argv.index('--') + 1:]
    out = args[0]
    os.makedirs(out, exist_ok=True)
    sc, ob = setup()
    ground = False
    for shot in args[1:]:
        sc.render.resolution_x, sc.render.resolution_y = 1600, 900
        name = shot.replace(':', '_')
        pose(shot.startswith('open:'))
        if shot.startswith('open:'):
            shot = shot[5:]
        if shot.startswith('ortho_'):
            ortho(sc, ob, shot[6:])
        else:
            if not ground:
                ground_and_strips(sc, False)
                ground = True
            sc.render.film_transparent = False
            if shot.startswith('match:'):
                cfg = json.load(open(shot[6:]))
                cfg['position'][0] -= MID / 1000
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
        # sun over the shoulder of the camera
        d = ob.matrix_world.to_3x3() @ Vector((0, 0, 1)) if shot.startswith('match:') else Vector(ob.location)
        bpy.data.objects['sun'].rotation_euler = (math.radians(52), 0, math.atan2(d.y, d.x) + math.radians(90 + 38))
        sc.render.filepath = os.path.join(out, f'{name}.png')
        bpy.ops.render.render(write_still=True)


main()
