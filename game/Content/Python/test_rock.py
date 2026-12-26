"""Pictures, frame times and collision of the rock, in Play in Editor. Run with tools/import-rock.ps1 -Test.

The places come from build/<area>/rock/places.json. At each one the frame time is measured with the rock, without it and
with it again, in the same run, so that other work on the computer shows up as a difference between the two outer numbers.
"""
import json
import math
import os
import time

import unreal

SHOT = '1920x1080'


def log(text):
    unreal.log('HOAMAT ' + text)


class Test:
    def __init__(self):
        self.source = os.environ['HOAMAT_AREA']
        self.out = self.source + '/rock/test'
        self.places = json.load(open(self.source + '/rock/places.json'))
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

    def command(self, text):
        unreal.SystemLibrary.execute_console_command(self.world, text)

    def wait(self, seconds):
        end = time.perf_counter() + seconds
        while time.perf_counter() < end:
            yield

    def show(self, on):
        for a in self.rock:
            a.set_actor_hidden_in_game(not on)

    def measure(self):
        yield from self.wait(1.5)
        times, last = [], time.perf_counter()
        while len(times) < 240:
            yield
            now = time.perf_counter()
            times.append((now - last) * 1000)
            last = now
        times.sort()
        self.result = times[120], times[237]

    def run(self):
        yield from self.wait(2)
        unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).editor_request_begin_play()
        editor, end = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem), time.perf_counter() + 180
        while time.perf_counter() < end:
            self.world = editor.get_game_world()
            if self.world and unreal.GameplayStatics.get_player_pawn(self.world, 0):
                break
            yield
        self.player = unreal.GameplayStatics.get_player_controller(self.world, 0)
        for text in ('DisableAllScreenMessages', 't.MaxFPS 0', 'r.VSync 0', 'r.GPUCsvStatsEnabled 1', 't.IdleWhenNotForeground 0'):
            self.command(text)
        self.rock = unreal.GameplayStatics.get_all_actors_with_tag(self.world, 'HoamatRock')
        pieces = [a for a in self.rock if not a.get_actor_label().startswith('SM_Net')]
        log(f'rock test: {len(pieces)} rock pieces, {len(self.rock) - len(pieces)} net pieces, window {self.player.get_viewport_size()}')
        yield from self.wait(25)
        for p in self.places['views']:
            eye, at = (unreal.Vector(x * 100, z * 100, y * 100) for x, y, z in (p['eye'], p['at']))
            self.player.view_from(eye, at, p['fov'])
            yield from self.wait(3)
            self.command(f'HighResShot {SHOT} filename="{self.out}/{p["name"]}.png"')
            yield from self.wait(1.5)
            if '-land' in p:      # what is dark here: the terrain or the rock itself
                lands = unreal.GameplayStatics.get_all_actors_of_class(self.world, unreal.LandscapeProxy)
                for a in lands:
                    a.set_actor_hidden_in_game(True)
                yield from self.wait(1)
                self.command(f'HighResShot {SHOT} filename="{self.out}/x_{p["name"]}_no_land.png"')
                yield from self.wait(1.5)
                for a in lands:
                    a.set_actor_hidden_in_game(False)
            line = []
            self.command('r.ScreenPercentage 200')     # above the limit of 120 pictures a second of the window
            for i, on in enumerate((True, False, True)):
                self.show(on)
                yield from self.wait(1.5)
                self.command(f'csvprofile start csvfile=rock_{p["name"]}_{i}.csv')
                yield from self.measure()
                self.command('csvprofile stop')
                yield from self.wait(.5)
                line.append('%.2f / %.2f' % self.result)
            self.command('r.ScreenPercentage 100')
            log(f"TIME {p['name']}: with {line[0]}, without {line[1]}, with {line[2]} ms (median / 99 %)")
        # rays from the road towards every face: the rock must stop them, nets must not
        count = dict(rock=0, net=0, other=0, none=0)
        for a, b in self.places['rays']:
            a, b = (unreal.Vector(x * 100, z * 100, y * 100) for x, y, z in (a, b))
            hit = unreal.SystemLibrary.line_trace_single(self.world, a, b, unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, [],
                                                         unreal.DrawDebugTrace.NONE, True)
            actor = hit.to_tuple()[9] if hit else None
            name = actor.get_actor_label() if actor else ''
            count['none' if not hit else 'net' if name.startswith('SM_Net') else 'rock' if name.startswith('SM_Rock') and actor.actor_has_tag('HoamatRock') else 'other'] += 1
        log(f"rays towards {len(self.places['rays'])} places of the rock: {count}")
        log('done')


test = Test()
