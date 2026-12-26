"""Modelling steps shared by the garments, and the pieces they are put together from."""

import numpy as np
from mathutils import Vector, kdtree
from mathutils.bvhtree import BVHTree
from mathutils.geometry import convex_hull_2d

from body import unit, vertex_normals
from cloth import Cloth

GROUP_PANELS = ('torso', 'arm_l', 'arm_r', 'leg_l', 'leg_r')


def noise(points, size, seed=0):
    """Smooth random values from -1 to 1 that change over about size centimetres"""
    random = np.random.default_rng(seed)
    table = random.uniform(-1, 1, 4096)
    order = random.permutation(4096)

    def hashed(i, j, k):
        return table[order[(order[(order[i & 4095] + j) & 4095] + k) & 4095]]

    p = points / size
    cell = np.floor(p).astype(int)
    f = p - cell
    f = f * f * (3 - 2 * f)
    out = 0
    for dx in (0, 1):
        for dy in (0, 1):
            for dz in (0, 1):
                share = (f[:, 0] if dx else 1 - f[:, 0]) * (f[:, 1] if dy else 1 - f[:, 1]) * (f[:, 2] if dz else 1 - f[:, 2])
                out = out + share * hashed(cell[:, 0] + dx, cell[:, 1] + dy, cell[:, 2] + dz)
    return out


def step(low, high, x):
    t = np.clip((x - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def bump(x, width):
    """1 at 0, falling to 0 around width"""
    return np.exp(-(x / width) ** 2)


# ---------------------------------------------------------------- shaping

def hull_radius(cloth, centre, mask, window=2.0, blend=1.0):
    """Lets cloth bridge hollows: in each height, points are moved out to the convex outline around them"""
    p = cloth.points
    chosen = np.where(mask)[0]
    if not len(chosen):
        return
    low, high = p[chosen, 2].min(), p[chosen, 2].max()
    levels = np.arange(low, high + 1.0, 1.0)
    radius = np.zeros((len(levels), 90))
    for i, z in enumerate(levels):
        near = chosen[np.abs(p[chosen, 2] - z) < window]
        if len(near) < 3:
            continue
        flat = [Vector((p[v, 0] - centre[0], p[v, 1] - centre[1])) for v in near]
        order = convex_hull_2d(flat)
        hull = np.array([flat[k] for k in order])
        # distance from the centre to the outline, per direction
        for a in range(90):
            angle = a / 90 * 2 * np.pi - np.pi
            ray = np.array([np.sin(angle), np.cos(angle)])
            best = 0
            for k in range(len(hull)):
                s, t = hull[k], hull[(k + 1) % len(hull)]
                edge = t - s
                cross = ray[0] * edge[1] - ray[1] * edge[0]
                if abs(cross) < 1e-9:
                    continue
                length = (s[0] * edge[1] - s[1] * edge[0]) / cross
                along = (s[0] * ray[1] - s[1] * ray[0]) / cross
                if length > 0 and -1e-6 <= along <= 1 + 1e-6:
                    best = max(best, length)
            radius[i, a] = best
    dx, dy = p[chosen, 0] - centre[0], p[chosen, 1] - centre[1]
    now = np.hypot(dx, dy)
    a = ((np.arctan2(dx, dy) + np.pi) / (2 * np.pi) * 90).astype(int) % 90
    i = np.clip(np.round(p[chosen, 2] - low).astype(int), 0, len(levels) - 1)
    wanted = np.maximum(now, radius[i, a])
    amount = blend if np.isscalar(blend) else blend[chosen]
    scale = 1 + (wanted / np.maximum(now, 0.1) - 1) * amount
    p[chosen, 0] = centre[0] + dx * scale
    p[chosen, 1] = centre[1] + dy * scale


def hang(cloth, centre, mask, top, taper, blend):
    """Cloth falls straight down from what stands out furthest above it, narrowing by taper per cm"""
    p = cloth.points
    chosen = np.where(mask & (p[:, 2] < top))[0]
    dx, dy = p[chosen, 0] - centre[0], p[chosen, 1] - centre[1]
    now = np.hypot(dx, dy)
    a = ((np.arctan2(dx, dy) + np.pi) / (2 * np.pi) * 48).astype(int) % 48
    z = p[chosen, 2]
    reach = np.zeros(48)
    height = np.full(48, top)
    wanted = now.copy()
    for k in np.argsort(-z):
        fallen = reach[a[k]] - taper * (height[a[k]] - z[k])
        if now[k] > fallen:
            reach[a[k]], height[a[k]] = now[k], z[k]
        else:
            wanted[k] = fallen
    # neighbouring directions fall alike
    scale = 1 + (wanted / np.maximum(now, 0.1) - 1) * blend
    p[chosen, 0] = centre[0] + dx * scale
    p[chosen, 1] = centre[1] + dy * scale


class Axis:
    """The middle line of a limb, taken from the flesh and not from the bone"""

    def __init__(self, body, group, low, high, count=14):
        points = body.points[body.weight[group] > 0.5]
        heights = np.linspace(low, high, count)
        centres = []
        for z in heights:
            near = points[np.abs(points[:, 2] - z) < 2.5]
            if not len(near):
                near = points[np.argsort(np.abs(points[:, 2] - z))[:20]]
            middle = (near.max(0) + near.min(0)) / 2
            centres.append((middle[0], middle[1]))
        self.z = heights
        self.xy = np.array(centres)

    def centre(self, z):
        return np.stack([np.interp(z, self.z, self.xy[:, 0]), np.interp(z, self.z, self.xy[:, 1])], axis=1)

    def radius(self, body, group, z, percentile=75):
        points = body.points[(body.weight[group] > 0.5) & (np.abs(body.points[:, 2] - z) < 1.5)]
        return float(np.percentile(np.linalg.norm(points[:, :2] - self.centre(points[:, 2]), axis=1), percentile))


def widen(cloth, axis, mask, z_profile, radius_profile, blend=1.0):
    """A leg of a trouser is at least as wide as the profile says"""
    p = cloth.points
    chosen = np.where(mask)[0]
    centre = axis.centre(p[chosen, 2])
    offset = p[chosen, :2] - centre
    now = np.linalg.norm(offset, axis=1)
    order = np.argsort(z_profile)
    minimum = np.interp(p[chosen, 2], np.array(z_profile)[order], np.array(radius_profile)[order])
    wanted = np.maximum(now, minimum)
    scale = 1 + (wanted / np.maximum(now, 0.1) - 1) * blend
    p[chosen, :2] = centre + offset * scale[:, None]


# ---------------------------------------------------------------- unwrapping

class Piece:
    """A finished part of a garment: mesh, material and fabric coordinates"""

    def __init__(self, cloth, material, uv, panel):
        self.cloth = cloth
        self.material = material
        # per triangle and corner, in cm
        self.uv = uv
        # per triangle, the name of the panel it belongs to
        self.panel = panel
        # how far this piece lies over the main surface, for detail painting
        self.over = 0


def cylinder_uv(angle, radius, v, triangles, centre):
    """u runs around, unwrapped per triangle so that no triangle is torn apart"""
    a = angle[triangles]
    middle = np.arctan2(np.sin(a).sum(1), np.cos(a).sum(1))
    wrapped = np.angle(np.exp(1j * (middle - centre)))
    a = wrapped[:, None] + np.angle(np.exp(1j * (a - middle[:, None])))
    return np.stack([a * radius, v[triangles]], axis=2)


def beyond_armscye(cloth, centroid, side):
    """
    The triangles of a sleeve: those outside the seam that runs from the top of the shoulder to the armpit.
    Cut by where they are, because a cut by skin weights leaves islands and loops on narrow shoulders.
    """
    joint = cloth.body.bone[f'upperarm_{side}']
    near = cloth.weight(f'arm_{side}', f'hand_{side}')[cloth.triangles].mean(1) > 0.12
    limit = abs(joint[0]) - np.interp(centroid[:, 2], [joint[2] - 9, joint[2] + 6], [3.0, -0.5])
    return near & (centroid[:, 0] * np.sign(joint[0]) > limit)


def side_line(body, z):
    """
    Where front and back of a top meet, per height: at the side of the body below the arms, and on the shoulder
    slightly behind its highest line, so that no seam shows from the front.
    """
    joint = body.bone['upperarm_l']
    return np.interp(z, [joint[2] - 9, joint[2] + 6], [body.bone['spine_03'][1] - 1.5, joint[1] - 2.5])


def unwrap(cloth, mode, name=None):
    """
    Cuts a garment into flat panels like a pattern. mode 'upper': front, back and sleeves. 'trousers': front
    and back of each leg. 'band': one strip around the body. Returns fabric coordinates and panel names.
    """
    body = cloth.body
    triangles = cloth.triangles
    count = len(triangles)
    uv = np.zeros((count, 3, 2))
    panel = np.empty(count, dtype=object)
    p = cloth.points
    centroid = p[triangles].mean(1)

    def put(mask, label, angle, radius, v, centre):
        if mask.any():
            uv[mask] = cylinder_uv(angle, radius, v, triangles[mask], centre)
            panel[mask] = label

    torso_y = body.bone['spine_03'][1]
    around = np.arctan2(p[:, 0], p[:, 1] - torso_y)
    if mode in ('upper', 'band'):
        if mode == 'upper':
            arm = {s: beyond_armscye(cloth, centroid, s) for s in 'lr'}
        else:
            arm = {s: cloth.weight(f'arm_{s}', f'hand_{s}')[triangles].mean(1) > 0.5 for s in 'lr'}
        torso = ~(arm['l'] | arm['r'])
        radius = max(8, float(np.median(np.hypot(p[:, 0], p[:, 1] - torso_y))))
        if mode == 'band':
            put(np.ones(count, bool), name or 'band', around, radius, -p[:, 2], 0)
        else:
            front = torso & (centroid[:, 1] >= side_line(body, centroid[:, 2]))
            put(front, 'front', around, radius, -p[:, 2], 0)
            put(torso & ~front, 'back', around, radius, -p[:, 2], np.pi)
            for side in 'lr':
                chain = body.arm[side]
                s, angle, r, _axis = chain.coordinates(p)
                # the seam of a sleeve runs under the arm
                middle = np.pi / 2 if body.bone[f'upperarm_{side}'][0] > 0 else -np.pi / 2
                put(arm[side], f'arm_{side}', angle, max(3, float(np.median(r[triangles[arm[side]]]))) if arm[side].any() else 5, s, middle)
    else:
        for side in 'lr':
            mine = (centroid[:, 0] > 0) == (body.bone[f'thigh_{side}'][0] > 0)
            s, angle, _r, _axis = body.leg[side].coordinates(p)
            a = angle[triangles]
            front = np.cos(np.arctan2(np.sin(a).sum(1), np.cos(a).sum(1))) >= 0
            put(mine & front, f'front_{side}', angle, 9.0, s, 0)
            put(mine & ~front, f'back_{side}', angle, 9.0, s, np.pi)
    return uv, panel


def flatten(cloth, uv, panel):
    """
    Lays the panels of a top flat with even texel size: the threads run down the body, over the shoulders from
    back to front or front to back, and along the sleeves. Solves for the coordinates whose slope on every
    triangle comes closest to that, starting from the cylinder coordinates.
    """
    body = cloth.body
    points = cloth.points
    corners = points[cloth.triangles]
    face = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])
    area = np.linalg.norm(face, axis=1) / 2
    normal = unit(face)
    # per triangle the gradient of each corner
    edges = np.stack([corners[:, 2] - corners[:, 1], corners[:, 0] - corners[:, 2], corners[:, 1] - corners[:, 0]], 1)
    gradient = np.cross(normal[:, None, :], edges) / np.maximum(2 * area, 1e-9)[:, None, None]
    out = uv.copy()
    for name in sorted({p for p in panel if p is not None}):
        chosen = np.where((panel == name) & (area > 1e-7))[0]
        if not len(chosen):
            continue
        # a point on the seam of a sleeve counts twice: the start coordinates differ there
        keys = np.column_stack([cloth.triangles[chosen].ravel(), np.round(uv[chosen][:, :, 0].ravel(), 2)])
        used, local = np.unique(keys, axis=0, return_inverse=True)
        local = local.reshape(-1, 3)
        n = normal[chosen]
        if name.startswith('arm_'):
            side = name[-1]
            down = np.tile(unit(body.bone[f'hand_{side}'] - body.bone[f'upperarm_{side}']), (len(chosen), 1))
        else:
            forward = {'front': 1.0, 'back': -1.0}.get(name, 0.0)
            up = np.clip(n[:, 2], 0, 1)
            down = np.stack([np.zeros(len(chosen)), forward * up, -(1 - 0.9 * up)], 1)
        down = unit(down - n * (down * n).sum(1)[:, None])
        across = np.cross(down, n)
        g = gradient[chosen]
        weight = area[chosen]
        stiffness = np.einsum('tik,tjk->tij', g, g) * weight[:, None, None]
        count = len(used)
        diagonal = np.bincount(local.ravel(), np.einsum('tii->ti', stiffness).ravel(), count) + 1e-9

        def apply(x):
            return np.bincount(local.ravel(), np.einsum('tij,tj->ti', stiffness, x[local]).ravel(), count)

        for axis, target in ((0, across), (1, down)):
            rhs = np.bincount(local.ravel(), (np.einsum('tik,tk->ti', g, target) * weight[:, None]).ravel(), count)
            x = np.zeros(count)
            x[local] = uv[chosen][:, :, axis]
            start = x.copy()
            r = rhs - apply(x)
            z = r / diagonal
            d = z.copy()
            rz = r @ z
            for _ in range(900):
                q = apply(d)
                step_length = rz / max(d @ q, 1e-12)
                x += step_length * d
                r -= step_length * q
                z = r / diagonal
                fresh = r @ z
                if fresh < 1e-9:
                    break
                d = z + d * (fresh / rz)
                rz = fresh
            x += np.median(start - x)
            out[chosen, :, axis] = x[local]
    return out


def stretch(cloth, uv):
    """Per triangle how much longer one direction of the fabric is drawn than the other (1 is even)"""
    corners = cloth.points[cloth.triangles]
    e1, e2 = corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0]
    x = unit(e1)
    n = unit(np.cross(e1, e2))
    y = np.cross(n, x)
    flat = np.zeros((len(corners), 2, 2))
    flat[:, 0, 0], flat[:, 0, 1], flat[:, 1, 1] = (e1 * x).sum(1), (e2 * x).sum(1), (e2 * y).sum(1)
    fabric = np.stack([uv[:, 1] - uv[:, 0], uv[:, 2] - uv[:, 0]], 2)
    good = np.abs(np.linalg.det(flat)) > 0.02
    values = np.linalg.svd(fabric[good] @ np.linalg.inv(flat[good]), compute_uv=False)
    return values[:, 0] / np.maximum(values[:, 1], 1e-6), np.sqrt(values[:, 0] * values[:, 1])


def piece(cloth, material, mode, name=None):
    uv, panel = unwrap(cloth, mode, name)
    if mode in ('upper', 'trousers'):
        uv = flatten(cloth, uv, panel)
    return Piece(cloth, material, uv, panel)


# ---------------------------------------------------------------- borders, patches, small parts

def distance_to(points, lines, spacing=0.25):
    """Distance of every point to a set of polylines, and the length along the nearest of them there"""
    samples = []
    along = []
    total = 0
    for line in lines:
        for a, b in zip(line, line[1:]):
            length = np.linalg.norm(b - a)
            for k in range(int(length / spacing) + 1):
                t = k * spacing / max(length, 1e-6)
                samples.append(a + (b - a) * t)
                along.append(total + k * spacing)
            total += length
        total += 7.3
    out = np.full(len(points), 1e9)
    where = np.zeros(len(points))
    if not samples:
        return out, where
    tree = kdtree.KDTree(len(samples))
    for i, sample in enumerate(samples):
        tree.insert(sample, i)
    tree.balance()
    for i, p in enumerate(points):
        _co, index, distance = tree.find(p)
        out[i] = distance
        where[i] = along[index]
    return out, where


def border_lines(cloth):
    return [cloth.points[loop + loop[:1]] for loop in cloth.loops()]


def patch(cloth, sdf, out, material, mode='upper', name=None, raise_edge=True):
    """A piece sewn onto a garment: the part of its surface where sdf <= 0, lifted by out cm"""
    part = cloth.copy()
    part.cut(sdf(part.points))
    if not len(part.triangles):
        return None
    normals = part.normals()
    part.points += normals * out
    result = piece(part, material, mode, name)
    result.over = out
    return result


def edge_rows(piece, depth, thickness, atlas, keep):
    """Gives the open borders of a piece thickness: the cloth turns inwards and goes back a little way"""
    cloth = piece.cloth
    triangles = cloth.triangles
    normals = cloth.normals()
    owner = {}
    for t, (a, b, c) in enumerate(triangles.tolist()):
        for k, edge in enumerate(((a, b), (b, c), (c, a))):
            owner[edge] = (t, k)
    points = list(cloth.points)
    new_triangles = []
    new_uv = []
    new_second = []
    new_panel = []
    for loop in cloth.loops():
        # towards the inside of the garment, seen from the border
        inward = []
        for i, v in enumerate(loop):
            ahead = cloth.points[loop[(i + 1) % len(loop)]] - cloth.points[loop[i - 1]]
            direction = np.cross(normals[v], unit(ahead))
            inward.append(direction)
        inward = unit(np.array(inward))
        for _ in range(4):
            inward = unit(inward + np.roll(inward, 1, 0) + np.roll(inward, -1, 0))
        first, second = [], []
        for i, v in enumerate(loop):
            turned = cloth.points[v] - normals[v] * thickness
            first.append(len(points))
            points.append(turned)
            cloth.anchors.append(cloth.anchors[v])
            second.append(len(points))
            points.append(turned + inward[i] * depth - normals[v] * 0.05)
            cloth.anchors.append(cloth.anchors[v])
        for i, a in enumerate(loop):
            j = (i + 1) % len(loop)
            b = loop[j]
            if (a, b) not in owner:
                continue
            t, k = owner[(a, b)]
            ua, ub = piece.uv[t][k], piece.uv[t][(k + 1) % 3]
            t_edge = thickness + 0.02
            # in the atlas a rim lies beside the edge it belongs to, at the same scale
            flat = piece.uv[t][(k + 1) % 3] - piece.uv[t][k]
            other = atlas[t][(k + 1) % 3] - atlas[t][k]
            scale = np.linalg.norm(other) / max(np.linalg.norm(flat), 1e-6)
            sa = atlas[t][k]
            down = np.array([0, t_edge])
            # fold, then facing
            for quad, uvs in (((b, a, first[i], first[j]), (ub, ua, ua + down, ub + down)),
                              ((first[j], first[i], second[i], second[j]), (ub + down, ua + down, ua + down * 3, ub + down * 3))):
                new_triangles += [(quad[0], quad[1], quad[2]), (quad[0], quad[2], quad[3])]
                new_uv += [(uvs[0], uvs[1], uvs[2]), (uvs[0], uvs[2], uvs[3])]
                in_atlas = [sa + (x - ua) * scale for x in uvs]
                new_second += [(in_atlas[0], in_atlas[1], in_atlas[2]), (in_atlas[0], in_atlas[2], in_atlas[3])]
                new_panel += [piece.panel[t]] * 2
    if new_triangles:
        cloth.points = np.array(points)
        cloth.triangles = np.concatenate([triangles, np.array(new_triangles)])
        piece.uv = np.concatenate([piece.uv, np.array(new_uv)])
        piece.panel = np.concatenate([piece.panel, np.array(new_panel, dtype=object)])
        keep(np.concatenate([atlas, np.array(new_second)]))


def surface_point(cloth_tree, origin, direction):
    hit = cloth_tree.ray_cast(Vector(origin), Vector(direction), 200)
    return None if hit[0] is None else (np.array(hit[0]), unit(np.array(hit[1])), hit[2])


def tree_of(cloth):
    return BVHTree.FromPolygons(cloth.points.tolist(), cloth.triangles.tolist(), all_triangles=True)


def rigid(body, points, triangles, anchor, material, name, uv=None):
    """A part that does not bend, tied to the skin at one place"""
    cloth = Cloth(body, points, triangles, [anchor] * len(points))
    if uv is None:
        p = cloth.points[cloth.triangles]
        e1 = unit(p[:, 1] - p[:, 0])
        n = unit(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]))
        e2 = np.cross(n, e1)
        rel = p - p[:, :1]
        uv = np.stack([(rel * e1[:, None]).sum(2), (rel * e2[:, None]).sum(2)], axis=2)
    return Piece(cloth, material, uv, np.array([name] * len(cloth.triangles), dtype=object))


def disc(body, centre, normal, radius, height, anchor, material, name, sides=12):
    """A button or rivet"""
    normal = unit(np.array(normal, float))
    a = unit(np.cross(normal, (0, 0, 1) if abs(normal[2]) < 0.9 else (1, 0, 0)))
    b = np.cross(normal, a)
    points = []
    for scale, up in ((1.0, 0.0), (0.92, height * 0.8), (0.55, height)):
        for k in range(sides):
            angle = 2 * np.pi * k / sides
            points.append(centre + (a * np.cos(angle) + b * np.sin(angle)) * radius * scale + normal * up)
    points.append(centre + normal * height * 0.85)
    triangles = []
    for ring in range(2):
        for k in range(sides):
            p, q = ring * sides + k, ring * sides + (k + 1) % sides
            triangles += [(p, q, q + sides), (p, q + sides, p + sides)]
    for k in range(sides):
        triangles.append((2 * sides + k, 2 * sides + (k + 1) % sides, 3 * sides))
    return rigid(body, points, triangles, anchor, material, name)


def tube(body, path, radius, anchors, material, name, sides=6, up=None, flat=1.0, closed=False):
    """A cord, lace or strap along a path; flat < 1 squashes it against the direction up"""
    path = np.array(path, float)
    count = len(path)
    points, cloth_anchors, uvs = [], [], []
    length = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))])
    for i in range(count):
        ahead = path[(i + 1) % count] if closed else path[min(i + 1, count - 1)]
        behind = path[i - 1] if closed else path[max(i - 1, 0)]
        t = unit(ahead - behind)
        n = unit(np.array(up[i] if up is not None else (0, 0, 1), float))
        n = unit(n - t * np.dot(n, t))
        if np.linalg.norm(n) < 0.5:
            n = unit(np.cross(t, (1, 0, 0)))
        s = np.cross(t, n)
        for k in range(sides):
            angle = 2 * np.pi * k / sides
            points.append(path[i] + (s * np.cos(angle) + n * np.sin(angle) * flat) * radius)
            cloth_anchors.append(anchors[i])
    triangles = []
    for i in range(count if closed else count - 1):
        for k in range(sides):
            a, b = i * sides + k, i * sides + (k + 1) % sides
            c, d = ((i + 1) % count) * sides + k, ((i + 1) % count) * sides + (k + 1) % sides
            triangles += [(a, b, d), (a, d, c)]
            u0, u1 = k / sides * 2 * np.pi * radius, (k + 1) / sides * 2 * np.pi * radius
            v0, v1 = length[i], length[i + 1] if i + 1 < count else length[i] + 1
            uvs += [((u0, v0), (u1, v0), (u1, v1)), ((u0, v0), (u1, v1), (u0, v1))]
    cloth = Cloth(body, points, triangles, cloth_anchors)
    return Piece(cloth, material, np.array(uvs), np.array([name] * len(triangles), dtype=object))
