"""Compares the built roads with their survey: python pipeline/check_measured.py [area] [--mesh] [--lanes] [--only ss48]

Line, height, grade, width and cross slope come from roads.json. With --mesh the asphalt itself is measured: height in the
middle and 3 m to both sides. --lanes looks for things in a lane like check_lanes.py, but with the true width at every
point; check_lanes.py takes one width per road and reports kerbs where a measured road gets narrower. Prints one line per road and writes build/<area>/measured_check.json.
"""
import json, sys
import numpy as np

import build_area, check_lanes, measured, roadnet


def percentiles(v):
    v = v[np.isfinite(v)]
    return [round(float(x), 3) for x in np.percentile(v, [1, 5, 50, 95, 99])] if len(v) else None


def in_lanes(root, area, lines):
    lanes = check_lanes.Lanes([(np.array(l['points'], float), check_lanes.half_widths(l)) for l in lines], thin=True)
    places = {}
    for m in area['meshes']:
        if m['kind'] in check_lanes.SKIP:
            continue
        for material, t in check_lanes.triangles(f"{root}/meshes/{m['name']}.glb"):
            for _, q, road, up in lanes.hits(m['kind'], material, t + m['origin']):
                for v, i, u in zip(q, road, up):
                    k = int(i), round(v[0] / 12), round(v[2] / 12)
                    if k not in places or places[k][3] < u:
                        places[k] = float(v[0]), float(v[2]), f"{m['kind']} {material}", float(u)
    for (i, _, _), (x, z, what, up) in sorted(places.items(), key=lambda v: -v[1][3]):
        print(f"{x:.1f} {z:.1f}  {lines[i]['cls']} {'measured ' if lines[i].get('survey') else ''}{lines[i]['name'][:30]}: {what}, up to {up:.2f} m")
    print(len(places), 'places with something in a lane (true widths)')


def main(args):
    only = next((args[i + 1].split(',') for i, a in enumerate(args) if a == '--only'), None)
    names = [a for i, a in enumerate(args) if not a.startswith('--') and (i == 0 or args[i - 1] != '--only')]
    name = names[0] if names else json.load(open(build_area.HERE + '/areas.json'))[0]['id']
    root, area, lines = check_lanes.load(name)
    if '--lanes' in args:
        return in_lanes(root, area, lines)
    lift = json.load(open(build_area.HERE + '/road_style.json'))['lift']
    report = {}
    tri = []
    if '--mesh' in args:
        for m in area['meshes']:
            if m['kind'] in ('Road', 'Bridge', 'Tunnel'):
                tri += [t + m['origin'] for mat, t in check_lanes.triangles(f"{root}/meshes/{m['name']}.glb") if mat == 'M_Asphalt']
        tri = np.concatenate(tri)
    for r in measured.Survey(only=only).roads:
        mine = [l for l in lines if l.get('survey') == r.id]
        if not mine:
            continue
        a = []
        for l in mine:
            p = np.array(l['points'], float)
            a.append(np.c_[p, l['at'], l['widths'], l['tilt'], np.full(len(p), l['tunnel'] or l['bridge'])])
        a = np.concatenate(a)
        a = a[np.argsort(a[:, 3], kind='stable')]
        s, d, off, n = measured.nearest_on(r.p, r.s, a[:, [0, 2]])
        open_ = a[:, 6] == 0
        want = r.at(s, r.y)
        dy = a[:, 1] - lift - want
        grid = np.arange(max(s.min(), r.s[0]), min(s.max(), r.s[-1]), 5.)
        y = np.interp(grid, s, a[:, 1])
        grade = lambda v: 100 * np.abs(v[5:] - v[:-5]) / 25 if len(v) > 5 else np.zeros(1)
        o = dict(length=round(float(s.max() - s.min())), of=round(float(r.s[-1] - r.s[0])),
                 line_off=percentiles(d), height_diff=percentiles(np.where(open_, dy, np.nan)),
                 height_over_30cm=round(float((np.abs(dy[open_]) > .3).mean()), 4) if open_.any() else None,
                 worst_height=[round(float(v), 2) for v in (s[open_][np.abs(dy[open_]).argmax()], np.abs(dy[open_]).max())] if open_.any() else None,
                 grade_25m_max=[round(float(np.nanmax(grade(v))), 2) for v in (y, r.at(grid, r.y))],
                 width_diff=percentiles(a[:, 4] - r.at(s, r.w)))
        if len(tri):
            seg = np.gradient(r.p, axis=0)
            seg /= np.maximum(np.hypot(*seg.T), 1e-9)[:, None]
            k = np.flatnonzero(r.kind == 0)[::2]
            c, side = r.p[k], roadnet.normals_of(seg)[k]
            h = [check_lanes.surface(tri, np.c_[c + side * e, r.y[k] + lift + r.slope[k] * e]) for e in (-3., 0., 3.)]
            o['mesh_middle_diff'] = percentiles(h[1] - lift - r.y[k])
            t = (h[2] - h[0]) / 6
            o['mesh_tilt_diff'] = percentiles(t - r.slope[k])
            ok = np.isfinite(t)
            o['mesh_tilt_fits'] = round(float(np.corrcoef(t[ok], r.slope[k][ok])[0, 1]), 3) if ok.sum() > 9 else None
            o['mesh_missing'] = round(float(np.isnan(h[1]).mean()), 4)
        report[r.id] = o
    for k, o in list(report.items())[:12]:
        print(k, json.dumps(o))
    print(len(report), 'measured roads built')
    json.dump(report, open(root + '/measured_check.json', 'w'), indent=1)


if __name__ == '__main__':
    main(sys.argv[1:])
