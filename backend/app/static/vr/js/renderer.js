// WebGL2 ray marcher of the VR page: one 3-D texture (R8 or R16F), an
// empty-space-skipping grid, a colour map, front-to-back compositing with
// early termination, a clipping box, and the lines, labels and panels drawn
// around it. One draw per eye; the same code serves the desktop (no XR) mode.

import * as M from './mat4.js';
import { colormapTable } from './colormaps.js';
import { buildMacrocells, apronBlocks, fitsStore } from './volume.js';
import { labelVertices, LABEL_STRIDE } from './labels.js';
import { MESH_STRIDE } from './models.js';
import { mulInto, imageUses } from './gltf.js';
import { guardTex3D, tex3dInXRError } from './xr-gl-guard.js';
import { trackGpuMemory, gpuKind } from './gpu-mem.js';
import { composeMask, layerCells } from './mask-layer.js';
import { lutAtlas, LUT_ROWS, apronBlocksC, prepareOverlay, overlayBytes, bytesPerVoxel } from './overlay.js';
import { CLIP_GLSL, setClipUniforms } from './clip-plane.js';

/** The overlay's atlas rows of its three channels (fields 1-3), and an upper bound that bounds nothing. */
const OV_ROWS = new Float32Array([0.125, 0.375, 0.625]);
const NO_UPPER = new Float32Array([2, 2, 2]);

/** The eye's position from a rigid view matrix (−Rᵀt), into `out`. */
function eyeOf(v, out) {
  for (let i = 0; i < 3; i++) out[i] = -(v[4 * i] * v[12] + v[4 * i + 1] * v[13] + v[4 * i + 2] * v[14]);
  return out;
}

const MAX_LOOP = 4096;

const VOL_VS = `#version 300 es
precision highp float;
in vec3 aPos;
uniform mat4 uMVP;
uniform vec3 uExtent, uBoxMin, uBoxMax;
out vec3 vTex;
void main() {
  vec3 t = mix(uBoxMin, uBoxMax, aPos);
  vTex = t;
  gl_Position = uMVP * vec4((t - 0.5) * uExtent, 1.0);
}`;

const VOL_FS = `#version 300 es
precision highp float;
precision highp int;
precision highp sampler3D;
in vec3 vTex;
out vec4 outColor;
uniform sampler3D uVol;
uniform sampler3D uMacro;
uniform sampler2D uLut;
uniform vec3 uCamTex, uBoxMin, uBoxMax, uVoxDims, uCellDims, uTexScale;
// The cube may sit in a corner of a larger storage (issue #235): its texture
// box coordinate times uSampleScale (uTexScale times cube voxels / storage
// voxels, one product made on the CPU) is the storage's texture coordinate,
// clamped to [uStoreLo, uStoreHi] (half a voxel inside the cube's own box), so
// linear filtering never reads past the cube's last voxel. For a storage of
// the cube's own size this is what CLAMP_TO_EDGE does.
uniform vec3 uSampleScale, uStoreLo, uStoreHi;
// The crop in more detail (issue #328): the texture may hold a region of the
// cube, its own box q = (p - uRegLo) * uRegScale of the cube's box p (the
// whole cube: lo 0, scale 1). uVoxRatio, the region's voxel over the coarse
// cube's, keeps the opacity per unit length the coarse cube's.
uniform vec3 uRegLo, uRegScale;
uniform float uVoxRatio;
uniform float uCell, uThr, uCmin, uCmax, uStretchA, uOpacity, uSpv;
uniform int uEnc, uMaxSteps, uMode, uSkip;
// The colour scale's stretch (issue #258, levels.js stretchValue): 0 linear,
// 1 log(1 + a t) / log(1 + a), 2 sqrt, 3 square, 4 t^a.
uniform int uStretch;
// A selection on the drawn grid (issue #171): 255 where a reduced voxel holds a
// selected full-resolution voxel, over the box [uMaskOrigin, uMaskOrigin + uMaskDims).
uniform highp sampler3D uMask;
uniform int uMaskOn;
// Only the selection (issue #170): drawn over a refined frame from the backend,
// which has no selection in it.
uniform int uMaskOnly;
uniform ivec3 uMaskOrigin, uMaskDims;
const vec3 MASK_COLOR = vec3(0.25, 1.0, 0.45);
// A label mask over the cube (issue #282) shares the mask storage: 64 a
// source's voxel, 112 one on a source's surface, 255 the source refined and
// the selection. uMaskMode: 0 the selection only, 1 the cube with the
// sources' outline, 2 only the masked emission, 3 the cube without it
// (residuals). uMaskCells 1: the cells holding mask voxels are raised in the
// skip grid (never skipped), so the box test below is not needed.
uniform int uMaskMode;
uniform int uMaskCells;
const vec3 OUTLINE_COLOR = vec3(1.0, 0.78, 0.3);
// The free clipping plane (issue #369, clip-plane.js).
${CLIP_GLSL}

float stretchFn(float x) {
  if (uStretch == 1) return log(1.0 + uStretchA * x) / log(1.0 + uStretchA);
  if (uStretch == 2) return sqrt(x);
  if (uStretch == 3) return x * x;
  if (uStretch == 4) return pow(x, uStretchA);
  return x;
}

float maskAt(vec3 p, vec3 vox) {
  ivec3 iv = ivec3(floor(p * vox)) - uMaskOrigin;
  if (any(lessThan(iv, ivec3(0))) || any(greaterThanEqual(iv, uMaskDims))) return 0.0;
  return texelFetch(uMask, iv, 0).r;
}

bool cellMeetsMask(vec3 cf) {
  ivec3 lo = ivec3(cf * uCell), hi = ivec3((cf + 1.0) * uCell);
  return all(lessThan(lo, uMaskOrigin + uMaskDims)) && all(greaterThan(hi, uMaskOrigin));
}

// p is a box coordinate (0..1 over the cube's full-resolution extent); the
// texture covers whole blocks, so a partial last block makes the texture a
// little longer than the box: uTexScale = full pixels / (blocks * factor).
vec3 toReg(vec3 p) { return (p - uRegLo) * uRegScale; }
float normAt(vec3 p) {
  float s = texture(uVol, clamp(toReg(p) * uSampleScale, uStoreLo, uStoreHi)).r;
  return uEnc == 0 ? (s * 255.0 - 1.0) / 254.0 : s;
}

void main() {
  vec3 o = uCamTex;
  vec3 d = vTex - uCamTex;
  d = mix(d, vec3(1e-7), lessThan(abs(d), vec3(1e-7)));
  vec3 inv = 1.0 / d;
  vec3 t1 = (uBoxMin - o) * inv, t2 = (uBoxMax - o) * inv;
  vec3 tlo = min(t1, t2), thi = max(t1, t2);
  float tn = max(max(tlo.x, tlo.y), max(tlo.z, 0.0));
  float tf = min(min(thi.x, thi.y), thi.z);
  if (tf <= tn) discard;
  float cut = clipRay(o, d, tn, tf);
  if (cut < 0.0) discard;
  vec3 vox = uVoxDims * uTexScale;                  // reduced voxels per box unit (of the region)
  float dt = 1.0 / (length(d * uRegScale * vox) * uSpv);   // one step = 1/uSpv voxels
  float stepVox = uVoxRatio / uSpv;                  // in coarse voxels: the same opacity per length
  float jit = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453);
  float t = tn + dt * jit;
  vec4 acc = vec4(0.0);
  float best = -1.0;
  float bestMask = 0.0;
  // The plane's section (issue #369): where the ray enters through the plane,
  // the value there in the colour map, above the threshold only.
  if (cut > 0.0 && uMode == 0 && uMaskOnly == 0 && uMaskMode <= 1) {
    float v = normAt(o + d * tn);
    if (v >= uThr) {
      float x = stretchFn(clamp((v - uCmin) / max(uCmax - uCmin, 1e-6), 0.0, 1.0));
      acc = vec4(texture(uLut, vec2(x, 0.5)).rgb * uSectionA, uSectionA);
    }
  }
  int i = 0;
  for (; i < ${MAX_LOOP}; i++) {
    if (i >= uMaxSteps || t > tf) break;
    vec3 p = o + d * t;
    if (uSkip == 1) {
      vec3 cf = clamp(floor(toReg(p) * vox / uCell), vec3(0.0), uCellDims - 1.0);
      float m = texelFetch(uMacro, ivec3(cf), 0).r;
      float need = (uMaskOnly == 1 || uMaskMode == 2) ? 2.0 : (uMode == 1 ? max(uThr, best) : uThr);
      // A selected voxel is drawn below the threshold too (the lasso grows into
      // the faint margin), so the cells it meets are never skipped.
      if (m < need && !(uMaskOn == 1 && uMaskCells == 0 && cellMeetsMask(cf))) {
        vec3 a = (cf * uCell / vox / uRegScale + uRegLo - o) * inv;
        vec3 b = ((cf + 1.0) * uCell / vox / uRegScale + uRegLo - o) * inv;
        float texit = min(min(max(a.x, b.x), max(a.y, b.y)), max(a.z, b.z));
        t = max(t, texit) + 0.01 * dt;
        continue;
      }
    }
    float v = normAt(p);
    float raw = uMaskOn == 1 ? maskAt(p, vox) : 0.0;
    float sel = raw > 0.75 ? 1.0 : 0.0;
    bool inMask = raw > 0.15;
    bool shell = raw > 0.35 && raw < 0.75;
    // What the mask's mode lets through: only the masked emission (2), the
    // emission outside the mask (3), else everything (0, 1).
    bool allowed = uMaskMode == 2 ? inMask : (uMaskMode == 3 ? !inMask || sel > 0.5 : true);
    if (uMode == 1) {
      if (allowed && v > best) { best = v; bestMask = sel; }
    } else if (uMaskMode == 1 && shell && uMaskOnly == 0 && v < uThr) {
      // The outline below the threshold: a faint skin in the outline colour.
      float a = 1.0 - exp(-uOpacity * 0.18 * stepVox);
      acc.rgb += (1.0 - acc.a) * a * OUTLINE_COLOR;
      acc.a += (1.0 - acc.a) * a;
    } else if (allowed && ((uMaskOnly == 0 && (v >= uThr || (uMaskMode == 2 && inMask))) || sel > 0.5
        || (uMaskOnly == 1 && uMaskMode == 1 && shell))) {
      float x = stretchFn(clamp((v - uCmin) / max(uCmax - uCmin, 1e-6), 0.0, 1.0));
      vec3 col = texture(uLut, vec2(x, 0.5)).rgb;
      float a = 1.0 - exp(-uOpacity * (0.04 + x) * stepVox);
      if (sel > 0.5) {
        col = mix(col, MASK_COLOR, 0.7);
        a = max(a, 1.0 - exp(-uOpacity * 0.25 * stepVox));
      } else if (uMaskMode == 1 && shell) {
        col = mix(col, OUTLINE_COLOR, 0.6);
        a = max(a, 1.0 - exp(-uOpacity * 0.18 * stepVox));
      }
      acc.rgb += (1.0 - acc.a) * a * col;
      acc.a += (1.0 - acc.a) * a;
      if (acc.a > 0.98) break;
    }
    t += dt;
  }
  if (uMode == 2) {            // steps taken by this ray, for measurements
    outColor = vec4(vec3(float(i) / float(${MAX_LOOP})), 1.0);
    return;
  }
  if (uMode == 1) {
    if (best < uThr) discard;
    float x = stretchFn(clamp((best - uCmin) / max(uCmax - uCmin, 1e-6), 0.0, 1.0));
    float a = clamp(0.25 + 0.75 * x, 0.0, 1.0);
    vec3 col = texture(uLut, vec2(x, 0.5)).rgb;
    if (bestMask > 0.5) col = mix(col, MASK_COLOR, 0.7);
    outColor = vec4(col * a, a);
    return;
  }
  if (acc.a < 0.002) discard;
  outColor = acc;
}`;

// Two or three fields overlaid (issue #357, overlay.js): one multi-channel
// texture (RG8 or RGB8, field i in channel i, each on its own codes), a LUT
// atlas (row i field i's colour map) and per-field uniforms (x, y, z of each
// vec3: fields 1, 2, 3). The skip grid keeps each field's maximum in its own
// channel: a cell is skipped only when every field is below its own threshold
// there (a field switched off has a threshold of 2). uMode 0: the fields'
// extinctions add up and a step's colour is their colours weighted by their
// shares (one field alone draws as VOL_FS does); 1: MIP, the brightest field
// value in its own colour window along the ray; 2: steps per ray. The crop's
// region in more detail and the selection mask are not drawn here.
// The pieces of an exploded view (issue #371, explode.js) draw with the same
// program: uThrHi an upper bound (a value range of one field; 2 draws every
// value from the threshold up) and uLutRows the atlas row of each channel
// (the overlay's fields 0.125, 0.375, 0.625; a piece its own row).
const VOL_OV_FS = `#version 300 es
precision highp float;
precision highp int;
precision highp sampler3D;
in vec3 vTex;
out vec4 outColor;
uniform sampler3D uVol;
uniform sampler3D uMacro;
uniform sampler2D uLut;
uniform vec3 uCamTex, uBoxMin, uBoxMax, uVoxDims, uCellDims, uTexScale;
uniform vec3 uSampleScale, uStoreLo, uStoreHi;
uniform float uCell, uSpv;
uniform int uEnc, uMaxSteps, uMode, uSkip;
uniform vec3 uThr, uThrHi, uCmin, uCmax, uStretchA, uOpacity, uLutRows;
uniform ivec3 uStretch;
${CLIP_GLSL}

float stretchK(float x, int s, float a) {
  if (s == 1) return log(1.0 + a * x) / log(1.0 + a);
  if (s == 2) return sqrt(x);
  if (s == 3) return x * x;
  if (s == 4) return pow(x, a);
  return x;
}

vec3 colourIn(vec3 v) {
  vec3 x = clamp((v - uCmin) / max(uCmax - uCmin, vec3(1e-6)), 0.0, 1.0);
  return vec3(stretchK(x.x, uStretch.x, uStretchA.x), stretchK(x.y, uStretch.y, uStretchA.y), stretchK(x.z, uStretch.z, uStretchA.z));
}

void main() {
  vec3 o = uCamTex;
  vec3 d = vTex - uCamTex;
  d = mix(d, vec3(1e-7), lessThan(abs(d), vec3(1e-7)));
  vec3 inv = 1.0 / d;
  vec3 t1 = (uBoxMin - o) * inv, t2 = (uBoxMax - o) * inv;
  vec3 tlo = min(t1, t2), thi = max(t1, t2);
  float tn = max(max(tlo.x, tlo.y), max(tlo.z, 0.0));
  float tf = min(min(thi.x, thi.y), thi.z);
  if (tf <= tn) discard;
  float cut = clipRay(o, d, tn, tf);
  if (cut < 0.0) discard;
  vec3 vox = uVoxDims * uTexScale;
  float dt = 1.0 / (length(d * vox) * uSpv);
  float stepVox = 1.0 / uSpv;
  float jit = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453);
  float t = tn + dt * jit;
  vec4 acc = vec4(0.0);
  float best = -1.0;
  int bestField = 0;
  if (cut > 0.0 && uMode == 0) {
    // The section (#369): the fields above their thresholds, weighted as a step's colour.
    vec3 s = texture(uVol, clamp((o + d * tn) * uSampleScale, uStoreLo, uStoreHi)).rgb;
    vec3 v = uEnc == 0 ? (s * 255.0 - 1.0) / 254.0 : s;
    vec3 on = vec3(greaterThanEqual(v, uThr));
    vec3 x = colourIn(v);
    vec3 w = on * (0.04 + x);
    float W = w.x + w.y + w.z;
    if (W > 0.0) {
      vec3 col = (w.x * texture(uLut, vec2(x.x, 0.125)).rgb + w.y * texture(uLut, vec2(x.y, 0.375)).rgb
        + w.z * texture(uLut, vec2(x.z, 0.625)).rgb) / W;
      acc = vec4(col * uSectionA, uSectionA);
    }
  }
  int i = 0;
  for (; i < ${MAX_LOOP}; i++) {
    if (i >= uMaxSteps || t > tf) break;
    vec3 p = o + d * t;
    if (uSkip == 1) {
      vec3 cf = clamp(floor(p * vox / uCell), vec3(0.0), uCellDims - 1.0);
      vec3 m = texelFetch(uMacro, ivec3(cf), 0).rgb;
      if (!any(greaterThanEqual(m, uThr))) {
        vec3 a = (cf * uCell / vox - o) * inv;
        vec3 b = ((cf + 1.0) * uCell / vox - o) * inv;
        float texit = min(min(max(a.x, b.x), max(a.y, b.y)), max(a.z, b.z));
        t = max(t, texit) + 0.01 * dt;
        continue;
      }
    }
    vec3 s = texture(uVol, clamp(p * uSampleScale, uStoreLo, uStoreHi)).rgb;
    vec3 v = uEnc == 0 ? (s * 255.0 - 1.0) / 254.0 : s;
    vec3 on = vec3(greaterThanEqual(v, uThr)) * vec3(lessThan(v, uThrHi));
    if (on.x + on.y + on.z > 0.0) {
      vec3 x = colourIn(v);
      if (uMode == 1) {
        vec3 c = mix(vec3(-1.0), x, on);
        if (c.x > best) { best = c.x; bestField = 0; }
        if (c.y > best) { best = c.y; bestField = 1; }
        if (c.z > best) { best = c.z; bestField = 2; }
      } else {
        vec3 tau = on * uOpacity * (0.04 + x) * stepVox;
        float T = tau.x + tau.y + tau.z;
        if (T > 0.0) {
          vec3 col = vec3(0.0);
          if (tau.x > 0.0) col += tau.x * texture(uLut, vec2(x.x, uLutRows.x)).rgb;
          if (tau.y > 0.0) col += tau.y * texture(uLut, vec2(x.y, uLutRows.y)).rgb;
          if (tau.z > 0.0) col += tau.z * texture(uLut, vec2(x.z, uLutRows.z)).rgb;
          float a = 1.0 - exp(-T);
          acc.rgb += (1.0 - acc.a) * a * (col / T);
          acc.a += (1.0 - acc.a) * a;
          if (acc.a > 0.98) break;
        }
      }
    }
    t += dt;
  }
  if (uMode == 2) {
    outColor = vec4(vec3(float(i) / float(${MAX_LOOP})), 1.0);
    return;
  }
  if (uMode == 1) {
    if (best < 0.0) discard;
    float a = clamp(0.25 + 0.75 * best, 0.0, 1.0);
    float row = bestField == 0 ? uLutRows.x : (bestField == 1 ? uLutRows.y : uLutRows.z);
    vec3 col = texture(uLut, vec2(best, row)).rgb;
    outColor = vec4(col * a, a);
    return;
  }
  if (acc.a < 0.002) discard;
  outColor = acc;
}`;

const LINE_VS = `#version 300 es
precision highp float;
in vec3 aPos;
in vec4 aColor;
uniform mat4 uMVP;
out vec4 vColor;
void main() { vColor = aColor; gl_Position = uMVP * vec4(aPos, 1.0); }`;

const LINE_FS = `#version 300 es
precision mediump float;
in vec4 vColor;
out vec4 outColor;
void main() { outColor = vec4(vColor.rgb * vColor.a, vColor.a); }`;

// Text fixed to the cube (issue #226): each label is a quad in its own face
// of the cube's model space (labels.js), not a billboard turned to the eye.
// Seen from behind its face, its texture is mirrored so it still reads.
const LABEL_VS = `#version 300 es
precision highp float;
in vec3 aCenter;
in vec2 aOffset;
in vec2 aUV;
in vec3 aRight;
in vec3 aUp;
in vec2 aURange;
uniform mat4 uMVP;
uniform vec3 uEye;       // the eye in model space
out vec2 vUV;
void main() {
  vec3 n = cross(aRight, aUp);
  bool back = dot(uEye - aCenter, n) < 0.0;
  vUV = vec2(back ? aURange.x + aURange.y - aUV.x : aUV.x, aUV.y);
  gl_Position = uMVP * vec4(aCenter + aRight * aOffset.x + aUp * aOffset.y, 1.0);
}`;

const TEX_FS = `#version 300 es
precision mediump float;
in vec2 vUV;
uniform sampler2D uTex;
out vec4 outColor;
void main() { vec4 c = texture(uTex, vUV); outColor = vec4(c.rgb * c.a, c.a); }`;

const QUAD_VS = `#version 300 es
precision highp float;
in vec2 aPos;
in vec2 aUV;
uniform mat4 uMVP;
uniform vec2 uSize;
out vec2 vUV;
void main() { vUV = aUV; gl_Position = uMVP * vec4(aPos * uSize, 0.0, 1.0); }`;

// Controllers and tracked hands (issue #226): solid triangles in world space,
// lit from above and from the eye, with depth among themselves.
const MESH_VS = `#version 300 es
precision highp float;
in vec3 aPos;
in vec3 aNormal;
in vec4 aColor;
uniform mat4 uVP;
uniform vec3 uEye;
out vec4 vColor;
void main() {
  vec3 n = normalize(aNormal);
  vec3 toEye = normalize(uEye - aPos);
  float l = 0.35 + 0.4 * abs(dot(n, toEye)) + 0.25 * max(dot(n, vec3(0.0, 1.0, 0.0)), 0.0);
  vColor = vec4(aColor.rgb * l, aColor.a);
  gl_Position = uVP * vec4(aPos, 1.0);
}`;

const MESH_FS = `#version 300 es
precision mediump float;
in vec4 vColor;
out vec4 outColor;
void main() { outColor = vec4(vColor.rgb * vColor.a, vColor.a); }`;

// The real controller models (WebXR Input Profiles, gltf.js): indexed,
// textured triangles in a node's frame (uModel: grip pose × node chain).
//
// All in highp. On the Quest's GPU mediump is half precision (fp16): the
// models' nodes are scaled by 0.01 (centimetres to metres), so mat3(uModel)
// × normal is a vector of length 0.01, whose squared length (1e-4, less
// between vertices) is at the edge of fp16's normal range and flushes to 0;
// normalize() then gives Inf/NaN and the pixel saturates to white, where the
// normals bend, so it follows the view. The normal is made unit length here,
// in the vertex shader, with the inverse transpose (non-uniform and negative
// scales too), and the UVs keep full precision (fp16 is about half a texel at
// 1024 px).
export const MODEL_VS = `#version 300 es
precision highp float;
in vec3 aPos;
in vec3 aNormal;
in vec2 aUV;
uniform mat4 uVP;
uniform mat4 uModel;
out vec3 vPos;
out vec3 vNormal;
out vec2 vUV;
void main() {
  vec4 w = uModel * vec4(aPos, 1.0);
  vPos = w.xyz;
  vec3 n = transpose(inverse(mat3(uModel))) * aNormal;
  float l2 = dot(n, n);
  vNormal = l2 > 0.0 ? n * inversesqrt(l2) : vec3(0.0, 1.0, 0.0);
  vUV = aUV;
  gl_Position = uVP * w;
}`;

// glTF metallic-roughness, approximated for a small hand-held object: the
// base colour and emissive textures are sRGB (decoded by the sampler, the
// textures being SRGB8_ALPHA8), lit in linear light by a sky/ground ambient,
// a key light from above and a light at the eye, with a GGX highlight whose
// size follows the roughness and whose strength the Fresnel term at normal
// incidence sets (4 % for a dielectric, the base colour for a metal: dark
// plastic stays dark, with a soft sheen); then encoded to sRGB, as the rest
// of the page writes its colours. Alpha modes: OPAQUE writes alpha 1 (the
// texture's alpha ignored, as glTF says), MASK discards below the cutoff and
// writes 1, BLEND writes premultiplied colour (drawn after, blended).
// Back-facing triangles of a double-sided material use the reversed normal
// (glTF); drawModels sets the front face per node (clockwise under a
// mirroring node), so gl_FrontFacing is the triangle's own side. Single-sided
// materials are culled.
export const MODEL_FS = `#version 300 es
precision highp float;
in vec3 vPos;
in vec3 vNormal;
in vec2 vUV;
uniform sampler2D uTex;        // base colour (sRGB)
uniform sampler2D uMRTex;      // G roughness, B metallic (linear)
uniform sampler2D uEmTex;      // emissive (sRGB)
uniform vec4 uColor;           // base colour factor
uniform vec2 uMR;              // metallic, roughness factors
uniform vec3 uEmissive;
uniform int uAlphaMode;        // 0 opaque, 1 mask, 2 blend
uniform float uCutoff;
uniform vec3 uEye;
out vec4 outColor;
const float PI = 3.14159265;
const vec3 KEY = vec3(0.32, 0.88, 0.35);      // normalized below
vec3 toSrgb(vec3 c) {
  c = clamp(c, 0.0, 1.0);
  return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c));
}
float ggx(float nh, float a2) { float d = nh * nh * (a2 - 1.0) + 1.0; return a2 / (PI * d * d); }
float vis(float nl, float nv, float a) { float k = a * 0.5; return 0.25 / ((nl * (1.0 - k) + k) * (nv * (1.0 - k) + k)); }
vec3 specular(vec3 n, vec3 v, vec3 l, vec3 f0, float a) {
  float nl = max(dot(n, l), 0.0);
  if (nl <= 0.0) return vec3(0.0);
  vec3 h = normalize(l + v);
  float nv = max(dot(n, v), 1e-3), nh = max(dot(n, h), 0.0), vh = max(dot(v, h), 0.0);
  vec3 f = f0 + (1.0 - f0) * pow(1.0 - vh, 5.0);
  return f * (ggx(nh, a * a) * vis(nl, nv, a) * nl);
}
void main() {
  vec4 base = texture(uTex, vUV) * uColor;
  if (uAlphaMode == 1 && base.a < uCutoff) discard;
  vec4 mr = texture(uMRTex, vUV);
  float metal = clamp(uMR.x * mr.b, 0.0, 1.0);
  float rough = clamp(uMR.y * mr.g, 0.04, 1.0);
  vec3 n = normalize(vNormal);
  vec3 v = normalize(uEye - vPos);
  if (!gl_FrontFacing) n = -n;
  vec3 key = normalize(KEY);
  vec3 diffuse = base.rgb * (1.0 - metal);
  vec3 f0 = mix(vec3(0.04), base.rgb, metal);
  float a = rough * rough;
  float amb = mix(0.12, 0.3, 0.5 + 0.5 * n.y);
  vec3 c = diffuse * (amb + 0.6 * max(dot(n, key), 0.0) + 0.3 * max(dot(n, v), 0.0));
  c += specular(n, v, key, f0, a) * 0.6 + specular(n, v, v, f0, a) * 0.3;
  // Metals have no diffuse: a little of their colour as ambient reflection.
  c += f0 * amb * metal;
  c += uEmissive * texture(uEmTex, vUV).rgb;
  vec3 srgb = toSrgb(c);
  outColor = uAlphaMode == 2 ? vec4(srgb * base.a, base.a) : vec4(srgb, 1.0);
}`;

/** Floats per vertex of an uploaded controller model: position 3, normal 3, uv 2. */
const MODEL_STRIDE = 8;
/**
 * The largest side of a controller model's texture on the GPU (the Touch
 * Plus ships 2048²). Kept at 1024 while the Quest's context loss (#229) is
 * open: a 2048² map with its mipmaps is 21.3 MB, 1024² is 5.3 MB, and each
 * hand has its own map (10.7 MB for the pair instead of 42.7 MB). The
 * controller is at most a few hundred pixels tall on the eye buffer, so 1024
 * with mipmaps and anisotropic filtering loses little.
 */
export const MODEL_TEXTURE_MAX = 1024;
/** The anisotropy of the controller-model textures (when the extension exists; 4 is cheap on a tiler). */
export const MODEL_ANISOTROPY = 4;
const MODEL_ALPHA_MODES = { OPAQUE: 0, MASK: 1, BLEND: 2 };
// glTF's defaults, for a primitive without a material.
const MODEL_DEFAULT_MATERIAL = { baseColor: [1, 1, 1, 1], texture: -1, metallic: 1, roughness: 1, mrTexture: -1,
  emissive: [0, 0, 0], emissiveTexture: -1, alphaMode: 'OPAQUE', alphaCutoff: 0.5, doubleSided: false };

/** The sign of the determinant of a 4×4's upper 3×3 (column-major): negative when it mirrors. */
export function mirrors(m) {
  const det = m[0] * (m[5] * m[10] - m[9] * m[6]) - m[4] * (m[1] * m[10] - m[9] * m[2]) + m[8] * (m[1] * m[6] - m[5] * m[2]);
  return det < 0;
}

function compile(gl, vs, fs) {
  const p = gl.createProgram();
  for (const [type, src] of [[gl.VERTEX_SHADER, vs], [gl.FRAGMENT_SHADER, fs]]) {
    const s = gl.createShader(type);
    gl.shaderSource(s, src);
    gl.compileShader(s);
    if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) {
      throw new Error(`shader: ${gl.getShaderInfoLog(s)}`);
    }
    gl.attachShader(p, s);
  }
  gl.linkProgram(p);
  if (!gl.getProgramParameter(p, gl.LINK_STATUS)) throw new Error(`link: ${gl.getProgramInfoLog(p)}`);
  const u = {};
  const n = gl.getProgramParameter(p, gl.ACTIVE_UNIFORMS);
  for (let i = 0; i < n; i++) {
    const info = gl.getActiveUniform(p, i);
    u[info.name] = gl.getUniformLocation(p, info.name);
  }
  return { p, u };
}

// Unit cube, 12 triangles, outward winding (counter-clockwise from outside).
const CUBE = new Float32Array([
  0, 0, 1, 1, 0, 1, 1, 1, 1, 0, 0, 1, 1, 1, 1, 0, 1, 1, // +z
  1, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0, // -z
  1, 0, 1, 1, 0, 0, 1, 1, 0, 1, 0, 1, 1, 1, 0, 1, 1, 1, // +x
  0, 0, 0, 0, 0, 1, 0, 1, 1, 0, 0, 0, 0, 1, 1, 0, 1, 0, // -x
  0, 1, 1, 1, 1, 1, 1, 1, 0, 0, 1, 1, 1, 1, 0, 0, 1, 0, // +y
  0, 0, 0, 1, 0, 0, 1, 0, 1, 0, 0, 0, 1, 0, 1, 0, 0, 1, // -y
]);

/** Voxels of a 3-D storage of `dims`. */
function voxels(dims) { return dims[0] * dims[1] * dims[2]; }

/** The largest slab of z-planes one step of a write into the capacity uploads
 *  (beginWrite, issue #246): a 256³ 8-bit cube in four steps. */
export const WRITE_SLAB_BYTES = 4 << 20;

/** A prepared cube's skip grid (cube-prep.js), when it was built for this cube and cell size. */
function prepMacro(prep, dims, cell) {
  if (!prep || !prep.macro || prep.cell !== cell) return null;
  const want = dims.map((v) => Math.ceil(v / cell));
  return prep.macro.dims.every((v, i) => v === want[i]) ? prep.macro : null;
}

/** At most this many bytes of zeros a call when a storage is cleared. */
const ZERO_SLAB_BYTES = 4 * 1024 * 1024;

/** The 3-D storage formats the renderer uses: internal format, upload format and type, bytes a voxel. */
function fmt3D(gl, kind) {
  if (kind === 'float16') return { internal: gl.R16F, type: gl.HALF_FLOAT, bpv: 2, Arr: Uint16Array };
  if (kind === 'float32') return { internal: gl.R32F, type: gl.FLOAT, bpv: 4, Arr: Float32Array };
  return { internal: gl.R8, type: gl.UNSIGNED_BYTE, bpv: 1, Arr: Uint8Array };
}

/**
 * Clears the bound TEXTURE_3D's level 0 of `dims` voxels of `kind` ('uint8',
 * 'float16', 'float32') with texSubImage3D of zeros, a slab of whole planes
 * at a time. A texture made with texStorage3D is otherwise "uninitialised"
 * for the browser, which then clears it by itself at its first use, which
 * may be in VR (issue #229).
 */
function zero3D(gl, dims, kind = 'uint8') {
  const f = fmt3D(gl, kind);
  const plane = dims[0] * dims[1];
  const planes = Math.max(1, Math.min(dims[2], Math.floor(ZERO_SLAB_BYTES / Math.max(plane * f.bpv, 1))));
  const zeros = new f.Arr(plane * planes);
  for (let z = 0; z < dims[2]; z += planes) {
    const n = Math.min(planes, dims[2] - z);
    gl.texSubImage3D(gl.TEXTURE_3D, 0, 0, 0, z, dims[0], dims[1], n, gl.RED, f.type,
      n === planes ? zeros : zeros.subarray(0, plane * n));
  }
}
const zeroR8 = (gl, dims) => zero3D(gl, dims, 'uint8');

/** A multi-channel 3-D storage format (the overlay, #357): `channels` 1-4 of
 *  'uint8', 'float16' or 'float32'. {internal, format, type, bpe (bytes an
 *  element), channels, Arr}. */
function fmtC(gl, channels, kind) {
  const T = {
    uint8: { type: gl.UNSIGNED_BYTE, bpe: 1, Arr: Uint8Array, f: [gl.R8, gl.RG8, gl.RGB8, gl.RGBA8] },
    float16: { type: gl.HALF_FLOAT, bpe: 2, Arr: Uint16Array, f: [gl.R16F, gl.RG16F, gl.RGB16F, gl.RGBA16F] },
    float32: { type: gl.FLOAT, bpe: 4, Arr: Float32Array, f: [gl.R32F, gl.RG32F, gl.RGB32F, gl.RGBA32F] },
  }[kind] || null;
  if (!T || !(channels >= 1 && channels <= 4)) throw new Error(`no 3-D storage of ${channels} ${kind} channels`);
  return { internal: T.f[channels - 1], format: [gl.RED, gl.RG, gl.RGB, gl.RGBA][channels - 1], type: T.type, bpe: T.bpe, channels, Arr: T.Arr };
}

/** zero3D for a multi-channel storage (fmtC's `f`), a slab of planes at a time. */
function zeroC(gl, dims, f) {
  const plane = dims[0] * dims[1] * f.channels;
  const planes = Math.max(1, Math.min(dims[2], Math.floor(ZERO_SLAB_BYTES / Math.max(plane * f.bpe, 1))));
  const zeros = new f.Arr(plane * planes);
  for (let z = 0; z < dims[2]; z += planes) {
    const n = Math.min(planes, dims[2] - z);
    gl.texSubImage3D(gl.TEXTURE_3D, 0, 0, 0, z, dims[0], dims[1], n, f.format, f.type, n === planes ? zeros : zeros.subarray(0, plane * n));
  }
}

function params3D(gl, filter) {
  gl.texParameteri(gl.TEXTURE_3D, gl.TEXTURE_MIN_FILTER, filter);
  gl.texParameteri(gl.TEXTURE_3D, gl.TEXTURE_MAG_FILTER, filter);
  for (const k of [gl.TEXTURE_WRAP_S, gl.TEXTURE_WRAP_T, gl.TEXTURE_WRAP_R]) gl.texParameteri(gl.TEXTURE_3D, k, gl.CLAMP_TO_EDGE);
}

export class Renderer {
  constructor(gl) {
    this.gl = gl;
    // True while a WebXR session runs (main.js): no 3-D texture is allocated
    // then (issue #229, xr-gl-guard.js). The guard is on the context itself,
    // so the layers' and any other code's 3-D allocations are refused too.
    this.xrActive = false;
    this.xrSession = null;         // the session that owns the flag (issue #305, main.js xrFlag)
    this.onTex3DInXR = null;       // (call name) => void: the page logs it
    this.onGpuAllocFailed = null;  // ({kind, bytes, dims}) => void: a capacity or overlay storage the GPU refused (#894)
    this.tex3dGuard = guardTex3D(gl, () => this.xrActive, (name) => { if (this.onTex3DInXR) this.onTex3DInXR(name); });
    // Every texture and buffer made on this context, in bytes by kind (#894):
    // the measurement record's gpu figures and the HUD's total.
    this.gpuMem = trackGpuMemory(gl);
    this._panels = new Set();      // createPanel() handles, re-made by restore()
    this._cmap = 'viridis';
    this._volume = null;           // the last setVolume() input, for restore()
    this.slot = null;              // the volume on show (prepareVolume), its textures
    this._slots = new Set();       // every volume prepared and not released
    // The fixed-capacity storage (issue #235): two banks (the cube on show and
    // the next one) and one selection mask, allocated outside VR; a cube that
    // fits is written into the bank not on show, in VR too. null when none.
    this.cap = null;
    this._capPlan = null;          // {dims, encoding, cell} of this.cap, for restore()
    // The overlay storage (issue #357): one multi-channel texture and its skip
    // grid, allocated outside VR beside the capacity; null when none.
    this.ov = null;
    this._ovPlan = null;           // {dims, channels, encoding, cell}, for restore()
    this._ovInput = null;          // the overlay on show: {data, dims, channels, fields, encoding, prep}, for restore()
    this._ovMaps = [];
    this._pieceMaps = [];          // the exploded view's colour maps, one a piece (#371)
    this._maskInput = null;
    this._lineSegs = {};           // target name -> the last segments
    this._labels = null;
    this._labelCanvas = null;      // one canvas for the label atlas, reused (issue #226)
    this._models = new Set();      // uploadModel() handles, uploaded again by restore()
    this._vp = new Float32Array(16);
    this._eye = new Float32Array(3);
    this._init();
  }

  /** The GL objects: made at construction and again after a context loss. */
  _init() {
    const gl = this.gl;
    this.vol = compile(gl, VOL_VS, VOL_FS);
    this.volOv = compile(gl, VOL_VS, VOL_OV_FS);     // overlaid fields (#357)
    this.line = compile(gl, LINE_VS, LINE_FS);
    this.label = compile(gl, LABEL_VS, TEX_FS);
    this.quad = compile(gl, QUAD_VS, TEX_FS);
    this.meshProg = compile(gl, MESH_VS, MESH_FS);
    this.modelProg = compile(gl, MODEL_VS, MODEL_FS);
    this.maxTex3D = gl.getParameter(gl.MAX_3D_TEXTURE_SIZE);

    this.cubeVao = gl.createVertexArray();
    gl.bindVertexArray(this.cubeVao);
    const cb = gl.createBuffer();
    gl.bindBuffer(gl.ARRAY_BUFFER, cb);
    gl.bufferData(gl.ARRAY_BUFFER, CUBE, gl.STATIC_DRAW);
    const loc = gl.getAttribLocation(this.vol.p, 'aPos');
    gl.enableVertexAttribArray(loc);
    gl.vertexAttribPointer(loc, 3, gl.FLOAT, false, 0, 0);
    // The overlay's program may place aPos elsewhere: a vertex array of its own.
    this.ovCubeVao = gl.createVertexArray();
    gl.bindVertexArray(this.ovCubeVao);
    gl.bindBuffer(gl.ARRAY_BUFFER, cb);
    const locOv = gl.getAttribLocation(this.volOv.p, 'aPos');
    gl.enableVertexAttribArray(locOv);
    gl.vertexAttribPointer(locOv, 3, gl.FLOAT, false, 0, 0);

    const lineVao = () => {
      const vao = gl.createVertexArray();
      const buf = gpuKind(gl, gl.createBuffer(), 'ui');
      gl.bindVertexArray(vao);
      gl.bindBuffer(gl.ARRAY_BUFFER, buf);
      const lp = gl.getAttribLocation(this.line.p, 'aPos');
      const lc = gl.getAttribLocation(this.line.p, 'aColor');
      gl.enableVertexAttribArray(lp);
      gl.vertexAttribPointer(lp, 3, gl.FLOAT, false, 28, 0);
      gl.enableVertexAttribArray(lc);
      gl.vertexAttribPointer(lc, 4, gl.FLOAT, false, 28, 12);
      return { vao, buf, count: 0, capacity: 0 };
    };
    this.boxLines = lineVao();     // box, ticks: rebuilt when the clip box changes
    this.tmpLines = lineVao();     // controllers: rebuilt every frame
    this.selLines = lineVao();     // selections (model space): rebuilt when they change
    this.cropLines = lineVao();    // the spatial crop's box (#277, model space): rebuilt when it changes
    this.pselLines = lineVao();    // a point table's box selection (#259, model space): rebuilt when it changes
    this.planeLines = lineVao();   // the clipping plane's outline and arrow (#369, model space): rebuilt when it changes

    this.labelVao = gl.createVertexArray();
    this.labelBuf = gpuKind(gl, gl.createBuffer(), 'ui');
    gl.bindVertexArray(this.labelVao);
    gl.bindBuffer(gl.ARRAY_BUFFER, this.labelBuf);
    const LS = LABEL_STRIDE * 4;
    for (const [name, n, off] of [['aCenter', 3, 0], ['aOffset', 2, 3], ['aUV', 2, 5], ['aRight', 3, 7], ['aUp', 3, 10], ['aURange', 2, 13]]) {
      const loc2 = gl.getAttribLocation(this.label.p, name);
      if (loc2 < 0) continue;
      gl.enableVertexAttribArray(loc2);
      gl.vertexAttribPointer(loc2, n, gl.FLOAT, false, LS, off * 4);
    }
    this.labelCount = 0;
    this.labelTex = gpuKind(gl, gl.createTexture(), 'ui');
    this.labelTexSize = null;      // [w, h] of its storage: re-specified only when it changes

    // Controllers and hands (issue #226): one world-space triangle list a frame.
    this.meshVao = gl.createVertexArray();
    this.meshBuf = gpuKind(gl, gl.createBuffer(), 'ui');
    gl.bindVertexArray(this.meshVao);
    gl.bindBuffer(gl.ARRAY_BUFFER, this.meshBuf);
    const MS = MESH_STRIDE * 4;
    for (const [name, n, off] of [['aPos', 3, 0], ['aNormal', 3, 3], ['aColor', 4, 6]]) {
      const loc3 = gl.getAttribLocation(this.meshProg.p, name);
      if (loc3 < 0) continue;
      gl.enableVertexAttribArray(loc3);
      gl.vertexAttribPointer(loc3, n, gl.FLOAT, false, MS, off * 4);
    }
    this.meshCount = 0;
    this.meshCapacity = 0;
    // A white texel for the controller-model materials without a texture.
    this.whiteTex = gpuKind(gl, gl.createTexture(), 'ui');
    gl.bindTexture(gl.TEXTURE_2D, this.whiteTex);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, 1, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array([255, 255, 255, 255]));
    this.modelDraws = 0;           // controller-model draw calls in the last drawModels()
    this._faceState = { saved: false, cull: false, mode: 0, front: 0 };   // drawModels' culling state, kept to restore
    this.aniso = gl.getExtension('EXT_texture_filter_anisotropic');
    this.modelAniso = this.aniso ? Math.min(MODEL_ANISOTROPY, gl.getParameter(this.aniso.MAX_TEXTURE_MAX_ANISOTROPY_EXT)) : 1;

    this.quadVao = gl.createVertexArray();
    gl.bindVertexArray(this.quadVao);
    const qb = gl.createBuffer();
    gl.bindBuffer(gl.ARRAY_BUFFER, qb);
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([
      -0.5, -0.5, 0, 1, 0.5, -0.5, 1, 1, 0.5, 0.5, 1, 0, -0.5, -0.5, 0, 1, 0.5, 0.5, 1, 0, -0.5, 0.5, 0, 0,
    ]), gl.STATIC_DRAW);
    const q0 = gl.getAttribLocation(this.quad.p, 'aPos');
    const q1 = gl.getAttribLocation(this.quad.p, 'aUV');
    gl.enableVertexAttribArray(q0); gl.vertexAttribPointer(q0, 2, gl.FLOAT, false, 16, 0);
    gl.enableVertexAttribArray(q1); gl.vertexAttribPointer(q1, 2, gl.FLOAT, false, 16, 8);
    gl.bindVertexArray(null);

    this.lut = gl.createTexture();
    this.setColormap(this._cmap);
    // The overlay's LUT atlas (#357): a 2-D texture, re-specified when the
    // fields' maps change (2-D textures are safe in VR, #229).
    this.ovLut = gl.createTexture();
    this.setOverlayColormaps(this._ovMaps || []);
    // The exploded view's atlas (#371): one row a piece, immutable storage
    // made here, rows written with texSubImage2D (nothing allocated in VR).
    this.pieceLut = gl.createTexture();
    gl.bindTexture(gl.TEXTURE_2D, this.pieceLut);
    gl.texStorage2D(gl.TEXTURE_2D, 1, gl.RGBA8, 256, LUT_ROWS);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
    this.setPieceColormaps(this._pieceMaps || []);
    this.volTex = null;
    this.macroTex = null;
    // The selection overlay of a volume without a mask storage of its own
    // (none on show, the benchmark's): one zero voxel, so the sampler is
    // never unbound. Allocated here, never in VR (issue #229).
    this.emptyMaskTex = gpuKind(gl, gl.createTexture(), 'mask');
    gl.bindTexture(gl.TEXTURE_3D, this.emptyMaskTex);
    gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
    gl.texStorage3D(gl.TEXTURE_3D, 1, gl.R8, 1, 1, 1);
    params3D(gl, gl.NEAREST);
    zeroR8(gl, [1, 1, 1]);
    this.maskTex = this.emptyMaskTex;
    this.mask = null;
    this.timer = gl.getExtension('EXT_disjoint_timer_query_webgl2');
    this.queries = [];
    this.activeQuery = null;
    this.gpuMs = -1;
  }

  /**
   * After a lost WebGL context is restored (epic #166): every GL object is
   * made again and what was on show uploaded again from what the page still
   * holds (the cube's voxels, the mask, the lines, the labels, the panels'
   * canvases). Throws when the context cannot make them (still lost).
   */
  restore() {
    // Every volume prepared before the loss is gone with its textures; the
    // one on show is prepared again from its voxels (outside VR: a session
    // cannot outlive a lost context, and the page restores after it ends).
    for (const s of this._slots) s.lost = true;
    this._slots.clear();
    this.slot = null;
    this.cap = null;               // its textures went with the context
    this.textureBytes = 0;
    this.dims = null;
    this.store = null;
    this.macroDims = null;
    const maskInput = this._maskInput;     // useVolume() clears it
    const layer = this._layer;             // and the mask layer (#282)
    const ovPlan = this._ovPlan, ovInput = this._ovInput && this.ov && this.ov.shown ? this._ovInput : null;
    this.ov = null;                        // its textures went with the context
    this._ovInput = null;
    this._init();
    const plan = this._capPlan;
    this.capacityError = '';
    if (plan) {
      // A capacity the restored context cannot hold: none (the cube in storage
      // of its own, cubes in VR wait), and the rest restored all the same.
      try { this.allocCapacity(plan.dims, plan.encoding, plan.cell); } catch (e) { this.capacityError = String(e.message || e); }
    }
    if (ovPlan) {
      try {
        this.allocOverlay(ovPlan.dims, ovPlan.channels, ovPlan.encoding, ovPlan.cell);
        if (ovInput) this.showOverlay(this.writeOverlay(ovInput, ovPlan.cell, ovInput.prep), ovInput);
      } catch (e) { this.overlayError = String(e.message || e); }
    }
    if (this._volume) this.showVolume(this._volume, this._volume.cell);
    if (layer && this.slot) this._layer = layer;
    if ((maskInput || layer) && this.slot) this.setMask(maskInput);
    for (const [name, segs] of Object.entries(this._lineSegs)) if (this[name]) this.setLines(segs, this[name]);
    if (this._labels) this.setLabels(this._labels);
    for (const h of this._panels) {
      h.tex = this._panelTexture();
      h.size = null;
      if (h.canvas) this.updatePanel(h, h.canvas);
    }
    for (const h of this._models) this._restoreModel(h);
  }

  /**
   * What the renderer holds on the GPU now (issue #226): textures and their
   * bytes by kind, as allocated (not as the driver may pad them).
   */
  gpuStats() {
    const panelBytes = [...this._panels].reduce((a, h) => a + (h.size ? h.size[0] * h.size[1] * 4 : 0), 0);
    const s = this.slot;
    const cap = this.cap;
    const inCap = !!(s && cap && s.cap === cap);
    const labelBytes = this.labelTexSize ? this.labelTexSize[0] * this.labelTexSize[1] * 4 : 0;
    // The volume on show: its storage (a capacity bank's whole storage when
    // it sits in one), its skip grid and the mask storage it draws with.
    const vol = !s ? 0 : inCap ? cap.volBytes : s.textureBytes;
    const macro = !s ? 0 : inCap ? cap.macroBytes : s.macroBytes;
    const maskBytes = !s ? 0 : inCap ? cap.maskBytes : s.maskBytes;
    // Volumes prepared with storages of their own beside the one on show (the benchmark's).
    let otherBytes = 0, others = 0, ownBytes = 0;
    for (const o of this._slots) {
      if (o.cap) continue;
      const b = o.textureBytes + o.macroBytes + o.maskBytes;
      ownBytes += b;
      if (o !== s) { otherBytes += b; others++; }
    }
    const capacityBytes = cap ? cap.totalBytes : 0;
    const ov = this.ov;
    const overlayBytes = ov ? ov.totalBytes : 0;
    let modelBytes = 0;
    for (const h of this._models) modelBytes += h.bytes;
    // The capacity's other bank, not on show (or all of it, with a volume of its own on show).
    const spareBytes = !cap ? 0 : inCap ? cap.totalBytes - vol - macro - maskBytes : cap.totalBytes;
    return { panels: this._panels.size, panelBytes, maskBytes, labelBytes, volumeBytes: vol, macroBytes: macro,
      otherVolumes: others, otherVolumeBytes: otherBytes,
      capacity: cap ? { dims: cap.dims.slice(), encoding: cap.encoding, cell: cap.cell, banks: cap.banks.length,
        volumeBytes: cap.volBytes, macroBytes: cap.macroBytes, maskBytes: cap.maskBytes, totalBytes: cap.totalBytes,
        spareBytes, onShow: inCap } : null,
      capacityBytes,
      overlay: ov ? { dims: ov.dims.slice(), channels: ov.channels, encoding: ov.encoding, volumeBytes: ov.volBytes, macroBytes: ov.macroBytes,
        totalBytes: ov.totalBytes, onShow: !!ov.shown } : null,
      overlayBytes,
      // Everything the cubes hold on the GPU: the capacity, the overlay storage and the storages of their own.
      cubeBytes: capacityBytes + overlayBytes + ownBytes,
      models: this._models.size, modelBytes,
      totalBytes: panelBytes + labelBytes + capacityBytes + overlayBytes + ownBytes + modelBytes + 256 * 4 + 1 + 2 * 256 * 4 * LUT_ROWS };
  }

  setColormap(name) {
    const gl = this.gl;
    this._cmap = name;
    gl.bindTexture(gl.TEXTURE_2D, this.lut);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, 256, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, colormapTable(name));
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
  }

  /**
   * A volume's textures, allocated and filled now: the cube (R8 or R16F),
   * its empty-space grid (R32F) and, unless `mask` is false, the selection
   * mask's storage over the whole reduced grid (R8, one byte a voxel, zeroed).
   * Every one is immutable storage (texStorage3D) filled with texSubImage3D,
   * so nothing is left for the browser to clear later. Never in VR (issue
   * #229): throws a `tex3d-in-xr` Error before touching the GPU. Returns the
   * slot, to be shown with useVolume() and given back with releaseVolume().
   * `prep`: the cube's skip grid already built (cube-prep.js, issue #246).
   */
  prepareVolume({ data, dims, encoding }, cell = 8, { mask = true, prep = null } = {}) {
    if (this.xrActive) throw tex3dInXRError('prepareVolume');
    const gl = this.gl;
    const [w, h, d] = dims;
    if (Math.max(w, h, d) > this.maxTex3D) {
      throw new Error(`${w} x ${h} x ${d} exceeds this GPU's 3-D texture limit (${this.maxTex3D}): use a larger binning factor.`);
    }
    const u8 = encoding === 'uint8';
    const t0 = performance.now();
    const volTex = gpuKind(gl, gl.createTexture(), 'volume');
    gl.bindTexture(gl.TEXTURE_3D, volTex);
    gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
    gl.texStorage3D(gl.TEXTURE_3D, 1, u8 ? gl.R8 : gl.R16F, w, h, d);
    gl.texSubImage3D(gl.TEXTURE_3D, 0, 0, 0, 0, w, h, d, gl.RED, u8 ? gl.UNSIGNED_BYTE : gl.HALF_FLOAT, data);
    params3D(gl, gl.LINEAR);
    const t1 = performance.now();
    const ready = prepMacro(prep, dims, cell);
    const macro = ready || buildMacrocells(data, dims, encoding, cell);
    const t2 = performance.now();
    const macroTex = gpuKind(gl, gl.createTexture(), 'volume');
    gl.bindTexture(gl.TEXTURE_3D, macroTex);
    gl.texStorage3D(gl.TEXTURE_3D, 1, gl.R32F, macro.dims[0], macro.dims[1], macro.dims[2]);
    gl.texSubImage3D(gl.TEXTURE_3D, 0, 0, 0, 0, macro.dims[0], macro.dims[1], macro.dims[2], gl.RED, gl.FLOAT, macro.data);
    params3D(gl, gl.NEAREST);
    let maskTex = null;
    if (mask) {
      maskTex = gpuKind(gl, gl.createTexture(), 'mask');
      gl.bindTexture(gl.TEXTURE_3D, maskTex);
      gl.texStorage3D(gl.TEXTURE_3D, 1, gl.R8, w, h, d);
      params3D(gl, gl.NEAREST);
      zeroR8(gl, dims);
    }
    const t3 = performance.now();
    const slot = {
      volTex, macroTex, maskTex, dims: [w, h, d], store: [w, h, d], encoding, cell, macroDims: macro.dims, macroData: macro.data, cap: null,
      textureBytes: voxels(dims) * (u8 ? 1 : 2), macroBytes: voxels(macro.dims) * 4, maskBytes: mask ? voxels(dims) : 0,
      uploadMs: t1 - t0, macroMs: ready ? prep.ms : t2 - t1, maskMs: t3 - t2, lost: false, released: false,
    };
    this._slots.add(slot);
    return slot;
  }

  /**
   * Shows a prepared volume: no GPU allocation, so it may be called in VR.
   * The selection shown on the previous volume is cleared.
   */
  useVolume(slot) {
    if (!slot || slot.lost || slot.released) throw new Error('that volume is no longer on the GPU');
    if (slot !== this.region) this.region = null;
    if (slot !== this.slot) { this.mask = null; this._maskInput = null; this._layer = null; }
    this.slot = slot;
    this.volTex = slot.volTex;
    this.macroTex = slot.macroTex;
    this.maskTex = slot.maskTex || this.emptyMaskTex;
    this.dims = slot.dims;
    this.store = slot.store;
    this.encoding = slot.encoding;
    this.cell = slot.cell;
    this.macroDims = slot.macroDims;
    this.textureBytes = slot.textureBytes;
    return slot;
  }

  /** Gives a prepared volume's textures back (not the one on show). */
  releaseVolume(slot) {
    if (!slot || slot.released || slot === this.slot) return;
    slot.released = true;
    this._slots.delete(slot);
    if (slot.cap && slot.cap.banks[slot.bank].slot === slot) slot.cap.banks[slot.bank].slot = null;
    if (slot.lost || slot.cap) return;     // a capacity bank's textures stay with the capacity
    const gl = this.gl;
    for (const t of [slot.volTex, slot.macroTex, slot.maskTex]) if (t) gl.deleteTexture(t);
  }

  /**
   * Upload the reduced cube and show it (prepareVolume, then useVolume; the
   * volume shown before is released). Not in VR (issue #229): the page keeps
   * a cube that arrives in VR until the session ends (main.js installCube).
   * Returns the timings and the texture size.
   */
  setVolume({ data, dims, encoding }, cell = 8, prep = null) {
    // A volume of its own on show is given back before the new one is
    // allocated (#894): the GPU never holds two cubes' storages at once, so
    // the device's share (quality.cubeBudget) bounds the peak too. Should the
    // upload fail, nothing is drawn until the next cube. In VR prepareVolume
    // refuses before allocating anything, and the cube on show stays.
    if (!this.xrActive) this._dropShown();
    const slot = this.prepareVolume({ data, dims, encoding }, cell, { prep });
    const old = this.slot;
    this._volume = { data, dims, encoding, cell };
    slot.volume = this._volume;
    this.useVolume(slot);
    if (old) this.releaseVolume(old);
    return { uploadMs: slot.uploadMs, macroMs: slot.macroMs, maskMs: slot.maskMs, textureBytes: slot.textureBytes };
  }

  /**
   * The fixed-capacity storage (issue #235), allocated now, outside VR:
   * two banks of `dims` voxels of `encoding` with their skip grids, and one
   * selection mask of `dims`, every one immutable storage zeroed with
   * texSubImage3D (nothing left for the browser to clear in VR). A capacity
   * held before is given back first; a cube on show in it must be shown
   * again (showVolume) by the caller. Throws `tex3d-in-xr` in VR.
   */
  allocCapacity(dims, encoding, cell = 8) {
    if (this.xrActive) throw tex3dInXRError('allocCapacity');
    if (Math.max(...dims) > this.maxTex3D) throw new Error(`a capacity of ${dims.join(' x ')} exceeds this GPU's 3-D texture limit (${this.maxTex3D})`);
    this.releaseCapacity();
    const gl = this.gl;
    const f = fmt3D(gl, encoding);
    const macroDims = dims.map((v) => Math.ceil(v / cell));
    gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
    const t0 = performance.now();
    // WebGL reports a failed allocation (out of memory) as a GL error, not an
    // exception: the errors pending before are cleared, those after checked,
    // and on any failure every texture made here is deleted and it throws.
    for (let i = 0; i < 16 && gl.getError(); i++) { /* clear earlier errors */ }
    const made = [];
    const make = (d, kind, filter, use = 'volume') => {
      const t = gpuKind(gl, gl.createTexture(), use);
      made.push(t);
      gl.bindTexture(gl.TEXTURE_3D, t);
      gl.texStorage3D(gl.TEXTURE_3D, 1, fmt3D(gl, kind).internal, d[0], d[1], d[2]);
      params3D(gl, filter);
      zero3D(gl, d, kind);
      return t;
    };
    let banks, maskTex;
    try {
      banks = [0, 1].map(() => ({ volTex: make(dims, encoding, gl.LINEAR), macroTex: make(macroDims, 'float32', gl.NEAREST), slot: null }));
      maskTex = make(dims, 'uint8', gl.NEAREST, 'mask');
      const err = gl.getError();
      if (err && err !== gl.NO_ERROR) {
        // The request is in the GPU count's peak (gpu-mem.js counts what is asked): said so.
        this._allocFailed('volume', made, dims);
        throw new Error(`the capacity ${dims.join(' x ')} could not be allocated (GL error ${err})`);
      }
    } catch (e) {
      for (const t of made) gl.deleteTexture(t);
      throw e;
    }
    const volBytes = voxels(dims) * f.bpv, macroBytes = voxels(macroDims) * 4, maskBytes = voxels(dims);
    this.cap = { dims: dims.slice(), encoding, cell, macroDims, banks, maskTex, volBytes, macroBytes, maskBytes,
      totalBytes: 2 * (volBytes + macroBytes) + maskBytes, allocMs: performance.now() - t0 };
    this._capPlan = { dims: dims.slice(), encoding, cell };
    return this.cap;
  }

  /**
   * Outside VR: the capacity replaced by `plan` ({dims, encoding, cell}, or
   * null for none). The old one is given back first (never both at once on
   * the GPU). With `reshow`, a cube on show in the old capacity is shown
   * again from its voxels (in the new capacity, or in storage of its own
   * when it no longer fits) with its selection, and so is a cube in storage
   * of its own that the new capacity holds (its storage given back). Without
   * `reshow` the caller shows another cube right after: the cube on show,
   * if it is the last one shown with its voxels, is given back first, so the
   * GPU never holds it beside the new capacity.
   */
  reallocCapacity(plan, { reshow = true } = {}) {
    if (this.xrActive) throw tex3dInXRError('reallocCapacity');
    const s = this.slot;
    const inCap = !!(s && this.cap && s.cap === this.cap);
    const ownShown = !!(s && !s.cap && s.volume && s.volume === this._volume);   // setVolume's, not the benchmark's
    const vol = this._volume, mask = this._maskInput, layer = this._layer;
    // Given back before the new capacity is allocated (never both on the GPU);
    // shown again from its voxels after, when asked.
    if (ownShown && (!reshow || (vol && vol.data))) this._dropShown();
    this.releaseCapacity();
    if (plan) this.allocCapacity(plan.dims, plan.encoding, plan.cell ?? 8);
    if (reshow && vol && vol.data && (inCap || ownShown)) {
      this.showVolume(vol, vol.cell);
      if (layer && this.slot) this._layer = layer;
      if (mask || layer) this.setMask(mask);
    }
  }

  /** The volume of its own on show given back, nothing drawn until the next one. */
  _dropShown() {
    const s = this.slot;
    if (!s || s.cap) return;
    this.slot = null;
    this.volTex = null; this.macroTex = null; this.maskTex = this.emptyMaskTex;
    this.mask = null; this._maskInput = null;
    this.dims = null; this.store = null; this.macroDims = null;
    this.releaseVolume(s);
  }

  /** Gives the capacity back (outside VR). A cube on show in it is no longer drawn. */
  releaseCapacity() {
    const cap = this.cap;
    this._capPlan = null;
    if (!cap) return;
    this.cap = null;
    for (const b of cap.banks) {
      if (b.slot) { b.slot.released = true; this._slots.delete(b.slot); b.slot = null; }
    }
    if (this.slot && this.slot.cap === cap) {
      this.slot = null;
      this.volTex = null; this.macroTex = null; this.maskTex = this.emptyMaskTex;
      this.mask = null; this._maskInput = null;
      this.dims = null; this.store = null; this.macroDims = null;
    }
    const gl = this.gl;
    for (const b of cap.banks) { gl.deleteTexture(b.volTex); gl.deleteTexture(b.macroTex); }
    gl.deleteTexture(cap.maskTex);
  }

  /** A 3-D storage the GPU refused: the bytes asked for (as the GPU count has
   *  them) to onGpuAllocFailed, before they are deleted. */
  _allocFailed(kind, made, dims) {
    if (!this.onGpuAllocFailed) return;
    try { this.onGpuAllocFailed({ kind, bytes: this.gpuMem.bytesOf(made), dims: dims.slice() }); } catch { /* reporting never breaks the cleanup */ }
  }

  /** Does a cube of `dims` and `encoding` fit the capacity (written into it, in VR too)? */
  fitsCapacity({ dims, encoding }, cell = 8) {
    const c = this.cap;
    return !!c && c.encoding === encoding && c.cell === cell && fitsStore(dims, c.dims);
  }

  /**
   * Writes a cube into the capacity's bank not on show (texSubImage3D only:
   * allowed in VR) and returns its slot, to be shown with useVolume(). The
   * cube fills the bank's corner [0, dims), with a one-voxel apron
   * (apronBlocks) and its skip grid in the corner of the bank's grid; what
   * lies beyond, from an earlier cube, is never read. A slot written into
   * the same bank before is given back.
   */
  writeVolume(cube, cell = 8, prep = null) {
    const job = this.beginWrite(cube, cell, prep);
    while (!job.step(Infinity)) { /* all at once */ }
    return job.slot;
  }

  /**
   * The same write in steps (issue #246), so that a long one can be spread
   * over several frames: each step(budgetMs) writes at least one slab of
   * whole z-planes (at most WRITE_SLAB_BYTES), then more while the budget
   * lasts, then the apron, then the skip grid (built here unless `prep`
   * holds it), and returns true once all is written (`job.slot` then set).
   * The bank written is never the one on show, so the cube drawn meanwhile
   * is untouched. Another write, the capacity given back or a lost context
   * cancels it: step() then throws an Error with code `write-cancelled`.
   */
  beginWrite({ data, dims, encoding }, cell = 8, prep = null) {
    const cap = this.cap;
    if (!this.fitsCapacity({ dims, encoding }, cell)) throw new Error(`${dims.join(' x ')} ${encoding} does not fit the capacity`);
    const gl = this.gl;
    const f = fmt3D(gl, encoding);
    const shown = this.slot && this.slot.cap === cap ? this.slot.bank : -1;
    const bi = shown === 0 ? 1 : 0;
    const bank = cap.banks[bi];
    if (bank.job) bank.job.cancelled = true;
    if (bank.slot) { bank.slot.released = true; this._slots.delete(bank.slot); bank.slot = null; }
    const [w, h, d] = dims;
    const slab = Math.max(1, Math.min(d, Math.floor(WRITE_SLAB_BYTES / (w * h * f.bpv))));
    const renderer = this;
    let z = 0, stage = 0, uploadMs = 0, macroMs = 0, macro = null;
    const job = {
      cancelled: false, slot: null, slabs: Math.ceil(d / slab), steps: 0, maxStepMs: 0,
      step(budgetMs = Infinity) {
        if (job.slot) return true;
        if (job.cancelled || renderer.cap !== cap || bank.job !== job || gl.isContextLost()) {
          job.cancelled = true;
          if (bank.job === job) bank.job = null;
          const e = new Error('the write into the capacity was cancelled');
          e.code = 'write-cancelled';
          throw e;
        }
        const t0 = performance.now();
        let build = 0;
        do {
          if (stage === 0) {
            const n = Math.min(slab, d - z);
            // Whole z-planes: a view of the cube's voxels, not a copy.
            const part = n === d ? data : data.subarray(z * w * h, (z + n) * w * h);
            gl.bindTexture(gl.TEXTURE_3D, bank.volTex);
            gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
            gl.texSubImage3D(gl.TEXTURE_3D, 0, 0, 0, z, w, h, n, gl.RED, f.type, part);
            z += n;
            if (z >= d) stage = 1;
          } else if (stage === 1) {
            const sameStore = prep && prep.apron && prep.store && prep.store.every((v, i) => v === cap.dims[i]);
            gl.bindTexture(gl.TEXTURE_3D, bank.volTex);
            gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
            for (const a of sameStore ? prep.apron : apronBlocks(data, dims, cap.dims)) {
              gl.texSubImage3D(gl.TEXTURE_3D, 0, a.offset[0], a.offset[1], a.offset[2], a.size[0], a.size[1], a.size[2], gl.RED, f.type, a.data);
            }
            stage = 2;
          } else {
            macro = prepMacro(prep, dims, cell);
            if (macro) macroMs = prep.ms;
            else {
              const tb = performance.now();
              macro = buildMacrocells(data, dims, encoding, cell);
              build = macroMs = performance.now() - tb;
            }
            gl.bindTexture(gl.TEXTURE_3D, bank.macroTex);
            gl.texSubImage3D(gl.TEXTURE_3D, 0, 0, 0, 0, macro.dims[0], macro.dims[1], macro.dims[2], gl.RED, gl.FLOAT, macro.data);
            stage = 3;
          }
        } while (stage < 3 && performance.now() - t0 < budgetMs);
        const ms = performance.now() - t0;
        uploadMs += ms - build;
        job.steps++;
        job.maxStepMs = Math.max(job.maxStepMs, ms);
        if (stage < 3) return false;
        const slot = {
          volTex: bank.volTex, macroTex: bank.macroTex, maskTex: cap.maskTex, dims: [w, h, d], store: cap.dims.slice(), encoding, cell,
          macroDims: macro.dims, macroData: macro.data, cap, bank: bi,
          textureBytes: voxels(dims) * f.bpv, macroBytes: voxels(macro.dims) * 4, maskBytes: 0,
          uploadMs, macroMs, maskMs: 0, lost: false, released: false,
        };
        bank.slot = slot;
        bank.job = null;
        renderer._slots.add(slot);
        job.slot = slot;
        return true;
      },
    };
    bank.job = job;
    return job;
  }

  /**
   * Shows a cube: written into the capacity when it fits (in VR too), else
   * uploaded into storage of its own (setVolume; refused in VR with a
   * `tex3d-in-xr` error, before anything changes). A volume of its own shown
   * before is given back. Returns the timings and the texture size. `prep`:
   * the cube's skip grid and apron already computed (cube-prep.js).
   */
  showVolume({ data, dims, encoding }, cell = 8, prep = null) {
    if (!this.fitsCapacity({ dims, encoding }, cell)) return this.setVolume({ data, dims, encoding }, cell, prep);
    return this.showWritten(this.writeVolume({ data, dims, encoding }, cell, prep), { data, dims, encoding });
  }

  /** A cube written into the capacity (writeVolume, beginWrite) put on show;
   *  a volume of its own shown before is given back. */
  /**
   * The crop's region in more detail (issue #328) put on show from a written
   * slot. The selection and the mask layer are on the coarse cube's grid:
   * kept, not drawn, while the region is on show (setMask stores them).
   */
  showRegion(slot, cube) {
    const keep = { sel: this._maskInput, layer: this._layer };
    // The coarse cube stays the volume a lost context is restored from
    // (restore()): the region is never put back as if it were the cube.
    const coarse = this._volume;
    const up = this.showWritten(slot, cube);
    this._volume = coarse;
    this.region = slot;
    this._maskInput = keep.sel;
    this._layer = keep.layer;
    this.mask = null;
    return up;
  }

  /** Back to the coarse cube's slot (still in its bank), with its selection
   *  and mask layer drawn again. */
  showCoarse(slot, cube) {
    const keep = { sel: this._maskInput, layer: this._layer };
    this.region = null;
    const up = this.showWritten(slot, cube);
    if (keep.sel || keep.layer) {
      this._maskInput = keep.sel;
      this.setMaskLayer(keep.layer);
    }
    return up;
  }

  showWritten(slot, { data, dims, encoding }) {
    const old = this.slot;
    this.region = null;              // a cube or the coarse cube: showRegion sets it again
    this._volume = { data, dims, encoding, cell: slot.cell };
    this.useVolume(slot);
    if (old && !old.cap) this.releaseVolume(old);
    return { uploadMs: slot.uploadMs, macroMs: slot.macroMs, maskMs: 0, textureBytes: slot.textureBytes, capacity: true };
  }

  // ── Overlaid fields (issue #357, overlay.js) ───────────────────────────────

  /** The overlay's colour maps (one name a field) into the LUT atlas. */
  setOverlayColormaps(names) {
    const gl = this.gl;
    this._ovMaps = names.slice();
    gl.bindTexture(gl.TEXTURE_2D, this.ovLut);
    gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, 256, LUT_ROWS, 0, gl.RGBA, gl.UNSIGNED_BYTE, lutAtlas(names));
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
  }

  /** The exploded view's colour maps (#371), one name a piece, into its
   *  atlas (texSubImage2D only: allowed in VR). */
  setPieceColormaps(names) {
    const gl = this.gl;
    this._pieceMaps = names.slice();
    gl.bindTexture(gl.TEXTURE_2D, this.pieceLut);
    gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
    gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 256, LUT_ROWS, gl.RGBA, gl.UNSIGNED_BYTE, lutAtlas(names));
  }

  /**
   * The overlay storage, allocated now, outside VR (throws `tex3d-in-xr` in
   * VR): one texture of `dims` voxels and `channels` (2: RG8, 3: RGB8; R/RG/
   * RGB16F for float16) and its skip grid (RGBA32F), both immutable storage
   * zeroed with texSubImage3D. An overlay storage held before is given back
   * first; an overlay on show in it is no longer drawn.
   */
  allocOverlay(dims, channels, encoding = 'uint8', cell = 8) {
    if (this.xrActive) throw tex3dInXRError('allocOverlay');
    if (Math.max(...dims) > this.maxTex3D) throw new Error(`an overlay of ${dims.join(' x ')} exceeds this GPU's 3-D texture limit (${this.maxTex3D})`);
    this.releaseOverlay();
    const gl = this.gl;
    const f = fmtC(gl, channels, encoding);
    const macroDims = dims.map((v) => Math.ceil(v / cell));
    const t0 = performance.now();
    for (let i = 0; i < 16 && gl.getError(); i++) { /* clear earlier errors */ }
    const made = [];
    const make = (d, ff, filter) => {
      const t = gpuKind(gl, gl.createTexture(), 'overlay');
      made.push(t);
      gl.bindTexture(gl.TEXTURE_3D, t);
      gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
      gl.texStorage3D(gl.TEXTURE_3D, 1, ff.internal, d[0], d[1], d[2]);
      params3D(gl, filter);
      zeroC(gl, d, ff);
      return t;
    };
    let volTex, macroTex;
    try {
      volTex = make(dims, f, gl.LINEAR);
      macroTex = make(macroDims, fmtC(gl, 4, 'float32'), gl.NEAREST);
      const err = gl.getError();
      if (err && err !== gl.NO_ERROR) {
        this._allocFailed('overlay', made, dims);
        throw new Error(`the overlay storage ${dims.join(' x ')} could not be allocated (GL error ${err})`);
      }
    } catch (e) {
      for (const t of made) gl.deleteTexture(t);
      throw e;
    }
    const b = overlayBytes(dims, channels, encoding, cell);
    this.ov = { dims: dims.slice(), channels, encoding, cell, macroDims, volTex, macroTex, volBytes: b.volumeBytes, macroBytes: b.macroBytes,
      totalBytes: b.totalBytes, allocMs: performance.now() - t0, shown: null, job: null, gen: 0 };
    this._ovPlan = { dims: dims.slice(), channels, encoding, cell };
    this.overlayError = '';
    return this.ov;
  }

  /** Gives the overlay storage back (outside VR). */
  releaseOverlay() {
    const ov = this.ov;
    this._ovPlan = null;
    this._ovInput = null;
    if (!ov) return;
    this.ov = null;
    if (ov.job) ov.job.cancelled = true;
    const gl = this.gl;
    gl.deleteTexture(ov.volTex);
    gl.deleteTexture(ov.macroTex);
  }

  /** Does an overlay of `dims`, `channels` and `encoding` fit the overlay storage? */
  fitsOverlay({ dims, channels, encoding = 'uint8' }, cell = 8) {
    const o = this.ov;
    return !!o && o.channels === channels && o.encoding === encoding && o.cell === cell && fitsStore(dims, o.dims);
  }

  /**
   * Writes interleaved fields ({data, dims, channels, encoding}) into the
   * overlay storage in steps (texSubImage3D only: allowed in VR), as
   * beginWrite does for a cube: z-slabs, the apron, the skip grid (`prep`,
   * overlay.js prepareOverlay, or built here). The storage is not drawn from
   * the first step on (hideOverlay); showOverlay(job.slot) puts it back. A
   * newer write, the storage given back or a lost context cancels it
   * (step() throws `write-cancelled`).
   */
  beginOverlayWrite({ data, dims, channels, encoding = 'uint8', fields }, cell = 8, prep = null) {
    const ov = this.ov;
    if (!this.fitsOverlay({ dims, channels, encoding }, cell)) throw new Error(`an overlay of ${dims.join(' x ')} (${channels} channels) does not fit the overlay storage`);
    const gl = this.gl;
    const f = fmtC(gl, channels, encoding);
    if (ov.job) ov.job.cancelled = true;
    ov.shown = null;
    this._ovInput = null;
    const gen = ++ov.gen;
    const [w, h, d] = dims;
    const plane = w * h * channels;
    const slab = Math.max(1, Math.min(d, Math.floor(WRITE_SLAB_BYTES / (plane * f.bpe))));
    const renderer = this;
    let z = 0, stage = 0, uploadMs = 0, macroMs = 0, macro = null;
    const job = {
      cancelled: false, slot: null, slabs: Math.ceil(d / slab), steps: 0, maxStepMs: 0,
      step(budgetMs = Infinity) {
        if (job.slot) return true;
        if (job.cancelled || renderer.ov !== ov || ov.gen !== gen || gl.isContextLost()) {
          job.cancelled = true;
          if (ov.job === job) ov.job = null;
          const e = new Error('the write into the overlay storage was cancelled');
          e.code = 'write-cancelled';
          throw e;
        }
        const t0 = performance.now();
        let build = 0;
        do {
          gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
          if (stage === 0) {
            const n = Math.min(slab, d - z);
            const part = n === d ? data : data.subarray(z * plane, (z + n) * plane);
            gl.bindTexture(gl.TEXTURE_3D, ov.volTex);
            gl.texSubImage3D(gl.TEXTURE_3D, 0, 0, 0, z, w, h, n, f.format, f.type, part);
            z += n;
            if (z >= d) stage = 1;
          } else if (stage === 1) {
            const same = prep && prep.apron && prep.store && prep.store.every((v, i) => v === ov.dims[i]);
            gl.bindTexture(gl.TEXTURE_3D, ov.volTex);
            for (const a of same ? prep.apron : apronBlocksC(data, dims, ov.dims, channels)) {
              gl.texSubImage3D(gl.TEXTURE_3D, 0, a.offset[0], a.offset[1], a.offset[2], a.size[0], a.size[1], a.size[2], f.format, f.type, a.data);
            }
            stage = 2;
          } else {
            const want = dims.map((v) => Math.ceil(v / cell));
            if (prep && prep.macro && prep.cell === cell && prep.macro.dims.every((v, i) => v === want[i])) { macro = prep.macro; macroMs = prep.ms; }
            else {
              const tb = performance.now();
              macro = prepareOverlay(data, dims, encoding, { cell, channels, fields: Array.isArray(fields) ? fields.length : channels }).macro;
              build = macroMs = performance.now() - tb;
            }
            gl.bindTexture(gl.TEXTURE_3D, ov.macroTex);
            gl.texSubImage3D(gl.TEXTURE_3D, 0, 0, 0, 0, macro.dims[0], macro.dims[1], macro.dims[2], gl.RGBA, gl.FLOAT, macro.data);
            stage = 3;
          }
        } while (stage < 3 && performance.now() - t0 < budgetMs);
        const ms = performance.now() - t0;
        uploadMs += ms - build;
        job.steps++;
        job.maxStepMs = Math.max(job.maxStepMs, ms);
        if (stage < 3) return false;
        job.slot = { ov, gen, dims: [w, h, d], channels, encoding, cell, macroDims: macro.dims, uploadMs, macroMs,
          textureBytes: w * h * d * bytesPerVoxel(channels, encoding) };
        ov.job = null;
        return true;
      },
    };
    ov.job = job;
    return job;
  }

  /** The same write all at once. */
  writeOverlay(input, cell = 8, prep = null) {
    const job = this.beginOverlayWrite(input, cell, prep);
    while (!job.step(Infinity)) { /* all at once */ }
    return job.slot;
  }

  /** A written overlay (job.slot) drawn from now on; `input` kept for a lost context. */
  showOverlay(slot, input) {
    const ov = this.ov;
    if (!slot || slot.ov !== ov || ov.gen !== slot.gen) throw new Error('that overlay is no longer in the overlay storage');
    ov.shown = slot;
    this._ovInput = input || null;
    return slot;
  }

  /** The overlay no longer drawn (the storage and what it holds are kept). */
  hideOverlay() {
    if (this.ov) this.ov.shown = null;
  }

  /** Is an overlay ready to be drawn? */
  get overlayShown() { return !!(this.ov && this.ov.shown); }

  /** The selection on the drawn grid (selection.reduceMask's answer), or null
   *  to clear it. A sub-image upload into the volume's own mask storage
   *  (prepareVolume: the whole reduced grid, allocated with the cube), never
   *  an allocation, so it is safe in VR (issue #229). The shader reads only
   *  [origin, origin + dims), so what lies beyond in the storage is never seen. */
  setMask(reduced) {
    if (this.region && this.slot === this.region) {
      // The crop's region on show (#328): kept for the coarse cube, drawn with it.
      this._maskInput = reduced && reduced.count ? reduced : null;
      this.mask = null;
      return;
    }
    if (this._layer) { this._composeMask(reduced && reduced.count ? reduced : null); return; }
    if (!reduced || !reduced.count) {
      this._maskInput = null;
      this.mask = null;
      return;
    }
    const s = this.slot;
    const dims = reduced.dims;
    if (!s || !s.maskTex) throw new Error('no volume with a selection mask on show');
    if (dims[0] > s.dims[0] || dims[1] > s.dims[1] || dims[2] > s.dims[2]) {
      throw new Error(`a selection of ${dims.join('×')} reduced voxels does not fit the cube's grid ${s.dims.join('×')}`);
    }
    const gl = this.gl;
    gl.bindTexture(gl.TEXTURE_3D, s.maskTex);
    gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
    gl.texSubImage3D(gl.TEXTURE_3D, 0, 0, 0, 0, dims[0], dims[1], dims[2], gl.RED, gl.UNSIGNED_BYTE, reduced.data);
    this._maskInput = reduced;
    this.mask = { origin: reduced.origin, dims, bytes: reduced.data.length };
  }

  /**
   * A label mask over the cube on show (issue #282): `layer` {data, origin,
   * dims} on the reduced grid (mask-layer.js encodeLayer: ENC values), or
   * null to take it away. Written with the selection into the volume's mask
   * storage (texSubImage3D only: safe in VR, #229); the skip grid's cells
   * either meets are raised so they are never skipped, and put back without it.
   */
  setMaskLayer(layer) {
    this._layer = layer && layer.data ? layer : null;
    if (!this._layer) this._patchMacro(null);
    this.setMask(this._maskInput);
  }

  /** The skip grid of the volume on show, with `cells` (1: holds mask voxels) raised to 2, or as built. */
  _patchMacro(cells) {
    const s = this.slot;
    if (!s || !s.macroTex || !s.macroData) return;
    const d = s.macroDims, n = d[0] * d[1] * d[2];
    let data = s.macroData;
    if (cells && cells.length === n) {
      data = new Float32Array(s.macroData);
      for (let i = 0; i < n; i++) if (cells[i]) data[i] = Math.max(data[i], 2);
    }
    const gl = this.gl;
    gl.bindTexture(gl.TEXTURE_3D, s.macroTex);
    gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
    gl.texSubImage3D(gl.TEXTURE_3D, 0, 0, 0, 0, d[0], d[1], d[2], gl.RED, gl.FLOAT, data);
  }

  /** The layer and the selection (`sel`, reduceMask's answer or null) as one
   *  box in the mask storage (mask-layer.js composeMask: an empty layer adds
   *  nothing to the selection's box). */
  _composeMask(sel) {
    const s = this.slot, L = this._layer;
    if (!s || !s.maskTex) throw new Error('no volume with a selection mask on show');
    const box = composeMask(L, sel);
    const dims = box.dims;
    if (dims[0] > s.dims[0] || dims[1] > s.dims[1] || dims[2] > s.dims[2]) {
      throw new Error(`a mask of ${dims.join('×')} reduced voxels does not fit the cube's grid ${s.dims.join('×')}`);
    }
    const gl = this.gl;
    gl.bindTexture(gl.TEXTURE_3D, s.maskTex);
    gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
    gl.texSubImage3D(gl.TEXTURE_3D, 0, 0, 0, 0, dims[0], dims[1], dims[2], gl.RED, gl.UNSIGNED_BYTE, box.data);
    this._maskInput = sel;
    this.mask = { origin: box.origin, dims, bytes: box.data.length, layer: true };
    // The skip grid's cells holding any of it, never skipped (the box test is off with a layer).
    const cells = layerCells(box, s.macroDims, s.cell);
    this._patchMacro(cells);
    this.maskCells = cells.reduce((n, v) => n + v, 0);
  }

  /** Segments: array of {a: [x,y,z], b: [x,y,z], color: [r,g,b,a]} in model space. */
  setLines(segments, target = this.boxLines) {
    const gl = this.gl;
    for (const name of ['boxLines', 'tmpLines', 'selLines', 'cropLines', 'pselLines', 'planeLines']) if (this[name] === target) this._lineSegs[name] = segments;
    const arr = new Float32Array(segments.length * 14);
    segments.forEach((s, i) => {
      arr.set([...s.a, ...s.color, ...s.b, ...s.color], i * 14);
    });
    gl.bindBuffer(gl.ARRAY_BUFFER, target.buf);
    // The buffer's storage is kept while it is large enough (the controllers'
    // lines are rebuilt every frame).
    if (arr.byteLength > (target.capacity || 0)) {
      target.capacity = Math.max(arr.byteLength, 2 * (target.capacity || 0), 4096);
      gl.bufferData(gl.ARRAY_BUFFER, target.capacity, gl.DYNAMIC_DRAW);
    }
    if (arr.byteLength) gl.bufferSubData(gl.ARRAY_BUFFER, 0, arr);
    target.count = segments.length * 2;
  }

  /** The controllers and hands of this frame (models.js meshes, world space). */
  setMesh(arr) {
    const gl = this.gl;
    gl.bindBuffer(gl.ARRAY_BUFFER, this.meshBuf);
    const data = arr instanceof Float32Array ? arr : new Float32Array(arr);
    if (data.byteLength > this.meshCapacity) {
      this.meshCapacity = Math.max(data.byteLength, 2 * this.meshCapacity, 65536);
      gl.bufferData(gl.ARRAY_BUFFER, this.meshCapacity, gl.DYNAMIC_DRAW);
    }
    if (data.byteLength) gl.bufferSubData(gl.ARRAY_BUFFER, 0, data);
    this.meshCount = Math.floor(data.length / MESH_STRIDE);
  }

  /** The mesh of this frame for one eye, with depth among its own triangles. */
  drawMesh(view) {
    const gl = this.gl;
    if (!this.meshCount) return;
    const { u } = this.meshProg;
    gl.useProgram(this.meshProg.p);
    gl.uniformMatrix4fv(u.uVP, false, M.multiply(view.proj, view.view));
    gl.uniform3fv(u.uEye, M.transformPoint(M.invert(view.view), [0, 0, 0]));
    gl.enable(gl.DEPTH_TEST);
    gl.depthFunc(gl.LEQUAL);
    gl.depthMask(true);
    gl.enable(gl.BLEND);
    gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
    gl.bindVertexArray(this.meshVao);
    gl.drawArrays(gl.TRIANGLES, 0, this.meshCount);
    gl.disable(gl.DEPTH_TEST);
  }

  /**
   * A controller model (gltf.js readGLTF output) on the GPU, once: one
   * vertex buffer and one index buffer for all its primitives, one texture
   * per base-colour image (`bitmaps[imageIndex]`, an ImageBitmap already at
   * most MODEL_TEXTURE_MAX a side; null leaves the factor alone). The
   * bitmaps are closed once uploaded: after a lost context the geometry is
   * uploaded again from the model and the textures from `redecode()` (a
   * promise of new bitmaps, decoded again from the file's bytes), white
   * until then.
   */
  uploadModel(model, bitmaps = [], { redecode = null } = {}) {
    const h = { model, redecode, gen: 0, vao: null, vbo: null, ibo: null, textures: [], meshes: [], geomBytes: 0, bytes: 0 };
    this._uploadModel(h);
    this._setModelTextures(h, bitmaps);
    this._models.add(h);
    return h;
  }

  /** After a lost context: the geometry now, the textures when decoded again. */
  _restoreModel(h) {
    this._uploadModel(h);
    h.textures = [];
    h.bytes = h.geomBytes;
    const gen = ++h.gen;
    if (!h.redecode) return;
    h.redecode().then((bitmaps) => {
      if (gen !== h.gen || this.gl.isContextLost()) { for (const b of bitmaps) if (b && b.close) b.close(); return; }
      this._setModelTextures(h, bitmaps);
    }).catch(() => { /* the model stays white: still drawn */ });
  }

  /**
   * The material textures, mipmapped and anisotropically filtered (they are
   * seen small and at a slant: without, the maps shimmer); base colour and
   * emissive as SRGB8_ALPHA8 (the sampler decodes to linear, the mipmaps are
   * averaged in linear light), metallic-roughness as RGBA8. An image used
   * both ways gets both. The bitmaps are closed after.
   */
  _setModelTextures(h, bitmaps) {
    const gl = this.gl;
    const flip = gl.getParameter(gl.UNPACK_FLIP_Y_WEBGL), pre = gl.getParameter(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL);
    gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, false);       // glTF's UV origin is the image's top-left, as WebGL's upload
    gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, false);
    const uses = imageUses(h.model);
    let bytes = 0;
    const make = (bm, internal) => {
      const t = gpuKind(gl, gl.createTexture(), 'ui');
      gl.bindTexture(gl.TEXTURE_2D, t);
      gl.texImage2D(gl.TEXTURE_2D, 0, internal, gl.RGBA, gl.UNSIGNED_BYTE, bm);
      gl.generateMipmap(gl.TEXTURE_2D);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.REPEAT);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.REPEAT);
      if (this.aniso) gl.texParameterf(gl.TEXTURE_2D, this.aniso.TEXTURE_MAX_ANISOTROPY_EXT, this.modelAniso);
      bytes += Math.round(bm.width * bm.height * 4 * 4 / 3);
      return t;
    };
    h.textures = h.model.images.map((im, i) => {
      const bm = bitmaps[i];
      if (!bm) return null;
      const use = uses.get(i) || { srgb: true, linear: false };
      const t = { srgb: use.srgb ? make(bm, gl.SRGB8_ALPHA8) : null, linear: use.linear ? make(bm, gl.RGBA8) : null };
      if (bm.close) bm.close();
      return t;
    });
    gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, flip);
    gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, pre);
    h.bytes = h.geomBytes + bytes;
  }

  _uploadModel(h) {
    const gl = this.gl;
    const { model } = h;
    const prims = model.meshes.flat();
    const nVerts = prims.reduce((a, p) => a + p.positions.length / 3, 0);
    const nIdx = prims.reduce((a, p) => a + p.indices.length, 0);
    const wide = nVerts > 65536;
    const verts = new Float32Array(nVerts * MODEL_STRIDE);
    const idx = wide ? new Uint32Array(nIdx) : new Uint16Array(nIdx);
    const type = wide ? gl.UNSIGNED_INT : gl.UNSIGNED_SHORT;
    let v0 = 0, i0 = 0;
    const placed = new Map();
    for (const p of prims) {
      const n = p.positions.length / 3;
      for (let i = 0; i < n; i++) {
        const o = (v0 + i) * MODEL_STRIDE;
        verts[o] = p.positions[3 * i]; verts[o + 1] = p.positions[3 * i + 1]; verts[o + 2] = p.positions[3 * i + 2];
        if (p.normals) { verts[o + 3] = p.normals[3 * i]; verts[o + 4] = p.normals[3 * i + 1]; verts[o + 5] = p.normals[3 * i + 2]; } else verts[o + 4] = 1;
        if (p.uvs) { verts[o + 6] = p.uvs[2 * i]; verts[o + 7] = p.uvs[2 * i + 1]; }
      }
      for (let k = 0; k < p.indices.length; k++) idx[i0 + k] = p.indices[k] + v0;
      placed.set(p, { offset: i0 * idx.BYTES_PER_ELEMENT, count: p.indices.length });
      v0 += n; i0 += p.indices.length;
    }
    h.vao = gl.createVertexArray();
    gl.bindVertexArray(h.vao);
    h.vbo = gpuKind(gl, gl.createBuffer(), 'ui');
    gl.bindBuffer(gl.ARRAY_BUFFER, h.vbo);
    gl.bufferData(gl.ARRAY_BUFFER, verts, gl.STATIC_DRAW);
    const S = MODEL_STRIDE * 4;
    for (const [name, k, off] of [['aPos', 3, 0], ['aNormal', 3, 3], ['aUV', 2, 6]]) {
      const loc = gl.getAttribLocation(this.modelProg.p, name);
      if (loc < 0) continue;
      gl.enableVertexAttribArray(loc);
      gl.vertexAttribPointer(loc, k, gl.FLOAT, false, S, off * 4);
    }
    h.ibo = gpuKind(gl, gl.createBuffer(), 'ui');
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, h.ibo);
    gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, idx, gl.STATIC_DRAW);
    gl.bindVertexArray(null);
    h.geomBytes = verts.byteLength + idx.byteLength;
    h.bytes = h.geomBytes;
    h.meshes = model.meshes.map((prs) => prs.map((p) => {
      const mat = { ...MODEL_DEFAULT_MATERIAL, ...(model.materials[p.material] || {}) };
      const at = placed.get(p);
      return { offset: at.offset, count: at.count, type, color: Float32Array.from(mat.baseColor), texture: mat.texture,
        mr: new Float32Array([mat.metallic, mat.roughness]), mrTexture: mat.mrTexture,
        emissive: Float32Array.from(mat.emissive), emissiveTexture: mat.emissiveTexture,
        alphaMode: MODEL_ALPHA_MODES[mat.alphaMode] || 0, cutoff: mat.alphaCutoff, doubleSided: !!mat.doubleSided };
    }));
    h.blended = h.meshes.some((prs) => prs.some((p) => p.alphaMode === 2));
    h.singleSided = h.meshes.some((prs) => prs.some((p) => !p.doubleSided));
  }

  /**
   * The controller models of this frame for one eye: `list[0..count)` of
   * {handle, rig} (controller-profiles.js), each node's world matrix in
   * rig.world, hidden nodes (rig.drawn 0) left out. Depth-tested among
   * themselves and with the hands' mesh. Opaque and masked primitives first,
   * with blending off (they write alpha 1: the XR layer has an alpha
   * channel), then blended ones (premultiplied, no depth writes). Single-sided
   * materials are culled, as glTF says (front faces clockwise under a
   * mirroring node). Blending and depth test are left as they were found (the
   * page draws with ONE, ONE_MINUS_SRC_ALPHA, which the blended pass sets),
   * culling and the front face; the cull mode is set, and then restored,
   * only when a model has single-sided materials (the Touch Plus has none).
   * Allocates nothing.
   */
  drawModels(view, list, count = list.length) {
    const gl = this.gl;
    this.modelDraws = 0;
    if (!count) return;
    const blend = gl.isEnabled(gl.BLEND), depth = gl.isEnabled(gl.DEPTH_TEST);
    // Culling and the front face, restored after: one state query an eye (the
    // front face, which gl_FrontFacing depends on), one more when a model has
    // single-sided materials (the cull mode; the Touch Plus has none).
    const face = this._faceState;
    face.cull = gl.isEnabled(gl.CULL_FACE);
    face.front = gl.getParameter(gl.FRONT_FACE);
    face.saved = false;
    for (let k = 0; k < count && !face.saved; k++) {
      if (!list[k].handle.singleSided) continue;
      face.saved = true;
      face.mode = gl.getParameter(gl.CULL_FACE_MODE);
      gl.cullFace(gl.BACK);
    }
    const { u } = this.modelProg;
    gl.useProgram(this.modelProg.p);
    mulInto(this._vp, view.proj, view.view);
    gl.uniformMatrix4fv(u.uVP, false, this._vp);
    gl.uniform3fv(u.uEye, eyeOf(view.view, this._eye));
    gl.uniform1i(u.uTex, 0);
    gl.uniform1i(u.uMRTex, 1);
    gl.uniform1i(u.uEmTex, 2);
    gl.enable(gl.DEPTH_TEST);
    gl.depthFunc(gl.LEQUAL);
    gl.depthMask(true);
    gl.disable(gl.BLEND);
    let blended = false;
    for (let k = 0; k < count; k++) blended = this._drawModel(list[k], false) || blended;
    if (blended) {
      gl.enable(gl.BLEND);
      gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
      gl.depthMask(false);
      for (let k = 0; k < count; k++) this._drawModel(list[k], true);
      gl.depthMask(true);
    }
    gl.bindVertexArray(null);
    gl.activeTexture(gl.TEXTURE0);
    if (blend) gl.enable(gl.BLEND); else gl.disable(gl.BLEND);
    if (depth) gl.enable(gl.DEPTH_TEST); else gl.disable(gl.DEPTH_TEST);
    if (face.cull) gl.enable(gl.CULL_FACE); else gl.disable(gl.CULL_FACE);
    gl.frontFace(face.front);
    if (face.saved) gl.cullFace(face.mode);
  }

  /** A model's texture of image `i` sampled as `kind` ('srgb' or 'linear'), else white. */
  _modelTex(h, i, kind) {
    return (i >= 0 && h.textures[i] && h.textures[i][kind]) || this.whiteTex;
  }

  /** One model's primitives of one pass (blended or not); true when it has blended ones. */
  _drawModel({ handle: h, rig }, blendPass) {
    const gl = this.gl;
    const { u } = this.modelProg;
    if (blendPass && !h.blended) return false;
    gl.bindVertexArray(h.vao);
    const nodes = rig.model.nodes;
    for (const i of rig.order) {
      const mi = nodes[i].mesh;
      if (mi < 0 || !rig.drawn[i]) continue;
      const world = rig.world[i];
      let set = false;
      for (const p of h.meshes[mi]) {
        if ((p.alphaMode === 2) !== blendPass) continue;
        if (!set) {
          gl.uniformMatrix4fv(u.uModel, false, world);
          gl.frontFace(mirrors(world) ? gl.CW : gl.CCW);
          set = true;
        }
        if (p.doubleSided) gl.disable(gl.CULL_FACE); else gl.enable(gl.CULL_FACE);
        gl.uniform4fv(u.uColor, p.color);
        gl.uniform2fv(u.uMR, p.mr);
        gl.uniform3fv(u.uEmissive, p.emissive);
        gl.uniform1i(u.uAlphaMode, p.alphaMode);
        gl.uniform1f(u.uCutoff, p.cutoff);
        gl.activeTexture(gl.TEXTURE0); gl.bindTexture(gl.TEXTURE_2D, this._modelTex(h, p.texture, 'srgb'));
        gl.activeTexture(gl.TEXTURE1); gl.bindTexture(gl.TEXTURE_2D, this._modelTex(h, p.mrTexture, 'linear'));
        gl.activeTexture(gl.TEXTURE2); gl.bindTexture(gl.TEXTURE_2D, this._modelTex(h, p.emissiveTexture, 'srgb'));
        gl.drawElements(gl.TRIANGLES, p.count, p.type, p.offset);
        this.modelDraws++;
      }
    }
    return h.blended;
  }

  /**
   * Labels: array of {pos: [x,y,z] model space, text, color, height (metres
   * at scale 1), anchor: 'left'|'center'|'right'}. Text is drawn into one atlas.
   */
  setLabels(labels) {
    const gl = this.gl;
    this._labels = labels;
    const rowH = 40, pad = 6, W = 1024;
    const rows = Math.max(1, labels.length);
    const H = Math.min(4096, 2 ** Math.ceil(Math.log2(rows * rowH)));
    // One canvas, kept (and resized only when the atlas needs more rows).
    let canvas = this._labelCanvas;
    if (!canvas || canvas.width !== W || canvas.height !== H) {
      canvas = (typeof OffscreenCanvas !== 'undefined') ? new OffscreenCanvas(W, H)
        : Object.assign(document.createElement('canvas'), { width: W, height: H });
      this._labelCanvas = canvas;
    }
    const ctx = canvas.getContext('2d');
    ctx.clearRect(0, 0, W, H);
    ctx.font = `${rowH - 2 * pad}px -apple-system, system-ui, sans-serif`;
    ctx.textBaseline = 'middle';
    const cells = [];
    labels.forEach((l, i) => {
      const y0 = i * rowH;
      if (y0 + rowH > H) return;
      const wpx = Math.min(W - 2 * pad, Math.ceil(ctx.measureText(l.text).width));
      ctx.fillStyle = l.color || '#ffffff';
      ctx.shadowColor = 'rgba(0,0,0,0.9)';
      ctx.shadowBlur = 4;
      ctx.fillText(l.text, pad, y0 + rowH / 2);
      cells[i] = { u0: 0, u1: (wpx + 2 * pad) / W, v0: y0 / H, v1: (y0 + rowH) / H, widthPx: wpx + 2 * pad, rowPx: rowH };
    });
    gl.bindTexture(gl.TEXTURE_2D, this.labelTex);
    gl.pixelStorei(gl.UNPACK_ALIGNMENT, 4);
    if (!this.labelTexSize || this.labelTexSize[0] !== W || this.labelTexSize[1] !== H) {
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE, canvas);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
      this.labelTexSize = [W, H];
    } else {
      gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, gl.RGBA, gl.UNSIGNED_BYTE, canvas);
    }
    const verts = labelVertices(labels, cells);
    gl.bindBuffer(gl.ARRAY_BUFFER, this.labelBuf);
    gl.bufferData(gl.ARRAY_BUFFER, verts, gl.DYNAMIC_DRAW);
    this.labelCount = verts.length / LABEL_STRIDE;
  }

  /** A panel's texture (HUD, panels, message card): an opaque handle for
   *  updatePanel and drawPanel, kept valid across a context loss. Its
   *  `version` counts the canvases uploaded (the composition layers copy a
   *  canvas only when it changed). */
  createPanel() {
    const h = { tex: this._panelTexture(), canvas: null, size: null, version: 0 };
    this._panels.add(h);
    return h;
  }

  /** A panel no longer used: its texture goes (issue #226). */
  releasePanel(h) {
    if (!h || !this._panels.has(h)) return;
    this._panels.delete(h);
    try { this.gl.deleteTexture(h.tex); } catch { /* lost */ }
    h.tex = null;
    h.size = null;
  }

  _panelTexture() {
    const gl = this.gl;
    const tex = gpuKind(gl, gl.createTexture(), 'ui');
    gl.bindTexture(gl.TEXTURE_2D, tex);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
    return tex;
  }

  /**
   * The canvas into the panel's texture. Its storage is allocated once per
   * canvas size and then written in place (issue #226: re-specifying it at
   * every redraw, up to 30 times a second for the menu, made the driver
   * allocate new storage for each redraw).
   */
  updatePanel(handle, canvas) {
    const gl = this.gl;
    handle.canvas = canvas;
    handle.version = (handle.version || 0) + 1;
    gl.bindTexture(gl.TEXTURE_2D, handle.tex);
    gl.pixelStorei(gl.UNPACK_ALIGNMENT, 4);
    const w = canvas.width, h = canvas.height;
    if (!handle.size || handle.size[0] !== w || handle.size[1] !== h) {
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE, canvas);
      handle.size = [w, h];
    } else {
      gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, gl.RGBA, gl.UNSIGNED_BYTE, canvas);
    }
  }

  beginFrame() {
    const gl = this.gl;
    if (!this.timer) return;
    // Read back the oldest finished query (a few frames late, never blocking).
    while (this.queries.length) {
      const q = this.queries[0];
      if (!gl.getQueryParameter(q, gl.QUERY_RESULT_AVAILABLE)) break;
      const disjoint = gl.getParameter(this.timer.GPU_DISJOINT_EXT);
      const ns = gl.getQueryParameter(q, gl.QUERY_RESULT);
      if (!disjoint) this.gpuMs = ns / 1e6;
      gl.deleteQuery(q);
      this.queries.shift();
    }
    if (this.queries.length < 4) {
      this.activeQuery = gl.createQuery();
      gl.beginQuery(this.timer.TIME_ELAPSED_EXT, this.activeQuery);
    } else {
      this.activeQuery = null;
    }
  }

  endFrame() {
    const gl = this.gl;
    if (this.timer && this.activeQuery) {
      gl.endQuery(this.timer.TIME_ELAPSED_EXT);
      this.queries.push(this.activeQuery);
      this.activeQuery = null;
    }
  }

  /**
   * Draw the volume for one eye. `view` = {proj, view} (Float32Array(16));
   * `model` maps model space (box centred at 0, sides `p.extent`) to world.
   */
  drawVolume(view, model, p) {
    const gl = this.gl;
    if (!this.volTex) return;
    const mv = M.multiply(view.view, model);
    const mvp = M.multiply(view.proj, mv);
    const inv = M.invert(mv);
    const camModel = M.transformPoint(inv, [0, 0, 0]);
    const camTex = [0, 1, 2].map((i) => camModel[i] / p.extent[i] + 0.5);
    const { u } = this.vol;
    gl.useProgram(this.vol.p);
    gl.uniformMatrix4fv(u.uMVP, false, mvp);
    gl.uniform3fv(u.uExtent, p.extent);
    gl.uniform3fv(u.uBoxMin, p.boxMin);
    gl.uniform3fv(u.uBoxMax, p.boxMax);
    gl.uniform3fv(u.uCamTex, camTex);
    gl.uniform3fv(u.uVoxDims, this.dims);
    const ts = p.texScale || [1, 1, 1];
    gl.uniform3fv(u.uTexScale, ts);
    const st = this.store || this.dims;
    gl.uniform3fv(u.uSampleScale, [0, 1, 2].map((i) => ts[i] * this.dims[i] / st[i]));
    gl.uniform3fv(u.uStoreLo, [0, 1, 2].map((i) => 0.5 / st[i]));
    gl.uniform3fv(u.uStoreHi, [0, 1, 2].map((i) => (this.dims[i] - 0.5) / st[i]));
    gl.uniform3fv(u.uCellDims, this.macroDims);
    const reg = p.region || null;
    gl.uniform3fv(u.uRegLo, reg ? reg.lo : [0, 0, 0]);
    gl.uniform3fv(u.uRegScale, reg ? reg.scale : [1, 1, 1]);
    gl.uniform1f(u.uVoxRatio, reg ? reg.voxRatio : 1);
    gl.uniform1f(u.uCell, this.cell);
    gl.uniform1f(u.uThr, p.thr);
    gl.uniform1f(u.uCmin, p.cmin);
    gl.uniform1f(u.uCmax, p.cmax);
    gl.uniform1i(u.uStretch, p.stretch | 0);
    gl.uniform1f(u.uStretchA, Number.isFinite(p.stretchA) ? p.stretchA : 1);
    gl.uniform1f(u.uOpacity, p.opacity);
    gl.uniform1f(u.uSpv, p.spv);
    gl.uniform1i(u.uEnc, this.encoding === 'uint8' ? 0 : 1);
    gl.uniform1i(u.uMaxSteps, Math.min(MAX_LOOP, p.maxSteps || MAX_LOOP));
    gl.uniform1i(u.uMode, p.mode || 0);
    gl.uniform1i(u.uSkip, p.skip ? 1 : 0);
    gl.activeTexture(gl.TEXTURE0); gl.bindTexture(gl.TEXTURE_3D, this.volTex);
    gl.uniform1i(u.uVol, 0);
    gl.activeTexture(gl.TEXTURE1); gl.bindTexture(gl.TEXTURE_3D, this.macroTex);
    gl.uniform1i(u.uMacro, 1);
    gl.activeTexture(gl.TEXTURE2); gl.bindTexture(gl.TEXTURE_2D, this.lut);
    gl.uniform1i(u.uLut, 2);
    gl.activeTexture(gl.TEXTURE3); gl.bindTexture(gl.TEXTURE_3D, this.maskTex);
    gl.uniform1i(u.uMask, 3);
    const mk = p.showMask !== false ? this.mask : null;
    gl.uniform1i(u.uMaskOn, mk ? 1 : 0);
    gl.uniform1i(u.uMaskOnly, p.maskOnly && mk ? 1 : 0);
    gl.uniform3i(u.uMaskOrigin, ...(mk ? mk.origin : [0, 0, 0]));
    gl.uniform3i(u.uMaskDims, ...(mk ? mk.dims : [0, 0, 0]));
    gl.uniform1i(u.uMaskMode, mk && this._layer ? (p.maskMode || 0) : 0);
    gl.uniform1i(u.uMaskCells, mk && this._layer ? 1 : 0);
    setClipUniforms(gl, u, p.clipPlane || null);
    gl.enable(gl.CULL_FACE);
    gl.cullFace(gl.FRONT);             // back faces: works with the eye inside the box
    gl.disable(gl.DEPTH_TEST);
    gl.depthMask(false);
    gl.enable(gl.BLEND);
    gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
    gl.bindVertexArray(this.cubeVao);
    gl.drawArrays(gl.TRIANGLES, 0, 36);
    gl.disable(gl.CULL_FACE);
  }

  /**
   * The overlaid fields for one eye (issue #357): as drawVolume, from the
   * overlay storage, with `p.ov` the per-field uniforms (overlay.js
   * overlayUniforms) and `p.mode` 0 (summed emission-absorption), 1 (MIP)
   * or 2 (steps). No region, no mask. Returns false when nothing is drawn.
   */
  drawOverlay(view, model, p) {
    const ov = this.ov;
    const s = ov && ov.shown;
    if (!s) return false;
    const src = this._ovSrc || (this._ovSrc = {});
    Object.assign(src, { volTex: ov.volTex, macroTex: ov.macroTex, dims: s.dims, store: ov.dims, macroDims: s.macroDims, cell: s.cell, encoding: s.encoding });
    this._drawFields(view, model, p, src, this.ovLut, OV_ROWS, NO_UPPER);
    return true;
  }

  /**
   * One piece of an exploded view for one eye (issue #371, explode.js): the
   * overlay's program over textures already resident, nothing allocated:
   * `p.src` 'overlay' (the overlay storage on show) or 'cube' (the single
   * cube's texture, its own channel x; its region in more detail is not
   * drawn here), `p.ov` the per-channel uniforms of overlayUniforms plus
   * `thrHi` (upper bounds) and `rows` (each channel's row in the pieces'
   * atlas, setPieceColormaps), `p.mode` as drawOverlay's. Returns false when
   * there is nothing to draw from.
   */
  drawPiece(view, model, p) {
    const src = this._pieceSrc || (this._pieceSrc = {});
    if (p.src === 'overlay') {
      const ov = this.ov;
      const s = ov && ov.shown;
      if (!s) return false;
      Object.assign(src, { volTex: ov.volTex, macroTex: ov.macroTex, dims: s.dims, store: ov.dims, macroDims: s.macroDims, cell: s.cell, encoding: s.encoding });
    } else {
      if (!this.volTex || !this.dims) return false;
      Object.assign(src, { volTex: this.volTex, macroTex: this.macroTex, dims: this.dims, store: this.store || this.dims, macroDims: this.macroDims,
        cell: this.cell, encoding: this.encoding });
    }
    this._drawFields(view, model, p, src, this.pieceLut, p.ov.rows, p.ov.thrHi);
    return true;
  }

  /** The overlay program's draw (drawOverlay, drawPiece): `src` the textures
   *  and their grids, `lut` the atlas, `rows` and `thrHi` vec3s. */
  _drawFields(view, model, p, src, lut, rows, thrHi) {
    const gl = this.gl;
    const mv = M.multiply(view.view, model);
    const mvp = M.multiply(view.proj, mv);
    const inv = M.invert(mv);
    const camModel = M.transformPoint(inv, [0, 0, 0]);
    const camTex = [0, 1, 2].map((i) => camModel[i] / p.extent[i] + 0.5);
    const { u } = this.volOv;
    gl.useProgram(this.volOv.p);
    gl.uniformMatrix4fv(u.uMVP, false, mvp);
    gl.uniform3fv(u.uExtent, p.extent);
    gl.uniform3fv(u.uBoxMin, p.boxMin);
    gl.uniform3fv(u.uBoxMax, p.boxMax);
    gl.uniform3fv(u.uCamTex, camTex);
    gl.uniform3fv(u.uVoxDims, src.dims);
    const ts = p.texScale || [1, 1, 1];
    gl.uniform3fv(u.uTexScale, ts);
    const st = src.store;
    gl.uniform3fv(u.uSampleScale, [0, 1, 2].map((i) => ts[i] * src.dims[i] / st[i]));
    gl.uniform3fv(u.uStoreLo, [0, 1, 2].map((i) => 0.5 / st[i]));
    gl.uniform3fv(u.uStoreHi, [0, 1, 2].map((i) => (src.dims[i] - 0.5) / st[i]));
    gl.uniform3fv(u.uCellDims, src.macroDims);
    gl.uniform1f(u.uCell, src.cell);
    gl.uniform1f(u.uSpv, p.spv);
    gl.uniform1i(u.uEnc, src.encoding === 'uint8' ? 0 : 1);
    gl.uniform1i(u.uMaxSteps, Math.min(MAX_LOOP, p.maxSteps || MAX_LOOP));
    gl.uniform1i(u.uMode, p.mode || 0);
    gl.uniform1i(u.uSkip, p.skip ? 1 : 0);
    const q = p.ov;
    gl.uniform3fv(u.uThr, q.thr);
    gl.uniform3fv(u.uThrHi, thrHi);
    gl.uniform3fv(u.uCmin, q.cmin);
    gl.uniform3fv(u.uCmax, q.cmax);
    gl.uniform3fv(u.uStretchA, q.stretchA);
    gl.uniform3fv(u.uOpacity, q.opacity);
    gl.uniform3fv(u.uLutRows, rows);
    gl.uniform3i(u.uStretch, q.stretch[0], q.stretch[1], q.stretch[2]);
    setClipUniforms(gl, u, p.clipPlane || null);
    gl.activeTexture(gl.TEXTURE0); gl.bindTexture(gl.TEXTURE_3D, src.volTex);
    gl.uniform1i(u.uVol, 0);
    gl.activeTexture(gl.TEXTURE1); gl.bindTexture(gl.TEXTURE_3D, src.macroTex);
    gl.uniform1i(u.uMacro, 1);
    gl.activeTexture(gl.TEXTURE2); gl.bindTexture(gl.TEXTURE_2D, lut);
    gl.uniform1i(u.uLut, 2);
    gl.enable(gl.CULL_FACE);
    gl.cullFace(gl.FRONT);
    gl.disable(gl.DEPTH_TEST);
    gl.depthMask(false);
    gl.enable(gl.BLEND);
    gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
    gl.bindVertexArray(this.ovCubeVao);
    gl.drawArrays(gl.TRIANGLES, 0, 36);
    gl.disable(gl.CULL_FACE);
  }

  drawLines(view, model, target = this.boxLines) {
    const gl = this.gl;
    if (!target.count) return;
    gl.useProgram(this.line.p);
    gl.uniformMatrix4fv(this.line.u.uMVP, false, M.multiply(view.proj, M.multiply(view.view, model)));
    gl.enable(gl.BLEND);
    gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
    gl.disable(gl.DEPTH_TEST);
    gl.bindVertexArray(target.vao);
    gl.drawArrays(gl.LINES, 0, target.count);
  }

  /** Lines in world space (controllers), from the per-frame buffer: call
   *  setLines(segments, renderer.tmpLines) once per frame, then this per eye. */
  drawWorldLines(view) {
    this.drawLines(view, M.identity(), this.tmpLines);
  }

  /** The cube's labels for one eye, fixed to the cube (labels.js). `scale`
   *  is no longer used: the model matrix scales them. */
  drawLabels(view, model) {
    const gl = this.gl;
    if (!this.labelCount) return;
    const { u } = this.label;
    gl.useProgram(this.label.p);
    const mv = M.multiply(view.view, model);
    gl.uniformMatrix4fv(u.uMVP, false, M.multiply(view.proj, mv));
    gl.uniform3fv(u.uEye, M.transformPoint(M.invert(mv), [0, 0, 0]));
    gl.activeTexture(gl.TEXTURE0);
    gl.bindTexture(gl.TEXTURE_2D, this.labelTex);
    gl.uniform1i(u.uTex, 0);
    gl.enable(gl.BLEND);
    gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
    gl.disable(gl.DEPTH_TEST);
    gl.bindVertexArray(this.labelVao);
    gl.drawArrays(gl.TRIANGLES, 0, this.labelCount);
  }

  /** A textured panel of `size` metres, centred on `model`'s origin in its xy plane. */
  drawPanel(view, model, handle, size) {
    const gl = this.gl;
    const tex = handle.tex;
    const { u } = this.quad;
    gl.useProgram(this.quad.p);
    gl.uniformMatrix4fv(u.uMVP, false, M.multiply(view.proj, M.multiply(view.view, model)));
    gl.uniform2fv(u.uSize, size);
    gl.activeTexture(gl.TEXTURE0);
    gl.bindTexture(gl.TEXTURE_2D, tex);
    gl.uniform1i(u.uTex, 0);
    gl.enable(gl.BLEND);
    gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
    gl.disable(gl.DEPTH_TEST);
    gl.bindVertexArray(this.quadVao);
    gl.drawArrays(gl.TRIANGLES, 0, 6);
  }
}
