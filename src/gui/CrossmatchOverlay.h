#ifndef CrossmatchOverlay_h
#define CrossmatchOverlay_h

// CrossmatchOverlay.h
// A cross-match answer (SIMBAD, 2MASS, NVSS, FIRST) as the parse result the catalogue
// overlay is built from, so it gets the same table, export and picking as a loaded file:
// the catalogue's own columns become the overlay's extra fields (#950). Kept out of the
// window so it is unit-tested (tests/test_catalogue_columns.cpp).

#include "BackendClient.h"
#include "CatalogueOverlayUtils.h"

namespace visivo::overlays {

inline CatalogueOverlayParseResult crossmatchOverlay(const BackendCrossmatchResult &r,
                                                     const QString &catalogue)
{
    CatalogueOverlayParseResult out;
    out.valid = true;
    out.frameLabel = QStringLiteral("ICRS");
    out.sourceLabel = QStringLiteral("Cross-match (%1)").arg(catalogue);
    out.extraFields = r.extraFields;
    out.entries.reserve(static_cast<std::size_t>(r.sources.size()));
    for (const BackendCrossmatchSource &s : r.sources) {
        CatalogueOverlayEntry e;
        e.frame = CatalogueOverlayEntry::Frame::Sky;
        e.shape = CatalogueOverlayEntry::Shape::Marker;
        e.raDeg = s.raDeg;
        e.decDeg = s.decDeg;
        e.label = s.name;
        e.extra = s.extra;
        out.entries.push_back(std::move(e));
    }
    return out;
}

}   // namespace visivo::overlays

#endif   // CrossmatchOverlay_h
