"""A render session in a process of its own.

VTK's ``Render()`` and Pillow's JPEG encoder hold the GIL. With the session in
the backend's process, every frame froze the event loop that receives the
client's commands and sends the frames, so a drag ran at the speed of the
render, the encode and the network one after the other (about 10 FPS on a V100
through an SSH tunnel, with the GPU idle half the time). In a child process the
render holds only the child's GIL: the backend keeps receiving commands and
sending the previous frame while the next one is made. A crash inside VTK or
the driver also ends that session, not the backend.

:class:`RenderSessionProcess` is the main-process side: the API the router and
the manager use (``initialize``, ``apply_command``, ``render_frame``,
``render_frame_if_changed``, ``render_rgb_frame``, ``consume_idr_flag``,
``close``, ``changed``, ``stats``, ``view``), forwarded over a pipe to
:func:`_serve`, which runs the real session in the child. Commands are sent
without waiting for a reply: the pipe is ordered, so the child has applied
them before it renders the next frame asked for.
"""
from __future__ import annotations

import asyncio
import atexit
import collections
import ctypes
import itertools
import logging
import multiprocessing
# Imported before the exit hook below is registered: it registers its own hook
# (which joins non-daemon children) on import, and hooks run in reverse order,
# so ours, which ends the children, runs first.
import multiprocessing.util  # noqa: F401
import os
import queue
import threading
import time
import weakref
from dataclasses import asdict
from typing import Any

from ._common import SessionStats

logger = logging.getLogger("visivo.render")

# The one message that is not answered.
_COMMAND = "cmd"

# Children still running, ended at interpreter exit: multiprocessing joins
# non-daemon children there, and one waiting on its pipe would never return.
_LIVE: weakref.WeakSet = weakref.WeakSet()


@atexit.register
def _end_children() -> None:
    for proxy in list(_LIVE):
        proxy._release()


# Sessions take the job's GPUs in turn (see _egl_device_for): one view
# renders on one GPU, so a second view or user gets a GPU of its own.
_next_slot = itertools.count()


def _pick_egl_device(cuda_ordinals: list[int | None], slot: int) -> int | None:
    """The EGL device for the ``slot``-th session, or None to leave VTK's choice.

    ``cuda_ordinals[i]`` is the CUDA ordinal of EGL device ``i`` as this process
    sees it (EGL_NV_device_cuda), None for a device it may not use. EGL lists
    every GPU of the node whatever CUDA_VISIBLE_DEVICES says; the CUDA query is
    what answers only for the job's GPUs (measured on PLEIADI-GPU: with
    CUDA_VISIBLE_DEVICES=2,3, EGL devices 0 and 1 refuse it, 2 and 3 answer 0
    and 1), so an EGL index taken from CUDA_VISIBLE_DEVICES could pick a GPU
    outside the allocation.
    """
    allowed = sorted((ordinal, index) for index, ordinal in enumerate(cuda_ordinals)
                     if ordinal is not None)
    if not allowed:
        return None
    return allowed[slot % len(allowed)][1]


def _egl_cuda_ordinals() -> list[int | None]:
    """CUDA ordinal of each EGL device, None where the device does not answer;
    empty when the mapping is unavailable (no EGL device query, or no device
    with EGL_NV_device_cuda), which is not the same as "no device allowed"."""
    try:
        egl = ctypes.CDLL("libEGL.so.1")
        get = egl.eglGetProcAddress
        get.restype, get.argtypes = ctypes.c_void_p, [ctypes.c_char_p]
        query_devices = get(b"eglQueryDevicesEXT")
        query_attrib = get(b"eglQueryDeviceAttribEXT")
        query_string = get(b"eglQueryDeviceStringEXT")
        if not query_devices or not query_attrib or not query_string:
            return []
        devices_fn = ctypes.CFUNCTYPE(ctypes.c_uint, ctypes.c_int, ctypes.POINTER(ctypes.c_void_p),
                                      ctypes.POINTER(ctypes.c_int))(query_devices)
        attrib_fn = ctypes.CFUNCTYPE(ctypes.c_uint, ctypes.c_void_p, ctypes.c_int,
                                     ctypes.POINTER(ctypes.c_ssize_t))(query_attrib)
        string_fn = ctypes.CFUNCTYPE(ctypes.c_char_p, ctypes.c_void_p, ctypes.c_int)(query_string)
        devices, count = (ctypes.c_void_p * 32)(), ctypes.c_int(0)
        if not devices_fn(32, devices, ctypes.byref(count)):
            return []
        ordinals: list[int | None] = []
        any_mapping = False
        for i in range(count.value):
            extensions = (string_fn(devices[i], 0x3055) or b"").split()   # EGL_EXTENSIONS
            if b"EGL_NV_device_cuda" not in extensions:
                ordinals.append(None)
                continue
            any_mapping = True
            value = ctypes.c_ssize_t(-1)   # EGLAttrib is intptr_t
            ok = attrib_fn(devices[i], 0x323A, ctypes.byref(value))   # EGL_CUDA_DEVICE_NV
            ordinals.append(value.value if ok and value.value >= 0 else None)
        return ordinals if any_mapping else []
    except (OSError, AttributeError):
        return []


def _egl_device_for(slot: int) -> None:
    """In the child, before the session builds its window: bind VTK's EGL
    window to this session's GPU.

    VTK_EGL_DEVICE_INDEX, not the default index: the default is a preference
    VTK abandons for another device when it fails, which could be a GPU
    outside the job; the explicit index fails instead. An index the operator
    set is left alone. When the CUDA mapping says no device is the job's, the
    session does not start; when there is no mapping at all (no
    EGL_NV_device_cuda), nothing can be decided and VTK keeps its default.
    """
    if os.environ.get("VTK_EGL_DEVICE_INDEX"):
        return
    log = logging.getLogger("visivo.render")
    ordinals = _egl_cuda_ordinals()
    if not ordinals:
        log.warning("[render-process] no EGL-to-CUDA device mapping: VTK picks the GPU")
        return
    index = _pick_egl_device(ordinals, slot)
    if index is None:
        raise RuntimeError("None of the node's GPUs is visible to this job "
                           f"(CUDA_VISIBLE_DEVICES={os.environ.get('CUDA_VISIBLE_DEVICES')!r}).")
    os.environ["VTK_EGL_DEVICE_INDEX"] = str(index)
    log.info("[render-process] slot %d renders on EGL device %d (CUDA ordinal %d)",
             slot, index, ordinals[index])


# How often a release in progress looks again at its deadlines.
_RELEASE_STEP_S = 0.05


def _release_deadlines(now: float, budget_s: float | None) -> list[float]:
    """When a release stops waiting for the child to exit by itself, after
    SIGTERM, and after SIGKILL: 5, 5 and 2 s apart, or 50/30/20 % of
    ``budget_s``."""
    waits = (5.0, 5.0, 2.0) if budget_s is None else (
        0.5 * budget_s, 0.3 * budget_s, 0.2 * budget_s)
    return list(itertools.accumulate(waits, initial=now))[1:]


class _View:
    """The part of the session's view state the main process reads."""

    def __init__(self) -> None:
        self.width = 0
        self.height = 0
        self.levels: dict[str, Any] | None = None


class RenderSessionProcess:
    """A :class:`RenderSession` running in a child process; see the module doc."""

    def __init__(self, session_id: str, dataset_path: str, *, hdu: int | None = None,
                 factory: str = "app.render_session:RenderSession") -> None:
        self.session_id = session_id
        self.dataset_path = dataset_path
        self.hdu = hdu
        self.owner_token: str | None = None
        self.stats = SessionStats()
        self.view = _View()
        self.changed = asyncio.Event()
        self._factory = factory
        # Two states, not one: a session stops taking requests when it is
        # closed or its child is gone, but its process, pipe and threads are
        # released once, whichever way it ended.
        self._refusing = False
        self._released = False
        # Release runs once; a second caller waits for the first to finish.
        self._release_lock = threading.Lock()
        self._release_started = False
        self._release_done = threading.Event()
        # When each stage of the running release gives up waiting (see
        # _release): a later caller with a tighter budget moves them earlier.
        self._release_deadlines: list[float] | None = None
        self._process: multiprocessing.process.BaseProcess | None = None
        self._conn = None
        self._pending: collections.deque[asyncio.Future] = collections.deque()
        # Outgoing messages, written by a thread of their own: a blocking pipe
        # write (a child busy rendering, a full buffer) must never stall the
        # event loop. The lock keeps the pending answers in the order of the
        # requests in the queue.
        self._outbox: queue.Queue = queue.Queue()
        self._order_lock = threading.Lock()
        self._loop: asyncio.AbstractEventLoop | None = None
        # The child's key-frame flag, returned with each RGB frame.
        self._idr = False
        # Called (on the event loop) when the child exits on its own, a crash
        # or a kill: the manager frees the session's slot then, not at its
        # idle timeout.
        self.on_ended = None

    # ── Lifecycle ────────────────────────────────────────────────────────

    async def initialize(self) -> None:
        """Start the child and initialise the session in it."""
        if self._refusing or self._release_started:
            # Closed before it started (the manager let it go meanwhile): a
            # child started now would have nothing left to end it.
            raise RuntimeError(f"Session {self.session_id} is closed.")
        self._loop = asyncio.get_running_loop()
        ctx = multiprocessing.get_context("spawn")
        parent, child = ctx.Pipe(duplex=True)
        # Not a daemon: the session starts a reader process of its own for
        # large cubes, and daemonic processes may not have children. close()
        # and the exit hook end it instead.
        self.gpu_slot = next(_next_slot)
        from ..exit_with_parent import spawned_from_main_thread  # noqa: PLC0415
        self._process = ctx.Process(
            target=_serve,
            args=(child, self.session_id, self.dataset_path, self._factory, self.gpu_slot,
                  self.hdu, spawned_from_main_thread()),
            name=f"visivo-render-{self.session_id[:8]}", daemon=False,
        )
        self._process.start()
        _LIVE.add(self)
        child.close()
        self._conn = parent
        for target, role in ((self._write_messages, "send"), (self._read_replies, "reply")):
            threading.Thread(target=target, name=f"render-{role}-{self.session_id[:8]}",
                             daemon=True).start()
        await self._request("init")

    async def close(self, budget_s: float | None = None) -> None:
        """Ask the child to close its session (it releases its GPU context),
        then end it. ``budget_s`` bounds the whole close, for a shutdown: the
        polite request gets 60 % of it and ending the child the rest, killed
        if need be. Without it, up to 10 s for the request and 12 s to end the
        child."""
        if self._released:
            return
        deadline = None if budget_s is None else time.monotonic() + max(0.0, budget_s)
        try:
            if not self._refusing and self._process is not None and self._process.is_alive():
                try:
                    await asyncio.wait_for(self._request("close"),
                                           timeout=10 if budget_s is None else 0.6 * budget_s)
                except Exception:
                    logger.warning("[render-process %s] close did not answer",
                                   self.session_id[:8])
        finally:
            # Released even if this close is cancelled: a stalled child must
            # not outlive its session. The release is waited for whatever
            # happens to this task, so its own limit is what bounds the close.
            self._refusing = True
            left = None if deadline is None else max(0.2, deadline - time.monotonic())
            await asyncio.shield(self._release_in_thread(left))

    def _release_in_thread(self, budget_s: float | None) -> asyncio.Future:
        """:meth:`_release` on a thread of its own, as a future of the loop.
        Not the loop's default executor: it is shared with ``to_thread`` and
        the pool shutdown, and at shutdown with every other session, so a
        release would queue behind them and no budget would bound it."""
        loop = asyncio.get_running_loop()
        done = loop.create_future()

        def finish(error: BaseException | None) -> None:
            if not done.done():
                if error is None:
                    done.set_result(None)
                else:
                    done.set_exception(error)

        def run() -> None:
            error = None
            try:
                self._release(budget_s)
            except BaseException as exc:   # noqa: BLE001 - handed to the waiting close
                error = exc
            try:
                loop.call_soon_threadsafe(finish, error)
            except RuntimeError:
                pass   # the loop is closed: nobody is waiting any more

        threading.Thread(target=run, name=f"render-release-{self.session_id[:8]}").start()
        return done

    def _release(self, budget_s: float | None = None) -> None:
        """End the child (it exits after close, else it is terminated, and
        killed if that fails) and free the pipe and the writer, within
        ``budget_s`` when given. Idempotent; never on the event loop thread
        while the child may still be running."""
        deadlines = _release_deadlines(time.monotonic(), budget_s)
        with self._release_lock:
            first = not self._release_started
            self._release_started = True
            if first:
                self._release_deadlines = deadlines
            elif self._release_deadlines is not None:
                # A release is already running, maybe without a budget (the
                # child-gone path, the exit hook): a shutdown must not wait
                # out its 5+5+2 s beside it, so it moves the stages earlier.
                self._release_deadlines = [min(a, b) for a, b in
                                           zip(self._release_deadlines, deadlines)]
        if not first:
            self._release_done.wait(timeout=15 if budget_s is None else budget_s)
            return
        self._refusing = True
        try:
            proc = self._process
            if proc is not None:
                self._join_until(proc, 0)
                if proc.is_alive():
                    proc.terminate()
                    self._join_until(proc, 1)
                if proc.is_alive():
                    # Inside a native call that ignores SIGTERM (a driver, a
                    # long VTK pass): a shutdown must not leave it behind.
                    proc.kill()
                    self._join_until(proc, 2)
            self._outbox.put(None)   # ends the writer
            try:
                if self._conn is not None:
                    self._conn.close()
            except Exception:
                pass
            _LIVE.discard(self)
        finally:
            self._released = True
            self._release_done.set()

    def _join_until(self, proc, stage: int) -> None:
        """Wait for ``proc`` to exit until the release's deadline for
        ``stage``, read again at each short step: a later caller may move it."""
        while proc.is_alive():
            with self._release_lock:
                left = self._release_deadlines[stage] - time.monotonic()
            if left <= 0:
                return
            proc.join(timeout=min(left, _RELEASE_STEP_S))

    @property
    def ended(self) -> bool:
        """The session takes no more requests: closed, or its child is gone."""
        return self._refusing

    # ── The session API ──────────────────────────────────────────────────

    async def apply_command(self, command: dict[str, Any]) -> None:
        """Send a command; it is applied before any frame asked for later."""
        self._check_open()
        self.stats.commands_received += 1
        self.stats.last_command_at = time.time()
        if command.get("type") == "keepalive":
            # Only proof that someone is still looking: the child would mark
            # its scene and the push stream would send a frame for nothing.
            return
        self._outbox.put((_COMMAND, command))
        self.changed.set()

    def mark_dirty(self) -> None:
        # The child marks its scene on every command; a wake-up is all the
        # push stream needs from here.
        self.changed.set()

    async def render_frame(self) -> bytes:
        return await self._request("frame")

    async def render_frame_if_changed(self, since: int) -> tuple[bytes | None, int]:
        return await self._request("frame_if_changed", since)

    async def render_rgb_frame(self):
        rgba, render_ms, idr = await self._request("rgb")
        self._idr = self._idr or idr
        return rgba, render_ms

    async def refresh_levels(self) -> None:
        """Ask the child for its levels, after every command already sent:
        a command is not answered, and the levels it changes (a point
        session's colour range) would otherwise wait for the next frame."""
        await self._request("levels")

    def levels(self) -> dict[str, Any] | None:
        """The child's starting values as of its last answer (see
        :meth:`RenderSession.levels`); None before the first."""
        return self.view.levels

    def consume_idr_flag(self) -> bool:
        """The child's key-frame flag as of the last RGB frame (the WebRTC
        track asks right after receiving it)."""
        flag, self._idr = self._idr, False
        return flag

    # ── Plumbing ─────────────────────────────────────────────────────────

    def _check_open(self) -> None:
        if self._refusing or self._conn is None:
            raise RuntimeError(f"Session {self.session_id} is closed.")

    async def _request(self, kind: str, *args: Any) -> Any:
        """Send a request that is answered and wait for its answer."""
        self._check_open()
        future = self._loop.create_future()
        with self._order_lock:
            self._pending.append(future)
            self._outbox.put((kind, *args))
        return await future

    def _write_messages(self) -> None:
        """Writer thread: send queued messages in order until released."""
        while True:
            message = self._outbox.get()
            if message is None:
                return
            try:
                self._conn.send(message)
            except (OSError, ValueError):
                return   # the child is gone; the reader reports it

    def _read_replies(self) -> None:
        """Reader thread: hand each answer to the request waiting for it."""
        while True:
            try:
                reply = self._conn.recv()
            except (EOFError, OSError):
                try:
                    self._loop.call_soon_threadsafe(self._child_gone)
                except RuntimeError:
                    pass   # the loop is closed: the backend is shutting down
                return
            try:
                self._loop.call_soon_threadsafe(self._deliver, reply)
            except RuntimeError:
                return

    def _deliver(self, reply: tuple) -> None:
        status, value, stats, size, levels = reply
        for key, val in stats.items():
            if key not in ("commands_received", "last_command_at", "created_at"):
                setattr(self.stats, key, val)
        self.view.width, self.view.height = size
        if levels is not None:
            self.view.levels = levels
        if not self._pending:
            return
        future = self._pending.popleft()
        if future.done():
            return
        if status == "ok":
            future.set_result(value)
        else:
            future.set_exception(RuntimeError(value))

    def _child_gone(self) -> None:
        """The child exited or crashed: fail what is waiting, refuse the rest,
        and release its resources."""
        unexpected = not self._refusing
        if unexpected:
            logger.error("[render-process %s] render process ended unexpectedly",
                         self.session_id[:8])
        self._refusing = True
        while self._pending:
            future = self._pending.popleft()
            if not future.done():
                code = self._process.exitcode if self._process is not None else None
                future.set_exception(RuntimeError(
                    f"Render process for session {self.session_id} ended (exit code {code})."))
        if not self._released:
            self._loop.run_in_executor(None, self._release)
        if unexpected and self.on_ended is not None:
            try:
                self.on_ended()
            except Exception:   # noqa: BLE001 - the session is gone either way
                logger.exception("[render-process %s] on_ended failed", self.session_id[:8])


# ── The child ────────────────────────────────────────────────────────────────


def _load(factory: str):
    module, _, name = factory.partition(":")
    mod = __import__(module, fromlist=[name])
    return getattr(mod, name)


def _is_pose(message: tuple) -> bool:
    return (message[0] == _COMMAND and isinstance(message[1], dict)
            and message[1].get("type") == "xr_pose")


def merge_poses(messages: list[tuple]) -> list[tuple]:
    """``messages`` with each pose dropped that another pose follows directly:
    a pose replaces the one before it, so only the last of a run is applied.
    Everything else keeps its place, ``xr_stop`` and frame requests between
    poses included."""
    return [m for i, m in enumerate(messages)
            if not (_is_pose(m) and i + 1 < len(messages) and _is_pose(messages[i + 1]))]


def _refuse_all(conn, message: str) -> None:
    """The session could not be built: answer each request with the error,
    so the init waiting for it fails with the reason, then end."""
    from ._common import SessionStats as _Stats
    while True:
        try:
            kind = conn.recv()[0]
        except (EOFError, OSError):
            return
        if kind != _COMMAND:
            conn.send(("error", message, asdict(_Stats()), (0, 0), None))
        if kind in ("init", "close"):
            return


def _serve(conn, session_id: str, dataset_path: str, factory: str, gpu_slot: int = 0,
           hdu: int | None = None, pdeathsig: bool = False) -> None:
    """Child process: run the session, answering requests in the order received."""
    # The pipe's end-of-file stops the loop below only between requests; a
    # child busy rendering, or one whose session never starts, would outlive
    # a killed backend (issue #176). A thread, not a signal: on a Mac the
    # main thread runs Cocoa.
    from ..exit_with_parent import install as exit_with_parent  # noqa: PLC0415
    exit_with_parent(pdeathsig=pdeathsig)
    # A spawned child starts with logging unconfigured: without this the
    # session's messages (render timings, failures) would be lost.
    logging.basicConfig(level=logging.INFO,
                        format="%(asctime)s %(name)s %(levelname)s %(message)s")
    loop = asyncio.new_event_loop()
    asyncio.set_event_loop(loop)
    try:
        # GPU choice by EGL device: only where the window is an EGL one (on a
        # Mac there is one GPU and no EGL to ask).
        from ._window import egl_window_class
        if egl_window_class() is not None:
            _egl_device_for(gpu_slot)
        # Only when there is one: a FITS file's first image HDU is the
        # session's own choice.
        session = _load(factory)(session_id, dataset_path,
                                 **({} if hdu is None else {"hdu": hdu}))
    except Exception as exc:   # noqa: BLE001 - reported to the waiting init
        _refuse_all(conn, f"{type(exc).__name__}: {exc}")
        return

    # A ray-traced inset (#896) runs for seconds: it looks at the pipe between
    # its bands of rows and is dropped when a pose or a command is waiting, so
    # the frame of the new pose is not kept waiting for it. Polled from the
    # render thread while this loop waits for it: nothing else reads the pipe.
    # What this loop has read already (the backlog, below) counts too.
    session.abort_probe = lambda: bool(backlog) or conn.poll(0)

    def reply(status: str, value: Any) -> None:
        view = getattr(session, "view", None)
        size = (getattr(view, "width", 0), getattr(view, "height", 0))
        levels = session.levels() if hasattr(session, "levels") else None
        conn.send((status, value, asdict(session.stats), size, levels))

    backlog: collections.deque = collections.deque()
    while True:
        if not backlog:
            try:
                backlog.append(conn.recv())
            except (EOFError, OSError):
                break   # the backend went away
            # Whatever else has arrived meanwhile (a headset's poses, at 72 or
            # 90 Hz, pile up while a frame renders): only the newest pose of a
            # run is applied.
            try:
                while conn.poll(0):
                    backlog.append(conn.recv())
            except (EOFError, OSError):
                pass    # the next recv ends the loop
            backlog = collections.deque(merge_poses(list(backlog)))
        message = backlog.popleft()
        kind, args = message[0], message[1:]
        try:
            if kind == _COMMAND:
                loop.run_until_complete(session.apply_command(args[0]))
                continue
            if kind == "init":
                loop.run_until_complete(session.initialize())
                reply("ok", None)
            elif kind == "levels":
                reply("ok", None)   # the reply carries them
            elif kind == "frame":
                reply("ok", loop.run_until_complete(session.render_frame()))
            elif kind == "frame_if_changed":
                reply("ok", loop.run_until_complete(session.render_frame_if_changed(args[0])))
            elif kind == "rgb":
                rgba, render_ms = loop.run_until_complete(session.render_rgb_frame())
                reply("ok", (rgba, render_ms, session.consume_idr_flag()))
            elif kind == "close":
                loop.run_until_complete(session.close())
                reply("ok", None)
                break
            else:
                reply("error", f"unknown request {kind!r}")
        except Exception as exc:   # noqa: BLE001 - reported to the waiting request
            logger.exception("[render-process %s] %s failed", session_id[:8], kind)
            if kind != _COMMAND:
                reply("error", f"{type(exc).__name__}: {exc}")
    loop.close()
