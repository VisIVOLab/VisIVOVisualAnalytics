// Unit tests of the refinement logic (issue #170): node --test backend/tests/vr/refine.test.mjs
import test from 'node:test';
import assert from 'node:assert/strict';
import { deflateSync } from 'node:zlib';
import * as F from '../../app/static/vr/js/refine.js';
import * as M from '../../app/static/vr/js/mat4.js';
import { colormapTable } from '../../app/static/vr/js/colormaps.js';

const close = (a, b, eps = 1e-6) => assert.ok(Math.abs(a - b) <= eps, `${a} != ${b} (eps ${eps})`);

/** A VXR1 message as the backend builds it (_stereo.XRFrame.to_bytes). */
function vxr1(header, color, depth) {
  const h = structuredClone(header);
  h.color = { ...h.color, offset: 0, length: color.length };
  if (depth) h.depth = { ...h.depth, offset: color.length, length: depth.length };
  const blob = new TextEncoder().encode(JSON.stringify(h));
  const out = new Uint8Array(8 + blob.length + color.length + (depth ? depth.length : 0));
  out.set([0x56, 0x58, 0x52, 0x31]);
  new DataView(out.buffer).setUint32(4, blob.length, true);
  out.set(blob, 8);
  out.set(color, 8 + blob.length);
  if (depth) out.set(depth, 8 + blob.length + color.length);
  return out.buffer;
}

test('a VXR1 message gives back its header and payloads', () => {
  const color = new Uint8Array([0xff, 0xd8, 1, 2, 3]);
  const depth = new Uint8Array([9, 8, 7]);
  const buf = vxr1({ v: 1, pose_id: 42, color: { format: 'jpeg', width: 4, height: 2 },
    depth: { format: 'u16-zlib', width: 2, height: 1, z_near: 0.5, z_far: 1 } }, color, depth);
  assert.ok(F.isVXR1(buf));
  const p = F.parseVXR1(buf);
  assert.equal(p.header.pose_id, 42);
  assert.deepEqual([...p.color], [...color]);
  assert.deepEqual([...p.depth], [...depth]);
  const none = F.parseVXR1(vxr1({ v: 1, pose_id: 1, color: { format: 'jpeg' }, depth: null }, color, null));
  assert.equal(none.depth, null);
});

test('a mono JPEG is not a stereo frame, and a truncated frame is refused', () => {
  assert.equal(F.isVXR1(new Uint8Array([0xff, 0xd8, 0xff, 0xe0, 0, 0, 0, 0]).buffer), false);
  assert.throws(() => F.parseVXR1(new Uint8Array([0xff, 0xd8, 0xff, 0xe0, 0, 0, 0, 0]).buffer));
  const buf = vxr1({ v: 1, pose_id: 1, color: { format: 'jpeg' }, depth: null }, new Uint8Array(10), null);
  assert.throws(() => F.parseVXR1(buf.slice(0, buf.byteLength - 3)), /past the message/);
});

test('the depth payload inflates and decodes as the backend encodes it', async () => {
  // _stereo.encode_depth: 0 = no sample, else 1 + round((d - z0) / (z1 - z0) * 65534)
  const z0 = 0.42, z1 = 1.37;
  const want = [0, z0, z1, 0.9, 0];
  const q = new Uint16Array(want.map((d) => (d === 0 ? 0 : 1 + Math.round((d - z0) / (z1 - z0) * 65534))));
  const z = deflateSync(Buffer.from(q.buffer));   // little-endian on every platform node runs on
  const raw = await F.inflate(new Uint8Array(z));
  const d = F.decodeDepth(raw, 5, 1, z0, z1);
  want.forEach((w, i) => close(d[i], w, (z1 - z0) / 65534));
  assert.equal(d[0], 0);
  assert.throws(() => F.decodeDepth(raw, 6, 1, z0, z1));
});

const view = (yawDeg, x = 0, y = 0, z = 0) =>
  M.invert(M.multiply(M.translation(x, y, z), M.rotation([0, 1, 0], yawDeg * Math.PI / 180)));

test('the pose delta measures the eye relative to the cube, in degrees and metres', () => {
  const model = M.multiply(M.translation(0, 1.5, -0.8), M.scaling(0.5));
  const a = M.multiply(view(0), model), b = M.multiply(view(3, 0.02, 0, 0), model);
  const d = F.poseDelta(a, b);
  close(d.angleDeg, 3, 1e-3);
  close(d.metres, 0.02, 1e-5);
  // Moving the cube with the hand is the same motion as moving the head.
  const moved = M.multiply(M.translation(-0.02, 0, 0), model);
  close(F.poseDelta(a, M.multiply(view(0), moved)).metres, 0.02, 1e-5);
  // A uniform scale of the cube, the eye fixed, moves the eye in the cube.
  const big = M.multiply(M.translation(0, 1.5, -0.8), M.scaling(1.0));
  assert.ok(F.poseDelta(a, M.multiply(view(0), big)).metres > 0.1);
});

test('the motion detector: moving, then slow, then still, and back to moving at once', () => {
  const det = new F.MotionDetector();
  const model = M.translation(0, 0, -1);
  let t = 0, yaw = 0;
  const run = (degS, ms) => {
    let s;
    for (let k = 0; k < ms / 11; k++) { t += 11; yaw += degS * 0.011; s = det.push(t, M.multiply(view(yaw), model)); }
    return s;
  };
  assert.equal(run(120, 300), 'moving');
  assert.equal(run(8, 400), 'slow');
  assert.equal(det.stoppedAt !== null, true);
  const stop = det.stoppedAt;
  assert.equal(run(0.5, 400), 'still');
  assert.equal(run(2.5, 100), 'still');           // hysteresis: jitter does not leave still
  assert.equal(run(200, 60), 'moving');           // a head turn: at once (within the smoothing)
  assert.equal(det.stoppedAt, stop);
  run(0, 400);
  assert.ok(det.stoppedAt > stop);
});

test('a pause in the frames starts the detector over, as moving', () => {
  const det = new F.MotionDetector();
  const a = M.translation(0, 0, -1);
  for (let t = 0; t < 500; t += 11) det.push(t, a);
  assert.equal(det.state, 'still');
  det.push(2000, a);
  assert.equal(det.state, 'moving');
});

test('the pose book: a frame answers its pose and every older one', () => {
  const b = new F.PoseBook();
  const ids = [1, 2, 3, 4].map((k) => b.add({ tSent: k * 10 }));
  assert.deepEqual(ids, [1, 2, 3, 4]);
  assert.equal(b.outstanding(45, 500), 4);
  assert.equal(b.take(3).tSent, 30);
  assert.equal(b.skipped, 2);
  assert.equal(b.take(2), null);                  // merged into 3 by the backend
  assert.equal(b.outstanding(45, 500), 1);
  assert.equal(b.outstanding(1000, 500), 0);      // timed out
});

test('reprojection: a still pose maps every pixel onto itself', () => {
  const proj = M.perspective(1.6, 1.2, 0.05, 50);
  const v = view(10, 0.1, 1.6, 0.3), model = M.multiply(M.translation(0, 1.5, -0.7), M.scaling(0.6));
  const E = F.reprojectionMatrix(v, model, v, model);
  const ndc = F.reprojectPixel(M.invert(proj), E, proj, 0.3, 0.8, 0.9);
  close(ndc[0], 0.3 * 2 - 1, 1e-4);
  close(ndc[1], 1 - 0.8 * 2, 1e-4);
});

test('reprojection with depth puts a world point where the current eye sees it', () => {
  const proj = M.perspective(1.6, 1, 0.05, 50);
  const model = M.multiply(M.translation(0, 0, -1), M.scaling(0.5));
  const vf = view(0), vn = view(4, 0.03, 0.01, 0);      // head turned 4 deg and moved 3 cm
  const pModel = [0.1, -0.05, 0.2];                       // a point of the cube
  const eyeF = M.transformPoint(M.multiply(vf, model), pModel);
  const ndcF = M.transformPoint(proj, eyeF);
  const u = (ndcF[0] + 1) / 2, v = (1 - ndcF[1]) / 2;
  const E = F.reprojectionMatrix(vf, model, vn, model);
  const got = F.reprojectPixel(M.invert(proj), E, proj, u, v, -eyeF[2]);
  const want = M.transformPoint(M.multiply(proj, M.multiply(vn, model)), pModel);
  close(got[0], want[0], 1e-4);
  close(got[1], want[1], 1e-4);
  // Without the depth (a plane through the cube's centre) the point lands
  // elsewhere: the parallax that depth reprojection removes.
  const plane = F.reprojectPixel(M.invert(proj), E, proj, u, v, F.centreDistance(vf, model));
  // 3 cm * (1/0.9 - 1/1.0) m^-1 = 3.3 mrad, about 0.003 in NDC here.
  assert.ok(Math.hypot(plane[0] - want[0], plane[1] - want[1]) > 2e-3);
  // A pure head turn needs no depth: any distance lands on the same pixel.
  const turn = F.reprojectionMatrix(vf, model, view(4), model);
  const a = F.reprojectPixel(M.invert(proj), turn, proj, u, v, 0.3);
  const b = F.reprojectPixel(M.invert(proj), turn, proj, u, v, 3);
  close(a[0], b[0], 1e-4);
  close(a[1], b[1], 1e-4);
});

test('reprojection follows the cube when it is grabbed', () => {
  const proj = M.perspective(1.6, 1, 0.05, 50);
  const mf = M.multiply(M.translation(0, 0, -1), M.scaling(0.5));
  const mn = M.multiply(M.translation(0.05, 0, -1), M.multiply(M.rotation([0, 1, 0], 0.05), M.scaling(0.55)));
  const v = view(0);
  const pModel = [-0.2, 0.1, 0.1];
  const eyeF = M.transformPoint(M.multiply(v, mf), pModel);
  const ndcF = M.transformPoint(proj, eyeF);
  const got = F.reprojectPixel(M.invert(proj), F.reprojectionMatrix(v, mf, v, mn), proj,
    (ndcF[0] + 1) / 2, (1 - ndcF[1]) / 2, -eyeF[2]);
  const want = M.transformPoint(M.multiply(proj, M.multiply(v, mn)), pModel);
  close(got[0], want[0], 1e-4);
  close(got[1], want[1], 1e-4);
});

test('a frame is shown only while the view is not moving and its pose is near', () => {
  const model = M.translation(0, 0, -1);
  const a = M.multiply(view(0), model);
  assert.ok(F.frameUsable(a, M.multiply(view(2, 0.01), model), 'still'));
  assert.ok(!F.frameUsable(a, M.multiply(view(2, 0.01), model), 'moving'));
  assert.ok(!F.frameUsable(a, M.multiply(view(8), model), 'slow'));
  assert.ok(!F.frameUsable(a, M.multiply(view(0, 0.05), model), 'slow'));
  assert.ok(F.poseChanged(null, a));
  assert.ok(!F.poseChanged(a, M.multiply(view(0.1), model), 0.2, 0.0015));
  assert.ok(F.poseChanged(a, M.multiply(view(0.5), model), 0.2, 0.0015));
});

test('the fade moves toward the frame while it may be shown, faster out', () => {
  let w = 0;
  for (let i = 0; i < 6; i++) w = F.fadeStep(w, true, 11);
  close(w, 66 / 120, 1e-9);
  w = F.fadeStep(w, true, 1000);
  assert.equal(w, 1);
  w = F.fadeStep(w, false, 30);
  close(w, 0.5, 1e-9);
  assert.equal(F.fadeStep(w, false, 100), 0);
});

test('the transfer function sent is the page\'s mapping on the full cube\'s values', () => {
  const lut = colormapTable('viridis');
  const p = { thrNorm: 0.1, cmaxNorm: 0.6, gamma: 0.5, opacity: 0.4, mode: 0, lo: -2, hi: 18, factors: [2, 2, 2], lut };
  const tf = F.transferFunction(p, 16);
  assert.equal(tf.type, 'set_transfer_functions');
  assert.equal(tf.blend_mode, 0);
  const xs = tf.opacity.map((q) => q[0]);
  assert.deepEqual(xs, [...xs].sort((a, b) => a - b));
  // Transparent below the threshold (data -2 + 0.1 * 20 = 0), drawn from it on.
  assert.equal(tf.opacity[0][1], 0);
  close(tf.opacity[0][0], 0, 1e-4);
  close(tf.opacity[1][0], 0, 1e-9);
  // At the threshold: per full voxel, the page's 0.04 term over a block of 2.
  close(tf.opacity[1][1], 1 - Math.exp(-0.4 * 0.04 / 2), 1e-9);
  // The colour maximum: the top of the map, full opacity term.
  const last = tf.color[tf.color.length - 1];
  close(last[0], -2 + 0.6 * 20, 1e-9);
  close(last[1], lut[255 * 4] / 255, 1e-9);
  close(tf.opacity[tf.opacity.length - 1][1], 1 - Math.exp(-0.4 * 1.04 / 2), 1e-9);
  // sqrt stretch: the map's middle at a quarter of the range above the threshold.
  const mid = tf.color[8];
  close(mid[0], -2 + (0.1 + 0.25 * 0.5) * 20, 1e-9);
  const mip = F.transferFunction({ ...p, mode: 1 }, 16);
  assert.equal(mip.blend_mode, 1);
  close(mip.opacity[1][1], 0.25, 1e-9);
});

test('the crop is the clipping box, or none for the whole cube', () => {
  assert.deepEqual(F.cropBox({ min: [0, 0, 0], max: [1, 1, 1] }), { type: 'set_crop', box: null });
  assert.deepEqual(F.cropBox({ min: [0, 0, 0.4], max: [1, 1, 0.6] }).box, { min: [0, 0, 0.4], max: [1, 1, 0.6] });
});

test('rolling statistics: quantiles and a rate', () => {
  const r = new F.Rolling(10);
  for (let i = 0; i < 20; i++) r.push(i * 25);
  assert.equal(r.length, 10);
  close(r.rate(475, 2000), 40, 1e-9);
  assert.equal(r.quantile(0.5), 375);
});

test('a page drawn under 4 frames a second still reaches still; a real pause starts over', () => {
  const det = new F.MotionDetector();
  const a = M.translation(0, 0, -1);
  let t = 0;
  for (let k = 0; k < 6; k++) { t += 300; det.push(t, a); }
  assert.equal(det.state, 'still');
  det.push(t + 3000, a);                          // ten intervals: a pause
  assert.equal(det.state, 'moving');
});

test('a clipping box the backend would refuse is named before it is sent', () => {
  assert.equal(F.cropError({ min: [0, 0, 0.4], max: [1, 1, 0.6] }), '');
  assert.match(F.cropError({ min: [0, 0, 0.6], max: [1, 1, 0.4] }), /axis z/);
  assert.match(F.cropError({ min: [0, -0.1, 0], max: [1, 1, 1] }), /axis y/);
  assert.match(F.cropError({ min: [0, NaN, 0], max: [1, 1, 1] }), /finite/);
});

test('refined splat frames: overscan, and whether a warped frame covers the view (#297)', () => {
  const proj = M.perspective(Math.PI / 2, 1, 0.1, 100);
  const eye = { eye: 'left', view: M.identity(), proj, width: 1000, height: 1000 };
  const o = F.overscanEye(eye, 0.06);
  assert.equal(o.width, 1060);
  assert.equal(o.height, 1060);
  assert.ok(Math.abs(o.proj[0] - proj[0] / 1.06) < 1e-6 && Math.abs(o.proj[5] - proj[5] / 1.06) < 1e-6);
  assert.equal(o.proj[10], proj[10], 'depth untouched');
  // The pixel scale P11 x H is kept: splats keep their size in pixels.
  assert.ok(Math.abs(o.proj[5] * o.height - proj[5] * eye.height) < 1e-3 * proj[5] * eye.height);
  const model = M.translation(0, 0, -1.5);
  const frameEye = { view: M.identity(), proj: o.proj };
  const now = (deg, dx = 0) => ({ view: M.multiply(M.rotation([0, 1, 0], deg * Math.PI / 180), M.translation(-dx, 0, 0)), proj });
  const depths = [1.0, 2.0, 1.5];
  // The same pose: an overscanned frame covers; one without a margin does not
  // (its edges sit on the viewport's, none to spare).
  assert.ok(F.coversViewport(frameEye, model, now(0), model, depths));
  assert.ok(!F.coversViewport({ view: M.identity(), proj }, model, now(0), model, depths));
  // A slow turn (1.5 degrees): still covered with the 6 % margin (about 3 degrees here).
  assert.ok(F.coversViewport(frameEye, model, now(1.5), model, depths));
  // A 5 degree turn uncovers an edge strip: the splats must be drawn.
  assert.ok(!F.coversViewport(frameEye, model, now(5), model, depths));
  // A step sideways: near depths shift more (parallax); 10 cm with depths from 1 m uncovers.
  assert.ok(F.coversViewport(frameEye, model, now(0, 0.005), model, depths));
  assert.ok(!F.coversViewport(frameEye, model, now(0, 0.1), model, depths));
  // A bad depth, or a corner behind the eye, never counts as covered.
  assert.ok(!F.coversViewport(frameEye, model, now(0), model, [0]));
  assert.ok(!F.coversViewport(frameEye, model, now(170), model, depths));
});

test('#300: coverage prepared once per shown frame and eye gives the same answers, with no allocation per call', () => {
  const proj = M.perspective(Math.PI / 2, 1, 0.1, 100);
  const o = F.overscanEye({ eye: 'left', view: M.identity(), proj, width: 1000, height: 1000 }, 0.06);
  const model = M.translation(0, 0, -1.5);
  const frameEye = { view: M.identity(), proj: o.proj };
  const depths = [1.0, 2.0, 1.5];
  const prep = F.prepareCover(frameEye, model, depths);
  const s = F.coverScratch();
  let agree = 0;
  for (let deg = -8; deg <= 8; deg += 0.5) {
    for (const dx of [0, 0.004, 0.02, 0.1]) {
      for (const sc of [1, 1.3]) {
        const view = { view: M.multiply(M.rotation([0, 1, 0], deg * Math.PI / 180), M.translation(-dx, 0, 0)), proj };
        const m = M.multiply(model, M.scaling(sc));
        const want = F.coversViewport(frameEye, model, view, m, depths);
        assert.equal(F.coveredBy(prep, view, m, s), want, `${deg} deg, ${dx} m, scale ${sc}`);
        agree += want;
      }
    }
  }
  assert.ok(agree > 10, `${agree} covered poses among the cases`);
  assert.equal(F.prepareCover(frameEye, model, [1, 0]), null, 'a depth not above 0 never covers');
  assert.equal(F.coveredBy(null, { view: M.identity(), proj }, model, s), false);
  assert.equal(M.multiplyInto(new Float32Array(16), M.translation(1, 2, 3), M.scaling(2)).join(),
    M.multiply(M.translation(1, 2, 3), M.scaling(2)).join());

  // The cache: one preparation per shown frame and eye, however many display
  // frames test it; a new frame (refine-gl makes a new object per upload) is prepared again.
  const cache = F.createCoverCache();
  const frame = { rec: { eyes: [frameEye, frameEye], model }, header: { depth: { z_near: 1, z_far: 2 } }, hasDepth: true };
  const now = { view: M.identity(), proj };
  for (let k = 0; k < 50; k++) {
    assert.equal(cache.covers(frame, 0, now, model), true);
    assert.equal(cache.covers(frame, 1, now, model), true);
  }
  assert.equal(cache.prepared, 2);
  const next = { ...frame };
  cache.covers(next, 0, now, model);
  assert.equal(cache.prepared, 3);
  assert.equal(cache.covers(null, 0, now, model), false);
  assert.equal(cache.covers({ rec: { eyes: [] } }, 0, now, model), false);
});

test('#300: an empty depth image (z_near = z_far = 0) is tested at the centre plane the warp draws it at', () => {
  assert.deepEqual(F.coverDepths(null, 1.5), [1.5]);
  assert.deepEqual(F.coverDepths({ z_near: 0, z_far: 0 }, 1.5), [1.5], 'no sample on any ray');
  assert.deepEqual(F.coverDepths({ z_near: 1, z_far: 2 }, 1.5), [1, 2, 1.5]);
  // A particle at the eye (z_near 0, z_far beyond) is not an empty image: never covered.
  assert.deepEqual(F.coverDepths({ z_near: 0, z_far: 2 }, 1.5), [0, 2, 1.5]);
  const proj = M.perspective(Math.PI / 2, 1, 0.1, 100);
  const o = F.overscanEye({ eye: 'left', view: M.identity(), proj, width: 1000, height: 1000 }, 0.06);
  const model = M.translation(0, 0, -1.5);
  const frameEye = { view: M.identity(), proj: o.proj };
  const now = { view: M.identity(), proj };
  const cache = F.createCoverCache();
  // Before #300 the empty image's 0 depths failed the test on every frame:
  // the splats were drawn under the frame, the speed-up lost.
  const empty = { rec: { eyes: [frameEye], model }, header: { depth: { z_near: 0, z_far: 0 } }, hasDepth: true };
  assert.equal(F.coversViewport(frameEye, model, now, model, [0, 0, 1.5]), false);
  assert.equal(cache.covers(empty, 0, now, model), true);
  assert.equal(cache.covers(empty, 1, now, model), true, 'one eye frame serves both');
  // A turn past the margin still uncovers it.
  const turned = { view: M.rotation([0, 1, 0], 5 * Math.PI / 180), proj };
  assert.equal(cache.covers(empty, 0, turned, model), false);
});

test('#300 review: the cover cache keeps one slot per eye index', () => {
  const proj = M.perspective(Math.PI / 2, 1, 0.1, 100);
  const o = F.overscanEye({ eye: 'left', view: M.identity(), proj, width: 1000, height: 1000 }, 0.06);
  const model = M.translation(0, 0, -1.5);
  const left = { view: M.identity(), proj: o.proj };
  const right = { view: M.translation(-0.5, 0, 0), proj: o.proj };   // far apart: only its own eye covers
  const frame = { rec: { eyes: [left, right, left], model }, header: { depth: { z_near: 1, z_far: 2 } }, hasDepth: true };
  const cache = F.createCoverCache();
  const atLeft = { view: M.identity(), proj };
  const atRight = { view: M.translation(-0.5, 0, 0), proj };
  for (let k = 0; k < 3; k++) {
    assert.equal(cache.covers(frame, 0, atLeft, model), true);
    assert.equal(cache.covers(frame, 1, atRight, model), true);
    assert.equal(cache.covers(frame, 2, atLeft, model), true, 'eye 2 is its own slot, not eye 1\'s');
    assert.equal(cache.covers(frame, 1, atLeft, model), false);
  }
  assert.equal(cache.prepared, 3, 'one preparation per eye index');
});

test('an out-of-core frame says its levels, blocks and bytes read (#895)', () => {
  // The header's volume of a frame drawn from blocks, and of the whole level (older backend).
  const blocks = { out_of_core: true, level: 0, levels: 4, level_range: [0, 2], blocks: 6, bytes_read: 12_345_678, refining: true };
  assert.deepEqual(F.outOfCoreSummary(blocks), { level: 0, level_max: 2, blocks: 6, bytes_read: 12_345_678, refining: true });
  assert.equal(F.outOfCoreHud(blocks), '  pyramid level 0-2, 6 blocks, read 12.3 MB (loading)');
  assert.equal(F.outOfCoreHud({ out_of_core: true, level: 1, levels: 3 }), '  pyramid level 1');
  assert.equal(F.outOfCoreSummary(null), null);
  assert.equal(F.outOfCoreHud(null), '');
  assert.ok(F.MAX_REFINE_ASKS > 0);
});

test('the count of poses asked again starts over when the head moves to a new pose (#895)', () => {
  const view = (x) => M.translation(x, 0, 0);
  const a = view(0);
  let r = F.refineAsksFor(7, null, a);                      // nothing asked yet: a new pose
  assert.equal(r.asks, 0);
  assert.ok(r.base);
  r = F.refineAsksFor(39, r.base, a);                       // the same pose again: kept
  assert.equal(r.asks, 39);
  const moved = view(0.5);
  assert.equal(F.refineAsksFor(40, r.base, moved).asks, 0);  // moved: a fresh allowance
});

// ── The ray-traced inset (#896) ─────────────────────────────────────────────

/** A column-major off-axis perspective projection of an eye buffer. */
function perspective(fx, fy, ox = 0, oy = 0, near = 0.05, far = 10) {
  const p = new Float32Array(16);
  p[0] = fx; p[5] = fy; p[8] = ox; p[9] = oy;
  p[10] = -(far + near) / (far - near); p[11] = -1; p[14] = -2 * far * near / (far - near);
  return p;
}

/** The pixel (from the top-left of a W x H buffer) a view-space point lands on. */
function project(p, pt, W, H) {
  const clip = [0, 1, 2, 3].map((r) => p[r] * pt[0] + p[4 + r] * pt[1] + p[8 + r] * pt[2] + p[12 + r]);
  return [(clip[0] / clip[3] + 1) / 2 * W, (1 - clip[1] / clip[3]) / 2 * H];
}

test('the inset projection maps the rectangle onto the whole inset image (#896)', () => {
  const W = 1000, H = 800, P = perspective(1.4, 1.7, 0.05, -0.03);
  const rect = { x: 300, y: 250, w: 400, h: 320 };
  const Q = F.insetProjection(P, rect, W, H);
  for (const pt of [[0, 0, -2], [0.3, -0.2, -3], [-0.5, 0.4, -1.5]]) {
    const [px, py] = project(P, pt, W, H);
    const [qx, qy] = project(Q, pt, rect.w, rect.h);
    assert.ok(Math.abs(qx - (px - rect.x)) < 1e-2, `${qx} ${px - rect.x}`);
    assert.ok(Math.abs(qy - (py - rect.y)) < 1e-2, `${qy} ${py - rect.y}`);
  }
  // The whole buffer as its rectangle changes nothing.
  const same = F.insetProjection(P, { x: 0, y: 0, w: W, h: H }, W, H);
  for (let i = 0; i < 16; i++) assert.ok(Math.abs(same[i] - P[i]) < 1e-6);
  // Depth and w rows are untouched: the depth test of the page still holds.
  for (const i of [2, 3, 6, 7, 10, 11, 14, 15]) assert.equal(Q[i], P[i]);
});

test('the inset rectangle of a header, per eye, and none without one (#896)', () => {
  const h = { tier: 2, inset: { of: { width: 800, height: 600 }, eyes: [{ eye: 'left', x: 10, y: 20, w: 200, h: 150 }, { eye: 'right', x: 30, y: 20, w: 200, h: 150 }] } };
  assert.deepEqual(F.insetRect(h, 0), { x: 10, y: 20, w: 200, h: 150, W: 800, H: 600 });
  assert.equal(F.insetRect(h, 1).x, 30);
  assert.equal(F.insetRect(h, 5).x, 30, 'a missing eye takes the last one');
  assert.equal(F.insetRect({ tier: 1 }, 0), null);
  assert.equal(F.insetRect({ inset: { of: { width: 0, height: 5 }, eyes: [{ x: 0, y: 0, w: 1, h: 1 }] } }, 0), null);
  assert.equal(F.insetRect({ inset: { of: { width: 8, height: 5 }, eyes: [{ x: 0, y: 0, w: 0, h: 1 }] } }, 0), null);
  assert.equal(F.insetRect(null, 0), null);
});

test('the inset is asked only after a still pause, with a settled tier-1 frame on show (#896)', () => {
  const ok = { enabled: true, active: true, paused: false, off: '', motion: 'still', stillForMs: 700, stillMs: 600,
    shown: true, weight: 1, refining: false, pending: false, askedForPose: false };
  assert.equal(F.shouldAskInset(ok), true);
  for (const [k, v] of [['enabled', false], ['active', false], ['paused', true], ['off', 'no volume'], ['motion', 'slow'],
    ['stillForMs', 599], ['shown', false], ['weight', 0.9], ['refining', true], ['pending', true], ['askedForPose', true]]) {
    assert.equal(F.shouldAskInset({ ...ok, [k]: v }), false, k);
  }
});

test('the inset is asked as WebP only when allowed and decodable, and WebP frames decode as WebP (#938)', () => {
  assert.equal(F.insetFormat('auto', true), 'webp');
  assert.equal(F.insetFormat('webp', true), 'webp');
  assert.equal(F.insetFormat('jpeg', true), 'jpeg');
  assert.equal(F.insetFormat('auto', false), 'jpeg');
  assert.equal(F.insetFormat('nonsense', true), 'jpeg');
  assert.equal(F.INSET_DEFAULTS.format, 'auto');
  assert.equal(F.colourMime('webp'), 'image/webp');
  assert.equal(F.colourMime('jpeg'), 'image/jpeg');
  assert.equal(F.colourMime(undefined), 'image/jpeg');
  const canvas = (url) => ({ createElement: () => ({ width: 0, height: 0, toDataURL: () => url }) });
  assert.equal(F.webpDecodable(canvas('data:image/webp;base64,AAAA')), true);
  assert.equal(F.webpDecodable(canvas('data:image/png;base64,AAAA')), false, 'a browser that cannot encode WebP gives a PNG');
  assert.equal(F.webpDecodable({ createElement: () => { throw new Error('no canvas'); } }), false);
  assert.equal(F.webpDecodable(null), false);
});

test('the inset words and numbers for the HUD and the recorder (#896)', () => {
  assert.equal(F.insetLevelText({ level: 0 }), 'full resolution (level 0)');
  assert.equal(F.insetLevelText({ level: 2 }), 'level 2 (CPU budget)');
  assert.equal(F.insetLevelText({}), 'ray-traced');
  assert.equal(F.insetLevelText(null), '');
  const h = { tier: 2, timing_ms: { total: 812 }, inset: { of: { width: 1680, height: 1680 }, eyes: [{ x: 600, y: 600, w: 450, h: 450 }] },
    volume: { level: 0, levels: 4, bytes: 5e8, cached: true, march_ms: [300, 310], region_ms: 120 } };
  assert.deepEqual(F.insetSummary(h), { w: 450, h: 450, level: 0, levels: 4, region_bytes: 5e8, cached: true,
    march_ms: [300, 310], region_ms: 120, server_ms: 812 });
  assert.equal(F.insetSummary({ tier: 1 }), null);
  assert.equal(F.insetSummary(null), null);
});
