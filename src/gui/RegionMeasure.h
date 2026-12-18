#ifndef RegionMeasure_h
#define RegionMeasure_h

// Region measurements of a continuum image (issue #503), as plain functions of
// plain numbers so that they test without a window: the rows of the
// statistics (sum and the unweighted RMS beside the standard deviation, the
// peak and where it is), the point and line regions a click or a drag gives,
// the rows of the image noise, and the CSV of a line profile.

#include "RegionModel.h"
#include "ToolResultRecord.h"
#include "app/BackendClient.h"

#include <QList>
#include <QLocale>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace visivo::measure {

using Rows = QList<QPair<QString, QString>>;

/// The two spreads of a region, named so that they cannot be taken for each
/// other: RMS is sqrt(<x^2>) about zero (CASA imstat's rms), the standard
/// deviation is about the mean. They differ by the mean.
inline QString rmsLabel() { return QStringLiteral("RMS (√⟨x²⟩)"); }
inline QString stdLabel() { return QStringLiteral("Std dev"); }
inline QString madLabel() { return QStringLiteral("σ (MAD)"); }

inline QString num(double v, int digits = 8)
{
    return QString::number(v, 'g', digits);
}

/// A value with its unit ("0.196 Jy/beam"); the unit may be empty.
inline QString withUnit(double v, const QString &unit, int digits = 8)
{
    const QString u = unit.trimmed();
    return u.isEmpty() ? num(v, digits) : QStringLiteral("%1 %2").arg(num(v, digits), u);
}

/// A number written to four significant figures, with its unit when it has one:
/// "12.35 Jy" from "12.3456789 Jy". Text that does not start with a number is
/// returned as it is.
inline QString shortValue(const QString &text)
{
    const QString t = text.trimmed();
    const qsizetype space = t.indexOf(QLatin1Char(' '));
    bool ok = false;
    const double v = (space < 0 ? t : t.left(space)).toDouble(&ok);
    if (!ok || !std::isfinite(v))
        return t;
    const QString shown = QString::number(v, 'g', 4);
    return space < 0 ? shown : shown + t.mid(space);
}

/// The one line a region's row in Session Data carries about what was measured on
/// it (#861): sum and mean of an area (the value of a point), the samples of a profile along a line.
/// Empty when nothing was measured. @p params are those of the measurement's
/// product ("Sum", "Mean", "Samples").
inline QString regionSummary(const QVariantMap &params)
{
    // One valid pixel (a point region): sum, mean and median are the same number, so say it once.
    if (params.contains(QStringLiteral("Sum"))
        && params.value(QStringLiteral("Valid pixels")).toString().section(QLatin1String(" / "), 0, 0)
                == QLatin1String("1"))
        return QStringLiteral("value %1")
                .arg(shortValue(params.value(QStringLiteral("Sum")).toString()));
    if (params.contains(QStringLiteral("Sum")) && params.contains(QStringLiteral("Mean")))
        return QStringLiteral("Σ %1  μ %2")
                .arg(shortValue(params.value(QStringLiteral("Sum")).toString()),
                     shortValue(params.value(QStringLiteral("Mean")).toString()));
    if (params.contains(QStringLiteral("Samples")))
        return QStringLiteral("profile, %1 samples")
                .arg(params.value(QStringLiteral("Samples")).toString());
    return {};
}

/// True for the record of Analyse on a region with pixels (an area or a point), whose numbers
/// are shown as a tab of the result row (#883). A profile along a path is kept under the same
/// product kind with a record of its own ("Profile Along Path").
inline bool isRegionAnalysisRecord(const QVariantMap &record)
{
    return visivo::recordTitle(record) == QLatin1String("Region Analysis");
}

/// What the statistics rows need of a region's numbers.
struct Numbers
{
    long long validCount{ 0 };
    long long totalCount{ 0 };
    long long blankedCount{ 0 };
    double minValue{ 0. }, maxValue{ 0. }, sum{ 0. }, mean{ 0. }, median{ 0. };
    double stddev{ 0. }, rmsUnweighted{ 0. }, madSigma{ 0. };
    /// False for numbers from a backend that predates the unweighted RMS: the
    /// row is left out rather than shown as 0.
    bool hasRmsUnweighted{ true };
    bool hasPeak{ false };
    double peakX{ 0. }, peakY{ 0. };   ///< 0-based source pixels
};

/// The unweighted RMS from a sum of squares: sqrt(sum(x^2) / n).
inline double rmsFromSumSq(double sumSq, long long n)
{
    return n > 0 ? std::sqrt(std::max(0.0, sumSq) / static_cast<double>(n)) : 0.0;
}

/// "Statistics" section rows. @p unit is the image's BUNIT (shown after the
/// sum and the peak, never after the counts).
inline Rows statisticsRows(const Numbers &n, const QString &unit)
{
    const QLocale en(QLocale::English);
    Rows rows;
    rows.append({ QStringLiteral("Valid pixels"),
                  QStringLiteral("%1 / %2").arg(en.toString(n.validCount), en.toString(n.totalCount)) });
    rows.append({ QStringLiteral("Blanked / NaN"), en.toString(n.blankedCount) });
    rows.append({ QStringLiteral("Min"), num(n.minValue) });
    rows.append({ QStringLiteral("Max"), num(n.maxValue) });
    rows.append({ QStringLiteral("Sum"), withUnit(n.sum, unit) });
    rows.append({ QStringLiteral("Mean"), num(n.mean) });
    rows.append({ QStringLiteral("Median"), num(n.median) });
    rows.append({ stdLabel(), num(n.stddev) });
    if (n.hasRmsUnweighted)
        rows.append({ rmsLabel(), num(n.rmsUnweighted) });
    rows.append({ madLabel(), num(n.madSigma) });
    return rows;
}

/// The peak of a region and its position: pixel (0-based, as the readout) and,
/// when @p world is not empty, the sky position. For an unresolved source the
/// peak is its flux density in the image's unit (Jy/beam).
inline Rows peakRows(const Numbers &n, const QString &unit, const QString &world)
{
    Rows rows;
    rows.append({ QStringLiteral("Peak"), withUnit(n.maxValue, unit) });
    if (n.hasPeak) {
        QString where = QStringLiteral("pixel (%1, %2)")
                                .arg(std::llround(n.peakX)).arg(std::llround(n.peakY));
        if (!world.isEmpty())
            where += QStringLiteral("  ·  ") + world;
        rows.append({ QStringLiteral("Peak position"), where });
    }
    return rows;
}

/// The sky position of file pixel (@p x, @p y) as the probe readout writes it, in the frame and
/// format the window has chosen; empty without celestial axes. For any window with those
/// accessors (the image and the cube window), so the two say a position in the same words.
template <class Window>
QString worldLabelAt(const Window &w, double x, double y)
{
    if (!w.remoteHasCelestialAxes())
        return {};
    double nativeX = 0.0, nativeY = 0.0, frameX = 0.0, frameY = 0.0;
    if (!w.remoteNativeSkyAt(x, y, nativeX, nativeY)
        || !w.convertRemoteCelestialCoordinates(nativeX, nativeY, frameX, frameY))
        return {};
    return QStringLiteral("%1=%2  %3=%4").arg(w.selectedFrameAxisTitle(0),
                                              w.formatRemoteOverlayCoordinate(0, frameX),
                                              w.selectedFrameAxisTitle(1),
                                              w.formatRemoteOverlayCoordinate(1, frameY));
}

/// The "Flux" section of a region measured on the cube, from the flux figures the cube already
/// works out for the product's Parameters (insertRegionFluxParams): the same names the image
/// window's Flux section uses, in its order, so the two tabs read alike. Empty when the
/// measurement made none (a map with no flux, e.g. a peak map).
inline Rows fluxRowsFromParams(const QVariantMap &params)
{
    // "Flux" alone is the refusal: why a map in this unit has no flux.
    static const QList<QPair<QString, QString>> kKeys = {
        { QStringLiteral("Beam area"), QStringLiteral("Beam area (pixels)") },
        { QStringLiteral("Mean T"), QStringLiteral("Mean T") },
        { QStringLiteral("Mean W"), QStringLiteral("Mean W") },
        { QStringLiteral("Integrated flux"), QStringLiteral("Integrated flux") },
        { QStringLiteral("Σ T ΔΩ"), QStringLiteral("Σ T ΔΩ") },
        { QStringLiteral("Σ W ΔΩ"), QStringLiteral("Σ W ΔΩ") },
        { QStringLiteral("Flux"), QStringLiteral("Integrated flux") },
        { QStringLiteral("Flux error from"), QStringLiteral("Flux error from") },
        { QStringLiteral("Flux note"), QStringLiteral("Flux note") },
        { QStringLiteral("Flux warning"), QStringLiteral("Flux warning") },
        { QStringLiteral("HI mass"), QStringLiteral("HI mass") },
    };
    Rows rows;
    for (const auto &[key, shown] : kKeys)
        if (params.contains(key))
            rows.append({ shown, params.value(key).toString() });
    return rows;
}

/// The sections of the "<region> stats" tab of a region measured on the cube: the rows the
/// image window's Region Analysis window has (Statistics, Peak, Flux), so the two read alike.
/// @p valid false (no valid pixel) gives the one-line answer the image window gives.
/// @p peakWorld: the sky position of the peak pixel (worldLabelAt), or empty.
/// @p reduced: the numbers are of a reduced map, Σ and the counts scaled to the file's pixels.
inline QList<QPair<QString, Rows>> regionStatsSections(bool valid, const Numbers &n,
                                                       const QString &unit,
                                                       const QVariantMap &fluxParams, bool reduced,
                                                       const QString &peakWorld = QString())
{
    QList<QPair<QString, Rows>> sections;
    if (!valid) {
        sections.append({ QStringLiteral("Statistics"),
                          { { QStringLiteral("Result"),
                              QStringLiteral("No valid pixels in the region on this map.") },
                            { QStringLiteral("Note"),
                              QStringLiteral("Blanked / NaN pixels are ignored.") } } });
        return sections;
    }
    sections.append({ QStringLiteral("Statistics"), statisticsRows(n, unit) });
    sections.append({ QStringLiteral("Peak"), peakRows(n, unit, peakWorld) });
    const Rows flux = fluxRowsFromParams(fluxParams);
    if (!flux.isEmpty())
        sections.append({ QStringLiteral("Flux"), flux });
    Rows notes;
    if (reduced)
        notes.append({ QStringLiteral("Note"),
                       QStringLiteral("From the displayed pixels, not at full resolution: the sum and "
                                      "the counts are scaled to the file's pixels (an estimate).") });
    notes.append({ QString(), QStringLiteral("Computed on valid pixels only.") });
    sections.append({ QStringLiteral("Note"), notes });
    return sections;
}

/// The rows of a point region: the value at its pixel and where that is.
inline Rows pointRows(double value, double pixelX, double pixelY, const QString &world,
                      const QString &unit, bool blank)
{
    Rows rows;
    rows.append({ QStringLiteral("Value"),
                  blank ? QStringLiteral("blank (NaN)") : withUnit(value, unit) });
    QString where = QStringLiteral("pixel (%1, %2)").arg(std::llround(pixelX)).arg(std::llround(pixelY));
    if (!world.isEmpty())
        where += QStringLiteral("  ·  ") + world;
    rows.append({ QStringLiteral("Position"), where });
    return rows;
}

// ── Point and line regions of the list ───────────────────────────────────────

/// A point region at source pixel (x, y).
inline regions::Region pointRegion(double x, double y)
{
    regions::Region r;
    r.shape = regions::Shape::Point;
    r.center = { x, y };
    return r;
}

/// A line region from (x0, y0) to (x1, y1), in source pixels; nullopt when the
/// two ends are the same place (a drag that did not go anywhere).
inline std::optional<regions::Region> lineRegion(double x0, double y0, double x1, double y1)
{
    if (std::hypot(x1 - x0, y1 - y0) < 0.5)
        return std::nullopt;
    regions::Region r;
    r.shape = regions::Shape::Line;
    r.points = { { x0, y0 }, { x1, y1 } };
    return r;
}

// ── Line profile ─────────────────────────────────────────────────────────────

/// The summary rows under the profile plot.
inline Rows profileRows(const BackendRegionProfileResult &p)
{
    Rows rows;
    double lo = std::numeric_limits<double>::infinity(), hi = -lo;
    for (double v : p.values)
        if (std::isfinite(v)) {
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
    const QString unit = p.bunit.trimmed();
    const QString length = p.offsetUnit == QLatin1String("arcsec") && !p.offsets.isEmpty()
            ? QStringLiteral("%1\"").arg(p.offsets.last(), 0, 'f', 2)
            : QStringLiteral("%1 px").arg(p.lengthPix, 0, 'f', 2);
    rows.append({ QStringLiteral("Length"), length });
    rows.append({ QStringLiteral("Samples"),
                  QStringLiteral("%1 valid of %2 (every pixel along the line, width %3 px)")
                          .arg(p.validSamples).arg(p.values.size()).arg(p.widthPix) });
    if (std::isfinite(lo)) {
        rows.append({ QStringLiteral("Min"), withUnit(lo, unit) });
        rows.append({ QStringLiteral("Max"), withUnit(hi, unit) });
    }
    return rows;
}

/// Is @p r a path a profile can be taken along: a line of two or more vertices.
inline bool isProfilePath(const regions::Region &r)
{
    return r.shape == regions::Shape::Line && r.points.size() >= 2;
}

/// The path's length in source pixels (the sum of its segments).
inline double pathLengthPix(const regions::Region &r)
{
    double total = 0.0;
    for (std::size_t i = 1; i < r.points.size(); ++i)
        total += std::hypot(r.points[i][0] - r.points[i - 1][0], r.points[i][1] - r.points[i - 1][1]);
    return total;
}

/// "Polyline 1: 4 vertices, 120.4 px": what the profile tool says it will cut along.
inline QString pathSummary(const regions::Region &r)
{
    return QStringLiteral("%1: %2 vertices, %3 px")
            .arg(r.name.isEmpty() ? QStringLiteral("Path") : r.name)
            .arg(r.points.size())
            .arg(pathLengthPix(r), 0, 'f', 1);
}

/// What one pixel is on the sky, in arcsec, from a profile's offsets (they run
/// over the path's length in pixels); 0 when the offsets are in pixels.
inline double pixelScaleArcsec(const BackendRegionProfileResult &p)
{
    if (p.offsetUnit != QLatin1String("arcsec") || p.offsets.isEmpty() || !(p.lengthPix > 0.0))
        return 0.0;
    const double scale = p.offsets.last() / p.lengthPix;
    return std::isfinite(scale) && scale > 0.0 ? scale : 0.0;
}

// ── Image noise ──────────────────────────────────────────────────────────────

/// The rows of the noise result: RMS and sigma(MAD) in the image's unit, the
/// per-pixel and per-beam conversion for a Jy/beam image, and where the number
/// comes from (the background regions with each one's own value, or the
/// sigma-clipped plane).
inline Rows noiseRows(const BackendImageNoiseResult &r)
{
    const QLocale en(QLocale::English);
    const QString unit = r.bunit.trimmed();
    Rows rows;
    rows.append({ rmsLabel(), withUnit(r.rms, unit) });
    rows.append({ madLabel(), withUnit(r.madSigma, unit) });
    if (r.beamAreaPix > 0.0) {
        rows.append({ QStringLiteral("Beam area"), QStringLiteral("%1 pixels").arg(r.beamAreaPix, 0, 'f', 2) });
        // Jy/beam divided by the pixels a beam covers: the same noise as a
        // flux density per pixel.
        rows.append({ QStringLiteral("RMS per pixel"), QStringLiteral("%1 Jy/pixel").arg(num(r.rmsPerPixel, 6)) });
        rows.append({ QStringLiteral("σ (MAD) per pixel"),
                      QStringLiteral("%1 Jy/pixel").arg(num(r.madSigmaPerPixel, 6)) });
    }
    if (r.mode == QLatin1String("regions")) {
        rows.append({ QStringLiteral("From"),
                      QStringLiteral("the average of %1 background region%2 (%3 pixels)")
                              .arg(r.regions.size()).arg(r.regions.size() == 1 ? "" : "s")
                              .arg(en.toString(r.validCount)) });
        if (std::isfinite(r.rmsScatter))
            rows.append({ QStringLiteral("Scatter between regions"), withUnit(r.rmsScatter, unit, 4) });
        for (const auto &p : r.regions) {
            rows.append({ p.name.isEmpty() ? QStringLiteral("Region") : p.name,
                          p.measured ? QStringLiteral("RMS %1  ·  σ (MAD) %2  ·  %3 px")
                                               .arg(num(p.rms, 6), num(p.madSigma, 6), en.toString(p.validCount))
                                     : QStringLiteral("fewer than two valid pixels: not used") });
        }
    } else {
        QString from = QStringLiteral("the whole image, %1σ-clipped: %2 of %3 pixels kept")
                               .arg(r.clipSigma, 0, 'g', 3)
                               .arg(en.toString(r.usedCount), en.toString(r.validCount));
        if (!r.exact)
            from += QStringLiteral("; the clip window from a random sample of %1 pixels")
                            .arg(en.toString(r.sampleCount));
        rows.append({ QStringLiteral("From"), from });
    }
    return rows;
}

}   // namespace visivo::measure

#endif // RegionMeasure_h
