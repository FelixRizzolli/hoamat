#!/usr/bin/env python3
"""Checks people data against SCHEMA.md.  usage: validate_people.py [--strict] <folder or file> ...
Prints every problem with file, item and field. Exit code 1 on errors (--strict: also on warnings)."""
import collections, json, pathlib, re, sys

ID = re.compile(r'^[a-z][a-z0-9_]*$')
TIME = re.compile(r'^([01]\d|2[0-3]):[0-5]\d$')
DATE = re.compile(r'^(0[1-9]|1[0-2])-(0[1-9]|[12]\d|3[01])$')
LANGUAGE = re.compile(r'^[a-z]{2,3}$')
LISTS = 'calendar towns jobs places activities plans persons relations dialogues remarks hooks'.split()
WEEKDAY = set('mon tue wed thu fri sat sun workday weekend'.split())
SEASON = set('spring summer autumn winter'.split())
WEATHER = set('clear cloudy fog rain storm snow'.split())
TRAITS = set('friendly sociable patient brave helpful humor pious diligent temper forgiving law_abiding'.split())
NEEDS = set('hunger rest social fun faith outdoors shopping'.split())
LANGS = {'de', 'it', 'en', 'lld'}
PLACE_KINDS = set('home farm vineyard orchard field cellar shop bakery bar restaurant hotel office workshop school kindergarten church cemetery square market bus_stop station playground sports park viewpoint doctor townhall fire_station bank post building_site street other'.split())
SPOTS = set('sleep sit sit_table stand stand_bar chat counter desk work_field work_bench work_site kneel sweep tractor load shop pray wait_bus play teach pupil cook garden lean walk'.split())
GESTURES = set('idle talk listen nod shake_head wave shrug point laugh angry scared drink eat write read phone sweep dig prune pick carry load hammer pray kneel sit sleep cook play dance clap umbrella'.split())
MOODS = set('neutral happy sad angry worried proud bored'.split())
RELATIONS = set('spouse partner parent child sibling grandparent grandchild relative friend neighbour colleague boss employee classmate rival'.split())
EVENTS = set('greet greet_back pass chat chat_reply step_aside horn reckless near_miss hit crash_help flee rain shelter cold hot work closed lost_patience farewell panic film call_police threatened give_in fight_back robbed destroyed forgive revenge relief'.split())
OPTIONAL_EVENTS = set('panic film call_police threatened give_in fight_back robbed destroyed forgive revenge relief'.split())
BUILT_IN = {'sleep', 'stay_home', 'shelter'}
PLAN_KEYS = {'weekday', 'season', 'date', 'holiday', 'weather', 'temperature', 'person', 'job', 'town', 'age', 'trait', 'native'}
PERSON_KEYS = {'person', 'job', 'town', 'age', 'trait', 'native'}
ALL_KEYS = PLAN_KEYS | {'time', 'place', 'doing', 'speaks', 'partner', 'met', 'rep', 'town_rep', 'remembers', 'flag', 'hook'}

errors, warnings = [], []
where = ['']
def err(m): errors.append(f'{where[0]}: {m}')
def warn(m): warnings.append(f'{where[0]}: {m}')
def num(v): return isinstance(v, (int, float)) and not isinstance(v, bool)
def strs(v): return isinstance(v, list) and v and all(isinstance(x, str) for x in v)

def fields(o, need, may, at):
    if not isinstance(o, dict): err(f'{at}: must be an object'); return False
    for k in need:
        if k not in o: err(f'{at}: "{k}" is missing')
    for k in o:
        if k not in need and k not in may and not k.startswith('_'): err(f'{at}: unknown field "{k}"')
    return all(k in o for k in need)

def text(t, at, short=0):
    if not isinstance(t, dict): err(f'{at}: text must be an object by language'); return
    for l in ('de', 'it', 'en'):
        if not isinstance(t.get(l), str) or not t[l].strip(): err(f'{at}: text "{l}" is missing')
    for l, s in t.items():
        if l not in ('de', 'it', 'en', 'dialect', 'lld'): err(f'{at}: unknown language "{l}"'); continue
        if not isinstance(s, str): err(f'{at}: "{l}" must be a string'); continue
        rest = re.sub(r'\{(player|name|place|time|day)\}', '', s)
        if '{' in rest or '}' in rest: err(f'{at}: unknown placeholder in "{l}"')
        if short and len(s) > short: warn(f'{at}: "{l}" has {len(s)} characters, more than {short}')

def one_of(v, allowed, at, what):
    for x in v if isinstance(v, list) else [v]:
        if x not in allowed: err(f'{at}: unknown {what} "{x}"')

def rng(v, at, lo=None, hi=None):
    if not (isinstance(v, list) and len(v) == 2 and all(map(num, v)) and v[0] <= v[1]): err(f'{at}: must be [min, max]'); return
    if lo is not None and (v[0] < lo or v[1] > hi): err(f'{at}: outside {lo} to {hi}')

def time_range(v, at):
    if not (isinstance(v, list) and len(v) == 2 and all(isinstance(x, str) and TIME.match(x) for x in v)): err(f'{at}: must be ["HH:MM","HH:MM"]')

def cond(c, allowed, ids, at):
    if not isinstance(c, dict): err(f'{at}: condition must be an object'); return
    for k, v in c.items():
        a = f'{at}.{k}'
        if k.startswith('_'): continue
        if k == 'any':
            if not isinstance(v, list) or not v: err(f'{a}: must be a list of conditions')
            else: [cond(x, allowed, ids, f'{a}[{i}]') for i, x in enumerate(v)]
            continue
        if k == 'not': cond(v, allowed, ids, a); continue
        if k not in ALL_KEYS: err(f'{a}: unknown condition'); continue
        if k not in allowed: err(f'{a}: not allowed here'); continue
        lists = {'weekday': (WEEKDAY, 'weekday'), 'season': (SEASON, 'season'), 'weather': (WEATHER, 'weather'), 'person': (ids['persons'], 'person'),
                 'job': (ids['jobs'], 'job'), 'town': (ids['towns'], 'town'), 'speaks': (LANGS, 'language'), 'partner': (RELATIONS | {'stranger'}, 'relation'),
                 'place': (set(ids['places']) | PLACE_KINDS, 'place'), 'doing': (set(ids['activities']) | ids['tags'] | BUILT_IN, 'activity or tag')}
        if k == 'native':
            if not strs(v) or not all(LANGUAGE.match(x) for x in v): err(f'{a}: must be a list of language codes like "it" or "ro"')
        elif k in lists:
            if not strs(v): err(f'{a}: must be a list of strings')
            else: one_of(v, lists[k][0], a, lists[k][1])
        elif k == 'holiday':
            if isinstance(v, list): one_of(v, ids['calendar'], a, 'holiday')
            elif not isinstance(v, bool): err(f'{a}: must be true, false or a list')
        elif k == 'date':
            if not (isinstance(v, list) and len(v) == 2 and all(isinstance(x, str) and DATE.match(x) for x in v)): err(f'{a}: must be ["MM-DD","MM-DD"]')
        elif k == 'time': time_range(v, a)
        elif k == 'temperature': rng(v, a, -60, 60)
        elif k == 'age': rng(v, a, 0, 130)
        elif k in ('rep', 'town_rep'): rng(v, a, -100, 100)
        elif k == 'met':
            if not isinstance(v, bool): err(f'{a}: must be true or false')
        elif k == 'trait':
            if not isinstance(v, dict): err(f'{a}: must be an object'); continue
            for t, r in v.items(): one_of(t, TRAITS, a, 'trait'); rng(r, f'{a}.{t}', 0, 1)
        elif k == 'remembers':
            if fields(v, ['what'], ['days', 'min'], a):
                if not isinstance(v['what'], str) or not ID.match(v['what']): err(f'{a}.what: not an id')
                for n in ('days', 'min'):
                    if n in v and not num(v[n]): err(f'{a}.{n}: must be a number')
        elif k == 'flag':
            if not (isinstance(v, str) or isinstance(v, dict)): err(f'{a}: must be a name or an object')
        elif k == 'hook':
            if not isinstance(v, dict): err(f'{a}: must be an object'); continue
            for h, s in v.items():
                if h not in ids['hooks']: err(f'{a}: unknown hook "{h}"')
                else: one_of(s, ids['hooks'][h].get('states', []), a, 'state')

def effects(l, ids, at):
    if not isinstance(l, list): err(f'{at}: must be a list'); return
    for i, e in enumerate(l):
        a = f'{at}[{i}]'
        if not isinstance(e, dict) or len(e) != 1: err(f'{a}: must have exactly one key'); continue
        k, v = next(iter(e.items()))
        if k in ('rep', 'town_rep'):
            if not num(v) or abs(v) > 100: err(f'{a}.{k}: must be a number, -100 to 100')
        elif k == 'rep_of':
            if fields(v, ['person', 'add'], [], a): one_of(v['person'], ids['persons'], a, 'person')
        elif k == 'flag':
            if not isinstance(v, dict): err(f'{a}.flag: must be an object')
        elif k == 'remember':
            if not isinstance(v, str) or not ID.match(v): err(f'{a}.remember: not an id')
        elif k == 'hook':
            if not isinstance(v, dict): err(f'{a}.hook: must be an object'); continue
            for h, s in v.items():
                if h not in ids['hooks']: err(f'{a}: unknown hook "{h}"')
                elif s not in ids['hooks'][h].get('states', []): err(f'{a}: hook "{h}" has no state "{s}"')
        elif k == 'gesture': one_of(v, GESTURES, a, 'gesture')
        elif k == 'lead_to': one_of(v, ids['places'], a, 'place')
        elif k == 'event': fields(v, ['name'], ['value'], a)
        else: err(f'{a}: unknown effect "{k}"')

def is_time(o, k, at):
    if k in o and not (isinstance(o[k], str) and TIME.match(o[k])): err(f'{at}.{k}: must be "HH:MM"')

def blocks(bs, ids, at, uses):
    seen = set()
    if not isinstance(bs, list): err(f'{at}: must be a list'); return
    for i, b in enumerate(bs):
        a = f'{at}[{b.get("id", i) if isinstance(b, dict) else i}]'
        if not fields(b, ['id', 'do', 'at', 'from', 'to'], ['when', 'must', 'priority', 'chance', 'jitter', 'with'], a): continue
        if b['id'] in seen: err(f'{a}: id used twice')
        seen.add(b['id'])
        is_time(b, 'from', a); is_time(b, 'to', a)
        if b['from'] == b['to']: err(f'{a}: from and to are the same')
        cond(b.get('when', {}), PLAN_KEYS, ids, f'{a}.when')
        do = b['do'] if isinstance(b['do'], list) else [{'id': b['do'], 'weight': 1}]
        for d in do:
            if not isinstance(d, dict) or 'id' not in d: err(f'{a}.do: must be an activity id or a list of id and weight'); continue
            one_of(d['id'], set(ids['activities']) | BUILT_IN, a, 'activity')
            uses.append((a, d['id'], b['at']))
        if b['at'] not in ('@home', '@work', '@school', '@church', '@any') and b['at'] not in ids['places']: err(f'{a}.at: unknown place "{b["at"]}"')
        if 'chance' in b and not (num(b['chance']) and 0 <= b['chance'] <= 1): err(f'{a}.chance: 0 to 1')
        if 'priority' in b and b['priority'] not in range(10): err(f'{a}.priority: 0 to 9')
        if 'jitter' in b and not (num(b['jitter']) and 0 <= b['jitter'] <= 120): err(f'{a}.jitter: 0 to 120')
        if 'with' in b and b['with'] != 'family':
            if strs(b['with']): one_of(b['with'], ids['persons'], a, 'person')
            else: err(f'{a}.with: "family" or a list of person ids')

def main(args):
    strict = '--strict' in args
    files = []
    for p in map(pathlib.Path, [a for a in args if not a.startswith('--')]):
        files += sorted(p.rglob('*.json')) if p.is_dir() else [p]
    if not files: print(__doc__); return 2
    data = {l: [] for l in LISTS}
    for f in files:
        where[0] = f.name
        try: d = json.loads(f.read_text(encoding='utf-8'))
        except (ValueError, OSError) as e: err(f'cannot be read: {e}'); continue
        if not isinstance(d, dict): err('must be an object'); continue
        if d.get('version') != 1: err('"version": 1 is missing')
        for k, v in d.items():
            if k == 'version' or k.startswith('_'): continue
            if k not in LISTS: err(f'unknown list "{k}"'); continue
            if not isinstance(v, list): err(f'"{k}" must be a list'); continue
            data[k] += [(f.name, x) for x in v]
    ids = {}
    for l in LISTS:
        ids[l] = {}
        for i, (f, o) in enumerate(data[l]):
            where[0] = f'{f} {l}[{i}]'
            if l == 'relations': continue
            if not isinstance(o, dict) or not isinstance(o.get('id'), str): err('"id" is missing'); continue
            if not ID.match(o['id']): err(f'bad id "{o["id"]}"')
            if o['id'] in ids[l]: err(f'id "{o["id"]}" used twice')
            ids[l][o['id']] = o
    ids['tags'] = {t for a in ids['activities'].values() for t in a.get('tags', []) if isinstance(t, str)}
    def each(l):
        for i, (f, o) in enumerate(data[l]):
            if isinstance(o, dict):
                where[0] = f'{f} {l} {o.get("id", i)}'
                yield o

    for o in each('calendar'):
        if fields(o, ['id', 'name'], ['date', 'easter', 'to', 'kind'], ''):
            text(o['name'], 'name')
            if ('date' in o) == ('easter' in o): err('needs either "date" or "easter"')
            for k in ('date', 'to'):
                if k in o and not (isinstance(o[k], str) and DATE.match(o[k])): err(f'{k}: must be "MM-DD"')
            one_of(o.get('kind', 'public'), {'public', 'feast', 'school'}, 'kind', 'kind')
    for o in each('towns'):
        if fields(o, ['id', 'name', 'centre'], [], ''): text(o['name'], 'name')
    for o in each('jobs'):
        if fields(o, ['id', 'name', 'plan'], ['name_f', 'outfit'], ''):
            text(o['name'], 'name'); one_of(o['plan'], ids['plans'], 'plan', 'plan')
            if 'name_f' in o: text(o['name_f'], 'name_f')
    capacity = {}
    for o in each('places'):
        if not fields(o, ['id', 'kind', 'town', 'name', 'pos'], ['yaw', 'radius', 'indoor', 'shelter', 'open', 'spots', 'auto', 'building', 'height', 'path', 'points', 'outside', 'behind', 'groups', 'seat'], ''): continue
        one_of(o['kind'], PLACE_KINDS, 'kind', 'place kind'); one_of(o['town'], ids['towns'], 'town', 'town'); text(o['name'], 'name')
        if not (isinstance(o['pos'], list) and len(o['pos']) == 2 and all(map(num, o['pos']))): err('pos: must be [x, y] in metres')
        elif max(map(abs, o['pos'])) > 100000: err('pos: too far away, metres from 46.5 N 11.35 E expected')
        for i, r in enumerate(o.get('open', [])):
            if fields(r, ['from', 'to'], ['when'], f'open[{i}]'):
                is_time(r, 'from', f'open[{i}]'); is_time(r, 'to', f'open[{i}]'); cond(r.get('when', {}), PLAN_KEYS, ids, f'open[{i}].when')
        cap, seen = collections.Counter(), set()
        for s in o.get('spots', []):
            if fields(s, ['id', 'kind', 'offset'], ['yaw', 'group', 'indoor'], 'spots'):
                if s['id'] in seen: err(f'spot "{s["id"]}" twice')
                seen.add(s['id']); one_of(s['kind'], SPOTS, f'spot {s["id"]}', 'spot kind'); cap[s['kind']] += 1
                if not (isinstance(s['offset'], list) and len(s['offset']) == 2 and all(map(num, s['offset']))): err(f'spot {s["id"]}: offset must be [x, y]')
        for k, n in o.get('auto', {}).items():
            one_of(k, SPOTS, 'auto', 'spot kind')
            if not isinstance(n, int) or not 0 < n <= 200: err(f'auto.{k}: must be 1 to 200')
            else: cap[k] += n
        for i, q in enumerate(o.get('path', [])):
            if not (isinstance(q, list) and len(q) == 3 and all(map(num, q))): err(f'path[{i}]: must be [x, y, height]')
        for w in ('points', 'outside', 'behind'):
            for k, rows in o.get(w, {}).items():
                one_of(k, SPOTS, w, 'spot kind'); cap[k] += len(rows)
                for i, q in enumerate(rows):
                    if not (isinstance(q, list) and len(q) >= 3 and all(map(num, q)) and (len(q) < 5 or len(q) % 2 == 0)): err(f'{w}.{k}[{i}]: must be [x, y, height], then direction, then corners x, y')
        if not cap: warn('has no spots')
        capacity[o['id']] = cap
    for o in each('activities'):
        if not fields(o, ['id', 'name', 'spot'], ['tags', 'place_kinds', 'minutes', 'outdoor', 'any_weather', 'gesture', 'prop', 'free_time', 'gives'], ''): continue
        text(o['name'], 'name')
        if strs(o['spot']): one_of(o['spot'], SPOTS, 'spot', 'spot kind')
        else: err('spot: must be a list')
        one_of(o.get('place_kinds', []), PLACE_KINDS, 'place_kinds', 'place kind')
        if 'gesture' in o: one_of(o['gesture'], GESTURES, 'gesture', 'gesture')
        if 'minutes' in o: rng(o['minutes'], 'minutes', 1, 1440)
        for n, v in o.get('gives', {}).items():
            one_of(n, NEEDS, 'gives', 'need')
            if not num(v): err(f'gives.{n}: must be a number')
        ft = o.get('free_time')
        if ft is not None and fields(ft, [], ['base', 'needs', 'max_per_day', 'max_distance', 'traits', 'times', 'when'], 'free_time'):
            one_of(list(ft.get('needs', {})), NEEDS, 'free_time.needs', 'need'); one_of(list(ft.get('traits', {})), TRAITS, 'free_time.traits', 'trait')
            for i, t in enumerate(ft.get('times', [])): time_range(t, f'free_time.times[{i}]')
            cond(ft.get('when', {}), PLAN_KEYS, ids, 'free_time.when')
            if 'minutes' not in o: err('free_time needs "minutes"')
    acts = ids['activities']
    plan_uses = {}
    def spots_of(a): return acts[a].get('spot', []) if a in acts else ['sleep', 'sit', 'stand']
    def fits(a, place): return any(capacity.get(place, {}).get(s) for s in spots_of(a))
    for o in each('plans'):
        if fields(o, ['id', 'blocks'], ['wake', 'sleep'], ''):
            is_time(o, 'wake', ''); is_time(o, 'sleep', ''); u = []
            blocks(o['blocks'], ids, 'blocks', u); plan_uses[o['id']] = u
    residents, last = collections.Counter(), collections.Counter()
    for o in each('persons'):
        if not fields(o, 'id first last gender born town job home traits languages'.split(),
                      'work school church plan mother_tongue speaks_dialect vehicle look likes blocks bio'.split(), ''): continue
        one_of(o['gender'], {'f', 'm', 'd'}, 'gender', 'gender'); one_of(o['town'], ids['towns'], 'town', 'town'); one_of(o['job'], ids['jobs'], 'job', 'job')
        if not re.match(r'^(19|20)\d\d-(0[1-9]|1[0-2])-(0[1-9]|[12]\d|3[01])$', str(o['born'])): err('born: must be "YYYY-MM-DD"')
        for k in ('home', 'work', 'school', 'church'):
            if k in o: one_of(o[k], ids['places'], k, 'place')
        residents[o['home']] += 1; last[(o['first'], o['last'])] += 1
        for t, v in o['traits'].items():
            one_of(t, TRAITS, 'traits', 'trait')
            if not num(v) or not 0 <= v <= 1: err(f'traits.{t}: 0 to 1')
        for l, v in o['languages'].items(): one_of(l, LANGS, 'languages', 'language'); one_of(v, {'native', 'good', 'little'}, f'languages.{l}', 'level')
        tongue = o.get('mother_tongue', o.get('_mother_tongue'))
        if tongue is not None and (not isinstance(tongue, str) or not LANGUAGE.match(tongue)): err('mother_tongue: must be a language code like "ro"')
        if 'native' not in o['languages'].values() and not tongue: err('languages: needs one "native", or "mother_tongue" for another language')
        if not o['languages']: err('languages: needs at least one that the game has')
        if 'vehicle' in o and fields(o['vehicle'], ['type'], ['for'], 'vehicle'): one_of(o['vehicle'].get('for', []), {'work', 'far', 'always'}, 'vehicle.for', 'use')
        for a, v in o.get('likes', {}).items():
            one_of(a, acts, 'likes', 'activity')
            if not num(v) or not 0 <= v <= 3: err(f'likes.{a}: 0 to 3')
        if 'bio' in o: text(o['bio'], 'bio')
        plan = o.get('plan') or ids['jobs'].get(o['job'], {}).get('plan')
        if 'plan' in o: one_of(o['plan'], ids['plans'], 'plan', 'plan')
        u = []
        blocks(o.get('blocks', []), ids, 'blocks', u)
        for at, act, pl in plan_uses.get(plan, []) + u:
            if pl.startswith('@') and pl != '@any':
                if pl == '@church' and 'church' not in o:
                    if not any(x.get('kind') == 'church' for x in ids['places'].values()): err(f'{plan} {at}: there is no church')
                    continue
                pl = o.get(pl[1:])
                if not pl: err(f'plan "{plan}" {at} needs "{pl or at}" but the person has none'); continue
            if pl in ids['places'] and act in acts and not fits(act, pl): err(f'plan "{plan}" {at}: place "{pl}" has no spot of kind {spots_of(act)} for "{act}"')
            if pl == '@any' and act in acts and not any(fits(act, q) and (not acts[act].get('place_kinds') or ids['places'][q]['kind'] in acts[act]['place_kinds']) for q in capacity):
                err(f'plan "{plan}" {at}: no place anywhere fits "{act}"')
    where[0] = 'homes'
    for h, n in residents.items():
        if h in capacity and capacity[h]['sleep'] < n: err(f'"{h}": {n} persons, but {capacity[h]["sleep"]} spots of kind sleep')
    for (a, b), n in last.items():
        if n > 1: warn(f'{n} persons are called {a} {b}')
    pairs = set()
    for o in each('relations'):
        if fields(o, ['a', 'b', 'kind'], ['closeness'], ''):
            one_of([o['a'], o['b']], ids['persons'], '', 'person'); one_of(o['kind'], RELATIONS, 'kind', 'relation')
            p = frozenset((o['a'], o['b']))
            if len(p) == 1: err('a and b are the same person')
            if p in pairs: warn(f'pair {o["a"]} / {o["b"]} twice, the first counts')
            pairs.add(p)
            if 'closeness' in o and not (num(o['closeness']) and -1 <= o['closeness'] <= 1): err('closeness: -1 to 1')
    fallback = False
    for o in each('dialogues'):
        if not fields(o, ['id', 'who', 'start', 'nodes'], ['when', 'priority', 'repeat'], ''): continue
        cond(o['who'], PERSON_KEYS, ids, 'who'); cond(o.get('when', {}), ALL_KEYS, ids, 'when')
        one_of(o.get('repeat', 'always'), {'always', 'daily', 'once'}, 'repeat', 'value')
        fallback |= not o['who'] and not o.get('when') and o.get('repeat', 'always') == 'always'
        N = o['nodes']
        if not isinstance(N, dict): err('nodes: must be an object'); continue
        if o['start'] not in N: err(f'start: node "{o["start"]}" is missing'); continue
        for k, n in N.items():
            if not fields(n, ['text'], ['gesture', 'mood', 'effects', 'choices', 'next', 'voice'], f'node {k}'): continue
            for i, t in enumerate(n['text'] if isinstance(n['text'], list) else [n['text']]): text(t, f'node {k} text {i}')
            if 'gesture' in n: one_of(n['gesture'], GESTURES, f'node {k}', 'gesture')
            if 'mood' in n: one_of(n['mood'], MOODS, f'node {k}', 'mood')
            effects(n.get('effects', []), ids, f'node {k}.effects')
            if 'choices' in n and 'next' in n: err(f'node {k}: either "choices" or "next"')
            if 'next' in n: one_of(n['next'], N, f'node {k}.next', 'node')
            free = False
            for i, c in enumerate(n.get('choices', [])):
                a = f'node {k} choice {i}'
                if not fields(c, ['text'], ['when', 'effects', 'next'], a): continue
                text(c['text'], a); effects(c.get('effects', []), ids, a); cond(c.get('when', {}), ALL_KEYS, ids, f'{a}.when'); free |= not c.get('when')
                if 'next' in c: one_of(c['next'], N, f'{a}.next', 'node')
            if n.get('choices') and not free: err(f'node {k}: at least one choice must have no "when"')
        seen, todo = set(), [o['start']]
        while todo:
            k = todo.pop()
            if k in seen or k not in N: continue
            seen.add(k); n = N[k]; todo += [c['next'] for c in n.get('choices', []) if 'next' in c] + ([n['next']] if 'next' in n else [])
        for k in set(N) - seen: warn(f'node "{k}" is never reached')
        ends = {k for k in seen if ('choices' not in N[k] and 'next' not in N[k]) or any('next' not in c for c in N[k].get('choices', []))}
        grown = True
        while grown:
            more = {k for k in seen - ends if N[k].get('next') in ends or any(c.get('next') in ends for c in N[k].get('choices', []))}
            grown = bool(more); ends |= more
        for k in seen - ends: err(f'node "{k}" can never end')
    covered = set()
    for o in each('remarks'):
        if not fields(o, ['id', 'event', 'texts'], ['who', 'when', 'priority', 'cooldown', 'gesture'], ''): continue
        one_of(o['event'], EVENTS, 'event', 'event'); cond(o.get('who', {}), PERSON_KEYS, ids, 'who'); cond(o.get('when', {}), ALL_KEYS, ids, 'when')
        if 'gesture' in o: one_of(o['gesture'], GESTURES, 'gesture', 'gesture')
        if not isinstance(o['texts'], list) or not o['texts']: err('texts: must be a list'); continue
        for i, t in enumerate(o['texts']): text(t, f'texts[{i}]', 60)
        if not o.get('who') and not o.get('when'): covered.add(o['event'])
    for o in each('hooks'):
        if not fields(o, ['id', 'giver', 'target', 'state', 'states', 'title'], [], ''): continue
        one_of(o['giver'], ids['persons'], 'giver', 'person'); text(o['title'], 'title')
        if o['state'] not in o['states']: err('state: not in states')
        t = o['target']
        if not isinstance(t, dict) or len(t) != 1 or next(iter(t)) not in ('place', 'person', 'item'): err('target: exactly one of place, person, item')
        elif 'item' not in t: k, v = next(iter(t.items())); one_of(v, ids[k + 's'], 'target', k)
    where[0] = 'all'
    if ids['persons']:
        if not fallback: warn('no dialogue fits everybody (empty "who", no "when", repeat always)')
        for e in sorted(EVENTS - covered - OPTIONAL_EVENTS): warn(f'event "{e}" has no remark without "who" and "when"')
    for m in warnings: print('warning', m)
    for m in errors: print('ERROR', m)
    print(f'{len(files)} files:', ', '.join(f'{len(data[l])} {l}' for l in LISTS))
    print(f'{len(errors)} errors, {len(warnings)} warnings')
    return 1 if errors or (strict and warnings) else 0

if __name__ == '__main__': sys.exit(main(sys.argv[1:]))
