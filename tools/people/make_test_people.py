"""Writes an invented set of 300 persons for the automated tests, not for the game.
usage: make_test_people.py <folder> [persons]      The same call always writes the same files."""
import json, math, pathlib, random, sys

out = pathlib.Path(sys.argv[1])
wanted = int(sys.argv[2]) if len(sys.argv) > 2 else 300
out.mkdir(parents=True, exist_ok=True)
rnd = random.Random(7)


def t(de, it=None, en=None, **more):
    return {'de': de, 'it': it or de, 'en': en or de, **more}


TOWNS = {'montan': (-3640, 18800, 0.34), 'auer': (-3960, 17000, 0.36), 'neumarkt': (-6020, 20360, 0.22), 'pinzon': (-4230, 20050, 0.08)}
WORK, WEEK = {'weekday': ['workday'], 'holiday': False}, {'weekday': ['workday', 'sat'], 'holiday': False}
places, persons, relations = [], [], []


def place(id, kind, town, pos, auto, open=None, **more):
    p = {'id': id, 'kind': kind, 'town': town, 'name': t(id), 'pos': [round(pos[0], 1), round(pos[1], 1)], 'yaw': rnd.randrange(0, 360, 15), 'auto': auto, **more}
    if open:
        p['open'] = open
    places.append(p)
    return id


INSIDE = {'indoor': True, 'shelter': True}
HOURS = [{'when': WEEK, 'from': '08:00', 'to': '12:30'}, {'when': WORK, 'from': '15:00', 'to': '19:00'}]
SCHOOL = {'weekday': ['workday'], 'holiday': False, 'not': {'any': [{'holiday': ['summer_break']}, {'holiday': ['christmas_break']}]}}


def near(town, metres):
    x, y, _ = TOWNS[town]
    a = rnd.uniform(0, 2 * math.pi)
    r = metres * math.sqrt(rnd.uniform(0.05, 1))
    return x + r * math.cos(a), y + r * math.sin(a)


for town, (x, y, share) in TOWNS.items():
    big = share > 0.1
    place(f'square_{town}', 'square', town, (x, y), {'sit': 10, 'chat': 16, 'stand': 14, 'sweep': 2, 'walk': 12, 'play': 4}, radius=25)
    place(f'church_{town}', 'church', town, (x + 40, y - 30), {'pray': 90, 'stand': 12}, **INSIDE)
    place(f'bus_{town}', 'bus_stop', town, (x - 60, y + 25), {'wait_bus': 8}, shelter=True)
    place(f'walk_{town}', 'viewpoint', town, (x + 260, y + 120), {'walk': 20, 'sit': 6, 'stand': 6})
    for i in range(3 if big else 1):
        place(f'bar_{town}_{i}', 'bar', town, near(town, 150), {'counter': 2, 'stand_bar': 8, 'sit_table': 16, 'sweep': 1},
              [{'when': {'weekday': [d for d in 'mon tue wed thu fri sat sun'.split() if d != ('mon', 'tue', 'wed')[i]]}, 'from': '06:30', 'to': '23:30'}], **INSIDE)
    place(f'bakery_{town}', 'bakery', town, near(town, 90), {'counter': 2, 'work_bench': 2, 'shop': 8, 'stand_bar': 4}, [{'when': WEEK, 'from': '06:30', 'to': '12:30'}, {'when': {'weekday': ['sun']}, 'from': '07:00', 'to': '11:00'}], **INSIDE)
    if big:
        place(f'shop_{town}', 'shop', town, near(town, 120), {'counter': 4, 'load': 2, 'shop': 25}, HOURS, **INSIDE)
        place(f'school_{town}', 'school', town, near(town, 220), {'pupil': 90, 'teach': 8}, **INSIDE)
        place(f'playground_{town}', 'playground', town, near(town, 200), {'play': 14, 'sit': 8, 'stand': 6})
        place(f'office_{town}', 'office', town, near(town, 180), {'desk': 30}, **INSIDE)
        place(f'workshop_{town}', 'workshop', town, near(town, 300), {'work_bench': 25}, **INSIDE)
    for i in range(3 if big else 1):
        place(f'vineyard_{town}_{i}', 'vineyard', town, near(town, 700), {'work_field': 14, 'tractor': 2}, radius=40)

JOBS = {'vintner': ('vineyard', 0.2), 'clerk': ('office', 0.2), 'craftsman': ('workshop', 0.2), 'shopkeeper': ('shop', 0.05), 'teacher': ('school', 0.06), 'baker': ('bakery', 0.03), 'barkeeper': ('bar', 0.08)}
limits = {'shop': 3, 'school': 6, 'bakery': 2, 'bar': 2, 'office': 28, 'workshop': 24, 'vineyard': 12}
used = {}


def job_for(town):
    towns = [town] * 3 + [x for x in TOWNS if TOWNS[x][2] > 0.1]
    for _ in range(40):
        job = rnd.choices(list(JOBS), [w for _, w in JOBS.values()])[0]
        kind = JOBS[job][0]
        options = [p['id'] for p in places if p['kind'] == kind and p['town'] in towns and used.get(p['id'], 0) < limits[kind]]
        if options:
            work = rnd.choice(options)
            used[work] = used.get(work, 0) + 1
            return job, work
    return 'pensioner', None


FEMALE = 'Anna Maria Vroni Greta Lisa Elisabeth Monika Sabine Karin Petra Giulia Chiara Laura Martina Sofia Klara Rosa Emma Lena Paola'.split()
MALE = 'Sepp Hans Luis Franz Toni Karl Georg Paul Peter Markus Andreas Florian Lukas Matteo Marco Luca Davide Jakob Simon Elias'.split()
LAST = [a + b for a in 'Ober Unter Mitter Nieder Hoch Stein Wald Bach'.split() for b in 'hauser egger berger huber moser gruber'.split()]
rnd.shuffle(LAST)


def person(last, gender, year, town, home, job, work=None, school=None):
    first = rnd.choice(FEMALE if gender == 'f' else MALE)
    p = {'id': f'p{len(persons):03d}_{first}_{last}'.lower(), 'first': first, 'last': last, 'gender': gender, 'born': f'{year}-{rnd.randint(1, 12):02d}-{rnd.randint(1, 28):02d}',
         'town': town, 'job': job, 'home': home, 'church': f'church_{town}',
         'traits': {k: round(min(1, max(0, rnd.gauss(0.5, 0.22))), 2) for k in 'friendly sociable patient brave helpful humor pious diligent temper forgiving law_abiding'.split()},
         'languages': rnd.choices([{'de': 'native', 'it': 'good'}, {'it': 'native', 'de': 'good'}, {'de': 'native', 'it': 'little', 'en': 'good'}], [5, 3, 2])[0],
         'look': {'height': round(rnd.gauss(1.66 if gender == 'f' else 1.79, 0.06), 2) if year < 2010 else 1.2, 'outfit': rnd.choice(['casual', 'work', 'smart', 'farm'])}}
    if work:
        p['work'] = work
    if school:
        p['school'] = school
    if year < 2006 and rnd.random() < 0.75:
        p['vehicle'] = {'type': rnd.choice(['golf', 'citycar', 'fendt' if job == 'vintner' else 'golf', 'bicycle']), 'for': ['far', 'work'] if job == 'vintner' else ['far']}
    persons.append(p)
    return p['id']


for town, (x, y, share) in TOWNS.items():
    count, house = 0, 0
    target = round(wanted * share)
    while count < target:
        last = LAST[(house * 7 + len(places)) % len(LAST)]
        size = min(target - count, rnd.choices([1, 2, 3, 4, 5], [2, 4, 3, 4, 1])[0])
        ring = 1 + house // 10
        a = house * 0.63 + ring
        home = place(f'home_{town}_{house}', 'home', town, (x + (60 + 45 * ring) * math.cos(a), y + (60 + 45 * ring) * math.sin(a)), {'sleep': size, 'sit_table': 6, 'sit': size, 'cook': 1, 'garden': 2}, **INSIDE)
        old = size <= 2 and rnd.random() < 0.5
        year = rnd.randint(1940, 1960) if old else rnd.randint(1965, 1995)
        job, work = ('pensioner', None) if old else job_for(town)
        a1 = person(last, 'f' if rnd.random() < 0.5 else 'm', year, town, home, job, work)
        if size > 1:
            job, work = ('pensioner', None) if old else job_for(town)
            b1 = person(last, 'm' if persons[-1]['gender'] == 'f' else 'f', year + rnd.randint(-4, 4), town, home, job, work)
            relations.append({'a': a1, 'b': b1, 'kind': 'spouse'})
        for k in range(size - 2):
            born = rnd.randint(2008, 2023)
            school_town = town if share > 0.1 else 'montan'
            child = person(last, rnd.choice('mf'), born, town, home, 'toddler' if born > 2019 else 'pupil', None, None if born > 2019 else f'school_{school_town}')
            relations += [{'a': a1, 'b': child, 'kind': 'parent'}, {'a': b1, 'b': child, 'kind': 'parent'}]
        house += 1
        count += size
known = {frozenset((r['a'], r['b'])) for r in relations}
for p in persons:
    for q in rnd.sample([q for q in persons if q['town'] == p['town'] and q is not p], 2):
        if frozenset((p['id'], q['id'])) not in known:
            known.add(frozenset((p['id'], q['id'])))
            relations.append({'a': p['id'], 'b': q['id'], 'kind': rnd.choice(['friend', 'neighbour', 'classmate' if p['job'] == q['job'] == 'pupil' else 'friend', 'rival'])})


def act(id, spot, gesture=None, **more):
    return {'id': id, 'name': t(id), 'spot': spot, **({'gesture': gesture} if gesture else {}), **more}


def free(base, most=1, distance=1500, **more):
    return {'base': base, 'max_per_day': most, 'max_distance': distance, **more}


activities = [
    act('sleep', ['sleep'], 'sleep', gives={'rest': 1}),
    act('stay_home', ['sit', 'sit_table', 'garden'], 'sit', gives={'rest': 0.3}),
    act('eat_home', ['sit_table', 'sit'], 'eat', gives={'hunger': 0.7}),
    act('tend_vines', ['work_field'], 'prune', outdoor=True, tags=['work']),
    act('pick_grapes', ['work_field'], 'pick', outdoor=True, tags=['work']),
    act('office_work', ['desk'], 'write', tags=['work']),
    act('craft', ['work_bench'], 'hammer', tags=['work']),
    act('serve', ['counter'], 'talk', tags=['work']),
    act('teach', ['teach'], 'point', tags=['work']),
    act('learn', ['pupil'], 'write'),
    act('bake', ['work_bench', 'counter'], 'cook', tags=['work']),
    act('sweep_square', ['sweep'], 'sweep', outdoor=True, tags=['work']),
    act('wait_for_bus', ['wait_bus'], 'phone'),
    act('mass', ['pray'], 'pray', gives={'faith': 1}),
    act('coffee', ['stand_bar', 'sit_table'], 'drink', prop='cup', place_kinds=['bar', 'bakery'], minutes=[15, 40], gives={'social': 0.4, 'hunger': 0.2}, tags=['social'],
        free_time=free(0.35, 2, needs={'social': 0.6}, traits={'sociable': 0.4}, when={'age': [16, 120]}, times=[['06:30', '18:00']])),
    act('drink_wine', ['stand_bar', 'sit_table'], 'drink', prop='wine_glass', place_kinds=['bar'], minutes=[25, 80], gives={'social': 0.6}, tags=['social'],
        free_time=free(0.25, 1, needs={'social': 0.7, 'fun': 0.2}, traits={'sociable': 0.6}, when={'age': [18, 120]}, times=[['16:00', '22:30']])),
    act('chat_square', ['chat'], 'talk', place_kinds=['square'], minutes=[15, 50], outdoor=True, gives={'social': 0.5}, tags=['social'], free_time=free(0.3, 2, needs={'social': 0.5, 'outdoors': 0.3}, times=[['08:00', '21:00']])),
    act('sit_square', ['sit'], 'sit', place_kinds=['square', 'viewpoint'], minutes=[15, 45], outdoor=True, gives={'outdoors': 0.4, 'rest': 0.2}, free_time=free(0.25, 2, needs={'outdoors': 0.4, 'rest': 0.3}, times=[['09:00', '21:00']])),
    act('evening_walk', ['walk'], 'idle', place_kinds=['viewpoint', 'square'], minutes=[20, 60], outdoor=True, gives={'outdoors': 0.8}, free_time=free(0.3, 1, needs={'outdoors': 0.8}, times=[['17:00', '21:00']])),
    act('buy_bread', ['shop'], 'carry', place_kinds=['bakery'], minutes=[5, 15], gives={'shopping': 0.5}, free_time=free(0.3, 1, needs={'shopping': 0.8})),
    act('shopping', ['shop'], 'carry', place_kinds=['shop'], minutes=[15, 45], gives={'shopping': 1}, free_time=free(0.3, 1, 4000, needs={'shopping': 1})),
    act('visit_church', ['pray'], 'pray', place_kinds=['church'], minutes=[10, 25], gives={'faith': 0.8}, free_time=free(0.0, 1, needs={'faith': 1}, traits={'pious': 0.8})),
    act('play', ['play'], 'play', place_kinds=['playground', 'square'], minutes=[30, 90], outdoor=True, gives={'fun': 0.7, 'outdoors': 0.6}, free_time=free(0.6, 2, needs={'fun': 0.6}, when={'age': [6, 13]}, times=[['13:00', '20:00']])),
    act('garden_work', ['garden'], 'dig', place_kinds=['home'], minutes=[30, 90], outdoor=True, gives={'outdoors': 0.5}, free_time=free(0.25, 1, needs={'outdoors': 0.5}, when={'season': ['spring', 'summer', 'autumn'], 'age': [25, 120]}, times=[['07:00', '20:00']])),
]


def block(id, do, at, a, b, **more):
    return {'id': id, 'do': do, 'at': at, 'from': a, 'to': b, **more}


def meals(noon='12:30', evening='19:00'):
    add = lambda x, m: f'{(int(x[:2]) * 60 + int(x[3:]) + m) // 60:02d}:{(int(x[3:]) + m) % 60:02d}'
    return [block('lunch', 'eat_home', '@home', noon, add(noon, 40), priority=1), block('dinner', 'eat_home', '@home', evening, add(evening, 45), priority=1, jitter=20)]


mass = block('mass', 'mass', '@church', '09:30', '10:30', chance=0.35, when={'weekday': ['sun']}, **{'with': 'family'})


def work_plan(id, do, a, b, c, d, when=WORK, wake='06:15', sleep='22:15', **more):
    return {'id': id, 'wake': wake, 'sleep': sleep, 'blocks': [block('breakfast', 'eat_home', '@home', wake, f'{int(wake[:2]):02d}:{int(wake[3:]) + 20:02d}'), block('work_am', do, '@work', a, b, must=True, when=when),
            block('work_pm', do, '@work', c, d, must=True, when=when), mass] + more.get('extra', meals())}


plans = [
    work_plan('plan_vintner', 'tend_vines', '07:00', '12:00', '13:30', '17:30', WEEK, extra=meals() + [
        block('harvest', 'pick_grapes', '@work', '07:00', '18:00', must=True, priority=5, when={**WEEK, 'date': ['09-05', '10-15']})]),
    work_plan('plan_clerk', 'office_work', '08:00', '12:00', '13:30', '17:30'),
    work_plan('plan_craftsman', 'craft', '07:30', '12:00', '13:15', '17:00'),
    work_plan('plan_shopkeeper', 'serve', '07:45', '12:30', '14:45', '19:00', extra=meals('13:00', '19:30')),
    work_plan('plan_teacher', 'teach', '07:50', '13:00', '14:30', '16:00', SCHOOL, extra=meals('13:30')),
    {'id': 'plan_baker', 'wake': '02:15', 'sleep': '20:00', 'blocks': [block('bake', 'bake', '@work', '03:00', '11:30', must=True, when=WEEK), mass] + meals('12:30', '18:00')},
    {'id': 'plan_barkeeper', 'wake': '08:30', 'sleep': '00:30', 'blocks': [
        block('early', 'serve', '@work', '10:00', '15:00', must=True, when={'not': {'weekday': ['mon', 'tue', 'wed']}}), block('late', 'serve', '@work', '17:30', '23:40', must=True, when={'not': {'weekday': ['mon', 'tue', 'wed']}})] + meals('15:30', '16:30')},
    {'id': 'plan_pupil', 'wake': '06:45', 'sleep': '21:00', 'blocks': [block('bus', 'wait_for_bus', '@any', '07:15', '07:35', chance=0.3, when=SCHOOL), block('school', 'learn', '@school', '07:55', '13:00', must=True, when=SCHOOL), mass] + meals('13:20', '18:45')},
    {'id': 'plan_toddler', 'wake': '07:15', 'sleep': '19:45', 'blocks': meals('12:30', '18:30')},
    {'id': 'plan_pensioner', 'wake': '06:45', 'sleep': '21:45', 'blocks': [block('sweep', 'sweep_square', '@any', '08:00', '09:00', chance=0.05, when=WEEK), {**mass, 'chance': 0.7}] + meals('12:00', '18:30')},
]
calendar = [{'id': 'corpus_christi', 'name': t('Fronleichnam'), 'easter': 60}, {'id': 'republic_day', 'name': t('Tag der Republik'), 'date': '06-02'}, {'id': 'christmas', 'name': t('Weihnachten'), 'date': '12-25'},
            {'id': 'summer_break', 'name': t('Sommerferien'), 'date': '06-17', 'to': '09-04', 'kind': 'school'}, {'id': 'christmas_break', 'name': t('Weihnachtsferien'), 'date': '12-23', 'to': '01-06', 'kind': 'school'}]

EVENTS = 'greet greet_back pass chat chat_reply step_aside horn reckless near_miss hit crash_help flee rain shelter cold hot work closed lost_patience farewell panic film call_police threatened give_in fight_back robbed destroyed forgive revenge relief'.split()
remarks = [{'id': f'r_{e}_{i}', 'event': e, 'cooldown': 5, 'texts': [t(f'{e} {i} a', f'{e} {i} b', f'{e} {i} c')]} for e in EVENTS for i in range(3)]
remarks.append({'id': 'r_greet_friend', 'event': 'greet', 'priority': 3, 'when': {'rep': [20, 100]}, 'texts': [t('Griaß di, {player}!', 'Ciao {player}!', 'Hi {player}!', dialect='Griaß di {player}!')]})
persons[3]['languages'], persons[3]['_mother_tongue'] = {'it': 'good', 'de': 'little'}, 'ro'
remarks.append({'id': 'r_greet_ro', 'event': 'greet', 'priority': 9, 'when': {'native': ['ro']}, 'texts': [t('Bună! Hallo.', 'Bună! Ciao.', 'Bună! Hello.')]})
hero = persons[0]['id']
dialogues = [
    {'id': 'small_talk', 'who': {}, 'start': 'hello', 'nodes': {
        'hello': {'text': [t('Hallo.', 'Salve.', 'Hello.'), t('Griaß Gott.', 'Buongiorno.', 'Good day.')], 'gesture': 'nod', 'choices': [
            {'text': t('Wie geht es?', 'Come va?', 'How are you?'), 'next': 'fine', 'effects': [{'rep': 1}]},
            {'text': t('Du Lump!', 'Farabutto!', 'You scoundrel!'), 'effects': [{'rep': -10}, {'remember': 'insulted'}]},
            {'text': t('Verzeih mir.', 'Perdonami.', 'Forgive me.'), 'when': {'remembers': {'what': 'insulted', 'days': 7}}, 'next': 'fine', 'effects': [{'rep': 5}]}]},
        'fine': {'text': t('Danke, gut.', 'Bene, grazie.', 'Fine, thanks.'), 'next': 'bye'}, 'bye': {'text': t('Pfiat di.', 'Ciao.', 'Bye.'), 'gesture': 'wave'}}},
    {'id': 'secret', 'who': {'person': [hero]}, 'when': {'met': True, 'not': {'flag': 'told'}}, 'priority': 5, 'repeat': 'once', 'start': 'a', 'nodes': {
        'a': {'text': t('Ich brauche Hilfe.', 'Mi serve aiuto.', 'I need help.'), 'effects': [{'hook': {'lost_keys': 'offered'}}, {'flag': {'told': True}}], 'choices': [
            {'text': t('Gern.', 'Volentieri.', 'Sure.'), 'effects': [{'hook': {'lost_keys': 'active'}}, {'lead_to': f"bar_{persons[0]['town']}_0"}, {'event': {'name': 'gave_map', 'value': 3}}]}, {'text': t('Nein.', 'No.', 'No.')}]}}}]
hooks = [{'id': 'lost_keys', 'giver': hero, 'target': {'item': 'keys'}, 'state': 'none', 'states': ['none', 'offered', 'active', 'done'], 'title': t('Schlüssel', 'Chiavi', 'Keys')}]
jobs = [{'id': j, 'name': t(j), 'plan': f'plan_{j}'} for j in list(JOBS) + ['pupil', 'toddler', 'pensioner']]


def write(name, **lists):
    (out / name).write_text(json.dumps({'version': 1, **lists}, ensure_ascii=False, indent=1), encoding='utf-8')


write('world.json', calendar=calendar, towns=[{'id': k, 'name': t(k), 'centre': [v[0], v[1]]} for k, v in TOWNS.items()], places=places)
write('life.json', jobs=jobs, activities=activities, plans=plans)
write('persons.json', persons=persons, relations=relations, hooks=hooks)
write('texts.json', dialogues=dialogues, remarks=remarks)
print(f'{len(persons)} persons, {len(places)} places')
