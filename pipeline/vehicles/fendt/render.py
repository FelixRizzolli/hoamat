"""Pictures of the built tractor.

    blender --background --factory-startup --python render.py -- <out dir> [--cams cams.json]
        [--views a,b] [--look grey|strip|colour] [--samples 128]

cams.json holds cameras fitted to reference photos (R, t, f, w, h, OpenCV convention).
"""
import argparse, json, math, os, sys
import bpy
from mathutils import Matrix, Vector

HERE = os.path.dirname(os.path.abspath(__file__))
BLEND = os.path.normpath(HERE + '/../../../assets/vehicles/fendt/fendt.blend')
# hero views: azimuth from the front towards the left side, camera height, distance, lens
VIEWS = {'front34': (35, 1.9, 10.0, 65), 'side': (90, 1.3, 14.0, 70), 'front': (0, 1.6, 11.0, 85),
         'rear34': (142, 2.2, 10.0, 65), 'high': (50, 6.0, 10.0, 65), 'rear': (180, 1.6, 11.0, 85),
         'wheel': (75, 1.0, 3.4, 60), 'bonnet': (62, 2.7, 4.2, 70), 'badge': (90, 1.5, 2.6, 85)}
TARGET = {'wheel': (-1.2, 0.5, 0.65), 'bonnet': (0.6, 0, 1.35), 'badge': (0.5, 0.33, 1.47)}


def args():
    p = argparse.ArgumentParser()
    p.add_argument('out')
    p.add_argument('--cams')
    p.add_argument('--views', default='front34')
    p.add_argument('--look', default='colour')
    p.add_argument('--samples', type=int, default=128)
    p.add_argument('--blend', default=BLEND)
    return p.parse_args(sys.argv[sys.argv.index('--') + 1:])


def plain(name, colour, rough, metal=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    n = m.node_tree.nodes['Principled BSDF']
    n.inputs['Base Color'].default_value = (*colour, 1)
    n.inputs['Roughness'].default_value = rough
    n.inputs['Metallic'].default_value = metal
    return m


def scene_setup(a):
    sc = bpy.context.scene
    sc.render.engine = 'CYCLES'
    prefs = bpy.context.preferences.addons['cycles'].preferences
    prefs.compute_device_type = 'OPTIX'
    prefs.get_devices()
    for d in prefs.devices:
        d.use = d.type == 'OPTIX'
    sc.cycles.device = 'GPU'
    sc.cycles.samples = a.samples
    sc.cycles.use_denoising = True
    world = bpy.data.worlds.new('w')
    sc.world = world
    world.use_nodes = True
    nt = world.node_tree
    bg = nt.nodes['Background']
    if a.look == 'strip':       # one sharp bright band that shows the surface flow
        tc = nt.nodes.new('ShaderNodeTexCoord')
        sep = nt.nodes.new('ShaderNodeSeparateXYZ')
        ramp = nt.nodes.new('ShaderNodeValToRGB')
        ramp.color_ramp.interpolation = 'CONSTANT'
        el = ramp.color_ramp.elements
        el[0].position, el[0].color = 0.0, (0.05, 0.05, 0.05, 1)
        el[1].position, el[1].color = 0.50, (0.35, 0.35, 0.35, 1)
        for pos, v in ((0.60, 3.0), (0.66, 0.25), (0.76, 1.4), (0.79, 0.25), (0.93, 0.9)):
            e = el.new(pos)
            e.color = (v, v, v, 1)
        nt.links.new(tc.outputs['Generated'], sep.inputs[0])
        remap = nt.nodes.new('ShaderNodeMapRange')      # direction height -1..1 to the ramp
        remap.inputs['From Min'].default_value = -1.0
        nt.links.new(sep.outputs['Z'], remap.inputs['Value'])
        nt.links.new(remap.outputs['Result'], ramp.inputs[0])
        nt.links.new(ramp.outputs[0], bg.inputs['Color'])
    else:
        env = nt.nodes.new('ShaderNodeTexEnvironment')
        path = os.path.join(bpy.utils.resource_path('LOCAL'), 'datafiles', 'studiolights', 'world', 'city.exr')
        env.image = bpy.data.images.load(path)
        tc = nt.nodes.new('ShaderNodeTexCoord')
        mp = nt.nodes.new('ShaderNodeMapping')
        mp.inputs['Rotation'].default_value[2] = math.radians(70)
        nt.links.new(tc.outputs['Generated'], mp.inputs[0])
        nt.links.new(mp.outputs[0], env.inputs[0])
        nt.links.new(env.outputs[0], bg.inputs['Color'])
        bg.inputs['Strength'].default_value = 0.9
        sun = bpy.data.lights.new('sun', 'SUN')
        sun.energy = 2.0
        sun.angle = math.radians(8)
        so = bpy.data.objects.new('sun', sun)
        so.rotation_euler = (math.radians(45), math.radians(15), math.radians(20))
        sc.collection.objects.link(so)
    bpy.ops.mesh.primitive_plane_add(size=80)
    bpy.context.object.data.materials.append(plain('ground', (0.22, 0.21, 0.20), 0.9))
    if a.look in ('grey', 'strip'):
        clay = plain('clay', (0.32, 0.32, 0.33), 0.55) if a.look == 'grey' else plain('gloss', (0.25, 0.25, 0.26), 0.04, 1.0)
        dark = plain('dark', (0.06, 0.06, 0.065), 0.5)
        for o in sc.collection.all_objects:
            if o.type != 'MESH' or o.data.materials[0].name == 'ground':
                continue
            for slot in o.material_slots:
                n = slot.material.name
                if n in ('Glass', 'Lens'):
                    continue
                slot.material = dark if n in ('Rubber', 'Trim', 'Grille', 'Plastic') else clay
    sc.view_settings.view_transform = 'AgX'
    sc.view_settings.look = 'AgX - Medium High Contrast'


def camera():
    cam = bpy.data.cameras.new('cam')
    o = bpy.data.objects.new('cam', cam)
    bpy.context.scene.collection.objects.link(o)
    bpy.context.scene.camera = o
    return o


def main():
    a = args()
    bpy.ops.wm.open_mainfile(filepath=a.blend)
    scene_setup(a)
    sc = bpy.context.scene
    cam = camera()
    fitted = json.load(open(a.cams))['cams'] if a.cams else {}
    os.makedirs(a.out, exist_ok=True)
    for v in a.views.split(','):
        if v in fitted:
            c = fitted[v]
            R, t = Matrix(c['R']), Vector(c['t'])
            rot = R.transposed() @ Matrix.Diagonal((1, -1, -1))
            cam.matrix_world = Matrix.Translation(-(R.transposed() @ t)) @ rot.to_4x4()
            cam.data.sensor_width = 36
            cam.data.sensor_fit = 'AUTO'
            cam.data.lens = c['f'] / max(c['w'], c['h']) * 36
            k = 2 if c['w'] < 800 and c['h'] < 700 else 1
            sc.render.resolution_x, sc.render.resolution_y = c['w'] * k, c['h'] * k
        else:
            az, height, dist, lens = VIEWS[v]
            target = Vector(TARGET.get(v, (0, 0, 1.15)))
            az = math.radians(az)
            pos = target + Vector((math.cos(az) * dist, math.sin(az) * dist, height - target.z))
            cam.location = pos
            cam.rotation_euler = (target - pos).to_track_quat('-Z', 'Y').to_euler()
            cam.data.lens = lens
            sc.render.resolution_x, sc.render.resolution_y = 1600, 900
        sc.render.filepath = os.path.join(a.out, f'{v}_{a.look}.png')
        bpy.ops.render.render(write_still=True)


main()
