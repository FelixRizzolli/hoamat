"""Drives the Golf into a lamp and a sign of the real map, saves, breaks more and loads. Run with tools/test-break-map.ps1.

Lines starting with HOAMAT are the results. The pictures break_*.png are made of a second lamp, so that they do not
disturb the measured times.
"""
import math
import os
import time

import unreal
import test_vehicles
from test_vehicles import AIM, FPS, Route, Test, frames, ground, log, turn

# that file starts its own test when it is loaded
unreal.unregister_slate_post_tick_callback(test_vehicles.test.handle)

KMH = 50
RUN_UP, BEHIND = 75, 14     # metres before and behind the thing
# ms of a frame while something breaks: never above the first, and not two in a row above the second
WORST, TWICE = 30.0, 17.0


# told in more detail; with HOAMAT_ONLY only these are driven into
LOOK = [name for name in os.environ.get('HOAMAT_ONLY', '').split(',') if name]


class BreakTest(Test):
    failed = 0
    lights = 0      # lamps whose light was looked at

    def check(self, good, text):
        if good:
            log('PASS ' + text)
        else:
            self.failed += 1
            unreal.log_error('HOAMAT FAIL ' + text)

    # what stands on the map

    def things(self):
        """Name and foot in metres of every loaded roadside object, the nearest first."""
        out = []
        for actor in unreal.GameplayStatics.get_all_actors_with_tag(self.world, 'HoamatProps'):
            for many in actor.get_components_by_class(unreal.InstancedStaticMeshComponent):
                name = many.static_mesh.get_name() if many.static_mesh else ''
                if not name.startswith('SM_Prop_') or name.endswith('Glass') or 'Wires' in name:
                    continue
                for i in range(many.get_instance_count()):
                    at = many.get_instance_transform(i, True)
                    if at:
                        p = at.translation
                        out.append((name, p.x / 100, p.y / 100, p.z / 100))
        _, x, y, _, _, _ = self.state()
        return sorted(out, key=lambda t: math.dist(t[1:3], (x, y)))

    def approach(self, thing, others):
        """The way along the road and then straight at the thing, and how bad it is. None if there is no room."""
        _, tx, ty, tz = thing
        i, j = self.roads.nearest(tx, ty)
        best = None
        for step in (1, -1):
            # away from a point behind the thing, then turned round
            count = len(self.roads.roads[i]['points'])
            before = self.roads.follow(i, max(0, min(count - 1, j - 2 * step)), step, RUN_UP + 60)[::-1]
            if len(before) < 3:
                continue
            route = Route(before)
            end = min(range(len(route.p)), key=lambda k: math.dist(route.p[k][:2], (tx, ty)))
            s = route.s[end]
            if s < RUN_UP or math.dist(route.p[end][:2], (tx, ty)) > 9:
                continue
            a, b, c = route.at(s - RUN_UP), route.at(s - RUN_UP / 2), route.at(s - 16)
            far = math.dist(c[:2], (tx, ty))
            u = (tx - c[0]) / far, (ty - c[1]) / far
            bend = abs(turn(math.atan2(b[1] - a[1], b[0] - a[0]), math.atan2(u[1], u[0])))
            slope = abs(c[2] - a[2]) / RUN_UP
            # no car follows a sharp bend at this speed: the most it turns within 8 m, on the way before the last piece
            heads = [math.radians(route.facing(s - RUN_UP + d)) for d in range(0, RUN_UP - 23, 2)]
            sharp = max(abs(turn(p, q)) for p, q in zip(heads, heads[4:]))
            last = [(c[0] + u[0] * d, c[1] + u[1] * d) for d in range(0, 21)]
            near = min([math.dist(p, o[1:3]) for p in last for o in others if .5 < math.dist(o[1:3], (tx, ty)) < 40] or [99])
            if near < 1.8 or bend > .4 or sharp > .16 or slope > .06:
                continue
            way = [route.at(s - RUN_UP + d) for d in range(0, RUN_UP - 15, 3)]
            way += [(tx, ty, tz), (tx + u[0] * BEHIND, ty + u[1] * BEHIND, tz)]
            score = bend + sharp + slope * 4
            if best is None or score < best[0]:
                best = score, way
        return best

    def pick(self, label, names, used, most=60):
        everything = self.things()
        found, tried = [], 0
        for t in everything:
            if t[0].startswith(names) and all(math.dist(t[1:3], u[1:3]) > 40 for u in used):
                tried += 1
                way = self.approach(t, everything)
                if way:
                    found.append((way[0], t, way[1]))
                if tried == most:
                    break
                yield
        if not found:
            self.check(False, f'no {label} with a free way: {tried} tried of {len(everything)} loaded things')
            return None
        _, thing, way = min(found, key=lambda f: f[0])
        log(f'{label}: {thing[0]} at {thing[1]:.1f} {thing[2]:.1f} {thing[3]:.2f}, {len(found)} of {tried} have a free way')
        return thing, way

    # breaking

    def stage(self, thing):
        number = self.breaks.find_thing(ground(thing[1:]), 100)
        return self.breaks.get_stage(number) if number >= 0 else -1

    def lit(self, thing):
        """Whether each light at the head of a lamp is on, and why not: the sky turns it off, or the lamp is broken."""
        out = []
        for actor in unreal.GameplayStatics.get_all_actors_with_tag(self.world, 'HoamatProps'):
            for light in actor.get_components_by_class(unreal.SpotLightComponent):
                p = light.get_world_location()
                if math.dist((p.x / 100, p.y / 100), thing[1:3]) < 1.3:
                    out.append((light.is_visible(), light.get_editor_property('hidden_in_game')))
        return out

    def calm(self, label):
        """Waits until the map around the car is loaded and, for measuring, until the frames are even."""
        if not os.environ.get('HOAMAT_MEASURE'):
            yield from frames(4)
            return
        times, last = [], time.perf_counter()
        for _ in range(FPS * 60):
            yield
            now = time.perf_counter()
            times.append((now - last) * 1000)
            last = now
            if len(times) >= FPS * 3 and max(times[-FPS * 2:]) < TWICE:
                break
        log(f'{label}: even frames after {sum(times) / 1000:.1f} s, the longest of the last two seconds {max(times[-FPS * 2:]):.1f} ms')

    def night(self, on):
        sky = unreal.get_world_subsystem(self.world, unreal.HoamatSkySubsystem)
        for _ in range(24):
            if sky.are_lamps_on() == on:
                break
            sky.skip_hours(1)
            yield from frames(1)
        self.check(sky.are_lamps_on() == on, f'the street lamps are {"on" if on else "off"}')
        yield from frames(3)

    def camera(self, way):
        """Beside the way, on the side of the road, looking at the thing."""
        a, b = way[-3], way[-2]
        along = math.atan2(b[1] - a[1], b[0] - a[0])
        i, j = self.roads.nearest(b[0], b[1])
        p = self.roads.roads[i]['points'][j]
        eye = min(((b[0] + math.cos(along + side) * 10, b[1] + math.sin(along + side) * 10) for side in (1.0, -1.0)),
                  key=lambda e: math.dist(e, (p[0], p[2])))
        self.player.view_from(ground((*eye, b[2] + 1.8)), ground((b[0], b[1], b[2] + 1.9)), 65)

    def hit(self, label, thing, way, picture=False, key='Golf', kmh=KMH):
        route = Route([(p[0], p[2], p[1]) for p in way])
        car = self.car()
        car.set_handbrake(False)
        start = ground(route.p[0]), unreal.Rotator(0, 0, route.facing())
        car.place_on_ground(*start)
        car.set_handbrake(True)
        yield from self.calm(label)
        car.set_handbrake(False)
        car.place_on_ground(*start)
        yield from frames(1)
        # by its number: once it lies, a neighbour may be nearer
        number = self.breaks.find_thing(ground(thing[1:]), 100)
        self.check(number >= 0 and self.breaks.get_stage(number) == 0, f'{label}: is registered and whole: {number}')
        if picture:
            self.camera(way)
            yield from frames(1.5)
            yield from self.shot(f'break_{label}_1_before')
        data = self.config[key]
        wheelbase = (data['wheels']['front']['position'][0] - data['wheels']['rear']['position'][0]) / 100
        broke, before, after, slowest, times, costs, nearest = None, 0, 0, 999, [], [], (99, 0)
        last = time.perf_counter()
        for frame in range(FPS * 25):
            car, x, y, z, speed, _ = self.state()
            v = speed / 3.6
            s, _, _ = route.locate(x, y)
            now = time.perf_counter()
            times.append((now - last) * 1000)
            costs.append(self.breaks.get_counts().milliseconds)
            last = now
            nearest = min(nearest, (math.dist((x, y), thing[1:3]), z - thing[3]))
            if broke is None and self.breaks.get_stage(number) == 2:
                broke = frame
            if broke is None:
                before = speed
            else:
                slowest = min(slowest, speed)
                if frame == broke + 15:
                    after = speed
                if picture and frame in (broke + 8, broke + 40):
                    unreal.SystemLibrary.execute_console_command(
                        self.world, f'HighResShot 1600x900 filename="{self.out}/break_{label}_{2 if frame == broke + 8 else 3}.png"')
            if label in LOOK and frame % 30 == 0:
                log(f'NOTE {label}: {frame / FPS:.1f} s, {s:.1f} m of {route.s[-1]:.1f}, {speed:.1f} km/h, {z - route.at(s)[2]:+.2f} m above the way')
            if s > route.s[-1] - 3 or (broke is not None and frame > broke + FPS * 2) or (frame > FPS * 4 and speed < 1):
                break
            target = route.at(s + max(4, AIM * v))
            alpha = turn(math.radians(car.get_actor_rotation().yaw), math.atan2(target[1] - y, target[0] - x))
            angle = math.degrees(math.atan2(2 * wheelbase * math.sin(alpha), max(math.dist(target[:2], (x, y)), 1)))
            car.set_driver_input(unreal.HoamatDriverInput(steer_angle=angle, throttle=1 if speed < kmh and broke is None else 0, brake=0))
            yield
        car.set_driver_input(unreal.HoamatDriverInput(brake=1))
        car, x, y, z, _, _ = self.state()
        self.check(broke is not None and before > kmh * .9,
                   f'{label}: {key} breaks it at {before:.1f} km/h, {after:.1f} km/h a quarter of a second later; stage {self.breaks.get_stage(number)}, '
                   f'the car is {math.dist((x, y), thing[1:3]):.1f} m away, up vector {car.get_actor_up_vector().z:.2f}, '
                   f'its middle came as near as {nearest[0]:.2f} m, {nearest[1]:+.2f} m above the foot')
        if broke is None:
            self.around(label)
        if broke is not None and not picture:
            self.times(label, times, costs, broke)
        for _ in range(FPS * 6):
            yield
            if abs(self.car().get_speed_kmh()) < 1:
                break
        if picture:
            yield from self.shot(f'break_{label}_4_after')
            self.player.view_vehicle()
        self.car().stop_driver_input()

    def around(self, label):
        """What stands at a car that did not come to the thing."""
        car, x, y, z, speed, _ = self.state()
        ahead = car.get_actor_forward_vector()
        log(f'NOTE {label}: {car.get_name()} stands at {x:.1f} {y:.1f} {z:.2f}, {speed:.1f} km/h, yaw {car.get_actor_rotation().yaw:.0f}, pitch {car.get_actor_rotation().pitch:.1f}')
        kinds = [getattr(unreal.ObjectTypeQuery, f'OBJECT_TYPE_QUERY{i}') for i in range(1, 7)]
        here = car.get_actor_location() + unreal.Vector(0, 0, 20)
        for turned in (0, 180):
            way = ahead if turned == 0 else ahead * -1
            hit = unreal.SystemLibrary.sphere_trace_single_for_objects(self.world, here, here + way * 500, 45, kinds, False, [car], unreal.DrawDebugTrace.NONE, True)
            if hit:
                h = hit.to_dict()
                part = h.get('hit_component') or h.get('component')
                mesh = getattr(part, 'static_mesh', None)
                log(f'NOTE {label}: {"before" if turned == 0 else "behind"} it {part.get_name() if part else None} of {part.get_owner().get_name() if part else None}, '
                    f'mesh {mesh.get_name() if mesh else None}, instance {h.get("hit_item")}, {h.get("distance", 0) / 100:.2f} m')
        traffic = unreal.get_world_subsystem(self.world, unreal.HoamatTrafficSubsystem)
        for v in traffic.get_vehicles(car.get_actor_location(), 2000) if traffic else []:
            p = v.transform.translation
            log(f'NOTE {label}: {v.kind} {v.model} of the traffic {math.dist((p.x / 100, p.y / 100), (x, y)):.1f} m away at {p.x / 100:.1f} {p.y / 100:.1f} {p.z / 100:.2f}, {v.speed * .036:.1f} km/h, driver {v.has_driver}')

    def times(self, label, times, costs, broke):
        quiet = sorted(times[10:broke - 3])
        usual, near = quiet[len(quiet) // 2], times[broke - 2:broke + 12]
        step = max(near) - usual
        log(f'{label} time: frame usually {usual:.1f} ms, worst before {quiet[-1]:.1f}, worst in the second after {max(times[broke:broke + FPS]):.1f}; destruction at most '
            f'{max(costs[broke - 2:broke + 12]):.2f}; from two frames before: ' + ' '.join(f'{t:.1f}/{c:.2f}' for t, c in zip(near, costs[broke - 2:])))
        twice = max(min(a, b) for a, b in zip(near, near[1:]))
        # the times mean nothing while other programs run
        self.check(not os.environ.get('HOAMAT_MEASURE') or (max(near) < WORST and twice < TWICE), f'{label}: no frame over {WORST:.0f} ms and no two over {TWICE:.0f} while it breaks: '
                   f'worst {max(near):.1f}, two {twice:.1f}, {step:+.1f} to the usual one')

    def still(self, label, thing):
        """The same without a crash: the car stands beside it."""
        yield from self.visit(thing)
        times, costs, last = [], [], time.perf_counter()
        for frame in range(FPS * 4):
            now = time.perf_counter()
            times.append((now - last) * 1000)
            costs.append(self.breaks.get_counts().milliseconds)
            last = now
            if frame == FPS * 2:
                self.breaks.hit_at(ground((*thing[1:3], thing[3] + .5)), unreal.Vector(1, 0, 0), 900, 900, self.car())
            yield
        self.check(self.stage(thing) == 2, f'{label}: broken by a blow: {self.stage(thing)}')
        self.times(label, times, costs, FPS * 2)

    def search(self, name, classes):
        """The nearest one that is loaded, else along the roads of these classes."""
        _, x, y, _, _, _ = self.state()
        middle = lambda r: r['points'][len(r['points']) // 2]
        roads = sorted((r for r in self.roads.roads if r['cls'] in classes and len(r['points']) > 150),
                       key=lambda r: math.dist((middle(r)[0], middle(r)[2]), (x, y)))
        for r in [None] + roads[:16]:
            if r:
                p = middle(r)
                yield from self.visit((None, p[0], p[2], p[1]))
            near = [t for t in self.things() if t[0].startswith(name)]
            for t in near:
                # a rail in the middle of a row, not at its end
                row = sum(math.dist(t[1:3], o[1:3]) < 2.3 for o in near) == 3 if 'Rail' in name else self.wire(t, near)
                # some rails of the map lie below the road
                i, j = self.roads.nearest(t[1], t[2])
                if row and self.stage(t) == 0 and abs(t[3] - self.roads.roads[i]['points'][j][1]) < .5:
                    return t
        self.check(False, f'no {name} found')
        return None

    def wire(self, pole, poles):
        """The number of a wire from this pole to the next one, 0 for none."""
        for o in poles:
            if 15 < math.dist(pole[1:3], o[1:3]) < 52:
                number = self.breaks.find_thing(ground([(a + b) / 2 for a, b in zip(pole[1:3], o[1:3])] + [(pole[3] + o[3]) / 2 + 7.4]), 100)
                if number >= 0:
                    return number
        return 0

    def show(self, label, name, classes):
        """Breaks one with a strong blow from the road, with pictures."""
        thing = yield from self.search(name, classes)
        if not thing:
            return
        yield from self.visit(thing)
        _, x, y, z = thing
        i, j = self.roads.nearest(x, y)
        p = self.roads.roads[i]['points'][j]
        away = math.dist((p[0], p[2]), (x, y)) or 1
        u = (x - p[0]) / away, (y - p[2]) / away
        back, aside = (12, 9) if label == 'pole' else (4, 4)
        eye = x - u[0] * back - u[1] * aside, y - u[1] * back + u[0] * aside, z + 1.8
        # the car must not stand in the picture
        points = self.roads.roads[i]['points']
        far = max((points[max(0, j - 12)], points[min(len(points) - 1, j + 12)]), key=lambda q: math.dist((q[0], q[2]), eye[:2]))
        self.car().place_on_ground(ground((far[0], far[2], far[1])), unreal.Rotator(0, 0, 0))
        self.player.view_from(ground(eye), ground((x, y, z + (3 if label == 'pole' else .6))), 75)
        yield from frames(2)
        yield from self.shot(f'break_{label}_1_before')
        number = self.breaks.find_thing(ground(thing[1:]), 100)
        wire = self.wire(thing, [t for t in self.things() if t[0].startswith(name)]) if label == 'pole' else 0
        whole = self.breaks.get_stage(wire)
        self.breaks.hit_at(ground((x, y, z + .6)), unreal.Vector(u[0], u[1], 0), 900, 900, self.car())
        yield from frames(.5)
        yield from self.shot(f'break_{label}_2')
        yield from frames(4)
        yield from self.shot(f'break_{label}_3_after')
        self.player.view_vehicle()
        self.check(self.breaks.get_stage(number) == 2, f'{label}: {name} at {x:.1f} {y:.1f} is broken by a blow: {self.breaks.get_stage(number)}')
        if label == 'pole':
            self.check(whole == 0 and self.breaks.get_stage(wire) == 2, f'{label}: its wire tears: stage {whole} before, {self.breaks.get_stage(wire)} after')

    def visit(self, thing):
        """The map is only loaded around the car."""
        i, j = self.roads.nearest(thing[1], thing[2])
        p = self.roads.roads[i]['points'][j]
        _, x, y, _, _, _ = self.state()
        self.car().set_handbrake(True)
        if math.dist((x, y), thing[1:3]) > 60:
            self.car().place_on_ground(ground((p[0], p[2], p[1])), unreal.Rotator(0, 0, 0))
            yield from frames(6)

    def compare(self, label, things, expected, night=False):
        for t, stage in zip(things, expected):
            yield from self.visit(t)
            self.check(self.stage(t) == stage, f'{label}: {t[0]} has stage {self.stage(t)}, expected {stage}')
            if 'Lamp' in t[0]:
                lights = self.lit(t)
                if lights:
                    self.lights += 1
                    self.check(all((lit and not broken) == (night and stage < 2) and broken == (stage == 2) for lit, broken in lights),
                               f'{label}: lights of the lamp at stage {stage}, (turned on by the sky, off as broken): {lights}')
                else:
                    log(f'NOTE {label}: no light is loaded for the lamp at {t[1]:.1f} {t[2]:.1f}')

    def run(self):
        yield from frames(2)
        unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).editor_request_begin_play()
        editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
        for _ in range(FPS * 120):
            self.world = editor.get_game_world()
            if self.world and unreal.GameplayStatics.get_player_pawn(self.world, 0):
                break
            yield
        self.player = unreal.GameplayStatics.get_player_controller(self.world, 0)
        unreal.SystemLibrary.execute_console_command(self.world, 'DisableAllScreenMessages')
        self.use(list(self.config).index('Golf'))
        yield from frames(.2)
        car, x, y, z, _, _ = self.state()
        log(f'spawned {car.get_name()} at {x:.1f} {y:.1f} {z:.2f}')
        yield from frames(12)     # shaders and textures
        self.breaks = unreal.get_world_subsystem(self.world, unreal.HoamatDestructionSubsystem)
        save = unreal.get_game_instance_subsystem(unreal.GameplayStatics.get_game_instance(self.world), unreal.HoamatSaveSubsystem)
        self.check(self.breaks.get_counts().things > 0, f'{self.breaks.get_counts().things} things of the map can break')

        traffic = unreal.get_world_subsystem(self.world, unreal.HoamatTrafficSubsystem)
        log(f'the traffic {"runs" if traffic and traffic.is_running() else "is left out"}')
        used, ways = [], {}
        for label, names in (('lamp', 'SM_Prop_Lamp'), ('sign', 'SM_Prop_Sign'),
                             ('lamp_2', 'SM_Prop_Lamp'), ('delineator', 'SM_Prop_Delineator'),
                             ('lamp_3', 'SM_Prop_Lamp'), ('lamp_4', 'SM_Prop_Lamp'), ('lamp_5', 'SM_Prop_Lamp')):
            found = yield from self.pick(label, names, used)
            if not found:
                log('done, not enough things found')
                return
            used.append(found[0])
            ways[label] = found
        if LOOK:
            for label in LOOK:
                yield from self.hit(label, *ways[label], picture=True)
            log(f'done, {self.failed} checks failed')
            return
        if os.environ.get('HOAMAT_MEASURE'):
            # nothing but the times: everybody else waits meanwhile
            for label in ('lamp', 'sign', 'lamp_3'):
                yield from self.hit(label, *ways[label])
            yield from self.still('lamp_4', ways['lamp_4'][0])
            yield from self.visit(ways['lamp_5'][0])
            self.use(list(self.config).index('Fendt'))
            yield from frames(3)
            yield from self.hit('lamp_5', *ways['lamp_5'], key='Fendt', kmh=35)
            log(f'done, {self.failed} checks failed')
            return
        for label in ('lamp', 'sign'):
            yield from self.hit(label, *ways[label])
        yield from self.compare('before saving', used, [2, 2, 0, 0, 0, 0, 0])

        yield from frames(4)
        self.check(save.can_save(), 'saving is possible')
        slot = save.save_new('Break test')
        yield from frames(1)
        save.flush()
        yield from frames(1)
        self.check(bool(slot) and save.find_slot(slot) is not None, f'the game is saved: {slot}')
        yield from self.hit('lamp_2', *ways['lamp_2'], picture=True)
        yield from self.hit('delineator', *ways['delineator'], picture=True)
        yield from self.hit('lamp_3', *ways['lamp_3'])
        yield from self.still('lamp_4', ways['lamp_4'][0])
        yield from self.visit(ways['lamp_5'][0])
        self.use(list(self.config).index('Fendt'))
        yield from frames(3)
        yield from self.hit('lamp_5', *ways['lamp_5'], key='Fendt', kmh=35)
        self.use(list(self.config).index('Golf'))
        yield from frames(3)
        yield from self.compare('after more', used, [2, 2, 2, 2, 2, 2, 2])
        yield from self.night(True)
        yield from self.compare('at night', used, [2, 2, 2, 2, 2, 2, 2], True)
        self.camera(ways['lamp_5'][1])
        yield from frames(2)
        yield from self.shot('break_night')
        self.player.view_vehicle()

        save.load_slot(slot)
        for _ in range(FPS * 60):
            yield
            if not save.is_loading():
                break
        yield from frames(2)
        yield from self.night(False)
        yield from self.compare('after loading', used, [2, 2, 0, 0, 0, 0, 0])
        yield from self.night(True)
        yield from self.compare('at night after loading', used, [2, 2, 0, 0, 0, 0, 0], True)
        yield from self.night(False)
        self.check(self.lights >= 15, f'the light of a lamp was looked at {self.lights} times')

        # far away, so that the cells of the map are taken out, and back again
        lamp, way = ways['lamp']
        roads = [r for r in self.roads.roads if r['cls'] in ('primary', 'secondary', 'tertiary') and not r['bridge']]
        far = max((r['points'][len(r['points']) // 2] for r in roads), key=lambda p: math.dist((p[0], p[2]), lamp[1:3]))
        self.car().set_handbrake(True)
        self.car().set_actor_location(ground((far[0], far[2], far[1] + 1.5)), False, True)
        yield from frames(12)
        self.check(self.stage(lamp) == -1, f'far away the lamp is not registered: {self.stage(lamp)}, {self.breaks.get_counts().things} things here')
        self.car().set_actor_location(ground((way[0][0], way[0][1], way[0][2] + 1.5)), False, True)
        yield from frames(12)
        yield from self.compare('back again', used[:2], [2, 2])
        yield from self.show('rail', 'SM_Prop_RailBeam', ('primary', 'secondary', 'tertiary'))
        yield from self.show('pole', 'SM_Prop_Pole', ('unclassified',))
        save.delete_slot(slot)
        yield from frames(1)
        log(f'done, {self.failed} checks failed')


test = BreakTest()
