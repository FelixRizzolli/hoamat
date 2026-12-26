"""Measure how every vehicle drives, in a test world made here and never saved. Run with tools/test-physics.ps1.

All vehicles run side by side, each on its own lane. Lines with HOAMAT are results, HOAMAT FAIL is a
value outside of what is allowed. "real" in vehicles.json holds the published figures to compare with.
"""
import json
import math
import os

import unreal

import import_vehicles

FPS = int(os.environ.get('HOAMAT_FPS') or 60)
LANE = 60           # metres between the vehicles
SHOT = '1920x1080'
SUNNY = float(os.environ.get('HOAMAT_EV') or 13.9)     # EV100
# exposure of HoamatSky: it follows the picture, between limits that depend on the light on the ground
SKY = dict(auto_exposure_low_percent=40., auto_exposure_high_percent=92., auto_exposure_speed_up=100., auto_exposure_speed_down=100.,
           local_exposure_highlight_contrast_scale=.7, local_exposure_shadow_contrast_scale=.8)
KERBS = {8: 60, 12: 100, 15: 140, 20: 180, 30: 220}      # height in cm: where it is, m
PICTURES = {'look', 'dials', 'glass', 'night', 'edges', 'shade'}       # parts that measure nothing


def log(text):
    unreal.log('HOAMAT ' + text)


def fail(text):
    unreal.log_error('HOAMAT FAIL ' + text)


def frames(seconds):
    for _ in range(max(1, round(seconds * FPS))):
        yield


class Car:
    def __init__(self, key, spec, actor):
        self.key, self.spec, self.a = key, spec, actor
        self.home = None

    def place(self, x, y, z=0., yaw=0.):
        self.a.repair()
        self.a.stop_driver_input()
        self.a.set_handbrake(False)
        self.a.place_on_ground(unreal.Vector(x * 100, y * 100, z * 100), unreal.Rotator(0, 0, yaw))

    def roll(self, kmh):
        """Start with this speed, through the save block"""
        save = self.a.get_save()
        forward = self.a.get_actor_forward_vector()
        save.velocity = unreal.Vector(forward.x * kmh / .036, forward.y * kmh / .036, forward.z * kmh / .036)
        self.a.apply_save(save)

    def drive(self, throttle=0., brake=0., steer=0., handbrake=False, reverse=False):
        self.a.set_driver_input(unreal.HoamatDriverInput(throttle, brake, steer, handbrake, reverse))

    @property
    def kmh(self):
        return self.a.get_speed_kmh()

    @property
    def at(self):
        p = self.a.get_actor_location()
        return p.x / 100, p.y / 100, p.z / 100

    @property
    def up(self):
        return self.a.get_actor_up_vector().z


class Test:
    def __init__(self):
        self.out = os.environ['HOAMAT_OUT']
        self.config = json.load(open(import_vehicles.CONFIG, encoding='utf-8'))
        self.only = [k for k in (os.environ.get('HOAMAT_ONLY') or '').split(',') if k]
        self.parts = [k for k in (os.environ.get('HOAMAT_PARTS') or 'look,speed,brake,turn,hill,rough,kerbs,crash,hitch,save,cost').split(',') if k]
        self.results = {}
        views = os.environ.get('HOAMAT_VIEWS')
        self.views = json.load(open(views, encoding='utf-8')) if views else {}
        self.hits = []
        self.steps = self.run()
        self.handle = unreal.register_slate_post_tick_callback(self.tick)

    def tick(self, _):
        try:
            next(self.steps)
        except StopIteration:
            self.quit()
        except Exception as error:
            import traceback
            fail(f'{error} {traceback.format_exc()}')
            self.quit()

    def quit(self):
        unreal.unregister_slate_post_tick_callback(self.handle)
        unreal.SystemLibrary.quit_editor()

    # the world
    def block(self, x, y, size, material, z=0., pitch=0., label='Ground'):
        """A box whose top is at z in its middle. Metres."""
        actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
        angle = math.radians(pitch)
        at = unreal.Vector((x + math.sin(angle) * size[2] / 2) * 100, y * 100, (z - math.cos(angle) * size[2] / 2) * 100)
        actor = actors.spawn_actor_from_object(unreal.load_asset('/Engine/BasicShapes/Cube'), at, unreal.Rotator(0, pitch, 0))
        actor.set_actor_scale3d(unreal.Vector(*size))
        actor.set_actor_label(label)
        mesh = actor.static_mesh_component
        mesh.set_material(0, material)
        mesh.set_collision_profile_name('BlockAll')
        return actor

    def material(self, name, colour):
        parent = unreal.load_asset('/Game/Hoamat/Vehicles/Materials/M_Vehicle')
        made = unreal.new_object(unreal.MaterialInstanceConstant, name=name)
        edit = unreal.MaterialEditingLibrary
        edit.set_material_instance_parent(made, parent)
        edit.set_material_instance_vector_parameter_value(made, 'Color', unreal.LinearColor(*colour, 1))
        edit.set_material_instance_scalar_parameter_value(made, 'Roughness', .9)
        self.keep = getattr(self, 'keep', []) + [made]
        return made

    def build(self):
        self.materials = {name: self.material('MI_Test' + name, colour) for name, colour in dict(
            Asphalt=(.05, .05, .055) if not set(self.parts) <= PICTURES else (.17, .17, .165), Gravel=(.3, .27, .22), Grass=(.08, .16, .03), Setts=(.18, .15, .14)).items()}
        width = LANE * (len(self.config) + 1)
        if set(self.parts) <= PICTURES:
            self.hills = {}
            self.block(0, 0, (40000, 40000, 10), self.materials['Asphalt'])      # a clean horizon
            return self.light()
        self.block(3500, 0, (8000, 2 * width, 10), self.materials['Asphalt'])
        for i, name in enumerate(('Setts', 'Gravel', 'Grass')):
            self.block(-1500 - i * 600, 0, (500, 2 * width, 10), self.materials[name], label=name)
        self.hills = {}
        # hills: the foot is at x = 0 of each block, behind the start
        for i, percent in enumerate((10, 18, 25, 33)):
            slope = math.degrees(math.atan(percent / 100))
            x = -4000 - i * 700
            self.block(x, 0, (420, 2 * width, 10), self.materials['Asphalt'], pitch=slope, label=f'Hill{percent}')
            self.hills[percent] = (x, slope)
        # beside the lanes: a kerb and a wall
        self.kerb = self.block(300, -width - 250, (30, 400, 1), self.materials['Asphalt'], z=.12, label='Kerb')
        self.block(300, -width - 250, (600, 420, 10), self.materials['Asphalt'], label='Yard')
        self.block(340, -width - 250, (2, 400, 6), self.materials['Setts'], z=4, label='Wall')
        self.yard = -width - 250
        for cm, x in KERBS.items():
            self.block(x, self.yard, (6, 400, 1), self.materials['Setts'], z=cm / 100, label=f'Kerb{cm}')
        self.block(265, self.yard, (.3, 400, 1), self.materials['Setts'], z=.5, label='LowWall')
        self.light()

    def light(self):
        actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
        for old in actors.get_all_level_actors():
            if isinstance(old, unreal.PlayerStart):       # the one of the empty map stands in the first lane, and the player's car with it
                actors.destroy_actor(old)
        actors.spawn_actor_from_class(unreal.PlayerStart, unreal.Vector(-2000, -15000, 150))
        sun = actors.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0, 0, 5000), unreal.Rotator(0, -40, -125))       # from the front right
        light = sun.get_component_by_class(unreal.DirectionalLightComponent)
        light.set_intensity(110000)
        light.set_editor_property('atmosphere_sun_light', True)
        actors.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0))
        sky = actors.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 5000))
        sky.get_component_by_class(unreal.SkyLightComponent).set_editor_property('real_time_capture', True)
        # fixed exposure for a sunny day, and reflections on glass
        volume = actors.spawn_actor_from_class(unreal.PostProcessVolume, unreal.Vector(0, 0, 0))
        volume.set_editor_property('unbound', True)
        look = volume.get_editor_property('settings')
        for name, value in dict(auto_exposure_method=unreal.AutoExposureMethod.AEM_HISTOGRAM, auto_exposure_bias=0.,
                                auto_exposure_min_brightness=SUNNY, auto_exposure_max_brightness=SUNNY,
                                lumen_front_layer_translucency_reflections=True).items():
            look.set_editor_property('override_' + name, True)
            look.set_editor_property(name, value)
        volume.set_editor_property('settings', look)

    def spawn(self, data, x, y):
        return unreal.HoamatVehicle.spawn_vehicle(self.world, data, unreal.Vector(x * 100, y * 100, 0), unreal.Rotator())

    def shot(self, name, at, eye, fov=45, wait=1.2, follow=None, game=False):
        """game: what the window shows, in its size. Else a large picture, for which the engine starts to smooth edges anew."""
        if os.environ.get('HOAMAT_BLIND'):
            return
        self.player.view_from(unreal.Vector(*(c * 100 for c in eye)), unreal.Vector(*(c * 100 for c in at)), fov)
        path = f'{self.out}/{name}.png'
        if os.path.exists(path):
            os.remove(path)
        if follow:
            for _ in range(round(wait * FPS)):
                at, eye = follow()
                self.player.view_from(unreal.Vector(*(c * 100 for c in eye)), unreal.Vector(*(c * 100 for c in at)), fov)
                yield
        else:
            yield from frames(wait)
        unreal.SystemLibrary.execute_console_command(self.world, f'Shot filename="{path}"' if game else f'HighResShot {SHOT} filename="{path}"')
        # a busy computer needs longer
        for _ in range(8 * FPS):
            if follow:
                at, eye = follow()
                self.player.view_from(unreal.Vector(*(c * 100 for c in eye)), unreal.Vector(*(c * 100 for c in at)), fov)
            yield
            if game and os.path.exists(path[:-4] + '00000.png'):       # the engine counts these
                os.replace(path[:-4] + '00000.png', path)
            if os.path.exists(path):
                break
        else:
            fail(f'no picture {name}')
        yield from frames(.1)

    def exposure(self, *value, **more):
        value = value + value if len(value) == 1 else value       # darkest and brightest
        for volume in unreal.GameplayStatics.get_all_actors_of_class(self.world, unreal.PostProcessVolume):
            look = volume.get_editor_property('settings')
            look.set_editor_property('auto_exposure_min_brightness', value[0])
            look.set_editor_property('auto_exposure_max_brightness', value[1])
            for name, one in more.items():
                look.set_editor_property('override_' + name, True)
                look.set_editor_property(name, one)
            volume.set_editor_property('settings', look)

    def note(self, car, **values):
        self.results.setdefault(car.key, {}).update(values)

    def run(self):
        yield from frames(1)
        self.build()
        yield from frames(1)
        unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).editor_request_begin_play()
        editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
        for _ in range(FPS * 120):
            self.world = editor.get_game_world()
            if self.world and unreal.GameplayStatics.get_player_controller(self.world, 0):
                break
            yield
        self.player = unreal.GameplayStatics.get_player_controller(self.world, 0)
        unreal.SystemLibrary.execute_console_command(self.world, 'DisableAllScreenMessages')
        if not os.environ.get('HOAMAT_BLIND'):
            unreal.SystemLibrary.execute_console_command(self.world, 'ShowHUD', self.player)
        self.ground = unreal.HoamatGround.get(self.world)
        self.cars = []
        for i, (key, spec) in enumerate(self.config.items()):
            if self.only and key not in self.only:
                continue
            if spec['kind'] == 'trailer' and not set(self.parts) <= PICTURES:
                continue        # part hitch brings its own
            data = unreal.load_asset(f'/Game/Hoamat/Vehicles/{key}/DA_{key}')
            if not data:
                log(f'{key} is not imported, left out')
                continue
            import_vehicles.write_numbers(data, key, spec)      # not saved: the numbers of the file as it is now
            car = Car(key, spec, self.spawn(data, 0, i * LANE))
            car.home = i * LANE
            self.cars.append(car)
        yield from frames(1)
        for part in self.parts:
            yield from getattr(self, part)()
        log('RESULTS ' + json.dumps(self.results))
        for key, result in self.results.items():
            log(f'{key}: ' + ', '.join(f'{name} {value}' for name, value in result.items()))
        log('done')

    def look(self):
        """Pictures of every vehicle standing and driving"""
        for c in self.cars:
            c.place(-300, c.home)
        yield from frames(3)
        # shaders and textures of all vehicles, before the first picture counts
        for c in self.cars:
            for side in (-1, 1):
                x, y, z = c.at
                self.player.view_from(unreal.Vector(x * 100 + 500, y * 100 + side * 400, 160), unreal.Vector(x * 100, y * 100, 90), 60)
                yield from frames(3)
        for c in self.cars:
            size = max(c.spec['chassis']['box'][0] / 100, 1.05 * (c.spec['camera']['eye'][2] / 100 + .5 if c.spec['kind'] == 'tractor' else 0) + 2 * (c.spec['kind'] == 'tractor'))
            x, y = c.at[0] - c.spec['chassis']['centre'][0] / 100, c.at[1]
            middle = c.spec['chassis']['centre'][2] / 100
            for name, angle, far, height in (('front', 33, 1.55, 1.5), ('rear', 146, 1.6, 1.6), ('side', 90, 1.6, 1.1)):
                a, far = math.radians(angle), far * max(size, 2.4)
                yield from self.shot(f'{c.key}_{name}', (x, y, middle), (x + math.cos(a) * far, y + math.sin(a) * far, height), 40)
            eye = [v / 100 for v in c.spec['camera']['eye']]
            c.a.take_seat(0, self.player)
            self.exposure(12.6, 16.6, **SKY)      # as HoamatSky does at 110000 lux
            yield from self.shot(f'{c.key}_cabin', (x + eye[0] + 1, y + eye[1] + .1, eye[2] - .25), (x + eye[0], y + eye[1], eye[2]), 90)
            self.exposure(SUNNY)
            hub = [v / 100 for v in max(c.spec['wheels'].values(), key=lambda w: w['position'][0])['position']]
            yield from self.shot(f'{c.key}_wheel', (x + hub[0], y + hub[1], hub[2]), (x + hub[0] + .7, y + hub[1] + 1.3, hub[2] + .35), 45)
            nose = x + c.spec['chassis']['centre'][0] / 100 + c.spec['chassis']['box'][0] / 200
            yield from self.shot(f'{c.key}_lamp', ((nose + x + hub[0]) / 2, y + hub[1] * .8, hub[2] + .2), (nose + 1.2, y + hub[1] + 1.5, hub[2] + .55), 45)
            for name, view in self.views.get(c.key, {}).items():
                at, eye = ([x + p[0] / 100, y + p[1] / 100, p[2] / 100] for p in (view['to'], view['at']))
                self.exposure(*((12.6, 16.6) if name in ('driver', 'bDriver', 'seats', 'dial') else (SUNNY,)), **SKY)
                yield from self.shot(f'{c.key}_{name}', at, eye, view['fov'])
            self.exposure(SUNNY)
            c.roll(35)
            for _ in range(round(1.6 * FPS)):
                c.a.set_throttle(.7)
                c.a.set_steering(0 if c.spec.get('lean') else .35)       # two wheels lean in a bend
                yield
            def beside(c=c, far=1.9 * max(size, 2.4)):
                a = math.radians(c.a.get_actor_rotation().yaw + 20)
                return (*c.at[:2], .7), (c.at[0] + math.cos(a) * far, c.at[1] + math.sin(a) * far, 1.3)
            yield from self.shot(f'{c.key}_drives', *beside(), 45, .7, beside)
            log(f'{c.key} drives: {c.kmh:.0f} km/h, up {c.up:.2f}, wheels {c.a.get_wheels_on_ground()}/{len(c.spec["wheels"]) * 2}')
            c.a.set_throttle(0)
            c.a.set_steering(0)

    def dials(self):
        """The needles as the driver sees them, standing and at three speeds"""
        self.exposure(12.6, 16.6, **SKY)
        for c in self.cars:
            pivots = [g.get('at') or g['pivot'] for g in c.spec.get('gauges', {}).values()]
            if not pivots:
                continue
            c.place(-300, c.home)
            yield from frames(1)
            c.a.take_seat(0, self.player)
            at = [sum(p[i] for p in pivots) / len(pivots) for i in range(3)]
            eye = [at[i] + (e - at[i]) * .55 for i, e in enumerate(c.spec['camera']['eye'])]

            def follow(c=c, at=at, eye=eye):
                seen = [unreal.MathLibrary.transform_location(c.a.get_actor_transform(), unreal.Vector(*[v - m for v, m in zip(p, c.spec['chassis']['centre'])])) for p in (at, eye)]
                # the picture is taken after the car has moved on by one frame
                way = c.a.get_velocity()
                return [((v.x + way.x / FPS) / 100, (v.y + way.y / FPS) / 100, (v.z + way.z / FPS) / 100) for v in seen]
            top = {'Vespa': 80, 'Ape': 36, 'Fendt': 38}.get(c.key, 120)
            for kmh in (0, round(top / 2), top):
                if kmh:
                    c.roll(kmh)
                for _ in range(FPS):
                    c.drive(throttle=.5 if kmh else 0)
                    yield
                t = c.a.get_telemetry()
                log(f'{c.key} dials: {c.kmh:.0f} km/h, {t.get_editor_property("rpm"):.0f} rpm')
                yield from self.shot(f'{c.key}_dials{kmh}', *follow(), 45, .3, follow)
            c.drive(brake=1)

    def shade(self):
        """The front wheel with and without shadows: tells a shadow from a crack"""
        self.exposure(SUNNY)
        for c in self.cars:
            c.place(-300, c.home)
        yield from frames(3)
        for c in self.cars:
            x, y = c.at[0] - c.spec['chassis']['centre'][0] / 100, c.at[1]
            hub = [v / 100 for v in max(c.spec['wheels'].values(), key=lambda w: w['position'][0])['position']]
            for name, on in (('shadow', 1), ('noshadow', 0)):
                unreal.SystemLibrary.execute_console_command(self.world, f'ShowFlag.DynamicShadows {on}')
                yield from self.shot(f'{c.key}_wheel_{name}', (x + hub[0], y + hub[1], hub[2]), (x + hub[0] + .7, y + hub[1] + 1.3, hub[2] + .35), 45)
            unreal.SystemLibrary.execute_console_command(self.world, 'ShowFlag.DynamicShadows 1')

    def edges(self):
        """The first car standing, passing the camera and followed by it, with different ways to smooth edges: where do ragged edges come from?"""
        get, command = unreal.SystemLibrary.get_console_variable_float_value, lambda text: unreal.SystemLibrary.execute_console_command(self.world, text)
        c = self.cars[0]
        names = ('r.ScreenPercentage', 'r.AntiAliasingMethod', 'r.MotionBlurQuality', 'r.Velocity.EnableVertexDeformation', 'r.TSR.History.ScreenPercentage')
        log('edges: ' + ', '.join(f'{name} {get(name):g}' for name in names))

        def beside(c=c):
            return (*c.at[:2], .7), (c.at[0] + 6, c.at[1] + 2, 1.3)
        for name, change, back in (('now', '', ''), ('full', 'r.ScreenPercentage 100', f'r.ScreenPercentage {get(names[0]):g}'),
                                   ('raw', 'r.AntiAliasingMethod 0', f'r.AntiAliasingMethod {get(names[1]):g}'),
                                   ('game', '', ''), ('gamefull', 'r.ScreenPercentage 100', f'r.ScreenPercentage {get(names[0]):g}')):
            if change:
                command(change)
            for way in (('stands', 'follows', 'passes') if name != 'raw' else ('follows',)):
                c.place(-300, c.home)
                yield from frames(1.5)
                if way != 'stands':
                    c.roll(50)
                    c.a.set_throttle(.3)
                if way == 'passes':
                    x, y, _ = c.at
                    yield from self.shot(f'edges_{name}_{way}', (x + 16, y, .7), (x + 22, y + 2, 1.3), 45, 1.3, game=name.startswith('game'))
                else:
                    yield from self.shot(f'edges_{name}_{way}', *beside(), 45, 1.3, beside, name.startswith('game'))
                c.a.set_throttle(0)
            if back:
                command(back)

    keep_reds = [float(v) for v in (os.environ.get('HOAMAT_REDS') or '').split(',') if v]

    def night(self):
        """Lamps and instruments in the dark, exposed as HoamatSky does with lamps on"""
        def sky(sun):
            for actor in unreal.GameplayStatics.get_all_actors_of_class(self.world, unreal.Actor):
                for kind, value in ((unreal.DirectionalLightComponent, sun), (unreal.SkyLightComponent, 1)):
                    for light in actor.get_components_by_class(kind):
                        light.set_intensity(value)
        sky(.3)
        self.exposure(-1.5, 4.5, **dict(SKY, auto_exposure_bias=-1., auto_exposure_low_percent=72., auto_exposure_high_percent=97.))
        for c in self.cars:
            c.place(-300, c.home)
            c.a.take_seat(0, self.player)
            c.a.set_lights(True, 0)
        yield from frames(8)        # the sky needs a while
        yield from self.shot('first', (0, 0, 1), (5, 5, 2), 60)     # the first one after a change of light is blurred
        for c in self.cars:
            x, y = c.at[0] - c.spec['chassis']['centre'][0] / 100, c.at[1]
            eye = [v / 100 for v in c.spec['camera']['eye']]
            far = max(c.spec['chassis']['box'][0] / 100, 2.4) * 1.5
            c.drive(brake=.3)       # as an AI: a player's brake would drive backwards
            yield from self.shot(f'{c.key}_night_cabin', (x + eye[0] + 1, y + eye[1] + .1, eye[2] - .25), (x + eye[0], y + eye[1], eye[2]), 90)
            for name, side in (('front', 1), ('rear', -1)):
                yield from self.shot(f'{c.key}_night_{name}', (x, y, .7), (x + side * far, y + far * .5, 1.5), 45)
            for name, foot in (('brakelamp', .3), ('taillamp', 0.)):       # near, the brake lamp and then the tail lamp alone
                c.drive(brake=foot)
                yield from self.shot(f'{c.key}_night_{name}', (x - far / 3, y, .7), (x - far * .85, y + far * .25, 1.1), 45)
            c.drive(brake=.3)
            # what the player sees behind his car: road, own tail lamps, beam
            for lens in c.a.get_components_by_class(unreal.CameraComponent):
                if lens.get_name() == 'ChaseCamera':
                    eye, ahead = lens.get_world_location() / 100, lens.get_forward_vector()
                    yield from self.shot(f'{c.key}_night_chase', tuple((eye + ahead * 10).to_tuple()), tuple(eye.to_tuple()), lens.field_of_view)
            if self.keep_reds:
                for value in self.keep_reds:        # which strength of the red lamps still looks red
                    for mesh in c.a.get_components_by_class(unreal.StaticMeshComponent):
                        mesh.set_custom_primitive_data_float(2, value)
                    yield from self.shot(f'{c.key}_red_{value}', (x, y, .7), (x - far, y + far * .5, 1.5), 45)
        sky(60)
        self.exposure(2, 8, **SKY)
        for c in self.cars:
            x, y, far = c.at[0], c.at[1], max(c.spec['chassis']['box'][0] / 100, 2.4) * 1.5
            for name, side in (('front', 1), ('rear', -1)):
                yield from self.shot(f'{c.key}_dusk_{name}', (x, y, .7), (x + side * far, y + far * .5, 1.5), 45)

    def glass(self):
        """The first car with both kinds of glass side by side, and what they cost"""
        import time
        car = self.cars[0]
        x, y = car.at[0], car.at[1] + 12
        others = []
        for i in range(2):
            others.append(self.spawn(unreal.load_asset(f'/Game/Hoamat/Vehicles/{car.key}/DA_{car.key}'), x, y + 3 * i))
        old = import_vehicles.glass_material('M_TestGlass', False)
        mesh = next(m for m in others[0].get_components_by_class(unreal.StaticMeshComponent) if m.get_editor_property('static_mesh') == unreal.load_asset(
            f'/Game/Hoamat/Vehicles/{car.key}/DA_{car.key}').get_editor_property('GlassMesh'))
        for i in range(mesh.get_num_materials()):
            now = mesh.get_material(i)
            made = mesh.create_dynamic_material_instance(i, old)
            made.set_vector_parameter_value('Color', now.get_vector_parameter_value('Color') if hasattr(now, 'get_vector_parameter_value') else
                                            unreal.MaterialEditingLibrary.get_material_instance_vector_parameter_value(now, 'Color'))
            for name in ('Roughness', 'Opacity'):
                made.set_scalar_parameter_value(name, unreal.MaterialEditingLibrary.get_material_instance_scalar_parameter_value(now, name))
        yield from frames(20)       # shaders
        for name, side, back in (('front', -5, 7), ('side', 9, 0), ('rear', 5, -7)):
            yield from self.shot(f'glass_{name}', (x, y + 1.5, .9), (x + back, y + 1.5 + side, 1.5), 50)
        for i, name in enumerate(('old', 'new')):
            self.player.view_from(unreal.Vector(x * 100 + 250, (y + 3 * i) * 100 + (-250 if i == 0 else 250), 140), unreal.Vector(x * 100, (y + 3 * i) * 100, 100), 60)
            yield from frames(2)
            times = []
            for _ in range(240):
                start = time.perf_counter()
                yield
                times.append(time.perf_counter() - start)
            log(f'glass {name}: {sorted(times)[120] * 1000:.2f} ms per frame in the middle, {sorted(times)[24] * 1000:.2f} ms best tenth')
        for other in others:
            other.destroy_actor()

    def water(self):
        """Into a pool 3 m deep with a current to the side, and over a ford of 35 cm"""
        low, high = -1e6, 1e6
        pool = unreal.Box(unreal.Vector(100000, low, 0), unreal.Vector(110000, high, 300))
        ford = unreal.Box(unreal.Vector(80000, low, 0), unreal.Vector(81000, high, 35))
        self.ground.add_pool(pool, unreal.Vector(0, 100, 0))
        self.ground.add_pool(ford, unreal.Vector(0, 100, 0))
        for c in self.cars:
            c.place(780, c.home)
        yield from frames(1.5)
        for c in self.cars:
            c.roll(20)
        over = {}
        for frame in range(12 * FPS):
            for c in self.cars:
                c.drive(throttle=0 if c.key in over else .4, brake=1 if c.key in over else 0)
                if c.key not in over and c.at[0] > 812:
                    over[c.key] = frame / FPS
            yield
        for c in self.cars:
            through = c.key in over and c.a.get_damage().get_editor_property('engine') > 0
            self.note(c, ford=f'through after {over[c.key]:.1f} s' if through else f'stuck at {c.at[0]:.0f} m, {c.kmh:.0f} km/h')
            if not through:
                fail(f'{c.key}: did not get through 35 cm of water')
            c.place(992, c.home)
        yield from frames(1.5)
        for c in self.cars:
            c.roll(40)
        marks = {c.key: {} for c in self.cars}
        for frame in range(75 * FPS):
            for c in self.cars:
                m = marks[c.key]
                t = c.a.get_telemetry()
                if frame < FPS:
                    c.drive(throttle=1)
                if t.get_editor_property('submerged') > .97 and 'below' not in m:
                    m['below'] = frame / FPS
                if c.a.get_damage().get_editor_property('engine') <= 0 and 'engine' not in m:
                    m['engine'] = frame / FPS
                m['speed'] = max(m.get('speed', 0), abs(c.a.get_velocity().z) / 100)
                if frame in (3 * FPS, 10 * FPS, 30 * FPS):
                    m[f'side{frame // FPS}'] = round(c.at[1] - c.home, 1)
            yield
        for c in self.cars:
            m = marks[c.key]
            self.note(c, water=f'below after {m.get("below")} s, engine off after {m.get("engine")} s, drifted {m.get("side3")}/{m.get("side10")}/{m.get("side30")} m after 3/10/30 s, at last {c.at[2]:.2f} m high, {c.a.get_velocity().length() / 100:.2f} m/s, fastest up or down {m["speed"]:.1f} m/s')
            if 'engine' not in m or c.at[2] > 2.5 or m['speed'] > 6:
                fail(f'{c.key}: does not sink as it should')

    # straight ahead
    def speed(self):
        for car in self.cars:
            car.place(-300, car.home)
        yield from frames(2)
        ours = [c.a for c in self.cars]
        for actor in unreal.GameplayStatics.get_all_actors_of_class(self.world, unreal.Pawn):
            p = actor.get_actor_location()
            near = [c.key for c in self.cars if actor not in ours and abs(p.y / 100 - c.home) < 20 and p.x > -40000]
            if actor not in ours:
                log(f'other pawn {actor.get_name()} at {p.x / 100:.0f}, {p.y / 100:.0f}, lanes in reach: {near or "none"}')
            if near:
                fail(f'{actor.get_name()} stands in the lane of {near}')
        begin = {c.key: c.at for c in self.cars}
        marks = {c.key: {} for c in self.cars}
        top = dict.fromkeys(marks, 0)
        for frame in range(95 * FPS):
            t = frame / FPS
            for c in self.cars:
                c.a.set_throttle(1)
                v = c.kmh
                top[c.key] = max(top[c.key], v)
                for mark in (30, 50, 100, 200):
                    if v >= mark and mark not in marks[c.key]:
                        marks[c.key][mark] = round(t, 2)
                if c.at[0] - begin[c.key][0] > 400 and 'm400' not in marks[c.key]:
                    marks[c.key]['m400'] = round(t, 1)
            yield
        for c in self.cars:
            m = marks[c.key]
            off = abs(c.at[1] - c.home)
            self.note(c, **{f'0-{k}': m[k] for k in (30, 50, 100, 200) if k in m}, m400=m.get('m400'), top=round(top[c.key], 1), drift=round(off, 2))
            if off > 3:
                fail(f'{c.key}: {off:.1f} m to the side on a straight run')
            c.a.set_throttle(0)

    def stop_from(self, kmh, label, abs_on, x):
        """Way to stand still, all vehicles at once"""
        cars = [c for c in self.cars if kmh.get(c.key)]
        for c in cars:
            c.place(x, c.home)
            aids = unreal.HoamatDriveAids()
            aids.set_editor_property('bABS', abs_on)
            c.a.set_aids(aids)
        yield from frames(1.2)
        for c in cars:
            c.roll(kmh[c.key])
        yield from frames(.4)
        begin, way, turned = {}, {}, {}
        for c in cars:
            c.roll(kmh[c.key])
            begin[c.key] = c.at
        for _ in range(25 * FPS):
            for c in cars:
                c.drive(brake=1)
                if c.key not in way and abs(c.kmh) < .5:
                    way[c.key] = math.dist(begin[c.key][:2], c.at[:2])
                    turned[c.key] = c.a.get_actor_rotation().yaw
            if len(way) == len(cars):
                break
            yield
        for c in cars:
            self.note(c, **{label: round(way.get(c.key, 999), 1)})
            self.note(c, **{f'{label}_yaw': round(turned.get(c.key, 999), 1)})
            if abs(turned.get(c.key, 999)) > 10:
                fail(f'{c.key} {label}: turned by {turned.get(c.key, 999):.0f} degrees while braking')
            c.a.stop_driver_input()
            c.a.set_aids(unreal.HoamatDriveAids())

    def brake(self):
        full = {k: 40 if v['kind'] == 'tractor' else 38 if v['kind'] == 'threewheeler' else 80 if v['kind'] == 'scooter' else 100
                for k, v in self.config.items()}
        half = {k: min(v, 50) for k, v in full.items()}
        yield from self.stop_from(full, 'brake', False, -300)
        yield from self.stop_from(full, 'brakeABS', True, -300)
        for label, weather, x in (('wet50', (1, 0, 0), -300), ('snow50', (0, 1, 0), -300), ('ice50', (0, 0, 1), -300),
                                  ('setts50', (0, 0, 0), -1700), ('gravel50', (0, 0, 0), -2300), ('grass50', (0, 0, 0), -2900)):
            self.ground.set_weather(*weather)
            yield from self.stop_from(half, label, True, x)
        self.ground.set_weather(0, 0, 0)

    def turn(self):
        # turning circle of the outer front wheel at walking pace, full lock through the player's input
        for c in self.cars:
            c.place(-300, c.home)
        yield from frames(1)
        points = {c.key: [] for c in self.cars}
        for frame in range(40 * FPS):
            for c in self.cars:
                c.a.set_steering(1)
                c.a.set_throttle(max(0, min(1, (5 - c.kmh) * .3)))
                if frame > 5 * FPS and frame % 6 == 0:
                    wheel = c.a.get_telemetry().wheels[0].contact
                    points[c.key].append((wheel.x / 100, wheel.y / 100))
            yield
        for c in self.cars:
            p = points[c.key]
            self.note(c, circle=round(max(math.dist(a, b) for a in p[::3] for b in p[::3]), 1))
            c.a.set_steering(0)
            c.a.set_throttle(0)
        # steady bend at the limit, and does it stay on its wheels
        for kmh in (30, 60, 90):
            cars = [c for c in self.cars if min(self.results.get(c.key, {}).get('top', 999), c.spec['drive']['speedLimit'] or 999,
                                             40 if c.spec['kind'] == 'threewheeler' else 999) > kmh * 1.05]
            for c in cars:
                c.place(-300, c.home)
            yield from frames(1)
            for c in cars:
                c.roll(kmh)
            total, lowest = {c.key: [0, 0] for c in cars}, {c.key: 1 for c in cars}
            for frame in range(6 * FPS):
                for c in cars:
                    c.a.set_steering(1)
                    c.a.set_throttle(max(0, min(1, (kmh - c.kmh) / 6)))
                    lowest[c.key] = min(lowest[c.key], c.up)
                    if frame > 2 * FPS:
                        # sideways seen from above, because a scooter leans with the force
                        spin = c.a.get_component_by_class(unreal.BoxComponent).get_physics_angular_velocity_in_degrees().z
                        total[c.key][0] += abs(math.radians(spin)) * c.a.get_velocity().length() / 981
                        total[c.key][1] += 1
                yield
            for c in cars:
                self.note(c, **{f'g{kmh}': round(total[c.key][0] / max(total[c.key][1], 1), 2)})
                if lowest[c.key] < .7:
                    fail(f'{c.key} fell over in a steady bend at {kmh} km/h, up {lowest[c.key]:.2f}')
                c.a.set_steering(0)
                c.a.set_throttle(0)
        # careless: full lock to one side, then to the other at the speed limit of a village
        cars = [c for c in self.cars if c.spec['kind'] in ('threewheeler', 'tractor')]
        for c in cars:
            c.place(-300, c.home)
        yield from frames(1)
        for c in cars:
            c.roll(38)
        lowest = {c.key: 1 for c in cars}
        for frame in range(6 * FPS):
            for c in cars:
                c.drive(throttle=.6, steer=-25 if (frame // round(.9 * FPS)) % 2 else 25)
                lowest[c.key] = min(lowest[c.key], c.up)
            yield
        for c in cars:
            self.note(c, careless='tips over' if lowest[c.key] < .5 else f'up {lowest[c.key]:.2f}')

    def hill(self):
        for percent, (x, slope) in self.hills.items():
            foot = x - 150
            z = -math.tan(math.radians(slope)) * 150
            for c in self.cars:
                c.place(foot, c.home, z + .1)
                location, rotation = c.a.get_actor_location(), unreal.Rotator(0, slope, 0)
                c.a.set_actor_location_and_rotation(unreal.Vector(location.x, location.y, location.z + 40), rotation, False, True)
            yield from frames(3)
            stand = {c.key: c.at for c in self.cars}
            yield from frames(6)
            for c in self.cars:
                slid = math.dist(stand[c.key], c.at)
                if slid > .02:
                    fail(f'{c.key}: slid {slid * 100:.1f} cm in 6 s parked on {percent} %')
                stand[c.key] = c.at
            if percent == 33:
                # a slow creep shows only after a while
                creep = {c.key: [] for c in self.cars}
                for _ in range(6):
                    yield from frames(10)
                    for c in self.cars:
                        creep[c.key].append(round(100 * math.dist(stand[c.key], c.at), 2))
                for c in self.cars:
                    self.note(c, parked60=f'{creep[c.key]} cm, up {c.up:.3f}, down {c.a.is_down()}, asleep {not c.a.get_component_by_class(unreal.BoxComponent).is_any_rigid_body_awake()}')
                    if max(creep[c.key]) > 2:
                        fail(f'{c.key}: slid {max(creep[c.key]):.1f} cm in 60 s parked on {percent} %')
                    stand[c.key] = c.at
            back, speed = {c.key: 0 for c in self.cars}, {}
            for _ in range(8 * FPS):
                for c in self.cars:
                    c.a.set_throttle(1)
                    back[c.key] = max(back[c.key], stand[c.key][0] - c.at[0])
                    speed[c.key] = c.kmh
                yield
            for c in self.cars:
                self.note(c, **{f'hill{percent}': f'{speed[c.key]:.0f} km/h after 8 s, back {back[c.key] * 100:.0f} cm'})
                c.a.set_throttle(0)
            if percent == 25:
                for c in self.cars:
                    c.place(x, c.home)
                    height = c.at[2]        # above level ground
                    c.a.set_actor_location_and_rotation(unreal.Vector(x * 100, c.home * 100, height * 100 + 15), unreal.Rotator(slope, 0, 90), False, True)
                yield from frames(4)
                before = {c.key: c.at for c in self.cars}
                way = {c.key: [] for c in self.cars}
                for _ in range(5):
                    yield from frames(2)
                    for c in self.cars:
                        way[c.key].append(round(100 * math.dist(before[c.key], c.at), 1))
                for c in self.cars:
                    slid = math.dist(before[c.key], c.at)
                    self.note(c, across25=f'{slid * 100:.1f} cm, up {c.up:.2f}, every 2 s {way[c.key]}, asleep {not c.a.get_component_by_class(unreal.BoxComponent).is_any_rigid_body_awake()}')
                    if slid > .02:
                        fail(f'{c.key}: slid {slid * 100:.1f} cm across 25 %')

    def rough(self):
        """Over a kerb of 12 cm, every vehicle at 25 km/h"""
        for i, c in enumerate(self.cars):
            c.place(277, self.yard - 150 + i * 40)
        yield from frames(1)
        for c in self.cars:
            c.roll(25)
        worst = {c.key: 1 for c in self.cars}
        for _ in range(3 * FPS):
            for c in self.cars:
                c.drive(throttle=.3)
                worst[c.key] = min(worst[c.key], c.up)
            yield
        for c in self.cars:
            height = c.at[2]
            self.note(c, kerb=f'x {c.at[0] - 285:.0f} m past, up {worst[c.key]:.2f}')
            if c.at[0] < 290:
                fail(f'{c.key} did not get over the kerb')
            c.drive(brake=1)
        yield from frames(1)

    def kerbs(self):
        """Up and down kerbs of 8 to 30 cm: from a standstill with the wheels against it, at walking speed, at 15 km/h; once more with
        every wheel driven. The key is full throttle; with .6 only the figure counts. The reset key must free a car that sits on a wall."""
        # name: speed at the start, throttle, metres before the edge, starts on top
        runs = {'part0': (0, .6, .05, False), 'full0': (0, 1, .05, False), 'full5': (5, 1, .3, False), 'roll15': (15, .6, 5, False), 'down5': (5, .3, .3, True)}
        for all_wheels in (False, True):
            cars = [c for c in self.cars if not all_wheels or c.a.has_switchable_front_axle()]
            if not cars:
                continue
            for c in cars:
                c.a.set_four_wheel_drive(all_wheels)
            for cm, x in KERBS.items():
                for run, (kmh, throttle, gap, top) in runs.items():
                    edge = x + 3 if top else x - 3
                    for c in cars:
                        front = max(w['position'][0] + w['radius'] for w in c.spec['wheels'].values()) / 100
                        box, centre = c.spec['chassis']['box'], c.spec['chassis']['centre']
                        if centre[2] - box[2] / 2 < cm + 2:     # the bumper gets there before the wheels do
                            front = max(front, (centre[0] + box[0] / 2) / 100)
                        c.place(edge - front - gap, self.yard - 150 + self.cars.index(c) * 40, cm / 100 if top else 0)
                    yield from frames(1)
                    over = {}
                    for c in cars:
                        if kmh:
                            c.roll(kmh)
                    for i in range(14 * FPS):
                        for c in cars:
                            c.drive(throttle=0 if c.key in over else throttle if c.kmh < 12 else .15, brake=1 if c.key in over else 0)
                            if c.key not in over and c.at[0] > x + 6:
                                over[c.key] = i / FPS
                        for c in cars:
                            if run != 'down5' and c.key not in over and i % FPS == 0 and c.at[0] < edge - 3 and i > 2 * FPS:
                                t = c.a.get_telemetry()
                                log(f'{c.key} {cm} {run} {i // FPS} s: {c.at[0] - edge:.2f} m, {c.at[2]:.2f} m high, up {c.up:.2f}, {c.kmh:.1f} km/h, gear {t.get_editor_property("gear")}, {t.get_editor_property("rpm"):.0f} rpm, {c.a.get_wheels_on_ground()} wheels')
                        if len(over) == len(cars):
                            break
                        yield
                    # who does not get up must get away again
                    stuck = {c.key: c.at[0] for c in cars if c.key not in over and not c.a.is_down()}
                    for _ in range(4 * FPS if stuck else 0):
                        for c in cars:
                            if c.key in stuck:
                                c.drive(throttle=1, reverse=True)
                        yield
                    # sitting on its belly with the front down, it may go on forwards as well
                    down = {c.key: c.at[0] for c in cars if top and c.key in stuck and stuck[c.key] - c.at[0] < .5}
                    for _ in range(4 * FPS if down else 0):
                        for c in cars:
                            if c.key in down:
                                c.drive(throttle=1)
                        yield
                    for c in cars:
                        if c.key in stuck and stuck[c.key] - c.at[0] < .5 and not (c.key in down and c.at[0] - down[c.key] > .5):
                            fail(f'{c.key} hangs on a kerb of {cm} cm: {run}, only {stuck[c.key] - c.at[0]:.2f} m back')
                    for c in cars:
                        good = c.key in over and not c.a.is_down()
                        if c.key in stuck and stuck[c.key] < edge - 6:
                            fail(f'{c.key} is thrown back {edge - stuck[c.key]:.0f} m by a kerb of {cm} cm: {run}')
                        self.note(c, **{f'kerb{cm}{"all" if all_wheels else ""}{run}': f'{over[c.key]:.1f} s' if good else 'fell' if c.a.is_down() else f'stopped at {stuck[c.key] - edge:+.2f} m, {stuck[c.key] - c.at[0]:.1f} m back'})
                        two = c.spec['kind'] == 'scooter' or c.key == 'Ape'
                        # a wheel of 20 cm stops at a kerb of 15 cm unless it comes with a run-up
                        must = {'full5': 12 if two else 15, 'roll15': 15, 'down5': 15, 'full0': 0 if two else 12}.get(run, 0)
                        if c.key in ('Fendt', 'Haflinger') and all_wheels and run != 'part0':
                            must = 20
                        if not good and cm <= must:
                            fail(f'{c.key} does not get over a kerb of {cm} cm: {run}{", all wheels" if all_wheels else ""}')
        for c in self.cars:
            c.a.set_four_wheel_drive(False)
            c.place(265, self.yard - 150 + self.cars.index(c) * 40, .5)
        yield from frames(3)
        for c in self.cars:
            before = c.at
            c.a.reset_upright()
            self.note(c, sat=f'{before[2]:.2f} m high on the wall')
        yield from frames(3)
        for c in self.cars:
            x, z = c.at[0], c.at[2]
            half = c.spec['chassis']['box'][0] / 200
            level = z - c.spec['chassis']['centre'][2] / 100
            self.note(c, reset=f'to {x - 265:+.1f} m, {level:+.2f} m high, up {c.up:.2f}')
            if abs(x - 265) < half or abs(level) > .15 or c.up < .97:
                fail(f'{c.key}: the reset key leaves it on the wall')

    def crash(self):
        """Into a wall at 20 and 55 km/h, with pictures"""
        for kmh in (20, 55):
            cars = [c for c in self.cars]
            for i, c in enumerate(cars):
                c.place(339 - c.spec['chassis']['box'][0] / 200 - 6, self.yard - 150 + i * 40, .12)
            yield from frames(1)
            for c in cars:
                c.roll(kmh)
                c.drive()
            yield from frames(2.5)
            for c in cars:
                d = c.a.get_damage()
                states = [str(p).split('.')[-1].split(':')[0] for p in d.parts]
                self.note(c, **{f'crash{kmh}': f'engine {d.engine:.2f}, dents {[round(x.push.length()) for x in d.dents]}, parts {"".join(s[0] for s in states)}, '
                                f'air {[round(a) for a in d.air]}, down {c.a.is_down()}'})
                x, y, z = c.at
                yield from self.shot(f'crash{kmh}_{c.key}', (x, y, .8), (x + 1.2, y - 6.5, 2.2) if c.spec['kind'] != 'scooter' else (x - 1, y - 4, 1.6))
        # fire
        c = self.cars[0]
        c.place(250, self.yard)
        c.a.ignite()
        yield from frames(11)
        x, y, z = c.at
        yield from self.shot('fire', (x, y, 1.2), (x + 5, y - 6, 2.4), 55)
        yield from frames(19)
        yield from self.shot('burnt', (x, y, .8), (x + 4, y - 5, 2.0), 50)
        self.note(c, fire=f'burnt out {c.a.get_damage().burnt_out}')
        if not c.a.get_damage().burnt_out:
            fail('the burning vehicle did not burn out')
        c.a.repair()

    def hitch(self):
        tractor = next((c for c in self.cars if c.spec.get('hitch')), None)
        if not tractor:
            return
        wheel = dict(position=[0, 70, 38], radius=38, width=20, hz=2.4, damping=.4, bump=8, rollbar=.3, brake=1800, handbrake=0, steer=0, tyre='agri')
        spec = dict(name='Test trailer', kind='trailer', chassis=dict(box=[260, 150, 60], centre=[0, 0, 85], mass=1400, centreOfMass=[6, 0, 80], drag=.8, frontal=[150, 80]),
                    wheels=dict(rear=wheel), drawbar=[230, 0, tractor.spec['hitch'][2]], camera=dict(distance=500, height=150, eye=[0, 0, 150]),
                    drive=dict(layout='none', torque=[], maxRpm=1, idleRpm=1, shiftUp=1, shiftDown=1, gears=[], reverse=0, final=1, speedLimit=0))
        data = unreal.new_object(unreal.HoamatVehicleData, name='DA_TestTrailer')
        import_vehicles.write_numbers(data, 'TestTrailer', spec)
        self.keep.append(data)
        tractor.place(-300, tractor.home)
        trailer = self.spawn(data, -310, tractor.home)
        yield from frames(1)
        if not tractor.a.hitch_to(trailer):
            fail('hitch refused')
            return
        yield from frames(1)

        def gap():
            a = tractor.a.get_actor_transform().transform_location(unreal.Vector(*(h - c for h, c in zip(spec_t['hitch'], spec_t['chassis']['centre']))))
            b = trailer.get_actor_transform().transform_location(unreal.Vector(*(h - c for h, c in zip(spec['drawbar'], spec['chassis']['centre']))))
            return (a - b).length()
        spec_t = tractor.spec
        worst, top, first = 0, 0, gap()
        when = 0
        for frame in range(16 * FPS):
            tractor.drive(throttle=1, steer=0 if frame < 9 * FPS else 6)
            if gap() > worst:
                worst, when = gap(), frame / FPS
            top = max(top, tractor.kmh)
            yield
        for _ in range(5 * FPS):
            tractor.drive(brake=1)
            if gap() > worst:
                worst, when = gap(), 'braking'
            yield
        self.note(tractor, trailer=f'top {top:.0f} km/h, coupling gap {worst:.1f} cm (at first {first:.1f}, worst at {when}, at last {gap():.1f}), trailer up {trailer.get_actor_up_vector().z:.2f}')
        if worst > 5 or trailer.get_actor_up_vector().z < .9:
            fail(f'trailer: gap {worst:.1f} cm')
        tractor.a.unhitch()
        trailer.destroy_actor()

    def save(self):
        for c in self.cars:
            c.place(-300, c.home)
        yield from frames(1)
        for c in self.cars:
            at = c.a.get_actor_location()
            c.a.damage(unreal.Vector(at.x + 150, at.y, at.z), unreal.Vector(-1, 0, 0), 35)
            c.a.puncture_tyre(0)
            bytes_ = unreal.HoamatVehicle.to_bytes(c.a.get_save())
            before = c.a.get_damage()
            old = (before.engine, len(before.dents), list(before.air), c.at)
            c.a.repair()
            c.a.place_on_ground(unreal.Vector(5000, c.home * 100, 0), unreal.Rotator(0, 0, 50))
            read = unreal.HoamatVehicle.from_bytes(bytes_)
            read = read[-1] if isinstance(read, tuple) else read
            c.a.apply_save(read)
            now = c.a.get_damage()
            same = abs(now.engine - old[0]) < 1e-4 and len(now.dents) == old[1] and list(now.air) == old[2] and math.dist(c.at, old[3]) < .02
            self.note(c, save=f'{len(bytes_)} bytes, {"same" if same else "DIFFERENT"}')
            if not same:
                fail(f'{c.key}: save block does not bring the state back')
            found = c.a.find_exit(0)
            self.note(c, seats=c.a.get_num_seats(), exit='found' if found else 'none')
        yield from frames(1)

    def cost(self):
        """Driving and parked, with five and with three rays per wheel in turn, because the computer has other work too"""
        command = lambda text: unreal.SystemLibrary.execute_console_command(self.world, text)
        for turn in range(6):
            rays = 5 - 2 * (turn % 2)
            command(f'Hoamat.WheelRays {rays}')
            for c in self.cars:
                c.a.set_throttle(0)
                c.place(-300, c.home)
            yield from frames(1)
            command('Hoamat.VehicleCost')
            for _ in range(5 * FPS):
                for c in self.cars:
                    c.a.set_throttle(1)
                yield
            log(f'cost while driving, {rays} rays:')
            command('Hoamat.VehicleCost')
            for c in self.cars:
                c.a.set_throttle(0)
                c.place(-300, c.home)
            yield from frames(4)
            command('Hoamat.VehicleCost')
            yield from frames(4)
            log(f'cost while parked, {rays} rays:')
            command('Hoamat.VehicleCost')
        command('Hoamat.WheelRays 5')


try:
    test = Test()
except Exception:
    unreal.SystemLibrary.quit_editor()      # or it would wait until the time limit
    raise
