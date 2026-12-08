// Several particle components of a snapshot in the headset (issue #662, the
// headset's side of #394): gas, dark matter, stars and black holes drawn
// together, each a layer of the desktop's layer set (src/app/ParticleLayers.h
// LayerSet::toSession: the component's reference plus its look, the colour map
// by name or by control points). The desktop hands that set to the page with
// the session (the link's &layers=, a pairing's `layers` parameter, the hub's
// `show` and the app launch's `cube.layers`); the page opens each component by
// its reference and draws its own reduced sample of it, with the layer's
// colour map, intensity and visibility; black holes (and sinks) as markers
// sized by mass, as the backend's composited picture draws them
// (app/particle_layers.py marker_radius: linear in log10 of the mass between
// the smallest and the largest).
//
// The pure rules live here (no GL, no DOM): unit-tested in
// backend/tests/vr/components.test.mjs. layers.js does the fetching and the
// drawing, hand-menu.js lays out the Components page of the wrist menu.

/** As the backend's request (routers/particle_layers.py: at most 16 layers). */
export const MAX_LAYERS = 16;
/** The mass columns a marker layer is sized by, in the backend's order
 *  (routers/particle_layers.py BH_MASS_COLUMNS). */
export const BH_MASS_COLUMNS = ['bh_mass', 'BH_Mass', 'BH_MASS', 'bhmass', 'mass', 'Mass', 'MASS'];
/** Rows asked for a marker layer: black holes are few; a table of many is
 *  sampled as any other. */
export const MARKER_ROWS = 5000;
/** The least rows a particle layer is sampled with, whatever the budget split. */
export const MIN_LAYER_ROWS = 20000;
/** Where on its colour map a layer without a quantity takes its one colour:
 *  near the bright end of a map that starts dark (every preset does). */
export const SOLID_AT = 0.65;
/** Layers on one page of the wrist menu's Components page. */
export const PER_PAGE = 5;
/** The reference of a component the backend opens by its path (a Gadget
 *  particle type, a RAMSES, Tipsy, Hecuba or yt family, an XML species). */
export const COMPONENT_REF = /::(gadget-type=\d+|(ramses|tipsy|hecuba|yt)-family=[^:/]+|xml-species=[^:/]+)$/;

const SCALES = ['log', 'linear', 'asinh'];
const num = (v, d) => (typeof v === 'number' && Number.isFinite(v) ? v : d);
const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));

/** A window [bottom, top] (top above bottom), or null. */
function windowOf(v) {
  return Array.isArray(v) && v.length === 2 && v.every((x) => typeof x === 'number' && Number.isFinite(x)) && v[1] > v[0]
    ? [v[0], v[1]] : null;
}

/** A colour map as a layer carries it: a name, or control points [[t, r, g, b], …]
 *  (two at least, t and the channels in 0..1), else null. */
export function colormapOf(v) {
  if (typeof v === 'string') return v.trim() && v.length <= 64 ? v.trim() : null;
  if (!Array.isArray(v) || v.length < 2 || v.length > 256) return null;
  const pts = [];
  for (const p of v) {
    if (!Array.isArray(p) || p.length !== 4 || !p.every((x) => typeof x === 'number' && Number.isFinite(x))) return null;
    pts.push([clamp(p[0], 0, 1), clamp(p[1], 0, 1), clamp(p[2], 0, 1), clamp(p[3], 0, 1)]);
  }
  return pts;
}

/**
 * The layer set the desktop sent ({version, gamma, layers: [...]}, as an
 * object or its JSON text), or null when there is none to draw. Tolerant as
 * LayerSet::fromSession is: a layer without a component reference is dropped,
 * a repeated component kept once, the list cut at MAX_LAYERS; a style field
 * that is missing or malformed takes the backend's default. Back to front.
 */
export function parseLayerSet(value) {
  let o = value;
  if (typeof o === 'string') {
    if (!o.trim()) return null;
    try { o = JSON.parse(o); } catch { return null; }
  }
  if (!o || typeof o !== 'object' || !Array.isArray(o.layers)) return null;
  const layers = [];
  const seen = new Set();
  for (const raw of o.layers) {
    if (layers.length >= MAX_LAYERS) break;
    if (!raw || typeof raw !== 'object') continue;
    const reference = typeof raw.reference === 'string' ? raw.reference : '';
    if (!reference || reference.length > 4096 || seen.has(reference)) continue;
    seen.add(reference);
    const m = raw.marker && typeof raw.marker === 'object' ? raw.marker : {};
    const minPx = clamp(num(m.min_px, 3), 0.5, 64);
    const colour = Array.isArray(m.colour) && m.colour.length === 3 && m.colour.every((x) => typeof x === 'number' && Number.isFinite(x))
      ? m.colour.map((x) => clamp(x, 0, 1)) : null;
    layers.push({
      name: typeof raw.name === 'string' && raw.name ? raw.name.slice(0, 80) : reference.split('::').pop(),
      reference,
      kind: raw.kind === 'markers' ? 'markers' : 'particles',
      colormap: colormapOf(raw.colormap) || 'Inferno',
      scale: SCALES.includes(raw.scale) ? raw.scale : 'log',
      intensity: clamp(num(raw.intensity, 1), 0, 100),
      visible: raw.visible !== false,
      composite: raw.composite === 'absorption' ? 'absorption' : 'emission',
      opacity: clamp(num(raw.opacity, 1), 0, 50),
      quantityField: typeof raw.quantity_field === 'string' && raw.quantity_field ? raw.quantity_field : null,
      quantityLog: raw.quantity_log === true,
      quantityRange: windowOf(raw.quantity_range),
      hueFoot: clamp(num(raw.hue_foot, 0.3), 0, 0.999),
      marker: { minPx, maxPx: Math.max(minPx, clamp(num(m.max_px, 16), 0.5, 64)),
        style: m.style === 'disc' ? 'disc' : 'ring', colour, opacity: clamp(num(m.opacity, 0.8), 0, 1) },
    });
  }
  if (!layers.length) return null;
  return { gamma: clamp(num(o.gamma, 1), 0.05, 10), layers };
}

/** The set again as the desktop wrote it (the keys the page reads), for a
 *  reload of the tab (api.js keepPairing) and the share of the view. */
export function layerSetText(set) {
  if (!set) return '';
  return JSON.stringify({ version: 1, gamma: set.gamma, layers: set.layers.map((l) => {
    const o = { name: l.name, reference: l.reference, kind: l.kind, colormap: l.colormap, scale: l.scale,
      intensity: l.intensity, visible: l.visible, composite: l.composite, opacity: l.opacity, hue_foot: l.hueFoot,
      marker: { min_px: l.marker.minPx, max_px: l.marker.maxPx, style: l.marker.style, opacity: l.marker.opacity } };
    if (l.marker.colour) o.marker.colour = l.marker.colour;
    if (l.quantityField) { o.quantity_field = l.quantityField; o.quantity_log = l.quantityLog; }
    if (l.quantityRange) o.quantity_range = l.quantityRange;
    return o;
  }) });
}

/** Whether a set draws more than the one table the page opened: two layers
 *  or more (one layer is the single-table view the page already has). */
export function drawsComponents(set) { return !!set && set.layers.length > 1; }

/**
 * The rows each layer is sampled with: the budget shared evenly by the
 * particle layers (hidden ones too, so showing one again is instant), never
 * below MIN_LAYER_ROWS each; a marker layer MARKER_ROWS.
 */
export function layerRows(totalRows, layers) {
  const particles = layers.filter((l) => l.kind !== 'markers').length;
  const share = particles ? Math.max(MIN_LAYER_ROWS, Math.floor(totalRows / particles)) : 0;
  return layers.map((l) => (l.kind === 'markers' ? MARKER_ROWS : share));
}

/** The rows layer `layer` of `layers` samples now, from the budget now
 *  (`totalRows`). Taken when its request is made, never before an await: a
 *  budget changed while the layers open must reach every request after it. */
export function layerShare(totalRows, layers, layer) {
  const i = layers.indexOf(layer);
  return i < 0 ? 0 : layerRows(totalRows, layers)[i];
}

/**
 * The rows each visible particle layer draws this frame, from the row
 * governor's total (`total`, the rows the headset holds at its rate):
 * shared in proportion to each layer's sample, never above it. `counts`: the
 * sample rows of each layer (0 when not loaded); `visible`: whether it is
 * drawn. Marker layers draw all their rows (they cost nothing next to splats).
 */
export function drawShares(total, counts, visible, kinds) {
  let sum = 0;
  for (let i = 0; i < counts.length; i++) if (visible[i] && kinds[i] !== 'markers') sum += counts[i];
  const f = sum > 0 ? Math.min(1, Math.max(0, total) / sum) : 0;
  return counts.map((c, i) => (!visible[i] ? 0 : kinds[i] === 'markers' ? c : Math.min(c, Math.round(c * f))));
}

/** The visible particle rows the governor shares (its "sample"). */
export function visibleRows(counts, visible, kinds) {
  let sum = 0;
  for (let i = 0; i < counts.length; i++) if (visible[i] && kinds[i] !== 'markers') sum += counts[i];
  return sum;
}

/** The bounds [xmin, xmax, ymin, ymax, zmin, zmax] around every layer's
 *  (null entries skipped), or null when there are none. */
export function unionBounds(list) {
  let out = null;
  for (const b of list) {
    if (!b || b.length !== 6 || !b.every(Number.isFinite)) continue;
    if (!out) { out = b.slice(); continue; }
    for (let a = 0; a < 3; a++) {
      out[2 * a] = Math.min(out[2 * a], b[2 * a]);
      out[2 * a + 1] = Math.max(out[2 * a + 1], b[2 * a + 1]);
    }
  }
  return out;
}

/**
 * The box a layer's points are drawn with (PointCloud's p.box): its own
 * bounds (its positions are 16-bit codes over them) placed in the common
 * model space of every layer (`common`, points.js dataToModel of the union).
 */
export function layerBox(common, bounds) {
  return { ...common, lo: [bounds[0], bounds[2], bounds[4]], hi: [bounds[1], bounds[3], bounds[5]] };
}

/**
 * A crop or a box selection ({min, max}: fractions over the common bounds)
 * in fractions of a layer's own bounds, the way its shader tests its codes.
 * A flat axis of the layer is wholly in or out. null stays null.
 */
export function boxFor(box, common, bounds) {
  if (!box) return null;
  const min = [0, 0, 0], max = [1, 1, 1];
  for (let a = 0; a < 3; a++) {
    const c0 = common[2 * a], cs = common[2 * a + 1] - c0;
    const l0 = bounds[2 * a], ls = bounds[2 * a + 1] - l0;
    const lo = c0 + box.min[a] * cs, hi = c0 + box.max[a] * cs;
    if (!(ls > 0)) {
      const inside = l0 >= lo && l0 <= hi;
      min[a] = inside ? -1 : 2; max[a] = inside ? 2 : -1;
      continue;
    }
    min[a] = (lo - l0) / ls;
    max[a] = (hi - l0) / ls;
  }
  return { min, max };
}

/** The first mass column of `fields` a marker layer is sized by, or null. */
export function massField(fields) {
  const have = new Set(fields || []);
  return BH_MASS_COLUMNS.find((f) => have.has(f)) || null;
}

/**
 * What a layer's sample asks for (/v1/points/sample_bin's colour and size):
 * a marker layer is coloured by its mass on a log scale (unless it has one
 * colour) and sized by it; a particle layer is coloured by its quantity, else
 * drawn in its colour map's one colour.
 */
export function sampleRequest(layer, fields) {
  if (layer.kind === 'markers') {
    const mass = massField(fields);
    return { colorField: layer.marker.colour ? null : mass, colorLog: true, sizeField: mass };
  }
  const q = layer.quantityField && (fields || []).includes(layer.quantityField) ? layer.quantityField : null;
  return { colorField: q, colorLog: q ? layer.quantityLog : false, sizeField: null };
}

/**
 * The colour range (c0, c1 over the sample's colour codes) of a layer
 * coloured by its quantity: its quantity window when the desktop fixed one,
 * else the whole sample; the hue from `hueFoot` of the map up (the
 * backend's layer_light), which the page does by squeezing the codes into
 * the top of the map: c0 and c1 are then the codes at the map's 0 and 1.
 */
export function quantityCodes(layer, colourRange, colourLog) {
  let c0 = 0, c1 = 1;
  const w = layer.quantityRange;
  if (w && colourRange && colourRange.length === 2) {
    const tr = (v) => (colourLog ? Math.log10(Math.max(v, 1e-300)) : v);
    const span = colourRange[1] - colourRange[0];
    if (span > 0) { c0 = (tr(w[0]) - colourRange[0]) / span; c1 = (tr(w[1]) - colourRange[0]) / span; }
  }
  if (!(c1 > c0)) { c0 = 0; c1 = 1; }
  // The quantity's window maps onto [hueFoot, 1] of the map: the map's 0 is
  // below the window's bottom by hueFoot of the whole.
  const foot = layer.hueFoot || 0;
  const lo = c0 - (foot / (1 - foot)) * (c1 - c0);
  return [lo, c1];
}

/** A marker layer's sizes in pixels for an eye `viewportH` high: the
 *  desktop's sizes (given for a picture about 1080 pixels high) kept at the
 *  same share of the view. */
export function markerPx(marker, viewportH) {
  const f = Math.max(0.25, (viewportH || 1080) / 1080);
  return { minPx: marker.minPx * f, maxPx: Math.min(256, marker.maxPx * f) };
}

/** The colour (0..1) of a 256 × RGBA8 table at fraction t. */
export function tableColour(table, t = SOLID_AT) {
  const i = Math.round(clamp(t, 0, 1) * 255) * 4;
  return [table[i] / 255, table[i + 1] / 255, table[i + 2] / 255];
}

/** A 256 × RGBA8 table from control points [[t, r, g, b], …] (the
 *  backend's colour_table: linear between the points, held at the ends). */
export function tableFromPoints(points) {
  const p = points.slice().sort((a, b) => a[0] - b[0]);
  const out = new Uint8Array(256 * 4);
  for (let i = 0; i < 256; i++) {
    const t = i / 255;
    let k = 0;
    while (k < p.length - 2 && t > p[k + 1][0]) k++;
    const a = p[k], b = p[k + 1];
    const f = b[0] > a[0] ? clamp((t - a[0]) / (b[0] - a[0]), 0, 1) : (t >= b[0] ? 1 : 0);
    for (let ch = 0; ch < 3; ch++) out[i * 4 + ch] = Math.round(255 * (a[ch + 1] + (b[ch + 1] - a[ch + 1]) * f));
    out[i * 4 + 3] = 255;
  }
  return out;
}

/** A table from the backend's answer (256 rows of [r, g, b] in 0..1), or null. */
export function tableFromRows(rows) {
  if (!Array.isArray(rows) || rows.length !== 256) return null;
  const out = new Uint8Array(256 * 4);
  for (let i = 0; i < 256; i++) {
    const r = rows[i];
    if (!Array.isArray(r) || r.length !== 3) return null;
    for (let ch = 0; ch < 3; ch++) out[i * 4 + ch] = Math.round(255 * clamp(Number(r[ch]) || 0, 0, 1));
    out[i * 4 + 3] = 255;
  }
  return out;
}

/**
 * The order the layers are drawn in this frame: the visible particle layers
 * (back to front, as the set lists them) with the splat phase each takes
 * when they share one float target (points.js PointCloud.draw `phase`:
 * 'first' clears it, 'last' resolves it onto the frame, 'only' both), then
 * the markers (drawn after the light, over it). `ready[i]`: its sample is
 * loaded.
 */
export function drawPlan(layers, ready) {
  const particles = [], markers = [];
  layers.forEach((l, i) => {
    if (!l.visible || !ready[i]) return;
    (l.kind === 'markers' ? markers : particles).push(i);
  });
  const n = particles.length;
  return {
    particles: particles.map((i, k) => ({ i, phase: n === 1 ? 'only' : k === 0 ? 'first' : k === n - 1 ? 'last' : 'mid' })),
    markers,
  };
}

/** Shows or hides layer i; false when there is no such layer. */
export function toggleLayer(set, i) {
  if (!set || !set.layers[i]) return false;
  set.layers[i].visible = !set.layers[i].visible;
  return true;
}

/** Moves layer i one place back (-1) or front (+1) in the list; false when it
 *  cannot move. Returns the new index otherwise. */
export function moveLayer(set, i, dir) {
  if (!set || !set.layers[i]) return false;
  const j = i + (dir > 0 ? 1 : -1);
  if (j < 0 || j >= set.layers.length) return false;
  const l = set.layers;
  [l[i], l[j]] = [l[j], l[i]];
  return j;
}

/** The layers on page `page` of the wrist menu (PER_PAGE a page):
 *  {first, items: [{i, name, visible, kind}], pages, page}. */
export function menuPage(set, page = 0) {
  const n = set ? set.layers.length : 0;
  const pages = Math.max(1, Math.ceil(n / PER_PAGE));
  const p = ((page % pages) + pages) % pages;
  const first = p * PER_PAGE;
  const items = [];
  for (let i = first; i < Math.min(n, first + PER_PAGE); i++) {
    const l = set.layers[i];
    items.push({ i, name: l.name, visible: l.visible, kind: l.kind });
  }
  return { first, items, pages, page: p };
}

/** The line a layer has on the Components page: what it draws and how. */
export function layerNote(layer, entry) {
  if (!entry || entry.error) return entry && entry.error ? `not drawn: ${entry.error}` : 'loading…';
  if (!entry.sample) return 'loading…';
  const rows = (n) => (n >= 1e6 ? `${(n / 1e6).toFixed(2)} M` : n >= 1e3 ? `${(n / 1e3).toFixed(1)} k` : String(n));
  const cmap = typeof layer.colormap === 'string' ? layer.colormap : 'custom map';
  const total = entry.sample.totalRows;
  if (layer.kind === 'markers') {
    return `${rows(entry.sample.count)} markers by ${entry.sizeField || 'one size'}${layer.marker.colour ? '' : `, ${cmap} by mass`}`;
  }
  const how = entry.sample.colourField ? `${cmap} by ${entry.sample.colourField}` : `${cmap}, one colour`;
  const drawn = entry.drawn != null ? `${rows(entry.drawn)} drawn of ` : '';
  return `${drawn}${rows(entry.sample.count)} sampled (${rows(total)}), ${how}${layer.composite === 'absorption' ? ', absorption drawn as light' : ''}`;
}
