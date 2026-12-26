"""Drive every vehicle in Play in Editor and log what happens. Run with tools/test-vehicles.ps1.

Each vehicle starts on the road at the PlayerStart and on a steep part of the Dolomites road, then
does a top speed run on the longest straight. A simple driver follows the road centre line. After
that the keys are pressed as a player would. Lines starting with HOAMAT are the results.
"""
import bisect
import json
import math
import os
import time

import unreal

FPS = 60
SHOT = '1600x900'
# the test driver: sideways and braking acceleration in m/s2, how far ahead it aims in s
CORNERING, BRAKING, AIM = 2.5, 4.0, .5
# a standing tyre may be this far above or below the road as it is drawn, in cm
TYRE_TOLERANCE = 2.0
# steep part of the Dolomites road: a point near its lower end and one higher up
STEEP = ((-3476.7, 17965.3), (-3391.4, 17841.9))


def log(text):
    unreal.log('HOAMAT ' + text)


def heading(a, b):
    return math.atan2(b[2] - a[2], b[0] - a[0])


def turn(a, b):
    return (b - a + math.pi) % (2 * math.pi) - math.pi


class Roads:
    """Centre lines from roads.json: metres, x east, y up, z south."""

    def __init__(self, path):
        self.roads = json.load(open(path, encoding='utf-8'))
        self.ends = {}
        for i, r in enumerate(self.roads):
            if r['cls'] not in ('rail', 'river'):
                for end in (0, -1):
                    p = r['points'][end]
                    self.ends.setdefault((round(p[0] / 2), round(p[2] / 2)), []).append((i, end))

    def nearest(self, x, z):
        return min(((math.hypot(p[0] - x, p[2] - z), i, j) for i, r in enumerate(self.roads)
                    if r['cls'] not in ('rail', 'river') for j, p in enumerate(r['points'])))[1:]

    def follow(self, i, j, step, length=3000):
        """Points from point j of road i onwards, going straight on at joints."""
        r = self.roads[i]['points']
        route = list(r[j:] if step > 0 else r[j::-1])
        used, total = {i}, 0
        while total < length:
            end = route[-1]
            best = None
            for dx in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    for k, e in self.ends.get((round(end[0] / 2) + dx, round(end[2] / 2) + dz), []):
                        p = self.roads[k]['points'] if e == 0 else self.roads[k]['points'][::-1]
                        if k in used or math.hypot(p[0][0] - end[0], p[0][2] - end[2]) > 3 or len(route) < 2:
                            continue
                        bend = abs(turn(heading(route[-2], end), heading(p[0], p[1])))
                        if bend < .7 and (best is None or bend < best[0]):
                            best = bend, k, p
            if not best:
                break
            used.add(best[1])
            route += best[2][1:]
            total = sum(math.dist((a[0], a[2]), (b[0], b[2])) for a, b in zip(route, route[1:]))
        return route

    def straight(self):
        """The longest straight and flat stretch of a main road, away from bridges."""
        cell = lambda x, z: (int(x // 15), int(z // 15))
        bridges = {cell(p[0], p[2]) for r in self.roads if r['bridge'] for p in r['points']}
        clear = lambda p: not any((cell(p[0], p[2])[0] + dx, cell(p[0], p[2])[1] + dz) in bridges
                                  for dx in (-1, 0, 1) for dz in (-1, 0, 1))
        best = (0, None)
        for i, r in enumerate(self.roads):
            if r['cls'] not in ('motorway', 'trunk', 'primary'):
                continue
            for step, j in ((1, 0), (-1, len(r['points']) - 1)):
                route = self.follow(i, j, step, 4000)
                a = 0
                for b in range(2, len(route)):
                    if not clear(route[b]):
                        a = b + 1
                        continue
                    if b - a < 2:
                        continue
                    while b - a > 1 and abs(turn(heading(route[a], route[a + 1]), heading(route[b - 1], route[b]))) > .09:
                        a += 1
                    length = math.hypot(route[b][0] - route[a][0], route[b][2] - route[a][2])
                    if length > best[0] and abs(route[b][1] - route[a][1]) < .02 * length:
                        best = length, route[a:b + 1], r['name'] or r['cls']
        return best


class Route:
    def __init__(self, points):
        self.p = [(x, z, y) for x, y, z in points]      # metres, as Unreal: x, y, height
        self.s = [0]
        for a, b in zip(self.p, self.p[1:]):
            self.s.append(self.s[-1] + math.dist(a[:2], b[:2]))
        self.i = 0

    def at(self, s):
        s = max(0, min(s, self.s[-1]))
        i = max(0, min(bisect.bisect_left(self.s, s) - 1, len(self.s) - 2))
        t = (s - self.s[i]) / max(self.s[i + 1] - self.s[i], 1e-6)
        return tuple(a + (b - a) * t for a, b in zip(self.p[i], self.p[i + 1]))

    def locate(self, x, y):
        """Distance along the route and distance from it, searching forward from the last point."""
        best = None
        for i in range(max(0, self.i - 2), min(len(self.p) - 1, self.i + 25)):
            (ax, ay, az), (bx, by, bz) = self.p[i], self.p[i + 1]
            dx, dy = bx - ax, by - ay
            t = max(0, min(1, ((x - ax) * dx + (y - ay) * dy) / max(dx * dx + dy * dy, 1e-6)))
            d = math.hypot(x - ax - dx * t, y - ay - dy * t)
            if best is None or d < best[0]:
                best = d, i, self.s[i] + (self.s[i + 1] - self.s[i]) * t, az + (bz - az) * t
        self.i = best[1]
        return best[2], best[0], best[3]

    def facing(self, s=0):
        a, b = self.at(s), self.at(s + 8)
        return math.degrees(math.atan2(b[1] - a[1], b[0] - a[0]))


def ground(p):
    return unreal.Vector(p[0] * 100, p[1] * 100, p[2] * 100)


def under(world, at, up, down, ignore):
    """Height in metres of what lies below a place, or None"""
    hit = unreal.SystemLibrary.line_trace_single(world, ground((at[0], at[1], at[2] + up)), ground((at[0], at[1], at[2] - down)),
        unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, ignore, unreal.DrawDebugTrace.NONE, True)
    return hit.to_tuple()[4].z / 100 if hit and hit.to_tuple()[0] else None


def frames(seconds):
    for _ in range(int(seconds * FPS)):
        yield


class Test:
    def __init__(self):
        self.out = os.environ['HOAMAT_OUT']
        self.roads = Roads(os.environ['HOAMAT_ROADS'])
        self.config = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'vehicles.json')))
        only = [k for k in os.environ.get('HOAMAT_ONLY', 'all').split(',') if k]
        self.only = list(self.config) if only == ['all'] else only
        unknown = [k for k in self.only if k not in self.config]
        if unknown:
            raise RuntimeError(f'no such vehicle: {unknown}')
        self.steps = self.run()
        self.handle = unreal.register_slate_post_tick_callback(self.tick)

    def tick(self, _):
        try:
            next(self.steps)
        except StopIteration:
            self.quit()
        except Exception as error:
            import traceback
            unreal.log_error(f'HOAMAT failed: {error} {traceback.format_exc()}')
            self.quit()

    def quit(self):
        unreal.unregister_slate_post_tick_callback(self.handle)
        unreal.SystemLibrary.quit_editor()

    # helpers that need the running game
    def car(self):
        return unreal.GameplayStatics.get_player_pawn(self.world, 0)

    def use(self, index):
        unreal.GameplayStatics.get_game_mode(self.world).use_vehicle(self.player, index)

    def shot(self, name):
        # a picture has its own size, so smoothing over several frames starts anew: too early, edges and mirrored lines are jagged
        unreal.SystemLibrary.execute_console_command(self.world, 'r.HighResScreenshotDelay 48')
        unreal.SystemLibrary.execute_console_command(self.world, f'HighResShot {SHOT} filename="{self.out}/{name}.png"')
        yield from frames(1.2)

    def view(self, angle, distance, height, fov=45):
        car = self.car()
        at = car.get_actor_location()
        a = math.radians(car.get_actor_rotation().yaw + angle)
        base = at.z - car.get_editor_property('data').get_editor_property('box_centre').z
        eye = unreal.Vector(at.x + math.cos(a) * distance, at.y + math.sin(a) * distance, base + height)
        self.player.view_from(eye, unreal.Vector(at.x, at.y, base + 80), fov)

    def state(self):
        car = self.car()
        p = car.get_actor_location()
        return car, p.x / 100, p.y / 100, p.z / 100, car.get_speed_kmh(), car.get_wheels_on_ground()

    def make_probe(self):
        """A camera that reads the depth of what is drawn. Placed in the editor, never saved."""
        actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
        probe = actors.spawn_actor_from_class(unreal.SceneCapture2D, unreal.Vector(0, 0, 100000))
        probe.set_actor_label('TyreProbe')
        probe.set_editor_property('is_spatially_loaded', False)
        probe.tags = ['TyreProbe']

    def drawn_height(self, x, y, z):
        """Height of the visible surface under a point, the car itself left out."""
        probe = unreal.GameplayStatics.get_all_actors_with_tag(self.world, 'TyreProbe')[0]
        eye = probe.capture_component2d
        target = unreal.RenderingLibrary.create_render_target2d(
            self.world, 4, 4, unreal.TextureRenderTargetFormat.RTF_RGBA32F)
        probe.set_actor_location_and_rotation(unreal.Vector(x, y, z), unreal.Rotator(0, -90, 0), False, True)
        for name, value in dict(projection_type=unreal.CameraProjectionMode.ORTHOGRAPHIC, ortho_width=4.0,
                                capture_source=unreal.SceneCaptureSource.SCS_SCENE_DEPTH,
                                texture_target=target, capture_every_frame=False,
                                capture_on_movement=False).items():
            eye.set_editor_property(name, value)
        eye.clear_hidden_components()
        eye.hide_actor_components(self.car())
        eye.capture_scene()
        return z - unreal.RenderingLibrary.read_render_target_raw_pixel(self.world, target, 2, 2, False).r

    def wheel_list(self, key):
        """Component, part name, axle and side (-1 left, 1 right, 0 middle) of every wheel."""
        components = ['WheelFL', 'WheelFR', 'WheelRL', 'WheelRR']
        found = []
        for name, spec in sorted(self.config[key]['wheels'].items(), key=lambda item: -item[1]['position'][0]):
            for side in ((0,) if spec.get('single') else (-1, 1)):
                found.append((components[len(found)], name, side))
        return found

    def tyres(self, key):
        """Compare the bottom of every drawn tyre with the collision and with the drawn road."""
        car = self.car()
        worst = 0
        meshes = {c.get_name(): c for c in car.get_components_by_class(unreal.StaticMeshComponent)}
        for name, _, _ in self.wheel_list(key):
            wheel = meshes[name]
            box = wheel.static_mesh.get_bounding_box()
            at = unreal.SystemLibrary.get_component_bounds(wheel)[0]
            bottom = at.z - (box.max.z - box.min.z) / 2
            hit = unreal.SystemLibrary.line_trace_single(
                self.world, at, unreal.Vector(at.x, at.y, at.z - 500), unreal.TraceTypeQuery.TRACE_TYPE_QUERY1,
                True, [car], unreal.DrawDebugTrace.NONE, True)
            collision = hit.to_tuple()[5].z
            drawn = self.drawn_height(at.x, at.y, at.z + 50)
            log(f'{key} {name}: tyre above collision {bottom - collision:+.1f} cm, above drawn road '
                f'{bottom - drawn:+.1f} cm, drawn road above collision {drawn - collision:+.1f} cm')
            worst = max(worst, abs(bottom - drawn))
        if worst > TYRE_TOLERANCE:
            unreal.log_error(f'HOAMAT FAIL {key}: a standing tyre is {worst:.1f} cm off the visible road')

    def wheels(self, key):
        """Every wheel mesh sits on its hub, and the front ones steer around it."""
        car = self.car()
        data = car.get_editor_property('data')
        meshes = {c.get_name(): c for c in car.get_components_by_class(unreal.StaticMeshComponent)}

        def place(name):
            """Centre of the drawn wheel seen from the car, and the direction its axle points."""
            wheel, at = meshes[name], car.get_actor_transform()
            centre = unreal.MathLibrary.inverse_transform_location(
                at, unreal.SystemLibrary.get_component_bounds(wheel)[0])
            return centre, wheel.get_editor_property('relative_rotation').yaw

        for steer in (0, 1, -1):
            car.set_steering(steer)
            yield from frames(1.5)
            for name, axle, side in self.wheel_list(key):
                spec = self.config[key]['wheels'][axle]
                hub = unreal.Vector(*spec['position'])
                box = data.get_editor_property('box_centre')
                centre, yaw = place(name)
                off = math.hypot(centre.x - (hub.x - box.x), centre.y - (side * hub.y - box.y))
                turns = axle == 'front' and steer
                if spec.get('single') and steer:
                    continue        # turns around its fork, see the picture
                own = spec['steer'] if axle != 'front' else 0
                log(f'{key} {name} steer {steer:+}: {off:.1f} cm off its hub, turned {yaw:+.0f} degrees')
                if off > 1 or (turns and yaw * steer < 15) or (not turns and abs(yaw) > 1 + abs(own)):
                    unreal.log_error(f'HOAMAT FAIL {key} {name}: wrong pivot, side or steering')
        car.set_steering(0)
        yield from frames(1)

    def run(self):
        yield from frames(2)
        self.make_probe()
        levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
        levels.editor_request_begin_play()
        editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
        for _ in range(FPS * 120):
            self.world = editor.get_game_world()
            if self.world and unreal.GameplayStatics.get_player_pawn(self.world, 0):
                break
            yield
        self.player = unreal.GameplayStatics.get_player_controller(self.world, 0)
        unreal.SystemLibrary.execute_console_command(self.world, 'DisableAllScreenMessages')
        car, x, y, z, _, wheels = self.state()
        start_yaw = car.get_actor_rotation().yaw
        start = self.roads.nearest(x, y)
        log(f'spawned {type(car).__name__} at {x:.1f} {y:.1f} {z:.2f} yaw {start_yaw:.0f}, road '
            f'"{self.roads.roads[start[0]]["name"]}"')
        yield from frames(12)     # shaders and textures

        if os.environ.get('HOAMAT_RUNS') == 'views':
            yield from self.views()
            log('done')
            return
        if (os.environ.get('HOAMAT_RUNS') or '').startswith('routes'):
            yield from self.routes(os.environ['HOAMAT_RUNS'].split(':')[1:])
            log('done')
            return

        i, j = start
        step = max((1, -1), key=lambda s: math.cos(turn(math.radians(start_yaw), heading(
            self.roads.roads[i]['points'][j], self.roads.roads[i]['points'][max(0, min(j + s, len(self.roads.roads[i]['points']) - 1))]))))
        village = self.roads.follow(i, j, step)
        a, b = self.roads.nearest(*STEEP[0]), self.roads.nearest(*STEEP[1])
        steep = self.roads.follow(a[0], a[1], 1 if b[1] > a[1] else -1)
        length, flat, flat_name = self.roads.straight()
        log(f'top speed straight: {length:.0f} m of "{flat_name}"')

        parts = 'core', 'stand', 'village', 'steep', 'straight', 'keys'
        runs = ['stand'] if os.environ.get('HOAMAT_LOOK') else (os.environ.get('HOAMAT_RUNS') or ','.join(parts[1:])).split(',')
        unknown = [r for r in runs if r not in parts]
        if unknown:
            raise RuntimeError(f'no such part: {unknown}')
        for index, key in enumerate(self.config):
            if key not in self.only:
                continue
            # every part gets a new vehicle, so that an accident does not spoil the next one
            for part in runs:
                if part == 'keys':
                    continue
                clock = time.time()
                self.use(index)
                yield from frames(.2)
                if part in ('core', 'stand'):
                    yield from self.rest(key, village, pictures=part == 'stand')
                if part in ('core', 'village'):
                    yield from self.drive(key, 'village', village, 15 if part == 'core' else 25, 50, shots=part == 'village')
                if part == 'steep':
                    yield from self.drive(key, 'steep', steep, 30, 80, shots=True)
                if part == 'straight':
                    yield from self.drive(key, 'straight', flat, 90, 999)
                log(f'{key} {part} took {time.time() - clock:.0f} s')
        if 'keys' in runs:
            yield from self.keys(village)
        log('done')

    def rest(self, key, points, pictures=True):
        route = Route(points)
        car = self.car()
        car.place_on_ground(ground(route.p[0]), unreal.Rotator(0, 0, route.facing()))
        start = car.get_actor_location()
        yield from frames(3)
        car, x, y, z, speed, wheels = self.state()
        _, off, road = route.locate(x, y)
        centre = car.get_editor_property('data').get_editor_property('box_centre').z / 100
        moved = math.dist((start.x, start.y), (x * 100, y * 100)) / 100
        hit = unreal.SystemLibrary.line_trace_single(
            self.world, unreal.Vector(x * 100, y * 100, z * 100), unreal.Vector(x * 100, y * 100, z * 100 - 1000),
            unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, [car], unreal.DrawDebugTrace.NONE, True)
        traced = hit.to_tuple()[5].z / 100
        log(f'{key} rest: chassis {z - centre - traced:+.2f} m above the surface under it, wheels {wheels}/{len(self.wheel_list(key))}, height above road {z - centre - road:+.2f} m, {off:.1f} m from the '
            f'centre line, moved {moved:.2f} m, speed {speed:.1f} km/h')
        self.tyres(key)
        for name, angle, distance, height, fov in (('low', 90, 600, 30, 45), ('front', 35, 700, 190, 40), ('side', 90, 700, 120, 40),
                                                   ('rear', 215, 700, 210, 40)) if pictures else ():
            self.view(angle, distance, height, fov)
            yield from frames(1.5)
            yield from self.shot(f'{key}_{name}')
        self.player.view_vehicle()
        self.draw(False)
        yield from self.wheels(key)
        self.draw(True)

    def check_roads(self, route, label):
        """roads.json is not in git. An old one does not fit the map, and every number would be wrong."""
        places = [route.at(s) for s in range(0, int(min(route.s[-1], 100)), 4)]
        heights = [under(self.world, p, 3, 3, [self.car()]) for p in places]
        good = sum(h is not None and abs(h - p[2]) < .3 for h, p in zip(heights, places))
        if good < .8 * len(places):
            raise RuntimeError(f'roads.json does not belong to this map: only {good} of {len(places)} places of the road "{label}" '
                'are where it says. Copy or build the one of this commit (pipeline/build_area.py).')

    def note_hit(self, key, label, before, now):
        """Says what is near when the vehicle loses more speed within a frame than brakes can take."""
        if (before - now) / 3.6 * FPS > 25:
            at = self.car().get_actor_location()
            kinds = [getattr(unreal.ObjectTypeQuery, f'OBJECT_TYPE_QUERY{i}') for i in range(1, 7)]
            near = unreal.SystemLibrary.sphere_overlap_actors(self.world, at, 500, kinds, None, [self.car()]) or []
            log(f'{key} {label} hit something at {at.x / 100:.1f} {at.y / 100:.1f}, {before:.0f} -> {now:.0f} km/h, near: '
                + ', '.join(sorted({a.get_name() for a in near}))[:400])

    def drive(self, key, label, points, seconds, limit, shots=False):
        """Full throttle along the route, braking only for corners and the speed limit."""
        route = Route(points)
        car = self.car()
        car.place_on_ground(ground(route.p[0]), unreal.Rotator(0, 0, route.facing()))
        yield from frames(2)
        self.check_roads(route, label)
        data = self.config[key]
        wheelbase = (data['wheels']['front']['position'][0] - data['wheels']['rear']['position'][0]) / 100
        car, x, y, z, speed, wheels = self.state()
        centre = data['chassis']['centre'][2] / 100
        begin = (x, y, z)
        self.draw(False)
        best, best_at, last = 0, 0, 0
        to30 = to50 = to100 = None
        top, frame, airborne, lowest, highest, worst_off, worst_up, climb, shot_done = 0, 0, 0, 9, -9, 0, 1, 0, False
        while frame < seconds * FPS:
            car, x, y, z, speed, wheels = self.state()
            self.note_hit(key, label, last, speed)
            last = speed
            v = speed / 3.6
            s, off, road = route.locate(x, y)
            if s > route.s[-1] - max(15, v * v / 12):
                break
            if speed > best + .5:
                best, best_at = speed, frame
            if label == 'straight' and frame - best_at > FPS * 15:
                break       # it does not get any faster
            target = route.at(s + max(4, AIM * v))
            yaw = math.radians(car.get_actor_rotation().yaw)
            alpha = turn(yaw, math.atan2(target[1] - y, target[0] - x))
            angle = math.degrees(math.atan2(2 * wheelbase * math.sin(alpha), max(math.dist(target[:2], (x, y)), 1)))
            # slowest speed that the corners ahead allow
            allowed = limit / 3.6
            corners = 0 if label == 'straight' else int(v * v / (2 * BRAKING)) + 30
            for ahead in range(2, corners, 2):
                a, b, c = route.at(s + ahead - 5), route.at(s + ahead), route.at(s + ahead + 5)
                bend = abs(turn(math.atan2(b[1] - a[1], b[0] - a[0]), math.atan2(c[1] - b[1], c[0] - b[0]))) / 5
                if bend > .004:
                    allowed = min(allowed, math.sqrt(CORNERING / bend + 2 * BRAKING * max(0, ahead - 8)))
            pedals = unreal.HoamatDriverInput()
            pedals.steer_angle = angle
            pedals.throttle = 1 if v < allowed else 0
            pedals.brake = min(1, (v - allowed) / 3) if v > allowed + 1 else 0
            car.set_driver_input(pedals)
            yield
            frame += 1
            t = frame / FPS
            to30 = to30 or (t if speed >= 30 else None)
            to50 = to50 or (t if speed >= 50 else None)
            to100 = to100 or (t if speed >= 100 else None)
            top = max(top, speed)
            airborne += wheels < len(self.wheel_list(key))
            if frame > 30:
                lowest, highest = min(lowest, z - centre - road), max(highest, z - centre - road)
            worst_off = max(worst_off, off)
            worst_up = min(worst_up, car.get_actor_up_vector().z)
            if frame % 30 == 0 and under(self.world, (x, y, z), 0, 500, [car]) is None:
                unreal.log_error(f'HOAMAT FAIL {key} {label}: fell through the world at {x:.0f} {y:.0f} {z:.0f}')
                break
            climb = z - begin[2]
            if frame % (FPS * 5) == 0:
                log(f'{key} {label} t={t:.0f}s pos {x:.1f} {y:.1f} {z:.1f} speed {speed:.1f} km/h gear {car.get_gear()} wheels {wheels}')
            if shots and not shot_done and t >= 6:
                shot_done = True
                self.draw(True)
                yield from frames(.4)
                yield from self.shot(f'{key}_{label}_chase')
                self.view(150, 750, 220, 50)
                yield
                yield
                yield from self.shot(f'{key}_{label}_outside')
                self.player.view_vehicle()
                self.draw(False)
        travelled, _, _ = route.locate(x, y)
        number = lambda value: f'{value:.1f} s' if value else 'not reached'
        log(f'{key} {label} result: 0-30 {number(to30)}, 0-50 {number(to50)}, 0-100 {number(to100)}, top {top:.1f} km/h, {frame / FPS:.0f} s, '
            f'{travelled:.0f} m, climbed {climb:+.1f} m, frames with a wheel off the ground {airborne}/{frame}, '
            f'height over road {lowest:+.2f}..{highest:+.2f} m, farthest from the centre line {worst_off:.1f} m, '
            f'lowest up vector {worst_up:.2f}')
        # the frames with pictures run on without the driver looking, so the limits are wide
        if worst_off > 5 or worst_up < .6 or not -1.5 < lowest <= highest < 1.5 or travelled < 3 * frame / FPS:
            unreal.log_error(f'HOAMAT FAIL {key} {label}: left the road, fell over or got stuck')
        if label == 'village' and airborne:
            unreal.log_error(f'HOAMAT FAIL {key} {label}: a wheel was off the ground in {airborne} frames, the road has a bump')
        car.set_driver_input(unreal.HoamatDriverInput(brake=1))
        stop = self.state()
        before, hardest, where = stop[4], 0, 0
        for _ in range(FPS * 15):
            yield
            _, bx, by, _, now, _ = self.state()
            if (before - now) / 3.6 * FPS > hardest:
                hardest, where = (before - now) / 3.6 * FPS, math.dist(stop[1:3], (bx, by))
            self.note_hit(key, label, before, now)
            before = now
            aside = route.locate(bx, by)[1]
            if abs(self.car().get_speed_kmh()) < 1:
                break
        car.stop_driver_input()
        self.draw(True)
        _, x, y, _, _, _ = self.state()
        if abs(self.car().get_speed_kmh()) >= 1:
            unreal.log_error(f'HOAMAT FAIL {key} {label}: still rolls after braking for 15 s')
        if label in ('straight', 'village'):
            log(f'{key} braking from {stop[4]:.0f} km/h: {math.dist(stop[1:3], (x, y)):.0f} m, hardest {hardest:.0f} m/s2 after {where:.0f} m, '
                f'at last {aside:.1f} m from the centre line')

    def draw(self, on):
        """The scenery is only drawn for pictures, so that the drives run much faster than real time."""
        unreal.SystemLibrary.execute_console_command(self.world, f'ShowFlag.Rendering {int(on)}')
        unreal.SystemLibrary.execute_console_command(self.world, 't.MaxFPS 0')

    def picture(self, name):
        self.draw(True)
        yield from frames(.4)
        yield from self.shot(name)
        self.draw(False)

    def views(self):
        """Pictures from the places in views.json beside roads.json: [{name, eye, at, fov}], metres, x east, y up, z south."""
        for v in json.load(open(os.path.join(os.path.dirname(os.environ['HOAMAT_ROADS']), 'views.json'))):
            eye, at = (unreal.Vector(x * 100, z * 100, y * 100) for x, y, z in (v['eye'], v['at']))
            self.player.view_from(eye, at, v['fov'])
            yield from frames(5)
            yield from self.shot(v['name'])

    def routes(self, names):
        """Drive whole routes with the first vehicle and report every place that stops or shakes it.

        A name may carry a stretch in metres: bozen@3000-3500."""
        for _ in range(2):
            yield from self.shot('start')
        for name, angle, distance, height in (('start_front', 30, 1500, 500), ('start_wide', 200, 6000, 3500)):
            self.view(angle, distance, height, 60)
            yield from frames(1.5)
            yield from self.shot(name)
        self.player.view_vehicle()
        every = json.load(open(os.path.join(os.path.dirname(os.environ['HOAMAT_ROADS']), 'routes.json')))
        key = next(iter(self.config))
        data = self.config[key]
        wheelbase = (data['wheels']['front']['position'][0] - data['wheels']['rear']['position'][0]) / 100
        centre = data['chassis']['centre'][2] / 100
        self.draw(False)
        for name in names or every:
            name, _, part = name.partition('@')
            points = every[name]
            if part:
                whole, (begin, end) = Route(points), map(float, part.split('-'))
                points = [p for p, s in zip(points, whole.s) if begin <= s <= end]
                name = f'{name}_{int(begin):05d}'
            route = Route(points)
            clock, driven = time.time(), 0
            car = self.car()
            car.place_on_ground(ground(route.p[0]), unreal.Rotator(0, 0, route.facing()))
            yield from frames(2)
            problems, slow, next_shot, frame, last_up, shakes, air = [], 0, 50 if part else 300, 0, 0, 0, 0
            aside, slopes = [], []
            while True:
                car, x, y, z, speed, wheels = self.state()
                v = speed / 3.6
                s, off, road = route.locate(x, y)
                if s > route.s[-1] - 15:
                    break
                aside.append(off)
                slopes.append(abs(100 * math.tan(math.radians(car.get_actor_rotation().pitch))))
                target = route.at(s + max(4, AIM * v))
                yaw = math.radians(car.get_actor_rotation().yaw)
                alpha = turn(yaw, math.atan2(target[1] - y, target[0] - x))
                angle = math.degrees(math.atan2(2 * wheelbase * math.sin(alpha), max(math.dist(target[:2], (x, y)), 1)))
                allowed = 80 / 3.6
                if frame % 4 == 0:
                    for ahead in range(2, int(v * v / (2 * BRAKING)) + 30, 3):
                        a, b, c = route.at(s + ahead - 5), route.at(s + ahead), route.at(s + ahead + 5)
                        bend = abs(turn(math.atan2(b[1] - a[1], b[0] - a[0]), math.atan2(c[1] - b[1], c[0] - b[0]))) / 5
                        if bend > .004:
                            allowed = min(allowed, math.sqrt(CORNERING / bend + 2 * BRAKING * max(0, ahead - 8)))
                    wanted = allowed
                car.set_driver_input(unreal.HoamatDriverInput(
                    steer_angle=angle, throttle=1 if v < wanted else 0, brake=min(1, (v - wanted) / 3) if v > wanted + 1 else 0))
                yield
                frame += 1
                driven += 1
                rise = car.get_velocity().z / 100
                if frame > 60 and abs(rise - last_up) > .5:      # more than 3 g within one frame
                    shakes += 1
                    problems.append(('bump', s, x, y, z))
                last_up = rise
                air += wheels < 3
                slow = slow + 1 if speed < 4 and frame > 180 else 0
                height = z - centre - road
                if slow > FPS * 4 or abs(height) > 1.2 or off > 7 or car.get_actor_up_vector().z < .5:
                    kind = 'stuck' if slow else 'fell' if abs(height) > 1.2 else 'left the road' if off > 7 else 'tipped over'
                    problems.append((kind, s, x, y, z))
                    log(f'{name}: {kind} at {s:.0f} m, {x:.1f} {y:.1f} {z:.1f}, height over road {height:+.2f} m, off {off:.1f} m')
                    yield from self.picture(f'{name}_problem_{len(problems):02d}')
                    s = min(s + 25, route.s[-1] - 20)
                    p = route.at(s)
                    car.place_on_ground(ground(p), unreal.Rotator(0, 0, route.facing(s)))
                    while route.s[min(route.i + 1, len(route.s) - 1)] < s:
                        route.i += 1
                    yield from frames(1.5)
                    slow, frame, last_up = 0, 0, 0
                    if len(problems) > 60:
                        break
                if s > next_shot:
                    next_shot += 100 if part else 1500
                    yield from self.picture(f'{name}_{int(s):05d}')
            seen = []
            for kind, at, x, y, z in problems:
                if not seen or at - seen[-1][1] > 15:
                    seen.append((kind, at))
                    log(f'{name} problem: {kind} at {at:.0f} m, {x:.1f} {y:.1f} {z:.1f}')
            log(f'{name} result: {s / 1000:.1f} of {route.s[-1] / 1000:.1f} km, {len(seen)} problem places, bumps {shakes}, frames in the air {air}, '
                f'beside the lane middle {sorted(aside)[len(aside) * 99 // 100]:.1f} m in 99 %, at most {max(aside):.1f} m, steepest {max(slopes):.0f} %, '
                f'{driven / FPS / max(time.time() - clock, 1):.1f} times real time')
            if any(k != 'bump' for k, _ in seen):
                unreal.log_error(f'HOAMAT FAIL {name}: the car could not drive the whole route')
            car.set_driver_input(unreal.HoamatDriverInput(brake=1))
            yield from frames(3)
            car.stop_driver_input()

    def keys(self, points):
        """Presses keys through the input system."""
        route = Route(points)
        self.draw(False)

        def hold(key, seconds, value=1.0):
            for _ in range(int(seconds * FPS)):
                self.player.simulate_key(key, value)
                yield
            self.player.simulate_key(key, 0)
            yield

        def again(index=0):
            self.use(index)
            yield from frames(.2)
            self.car().place_on_ground(ground(route.p[0]), unreal.Rotator(0, 0, route.facing()))
            yield from frames(2)

        # a vehicle that stood for a while must still drive off
        yield from again()
        yield from frames(20)
        yield from hold('W', 2)
        log(f'W after standing 20 s: {self.car().get_speed_kmh():.1f} km/h')
        for key, axis in (('W', False), ('Up', False), ('Gamepad_RightTriggerAxis', True)):
            yield from again()
            for _ in range(FPS * 2):
                if axis or _ == 0:
                    self.player.simulate_key(key, 1)
                yield
            log(f'key {key}: {self.car().get_speed_kmh():.1f} km/h after 2 s')
            self.player.simulate_key(key, 0)
        for key, value in (('A', 1), ('D', 1), ('Gamepad_LeftX', -1), ('Gamepad_LeftX', 1)):
            yield from again()
            yaw = self.car().get_actor_rotation().yaw
            self.player.simulate_key('W', 1)
            yield from hold(key, 1.5, value)
            self.player.simulate_key('W', 0)
            log(f'key {key} {value:+}: yaw changed {turn(math.radians(yaw), math.radians(self.car().get_actor_rotation().yaw)) * 57.3:+.1f} degrees')
        for key, axis in (('S', False), ('Gamepad_LeftTriggerAxis', True)):
            yield from again()
            yield from hold('W', 2.5)
            before = self.car().get_speed_kmh()
            for _ in range(FPS * 4):
                if axis or _ == 0:
                    self.player.simulate_key(key, 1)
                yield
            log(f'key {key}: {before:.1f} km/h, then {self.car().get_speed_kmh():.1f} km/h after 4 s (negative is reversing)')
            self.player.simulate_key(key, 0)
        for key in ('SpaceBar', 'Gamepad_FaceButton_Bottom'):
            yield from again()
            yield from hold('W', 2.5)
            before = self.car().get_speed_kmh()
            yield from hold(key, 2)
            log(f'key {key}: {before:.1f} km/h, then {self.car().get_speed_kmh():.1f} km/h after 2 s')
        for key in ('R', 'Gamepad_FaceButton_Top'):
            yield from again()
            car = self.car()
            at = car.get_actor_location()
            car.set_actor_rotation(unreal.Rotator(170, 0, route.facing()), True)
            yield from frames(.5)
            tipped = car.get_actor_up_vector().z
            yield from hold(key, .2)
            yield from frames(1.5)
            log(f'key {key}: up vector {tipped:.2f} -> {car.get_actor_up_vector().z:.2f}')
        for key in ('V', 'Gamepad_DPad_Up', 'V'):
            before = self.car().get_editor_property('data').get_name()
            yield from hold(key, .2)
            yield from frames(1)
            log(f'key {key}: {before} -> {self.car().get_editor_property("data").get_name()}')
        for key in ('C', 'Gamepad_RightShoulder'):
            yield from again()
            yield from hold(key, .2)
            yield from frames(1)
            yield from self.picture(f'camera_{key}')
            log(f'key {key}: see camera_{key}.png')


test = Test()
