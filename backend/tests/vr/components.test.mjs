// Several particle components of a snapshot in the headset (issue #662): the
// desktop's layer set read by the page, the budget shared by the layers, the
// common box their crops and selections are fractions of, the markers sized
// as the backend's, the shared splat target's draw order, the wrist menu's
// Components page (show, hide, reorder) and the link's &layers= (node --test).
import test from 'node:test';
import assert from 'node:assert/strict';
import * as CP from '../../app/static/vr/js/components.js';
import * as HM from '../../app/static/vr/js/hand-menu.js';
import { parsePairing, PAIRING_KEYS } from '../../app/static/vr/js/pairing.js';

// As src/app/ParticleLayers.h LayerSet::toSession writes one (synthetic).
const SESSION = {
  version: 1, gamma: 1.2,
  layers: [
    { name: 'Gas', reference: '/d/snap_010.hdf5::gadget-type=0', kind: 'particles', colormap: 'afmhot', scale: 'log',
      composite: 'emission', intensity: 1, opacity: 1, visible: true, quantity_field: 'Temperature', quantity_log: true },
    { name: 'Dark matter', reference: '/d/snap_010.hdf5::gadget-type=1', kind: 'particles',
      colormap: [[0, 0, 0, 0], [0.5, 0.18, 0.26, 0.5], [1, 0.82, 0.88, 1]], scale: 'log', composite: 'emission',
      intensity: 0.8, opacity: 1, visible: true },
    { name: 'Stars', reference: '/d/snap_010.hdf5::gadget-type=4', kind: 'particles', colormap: 'Inferno', visible: false },
    { name: 'Black holes', reference: '/d/snap_010.hdf5::gadget-type=5', kind: 'markers',
      marker: { min_px: 3, max_px: 16, style: 'ring', colour: null, opacity: 0.8 } },
  ],
};

test('the layer set is read as the desktop writes it, tolerantly', () => {
  const set = CP.parseLayerSet(JSON.stringify(SESSION));
  assert.equal(set.layers.length, 4);
  assert.equal(set.gamma, 1.2);
  const [gas, dm, stars, bh] = set.layers;
  assert.equal(gas.colormap, 'afmhot');
  assert.equal(gas.quantityField, 'Temperature');
  assert.equal(gas.quantityLog, true);
  assert.deepEqual(dm.colormap[1], [0.5, 0.18, 0.26, 0.5]);
  assert.equal(dm.intensity, 0.8);
  assert.equal(stars.visible, false);
  assert.equal(bh.kind, 'markers');
  assert.equal(bh.marker.style, 'ring');
  assert.equal(bh.marker.colour, null);
  // A layer without a reference is dropped, a repeated one kept once, bad
  // style values take the backend's defaults, the list is cut at 16.
  const messy = { layers: [{ name: 'x' }, SESSION.layers[0], SESSION.layers[0],
    { reference: 'a::gadget-type=2', colormap: [[0, 1]], scale: 'cubic', intensity: 'lots', marker: { min_px: 20, max_px: 4 } }] };
  const m = CP.parseLayerSet(messy);
  assert.equal(m.layers.length, 2);
  assert.equal(m.layers[1].colormap, 'Inferno');
  assert.equal(m.layers[1].scale, 'log');
  assert.equal(m.layers[1].intensity, 1);
  assert.ok(m.layers[1].marker.maxPx >= m.layers[1].marker.minPx);
  const many = { layers: Array.from({ length: 20 }, (_, i) => ({ reference: `s::gadget-type=${i}` })) };
  assert.equal(CP.parseLayerSet(many).layers.length, CP.MAX_LAYERS);
  for (const bad of ['', 'not json', '{}', '{"layers": []}', null, 42]) assert.equal(CP.parseLayerSet(bad), null);
  // One layer is the page's single table: not drawn as components.
  assert.equal(CP.drawsComponents(CP.parseLayerSet({ layers: [SESSION.layers[0]] })), false);
  assert.equal(CP.drawsComponents(set), true);
});

test('the set written back reads the same (a reload draws the same layers)', () => {
  const set = CP.parseLayerSet(SESSION);
  set.layers[0].visible = false;
  const again = CP.parseLayerSet(CP.layerSetText(set));
  assert.deepEqual(again, set);
});

test('the budget is shared by the particle layers; markers get their own few rows', () => {
  const set = CP.parseLayerSet(SESSION);
  const rows = CP.layerRows(1_000_000, set.layers);
  assert.deepEqual(rows, [333_333, 333_333, 333_333, CP.MARKER_ROWS]);
  // Never below the floor, however many layers.
  assert.deepEqual(CP.layerRows(30_000, set.layers).slice(0, 3), [CP.MIN_LAYER_ROWS, CP.MIN_LAYER_ROWS, CP.MIN_LAYER_ROWS]);
});

test('a layer\'s share is read from the budget when its request is made, whatever the order', async () => {
  const set = CP.parseLayerSet(SESSION);
  const gas = set.layers[0], bh = set.layers[3];
  assert.equal(CP.layerShare(1_000_000, set.layers, gas), 333_333);
  CP.moveLayer(set, 0, +1);                      // reordered while sampling: the share follows the layer
  assert.equal(CP.layerShare(1_000_000, set.layers, gas), 333_333);
  assert.equal(CP.layerShare(1_000_000, set.layers, bh), CP.MARKER_ROWS);
  assert.equal(CP.layerShare(1_000_000, set.layers, { kind: 'points' }), 0);
  // The page's sampler reads the share after the open's awaits, so a budget
  // lowered while the layers open reaches the late initial request too.
  const src = (await import('node:fs')).readFileSync(new URL('../../app/static/vr/js/layers.js', import.meta.url), 'utf8');
  const fn = src.slice(src.indexOf('async function sampleLayer('), src.indexOf('async function sampleComponents('));
  const share = fn.indexOf('CP.layerShare(L.s.budgetRows');
  assert.ok(share > 0 && share < fn.indexOf('await '), 'the share is taken before the request, after the open');
  assert.ok(!/layerRows\(L\.s\.budgetRows/.test(src.slice(src.indexOf('async function openComponents('))
    .slice(0, 2000)), 'the open captures no budget before its awaits');
});

test('the governor\'s rows are shared in proportion; hidden layers draw nothing', () => {
  const kinds = ['particles', 'particles', 'particles', 'markers'];
  const counts = [300_000, 100_000, 200_000, 12];
  const visible = [true, true, false, true];
  assert.equal(CP.visibleRows(counts, visible, kinds), 400_000);
  // The headset's 200 k splats: half of each visible particle layer.
  assert.deepEqual(CP.drawShares(200_000, counts, visible, kinds), [150_000, 50_000, 0, 12]);
  // More room than rows: each its whole sample, never more.
  assert.deepEqual(CP.drawShares(1e9, counts, visible, kinds), [300_000, 100_000, 0, 12]);
  // The fill-rate budget holds when a layer is shown again: the same total.
  const shown = [true, true, true, true];
  const s = CP.drawShares(200_000, counts, shown, kinds);
  assert.ok(Math.abs(s[0] + s[1] + s[2] - 200_000) <= 2);
});

test('every layer sits in one model space: the union of their bounds', () => {
  const gas = [0, 10, 0, 10, 0, 10], stars = [4, 6, 4, 6, 4, 6], dm = [-5, 15, 0, 10, 2, 8];
  const common = CP.unionBounds([gas, null, stars, dm]);
  assert.deepEqual(common, [-5, 15, 0, 10, 0, 10]);
  const box = CP.layerBox({ centre: [5, 5, 5], side: 20, extent: [1, 0.5, 0.5] }, stars);
  assert.deepEqual(box.lo, [4, 4, 4]);
  assert.deepEqual(box.hi, [6, 6, 6]);
  assert.equal(box.side, 20);
  // A crop of the common box's middle third in x, in the stars' own fractions:
  // x from 1.667 to 8.333 covers all of 4..6.
  const crop = CP.boxFor({ min: [1 / 3, 0, 0], max: [2 / 3, 1, 1] }, common, stars);
  assert.ok(crop.min[0] < 0 && crop.max[0] > 1);
  // The right half of the common box (x >= 5) in the stars' fractions: 0.5..
  const half = CP.boxFor({ min: [0.5, 0, 0], max: [1, 1, 1] }, common, stars);
  assert.ok(Math.abs(half.min[0] - 0.5) < 1e-12);
  assert.equal(CP.boxFor(null, common, stars), null);
  // A flat layer (one plane) is wholly in or out.
  const flat = CP.boxFor({ min: [0, 0, 0.9], max: [1, 1, 1] }, common, [0, 1, 0, 1, 5, 5]);
  assert.ok(flat.min[2] > flat.max[2], 'outside: nothing passes');
});

test('markers: sized by their mass column, coloured by it unless one colour is set', () => {
  const set = CP.parseLayerSet(SESSION);
  const bh = set.layers[3];
  const fields = ['x', 'y', 'z', 'Mass', 'BH_Mass', 'BH_Mdot'];
  // The backend's order: BH_Mass before Mass.
  assert.deepEqual(CP.sampleRequest(bh, fields), { colorField: 'BH_Mass', colorLog: true, sizeField: 'BH_Mass' });
  bh.marker.colour = [1, 0, 0];
  assert.equal(CP.sampleRequest(bh, fields).colorField, null);
  assert.equal(CP.massField(['x', 'y']), null);
  // The desktop's pixels for a picture about 1080 high, kept in share of the view.
  assert.deepEqual(CP.markerPx(bh.marker, 2160), { minPx: 6, maxPx: 32 });
  // A particle layer: its quantity when the table has it, else one colour.
  assert.deepEqual(CP.sampleRequest(set.layers[0], ['Temperature']), { colorField: 'Temperature', colorLog: true, sizeField: null });
  assert.deepEqual(CP.sampleRequest(set.layers[0], ['Density']), { colorField: null, colorLog: false, sizeField: null });
});

test('a quantity\'s hue runs from the hue foot of the map up, over its window', () => {
  const layer = { hueFoot: 0.3, quantityRange: null };
  const [lo, hi] = CP.quantityCodes(layer, [4, 8], true);
  assert.equal(hi, 1);
  // Code 0 (the window's bottom) lands at 0.3 of the map.
  assert.ok(Math.abs((0 - lo) / (hi - lo) - 0.3) < 1e-12);
  // A fixed window [1e5, 1e7] K over a log range 4..8: codes 0.25..0.75.
  const [lo2, hi2] = CP.quantityCodes({ hueFoot: 0, quantityRange: [1e5, 1e7] }, [4, 8], true);
  assert.ok(Math.abs(lo2 - 0.25) < 1e-12 && Math.abs(hi2 - 0.75) < 1e-12);
});

test('colour tables: control points as the backend interpolates them', () => {
  const t = CP.tableFromPoints([[0, 0, 0, 0], [1, 1, 0.5, 0]]);
  assert.deepEqual([...t.slice(0, 4)], [0, 0, 0, 255]);
  assert.deepEqual([...t.slice(255 * 4, 256 * 4)], [255, 128, 0, 255]);
  assert.deepEqual(CP.tableColour(t, 1), [1, 128 / 255, 0]);
  const rows = Array.from({ length: 256 }, (_, i) => [i / 255, 0, 1]);
  const r = CP.tableFromRows(rows);
  assert.equal(r[255 * 4], 255);
  assert.equal(CP.tableFromRows(rows.slice(1)), null);
});

test('one float target: the first visible layer clears it, the last resolves it, markers after', () => {
  const set = CP.parseLayerSet(SESSION);
  const plan = CP.drawPlan(set.layers, [true, true, true, true]);
  // Stars hidden: gas first, dark matter last; the black holes over the light.
  assert.deepEqual(plan.particles, [{ i: 0, phase: 'first' }, { i: 1, phase: 'last' }]);
  assert.deepEqual(plan.markers, [3]);
  set.layers[1].visible = false;
  assert.deepEqual(CP.drawPlan(set.layers, [true, true, true, true]).particles, [{ i: 0, phase: 'only' }]);
  set.layers[2].visible = true;
  set.layers[1].visible = true;
  assert.deepEqual(CP.drawPlan(set.layers, [true, true, true, true]).particles.map((p) => p.phase), ['first', 'mid', 'last']);
  // A layer still loading is skipped, not drawn empty.
  assert.deepEqual(CP.drawPlan(set.layers, [false, true, true, true]).particles.map((p) => p.i), [1, 2]);
});

test('the wrist menu shows, hides and reorders the layers', () => {
  const set = CP.parseLayerSet(SESSION);
  assert.ok(CP.toggleLayer(set, 2));
  assert.equal(set.layers[2].visible, true);
  assert.equal(CP.moveLayer(set, 0, -1), false, 'the first cannot go further back');
  assert.equal(CP.moveLayer(set, 0, +1), 1);
  assert.deepEqual(set.layers.map((l) => l.name), ['Dark matter', 'Gas', 'Stars', 'Black holes']);
  assert.equal(CP.moveLayer(set, 3, +1), false);
  assert.equal(CP.toggleLayer(set, 9), false);

  // The Components page: a row a layer, Show, Back and Front never greyed,
  // so each row keeps its note; Display's colour rows greyed with the reason.
  const ctx = HM.defaultContext();
  ctx.kind = 'points';
  ctx.comp = { ...CP.menuPage(set, 0), count: set.layers.length };
  const spec = HM.pageSpec('comp', ctx);
  assert.deepEqual(spec.rows.slice(0, 4).map((r) => r[1]), ['Dark matter', 'Gas', 'Stars', '◆ Black holes']);
  for (const id of ['comp-vis:0', 'comp-back:0', 'comp-front:3', 'comp-vis:3', 'comp-back']) {
    const w = HM.widgetById(spec.widgets, id);
    assert.ok(w && !w.disabled, id);
  }
  assert.equal(HM.widgetById(spec.widgets, 'comp-more'), null, 'four layers: one page');
  const display = HM.pageSpec('display', ctx);
  assert.ok(HM.widgetById(display.widgets, 'comp-page'));
  assert.equal(HM.widgetById(display.widgets, 'pt-data'), null);
  assert.equal(HM.widgetById(display.widgets, 'pt-log').disabled, HM.WHY.perComponent);
  assert.ok(display.widgets.filter((w) => w.kind === 'swatch').every((w) => w.disabled === HM.WHY.perComponent));
  assert.ok(!HM.widgetById(display.widgets, 'pt-intensity').disabled || ctx.pts.style === 'points');
  // Two presses from opening on Display, as Data is.
  assert.equal(HM.pressesTo('comp-vis:1', 'display', ctx), 2);
  assert.equal(HM.SUB_PAGES.comp, 'display');

  // Seven layers: two pages, More layers on the first.
  const seven = CP.parseLayerSet({ layers: Array.from({ length: 7 }, (_, i) => ({ name: `L${i}`, reference: `s::gadget-type=${i % 6}${i}` })) });
  const p1 = CP.menuPage(seven, 1);
  assert.deepEqual(p1.items.map((it) => it.i), [5, 6]);
  assert.equal(p1.pages, 2);
  assert.equal(CP.menuPage(seven, 2).page, 0, 'pages wrap');
  const ctx7 = { ...ctx, comp: { ...CP.menuPage(seven, 0), count: 7 } };
  assert.ok(HM.widgetById(HM.pageSpec('comp', ctx7).widgets, 'comp-more'));
  // No components: the page greys all but the way back.
  const none = HM.pageSpec('comp', { ...ctx, comp: null });
  assert.ok(none.widgets.every((w) => (w.id === 'comp-back' ? !w.disabled : w.disabled)));
});

test('the link carries the layer set as &layers= and the page takes it out of the address', () => {
  assert.ok(PAIRING_KEYS.includes('layers'));
  const text = JSON.stringify(SESSION);
  const p = parsePairing(`#token=t&dataset=d1&path=${encodeURIComponent(SESSION.layers[0].reference)}&kind=points&layers=${encodeURIComponent(text)}&x=1`);
  assert.equal(p.layers, text);
  assert.equal(p.rest, 'x=1');
  assert.equal(CP.parseLayerSet(p.layers).layers.length, 4);
});
