// The headset path of the VR page on the desktop (issue #226), run by
// vr_lifecycle.mjs --regressions (and --xrfake alone). No headset here: a
// stand-in for WebXR (XR_FAKE, installed before the page's scripts with
// ?xrfake in the address) gives the page a session of two views, two
// controllers whose buttons the checks press, WebXR composition layers
// (XRWebGLBinding quad layers backed by real WebGL textures) and the frame
// loop. It catches what only runs in VR: the overlays as layers and their
// fallback, the controller models, the menu opened by the secondary hand,
// the readout under the primary ray, a smaller eye buffer, and the one
// active page across two tabs. What it cannot tell is how the Quest's
// compositor shows them: that is on the Quest check list.

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

/**
 * Waits until the stand-in has drawn `n` XR frames after this call (the input
 * just given read by one frame, what it changed drawn by the next), up to
 * `ms`: a check then reads the state those frames made, not whatever a fixed
 * delay happened to catch (a SwiftShader stereo frame can take well over
 * 150 ms on a loaded runner; issue #568). Returns the frames counted; a
 * session that has stopped drawing ends the wait at `ms`, and the check
 * that follows fails with the state it found.
 */
export async function xrFrames(c, n = 2, ms = 10000) {
  const got = await c.evaluate(`new Promise((r) => {
    const S = window.__xrfake;
    if (!S) { r(-1); return; }
    const f0 = S.frames, t0 = performance.now();
    (function poll() { if (S.frames >= f0 + ${n} || performance.now() - t0 > ${ms}) r(S.frames - f0); else setTimeout(poll, 10); })();
  })`, ms + 5000);
  if (got < n) console.log(`note: ${got < 0 ? 'no XR stand-in' : `${got} of ${n} XR frames in ${ms} ms`}`);
  return got;
}

/**
 * The spatial crop seen and grabbed (#277): with the Spatial crop tool the
 * right ray on a face's dot lights it, a drag moves that face; a drag on the
 * inside moves the crop; a drag elsewhere draws a new crop; the box is drawn.
 * That a clip change reaches the desktop is runHeadsetHubChecks' (#268).
 */
async function runCropChecks({ c, check, waitFor, label }) {
  const get = () => c.evaluate('window.__vrCrop.get()');
  const world = (t) => c.evaluate(`window.__vrCrop.world(${JSON.stringify(t)})`);
  const aim = async (p) => { await c.evaluate(`window.__xrfake.aimRight = ${JSON.stringify(p)}`); await xrFrames(c); };
  const trigger = async (on) => { await c.evaluate(`window.__xrfake.buttons.right[0].pressed = ${on}`); await xrFrames(c); };
  const aim0 = await c.evaluate('window.__xrfake.aimRight.slice()');
  await c.evaluate(`window.__vrMenu.act({ type: 'press', id: 'tab:range' }); window.__vrMenu.act({ type: 'press', id: 'sub:clip:box' })`);
  // The box is drawn by the frames after the tool is on: wait for them (#568).
  await waitFor(c, '(() => { const s = window.__vrCrop.get(); return s.on && s.lines >= 24; })()', 10000);
  const s0 = await get();
  check(`xrfake ${label}: crop: the Spatial crop tool draws the crop box`, s0.on && s0.lines >= 24, JSON.stringify(s0));
  // A pull without a drag on the box (nothing cropped: a new crop) changes
  // nothing and leaves no undo step (#277 review).
  const undoSize = () => c.evaluate('window.__vrMenu.ui.undo.size');
  const undo0 = await undoSize();
  await aim(await world([0.3, 0.3, 0.5]));
  await trigger(true);
  await trigger(false);
  const sc = await get();
  check(`xrfake ${label}: crop: a pull without a drag changes nothing and leaves no undo step`,
    (await undoSize()) === undo0 && sc.clip.min.every((v) => v === 0) && sc.clip.max.every((v) => v === 1), JSON.stringify({ undo0, now: await undoSize(), clip: sc.clip }));
  // B (undo) during a drag undoes that drag, not the step before it (#277 review).
  await aim(await world([1, 0.5, 0.5]));
  await trigger(true);
  for (const f of [0.9, 0.8]) await aim(await world([f, 0.5, 0.5]));
  const during = await get();
  await c.evaluate('window.__xrfake.buttons.right[5].pressed = true');
  await xrFrames(c);
  await c.evaluate('window.__xrfake.buttons.right[5].pressed = false');
  await xrFrames(c);
  await trigger(false);
  const su = await get();
  check(`xrfake ${label}: crop: B during a drag undoes that drag, nothing before it`,
    during.drag === 'face' && during.clip.max[0] < 0.9 && (await undoSize()) === undo0 && su.clip.max[0] === 1 && su.drag === null,
    JSON.stringify({ during: during.clip.max[0], undo0, now: await undoSize(), after: su.clip.max[0], drag: su.drag }));
  // Resize: the dot on the x-max face, then the ray swung towards the box's centre along x.
  await aim(await world([1, 0.5, 0.5]));
  await waitFor(c, `window.__vrCrop.get().hover === 'x-max'`, 5000);
  const hov = await get();
  check(`xrfake ${label}: crop: the dot under the ray lights up before the trigger`, hov.hover === 'x-max', JSON.stringify(hov.hover));
  await trigger(true);
  for (const f of [0.9, 0.8, 0.7]) await aim(await world([f, 0.5, 0.5]));
  await trigger(false);
  const s1 = await get();
  check(`xrfake ${label}: crop: dragging the x-max dot moves that face only`,
    Math.abs(s1.clip.max[0] - 0.7) < 0.03 && s1.clip.min[0] === 0 && s1.clip.max[1] === 1 && s1.clip.min[1] === 0, JSON.stringify(s1.clip));
  check(`xrfake ${label}: crop: that drag is one undo step`, (await undoSize()) === undo0 + 1, `${undo0} → ${await undoSize()}`);
  // Move: the inside (off the dots), dragged towards -x.
  const inside = [0.25, 0.3, 0.55];
  await aim(await world(inside));
  const hin = await get();
  await trigger(true);
  for (const dx of [0.05, 0.1, 0.15]) await aim(await world([inside[0] + dx, inside[1], inside[2]]));
  await trigger(false);
  const s2 = await get();
  const w1 = s1.clip.max[0] - s1.clip.min[0], w2 = s2.clip.max[0] - s2.clip.min[0];
  check(`xrfake ${label}: crop: dragging the inside moves the whole crop, its size kept`,
    hin.hover === 'inside' && Math.abs(w1 - w2) < 1e-6 && s2.clip.min[0] > 0.03, JSON.stringify({ hover: hin.hover, before: s1.clip, after: s2.clip }));
  // New: from a point in the part cropped away, dragged diagonally in the
  // view (the eyes look along -z: right is +x, up +y in the world).
  const p0 = await world([0.03, 0.15, 0.5]);
  await aim(p0);
  const hnew = await get();
  await trigger(true);
  for (const f of [0.03, 0.06, 0.09]) await aim([p0[0] + f, p0[1] + f, p0[2]]);
  const mid = await get();
  await trigger(false);
  const s3 = await get();
  const changed = [0, 1, 2].filter((i) => Math.abs(s3.clip.min[i] - s2.clip.min[i]) > 1e-3 || Math.abs(s3.clip.max[i] - s2.clip.max[i]) > 1e-3);
  check(`xrfake ${label}: crop: a drag elsewhere draws a new crop from two corners (two axes change, the third kept)`,
    hnew.hover === 'new' && changed.length === 2 && s3.clip.max[0] - s3.clip.min[0] > 0.05,
    JSON.stringify({ hover: hnew.hover, changed, clip: s3.clip, during: mid.drag }));
  // Put back: the whole box, Explore, the ray as before.
  await c.evaluate(`window.__vrMenu.act({ type: 'press', id: 'crop-reset' }); window.__vrMenu.act({ type: 'press', id: 'slab-all' }); window.__vrMenu.act({ type: 'press', id: 'tab:display' })`);
  await aim(aim0);
}

export const XR_FAKE = `(() => {
  if (!/[?&]xrfake/.test(location.search)) return;
  const noLayers = /[?&]xrfake=nolayers/.test(location.search);
  const ident = () => new Float32Array([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]);
  const translate = (x, y, z) => { const m = ident(); m[12] = x; m[13] = y; m[14] = z; return m; };
  const invertRigid = (m) => {
    const r = ident();
    for (let i = 0; i < 3; i++) for (let j = 0; j < 3; j++) r[4 * i + j] = m[4 * j + i];
    for (let i = 0; i < 3; i++) r[12 + i] = -(r[i] * m[12] + r[4 + i] * m[13] + r[8 + i] * m[14]);
    return r;
  };
  /** A pose at p whose -z points at q. */
  const lookAt = (p, q) => {
    let z = [p[0] - q[0], p[1] - q[1], p[2] - q[2]];
    const n = Math.hypot(...z); z = z.map((v) => v / n);
    let x = [z[2], 0, -z[0]]; const nx = Math.hypot(...x) || 1; x = x.map((v) => v / nx);
    const y = [z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0]];
    return new Float32Array([...x, 0, ...y, 0, ...z, 0, ...p, 1]);
  };
  const persp = (fovy, aspect, near, far) => {
    const f = 1 / Math.tan(fovy / 2), nf = 1 / (near - far);
    return new Float32Array([f / aspect, 0, 0, 0, 0, f, 0, 0, 0, 0, (far + near) * nf, -1, 0, 0, 2 * far * near * nf, 0]);
  };
  const S = window.__xrfake = { frames: 0, renderStates: [], quadsMade: 0, quadsLive: 0, copies: 0, ended: 0,
    buttons: { left: Array.from({ length: 7 }, () => ({ pressed: false, touched: false, value: 0 })),
               right: Array.from({ length: 7 }, () => ({ pressed: false, touched: false, value: 0 })) },
    aimRight: [0, 1.48, -0.75], rate: 72 };
  const head = [0, 1.6, 0];
  class FakeLayer {
    constructor(session, gl, opts = {}) {
      const s = opts.framebufferScaleFactor || 1;
      this.framebuffer = null;
      this.framebufferWidth = Math.round(1680 * s) * 2; this.framebufferHeight = Math.round(1760 * s);
      this.fixedFoveation = 1;
      this._gl = gl;
    }
    getViewport(view) {
      const c = this._gl.canvas, w = c.width / 2, h = c.height;
      return view.eye === 'left' ? { x: 0, y: 0, width: w, height: h } : { x: w, y: 0, width: w, height: h };
    }
  }
  window.XRWebGLLayer = FakeLayer;
  window.XRRigidTransform = class { constructor(p, o) { this.position = p; this.orientation = o; } };
  if (!noLayers) {
    window.XRWebGLBinding = class {
      constructor(session, gl) { this.gl = gl; }
      createQuadLayer(init) {
        const gl = this.gl;
        const tex = gl.createTexture();
        gl.bindTexture(gl.TEXTURE_2D, tex);
        gl.texStorage2D(gl.TEXTURE_2D, 1, gl.RGBA8, init.viewPixelWidth, init.viewPixelHeight);
        S.quadsMade++; S.quadsLive++;
        return { init, tex, needsRedraw: false, width: init.width, height: init.height, transform: null,
          destroy() { gl.deleteTexture(tex); S.quadsLive--; } };
      }
      getSubImage(layer) {
        // As the spec: only a layer of the active array (set in an earlier frame).
        if (!activeLayers.includes(layer)) throw new TypeError('getSubImage: the layer is not in the session active layers');
        S.copies++;
        return { colorTexture: layer.tex, viewport: { x: 0, y: 0, width: layer.init.viewPixelWidth, height: layer.init.viewPixelHeight } };
      }
    };
  } else {
    delete window.XRWebGLBinding;
  }
  let activeLayers = [], pendingLayers = null;
  const gamepad = (hand) => ({ buttons: S.buttons[hand], axes: [0, 0, 0, 0] });
  // As a Quest 3's Touch Plus controllers report themselves (most specific first).
  S.profiles = ['meta-quest-touch-plus', 'generic-trigger-squeeze-thumbstick'];
  const sources = ['left', 'right'].map((hand) => ({ handedness: hand, gripSpace: { hand, kind: 'grip' },
    targetRaySpace: { hand, kind: 'ray' }, gamepad: gamepad(hand), get profiles() { return S.profiles; } }));
  const headM = translate(...head);
  const viewFor = (eye) => {
    const m = translate(head[0] + (eye === 'left' ? -0.032 : 0.032), head[1], head[2]);
    return { eye, projectionMatrix: persp(1.6, 0.95, 0.05, 50), transform: { matrix: m, inverse: { matrix: invertRigid(m) } } };
  };
  // Every session is an object of its own, with its own listeners (issue
  // #305: the late 'end' of a refused offered session must not reach the
  // page's own session; a shared object hid that).
  const makeSession = (enabled) => {
    const listeners = {};
    const session = {
      id: ++S.sessions,
      get enabledFeatures() { return enabled; },
      inputSources: sources,
      supportedFrameRates: new Float32Array([72, 80, 90, 120]),
      frameRate: 72,
      ended: false,
      async updateTargetFrameRate(r) { this.frameRate = r; S.rate = r; },
      updateRenderState(s) {
        S.renderStates.push({ base: !!s.baseLayer, layers: s.layers ? s.layers.map((l) => (l instanceof FakeLayer ? 'projection' : 'quad')) : null });
        if (s.layers && !s.layers.every((l) => l instanceof FakeLayer || l.tex)) throw new Error('not a layer');
        // Applied at the next frame, as in a browser.
        pendingLayers = s.layers || (s.baseLayer ? [s.baseLayer] : pendingLayers);
      },
      // A reference space that can be recentred (S.recentre(): its 'reset' event, #276).
      async requestReferenceSpace() {
        const ls = [];
        const ref = { kind: 'ref', addEventListener(type, fn) { if (type === 'reset') ls.push(fn); } };
        S.recentre = () => ls.forEach((fn) => fn({ type: 'reset' }));
        return ref;
      },
      requestAnimationFrame(cb) { return requestAnimationFrame((t) => { if (!this.ended) { if (pendingLayers) { activeLayers = pendingLayers; pendingLayers = null; } S.frames++; cb(t, frame); } }); },
      // S.endDelayMs: the 'end' event comes that much later (a refused
      // offered session ending after the page's own one started, #305).
      async end() {
        if (this.ended) return;
        this.ended = true;
        S.ended++;
        live.delete(this);
        const fire = () => (listeners.end || []).forEach((f) => f({ session: this }));
        // S.endNever: a session whose end never comes nor settles (#305: the flag stays up, the page says reload).
        if (this.endNever) return new Promise(() => {});
        if (this.endDelayMs) await new Promise((r) => setTimeout(() => { fire(); r(); }, this.endDelayMs));
        else fire();
      },
      addEventListener(type, fn) { (listeners[type] = listeners[type] || []).push(fn); },
      // The checks' own: an input event as the browser would send it (a trigger's 'select', #383).
      _fire(type) { if (!this.ended) (listeners[type] || []).forEach((f) => f({ type, session: this })); },
    };
    const frame = {
      session,
      getViewerPose() {
        return { transform: { matrix: headM, position: { x: head[0], y: head[1], z: head[2] }, inverse: { matrix: invertRigid(headM) } },
          views: [viewFor('left'), viewFor('right')] };
      },
      getPose(space) {
        // Issue #256: a grip pose set by the checks (the watch gesture).
        if (space.kind === 'grip' && S.gripPose && S.gripPose[space.hand]) return { transform: { matrix: S.gripPose[space.hand] } };
        const p = space.hand === 'left' ? [-0.2, 1.3, -0.35] : [0.18, 1.35, -0.3];
        const q = space.hand === 'left' ? [-0.2, 1.3, -1.2] : S.aimRight;
        return { transform: { matrix: lookAt(p, q) } };
      },
      getJointPose() { return null; },
    };
    return session;
  };
  // Issue #237: ?xrgesture refuses a session asked for without a user
  // gesture (as a browser does, NotAllowedError); ?xroffer adds
  // offerSession, whose session comes when S.acceptOffer() is called (the
  // browser's own Enter VR pressed). As measured on a Quest 3 (Quest Browser
  // 157, issue #291): a session requested while an offer is pending is
  // granted and the offer stays pending; a second offerSession rejects the
  // first (InvalidStateError). ?xroffer=conflict refuses the request instead,
  // as reported on #291 ("already an active, immersive XRSession").
  const gestureOnly = /[?&]xrgesture/.test(location.search);
  const offerConflict = /[?&]xroffer=conflict/.test(location.search);
  // ?xrfail=<DOMException name>: every request refused with it (auto-enter's failures, #291).
  const failWith = (location.search.match(/[?&]xrfail=([A-Za-z]+)/) || [])[1] || '';
  S.offers = 0; S.offerPending = null; S.requests = 0; S.refused = 0; S.sessions = 0; S.endDelayMs = 0;
  // The sessions made and not ended yet (S.live() counts them).
  const live = new Set();
  S.live = () => live.size;
  const start = (opts) => {
    const enabled = ['local-floor', ...((opts && opts.optionalFeatures) || []).filter((f) => f !== 'layers' || !noLayers)];
    const session = makeSession(enabled);
    session.endDelayMs = S.endDelayMs;
    session.endNever = !!S.endNever;
    live.add(session);
    S.lastSession = session;
    return session;
  };
  const xr = {
    async isSessionSupported(mode) { return mode === 'immersive-vr' || mode === 'immersive-ar'; },
    async requestSession(mode, opts) {
      S.requests++;
      if (gestureOnly && !(navigator.userActivation && navigator.userActivation.isActive)) {
        S.refused++;
        throw new DOMException('requestSession needs a user gesture', 'NotAllowedError');
      }
      if (failWith) { S.refused++; throw new DOMException('the XR runtime refused the session (xrfail)', failWith); }
      if (offerConflict && S.offerPending) {
        S.refused++;
        throw new DOMException("Failed to execute 'requestSession' on 'XRSystem': There is already an active, immersive XRSession.", 'InvalidStateError');
      }
      if (live.size) throw new DOMException('There is already an active, immersive XRSession.', 'InvalidStateError');
      // A slow headset: the session answers after S.delayMs (a takeover check).
      const made = S.sessions;
      if (S.delayMs) await new Promise((r) => setTimeout(r, S.delayMs));
      // S.raceRefuse: a browser that refuses the request when its own offered
      // session was made meanwhile (#291, the 'offer-raced' message).
      if (S.raceRefuse && S.sessions > made) throw new DOMException('There is already an active, immersive XRSession.', 'InvalidStateError');
      return start(opts);
    },
  };
  if (/[?&]xroffer/.test(location.search)) {
    xr.offerSession = (mode, opts) => {
      if (S.offerPending) {
        const o = S.offerPending;
        S.offerPending = null;
        o.reject(new DOMException('OfferSession promise was cancelled because it was called more than once.', 'InvalidStateError'));
      }
      S.offers++;
      return new Promise((resolve, reject) => { S.offerPending = { resolve: () => resolve(start(opts)), reject }; });
    };
    // The browser's own Enter VR pressed: its session, even while the page
    // has one (S.live() > 0): the page must end it, never run two (#291).
    S.acceptOffer = () => { const o = S.offerPending; if (!o) return false; S.offerPending = null; o.resolve(); return true; };
  }
  Object.defineProperty(navigator, 'xr', { value: xr, configurable: true });
  // The native one waits for a real XR device.
  WebGL2RenderingContext.prototype.makeXRCompatible = async function () {};
})();`;

/** The XR checks on the page `c` (opened with ?xrfake or ?xrfake=nolayers). */
export async function runXRFakeChecks({ c, check, waitFor, label = 'layers', expectLayers = true }) {
  const say = (m) => console.log(`     xrfake ${label}: ${m}`);
  // A page after a session that had the real models: they load on the 2-D page, before Enter VR.
  const remembered = await c.evaluate(`localStorage.getItem('visivo.vr.controllerProfiles')`);
  if (remembered) {
    const pre = await waitFor(c, 'window.__vrControllerModels.preloaded.length === 2', 10000);
    const list = await c.evaluate('window.__vrControllerModels.preloaded');
    check(`xrfake ${label}: the controller models used last time load before Enter VR`, pre.value
      && list.includes('meta-quest-touch-plus/left') && list.includes('meta-quest-touch-plus/right'), `${pre.ms} ms ${JSON.stringify(list)}`);
  }
  const enter = await c.evaluate(`(async () => {
    const b = document.getElementById('enter-vr');
    for (let i = 0; i < 50 && b.disabled; i++) await new Promise((r) => setTimeout(r, 50));
    if (b.disabled) return 'Enter VR disabled';
    b.click();
    return 'clicked';
  })()`);
  const running = await waitFor(c, 'window.__xrfake.frames > 40 && !!window.__vrXR()', 15000);
  const why = running.value ? '' : await c.evaluate(`JSON.stringify({ status: document.getElementById('load-status').textContent.slice(-160),
    frames: window.__xrfake && window.__xrfake.frames, states: window.__xrfake && window.__xrfake.renderStates })`);
  check(`xrfake ${label}: Enter VR starts the session and draws frames`, enter === 'clicked' && running.value, `${enter}; ${running.ms} ms ${why}`);
  if (!running.value) return;
  const st = await c.evaluate('window.__vrXR()');
  const rs = await c.evaluate('window.__xrfake.renderStates');
  say(JSON.stringify({ st, renderStates: rs.slice(0, 4) }));
  if (expectLayers) {
    check(`xrfake ${label}: the projection layer is first of the layers array, overlays are quads`,
      st.overlaysAsLayers && st.quads && st.quads.active && rs.some((s) => s.layers && s.layers[0] === 'projection' && s.layers.length > 1),
      JSON.stringify(st.quads));
  } else {
    check(`xrfake ${label}: without layers, the base layer and the overlays in the scene`,
      !st.overlaysAsLayers && !st.quads && rs.some((s) => s.base) && !rs.some((s) => s.layers), st.layersNote);
  }
  await runControllerModelChecks({ c, check, waitFor, label });
  // The menu (#276): X (the secondary, left, hand's lower button) pressed
  // and let go opens it just above and beyond that hand; it stays open; X
  // again closes it; its × too.
  const pressX = async () => {
    await c.evaluate('window.__xrfake.buttons.left[4].pressed = true');
    await xrFrames(c);
    await c.evaluate('window.__xrfake.buttons.left[4].pressed = false');
    await xrFrames(c);
  };
  await pressX();
  const withMenu = await c.evaluate('window.__vrXR()');
  if (expectLayers) check(`xrfake ${label}: X opens the menu as a quad, and it stays open once X is let go`, (withMenu.quads.shown || []).includes('menu'), JSON.stringify(withMenu.quads.shown));
  else check(`xrfake ${label}: X opens the menu (in the scene), and it stays open once X is let go`, await c.evaluate('window.__vrMenu.ui.menu.open'));
  // The menu's pose is taken at the first XR frame after it opens: on a slow
  // runner the check can come before that frame.
  await waitFor(c, '!!window.__vrMenu.ui.menuModel', 3000);
  // The left grip is at (-0.2, 1.3, -0.35), the eyes at the fake's head.
  const place = await c.evaluate(`(() => { const m = window.__vrMenu.ui.menuModel, h = window.__xrfake.head || [0, 1.6, 0];
    return { p: [m[12], m[13], m[14]], head: h }; })()`);
  const hand = [-0.2, 1.3, -0.35];
  const dirOf = (v) => Math.atan2(v[0] - place.head[0], -(v[2] - place.head[2]));
  const dist = Math.hypot(place.p[0] - place.head[0], place.p[2] - place.head[2]);
  check(`xrfake ${label}: the menu opens above and beyond the left controller, 0.95 m from the eyes`,
    Math.abs(dist - 0.95) < 0.01 && Math.abs(dirOf(place.p) - dirOf(hand)) < 0.01 && place.p[1] > hand[1] + 0.3,
    JSON.stringify({ menu: place.p.map((v) => +v.toFixed(3)), dist: +dist.toFixed(3) }));
  await pressX();
  // A recentre (#276 review): the open menu, left behind by it, is placed again above the hand.
  await pressX();
  await waitFor(c, '!!window.__vrMenu.ui.menuModel', 3000);
  const placed = await c.evaluate('Array.from(window.__vrMenu.ui.menuModel.slice(12, 15))');
  await c.evaluate('window.__vrMenu.ui.menuModel[12] += 3; window.__vrMenu.ui.menuModel[14] += 3');
  await c.evaluate('window.__xrfake.recentre()');
  await xrFrames(c);
  await waitFor(c, '!!window.__vrMenu.ui.menuModel', 3000);
  const again = await c.evaluate('({ open: window.__vrMenu.ui.menu.open, p: Array.from(window.__vrMenu.ui.menuModel.slice(12, 15)) })');
  check(`xrfake ${label}: a recentre places the open menu again above the hand`,
    again.open && again.p.every((v, i) => Math.abs(v - placed[i]) < 1e-3), JSON.stringify({ placed, again }));
  await pressX();
  check(`xrfake ${label}: X again closes the menu`, !(await c.evaluate('window.__vrMenu.ui.menu.open')));
  await pressX();
  await c.evaluate(`window.__vrMenu.act({ type: 'press', id: 'menu-close' })`);
  await xrFrames(c);
  check(`xrfake ${label}: the menu's × closes it`, !(await c.evaluate('window.__vrMenu.ui.menu.open')));
  // The tool palette (#257): A (the right hand's lower button) opens it in front of that hand; A again closes it.
  await c.evaluate('window.__xrfake.buttons.right[4].pressed = true');
  await xrFrames(c);
  await c.evaluate('window.__xrfake.buttons.right[4].pressed = false');
  await xrFrames(c);
  const withPalette = await c.evaluate('({ x: window.__vrXR(), open: window.__vrPalette.state.open })');
  if (expectLayers) check(`xrfake ${label}: A opens the tool palette as a quad`, withPalette.open && (withPalette.x.quads.shown || []).includes('palette'), JSON.stringify(withPalette.x.quads.shown));
  else check(`xrfake ${label}: A opens the tool palette (in the scene)`, withPalette.open);
  await c.evaluate('window.__xrfake.buttons.right[4].pressed = true');
  await xrFrames(c);
  await c.evaluate('window.__xrfake.buttons.right[4].pressed = false');
  await xrFrames(c);
  check(`xrfake ${label}: A again closes it`, !(await c.evaluate('window.__vrPalette.state.open')));
  await runCropChecks({ c, check, waitFor, label });
  // The readout: the primary ray on the cube's emission.
  const hover = await waitFor(c, '!!window.__vrSelection.sel.hover', 4000);
  const ro = await c.evaluate('window.__vrXR()');
  if (expectLayers) {
    check(`xrfake ${label}: the readout under the primary ray, as a quad`, hover.value && (ro.quads.shown || []).includes('readout-live'),
      JSON.stringify(ro.quads.shown));
  } else {
    check(`xrfake ${label}: the primary ray finds the emission`, hover.value);
  }
  // Issue #256: no card stands in view by itself; the left wrist turned to the
  // eyes (the back of a left hand is the grip's -x) shows its card, turned away it goes.
  const idle = await c.evaluate('window.__vrWrist()');
  check(`xrfake ${label}: no wrist card without the watch gesture`, idle.secondary.alpha === 0 && idle.primary.alpha === 0, JSON.stringify(idle));
  await c.evaluate(`(() => {
    const p = [0.03, 1.45, -0.35], eye = [0, 1.6, 0];
    const n = (v) => { const l = Math.hypot(...v); return v.map((x) => x / l); };
    const cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
    const back = n(eye.map((v, i) => v - p[i]));
    const x = back.map((v) => -v);                       // left hand: its back is -x
    // +y along the arm (WebXR gripSpace): the left forearm across the chest, the elbow to the left.
    let y = [-1, 0, 0];
    const d = y[0] * x[0] + y[1] * x[1] + y[2] * x[2];
    y = n(y.map((v, i) => v - d * x[i]));
    const z = cross(x, y);
    window.__xrfake.gripPose = { left: new Float32Array([...x, 0, ...y, 0, ...z, 0, ...p, 1]) };
  })()`);
  const shown = await waitFor(c, 'window.__vrWrist().secondary.alpha === 1', 3000);
  const ws = await c.evaluate('({ w: window.__vrWrist(), x: window.__vrXR() })');
  check(`xrfake ${label}: the left wrist to the eyes shows the cube card`, shown.value
    && (!expectLayers || (ws.x.quads.shown || []).includes('wrist-secondary')), JSON.stringify({ w: ws.w, shown: ws.x.quads && ws.x.quads.shown }));
  await c.evaluate('window.__xrfake.gripPose = null');
  const gone = await waitFor(c, 'window.__vrWrist().secondary.alpha === 0', 3000);
  check(`xrfake ${label}: turned away, the card fades out`, gone.value, JSON.stringify(await c.evaluate('window.__vrWrist()')));
  // A smaller eye buffer during the session: the projection layer replaced, quads kept.
  const before = (await c.evaluate('window.__xrfake.renderStates')).length;
  await c.evaluate('window.__vrSetEyeScale(0.85)');
  await xrFrames(c, 3);
  const after = await c.evaluate('({ rs: window.__xrfake.renderStates, xr: window.__vrXR() })');
  const last = after.rs[after.rs.length - 1];
  check(`xrfake ${label}: a smaller eye buffer keeps drawing`, after.xr && after.xr.fbScale === 0.85 && after.rs.length > before
    && (expectLayers ? last.layers && last.layers[0] === 'projection' && after.xr.quads.active : last.base), JSON.stringify(last));
  // Frames keep coming: a count, not a rate. Under software GL (CI's
  // SwiftShader) a stereo frame takes about 100 ms, so wait up to 5 s for 5.
  const frames0 = await c.evaluate('window.__xrfake.frames');
  let frames1 = frames0;
  for (const t0 = Date.now(); Date.now() - t0 < 5000 && frames1 < frames0 + 5;) {
    await sleep(250);
    frames1 = await c.evaluate('window.__xrfake.frames');
  }
  check(`xrfake ${label}: frames keep coming`, frames1 >= frames0 + 5, `${frames1 - frames0} frames`);
  // The page's own cost of a stereo frame on this Mac (CPU; GPU where the timer query exists).
  const cost = await c.evaluate(`(() => { const s = window.__vrStats(72); return { n: s.n, cpu: s.cpu && s.cpu.mean, cpuP95: s.cpu && s.cpu.p95, gpu: s.gpu && s.gpu.mean, fps: s.fps }; })()`);
  say(`frame cost: CPU ${cost.cpu ? cost.cpu.toFixed(2) : 'n/a'} ms mean (p95 ${cost.cpuP95 ? cost.cpuP95.toFixed(2) : 'n/a'}), GPU ${cost.gpu ? cost.gpu.toFixed(2) : 'n/a'} ms, ${cost.n} frames`);
  // Leave VR: the quads go.
  await c.evaluate('window.__vrShell.act("exit-vr")');
  await waitFor(c, '!window.__vrXR()', 5000);
  const fake = await c.evaluate('window.__xrfake');
  if (expectLayers) check(`xrfake ${label}: leaving VR destroys the quads`, fake.quadsLive === 0 && fake.quadsMade > 0, `${fake.quadsMade} made, ${fake.copies} copies`);
  const errs = await c.evaluate(`window.__vrShell.diag.items.filter((e) => e.level === 'error').map((e) => e.event + ': ' + e.message)`);
  check(`xrfake ${label}: no page error in VR`, !errs.length && !c.pageErrors.length, [...errs, ...c.pageErrors].join(' / '));
}

/**
 * The real controller models (WebXR Input Profiles): both controllers of the
 * stand-in report meta-quest-touch-plus, so both get that vendored model,
 * drawn by R.drawModels (not the page's own mesh); its trigger moves when
 * the trigger's value changes. The value is set with `pressed` false (a
 * touched trigger), so the page acts on nothing (no pick, no selection).
 */
async function runControllerModelChecks({ c, check, waitFor, label }) {
  const ready = await waitFor(c, `(() => { const m = (window.__vrXR() || {}).controllerModels || {};
    return ['left', 'right'].every((h) => m[h] && m[h].status === 'ready'); })()`, 15000);
  const st = await c.evaluate('window.__vrXR()');
  check(`xrfake ${label}: the meta-quest-touch-plus models are loaded for both hands`,
    ready.value && ['left', 'right'].every((h) => st.controllerModels[h].profileId === 'meta-quest-touch-plus'),
    `${ready.ms} ms ${JSON.stringify(st.controllerModels)}`);
  await xrFrames(c);
  const drawn = await c.evaluate('window.__vrXR()');
  check(`xrfake ${label}: the real models are drawn, the page's own controllers are not`,
    drawn.modelDraws >= 12 && drawn.meshCount === 0, `${drawn.modelDraws} draw calls an eye, ${drawn.meshCount} mesh vertices`);
  const node = `window.__vrControllerNode('right', 'xr_standard_trigger_pressed_value')`;
  const before = await c.evaluate(node);
  await c.evaluate('(() => { const b = window.__xrfake.buttons.right[0]; b.value = 1; b.touched = true; b.pressed = false; })()');
  await xrFrames(c);
  const after = await c.evaluate(node);
  await c.evaluate('(() => { const b = window.__xrfake.buttons.right[0]; b.value = 0; b.touched = false; })()');
  await xrFrames(c);
  const back = await c.evaluate(node);
  // The node's world matrix: its rotation changes as the trigger is pulled.
  const diff = (a, b) => (a && b ? Math.max(...a.m.map((v, i) => Math.abs(v - b.m[i]))) : 0);
  const moved = diff(before, after), rest = diff(before, back);
  check(`xrfake ${label}: the trigger of the model moves with the trigger's value, and comes back`,
    before && before.drawn && moved > 0.05 && rest < 1e-4, `max matrix change ${moved.toFixed(3)} pulled, ${rest.toExponential(1)} released`);
  return { moved };
}

/**
 * A newer page claims while this one's session is still being made (a slow
 * headset): the session must be ended, not shown on the paused page. Then
 * this page takes over again. On a page opened with ?xrfake.
 */
export async function runDelayedTakeoverCheck({ c, check, waitFor }) {
  const r = await c.evaluate(`(async () => {
    const S = window.__xrfake; S.delayMs = 800; const ended0 = S.ended;
    document.getElementById('enter-vr').click();
    await new Promise((res) => setTimeout(res, 200));
    // Another page of this origin announces itself (a channel of its own),
    // with a cube of its own (#237: an empty one would stand down instead).
    const ch = new BroadcastChannel('visivo-vr-page');
    ch.postMessage({ type: 'claim', id: 'zz-other-page', t: Date.now() + 1, content: true, cube: 'other.fits' });
    ch.close();
    await new Promise((res) => setTimeout(res, 1500));
    S.delayMs = 0;
    return { xr: !!window.__vrXR(), active: window.__vrSingle.active, ended: S.ended - ended0 };
  })()`);
  check('one page: a session made while a newer page claims is ended, not shown', !r.xr && !r.active && r.ended === 1, JSON.stringify(r));
  await c.evaluate(`document.getElementById('take-over').click()`);
  await waitFor(c, 'window.__vrSingle.active', 3000);
}

/** After a lost context, Reload page reopens the cube that was on show. */
export async function runReloadCheck({ c, check, waitFor, path }) {
  // A marker the reload drops: the wait below cannot pass on the page before it (#568).
  await c.evaluate('window.__beforeReload = true; setTimeout(() => window.__vrShell.act("reload"), 50), true');
  const back = await waitFor(c, `!window.__beforeReload && !!(window.__vrState && window.__vrState.open && window.__vrState.openPath === ${JSON.stringify(path)})`, 30000);
  check('Reload page reopens the cube on show by its path', back.value, `${back.ms} ms`);
}

/**
 * One active page, by content (#226, #237). The page `c` shows a cube. A
 * second tab with nothing on show (a tab the browser restored, an empty
 * loader) stands down itself and names the cube, and `c` stays in use; its
 * "Use this window" still takes over. Then a newer tab with a cube makes
 * `c` stand down (Enter VR off, the notice), and Use this window takes over
 * again. `hubPages()`: the hub's connected pages of this session (the
 * stood-down page leaves it).
 */
export async function runSinglePageChecks({ c, check, waitFor, cdpPort, url, connect, hubPages = null }) {
  const open = async (u) => (await fetch(`http://127.0.0.1:${cdpPort}/json/new?${encodeURIComponent(u)}`, { method: 'PUT' })).json();
  const close = async (t, cx) => {
    try { cx.close(); } catch { /* closed */ }
    await fetch(`http://127.0.0.1:${cdpPort}/json/close/${t.id}`).catch(() => {});
  };
  const name = await c.evaluate(`(window.__vrState.openPath || '').split('/').pop()`);
  // 1. An empty tab: it stands down, this one stays.
  let t = await open(url);
  let c2 = connect(t.webSocketDebuggerUrl);
  try {
    await c2.send('Runtime.enable');
    const down = await waitFor(c2, '!!window.__vrSingle && !window.__vrSingle.active', 20000);
    await sleep(500);
    const st = await c2.evaluate(`({ vr: document.getElementById('enter-vr').disabled, banner: !document.getElementById('stood-down').hidden,
      text: document.getElementById('stood-down-text').textContent, notice: (window.__vrShell.notices.current() || {}).title || '' })`);
    const kept = await c.evaluate('window.__vrSingle.active');
    check('one page: an empty newer tab stands down itself, naming the window with the cube; the page with the cube stays in use',
      down.value && kept && st.vr && st.banner && !!name && st.notice.includes(name) && /shows nothing/.test(st.text),
      JSON.stringify({ kept, notice: st.notice, text: st.text.slice(0, 120) }));
    if (hubPages) {
      let pages = null;
      for (let i = 0; i < 30; i++) { pages = await hubPages(); if (pages && pages.length === 1) break; await sleep(200); }
      const mine = await c.evaluate('window.__vrHub.st.client');
      check('one page: the hub lists only the page in use (the empty one left it)', !!pages && pages.length === 1 && pages[0].client === mine,
        JSON.stringify((pages || []).map((p) => [p.client, p.cube && p.cube.path ? p.cube.path.split('/').pop() : null])));
    }
    // The user's "Use this window" on the empty tab wins all the same.
    await c2.evaluate(`document.getElementById('take-over').click()`);
    const took = await waitFor(c2, 'window.__vrSingle.active', 5000);
    const yielded = await waitFor(c, '!window.__vrSingle.active', 5000);
    check('one page: "Use this window" on the empty tab is the user\'s choice and takes over', took.value && yielded.value);
    await c.evaluate(`document.getElementById('take-over').click()`);
    await waitFor(c, 'window.__vrSingle.active', 5000);
    await waitFor(c2, '!window.__vrSingle.active', 5000);
  } finally {
    await close(t, c2);
  }
  // 2. A newer tab with a cube (a synthetic one here): this one stands down.
  t = await open(`${url.replace(/#.*$/, '')}&synthetic=48${url.includes('#') ? url.slice(url.indexOf('#')) : ''}`);
  c2 = connect(t.webSocketDebuggerUrl);
  try {
    await c2.send('Runtime.enable');
    const up = await waitFor(c2, '!!window.__vrSingle && window.__vrSingle.active && !!window.__vrState.cube', 20000);
    const first = await waitFor(c, '!window.__vrSingle.active', 5000);
    const st = await c.evaluate(`({ vr: document.getElementById('enter-vr').disabled, banner: !document.getElementById('stood-down').hidden,
      notice: (window.__vrShell.notices.current() || {}).id })`);
    check('one page: a newer tab with a cube makes this one stand down (Enter VR off, "Open in another window")', up.value && first.value
      && st.vr && st.banner && st.notice === 'stood-down', JSON.stringify(st));
    await c.evaluate(`document.getElementById('take-over').click()`);
    const back = await waitFor(c, 'window.__vrSingle.active', 5000);
    const other = await waitFor(c2, '!window.__vrSingle.active', 5000);
    const st2 = await c.evaluate(`({ vr: document.getElementById('enter-vr').disabled, banner: !document.getElementById('stood-down').hidden })`);
    check('one page: Use this window takes over, the other tab stands down', back.value && other.value && !st2.vr && !st2.banner, JSON.stringify(st2));
  } finally {
    await close(t, c2);
  }
}
