"""Small mesh builder for the vehicle models.

Coordinates as in Unreal: cm, X forward, Y right, Z up. Every surface gets a material slot name.
"""
import collections
import json
import struct

import numpy as np


class Model:
    def __init__(self):
        self.tris = collections.defaultdict(list)    # slot -> list of (3, 3) arrays

    def add(self, slot, triangles):
        t = np.asarray(triangles, float).reshape(-1, 3, 3)
        area = np.linalg.norm(np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]), axis=1)
        self.tris[slot] += list(t[area > 1e-4])

    def grid(self, slot, points, outward=None, flip=False):
        """Surface through a (nu, nv, 3) array. outward(centres) says which way is out."""
        p = np.asarray(points, float)
        a, b, c, d = p[:-1, :-1], p[1:, :-1], p[1:, 1:], p[:-1, 1:]
        t = np.concatenate([np.stack([a, b, c], 2).reshape(-1, 3, 3), np.stack([a, c, d], 2).reshape(-1, 3, 3)])
        if outward is not None:
            # one decision for the whole grid, so that neighbouring faces agree
            n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
            flip = (n * outward(t.mean(1))).sum() < 0
        self.add(slot, t[:, ::-1] if flip else t)

    def solid(self, slot, points, centre):
        """A closed or nearly closed surface around a centre."""
        self.grid(slot, points, lambda c: c - np.asarray(centre, float))

    def box(self, slot, centre, size, round_=0.25, rotate=None, n=10):
        """Box with rounded edges (superellipsoid). round_ 0.05 is sharp, 1 is an ellipsoid."""
        # project a grid on every face of a cube, with more lines near the edges
        s = np.linspace(-1, 1, n + 1)
        s = np.sign(s) * np.abs(s) ** .6
        u, v = np.meshgrid(s, s, indexing='ij')
        exponent = 2 / round_
        half = np.asarray(size, float) / 2
        turn = rotation(*rotate) if rotate is not None else np.eye(3)
        for axis in range(3):
            for sign in (-1, 1):
                d = np.empty(u.shape + (3,))
                d[..., axis], d[..., (axis + 1) % 3], d[..., (axis + 2) % 3] = sign, u, v
                d /= (np.abs(d) ** exponent).sum(-1, keepdims=True) ** (1 / exponent)
                self.solid(slot, (d * half) @ turn.T + centre, centre)

    def revolve(self, slot, profile, centre, n=64, axis='y'):
        """Turn a profile of (radius, offset along the axis) around the axis."""
        profile = np.asarray(profile, float)
        a = np.linspace(0, 2 * np.pi, n + 1)
        r, o = profile[:, 0][:, None], profile[:, 1][:, None]
        o = np.broadcast_to(o, (len(profile), n + 1))
        ring = [r * np.cos(a), o, r * np.sin(a)]
        if axis == 'x':
            ring = [o, r * np.cos(a), r * np.sin(a)]
        if axis == 'z':
            ring = [r * np.cos(a), r * np.sin(a), o]
        p = np.stack(ring, -1) + centre
        # the profile runs so that its left side is out, when looking from inner to outer offset
        self.grid(slot, p, flip=axis != 'y')

    def tube(self, slot, path, radius, n=8, caps=True):
        """Round bar along a polyline."""
        path = np.asarray(path, float)
        t = np.gradient(path, axis=0)
        t /= np.linalg.norm(t, axis=1)[:, None]
        rings = []
        side = None
        for p, d in zip(path, t):
            if side is None:
                side = np.cross(d, [0, 0, 1] if abs(d[2]) < .9 else [1, 0, 0])
            side = side - d * (side @ d)
            side /= np.linalg.norm(side)
            other = np.cross(d, side)
            a = np.linspace(0, 2 * np.pi, n + 1)[:, None]
            rings.append(p + radius * (np.cos(a) * side + np.sin(a) * other))
        rings = np.array(rings)
        self.grid(slot, rings, flip=True)
        if caps:
            for ring, p, d in ((rings[0], path[0], -t[0]), (rings[-1], path[-1], t[-1])):
                self.fan(slot, ring, p, d)

    def fan(self, slot, ring, centre, out):
        tris = []
        for a, b in zip(ring[:-1], ring[1:]):
            tri = np.array([centre, a, b])
            if np.cross(tri[1] - tri[0], tri[2] - tri[0]) @ out < 0:
                tri = tri[::-1]
            tris.append(tri)
        self.add(slot, tris)

    def take(self, *slots):
        """Move these slots into a new model."""
        other = Model()
        for slot in slots:
            if slot in self.tris:
                other.tris[slot] = self.tris.pop(slot)
        return other

    def flipped(self):
        """A copy mirrored to the other side."""
        other = Model()
        for slot, t in self.tris.items():
            other.tris[slot] = list((np.array(t) * [1, -1, 1])[:, ::-1])
        return other

    def mirrored(self, build):
        """Run build(model) for the right side and copy the result to the left."""
        side = Model()
        build(side)
        for slot, t in side.tris.items():
            t = np.array(t)
            if len(t):
                self.add(slot, t)
                self.add(slot, (t * [1, -1, 1])[:, ::-1])

    def save(self, path, crease=40, origin=(0, 0, 0)):
        """Write a .glb with smooth normals, keeping edges sharper than crease degrees. Parts that open
        have their origin on the hinge."""
        all_t = np.concatenate([np.array(t) for t in self.tris.values()])
        face = np.cross(all_t[:, 1] - all_t[:, 0], all_t[:, 2] - all_t[:, 0])
        unit = face / np.linalg.norm(face, axis=1)[:, None]
        _, key = np.unique(np.round(all_t.reshape(-1, 3) * 50).astype(np.int64), axis=0, return_inverse=True)
        key = key.ravel()
        around = collections.defaultdict(list)
        for corner, k in enumerate(key):
            around[k].append(corner // 3)
        normals = np.empty((len(key), 3))
        limit = np.cos(np.radians(crease))
        for corner, k in enumerate(key):
            own = corner // 3
            near = around[k]
            n = face[near][unit[near] @ unit[own] > limit].sum(0)
            length = np.linalg.norm(n)
            normals[corner] = n / length if length > 1e-9 else unit[own]

        blob, views, accessors, prims, materials = bytearray(), [], [], [], []

        def add(a, kind, component, target):
            raw = a.tobytes()
            views.append(dict(buffer=0, byteOffset=len(blob), byteLength=len(raw), target=target))
            blob.extend(raw + b'\0' * (-len(raw) % 4))
            entry = dict(bufferView=len(views) - 1, componentType=component, count=len(a), type=kind)
            if kind == 'VEC3':
                entry.update(min=a.min(0).tolist(), max=a.max(0).tolist())
            accessors.append(entry)
            return len(accessors) - 1

        start = 0
        for slot, tris in self.tris.items():
            count = len(tris) * 3
            # glTF is metres with Y up. Swapping Y and Z mirrors, so the winding is reversed too.
            pos = (np.array(tris) - origin)[:, ::-1].reshape(-1, 3)[:, [0, 2, 1]] / 100
            nor = normals[start:start + count].reshape(-1, 3, 3)[:, ::-1].reshape(-1, 3)[:, [0, 2, 1]]
            start += count
            packed, inverse = np.unique(np.c_[pos, nor].astype('<f4'), axis=0, return_inverse=True)
            uv = (packed[:, [0, 2]]).astype('<f4')
            attributes = dict(POSITION=add(packed[:, :3].copy(), 'VEC3', 5126, 34962),
                              NORMAL=add(packed[:, 3:].copy(), 'VEC3', 5126, 34962),
                              TEXCOORD_0=add(uv, 'VEC2', 5126, 34962))
            index = add(inverse.ravel().astype('<u4'), 'SCALAR', 5125, 34963)
            prims.append(dict(attributes=attributes, indices=index, material=len(materials)))
            materials.append(dict(name=slot))
        name = path.replace('\\', '/').split('/')[-1][:-4]
        doc = json.dumps(dict(asset=dict(version='2.0'), scene=0, scenes=[dict(nodes=[0])],
                              nodes=[dict(mesh=0, name=name, translation=[origin[0] / 100, origin[2] / 100, origin[1] / 100])], meshes=[dict(name=name, primitives=prims)],
                              materials=materials, accessors=accessors, bufferViews=views,
                              buffers=[dict(byteLength=len(blob))])).encode()
        doc += b' ' * (-len(doc) % 4)
        with open(path, 'wb') as f:
            f.write(struct.pack('<4sII', b'glTF', 2, 28 + len(doc) + len(blob)))
            f.write(struct.pack('<I4s', len(doc), b'JSON') + doc)
            f.write(struct.pack('<I4s', len(blob), b'BIN\0') + bytes(blob))
        return len(all_t)


def rotation(yaw=0, pitch=0, roll=0):
    """Degrees. Pitch lifts the nose."""
    y, p, r = np.radians([yaw, pitch, roll])
    rz = np.array([[np.cos(y), -np.sin(y), 0], [np.sin(y), np.cos(y), 0], [0, 0, 1]])
    ry = np.array([[np.cos(p), 0, -np.sin(p)], [0, 1, 0], [np.sin(p), 0, np.cos(p)]])
    rx = np.array([[1, 0, 0], [0, np.cos(r), -np.sin(r)], [0, np.sin(r), np.cos(r)]])
    return rz @ ry @ rx


def spline(points, per=8):
    """Smooth curve through points (Catmull-Rom), with per samples in every segment."""
    p = np.asarray(points, float)
    p = np.vstack([2 * p[0] - p[1], p, 2 * p[-1] - p[-2]])
    t = np.linspace(0, 1, per, endpoint=False)[:, None]
    out = []
    for a, b, c, d in zip(p[:-3], p[1:-2], p[2:-1], p[3:]):
        # limit the tangents so that short segments next to long ones do not overshoot
        reach = np.linalg.norm(c - b)
        clip = lambda v: v * min(1, reach / max(np.linalg.norm(v), 1e-9))
        m0, m1 = clip((c - a) / 2), clip((d - b) / 2)
        t2, t3 = t * t, t * t * t
        out.append((2 * t3 - 3 * t2 + 1) * b + (t3 - 2 * t2 + t) * m0 + (-2 * t3 + 3 * t2) * c + (t3 - t2) * m1)
    return np.vstack(out + [p[-2:-1]])
