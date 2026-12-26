"""One queue for everything heavy on this PC, shared by all worktrees.

    queue_jobs.py run <job.json>    waits for its turn, runs the job, measures it (tools/run-job.ps1 calls this)
    queue_jobs.py status | stats | cancel <number>

There is no server. Every waiting job looks at the same file under a lock; the one that looks decides for all.
"""
import datetime, json, msvcrt, os, re, shutil, subprocess, sys, time
from contextlib import contextmanager
from pathlib import Path
import windows

HOME = Path(os.environ.get('HOAMAT_QUEUE') or Path.home() / '.hoamat-jobs')
HERE = Path(__file__).parent
RULES = json.loads((HERE / 'kinds.json').read_text('utf-8'))
NO_MEMORY = re.compile(rb'out of (video )?memory|Ran out of memory|MemoryError', re.I)


# ---- the shared file

@contextmanager
def shared():
    """The state of the queue, for this process alone until the block ends. Windows frees the lock of a dead process."""
    HOME.mkdir(parents=True, exist_ok=True)
    with open(HOME / 'lock', 'a+b') as lock:
        until = time.time() + 60
        while True:
            try:
                lock.seek(0)
                msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
                break
            except OSError:
                if time.time() > until:
                    raise TimeoutError(f'The queue is locked: {HOME}')
                time.sleep(0.03)
        try:
            path = HOME / 'state.json'
            try:
                state = json.loads(path.read_text('utf-8'))
            except FileNotFoundError:
                state = {}
            for key, empty in (('next', 1), ('tickets', []), ('profiles', {}), ('limits', {}), ('checked', 0)):
                state.setdefault(key, empty)
            yield state
            new = HOME / 'state.new'
            new.write_text(json.dumps(state, indent=1), 'utf-8')
            for attempt in range(20):
                try:
                    os.replace(new, path)
                    break
                except PermissionError:  # a virus scanner looks at it
                    if attempt == 19:
                        raise
                    time.sleep(0.05)
        finally:
            lock.seek(0)
            msvcrt.locking(lock.fileno(), msvcrt.LK_UNLCK, 1)


SIGNS = {}  # open files of the jobs of this process


def sign(number):
    """Shows that the process of a job lives: a locked file. Windows unlocks it when the process ends in any way,
    and unlike the process itself everybody may look at it."""
    (HOME / 'alive').mkdir(parents=True, exist_ok=True)
    SIGNS[number] = open(HOME / 'alive' / str(number), 'a+b')
    msvcrt.locking(SIGNS[number].fileno(), msvcrt.LK_NBLCK, 1)


def lives(number):
    if number in SIGNS:
        return True
    try:
        with open(HOME / 'alive' / str(number), 'r+b') as f:
            msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, 1)
            msvcrt.locking(f.fileno(), msvcrt.LK_UNLCK, 1)
        return False
    except FileNotFoundError:
        return False
    except OSError:
        return True


def reap(state):
    """Takes out jobs whose queue process was killed, and ends what they left running."""
    gone = [t for t in state['tickets'] if not lives(t['id'])]
    if not gone:
        return
    for t in gone:
        for pid, born in t['pids'].items():
            windows.stop(int(pid), born)
    time.sleep(0.2)
    everything = windows.everyone()
    for t in gone:
        # started with other rights: it cannot be ended from here, and it keeps its memory until it ends
        t['pids'] = {p: b for p, b in t['pids'].items() if everything.get(int(p), (0, 0, 0))[2] == b}
        t['lost'] = True
        if not t['pids']:
            state['tickets'].remove(t)
            (HOME / 'alive' / str(t['id'])).unlink(missing_ok=True)


# ---- what a job needs

def need(state, name, kind):
    """The highest measured value with a margin; before the first measurement what kinds.json says."""
    rule = RULES['kinds'][kind]
    seen = state['profiles'].get(name)
    if not seen or not seen['memory']:
        found = {k: rule[k] for k in ('memory', 'graphics', 'cores')}
    else:
        found = {'memory': max(0.3, max(seen['memory']) * RULES['margin']),
                 'graphics': max(seen['graphics']) * RULES['margin'], 'cores': max(0.5, max(seen['cores']))}
    if seen:
        found['memory'] = max(found['memory'], seen.get('at_least', 0))
    return found


def limit(state, kind):
    rule = RULES['kinds'][kind]
    return state['limits'].setdefault(kind, {'now': rule['start'], 'most': rule['most'], 'clean': 0})


def learn(state, ticket, result, run):
    """Remembers what the job used, and lets more or fewer of its kind run at once."""
    seen = state['profiles'].setdefault(ticket['name'], {'memory': [], 'graphics': [], 'cores': []})
    # a job that failed early used little: that says nothing, unless it was more than expected
    # neither does a build with nothing to do
    if result == 'ok' and run['seconds'] >= RULES['shortest_seconds'] or run['memory'] > ticket['need']['memory']:
        for key in ('memory', 'graphics', 'cores'):
            seen[key] = (seen[key] + [round(run[key], 2)])[-10:]
    if result == 'ok':
        seen.pop('at_least', None)
    bound = limit(state, ticket['kind'])
    if result == 'memory':
        seen['at_least'] = max(seen.get('at_least', 0), round(run['memory'] * 1.3, 1))
        bound['now'], bound['clean'] = max(1, bound['now'] - 1), 0
    elif result == 'ok' and ticket.get('full') and bound['now'] < bound['most']:
        bound['clean'] += 1
        if bound['clean'] >= RULES['clean_runs_for_more']:
            bound['now'], bound['clean'] = bound['now'] + 1, 0


# ---- who may start

def this_pc(state):
    total, available = windows.memory()
    idle = windows.idle_seconds()
    if idle is not None:  # the others see it in the shared file
        state['used'] = time.time() - idle
    HOME.mkdir(parents=True, exist_ok=True)
    return {'memory': total, 'memory_free': available, 'graphics': windows.graphics(), 'cores': os.cpu_count(),
            'disk_free': shutil.disk_usage(HOME).free / windows.GB,
            'in_use': time.time() - state.get('used', 0) < RULES['in_use_minutes'] * 60,
            'now': time.time(), 'hour': datetime.datetime.now().hour}


def rank(ticket, pc):
    """First come, first served; long jobs let others go ahead for some minutes, so nobody waits for ever."""
    rule = RULES['kinds'][ticket['kind']]
    evening, morning = RULES['night']
    night = rule.get('night') and (pc['hour'] >= evening or pc['hour'] < morning)
    return ticket['queued'] + (0 if night else rule['head_start'] * 60)


def schedule(state, pc):
    """Marks the jobs that may start and writes down for the others what they wait for."""
    running = [t for t in state['tickets'] if t['status'] == 'running']
    waiting = sorted((t for t in state['tickets'] if t['status'] == 'waiting'), key=lambda t: rank(t, pc))
    reserve = RULES['reserve_in_use' if pc['in_use'] else 'reserve']
    memory_most = pc['memory'] - RULES['reserve']['memory']
    graphics_all, graphics_free = pc['graphics'] or (1e9, 1e9)
    graphics_most = graphics_all - RULES['reserve']['graphics']

    # what is free now, without what the running jobs will still take
    def still(t, key):
        return max(0, t['need'][key] - t['now'][key])
    memory = pc['memory_free'] - reserve['memory'] - sum(still(t, 'memory') for t in running)
    graphics = graphics_free - reserve['graphics'] - sum(still(t, 'graphics') for t in running)
    cores = pc['cores'] - reserve['cores'] - sum(t['need']['cores'] for t in running)
    # what would be free if they all ended
    memory_alone = pc['memory_free'] - reserve['memory'] + sum(t['now']['memory'] for t in running)
    graphics_alone = graphics_free - reserve['graphics'] + sum(t['now']['graphics'] for t in running)

    wanted_places, behind = set(), None
    for t in waiting:
        rule = RULES['kinds'][t['kind']]
        waited = (pc['now'] - t['queued']) / 60
        want = {**t['need'], 'graphics': min(t['need']['graphics'], graphics_most)}
        big = want['memory'] > memory_most
        if behind:
            t['reason'] = f"job {behind['id']} ({behind['name']}) goes first"
            continue
        same_place = [r for r in running if r['place'] == t['place'] and
                      (rule.get('writes') or RULES['kinds'][r['kind']].get('writes') or r['script'] == t['script'])]
        if same_place or t['place'] in wanted_places:
            t['reason'] = f"job {same_place[0]['id']} uses the same worktree" if same_place else 'an earlier job wants this worktree'
            if rule.get('writes'):
                wanted_places.add(t['place'])
            continue
        most = limit(state, t['kind'])['now']
        if sum(r['kind'] == t['kind'] for r in running) >= most:
            t['reason'] = f"at most {most} of kind {t['kind']} at once"
            continue
        if pc['disk_free'] < rule.get('disk', RULES['disk']):
            t['reason'] = f"only {pc['disk_free']:.0f} GB free on the disk, it needs {rule.get('disk', RULES['disk'])}"
            continue
        lacks = []
        if big:
            if running:
                lacks.append('the whole PC')
        elif want['memory'] > memory and (running or waited < RULES['patience_minutes']):
            lacks.append(f"{want['memory']:.1f} GB memory, {max(0, memory):.1f} free")
        if want['graphics'] > max(0, graphics):
            lacks.append(f"{want['graphics']:.1f} GB graphics memory, {max(0, graphics):.1f} free")
        if want['cores'] > cores and running:
            lacks.append(f"{want['cores']:.0f} cores, {max(0, cores):.0f} free")
        if lacks:
            t['reason'] = 'needs ' + ' and '.join(lacks)
            # small jobs may pass, but not for ever. Only if waiting for our own jobs helps at all
            alone = (big or want['memory'] <= memory_alone) and want['graphics'] <= max(0, graphics_alone)
            if running and alone and (big or waited > RULES['hold_minutes']):
                behind = t
            continue
        t.update(status='running', started=pc['now'], reason='')
        running.append(t)
        memory, graphics, cores = memory - want['memory'], graphics - want['graphics'], cores - want['cores']
    for kind in {t['kind'] for t in running}:
        same = [t for t in running if t['kind'] == kind]
        for t in same:
            t['beside'] = max(t.get('beside', 0), len(running) - 1)
            if len(same) >= limit(state, kind)['now']:
                t['full'] = True


# ---- one job

def say(text):
    print(f'QUEUE {text}', flush=True)


def mine(state, number):
    return next((t for t in state['tickets'] if t['id'] == number), None)


def add(kind, name, place, script, command):
    if kind not in RULES['kinds']:
        raise SystemExit(f"Unknown kind {kind}. There are: {', '.join(RULES['kinds'])}")
    with shared() as state:
        reap(state)
        ticket = {'id': state['next'], 'kind': kind, 'name': name, 'script': script,
                  'place': os.path.normcase(os.path.abspath(place)), 'command': command[:300], 'queued': time.time(),
                  'status': 'waiting', 'reason': 'just arrived',
                  'need': need(state, name, kind), 'now': {'memory': 0, 'graphics': 0}, 'pids': {}}
        state['next'] += 1
        state['tickets'].append(ticket)
        sign(ticket['id'])
    return ticket['id']


def wait(number):
    """Until it is the turn of this job. Returns its ticket."""
    told, told_at = None, 0
    while True:
        with shared() as state:
            ticket = mine(state, number)
            if not ticket:
                raise SystemExit(f'QUEUE job {number} was cancelled')
            if ticket['status'] == 'waiting' and time.time() - state['checked'] > 1.5:
                reap(state)
                schedule(state, this_pc(state))
                state['checked'] = time.time()
            ticket = dict(ticket)
        if ticket['status'] == 'running':
            return ticket
        kind_of_reason = re.sub(r'[\d.]+', '', ticket['reason'])
        if (kind_of_reason != told and time.time() - told_at > 20) or time.time() - told_at > 300:
            say(f"job {number} waits: {ticket['reason']}")
            told, told_at = kind_of_reason, time.time()
        time.sleep(1)


def leave(number):
    with shared() as state:
        state['tickets'] = [t for t in state['tickets'] if t['id'] != number]
    if number in SIGNS:
        SIGNS.pop(number).close()
        (HOME / 'alive' / str(number)).unlink(missing_ok=True)


def resolve(command):
    """Scripts need their interpreter."""
    first = command[0]
    if first.lower().endswith('.ps1'):
        return ['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', *command]
    if first.lower().endswith('.sh'):
        return [shutil.which('bash') or 'bash', *command]
    if first.lower().endswith('.py'):
        return [sys.executable, *command]
    return [shutil.which(first) or first, *command[1:]]


def ran_out(place, since):
    """Unreal writes to its log that memory ran out, and often still ends with code 0."""
    for folder in (Path(place) / 'build', Path(place) / 'game' / 'Saved' / 'Logs'):
        for log in folder.rglob('*.log') if folder.is_dir() else ():
            try:
                if log.stat().st_mtime < since:
                    continue
                with open(log, 'rb') as f:
                    f.seek(max(0, log.stat().st_size - 8_000_000))
                    if NO_MEMORY.search(f.read()):
                        return True
            except OSError:
                continue
    return False


def should_yield(state, ticket):
    """Memory is nearly gone: the youngest job that can be repeated gives way."""
    if ticket.get('tries', 0) >= 2 or windows.memory()[1] > RULES['tight_memory']:
        return False
    running = [t for t in state['tickets'] if t['status'] == 'running']
    able = [t for t in running if RULES['kinds'][t['kind']].get('repeatable') and t.get('tries', 0) < 2]
    return len(running) > 1 and bool(able) and max(able, key=lambda t: t['started'])['id'] == ticket['id']


def once(ticket, job):
    """Runs the command. Returns (exit code, result)."""
    number = ticket['id']
    env = {**os.environ, 'HOAMAT_JOB': str(number)}
    run = windows.Measured(resolve(job['command']), job.get('folder'), env)
    result = None
    try:
        while run.process.poll() is None:
            run.sample()
            with shared() as state:
                t = mine(state, number)
                if not t:
                    result = 'cancelled'
                else:
                    t['now'] = {'memory': round(run.memory, 2), 'graphics': round(run.graphics, 2)}
                    t['pids'] = {str(p): b for p, b in run.pids.items()}
                    ticket.update({k: t[k] for k in ('full', 'beside') if k in t})
                    if should_yield(state, t):
                        result = 'memory'
            if result:
                run.stop()
                break
            try:
                run.process.wait(2)
            except subprocess.TimeoutExpired:
                pass
        code = run.process.wait()
        stopped = result == 'memory'
        if not result:
            result = 'memory' if ran_out(ticket['place'], run.started) else 'ok' if code == 0 else 'failed'
        seconds = time.time() - run.started
        used = {'memory': run.peak_memory, 'graphics': run.peak_graphics, 'cores': run.cores(), 'seconds': seconds}
    finally:
        run.close()
    with shared() as state:
        if result != 'cancelled':
            learn(state, ticket, result, used)
        t = mine(state, number)
        again = stopped and t is not None
        if again:
            t.update(status='waiting', reason='runs again', tries=t.get('tries', 0) + 1, now={'memory': 0, 'graphics': 0},
                     pids={}, need=need(state, t['name'], t['kind']))
        with open(HOME / 'history.jsonl', 'a', encoding='utf-8') as f:
            f.write(json.dumps({'time': time.strftime('%Y-%m-%d %H:%M:%S'), 'id': number, 'kind': ticket['kind'], 'name': ticket['name'],
                                'place': Path(ticket['place']).name, 'result': result, 'code': code,
                                'waited': round(ticket['started'] - ticket['queued'], 1), 'beside': ticket.get('beside', 0),
                                **{k: round(v, 2) for k, v in used.items()}}) + '\n')
    say(f"job {number} {result}, code {code}: {seconds / 60:.1f} min, {used['memory']:.1f} GB memory, "
        f"{used['graphics']:.1f} GB graphics memory, {used['cores']:.1f} cores")
    return code, 'again' if again else result


def run(job):
    if os.environ.get('HOAMAT_JOB'):  # part of a job that already has its turn
        return subprocess.call(resolve(job['command']), cwd=job.get('folder'))
    name = job.get('name') or Path(job['command'][0]).name
    number = add(job['kind'], name, job['place'], job.get('script') or name, ' '.join(job['command']))
    try:
        while True:
            ticket = wait(number)
            say(f"job {number} starts: {name}, waited {(time.time() - ticket['queued']) / 60:.1f} min")
            code, result = once(ticket, job)
            if result != 'again':
                return code or (1 if result == 'cancelled' else 0)
            say(f'job {number} was stopped because memory ran out, and waits to run again')
    finally:
        leave(number)


# ---- for people

def status():
    with shared() as state:
        reap(state)
        tickets, limits, pc = state['tickets'], state['limits'], this_pc(state)
    print(f"Free: {pc['memory_free']:.0f} of {pc['memory']:.0f} GB memory" +
          (', {1:.1f} of {0:.1f} GB graphics memory'.format(*pc['graphics']) if pc['graphics'] else '') +
          f", {pc['disk_free']:.0f} GB disk" + ('. Somebody uses the PC: more is kept free' if pc['in_use'] else ''))
    for t in sorted(tickets, key=lambda t: (t['status'] != 'running', rank(t, pc))):
        since = (pc['now'] - (t['started'] if t['status'] == 'running' else t['queued'])) / 60
        print(f"{t['id']:>5} {t['status']:<8} {since:5.1f} min  {t['kind']:<8} {t['name']:<34} {Path(t['place']).name:<26} " +
              (f"{t['now']['memory']:.1f} GB, {t['now']['graphics']:.1f} GB graphics" if t['status'] == 'running' else t['reason']) +
              (' (its queue process is gone, its programs still run)' if t.get('lost') else ''))
    if not tickets:
        print('Nothing runs and nobody waits.')
    if limits:
        print('At once: ' + ', '.join(f"{k} {v['now']} (at most {v['most']})" for k, v in sorted(limits.items()) if k != 'benchmark'))


def stats():
    path = HOME / 'history.jsonl'
    rows = [json.loads(x) for x in path.read_text('utf-8').splitlines()] if path.exists() else []
    print(f"{'job':<38}{'runs':>5}{'ok':>5}{'minutes':>9}{'waited':>8}{'memory':>8}{'graphics':>9}{'cores':>7}{'ran out':>8}")
    for name in sorted({r['name'] for r in rows}):
        of = [r for r in rows if r['name'] == name]
        mean = lambda key: sum(r[key] for r in of) / len(of)
        print(f"{name:<38}{len(of):>5}{sum(r['result'] == 'ok' for r in of):>5}{mean('seconds') / 60:>9.1f}{mean('waited') / 60:>8.1f}"
              f"{max(r['memory'] for r in of):>8.1f}{max(r['graphics'] for r in of):>9.1f}{mean('cores'):>7.1f}"
              f"{sum(r['result'] == 'memory' for r in of):>8}")


def main(arguments):
    what = arguments[0] if arguments else 'status'
    if what == 'run':
        path = Path(arguments[1])
        job = json.loads(path.read_text('utf-8-sig'))
        path.unlink()
        return run(job)
    if what == 'status':
        return status()
    if what == 'stats':
        return stats()
    if what == 'cancel' and len(arguments) == 2:
        return leave(int(arguments[1]))
    raise SystemExit(__doc__)


if __name__ == '__main__':
    try:
        sys.exit(main(sys.argv[1:]))
    except KeyboardInterrupt:
        sys.exit(130)
