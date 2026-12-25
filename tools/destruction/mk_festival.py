#!/usr/bin/env python3
"""Content/breakables_festival.json and breakables_interiors.json from the data of the props (world/festival, world/interiors).
Each variant with pieces of its own becomes a kind of its own. The meshes are not imported yet: FOLDER is a guess and only a
name; without the meshes the simple bodies are shown."""
import json, os
H = os.path.dirname(os.path.abspath(__file__))
FOLDER = '/Game/Hoamat/Props/Meshes'
# repair.json of HoamatTasks has no kinds of their own for these
CREW = dict(beer_table='stall', beer_table_narrow='stall', beer_bench='bench')
KNOWN = {'sign', 'fence', 'vines', 'lamp', 'bench', 'window', 'door', 'wall', 'house_front', 'guard_rail', 'crates', 'stall', 'garden',
         'hive', 'hydrant', 'postbox', 'bus_stop', 'tree', 'road', 'car'}
for name in ('festival', 'interiors'):
    D = json.load(open(os.path.join(H, f'../../world/{name}/out/{name}_breakables.json')))
    D['mesh_folder'] = FOLDER
    for kind, One in list(D['kinds'].items()):
        for V in One.pop('variants', []):
            if not isinstance(V, dict):
                continue        # only a name: shares the pieces of the first mesh
            new = f"{kind}_{V['mesh'].split('_')[-1].lower()}"
            assert new not in D['kinds'], new
            D['kinds'][new] = {**One, **V}
            if 'mesh_lean' not in V:
                D['kinds'][new].pop('mesh_lean', None)
            for M in D['meshes']:
                if M['mesh'] == V['mesh']:
                    M['kind'] = new
        if kind == 'gas_bottle':
            One['explodes'] = .3     # estimate: a bottle of 11 kg gas
    for kind, One in D['kinds'].items():
        if 'repair' in One:
            One['repair'] = CREW.get(kind, One['repair'])
            if One['repair'] not in KNOWN:
                # the landlord sweeps up and buys new ones: half a day, like crates. HoamatTasks may get a kind for rooms.
                One['repair'] = 'crates'
    json.dump(D, open(os.path.join(H, f'Content/breakables_{name}.json'), 'w'), indent=1, ensure_ascii=False)
    print(name, len(D['kinds']), 'kinds', len(D['meshes']), 'meshes')
