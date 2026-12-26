# The job queue

Many agents share one PC. Everything heavy (Unreal, Blender, compiling) goes through one queue, for all worktrees and
all sessions, also those that work through SSH. It starts as many jobs at once as fit, and measures each one.

## Use

| Command | What it does |
|---|---|
| `tools\test-*.ps1`, `import-*.ps1`, `build-*.ps1` | queue by themselves, use them as before |
| `tools\build-game.ps1` | compiles the editor target, `-Target Hoamat` the game |
| `tools\run-job.ps1 <kind> <command>` | any other heavy command, for example `tools\run-job.ps1 blender blender.exe -b --python x.py` |
| `tools\jobs.ps1` | what runs, who waits and for what |
| `tools\jobs.ps1 stats` | what each job needed so far |
| `tools\jobs.ps1 cancel 12` | stops job 12, or takes it out of the queue |
| `tools\benchmark.ps1 test` or `render` | finds the best number of jobs at once |

- A turn can take a while: run these scripts in the background, not with a short time limit.
- A job ends with its command. What the command leaves running is stopped, so do not use the queue to open an editor and keep it open.
- The exit code is that of the command. Lines of the queue begin with `QUEUE`.

## Who goes first

First come, first served, but long jobs let others go ahead for some minutes (`head_start` in `tools/jobs/kinds.json`);
a bake two hours by day and not at all at night. Small jobs may pass a large one that does not fit yet, for 15 minutes.
A job that needs more than the PC has, such as a full bake, runs alone.

In one worktree, nothing else runs while it is built, imported or baked, and no script runs twice, because both would
write the same files.

## How much at once

- Before the first run a job counts with the values of its kind in `kinds.json`, afterwards with the most it needed in
  its last ten good runs, plus 15 %. Runs under 20 seconds do not count.
- The queue looks at the memory and graphics memory that are really free, so it also makes room for programs outside the
  queue. While somebody uses mouse or keyboard, it keeps more free.
- Each kind has a limit. After five good runs at the limit it rises by one, when memory runs out it falls by one.
- When memory is nearly gone, the youngest test or picture job is stopped and runs again later, at most twice.

`tools\benchmark.ps1` sets the limit to the number that finishes most jobs per hour. It waits until all other jobs have
ended and refuses to start while Unreal, Blender or a compiler runs outside the queue.

## Files

Everything is in `%USERPROFILE%\.hoamat-jobs`: `state.json` (queue, measured needs, limits), `history.jsonl` (every job),
`benchmark.jsonl`. Deleting the folder while nothing runs starts from zero.

`python tools\jobs\test_queue.py` tests the queue with small processes and a folder of its own.

## The hook

`tools/jobs/guard.py` is a hook that runs before each shell command of an agent and refuses to start Unreal, Blender or a
build directly. It has to be entered in the user settings of the agents, as `PreToolUse` for `Bash|PowerShell`, with the
path in the main checkout. It does not see programs that are started inside a script file.
