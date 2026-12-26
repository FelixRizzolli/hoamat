#!/usr/bin/env python3
"""Writes Content/breakables.json and Content/safe_places.json. Forces, energies and masses come from
world/montan/streets/breakage.json (S), world/montan/nature/breakage.json (N), world/*/architecture/building_types.json (A);
most of them are computed or estimated there, not tested. (E) = own estimate."""
import json, os
W = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../world')
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'Content')
WOOD, OLDWOOD, LARCH, STEEL, DARK, STONE, PORPH, PLASTER, GREEN, VINE, APPLE, RED, WHITE, GLASS, TILE, NET, BLUE, SOIL = (
 [.42,.30,.18],[.33,.29,.24],[.50,.31,.17],[.52,.54,.56],[.13,.14,.15],[.46,.44,.41],[.45,.33,.29],[.82,.76,.64],[.14,.27,.09],[.20,.34,.10],[.18,.36,.13],[.55,.06,.05],[.85,.85,.83],[.55,.68,.70],[.52,.24,.15],[.09,.10,.10],[.10,.22,.50],[.20,.14,.09])

def P(size, at, colour, comes=2, **k):
    d = dict(size=size, at=at, colour=colour, comes=comes); d.update(k); return d
def Cyl(d, h, at, colour, comes=2, **k): return P([d, d, h], at, colour, comes, shape='cylinder', **k)
def Bar(d, l, at, colour, comes=2, **k): return P([d, d, l], at, colour, comes, shape='cylinder', turn=[0, 90, 0], **k)    # round, along x
def Leaves(size, at, colour=VINE, comes=2, **k): return P(size, at, colour, comes, look='leaves', **k)
def Pane(size, at, comes=2, **k): return P(size, at, GLASS, comes, look='glass', **k)
def Stay(part, frm=0): part.update(comes=0); part.update({'from': frm} if frm else {}); return part
def tilt(d): return dict(how='tilt', degrees=d)

K = {}
def kind(name, src, material, mass, force, energy, size, parts, repair='', **k):
    assert name not in K, name
    K[name] = dict(source=src, repair=repair, material=material, mass=mass, force=force, energy=energy, size=size, parts=parts, **k)

# ---- vineyards and orchards: one thing is one section between two posts, along x
def vine(post, colour, thick, force, energy, mesh):
    wires = [P([5, .012, .012], [0, 0, z], STEEL, 2) for z in (.7, 1.35, 2.0)]
    whole = [Cyl(.06, .75, [-2 + i, 0, .375], OLDWOOD, 2, split=1) for i in range(5)]
    leaves = [Leaves([1.0, .42, 1.15], [-2 + i, 0, 1.38], VINE, 2) for i in range(5)]
    flat = [Stay(Leaves([1.9, .9, .16], [-1.4 + 1.5 * i, .5, .12], VINE, 0, fixed=True), 2) for i in range(3)]
    p = Cyl(thick, 2.1, [-2.5, 0, 1.05], colour, 0) if 'steel' in post else P([thick, thick, 2.1], [-2.5, 0, 1.05], colour, 2, shape='cylinder' if 'wood' in post else 'box', split=2)
    stump = [] if 'steel' in post else [Stay(Cyl(thick, .22, [-2.5, 0, .11], colour, 0, fixed=True), 2)]
    kind(post, 'N', 'Vines', 75, force, energy, [5, .5, 2.1], [p] + stump + whole + leaves + wires + flat, 'vines', lean=tilt(16), broken=tilt(84), lean_at=.45, seconds=.45,
         slack=2, tangle=.2, small=dict(Leaves=26, Chips=8, Dust=3), danger=12, mesh='', mesh_lean='', mesh_broken='/Game/Hoamat/World/Plants/Meshes/SM_VineRow_Broken_Flat_A.SM_VineRow_Broken_Flat_A', mesh_fallen=True)
vine('vine_steel', STEEL, .055, 4, 4, 0); vine('vine_wood', LARCH, .08, 8, 4.5, 0); vine('vine_concrete', STONE, .08, 8, 4, 0)
kind('vine_end', 'N', 'Wood', 50, 14, 5, [.5, .3, 2.2], [P([.11, .11, 2.3], [0, 0, 1.1], LARCH, 2, shape='cylinder', turn=[0, -15, 0], split=3), Stay(Cyl(.11, .25, [.25, 0, .12], LARCH, 0, fixed=True)), P([1.6, .012, .012], [-.6, 0, 1.0], STEEL, 2, turn=[0, 55, 0])],
     'vines', lean=tilt(20), slack=8, tangle=.1, small=dict(Chips=14, Dust=4), danger=12)
def apple(name, net, force, energy):
    trees = [Cyl(.07, 1.1, [-3.15 + .9 * i, 0, .55], OLDWOOD) for i in range(8)] + [Leaves([.85, 1.1, 2.3], [-3.15 + .9 * i, 0, 2.0], APPLE, 2) for i in range(8)]
    # the net slides off its wire: folds that hang down one side when it leans, a crumpled heap over the row when it is broken
    fold = lambda i, w, h, at, turn, frm, comes: dict(P([w, h, .012], at, NET, comes, turn=turn, look='leaves', cloth=True), **{'from': frm, 'fixed': True})
    hang = [fold(i, .78, 1.7 + .35 * (i % 3), [-3.2 + .71 * i, .55 + .10 * (-1) ** i, 2.55 - .17 * (i % 3)], [14 * (-1) ** i, 7 * (-1) ** (i // 2), 74 + 7 * (i % 3)], 1, 2) for i in range(10)]
    heap = [fold(i, 1.0, 1.25 + .3 * (i % 2), [-3.2 + .8 * i, .55 + .28 * (-1) ** i, .52 + .16 * (i % 3)], [27 * (i % 4) - 40, 13 * (-1) ** i, 24 * (-1) ** (i // 2) + 9 * (i % 3)], 2, 0) for i in range(9)]
    top = [P([7.2, 3.0, .03], [0, 0, 3.55], NET, 1, look='leaves', cloth=True)] + hang + heap if net else []
    kind(name, 'N', 'Vines', 220 if net else 200, force, energy, [7.2, .9, 3.5], [P([.09, .09, 3.5], [-3.6, 0, 1.75], STONE, 2, split=3), Stay(P([.09, .09, .5], [-3.6, 0, .25], STONE, 0, fixed=True))] + trees + top + [P([7.2, .015, .015], [0, 0, z], STEEL, 2) for z in (1., 2.2, 3.4)]
         + [Stay(Leaves([2.2, 1.1, .25], [-2.4 + 2.4 * i, .5, .14], APPLE, 0, fixed=True), 2) for i in range(3)], 'vines', lean=tilt(12), slack=2 if net else 1,
         down_after=3 if net else 0, down_most=3 if net else 0, tangle=.45 if net else .25, small=dict(Leaves=34, Chips=10, Dust=4), danger=14, seconds=.7)
apple('apple_row', False, 12, 6); apple('apple_row_net', True, 13, 9)
kind('apple_end', 'N', 'Stone', 85, 16, 6, [.4, .3, 3.4], [P([.1, .1, 3.5], [0, 0, 1.7], STONE, 2, turn=[0, -12, 0], split=4), P([2.6, .015, .015], [-1, 0, 1.6], STEEL, 2, turn=[0, 52, 0])], 'vines', lean=tilt(15), slack=8, tangle=.1, small=dict(Chips=14, Dust=6), danger=14)
kind('pergola', 'N', 'Vines', 170, 12, 5, [5, 2.6, 2.2], [Cyl(.1, 1.4, [-2.45, -1.0, .7], LARCH, 2, split=2), Cyl(.1, 2.1, [-2.45, 1.0, 1.05], LARCH, 2, split=2), P([5, .08, .08], [0, 1.1, 2.1], LARCH, 1, split=2), P([5, .08, .08], [0, -1.2, 1.4], LARCH, 2, split=2)]
     + [Leaves([1.2, 2.5, .3], [-1.9 + 1.25 * i, 0, 1.78], VINE, 2, turn=[0, 0, 16]) for i in range(4)] + [Stay(Leaves([5, 2.4, .35], [0, 0, .35], VINE, 0, fixed=True), 2)], 'vines', lean=tilt(12), slack=1, down_after=2, down_most=2, tangle=.4, small=dict(Leaves=40, Chips=14, Dust=4), danger=14, seconds=.6)
kind('sprinkler', 'N', 'Metal', 6, .9, .3, [.12, .12, 3.6], [Cyl(.04, 3.6, [0, 0, 1.8], STEEL, 0), P([.15, .05, .12], [0, 0, 3.62], RED, 1)], 'vines', broken=tilt(80), lean=tilt(25), water=25, small=dict(Water=20))

# ---- fences, gates, hedges
kind('fence_wood', 'S', 'Wood', 22, 5, .75, [2.5, .14, 1.1], [Cyl(.11, 1.1, [-1.2, 0, .55], OLDWOOD, 2, split=2), Bar(.08, 2.5, [0, .05, .45], WOOD, 2, split=3), Bar(.08, 2.5, [0, .05, .9], WOOD, 1, split=3), Stay(Cyl(.11, .15, [-1.2, 0, .07], OLDWOOD, 0, fixed=True))],
     'fence', lean=tilt(14), slack=1, small=dict(Chips=22, Dust=3), danger=10)
kind('fence_mesh', 'S', 'Metal', 8, 4, 2, [2.5, .08, 1.5], [Cyl(.045, 1.5, [-1.2, 0, .75], [.12,.25,.14], 0), P([2.5, .02, 1.4], [0, 0, .75], [.2,.32,.22], 0, look='leaves')], 'fence', lean=tilt(28), broken=tilt(86), slack=1, down_after=1, down_most=1, tangle=.3, small=dict(Dust=3), danger=8, seconds=.35)
kind('fence_iron', 'S', 'Metal', 55, 25, 10, [2.5, .3, 1.3], [Stay(P([2.5, .3, .4], [0, 0, .2], STONE, 0, fixed=True))] + [P([.03, .03, .9], [-1.15 + .23 * i, 0, .85], DARK, 0) for i in range(11)] + [P([2.5, .04, .05], [0, 0, 1.22], DARK, 0)], 'fence', lean=tilt(20), broken=tilt(80), pivot=.4, small=dict(Chips=6, Dust=5, Sparks=6), danger=12)
kind('gate_yard', 'S', 'Wood', 45, 12, 1.5, [1.6, .1, 1.7], [P([1.6, .05, .16], [0, 0, .5], LARCH, 2, split=2), P([1.6, .05, .16], [0, 0, 1.4], LARCH, 2, split=2)] + [P([.14, .04, 1.6], [-.7 + .2 * i, .04, .85], LARCH, 2) for i in range(8)], 'fence', lean=dict(how='swing', degrees=75), small=dict(Chips=18, Dust=3), danger=10, seconds=.5)
kind('hedge', 'S', 'Vines', 30, 1.5, 1.6, [2, .8, 1.5], [Leaves([1.05, .85, 1.45], [-.5 + i, 0, .74], GREEN, 2) for i in range(2)] + [Stay(Leaves([2, 1.1, .3], [0, 0, .15], GREEN, 0, fixed=True), 2)], 'garden', lean=tilt(20), small=dict(Leaves=30, Chips=6))

# ---- walls
def stones(nx, nz, w, d, h, colour, upper): return P([w / nx * .97, d * .96, h / nz * .97], [0, 0, h / 2], colour, 2, grid=[nx, 1, nz], step=[w / nx, d, h / nz], upper=upper)
heap = lambda c, w, d: Stay(P([w, d * 1.3, .28], [0, 0, .14], c, 0, fixed=True), 2)
kind('dry_wall', 'S', 'Stone', 1300, 26, 9, [1, .55, 1.2], [stones(3, 4, 1, .55, 1.2, PORPH, .3), heap(PORPH, 1, .6)], 'wall', slack=0, small=dict(Dust=9, Chips=16), danger=16, lean_at=.35)
K['dry_wall']['note'] = 'force raised from 9 kN (free part only) so that a bicycle does not open it'
kind('garden_wall', 'A', 'Stone', 900, 55, 16, [1, .42, 1.1], [stones(2, 4, 1, .4, 1.05, PLASTER, .3), P([1, .46, .07], [0, 0, 1.09], STONE, 1), heap(PLASTER, 1, .5)], 'wall', small=dict(Dust=16, Chips=12), danger=16, lean_at=.35)
kind('parapet', 'S', 'Stone', 860, 60, 45, [1, .4, .9], [stones(2, 3, 1, .4, .9, PORPH, .35), heap(PORPH, 1, .45)], 'wall', small=dict(Dust=10, Chips=14), danger=20, lean_at=.3)
kind('retaining_wall', 'S', 'Stone', 4000, 400, 300, [2, .6, 2], [stones(4, 5, 2, .6, 2, PORPH, 0)], 'wall', hard=True, small=dict(Dust=8, Chips=8), danger=20)
kind('house_wall', 'A', 'Stone', 2500, 500, 400, [2, .75, 3], [Stay(P([2, .75, 3], [0, 0, 1.5], PLASTER, 0))], 'house_front', hard=True, protected=True, building=True, small=dict(Dust=6, Chips=8))
kind('plaster', 'A', 'Stone', 25, 6, .6, [1.5, .05, 1.2], [P([.7, .03, .55], [-.36 + .72 * (i % 2), 0, .3 + .58 * (i // 2)], PLASTER, 2 if i < 2 else 1) for i in range(4)] + [Stay(P([1.4, .012, 1.1], [0, 0, .6], STONE, 0, fixed=True), 1)], 'house_front', building=True, small=dict(Dust=12, Chips=12), lean_at=.3)

# ---- guard rails: four metres each
rail = lambda c: [P([4, .08, .31], [0, -.1, .6], c, 0), P([.1, .1, .8], [-1.95, .03, .4], STEEL, 0)]
kind('guard_rail', 'S', 'Metal', 88, 60, 40, [4, .3, .8], rail(STEEL), 'guard_rail', lean=tilt(22), broken=tilt(78), lean_at=.3, slack=1, small=dict(Sparks=30, Dust=6), danger=20, seconds=.35)
# one beam of the map, two metres
kind('guard_rail_beam', 'S', 'Metal', 44, 60, 20, [2, .3, .8], [P([2, .08, .31], [0, -.1, .6], STEEL, 0), P([.1, .1, .8], [-.95, .03, .4], STEEL, 0)], 'guard_rail', lean=tilt(22), broken=tilt(78), lean_at=.3, slack=1, small=dict(Sparks=20, Dust=4), danger=20, seconds=.35, keep_mesh=True)
kind('guard_rail_wood', 'S', 'Wood', 112, 50, 35, [4, .35, .85], [Bar(.2, 4, [0, -.12, .62], LARCH, 2, split=4), P([.1, .1, .8], [-1.95, .03, .4], STEEL, 0)], 'guard_rail', lean=tilt(18), broken=tilt(70), lean_at=.3, slack=1, small=dict(Chips=34, Dust=6), danger=20)

# ---- street furniture
sign = lambda h, plate: [Cyl(.06, h, [0, 0, h / 2], STEEL, 0), plate]
kind('sign', 'S', 'Metal', 16.4, 4.6, 2.75, [.6, .1, 2.8], sign(2.8, P([.6, .02, .6], [0, -.05, 2.45], WHITE, 2)) + [P([.62, .015, .62], [0, -.035, 2.45], RED, 2)], 'sign', lean=tilt(22), broken=tilt(82), small=dict(Dust=2, Sparks=6), danger=10, keep_mesh=True)
kind('sign_town', 'S', 'Metal', 46.4, 9.2, 5.5, [2, .12, 2.2], [Cyl(.06, 2.2, [x, 0, 1.1], STEEL, 0) for x in (-.8, .8)] + [P([2, .03, .9], [0, -.05, 1.7], WHITE, 2)], 'sign', lean=tilt(20), broken=tilt(84), small=dict(Dust=3, Sparks=8), danger=10, keep_mesh=True)
kind('hiking_post', 'S', 'Wood', 15.6, 7.7, .3, [.7, .12, 2.4], [P([.08, .08, 2.3], [0, 0, 1.25], LARCH, 2, split=3), Stay(P([.08, .08, .15], [0, 0, .07], LARCH, 0, fixed=True))] + [P([.65, .022, .13], [.2, -.05, z], [.85,.80,.62], 1 if z > 2 else 2) for z in (1.75, 1.95, 2.15)], 'sign', lean=tilt(18), small=dict(Chips=18), danger=8)
kind('delineator', 'S', 'Crates', 1.5, .5, .05, [.12, .12, 1.0], [P([.12, .1, 1.0], [0, 0, .5], WHITE, 2), Stay(P([.12, .1, .06], [0, 0, .03], DARK, 0, fixed=True))], 'sign', lean=tilt(30), broken=tilt(86), small=dict(Chips=3), keep_mesh=True)
kind('mirror', 'S', 'Glass', 19.5, 4.6, 2.75, [.65, .12, 2.7], [Cyl(.06, 2.6, [0, 0, 1.3], STEEL, 0), Pane([.6, .04, .6], [0, -.06, 2.4], 1), P([.66, .03, .66], [0, -.03, 2.4], RED, 2)], 'sign', lean=tilt(15), broken=tilt(80), small=dict(Glass=24), danger=8)
def lamp(name, h, mass, force, energy, seconds):
    kind(name, 'S', 'Metal', mass, force, energy, [.3, .3, h], [Cyl(.1 if h < 6 else .14, h, [0, 0, h / 2], DARK, 0), P([.5, .22, .14], [.2, 0, h - .02], DARK, 0), Pane([.36, .16, .08], [.2, 0, h - .12], 2)], 'lamp', lamp=True, lean=tilt(10), broken=tilt(86), fall=h, seconds=seconds, small=dict(Glass=16, Sparks=22, Dust=3), danger=15, lean_at=.35, keep_mesh=True)
lamp('lamp', 4.5, 44.9, 11.1, 6.65, .8); lamp('lamp_tall', 8, 127.2, 34.3, 20.56, 1.1)
kind('power_pole', 'S', 'Wood', 221.6, 240, 8, [.3, .3, 9], [Cyl(.24, 8.4, [0, 0, 4.8], OLDWOOD, 0), P([1.4, .1, .12], [0, 0, 8.4], OLDWOOD, 2, split=2), Stay(Cyl(.24, .6, [0, 0, .3], OLDWOOD, 0, fixed=True))], 'lamp', power=True, pivot=.6, lean=tilt(8), broken=tilt(80), fall=9, seconds=1.3, slack=1, small=dict(Chips=40, Sparks=40, Dust=5), danger=30, keep_mesh=True)
# one metre long, stretched from pole to pole; its foot is at the height of the wires
kind('power_wire', 'E', 'Metal', 12, 8, .5, [1, .2, .4], [P([1, .025, .025], [0, y, .2], DARK, 2, split=8) for y in (-.08, .08)], 'lamp', small=dict(Sparks=40), danger=20)
kind('power_box', 'S', 'Metal', 70, 15, 1.5, [1.2, .35, 1.0], [P([1.2, .35, 1.0], [0, 0, .5], [.55,.57,.52], 0), P([.58, .02, .9], [-.3, -.19, .5], [.6,.62,.57], 2), P([.58, .02, .9], [.3, -.19, .5], [.6,.62,.57], 1)], 'lamp', power=True, lean=tilt(6), broken=tilt(24), small=dict(Sparks=50, Dust=4), danger=15)
kind('bollard', 'S', 'Metal', 15.2, 25.3, 13.65, [.12, .12, .9], [Cyl(.114, .9, [0, 0, .45], STEEL, 0)], 'sign', lean=tilt(18), broken=tilt(46), small=dict(Dust=2, Sparks=4))
kind('bollard_stone', 'S', 'Stone', 230, 12, 2.5, [.3, .3, .7], [P([.3, .3, .7], [0, 0, .35], PORPH, 2)], 'sign', lean=tilt(14), small=dict(Dust=5, Chips=6))
kind('bench', 'S', 'Wood', 65, 12, .8, [1.8, .55, .85], [P([1.8, .1, .04], [0, y, .45], LARCH, 2, split=2) for y in (-.2, -.06, .08)] + [P([1.8, .03, .1], [0, .24, z], LARCH, 1, split=2) for z in (.65, .8)] + [P([.06, .5, .45], [x, 0, .22], DARK, 2) for x in (-.7, .7)], 'bench', lean=tilt(12), small=dict(Chips=22, Dust=2), danger=8)
kind('bench_stone', 'S', 'Stone', 350, 9, 3, [1.8, .45, .47], [P([1.8, .45, .12], [0, 0, .41], PORPH, 2, split=3)] + [Stay(P([.3, .38, .35], [x, 0, .175], PORPH, 0, fixed=True)) for x in (-.6, .6)], 'bench', lean=tilt(6), small=dict(Dust=6, Chips=8), danger=8)
kind('bin', 'S', 'Metal', 15, 4, .3, [.4, .35, 1.0], [Cyl(.05, 1.0, [0, .15, .5], STEEL, 0), Cyl(.34, .55, [0, -.02, .7], [.16,.30,.20], 2)], '', lean=tilt(15), broken=tilt(65), small=dict(Paper=14, Chips=4))
kind('wheelie_bin', 'S', 'Crates', 30, .35, .1, [.58, .72, 1.05], [P([.56, .68, .95], [0, 0, .5], [.18,.22,.19], 2), P([.58, .72, .06], [0, 0, 1.0], [.45,.36,.05], 2)], '', lean=tilt(10), small=dict(Paper=12))
kind('table', 'S', 'Wood', 18, .3, .06, [.8, .8, .74], [P([.8, .8, .04], [0, 0, .72], WHITE, 2), Cyl(.06, .7, [0, 0, .35], DARK, 2), P([.45, .45, .03], [0, 0, .02], DARK, 2)], '', small=dict(Glass=5, Paper=3))
kind('chair', 'S', 'Wood', 5, .15, .05, [.45, .45, .85], [P([.45, .45, .05], [0, 0, .45], WOOD, 2), P([.45, .04, .4], [0, .2, .67], WOOD, 2)] + [P([.04, .04, .44], [x, y, .22], WOOD, 2) for x in (-.18, .18) for y in (-.18, .18)], '', small=dict(Chips=4))
kind('parasol', 'S', 'Wood', 22, .5, .12, [.3, .3, 2.4], [Cyl(.05, 2.4, [0, 0, 1.2], LARCH, 0), Leaves([2.4, 2.4, .25], [0, 0, 2.3], [.75,.70,.55], 2), Stay(P([.5, .5, .08], [0, 0, .04], STONE, 0, fixed=True))], '', broken=tilt(84), lean=tilt(15), seconds=.6)
kind('stall', 'S', 'Wood', 90, 1.5, .8, [3, 1.8, 2.3], [Cyl(.05, 2.2, [x, y, 1.1], WOOD, 2, split=2) for x in (-1.4, 1.4) for y in (-.8, .8)] + [Leaves([3.2, 2.0, .08], [0, 0, 2.28], RED, 1, turn=[0, 0, 8], split=2), P([2.8, .8, .04], [0, -.4, .85], WOOD, 2, split=3), P([2.8, .02, .7], [0, -.8, .5], [.75,.70,.55], 2, split=2)], 'stall', small=dict(Chips=24, Paper=12, Dust=3), danger=15, lean_at=.3)
kind('crates', 'E', 'Crates', 60, 1.2, .35, [.6, .8, 1.2], [P([.58, .38, .28], [0, -.2 + .4 * (i % 2), .15 + .3 * (i // 2)], WOOD, 1 if i > 5 else 2) for i in range(8)], 'crates', small=dict(Chips=26), loose=True, lean_at=.3)
kind('apple_bin', 'N', 'Crates', 330, 6, 1.4, [1.2, 1.0, .8], [P([1.2, .04, .78], [0, y, .4], WOOD, 2, split=2) for y in (-.48, .48)] + [P([.04, .96, .78], [x, 0, .4], WOOD, 2, split=2) for x in (-.58, .58)] + [P([.085, .085, .085], [0, 0, .62], RED, 2, shape='ball', grid=[4, 3, 1], step=[.27, .28, .1]), Stay(P([1.5, 1.4, .1], [0, 0, .05], RED, 0, shape='ball', fixed=True), 2)], 'crates', small=dict(Chips=30), danger=8)
kind('hydrant', 'S', 'Metal', 47.3, 24.6, 1.4, [.3, .3, 1.0], [Cyl(.17, .85, [0, 0, .53], RED, 2), Cyl(.22, .14, [0, 0, .95], RED, 2), P([.36, .1, .1], [0, 0, .75], RED, 2), Stay(Cyl(.24, .1, [0, 0, .05], DARK, 0, fixed=True))], 'hydrant', water=90, small=dict(Water=60, Sparks=8), danger=15, lean=tilt(8))
kind('fountain_wood', 'S', 'Wood', 420, 14, 3, [2.2, .6, .7], [P([2.2, .55, .5], [0, 0, .4], OLDWOOD, 2, split=3), P([.12, .12, 1.3], [-1.05, .35, .65], OLDWOOD, 0), Stay(P([2, .5, .15], [0, 0, .07], STONE, 0, fixed=True))], 'hydrant', water=120, small=dict(Water=50, Chips=26), danger=10)
kind('post_box', 'S', 'Metal', 18, 8, .4, [.42, .25, .6], [P([.42, .24, .6], [0, 0, .3], RED, 2)], 'postbox', lean=dict(how='hang', degrees=18), small=dict(Paper=26), danger=8)
kind('notice_board', 'S', 'Glass', 58.6, 9.2, 5.5, [2, .12, 2.1], [Cyl(.06, 2.1, [x, 0, 1.05], STEEL, 0) for x in (-.9, .9)] + [P([1.9, .05, 1.0], [0, .02, 1.5], WOOD, 0), Pane([1.85, .015, .95], [0, -.03, 1.5], 1)], 'sign', lean=tilt(12), broken=tilt(80), lean_at=.1, small=dict(Glass=26, Paper=16), danger=8)
kind('bus_shelter', 'S', 'Glass', 550, 60, 12, [3, 1.5, 2.4], [P([.08, .08, 2.3], [x, y, 1.15], DARK, 0) for x in (-1.45, 1.45) for y in (-.7, .7)] + [P([3.2, 1.7, .1], [0, 0, 2.35], DARK, 0), Pane([1.4, .015, 1.9], [-.72, .7, 1.2], 1), Pane([1.4, .015, 1.9], [.72, .7, 1.2], 1), Pane([.015, 1.3, 1.9], [-1.45, 0, 1.2], 1)], 'bus_stop', lean=tilt(3), broken=tilt(26), lean_at=.08, small=dict(Glass=60, Dust=4), danger=15)
kind('wood_pile', 'E', 'Wood', 700, 8, 4, [2, .5, 1.3], [P([.2, .48, .2], [0, 0, .65], WOOD, 2, shape='box', grid=[8, 1, 5], step=[.25, .5, .26], upper=.4), Stay(P([1.8, .9, .22], [0, 0, .11], WOOD, 0, fixed=True), 2)], '', lean_at=.25, small=dict(Chips=20, Dust=4), danger=8)
kind('hive', 'E', 'Wood', 30, 1.0, .15, [.5, .55, .8], [P([.48, .5, .32], [0, 0, z], [.80,.68,.25], 2) for z in (.3, .62)] + [P([.55, .58, .05], [0, 0, .82], STEEL, 2)], 'hive', small=dict(Chips=10), danger=14)

# ---- buildings: each opening is a thing, the house itself stands
frame = lambda w, h, c: [P([w, .06, .07], [0, 0, z], c, 2) for z in (.035, h - .035)] + [P([.07, .06, h], [x, 0, h / 2], c, 2) for x in (-w / 2 + .035, w / 2 - .035)]
kind('window_old', 'A', 'Glass', 24, .2, .012, [1.0, .1, 1.3], [Pane([.44, .012, .56], [-.23 + .46 * (i % 2), 0, .36 + .58 * (i // 2)], 1 if i > 1 else 2) for i in range(4)] + frame(1, 1.3, OLDWOOD) + [P([.06, .06, 1.3], [0, 0, .65], OLDWOOD, 2)], 'window', building=True, small=dict(Glass=36, Chips=5), danger=12)
kind('window_new', 'A', 'Glass', 55, .7, .05, [1.4, .1, 1.4], [Pane([1.28, .01, 1.28], [0, -.03, .7], 1, split=3), Pane([1.28, .01, 1.28], [0, .03, .7], 2, split=3)] + frame(1.4, 1.4, WHITE), 'window', building=True, small=dict(Glass=48), danger=12)
kind('shop_window', 'A', 'Glass', 90, 1.4, .12, [2.4, .1, 2.2], [Pane([1.15, .012, 2.1], [x, 0, 1.1], 2, split=4) for x in (-.6, .6)] + frame(2.4, 2.2, DARK), 'window', building=True, small=dict(Glass=80), danger=20)
kind('shutter', 'A', 'Wood', 14, 1.1, .1, [.5, .05, 1.3], [P([.5, .035, 1.3], [0, 0, .65], [.13,.27,.16], 2, split=2)], 'window', building=True, lean=dict(how='hang', degrees=24), small=dict(Chips=10), danger=6, seconds=.5)
kind('door', 'A', 'Wood', 65, 7, .9, [1.0, .09, 2.1], [P([.32, .055, 2.08], [-.33 + .33 * i, 0, 1.05], LARCH, 2, split=2) for i in range(3)] + [P([.9, .02, .06], [0, -.04, z], DARK, 2) for z in (.4, 1.7)], 'door', building=True, lean=dict(how='swing', degrees=82), small=dict(Chips=26, Dust=2), danger=12, seconds=.4)
kind('cellar_gate', 'A', 'Wood', 160, 24, 5, [1.3, .12, 2.6], [P([.42, .075, 2.58], [-.43 + .43 * i, 0, 1.3], OLDWOOD, 2, split=3) for i in range(3)] + [P([1.2, .02, .08], [0, -.05, z], DARK, 2) for z in (.5, 2.1)], 'door', building=True, lean=dict(how='swing', degrees=60), small=dict(Chips=36, Dust=4), danger=14, seconds=.5)
kind('garage_door', 'A', 'Metal', 90, 30, 6, [2.5, .1, 2.2], [P([2.5, .045, .54], [0, 0, .275 + .55 * i], WHITE, 2 if i != 2 else 1) for i in range(4)], 'door', building=True, lean=tilt(6), small=dict(Dust=4, Sparks=6), danger=14)
kind('balcony_rail', 'A', 'Wood', 35, 4, .6, [1.5, .12, 1.0], [P([1.5, .09, .08], [0, 0, .98], LARCH, 1, split=2), P([1.5, .06, .06], [0, 0, .12], LARCH, 2, split=2)] + [P([.13, .03, .85], [-.65 + .186 * i, 0, .53], LARCH, 2) for i in range(8)], 'house_front', building=True, lean=tilt(16), slack=1, small=dict(Chips=22), danger=12)
kind('flower_box', 'A', 'Crates', 12, .5, .06, [.9, .22, .45], [P([.9, .2, .18], [0, 0, .09], [.45,.24,.15], 2, split=2), Leaves([.9, .3, .28], [0, 0, .3], [.62,.08,.12], 2, split=3)], 'window', building=True, loose=True, small=dict(Leaves=16, Chips=8), danger=5)
kind('roof_tiles', 'A', 'Stone', 55, 1.2, .25, [1, 1, .12], [P([.24, .36, .02], [0, 0, .08], TILE, 2, grid=[4, 3, 1], step=[.25, .33, .02], turn=[0, 0, 0]), Stay(P([1, 1, .03], [0, 0, .03], WOOD, 0, fixed=True), 1)], 'house_front', building=True, small=dict(Chips=22, Dust=4), danger=10, lean_at=.3)
for i, p in enumerate(K['roof_tiles']['parts'][:1]): p['upper'] = 0
kind('barn_boards', 'A', 'Wood', 40, 4, .8, [1, .08, 2.6], [P([.19, .028, 2.6], [-.4 + .2 * i, 0, 1.3], OLDWOOD, 1 if i in (1, 3) else 2, split=2) for i in range(5)], 'house_front', building=True, small=dict(Chips=34, Dust=5), danger=12, lean_at=.3)
kind('shed', 'E', 'Wood', 380, 14, 9, [2.4, 1.8, 2.2], [P([.3, .025, 1.9], [0, y, .95], WOOD, 2 if y > 0 else 1, grid=[8, 1, 1], step=[.3, .1, .1]) for y in (-.88, .88)] + [P([.025, 1.7, 1.9], [x, 0, .95], WOOD, 2, split=3) for x in (-1.18, 1.18)] + [P([2.7, 1.15, .05], [0, y, 2.15], TILE, 2, turn=[0, 0, 22 if y < 0 else -22], split=3) for y in (-.52, .52)], 'fence', lean=tilt(7), small=dict(Chips=60, Dust=12), danger=18, lean_at=.3)

# ---- trees. Force and energy: hardwood and conifer rows of (N), with half more because the inertia is not in them
def tree(name, d, h, force, energy, mass, crown, repair='tree', **k):
    kind(name, 'N', 'Wood', mass, force, energy, [max(d, .15), max(d, .15), h], [Stay(Cyl(d, .5, [0, 0, .25], OLDWOOD, 0, fixed=True)), Cyl(d, h * .7, [0, 0, .5 + h * .35], OLDWOOD, 0), Leaves([crown, crown, h * .5], [0, 0, h * .72], GREEN, 0, shape='ball')], repair, pivot=.5,
         lean=tilt(9), broken=tilt(82), fall=h, seconds=.75 + .11 * h, small=dict(Leaves=min(90, int(h * 12)), Chips=20, Dust=6), danger=8 + h, **k)
tree('tree_young', .08, 3.5, 7, 2.5, 25, 1.6); tree('tree_small', .15, 6, 45, 8, 135, 3); tree('tree', .22, 9, 105, 24, 420, 4.5); tree('tree_big', .4, 14, 700, 130, 2500, 8, hard=True)

# ---- never
for n, m, s, t in (('wayside_cross', 52, [.3, .3, 3], [P([.14, .14, 3], [0, 0, 1.5], LARCH, 0), P([1.2, .12, .14], [0, 0, 2.3], LARCH, 0)]), ('wayside_shrine', 3500, [1, 1, 2.5], [P([1, 1, 2], [0, 0, 1], PLASTER, 0), P([1.2, 1.2, .3], [0, 0, 2.2], TILE, 0)]), ('memorial', 4000, [1.2, .6, 2.2], [P([1.2, .6, 2.2], [0, 0, 1.1], STONE, 0)])):
    kind(n, 'S', 'Stone' if m > 100 else 'Wood', m, 400, 300, s, t, protected=True, hard=True)

K['power_pole']['note'] = 'force raised from 122 kN: a car shall stop there, a lorry breaks it (gives_way)'
meshes = [dict(mesh='SM_Prop_Sign', kind='sign', yaw=90), dict(mesh='SM_Prop_SignTown', kind='sign_town', yaw=90), dict(mesh='SM_Prop_SignDir', kind='sign_town', yaw=90), dict(mesh='SM_Prop_Delineator', kind='delineator'), dict(mesh='SM_Prop_Lamp', kind='lamp'),
          dict(mesh='SM_Prop_LampMainRoad', kind='lamp_tall'), dict(mesh='SM_Prop_LampResidentialGlass', **{'with': True}), dict(mesh='SM_Prop_LampMainRoadGlass', **{'with': True}), dict(mesh='SM_Prop_LampMainRoadDoubleGlass', **{'with': True}), dict(mesh='SM_Prop_Pole', kind='power_pole'),
          dict(mesh='SM_Prop_RailBeam', kind='guard_rail_beam', yaw=90),
          # posts stand at the joints, an end begins at the last joint: they fall with the nearest beam
          dict(mesh='SM_Prop_RailPost', kind='guard_rail_beam', reach=1.3, **{'with': True}), dict(mesh='SM_Prop_RailEnd', kind='guard_rail_beam', reach=1.3, **{'with': True}),
          dict(mesh='SM_Prop_Wires', kind='power_wire', yaw=90, along=True, middle=True, up=7.3)]
# SM_Prop_Wall* must not be here: they hold the slope, behind them is a hole
for name, k in K.items():
    k['parts'] = [{a: ([round(x, 4) for x in b] if isinstance(b, list) else b) for a, b in p.items()} for p in k['parts']]
    for a in [a for a, b in k.items() if b == '' or b is False]: del k[a]
os.makedirs(OUT, exist_ok=True)
def dump(name, d):
    text = json.dumps(d, ensure_ascii=False); lead = '{\n' + ',\n'.join(f'"{k}": ' + (('{\n' + ',\n'.join(f' "{a}": {json.dumps(b, ensure_ascii=False)}' for a, b in v.items()) + '\n}') if isinstance(v, dict) and k in ('kinds',) else '[\n' + ',\n'.join(' ' + json.dumps(x, ensure_ascii=False) for x in v) + '\n]' if isinstance(v, list) else json.dumps(v, ensure_ascii=False)) for k, v in d.items()) + '\n}\n'
    assert json.loads(lead) == json.loads(text); open(os.path.join(OUT, name), 'w').write(lead)
dump('breakables.json', dict(note='What breaks and how. Made by tools/destruction/mk_kinds.py. force kN, energy kJ, mass kg, sizes in metres: x along, y through, z up. source: S streets, N nature, A architecture (world/montan/...), E estimate. parts are the stand-in look and the pieces; mesh, mesh_lean, mesh_broken take their place when set.',
    limits=dict(active=120, per_break=24, per_frame=30, resting=700, small=700, solid=220, active_seconds=7, rest_seconds=240, far=110), kinds=K, meshes=meshes))
# ---- places where nothing of a building breaks
safe = []
for town in ('montan', 'auer', 'neumarkt'):
    f = f'{W}/{town}/architecture/landmarks.json'
    if not os.path.exists(f): print('no landmarks of', town); continue
    for x in json.load(open(f))['landmarks']:
        if x['kind'] in ('church', 'chapel', 'wayside shrine', 'war memorial', 'cemetery', 'ruin'):
            o = (x.get('dimensions') or {}).get('outline_m') or [10, 8]
            nums = [v for v in o if isinstance(v, (int, float))][:2] or [10, 8]
            safe.append(dict(id=f"{town}_{x['id']}", what=x['kind'], at=[x['position']['game_x'], x['position']['game_z'], 0], radius=round(max(4, sum(v * v for v in nums) ** .5 / 2 + 1), 1)))
dump('safe_places.json', dict(note='Churches, chapels, shrines, memorials, cemeteries and ruins from the landmarks of the architecture data. Within the radius no part of a building breaks (kinds with building). Metres of the game: x east, y south.', places=safe))
print(len(K), 'kinds', sum(len(k['parts']) for k in K.values()), 'part lines', len(meshes), 'meshes', len(safe), 'safe places')
