// The VR page's other data types (issue #190): point tables, velocity fields,
// and catalogue sources over a cube. Kept out of main.js, which calls a few
// hooks: the open by path or by pairing, the drawing of a frame (the layer's
// own scene when no cube is shown, the catalogue over a cube), the refinement
// of a point table, the HUD, the page's controls and, for the hand menu's
// Display tab (issue #257; a strip under the in-VR panel before #201, then
// the Layers page), what they show and their presses.

import * as M from './mat4.js';
import * as PT from './points.js';
import * as RF from './refine.js';
import * as FL from './flow.js';
import * as CT from './catalogue.js';
import * as SC from './sim-controls.js';
import * as CP from './components.js';
import { colormapTable } from './colormaps.js';
import { niceTicks } from './volume.js';
import { skyOf } from './pairing.js';
import { gpuKind } from './gpu-mem.js';

/** A reference to one field of a volume file (issue #317): a VBT volume's
 *  `<data>.bin::vbt-field=N`, a PLUTO output's `<data>::pluto-var=<name>`,
 *  with or without the byte order a VBT reference may carry after it. */
export const FIELD_REF = /::(vbt-field=\d+|pluto-var=[^:/]+)(::vbt-order=\w+)?$/i;

/** What a path opens as (`choice`: the page's selector, 'auto' by the name).
 *  A field reference is a volume (a cube to the page), whatever its file is called. */
export function kindOfPath(path, choice = 'auto') {
  if (choice && choice !== 'auto') return choice;
  if (FIELD_REF.test(String(path || ''))) return 'cube';
  // A snapshot's particle type or family (#662): a table of particles.
  if (CP.COMPONENT_REF.test(String(path || ''))) return 'points';
  // A table frozen in a byte order (`<x>.head::vbt-order=big`) is still a table.
  const p = String(path || '').toLowerCase().replace(/::vbt-order=\w+$/, '');
  if (p.endsWith('.bin.head') || p.endsWith('.head') || p.endsWith('.bin')) return 'points';
  if (/\.(csv|tsv|txt|xml|vot|votable|tbl|ipac|speck)$/.test(p)) return 'points';
  if (/(velocity|_vel|vfield|flow)[^/]*\.fits?(\.gz)?$/.test(p)) return 'flow';
  return 'cube';
}

/** The catalogue format of a file, by its name (/v1/catalogue/open). */
export function catalogueFormat(path) {
  const p = String(path || '').toLowerCase();
  if (/\.(xml|vot|votable)$/.test(p)) return 'votable';
  if (/\.(fits|fit|fits\.gz)$/.test(p)) return 'fits';
  if (/\.(tbl|ipac)$/.test(p)) return 'ipac';
  if (p.endsWith('.speck')) return 'speck';
  if (p.endsWith('.bin') || p.endsWith('.head')) return 'vbt';
  return 'csv';
}

/** The pairing's kind as the page's mode: the desktop writes cube, points or velocity. */
export function pairedMode(kind) {
  const k = String(kind || '').toLowerCase();
  if (k === 'points' || k === 'vbt' || k === 'catalogue' || k === 'table') return 'points';
  if (k === 'velocity' || k === 'flow') return 'flow';
  return 'cube';
}

/** Is the spatial crop `clip` ({min, max}, box fractions) less than the whole box? */
export function isCropped(clip) {
  return !!clip && [0, 1, 2].some((i) => clip.min[i] > 0 || clip.max[i] < 1);
}

/** The columns a point table can be coloured by: not its axes, nor the
 *  backend's own (@...). */
export function colourFields(points) {
  return points ? points.fields.filter((f) => !points.axes.includes(f) && !f.startsWith('@')) : [];
}

/** Streamline seeds after a press of Fewer (-1) or More (+1): about a factor
 *  of 1.4 (two presses double), within the backend's 10..5000. */
export function stepSeeds(seeds, dir) {
  const v = Math.round(seeds * (dir > 0 ? Math.SQRT2 : Math.SQRT1_2));
  return Math.max(10, Math.min(5000, v === seeds ? seeds + dir : v));
}

/** A value for the menu: four significant digits, exponent outside 1e-2..1e5. */
function fmt(v) {
  if (!Number.isFinite(v)) return 'n/a';
  const a = Math.abs(v);
  return a !== 0 && (a < 1e-2 || a >= 1e5) ? v.toExponential(2) : String(+v.toPrecision(4));
}

/** The margin splat frames are asked for with (#297): 6 % of the field of
 *  view on every side (about 3° on a Quest 3 eye), 12 % more pixels. */
export const REFINE_OVERSCAN = 0.06;

/** How long a refined splat frame stays shown whole over a still view
 *  before the rows may rise one step (#300): each step changes the look, so
 *  the frame on show is dropped and asked for again. */
export const STILL_GROW_MS = 5000;

/**
 * When the splat row governor may raise the rows and its ceiling (#297,
 * #300), from the refiner's state each display frame: `step(now, splats,
 * refineOn, motion, status, weight)` returns {grow, riseCeiling} (one
 * object, reused: no allocation per frame). Moving,
 * with points, or with no refined frame to come (refinement off, not
 * connected): both. Still and refining splats, cuts always apply but:
 * - the ceiling never rises: the count does not probe above where it last
 *   missed while a still view is being refined;
 * - no growth while a frame is on its way ('waiting') or fading in or out
 *   (weight < 1): a row step changes the look (lookKey, the refiner's
 *   version) and drops that frame;
 * - with a frame shown whole that does not cover the view (a particle close
 *   to the eye), growth only after STILL_GROW_MS of it: at most one step per
 *   frame shown (the step drops it, and the time starts again), so the rows
 *   recover from a cut without the refined frame flickering away four times a
 *   second, nor staying at the cut until the user moves.
 */
export class RowGrowthGate {
  constructor(growMs = STILL_GROW_MS) {
    this.growMs = growMs;
    this.fullSince = null;
    this.out = { grow: true, riseCeiling: true };
  }

  step(now, splats, refineOn, motion, status, weight) {
    const whole = status === 'refined' && weight >= 1;
    if (!whole) this.fullSince = null;
    else if (this.fullSince === null) this.fullSince = now;
    const o = this.out;
    if (!(splats && refineOn && motion === 'still') || (status !== 'waiting' && status !== 'refined')) {
      o.grow = true;
      o.riseCeiling = true;
    } else {
      o.grow = whole && now - this.fullSince >= this.growMs;
      o.riseCeiling = false;
    }
    return o;
  }
}

export function createLayers(ctx) {
  const { gl, R, state, $ } = ctx;
  let lut = gl.createTexture();
  const L = {
    mode: 'cube',
    points: null, flow: null, overlay: null, overlaySegs: null,
    s: {
      // The style: each table's default (PT.defaultStyle) until one is chosen.
      style: 'points', styleChosen: false, pointPx: 2, splatSize: 1, intensity: 35, c0: 0, c1: 1,
      colourField: null, colourLog: false, budget: 'quest', budgetRows: PT.BUDGETS.quest,
      stream: true, arrows: true, arrowScale: 1, seeds: 200, maxArrows: 50000, seed: 1,
      catShow: true, catLabels: true, catPins: true, govern: true,
      // The menu (#257): the box and its ticks shown, the velocity field's
      // colour range (fractions of its speed range), the page of column chips.
      box: true, flC0: 0, flC1: 1, fieldPage: 0,
      // Simulation controls (#259): splats sized by a column (a smoothing
      // length), and the box selection ({min, max} fractions over the sample's
      // bounds, as the crop) with what it shows: all, inside or outside.
      sizeOn: false, sizeField: null, selBox: null, selMode: 'all',
    },
    box: null, info: null, load: {}, error: '',
    // Snapshot steps (#259): the newest step's token, the series it moves to,
    // a press waiting for the series; size columns with no positive value.
    stepToken: 0, stepTarget: null, pendingStep: 0, badSize: new Set(),
    // carry: the crop and box (table units) a burst of steps takes from the
    // last snapshot on show, with that table (`from`) and the steps' own
    // tables dropped while on show (`left`): closed when the burst ends
    // (#305); cropEmpty / selEmpty: a crop or box (table
    // units) that lies wholly outside the snapshot on show.
    carry: null, cropEmpty: null, selEmpty: null,
  };
  let cloud = null, lines = null;
  // Several components of a snapshot (#662): the desktop's layer set, each
  // layer's dataset, sample, cloud and colour table (`entries`, in the set's
  // order), the cloud whose float target the others share (`host`), the
  // bounds around them all (`common`), the row governor of their splats.
  // `pending`: the set handed with the table being opened, drawn once it is.
  const C = { set: null, pending: null, entries: [], host: null, common: null, page: 0, gen: 0, b: null, gov: null };
  // The colour bar's description, kept while what it shows is the same (#259).
  const barCache = { of: null, c0: NaN, c1: NaN, bar: null };
  // Whether the refined frame on show covers each eye, its warp prepared once
  // per shown frame and eye (#300: no allocation per display frame).
  const coverCache = RF.createCoverCache();
  let scene = 0, linesRequest = 0, overlayRequest = 0;
  let linesAbort = null;
  function invalidateRequests() {
    scene++;
    linesRequest++;
    overlayRequest++;
    linesAbort?.abort();
    linesAbort = null;
    L.sampleAbort?.abort();
    L.sampleAbort = null;
  }
  // The catalogue's lines: a line set of the renderer's own kind (its line
  // program and vertex layout), so neither the box's nor the selection's.
  function makeCatLines() {
    const vao = gl.createVertexArray(), buf = gpuKind(gl, gl.createBuffer(), 'points');
    gl.bindVertexArray(vao);
    gl.bindBuffer(gl.ARRAY_BUFFER, buf);
    const lp = gl.getAttribLocation(R.line.p, 'aPos'), lc = gl.getAttribLocation(R.line.p, 'aColor');
    gl.enableVertexAttribArray(lp);
    gl.vertexAttribPointer(lp, 3, gl.FLOAT, false, 28, 0);
    gl.enableVertexAttribArray(lc);
    gl.vertexAttribPointer(lc, 4, gl.FLOAT, false, 28, 12);
    gl.bindVertexArray(null);
    return { vao, buf, count: 0 };
  }
  let catLines = makeCatLines();

  function setLut(name) {
    gl.bindTexture(gl.TEXTURE_2D, lut);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, 256, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, colormapTable(name));
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
  }
  setLut(ctx.colormap());

  // ── The page's controls ───────────────────────────────────────────────
  const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };
  const lab = (text, input, cls) => el('label', cls ? { className: cls } : {}, text, input);
  const sel = (id, opts, value) => {
    const s = el('select', { id });
    for (const [v, t] of opts) s.appendChild(el('option', { value: v, textContent: t }));
    if (value !== undefined) s.value = value;
    return s;
  };
  const kindSel = sel('ly-kind', [['auto', 'auto (by file name)'], ['cube', 'spectral cube'],
    ['points', 'point table (VBT, catalogue)'], ['flow', 'velocity field']], 'auto');
  const boxIn = el('input', { id: 'ly-box', type: 'number', min: 0, step: 'any', placeholder: 'grid units',
    title: 'A velocity field\'s box size in Mpc (as on the desktop); empty: grid units' });
  const dataRow = el('div', { className: 'row' }, lab('Data kind', kindSel), lab('Box (Mpc)', boxIn));
  $('load').before(dataRow);

  const sec = $('layers');
  const ptSec = el('div', { id: 'ly-points', hidden: true });
  const fieldSel = sel('pt-field', []);
  const budgetSel = sel('pt-budget', Object.entries(PT.BUDGETS).map(([k, v]) => [k, `${k}: ${(v / 1e6).toFixed(1)} M rows`]), 'quest');
  const styleSel = sel('pt-style', [['points', 'points'], ['splats', 'splats (additive)'],
    ['raytraced', 'ray-traced (splats; the still view ray-traced by the backend)']], 'points');
  const logBox = el('input', { id: 'pt-log', type: 'checkbox' });
  const sizeIn = el('input', { id: 'pt-size', type: 'range', min: 1, max: 12, step: 0.5, value: 2 });
  const c0In = el('input', { id: 'pt-c0', type: 'range', min: 0, max: 1000, value: 0 });
  const c1In = el('input', { id: 'pt-c1', type: 'range', min: 0, max: 1000, value: 1000 });
  const intIn = el('input', { id: 'pt-intensity', type: 'range', min: 1, max: 100, value: 35 });
  const ptReload = el('button', { id: 'pt-reload', textContent: 'Sample again' });
  const govBox = el('input', { id: 'pt-govern', type: 'checkbox', checked: true,
    title: 'Fewer of the sampled rows while a frame would be late (a prefix of a low-discrepancy order: spread over the whole sample)' });
  ptSec.append(
    el('strong', { textContent: 'Point table' }),
    el('div', { className: 'row' }, lab('Colour by', fieldSel), lab(' log', logBox, 'inline')),
    el('div', { className: 'row' }, lab('Rows drawn', budgetSel), lab('Style', styleSel)),
    lab('Size', sizeIn), lab('Colour from', c0In), lab('Colour to', c1In), lab('Splat intensity', intIn),
    el('div', { className: 'row' }, lab(' hold the frame rate', govBox, 'inline'), ptReload));
  const flSec = el('div', { id: 'ly-flow', hidden: true });
  const streamBox = el('input', { id: 'fl-stream', type: 'checkbox', checked: true });
  const arrowBox = el('input', { id: 'fl-arrows', type: 'checkbox', checked: true });
  const seedsIn = el('input', { id: 'fl-seeds', type: 'number', min: 10, max: 5000, value: 200 });
  const arrowsIn = el('input', { id: 'fl-maxarrows', type: 'number', min: 1000, max: 500000, step: 1000, value: 50000 });
  const scaleIn = el('input', { id: 'fl-scale', type: 'range', min: 0, max: 400, value: 100 });
  const flRetrace = el('button', { id: 'fl-retrace', textContent: 'Trace again' });
  flSec.append(
    el('strong', { textContent: 'Velocity field' }),
    el('div', { className: 'row' }, lab(' streamlines', streamBox, 'inline'), lab(' arrows', arrowBox, 'inline')),
    el('div', { className: 'row' }, lab('Seeds', seedsIn), lab('Arrows (max)', arrowsIn)),
    lab('Arrow scale', scaleIn), el('div', { className: 'row' }, flRetrace));
  const ctSec = el('div', { id: 'ly-catalogue' });
  const srcSel = sel('ct-source', [['catalogue', 'catalogue file on the backend'], ['vlkb_sources', 'VLKB compact sources'],
    ['vlkb_filaments', 'VLKB filaments'], ['crossmatch:simbad', 'cross-match: SIMBAD'], ['crossmatch:NVSS', 'cross-match: NVSS'],
    ['crossmatch:FIRST', 'cross-match: FIRST'], ['crossmatch:2MASS', 'cross-match: 2MASS']], 'catalogue');
  const catPath = el('input', { id: 'ct-path', type: 'text', spellcheck: false, placeholder: '/path/to/catalogue.csv (RA/Dec or GLON/GLAT)' });
  const bandSel = sel('ct-band', [['ft', 'band-merged'], ['70', '70 µm'], ['160', '160 µm'], ['250', '250 µm'],
    ['350', '350 µm'], ['500', '500 µm'], ['870', '870 µm'], ['1100', '1.1 mm'], ['24', '24 µm'], ['22', '22 µm'], ['21', '21 µm']], 'ft');
  const ctShow = el('input', { id: 'ct-show', type: 'checkbox', checked: true });
  const ctLabels = el('input', { id: 'ct-labels', type: 'checkbox', checked: true });
  const ctPins = el('input', { id: 'ct-pins', type: 'checkbox', checked: true });
  const ctLoad = el('button', { id: 'ct-load', textContent: 'Place on the cube' });
  const ctClear = el('button', { id: 'ct-clear', textContent: 'Clear' });
  const ctStatus = el('div', { id: 'ct-status', className: 'muted' });
  ctStatus.style.whiteSpace = 'pre-line';      // the summary, then a warning per line
  ctSec.append(
    el('strong', { textContent: 'Catalogue over the cube' }),
    lab('Sources', srcSel), lab('File', catPath), lab('VLKB band', bandSel),
    el('div', { className: 'row' }, lab(' show', ctShow, 'inline'), lab(' labels', ctLabels, 'inline'),
      lab(' through every channel (no velocity)', ctPins, 'inline')),
    el('div', { className: 'row' }, ctLoad, ctClear), ctStatus);
  const lyStatus = el('div', { id: 'ly-status', className: 'muted' });
  sec.append(ptSec, flSec, ctSec, lyStatus);

  function showSections() {
    ptSec.hidden = L.mode !== 'points';
    flSec.hidden = L.mode !== 'flow';
    ctSec.hidden = L.mode !== 'cube';
    for (const id of ['view', 'selection']) { const s = $(id); if (s) s.hidden = L.mode !== 'cube'; }
  }
  showSections();

  // ── Points ───────────────────────────────────────────────────────────
  async function fetchSample(b, load = {}) {
    // Several components on show (#662): each layer is sampled again instead.
    if (C.set) return sampleComponents(b);
    const p = L.points;
    const t0 = performance.now();
    // A new colour column leaves the scale to the backend (color_log null: a
    // positive column over more than three decades goes on a log scale), in
    // the same request; the answer says which.
    // The table a layer set comes with is only its placeholder (its layers
    // take the budget): a small sample of it (#662).
    const body = { dataset_id: p.datasetId, max_points: C.pending ? CP.MIN_LAYER_ROWS : L.s.budgetRows,
      color_field: L.s.colourField, color_log: L.s.autoLog ? null : L.s.colourLog,
      x: p.axes[0], y: p.axes[1], z: p.axes[2] };
    if (L.s.sizeOn && L.s.sizeField) body.size_field = L.s.sizeField;
    // A sky catalogue placed as the desktop window places it (issue #260).
    if (p.sky) body.sky = p.sky;
    // Through the page's Backend, as every request (api.js), so a prefix or
    // a change of address it learns applies here too.
    // A newer request (another budget, another column) cancels this one: the
    // backend's sample slots and the transfer go to the one that will be shown.
    if (L.sampleAbort) L.sampleAbort.abort();
    const ac = new AbortController();
    L.sampleAbort = ac;
    const t1 = performance.now();
    let resp, buf;
    try {
      ({ resp, buf } = await b._binary('/v1/points/sample_bin', JSON.stringify(body), 'application/json', ac.signal));
    } catch (err) {
      if (ac.signal.aborted) return;          // replaced: not an error
      throw err;
    }
    if (L.sampleAbort !== ac || L.mode !== 'points' || L.points !== p) return;
    L.sampleAbort = null;
    const tBody = performance.now();
    const info = PT.sampleInfo((k) => resp.headers.get(k));
    const arr = PT.sampleArrays(buf, info);
    // Each row's size (#259), after the colours.
    const size = SC.sizeInfo((k) => resp.headers.get(k));
    arr.size = size ? SC.sizeArray(buf, info.count, !!arr.colour) : null;
    load.check?.();
    load.commit?.();
    if (!cloud) cloud = new PT.PointCloud(gl, lut, { target: ctx.splatTarget || 'auto' });
    const up = cloud.upload(arr.positions, arr.colour, arr.size);
    p.size = arr.size ? size : null;
    // A size column with no positive value: uniform splats, and said (#259 review).
    const sizeNote = resp.headers.get('X-Visivo-Size-Note') || '';
    p.sizeNote = sizeNote;
    if (sizeNote && L.s.sizeField) L.badSize.add(L.s.sizeField);
    L.s.autoLog = false;
    L.s.colourLog = info.colourLog;
    logBox.checked = info.colourLog;
    p.sample = info;
    p.arr = arr; // Keep the packed sample so a lost WebGL context can be rebuilt.
    p.drawRows = info.count;
    p.governedAt = 0;
    // The row governor's own count (drawRows is it in half-octave steps), by
    // GPU time where there is a timer, else by the frame intervals (#295).
    p.govRows = info.count;
    p.govSplats = null;           // set on the first frame (the style's start)
    p.frameGov = new PT.FrameRowGovernor();
    p.growGate = new RowGrowthGate();
    L.box = PT.dataToModel(info.bounds);
    L.load = { requestMs: tBody - t1, uploadMs: up, mb: buf.byteLength / 1e6, totalMs: performance.now() - t0 };
    state.extent = L.box.extent;
    decorate(PT.axisTitles(p.axes));
    p.refinerSwitch = ctx.refiner.setDataset(p.datasetId);
  }

  /**
   * Opens a point table (`datasetId`: one the session holds, else `path`;
   * `sky`: a sky catalogue's placement, #260). A snapshot step (#259) passes
   * `keep` (what to carry over), `series` (the series moved on by one: no new
   * /series request) and `token` (the step's; a step overtaken by a newer one
   * installs nothing and closes what it opened). A dataset the page opened
   * itself is `own`: when a step replaces it, it is closed (DELETE), never one
   * the desktop opened.
   */
  async function openPoints(b, opts, load = {}) {
    // A table opened afresh (not a step) ends a burst under way (#305): what
    // it left, the table on show when it began too, is closed once the new
    // table is on show and the refiner has moved to it (or, if the open
    // fails, under the same rules against what is on show then).
    const burst = opts.token ? null : takeBurst();
    let out;
    try {
      out = await openPointsOnce(b, opts, load, burst);
    } finally {
      if (burst && !burst.done) closeBurst(burst, L.points, L.points && L.points.refinerSwitch, true);
    }
    return out;
  }
  async function openPointsOnce(b, { datasetId, path, sky = null, keep = null, series = null, token = 0, gen = 0 }, load, burst) {
    const own = !datasetId;
    // A table opened afresh (not a step) overtakes any step under way.
    if (!token) { L.stepToken++; L.stepTarget = null; L.pendingStep = 0; }
    // A step is stale once a newer step was pressed, any other load began
    // (state.loadGen: a cube, a field, another table) or the scene left the
    // point table (enter): it then installs nothing.
    const stale = () => token && (token !== L.stepToken || state.loadGen !== gen || L.mode !== 'points');
    // What a stale step opened is closed, unless it is on show (#305): then
    // its burst closes it when it ends (`left`). The burst is the step's own,
    // taken now: a table opened afresh may have taken it off L.carry since.
    const burstOf = token ? L.carry : null;
    const drop = () => {
      if (!own || !datasetId) return;
      if (L.points && L.points.datasetId === datasetId) { if (burstOf && !burstOf.done) burstOf.left.push(L.points); return; }
      closeDataset(b, datasetId);
    };
    if (!datasetId) {
      const fmt = catalogueFormat(path);
      if (fmt === 'vbt') {
        const head = path.endsWith('.head') ? path : `${path}.head`;
        const r = await b._json('POST', '/v1/vbt/open', { path: head });
        if (!r.valid) throw new Error(r.error || 'The table could not be opened.');
        datasetId = r.dataset_id;
      } else {
        const r = await b._json('POST', '/v1/catalogue/open', { path, format: fmt });
        if (!r.valid) throw new Error(r.error || 'The catalogue could not be opened.');
        datasetId = r.dataset_id;
      }
    }
    if (stale()) { drop(); return null; }
    load.check?.();
    // A sky catalogue's frame, distance mode and cosmology (issue #260): the
    // desktop's, else the backend's defaults; the answer says how it placed it
    // and how many sources it left out for want of a distance (#265).
    const infoBody = { dataset_id: datasetId };
    if (sky) infoBody.sky = sky;
    const info = await b._json('POST', '/v1/points/info', infoBody);
    if (stale()) { drop(); return null; }
    load.check?.();
    const prevShown = L.points;
    // The crop and the box in the table's units, taken from the last snapshot
    // fully on show when the burst of steps began (L.carry, simPress): an
    // intermediate step has no sample to take them from.
    const carry = token ? L.carry : null;
    L.points = { datasetId, path, own, axes: info.axes, defaultAxes: info.axes.slice(), fields: info.fields, rows: info.num_rows,
      units: info.units || {}, series, sky, skySettings: info.sky_settings || null };
    if (!L.s.styleChosen) {
      L.s.style = PT.defaultStyle(info.format, info.particles ?? info.format === 'vbt');
      styleSel.value = L.s.style;
      sizeIn.value = PT.isSplats(L.s.style) ? L.s.splatSize : L.s.pointPx;
    }
    fieldSel.innerHTML = '';
    fieldSel.appendChild(el('option', { value: '', textContent: '(none: one colour)' }));
    for (const f of info.fields) fieldSel.appendChild(el('option', { value: f, textContent: f }));
    const defaultColour = PT.defaultColourField(info.fields, info.axes);
    // The next snapshot of a series (#259) keeps the columns, the look, the
    // crop and the selection of the one before, where it has those columns.
    const kept = keep ? SC.carryOver(keep, info.fields, { axes: info.axes, colourField: defaultColour }) : null;
    if (kept) L.points.axes = kept.axes;
    if (!kept || kept.colourField !== keep.colourField) {
      L.s.colourField = kept ? kept.colourField : defaultColour;
      L.s.autoLog = true;
      L.s.colourLog = false;
    }
    L.s.sizeField = kept ? kept.sizeField : SC.smoothingField(info.fields);
    if (!L.s.sizeField) L.s.sizeOn = false;
    if (!keep) { L.s.selBox = null; L.s.selMode = 'all'; L.badSize = new Set(); L.selEmpty = null; L.cropEmpty = null; }
    logBox.checked = L.s.colourLog;
    fieldSel.value = L.s.colourField || '';
    const pts = L.points;
    enter('points', true);
    L.points = pts;
    await fetchSample(b, load);
    if (stale() || L.points !== pts) { drop(); return null; }
    // Placed again in the table's units: the same region of space, not the
    // same fraction of a box that changed (only on the same X/Y/Z columns).
    // A region wholly outside this snapshot stays as it is, in table units,
    // and is shown as such: nothing drawn (an empty crop, Show inside of an
    // empty box) with a note, never the whole table instead.
    if (carry && carry.axes && pts.sample && carry.axes.join() === pts.axes.join()) {
      const bounds = pts.sample.bounds;
      const clip = SC.toFrac(carry.clip, bounds);
      state.clip = clip || { min: [0, 0, 0], max: [1, 1, 1] };
      L.cropEmpty = clip ? null : carry.clip;
      if (carry.sel) {
        L.s.selBox = SC.toFrac(carry.sel, bounds);
        L.selEmpty = L.s.selBox ? null : carry.sel;
        L.s.selMode = carry.selMode;
      } else {
        L.s.selBox = null; L.selEmpty = null; L.s.selMode = 'all';
      }
    } else if (keep) {
      L.s.selBox = null; L.s.selMode = 'all'; L.selEmpty = null; L.cropEmpty = null;
    }
    // The table on show before, when the page opened it, is closed once the
    // refiner has left it. After a burst of steps (#305), that is the table
    // on show when the burst began, and the steps' own ones left on show.
    if (token) {
      L.stepTarget = null;
      closeBurst(takeBurst(), pts, pts.refinerSwitch, true);
    } else {
      if (burst) closeBurst(burst, pts, pts.refinerSwitch, true);
      if (prevShown && prevShown !== pts && prevShown.own && prevShown.datasetId !== datasetId
          && !(burst && SC.burstLeftovers(burst, null).includes(prevShown.datasetId))) {
        Promise.resolve(pts.refinerSwitch).catch(() => {}).then(() => closeDataset(b, prevShown.datasetId));
      }
    }
    // The snapshots beside it (#259): asked once (a step carries them on), not
    // waited for; a step pressed meanwhile waits for them.
    if (!series) {
      b._json('POST', '/v1/points/series', { dataset_id: datasetId })
        .then((sr) => {
          if (L.points !== pts || !sr || !sr.valid) return;
          pts.series = sr;
          const d = L.pendingStep;
          L.pendingStep = 0;
          if (d) simPress(d > 0 ? 'snap-next' : 'snap-prev', b);
        })
        .catch(() => { L.pendingStep = 0; });
    }
    return { kind: 'points', datasetId };
  }
  /** Closes a dataset the page opened (DELETE /v1/datasets/{id}): not an error when it is gone. */
  function closeDataset(b, id) {
    b._json('DELETE', `/v1/datasets/${encodeURIComponent(id)}`).catch(() => {});
  }
  /** A burst of snapshot steps ends (#305): what it left behind is closed
   *  (SC.burstLeftovers) after `after` and after the refiner's newest switch
   *  (its datasetId changes at once, its old session closes when the switch
   *  settles), never the table on show then nor the one the refiner is on.
   *  `withFrom` false: the table on show when it began is kept (a cube or a
   *  field took over). */
  function endBurst(shown, after = null, withFrom = true) { closeBurst(takeBurst(), shown, after, withFrom); }
  /** The burst under way, taken off the layers (no step goes on with it). */
  function takeBurst() { const c = L.carry; L.carry = null; return c; }
  function closeBurst(c, shown, after = null, withFrom = true) {
    if (!c || c.done) return;
    c.done = true;
    if (!c.b) return;
    const ids = SC.burstLeftovers(c, shown, withFrom);
    if (!ids.length) return;
    Promise.resolve(after).catch(() => {}).then(() => SC.settled(() => (ctx.refiner ? ctx.refiner.lastSwitch : null))).then(() => {
      const refining = ctx.refiner ? ctx.refiner.datasetId : null;
      for (const id of ids) {
        if (id === refining || (L.points && L.points.datasetId === id)) continue;
        closeDataset(c.b, id);
      }
    });
  }

  // ── Several components (#662) ────────────────────────────────────────
  function makeLut(table) {
    const t = gl.createTexture();
    gl.bindTexture(gl.TEXTURE_2D, t);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, 256, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, table);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
    return t;
  }
  /** The layers' colour tables: the backend's (the same tables its composed
   *  picture uses, any colour map name it knows), else the page's own. */
  async function colourTables(b, layers) {
    try {
      const r = await b._json('POST', '/v1/particle_layers/colour_tables', { colormaps: layers.map((l) => l.colormap) });
      const t = (r && Array.isArray(r.tables) ? r.tables : []).map(CP.tableFromRows);
      if (t.length === layers.length && t.every(Boolean)) return t;
    } catch { /* an older backend: the page's tables */ }
    return layers.map((l) => (Array.isArray(l.colormap) ? CP.tableFromPoints(l.colormap)
      : colormapTable(String(l.colormap).toLowerCase())));
  }
  function newGov() {
    return { govSplats: null, govRows: 0, drawRows: 0, frameGov: new PT.FrameRowGovernor(), growGate: new RowGrowthGate(),
      governedAt: 0, govHz: 0, wasCovered: false };
  }
  /** Frees the components on show: their clouds, colour tables and the
   *  datasets the page opened for them (never one the desktop opened). */
  function tearComponents() {
    C.gen++;
    for (const e of C.entries) {
      if (e.cloud && e.cloud !== C.host) e.cloud.dispose();
      if (e.lut) gl.deleteTexture(e.lut);
      if (e.own && e.datasetId && C.b) closeDataset(C.b, e.datasetId);
      e.cloud = null; e.lut = null; e.arr = null;
    }
    if (C.host) C.host.dispose();
    C.host = null; C.entries = []; C.set = null; C.common = null; C.gov = null; C.page = 0;
  }
  /** One layer's sample (its share of the budget, `rows`), uploaded to its
   *  cloud. By entry and layer, never by index: the menu may reorder them
   *  while a sample is on its way. Only the newest request of an entry is
   *  installed (an older budget's answer arriving late is dropped). */
  async function sampleLayer(b, e, l, gen) {
    const token = (e.req = (e.req || 0) + 1);
    // The share of the budget as it is now (not when the open began).
    const rows = CP.layerShare(L.s.budgetRows, C.set.layers, l);
    const req = CP.sampleRequest(l, e.fields);
    const body = { dataset_id: e.datasetId, max_points: rows, color_field: req.colorField, color_log: req.colorLog,
      x: e.axes[0], y: e.axes[1], z: e.axes[2] };
    if (req.sizeField) body.size_field = req.sizeField;
    const { resp, buf } = await b._binary('/v1/points/sample_bin', JSON.stringify(body), 'application/json');
    if (C.gen !== gen || e.req !== token) return;
    const info = PT.sampleInfo((k) => resp.headers.get(k));
    const arr = PT.sampleArrays(buf, info);
    const size = SC.sizeInfo((k) => resp.headers.get(k));
    arr.size = size ? SC.sizeArray(buf, info.count, !!arr.colour) : null;
    if (!e.lut) e.lut = makeLut(e.table);
    if (!e.cloud) {
      e.cloud = new PT.PointCloud(gl, e.lut, { target: ctx.splatTarget || 'auto', shareTarget: C.host });
      if (!C.host) C.host = e.cloud;
    }
    e.cloud.upload(arr.positions, arr.colour, arr.size);
    e.arr = arr; e.sample = info; e.sizeField = size ? size.field : null; e.error = '';
    e.solid = l.kind === 'markers' && l.marker.colour ? l.marker.colour : CP.tableColour(e.table);
  }
  /** Every layer sampled again (a new budget, Again on the menu). */
  async function sampleComponents(b) {
    if (!C.set) return;
    const gen = C.gen;
    const layers = C.set.layers;
    await Promise.all(C.entries.map((e, i) => (e.datasetId
      ? sampleLayer(b, e, layers[i], gen).catch((err) => { if (C.gen === gen) e.error = String(err.message || err).slice(0, 80); })
      : null)));
    if (C.gen === gen) placeComponents();
  }
  /** The common box around every layer's sample: the model space, the crop's
   *  and the box selection's fractions and the box's ticks follow it. */
  function placeComponents() {
    const union = CP.unionBounds(C.entries.map((e) => (e.sample ? e.sample.bounds : null)));
    if (!union || !L.points || !L.points.sample) return;
    C.common = union;
    C.gov = newGov();     // new samples: the governor starts again from what the headset holds
    L.points.sample = { ...L.points.sample, bounds: union };
    L.box = PT.dataToModel(union);
    state.extent = L.box.extent;
    decorate(PT.axisTitles(L.points.axes));
    ctx.rebuild?.();
  }
  /**
   * Opens the components of `set` beside the table on show (the desktop's,
   * `openedPath`): the layer of that table takes its dataset, the others are
   * opened by their references (closed again when they go); each is sampled
   * with its share of the budget.
   */
  async function openComponents(b, set, openedPath, load = {}) {
    tearComponents();
    const gen = C.gen, primary = L.points;
    C.b = b; C.set = set; C.gov = newGov(); C.page = 0;
    C.entries = set.layers.map(() => ({ datasetId: null, own: false, fields: [], axes: [], sample: null, cloud: null,
      lut: null, table: null, arr: null, error: '', drawn: null, solid: null, sizeField: null }));
    const stale = () => C.gen !== gen || L.mode !== 'points' || L.points !== primary;
    const tables = await colourTables(b, set.layers);
    if (stale()) return;
    load.check?.();
    await Promise.all(set.layers.map(async (l, i) => {
      const e = C.entries[i];
      e.table = tables[i];
      try {
        if (l.reference === openedPath || l.reference === primary.path) {
          e.datasetId = primary.datasetId; e.fields = primary.fields; e.axes = primary.defaultAxes || primary.axes;
        } else {
          const r = await b._json('POST', '/v1/catalogue/open', { path: l.reference, format: catalogueFormat(l.reference) });
          if (!r.valid) throw new Error(r.error || 'could not be opened');
          if (stale()) { closeDataset(b, r.dataset_id); return; }
          e.datasetId = r.dataset_id; e.own = true;
          const info = await b._json('POST', '/v1/points/info', { dataset_id: e.datasetId });
          if (stale()) return;
          e.fields = info.fields; e.axes = info.axes;
        }
        await sampleLayer(b, e, l, gen);
      } catch (err) {
        if (!stale()) e.error = String(err.message || err).slice(0, 80);
      }
    }));
    if (stale()) return;
    placeComponents();
    // The backend's refined frames draw one table: the headset draws the
    // layers alone (their reduced copies, governed for the frame rate).
    ctx.refiner.setDataset(null).then(() => {
      if (C.set === set) ctx.refiner.unavailable = 'several components are drawn by the headset alone';
    });
  }
  /** The row governor of `g` for this display frame (the table's or the
   *  components'): `count` the rows it may draw, `covered` a refined frame
   *  over the splats. */
  function govern(g, count, splats, covered, eye, now) {
    if (g.govSplats !== splats) {
      // Splats on a headset start at what it holds at 72 Hz (#295),
      // points (and splats elsewhere) at the whole sample.
      g.govSplats = splats;
      g.govRows = splats && ctx.headset ? Math.min(count, PT.HEADSET_SPLAT_ROWS) : count;
      g.frameGov.reset();
      g.drawRows = PT.quantizeRows(g.govRows, count);
    }
    if (eye !== 0) return;
    if (g.wasCovered && !covered) g.frameGov.interrupted(now);   // the time under it was not earned
    g.wasCovered = covered;
    // Every display frame, so the time a refined frame is shown whole counts.
    const gate = g.growGate.step(now, splats, ctx.refineOn(), ctx.refiner.motion.state,
      ctx.refiner.status, ctx.refiner.weight);
    if (L.s.govern && !covered && now - (g.governedAt || 0) > 250) {
      // The rows drawn follow the frame time (four times a second): GPU
      // time where there is a timer, else the frame intervals in a VR
      // session whose display rate has settled (PT.rowGovernorKind).
      g.governedAt = now;
      const hz = ctx.targetHz();
      if (hz !== g.govHz) { g.govHz = hz; g.frameGov.reset(); }   // a new display rate: start over
      const kind = PT.rowGovernorKind({ gpuMs: R.gpuMs, inXR: !!(ctx.inXR && ctx.inXR()),
        rateSettled: !!(ctx.rateSettled && ctx.rateSettled()) });
      let next = g.govRows;
      if (kind === 'gpu') next = PT.governRows(g.govRows, count, R.gpuMs, hz);
      else if (kind === 'frames') {
        next = g.frameGov.update(g.govRows, count, PT.recentFrames(ctx.frames ? ctx.frames() : [], hz), hz, now,
          gate);   // {riseCeiling}
      }
      // Still under refined frames: cuts at once, growth by RowGrowthGate
      // (a step drops the frame on show, #300).
      g.govRows = gate.grow ? next : Math.min(next, g.govRows);
      g.drawRows = PT.quantizeRows(g.govRows, count, g.drawRows);
    }
  }
  /** The components for one eye: the visible particle layers' light in one
   *  float target (or as points), then the markers over it. */
  function drawComponents(view, model, eye, viewportH) {
    const ready = C.entries.map((e) => !!(e.cloud && e.cloud.count && e.sample));
    const shown = C.set.layers.map((l, i) => l.visible && ready[i]);
    const counts = C.entries.map((e) => (e.sample ? e.sample.count : 0));
    const kinds = C.set.layers.map((l) => l.kind);
    const total = CP.visibleRows(counts, shown, kinds);
    const splats = PT.isSplats(L.s.style);
    // Nothing drawable yet (the samples on their way, every layer hidden):
    // the governor waits, and starts afresh when there are rows again.
    // (The markers are drawn whatever: they are not the governor's.)
    if (!total) C.gov.govSplats = null;
    else govern(C.gov, total, splats, false, eye, performance.now());
    const drawnTotal = L.s.govern ? Math.min(C.gov.drawRows, total) : total;
    const shares = CP.drawShares(drawnTotal, counts, shown, kinds);
    const plan = CP.drawPlan(C.set.layers, ready);
    const nothing = drawsNothing();
    const cropped = isCropped(state.clip);
    const sel = L.s.selBox && L.s.selMode !== 'all' ? L.s.selBox : null;
    for (const { i, phase } of plan.particles) {
      const e = C.entries[i], l = C.set.layers[i], sm = e.sample;
      e.drawn = shares[i];
      const st = PT.splatStyle(sm.bounds, sm.placedRows, Math.max(1, shares[i]), L.s.splatSize, L.s.intensity,
        e.cloud.splatRule, sm.occupied);
      const [c0, c1] = sm.colourField ? CP.quantityCodes(l, sm.colourRange, sm.colourLog) : [0, 1];
      e.cloud.draw(view, model, { box: CP.layerBox(L.box, sm.bounds), style: L.s.style, pointPx: L.s.pointPx,
        radius: st.sampleRadius, opacity: st.opacity * l.intensity, c0, c1, viewportH, count: nothing ? 0 : shares[i],
        clip: cropped ? CP.boxFor(state.clip, C.common, sm.bounds) : null, solid: e.solid, phase: splats ? phase : 'only',
        sel: sel ? { box: CP.boxFor(sel, C.common, sm.bounds), mode: L.s.selMode } : null });
    }
    for (const i of plan.markers) {
      const e = C.entries[i], l = C.set.layers[i], sm = e.sample;
      e.drawn = sm.count;
      const px = CP.markerPx(l.marker, viewportH);
      e.cloud.draw(view, model, { box: CP.layerBox(L.box, sm.bounds), style: 'points', pointPx: px.maxPx,
        radius: 0, opacity: 1, c0: 0, c1: 1, viewportH, count: nothing ? 0 : sm.count,
        clip: cropped ? CP.boxFor(state.clip, C.common, sm.bounds) : null, solid: e.solid,
        marker: { minPx: px.minPx, maxPx: px.maxPx, ring: l.marker.style === 'ring' },
        sel: sel ? { box: CP.boxFor(sel, C.common, sm.bounds), mode: L.s.selMode } : null });
    }
  }

  // ── Flow ─────────────────────────────────────────────────────────────
  async function fetchLines(b, load = {}) {
    const f = L.flow;
    if (!f) return;
    const generation = scene, request = ++linesRequest;
    const stale = () => scene !== generation || linesRequest !== request || L.flow !== f || L.mode !== 'flow';
    linesAbort?.abort();
    const ac = new AbortController();
    linesAbort = ac;
    const t0 = performance.now();
    // The desktop's box when the link gave one (0: grid units); else the
    // box the field was opened with (box_mpc omitted).
    const body = { dataset_id: f.datasetId, n_seeds: L.s.seeds, max_arrows: L.s.maxArrows, seed: L.s.seed };
    if (f.boxMpc !== null && f.boxMpc !== undefined) body.box_mpc = f.boxMpc;
    const t1 = performance.now();
    let result;
    try {
      result = await b._binary('/v1/velocity/lines_bin', JSON.stringify(body), 'application/json', ac.signal);
    } catch (err) {
      if (stale() || ac.signal.aborted) return;
      throw err;
    } finally {
      if (linesAbort === ac) linesAbort = null;
    }
    if (stale()) return;
    const { resp, buf } = result;
    const tBody = performance.now();
    const info = FL.linesInfo((k) => resp.headers.get(k), { boxMpc: f.boxMpc });
    const arr = FL.linesArrays(buf, info);
    load.check?.();
    load.commit?.();
    if (!lines) lines = new FL.FlowLines(gl, lut);
    const t2 = performance.now();
    lines.setStreamlines(arr.points, arr.speed, arr.offsets);
    f.arr = arr;
    f.info = info;
    setArrowScale();
    L.box = PT.dataToModel(info.bounds);
    L.load = { requestMs: tBody - t1, uploadMs: performance.now() - t2, mb: buf.byteLength / 1e6, totalMs: performance.now() - t0 };
    state.extent = L.box.extent;
    const unitAxis = info.frame && /supergal/i.test(info.frame) ? ['SGX', 'SGY', 'SGZ'] : ['X', 'Y', 'Z'];
    // The box the backend traced with (X-Visivo-Box-Mpc), not the one asked.
    decorate(unitAxis.map((a) => `${a}${info.boxMpc > 0 ? ' (Mpc)' : ' (grid units)'}`));
  }

  /** The flow layer's GPU objects freed (the field left, another scene, the cube closed). */
  function disposeLines() {
    if (lines) lines.dispose();
    lines = null;
  }

  function setArrowScale() {
    const f = L.flow;
    if (!f || !f.arr || !lines) return;
    // The desktop's glyph scale: user x 3 x cell / full-resolution speed max.
    const scale = (L.s.arrowScale * 3 * f.info.cell) / Math.max(1e-12, f.info.speedMax);
    lines.setArrows(f.arr.arrowPos, f.arr.arrowVec, scale);
  }

  async function openFlow(b, { datasetId, path, boxMpc }, load = {}) {
    // The box: a number (0: grid units) from the link or the page; '' or
    // missing: the one the dataset was opened with.
    const given = boxMpc === '' || boxMpc === null || boxMpc === undefined || !Number.isFinite(Number(boxMpc))
      ? null : Math.max(0, Number(boxMpc));
    if (!datasetId) {
      const r = await b._json('POST', '/v1/velocity/open', { path, box_mpc: given > 0 ? given : null });
      if (!r.valid) throw new Error(r.error || 'The velocity field could not be opened.');
      datasetId = r.dataset_id;
    }
    load.check?.();
    L.flow = { datasetId, path, boxMpc: given };
    enter('flow');
    await fetchLines(b, load);
    return { kind: 'flow', datasetId };
  }

  // ── Modes ────────────────────────────────────────────────────────────
  function enter(mode, forStep = false) {
    invalidateRequests();
    // Another scene or another table: the components on show are freed.
    tearComponents();
    // Another scene (a cube, a field) or another table: no snapshot step goes on.
    if (mode !== 'points' || !forStep) { L.stepToken++; L.stepTarget = null; L.pendingStep = 0; endBurst(null, null, false); }
    L.mode = mode;
    if (mode !== 'cube') {
      ctx.onNonCube?.();
      state.cube = null;
      state.info = null;
      state.open = null;
      state.clip = { min: [0, 0, 0], max: [1, 1, 1] };
      L.overlay = null;
      L.overlaySegs = null;
      R.setLines([], catLines);
    }
    if (mode !== 'points') L.points = null;
    if (mode !== 'flow') { L.flow = null; disposeLines(); }
    if (mode === 'flow') {
      ctx.refiner.setDataset(null).then(() => {
        if (L.mode === 'flow') ctx.refiner.unavailable = 'a velocity field is drawn by the headset alone (the backend traces its lines)';
      });
    }
    showSections();
  }

  function decorate(axes) {
    const { segs, labels } = PT.boxDecorations(L.box, axes, niceTicks);
    R.setLines(segs);
    R.setLabels(labels);
  }

  // ── Catalogue over a cube ────────────────────────────────────────────
  async function loadOverlay(b) {
    if (!state.open) throw new Error('Open a cube from the backend first.');
    const dataset = state.open.dataset_id, cube = state.cube;
    const generation = scene, request = ++overlayRequest;
    const stale = () => scene !== generation || overlayRequest !== request
      || state.open?.dataset_id !== dataset || state.cube !== cube || L.mode !== 'cube';
    try {
      const [src, cat] = srcSel.value.split(':');
      const choice = { source: src, bands: [bandSel.value], catalogue: cat };
      if (src === 'catalogue') {
        const path = catPath.value.trim();
        if (!path) throw new Error('Give the path of a catalogue on the backend.');
        const r = await b._json('POST', '/v1/catalogue/open', { path, format: catalogueFormat(path) });
        if (stale()) return;
        if (!r.valid) throw new Error(r.error || 'The catalogue could not be opened.');
        choice.catalogueId = r.dataset_id;
      }
      ctStatus.textContent = 'Placing the sources…';
      const t0 = performance.now();
      const ov = await b._json('POST', '/v1/cube/catalogue_pixels', CT.overlayRequest(dataset, choice));
      if (stale()) return;
      ov.ms = performance.now() - t0;
      // What the source list needs to report its classification (issue #279).
      ov.catalogueId = choice.catalogueId || '';
      ov.cataloguePath = src === 'catalogue' ? catPath.value.trim() : '';
      L.overlay = ov;
      rebuildOverlay();
      // A catalogue file over the cube is reported to the desktop (issue #237).
      if (src === 'catalogue' && ctx.onLayer) {
        try {
          ctx.onLayer({ product: 'catalogue', path: catPath.value.trim(), dataset_id: choice.catalogueId,
            request: CT.overlayRequest(dataset, choice), label: CT.overlaySummary(ov) });
        } catch { /* the report never stops the overlay */ }
      }
      // Every warning the backend gave (a reading changed, sources outside the
      // channels, a frame not converted) is shown, here and on the menu's Layers page in VR.
      const warn = (ov.warnings || []).map((w) => `⚠ ${w}`).join('\n');
      ctStatus.textContent = `${CT.overlaySummary(ov)} (${ov.ms.toFixed(0)} ms)${warn ? `\n${warn}` : ''}`;
      return ov;
    } catch (err) {
      if (!stale()) throw err;
    }
  }

  /** The overlay's sources the desktop hid (#974), computed once per overlay and filter. */
  let hiddenCache = { overlay: null, filter: null, hidden: null };
  function hiddenOverlaySources() {
    if (!L.overlay || !L.sourceFilter || !CT.filterFitsCube(L.sourceFilter, state.open, state.openPath)) return null;
    if (hiddenCache.overlay !== L.overlay || hiddenCache.filter !== L.sourceFilter) {
      hiddenCache = { overlay: L.overlay, filter: L.sourceFilter, hidden: CT.hiddenSources(L.overlay, L.sourceFilter) };
    }
    return hiddenCache.hidden;
  }

  /** The overlay in the cube's current box (clipping box, depth): its lines
   *  uploaded; its labels go with the cube's (main.js rebuildDecorations). */
  function placeOverlay() {
    // The source list (issue #279): the flags' colours, the markers and
    // labels nearest the current source, the current source's bracket and
    // the sources found by eye.
    const deco = ctx.sourceDecor && state.info ? ctx.sourceDecor() : null;
    // The sources the desktop hid (#974): out of the layer, with the source list's own thinning.
    const drawn = CT.drawnExcept(hiddenOverlaySources(), deco ? deco.opts.drawn : null);
    L.overlaySegs = L.overlay && state.info
      ? CT.overlaySegments(L.overlay, state.info.full_shape, state.extent, state.clip,
        { labels: L.s.catLabels, pins: L.s.catPins, ...(deco ? deco.opts : {}), ...(drawn ? { drawn } : {}) })
      : null;
    L.listSegs = deco ? deco.segs : [];
    R.setLines([...(L.overlaySegs ? L.overlaySegs.segs : []), ...L.listSegs], catLines);
  }
  function rebuildOverlay() { ctx.rebuild(); }

  // ── Wiring ───────────────────────────────────────────────────────────
  const fail = (err) => { L.error = String(err.message || err); lyStatus.textContent = L.error; };
  const withBackend = (fn) => () => { try { Promise.resolve(fn(ctx.ensureBackend())).catch(fail); } catch (e) { fail(e); } };
  fieldSel.addEventListener('change', withBackend((b) => { L.s.colourField = fieldSel.value || null; L.s.autoLog = true; L.s.colourLog = false; logBox.checked = false; return L.points && fetchSample(b); }));
  logBox.addEventListener('change', withBackend((b) => { L.s.colourLog = logBox.checked; return L.points && fetchSample(b); }));
  budgetSel.addEventListener('change', withBackend((b) => { L.s.budget = budgetSel.value; L.s.budgetRows = PT.BUDGETS[budgetSel.value]; return L.points && fetchSample(b); }));
  ptReload.addEventListener('click', withBackend((b) => L.points && fetchSample(b)));
  styleSel.addEventListener('change', () => { L.s.style = styleSel.value; L.s.styleChosen = true; sizeIn.value = PT.isSplats(L.s.style) ? L.s.splatSize : L.s.pointPx; });
  sizeIn.addEventListener('input', () => { if (PT.isSplats(L.s.style)) L.s.splatSize = Number(sizeIn.value); else L.s.pointPx = Number(sizeIn.value); });
  c0In.addEventListener('input', () => { L.s.c0 = Math.min(Number(c0In.value) / 1000, L.s.c1 - 0.001); });
  c1In.addEventListener('input', () => { L.s.c1 = Math.max(Number(c1In.value) / 1000, L.s.c0 + 0.001); });
  intIn.addEventListener('input', () => { L.s.intensity = Number(intIn.value); });
  govBox.addEventListener('change', () => { L.s.govern = govBox.checked; });
  streamBox.addEventListener('change', () => { L.s.stream = streamBox.checked; });
  arrowBox.addEventListener('change', () => { L.s.arrows = arrowBox.checked; });
  scaleIn.addEventListener('input', () => { L.s.arrowScale = Number(scaleIn.value) / 100; setArrowScale(); });
  flRetrace.addEventListener('click', withBackend((b) => {
    L.s.seeds = Math.max(10, Math.min(5000, Number(seedsIn.value) || 200));
    L.s.maxArrows = Math.max(1000, Math.min(500000, Number(arrowsIn.value) || 50000));
    return L.flow && fetchLines(b);
  }));
  ctLoad.addEventListener('click', withBackend((b) => loadOverlay(b).catch((e) => { ctStatus.textContent = String(e.message || e); })));
  ctClear.addEventListener('click', () => { L.overlay = null; ctStatus.textContent = ''; rebuildOverlay(); });
  ctShow.addEventListener('change', () => { L.s.catShow = ctShow.checked; });
  ctLabels.addEventListener('change', () => { L.s.catLabels = ctLabels.checked; rebuildOverlay(); });
  ctPins.addEventListener('change', () => { L.s.catPins = ctPins.checked; rebuildOverlay(); });

  // ── The hand menu's Display tab (#257; the former Layers page) ──────
  const tryBackend = () => { try { return ctx.ensureBackend(); } catch { return null; } };
  /** A press on the menu: true when it was one of the layers' controls. */
  function press(id, w = {}) {
    const b = tryBackend();
    const s = L.s;
    // The Components page (#662): show or hide a layer, move it back or front.
    const cm = /^comp-(vis|back|front):(\d+)$/.exec(id);
    if (cm) {
      const i = Number(cm[2]);
      if (!C.set) return true;
      if (cm[1] === 'vis') CP.toggleLayer(C.set, i);
      else {
        const j = CP.moveLayer(C.set, i, cm[1] === 'front' ? 1 : -1);
        if (j !== false) [C.entries[i], C.entries[j]] = [C.entries[j], C.entries[i]];
      }
      return true;
    }
    if (id === 'comp-more') { C.page += 1; return true; }
    if (w.group === 'pt-field') {
      if (!L.points || !b) return true;
      s.colourField = w.value || null;
      s.autoLog = true;
      s.colourLog = false;
      logBox.checked = false;
      fieldSel.value = s.colourField || '';
      fetchSample(b).catch(fail);
    } else if (id === 'pt-field-more') s.fieldPage += 1;
    else if (id === 'pt-log' && L.points && b) { s.autoLog = false; s.colourLog = !s.colourLog; logBox.checked = s.colourLog; fetchSample(b).catch(fail); }
    else if (w.group === 'pt-style') {
      s.style = PT.STYLES.includes(w.value) ? w.value : 'points';
      s.styleChosen = true;
      styleSel.value = s.style;
      sizeIn.value = PT.isSplats(s.style) ? s.splatSize : s.pointPx;
    } else if (id === 'pt-budget' && L.points && b) {
      const keys = ['quest-low', 'quest', 'quest-high', 'desktop', 'desktop-high'];
      s.budget = keys[(keys.indexOf(s.budget) + 1) % keys.length];
      s.budgetRows = PT.BUDGETS[s.budget];
      budgetSel.value = s.budget;
      fetchSample(b).catch(fail);
    } else if (id === 'pt-reload' && L.points && b) fetchSample(b).catch(fail);
    else if (id === 'pt-smaller' || id === 'pt-larger') {
      const f = id === 'pt-larger' ? 1.25 : 0.8;
      if (PT.isSplats(s.style)) s.splatSize = Math.max(0.25, Math.min(12, s.splatSize * f));
      else s.pointPx = Math.max(1, Math.min(12, s.pointPx * f));
      sizeIn.value = PT.isSplats(s.style) ? s.splatSize : s.pointPx;
    } else if (id === 'pt-box' || id === 'fl-box') s.box = !s.box;
    else if (id === 'fl-stream') { s.stream = !s.stream; streamBox.checked = s.stream; }
    else if (id === 'fl-arrows') { s.arrows = !s.arrows; arrowBox.checked = s.arrows; }
    else if (id === 'fl-shorter' || id === 'fl-longer') {
      s.arrowScale = Math.max(0.05, Math.min(10, s.arrowScale * (id === 'fl-longer' ? 1.25 : 0.8)));
      scaleIn.value = Math.round(100 * s.arrowScale);
      setArrowScale();
    } else if ((id === 'fl-fewer' || id === 'fl-more') && L.flow && b) {
      s.seeds = stepSeeds(s.seeds, id === 'fl-more' ? 1 : -1);
      seedsIn.value = s.seeds;
      fetchLines(b).catch(fail);
    } else if (id === 'fl-retrace' && L.flow && b) { s.seed += 1; fetchLines(b).catch(fail); }
    else if (id === 'ct-show') { s.catShow = !s.catShow; ctShow.checked = s.catShow; }
    else if (id === 'ct-labels') { s.catLabels = !s.catLabels; ctLabels.checked = s.catLabels; rebuildOverlay(); }
    else if (id === 'ct-pins') { s.catPins = !s.catPins; ctPins.checked = s.catPins; rebuildOverlay(); }
    else if (simPress(id, b)) return true;
    else return /^(pt|fl|ct|psel|snap|axis|size|comp)-/.test(id) || /^(axis|size):/.test(id);
    return true;
  }

  /** The simulation controls (#259): the Data page's snapshot, X/Y/Z and
   *  size presses, and the box selection's (Select tab). */
  function simPress(id, b) {
    const s = L.s, p = L.points;
    // Several components (#662): their snapshot, columns and sizes are the
    // desktop's (the menu greys these); the box selection works on them all.
    if (C.set && (/^(snap|axis|size|axes)-/.test(id) || /^(axis|size):/.test(id))) return true;
    const ax = /^axis:([012])(:prev|:next)?$/.exec(id);
    if (ax && p && b) {
      const i = +ax[1];
      p.axes = p.axes.slice();
      p.axes[i] = SC.cycleField(SC.axisFields(p.fields), p.axes[i], ax[2] === ':prev' ? -1 : 1);
      axesChanged(b);
    } else if (id === 'axes-default' && p && b) {
      p.axes = p.defaultAxes.slice();
      axesChanged(b);
    } else if ((id === 'size:uniform' || id === 'size:field') && p && b) {
      const on = id === 'size:field' && !!s.sizeField;
      if (on !== s.sizeOn) { s.sizeOn = on; fetchSample(b).catch(fail); }
    } else if (id === 'size-next' && p && b) {
      // Columns found to have no positive size are passed over.
      s.sizeField = SC.cycleField(SC.axisFields(p.fields), s.sizeField, 1, L.badSize);
      if (s.sizeOn) fetchSample(b).catch(fail);
    } else if ((id === 'snap-prev' || id === 'snap-next') && p && b) {
      const dir = id === 'snap-next' ? 1 : -1;
      // Its series not known yet: the press waits for it (openPoints).
      if (!p.series && !L.stepTarget) { L.pendingStep = dir; return true; }
      // From the step under way, if any: quick presses go on from there.
      const from = L.stepTarget || p.series;
      const next = SC.seriesStep(from, dir);
      if (!next) return true;
      const series = { ...from, index: next.index };
      // The first step of a burst takes the crop and the box, in table units,
      // from the snapshot on show; the later ones keep that until the newest
      // step is installed.
      // The table on show is kept with it, closed when the newest step is
      // installed (#305: a step overtaken never knows it).
      if (!L.carry) L.carry = { ...(p.sample ? carryOf(p) : {}), from: p, left: [], b };
      const token = ++L.stepToken;
      L.stepTarget = series;
      const keep = { axes: p.axes, colourField: s.colourField, sizeField: s.sizeField };
      openPoints(b, { path: next.path, sky: p.sky || null, keep, series, token, gen: state.loadGen })
        .then((r) => { if (r && token === L.stepToken) ctx.onSnapshot?.(next.path); })
        // A failed burst: what it left is closed too, except the table on
        // show and the refiner's (endBurst).
        .catch((e) => { if (token === L.stepToken) { L.stepTarget = null; endBurst(L.points, L.points && L.points.refinerSwitch, true); fail(e); } });
    } else if (id === 'psel-inside' || id === 'psel-outside' || id === 'psel-all') {
      s.selMode = id.slice(5);
    } else if (id === 'psel-clear') {
      s.selBox = null;
      L.selEmpty = null;
      s.selMode = 'all';
    } else {
      return false;
    }
    return true;
  }
  /** The crop and the box selection of the snapshot on show, in table units
   *  (an empty one carried as it was). */
  function carryOf(p) {
    const bounds = p.sample.bounds;
    return { axes: p.axes.slice(), clip: L.cropEmpty || SC.toData(state.clip, bounds),
      sel: L.selEmpty || (L.s.selBox ? SC.toData(L.s.selBox, bounds) : null), selMode: L.s.selMode };
  }
  /** Nothing to draw: a crop or an inside-only box wholly outside this snapshot. */
  const drawsNothing = () => !!(L.cropEmpty || (L.selEmpty && L.s.selMode === 'inside'));
  /** New X/Y/Z columns: a new box, so the crop and the selection start again. */
  function axesChanged(b) {
    L.s.selBox = null;
    L.selEmpty = null;
    L.cropEmpty = null;
    L.s.selMode = 'all';
    state.clip = { min: [0, 0, 0], max: [1, 1, 1] };
    fetchSample(b).catch(fail);
  }
  /** A range dragged on the menu: the point table's colour window, or the
   *  velocity field's (fractions of its speed range). */
  function setRange(id, [lo, hi]) {
    if (id === 'pt-range') {
      L.s.c0 = Math.max(0, Math.min(lo, hi - 0.001)); L.s.c1 = Math.min(1, Math.max(hi, L.s.c0 + 0.001));
      c0In.value = Math.round(1000 * L.s.c0); c1In.value = Math.round(1000 * L.s.c1);
      return true;
    }
    if (id === 'fl-range') {
      L.s.flC0 = Math.max(0, Math.min(lo, hi - 0.001)); L.s.flC1 = Math.min(1, Math.max(hi, L.s.flC0 + 0.001));
      return true;
    }
    return false;
  }
  function slide(id, f) {
    if (id !== 'pt-intensity') return false;
    L.s.intensity = Math.max(1, Math.min(100, Math.round(f * 100)));
    intIn.value = L.s.intensity;
    return true;
  }
  /** The look of a point table or field an undo step keeps: what changes the
   *  drawing only (a new column, budget or seeds asks the backend again). */
  const UNDO_KEYS = ['c0', 'c1', 'flC0', 'flC1', 'intensity', 'style', 'pointPx', 'splatSize', 'arrowScale', 'box',
    'stream', 'arrows', 'catShow', 'catLabels', 'catPins', 'selBox', 'selMode'];
  function undoState() { return Object.fromEntries(UNDO_KEYS.map((k) => [k, L.s[k]])); }
  function restoreUndo(o) {
    if (!o) return;
    for (const k of UNDO_KEYS) if (k in o) L.s[k] = o[k];
    L.selEmpty = null;            // the box restored is this snapshot's own (#259)
    const s = L.s;
    styleSel.value = s.style;
    sizeIn.value = PT.isSplats(s.style) ? s.splatSize : s.pointPx;
    c0In.value = Math.round(1000 * s.c0); c1In.value = Math.round(1000 * s.c1);
    intIn.value = s.intensity;
    streamBox.checked = s.stream; arrowBox.checked = s.arrows;
    scaleIn.value = Math.round(100 * s.arrowScale);
    ctShow.checked = s.catShow; ctLabels.checked = s.catLabels; ctPins.checked = s.catPins;
    setArrowScale();
    rebuildOverlay();
  }
  /** Does a press change only the drawing (one undo step before it)? */
  function undoable(id, w = {}) {
    return w.group === 'pt-style' || ['pt-smaller', 'pt-larger', 'pt-box', 'fl-box', 'fl-stream', 'fl-arrows', 'fl-shorter',
      'fl-longer', 'ct-show', 'ct-labels', 'ct-pins', 'psel-inside', 'psel-outside', 'psel-all', 'psel-clear'].includes(id);
  }

  /** The velocity field's colour range in its speed unit. */
  function flowSpeedRange() {
    const i = L.flow && L.flow.info;
    if (!i) return [0, 1];
    const d = i.speedMax - i.speedMin;
    return [i.speedMin + L.s.flC0 * d, i.speedMin + L.s.flC1 * d];
  }
  /** What the menu needs to lay out the Display tab (hand-menu.js context). */
  function menuContext() {
    const s = L.s;
    const kind = L.mode === 'points' ? (L.points && L.points.sample ? 'points' : 'none')
      : L.mode === 'flow' ? (L.flow && L.flow.info ? 'flow' : 'none') : 'cube';
    return {
      kind,
      cat: { loaded: !!L.overlay, show: s.catShow, labels: s.catLabels, pins: s.catPins },
      pts: { fields: colourFields(L.points), field: s.colourField, log: s.colourLog, style: s.style,
        budget: `${(s.budgetRows / 1e6).toFixed(1)} M`, box: s.box, fieldPage: s.fieldPage },
      flow: { stream: s.stream, arrows: s.arrows, box: s.box },
      // The simulation controls (#259).
      sim: L.points ? { axes: L.points.axes.slice(), series: L.points.series ? L.points.series.count : 1,
        seriesIndex: (L.stepTarget || L.points.series || { index: 0 }).index, seriesPending: !L.points.series,
        sizeOn: s.sizeOn, sizeField: s.sizeField,
        style: s.style, sel: { box: !!(s.selBox || L.selEmpty), mode: s.selMode } } : null,
      // Several components (#662): the Components page's layers, PER_PAGE a page.
      comp: L.mode === 'points' && C.set ? { ...CP.menuPage(C.set, C.page), count: C.set.layers.length } : null,
    };
  }
  /** The values on the menu's rows ({rowKey: text}), its sliders and ranges, and status lines. */
  function menuView() {
    const s = L.s, notes = {}, values = {}, status = [];
    if (L.mode === 'points' && C.set) {
      // The Components page (#662): a line a layer on show, and the totals.
      const pg = CP.menuPage(C.set, C.page);
      pg.items.forEach((it, k) => { notes[`comp${k}`] = CP.layerNote(C.set.layers[it.i], C.entries[it.i]); });
      notes.comppage = pg.pages > 1 ? `Layers ${pg.first + 1}–${pg.first + pg.items.length} of ${C.set.layers.length}` : '';
      values['pt-intensity'] = s.intensity / 100;
      notes.field = 'a colour map a component (Components ▸)';
      notes.style = PT.isSplats(s.style) ? `splat size ${fmt(s.splatSize)}` : `${fmt(s.pointPx)} px`;
      notes.intensity = PT.isSplats(s.style) ? `${s.intensity} % (each component × its own)` : '';
      const counts = C.entries.map((e) => (e.sample ? e.sample.count : 0));
      const shown = C.set.layers.map((l, i) => l.visible && !!C.entries[i].sample);
      const total = CP.visibleRows(counts, shown, C.set.layers.map((l) => l.kind));
      const d = s.govern && C.gov ? Math.min(C.gov.drawRows, total) : total;
      notes.shown = `${(d / 1e6).toFixed(2)} M drawn of ${(total / 1e6).toFixed(2)} M sampled, ${C.set.layers.length} components`;
      const failed = C.entries.filter((e) => e.error).length;
      if (failed) status.push([`${failed} component${failed > 1 ? 's' : ''} could not be drawn: see the Components page.`, '#ffd27a']);
    } else if (L.mode === 'points' && L.points && L.points.sample) {
      const sm = L.points.sample;
      values['pt-range'] = [s.c0, s.c1];
      values['pt-intensity'] = s.intensity / 100;
      if (sm.colourField && sm.colourRange) {
        const at = (f) => PT.codeValue(f * 65535, sm.colourRange, sm.colourLog);
        notes.field = `${sm.colourField}${sm.colourLog ? ' (log scale)' : ''}`;
        notes.scale = `${fmt(at(s.c0))} to ${fmt(at(s.c1))}`;
      } else {
        notes.field = 'one colour';
      }
      notes.style = PT.isSplats(s.style) ? `${s.style === 'raytraced' ? 'ray-traced, ' : ''}splat size ${fmt(s.splatSize)}`
        : `${fmt(s.pointPx)} px`;
      notes.intensity = PT.isSplats(s.style) ? `${s.intensity} %` : '';
      const drawn = s.govern ? L.points.drawRows : sm.count;
      notes.shown = `${(drawn / 1e6).toFixed(2)} M drawn of ${(sm.count / 1e6).toFixed(2)} M sampled, ${(sm.totalRows / 1e6).toFixed(2)} M rows`;
      // The Data page and the box selection (#259).
      const p = L.points;
      notes.snapshot = p.series && p.series.count > 1 ? SC.seriesLabel(p.series) : 'One file: no numbered snapshots beside it.';
      ['x', 'y', 'z'].forEach((a, i) => { notes[a] = `${a.toUpperCase()} = ${p.axes[i]}${SC.unitOf(p.units, p.axes[i]) ? ` [${SC.unitOf(p.units, p.axes[i])}]` : ''}`; });
      notes.size = p.sizeNote && s.sizeOn ? `${p.sizeNote}; ▸ picks another column.`
        : !s.sizeField ? 'No smoothing-length column (h, hsml, …): ▸ picks another.'
        : s.sizeOn && p.size ? `σ = ${s.sizeField} / √2 × size, ${fmt(p.size.range[0])} to ${fmt(p.size.range[1])}`
          : `Uniform: one size from the mean spacing; ${s.sizeField} on the right.`;
      if (L.cropEmpty) status.push(['The crop lies outside this snapshot: nothing is drawn. Reset crop to see it all.', '#ffd27a']);
      if (L.selEmpty) {
        status.push([s.selMode === 'inside' ? 'The box lies outside this snapshot: nothing inside it to show.'
          : 'The box lies outside this snapshot: nothing inside it here.', '#ffd27a']);
      }
      notes.selection = L.selEmpty ? `Outside this snapshot: ${SC.boxText(p.axes, [L.selEmpty.min[0], L.selEmpty.max[0], L.selEmpty.min[1], L.selEmpty.max[1], L.selEmpty.min[2], L.selEmpty.max[2]], { min: [0, 0, 0], max: [1, 1, 1] })}` : s.selBox ? `${s.selMode === 'inside' ? 'Inside shown' : s.selMode === 'outside' ? 'Inside hidden' : 'All shown'}: ${SC.boxText(p.axes, sm.bounds, s.selBox)}` : '';
    } else if (L.mode === 'flow' && L.flow && L.flow.info) {
      const i = L.flow.info;
      values['fl-range'] = [s.flC0, s.flC1];
      const [a, b] = flowSpeedRange();
      notes.speed = `${fmt(a)} to ${fmt(b)}${i.unit ? ` ${i.unit}` : ''}`;
      notes.arrows = `× ${fmt(s.arrowScale)}`;
      notes.seeds = `${s.seeds} seeds asked, ${i.lines} streamlines`;
      notes.box = i.boxMpc > 0 ? `box ${fmt(i.boxMpc)} Mpc (read-only)` : 'grid units (no box given)';
      notes.lines = `${i.lines} streamlines, ${i.arrows} arrows, grid ${i.shape.join('×')}`;
    } else if (L.mode === 'cube' && L.overlay) {
      const w = L.overlay.warnings || [];
      notes.cat = w.length ? `⚠ ${w[0]}${w.length > 1 ? ` (+${w.length - 1} more on the page)` : ''}` : CT.overlaySummary(L.overlay);
    }
    if (L.error) status.push([L.error, '#ff8a8a']);
    return { notes, values, status };
  }
  /** Whether the refined frame on show, warped to this eye, covers its whole
   *  viewport (RF.coversViewport at the depths the warp uses: RF.coverDepths). */
  function refinedCovers(view, model, eye) {
    return coverCache.covers(ctx.refiner.draw && ctx.refiner.draw.shown, eye, view, model);
  }

  // ── Hooks for main.js ────────────────────────────────────────────────
  const api = {
    // R.restore() rebuilds its own handles; these layer-specific GPU objects
    // must be rebuilt too. The packed sample and flow arrays stay on the CPU.
    restore() {
      lut = gl.createTexture();
      setLut(ctx.colormap());
      catLines = makeCatLines();
      cloud = null;
      lines = null;                       // the lost context freed them
      if (L.points?.arr) {
        cloud = new PT.PointCloud(gl, lut, { target: ctx.splatTarget || 'auto' });
        cloud.upload(L.points.arr.positions, L.points.arr.colour, L.points.arr.size || null);
      }
      // The components (#662): their clouds and colour tables again, from
      // the samples and tables kept on the CPU.
      C.host = null;
      for (const e of C.entries) {
        e.cloud = null; e.lut = null;
        if (!e.arr || !e.table) continue;
        e.lut = makeLut(e.table);
        e.cloud = new PT.PointCloud(gl, e.lut, { target: ctx.splatTarget || 'auto', shareTarget: C.host });
        if (!C.host) C.host = e.cloud;
        e.cloud.upload(e.arr.positions, e.arr.colour, e.arr.size || null);
      }
      if (L.flow?.arr) {
        lines = new FL.FlowLines(gl, lut);
        const a = L.flow.arr;
        lines.setStreamlines(a.points, a.speed, a.offsets);
        setArrowScale();
      }
      placeOverlay();
    },
    get mode() { return L.mode; },
    get state() { return L; },
    kindOf: (path) => kindOfPath(path, kindSel.value),
    /** Opens `path` as a point table or a velocity field; false for a cube. */
    async openPath(b, path, load = {}) {
      const kind = kindOfPath(path, kindSel.value);
      if (kind === 'points') { await openPoints(b, { path }, load); return true; }   // the backend's placement
      if (kind === 'flow') { await openFlow(b, { path, boxMpc: boxIn.value }, load); return true; }
      return false;
    },
    /** The desktop's pairing of a point table or a velocity field: its dataset
     *  in the session, or its path again when the session no longer holds it. */
    async openPaired(b, pairing, onFallback, load = {}) {
      const mode = pairedMode(pairing.kind);
      if (mode === 'cube') return false;
      const open = mode === 'points' ? openPoints : openFlow;
      const sky = skyOf(pairing);
      // The desktop's layer set (#662): the components drawn together once
      // the table it came with is open.
      const set = mode === 'points' ? CP.parseLayerSet(pairing.layers) : null;
      C.pending = CP.drawsComponents(set) ? set : null;
      let opened = null;
      try {
        try {
          if (!pairing.dataset) throw new Error('404: no dataset in the link');
          opened = await open(b, { datasetId: pairing.dataset, boxMpc: pairing.box, sky }, load);
        } catch (err) {
          load.check?.();
          const next = await onFallback(err);
          load.check?.();
          if (next === 'fail') throw err;
          opened = await open(b, { path: pairing.path, boxMpc: pairing.box, sky }, load);
        }
      } finally {
        C.pending = null;
      }
      // Only on the table this open installed: a newer load that overtook it
      // (its open answered null, or another table is on show) keeps its scene.
      if (CP.drawsComponents(set) && opened && L.mode === 'points' && L.points && L.points.datasetId === opened.datasetId) {
        load.check?.();
        await openComponents(b, set, pairing.path, load);
      }
      return true;
    },
    /**
     * The sources the desktop hid in its catalogue overlay (#974): a hub
     * `catalogue_filter` command's `sources`. Kept across overlay loads (the
     * page may load its catalogue after the desktop sent it); an empty hide
     * is Show all. Returns how many of the page's sources it hides now.
     */
    setSourceFilter(sources, cube) {
      const f = CT.parseSourceFilter(sources);
      L.sourceFilter = f && cube ? { ...f, cube: { dataset_id: cube.dataset_id || '', path: cube.path || '' } } : null;
      rebuildOverlay();
      const hidden = hiddenOverlaySources();
      return hidden ? hidden.size : 0;
    },
    /** A cube was installed: back to the cube mode, its overlay forgotten. */
    onCube(open, path) {
      // A filter of another cube is let go; one for this cube, sent while it loaded, stays.
      if (L.sourceFilter && !CT.filterFitsCube(L.sourceFilter, open, path)) L.sourceFilter = null;
      enter('cube');
      L.overlay = null;
      placeOverlay();
      ctStatus.textContent = '';
    },
    setColormap(name) { setLut(name); },
    /** The cube's lines changed (its clipping box, its depth): the overlay follows. */
    /** The cube's box changed (rebuildDecorations): the overlay is placed again
     *  and its labels returned, to be drawn with the cube's. */
    cubeLabels() {
      placeOverlay();
      return L.overlay && L.s.catShow && L.overlaySegs ? L.overlaySegs.labels : [];
    },
    /** Over the cube, after its box: the catalogue (and the source list's marks, #279). */
    drawOverCube(view, model) {
      if ((L.overlay || (L.listSegs && L.listSegs.length)) && L.s.catShow && catLines.count) R.drawLines(view, model, catLines);
    },
    /** The scene of a point table or a velocity field, for one eye. */
    drawScene(view, eye, viewportH) {
      const model = state.model;
      if (L.mode === 'points' && C.set && L.points && L.points.sample) {
        drawComponents(view, model, eye, viewportH);
      } else if (L.mode === 'points' && cloud && L.points && L.points.sample) {
        const pt = L.points, now = performance.now();
        const splats = PT.isSplats(L.s.style);
        // A refined frame fully shown over a still view replaces the page's
        // whole picture: the splats under it are not drawn (#295), and the
        // governor waits (those frames say nothing about the splats' cost).
        // (Never while the splats follow a size column or nothing is to be drawn: no refined frame then, #259.)
        const covered = splats && ctx.refineOn() && !isCropped(state.clip) && ctx.refiner.showing
          && !L.s.sizeOn && !drawsNothing() && ctx.refiner.weight >= 1 && refinedCovers(view, model, eye);
        govern(pt, pt.sample.count, splats, covered, eye, now);
        // Sized for the rows drawn now (the governor's), so fewer cover as much.
        const drawn = L.s.govern ? pt.drawRows : pt.sample.count;
        const st = PT.splatStyle(pt.sample.bounds, pt.sample.placedRows, drawn, L.s.splatSize, L.s.intensity,
          cloud.splatRule, pt.sample.occupied);
        const size = L.s.sizeOn && pt.size ? SC.sizedSplat(pt.size.range, { splatSize: L.s.splatSize,
          grow: Math.cbrt(Math.max(1, pt.sample.placedRows / Math.max(1, drawn))), radius: st.sampleRadius }) : null;
        if (!covered) {
          cloud.draw(view, model, { box: L.box, style: L.s.style, pointPx: L.s.pointPx, radius: st.sampleRadius,
            opacity: st.opacity, c0: L.s.c0, c1: L.s.c1, viewportH, count: drawsNothing() ? 0 : drawn, clip: state.clip,
            size, sel: L.s.selBox && L.s.selMode !== 'all' ? { box: L.s.selBox, mode: L.s.selMode } : null });
        }
      } else if (L.mode === 'flow' && lines && L.flow && L.flow.info) {
        const [s0, s1] = flowSpeedRange();
        lines.draw(view, model, { box: L.box, speedMin: s0, speedMax: s1,
          stream: L.s.stream, arrows: L.s.arrows, clip: state.clip });
      }
      // The backend's point session draws the whole table: no refined frame over a crop.
      if (L.mode === 'points' && !C.set && ctx.refineOn() && ctx.refiner.showing && !isCropped(state.clip) && !L.s.sizeOn && !drawsNothing()) ctx.refiner.composite(view, model, eye);
      if (L.s.box) {
        R.drawLines(view, model);
        R.drawLabels(view, model, M.uniformScale(model));
      }
    },
    hasScene() { return L.mode !== 'cube' && !!L.box; },
    /** The colour bar of a point table coloured by a column, or of a velocity
     *  field (#259: with the column's unit): {lo, hi, log, title, ticks}, or null. */
    colourBar() {
      // The same object while nothing it shows changed: built only on a change
      // (main.js redraws the bar when the object changes).
      const c = barCache;
      // Several components: a colour map each, listed on the Components page.
      if (L.mode === 'points' && C.set) return null;
      if (L.mode === 'points' && L.points && L.points.sample) {
        const sm = L.points.sample;
        if (c.of === sm && c.c0 === L.s.c0 && c.c1 === L.s.c1) return c.bar;
        let bar = null;
        if (sm.colourField && sm.colourRange) {
          const at = (f) => PT.codeValue(f * 65535, sm.colourRange, sm.colourLog);
          const lo = at(L.s.c0), hi = at(L.s.c1);
          bar = { lo, hi, log: sm.colourLog, title: SC.colourBarTitle(sm.colourField, SC.unitOf(L.points.units, sm.colourField), sm.colourLog),
            ticks: SC.colourBarTicks(lo, hi, sm.colourLog, niceTicks) };
        }
        Object.assign(c, { of: sm, c0: L.s.c0, c1: L.s.c1, bar });
        return bar;
      }
      if (L.mode === 'flow' && L.flow && L.flow.info) {
        const i = L.flow.info;
        if (c.of === i && c.c0 === L.s.flC0 && c.c1 === L.s.flC1) return c.bar;
        const [lo, hi] = flowSpeedRange();
        const bar = { lo, hi, log: false, title: SC.colourBarTitle('speed', i.unit || ''), ticks: SC.colourBarTicks(lo, hi, false, niceTicks) };
        Object.assign(c, { of: i, c0: L.s.flC0, c1: L.s.flC1, bar });
        return bar;
      }
      return null;
    },
    /** The box selection of a point table (#259): its box, or null; set to a box (fractions) or null. */
    get selBox() { return L.mode === 'points' ? L.s.selBox : null; },
    setSelBox(box) { L.s.selBox = box; L.selEmpty = null; if (!box) L.s.selMode = 'all'; },
    /** The crop changed on the page or the menu: an empty crop carried from
     *  another snapshot is gone (#259). */
    clipChanged() { L.cropEmpty = null; },
    /** A crop carried from another snapshot that lies wholly outside this
     *  table (table units), or null. While it is set state.clip is the whole
     *  box only as a placeholder: the crop gizmo and the clip report must not
     *  show it as the whole table (#259 review). */
    get cropEmpty() { return L.mode === 'points' ? L.cropEmpty : null; },
    /** The empty crop again, after a change that put it back (an undo, a
     *  click that drew no crop). */
    keepCropEmpty(c) { if (L.mode === 'points' && c) L.cropEmpty = c; },
    /** True while a refined frame covers the splats (they are not drawn): the
     *  frame-rate governors earn no clean time from those frames (#295). */
    get covered() { return L.mode === 'points' && !!(L.points && L.points.wasCovered); },
    /** Refinement of a point table (none for a velocity field). */
    refineFrame(t, eyes0, centreView, background) {
      // The session draws one splat size: no refined frame while the splats
      // follow a column (#259; the headset's own picture stays), nor while
      // nothing is to be drawn.
      if (L.mode !== 'points' || C.set || !L.points || !L.points.sample || isCropped(state.clip) || L.s.sizeOn || drawsNothing()) return;
      // Splat frames are asked for with a margin, so a turn warps them
      // without uncovering the view (refinedCovers: the splats under a
      // covering frame are not drawn).
      const eyes = PT.isSplats(L.s.style) ? eyes0.map((e) => RF.overscanEye(e, REFINE_OVERSCAN)) : eyes0;
      const sm = L.points.sample;
      const commands = PT.pointLook({ axes: L.points.axes, colourField: sm.colourField, colourRange: sm.colourRange,
        colourLog: sm.colourLog, lut: colormapTable(ctx.colormap()), c0: L.s.c0, c1: L.s.c1, style: L.s.style,
        splatSize: L.s.splatSize, pointPx: L.s.pointPx, intensity: L.s.intensity, sky: L.points.sky,
        splatRule: cloud ? cloud.splatRule : 'v2-8bit',
        filters: SC.boxFilters(L.points.axes, sm.bounds, L.s.selBox, L.s.selMode) });
      // The splats are refined for the whole sample (not the governor's part
      // of it, which changes four times a second and would make every refined
      // frame stale): never darker than the preview, the same when it is drawn whole.
      // Refined for the rows the page draws (in half-octave steps, so the
      // governor rarely makes a frame stale): the same splat size and light.
      const drawn = L.s.govern ? L.points.drawRows : sm.count;
      const key = JSON.stringify([commands, sm.bounds, sm.count, drawn]);
      ctx.refiner.frame({ t, eyes, aCentre: M.multiply(centreView, state.model), model: state.model, zStretch: 1,
        look: { commands, cropError: '' }, lookKey: key, background,
        // A backend drawing by another splat rule (one from before #263): its
        // frames are not shown (refine-client.js accept).
        accept: (h) => PT.acceptFrame(h, L.s.style, commands.find((c) => c.type === 'set_point_style').splat_rule),
        poseExtra: PT.refinePoseExtra(L.box, L.s.style, drawn, eyes, sm.occupied) });
    },
    hudLines() {
      const out = [];
      if (L.mode === 'points' && C.set) {
        // Several components (#662): the splats drawn of the visible layers'
        // samples (the row governor's), then one line a layer.
        const counts = C.entries.map((e) => (e.sample ? e.sample.count : 0));
        const shown = C.set.layers.map((l, i) => l.visible && !!C.entries[i].sample);
        const total = CP.visibleRows(counts, shown, C.set.layers.map((l) => l.kind));
        const d = L.s.govern && C.gov ? Math.min(C.gov.drawRows, total) : total;
        out.push(`components ${C.set.layers.length}: ${(d / 1e6).toFixed(2)} M drawn of ${(total / 1e6).toFixed(2)} M sampled, ${L.s.style}`);
        C.set.layers.forEach((l, i) => out.push(`  ${l.visible ? '●' : '○'} ${l.name}: ${CP.layerNote(l, C.entries[i])}`.slice(0, 70)));
      } else if (L.mode === 'points' && L.points && L.points.sample) {
        const s = L.points.sample;
        const d = L.s.govern ? L.points.drawRows : s.count;
        out.push(`points ${(d / 1e6).toFixed(2)} M drawn of ${(s.count / 1e6).toFixed(2)} M sampled, ${(s.totalRows / 1e6).toFixed(2)} M rows, ${L.s.style}${PT.isSplats(L.s.style) && cloud ? ` (${cloud.hdr ? (cloud.float32 ? 'f32' : 'f16') + ' tone-mapped' : '8-bit'})` : ''}`);
        out.push(`  sample ${L.load.mb.toFixed(1)} MB: request ${L.load.requestMs.toFixed(0)} ms, upload ${L.load.uploadMs.toFixed(1)} ms`);
        // A sky catalogue: how it is placed, and the sources with no distance (#260, #265).
        const sky = PT.skyLabel(L.points.skySettings);
        if (sky) out.push(`  ${sky}`);
      } else if (L.mode === 'flow' && L.flow && L.flow.info) {
        const i = L.flow.info;
        out.push(`flow ${i.lines} streamlines (${i.points} points), ${i.arrows} arrows, grid ${i.shape.join('×')}`);
        out.push(`  lines ${L.load.mb.toFixed(1)} MB: request ${L.load.requestMs.toFixed(0)} ms, upload ${L.load.uploadMs.toFixed(1)} ms`);
      } else if (L.overlay) {
        out.push(CT.overlaySummary(L.overlay).slice(0, 70));
      }
      if (L.error) out.push(`  ${L.error}`.slice(0, 70));
      return out;
    },
    // The hand menu's Display tab (#257): its context, values, presses and drags.
    menuContext, menuView, press, setRange, slide, undoState, restoreUndo, undoable,
    loadOverlay: () => loadOverlay(ctx.ensureBackend()),
    listable: (name) => /\.(head|csv|tsv|xml|vot|tbl|ipac|speck)$/i.test(name),
    gpuBytes() {
      return (cloud ? cloud.bytes : 0) + (lines ? lines.bytesOnGpu : 0)
        + C.entries.reduce((a, e) => a + (e.cloud ? e.cloud.bytes : 0), 0);
    },
    /** The components on show (#662): {set, entries} or null (one table). */
    get components() { return C.set ? { set: C.set, entries: C.entries } : null; },
    /** The layer set on show, as the desktop writes it ('' for one table):
     *  kept with the tab's pairing, so a reload draws the same layers. */
    layerSetText() { return C.set ? CP.layerSetText(C.set) : ''; },
  };
  return api;
}
