// The page's GPU memory count (issue #894): the ledger, the context wrapper,
// and the renderer's capacity and overlay seen through it.
// node --test backend/tests/vr/gpu-mem.test.mjs
import test from 'node:test';
import assert from 'node:assert/strict';
import { GpuLedger, GPU_KINDS, trackGpuMemory, gpuKind, gpuLedger, texelBytes, bufferBytes, sourceSize } from '../../app/static/vr/js/gpu-mem.js';
import { gpuFigures, buildSample } from '../../app/static/vr/js/measure.js';
import { FrameStats } from '../../app/static/vr/js/volume.js';
import { Renderer } from '../../app/static/vr/js/renderer.js';
import { overlayBytes } from '../../app/static/vr/js/overlay.js';
import { planCapacity, textureLimitBytes, capacityBytes, cubeBudget } from '../../app/static/vr/js/quality.js';
import { autoFactors, reducedShape, fitsStore } from '../../app/static/vr/js/volume.js';

/** A WebGL2 stand-in that keeps its bindings, as the browser does: per
 *  texture unit, per buffer target (the element buffer per vertex array),
 *  the renderbuffer; getParameter answers them. Constants are their names. */
function bindingGL() {
  const units = [{}];
  let unit = 0;
  const buffers = {};
  const vaoEl = new Map();
  let vao = null;
  let rb = null;
  let next = 1;
  const calls = {};
  const TEX = { TEXTURE_2D: 'TEXTURE_BINDING_2D', TEXTURE_3D: 'TEXTURE_BINDING_3D', TEXTURE_2D_ARRAY: 'TEXTURE_BINDING_2D_ARRAY',
    TEXTURE_CUBE_MAP: 'TEXTURE_BINDING_CUBE_MAP' };
  const gl = new Proxy({}, {
    get(t, k) {
      if (typeof k !== 'string') return undefined;
      if (Object.prototype.hasOwnProperty.call(t, k)) return t[k];
      if (/^[A-Z0-9_]+$/.test(k)) return k;
      return (...a) => {
        calls[k] = (calls[k] || 0) + 1;
        switch (k) {
          case 'createTexture': case 'createBuffer': case 'createRenderbuffer': case 'createVertexArray':
          case 'createFramebuffer': case 'createProgram': case 'createShader': case 'createQuery':
            return { k, id: next++ };
          case 'activeTexture': unit = Number(String(a[0]).replace('TEXTURE', '')) || 0; units[unit] = units[unit] || {}; return undefined;
          case 'bindTexture': units[unit][TEX[a[0]]] = a[1]; return undefined;
          case 'bindBuffer':
            if (a[0] === 'ELEMENT_ARRAY_BUFFER') { if (vao) vaoEl.set(vao, a[1]); else buffers.ELEMENT_ARRAY_BUFFER = a[1]; } else buffers[a[0]] = a[1];
            return undefined;
          case 'bindVertexArray': vao = a[0]; return undefined;
          case 'bindRenderbuffer': rb = a[1]; return undefined;
          case 'getParameter': {
            const p = a[0];
            if (p === 'MAX_3D_TEXTURE_SIZE') return 2048;
            if (p === 'RENDERBUFFER_BINDING') return rb;
            if (p === 'ELEMENT_ARRAY_BUFFER_BINDING') return vao ? vaoEl.get(vao) || null : buffers.ELEMENT_ARRAY_BUFFER || null;
            if (/_BUFFER_BINDING$/.test(p)) return buffers[p.replace(/_BINDING$/, '')] || null;
            if (/^TEXTURE_BINDING_/.test(p)) return units[unit][p] || null;
            return 0;
          }
          case 'getShaderParameter': case 'getProgramParameter': return a[1] === 'ACTIVE_UNIFORMS' ? 0 : true;
          case 'getAttribLocation': return 0;
          case 'getExtension': return null;
          case 'getError': return 0;
          case 'checkFramebufferStatus': return 'FRAMEBUFFER_COMPLETE';
          case 'isContextLost': return false;
          default: return undefined;
        }
      };
    },
  });
  return { gl, calls };
}

test('the ledger: register, tag, replace, delete, per-kind totals and the peak', () => {
  const L = new GpuLedger();
  const a = {}, b = {}, c = {};
  L.setPart(a, 'TEXTURE_3D:0', 1000);
  assert.deepEqual(L.byKind(), { other: 1000 }, 'untagged counts as other');
  L.kind(a, 'volume');
  assert.deepEqual(L.byKind(), { volume: 1000 }, 'its bytes move with the tag');
  L.kind(b, 'mask');                                    // tagged before its storage
  L.setPart(b, 'TEXTURE_3D:0', 300);
  L.setPart(c, 'data', 50);
  L.kind(c, 'no-such-kind');
  assert.equal(L.total, 1350);
  assert.deepEqual(L.byKind(), { volume: 1000, mask: 300, other: 50 });
  // A part re-specified replaces its bytes, never adds.
  L.setPart(a, 'TEXTURE_3D:0', 400);
  assert.equal(L.total, 750);
  assert.equal(L.peak, 1350, 'the peak stays');
  L.setParts(a, [['TEXTURE_3D:0', 800], ['TEXTURE_3D:1', 100]]);
  assert.equal(L.byKind().volume, 900);
  L.remove(b);
  L.remove(b);                                          // twice: once
  L.remove({});                                         // never seen: nothing
  assert.deepEqual(L.byKind(), { volume: 900, other: 50 });
  assert.equal(L.total, 950);
  assert.equal(L.recs.size, 2);
  // A record's peak starts at the current total and follows the rises only.
  const m = L.mark();
  assert.equal(m.peak, 950);
  L.setPart(c, 'data', 1550);
  L.setPart(c, 'data', 10);
  assert.equal(m.peak, 2450);
  assert.equal(L.peak, 2450);
  L.unmark(m);
  L.setPart(c, 'data', 5000);
  assert.equal(m.peak, 2450, 'no longer updated');
  // Kinds come out in GPU_KINDS order.
  assert.deepEqual(Object.keys(L.byKind()), GPU_KINDS.filter((k) => k in L.byKind()));
});

test('a context loss empties the count; the peaks are kept', () => {
  const L = new GpuLedger();
  const a = {};
  L.kind(a, 'volume');
  L.setPart(a, 'x', 1e6);
  const m = L.mark();
  L.reset();
  assert.equal(L.total, 0);
  assert.deepEqual(L.byKind(), {});
  assert.equal(L.recs.size, 0);
  assert.equal(L.resets, 1);
  assert.equal(L.peak, 1e6);
  assert.equal(m.peak, 1e6);
  L.remove(a);                                          // an object of the lost context: nothing
  assert.equal(L.total, 0);
  assert.deepEqual(L.snapshot(), { bytes: 0, peak: 1e6, objects: 0, kinds: {}, resets: 1 });
});

test('bytes per texel, buffer sizes and source sizes', () => {
  const { gl } = bindingGL();
  assert.equal(texelBytes(gl, 'R8'), 1);
  assert.equal(texelBytes(gl, 'R16F'), 2);
  assert.equal(texelBytes(gl, 'R32F'), 4);
  assert.equal(texelBytes(gl, 'RGBA8'), 4);
  assert.equal(texelBytes(gl, 'RGBA16F'), 8);
  assert.equal(texelBytes(gl, 'RGBA32F'), 16);
  assert.equal(texelBytes(gl, 'RGBA', 'RGBA', 'UNSIGNED_BYTE'), 4, 'unsized: components × type');
  assert.equal(texelBytes(gl, 'RGBA', 'RGBA', 'FLOAT'), 16);
  assert.equal(texelBytes(gl, 'RGB', 'RGB', 'UNSIGNED_SHORT_5_6_5'), 2, 'packed');
  assert.equal(texelBytes(gl, 'LUMINANCE', 'LUMINANCE', 'UNSIGNED_BYTE'), 1);
  assert.equal(bufferBytes(['ARRAY_BUFFER', 4096, 'DYNAMIC_DRAW']), 4096);
  assert.equal(bufferBytes(['ARRAY_BUFFER', new Float32Array(10), 'STATIC_DRAW']), 40);
  assert.equal(bufferBytes(['ARRAY_BUFFER', new Float32Array(10), 'STATIC_DRAW', 2]), 32, 'from an offset');
  assert.equal(bufferBytes(['ARRAY_BUFFER', new Float32Array(10), 'STATIC_DRAW', 2, 3]), 12, 'a length');
  assert.equal(bufferBytes(['ARRAY_BUFFER', new ArrayBuffer(7), 'STATIC_DRAW']), 7);
  assert.equal(bufferBytes(['ARRAY_BUFFER', null, 'STATIC_DRAW']), 0);
  assert.equal(bufferBytes(['ARRAY_BUFFER', new Float32Array(10), 'STATIC_DRAW', 11]), null, 'an offset past the data: a GL error');
  assert.equal(bufferBytes(['ARRAY_BUFFER', new Float32Array(10), 'STATIC_DRAW', 8, 3]), null, 'offset + length past the data');
  assert.equal(bufferBytes(['ARRAY_BUFFER', new Float32Array(10), 'STATIC_DRAW', 10]), 0, 'an offset at the end: empty, valid');
  assert.deepEqual(sourceSize({ displayWidth: 640, displayHeight: 480, codedWidth: 648, codedHeight: 480 }), [640, 480], 'a VideoFrame');
  assert.deepEqual(sourceSize({ videoWidth: 320, videoHeight: 240, width: 10, height: 10 }), [320, 240], 'a video element');
  assert.deepEqual(sourceSize({ naturalWidth: 100, naturalHeight: 50, width: 10, height: 5 }), [100, 50], 'an image');
  assert.deepEqual(sourceSize({ width: 256, height: 64 }), [256, 64], 'a canvas or a bitmap');
});

test('the wrapper charges each allocation to the bound object, by kind', () => {
  const { gl } = bindingGL();
  const L = trackGpuMemory(gl);
  assert.equal(trackGpuMemory(gl), L, 'once per context');
  assert.equal(gpuLedger(gl), L);
  // A 3-D storage with two levels.
  const v = gpuKind(gl, gl.createTexture(), 'volume');
  gl.bindTexture(gl.TEXTURE_3D, v);
  gl.texStorage3D(gl.TEXTURE_3D, 2, gl.R16F, 64, 32, 16);
  assert.equal(L.byKind().volume, 64 * 32 * 16 * 2 + 32 * 16 * 8 * 2);
  // A 2-D texture from a canvas, re-specified at another size: replaced.
  const p = gpuKind(gl, gl.createTexture(), 'ui');
  gl.activeTexture('TEXTURE3');
  gl.bindTexture(gl.TEXTURE_2D, p);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE, { width: 512, height: 256 });
  assert.equal(L.byKind().ui, 512 * 256 * 4);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE, { width: 128, height: 128 });
  assert.equal(L.byKind().ui, 128 * 128 * 4);
  gl.generateMipmap(gl.TEXTURE_2D);
  assert.equal(L.byKind().ui, [128, 64, 32, 16, 8, 4, 2, 1].reduce((a, s) => a + s * s * 4, 0), 'mipmaps down to 1×1');
  // The 9-argument form: a float depth texture of the refinement.
  const d = gpuKind(gl, gl.createTexture(), 'refine_depth');
  gl.bindTexture(gl.TEXTURE_2D, d);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.R32F, 100, 50, 0, gl.RED, gl.FLOAT, new Float32Array(5000));
  assert.equal(L.byKind().refine_depth, 100 * 50 * 4);
  // Unit 3's binding is not unit 0's: nothing bound on unit 0 → nothing charged.
  gl.activeTexture('TEXTURE0');
  const before = L.total;
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, 4, 4, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
  assert.equal(L.total, before);
  // Buffers: the element buffer is the vertex array's.
  const vao = gl.createVertexArray();
  gl.bindVertexArray(vao);
  const vb = gpuKind(gl, gl.createBuffer(), 'isosurface'), ib = gpuKind(gl, gl.createBuffer(), 'isosurface');
  gl.bindBuffer(gl.ARRAY_BUFFER, vb);
  gl.bufferData(gl.ARRAY_BUFFER, 1 << 20, gl.STATIC_DRAW);
  gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, ib);
  gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, new Uint32Array(300), gl.STATIC_DRAW);
  gl.bindVertexArray(null);
  assert.equal(L.byKind().isosurface, (1 << 20) + 1200);
  gl.bindBuffer(gl.ARRAY_BUFFER, vb);
  gl.bufferData(gl.ARRAY_BUFFER, 64, gl.DYNAMIC_DRAW);  // re-specified: replaced
  assert.equal(L.byKind().isosurface, 64 + 1200);
  // A multisampled renderbuffer and a pixel-pack buffer (the spectator's).
  const rb = gpuKind(gl, gl.createRenderbuffer(), 'spectator');
  gl.bindRenderbuffer(gl.RENDERBUFFER, rb);
  gl.renderbufferStorageMultisample(gl.RENDERBUFFER, 4, gl.RGBA8, 10, 10);
  assert.equal(L.byKind().spectator, 1600);
  // Deletes free.
  gl.deleteRenderbuffer(rb);
  gl.deleteBuffer(vb); gl.deleteBuffer(ib);
  gl.deleteTexture(p); gl.deleteTexture(d);
  assert.deepEqual(Object.keys(L.byKind()), ['volume']);
  gl.deleteTexture(v);
  assert.equal(L.total, 0);
  assert.equal(L.recs.size, 0);
});

test('GL errors by their arguments change nothing; immutable storage, cube maps, multisample rounding', () => {
  const { gl } = bindingGL();
  const L = trackGpuMemory(gl);
  // Immutable storage: generateMipmap adds no level, texImage2D and a second texStorage are errors.
  const t = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, t);
  gl.texStorage2D(gl.TEXTURE_2D, 1, gl.RGBA8, 8, 8);
  assert.equal(L.total, 256);
  gl.generateMipmap(gl.TEXTURE_2D);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, 64, 64, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
  gl.texStorage2D(gl.TEXTURE_2D, 1, gl.RGBA8, 64, 64);
  assert.equal(L.total, 256);
  // A buffer keeps its storage when bufferData is refused (negative size).
  const b = gl.createBuffer();
  gl.bindBuffer(gl.ARRAY_BUFFER, b);
  gl.bufferData(gl.ARRAY_BUFFER, 4096, gl.STATIC_DRAW);
  gl.bufferData(gl.ARRAY_BUFFER, -1, gl.STATIC_DRAW);
  assert.equal(L.total, 256 + 4096);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, -4, 4, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
  assert.equal(L.total, 256 + 4096);
  gl.deleteTexture(t); gl.deleteBuffer(b);
  // A cube map made face by face, then its mipmaps: 6 × (8² + 4² + 2² + 1) × 4.
  const c = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_CUBE_MAP, c);
  for (const f of ['POSITIVE_X', 'NEGATIVE_X', 'POSITIVE_Y', 'NEGATIVE_Y', 'POSITIVE_Z', 'NEGATIVE_Z']) {
    gl.texImage2D(`TEXTURE_CUBE_MAP_${f}`, 0, gl.RGBA8, 8, 8, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
  }
  assert.equal(L.total, 1536);
  gl.generateMipmap(gl.TEXTURE_CUBE_MAP);
  assert.equal(L.total, 2040);
  gl.deleteTexture(c);
  // An immutable cube map: six faces a level.
  const c2 = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_CUBE_MAP, c2);
  gl.texStorage2D(gl.TEXTURE_CUBE_MAP, 2, gl.RGBA8, 8, 8);
  assert.equal(L.total, 6 * (64 + 16) * 4);
  gl.deleteTexture(c2);
  // Three samples asked, four given: the four are counted.
  gl.getRenderbufferParameter = () => 4;
  const rb = gl.createRenderbuffer();
  gl.bindRenderbuffer(gl.RENDERBUFFER, rb);
  gl.renderbufferStorageMultisample(gl.RENDERBUFFER, 3, gl.RGBA8, 10, 10);
  assert.equal(L.total, 1600);
});

test('a refused call is not counted (the #229 guard throws before the GPU)', () => {
  const { gl } = bindingGL();
  const R = new Renderer(gl);
  const L = R.gpuMem;
  const before = L.total;
  R.xrActive = true;
  const t = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_3D, t);
  assert.throws(() => gl.texStorage3D(gl.TEXTURE_3D, 1, gl.R8, 64, 64, 64), /tex3d-in-xr/);
  assert.equal(L.total, before);
});

test('the renderer\'s capacity and overlay: the count matches gpuStats, and a larger cube in the capacity changes nothing', () => {
  const { gl } = bindingGL();
  const R = new Renderer(gl);
  const L = R.gpuMem;
  assert.ok(L.total > 0, 'the renderer\'s own objects are counted');
  assert.equal(L.byKind().mask, 1, 'the placeholder mask voxel');
  const cap = R.allocCapacity([64, 64, 64], 'uint8');
  const ov = R.allocOverlay([32, 32, 16], 2, 'uint8');
  const k = L.byKind();
  const g = R.gpuStats();
  assert.equal(k.volume, 2 * (g.capacity.volumeBytes + g.capacity.macroBytes), 'both banks and their skip grids');
  assert.equal(k.mask, g.capacity.maskBytes + 1);
  assert.equal(k.volume + k.mask - 1, g.capacityBytes);
  assert.equal(k.overlay, g.overlayBytes);
  assert.equal(k.overlay, overlayBytes([32, 32, 16], 2, 'uint8').totalBytes);
  assert.equal(cap.totalBytes, g.capacityBytes);
  assert.equal(ov.totalBytes, g.overlayBytes);
  // Cubes written into the capacity (#235): the volume bytes never change.
  const vol0 = k.volume;
  for (const dims of [[20, 32, 10], [64, 40, 20], [64, 64, 64]]) {
    R.showVolume({ data: new Uint8Array(dims[0] * dims[1] * dims[2]).fill(3), dims, encoding: 'uint8' });
    assert.equal(L.byKind().volume, vol0, `${dims.join('x')} in the capacity`);
  }
  // Released: its bytes go.
  R.releaseOverlay();
  assert.equal(L.byKind().overlay, undefined);
  R.releaseCapacity();
  assert.equal(L.byKind().volume, undefined);
  assert.equal(L.byKind().mask, 1);
});

test('the sample carries the ledger\'s figures with the record\'s own peak', () => {
  const L = new GpuLedger();
  const a = {};
  L.kind(a, 'volume');
  L.setPart(a, 'x', 5000);
  L.setPart(a, 'x', 100);                               // page peak 5000, before the record
  const m = L.mark();
  L.setPart(a, 'x', 700);
  L.setPart(a, 'x', 300);
  const w = L.mark();
  L.setPart(a, 'x', 650);
  L.setPart(a, 'x', 300);
  assert.deepEqual(gpuFigures(L, m, w), { bytes: 300, peak: 700, window_peak: 650, page_peak: 5000, kinds: { volume: 300 }, objects: 1, resets: 0 });
  assert.equal(gpuFigures(L, m).window_peak, null, 'no window mark: none');
  assert.equal(gpuFigures(null, m), null);
  const s = buildSample({ t: 1000, dur: 1000, window: new FrameStats(10), iv: [], gpu: gpuFigures(L, m) });
  assert.equal(s.gpu.bytes, 300);
  assert.equal(buildSample({ t: 1000, dur: 1000, window: new FrameStats(10), iv: [] }).gpu, null, 'absent: null, as before');
});

test('a bufferData past its data leaves the buffer as it was; objects count once storage exists', () => {
  const { gl } = bindingGL();
  const L = trackGpuMemory(gl);
  const b = gpuKind(gl, gl.createBuffer(), 'points');
  assert.equal(L.objects, 0, 'tagged, no storage yet');
  gl.bindBuffer(gl.ARRAY_BUFFER, b);
  gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(10), gl.STATIC_DRAW);
  assert.equal(L.byKind().points, 40);
  assert.equal(L.objects, 1);
  gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(10), gl.STATIC_DRAW, 12);
  assert.equal(L.byKind().points, 40, 'unchanged, not 0');
  const t = gpuKind(gl, gl.createTexture(), 'ui');
  gl.bindTexture(gl.TEXTURE_3D, t);
  gl.texStorage3D(gl.TEXTURE_3D, 2, gl.R8, 8, 8, 8);
  assert.equal(L.objects, 2);
  assert.equal(L.snapshot().objects, 2);
  gl.deleteBuffer(b);
  gl.deleteTexture(t);
  assert.equal(L.objects, 0);
});

test('a sized format missing from the table: counted at 4 bytes, one warning per format', () => {
  const { gl } = bindingGL();
  const warn = console.warn;
  const said = [];
  console.warn = (m) => said.push(m);
  try {
    assert.equal(texelBytes(gl, 0x8C4C), 4);           // a compressed format the table has not
    assert.equal(texelBytes(gl, 0x8C4C), 4);
    assert.equal(texelBytes(gl, 'R8'), 1);
    assert.equal(texelBytes(gl, 'RGBA', 'RGBA', 'UNSIGNED_BYTE'), 4);
  } finally { console.warn = warn; }
  assert.equal(said.length, 1);
  assert.match(said[0], /not in the byte table/);
});

test('a lost context empties the count (the canvas event, registered by trackGpuMemory)', () => {
  const { gl } = bindingGL();
  gl.canvas = new EventTarget();
  const R = new Renderer(gl);
  const L = R.gpuMem;
  R.allocCapacity([32, 32, 32], 'uint8');
  const before = L.total;
  assert.ok(before > 0 && L.objects > 0);
  gl.canvas.dispatchEvent(new Event('webglcontextlost'));
  assert.equal(L.total, 0);
  assert.equal(L.objects, 0);
  assert.equal(L.resets, 1);
  assert.equal(L.peak, before, 'the peak is kept');
});

test('a capacity the GPU refuses is reported with the bytes it asked for, then given back', () => {
  const { gl } = bindingGL();
  const R = new Renderer(gl);
  const L = R.gpuMem;
  const failed = [];
  R.onGpuAllocFailed = (d) => failed.push(d);
  const base = L.total;
  let pending = 0;
  const realStorage = gl.texStorage3D;
  gl.texStorage3D = (...a) => { realStorage(...a); pending = 0x0505; };   // OUT_OF_MEMORY, no throw
  gl.getError = () => { const e = pending; pending = 0; return e; };
  assert.throws(() => R.allocCapacity([64, 64, 64], 'uint8'), /could not be allocated/);
  const want = capacityBytes([64, 64, 64], 'uint8').totalBytes;
  assert.deepEqual(failed, [{ kind: 'volume', bytes: want, dims: [64, 64, 64] }]);
  assert.equal(L.total, base, 'deleted again');
  assert.ok(L.peak >= base + want, 'the request is in the peak');
  assert.throws(() => R.allocOverlay([32, 32, 16], 2, 'uint8'), /could not be allocated/);
  assert.deepEqual(failed[1], { kind: 'overlay', bytes: overlayBytes([32, 32, 16], 2, 'uint8').totalBytes, dims: [32, 32, 16] });
});

// Issue #894's claim, in the page's own flow: the capacity is planned from the
// Max side and the device's share (main.js ensureCapacity via planCapacity),
// the backend bins every axis under the Max side whatever the cube's size
// (cube_reduce.auto_factors; from a brick pyramid the factors are only rounded
// up, test_vr_reduced_pyramid.py), so every cube is written into the capacity
// and the volume bytes are the capacity's, whatever the cube.
const QUEST3 = textureLimitBytes({ headset: true, deviceMemoryGB: 8 });
const SOURCES = [[512, 512, 128], [1024, 1024, 300], [4096, 4096, 512], [30000, 30000, 8000], [2000, 300, 50000]];

test('the claim: on a headset, cubes of any size at the Max sides whose capacity fits keep the volume bytes', () => {
  for (const [side, encoding] of [[128, 'uint8'], [256, 'uint8'], [384, 'uint8'], [128, 'float16'], [256, 'float16']]) {
    const { gl } = bindingGL();
    const R = new Renderer(gl);
    const L = R.gpuMem;
    const plan = planCapacity({ side, encoding, maxTex3D: R.maxTex3D, limitBytes: QUEST3 });
    assert.ok(plan && !plan.shrunk, `${side} ${encoding} fits the share`);
    R.allocCapacity(plan.dims, plan.encoding, plan.cell);
    const vol0 = L.byKind().volume, mask0 = L.byKind().mask;
    assert.equal(vol0 + mask0 - 1, plan.totalBytes);
    for (const src of SOURCES) {
      const dims = reducedShape(src, autoFactors(src, side));
      assert.ok(fitsStore(dims, plan.dims), `${src.join('x')} → ${dims.join('x')}`);
      const n = dims[0] * dims[1] * dims[2];
      const data = encoding === 'uint8' ? new Uint8Array(n) : new Uint16Array(n);
      R.showVolume({ data, dims, encoding });
      assert.equal(R.slot.cap, R.cap, 'written into the capacity');
      assert.equal(L.byKind().volume, vol0, `${side} ${encoding}: ${src.join('x')} keeps the volume bytes`);
      assert.equal(L.byKind().mask, mask0);
    }
  }
});

test('the claim\'s limit: where the capacity does not fit the share, a cube is held in storage of its own, bounded by the share', () => {
  // 8-bit Max side 512 (and 16-bit 384) on a Quest 3: two banks of the side
  // do not fit 256 MiB, the capacity shrinks, and a cube of that side takes
  // storage of its own (setVolume) when it fits the share alone.
  for (const [side, encoding] of [[512, 'uint8'], [384, 'float16']]) {
    const plan = planCapacity({ side, encoding, maxTex3D: 2048, limitBytes: QUEST3 });
    assert.ok(plan && plan.shrunk, `${side} ${encoding}: shrunk to ${plan && plan.dims[0]}`);
  }
  const { gl } = bindingGL();
  const R = new Renderer(gl);
  const L = R.gpuMem;
  // The shrunk capacity first (Max side 512), given back when the cube
  // will not fit beside it (ensureCapacity: reallocCapacity(null)).
  const shrunk = planCapacity({ side: 512, encoding: 'uint8', maxTex3D: 2048, limitBytes: QUEST3 });
  R.allocCapacity(shrunk.dims, shrunk.encoding, shrunk.cell);
  const base = L.total - shrunk.totalBytes;
  R.reallocCapacity(null);
  assert.equal(L.total, base, 'the capacity is given back first');
  const sizes = [];
  for (const src of [[4096, 4096, 128], [8192, 8192, 256], [2048, 2048, 200]]) {
    const dims = reducedShape(src, autoFactors(src, 512));
    const own = cubeBudget({ dims, encoding: 'uint8' }, { headset: true, deviceMemoryGB: 8 });
    assert.ok(own.ok, `${dims.join('x')} fits the share alone`);
    // ensureCapacity: the shrunk capacity and the cube together exceed the share: no capacity.
    const plan = planCapacity({ side: 512, encoding: 'uint8', atLeast: dims, maxTex3D: 2048, limitBytes: QUEST3 });
    assert.ok(!fitsStore(dims, plan.dims) && plan.totalBytes + own.gpuBytes > QUEST3);
    const n = dims[0] * dims[1] * dims[2];
    const m = L.mark();
    R.showVolume({ data: new Uint8Array(n), dims, encoding: 'uint8' });
    assert.equal(R.cap, null);
    const vol = L.byKind().volume || 0;
    assert.equal(vol, own.gpuBytes - n, `${dims.join('x')}: its texture and skip grid`);
    assert.equal(L.total - base, own.gpuBytes, 'with its mask: the cube alone, the one before given back');
    // The previous cube goes before the new one is allocated: the peak while
    // replacing is this cube's (or the one before), never both together.
    assert.ok(m.peak - base <= Math.max(own.gpuBytes, sizes.length ? sizes[sizes.length - 1] : 0), `peak ${m.peak - base}`);
    assert.ok(m.peak - base <= QUEST3, 'within the share at every allocation');
    L.unmark(m);
    sizes.push(L.total - base);
  }
  // Different sources, different own storages (not constant), each the cube
  // shown only: the one before is given back.
  assert.equal(new Set(sizes).size, 3);
});
