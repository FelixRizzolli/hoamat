"""Tests of the queue, without Unreal: python tools/jobs/test_queue.py. Uses its own folder, not the real queue."""
import json, os, shutil, subprocess, sys, tempfile, time, unittest
from pathlib import Path
HOME = tempfile.mkdtemp(prefix='hoamat-queue-test-')
os.environ['HOAMAT_QUEUE'] = HOME
os.environ.pop('HOAMAT_JOB', None)
sys.path.insert(0, str(Path(__file__).parent))
import benchmark, guard, queue_jobs as q, windows

NOON = 1_000_000


def pc(**changed):
    return {'memory': 64, 'memory_free': 50, 'graphics': (16, 14), 'cores': 20, 'disk_free': 100, 'in_use': False,
            'now': NOON, 'hour': 12, **changed}


class Schedule(unittest.TestCase):
    def setUp(self):
        self.state = {'next': 1, 'tickets': [], 'profiles': {}, 'limits': {}, 'checked': 0}

    def job(self, kind, minutes_ago=1.0, place=None, status='waiting', **need):
        number = len(self.state['tickets']) + 1
        t = {'id': number, 'kind': kind, 'name': f'{kind} {number}', 'script': f'{kind} {number}', 'place': place or f'w{number}',
             'queued': NOON - minutes_ago * 60, 'status': status, 'reason': '', 'now': {'memory': 0, 'graphics': 0},
             'need': {**q.need(self.state, '-', kind), **need}}
        if status == 'running':
            t['started'] = t['queued']
        self.state['tickets'].append(t)
        return t

    def started(self, **changed):
        q.schedule(self.state, pc(**changed))
        return [t['id'] for t in self.state['tickets'] if t['status'] == 'running']

    def test_fills_up_to_the_limit_of_the_kind(self):
        for _ in range(5):
            self.job('test')
        self.assertEqual(self.started(), [1, 2, 3])

    def test_memory_promised_to_running_jobs_is_not_given_twice(self):
        self.job('import', status='running', memory=40)
        self.job('test', memory=10)
        self.assertEqual(self.started(), [1])

    def test_memory_that_a_running_job_already_took_is_not_counted_twice(self):
        self.job('import', status='running', memory=40)['now']['memory'] = 40
        self.job('test', memory=10)
        self.assertEqual(self.started(memory_free=20), [1, 2])

    def test_graphics_memory_limits_pictures_but_not_tests(self):
        self.job('render', graphics=9)
        self.job('render', graphics=9)
        self.job('test')
        self.assertEqual(self.started(), [1, 3])

    def test_bake_runs_alone_and_stops_new_jobs(self):
        self.job('test', status='running')
        self.job('bake', minutes_ago=200)
        self.job('test')
        self.assertEqual(self.started(), [1])
        self.assertIn('goes first', self.state['tickets'][2]['reason'])
        self.state['tickets'].pop(0)
        self.assertEqual(self.started(), [2])

    def test_tests_pass_a_new_bake_by_day_but_not_at_night(self):
        self.job('bake', minutes_ago=30)
        self.job('test', minutes_ago=1)
        self.assertEqual(self.started(), [2])
        self.setUp()
        self.job('bake', minutes_ago=30)
        self.job('test', minutes_ago=1)
        self.assertEqual(self.started(hour=23), [1])

    def test_measured_small_bake_may_share(self):
        self.job('bake', memory=15, graphics=3, cores=4)
        self.job('test')
        self.assertEqual(self.started(), [1, 2])

    def test_one_worktree_is_not_built_and_tested_at_once(self):
        self.job('test', status='running', place='same')
        self.job('build', minutes_ago=3, place='same')
        self.job('test', minutes_ago=2, place='same')
        self.job('test', minutes_ago=1, place='other')
        self.assertEqual(self.started(), [1, 4])

    def test_same_script_twice_in_a_worktree_waits(self):
        for _ in range(2):
            self.job('test', place='same')['script'] = 'test-walking'
        self.assertEqual(self.started(), [1])

    def test_large_job_is_not_passed_for_ever(self):
        self.job('import', status='running', memory=30)
        self.job('render', minutes_ago=40, memory=30)
        self.job('test')
        self.assertEqual(self.started(), [1])

    def test_open_game_of_the_person_does_not_stop_the_tests(self):
        self.job('test', status='running')
        self.job('render', minutes_ago=600)
        self.job('test')
        self.assertEqual(self.started(graphics=(16, 3)), [1, 3])

    def test_starts_after_patience_when_nothing_else_runs(self):
        self.job('import', minutes_ago=5, memory=48)
        self.assertEqual(self.started(), [])
        self.assertEqual(self.started(now=NOON + 3600), [1])

    def test_bake_needs_disk(self):
        self.job('bake', minutes_ago=300)
        self.assertEqual(self.started(disk_free=40), [])

    def test_keeps_more_free_while_somebody_works(self):
        self.job('test', memory=42)
        self.assertEqual(self.started(in_use=True), [])
        self.assertEqual(self.started(), [1])

    def test_limit_learns(self):
        t = {**self.job('test'), 'full': True}
        used = {'memory': 3, 'graphics': 0, 'cores': 1, 'seconds': 60}
        for _ in range(5):
            q.learn(self.state, t, 'ok', used)
        self.assertEqual(q.limit(self.state, 'test')['now'], 4)
        q.learn(self.state, t, 'memory', {**used, 'memory': 10})
        self.assertEqual(q.limit(self.state, 'test')['now'], 3)
        self.assertEqual(q.need(self.state, t['name'], 'test')['memory'], 13)

    def test_early_failure_does_not_lower_the_need(self):
        t = self.job('test')
        q.learn(self.state, t, 'failed', {'memory': 0.1, 'graphics': 0, 'cores': 0, 'seconds': 60})
        q.learn(self.state, t, 'ok', {'memory': 0.1, 'graphics': 0, 'cores': 0, 'seconds': 2})
        self.assertEqual(q.need(self.state, t['name'], 'test')['memory'], 8)


class Guard(unittest.TestCase):
    refused = [
        r'"C:\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe" game.uproject -game',
        '"/c/Users/x/Epic Games/UE_5.9/Engine/Build/BatchFiles/Build.bat" HoamatEditor Win64 Development 2>&1 | tail',
        r"& 'C:\Epic Games\UE_5.9\Engine\Build\BatchFiles\RunUAT.bat' BuildCookRun",
        r"$ue = 'C:\Epic Games\UnrealEditor-Cmd.exe'; & $ue game.uproject",
        'UE="/c/Epic Games/UnrealEditor.exe"\n"$UE" a.uproject &',
        'B="/c/Program Files/Blender Foundation/Blender 5.3/blender.exe"; cd x && timeout 500 "$B" -b --python a.py',
        'Start-Process -FilePath "C:\\x\\UnrealEditor.exe" -Wait', 'Start-Process "$Engine\\UnrealEditor.exe" -PassThru',
        "cat > a.py <<'EOF'\nprint(1)\nEOF\nblender -b --python a.py", 'powershell -Command "& C:/x/UnrealEditor.exe a"',
        "bash -c 'cd x; blender -b a.blend'", 'if true; then blender -b a.blend; fi', '$run = Start-Process "C:\\x\\UnrealEditor.exe" -PassThru',
        'for T in A B; do "/c/x y/Build.bat" $T Win64; done', 'cmd /c "C:\\x\\Build.bat" HoamatEditor']
    allowed = [
        'grep -rn UnrealEditor.exe tools', 'Get-Process UnrealEditor', 'tasklist | grep -i blender', 'cat /c/Users/x/blender-work/READ-FIRST.md',
        r'powershell -File tools\run-job.ps1 blender blender.exe -b --python a.py', r'tools\build-game.ps1', 'bash slot.sh powershell -File tools/test-ui.ps1',
        'ls "/c/Epic Games/UE_5.9/Engine/Build/BatchFiles/Build.bat"', 'blender --version', 'git commit -m "fix: start blender; UnrealEditor.exe later"',
        "cat > run.md <<'EOF'\nblender -b a.blend\nEOF\necho done", "Select-String -Path x -Pattern 'Build.bat'", 'cd /c/Users/x/blender-work && ls',
        "$text = @'\nblender -b x\n'@\nWrite-Output $text", '', 'echo "unclosed']

    def test_refuses(self):
        for command in self.refused:
            with self.subTest(command):
                self.assertTrue(guard.heavy(command))

    def test_allows(self):
        for command in self.allowed:
            with self.subTest(command):
                self.assertFalse(guard.heavy(command))

    def ask(self, command, cwd):
        text = json.dumps({'cwd': cwd, 'tool_name': 'Bash', 'tool_input': {'command': command}})
        return subprocess.run([sys.executable, guard.__file__], input=text, capture_output=True, text=True, check=True).stdout

    def test_answer(self):
        self.assertEqual(json.loads(self.ask('blender -b x', r'C:\hoamat-sky'))['hookSpecificOutput']['permissionDecision'], 'deny')
        self.assertEqual(self.ask('blender -b x', r'C:\other'), '')


class Scripts(unittest.TestCase):
    def test_every_script_that_starts_a_heavy_program_queues(self):
        for script in Path(__file__).parent.parent.rglob('*.ps1'):
            text = script.read_text('utf-8-sig')
            if script.name not in {'run-job.ps1', 'benchmark.ps1'} and any(x in text for x in ('Win64\\UnrealEditor', 'Build.bat', '& $Blender')):
                with self.subTest(script.name):
                    self.assertIn('Join-Queue', text)


class Real(unittest.TestCase):
    """With real processes that take memory and time."""

    def start(self, code, kind='test', place='a', name='dummy'):
        path = Path(HOME) / f'job-{time.time_ns()}.json'
        path.write_text(json.dumps({'kind': kind, 'name': name, 'script': name, 'place': f'{HOME}/{place}', 'command': [sys.executable, '-c', code]}))
        return subprocess.Popen([sys.executable, q.__file__, 'run', str(path)], stdout=subprocess.PIPE, text=True)

    def setUp(self):
        (Path(HOME) / 'state.json').unlink(missing_ok=True)

    def test_measures_and_passes_the_code_on(self):
        run = self.start('import time; x = bytearray(600_000_000); t = time.time()\nwhile time.time() - t < 5: pass\nprint("hello"); raise SystemExit(7)', name='measured')
        text = run.communicate(timeout=120)[0]
        self.assertEqual(run.returncode, 7, text)
        self.assertIn('hello', text)
        row = json.loads((Path(HOME) / 'history.jsonl').read_text().splitlines()[-1])
        self.assertAlmostEqual(row['memory'], 0.57, delta=0.1)
        self.assertGreater(row['cores'], 0.6)
        self.assertEqual(row['result'], 'failed')

    def test_same_script_in_a_worktree_one_after_the_other(self):
        code = 'import time; print("from", time.time(), flush=True); time.sleep(3); print("to", time.time())'
        runs = [self.start(code), self.start(code)]
        times = []
        for run in runs:
            text = run.communicate(timeout=120)[0]
            times.append([float(x.split()[1]) for x in text.splitlines() if x.startswith(('from', 'to'))])
        times.sort()
        self.assertGreaterEqual(times[1][0], times[0][1])

    def test_killed_queue_process_frees_its_place_and_its_children(self):
        run = self.start('import time; time.sleep(300)')
        until = time.time() + 60
        while time.time() < until:
            time.sleep(1)
            with q.shared() as state:
                pids = [(int(p), b) for t in state['tickets'] for p, b in t['pids'].items()]
            if pids:
                break
        self.assertTrue(pids)
        run.kill()
        run.wait()
        with q.shared() as state:
            q.reap(state)
            self.assertEqual(state['tickets'], [])
        time.sleep(1)
        self.assertFalse([p for p, b in pids if windows.born(p) == b])
        run.stdout.close()

    def test_cancel(self):
        run = self.start('import time; time.sleep(300)')
        time.sleep(6)
        q.leave(1)
        self.assertIn('job 1 cancelled', run.communicate(timeout=30)[0])
        self.assertNotEqual(run.returncode, 0)

    def test_nested_job_does_not_wait_for_itself(self):
        inner = Path(HOME) / 'inner.json'
        inner.write_text(json.dumps({'kind': 'bake', 'place': HOME, 'command': [sys.executable, '-c', 'print("inner ran")']}))
        run = self.start(f'import subprocess, sys; subprocess.run([sys.executable, {q.__file__!r}, "run", {str(inner)!r}])')
        self.assertIn('inner ran', run.communicate(timeout=120)[0])

    def test_benchmark_finds_the_best_number(self):
        make = lambda out: [sys.executable, '-c', f'import time, pathlib; time.sleep(2); pathlib.Path({str(out)!r}, "run.log").write_text("Result={{Success}}")']
        results, best = benchmark.climb('test', 3, Path(HOME) / 'bench', make)
        self.assertEqual((len(results), best), (3, 3))
        broken = lambda out: [sys.executable, '-c', 'print(1)']
        with self.assertRaises(SystemExit):
            benchmark.climb('test', 3, Path(HOME) / 'bench', broken)


if __name__ == '__main__':
    try:
        unittest.main()
    finally:
        shutil.rmtree(HOME, ignore_errors=True)
