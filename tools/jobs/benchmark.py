"""Finds out how many copies of a job this PC should run at once: the number that finishes most jobs per hour.

    benchmark.py <test|render> <worktree> <engine> [--most 8] [--force] [--dry]

Takes the whole PC from the queue, then runs 1, 2, 3 ... copies of the same work side by side. It ends when more copies
bring nothing, when memory gets short or when a copy fails. The best number becomes the limit of the queue.
"""
import argparse, json, os, shutil, sys, time
from pathlib import Path
import queue_jobs as q
import windows

FOREIGN = {'unrealeditor.exe', 'unrealeditor-cmd.exe', 'blender.exe', 'cl.exe', 'link.exe', 'shadercompileworker.exe', 'hoamat.exe'}
GAIN = 1.05  # less than 5 % more jobs per hour is noise


def command(kind, root, engine, out):
    """One copy with its own folder, because copies must not write to the same files."""
    project, log = f'{root}\\game\\Hoamat.uproject', f'-abslog={out}\\run.log'
    common = ['-unattended', '-nopause', '-nosplash', '-nosound', '-multiprocess', log]
    programs = f'{engine}\\Engine\\Binaries\\Win64'
    if kind == 'test':
        return [f'{programs}\\UnrealEditor-Cmd.exe', project, '-ExecCmds=Automation RunTests Hoamat.Animals.; Quit', '-nullrhi',
                '-TestExit=Automation Test Queue Empty', *common]
    return [f'{programs}\\UnrealEditor.exe', project, '/Game/Hoamat/Maps/L_AuerMontan', '-game', '-RenderOffscreen', '-ResX=1280',
            '-ResY=720', '-HoamatAnimalsLook=' + out.as_posix(), '-HoamatAnimalsOnly=dog', *common]


def worked(kind, out):
    log = out / 'run.log'
    text = log.read_bytes() if log.exists() else b''
    if q.NO_MEMORY.search(text) or b'Fatal error' in text:
        return False
    return any(out.glob('*.png')) if kind == 'render' else b'Result={Success' in text


def together(kind, count, folder, make, minutes=30):
    """Runs count copies at once. Returns what was measured."""
    outs = [folder / f'{count}-{i + 1}' for i in range(count)]
    for out in outs:
        shutil.rmtree(out, ignore_errors=True)
        out.mkdir(parents=True)
    began, runs, lowest, short = time.time(), [], 1e9, False
    try:
        for out in outs:
            with open(out / 'output.txt', 'wb') as text:
                runs.append(windows.Measured(make(out), env={**os.environ, 'HOAMAT_JOB': 'benchmark'}, out=text))
        ended = {}
        while len(ended) < count:
            for i, run in enumerate(runs):
                if i not in ended:
                    run.sample()
                    if run.process.poll() is not None:
                        ended[i] = time.time() - began
            lowest = min(lowest, windows.memory()[1])
            if lowest < q.RULES['tight_memory'] or time.time() - began > minutes * 60:
                short = True
                break
            time.sleep(1)
        wall = time.time() - began
        return {'copies': count, 'ok': not short and all(worked(kind, out) for out in outs), 'seconds': round(wall, 1),
                'per_hour': round(count * 3600 / wall, 1), 'lowest_free_memory': round(lowest, 1),
                'memory': round(max(r.peak_memory for r in runs), 2), 'graphics': round(max(r.peak_graphics for r in runs), 2),
                'cores': round(sum(r.cores() for r in runs), 1)}
    finally:
        for run in runs:
            run.close()


def climb(kind, most, folder, make):
    """More copies until it brings nothing twice in a row. Returns (all results, best number)."""
    print('first run, does not count: it fills the caches', flush=True)
    if not together(kind, 1, folder, make)['ok']:
        raise SystemExit(f'A single copy already fails, see {folder}')
    results, best, flat = [], None, 0
    print(f"{'copies':>7}{'seconds':>9}{'per hour':>10}{'GB each':>9}{'graphics':>10}{'cores':>7}{'GB free':>9}")
    for count in range(1, most + 1):
        r = together(kind, count, folder, make)
        results.append(r)
        print(f"{count:>7}{r['seconds']:>9}{r['per_hour']:>10}{r['memory']:>9}{r['graphics']:>10}{r['cores']:>7}{r['lowest_free_memory']:>9}"
              + ('' if r['ok'] else '   failed or out of memory'), flush=True)
        if not r['ok']:
            break
        if best is None or r['per_hour'] > best['per_hour'] * GAIN:
            best, flat = r, 0
        else:
            flat += 1
            if flat == 2:
                break
    if best is None:
        raise SystemExit(f'No run succeeded, see {folder}. The queue keeps its limits.')
    return results, best['copies']


def foreign():
    return sorted({name for name, _, _ in windows.everyone().values() if name in FOREIGN})


def main():
    p = argparse.ArgumentParser()
    p.add_argument('kind', choices=['test', 'render'])
    p.add_argument('root')
    p.add_argument('engine')
    p.add_argument('--most', type=int, default=8)
    p.add_argument('--force', action='store_true')
    p.add_argument('--dry', action='store_true')
    a = p.parse_args()
    folder = Path(a.root) / 'build' / 'benchmark' / a.kind
    make = lambda out: command(a.kind, a.root, a.engine, out)
    if not (Path(a.root) / 'game/Binaries/Win64/UnrealEditor.modules').exists():
        raise SystemExit(f'The game is not built in {a.root}. Run tools\\build-game.ps1 there first.')
    others = foreign()
    if a.dry:
        print('Would run copies of:', *make(folder / '1-1'), sep='\n  ')
        print('In the way now: ' + (', '.join(others) or 'nothing'))
        return
    number = q.add('benchmark', f'benchmark {a.kind}', a.root, 'benchmark', f'benchmark {a.kind}')
    try:
        q.say(f'job {number} waits until all other jobs have ended')
        q.wait(number)
        others = foreign()
        if others and not a.force:
            raise SystemExit(f"Still running outside the queue: {', '.join(others)}. Close them first, the numbers would be wrong.")
        results, best = climb(a.kind, a.most, folder, make)
        with q.shared() as state:
            bound = q.limit(state, a.kind)
            print(f"Best: {best} at once. The queue used {bound['now']} so far.")
            bound.update(now=best, most=best, clean=0)
        with open(q.HOME / 'benchmark.jsonl', 'a', encoding='utf-8') as f:
            f.write(json.dumps({'time': time.strftime('%Y-%m-%d %H:%M:%S'), 'kind': a.kind, 'best': best, 'results': results}) + '\n')
    finally:
        q.leave(number)


if __name__ == '__main__':
    sys.exit(main())
