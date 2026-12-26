"""Check renders of suzuki.blend.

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
from measure import MID

BLEND = os.path.join(HERE, '..', '..', '..', 'assets', 'vehicles', 'suzuki', 'suzuki.blend')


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


def light(ob):
    """Low soft sun behind the camera, a little to its left."""
    d = ob.matrix_world.to_3x3() @ Vector((0, 0, 1))
    a = math.atan2(d.y, d.x) + math.radians(38)
    bpy.data.objects['sun'].rotation_euler = Vector((math.cos(a), math.sin(a), .75)).to_track_quat('Z', 'Y').to_euler()


def look(ob, pos, target, lens):
    ob.location = pos
    ob.rotation_euler = (Vector(target) - Vector(pos)).to_track_quat('-Z', 'Y').to_euler()
    ob.data.type = 'PERSP'
    ob.data.lens = lens


def ortho(sc, ob, view):
    """The frame of views.py: millimetres of the drawing mapped to pixels."""
    boxes = {'side': (-700, 3000, -60, 1760), 'front': (-950, 950, -60, 1760),
             'rear': (-950, 950, -60, 1760), 'top': (-700, 3000, -950, 950)}
    u0, u1, v0, v1 = boxes[view]
    w = 2400
    h = int(round((v1 - v0) * w / (u1 - u0)))
    sc.render.resolution_x, sc.render.resolution_y = w, h
    ob.data.type = 'ORTHO'
    ob.data.ortho_scale = max(u1 - u0, (v1 - v0)) / 1000 if w >= h else (v1 - v0) / 1000
    um, vm = (u0 + u1) / 2000, (v0 + v1) / 2000
    z = vm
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


VIEWS = {'hero_front': ((5.4, 3.8, 1.55), (0.1, 0, 0.78), 62), 'hero_rear': ((-5.4, 3.8, 1.7), (-0.1, 0, 0.8), 62), 'hero_right': ((-5.0, -4.2, 1.7), (-0.1, 0, 0.8), 62),
         'hero_side': ((0, 8.5, 1.1), (0, 0, 0.82), 75), 'high': ((4.3, 4.3, 3.6), (0, 0, 0.7), 60), 'nose': ((4.0, 1.4, 1.1), (1.5, .15, .72), 65),
         'corner': ((3.2, 2.2, 1.2), (1.5, .55, .72), 80), 'tail': ((-4.2, 1.5, 1.2), (-1.4, .15, .78), 65), 'wheel': ((1.9, 2.9, .65), (1.15, .7, .36), 85),
         'door': ((.6, 3.6, 1.35), (.1, .7, .95), 60), 'cabin': ((-.55, -.05, 1.38), (.7, .12, .98), 18), 'seats': ((.12, 0, 1.44), (-.9, 0, .80), 16),
         'under': ((1.2, 2.2, .14), (.1, 0, .42), 30), 'roof': ((-3.6, 2.6, 2.9), (-.4, 0, 1.4), 60), 'lampclose': ((2.6, 1.0, .95), (1.55, .45, .74), 85),
         'roofedge': ((-3.3, 1.5, 1.95), (-1.42, .15, 1.58), 75),
         'dials': ((.02, .33, 1.26), (.33, .318, 1.045), 32),
         'taillow': ((-3.4, .9, .55), (-1.5, .2, .5), 60), 'bay': ((2.7, 1.1, 2.2), (1.2, 0, .8), 50)}
# parts turned open for a picture: part, axis, degrees (add 'open' as the first shot)
OPEN = {'DoorFL': ('Z', -62), 'DoorFR': ('Z', 62), 'Bonnet': ('Y', -52), 'Boot': ('Z', 80)}


def open_parts():
    axis = {'X': Vector((1, 0, 0)), 'Y': Vector((0, 1, 0)), 'Z': Vector((0, 0, 1))}
    for part, (a, deg) in OPEN.items():
        for suffix in ('', 'Glass', 'Badges'):
            o = bpy.data.objects.get('SM_Suzuki' + part + suffix)
            if o:
                o.rotation_euler = Matrix.Rotation(math.radians(deg), 3, axis[a]).to_euler()


def main():
    args = sys.argv[sys.argv.index('--') + 1:]
    out = args[0]
    os.makedirs(out, exist_ok=True)
    sc, ob = setup()
    ground = False
    for shot in args[1:]:
        if shot == 'open':
            open_parts()
            continue
        sc.render.resolution_x, sc.render.resolution_y = 1600, 900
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
        bpy.context.view_layer.update()
        light(ob)
        sc.view_settings.exposure = {'cabin': 2.6, 'dials': 2.6, 'seats': 2.6, 'under': 1.6, 'bay': 1.0}.get(shot, 0)
        sc.render.filepath = os.path.join(out, f'{name}.png')
        bpy.ops.render.render(write_still=True)


main()
