"""Pictures of golf.blend.

blender --background golf.blend --python render.py -- <out dir> <mode,...> <view,...> [samples]
modes: paint, matte, stripes. views: see CAMERAS.
"""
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
    'front34': ((5.2, 4.2, 1.55), (0.1, 0, 0.62), 60),
    'rear34': ((-5.0, -4.4, 1.75), (-0.1, 0, 0.62), 60),
    'high': ((3.6, 3.4, 3.9), (0.0, 0, 0.5), 50),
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
    world = bpy.data.worlds.new('Sky')
    world.use_nodes = True
    nodes, links = world.node_tree.nodes, world.node_tree.links
    env = nodes.new('ShaderNodeTexEnvironment')
    path = Path(bpy.utils.system_resource('DATAFILES')) / 'studiolights' / 'world' / 'courtyard.exr'
    env.image = bpy.data.images.load(str(path))
    links.new(env.outputs['Color'], nodes['Background'].inputs['Color'])
    nodes['Background'].inputs['Strength'].default_value = 1.0
    return world


def plain(name, color, roughness, metallic=0.0):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes['Principled BSDF']
    bsdf.inputs['Base Color'].default_value = (*color, 1)
    bsdf.inputs['Roughness'].default_value = roughness
    bsdf.inputs['Metallic'].default_value = metallic
    return mat


def main():
    args = sys.argv[sys.argv.index('--') + 1:]
    out, modes, views = Path(args[0]), args[1].split(','), args[2].split(',')
    samples = int(args[3]) if len(args) > 3 else 128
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
    ground.data.materials.append(plain('Ground', (0.11, 0.105, 0.10), 0.85))
    sun = bpy.data.objects.new('Sun', bpy.data.lights.new('Sun', 'SUN'))
    sun.data.energy, sun.data.angle = 2.0, math.radians(3)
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
            scene.camera = cam
            scene.render.resolution_x, scene.render.resolution_y = size
            scene.render.filepath = str(out / f'{view}_{mode}.png')
            bpy.ops.render.render(write_still=True)


main()
