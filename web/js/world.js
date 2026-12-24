// Streams South Tyrol around the player. Base pack = terrain, roads, rail, water. Town packs add to it.
import * as T from 'three';
import * as M from './materials.js';
const CH = 1000, TILE = 5000, HC = 50;
const COL = [[.36, .40, .27], [.13, .24, .12], [.28, .34, .16], [.31, .45, .16], [.42, .46, .20], [.36, .39, .28], [.50, .46, .40], [.85, .88, .92], [.24, .34, .30], [.26, .36, .22], [.36, .39, .24], [.36, .42, .17], [.25, .38, .13], [.27, .42, .15]];
const clamp = (v, a, b) => v < a ? a : v > b ? b : v;
const key = (ix, iz) => (ix + 4000) * 10000 + iz + 4000;
const cell = v => Math.floor(v / HC);
export function rng(s) { return () => { s = s + 0x6D2B79F5 | 0; let t = Math.imul(s ^ s >>> 15, 1 | s); t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296; }; }

async function pixels(url) {
  const res = await fetch(url); if (!res.ok) throw Error(url + ' ' + res.status);
  const b = await createImageBitmap(await res.blob(), { colorSpaceConversion: 'none', premultiplyAlpha: 'none' });
  const c = document.createElement('canvas'); c.width = b.width; c.height = b.height;
  const g = c.getContext('2d', { willReadFrequently: true }); g.drawImage(b, 0, 0); return g.getImageData(0, 0, b.width, b.height).data;
}

export class World {
  constructor(scene, region, quality) {
    this.scene = scene; this.r = region; this.q = quality; this.blocks = new Map(); this.tiles = new Map(); this.chunks = new Map();
    this.hash = new Map(); this.walls = new Map(); this.towns = new Map(); this.queue = []; this.veg = new Map(); this.failed = 0;
    this.has = new Set(region.blocks.map(b => b.join())); this.makeFoliage();
  }
  // ---- data -------------------------------------------------------------
  bkey(x, z) { return Math.floor((x - this.r.origin[0]) / this.r.block) + ',' + Math.floor((z - this.r.origin[1]) / this.r.block); }
  block(x, z) { return this.blocks.get(this.bkey(x, z)); }
  need(k, roads) {
    if (!this.has.has(k)) return true;
    let b = this.blocks.get(k); if (!b) this.blocks.set(k, b = {});
    const f = k.replace(',', '_'), fail = n => e => { this.failed++; console.warn(e); setTimeout(() => { b[n] = 0; }, 4000); };
    if (!b.hp) { b.hp = 1; Promise.all([pixels(`data/base/h_${f}.png`), pixels(`data/base/c_${f}.png`)]).then(([h, c]) => {
      const H = new Float32Array(h.length / 4), C = new Uint8Array(c.length / 4);
      for (let i = 0; i < H.length; i++) H[i] = (h[i * 4] * 256 + h[i * 4 + 1]) / 10; for (let i = 0; i < C.length; i++) C[i] = c[i * 4];
      b.c = C; b.h = H; }).catch(fail('hp')); }
    if (roads && !b.rp) { b.rp = 1; fetch(`data/base/r_${f}.json`).then(r => { if (!r.ok) throw Error(r.status); return r.json(); }).then(d => { b.roads = this.addRoads(d, null); b.lakes = d.lakes; }).catch(fail('rp')); }
    return roads ? !!(b.h && b.roads) : !!b.h;
  }
  ready(x0, z0, x1, z1, roads) {
    let ok = true; const B = this.r.block, [ox, oz] = this.r.origin;
    for (let i = Math.floor((x0 - ox) / B); i <= Math.floor((x1 - ox) / B); i++) for (let j = Math.floor((z0 - oz) / B); j <= Math.floor((z1 - oz) / B); j++) ok = this.need(i + ',' + j, roads) && ok;
    return ok;
  }
  h(x, z) {
    const b = this.block(x, z); if (!b?.h) return NaN;
    const B = this.r.block, fx = (((x - this.r.origin[0]) % B + B) % B) / HC, fz = (((z - this.r.origin[1]) % B + B) % B) / HC, i = Math.min(399, fx | 0), j = Math.min(399, fz | 0), u = fx - i, v = fz - j, o = j * 401 + i, h = b.h;
    return (h[o] * (1 - u) + h[o + 1] * u) * (1 - v) + (h[o + 401] * (1 - u) + h[o + 402] * u) * v;
  }
  cover(x, z) { const b = this.block(x, z); if (!b?.c) return 0; const B = this.r.block; return b.c[Math.floor((((z - this.r.origin[1]) % B + B) % B) / 25) * 800 + Math.floor((((x - this.r.origin[0]) % B + B) % B) / 25)]; }
  addRoads(d, town) {
    const out = [];
    for (const r of d.roads) {
      const n = (r.length - 4) / 3, p = new Float64Array(n * 3); let a = 0, b = 0, c = 0;
      for (let i = 0; i < n; i++) { a += r[4 + i * 3]; b += r[5 + i * 3]; c += r[6 + i * 3]; p[i * 3] = a / 10; p[i * 3 + 1] = b / 10; p[i * 3 + 2] = c / 10; }
      const o = { cls: r[0], bridge: r[1], name: d.names[r[2]], w: r[3] / 10, p, n, town }; out.push(o);
      for (let i = 0; i < n - 1; i++) {
        const x0 = cell(Math.min(p[i * 3], p[i * 3 + 3])), x1 = cell(Math.max(p[i * 3], p[i * 3 + 3])), z0 = cell(Math.min(p[i * 3 + 2], p[i * 3 + 5])), z1 = cell(Math.max(p[i * 3 + 2], p[i * 3 + 5]));
        for (let x = x0; x <= x1; x++) for (let z = z0; z <= z1; z++) { const k = key(x, z); let l = this.hash.get(k); if (!l) this.hash.set(k, l = []); l.push(o, i); }
      }
    }
    return out;
  }
  near(ix, iz, rad = 1) { const l = []; for (let a = ix - rad; a <= ix + rad; a++) for (let b = iz - rad; b <= iz + rad; b++) { const s = this.hash.get(key(a, b)); if (s) for (let i = 0; i < s.length; i++) l.push(s[i]); } return l; }
  // terrain height with roadbeds cut in and rivers lowered
  shaped(x, z, L) {
    let h = this.h(x, z), rw = 0, ry = 0, sw = 0, sy = 0, mw = 0;
    for (let q = 0; q < L.length; q += 2) {
      const r = L[q]; if (r.bridge) continue; const p = r.p, i = L[q + 1] * 3, ax = p[i], az = p[i + 2], dx = p[i + 3] - ax, dz = p[i + 5] - az;
      const t = clamp(((x - ax) * dx + (z - az) * dz) / (dx * dx + dz * dz || 1), 0, 1), d = Math.hypot(x - ax - dx * t, z - az - dz * t), y = p[i + 1] + (p[i + 4] - p[i + 1]) * t;
      if (r.cls === 12) { const w = clamp(1 - (d - r.w / 2 + 3) / 9, 0, 1); if (w > rw) { rw = w; ry = y - 1.3; } }
      else { const foot = r.cls > 7 && r.cls < 11, w = clamp(1 - (d - r.w / 2 - (foot ? 5 : 9)) / (foot ? 5 : 14), 0, 1); if (w > 0) { const k = w / ((d + 1) * (d + 1)); sw += k; sy += k * y; mw = Math.max(mw, w); } }
    }
    if (rw) h += (Math.min(h, ry) - h) * rw * rw * (3 - 2 * rw);
    if (mw) h += (sy / sw - .14 - h) * mw * mw * (3 - 2 * mw);
    return h;
  }
  // what a wheel stands on: a road deck when there is one, else the terrain mesh
  surface(x, z, y) {
    const c = this.chunks.get(Math.floor(x / CH) + ',' + Math.floor(z / CH)); let g;
    if (c?.fine) { const fx = (x - c.x) / 10, fz = (z - c.z) / 10, i = Math.min(99, fx | 0), j = Math.min(99, fz | 0), u = fx - i, v = fz - j, o = (j + 1) * 103 + i + 1, H = c.fine; g = (H[o] * (1 - u) + H[o + 1] * u) * (1 - v) + (H[o + 103] * (1 - u) + H[o + 104] * u) * v; }
    else g = this.h(x, z);
    let best = -1e9, on = null; const L = this.hash.get(key(cell(x), cell(z))) || [];
    for (let q = 0; q < L.length; q += 2) {
      const r = L[q]; if (r.cls === 12) continue; const p = r.p, i = L[q + 1] * 3, ax = p[i], az = p[i + 2], dx = p[i + 3] - ax, dz = p[i + 5] - az, t = clamp(((x - ax) * dx + (z - az) * dz) / (dx * dx + dz * dz || 1), 0, 1);
      if (Math.hypot(x - ax - dx * t, z - az - dz * t) > r.w / 2 + .4) continue; const h = p[i + 1] + (p[i + 4] - p[i + 1]) * t + .07;
      if (h < y + 1.6 && h > best && h > g - 3) { best = h; on = r; }
    }
    return on ? { y: best, road: on } : { y: g, road: null };
  }
  nearestRoad(x, z, max = 400) {
    let bd = max, o = null; const R = Math.ceil(max / HC), L = this.near(cell(x), cell(z), R);
    for (let q = 0; q < L.length; q += 2) { const r = L[q]; if (r.cls > 7) continue; const p = r.p, i = L[q + 1] * 3, d = Math.hypot(p[i] - x, p[i + 2] - z); if (d < bd) { bd = d; o = { x: p[i], y: p[i + 1], z: p[i + 2], a: Math.atan2(p[i + 3] - p[i], p[i + 5] - p[i + 2]) }; } }
    return o;
  }
  // ---- town packs ---------------------------------------------------------
  addTown(d) {
    if (this.towns.has(d.id)) return;
    const t = { roads: this.addRoads(d, d.id), by: new Map(), trees: new Map() }; let x0 = 1e9, z0 = 1e9, x1 = -1e9, z1 = -1e9;
    for (const b of d.buildings) {
      const k = Math.floor(b[5] / CH) + ',' + Math.floor(b[6] / CH); if (!t.by.has(k)) t.by.set(k, []); t.by.get(k).push(b);
      x0 = Math.min(x0, b[5]); x1 = Math.max(x1, b[5]); z0 = Math.min(z0, b[6]); z1 = Math.max(z1, b[6]);
      for (let i = 10, n = b.length; i < n; i += 2) { const j = i + 2 < n ? i + 2 : 10, s = [b[i] / 10, b[i + 1] / 10, b[j] / 10, b[j + 1] / 10, b[3] + b[2], d.id];
        for (let a = cell(Math.min(s[0], s[2]) - 2); a <= cell(Math.max(s[0], s[2]) + 2); a++) for (let c = cell(Math.min(s[1], s[3]) - 2); c <= cell(Math.max(s[1], s[3]) + 2); c++) { const q = key(a, c); let l = this.walls.get(q); if (!l) this.walls.set(q, l = []); l.push(s); } }
    }
    for (let i = 0; i < d.trees.length; i += 3) { const k = Math.floor(d.trees[i] / CH) + ',' + Math.floor(d.trees[i + 1] / CH); if (!t.trees.has(k)) t.trees.set(k, []); t.trees.get(k).push([d.trees[i], d.trees[i + 2], d.trees[i + 1]]); }
    t.box = [x0 - 500, z0 - 500, x1 + 500, z1 + 500]; this.towns.set(d.id, t); this.dirty(t.box);
  }
  removeTown(id) {
    const t = this.towns.get(id); if (!t) return; this.towns.delete(id);
    for (const [k, l] of this.hash) if (l.some(o => o.town === id)) { const n = []; for (let i = 0; i < l.length; i += 2) if (l[i].town !== id) n.push(l[i], l[i + 1]); n.length ? this.hash.set(k, n) : this.hash.delete(k); }
    for (const [k, l] of this.walls) { const n = l.filter(s => s[5] !== id); n.length ? this.walls.set(k, n) : this.walls.delete(k); }
    this.dirty(t.box);
  }
  dirty([x0, z0, x1, z1]) { for (const c of this.chunks.values()) if (c.x < x1 && c.x + CH > x0 && c.z < z1 && c.z + CH > z0) c.stale = { ground: 1, roads: 1, build: 1, trees: 1 }; for (const [k, v] of this.veg) { this.drop(v); this.veg.delete(k); } }
  // ---- meshes ---------------------------------------------------------------
  grid(x0, z0, size, step, fine) {
    const n = size / step, m = n + 3, H = new Float32Array(m * m);
    if (fine) for (let a = -1; a <= n + 1; a += 5) for (let b = -1; b <= n + 1; b += 5) { const L = this.near(cell(x0 + (a + 2) * step), cell(z0 + (b + 2) * step)); for (let i = a; i < a + 5 && i <= n + 1; i++) for (let j = b; j < b + 5 && j <= n + 1; j++) H[(j + 1) * m + i + 1] = this.shaped(x0 + i * step, z0 + j * step, L); }
    else for (let j = -1; j <= n + 1; j++) for (let i = -1; i <= n + 1; i++) H[(j + 1) * m + i + 1] = this.h(x0 + i * step, z0 + j * step);
    for (let j = 0; j < m; j++) for (let i = 0; i < m; i++) if (Number.isNaN(H[j * m + i])) H[j * m + i] = H[clamp(j, 1, n + 1) * m + clamp(i, 1, n + 1)] || 0;
    const P = new Float32Array(m * m * 3), N = new Float32Array(m * m * 3), C = new Float32Array(m * m * 3), skirt = step * .6 + 4;
    for (let j = 0; j < m; j++) for (let i = 0; i < m; i++) {
      const ii = clamp(i, 1, n + 1), jj = clamp(j, 1, n + 1), o = j * m + i, q = jj * m + ii, edge = ii !== i || jj !== j, x = (ii - 1) * step, z = (jj - 1) * step;
      P[o * 3] = x; P[o * 3 + 1] = H[q] - (edge ? skirt : 0); P[o * 3 + 2] = z;
      const nx = H[q - 1] - H[q + 1], nz = H[q - m] - H[q + m], l = Math.hypot(nx, 2 * step, nz); N[o * 3] = nx / l; N[o * 3 + 1] = 2 * step / l; N[o * 3 + 2] = nz / l;
      const e = fine ? 9 : step * .25; let R = 0, G = 0, B = 0; for (const [a, b] of [[-e, -e], [e, -e], [-e, e], [e, e]]) { const c = COL[this.cover(x0 + x + a, z0 + z + b)] || COL[0]; R += c[0]; G += c[1]; B += c[2]; }
      C[o * 3] = R / 4; C[o * 3 + 1] = G / 4; C[o * 3 + 2] = B / 4;
    }
    const g = new T.BufferGeometry(); g.setAttribute('position', new T.BufferAttribute(P, 3)); g.setAttribute('normal', new T.BufferAttribute(N, 3)); g.setAttribute('color', new T.BufferAttribute(C, 3)); g.setIndex(this.index(m));
    const mesh = new T.Mesh(g, M.terrain); mesh.position.set(x0, 0, z0); mesh.receiveShadow = !!fine; return { mesh, H };
  }
  index(m) { this.ix ??= {}; if (this.ix[m]) return this.ix[m]; const a = new Uint32Array((m - 1) ** 2 * 6); let k = 0; for (let j = 0; j < m - 1; j++) for (let i = 0; i < m - 1; i++) { const o = j * m + i; a.set([o, o + m, o + 1, o + 1, o + m, o + m + 1], k); k += 6; } return this.ix[m] = new T.BufferAttribute(a, 1); }
  roadMesh(cx, cz) {
    const P = [], R = [], I = [], WP = [], WI = [], g = new T.Group(), seen = new Set(), x0 = cx * CH, z0 = cz * CH;
    const quad = (a, b, c, d, t) => { const o = P.length / 3; for (const v of [a, b, c, d]) { P.push(v[0] - x0, v[1], v[2] - z0); R.push(v[3], v[4], v[5] ?? 1, t); } I.push(o, o + 1, o + 2, o + 2, o + 1, o + 3); };
    for (let a = cx * 20; a < cx * 20 + 20; a++) for (let b = cz * 20; b < cz * 20 + 20; b++) {
      const L = this.hash.get(key(a, b)); if (!L) continue;
      for (let q = 0; q < L.length; q += 2) {
        const r = L[q], i = L[q + 1], p = r.p; if (cell((p[i * 3] + p[i * 3 + 3]) / 2) !== a || cell((p[i * 3 + 2] + p[i * 3 + 5]) / 2) !== b) continue;
        if (!r.s) { r.s = new Float32Array(r.n); r.nx = new Float32Array(r.n); r.nz = new Float32Array(r.n);
          for (let k = 0; k < r.n; k++) { const u = Math.max(0, k - 1) * 3, v = Math.min(r.n - 1, k + 1) * 3, dx = p[v] - p[u], dz = p[v + 2] - p[u + 2], l = Math.hypot(dx, dz) || 1; r.nx[k] = -dz / l; r.nz[k] = dx / l; if (k) r.s[k] = r.s[k - 1] + Math.hypot(p[k * 3] - p[k * 3 - 3], p[k * 3 + 2] - p[k * 3 - 1]); } }
        const hw = r.w / 2, up = r.cls === 12 ? 0 : .05 + (11 - r.cls) * .006, pt = (k, s, dy = 0) => [p[k * 3] + r.nx[k] * hw * s, p[k * 3 + 1] + up + dy, p[k * 3 + 2] + r.nz[k] * hw * s, hw * s, r.s[k], hw];
        if (r.cls === 12) { const o = WP.length / 3; for (const v of [pt(i, -1), pt(i, 1), pt(i + 1, -1), pt(i + 1, 1)]) WP.push(v[0] - x0, v[1], v[2] - z0); WI.push(o, o + 1, o + 2, o + 2, o + 1, o + 3); continue; }
        quad(pt(i, -1), pt(i, 1), pt(i + 1, -1), pt(i + 1, 1), r.cls <= 2 ? 0 : r.cls <= 5 && r.w > 5.5 ? 1 : r.cls <= 7 ? 2 : r.cls === 11 ? 4 : 3);
        if (r.bridge) { for (const s of [-1, 1]) quad(pt(i, s, .75), pt(i, s, -1.1), pt(i + 1, s, .75), pt(i + 1, s, -1.1), 5); quad(pt(i, -1, -1.1), pt(i, 1, -1.1), pt(i + 1, -1, -1.1), pt(i + 1, 1, -1.1), 5);
          if (i % 2 === 0) { const y = p[i * 3 + 1] - 1, gy = this.h(p[i * 3], p[i * 3 + 2]) - 2; if (y - gy > 6) { const w = Math.min(2.2, hw * .6); for (const [ux, uz, vx, vz] of [[1, 1, 1, -1], [1, -1, -1, -1], [-1, -1, -1, 1], [-1, 1, 1, 1]]) quad([p[i * 3] + ux * w, y, p[i * 3 + 2] + uz * w, 0, 0], [p[i * 3] + ux * w, gy, p[i * 3 + 2] + uz * w, 0, 0], [p[i * 3] + vx * w, y, p[i * 3 + 2] + vz * w, 0, 0], [p[i * 3] + vx * w, gy, p[i * 3 + 2] + vz * w, 0, 0], 5); } } }
      }
    }
    const make = (P, I, mat, R) => { if (!I.length) return; const e = new T.BufferGeometry(); e.setAttribute('position', new T.Float32BufferAttribute(P, 3)); e.setIndex(I); if (R) e.setAttribute('aR', new T.Float32BufferAttribute(R, 4)); e.computeVertexNormals(); const nn = e.attributes.normal; for (let i = 0; i < nn.count; i++) if (nn.getY(i) < -.5 && (!R || R[i * 4 + 3] !== 5)) nn.setXYZ(i, -nn.getX(i), -nn.getY(i), -nn.getZ(i)); const m = new T.Mesh(e, mat); m.position.set(x0, 0, z0); m.receiveShadow = true; g.add(m); };
    make(P, I, M.road, R); make(WP, WI, M.water);
    for (const [k, b] of this.blocks) for (const l of b.lakes || []) if (Math.floor(l[1] / CH) === cx && Math.floor(l[2] / CH) === cz) { const c = []; for (let i = 1; i < l.length; i += 2) c.push(new T.Vector2(l[i], l[i + 1])); const f = T.ShapeUtils.triangulateShape(c, []); make(c.flatMap(v => [v.x - x0, l[0] + .6, v.y - z0]), f.flat(), M.water); }
    return g;
  }
  buildings(cx, cz) {
    const k = cx + ',' + cz, x0 = cx * CH, z0 = cz * CH, P = [], N = [], C = [], F = []; let any = false;
    const tri = (a, b, c, n, col, fs) => { const ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2], vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
      const flip = (uy * vz - uz * vy) * n[0] + (uz * vx - ux * vz) * n[1] + (ux * vy - uy * vx) * n[2] < 0, o = flip ? [a, c, b] : [a, b, c], f = flip ? [fs[0], fs[2], fs[1]] : fs;
      for (let i = 0; i < 3; i++) { P.push(o[i][0] - x0, o[i][1], o[i][2] - z0); N.push(...n); C.push(...col); F.push(...f[i]); } };
    const quad = (a, b, c, d, n, col, f) => { tri(a, b, c, n, col, [f[0], f[1], f[2]]); tri(a, c, d, n, col, [f[0], f[2], f[3]]); };
    const wall = (a, b, y0, y1, base, kind, col) => { const dx = b[0] - a[0], dz = b[1] - a[1], l = Math.hypot(dx, dz); if (l < .05) return; const H = y1 - base, u = Math.max(1, Math.round(l / 2.7)) * 2.7, s = kind < 1 ? u : l; quad([a[0], y0, a[1]], [b[0], y0, b[1]], [b[0], y1, b[1]], [a[0], y1, a[1]], [dz / l, 0, -dx / l], col, [[0, y0 - base, H, kind], [s, y0 - base, H, kind], [s, H, H, kind], [0, H, H, kind]]); };
    const box = (cx, cz, ux, uz, a, b, y0, y1, base, kind, col) => { const c = [[a, b], [-a, b], [-a, -b], [a, -b]].map(([p, q]) => [cx + ux * p - uz * q, cz + uz * p + ux * q]); let A = 0; c.forEach((p, i) => { const q = c[(i + 1) % 4]; A += p[0] * q[1] - q[0] * p[1]; }); if (A < 0) c.reverse(); c.forEach((p, i) => wall(p, c[(i + 1) % 4], y0, y1, base, kind, col)); return c; };
    const pal = [[.86, .80, .66], [.88, .84, .77], [.84, .70, .48], [.83, .77, .70], [.80, .62, .50], [.87, .83, .60], [.72, .75, .68], [.90, .88, .84]], roofs = [[.40, .20, .13], [.34, .19, .14], [.45, .25, .16], [.27, .22, .20], [.36, .27, .21]];
    for (const t of this.towns.values()) for (const b of t.by.get(k) || []) {
      any = true; const rnd = rng((b[5] * 13 | 0) ^ (b[6] * 7 | 0)), [kd, ga, h, y, ymin, mx, mz, ang, L, W] = b, pts = []; for (let i = 10; i < b.length; i += 2) pts.push([b[i] / 10, b[i + 1] / 10]);
      const kind = kd === 2 ? 5 : kd === 3 ? 3 : kd, j = .92 + rnd() * .12, col = (kd === 3 ? [.33, .22, .14] : kd === 1 ? [.70, .70, .68] : kd === 2 ? [.88, .85, .78] : pal[rnd() * pal.length | 0]).map(v => v * j), rc = roofs[rnd() * roofs.length | 0].map(v => v * j);
      const steep = kd === 2 ? .95 : .48, rh = ga === 1 ? Math.min(W / 2 * steep, h * .55) : ga === 2 ? Math.min(2.6, h * .25) : 0, ev = y + Math.max(2.2, h - rh), ux = Math.cos(ang), uz = Math.sin(ang);
      pts.forEach((p, i) => wall(p, pts[(i + 1) % pts.length], ymin - 1.5, ev, y, kind, col));
      if (ga === 1) {
        const o = kd === 3 ? .4 : .85, a = L / 2 + o, w = W / 2 + o, dy = rh / (W / 2) * o, at = (p, q, yy) => [mx + ux * p - uz * q, yy, mz + uz * p + ux * q], sl = Math.hypot(w, rh + dy);
        for (const s of [-1, 1]) { const n = new T.Vector3(-uz * s * (rh + dy), w, ux * s * (rh + dy)).normalize().toArray(); quad(at(-a, s * w, ev - dy), at(a, s * w, ev - dy), at(a, 0, ev + rh), at(-a, 0, ev + rh), n, rc, [[0, 0, 1, 4], [2 * a, 0, 1, 4], [2 * a, sl, 1, 4], [0, sl, 1, 4]]);
          tri(at(s * L / 2, -W / 2, ev), at(s * L / 2, W / 2, ev), at(s * L / 2, 0, ev + rh), [ux * s, 0, uz * s], kd ? col : [.36, .24, .15], [[0, 0, 1, 3], [W, 0, 1, 3], [W / 2, rh, 1, 3]]); }
      } else {
        const v = pts.map(p => new T.Vector2(p[0], p[1])), rcol = ga === 2 ? rc : [.42, .42, .41], hull = Math.abs(T.ShapeUtils.area(v)) / (L * W);
        if (ga === 2 && hull > .68) pts.forEach((p, i) => { const q = pts[(i + 1) % pts.length], dx = q[0] - p[0], dz = q[1] - p[1], l = Math.hypot(dx, dz) || 1, d = Math.abs((mx - p[0]) * dz - (mz - p[1]) * dx) / l; tri([p[0], ev, p[1]], [q[0], ev, q[1]], [mx, ev + rh, mz], new T.Vector3(dz / l * rh, d, -dx / l * rh).normalize().toArray(), rcol, [[0, 0, 1, 4], [l, 0, 1, 4], [l / 2, d, 1, 4]]); });
        else for (const f of T.ShapeUtils.triangulateShape(v, [])) tri(...f.map(i => [pts[i][0], ev, pts[i][1]]), [0, 1, 0], rcol, f.map(i => [pts[i][0], pts[i][1], 1, 5]));
      }
      if (kd === 2 && L > 9) { // bell tower with a pointed spire
        const s = clamp(W * .2, 1.4, 3.6), px = mx + ux * (L / 2 - s) - uz * (W / 2 + s * .6), pz = mz + uz * (L / 2 - s) + ux * (W / 2 + s * .6), top = y + h * 1.15 + s * 5, c = box(px, pz, ux, uz, s, s, ymin - 1.5, top, y, 5, col), sc = rnd() > .5 ? [.20, .33, .27] : [.42, .19, .13], tip = [px, top + s * 6, pz];
        c.forEach((p, i) => { const q = c[(i + 1) % 4], dx = q[0] - p[0], dz = q[1] - p[1], l = Math.hypot(dx, dz); tri([p[0], top, p[1]], [q[0], top, q[1]], tip, new T.Vector3(dz / l, .17, -dx / l).normalize().toArray(), sc, [[0, 0, 1, 4], [l, 0, 1, 4], [l / 2, s * 6, 1, 4]]); });
      }
    }
    if (!any) return null; const g = new T.BufferGeometry(); for (const [n, a, s] of [['position', P, 3], ['normal', N, 3], ['color', C, 3], ['aF', F, 4]]) g.setAttribute(n, new T.Float32BufferAttribute(a, s));
    const m = new T.Mesh(g, M.building); m.position.set(x0, 0, z0); m.castShadow = m.receiveShadow = true; return m;
  }
  makeFoliage() {
    const join = parts => { const P = [], C = []; for (const [g, c] of parts) { const e = g.index ? g.toNonIndexed() : g, a = e.attributes.position; for (let i = 0; i < a.count; i++) { P.push(a.getX(i), a.getY(i), a.getZ(i)); const s = .8 + .2 * Math.sin(i * 12.9); C.push(c[0] * s, c[1] * s, c[2] * s); } } const g = new T.BufferGeometry(); g.setAttribute('position', new T.Float32BufferAttribute(P, 3)); g.setAttribute('color', new T.Float32BufferAttribute(C, 3)); g.computeVertexNormals(); return g; };
    const cone = (r, h, y, n = 6) => new T.ConeGeometry(r, h, n, 1, true).translate(0, y, 0), trunk = [.20, .13, .08];
    this.geo = {
      fir: join([[new T.CylinderGeometry(.18, .28, 3, 4, 1, true).translate(0, 1.5, 0), trunk], [cone(2.7, 6, 4.6), [.07, .15, .08]], [cone(2, 5, 8), [.08, .18, .09]], [cone(1.2, 4, 11.2), [.10, .21, .10]]]),
      leaf: join([[new T.CylinderGeometry(.18, .26, 3.4, 5, 1, true).translate(0, 1.7, 0), trunk], [new T.IcosahedronGeometry(2.5, 1).scale(1, 1.15, 1).translate(0, 5.2, 0), [.17, .30, .09]]]),
      apple: join([[new T.CylinderGeometry(.06, .08, 1, 4, 1, true).translate(0, .5, 0), trunk], [new T.IcosahedronGeometry(1, 0).scale(.8, 1.4, 1.3).translate(0, 1.9, 0), [.15, .28, .08]]]),
      vine: join([[new T.BoxGeometry(.5, 1.3, 9.6).translate(0, 1.35, 0), [.22, .34, .09]], [new T.BoxGeometry(.1, 1.8, .1).translate(0, .9, 4.6), [.3, .22, .15]]]),
    };
  }
  instances(geo, list, x0, z0, shadow) { // list: x,y,z,scale,rotation
    const m = new T.InstancedMesh(geo, M.foliage, list.length), o = new T.Object3D(); list.forEach((v, i) => { o.position.set(v[0] - x0, v[1], v[2] - z0); o.scale.setScalar(v[3]); o.rotation.y = v[4]; o.updateMatrix(); m.setMatrixAt(i, o.matrix); });
    m.position.set(x0, 0, z0); m.castShadow = shadow; m.computeBoundingSphere(); return m;
  }
  blocked(x, z, L, m) { for (let q = 0; q < L.length; q += 2) { const r = L[q], p = r.p, i = L[q + 1] * 3, dx = p[i + 3] - p[i], dz = p[i + 5] - p[i + 2], t = clamp(((x - p[i]) * dx + (z - p[i + 2]) * dz) / (dx * dx + dz * dz || 1), 0, 1); if (Math.hypot(x - p[i] - dx * t, z - p[i + 2] - dz * t) < r.w / 2 + m) return true; } const w = this.walls.get(key(cell(x), cell(z))); if (w) for (const s of w) { const dx = s[2] - s[0], dz = s[3] - s[1], t = clamp(((x - s[0]) * dx + (z - s[1]) * dz) / (dx * dx + dz * dz || 1), 0, 1); if (Math.hypot(x - s[0] - dx * t, z - s[1] - dz * t) < m + 1.5) return true; } return false; }
  trees(c) {
    const g = new T.Group(), rnd = rng(c.x * 31 + c.z), st = this.q.tree, fir = [], leaf = [];
    for (let a = 0; a < CH; a += 50) for (let b = 0; b < CH; b += 50) { const L = this.near(cell(c.x + a + 1), cell(c.z + b + 1), 0);
      for (let i = 0; i < 50; i += st) for (let j = 0; j < 50; j += st) { const x = c.x + a + i + rnd() * st, z = c.z + b + j + rnd() * st, k = this.cover(x, z), r = rnd(), s = rnd(), t = rnd(); if (!(k === 1 || k === 2 && r < .12 || k === 3 && r < .012 || k === 5 && r < .05)) continue; if (this.blocked(x, z, L, 3)) continue; const y = this.surface(x, z, -1e9).y; if (y > 2250) continue; ((y > 750 ? s < .93 : s < .25) ? fir : leaf).push([x, y - .3, z, .75 + t * .75, s * 6.3]); } }
    for (const t of this.towns.values()) for (const p of t.trees.get(c.k) || []) leaf.push([p[0], this.surface(p[0], p[2], -1e9).y - .2, p[2], 1 + (p[0] * 7 % 5) / 8, p[0] % 6]);
    if (fir.length) g.add(this.instances(this.geo.fir, fir, c.x, c.z, true)); if (leaf.length) g.add(this.instances(this.geo.leaf, leaf, c.x, c.z, true)); return g;
  }
  crops(ix, iz) {
    const S = 125, x0 = ix * S, z0 = iz * S, vine = [], ap = [], g = new T.Group(), L = []; for (let a = 0; a < 3; a++) for (let b = 0; b < 3; b++) L.push(...this.near(cell(x0 + a * 50), cell(z0 + b * 50), 0));
    for (let i = 1; i < S; i += 2.6) for (let j = 5; j < S; j += 10) if (this.cover(x0 + i, z0 + j) === 11 && !this.blocked(x0 + i, z0 + j, L, 5.5)) vine.push([x0 + i, this.surface(x0 + i, z0 + j, -1e9).y, z0 + j, 1, 0]);
    for (let i = 1; i < S; i += 3.6) for (let j = 1; j < S; j += 2.4) if (this.cover(x0 + i, z0 + j) === 12 && !this.blocked(x0 + i, z0 + j, L, 2)) ap.push([x0 + i, this.surface(x0 + i, z0 + j, -1e9).y, z0 + j, .9 + (i * j % 7) / 25, 0]);
    if (vine.length) g.add(this.instances(this.geo.vine, vine, x0, z0, false)); if (ap.length) g.add(this.instances(this.geo.apple, ap, x0, z0, false)); return g;
  }
  drop(o) { if (!o) return; this.scene.remove(o); o.traverse(m => { if (m.isInstancedMesh) m.dispose(); else if (m.geometry) m.geometry.dispose(); }); }
  put(c, slot, o) { const old = c[slot]; if (o) this.scene.add(o); c[slot] = o || new T.Group(); this.drop(old); }
  // ---- streaming --------------------------------------------------------------
  plan(px, pz) {
    const Q = [], q = this.q, dist = (x, z, s) => Math.hypot(Math.max(x - px, 0, px - x - s), Math.max(z - pz, 0, pz - z - s)), R = q.view, i0 = Math.floor((px - R) / TILE), i1 = Math.floor((px + R) / TILE), j0 = Math.floor((pz - R) / TILE), j1 = Math.floor((pz + R) / TILE), want = new Set(), wantC = new Set();
    for (let i = i0; i <= i1; i++) for (let j = j0; j <= j1; j++) {
      const x = i * TILE, z = j * TILE, d = dist(x, z, TILE), k = i + ',' + j; if (d > R || !this.has.has(this.bkey(x + 1, z + 1))) continue; want.add(k);
      let t = this.tiles.get(k); if (!t) this.tiles.set(k, t = {}); const st = d < 11000 ? 100 : 250;
      if (t.st !== st && this.ready(x, z, x + TILE - 1, z + TILE - 1, false)) Q.push([d + 2500, () => { const m = this.grid(x, z, TILE, st).mesh; this.put(t, 'mesh', m); t.st = st; }]);
      const nearT = d < 2600; let all = nearT;
      if (nearT) for (let a = 0; a < 5; a++) for (let b = 0; b < 5; b++) {
        const cx = i * 5 + a, cz = j * 5 + b, ck = cx + ',' + cz, X = cx * CH, Z = cz * CH, e = dist(X, Z, CH); wantC.add(ck); let c = this.chunks.get(ck); if (!c) this.chunks.set(ck, c = { k: ck, x: X, z: Z, stale: {} });
        const fine = e < q.fine; if (!c.ground) all = false;
        if (!c.ground || c.isFine !== fine && (fine || e > q.fine + 400) || fine && c.stale.ground) if (this.ready(X - 60, Z - 60, X + CH + 60, Z + CH + 60, fine)) Q.push([e, () => { const r = this.grid(X, Z, CH, fine ? 10 : 50, fine); this.put(c, 'ground', r.mesh); c.fine = fine ? r.H : null; c.isFine = fine; c.stale.ground = 0; r.mesh.visible = !!c.shown; if (fine) c.stale.trees = 1; }]);
        if (e < q.roads && (!c.roads || c.stale.roads) && this.ready(X, Z, X + CH - 1, Z + CH - 1, true)) Q.push([e + 100, () => { this.put(c, 'roads', this.roadMesh(cx, cz)); c.stale.roads = 0; }]);
        if (!c.build || c.stale.build) Q.push([e + 50, () => { this.put(c, 'build', this.buildings(cx, cz)); c.stale.build = 0; }]);
        if (e < q.trees && c.fine && (!c.trees || c.stale.trees)) Q.push([e + 200, () => { this.put(c, 'trees', this.trees(c)); c.stale.trees = 0; }]); else if (c.trees && e > q.trees + 400) { this.drop(c.trees); c.trees = null; }
      }
      t.all = all; if (t.mesh) t.mesh.visible = !all; if (nearT) for (let a = 0; a < 5; a++) for (let b = 0; b < 5; b++) { const c = this.chunks.get((i * 5 + a) + ',' + (j * 5 + b)); c.shown = all; if (c.ground) c.ground.visible = all; }
    }
    const cr = q.crops; for (let i = Math.floor((px - cr) / 125); i <= Math.floor((px + cr) / 125); i++) for (let j = Math.floor((pz - cr) / 125); j <= Math.floor((pz + cr) / 125); j++) { const k = i + ',' + j; if (!this.veg.has(k) && this.chunks.get(Math.floor(i / 8) + ',' + Math.floor(j / 8))?.fine) Q.push([300, () => { const g = this.crops(i, j); this.scene.add(g); this.veg.set(k, g); }]); }
    for (const [k, g] of this.veg) { const [i, j] = k.split(',').map(Number); if (dist(i * 125, j * 125, 125) > cr + 200) { this.drop(g); this.veg.delete(k); } }
    for (const [k, t] of this.tiles) if (!want.has(k)) { this.drop(t.mesh); this.tiles.delete(k); }
    for (const [k, c] of this.chunks) if (!wantC.has(k)) { for (const s of ['ground', 'roads', 'build', 'trees']) this.drop(c[s]); this.chunks.delete(k); }
    for (const [k, b] of this.blocks) { const [i, j] = k.split(',').map(Number), B = this.r.block; if (b.h && dist(this.r.origin[0] + i * B, this.r.origin[1] + j * B, B) > R + B) { if (b.roads) { const S = new Set(b.roads); for (const [h, l] of this.hash) if (S.has(l[0]) || l.some(o => S.has(o))) { const n = []; for (let a = 0; a < l.length; a += 2) if (!S.has(l[a])) n.push(l[a], l[a + 1]); n.length ? this.hash.set(h, n) : this.hash.delete(h); } } this.blocks.delete(k); } }
    this.queue = Q.sort((a, b) => a[0] - b[0]);
  }
  work(ms) { const t = performance.now(); while (this.queue.length && performance.now() - t < ms) this.queue.shift()[1](); }
  settled(x, z) { const c = this.chunks.get(Math.floor(x / CH) + ',' + Math.floor(z / CH)); return !!(c?.fine && c.roads && c.build && c.shown); }
}
