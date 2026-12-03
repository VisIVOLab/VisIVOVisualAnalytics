"""DataLink {links} for the node's SODA: what a client may cut from a dataset.

A DataLink response is a VOTable with one row per link and, for each link
to a service, a *service descriptor* (a ``RESOURCE`` of type ``meta``,
``utype="adhoc:service"``) listing the service's input parameters. Only the
node can write a useful descriptor for its SODA, because only the node can
read the file: the BAND interval, the observation time and the polarization
states (POL ``VALUES``) are taken from the dataset's own header, so a client
such as pyvo or TOPCAT offers the user the values the dataset actually has.

The module is transport-free: the router resolves IDs to paths and passes
the URLs; this module reads headers (``soda_cutout.describe``) and writes XML.

It also reads the other end of the same protocol: :func:`read_links` turns a
DataLink document some *archive* served (ALMA's, see ``app/alma_archive.py``)
into the :class:`Link` rows and service descriptors this module writes for the
node's own SODA, so one vocabulary covers both directions.
"""
from __future__ import annotations

from dataclasses import dataclass
from xml.sax.saxutils import escape, quoteattr

from .soda_cutout import CutoutAxes

DATALINK_STANDARD = "ivo://ivoa.net/std/DataLink#links-1.1"
SODA_SYNC = "ivo://ivoa.net/std/SODA#sync-1.0"
SODA_ASYNC = "ivo://ivoa.net/std/SODA#async-1.0"

# DataLink 1.1 required columns, in the standard's order.
_FIELDS = (
    ('name="ID" ID="primaryID" datatype="char" arraysize="*" ucd="meta.id;meta.main"'),
    ('name="access_url" datatype="char" arraysize="*" ucd="meta.ref.url"'),
    ('name="service_def" datatype="char" arraysize="*" ucd="meta.ref"'),
    ('name="error_message" datatype="char" arraysize="*" ucd="meta.code.error"'),
    ('name="description" datatype="char" arraysize="*" ucd="meta.note"'),
    ('name="semantics" datatype="char" arraysize="*" ucd="meta.code"'),
    ('name="content_type" datatype="char" arraysize="*" ucd="meta.code.mime"'),
    ('name="content_length" datatype="long" unit="byte" ucd="phys.size;meta.file"'),
)


@dataclass
class Link:
    """One row of the links table."""

    id: str
    semantics: str = ""
    access_url: str = ""
    service_def: str = ""
    error_message: str = ""
    description: str = ""
    content_type: str = ""
    content_length: int | None = None


def _td(value: object) -> str:
    return "<TD/>" if value in (None, "") else f"<TD>{escape(str(value))}</TD>"


def _row(link: Link) -> str:
    cells = (link.id, link.access_url, link.service_def, link.error_message, link.description,
             link.semantics, link.content_type, link.content_length)
    return "<TR>" + "".join(_td(c) for c in cells) + "</TR>"


def _interval(name: str, unit: str, ucd: str, bounds: tuple[float, float] | None, text: str) -> str:
    values = (f'<VALUES><MIN value="{bounds[0]!r}"/><MAX value="{bounds[1]!r}"/></VALUES>'
              if bounds is not None else "")
    return (f'<PARAM name="{name}" datatype="double" arraysize="2" xtype="interval" unit="{unit}" '
            f'ucd="{ucd}" value="">'
            f'<DESCRIPTION>{escape(text)}</DESCRIPTION>{values}</PARAM>')


def input_params(axes: CutoutAxes) -> str:
    """The ``inputParams`` GROUP of a SODA cutout descriptor for one dataset.

    A parameter the dataset cannot use is left out (POS on data without
    celestial axes, BAND without a spectral axis), so a client does not offer
    it; POL is always there, with the states present (``I`` for data without
    a STOKES axis).
    """
    params = ['<PARAM name="ID" datatype="char" arraysize="*" ucd="meta.ref.url;meta.curation" '
              'ref="primaryID" value=""/>']
    if axes.celestial:
        params += [
            '<PARAM name="POS" datatype="char" arraysize="*" ucd="pos.outline;obs" value="">'
            '<DESCRIPTION>CIRCLE, RANGE or POLYGON, ICRS degrees</DESCRIPTION></PARAM>',
            '<PARAM name="CIRCLE" datatype="double" arraysize="3" xtype="circle" unit="deg" '
            'ucd="pos.outline;obs" value=""><DESCRIPTION>ICRS centre and radius</DESCRIPTION></PARAM>',
            '<PARAM name="POLYGON" datatype="double" arraysize="*" xtype="polygon" unit="deg" '
            'ucd="pos.outline;obs" value=""><DESCRIPTION>ICRS vertices (cut to their bounding box)'
            '</DESCRIPTION></PARAM>',
        ]
    if axes.band_m is not None:
        params.append(_interval("BAND", "m", "em.wl;stat.interval", axes.band_m,
                                "Wavelength interval (vacuum), metres"))
    params.append(_interval("TIME", "d", "time.interval;obs.exposure", axes.time_mjd,
                            "MJD interval, checked against the observation time"))
    options = "".join(f'<OPTION value="{escape(state)}"/>' for state in axes.pol)
    params.append('<PARAM name="POL" datatype="char" arraysize="*" ucd="meta.code;phys.polarization" '
                  f'value=""><DESCRIPTION>Polarization states to extract</DESCRIPTION>'
                  f'<VALUES>{options}</VALUES></PARAM>')
    return '<GROUP name="inputParams">' + "".join(params) + "</GROUP>"


def service_descriptor(resource_id: str, standard_id: str, access_url: str, axes: CutoutAxes,
                       description: str) -> str:
    """One descriptor; ``description`` must differ between the descriptors of a
    document, so a client can tell them apart (STILTS datalinklint warns otherwise)."""
    return (f'<RESOURCE type="meta" utype="adhoc:service" ID={quoteattr(resource_id)} '
            f'name={quoteattr(resource_id)}><DESCRIPTION>{escape(description)}</DESCRIPTION>'
            f'<PARAM name="standardID" datatype="char" arraysize="*" value={quoteattr(standard_id)}/>'
            f'<PARAM name="accessURL" datatype="char" arraysize="*" value={quoteattr(access_url)}/>'
            f'{input_params(axes)}</RESOURCE>')


def error_votable(message: str) -> str:
    """A request-level DataLink error (DALI): QUERY_STATUS ERROR, with the
    (empty) links table a DataLink client still expects to find."""
    return _document([], [], status=f'<INFO name="QUERY_STATUS" value="ERROR">{escape(message)}</INFO>')


def links_votable(links: list[Link], descriptors: list[str]) -> str:
    """The DataLink response document: the links table, then the descriptors."""
    return _document(links, descriptors)


def _document(links: list[Link], descriptors: list[str], *, status: str = "") -> str:
    fields = "".join(f"<FIELD {f}/>" for f in _FIELDS)
    rows = "".join(_row(link) for link in links)
    return ('<?xml version="1.0" encoding="UTF-8"?>\n'
            '<VOTABLE version="1.3" xmlns="http://www.ivoa.net/xml/VOTable/v1.3">'
            f'<RESOURCE type="results">{status}<INFO name="standardID" value="{DATALINK_STANDARD}"/>'
            f'<TABLE>{fields}<DATA><TABLEDATA>{rows}</TABLEDATA></DATA></TABLE></RESOURCE>'
            + "".join(descriptors) + "</VOTABLE>")


# ── Reading a DataLink document an archive served ───────────────────────────


@dataclass
class ServiceDef:
    """A service descriptor of a DataLink document: where, and what standard."""

    resource_id: str
    standard_id: str = ""
    access_url: str = ""

    def is_soda_sync(self) -> bool:
        return self.standard_id.rstrip("/") == SODA_SYNC

    def is_datalink(self) -> bool:
        return self.standard_id.startswith("ivo://ivoa.net/std/DataLink#links")


def _length(value: object) -> int | None:
    """A ``content_length`` as bytes; ``None`` when the archive does not know
    (an absent value, or the 0 a service writes for "not measured")."""
    try:
        size = int(float(value))  # type: ignore[arg-type]
    except (TypeError, ValueError, OverflowError):
        return None
    return size if size > 0 else None


def read_links(payload: bytes) -> tuple[list[Link], dict[str, ServiceDef]]:
    """The links table and the service descriptors of a DataLink document.

    Raises ``ValueError`` (the service's own message when it reported an error
    inside the VOTable, or that the document is unreadable). The table goes
    through :func:`app.cone_search.parse_votable`, which refuses a DTD and a
    ``STREAM`` that points elsewhere before anything is parsed; the descriptors
    are read from the same bytes only after that has passed.
    """
    import xml.etree.ElementTree as ET  # noqa: PLC0415, N817

    from .cone_search import parse_votable  # noqa: PLC0415

    columns, rows = parse_votable(payload)
    index = {name.lower(): i for i, name in enumerate(columns)}

    def cell(row: list, name: str) -> str:
        i = index.get(name)
        value = row[i] if i is not None and i < len(row) else None
        return "" if value is None else str(value).strip()

    links = []
    for row in rows:
        size_index = index.get("content_length")
        raw_size = row[size_index] if size_index is not None and size_index < len(row) else None
        links.append(Link(
            id=cell(row, "id"), semantics=cell(row, "semantics"),
            access_url=cell(row, "access_url"), service_def=cell(row, "service_def"),
            error_message=cell(row, "error_message"), description=cell(row, "description"),
            content_type=cell(row, "content_type"), content_length=_length(raw_size)))

    services: dict[str, ServiceDef] = {}
    try:
        root = ET.fromstring(payload)
    except ET.ParseError:   # astropy read it; the descriptors are simply absent
        return links, services
    for element in root.iter():
        if str(element.tag).rsplit("}", 1)[-1] != "RESOURCE" or element.get("type") != "meta":
            continue
        resource_id = element.get("ID") or element.get("name") or ""
        if not resource_id:
            continue
        found = ServiceDef(resource_id)
        for param in element:
            if str(param.tag).rsplit("}", 1)[-1] != "PARAM":
                continue
            if param.get("name") == "standardID":
                found.standard_id = param.get("value") or ""
            elif param.get("name") == "accessURL":
                found.access_url = param.get("value") or ""
        services[resource_id] = found
    return links, services
