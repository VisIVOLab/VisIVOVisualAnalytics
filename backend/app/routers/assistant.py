"""Scientific copilot endpoints (R-22).

A provenance-bound, tool-calling assistant over the existing validated workers.
The LLM provider is pluggable and defaults to a NullProvider when no API key is
configured — the tool catalogue and deterministic tools still work.
"""
from __future__ import annotations

import asyncio
import json
import logging
import os

from typing import Literal

from fastapi import APIRouter, Depends, HTTPException, status
from fastapi.responses import StreamingResponse
from pydantic import BaseModel, Field

from ..assistant import AssistantEngine, provider_from_env
from ..assistant.provider import configure as _configure_provider, public_config
from ..assistant.tools import tool_specs
from ..auth import verify_token
from ..dependencies import _require_dataset
from ..schemas import TabularFilter
from ..sessions import Session, get_session

router = APIRouter(tags=["assistant"])
logger = logging.getLogger("visivo.backend")
_auth = Depends(verify_token)

# Total wall-clock budget for one copilot query (it may run several tool calls,
# each a real compute). Bounds the DoS surface of the tool-executing loop.
_ASSISTANT_TIMEOUT_S = float(os.environ.get("VISIVO_ASSISTANT_TIMEOUT_S", "120"))

# A DEDICATED concurrency limit for copilot queries — deliberately NOT the global
# heavy-task semaphore: an assistant query spends much of its time waiting on the
# LLM (network I/O), and holding a heavy slot across that would starve real
# moment/isosurface compute. This bounds concurrent assistant queries instead.
_ASSISTANT_SLOTS = max(1, int(os.environ.get("VISIVO_ASSISTANT_SLOTS", "2")))
_ASSISTANT_SEM: asyncio.Semaphore | None = None


def _assistant_semaphore() -> asyncio.Semaphore:
    global _ASSISTANT_SEM
    if _ASSISTANT_SEM is None:
        _ASSISTANT_SEM = asyncio.Semaphore(_ASSISTANT_SLOTS)
    return _ASSISTANT_SEM


class AssistantTurn(BaseModel):
    # One prior conversation turn (plain text), for follow-up context.
    role: Literal["user", "assistant"]
    text: str = Field(max_length=4000)


class AssistantQueryRequest(BaseModel):
    # Bounded so an authenticated caller can't send an arbitrarily large prompt
    # (LLM cost-DoS). 4000 chars is ample for a data question.
    question: str = Field(max_length=4000)
    dataset_id: str | None = None
    # Prior conversation turns so the copilot can answer follow-ups in context.
    # Capped (20 turns ≈ 10 exchanges) to bound the request + LLM cost.
    history: list[AssistantTurn] = Field(default_factory=list, max_length=20)
    # The filters and 3-D regions the window of ``dataset_id`` has applied: the
    # rows it shows, which catalogue_summary describes besides the whole table.
    filters: list[TabularFilter] = Field(default_factory=list, max_length=64)


class AssistantConfigRequest(BaseModel):
    # User's choice of LLM back-end. Any field omitted is left unchanged; an
    # empty string clears it. Keys are held in server memory only.
    provider: str | None = None            # "auto" | "anthropic" | "openai" | "null"
    anthropic_key: str | None = None       # Claude
    openai_key: str | None = None          # ChatGPT (OpenAI cloud)
    base_url: str | None = None            # self-hosted / OpenAI-compatible server URL
    base_url_key: str | None = None        # key for the self-hosted endpoint (kept
                                           # separate from openai_key for security)
    model: str | None = None
    # Start again from what the operator configured through the environment,
    # then apply the fields above. The desktop's "use the server's
    # configuration" sends this alone.
    reset: bool = False


# Provider config + built provider are PER SESSION so users sharing one backend
# configure independent LLM providers/keys. Each is cached on the session and the
# built provider is invalidated when that session's config changes.
from ..assistant.provider import default_config as _default_config  # noqa: E402


def _session_config(session: Session) -> dict:
    if session.assistant_config is None:
        session.assistant_config = _default_config()
    return session.assistant_config


def _get_provider(session: Session):
    if session.assistant_provider is None:
        session.assistant_provider = provider_from_env(_session_config(session))
    return session.assistant_provider


def _invalidate_provider(session: Session) -> None:
    session.assistant_provider = None


@router.get("/v1/assistant/status", tags=["assistant"])
async def assistant_status(_: None = _auth, session: Session = Depends(get_session)) -> dict:
    """Which LLM provider is active for THIS session + its (non-secret) config."""
    provider = _get_provider(session)
    return {
        "configured": provider.configured,
        "provider": provider.name,
        # Why the copilot cannot answer, when that is known; "" otherwise.
        "problem": provider.problem,
        # The model in use, including one the backend picked by itself
        # (config.model is only what was configured); "" if not known yet.
        "model": provider.model_in_use,
        "n_tools": len(tool_specs()),
        "config": public_config(_session_config(session)),
    }


@router.post("/v1/assistant/config", tags=["assistant"])
async def assistant_config(request: AssistantConfigRequest, _: None = _auth,
                           session: Session = Depends(get_session)) -> dict:
    """Choose the LLM back-end at runtime FOR THIS SESSION — Claude, OpenAI/ChatGPT,
    or your own server (base_url of an OpenAI-compatible endpoint). Keys are stored
    in memory on the session only (not persisted, never logged/returned). Rebuilds
    that session's provider. With ``reset`` the session first goes back to the
    environment's configuration (a refused VISIVO_LLM_BASE_URL included)."""
    # A reset is built apart and kept only if the fields are valid, so a 422
    # leaves the session as it was.
    cfg = _default_config() if request.reset else _session_config(session)
    try:
        _configure_provider(
            cfg,
            provider=request.provider, anthropic_key=request.anthropic_key,
            openai_key=request.openai_key, base_url=request.base_url,
            base_url_key=request.base_url_key, model=request.model)
    except ValueError as exc:
        raise HTTPException(422, str(exc)) from exc
    session.assistant_config = cfg
    _invalidate_provider(session)
    provider = _get_provider(session)
    return {
        "valid": True,
        "configured": provider.configured,
        "provider": provider.name,
        # Why the copilot cannot answer, when that is known; "" otherwise.
        "problem": provider.problem,
        "model": provider.model_in_use,
        "config": public_config(cfg),
    }


@router.get("/v1/assistant/tools", tags=["assistant"])
async def assistant_tools(_: None = _auth) -> dict:
    """The tool catalogue the copilot can call (also usable directly)."""
    return {"tools": tool_specs()}


def _with_selection(entry: dict, request: AssistantQueryRequest) -> dict:
    """``entry`` as the tools see it: with the window's filters when it sent
    any (a copy, so the session's own entry is not written to)."""
    if not request.filters:
        return entry
    return {**entry, "_selection_filters": list(request.filters)}


def _datasets_seen(session: Session, request: AssistantQueryRequest,
                   entry: dict | None) -> dict:
    """The open datasets as the engine resolves them: the window's own entry
    with its selection, whether a tool names its dataset or leaves it out."""
    datasets = dict(session.datasets)
    if entry is not None and request.dataset_id and request.filters:
        datasets[request.dataset_id] = entry
    return datasets


@router.post("/v1/assistant/query", tags=["assistant"])
async def assistant_query(
    request: AssistantQueryRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> dict:
    """Answer a natural-language question, grounding every number in a tool call.

    Returns the answer, the recorded tool calls (provenance), and a
    reproducibility script. With no provider configured the answer explains how
    to enable one; the tool catalogue remains available.
    """
    if not request.question or not request.question.strip():
        raise HTTPException(422, "A non-empty question is required.")

    dataset_path: str | None = None
    dataset_entry: dict | None = None
    if request.dataset_id:
        dataset_entry = _require_dataset(session, request.dataset_id)
        # Not every dataset kind carries a filesystem "path" (a VBT is memory-
        # mapped and exposed via the entry itself), so resolve it defensively —
        # context-aware tools use the entry directly.
        dataset_path = dataset_entry.get("path")
        dataset_entry = _with_selection(dataset_entry, request)

    # Admission control. A copilot query drives real compute (moment/cube stats),
    # so it counts against BOTH the per-session budget (HTTP 429) AND a dedicated
    # assistant-concurrency semaphore. Critically, on a timeout the underlying
    # thread cannot be cancelled and keeps running, so we hold BOTH the session
    # slot and the assistant slot until the thread actually settles (mirroring
    # _run_heavy's E-03 pattern) — releasing them at the 120 s mark would let a
    # session pile up unbounded background compute threads.
    if not session.try_acquire_task_slot():
        raise HTTPException(
            status.HTTP_429_TOO_MANY_REQUESTS,
            "Too many concurrent compute tasks for this session.",
        )
    sem = _assistant_semaphore()
    try:
        await sem.acquire()
    except BaseException:
        # Cancelled/failed while queued on the semaphore, before _release_once is
        # wired — release the session slot we already took so it can't leak.
        session.release_task_slot()
        raise
    _released = False

    def _release_once(_fut: object = None) -> None:
        nonlocal _released
        if not _released:
            _released = True
            sem.release()
            session.release_task_slot()

    engine = AssistantEngine(_get_provider(session))
    prior_turns = [{"role": t.role, "text": t.text} for t in request.history]
    task = asyncio.ensure_future(
        asyncio.to_thread(engine.run, request.question, dataset_path,
                          request.dataset_id, dataset_entry, prior_turns,
                          datasets=_datasets_seen(session, request, dataset_entry)))
    try:
        result = await asyncio.wait_for(asyncio.shield(task), timeout=_ASSISTANT_TIMEOUT_S)
        _release_once()
        return result.to_dict()
    except asyncio.TimeoutError:
        # Hold both slots until the still-running thread settles (accurate
        # admission control); the client gets 504 now.
        task.add_done_callback(_release_once)
        raise HTTPException(
            status.HTTP_504_GATEWAY_TIMEOUT,
            f"Assistant query exceeded the {_ASSISTANT_TIMEOUT_S:.0f}s budget.",
        ) from None
    except BaseException:
        if task.done():
            _release_once()
        else:
            task.add_done_callback(_release_once)
        raise


def _sse(event: str, data: dict) -> str:
    return f"event: {event}\ndata: {json.dumps(data)}\n\n"


@router.post("/v1/assistant/stream", tags=["assistant"])
async def assistant_stream(
    request: AssistantQueryRequest,
    _: None = _auth,
    session: Session = Depends(get_session),
) -> StreamingResponse:
    """Server-Sent-Events variant of /query that streams PROGRESS as it runs.

    Emits ``event: tool`` (which analysis is running) and ``event: thinking`` as
    the agent loops, then a final ``event: result`` carrying the same payload as
    /query (or ``event: error``). Lets the UI show "Running cube_statistics…"
    instead of a blank spinner. Admission control mirrors /query exactly.
    """
    if not request.question or not request.question.strip():
        raise HTTPException(422, "A non-empty question is required.")

    dataset_path: str | None = None
    dataset_entry: dict | None = None
    if request.dataset_id:
        dataset_entry = _require_dataset(session, request.dataset_id)
        dataset_path = dataset_entry.get("path")
        dataset_entry = _with_selection(dataset_entry, request)

    # Same admission control as /query — acquire BEFORE streaming so a rejection
    # is a normal HTTP error, not a half-open stream.
    if not session.try_acquire_task_slot():
        raise HTTPException(
            status.HTTP_429_TOO_MANY_REQUESTS,
            "Too many concurrent compute tasks for this session.",
        )
    sem = _assistant_semaphore()
    try:
        await sem.acquire()
    except BaseException:
        session.release_task_slot()
        raise

    _released = False

    def _release_once(_fut: object = None) -> None:
        nonlocal _released
        if not _released:
            _released = True
            sem.release()
            session.release_task_slot()

    loop = asyncio.get_running_loop()
    queue: asyncio.Queue = asyncio.Queue()
    _DONE = object()

    def _progress(event: str, detail: str = "") -> None:
        # Called from the worker THREAD — hop back to the loop thread-safely.
        loop.call_soon_threadsafe(queue.put_nowait, (event, detail))

    engine = AssistantEngine(_get_provider(session))
    prior_turns = [{"role": t.role, "text": t.text} for t in request.history]
    task = asyncio.ensure_future(
        asyncio.to_thread(engine.run, request.question, dataset_path,
                          request.dataset_id, dataset_entry, prior_turns, _progress,
                          _datasets_seen(session, request, dataset_entry)))
    # Release the slots exactly when the WORKER settles — independent of the
    # generator/client. This is the only release path, so a client that
    # disconnects before or during streaming can never leak a slot (the compute
    # keeps the slot only until it actually finishes). _release_once is idempotent.
    task.add_done_callback(_release_once)
    task.add_done_callback(lambda _t: loop.call_soon_threadsafe(queue.put_nowait, _DONE))

    async def _gen():
        deadline = loop.time() + _ASSISTANT_TIMEOUT_S
        while True:
            remaining = deadline - loop.time()
            if remaining <= 0:
                yield _sse("error", {"error": f"Assistant query exceeded the "
                                              f"{_ASSISTANT_TIMEOUT_S:.0f}s budget."})
                break
            try:
                item = await asyncio.wait_for(queue.get(), timeout=remaining)
            except asyncio.TimeoutError:
                continue   # re-check the deadline
            if item is _DONE:
                if task.cancelled():
                    yield _sse("error", {"error": "cancelled"})
                elif task.exception() is not None:
                    yield _sse("error", {"error": str(task.exception())})
                else:
                    yield _sse("result", task.result().to_dict())
                break
            event, detail = item
            yield _sse(event, {"tool": detail} if event == "tool" else {})

    return StreamingResponse(_gen(), media_type="text/event-stream")
