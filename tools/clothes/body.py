"""The skin of one person as the editor wrote it out: centimetres, Z up, front is +Y."""

import json

import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

GROUPS = ('torso', 'head', 'arm_l', 'arm_r', 'hand_l', 'hand_r', 'leg_l', 'leg_r', 'foot_l', 'foot_r')
# the bone that starts a group; every bone below it belongs to it, down to the next such bone
ROOTS = {'neck_01': 'head', 'upperarm_l': 'arm_l', 'upperarm_r': 'arm_r', 'hand_l': 'hand_l', 'hand_r': 'hand_r',
         'thigh_l': 'leg_l', 'thigh_r': 'leg_r', 'foot_l': 'foot_l', 'foot_r': 'foot_r'}


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def vertex_normals(points, triangles):
    a, b, c = (points[triangles[:, i]] for i in range(3))
    face = np.cross(b - a, c - a)
    out = np.zeros_like(points)
    for i in range(3):
        np.add.at(out, triangles[:, i], face)
    return unit(out)


class Chain:
    """A limb as a line through its joints, for coordinates along it and around it"""

    def __init__(self, joints, front):
        self.joints = [np.array(j, float) for j in joints]
        self.lengths = [np.linalg.norm(b - a) for a, b in zip(self.joints, self.joints[1:])]
        self.start = np.concatenate([[0], np.cumsum(self.lengths)])
        self.front = np.array(front, float)

    def coordinates(self, points):
        """s: length along the chain; angle: around it, 0 at front, positive towards +X; radius; the point on the axis"""
        best = np.full(len(points), 1e18)
        s = np.zeros(len(points))
        axis = np.zeros_like(points)
        direction = np.zeros_like(points)
        last = len(self.lengths) - 1
        for k, (a, b) in enumerate(zip(self.joints, self.joints[1:])):
            d = unit(b - a)
            t = (points - a) @ d
            low = -1e9 if k == 0 else 0
            high = 1e9 if k == last else self.lengths[k]
            t = np.clip(t, low, high)
            near = a + t[:, None] * d
            distance = np.linalg.norm(points - near, axis=1)
            closer = distance < best
            best[closer] = distance[closer]
            s[closer] = self.start[k] + t[closer]
            axis[closer] = near[closer]
            direction[closer] = d
        radial = points - axis
        front = unit(self.front - (direction @ self.front)[:, None] * direction)
        side = np.cross(direction, front)
        # side has to point towards +X, so that angles mean the same on all limbs
        side *= np.where(side[:, 0] < 0, -1.0, 1.0)[:, None]
        angle = np.arctan2((radial * side).sum(1), (radial * front).sum(1))
        return s, angle, np.linalg.norm(radial, axis=1), axis


class Body:
    def __init__(self, file):
        data = json.loads(open(file).read())
        self.points = np.array(data['verts'], float).reshape(-1, 3)
        self.triangles = np.array(data['tris'], int).reshape(-1, 3)
        self.head_mesh = np.array(data['head'], bool)
        names = [b[0] for b in data['bones']]
        self.bone = {b[0]: np.array(b[2:5]) for b in data['bones']}

        group_of = []
        for name, parent, *_ in data['bones']:
            group_of.append(ROOTS.get(name, group_of[parent] if parent >= 0 else 'torso'))
        self.names = names
        self.weight = {g: np.zeros(len(self.points)) for g in GROUPS}
        for v, weights in enumerate(data['weights']):
            total = sum(weights[1::2]) or 1
            for b, w in zip(weights[0::2], weights[1::2]):
                self.weight[group_of[int(b)]][v] += w / total

        # normals have to point outwards
        normals = vertex_normals(self.points, self.triangles)
        top = self.points[:, 2].argmax()
        self.flipped = normals[top, 2] < 0
        if self.flipped:
            self.triangles = self.triangles[:, ::-1]
            normals = -normals
        self.normals = normals
        self.tree = BVHTree.FromPolygons(self.points.tolist(), self.triangles.tolist(), all_triangles=True)

        self.arm = {s: Chain([self.bone[f'upperarm_{s}'], self.bone[f'lowerarm_{s}'], self.bone[f'hand_{s}']], (0, 1, 0)) for s in 'lr'}
        self.leg = {s: Chain([self.bone[f'thigh_{s}'], self.bone[f'calf_{s}'], self.bone[f'foot_{s}']], (0, 1, 0)) for s in 'lr'}
        self.neck = Chain([self.bone['neck_01'], self.bone['head']], (0, 1, 0))
        self.height = self.points[:, 2].max()

    def heights(self, points):
        """Signed height of points over the skin, and the outward direction there"""
        height = np.zeros(len(points))
        outward = np.zeros_like(points)
        for i, p in enumerate(points):
            near, normal, index, distance = self.tree.find_nearest(Vector(p))
            a, b, c = self.triangles[index]
            # smooth normal between the corners
            n = unit(self.normals[a] + self.normals[b] + self.normals[c])
            sign = 1 if np.dot(p - np.array(near), n) >= 0 else -1
            height[i] = sign * distance
            outward[i] = unit(p - np.array(near)) * sign if distance > 0.05 else n
        return height, outward

    def room(self, points, directions, limit=20):
        """How far one can go from each point before meeting skin again"""
        out = np.full(len(points), float(limit))
        for i, (p, d) in enumerate(zip(points, directions)):
            hit = self.tree.ray_cast(Vector(p + d * 0.15), Vector(d), limit)
            if hit[0] is not None:
                out[i] = hit[3] + 0.15
        return out
