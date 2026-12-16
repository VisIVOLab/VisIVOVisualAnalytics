// What the VR page pays to decode a depth payload (issue #953): for each depth
// image of a manifest written by `vr_refinement_tiers.py run --encodings`, every
// layout's bytes ("name~k": the lossy variant of layout "name") are inflated with the page's own `inflate` (refine.js, the
// platform's DecompressionStream), laid back to uint16 samples and turned to
// metres, timed (median of REPEATS, ms), and the samples compared with the
// backend's, bit for bit. Prints {id: {variant: {...}}} as JSON.
//
//   node vr_depth_decode_bench.mjs manifest.json
import fs from 'node:fs';
import { performance } from 'node:perf_hooks';
import * as F from '../backend/app/static/vr/js/refine.js';

const REPEATS = 5;

const u16le = (raw, n) => {                      // as decodeDepth reads the plain layout
  const dv = new DataView(raw.buffer, raw.byteOffset, 2 * n), q = new Uint16Array(n);
  for (let i = 0; i < n; i++) q[i] = dv.getUint16(2 * i, true);
  return q;
};
const planes = (raw, n) => {
  const q = new Uint16Array(n);
  for (let i = 0; i < n; i++) q[i] = (raw[i] << 8) | raw[n + i];
  return q;
};
const unzig = (z) => (z >>> 1) ^ -(z & 1);
/** Samples back from zigzag residuals `z` of a predictor ("left", "up", "med"). */
const predicted = (z, w, h, pred) => {
  const q = new Uint16Array(w * h);
  for (let y = 0; y < h; y++) {
    for (let x = 0; x < w; x++) {
      const i = y * w + x;
      const a = x ? q[i - 1] : 0, b = y ? q[i - w] : 0, c = x && y ? q[i - w - 1] : 0;
      let p;
      if (pred === 'left') p = a;
      else if (pred === 'up') p = b;
      else {
        const lo = Math.min(a, b), hi = Math.max(a, b);
        p = c >= hi ? lo : c <= lo ? hi : a + b - c;
      }
      q[i] = (p + unzig(z[i])) & 0xFFFF;
    }
  }
  return q;
};
const LAYOUTS = {
  raw: (raw, w, h) => u16le(raw, w * h),
  planes: (raw, w, h) => planes(raw, w * h),
  left: (raw, w, h) => predicted(u16le(raw, w * h), w, h, 'left'),
  'left+planes': (raw, w, h) => predicted(planes(raw, w * h), w, h, 'left'),
  'up+planes': (raw, w, h) => predicted(planes(raw, w * h), w, h, 'up'),
  'med+planes': (raw, w, h) => predicted(planes(raw, w * h), w, h, 'med'),
};
const median = (a) => a.sort((x, y) => x - y)[a.length >> 1];

/** Samples to metres, the loop of `decodeDepth`. */
const metres = (q, zNear, zFar) => {
  const out = new Float32Array(q.length), k = (zFar - zNear) / 65534;
  for (let i = 0; i < q.length; i++) out[i] = q[i] === 0 ? 0 : zNear + (q[i] - 1) * k;
  return out;
};

const manifest = JSON.parse(fs.readFileSync(process.argv[2], 'utf8'));
const out = {};
for (const e of manifest) {
  out[e.id] = {};
  for (const [name, { path, ref: refPath }] of Object.entries(e.variants)) {
    const ref = new Uint16Array(new Uint8Array(fs.readFileSync(refPath)).buffer.slice(0));
    const bytes = new Uint8Array(fs.readFileSync(path));
    const tIn = [], tUn = [], tFl = [];
    let q = null;
    for (let r = 0; r < REPEATS; r++) {
      let t = performance.now();
      const raw = await F.inflate(bytes);
      tIn.push(performance.now() - t);
      t = performance.now();
      q = LAYOUTS[name.split('~')[0]](raw, e.width, e.height);
      tUn.push(performance.now() - t);
      t = performance.now();
      metres(q, 0.5, 2.0);
      tFl.push(performance.now() - t);
    }
    out[e.id][name] = {
      inflate_ms: median(tIn), unfilter_ms: median(tUn), float_ms: median(tFl),
      identical: q.length === ref.length && q.every((v, i) => v === ref[i]),
    };
  }
}
process.stdout.write(JSON.stringify(out));
