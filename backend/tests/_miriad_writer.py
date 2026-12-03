"""Write a MIRIAD image dataset for the tests (issue #495), the way MIRIAD's
``hio`` and ``headio`` do: ``header`` holds 16-byte records (name, size in the
last byte) followed by the item, padded to 16, and ``image`` is the 4-byte item
header and the big-endian floats. The layout was checked by opening the result with
casacore's MIRIAD reader (see backend/tests/test_radio_image_dirs.py)."""
from __future__ import annotations

import struct
from pathlib import Path

import numpy as np

# A header string carries the byte-array marker (``char_item`` in headio.c is
# H_BYTE, 1); H_TXT (6) is the marker of line-oriented items such as history.
H_INT, H_REAL, H_DBLE, H_TXT = 2, 4, 5, 1


def _item(name: str, kind: int, value) -> bytes:
    """One record of ``header``. The 4-byte marker comes first; text follows it
    with no terminator, and a number sits at the marker's size rounded up to the
    number's own (4 for ints and floats, 8 for doubles), as ``wrhd*_c`` does."""
    marker = struct.pack(">i", kind)
    if kind == H_TXT:
        body = marker + str(value).encode("latin-1")
    elif kind == H_INT:
        body = marker + struct.pack(">i", int(value))
    elif kind == H_REAL:
        body = marker + struct.pack(">f", float(value))
    else:
        body = marker + b"\0" * 4 + struct.pack(">d", float(value))
    record = name.encode("latin-1").ljust(15, b"\0") + bytes([len(body)])
    return record + body.ljust(-(-len(body) // 16) * 16, b"\0")


def write_miriad_image(directory: Path, pixels: np.ndarray, items: dict[str, tuple[int, object]]) -> None:
    """``pixels`` in C order, ``(axis n .. axis 1)``; ``items`` the header items
    besides the axes, as ``name -> (type, value)``."""
    directory.mkdir(parents=True, exist_ok=True)
    shape = pixels.shape[::-1]
    header = _item("naxis", H_INT, len(shape))
    for n, size in enumerate(shape, 1):
        header += _item(f"naxis{n}", H_INT, size)
    for name, (kind, value) in items.items():
        header += _item(name, kind, value)
    (directory / "header").write_bytes(header)
    (directory / "image").write_bytes(struct.pack(">i", H_REAL)
                                      + np.ascontiguousarray(pixels, dtype=">f4").tobytes())
