"""Check renders of vespa.blend.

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
from measure import AXIS_X, AXIS_Z, LIFT, MID, RAKE

BLEND = os.path.join(HERE, '..', '..', '..', 'assets', 'vehicles', 'vespa', 'vespa.blend')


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
    n['Background'].inputs['Strength'].default_value = 1.15
    sun = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN'))
    sun.data.energy, sun.data.angle, sun.data.color = 2.6, .35, (1, .93, .84)
    sun.rotation_euler = (math.radians(62), 0, math.radians(150))
    sc.collection.objects.link(sun)
    cam = bpy.data.cameras.new('cam')
    sun.name = 'sun'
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
    """Straight views, 2 metres wide, with alpha."""
    sc.render.resolution_x, sc.render.resolution_y = 2000, 1400
    ob.data.type, ob.data.ortho_scale = 'ORTHO', 2.0
    turn = {'side': (90, 0, 180), 'right': (90, 0, 0), 'front': (90, 0, 90), 'rear': (90, 0, -90), 'top': (0, 0, 0)}[view]
    ob.location = {'side': (0, 20, .62), 'right': (0, -20, .62), 'front': (20, 0, .62), 'rear': (-20, 0, .62), 'top': (0, 0, 20)}[view]
    ob.rotation_euler = [math.radians(a) for a in turn]
    sc.render.film_transparent = True


def steer(angle):
    """Turn everything on the steering axis (degrees, + = left), as in a photo with a turned handlebar."""
    r = math.radians(RAKE)
    axis = Vector((-math.sin(r), 0, math.cos(r)))
    p = Vector(((AXIS_X - MID) / 1000, 0, (AXIS_Z + LIFT) / 1000))
    turn = Matrix.Translation(p) @ Matrix.Rotation(math.radians(angle), 4, axis) @ Matrix.Translation(-p)
    for name in ('Steer', 'WheelF', 'MirrorL', 'MirrorR'):
        o = bpy.data.objects.get('SM_Vespa' + name)
        if o:
            if 'home' not in o:
                o['home'] = [v for row in o.matrix_world for v in row]
            h = list(o['home'])
            o.matrix_world = turn @ Matrix([h[i:i + 4] for i in (0, 4, 8, 12)])


VIEWS = {'hero_front': ((3.3, 2.2, 1.15), (.0, 0, .58), 52), 'hero_rear': ((-3.3, -2.2, 1.2), (0, 0, .58), 52), 'hero_side': ((0, 4.6, .8), (0, 0, .6), 60),
         'hero_right': ((0, -4.6, .8), (0, 0, .6), 60), 'high': ((-1.9, 1.7, 2.1), (0, 0, .55), 60), 'nose': ((2.2, .5, .9), (.45, 0, .65), 70), 'lamp': ((1.6, .5, 1.15), (.4, 0, 1.0), 85),
         'dial': ((-.55, .12, 1.75), (.3, 0, 1.0), 70), 'forkside': ((1.5, -1.5, .5), (.65, -.05, .3), 75), 'wheel': ((1.2, 1.5, .45), (.66, 0, .24), 75), 'floor': ((-.5, 1.3, 1.25), (.1, .05, .4), 60),
         'panel': ((-.9, 2.0, .8), (-.45, .2, .5), 70), 'engine': ((-1.1, -1.7, .45), (-.45, -.2, .3), 75), 'tail': ((-2.4, .8, .95), (-.7, 0, .5), 75), 'seat': ((.4, 1.6, 1.4), (-.3, 0, .75), 70),
         'bare_left': ((-2.0, 2.0, 1.3), (-.3, 0, .5), 70), 'bare_right': ((-1.6, -2.3, .9), (-.35, 0, .45), 70), 'bare_top': ((-1.2, .5, 2.2), (-.3, 0, .5), 75),
         'panel_in': ((-.4, -1.9, .7), (-.45, .2, .5), 70), 'stand': ((-.9, 1.5, .1), (-.15, 0, .2), 60), 'crest': ((2.0, .35, 1.5), (.3, 0, .8), 90),
         'door': ((-1.3, .5, 1.0), (.25, .05, .62), 95),
         'below': ((-1.2, 1.4, .12), (-.2, 0, .25), 50)}


# parts taken off in a view, to look for holes behind them
OFF = {'bare': ('SidePanelL', 'SidePanelR', 'Seat', 'Mirror', 'Stand'), 'panel_in': ('Body', 'SidePanelR', 'Seat', 'Steer', 'Mirror', 'Wheel', 'Glass', 'Badges', 'Stand')}


def main():
    args = sys.argv[sys.argv.index('--') + 1:]
    out = args[0]
    os.makedirs(out, exist_ok=True)
    sc, ob = setup()
    ground = False
    if 'quick' in args:
        args.remove('quick')
        sc.cycles.samples = 48
    for shot in args[1:]:
        sc.render.resolution_x, sc.render.resolution_y = 1600, 900
        name = shot
        if shot.startswith('ortho_'):
            ortho(sc, ob, shot[6:])
        else:
            if not ground:
                ground_and_strips(sc, False)
                ground = True
            sc.render.film_transparent = False
            steer(0)
            if shot.startswith('match:'):
                cfg = json.load(open(shot[6:]))
                steer(cfg.get('steer', 0))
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
        gone = next((v for k, v in OFF.items() if shot.startswith(k)), ())
        for o in bpy.data.objects:
            if o.name.startswith('SM_Vespa'):
                o.hide_render = o.name[8:].startswith(gone) if gone else False
        a = math.atan2(ob.location.y, ob.location.x) + math.radians(38 if ob.location.y * ob.location.x > 0 else -38)      # sun from the camera side
        bpy.data.objects['sun'].rotation_euler = (math.radians(50), 0, a + math.radians(90))
        sc.render.filepath = os.path.join(out, f'{name}.png')
        bpy.ops.render.render(write_still=True)


main()
