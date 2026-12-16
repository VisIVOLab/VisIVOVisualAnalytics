// The flow layer frees its GPU objects (issue #937): built, rebuilt and
// disposed, the counted `flow` bytes go back to zero.
// node --test backend/tests/vr/flow-gpu.test.mjs
import test from 'node:test';
import assert from 'node:assert/strict';
import { FlowLines } from '../../app/static/vr/js/flow.js';
import { trackGpuMemory } from '../../app/static/vr/js/gpu-mem.js';

/** A WebGL2 stand-in with the buffer bindings the byte count reads. */
function fakeGL() {
  const bound = {};
  let next = 1;
  const live = { buffer: 0, vao: 0, program: 0 };
  const gl = new Proxy({}, {
    get(t, k) {
      if (typeof k !== 'string') return undefined;
      if (Object.prototype.hasOwnProperty.call(t, k)) return t[k];
      if (/^[A-Z0-9_]+$/.test(k)) return k;
      return (...a) => {
        switch (k) {
          case 'createBuffer': live.buffer++; return { k, id: next++ };
          case 'createVertexArray': live.vao++; return { k, id: next++ };
          case 'createProgram': live.program++; return { k, id: next++ };
          case 'createShader': return { k, id: next++ };
          case 'deleteBuffer': if (a[0]) live.buffer--; return undefined;
          case 'deleteVertexArray': if (a[0]) live.vao--; return undefined;
          case 'deleteProgram': if (a[0]) live.program--; return undefined;
          case 'bindBuffer': bound[a[0]] = a[1]; return undefined;
          case 'getParameter': return /_BUFFER_BINDING$/.test(a[0]) ? bound[a[0].replace(/_BINDING$/, '')] || null : 0;
          case 'getShaderParameter': case 'getProgramParameter': return a[1] === 'ACTIVE_UNIFORMS' ? 0 : true;
          default: return undefined;
        }
      };
    },
  });
  return { gl, live };
}

const line = (n) => ({
  points: new Float32Array(n * 3), speed: new Float32Array(n), offsets: new Uint32Array([0, n]),
});

test('flow buffers: built, rebuilt and removed, the flow bytes return to zero', () => {
  const { gl, live } = fakeGL();
  const ledger = trackGpuMemory(gl);
  const f = new FlowLines(gl, {});
  const a = line(10), b = line(40);
  f.setStreamlines(a.points, a.speed, a.offsets);
  f.setArrows(new Float32Array(30), new Float32Array(30), 1);
  const first = ledger.byKind().flow;
  assert.ok(first > 0, 'the flow category is counted');
  // A rebuild replaces the bytes, never adds to them.
  f.setStreamlines(b.points, b.speed, b.offsets);
  assert.ok(ledger.byKind().flow > first);
  f.setStreamlines(a.points, a.speed, a.offsets);
  assert.equal(ledger.byKind().flow, first, 'a rebuild leaves one copy');
  f.dispose();
  assert.equal(ledger.byKind().flow || 0, 0, 'removed: nothing counted');
  assert.equal(ledger.total, 0);
  assert.deepEqual(live, { buffer: 0, vao: 0, program: 0 }, 'every GL object deleted');
  assert.equal(f.bytesOnGpu, 0);
  f.dispose();                                            // twice: harmless
});

test('flow buffers: layers.js disposes them when the scene leaves the flow mode', async () => {
  const { readFile } = await import('node:fs/promises');
  const src = await readFile(new URL('../../app/static/vr/js/layers.js', import.meta.url), 'utf8');
  assert.match(src, /if \(mode !== 'flow'\) \{ L\.flow = null; disposeLines\(\); \}/);
  assert.match(src, /function disposeLines\(\)[^}]*lines\.dispose\(\)/);
});
