"""Check: which faces of ape.glb are seen from behind from outside? Prints the places, changes nothing."""
import collections
import os
import sys

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

HERE = os.path.dirname(os.path.abspath(__file__))
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=os.path.join(HERE, '..', '..', '..', 'assets', 'vehicles', 'ape', 'ape.glb'))
P, T, who, k = [], [], [], 0
for o in bpy.data.objects:
    if o.type != 'MESH':
        continue
    me = o.data
    me.calc_loop_triangles()
    c = np.empty(len(me.vertices) * 3)
    me.vertices.foreach_get('co', c)
    c = np.c_[c.reshape(-1, 3), np.ones(len(me.vertices))] @ np.array(o.matrix_world).T
    P.append(c[:, :3])
    names = [m.name for m in me.materials]
    for t in me.loop_triangles:
        m = names[t.material_index]
        if m.startswith(('Glass', 'Lens')):
            continue
        T.append([v + k for v in t.vertices])
        who.append((o.name, m))
    k += len(me.vertices)
P = np.concatenate(P)
tree = BVHTree.FromPolygons(P.tolist(), T)
rng = np.random.default_rng(1)
hits, back, places = 0, 0, collections.defaultdict(list)
N = 64
for i in range(N):
    z = 1 - 2 * (i + .5) / N
    a = i * 2.39996
    d = np.array([np.cos(a) * np.sqrt(1 - z * z), np.sin(a) * np.sqrt(1 - z * z), z])
    u = np.cross(d, (0, 0, 1) if abs(z) < .9 else (1, 0, 0))
    u /= np.linalg.norm(u)
    w = np.cross(d, u)
    for a, b in rng.uniform(-1.6, 1.6, (6000, 2)):
        q = tree.ray_cast(Vector(np.array([0, 0, .75]) - d * 5 + u * a + w * b), Vector(d))
        if q[0] is None:
            continue
        hits += 1
        if np.dot(q[1], d) > 0:
            back += 1
            places[who[q[2]]].append((np.array(q[0]), np.array(q[1]), d))
print('BACKS hits', hits, 'back', back, f'{100 * back / hits:.3f} %')
for key, v in sorted(places.items(), key=lambda kv: -len(kv[1])):
    cells = collections.defaultdict(list)
    for p, n, d in v:
        cells[tuple(np.round(p / .08).astype(int))].append((p, n, d))
    print('BACKS', key, len(v))
    for c in sorted(cells.values(), key=len, reverse=True)[:5]:
        m = [np.mean([x[j] for x in c], 0).round(3).tolist() for j in range(3)]
        print('BACKS    ', len(c), 'at', m[0], 'normal', m[1], 'seen along', m[2])
