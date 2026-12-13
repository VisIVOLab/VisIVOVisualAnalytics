#pragma once
// LayerSourceChoice.h
// What the image window's single-image tools say about the layer they act on (issue
// #892): Smooth / Regrid reads one layer and names its result after what was done to it,
// and the Publication Figure draws one layer, or the blend. Plain string logic, no widgets
// and no VTK, so it is unit-tested (tests/test_layer_source_choice.cpp).

#include "ImageLayerContext.h"

#include <QList>
#include <QString>
#include <QStringList>

#include <cmath>

namespace visivo::layersource {

// ── Smooth / Regrid ─────────────────────────────────────────────────────────────────────

/// One image the Smooth / Regrid dialog can work on.
struct FilterInput
{
    QString label;           ///< what the user knows it by: the layer's name
    QString path;            ///< the FITS file, on the backend's filesystem
    double pixelArcsec{ 0. };   ///< 0 = unknown
    int width{ 0 };             ///< 0 = unknown
    int height{ 0 };
};

/// What was done, as the new layer's name carries it: "smoothed 36″", "regrid ÷2", or both
/// joined by " · ". @p smoothText is the kernel as the user reads it ("36″" or "3.00 px");
/// empty when nothing was smoothed.
inline QString filterDescription(const QString &smoothText, int regridFactor)
{
    QStringList parts;
    if (!smoothText.isEmpty())
        parts << QStringLiteral("smoothed %1").arg(smoothText);
    if (regridFactor > 1)
        parts << QStringLiteral("regrid ÷%1").arg(regridFactor);
    return parts.join(QStringLiteral(" · "));
}

/// "Hi-GAL 500 µm · smoothed 36″": the input's name and what was done to it. A file name's
/// extension is dropped so a base image named by its file reads as a name.
inline QString derivedLayerName(const QString &inputLabel, const QString &description)
{
    QString base = inputLabel.trimmed();
    for (const char *ext : { ".fits", ".fit", ".fts" }) {
        if (base.endsWith(QLatin1String(ext), Qt::CaseInsensitive)) {
            base.chop(static_cast<qsizetype>(qstrlen(ext)));
            break;
        }
    }
    if (description.isEmpty())
        return base;
    return base.isEmpty() ? description : QStringLiteral("%1 · %2").arg(base, description);
}

/// The size and pixel scale of an image from its header cards (NAXIS1/2 and CDELT1/2, or
/// the CD matrix). Fields that cannot be read stay 0.
inline FilterInput geometryFromCards(const QStringList &cards)
{
    FilterInput g;
    const auto number = [&cards](const char *key) {
        bool ok = false;
        const double v = layerctx::headerKeyword(cards, QLatin1String(key)).toDouble(&ok);
        return ok && std::isfinite(v) ? v : 0.0;
    };
    g.width = static_cast<int>(number("NAXIS1"));
    g.height = static_cast<int>(number("NAXIS2"));
    double scaleDeg = 0.0;
    const double dx = std::abs(number("CDELT1")), dy = std::abs(number("CDELT2"));
    if (dx > 0.0 && dy > 0.0) {
        scaleDeg = 0.5 * (dx + dy);
    } else {
        // A CD matrix: the pixel scale is the geometric mean of its axes' lengths.
        const double a = number("CD1_1"), b = number("CD1_2"), c = number("CD2_1"),
                     d = number("CD2_2");
        const double det = std::abs(a * d - b * c);
        if (det > 0.0)
            scaleDeg = std::sqrt(det);
    }
    g.pixelArcsec = scaleDeg * 3600.0;
    return g;
}

// ── Publication Figure ──────────────────────────────────────────────────────────────────

/// One thing the figure can draw: a layer (its @p row) or the blend (row -1).
struct FigureSourceEntry
{
    int row{ -1 };
    QString label;
    /// What a figure row remembers it by: the layer's file, or "blend". A name can be
    /// shared, changed or reused; the file is what the figure was made of.
    QString id;
    bool blend() const { return row < 0; }
};

/// The id of the blend in a figure row.
inline QString blendFigureId() { return QStringLiteral("blend"); }

/// The choices of the figure: every layer that has a file (a derived layer with none
/// cannot be drawn by the backend), then the blend when it is on. @p names, @p ids (the
/// layer's file) and @p drawable are per layer row; @p blendLayers is how many layers
/// the blend holds (0 = off).
inline QList<FigureSourceEntry> figureSources(const QStringList &names, const QStringList &ids,
                                              const QList<bool> &drawable, int blendLayers)
{
    QList<FigureSourceEntry> out;
    for (qsizetype row = 0; row < names.size(); ++row)
        if (row < drawable.size() && drawable.at(row))
            out.append({ static_cast<int>(row), names.at(row),
                         row < ids.size() ? ids.at(row) : QString() });
    if (blendLayers > 0)
        out.append({ -1, QStringLiteral("Blend of %1 layers").arg(blendLayers), blendFigureId() });
    return out;
}

/// The entry a figure row was made of, or -1 when it is no longer on offer (the layer was
/// removed, the blend is off). Matched by id, never by name.
inline int findFigureSource(const QList<FigureSourceEntry> &entries, const QString &id)
{
    if (id.isEmpty())
        return -1;
    for (qsizetype i = 0; i < entries.size(); ++i)
        if (entries.at(i).id == id)
            return static_cast<int>(i);
    return -1;
}

/// Which entry the chooser starts on: the blend when it is on (what the figure drew before
/// there was a choice, and what the user switched Blend on to get), else the selected layer,
/// else the first entry.
inline int defaultFigureSource(const QList<FigureSourceEntry> &entries, int selectedRow,
                               bool blendOn)
{
    if (blendOn)
        for (qsizetype i = 0; i < entries.size(); ++i)
            if (entries.at(i).blend())
                return static_cast<int>(i);
    for (qsizetype i = 0; i < entries.size(); ++i)
        if (entries.at(i).row == selectedRow)
            return static_cast<int>(i);
    return 0;
}

}   // namespace visivo::layersource
