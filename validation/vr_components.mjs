// Several particle components of a snapshot in a real page (issue #662),
// headless: a synthetic Gadget snapshot (backend/scripts/generate_demo_data.py:
// a halo of gas, dark matter, stars and two black holes) on a local backend.
// The desktop's side is played by this script: it opens the gas in a session
// and hands the page the link the desktop writes (#token&session&dataset&path
// &kind=points&layers=<LayerSet::toSession JSON>). The checks: every layer
// opened and sampled (the budget shared), each with its own colour table,
// drawn together; hiding a layer from the wrist menu takes its light away;
// reordering moves it; the black holes are drawn as markers sized by mass; a
// new table frees the components (their datasets closed on the backend).
//
//   node validation/vr_components.mjs --python backend/.venv/bin/python
//     [--port 8886] [--cdp-port 9486] [--gl swiftshader|metal] [--chrome PATH]
//
// Kept apart from vr_lifecycle.mjs's smoke (issue #568 is reworking that file).

import { spawn, spawnSync } from 'node:child_process';
import { mkdtempSync, openSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { randomBytes } from 'node:crypto';

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO = resolve(HERE, '..');
const args = Object.fromEntries(process.argv.slice(2).reduce((a, v, i, all) => {
  if (v.startsWith('--')) a.push([v.slice(2), all[i + 1] && !all[i + 1].startsWith('--') ? all[i + 1] : true]);
  return a;
}, []));
const PY = typeof args.python === 'string' ? resolve(args.python) : 'python3';
const PORT = Number(args.port || 8886);
const CDP = Number(args['cdp-port'] || 9486);
const GL = args.gl === 'metal' ? 'metal' : 'swiftshader';
const CHROME = (typeof args.chrome === 'string' && args.chrome) || process.env.CHROME || (process.platform === 'darwin'
  ? '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome' : 'google-chrome');
const BASE = `http://localhost:${PORT}`;
const TOKEN = randomBytes(18).toString('hex');
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const OUT = mkdtempSync(join(tmpdir(), 'vr-components-'));

const made = spawnSync(PY, ['-c', `
import importlib.util, sys
import numpy as np
spec = importlib.util.spec_from_file_location("gen", sys.argv[2])
G = importlib.util.module_from_spec(spec); spec.loader.exec_module(G)
parts = G.gadget_halo_particles(np.random.default_rng(3), n_gas=20000, n_dm=40000, n_star=5000, n_bh=3)
files = G.write_gadget(__import__("pathlib").Path(sys.argv[1]) / "snap_010", parts, fmt=2,
                       mass_table=[0.0, G.GADGET_DM_MASS, 0.0, 0.0, 0.0, 0.0])
print(files[0])
`, OUT, join(REPO, 'backend', 'scripts', 'generate_demo_data.py')], { encoding: 'utf8' });
if (made.status !== 0) { console.log(`FAIL could not write the snapshot: ${made.stderr}`); process.exit(1); }
const SNAP = made.stdout.trim().split('\n').pop();
const ref = (t) => `${SNAP}::gadget-type=${t}`;
// As src/app/ParticleLayers.h LayerSet::toSession writes it (the fallback looks).
const LAYER_SET = { version: 1, gamma: 1, layers: [
  { name: 'Gas', reference: ref(0), kind: 'particles', colormap: 'afmhot', scale: 'log', composite: 'emission', intensity: 1, opacity: 1, visible: true },
  { name: 'Dark matter', reference: ref(1), kind: 'particles', colormap: [[0, 0, 0, 0], [0.5, 0.18, 0.26, 0.5], [1, 0.82, 0.88, 1]],
    scale: 'log', composite: 'emission', intensity: 0.8, opacity: 1, visible: true },
  { name: 'Stars', reference: ref(4), kind: 'particles', colormap: [[0, 0, 0, 0], [0.5, 0.75, 0.6, 0.25], [1, 1, 0.98, 0.9]],
    scale: 'log', composite: 'emission', intensity: 1, opacity: 1, visible: true },
  { name: 'Black holes', reference: ref(5), kind: 'markers', visible: true },
] };

let failed = 0;
const check = (name, ok, detail = '') => { if (!ok) failed++; console.log(`${ok ? 'ok  ' : 'FAIL'} ${name}${detail ? ` — ${detail}` : ''}`); };

const backend = spawn(PY, ['-m', 'uvicorn', 'app.main:app', '--host', 'localhost', '--port', String(PORT), '--log-level', 'warning'],
  { cwd: join(REPO, 'backend'), env: { ...process.env, VISIVO_TOKEN: TOKEN, PYTHONUNBUFFERED: '1', VISIVO_EXPORTS_DIR: join(OUT, 'exports') },
    stdio: ['ignore', openSync(join(OUT, 'backend.log'), 'w'), openSync(join(OUT, 'backend.log'), 'a')] });
const gl = GL === 'metal' ? ['--use-angle=metal'] : ['--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--use-gl=angle'];
let chrome = null;
try {
  for (let i = 0; i < 600; i++) {
    try { if ((await fetch(`${BASE}/v1/ping`, { signal: AbortSignal.timeout(2000) })).ok) break; } catch { /* not yet */ }
    await sleep(100);
  }
  // The desktop: a session, the gas open in it.
  const H = { Authorization: `Bearer ${TOKEN}`, 'X-Visivo-Token': TOKEN, 'Content-Type': 'application/json' };
  const session = (await (await fetch(`${BASE}/v1/sessions/new`, { method: 'POST', headers: H, body: '{}' })).json()).session_id;
  const HS = { ...H, 'X-Visivo-Session': session };
  const opened = await (await fetch(`${BASE}/v1/catalogue/open`, { method: 'POST', headers: HS,
    body: JSON.stringify({ path: ref(0), format: 'gadget' }) })).json();
  check('the desktop opened the gas', !!opened.valid && !!opened.dataset_id, opened.error || '');

  chrome = spawn(CHROME, ['--headless=new', ...gl, `--remote-debugging-port=${CDP}`, `--user-data-dir=${mkdtempSync(join(tmpdir(), 'vr-comp-chrome-'))}`,
    '--window-size=1400,900', '--force-device-scale-factor=1', '--no-first-run', '--disable-background-timer-throttling',
    '--disable-renderer-backgrounding', ...(process.platform === 'linux' ? ['--no-sandbox'] : []), 'about:blank'], { stdio: 'ignore' });
  let ws = null;
  for (let i = 0; i < 300 && !ws; i++) {
    try { ws = ((await (await fetch(`http://127.0.0.1:${CDP}/json/list`)).json()).find((t) => t.type === 'page') || {}).webSocketDebuggerUrl; } catch { /* */ }
    if (!ws) await sleep(100);
  }
  const sock = new WebSocket(ws);
  await new Promise((r) => (sock.readyState === 1 ? r() : sock.addEventListener('open', r)));
  let id = 0;
  const waiting = new Map();
  const pageErrors = [];
  sock.addEventListener('message', (e) => {
    const m = JSON.parse(e.data);
    if (m.id && waiting.has(m.id)) { waiting.get(m.id)(m); waiting.delete(m.id); }
    if (m.method === 'Runtime.exceptionThrown') pageErrors.push(String(m.params.exceptionDetails.exception?.description || m.params.exceptionDetails.text).slice(0, 200));
  });
  const send = (method, params = {}) => new Promise((r) => { const i = ++id; waiting.set(i, r); sock.send(JSON.stringify({ id: i, method, params })); });
  const ev = async (expr) => {
    const m = await send('Runtime.evaluate', { expression: expr, awaitPromise: true, returnByValue: true });
    if (m.result && m.result.exceptionDetails) throw new Error(m.result.exceptionDetails.exception?.description || 'evaluate failed');
    return m.result ? m.result.result.value : undefined;
  };
  const waitFor = async (expr, ms = 30000) => {
    const t0 = Date.now();
    while (Date.now() - t0 < ms) { try { if (await ev(expr)) return true; } catch { /* not yet */ } await sleep(100); }
    return false;
  };
  await send('Page.enable');
  await send('Runtime.enable');
  const enc = encodeURIComponent;
  const link = `${BASE}/vr/?debug&refine=0#token=${TOKEN}&session=${enc(session)}&dataset=${enc(opened.dataset_id)}`
    + `&path=${enc(ref(0))}&kind=points&layers=${enc(JSON.stringify(LAYER_SET))}`;
  await send('Page.navigate', { url: link });
  check('page up', await waitFor(`!!window.__vrShell && window.__vrShell.life.state === 'ok'`));
  const C = 'window.__vrLayers.components';
  const L = 'window.__vrLayers.state';
  const loaded = await waitFor(`!!(${C} && ${C}.entries.length === 4 && ${C}.entries.every((e) => e.sample || e.error))`, 90000);
  const summary = await ev(`${C} ? ${C}.entries.map((e, i) => ${C}.set.layers[i].name + ':' + (e.sample ? e.sample.count : 'ERR ' + e.error)).join(', ') : 'none'`);
  check('the four components open and sampled', loaded && await ev(`${C}.entries.every((e) => !!e.sample)`), summary);
  check('the gas layer uses the desktop\'s dataset; the others the page opened',
    await ev(`${C}.entries[0].datasetId === ${JSON.stringify(opened.dataset_id)} && !${C}.entries[0].own && ${C}.entries.slice(1).every((e) => e.own)`));
  check('every row of the snapshot sampled within the budget (each table smaller than its share)',
    await ev(`${C}.entries[0].sample.count === 20000 && ${C}.entries[1].sample.count === 40000 && ${C}.entries[2].sample.count === 5000`), summary);
  check('the gas is coloured by its own map (afmhot: warm), the dark matter by its control points (blue)',
    await ev(`(() => { const g = ${C}.entries[0].solid, d = ${C}.entries[1].solid; return g[0] > g[2] && d[2] > d[0]; })()`),
    JSON.stringify(await ev(`${C}.entries.map((e) => e.solid && e.solid.map((v) => +v.toFixed(2)))`)));
  check('the black holes: markers sized and coloured by their mass',
    await ev(`(() => { const e = ${C}.entries[3]; return e.sample.count > 0 && !!e.sizeField && !!e.arr.size && e.sample.colourField === e.sizeField; })()`),
    String(await ev(`${C}.entries[3].sizeField`)));
  check('one float target shared by the layers (no target per layer)',
    await ev(`(() => { const es = ${C}.entries; const hosts = es.filter((e) => !e.cloud.host); return hosts.length === 1 && es.every((e) => !e.cloud.host || e.cloud.host === hosts[0].cloud); })()`));

  const act = (a) => ev(`window.__vrMenu.act(${JSON.stringify(a)})`);
  await act({ type: 'press', id: 'tab:display' });
  await act({ type: 'press', id: 'pt-style:splats' });
  if (await ev(`${L}.s.box`)) await act({ type: 'press', id: 'pt-box' });   // the particles alone in the picture
  await sleep(400);
  const all = await ev('window.__vrDrawnFraction()');
  check('the components are drawn together', all.fraction > 0.001 && !all.lost, `${(100 * all.fraction).toFixed(2)} %, ink ${all.ink.toFixed(2)}`);
  await act({ type: 'press', id: 'comp-page' });
  check('Components ▸ opens the Components page', (await ev('window.__vrMenu.ui.page')) === 'comp');
  await act({ type: 'press', id: 'comp-vis:1' });   // hide the dark matter
  await sleep(300);
  const noDm = await ev('window.__vrDrawnFraction()');
  check('hiding the dark matter from the wrist menu takes its light away', (await ev(`${C}.set.layers[1].visible`)) === false
    && noDm.ink < all.ink * 0.98, `ink ${all.ink.toFixed(2)} -> ${noDm.ink.toFixed(2)}`);
  await act({ type: 'press', id: 'comp-vis:1' });
  await sleep(300);
  const back = await ev('window.__vrDrawnFraction()');
  check('… and showing it again brings it back', Math.abs(back.ink - all.ink) < 0.05 * all.ink, `ink ${back.ink.toFixed(2)}`);
  await act({ type: 'press', id: 'comp-front:0' });
  check('Front ▸ moves the gas one place to the front, its sample with it',
    await ev(`${C}.set.layers[1].name === 'Gas' && ${C}.entries[1].datasetId === ${JSON.stringify(opened.dataset_id)}`));
  const hud = await ev('window.__vrLayers.hudLines().join(" | ")');
  check('the HUD lists the components', /components 4/.test(hud) && /Black holes/.test(hud), hud.slice(0, 160));

  // A new table frees the components: the datasets the page opened are closed.
  const ownIds = await ev(`${C}.entries.filter((e) => e.own).map((e) => e.datasetId)`);
  const gpuBefore = await ev('window.__vrLayers.gpuBytes()');
  await ev(`(() => { const $ = (id) => document.getElementById(id); $('path').value = ${JSON.stringify(ref(4))}; $('load').click(); })()`);
  check('another table: no components on show', await waitFor(`!${C} && !!(${L}.points && ${L}.points.sample)`, 60000));
  await sleep(800);
  const stillOpen = [];
  for (const d of ownIds) {
    const r = await fetch(`${BASE}/v1/points/info`, { method: 'POST', headers: HS, body: JSON.stringify({ dataset_id: d }) });
    if (r.ok) stillOpen.push(d);
  }
  const gpuAfter = await ev('window.__vrLayers.gpuBytes()');
  check('… their datasets are closed on the backend and their GPU memory freed', stillOpen.length === 0 && gpuAfter < gpuBefore,
    `${stillOpen.length} still open; GPU ${(gpuBefore / 1e6).toFixed(2)} -> ${(gpuAfter / 1e6).toFixed(2)} MB`);
  const desktop = await fetch(`${BASE}/v1/points/info`, { method: 'POST', headers: HS, body: JSON.stringify({ dataset_id: opened.dataset_id }) });
  check('… but never the desktop\'s', desktop.ok);
  check('no page error', !pageErrors.length, pageErrors.join(' / '));
  sock.close();
} catch (err) {
  check('run', false, err.message);
} finally {
  if (chrome) chrome.kill('SIGKILL');
  backend.kill('SIGTERM');
}
console.log(failed ? `${failed} checks failed (logs in ${OUT})` : 'all checks passed');
process.exit(failed ? 1 : 0);
