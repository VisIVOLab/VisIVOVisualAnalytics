// Every GPU texture, renderbuffer and buffer the page allocates, in bytes and
// by kind (issue #894): the one place that counts them, so a record can show
// that the headset's memory stays bounded whatever the cube's size.
//
// trackGpuMemory(gl) wraps the context's allocating calls on the instance
// (as xr-gl-guard.js wraps the 3-D ones): texImage2D/3D, texStorage2D/3D,
// generateMipmap, bufferData, renderbufferStorage(Multisample), and the
// deletes. Each allocation is charged to the object bound to its target
// (read back with getParameter, which the browser answers from its own
// state without a GPU round trip). Nothing about the calls changes: the
// original runs first, the ledger is updated only if it returned.
//
// The kind is given by the code that makes the object: gpuKind(gl, obj,
// 'volume'); an object never tagged counts as 'other'. Bytes are as
// allocated (width × height × depth × bytes per texel, every level; a
// buffer's size), not as the driver may pad or compress them.
// Calls that are GL errors by their arguments (negative sizes, re-specifying
// immutable storage, a bufferData source offset past its data) change
// nothing. An allocation that fails on the GPU (out of memory) without
// throwing is counted as asked: reading getError would stall each
// allocation and take the error from the page's own checks. The peaks
// therefore count requested bytes. allocCapacity and allocOverlay (the
// large 3-D storages) do check getError: on a failure they delete what they
// made (those bytes go again) and the renderer reports the request
// (onGpuAllocFailed: a gpu-alloc-failed event in the record), so a peak
// raised by a failed request can be told apart.
//
// Not wrapped (the page does not call them; an allocation through them would
// go uncounted): copyTexImage2D, compressedTexImage2D/3D. A sized format
// missing from the byte table below is counted at 4 bytes a texel, with one
// console warning per format.
//
// Objects are held by the ledger (a Map keyed by the GL object) until they
// are deleted with deleteTexture/deleteBuffer/deleteRenderbuffer or the
// context is lost. The rule: every allocated or tagged object must be
// deleted, not just dropped. One dropped without a delete stays counted and
// stays alive (the strong reference keeps the browser from collecting it),
// so the count still matches what the GPU holds; the leak is the page's.
//
// Not counted (not the page's to allocate): the WebXR eye buffers and
// composition-layer swapchains (the compositor's), the canvas' default
// framebuffer, shader programs, vertex arrays, queries.
//
// Pure apart from the context: unit-tested in backend/tests/vr/gpu-mem.test.mjs.

/** The kinds a record reports, in this order. */
export const GPU_KINDS = ['volume', 'overlay', 'mask', 'refine_colour', 'refine_depth', 'points', 'isosurface',
  'flow', 'ui', 'spectator', 'other'];

/** Bytes per texel of the sized internal formats (WebGL 2). */
const SIZED = {
  R8: 1, R8_SNORM: 1, R8UI: 1, R8I: 1, R16F: 2, R16UI: 2, R16I: 2, R32F: 4, R32UI: 4, R32I: 4,
  RG8: 2, RG8_SNORM: 2, RG8UI: 2, RG8I: 2, RG16F: 4, RG16UI: 4, RG16I: 4, RG32F: 8, RG32UI: 8, RG32I: 8,
  RGB8: 3, RGB8_SNORM: 3, SRGB8: 3, RGB565: 2, R11F_G11F_B10F: 4, RGB9_E5: 4, RGB16F: 6, RGB32F: 12,
  RGB8UI: 3, RGB8I: 3, RGB16UI: 6, RGB16I: 6, RGB32UI: 12, RGB32I: 12,
  RGBA8: 4, SRGB8_ALPHA8: 4, RGBA8_SNORM: 4, RGB5_A1: 2, RGBA4: 2, RGB10_A2: 4, RGB10_A2UI: 4,
  RGBA16F: 8, RGBA32F: 16, RGBA8UI: 4, RGBA8I: 4, RGBA16UI: 8, RGBA16I: 8, RGBA32UI: 16, RGBA32I: 16,
  DEPTH_COMPONENT16: 2, DEPTH_COMPONENT24: 4, DEPTH_COMPONENT32F: 4, DEPTH24_STENCIL8: 4, DEPTH32F_STENCIL8: 8,
  STENCIL_INDEX8: 1, DEPTH_STENCIL: 4,
};
/** Components of the unsized formats, and bytes of a component by type. */
const COMPONENTS = { RGBA: 4, RGB: 3, LUMINANCE_ALPHA: 2, LUMINANCE: 1, ALPHA: 1, RED: 1, RG: 2,
  RED_INTEGER: 1, RG_INTEGER: 2, RGB_INTEGER: 3, RGBA_INTEGER: 4, DEPTH_COMPONENT: 1 };
const TYPE_BYTES = { UNSIGNED_BYTE: 1, BYTE: 1, UNSIGNED_SHORT: 2, SHORT: 2, HALF_FLOAT: 2, FLOAT: 4,
  UNSIGNED_INT: 4, INT: 4 };
/** Packed types: bytes of a whole texel. */
const PACKED = { UNSIGNED_SHORT_5_6_5: 2, UNSIGNED_SHORT_4_4_4_4: 2, UNSIGNED_SHORT_5_5_5_1: 2,
  UNSIGNED_INT_24_8: 4, UNSIGNED_INT_2_10_10_10_REV: 4, UNSIGNED_INT_10F_11F_11F_REV: 4, UNSIGNED_INT_5_9_9_9_REV: 4,
  FLOAT_32_UNSIGNED_INT_24_8_REV: 8 };

const TEX_BINDING = { TEXTURE_2D: 'TEXTURE_BINDING_2D', TEXTURE_3D: 'TEXTURE_BINDING_3D',
  TEXTURE_2D_ARRAY: 'TEXTURE_BINDING_2D_ARRAY', TEXTURE_CUBE_MAP: 'TEXTURE_BINDING_CUBE_MAP' };
const CUBE_FACES = ['TEXTURE_CUBE_MAP_POSITIVE_X', 'TEXTURE_CUBE_MAP_NEGATIVE_X', 'TEXTURE_CUBE_MAP_POSITIVE_Y',
  'TEXTURE_CUBE_MAP_NEGATIVE_Y', 'TEXTURE_CUBE_MAP_POSITIVE_Z', 'TEXTURE_CUBE_MAP_NEGATIVE_Z'];
const BUF_BINDING = { ARRAY_BUFFER: 'ARRAY_BUFFER_BINDING', ELEMENT_ARRAY_BUFFER: 'ELEMENT_ARRAY_BUFFER_BINDING',
  PIXEL_PACK_BUFFER: 'PIXEL_PACK_BUFFER_BINDING', PIXEL_UNPACK_BUFFER: 'PIXEL_UNPACK_BUFFER_BINDING',
  UNIFORM_BUFFER: 'UNIFORM_BUFFER_BINDING', COPY_READ_BUFFER: 'COPY_READ_BUFFER_BINDING',
  COPY_WRITE_BUFFER: 'COPY_WRITE_BUFFER_BINDING', TRANSFORM_FEEDBACK_BUFFER: 'TRANSFORM_FEEDBACK_BUFFER_BINDING' };

/**
 * The ledger: bytes per object, per kind, the total and its peaks. Pure (no
 * GL): an object is any key. Parts are the pieces of one object that are
 * (re)specified separately (a texture's levels and faces).
 */
export class GpuLedger {
  constructor() {
    this.recs = new Map();       // object → {kind, bytes, parts: Map(key → {bytes, w, h, d, bpt})}
    this.kinds = new Map();      // kind → bytes
    this.total = 0;
    this.peak = 0;               // since the ledger was made (a context loss keeps it)
    this.resets = 0;             // context losses
    this.objects = 0;            // objects holding storage (a part specified), not merely tagged
    this._marks = new Set();     // run peaks (mark())
  }

  _rec(obj) {
    let r = this.recs.get(obj);
    if (!r) { r = { kind: 'other', bytes: 0, parts: new Map() }; this.recs.set(obj, r); }
    return r;
  }

  _add(r, delta) {
    if (!delta) return;
    r.bytes += delta;
    this.kinds.set(r.kind, (this.kinds.get(r.kind) || 0) + delta);
    this.total += delta;
    if (this.total > this.peak) this.peak = this.total;
    for (const m of this._marks) if (this.total > m.peak) m.peak = this.total;
  }

  /** The object's kind (one of GPU_KINDS, else 'other'); its bytes move with it. */
  kind(obj, kind) {
    if (!obj) return obj;
    const k = GPU_KINDS.includes(kind) ? kind : 'other';
    const r = this._rec(obj);
    if (r.kind !== k) {
      const b = r.bytes;
      this._add(r, -b);
      r.kind = k;
      this._add(r, b);
    }
    return obj;
  }

  /** One part of an object (re)specified with `bytes` (replaces that part). */
  setPart(obj, key, bytes, info = null) {
    if (!obj) return;
    const r = this._rec(obj);
    const old = r.parts.get(key);
    if (!r.parts.size) this.objects++;
    r.parts.set(key, { bytes, ...(info || {}) });
    this._add(r, bytes - (old ? old.bytes : 0));
  }

  /** Every part of an object replaced by these ([key, bytes, info]). */
  setParts(obj, parts) {
    if (!obj) return;
    const r = this._rec(obj);
    const before = r.bytes;
    const had = r.parts.size > 0;
    r.parts.clear();
    let sum = 0;
    for (const [key, bytes, info] of parts) { r.parts.set(key, { bytes, ...(info || {}) }); sum += bytes; }
    this.objects += (r.parts.size > 0 ? 1 : 0) - (had ? 1 : 0);
    this._add(r, sum - before);
  }

  /** Bytes counted for these objects together (deleted or unknown ones: 0). */
  bytesOf(objs) {
    let b = 0;
    for (const o of objs) { const r = o ? this.recs.get(o) : null; if (r) b += r.bytes; }
    return b;
  }

  part(obj, key) {
    const r = this.recs.get(obj);
    return r ? r.parts.get(key) || null : null;
  }

  /** Marks an object's storage immutable (texStorage): re-specifying it is a GL error. */
  setImmutable(obj) { if (obj) this._rec(obj).immutable = true; }

  isImmutable(obj) {
    const r = obj ? this.recs.get(obj) : null;
    return !!(r && r.immutable);
  }

  /** The object was deleted: its bytes go. */
  remove(obj) {
    const r = obj ? this.recs.get(obj) : null;
    if (!r) return;
    this._add(r, -r.bytes);
    if (r.parts.size) this.objects--;
    this.recs.delete(obj);
  }

  /** The context was lost: every object went with it. Peaks are kept. */
  reset() {
    this.recs.clear();
    this.kinds.clear();
    this.total = 0;
    this.objects = 0;
    this.resets++;
  }

  /** A peak from now on (a record's): {peak}, updated until unmark(). */
  mark() {
    const m = { peak: this.total };
    this._marks.add(m);
    return m;
  }

  unmark(m) { this._marks.delete(m); }

  /** Bytes by kind, the kinds holding any, in GPU_KINDS order. */
  byKind() {
    const out = {};
    for (const k of GPU_KINDS) {
      const b = this.kinds.get(k) || 0;
      if (b) out[k] = b;
    }
    return out;
  }

  snapshot() {
    return { bytes: this.total, peak: this.peak, objects: this.objects, kinds: this.byKind(), resets: this.resets };
  }
}

/** Bytes of one texel for (internalformat, format, type), constants resolved on `gl`. */
export function texelBytes(gl, internal, format, type) {
  const name = (v) => constName(gl, v);
  const i = name(internal);
  if (i && SIZED[i]) return SIZED[i];
  if (!i || !COMPONENTS[i]) warnUnknown(internal);   // a sized format not in the table: guessed
  const t = name(type);
  if (t && PACKED[t]) return PACKED[t];
  const comps = COMPONENTS[i] || COMPONENTS[name(format)] || 4;
  return comps * (TYPE_BYTES[t] || 1);
}

/** Formats warned about already (one console warning each, not one a call). */
const WARNED = new Set();
function warnUnknown(internal) {
  if (WARNED.has(internal)) return;
  WARNED.add(internal);
  try { console.warn(`gpu-mem: internal format ${internal} is not in the byte table; its texels are counted by their format and type (4 bytes when unknown)`); } catch { /* no console */ }
}

/** The constant's name on this context (a reverse map built once per context). */
const NAMES = new WeakMap();      // context → Map(constant value → name)
const LEDGERS = new WeakMap();    // context → its GpuLedger

function constName(gl, value) {
  if (value === undefined || value === null) return null;
  let m = NAMES.get(gl);
  if (!m) {
    m = new Map();
    const names = [...Object.keys(SIZED), ...Object.keys(COMPONENTS), ...Object.keys(TYPE_BYTES), ...Object.keys(PACKED),
      ...Object.keys(TEX_BINDING), ...CUBE_FACES, ...Object.keys(BUF_BINDING), 'RENDERBUFFER'];
    for (const n of names) {
      const v = gl[n];
      if (v !== undefined && v !== null && !m.has(v)) m.set(v, n);
    }
    NAMES.set(gl, m);
  }
  return m.get(value) || null;
}

/** Pixels of a TexImageSource (VideoFrame, video, image, bitmap, canvas, ImageData). */
export function sourceSize(src) {
  if (!src) return [0, 0];
  const w = src.displayWidth || src.videoWidth || src.naturalWidth || src.width || 0;
  const h = src.displayHeight || src.videoHeight || src.naturalHeight || src.height || 0;
  return [w, h];
}

/** Bytes a bufferData call gives its buffer; null when the call is a GL
 *  error by its arguments (a source offset, or offset + length, past the
 *  data), which leaves the buffer as it was. */
export function bufferBytes(a) {
  const src = a[1];
  if (typeof src === 'number') return Math.max(0, src);
  if (!src) return 0;
  const bpe = src.BYTES_PER_ELEMENT || 1;
  const len = Number.isFinite(src.byteLength) ? src.byteLength : 0;
  const off = a.length >= 4 && a[3] ? a[3] * bpe : 0;
  if (off > len) return null;
  if (a.length >= 5 && a[4]) return off + a[4] * bpe > len ? null : a[4] * bpe;
  return len - off;
}

/** Sizes a call may allocate with: whole numbers, none negative (others are GL errors). */
const valid = (...v) => v.every((x) => Number.isInteger(x) && x >= 0);

/** The ledger of a context, or null when it is not tracked. */
export function gpuLedger(gl) {
  return (gl && LEDGERS.get(gl)) || null;
}

/** Tags `obj` (a texture, renderbuffer or buffer of `gl`) with its kind; returns obj. */
export function gpuKind(gl, obj, kind) {
  const L = gpuLedger(gl);
  if (L && obj) L.kind(obj, kind);
  return obj;
}

/**
 * Starts counting `gl`'s allocations (once per context: a second call
 * returns the same ledger).
 */
export function trackGpuMemory(gl) {
  const have = gpuLedger(gl);
  if (have) return have;
  const L = new GpuLedger();
  const C = (n) => gl[n];
  const bound = (param) => {
    if (typeof gl.getParameter !== 'function' || param === undefined) return null;
    try { return gl.getParameter(param) || null; } catch { return null; }
  };
  const texTarget = (target) => {
    const n = constName(gl, target);
    if (n && TEX_BINDING[n]) return { binding: C(TEX_BINDING[n]), base: n };
    if (n && CUBE_FACES.includes(n)) return { binding: C('TEXTURE_BINDING_CUBE_MAP'), base: n };
    return null;
  };
  const wrap = (name, after) => {
    const orig = gl[name];
    if (typeof orig !== 'function') return;
    const wrapped = function (...a) {
      const out = orig.apply(gl, a);
      try { after(a); } catch { /* the count must never break a draw */ }
      return out;
    };
    try { gl[name] = wrapped; } catch { /* frozen: not counted */ }
  };

  wrap('texImage2D', (a) => {
    const t = texTarget(a[0]);
    const obj = t && bound(t.binding);
    if (!obj) return;
    let w, h, format, type;
    if (a.length >= 8) { [w, h] = [a[3], a[4]]; format = a[6]; type = a[7]; } else { [w, h] = sourceSize(a[5]); format = a[3]; type = a[4]; }
    if (L.isImmutable(obj) || !valid(w, h, a[1])) return;          // a GL error: nothing changes
    const bpt = texelBytes(gl, a[2], format, type);
    L.setPart(obj, `${t.base}:${a[1]}`, w * h * bpt, { w, h, d: 1, bpt, base: t.base });
  });
  wrap('texImage3D', (a) => {
    const t = texTarget(a[0]);
    const obj = t && bound(t.binding);
    if (!obj) return;
    const [w, h, d] = [a[3], a[4], a[5]];
    if (L.isImmutable(obj) || !valid(w, h, d, a[1])) return;
    const bpt = texelBytes(gl, a[2], a[7], a[8]);
    L.setPart(obj, `${t.base}:${a[1]}`, w * h * d * bpt, { w, h, d, bpt, base: t.base });
  });
  const storage = (a, is3D) => {
    const t = texTarget(a[0]);
    const obj = t && bound(t.binding);
    if (!obj) return;
    const levels = a[1], bpt = texelBytes(gl, a[2], null, null);
    let w = a[3], h = a[4], d = is3D ? a[5] : 1;
    if (L.isImmutable(obj) || !valid(levels, w, h, d) || levels < 1) return;   // a second texStorage is a GL error
    const faces = t.base === 'TEXTURE_CUBE_MAP' ? 6 : 1;
    const shrinkD = t.base === 'TEXTURE_3D';
    const parts = [];
    for (let i = 0; i < levels; i++) {
      parts.push([`${t.base}:${i}`, w * h * d * bpt * faces, { w, h, d, bpt, base: t.base, faces }]);
      w = Math.max(1, w >> 1); h = Math.max(1, h >> 1); if (shrinkD) d = Math.max(1, d >> 1);
    }
    L.setParts(obj, parts);
    L.setImmutable(obj);
  };
  wrap('texStorage2D', (a) => storage(a, false));
  wrap('texStorage3D', (a) => storage(a, true));
  wrap('generateMipmap', (a) => {
    const t = texTarget(a[0]);
    const obj = t && bound(t.binding);
    // Immutable storage already holds every level it will have: nothing new.
    // (TEXTURE_BASE_LEVEL / MAX_LEVEL are not read: the page never sets them.)
    if (!obj || L.isImmutable(obj)) return;
    const shrinkD = t.base === 'TEXTURE_3D';
    // A cube map made face by face: each face's chain.
    const bases = t.base === 'TEXTURE_CUBE_MAP' ? CUBE_FACES : [t.base];
    for (const b of bases) {
      const base = L.part(obj, `${b}:0`);
      if (!base) continue;
      let { w, h, d } = base;
      for (let i = 1; Math.max(w, h, shrinkD ? d : 1) > 1 && i < 32; i++) {
        w = Math.max(1, w >> 1); h = Math.max(1, h >> 1); if (shrinkD) d = Math.max(1, d >> 1);
        L.setPart(obj, `${b}:${i}`, w * h * d * base.bpt, { w, h, d, bpt: base.bpt, base: b });
      }
    }
  });
  wrap('bufferData', (a) => {
    const n = constName(gl, a[0]);
    const obj = n && BUF_BINDING[n] ? bound(C(BUF_BINDING[n])) : null;
    const bytes = bufferBytes(a);
    if (obj && valid(bytes) && !(typeof a[1] === 'number' && a[1] < 0)) L.setPart(obj, 'data', bytes);
  });
  const rbStorage = (fmt, w, h, samples) => {
    const obj = bound(C('RENDERBUFFER_BINDING'));
    if (!obj || !valid(w, h)) return;
    // A multisampled one: the samples the implementation chose (it may round up).
    let n = samples || 0;
    if (n > 1 && typeof gl.getRenderbufferParameter === 'function') {
      try { const got = gl.getRenderbufferParameter(C('RENDERBUFFER'), C('RENDERBUFFER_SAMPLES')); if (Number.isInteger(got) && got > 0) n = got; } catch { /* the asked number */ }
    }
    L.setPart(obj, 'storage', w * h * texelBytes(gl, fmt, null, null) * Math.max(1, n));
  };
  wrap('renderbufferStorage', (a) => rbStorage(a[1], a[2], a[3], 1));
  wrap('renderbufferStorageMultisample', (a) => rbStorage(a[2], a[3], a[4], a[1]));
  for (const del of ['deleteTexture', 'deleteBuffer', 'deleteRenderbuffer']) wrap(del, (a) => L.remove(a[0]));
  // A lost context takes every object with it: the count empties (the peaks
  // are kept). Registered here so that no page can forget it.
  const cv = gl.canvas;
  if (cv && typeof cv.addEventListener === 'function') cv.addEventListener('webglcontextlost', () => L.reset());

  LEDGERS.set(gl, L);
  return L;
}
