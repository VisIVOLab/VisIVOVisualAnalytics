from __future__ import annotations

from typing import Annotated, Any, Literal
from pydantic import BaseModel, Field, model_validator

class ErrorDetail(BaseModel):
    error: str
    detail: str
    request_id: str = ""


class FileEntry(BaseModel):
    name: str
    path: str
    type: str
    size: int = 0
    modified_time: str = ""
    is_fits: bool = False
    # A directory that is one dataset, opened as a file would be: "casa" (a CASA
    # image) or "miriad" (a MIRIAD dataset) (issue #495); "bh_details" (a run's
    # black-hole logs, #729). "" for any other.
    dataset: str = ""


class FilesListResponse(BaseModel):
    valid: bool
    error: str
    current_path: str = ""
    entries: list[FileEntry]


class FileHeaderRequest(BaseModel):
    path: str


class FileHeaderResponse(BaseModel):
    valid: bool
    error: str
    cards: list[str]


class PlutoCompanionChoice(BaseModel):
    """The files of a PLUTO run the user chose (issue #585), each a path on
    the backend's file system: ``out`` the ``dbl.out`` / ``flt.out``, ``grid``
    the ``grid.out``, ``definitions`` the ``definitions.h`` / ``pluto.ini``.
    Omitted (None) keeps what is found or kept; an empty string forgets that
    one; ``forget`` drops everything kept for the run folder first. What is
    given is checked and kept for the data file's folder, so the run's next
    outputs open without asking."""
    out: str | None = None
    grid: str | None = None
    definitions: str | None = None
    forget: bool = False


class FileClassifyRequest(BaseModel):
    path: str
    #: A PLUTO data file whose companion files are elsewhere (issue #585).
    pluto_companions: PlutoCompanionChoice | None = None


class ParticleComponentInfo(BaseModel):
    """One selectable component of a particle snapshot (issue #31): a
    particle type, opened by its own path (a reference)."""
    name: str
    path: str
    num_rows: int = 0


class FileClassifyResponse(BaseModel):
    """What one file is, so a single *Open…* can decide where it goes."""
    valid: bool
    error: str = ""
    path: str = ""
    #: image | cube | dynspec | fits-table | catalogue | vbt | pluto | compressed |
    #: directory | unknown
    kind: str = ""
    #: dataset | catalogue | vbt | ask | unsupported — the route that opens it
    opener: str = ""
    #: The path to hand the opener when it differs from `path` — a VBT chosen by
    #: its `.bin` opens by its `.head` sidecar. Empty means "use `path`".
    open_path: str = ""
    #: False when the client should ask the user instead of dispatching.
    confident: bool = False
    #: One sentence for the user, in the words of what was actually found.
    detail: str = ""
    #: A particle snapshot's components (its particle types with particles),
    #: each opened by its own path; ``open_path`` is the first. Empty for a
    #: file of one component.
    components: list[ParticleComponentInfo] = []
    #: A PLUTO output that does not open as it stands (issue #585): one row per
    #: companion file (``role``, ``label``, ``required``, ``path`` found or
    #: kept, ``how``, ``note``), ``reason`` what is missing or disagrees, so the
    #: client can ask for the files. None for every other file.
    pluto_companions: dict | None = None


#: A VBT's byte order chosen against its header (issue #165): "little" or
#: "big"; None keeps what this backend already reads the file in (the header's
#: order, or an earlier choice).
VbtByteOrder = Literal["little", "big"] | None


class VbtByteOrderWarning(BaseModel):
    """A VBT whose values look like the other byte order than its header
    declares (app/vbt_byte_order.py). ``confidence`` is "overwhelming" or
    "strong"; ``evidence`` the scores of both orders and, per field, its
    first value read either way."""
    declared: str
    suggested: str
    confidence: str
    evidence: dict[str, Any] = {}


class OpenDatasetRequest(BaseModel):
    path: str
    # A VBT volume field only: read the file in this byte order (issue #165).
    byte_order: VbtByteOrder = None
    # A PLUTO output whose dbl.out / grid.out / definitions.h are elsewhere
    # (issue #585): checked, kept for the data file's folder, then used.
    pluto_companions: PlutoCompanionChoice | None = None


class DecompressRequest(BaseModel):
    """A compressed FITS (``.fits.gz``, ``.fz``) to decompress into the
    workspace cache before opening it (issue #57)."""
    path: str


class DatasetField(BaseModel):
    """A field of a multi-field source, opened as a dataset of its own."""
    name: str
    path: str      # what /v1/datasets/open takes to open it


class ColumnScaleInfo(BaseModel):
    """One column's conversion to physical units: ``value * factor`` in ``unit``;
    ``source`` is "definitions" (the run's definitions.h), "user" (typed with
    /v1/datasets/units) or empty (the reader's own unit system)."""
    factor: float
    unit: str = ""
    source: str = ""


class PhysicalUnitsInfo(BaseModel):
    """How a dataset is shown in physical units (issue #524): ``columns`` is the
    one table every reader fills (``app.physical_units.scales``), a viewer shows
    ``value * factor`` in ``unit``; the data itself stays in code units. A
    simulation volume has the columns ``value`` (its values), ``x``, ``y``,
    ``z`` (its coordinates) and ``time`` (the code time unit in seconds); a
    Gadget snapshot its own columns. A column that is absent has no known
    conversion (code units)."""
    active: bool = False
    source: str = "none"                # "definitions", "user" or "none"
    origin: str = ""                    # the definitions file the factors came from
    variable: str = ""
    # The run's code units in cgs, when known (UNIT_DENSITY, UNIT_LENGTH, UNIT_VELOCITY).
    unit_density: float | None = None
    unit_length: float | None = None
    unit_velocity: float | None = None
    value_quantity: str = ""            # density, velocity, pressure, magnetic or ""
    time_code: float | None = None      # the output's time in code units (PLUTO)
    columns: dict[str, ColumnScaleInfo] = Field(default_factory=dict)


class OpenDatasetResponse(BaseModel):
    valid: bool
    error: str
    dataset_id: str = ""
    session_id: str = ""           # R3: client must echo as X-Visivo-Session
    kind: str = ""
    active_axes: int = 0
    width: int = 0
    height: int = 0
    depth: int = 0
    degenerate_axes_summary: str = ""
    # Non-degenerate axes a cube drops, each showing its first plane (a STOKES
    # axis of a polarisation cube): {ctype, size, index_shown, value, label}.
    extra_axes: list[dict[str, Any]] = []
    # Set when the file opens as neither an image nor a cube (CASA axis order);
    # the reason, for the user. Empty for every file a viewer can show.
    not_displayable_reason: str = ""
    wcs_status: str = "ok"
    wcs_warning_message: str = ""
    wcs_sanitized_axes: list[int] = []
    spectral_axis_type: str = ""
    spectral_axis_unit: str = ""
    rest_freq_hz: float | None = None   # header RESTFRQ/RESTFREQ, Hz (None = absent)
    spacing: list[float] = [1.0, 1.0, 1.0]
    # CRVAL - CDELT * (CRPIX - 1) on each axis: the linear value at pixel 0,
    # which names the grid (two views on the same grid compare it). On a
    # projected sky (SFL, SIN, TAN...) it is not the sky position of pixel 0:
    # that is /v1/datasets/pixel_to_sky's, or the header's WCS (issue #741).
    origin: list[float] = [0.0, 0.0, 0.0]
    bunit: str = ""
    ctype: list[str] = ["", "", ""]
    # The celestial system the header names for RA/DEC: its RADESYS ("" when
    # absent) and EQUINOX (None when absent). With the CTYPEs they say which frame
    # the sky axes are in (issue #575).
    radesys: str = ""
    equinox: float | None = None
    cunit: list[str] = ["", "", ""]
    crval: list[float] = [0.0, 0.0, 0.0]
    crpix: list[float] = [1.0, 1.0, 1.0]
    cdelt: list[float] = [1.0, 1.0, 1.0]
    beam_major: float | None = None
    beam_minor: float | None = None
    beam_pa: float | None = None
    beam_per_channel: bool = False   # a BEAMS table: one beam per channel (issue #401)
    # "header", "user" (typed with /v1/datasets/beam, issue #416), "none", or
    # "not_applicable" for data without celestial axes (VBT fields, raw
    # simulation fields), where no beam can be set.
    beam_source: str = ""
    # The values' unit when BUNIT is missing (TEMPSCAL/BTYPE/LABEL); equals
    # bunit when it is present, "" when nothing says. The note says where it
    # came from.
    intensity_unit: str = ""
    intensity_unit_note: str = ""
    # "header" (BUNIT), "user" (typed with /v1/datasets/intensity_unit,
    # issue #742), "inferred" (TEMPSCAL/BTYPE/LABEL), "none", or "" for data
    # with no intensity unit to state.
    intensity_unit_source: str = ""
    # Size-aware loading policy. Clients use ``recommended_load_mode``
    # to decide whether to auto-load full resolution or default to
    # preview-only. Threshold is configurable via
    # VISIVO_FULL_RES_THRESHOLD_BYTES (default 4 GiB, or a quarter of the
    # backend's memory when that is less).
    file_size_bytes: int = 0
    full_res_threshold_bytes: int = 4 * 1024 ** 3
    recommended_load_mode: str = "auto_full"  # "auto_full" | "preview_only"
    # A VisIVO Binary Table volume opens one field as a cube (issue #83): the
    # field shown, and every field of the file with the path that opens it.
    field_name: str = ""
    fields: list[DatasetField] = []
    # True for a volume of a simulation (a VBT field, a PLUTO variable, or a
    # cube whose axes are X, Y, Z): its slice may be taken along x, y or z at
    # a coordinate, where a spectral cube only steps through channels (#524).
    simulation_volume: bool = False
    # Physical units of the values, coordinates and time (issue #524); null
    # for a dataset that has none to give (an image, a spectral cube).
    physical_units: PhysicalUnitsInfo | None = None
    # A VBT volume (issue #165): the byte order its values are read in, the
    # one its header declares, and a warning when they look like the other.
    byte_order: str = ""
    byte_order_declared: str = ""
    byte_order_warning: VbtByteOrderWarning | None = None
    # True iff this backend can host server-side rendering for the
    # opened cube (EGL build + GPU detected). Backend-agnostic: any
    # client connecting to any backend (SKAVA-discovered, manually
    # added Remote Backend, localhost) reads this single flag to
    # decide whether to offer the "Use remote rendering" mode.
    server_side_rendering_available: bool = False


class SpectralChoice(BaseModel):
    """The spectral axis a product is computed on (issue #496), as in
    POST /v1/spectral/axis. All absent (or ``native``): the file's own axis."""
    # native, frequency (Hz), vrad or vopt (km/s).
    spectral_quantity: str = "native"
    # native or a SPECSYS name: BARYCENT, LSRK, LSRD, GEOCENTR, TOPOCENT, GALACTOC.
    spectral_frame: str = "native"
    # Replaces the header's rest frequency for the velocities (Hz).
    rest_freq_hz: float | None = None
    # The unit the axis is shown in (issue #582): m/s or km/s for a velocity,
    # Hz, kHz, MHz or GHz for a frequency; "native" is the quantity's own.
    spectral_unit: str = "native"
    # The brightness unit the values are shown in (issue #582), one of the
    # file's offers (POST /v1/datasets/display-units): "Jy/beam" as "mJy/beam".
    # The mask threshold of a moment is then in this unit too, and the map and
    # its BUNIT come out in it. Empty: the file's own.
    display_unit: str = ""

    def spectral_choice(self) -> dict[str, Any] | None:
        from .spectral_axis import normalize_choice  # noqa: PLC0415
        return normalize_choice(self.spectral_quantity, self.spectral_frame, self.rest_freq_hz,
                                self.spectral_unit)


class SpectralRangeChoice(SpectralChoice):
    """A spectral axis choice and the part of the band a PV diagram covers
    (issue #520). The range is optional and open-ended: a bound left out is
    the band's end. Channels are 0-based and inclusive; ``spectral_min`` and
    ``spectral_max`` are values of the chosen axis (a velocity in km/s, a
    frequency in Hz, or the file's own unit), in either order. Both kinds
    given: the channels that satisfy both."""
    channel_start: int | None = None
    channel_end: int | None = None
    spectral_min: float | None = None
    spectral_max: float | None = None

    def spectral_range(self) -> dict[str, Any] | None:
        """What the PV workers take as ``spectral_range``; None for the whole band."""
        rng = {"channel_start": self.channel_start, "channel_end": self.channel_end,
               "value_min": self.spectral_min, "value_max": self.spectral_max}
        return rng if any(v is not None for v in rng.values()) else None


class MomentProductRequest(SpectralChoice):
    dataset_id: str
    moment_order: int
    channel_start: int = 0
    channel_end: int = 0
    mask_enabled: bool = False
    threshold_value: float = 0.0
    # When True (and mask_enabled), the backend derives the mask threshold from
    # the data itself (median + 3·σ via MAD) instead of using threshold_value.
    threshold_auto: bool = False
    # R-03: for moment order 2 the default output is the velocity dispersion σ
    # (km/s), matching CASA/CARTA/SoFiA. Set True to return the raw variance σ²
    # (spectral_unit²) instead. Ignored for other orders.
    moment2_variance: bool = False


class MomentProductResponse(BaseModel):
    valid: bool
    error: str
    width: int = 0
    height: int = 0
    scalar_type: str = ""
    range_min: float = 0.0
    range_max: float = 0.0
    spectral_axis_type: str = ""
    spectral_axis_unit: str = ""
    # The axis the moment was computed on: quantity (frequency, vrad, vopt),
    # frame (SPECSYS), rest frequency (Hz), and a note when it was changed.
    spectral_quantity: str = ""
    spectral_frame: str = ""
    rest_freq_hz: float | None = None
    spectral_note: str = ""
    moment_unit: str = ""
    bunit: str = ""
    # Echo of the mask threshold actually applied (resolved value when
    # threshold_auto was requested); null when no mask was applied.
    threshold_used: float | None = None
    data_base64: str = ""


class CubePreviewRequest(BaseModel):
    dataset_id: str
    downsample: int = 1
    #: ``auto``: block means from the cube's brick pyramid when one is complete
    #: and current (issue #320; opening a cube never starts a build), else
    #: every ``downsample``-th voxel. ``strided``: every ``downsample``-th
    #: voxel whatever exists.
    source: Literal["auto", "strided"] = "auto"
    #: Physical units of a simulation volume (issue #524): the values come back
    #: multiplied by this factor (``PhysicalUnitsInfo.columns["value"].factor``); 1 is the
    #: file's own (code) units.
    value_scale: float = Field(1.0, gt=0, allow_inf_nan=False)
    #: A cube with a spectral axis comes with its default line mask (issue
    #: #755, ``app.line_mask``); false: none is computed (the plain threshold
    #: view the user switched back to).
    default_mask: bool = True


class DefaultMaskInfo(BaseModel):
    """The default view of a spectral-line cube drawn THROUGH a mask (issue #755).

    ``data_base64`` is the mask on the preview's own grid (same width, height
    and depth, z-major like the preview), one byte per voxel, 1 where the voxel
    is kept, compressed as ``compression`` says (the preview's convention). The
    view through it starts at ``threshold`` with the colour map over ``range``
    (null: the data range); ``plain_threshold`` and ``plain_range`` are the
    plain threshold view the user switches back to."""
    voxels: int
    compression: str = ""
    data_base64: str = ""
    threshold: float
    range: list[float] | None = None
    plain_threshold: float | None = None
    plain_range: list[float] | None = None


class CubePreviewResponse(BaseModel):
    valid: bool
    error: str
    width: int = 0
    height: int = 0
    depth: int = 0
    scalar_type: str = ""
    range_min: float = 0.0
    range_max: float = 0.0
    # The cube's default 3-D threshold, from its noise (issue #93); null for
    # a preview with no finite value.
    default_threshold: float | None = None
    # [low, high] to start the colour map with where isolated spikes would
    # stretch the data range (issue #755), never wider than range_min..range_max;
    # null: the data range.
    default_range: list[float] | None = None
    # The default line mask of a spectral-line cube (issue #755); null for any
    # other cube, for one with no connected emission, and when it was not asked
    # for. ``default_threshold`` and ``default_range`` above stay those of the
    # plain view.
    default_mask: DefaultMaskInfo | None = None
    # Empty string = uncompressed raw float32 (legacy default).
    # "qt-zlib"  = zlib bytes with 4-byte big-endian length prefix
    #              (Qt's qUncompress convention). Required for the
    #              compressed preview path; without it pydantic drops
    #              the field, the client falls back to "uncompressed",
    #              decodes zlib bytes as raw float32 → grey slice.
    compression: str = ""
    data_base64: str = ""
    # Where the preview came from (issue #320): "strided" (every
    # factors-th voxel of the cube) or "pyramid" (each voxel the mean of its
    # factors-sized cell, from brick-pyramid level ``level`` of ``levels``,
    # whose voxels are level_factors cube voxels per axis). Either way the
    # shape is ceil(n / factor) per axis; voxel i stands for cube voxel
    # i * factor + voxel_offset (for "pyramid" the centre of a whole cell;
    # the last cell of an axis may be shorter).
    source: str = ""
    level: int | None = None
    levels: int | None = None
    level_factors: list[int] | None = None
    factors: list[int] | None = None
    voxel_offset: float = 0.0


class CubeRegionLevelRequest(BaseModel):
    """A box of one level of detail of a cube (issue #321, app/region_level.py)."""
    dataset_id: str
    #: 0 is the cube itself; level ``l`` the cube halved ``l`` times per axis.
    level: int = Field(ge=0, le=62)
    #: The box, inclusive, in voxels of the level.
    x0: int
    x1: int
    y0: int
    y1: int
    z0: int
    z1: int
    #: Samples of the neighbours added on every side (the edge repeated
    #: outside the cube).
    ghost: Literal[0, 1] = 0
    #: ``auto``: a level >= 1 from the cube's brick pyramid when one is
    #: complete and current, else a strided read (never a build);
    #: ``pyramid``: from the pyramid only (409 without one); ``strided``:
    #: every ``2^level``-th voxel of the cube. Level 0 is always the cube.
    source: Literal["auto", "pyramid", "strided"] = "auto"
    #: Physical units of a simulation volume (issue #524): the values come back
    #: multiplied by this factor (``PhysicalUnitsInfo.columns["value"].factor``); 1 is the
    #: file's own (code) units.
    value_scale: float = Field(1.0, gt=0, allow_inf_nan=False)


class PyramidStatusRequest(BaseModel):
    dataset_id: str
    #: Start the build when the pyramid is missing, stale or failed long
    #: enough ago; ``false`` only reports.
    build: bool = False


class PyramidStatusResponse(BaseModel):
    valid: bool = True
    #: ``ready``, ``building``, ``missing``, ``failed`` or ``unsupported``
    #: (a cube no pyramid holds: a Stokes cube, a cube with an axis of one
    #: plane).
    state: str
    #: 0..1 while building; 1 when ready.
    progress: float = 0.0
    #: The pyramid's levels, brick and per-level (z, y, x) shapes when ready,
    #: else those a default build would have: the levels region_level_bin
    #: answers (strided without a pyramid).
    levels: int = 0
    brick: int = 0
    shapes: list[list[int]] = Field(default_factory=list)
    #: The pyramid file's size when ready, else about what a build writes.
    bytes_estimate: int = 0
    #: Why the last build failed, or why a pyramid found ready could not be
    #: opened.
    error: str = ""
    #: True while building (the 202 answers' convention).
    preparing: bool = False


class CubeSliceRequest(BaseModel):
    dataset_id: str
    #: "z" (a channel, the default of every spectral cube), or, on a
    #: simulation volume, "x" or "y": the plane is then y by z or x by z.
    axis: str
    index: int = 0
    #: The plane nearest to this coordinate of the axis, in the cube's world
    #: unit (code units for a simulation): instead of ``index`` when given.
    coordinate: float | None = None
    #: The longest side of the answer, in samples: the plane (or the region
    #: below) is read every ``stride`` pixels so that neither side exceeds it.
    #: 0 is the whole resolution, what clients before issue #381 get: a
    #: 7233 x 7233 channel is 209 MB of float32 at full resolution.
    max_longest_side: int = Field(0, ge=0)
    #: The region to read, inclusive source pixels, all four or none: the part
    #: of the plane a zoomed view shows. Clamped to the plane.
    x0: int | None = None
    x1: int | None = None
    y0: int | None = None
    y1: int | None = None
    #: Physical units of a simulation volume (issue #524): the values come back
    #: multiplied by this factor (``PhysicalUnitsInfo.columns["value"].factor``); 1 is the
    #: file's own (code) units.
    value_scale: float = Field(1.0, gt=0, allow_inf_nan=False)


class CubeSliceResponse(BaseModel):
    valid: bool
    error: str
    width: int = 0
    height: int = 0
    scalar_type: str = ""
    range_min: float = 0.0
    range_max: float = 0.0
    compression: str = ""
    data_base64: str = ""
    #: Where the samples sit on the plane: sample (i, j) is source pixel
    #: (x0 + i * stride, y0 + j * stride) of a full_width x full_height plane.
    full_width: int = 0
    full_height: int = 0
    x0: int = 0
    y0: int = 0
    stride: int = 1
    #: The plane served: its axis, its 0-based index along it and how many
    #: planes the axis has (what a coordinate was resolved to).
    axis: str = "z"
    index: int = 0
    planes: int = 0


class CubeSubvolumeRequest(BaseModel):
    dataset_id: str
    x0: int
    x1: int
    y0: int
    y1: int
    z0: int
    z1: int
    #: Physical units of a simulation volume (issue #524): the values come back
    #: multiplied by this factor (``PhysicalUnitsInfo.columns["value"].factor``); 1 is the
    #: file's own (code) units.
    value_scale: float = Field(1.0, gt=0, allow_inf_nan=False)


class CubeSubvolumeResponse(BaseModel):
    valid: bool
    error: str
    width: int = 0
    height: int = 0
    depth: int = 0
    scalar_type: str = ""
    range_min: float = 0.0
    range_max: float = 0.0
    spectral_axis_type: str = ""
    spectral_axis_unit: str = ""
    bunit: str = ""
    # Same compression negotiation as CubePreviewResponse — see comment
    # there. Required for the compressed-subvolume path; absent → silent
    # zlib-as-float32 corruption client-side.
    compression: str = ""
    data_base64: str = ""


class CubePvRequest(SpectralRangeChoice):
    dataset_id: str
    # 0-based cube pixel (x, y); fractional values are honoured (an edited path
    # is not snapped to the grid).
    vertices: list[list[float]]
    width_pixels: int = 1


class CubePvResponse(BaseModel):
    valid: bool
    error: str
    num_samples: int = 0
    depth: int = 0
    scalar_type: str = ""
    compression: str = ""
    positions_base64: str = ""
    positions_arcsec_base64: str = ""
    pixel_scale_arcsec_per_pixel: float = 0.0
    spatial_unit: str = "pixel"
    data_base64: str = ""
    computed_on: str = ""
    width_pixels: int = 1
    # The band's width on the sky, arcsec (width_pixels x the sample step).
    width_arcsec: float = 0.0
    # Where each vertex sits on the offset axis (arcsec from the first vertex),
    # so the display's numbered vertices can be found on the diagram.
    vertex_offsets_arcsec: list[float] = []
    # The channels the diagram covers (0-based, inclusive): the whole band
    # unless a spectral range was asked for.
    channel_start: int = 0
    channel_end: int = 0
    vertex_count: int = 0
    total_length: float = 0.0
    valid_samples: int = 0
    spectral_axis_type: str = ""
    spectral_axis_unit: str = ""
    # Channel coordinates (float64 little-endian, base64), channel 0 first, in
    # spectral_axis_unit; and the linear axis they define (CDELT may be < 0).
    spectral_coordinates_base64: str = ""
    spectral_crval: float = 0.0
    spectral_cdelt: float = 0.0
    # The axis of the coordinates above: quantity, frame (SPECSYS), rest
    # frequency (Hz), and a note when it was changed.
    spectral_quantity: str = ""
    spectral_frame: str = ""
    rest_freq_hz: float | None = None
    spectral_note: str = ""
    step_pixels: float = 1.0
    sky_matrix_arcsec: list[float] = []
    bunit: str = ""
    beam_major: float | None = None
    beam_minor: float | None = None
    beam_pa: float | None = None


class TaskCreateResponse(BaseModel):
    valid: bool
    error: str
    task_id: str = ""
    status: str = ""
    cache_hit: bool = False


class TaskStatusResponse(BaseModel):
    valid: bool
    error: str
    task_id: str = ""
    operation: str = ""
    status: str = ""
    created_at: str = ""
    updated_at: str = ""
    progress: float = 0.0
    #: What the task is doing now, and the time left when it can tell ("" when
    #: it says nothing): the centre search of a profile on a large snapshot.
    message: str = ""
    cache_hit: bool = False
    result: dict[str, Any] | None = None


class ImageFullRequest(BaseModel):
    dataset_id: str


class ImagePreviewRequest(BaseModel):
    dataset_id: str
    max_longest_side: int = 1536


class ImageTileRequest(BaseModel):
    dataset_id: str
    # Pyramid level: 0 = full resolution, L decimates by 2**L.
    level: int = 0
    tile_x: int = 0
    tile_y: int = 0
    tile_size: int = 256


class ImageTileResponse(BaseModel):
    valid: bool
    error: str = ""
    width: int = 0            # actual tile pixel dims (≤ tile_size at edges)
    height: int = 0
    full_width: int = 0
    full_height: int = 0
    level: int = 0
    num_levels: int = 1
    tile_x: int = 0
    tile_y: int = 0
    tile_size: int = 256
    scalar_type: str = ""
    range_min: float = 0.0
    range_max: float = 0.0
    # Issue #85. True when the tile comes from the image's averaged pyramid:
    # pixel i of level L stands for source pixels i*2**L .. (i+1)*2**L - 1
    # (centred at i*2**L + (2**L - 1)/2), the mean of the 2x2 means of the
    # level below; false when sampled from the file (pixel i is source pixel
    # i*2**L).
    averaged: bool = False
    # The image's pyramid: "none" (small image, no pyramid), "building",
    # "ready" or "failed"; and the fraction of its build done.
    pyramid: str = "none"
    pyramid_progress: float = 0.0
    compression: str = ""
    data_base64: str = ""


class ImageFullResponse(BaseModel):
    valid: bool
    error: str
    width: int = 0
    height: int = 0
    full_width: int = 0
    full_height: int = 0
    scalar_type: str = ""
    range_min: float = 0.0
    range_max: float = 0.0
    is_preview: bool = False
    preview_scale_factor: float = 1.0
    compression: str = ""
    data_base64: str = ""


class CubeNoiseRequest(BaseModel):
    dataset_id: str
    x0: int
    x1: int
    y0: int
    y1: int
    channel_start: int = 0
    channel_end: int = 0


class CubeNoiseResponse(BaseModel):
    valid: bool
    error: str
    channel_start: int = 0
    channel_end: int = 0
    num_channels: int = 0
    mad: list[float] = []
    sigma: list[float] = []
    region: dict = {}
    # Fraction (0..1) of finite pixels in the selected region that were
    # exactly 0. A high value typically means the region overlaps off-source
    # blanked area and the noise estimate may be unreliable.
    blank_fraction: float = 0.0


class CatalogueOpenRequest(BaseModel):
    path: str
    format: str = "csv"
    # Optional: open SEVERAL catalogue files of the same format as ONE catalogue
    # (e.g. the 27 spatial subtables of a cosmological snapshot). When non-empty
    # these are concatenated; `path` is then a fallback label only.
    paths: list[str] = []
    # A VBT point table only: read it in this byte order (issue #165).
    byte_order: VbtByteOrder = None


class CatalogueFieldInfo(BaseModel):
    name: str
    type: str


class CatalogueCoordinateFields(BaseModel):
    ra: str = ""
    dec: str = ""
    #: Galactic longitude/latitude columns, when the catalogue carries l/b
    #: instead of RA/Dec — every VLKB table does. Reported as themselves, with
    #: `system` naming the frame, rather than copied into ra/dec: l/b relabelled
    #: as RA/Dec places a source up to 90 degrees from where it is.
    glon: str = ""
    glat: str = ""
    x: str = ""
    y: str = ""
    z: str = ""
    #: "sky" (RA/DEC) · "galactic" (l/b) · "cartesian" (X/Y/Z, e.g. Mpc)
    system: str = "sky"


class CatalogueOpenResponse(BaseModel):
    valid: bool
    error: str
    dataset_id: str = ""
    session_id: str = ""
    num_rows: int = 0
    fields: list[CatalogueFieldInfo] = []
    coordinate_fields: CatalogueCoordinateFields = CatalogueCoordinateFields()
    # The points can be drawn on this backend (/v1/render, issue #83): a VBT
    # point table, on a backend that renders server-side.
    server_side_rendering_available: bool = False
    # A VBT point table (issue #165): as for OpenDatasetResponse.
    byte_order: str = ""
    byte_order_declared: str = ""
    byte_order_warning: VbtByteOrderWarning | None = None
    # The format read ("vbt", "gadget", "csv", ...): a particle snapshot is
    # recognised by its content, whatever format was asked for (issue #31).
    format: str = ""
    # A simulation's particles read in place (a VBT of points, a snapshot's
    # particle type): cartesian, drawn ray-traced by default.
    particles: bool = False
    # The path the dataset is known by: for a snapshot, its particle type's
    # reference ("<first file>::gadget-type=<N>").
    path: str = ""
    # A snapshot's particle types with particles, each opened by its own path.
    components: list[ParticleComponentInfo] = []
    # A snapshot's header (time, redshift, box, cosmology, unit system, blocks)
    # and this particle type's columns, units and physical conversions.
    snapshot: dict[str, Any] = {}
    component: dict[str, Any] = {}
    #: What was done to the table on the way in (repeated rows merged), in words.
    notes: list[str] = []


class CatalogueSubsetRequest(BaseModel):
    dataset_id: str
    max_rows: int = 100000


class CatalogueSubsetResponse(BaseModel):
    valid: bool
    error: str
    rows: list[dict[str, Any]] = []


class TabularBox(BaseModel):
    fields: list[str]
    min: list[float]
    max: list[float]
    # The period of the three coordinates (a periodic simulation box), so the
    # box wraps round it; None: the dataset's own when it states one (a
    # cosmological Gadget snapshot's BoxSize), 0: no wrapping.
    period: float | None = None


class TabularSphere(BaseModel):
    fields: list[str]
    center: list[float]
    radius: float
    # As TabularBox.period: distances by the nearest periodic image.
    period: float | None = None


class TabularFilter(BaseModel):
    # A scalar predicate has field/op/value. A reproducible spatial predicate
    # has box or sphere plus op=inside|outside and an optional user-facing name.
    field: str = ""
    op: str = ""
    value: str = ""
    name: str = ""
    box: TabularBox | None = None
    sphere: TabularSphere | None = None


class TabularSortSpec(BaseModel):
    field: str
    direction: str = "asc"   # "asc" or "desc"


class TabularQueryRequest(BaseModel):
    dataset_id: str
    limit: int = 100000
    offset: int = 0
    # Empty means every column.  Large particle tables can request only the
    # coordinates needed for first paint, then hydrate all attributes in a
    # background query over the same deterministic sample.
    fields: list[str] = []
    filters: list[TabularFilter] = []
    sort: TabularSortSpec | None = None
    # When more rows match than ``limit``: an even sample of them (one in every
    # ``step`` of the response, from the ``phase``-th) instead of a page.
    even_sample: bool = False
    # Reproducible randomized stratified pages; phases are disjoint and together
    # cover all matches. Overrides even_sample; offset is unused while sampled.
    random_sample: bool = False
    phase: int = 0


class TabularQueryResponse(BaseModel):
    valid: bool
    error: str
    total_rows: int = 0
    returned_rows: int = 0
    step: int = 1   # number of sample phases (legacy even or randomized)
    # catalogue: row-oriented dicts
    rows: list[dict[str, Any]] = []
    # catalogue: the 0-based position of each returned row in the table as it
    # was opened, before any filter, sort or sample. SAMP names rows by it
    # (table.highlight.row), so a client that loaded a subset can map them.
    row_index: list[int] = []
    # VBT point: column-oriented base64 float64-LE
    num_rows: int = 0
    fields: list[str] = []
    columns: dict[str, str] = {}


class CatalogueDiagnosticsRequest(BaseModel):
    dataset_id: str
    field: str
    weight_field: str = ""
    bins: int = Field(default=64, ge=4, le=512)
    filters: list[TabularFilter] = []
    range_min: float | None = None
    range_max: float | None = None
    # Percentiles of the unweighted finite values (the median is 50), and
    # with them the sum: the statistics of a selection (issue #414).
    percentiles: list[float] = Field(default_factory=list, max_length=16)


class CataloguePercentile(BaseModel):
    percentile: float
    value: float


class CatalogueDiagnosticsResponse(BaseModel):
    valid: bool
    error: str
    field: str = ""
    field_unit: str = ""
    weight_field: str = ""
    weight_unit: str = ""
    selected_rows: int = 0
    finite_rows: int = 0
    minimum: float = 0.0
    maximum: float = 0.0
    mean: float = 0.0
    sum: float = 0.0
    stddev: float = 0.0
    percentiles: list[CataloguePercentile] = []
    weighted_mean: float | None = None
    weight_sum: float | None = None
    bin_edges: list[float] = []
    counts: list[float] = []
    weighting: str = "unweighted"
    selection: list[str] = []


class ProfileCentre(BaseModel):
    """Where a radial profile or a radius axis is measured from (issue #426).

    ``point``: the three coordinates in ``point``. ``target``: the position
    columns of row ``target_row`` of another open catalogue (a SubFind group
    or subhalo; same coordinate units as the particles). ``shrinking_sphere``:
    the mass-weighted shrinking-sphere centre of the selection (Power et al.
    2003), from ``start`` (default: the selection's periodic centre of mass)
    and ``initial_radius`` (default: its largest distance from the start),
    each sphere ``shrink_factor`` times the last, stopping before fewer than
    min(``min_particles``, max(100, 1 % of the selection)) particles remain.
    ``velocity``: the centre velocity radial velocities are taken against;
    by default the mass-weighted mean velocity of the particles within a
    tenth of the outer radius (at least 1000 of them)."""
    mode: Literal["point", "target", "shrinking_sphere"] = "shrinking_sphere"
    point: list[float] | None = None
    target_dataset_id: str = ""
    target_row: int | None = None
    start: list[float] | None = None
    initial_radius: float | None = None
    shrink_factor: float = Field(default=0.975, ge=0.5, lt=1.0)
    min_particles: int = Field(default=1000, ge=10)
    velocity: list[float] | None = None


class ParticleProfileRequest(BaseModel):
    dataset_id: str
    filters: list[TabularFilter] = []
    position_fields: list[str] = ["x", "y", "z"]
    #: None: vx, vy, vz when the table has them; []: no velocities.
    velocity_fields: list[str] | None = None
    #: None: "mass" when the table has it; "": every particle weighs 1.
    mass_field: str | None = None
    #: Numeric columns profiled per shell, "radial_velocity", and "mach_radial"
    #: (v_r / sound_speed: a gas component with a sound_speed column).
    columns: list[str] = []
    centre: ProfileCentre = ProfileCentre()
    r_min: float | None = None
    r_max: float | None = None
    bins: int = Field(default=32, ge=4, le=256)
    #: Polar axis of the polar and azimuthal velocity components; None: the
    #: angular momentum of the particles the centre velocity is taken from.
    axis: list[float] | None = None
    #: None: the dataset's own box (a periodic Gadget snapshot); 0: no
    #: wrapping; a length: that period on the three position fields.
    period: float | None = None
    #: "spherical": shells in the distance from the centre. "cylindrical":
    #: annuli in the distance R from the axis through the centre (r_min,
    #: r_max; the whole selection along the axis, or the slab z_min..z_max
    #: when both are given). "axial": slabs in the signed height z along the
    #: axis (z_min..z_max, default the selection's extent either way), over
    #: every R or only R < r_max. The axis is ``axis``, else the angular
    #: momentum of the central particles, else the table's z.
    geometry: Literal["spherical", "cylindrical", "axial"] = "spherical"
    z_min: float | None = None
    z_max: float | None = None
    #: What r_min, r_max, z_min and z_max are measured in (issue #597).
    #: "table": the table's own length unit (a Gadget snapshot's comoving kpc/h).
    #: "kpc": physical kpc, through the reader's factor (x a / h for a comoving
    #: run). "r200" / "r500": units of the object's R_200 (group_r_crit200) or
    #: R_500 (r500) read from the row of the target catalogue the centre uses
    #: (an HDF5 SubFind catalogue; the legacy group_tab has none), or of
    #: ``radius_reference``. The result's edges stay in the table's unit;
    #: ``profile.radius_axis`` carries them again in the unit asked.
    radius_unit: Literal["table", "kpc", "r200", "r500"] = "table"
    #: The length (table units) one "r200" or "r500" stands for; None: read it
    #: from the target row.
    radius_reference: float | None = Field(default=None, gt=0)


class ParticleProfileResponse(BaseModel):
    valid: bool
    error: str
    profile: dict[str, Any] = {}
    centre: dict[str, Any] = {}
    units: dict[str, Any] = {}
    provenance: dict[str, Any] = {}


class ParticleTotalsRequest(BaseModel):
    """Physical totals of the selected particles (issue #426)."""
    dataset_id: str
    filters: list[TabularFilter] = []
    #: Only used to read the row count when no other column is needed.
    position_fields: list[str] = ["x", "y", "z"]
    #: None: vx, vy, vz when the table has them; []: none.
    velocity_fields: list[str] | None = None
    #: None: "mass" when the table has it; "": none (no mass-weighted total).
    mass_field: str | None = None
    #: Specific internal energy: None: "u" when the table has it; "": none.
    energy_field: str | None = None


class ParticleTotalsResponse(BaseModel):
    valid: bool
    error: str
    totals: dict[str, Any] = {}
    provenance: dict[str, Any] = {}


class PhaseAxis(BaseModel):
    #: A numeric column, or "radius" / "radial_velocity" / "mach_radial" (need
    #: a centre; the last also a sound_speed column).
    field: str
    scale: Literal["linear", "log"] = "linear"
    bins: int = Field(default=64, ge=4, le=512)
    min: float | None = None
    max: float | None = None


class PhaseDiagramRequest(BaseModel):
    dataset_id: str
    filters: list[TabularFilter] = []
    x: PhaseAxis
    y: PhaseAxis
    #: "": every row weighs 1 (a count histogram).
    weight_field: str = ""
    position_fields: list[str] = ["x", "y", "z"]
    velocity_fields: list[str] | None = None
    mass_field: str | None = None
    centre: ProfileCentre | None = None
    period: float | None = None
    #: Mass fractions (of the binned weight) whose contour levels come back with
    #: the histogram as ``diagram.contours``; [] for none.
    contour_fractions: list[Annotated[float, Field(gt=0.0, le=1.0)]] = Field(
        default=[0.5, 0.9, 0.99], max_length=12)
    #: Files of the histogram to write into the Workspace Exports (download
    #: with GET /v1/exports/download): FITS (weight image with a WCS per axis,
    #: bin edges, counts, contour levels) and CSV (one row per non-empty bin).
    #: They come out of the same pass as the response.
    export_formats: list[Literal["fits", "csv"]] = Field(default=[], max_length=2)
    #: File name stem of the exports; "" = the snapshot's and the axes'.
    export_basename: str = ""


class PhaseDiagramResponse(BaseModel):
    valid: bool
    error: str
    diagram: dict[str, Any] = {}
    centre: dict[str, Any] = {}
    units: dict[str, Any] = {}
    provenance: dict[str, Any] = {}
    #: One entry per requested export: format, workspace_filename, size.
    exports: list[dict[str, Any]] = []


class StarFormationRequest(BaseModel):
    """Star formation of one object within an aperture (issue #597): the
    instantaneous rate from the gas ``sfr`` column and the history from the
    stars' formation times. Two open particle tables of the same snapshot:
    the gas (type 0) and the stars (type 4); either one alone gives its half."""
    #: Gas particle table (the SFR block); "": no instantaneous rate.
    gas_dataset_id: str = ""
    #: Star particle table (the AGE block, formation scale factor); "": no history.
    star_dataset_id: str = ""
    #: "point" (``point``, table units) or "target" (a row of another open
    #: catalogue: a SubFind group or subhalo). No shrinking-sphere search: the
    #: aperture belongs to an object already found.
    centre: ProfileCentre = ProfileCentre(mode="target")
    #: Aperture radius in ``radius_unit`` (see ParticleProfileRequest).
    aperture: float = Field(gt=0)
    radius_unit: Literal["table", "kpc", "r200", "r500"] = "kpc"
    radius_reference: float | None = Field(default=None, gt=0)
    #: Bin width of the history in Myr; the history runs over the whole age of
    #: the universe at the snapshot, the last bin being shorter when the width
    #: does not divide it. At most 20000 bins.
    bin_width_myr: float = Field(default=100.0, gt=0)
    #: Mass the history sums: None: ``initial_mass`` when the stars have it (the
    #: mass formed: no loss to the stellar winds and supernovae), else ``mass``.
    mass_field: str | None = None
    #: Position columns of both tables; the box's own period unless stated.
    position_fields: list[str] = ["x", "y", "z"]
    period: float | None = None
    #: Files of the history to write into the Workspace Exports: FITS (a table
    #: with the provenance in its header) and CSV (the same columns, the
    #: provenance as comment lines).
    export_formats: list[Literal["fits", "csv"]] = Field(default=[], max_length=2)
    export_basename: str = ""


class StarFormationResponse(BaseModel):
    valid: bool
    error: str
    centre: dict[str, Any] = {}
    aperture: dict[str, Any] = {}
    #: Instantaneous rate (None without a gas table).
    sfr: dict[str, Any] | None = None
    #: Formed mass and rate per time bin (None without a star table).
    history: dict[str, Any] | None = None
    cosmology: dict[str, Any] = {}
    units: dict[str, Any] = {}
    provenance: dict[str, Any] = {}
    exports: list[dict[str, Any]] = []


class ObjectPropertiesRequest(BaseModel):
    """Stellar, gas and black-hole mass and star formation rate of every
    object of a SubFind/FoF catalogue, from the catalogue and its snapshot
    (issue #596): the table of the stellar mass - black-hole mass relation.
    ``catalogue_dataset_id`` is an open FoF-groups (type 0) or subhalos
    (type 1) table; the particle tables are the open types of the snapshot
    it was made from (whole tables, not a loaded sample)."""
    catalogue_dataset_id: str
    #: Stars (type 4), gas (type 0, ``sfr`` block) and black holes (type 5).
    star_dataset_id: str = ""
    gas_dataset_id: str = ""
    bh_dataset_id: str = ""
    #: "catalogue": the catalogue's own columns (no pass over the snapshot);
    #: "members": the particles of the catalogue's own runs of rows (a Gadget-4
    #: HDF5 catalogue, the snapshot sorted by group); "aperture": the
    #: particles within ``aperture`` of the object's centre.
    membership: Literal["catalogue", "members", "aperture"] = "aperture"
    #: Aperture radius: physical kpc, or a multiple of the object's stellar
    #: half-mass radius (measured from the stars within
    #: ``half_mass_search_kpc`` of the centre).
    aperture: float = Field(default=30.0, gt=0)
    #: "table": the table's own length unit (comoving kpc/h for a cosmological
    #: Gadget snapshot), as the simulation group states its apertures.
    aperture_unit: Literal["kpc", "half_mass_radius", "table"] = "kpc"
    half_mass_search_kpc: float = Field(default=100.0, gt=0)
    #: Which black hole is the object's: most_massive (ties: the closest),
    #: closest to the centre, lowest_potential (the ``potential`` column), or
    #: the sum of every black hole counted. Default: most_massive, and for
    #: ``catalogue`` the catalogue's own sum.
    bh_rule: Literal["most_massive", "closest", "lowest_potential", "sum"] | None = None
    #: Columns summed: None = ``mass`` of the stars, ``bh_mass`` of the black
    #: holes (the subgrid BHMA when stored, else ``mass``).
    star_mass_field: str | None = None
    bh_mass_field: str | None = None
    #: The centre the apertures and the black-hole distances are about:
    #: "catalogue" (its x, y, z: SubFind's potential minimum, a legacy FoF
    #: catalogue's centre of mass), "potential_minimum" (the star with the
    #: lowest ``potential`` within ``centre_search_kpc`` of the catalogue's
    #: centre) or "stellar_centre" (shrinking spheres on the stars from the
    #: catalogue's centre, halving down to 10 kpc).
    centre: Literal["catalogue", "potential_minimum", "stellar_centre"] = "catalogue"
    #: Search radius of those two, physical kpc; None: each object's R_200c
    #: estimated from its catalogue mass.
    centre_search_kpc: float | None = Field(default=None, gt=0)
    #: Subhalo catalogues: only the central subhalo of each group.
    centrals_only: bool = False
    #: Keep the objects with at least this stellar mass (Msun) / star particles.
    min_stellar_mass_msun: float = Field(default=0.0, ge=0)
    min_star_particles: int = Field(default=0, ge=0)
    #: Only the N objects of largest catalogue mass (before the minimums).
    most_massive: int | None = Field(default=None, ge=1)
    #: Black holes of the snapshot are searched within this multiple of each
    #: object's catalogue half-mass radius (RHMS), and not within ``aperture``;
    #: with ``membership`` "catalogue" the stellar mass stays the catalogue's
    #: own and only the black hole comes from the snapshot (needs
    #: ``bh_dataset_id`` and a ``bh_rule`` other than "sum").
    bh_search_half_mass_factor: float | None = Field(default=None, gt=0)
    #: Who is assigned to whom when the snapshot's black holes are searched:
    #: "subhalo_to_bh" (each object takes its black hole by ``bh_rule``) or
    #: "bh_to_subhalo": each black hole of the snapshot takes its nearest object
    #: and is kept when within ``bh_search_half_mass_factor`` of that object's
    #: half-mass radius. The table then has one row per kept black hole (its
    #: ``index`` is the object's), so an object with several black holes appears
    #: several times and one with none not at all.
    bh_association: Literal["subhalo_to_bh", "bh_to_subhalo"] = "subhalo_to_bh"
    #: Stars of the central subhalos: those of the subhalo's own SubFind ID list
    #: (``PID``/``SOFF``/``SLEN``) within this radius of its centre, in
    #: ``central_star_aperture_unit``; the other objects keep the catalogue's
    #: stellar mass. Needs ``star_dataset_id`` and the ID list of a Gadget-3
    #: SubFind catalogue.
    central_star_aperture: float | None = Field(default=None, gt=0)
    central_star_aperture_unit: Literal["kpc", "table"] = "table"
    #: Groups the objects belong to: no low-resolution contaminants (the
    #: catalogue's ``NCON`` is 0) and a total mass (``MTOT``, Msun, h removed)
    #: above this.
    uncontaminated_only: bool = False
    min_group_mass_msun: float = Field(default=0.0, ge=0)
    #: A named definition of the simulation group's scripts (issue #707); the
    #: fields it sets are those this request leaves out. "nearest_bh": each
    #: subhalo's stellar mass is the catalogue's own (SMST[4]) and its black
    #: hole the nearest one, kept when within 2 half-mass radii; "nearest_subhalo":
    #: the same cut seen from the black holes (each takes its nearest subhalo; one
    #: row per black hole). "central_aperture":
    #: subhalos of uncontaminated groups; the black hole is the most massive
    #: within one half-mass radius; the central's stars are those of its ID list
    #: within 36 table length units, a satellite's the catalogue's.
    definition: Literal["nearest_bh", "nearest_subhalo", "central_aperture"] | None = None
    position_fields: list[str] = ["x", "y", "z"]
    period: float | None = None
    export_formats: list[Literal["fits", "csv"]] = Field(default=[], max_length=2)
    export_basename: str = ""


class ObjectPropertiesResponse(BaseModel):
    valid: bool
    error: str
    rows: int = 0
    #: One list per column (None where a value is not known).
    table: dict[str, list] = {}
    units: dict[str, str] = {}
    descriptions: dict[str, str] = {}
    catalogue: dict[str, Any] = {}
    definitions: dict[str, Any] = {}
    cosmology: dict[str, Any] = {}
    provenance: dict[str, Any] = {}
    warnings: list[str] = []
    timing_s: dict[str, float] = {}
    exports: list[dict[str, Any]] = []


class BoxPopulationRequest(BaseModel):
    """What the galaxy stellar mass function and the black-hole luminosity
    function of a box need besides the object table (issue #602): the volume
    of the box, whether it is a zoom-in, and the accretion rate of every black
    hole of the snapshot. ``dataset_id`` is any open particle table of the
    snapshot (its header gives the volume); ``bh_dataset_id`` its black-hole
    table (type 5), left out for the volume alone."""
    dataset_id: str
    bh_dataset_id: str = ""
    #: The accretion-rate column of the black holes (the snapshot's BHMD block).
    mdot_field: str = "bh_mdot"
    #: Refuse more accreting black holes than this (they travel as a list).
    max_rates: int = Field(5_000_000, ge=1)


class BoxPopulationResponse(BaseModel):
    valid: bool
    error: str
    #: Comoving volume (Mpc^3 and (Mpc/h)^3), h, redshift, the zoom-in
    #: evidence and notes (app/object_properties.box_volume).
    volume: dict[str, Any] = {}
    #: Black holes of the snapshot, the accretion rates of those that accrete
    #: (``rates_msun_yr``), how many there are and the column's definition.
    black_holes: dict[str, Any] = {}
    provenance: dict[str, Any] = {}
    warnings: list[str] = []
    timing_s: dict[str, float] = {}


class SnapshotCropObject(BaseModel):
    """A SubFind group or subhalo whose members are cropped (issue #601)."""
    kind: Literal["group", "subhalo"] = "subhalo"
    index: int = Field(0, ge=0)
    #: The Gadget-4 HDF5 group catalogue; "": the one of the same output
    #: beside the snapshot.
    catalogue: str = ""


class SnapshotCropRequest(BaseModel):
    """Crop a Gadget snapshot to the particles of a region or object and keep
    them as a Gadget HDF5 file in the Workspace Exports (issue #601)."""
    #: An open particle table of the snapshot (any of its types), or ...
    dataset_id: str = ""
    #: ... the snapshot's path (a file of it, its base name or its snapdir).
    path: str = ""
    #: The same box / sphere / scalar filters as the diagnostics, applied to
    #: every kept type (a scalar column must exist in all of them).
    filters: list[TabularFilter] = []
    #: Only the members of this SubFind object (and the filters).
    object: SnapshotCropObject | None = None
    #: Particle types to keep (0..5); null: every type with particles.
    types: list[int] | None = None
    #: Blocks to keep ("POS", "VEL", "MASS" ...; POS, ID and MASS where the mass table leaves it out always are); null: all.
    blocks: list[str] | None = None
    output_basename: str = ""
    #: Largest copy written, bytes; 0: the backend's (VISIVO_CROP_MAX_BYTES, 8 GiB).
    max_bytes: int = Field(0, ge=0)
    #: Only count: the result carries the plan (rows and bytes per type).
    plan_only: bool = False
    #: Seconds without a change after which the snapshot counts as finished;
    #: null: the backend's (VISIVO_SNAPSHOT_SETTLE_S, 30 s).
    settle_seconds: float | None = Field(None, ge=0, le=86400)


class SnapshotCropResponse(BaseModel):
    valid: bool
    error: str
    #: "snapshot_being_written" | "too_large" | "".
    error_code: str = ""
    #: Rows and bytes per type that the copy holds (or would).
    plan: dict[str, Any] = {}
    workspace_filename: str = ""
    output_path: str = ""
    bytes_written: int = 0
    provenance: dict[str, Any] = {}


class VbtOpenRequest(BaseModel):
    path: str
    format: str = ""
    byte_order: VbtByteOrder = None   # issue #165, as for /v1/catalogue/open


class VbtFieldInfo(BaseModel):
    name: str
    type: str  # "float32" or "float64"


class VbtOpenResponse(BaseModel):
    valid: bool
    error: str
    dataset_id: str = ""
    session_id: str = ""
    kind: str = ""          # "point" or "volume"
    fields: list[VbtFieldInfo] = []
    num_rows: int = 0
    scalar_type: str = ""
    dimensions: list[int] = []    # [nx, ny, nz] for volume
    spacing: list[float] = []     # [sx, sy, sz] for volume
    byte_order: str = ""          # issue #165, as for /v1/catalogue/open
    byte_order_declared: str = ""
    byte_order_warning: VbtByteOrderWarning | None = None


class VbtSubsetRequest(BaseModel):
    dataset_id: str
    max_rows: int = 0        # 0 → all rows
    field_name: str = ""     # volume: which field to return; empty → first field


class VbtSubsetResponse(BaseModel):
    valid: bool
    error: str
    kind: str = ""
    num_rows: int = 0
    fields: list[str] = []
    # point data: {field_name: base64-encoded float64-LE column}
    columns: dict[str, str] = {}
    # volume data: single-field block
    field_name: str = ""
    block: str = ""         # base64-encoded float32-LE voxel block
    dimensions: list[int] = []
    spacing: list[float] = []


class IsosurfaceMask(BaseModel):
    """The mask a viewer draws its volume through (the default line mask of its
    preview), so that the surface is of the same voxels: one byte per sample of
    ``shape`` (z, y, x), non-zero = kept, in Qt's ``qCompress`` framing, then
    base64. Sample ``i`` sits at cube voxel ``offset + i * stride``."""
    data_base64: str
    shape: tuple[int, int, int]
    stride: float = Field(default=1.0, ge=1.0)
    offset: float = Field(default=0.0, ge=0.0)


class IsosurfaceProductRequest(BaseModel):
    """One surface at ``threshold``, or several (issue #526): ``levels`` (an
    explicit list), or ``n_levels`` between ``level_min`` and ``level_max``
    spaced ``linear`` or ``log``. ``levels`` wins over ``n_levels``, which wins
    over ``threshold``; at most ``app.iso_levels.MAX_LEVELS`` surfaces."""
    dataset_id: str
    threshold: float | None = None
    levels: list[float] | None = None
    n_levels: int | None = Field(default=None, ge=1)
    level_min: float | None = None
    level_max: float | None = None
    spacing: Literal["linear", "log"] = "linear"
    mask: IsosurfaceMask | None = None

    @model_validator(mode="after")
    def _levels_resolve(self) -> "IsosurfaceProductRequest":
        self.resolved_levels()   # a request that names no valid level is a 422
        return self

    def resolved_levels(self) -> list[float]:
        """The surfaces' values, ascending."""
        from .iso_levels import resolve_levels  # noqa: PLC0415
        return resolve_levels(self.threshold, self.levels, self.n_levels, self.level_min,
                              self.level_max, self.spacing)


class IsosurfaceLevelMesh(BaseModel):
    """One surface of an isosurface answer, in the same encoding as the
    answer's own first-surface fields."""
    value: float
    compression: str = ""
    points_base64: str = ""
    polys_base64: str = ""
    normals_base64: str = ""
    num_points: int = 0
    num_polys: int = 0


class IsosurfaceProductResponse(BaseModel):
    valid: bool
    error: str
    # The first (lowest) level's surface, as before levels existed.
    compression: str = ""
    points_base64: str = ""
    polys_base64: str = ""
    normals_base64: str = ""
    num_points: int = 0
    num_polys: int = 0
    # Every surface, ascending by level value (issue #526).
    levels: list[IsosurfaceLevelMesh] = []
    # Levels asked for that cut no voxels: they have no surface.
    skipped_levels: list[float] = []
    # Sampling stride (z, y, x) of the extraction; (1, 1, 1) is the cube's own
    # grid, larger means the cube was sampled and the surfaces are coarser.
    stride: list[int] = []
    # Why it was sampled: the cube's size, the surfaces' triangles, or both.
    sampled_for: list[Literal["size", "triangles"]] = []
    num_polys_total: int = 0


class CosmologyDistanceRequest(BaseModel):
    z: float
    model: str = "Planck18"


class CosmologyDistanceResponse(BaseModel):
    valid: bool
    error: str
    # None (JSON null) when no real value was computed (e.g. valid=False).
    # 0.0 is a VALID redshift/distance, so it must NOT double as a sentinel.
    z: float | None = None
    model: str = ""
    comoving_Mpc: float | None = None
    luminosity_Mpc: float | None = None
    # Proper transverse scale at z (kpc per arcsecond, from D_A).
    scale_kpc_per_arcsec: float | None = None
    # DEPRECATED alias of scale_kpc_per_arcsec (#129): the old name, which is
    # not a proper motion. Same value; to be removed after one release.
    proper_motion_kpc_per_arcsec: float | None = Field(
        default=None, deprecated=True,
        description="Deprecated alias of scale_kpc_per_arcsec; removed after one release.")


class CosmologyBatchRequest(BaseModel):
    redshifts: list[float]
    model: str = "Planck18"


class CosmologyBatchResponse(BaseModel):
    valid: bool
    error: str
    model: str = ""
    # None entries mark invalid/uncomputable redshifts (valid z=0.0 stays 0.0).
    distances_Mpc: list[float | None] = []


class HiPSOpenRequest(BaseModel):
    url: str


class HiPSSurveyResponse(BaseModel):
    valid: bool
    error: str = ""
    survey_id: str = ""
    session_id: str = ""
    base_url: str = ""
    title: str = ""
    frame: str = "equatorial"   # "equatorial" | "galactic" | "ecliptic"
    max_order: int = 9
    min_order: int = 0
    tile_width: int = 512
    tile_formats: list[str] = []  # e.g. ["png", "jpeg"]


class HiPSTileInfo(BaseModel):
    pix: int
    order: int
    ra_center: float    # degrees
    dec_center: float   # degrees
    corners_ra: list[float]   # 4 values, degrees
    corners_dec: list[float]  # 4 values, degrees


class HiPSViewRequest(BaseModel):
    survey_id: str
    ra_center: float
    dec_center: float
    fov_deg: float
    order: int
    # Angular radius that actually covers the viewport. A field of view quoted
    # across the width says nothing about a tall window or a curved
    # projection; 0 falls back to deriving it from fov_deg.
    radius_deg: float = 0.0


class HiPSViewResponse(BaseModel):
    valid: bool
    error: str = ""
    tiles: list[HiPSTileInfo] = []


class TargetResolveRequest(BaseModel):
    name: str


class TargetResolveResponse(BaseModel):
    valid: bool
    error: str = ""
    ra_deg: float = 0.0
    dec_deg: float = 0.0
    resolved_name: str = ""
    source: str = ""


class CatalogueOverlayRequest(BaseModel):
    catalogue_path: str      # backend-side absolute path to a CSV file
    ra_center: float
    dec_center: float
    fov_deg: float
    # Angular radius that actually covers the viewport, corners included. The
    # client knows its aspect ratio and projection and can measure it; without
    # it the field is guessed from fov_deg alone and the corners are cut off.
    radius_deg: float = 0.0  # 0 = derive it from fov_deg
    ra_field: str = ""       # auto-detected if empty
    dec_field: str = ""
    max_sources: int = 5000  # spatial sub-sample cap


class HiPSRegistryEntry(BaseModel):
    id: str = ""
    title: str = ""
    url: str = ""
    category: str = ""
    regime: str = ""
    frame: str = ""
    tile_formats: list[str] = []
    kind: str = ""          # image | catalog | cube | spectral-cube | unknown
    max_order: int = 0


class HiPSRegistryResponse(BaseModel):
    valid: bool
    error: str = ""
    surveys: list[HiPSRegistryEntry] = []


class CatalogueOverlaySource(BaseModel):
    ra: float
    dec: float


class CatalogueOverlayResponse(BaseModel):
    valid: bool
    error: str = ""
    sources: list[CatalogueOverlaySource] = []
    total_in_view: int = 0
    truncated: bool = False



# ── SoFiA-2 suggested parameters (issue #64) ────────────────────────────────

class Sofia2SuggestRequest(BaseModel):
    """``data_type`` and ``line`` override what the suggester deduces: send
    them when the previous answer was ``ambiguous``. (The "goal" field of the
    first draft is gone with the flux goal; like any unknown field it is
    ignored, so a client that still sends it is not refused.)"""
    data_type: Literal["emission", "absorption", "continuum"] | None = None
    line: Literal["hi", "galactic"] | None = None


class Sofia2Choice(BaseModel):
    """A deduction the user may have to confirm: ask when ``ambiguous``."""
    value: str
    deduced: bool
    ambiguous: bool
    reason: str
    options: list[str]
    confidence: str = ""        # data type only: high | medium | low | user


class Sofia2SuggestedParameter(BaseModel):
    key: str                    # SoFiA-2 name, e.g. "scfind.kernelsXY"
    value: str                  # as written in the .par, e.g. "0, 5, 10", "true"
    reason: str
    sofia_default: str | None   # SoFiA-2 2.7 built-in default; None when it has none
    changed: bool               # value differs from that default


class Sofia2SuggestWarning(BaseModel):
    code: str                   # memory | no_beam | no_channel_width | reliability_caveat | zero_blanks | blank_footprint | channel_offsets
    message: str


class Sofia2SuggestResponse(BaseModel):
    valid: bool
    error: str = ""
    dataset_id: str = ""
    sofia_version: str = ""
    data_type: Sofia2Choice | None = None
    line: Sofia2Choice | None = None
    parameters: list[Sofia2SuggestedParameter] = []
    params: dict[str, str] = {}     # the same, ready for POST /v1/tasks/sourcefind
    sofia_defaults: dict[str, str] = {}  # SoFiA-2 2.7's default of every key a run accepts ("" when none)
    measurements: dict[str, Any] = {}
    warnings: list[Sofia2SuggestWarning] = []


class BhRunRequest(BaseModel):
    """The logs of a run and what turns their code units into physical ones
    (issue #708): a ``blackhole_details`` folder (or one of its files) on the
    backend's machine, and a snapshot of the same run (its header and units
    give h, Omega_0 and Omega_Lambda) or the cosmology typed. With neither,
    masses stay in Msun/h and there is no cosmic time."""
    #: The folder of task files (or one file); empty: the ``blackhole_details``
    #: folder found beside ``snapshot``.
    source: str = ""
    #: A snapshot of the run (a file, its base name or its folder).
    snapshot: str = ""
    omega0: float | None = Field(default=None, gt=0)
    omega_lambda: float | None = Field(default=None, ge=0)
    hubble: float | None = Field(default=None, gt=0)
    #: Whether the logs' time is a scale factor; None: from the snapshot, else
    #: from the logs (no time above 1).
    comoving: bool | None = None
    #: A black hole stopped before the logs end is called absorbed by another
    #: that jumped in mass by what it weighed, within ``mass_tolerance``
    #: (relative) and ``max_separation`` (code length units).
    max_separation: float = Field(default=50.0, gt=0)
    mass_tolerance: float = Field(default=0.2, gt=0, le=1)


class BhListRequest(BhRunRequest):
    sort: Literal["final_mass", "max_mass", "id", "entries", "first_time", "last_time"] = "final_mass"
    descending: bool = True
    offset: int = Field(default=0, ge=0)
    limit: int = Field(default=500, ge=1, le=100000)
    min_entries: int = Field(default=1, ge=1)
    #: Processes that read the logs (tasks only); None: the CPUs available.
    workers: int | None = Field(default=None, ge=1, le=256)


class BhSeriesRequest(BhRunRequest):
    #: Ids are unsigned 64-bit in the logs; others cannot name a black hole (422).
    ids: list[Annotated[int, Field(ge=0, lt=2**64)]] = Field(min_length=1, max_length=64)
    #: Columns of the series: time, redshift, time_gyr, mass, eddington and
    #: the raw columns of the reference code (x ... mnow); see the API page.
    columns: list[str] = ["time", "redshift", "time_gyr", "mass", "mdot", "mdot_edd",
                          "eddington", "eps_tot"]
    #: A longer history is binned to this many points (last mass, mean rate).
    max_points: int = Field(default=20000, ge=10, le=500000)


class BhListResponse(BaseModel):
    valid: bool
    error: str = ""
    #: The logs these answers are from (the folder found beside a snapshot).
    source: str = ""
    #: The logs are not indexed yet: run /v1/tasks/bh_history first.
    needs_index: bool = False
    black_holes: int = 0
    matching: int = 0
    offset: int = 0
    rows: list[dict[str, Any]] = []
    mergers: list[dict[str, Any]] = []
    time_range: list[float] | None = None
    totals: dict[str, Any] = {}
    stale: bool = False
    units: dict[str, Any] = {}


class BhSeriesResponse(BaseModel):
    valid: bool
    error: str = ""
    source: str = ""
    needs_index: bool = False
    series: list[dict[str, Any]] = []
    missing: list[int] = []
    columns: list[str] = []
    stale: bool = False
    units: dict[str, Any] = {}


class BhDiscardResponse(BaseModel):
    valid: bool
    error: str = ""
    #: Whether an index of these logs existed (and is deleted now).
    discarded: bool = False


class RunLogColumn(BaseModel):
    """One column of a run log as the user names it (issue #595)."""
    name: str = Field(min_length=1, max_length=64)
    #: What converts it: ``time`` (scale factor or code time), ``mass`` and ``rate`` (code
    #: units to Msun and Msun/yr), ``msun_yr`` (already), ``count``, ``value`` (as logged).
    kind: Literal["time", "mass", "rate", "msun_yr", "count", "value"] = "value"
    unit: str = Field(default="", max_length=32)


class RunLogRequest(BaseModel):
    """Read the lines of a run's text log after a byte offset (issue #595)."""
    #: The log file on the backend's machine.
    path: str
    #: Bytes read so far (0: from the start). The answer holds the lines after it.
    offset: int = Field(default=0, ge=0)
    #: ``fingerprint`` of the last answer: a file whose first bytes differ is read again.
    fingerprint: str = ""
    #: The columns, named by the user once (empty: the header, the code's documented layout
    #: for the logs it is known for, else col1, col2, ...).
    columns: list[RunLogColumn] = Field(default_factory=list, max_length=256)
    #: The run's parameter file (empty: the one beside the log or one folder up).
    parameter_file: str = ""
    #: What the time column is: ``auto`` (the parameter file's ComovingIntegrationOn, else a
    #: scale factor when no entry is above 1), ``scale_factor``, ``code_time`` or ``none``.
    time_kind: Literal["auto", "scale_factor", "code_time", "none"] = "auto"
    omega0: float | None = Field(default=None, gt=0)
    omega_lambda: float | None = Field(default=None, ge=0)
    hubble: float | None = Field(default=None, gt=0)
    #: Masses in Msun and rates in Msun/yr (true), or as the code writes them.
    physical: bool = True
    #: A longer read is thinned to this many rows (every k-th and the last).
    max_rows: int = Field(default=100000, ge=100, le=2000000)


class RunLogResponse(BaseModel):
    valid: bool
    error: str = ""
    path: str = ""
    #: The lines after the offset asked (all of them after a ``reset``), as lists per column
    #: (null where a value is not finite). Columns: ``columns`` says what each is.
    rows: dict[str, list[float | None]] = Field(default_factory=dict)
    n_rows: int = 0
    columns: list[dict[str, Any]] = Field(default_factory=list)
    #: Where the names are from: given, header, preset or generic; and the log the layout is
    #: documented for (sfr, blackholes), if any.
    layout_source: str = ""
    preset: str = ""
    #: The offset to ask the next lines from, the file's size and modification time.
    next_offset: int = 0
    size: int = 0
    mtime: float = 0.0
    fingerprint: str = ""
    #: The file was shorter than the offset or another one: the rows are those of a new read.
    reset: bool = False
    #: More lines are waiting beyond what this answer holds: ask again.
    more: bool = False
    #: Lines skipped (not numbers, or not as many columns), and the bytes of a line the code
    #: has begun and not ended.
    skipped: int = 0
    waiting_bytes: int = 0
    #: Where the last row starts when it was taken without its newline (the file was still for
    #: 5 s): ask again from there, the row is replaced by the finished line. -1: none.
    tentative_start: int = -1
    #: Rows were thinned to every ``stride``-th.
    stride: int = 1
    time_kind: str = ""
    units: dict[str, Any] = Field(default_factory=dict)
    notes: list[str] = Field(default_factory=list)
    #: Plots to offer for a log the layout is known of: title, x, y (names), logx, logy.
    suggested: list[dict[str, Any]] = Field(default_factory=list)
