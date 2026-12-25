"""Hook for the shell tools of agents: refuses to start Unreal, Blender or a build past the queue.

Reads the planned command as JSON from the input and answers with a refusal, or with nothing. Only what stands where
a command stands counts, so searching for "UnrealEditor" or listing its processes stays possible. It catches habits,
not intent: a program started from inside a script file is not seen. When unsure it lets the command through.
"""
import json, re, sys

HEAVY = {'unrealeditor': 'render', 'unrealeditor-cmd': 'test', 'blender': 'blender', 'build.bat': 'build', 'rebuild.bat': 'build',
         'runuat': 'cook', 'runuat.bat': 'cook', 'unrealbuildtool': 'build'}
# words in front of the real command
BEFORE = {'&', 'if', 'then', 'else', 'do', 'while', 'until', '!', 'time', 'exec', 'nohup', 'env', 'nice', 'start', 'start-process',
          'saps', 'call', 'cmd', 'command', 'try', 'winpty', '{', '}', '-passthru', '-wait', '-nonewwindow', '-filepath', 'stdbuf'}
PIECE = re.compile(r'''"(?:[^"\\]|\\.)*"|'[^']*'|\$\(|&&|\|\||[;|()\n`]|[^\s"'();|`]+|\s+''')
HEREDOC = re.compile(r"<<-?\s*(['\"]?)(\w+)\1([^\n]*)\n.*?\n\s*\2(?=\n|$)", re.S)
HERE_STRING = re.compile(r"@(['\"])\r?\n.*?\r?\n\1@", re.S)
ASSIGN = re.compile(r'^(?:\$(?:env:)?)?(\w+)=(.*)$', re.S)


def words(command):
    """The command as lists of words, one list for each simple command."""
    lines, line, word = [], [], ''
    for piece in PIECE.findall(command.replace('\\\n', ' ').replace('`\n', ' ')):
        if piece.isspace() and '\n' not in piece or piece in {';', '|', '||', '&&', '(', ')', '$(', '`'} or '\n' in piece and piece.isspace():
            if word:
                line.append(word)
                word = ''
            if not (piece.isspace() and '\n' not in piece):
                lines.append(line)
                line = []
        else:
            word += piece[1:-1] if piece[0] in '"\'' and len(piece) > 1 else piece
    return [x for x in lines + [line + ([word] if word else [])] if x]


def heavy(command, known=None, depth=0):
    """The heavy program that the command starts, or None."""
    known = {} if known is None else known
    command = HERE_STRING.sub("''", HEREDOC.sub(r'\3', command))
    for line in words(command):
        # $x = 'path' in PowerShell, x='path' in sh
        if len(line) > 2 and line[0].startswith('$') and line[1] == '=':
            known[line[0][1:].lower()] = line[2]
            line = line[2:]
            if len(line) == 1 and line[0] != '&':
                continue
        while line:
            first = line[0]
            given = ASSIGN.match(first)
            if given:
                known[given[1].lower()] = given[2]
            elif not (first.lower() in BEFORE or re.fullmatch(r'/[cCsSbB]|-n?\d+|-[nk]|\d+[smh]?|timeout|--?(?:foreground|kill-after\S*|signal\S*)', first)):
                break
            line = line[1:]
        if not line:
            continue
        first = line[0]
        variable = re.fullmatch(r'\$\{?(\w+)\}?', first)
        if variable:
            first = known.get(variable[1].lower(), first)
        name = re.split(r'[/\\]', first)[-1].lower()
        name = name[:-4] if name.endswith('.exe') else name
        if name in HEAVY:
            # asking for the version or the help needs no turn
            if any(x.lower() in {'--version', '-v', '--help', '-h', '-help'} for x in line[1:]):
                continue
            return name
        if name in {'bash', 'sh', 'powershell', 'pwsh', 'eval', 'invoke-expression', 'iex'} and depth < 3:
            for i, x in enumerate(line[1:], 1):
                if x.lower() in {'-c', '-lc', '-command'} or name in {'eval', 'invoke-expression', 'iex'}:
                    inner = ' '.join(line[i if name in {'eval', 'invoke-expression', 'iex'} else i + 1:])
                    found = heavy(inner, known, depth + 1)
                    if found:
                        return found
                    break
    return None


def main():
    asked = json.load(sys.stdin)
    command = (asked.get('tool_input') or {}).get('command') or ''
    if 'hoamat' not in (command + ' ' + (asked.get('cwd') or '')).lower():
        return  # other projects on this PC
    found = heavy(command)
    if not found:
        return
    kind = HEAVY[found]
    use = 'tools\\build-game.ps1' if kind == 'build' else f'tools\\run-job.ps1 {kind} <command>'
    print(json.dumps({'hookSpecificOutput': {'hookEventName': 'PreToolUse', 'permissionDecision': 'deny', 'permissionDecisionReason':
          f'{found} has to go through the queue of this PC, which all agents share. Use {use}, or the matching script in tools\\ '
          '(test-*.ps1, import-*.ps1, build-*.ps1), they queue by themselves. A turn can take a while: run it in the background. '
          'If these scripts are missing in your worktree, merge main first. Who runs and waits: tools\\jobs.ps1. More: docs\\job-queue.md.'}}))


if __name__ == '__main__':
    try:
        main()
    except Exception as error:  # a broken hook must not stop the work
        print(f'guard: {error}', file=sys.stderr)
