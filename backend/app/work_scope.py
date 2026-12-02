"""Progress and cancellation of a synchronous route (issue #723).

A route that answers in one response (the particles a ray-traced view draws:
tens of millions of rows read, a neighbour search, then the answer) leaves its
client with nothing to show for minutes. The client may send
``X-Visivo-Task-Id: task_<16 hex>``: the route then keeps a record in the task
registry under that id, so the client follows it with the route it already
uses for tasks (``GET /v1/tasks/{id}``: ``progress``, ``message``) and stops it
with ``DELETE /v1/tasks/{id}``. No second mechanism: it is a task record whose
work happens to be the request itself.

The work reports into the scope that is current in its context (a
``ContextVar``, which ``asyncio.to_thread`` copies to its worker thread), so
code deep in a reader or a search needs no argument threaded through it, and
costs one lookup when nobody is following::

    with work_scope.stage("Reading positions", 0.0, 0.3):
        ...
        work_scope.part(done_rows, total_rows, "rows")   # inside the stage's span

``part`` also checks for a cancellation and raises
:class:`~app.compute.abort.ComputationAborted`, which the route turns into an
answer nobody reads (the client has gone). Updates are throttled: the registry
takes a lock per update.
"""
from __future__ import annotations

import asyncio
import contextlib
import re
import time
from contextvars import ContextVar
from typing import Callable, Iterator, TypeVar

from .compute.abort import ComputationAborted
from .tasks import TASKS

T = TypeVar("T")

#: The shape of an id the client may choose: the registry's own (task_ + 16 hex).
_ID = re.compile(r"^task_[0-9a-f]{16}$")
#: At most one update of the record this often, except the last of a stage.
_MIN_INTERVAL_S = 0.5


class _Scope:
    def __init__(self, task_id: str) -> None:
        self.task_id = task_id
        self.lo, self.hi = 0.0, 1.0       # the span the current stage fills
        self.label = ""
        self._sent = 0.0

    def cancelled(self) -> bool:
        record = TASKS.peek(self.task_id)
        return record is None or record.status == "cancelled"

    def push(self, progress: float | None, message: str | None, force: bool = False) -> None:
        now = time.monotonic()
        if not force and now - self._sent < _MIN_INTERVAL_S:
            return
        self._sent = now
        changes: dict = {}
        if progress is not None:
            changes["progress"] = max(0.0, min(0.99, progress))
        if message is not None:
            changes["message"] = message
        if changes:
            TASKS.update(self.task_id, **changes)


_CURRENT: ContextVar[_Scope | None] = ContextVar("visivo_work_scope", default=None)


def valid_task_id(value: str | None) -> bool:
    # Not a str when a test calls the route function itself (FastAPI's Header default).
    return isinstance(value, str) and _ID.match(value) is not None


@contextlib.contextmanager
def tracked(operation: str, token: str | None, task_id: str | None) -> Iterator[None]:
    """Follow the work inside under ``task_id`` (the client's choice); without
    a usable id, or when it is taken, the work runs untracked. Must wrap the
    ``await asyncio.to_thread(...)`` itself so the thread inherits the scope."""
    record = (TASKS.adopt(task_id, operation, token) if valid_task_id(task_id) else None)
    if record is None:
        yield
        return
    scope = _Scope(record.task_id)
    handle = _CURRENT.set(scope)
    try:
        yield
    except (ComputationAborted, asyncio.CancelledError):
        # The client gave up, or the request was cancelled while its worker thread
        # runs on: the thread sees "cancelled" at its next checkpoint and stops.
        TASKS.update(record.task_id, status="cancelled", error="Cancelled by client.")
        raise
    except BaseException as exc:
        TASKS.update_if_running(record.task_id, status="failed", progress=1.0, error=str(exc))
        raise
    else:
        # A cancellation that came after the last checkpoint is still a cancellation.
        if not TASKS.update_if_running(record.task_id, status="completed", progress=1.0,
                                       message=""):
            raise ComputationAborted("Aborted by the client.")
    finally:
        _CURRENT.reset(handle)


async def in_thread(work: Callable[[], T]) -> T:
    """``await asyncio.to_thread(work)`` for a tracked route. When the request is
    cancelled (the client went away) the worker thread keeps running to its next
    checkpoint; this waits for it before letting the cancellation through, so the
    lock the route holds is not handed to the next request while the thread still
    uses the machine."""
    job = asyncio.ensure_future(asyncio.to_thread(work))
    try:
        return await asyncio.shield(job)
    except asyncio.CancelledError:
        scope = _CURRENT.get()
        if scope is not None:
            TASKS.update(scope.task_id, status="cancelled", error="Cancelled by client.")
        # The thread ends at its next checkpoint (or when its work does); what it
        # raises or returns has no reader. A second cancellation of the request
        # must not end the wait: the lock stays until the thread is done.
        while not job.done():
            with contextlib.suppress(Exception, asyncio.CancelledError):
                await asyncio.shield(job)
        if not job.cancelled():
            job.exception()   # retrieved: nobody is left to read it
        raise


def check() -> None:
    """Raise :class:`ComputationAborted` when the client cancelled the task (a
    request that waited its turn checks once it has it)."""
    scope = _CURRENT.get()
    if scope is not None and scope.cancelled():
        raise ComputationAborted("Aborted by the client.")


@contextlib.contextmanager
def stage(label: str | None, lo: float = 0.0, hi: float = 1.0) -> Iterator[None]:
    """A stage that fills ``[lo, hi]`` of the span enclosing it (of the whole
    task at the outermost level), named ``label`` (None: the enclosing one's
    name stays). Does nothing when nobody follows."""
    scope = _CURRENT.get()
    if scope is None:
        yield
        return
    outer = (scope.lo, scope.hi, scope.label)
    width = outer[1] - outer[0]
    scope.lo, scope.hi = outer[0] + lo * width, outer[0] + hi * width
    if label is not None:
        scope.label = label
    try:
        # Inside the try: a cancel found on entry still gives the enclosing
        # stage's span and label back.
        scope.push(scope.lo, scope.label, force=True)
        if scope.cancelled():
            raise ComputationAborted("Aborted by the client.")
        yield
    finally:
        scope.lo, scope.hi, scope.label = outer


def part(done: float, total: float, what: str = "") -> None:
    """``done`` of ``total`` of the current stage, and a check for a
    cancellation (raises :class:`ComputationAborted`)."""
    scope = _CURRENT.get()
    if scope is None:
        return
    if total > 0:
        fraction = max(0.0, min(1.0, done / total))
        text = scope.label
        if what:
            text = f"{scope.label}: {int(done):,} of {int(total):,} {what}"
        scope.push(scope.lo + (scope.hi - scope.lo) * fraction, text, force=done >= total)
    if scope.cancelled():
        raise ComputationAborted("Aborted by the client.")


def note(message: str) -> None:
    """A stage whose length is not known: the message alone."""
    scope = _CURRENT.get()
    if scope is not None:
        scope.push(None, message, force=True)
