"""Cuts the body surface into panels, openings, glass and lamps along the measured outlines."""
import sys

import numpy as np

import geo
import skin
from geo import Mesh, sdf, line, side_of
import outlines as O

GAP = 2.1                       # half width of a panel gap


def side(p):
    return np.stack([p[:, 0], p[:, 2]], 1)


def front(p):
    return np.stack([np.abs(p[:, 1]), p[:, 2]], 1)


def top(p):
    return np.stack([p[:, 0], np.abs(p[:, 1])], 1)


def limit(s, *conditions):
    """Restrict a region to where all conditions (negative = allowed) hold."""
    for c in conditions:
        s = np.maximum(s, c)
    return s


# ---- regions, negative inside
def r_arches(p):
    return np.minimum(sdf(O.ARCH_FRONT, side(p)), sdf(O.ARCH_REAR, side(p)))


ROLL = 5.0                       # radius of the rolled edge of the arches


def r_arch_cut(p):
    """Where the skin ends: the rolled edge fills the rest up to the opening."""
    return r_arches(p) - ROLL


def r_windows(p):
    return limit(sdf(O.WINDOWS, side(p)), 520 - np.abs(p[:, 1]))


def r_windscreen(p):
    return limit(sdf(O.WINDSCREEN, front(p)), p[:, 0] - 1500, 330 - p[:, 0])


def r_cowl(p):
    return limit(sdf(O.COWL, top(p)), p[:, 2] - 1052, 960 - p[:, 2])


def r_lamp(p):
    return limit(sdf(O.LAMP_FRONT, front(p)), p[:, 0] + 200)


def r_slot(p):
    return limit(sdf(O.BONNET_SLOT, front(p)), p[:, 0] + 600)


def r_grille(p):
    return limit(sdf(O.GRILLE, front(p)), p[:, 0] + 600)


def r_intake(p):
    return limit(sdf(O.INTAKE, front(p)), p[:, 0] + 450)


def r_low(p):
    return limit(sdf(O.SLOT_LOW, front(p)), p[:, 0] + 600)


def r_rear_window(p):
    return limit(sdf(O.REAR_WINDOW, front(p)), 3000 - p[:, 0])


def r_tail(p):
    s = limit(sdf(O.LAMP_REAR, front(p)), sdf(O.LAMP_REAR_SIDE, side(p)), 3400 - p[:, 0])
    return np.minimum(s, limit(sdf(O.LIGHT_STRIP, front(p)), 3400 - p[:, 0]))


def r_diffuser(p):
    return limit(sdf(O.REAR_CUT, front(p)), 3560 - p[:, 0])


# ---- panel gaps: distance to the line minus half the width
def g_doors(p):
    q = side(p)
    s = np.minimum(line(O.DOOR_FRONT_EDGE, q), np.minimum(line(O.DOOR_SPLIT, q), line(O.DOOR_REAR_EDGE, q)))
    s = np.minimum(s, line(O.BUMPER_REAR_SEAM, q) + .6)
    s = np.minimum(s, line(O.BUMPER_FRONT_SEAM, q) + .6)
    return limit(s, 500 - np.abs(p[:, 1])) - GAP


def g_bonnet(p):
    return limit(line(O.BONNET_SIDE, top(p)), 700 - p[:, 2], p[:, 0] - 600) - GAP


def g_tailgate(p):
    return limit(line(O.TAILGATE, front(p)), 3000 - p[:, 0]) - GAP


def g_washer(p):
    s = np.abs(sdf(O.WASHER, front(p), 40)) + .4
    return limit(s, p[:, 0] + 450) - GAP * .8


def g_flap(p):
    return limit(np.abs(sdf(O.FUEL_FLAP, side(p), 40)) + .4, 500 - np.abs(p[:, 1])) - GAP


GAP_LINES = ((O.DOOR_FRONT_EDGE, side), (O.DOOR_SPLIT, side), (O.DOOR_REAR_EDGE, side), (O.BUMPER_REAR_SEAM, side),
             (O.BUMPER_FRONT_SEAM, side), (O.BONNET_SIDE, top), (O.TAILGATE, front), (np.vstack([O.WASHER, O.WASHER[:1]]), front))


def arc(wheel, r):
    a = np.radians(np.linspace(-6, 186, 60))
    return np.stack([wheel + r * np.cos(a), skin.AXLE_Z + r * np.sin(a)], 1)


# edges of the surface itself: the mesh follows them, so that they stay crisp
_x = np.linspace(560, 2380, 40)
CREASES = [(arc(w, skin.LIP + d), side) for w in (0, skin.WHEELBASE) for d in (0, 8, 16)]
CREASES += [(np.stack([_x, skin.DOOR_UP(_x) + d], 1), side) for d in (-5, 0, 5)]
GAPS = (g_doors, g_bonnet, g_tailgate, g_washer)
REGIONS = (('arches', r_arch_cut), ('windows', r_windows), ('windscreen', r_windscreen), ('cowl', r_cowl), ('lamp', r_lamp),
           ('slot', r_slot), ('grille', r_grille), ('intake', r_intake), ('low', r_low), ('rear_window', r_rear_window),
           ('tail', r_tail), ('diffuser', r_diffuser))


def base(cell=34.0):
    """Left half of the surface, fine where it bends and along every outline."""
    p, q = skin.body_mesh(cell)
    m = Mesh(p, np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]))
    keep = (np.sign(m.p[m.t][:, :, 1]).sum(1) > -3)
    m = m.take(keep)
    left = m.split(lambda p: -p[:, 1], 1e-6)
    m = m.take(left)
    m.p[np.abs(m.p[:, 1]) < 1e-3, 1] = 0

    def proj(q):
        flat = np.abs(q[:, 1]) < 1e-6
        r = skin.project(q, steps=3)
        r[flat, 1] = 0
        return r

    def bend(a, b, l):
        # compare with the middle as well: a narrow crease may hide between two equal ends
        i = np.nonzero(l > 6)[0]
        na, nb = skin.normals(a[i]), skin.normals(b[i])
        nm = skin.normals(skin.project((a[i] + b[i]) / 2, steps=2))
        c = np.minimum((na * nb).sum(1), 2 * np.minimum((na * nm).sum(1), (nb * nm).sum(1)) ** 2 - 1)
        hit = np.zeros(len(l), bool)
        hit[i] = c < np.cos(np.radians(np.where(l[i] > 12, 11, 15)))
        return hit
    m.refine(bend, proj, 6)

    def near(a, b, l):
        i = np.nonzero(l > 19)[0]
        c = (a[i] + b[i]) / 2
        s = np.full(len(i), 1e9)
        for r in [r for _, r in REGIONS] + list(GAPS):
            s = np.minimum(s, np.abs(r(c)))
        hit = np.zeros(len(l), bool)
        hit[i] = s < l[i] * .55
        return hit
    m.refine(near, proj, 5)
    m.relax(proj)

    def shade(a, b, l):
        # split where the averaged normal would light the middle of an edge wrongly
        i = np.nonzero(l > 3.5)[0]
        k = skin.normals(a[i]) + skin.normals(b[i])
        k /= np.maximum(np.linalg.norm(k, axis=1), 1e-9)[:, None]
        c = (k * skin.normals(skin.project((a[i] + b[i]) / 2, steps=2))).sum(1)
        hit = np.zeros(len(l), bool)
        hit[i] = c < np.cos(np.radians(2.5))
        return hit
    for _ in range(4):
        m.refine(shade, proj, 1)
        m.flip()
    return m


def flange(m, depth, width=None, skip=lambda a, b: np.zeros(len(a), bool), f=None, inside=False, top=0.0):
    """Turn the open borders of a skin piece inwards. Returns points, quads and their normals.

    The walls look away from the piece, or into it with inside (for the walls of a recess).
    They reach from top to depth below the surface.
    """
    e = m.border()
    a, b = m.p[e[:, 0]], m.p[e[:, 1]]
    keep = ~(skip(a, b) | ((np.abs(a[:, 1]) < 1e-3) & (np.abs(b[:, 1]) < 1e-3)))
    e, a, b = e[keep], a[keep], b[keep]
    na, nb = skin.normals(a), skin.normals(b)
    p = np.concatenate([a - na * top, b - nb * top, b - nb * depth, a - na * depth])
    n = len(a)
    i = np.arange(n)
    q = m.p[m.t]                    # the skin's triangles may run either way round
    turn = np.sign((np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]) * skin.normals(q.mean(1))).sum())
    out = np.cross(b - a, na + nb) * (-turn if inside else turn)
    out /= np.maximum(np.linalg.norm(out, axis=1), 1e-9)[:, None]
    # smooth the wall normals along the border
    ids = np.concatenate([e[:, 0], e[:, 1]])
    acc = np.zeros((len(m.p), 3))
    np.add.at(acc, ids, np.concatenate([out, out]))
    acc /= np.maximum(np.linalg.norm(acc, axis=1), 1e-9)[:, None]
    va = np.where((acc[e[:, 0]] * out).sum(1)[:, None] > .8, acc[e[:, 0]], out)
    vb = np.where((acc[e[:, 1]] * out).sum(1)[:, None] > .8, acc[e[:, 1]], out)
    t = np.concatenate([np.stack([i, i + 3 * n, i + 2 * n], 1), np.stack([i, i + 2 * n, i + n], 1)])
    return p, t, np.concatenate([va, vb, vb, va])


def rolled(m, depth=30.0):
    """The edge of the wheel arches: round into the opening, then straight inwards."""
    e = m.border()
    a, b = m.p[e[:, 0]], m.p[e[:, 1]]
    ok = (np.abs(r_arch_cut(a)) < 1.5) & (np.abs(r_arch_cut(b)) < 1.5)
    a, b = a[ok], b[ok]
    rows = []
    for q in (a, b):
        n = skin.normals(q)
        x = q[:, 0] - np.where(q[:, 0] < 1500, 0, skin.WHEELBASE)
        u = np.stack([-x, 0 * x, -np.maximum(q[:, 2] - skin.AXLE_Z, 0)], 1)
        u -= (u * n).sum(1)[:, None] * n
        u /= np.linalg.norm(u, axis=1)[:, None]
        w = [(q + ROLL * (np.sin(t) * u - (1 - np.cos(t)) * n), np.cos(t) * n + np.sin(t) * u) for t in np.radians([0, 45, 90])]
        w.append((w[-1][0] - (depth - ROLL) * n, u))
        rows.append(w)
    k, i, P, T, N = len(a), np.arange(len(a)), [], [], []
    for j in range(len(rows[0]) - 1):
        o = len(P) * k
        for r, h in ((0, j), (1, j), (1, j + 1), (0, j + 1)):
            P.append(rows[r][h][0])
            N.append(rows[r][h][1])
        T += [np.stack([i, i + k, i + 2 * k], 1) + o, np.stack([i, i + 2 * k, i + 3 * k], 1) + o]
    return np.concatenate(P), np.concatenate(T), np.concatenate(N)


class Out:
    """Collects raw meshes: points in drawing millimetres, triangles, normals, material, mesh name."""
    def __init__(self):
        self.items, self.tags, self.at = [], [], {}

    def add(self, p, t, n, material, group='Body', both=True, at=None):
        """at: the points of the skin that a piece lying further in belongs to."""
        if len(t):
            if at is not None:
                self.at[len(self.items)] = at
            f = sys._getframe(1)
            while f.f_code.co_name in ('skin', 'well', 'add', '<lambda>'):
                f = f.f_back
            self.tags.append(f.f_code.co_name)
            self.items.append((np.asarray(p, float), np.asarray(t, np.int64), n, material, group, both))

    def skin(self, m, material, group='Body', offset=0.0, both=True):
        n = skin.normals(m.p)
        self.add(m.p + n * offset, m.t, n, material, group, both, at=m.p)

    def well(self, m, material, depth, top=0.0):
        """A sunk floor and the walls round it, so that nothing shows past its edge."""
        self.skin(m, material, offset=-depth)
        self.add(*flange(m, depth, inside=True, top=top), 'Liner')


# half outline of the floor slab
SLAB = [(-900, 0), (-900, 470), (-760, 650), (-650, 790), (-590, 840), (-440, 875), (-440, 610), (440, 610), (440, 850), (2500, 850), (2500, 610), (3380, 610), (3380, 800), (3860, 740), (3860, 0)]


def cut(out):
    m = base()
    print('base', len(m.p), len(m.t))
    for poly, view in CREASES:
        m.split(lambda p: side_of(poly, view(p)), .05)
    pieces = {}
    for name, r in REGIONS:
        i = m.split(r)
        pieces[name] = m.take(i)
        m = m.take(~i)
    c = m.p[m.t].mean(1)
    under = (skin.normals(c)[:, 2] < -.75) & (c[:, 2] < 330)
    # the floor slab hides the middle of the underside
    c = (sdf(SLAB, np.abs(top(m.p))) < -25)[m.t].all(1)
    out.skin(m.take(under & ~c), 'Plastic')
    m = m.take(~under)
    gaps = []
    for poly, view in GAP_LINES:
        m.split(lambda p: side_of(poly, view(p)), .05)
    for g in GAPS:
        i = m.split(g, .1)
        gaps.append(m.take(i))
        m = m.take(~i)
    for g in gaps:
        out.skin(g, 'Liner', offset=-11)
    low = lambda a, b: (np.abs(r_arch_cut(a)) < 1.5) & (np.abs(r_arch_cut(b)) < 1.5)     # these edges are rolled
    out.add(*rolled(m), 'Paint')
    # the fuel flap exists on the right only: draw both halves separately
    out.skin(m, 'Paint', both='left')
    r = Mesh(m.p.copy(), m.t.copy())
    r.refine(lambda a, b, l: (l > 9) & (np.minimum(a[:, 1], b[:, 1]) > 500) & (np.abs(sdf(O.FUEL_FLAP, side((a + b) / 2), 40)) < l * .5 + 2), skin.project, 5)
    r.split(lambda p: sdf(O.FUEL_FLAP, side(p), 40), .05)
    i = r.split(g_flap, .1)
    out.skin(r.take(i), 'Liner', offset=-11, both='right')
    r = r.take(~i)
    out.skin(r, 'Paint', both='right')
    p, t, n = flange(m, 13, skip=low)
    out.add(p, t, n, 'Paint', both='left')
    p, t, n = flange(r, 13, skip=low)
    out.add(p, t, n, 'Paint', both='right')
    glazing(out, pieces)
    return pieces, m


PANES = (([(745, 0)], O.PILLAR_SPLIT), (O.PILLAR_SPLIT, O.PILLAR_REAR), (O.PILLAR_REAR, None))


def pane(p, lo, hi):
    """Side glass up to the narrow black pillars, which lean with the door edges."""
    q = side(p)
    k = sdf(O.WINDOWS, q) + 24
    for poly, d, sign in ((lo, 52, -1), (hi, 52, 1)):
        if poly is not None:
            z = np.array(poly, float)
            x = np.interp(q[:, 1], z[:, 1], z[:, 0]) if len(z) > 1 else z[0, 0]
            k = skin.smax(k, sign * (q[:, 0] - x) + d, 22)
    return k


def windscreen_pane(p):
    return np.maximum(sdf(O.WINDSCREEN, front(p)) + 26 - 200 * (np.abs(p[:, 1]) < 40) * ((p[:, 2] > 1075) & (p[:, 2] < 1330)),
                      -sdf([(-60, 1325), (100, 1325), (130, 1440), (-60, 1440)], front(p)))


def r_clear(p):
    """All the glass one can look through."""
    s = limit(np.minimum.reduce([pane(p, lo, hi) for lo, hi in PANES]), 520 - np.abs(p[:, 1]))
    p = np.stack([p[:, 0], np.maximum(np.abs(p[:, 1]), 60), p[:, 2]], 1)      # the outlines end at the centre
    s = np.minimum(s, limit(sdf(O.WINDSCREEN, front(p)) + 26, p[:, 0] - 1500, 330 - p[:, 0]))
    return np.minimum(s, limit(sdf(O.REAR_CLEAR, front(p)), 3000 - p[:, 0]))


def glazing(out, pieces):
    # side windows: bright frame, black pillars, glass set in
    w = pieces['windows']
    i = w.split(lambda p: limit(sdf(O.WINDOWS, side(p)) + 15, -1e3 * np.ones(len(p))))
    out.skin(w.take(~i), 'ChromeMatt', offset=1.5)
    p, t, n = flange(w.take(~i), 9, top=-1.5)
    out.add(p + 0, t, n, 'ChromeMatt')
    w = w.take(i)
    for lo, hi in PANES:
        i = w.split(lambda p: pane(p, lo, hi))
        out.skin(w.take(i), 'Glass', 'Glass', offset=-5)
        w = w.take(~i)
    # gap between the doors in the black pillar
    for poly in (O.PILLAR_SPLIT, O.PILLAR_REAR):
        w.split(lambda p: side_of(poly, side(p)), .05)
    i = w.split(lambda p: np.minimum(line(O.PILLAR_SPLIT, side(p)), line(O.PILLAR_REAR, side(p))) - 1.8, .1)
    out.skin(w.take(i), 'Liner', offset=-12)
    w = w.take(~i)
    out.skin(w, 'Trim', offset=-3)
    p, t, n = flange(w, 9, top=3, skip=lambda a, b: sdf(O.WINDOWS, side((a + b) / 2)) > -15.5)
    out.add(p - 0, t, n, 'Trim')
    # windscreen with its black edge
    w = pieces['windscreen']
    i = w.split(windscreen_pane)
    out.skin(w.take(i), 'Glass', 'Glass', offset=-3)
    out.skin(w.take(~i), 'Trim', offset=-3)
    out.well(pieces['cowl'], 'Plastic', 14, top=3.2)
    # rear window
    w = pieces['rear_window']
    i = w.split(lambda p: sdf(O.REAR_CLEAR, front(p)))
    out.skin(w.take(i), 'Glass', 'Glass', offset=-3)
    out.skin(w.take(~i), 'Trim', offset=-3)
    # lamp covers
    w = pieces['lamp']
    i = w.split(lambda p: sdf(O.LENS_FRONT, front(p)) - 7)
    out.skin(w.take(i), 'Lens', 'Glass', offset=-3)
    out.skin(w.take(~i), 'Trim', offset=-3)
    w = pieces['tail']
    i = w.split(lambda p: np.abs(p[:, 1]) - 322)
    out.skin(w.take(i), 'Trim', offset=-6)
    pieces['tail'] = w.take(~i)
    out.skin(pieces['tail'], 'LensRear', 'Glass', offset=-2)
    out.well(pieces['slot'], 'Liner', 45)


def assemble(out, bpy, world, materials, moving=None, prefix='SM_Audi'):
    """Make Blender objects, one per mesh name; the moving parts get their origin on the hinge."""
    groups = {}
    for p, t, n, mat, group, both in out.items:
        if n is None:
            fn = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
            fn /= np.maximum(np.linalg.norm(fn, axis=1), 1e-9)[:, None]
            p, n, t = p[t].reshape(-1, 3), np.repeat(fn, 3, 0), np.arange(3 * len(t)).reshape(-1, 3)
        sides = {True: (1, -1), False: (1,), 'left': (1,), 'right': (-1,)}[both]
        for s in sides:
            g = groups.setdefault(group.replace('*', 'L' if s > 0 else 'R'), dict(p=[], t=[], n=[], m=[], k=0, mats=[]))
            if mat not in g['mats']:
                g['mats'].append(mat)
            f = np.array([1, s, 1.0])
            q, m = world(p * f), n * f * [-1, 1, 1]
            # wind every face so that it looks where its normals point
            fn = np.cross(q[t[:, 1]] - q[t[:, 0]], q[t[:, 2]] - q[t[:, 0]])
            back = (fn * m[t].sum(1)).sum(1) < 0
            g['p'].append(q)
            g['n'].append(m)
            g['t'].append(np.where(back[:, None], t[:, ::-1], t) + g['k'])
            g['m'].append(np.full(len(t), g['mats'].index(mat)))
            g['k'] += len(p)
    origin = {}
    for name, (o, *_) in (moving or {}).items():               # the hinge, or the middle of a part that comes off
        q = np.concatenate(groups[name]['p'])[np.unique(np.concatenate(groups[name]['t']))]      # only points in use
        origin[name] = (q.min(0) + q.max(0)) / 2 if o is None else world(o[None])[0]
    made = {}
    for name, g in groups.items():
        o = next((origin[k] for k in origin if name in (k, k + 'Glass', k + 'Badges', k + 'Plates')), np.zeros(3))
        p, t, n, mi = (np.concatenate(g[k]) for k in ('p', 't', 'n', 'm'))
        e = np.linalg.norm(np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]), axis=1)
        ok = e > 1e-12
        t, mi = t[ok], mi[ok]
        me = bpy.data.meshes.new(prefix + name)
        me.from_pydata((p - o).tolist(), [], t.tolist())
        for mat in g['mats']:
            me.materials.append(materials[mat])
        me.polygons.foreach_set('material_index', mi.astype(np.int32))
        me.shade_smooth()
        me.normals_split_custom_set_from_vertices(n.tolist())
        me.update()
        ob = bpy.data.objects.new(prefix + name, me)
        ob.location = o
        bpy.context.collection.objects.link(ob)
        made[name] = ob
    return made
