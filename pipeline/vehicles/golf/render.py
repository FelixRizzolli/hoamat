"""Pictures of golf.blend.

blender --background golf.blend --python render.py -- <out dir> <mode,...> <view,...> [samples]
modes: paint, matte, stripes. views: see CAMERAS.
"""
import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

# Cameras fitted to reference photos: photo size, focal length and centre offset in pixels,
# rotation rows and translation (x right, y down, z forward).
CAMERAS = {
    'user': ((1920, 1080), 2955.2, (93.9, -20.3),
        ((-0.637948, 0.757262, 0.139914), (-0.105492, 0.094038, -0.989964), (-0.762819, -0.646306, 0.019893)),
        (-0.03914, 0.95653, 8.34059)),
    'side': ((1920, 1440), 7684.2, (-6.7, -3.4),
        ((0.913684, 0.405813, 0.022295), (0.032155, -0.017496, -0.999330), (-0.405151, 0.913789, -0.029034)),
        (-0.03403, 0.69261, 16.79777)),
    'front': ((640, 480), 1400.3, (1.7, -0.8),
        ((-0.001408, 0.999999, -0.000708), (0.015553, -0.000686, -0.999879), (-0.999878, -0.001419, -0.015552)),
        (0.01576, 0.66034, 8.71769)),
    'rear': ((1920, 1280), 2297.9, (37.1, -45.5),
        ((-0.003728, -0.999928, 0.011399), (-0.069250, -0.011113, -0.997537), (0.997592, -0.004509, -0.069204)),
        (-0.09757, 0.65107, 4.76365)),
    'rear34': ((1920, 1440), 1912.0, (43.6, 6.4),
        ((0.820346, -0.570989, 0.031691), (-0.122508, -0.229598, -0.965545), (0.558591, 0.788198, -0.258300)),
        (0.15678, 0.51283, 4.22289)),
}

# Free views: position, target, lens in mm.
FREE = {
    'side_ortho': ((0.0, 30.0, 0.75), (0.0, 0, 0.75), 250),
    'front_ortho': ((30.0, 0.0, 0.75), (0.0, 0, 0.75), 420),
    'rear_ortho': ((-30.0, 0.0, 0.75), (0.0, 0, 0.75), 420),
    'plan_right': ((0.0, -30.0, 0.75), (0.0, 0, 0.75), 50),
    'plan_left': ((0.0, 30.0, 0.75), (0.0, 0, 0.75), 50),
    'plan_front': ((30.0, 0.0, 0.75), (0.0, 0, 0.75), 50),
    'plan_rear': ((-30.0, 0.0, 0.75), (0.0, 0, 0.75), 50),
    'front34': ((5.2, 4.2, 1.55), (0.1, 0, 0.62), 60),
    'rear34': ((-5.0, -4.4, 1.75), (-0.1, 0, 0.62), 60),
    'wheel': ((2.35, 2.1, 0.75), (1.136, 0.75, 0.29), 95),
    'nose': ((3.6, 1.5, 1.0), (1.75, 0.10, 0.52), 60),
    'nose_low': ((3.2, -1.3, 0.35), (1.6, 0.0, 0.45), 40),
    'spoiler': ((1.75, 4.0, 0.45), (1.62, 0.7, 0.36), 95),
    'valance': ((-3.7, 1.9, 0.55), (-1.75, 0.50, 0.38), 75),
    'driver': ((-0.27, 0.36, 1.19), (0.73, 0.36, 0.9420), 18),
    'instruments': ((-0.02, 0.34, 1.06), (0.50, 0.33, 0.86), 30),
    'photo_in': ((-0.35, 0.72, 1.32), (0.42, 0.10, 0.80), 26),
    'tail': ((-3.7, 0.9, 0.95), (-1.75, 0.10, 0.62), 55),
    'corner': ((-2.75, -2.1, 0.80), (-1.45, -0.72, 0.52), 60),
    'cap': ((-1.75, -1.75, 1.0), (-1.462, -0.76, 0.818), 110),
    'handle': ((-0.15, -1.9, 1.05), (-0.33, -0.80, 0.82), 90),
    'pillar': ((1.7, -1.9, 1.35), (0.62, -0.72, 0.98), 75),
    'cowl': ((2.9, 0.5, 2.3), (0.95, 0.0, 0.90), 55),
    'flank': ((-0.9, -3.2, 1.25), (-0.35, -0.75, 0.90), 55),
    'cabin': ((-0.62, 0.05, 1.12), (0.55, 0.12, 0.80), 20),
    'seats': ((0.62, 0.0, 1.22), (-0.55, 0.0, 0.72), 20),
    'under': ((-3.0, -2.2, 0.12), (0.0, 0.0, 0.45), 35),
    'belly': ((0.02, 0.0, -5.0), (0.0, 0, 0.3), 45),
    'chin': ((3.4, 0.0, 0.45), (1.70, 0.0, 0.33), 75),
    'signal': ((2.45, 1.05, 0.62), (1.82, 0.63, 0.478), 90),
    'tyretext': ((1.3, 1.6, 0.60), (1.136, 0.79, 0.49), 85),
    'high': ((3.6, 3.4, 3.9), (0.0, 0, 0.5), 50),
    'hatch': ((-3.3, 0.5, 1.5), (-1.5, 0.0, 1.05), 60),
    'door_open': ((3.3, 3.7, 1.45), (0.05, 0.2, 0.66), 45),
    'door_in': ((-0.45, 2.4, 1.25), (0.25, 0.2, 0.72), 32),
    'wheel': ((-0.05, 0.10, 1.08), (0.45, 0.36, 0.84), 32),
    'arch_fl': ((1.44, 1.80, 0.52), (1.14, 0.81, 0.34), 27),
    'arch_fr': ((1.44, -1.80, 0.52), (1.14, -0.81, 0.34), 27),
    'arch_rl': ((-1.56, 1.80, 0.52), (-1.26, 0.81, 0.34), 27),
    'arch_rr': ((-1.56, -1.80, 0.52), (-1.26, -0.81, 0.34), 27),
    'feet': ((0.02, 0.62, 0.98), (0.62, 0.33, 0.42), 24),
    'open_front': ((4.2, 3.4, 1.9), (0.3, 0, 0.75), 45),
    'open_rear': ((-4.2, 3.2, 1.9), (-0.4, 0, 0.75), 45),
    'open_bay': ((3.1, 0.7, 1.75), (1.3, 0, 0.6), 40),
    'open_door': ((0.2, 3.3, 1.3), (0.0, 0.5, 0.65), 40),
    'open_card': ((-1.3, 1.45, 1.15), (0.5, 1.30, 0.62), 40),
    'open_boot': ((-3.4, 0.5, 1.6), (-1.5, 0, 0.7), 45),
    'lost_front': ((4.0, 2.2, 0.9), (1.4, 0, 0.5), 50),
    'lost_rear': ((-4.0, 2.2, 1.0), (-1.4, 0, 0.55), 50),
}


def camera(name, width):
    cam = bpy.data.cameras.new(name)
    obj = bpy.data.objects.new(name, cam)
    bpy.context.scene.collection.objects.link(obj)
    cam.sensor_fit = 'HORIZONTAL'
    cam.sensor_width = 36
    if name in CAMERAS:
        (w, h), f, (px, py), rot, t = CAMERAS[name]
        cv = Matrix(rot)
        position = -(cv.transposed() @ Vector(t))
        world = cv.transposed() @ Matrix(((1, 0, 0), (0, -1, 0), (0, 0, -1)))
        obj.matrix_world = Matrix.Translation(position) @ world.to_4x4()
        cam.lens = f / w * 36
        cam.shift_x, cam.shift_y = -px / w, py / w
        size = (width, round(width * h / w))
    else:
        position, target, lens = FREE[name]
        obj.location = position
        obj.rotation_euler = (Vector(target) - Vector(position)).to_track_quat('-Z', 'Y').to_euler()
        cam.lens = lens
        size = (width, width * 9 // 16)
    if name.startswith('plan_'):
        cam.type, cam.ortho_scale = 'ORTHO', 4.0
    return obj, size


def stripe_world():
    """Sharp horizontal light strips: their reflections show dents and waves."""
    world = bpy.data.worlds.new('Stripes')
    world.use_nodes = True
    nodes, links = world.node_tree.nodes, world.node_tree.links
    coord = nodes.new('ShaderNodeTexCoord')
    split = nodes.new('ShaderNodeSeparateXYZ')
    links.new(coord.outputs['Generated'], split.inputs[0])
    scale = nodes.new('ShaderNodeMath')
    scale.operation = 'MULTIPLY'
    scale.inputs[1].default_value = 42.0
    links.new(split.outputs['Z'], scale.inputs[0])
    wave = nodes.new('ShaderNodeMath')
    wave.operation = 'SINE'
    links.new(scale.outputs[0], wave.inputs[0])
    step = nodes.new('ShaderNodeMath')
    step.operation = 'GREATER_THAN'
    links.new(wave.outputs[0], step.inputs[0])
    mix = nodes.new('ShaderNodeMapRange')
    mix.inputs['To Min'].default_value = 0.04
    mix.inputs['To Max'].default_value = 1.1
    links.new(step.outputs[0], mix.inputs['Value'])
    links.new(mix.outputs[0], nodes['Background'].inputs['Color'])
    return world


def sky_world():
    """Neutral daylight: pale horizon, soft clouds, blue above."""
    world = bpy.data.worlds.new('Sky')
    world.use_nodes = True
    nodes, links = world.node_tree.nodes, world.node_tree.links
    coord, split = nodes.new('ShaderNodeTexCoord'), nodes.new('ShaderNodeSeparateXYZ')
    links.new(coord.outputs['Generated'], split.inputs[0])
    ramp = nodes.new('ShaderNodeValToRGB')
    links.new(split.outputs['Z'], ramp.inputs[0])
    stops = [(0.0, (0.20, 0.20, 0.20)), (0.02, (0.24, 0.27, 0.27)), (0.06, (0.75, 0.80, 0.86)),
             (0.35, (0.42, 0.56, 0.78)), (1.0, (0.20, 0.34, 0.62))]
    while len(ramp.color_ramp.elements) < len(stops):
        ramp.color_ramp.elements.new(0.5)
    for element, (at, color) in zip(ramp.color_ramp.elements, stops):
        element.position, element.color = at, (*color, 1)
    noise = nodes.new('ShaderNodeTexNoise')
    noise.inputs['Scale'].default_value, noise.inputs['Detail'].default_value = 3.0, 7.0
    links.new(coord.outputs['Generated'], noise.inputs['Vector'])
    cover = nodes.new('ShaderNodeMapRange')
    cover.inputs['From Min'].default_value, cover.inputs['From Max'].default_value = 0.42, 0.62
    links.new(noise.outputs[0], cover.inputs['Value'])
    height = nodes.new('ShaderNodeMapRange')
    height.inputs['From Min'].default_value, height.inputs['From Max'].default_value = 0.04, 0.16
    links.new(split.outputs['Z'], height.inputs['Value'])
    amount = nodes.new('ShaderNodeMath')
    amount.operation = 'MULTIPLY'
    links.new(cover.outputs[0], amount.inputs[0])
    links.new(height.outputs[0], amount.inputs[1])
    mix = nodes.new('ShaderNodeMix')
    mix.data_type = 'RGBA'
    links.new(amount.outputs[0], mix.inputs[0])
    links.new(ramp.outputs[0], mix.inputs[6])
    mix.inputs[7].default_value = (1.05, 1.05, 1.08, 1)
    nodes['Background'].inputs['Strength'].default_value = 1.3
    links.new(mix.outputs[2], nodes['Background'].inputs['Color'])
    return world


def plain(name, color, roughness, metallic=0.0):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes['Principled BSDF']
    bsdf.inputs['Base Color'].default_value = (*color, 1)
    bsdf.inputs['Roughness'].default_value = roughness
    bsdf.inputs['Metallic'].default_value = metallic
    return mat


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
    """'open' turns the parts about their hinges, 'lost' takes them away, anything else closes them."""
    for name, row in json.loads((Path(__file__).parent / 'parts.json').read_text())['parts'].items():
        for k in row['meshes']:
            o = bpy.data.objects[k[7:]]
            o.hide_render = state == 'lost'
            o.rotation_mode = 'AXIS_ANGLE'
            o.rotation_axis_angle = (math.radians(row['blenderOpen']) if state in ('open', name) else 0, *row['blenderAxis'])


def main():
    args = sys.argv[sys.argv.index('--') + 1:]
    out, modes, views = Path(args[0]), args[1].split(','), args[2].split(',')
    samples = int(args[3]) if len(args) > 3 else 128
    if 'Body' not in bpy.data.objects:
        bpy.ops.wm.open_mainfile(filepath=str(Path(__file__).resolve().parents[3] / 'assets' / 'vehicles' / 'golf' / 'golf.blend'))
    scene = bpy.context.scene
    scene.render.engine = 'CYCLES'
    prefs = bpy.context.preferences.addons['cycles'].preferences
    prefs.compute_device_type = 'OPTIX'
    prefs.get_devices()
    for device in prefs.devices:
        device.use = device.type == 'OPTIX'
    scene.cycles.device = 'GPU'
    scene.cycles.use_denoising = True
    scene.view_settings.view_transform = 'AgX'
    scene.view_settings.look = 'AgX - Medium High Contrast'

    bpy.ops.mesh.primitive_plane_add(size=80)
    ground = bpy.context.object
    ground.data.materials.append(plain('Ground', (0.13, 0.13, 0.13), 0.9))
    sun = bpy.data.objects.new('Sun', bpy.data.lights.new('Sun', 'SUN'))
    sun.data.energy, sun.data.angle = 2.6, math.radians(3)
    sun.rotation_euler = (math.radians(38), math.radians(20), math.radians(35))
    scene.collection.objects.link(sun)

    worlds = {'paint': sky_world(), 'matte': sky_world(), 'stripes': stripe_world()}
    overrides = {'paint': None, 'matte': plain('Matte', (0.35, 0.35, 0.35), 0.6),
                 'stripes': plain('Gloss', (0.6, 0.6, 0.6), 0.03, 1.0)}
    out.mkdir(parents=True, exist_ok=True)
    for mode in modes:
        scene.world = worlds[mode]
        bpy.context.view_layer.material_override = overrides[mode]
        ground.hide_render = mode == 'stripes'
        sun.hide_render = mode == 'stripes'
        scene.cycles.samples = 48 if mode == 'stripes' else samples
        for view in views:
            cam, size = camera(view, 1600)
            move_parts('DoorFL' if view in ('door_open', 'door_in') else view.split('_')[0])
            scene.camera = cam
            ground.hide_render = mode == 'stripes' or view == 'belly'
            scene.view_settings.exposure = 0.0
            cabin_lamp((-0.05, 0, 1.27), 14 if view in ('cabin', 'seats', 'driver', 'instruments', 'photo_in', 'wheel', 'feet') else 0)
            scene.render.resolution_x, scene.render.resolution_y = size
            scene.render.filepath = str(out / f'{view}_{mode}.png')
            bpy.ops.render.render(write_still=True)


main()
