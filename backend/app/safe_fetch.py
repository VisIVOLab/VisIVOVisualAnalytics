"""One way to fetch a URL the client chose — guard included, redirects too.

``assert_safe_fetch_url`` checks the URL the client sent. That is not enough on
its own: ``urlopen`` follows redirects by default, and a perfectly public host
is free to answer ``302 Location: http://169.254.169.254/`` or a loopback
address. The check has to run again on every hop, which means an opener rather
than a bare ``urlopen`` — and that is the kind of detail that is remembered in
one subsystem and forgotten in the next (it has already been fixed twice here,
in the SED model fetch and in the VLKB cutout client).

So it lives here, once, and the archive routes call it.
"""
from __future__ import annotations

import urllib.request
from pathlib import Path
from typing import Any

from .dependencies import assert_safe_fetch_url


def _redirect_handler(allowlist_env: str) -> type[urllib.request.HTTPRedirectHandler]:
    class _ValidatingRedirectHandler(urllib.request.HTTPRedirectHandler):
        """Re-run the SSRF check on every redirect target."""

        def redirect_request(self, req, fp, code, msg, headers, newurl):  # noqa: D102, ANN001
            try:
                assert_safe_fetch_url(newurl, allowlist_env=allowlist_env, block_private=True)
            except ValueError:
                # urllib closes `fp` on the paths it controls; raising from here
                # is not one of them, and leaving the socket to the garbage
                # collector keeps it alive for as long as the traceback does.
                try:
                    fp.close()
                except Exception:  # noqa: BLE001 — closing is best-effort
                    pass
                raise
            return super().redirect_request(req, fp, code, msg, headers, newurl)

    return _ValidatingRedirectHandler


def safe_urlopen(url: str, *, allowlist_env: str, timeout: float = 120.0,
                 headers: dict[str, str] | None = None) -> Any:
    """Open ``url`` with the SSRF policy applied to it *and* to every redirect.

    Raises ``ValueError`` (from the guard) before any connection is made when
    the URL itself is refused; ``urllib`` errors otherwise, for the caller to
    turn into its own message.
    """
    assert_safe_fetch_url(url, allowlist_env=allowlist_env)
    opener = urllib.request.build_opener(_redirect_handler(allowlist_env))
    request = urllib.request.Request(url, headers=headers or {})  # noqa: S310 — checked above
    return opener.open(request, timeout=timeout)


def describe_if_not_fits(path: Path, content_type: str) -> str:
    """Empty when the file really is FITS; otherwise why it is not.

    The check is on the bytes, not on the Content-Type: services mislabel FITS
    as octet-stream routinely, and mislabel their error pages as FITS just as
    readily.
    """
    try:
        size = path.stat().st_size
    except OSError as exc:
        return f"The download produced no file ({exc})."
    if size == 0:
        return "The service returned an empty response."

    with open(path, "rb") as handle:
        head = handle.read(4096)

    if head.startswith(b"SIMPLE"):
        return ""
    if head[:2] == b"\x1f\x8b":
        return ("The service returned a gzip-compressed file. Request it uncompressed, or "
                "save it and decompress it before opening.")
    if head[257:262] == b"ustar":
        return ("The service returned a tar archive rather than a single cutout — this ID "
                "probably needs the multi-cutout (async) endpoint.")

    # Whatever it is, the service usually explains itself in the body: a
    # VOTable <INFO>, an HTML error, a plain-text message. Show that.
    text = head.decode("utf-8", errors="replace").strip()
    detail = first_message(text)
    label = content_type or "an unknown type"
    if detail:
        return f"The service returned {label} instead of FITS: {detail}"
    return (f"The service returned {label} instead of FITS "
            f"({size} bytes, starting with {text[:120]!r}).")


def first_message(text: str) -> str:
    """The human-readable part of a VOTable / XML / HTML error body, as PLAIN text.

    Whatever comes back is written by a remote service and ends up in a dialog,
    so any markup inside it is stripped rather than passed along: a message that
    still contained ``<b>`` would be rendered as markup by a Qt message box that
    auto-detects rich text.
    """
    import html  # noqa: PLC0415
    import re  # noqa: PLC0415

    def _plain(raw: str) -> str:
        without_tags = re.sub(r"<[^>]*>", " ", raw)
        return " ".join(html.unescape(without_tags).split())[:300]

    # An explicit error INFO first: a VOTable can carry several, and the one
    # that says ERROR is the one worth showing.
    for pattern in (r"<INFO[^>]*value\s*=\s*[\"\']ERROR[\"\'][^>]*>(.*?)</INFO>",
                    r"<INFO[^>]*>(.*?)</INFO>",
                    r"<(?:title|h1|p)[^>]*>(.*?)</(?:title|h1|p)>"):
        match = re.search(pattern, text, re.IGNORECASE | re.DOTALL)
        if match and _plain(match.group(1)):
            return _plain(match.group(1))
    if text and not text.lstrip().startswith("<"):
        return _plain(text)
    return ""
