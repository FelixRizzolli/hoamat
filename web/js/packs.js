// Town packs: download, keep in this browser (IndexedDB), remove. Falls back to memory if storage is blocked.
const mem = new Map();
let db = null, manifest = [];
const req = r => new Promise((ok, no) => { r.onsuccess = () => ok(r.result); r.onerror = () => no(r.error); });
async function open() {
  try {
    const r = indexedDB.open('hoamat', 1);
    r.onupgradeneeded = () => r.result.createObjectStore('packs', { keyPath: 'id' });
    db = await Promise.race([req(r), new Promise((_, no) => setTimeout(() => no(Error('storage timeout')), 3000))]);
  } catch { db = null; }
}
const store = mode => db.transaction('packs', mode).objectStore('packs');
export const packs = {
  installed: new Map(),               // id -> version on this device
  persistent: () => !!db,
  info: id => manifest.find(p => p.id === id),
  async init() {
    manifest = await (await fetch('data/packs.json')).json();
    await open();
    if (db) try { for (const p of await req(store('readonly').getAll())) this.installed.set(p.id, p.version); } catch { db = null; }
  },
  outdated(id) { const p = this.info(id); return !!p && this.installed.has(id) && this.installed.get(id) < p.version; },
  async download(id, progress) {
    const p = this.info(id), res = await fetch(`data/${p.file}?v=${p.version}`);
    if (!res.ok) throw Error(`Server answered ${res.status}`);
    const parts = []; let got = 0;
    for (const rd = res.body.getReader(); ;) {
      const { done, value } = await rd.read(); if (done) break;
      parts.push(value); got += value.length; progress(Math.min(1, got / p.bytes));
    }
    const text = await new Blob(parts).text(), data = JSON.parse(text); // a cut-off file fails here and is never stored
    mem.set(id, data);
    if (db) try { await req(store('readwrite').put({ id, version: p.version, text })); } catch { /* storage full: stays for this visit */ }
    this.installed.set(id, p.version);
    return data;
  },
  async load(id) {
    if (mem.has(id)) return mem.get(id);
    const r = await req(store('readonly').get(id)), d = JSON.parse(r.text); mem.set(id, d); return d;
  },
  async remove(id) { mem.delete(id); this.installed.delete(id); if (db) await req(store('readwrite').delete(id)); },
};
