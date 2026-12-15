#ifndef ImageFitRequest_h
#define ImageFitRequest_h

// ImageFitRequest.h
// The 2-D Gaussian component fit of an image region (POST
// /v1/photometry/image_fit/{dataset_id}, issue #493): its request, its answer,
// and the rules around them that need no widgets: the components a refit
// starts from, the table written to CSV with its provenance, and the
// components named by point regions.
//
// Header-only and free of widgets so the unit tests can exercise it directly.
// tests/test_image_fit_request.cpp reads the backend's request model and
// checks the keys written here against it.

#include "PhysicalUnits.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

#include <array>
#include <cmath>
#include <limits>

namespace visivo::imagefit {

constexpr int kMaxComponents = 8;
inline double nan() { return std::numeric_limits<double>::quiet_NaN(); }

/// A starting guess. Any value left NaN is chosen by the backend (the peak
/// from the pixel under x, y; the sizes from the beam).
struct Guess
{
    double x{ nan() }, y{ nan() };   ///< pixels of the viewer's grid
    double peak{ nan() };
    double majorArcsec{ nan() }, minorArcsec{ nan() };
    double paDeg{ nan() };           ///< East of North
    /// Held at its starting value: x, y, peak, major, minor, pa.
    std::array<bool, 6> fixed{ false, false, false, false, false, false };
};

struct Background
{
    QString kind{ QStringLiteral("none") };   ///< none | constant | plane
    double c0{ nan() }, cx{ nan() }, cy{ nan() };
    bool fixed{ false };
};

struct Request
{
    int channel{ 0 };
    bool useChannel{ false };
    QJsonObject region;                ///< canonical image-frame region; empty = whole image
    QList<Guess> guesses;              ///< empty = find `autoComponents` peaks
    int autoComponents{ 1 };
    Background background;
    QString errorMethod{ QStringLiteral("empirical") };
    int originX{ 0 }, originY{ 0 };    ///< viewer pixel of the file's pixel (0, 0)
};

inline const std::array<const char *, 6> &fixKeys()
{
    static const std::array<const char *, 6> keys{ "fix_x", "fix_y", "fix_peak", "fix_major",
                                                    "fix_minor", "fix_pa" };
    return keys;
}

inline QJsonObject guessToJson(const Guess &g)
{
    QJsonObject o;
    const auto put = [&o](const char *key, double v) {
        if (std::isfinite(v))
            o.insert(QLatin1String(key), v);
    };
    put("x", g.x);
    put("y", g.y);
    put("peak", g.peak);
    put("major_fwhm_arcsec", g.majorArcsec);
    put("minor_fwhm_arcsec", g.minorArcsec);
    put("pa_deg", g.paDeg);
    for (std::size_t i = 0; i < g.fixed.size(); ++i)
        if (g.fixed[i])
            o.insert(QLatin1String(fixKeys()[i]), true);
    return o;
}

inline QJsonValue backgroundToJson(const Background &b)
{
    if (b.kind == QLatin1String("none"))
        return b.kind;
    QJsonObject o{ { QStringLiteral("kind"), b.kind } };
    if (std::isfinite(b.c0))
        o.insert(QStringLiteral("c0"), b.c0);
    if (b.kind == QLatin1String("plane")) {
        if (std::isfinite(b.cx))
            o.insert(QStringLiteral("cx"), b.cx);
        if (std::isfinite(b.cy))
            o.insert(QStringLiteral("cy"), b.cy);
    }
    if (b.fixed)
        o.insert(QStringLiteral("fixed"), true);
    return o;
}

/// The request body under the route's own field names.
inline QJsonObject requestBody(const Request &r)
{
    QJsonObject body;
    if (r.useChannel)
        body.insert(QStringLiteral("channel"), r.channel);
    if (!r.region.isEmpty())
        body.insert(QStringLiteral("region"), r.region);
    if (r.guesses.isEmpty()) {
        body.insert(QStringLiteral("auto_components"), r.autoComponents);
    } else {
        QJsonArray comps;
        for (const Guess &g : r.guesses)
            comps.append(guessToJson(g));
        body.insert(QStringLiteral("components"), comps);
    }
    body.insert(QStringLiteral("background"), backgroundToJson(r.background));
    body.insert(QStringLiteral("error_method"), r.errorMethod);
    body.insert(QStringLiteral("pixel_origin"), QJsonArray{ r.originX, r.originY });
    return body;
}

// ── Answer ───────────────────────────────────────────────────────────────────

/// A value and its 1-sigma error; NaN when absent.
struct Measured
{
    double value{ nan() };
    double err{ nan() };
    bool hasError() const { return std::isfinite(err); }
};

struct Deconvolved
{
    bool known{ false };         ///< the beam was known
    bool resolved{ false };
    Measured major, minor, pa;
    double majorUpper{ nan() };  ///< 95 % upper limit on the major axis
    double resolvedFraction{ nan() };
};

struct Component
{
    Measured x, y;               ///< pixels of the viewer's grid
    Measured peak, flux;
    Measured major, minor, pa;   ///< observed FWHM (arcsec) and PA (East of North)
    double positionErrArcsec{ nan() };
    double lonDeg{ nan() }, latDeg{ nan() }, raDeg{ nan() }, decDeg{ nan() };
    QString frame;
    QString fluxUnit;
    Deconvolved deconvolved;
    /// What a region needs: semi-axes (pixels) and the angle counter-clockwise
    /// from +x.
    double semiMajorPx{ nan() }, semiMinorPx{ nan() }, angleDeg{ nan() };
    std::array<bool, 6> fixed{ false, false, false, false, false, false };
    /// The parameters that ended on a fit limit ("x", "y", "major", "minor"):
    /// they, and with a width on its limit every error of the component, have
    /// no error value.
    QStringList atLimit;
};

struct Result
{
    bool valid{ false };
    QString error;
    QList<Component> components;
    Background background;
    double c0Err{ nan() }, cxErr{ nan() }, cyErr{ nan() };
    int nPixels{ 0 }, nFree{ 0 };
    double residualRms{ nan() };
    bool converged{ false };
    QString errorMethod;
    int errorTrials{ 0 };
    QStringList notes;
    QString bunit, fluxUnit, frame;
    double pixelScaleArcsec{ nan() };
    bool hasBeam{ false };
    double beamMajorArcsec{ nan() }, beamMinorArcsec{ nan() }, beamPaDeg{ nan() };
    int channel{ -1 };
    /// The region's bounding box in the viewer's pixels, which the two maps cover.
    int windowX{ 0 }, windowY{ 0 }, windowW{ 0 }, windowH{ 0 };
    QByteArray model, residual;   ///< float32, windowH rows of windowW
};

inline double num(const QJsonObject &o, const char *key)
{
    const QJsonValue v = o.value(QLatin1String(key));
    return v.isDouble() ? v.toDouble() : nan();
}

inline Measured measured(const QJsonObject &o, const char *value, const char *err)
{
    return { num(o, value), num(o, err) };
}

inline Component parseComponent(const QJsonObject &o)
{
    Component c;
    c.x = measured(o, "x", "x_err");
    c.y = measured(o, "y", "y_err");
    c.peak = measured(o, "peak", "peak_err");
    c.flux = measured(o, "integrated_flux", "integrated_flux_err");
    c.fluxUnit = o.value(QStringLiteral("integrated_flux_unit")).toString();
    c.major = measured(o, "major_fwhm_arcsec", "major_fwhm_err_arcsec");
    c.minor = measured(o, "minor_fwhm_arcsec", "minor_fwhm_err_arcsec");
    c.pa = measured(o, "pa_deg", "pa_err_deg");
    c.positionErrArcsec = num(o, "position_err_arcsec");
    const QJsonObject world = o.value(QStringLiteral("world")).toObject();
    c.lonDeg = num(world, "lon_deg");
    c.latDeg = num(world, "lat_deg");
    c.raDeg = num(world, "ra_deg");
    c.decDeg = num(world, "dec_deg");
    c.frame = world.value(QStringLiteral("frame")).toString();
    const QJsonObject ellipse = o.value(QStringLiteral("ellipse")).toObject();
    const QJsonArray semi = ellipse.value(QStringLiteral("semi_axes")).toArray();
    if (semi.size() == 2) {
        c.semiMajorPx = semi.at(0).toDouble(nan());
        c.semiMinorPx = semi.at(1).toDouble(nan());
    }
    c.angleDeg = num(ellipse, "angle_deg");
    const QJsonValue dv = o.value(QStringLiteral("deconvolved"));
    if (dv.isObject()) {
        const QJsonObject d = dv.toObject();
        c.deconvolved.known = true;
        c.deconvolved.resolved = d.value(QStringLiteral("resolved")).toBool();
        c.deconvolved.major = measured(d, "major_arcsec", "major_err_arcsec");
        c.deconvolved.minor = measured(d, "minor_arcsec", "minor_err_arcsec");
        c.deconvolved.pa = measured(d, "pa_deg", "pa_err_deg");
        c.deconvolved.majorUpper = num(d, "major_upper_arcsec");
        c.deconvolved.resolvedFraction = num(d, "resolved_fraction");
    }
    const QJsonObject fixed = o.value(QStringLiteral("fixed")).toObject();
    static const std::array<const char *, 6> names{ "x", "y", "peak", "major_fwhm_arcsec",
                                                     "minor_fwhm_arcsec", "pa_deg" };
    for (std::size_t i = 0; i < names.size(); ++i)
        c.fixed[i] = fixed.value(QLatin1String(names[i])).toBool();
    for (const QJsonValue &v : o.value(QStringLiteral("at_limit")).toArray())
        c.atLimit << v.toString();
    return c;
}

/// The limits a component sits on, in words ("major width, y position"); empty
/// when it sits on none.
inline QString atLimitText(const Component &c)
{
    QStringList parts;
    for (const QString &name : c.atLimit) {
        if (name == QLatin1String("major") || name == QLatin1String("minor"))
            parts << QStringLiteral("%1 width").arg(name);
        else
            parts << QStringLiteral("%1 position").arg(name);
    }
    return parts.join(QStringLiteral(", "));
}

/// The answer. An answer whose maps are not the size the window says is
/// refused rather than drawn skewed.
inline Result parseResult(const QJsonObject &obj)
{
    Result r;
    r.valid = obj.value(QStringLiteral("valid")).toBool();
    r.error = obj.value(QStringLiteral("error")).toString();
    if (!r.valid && r.error.isEmpty())
        r.error = obj.value(QStringLiteral("detail")).toString();
    if (!r.valid)
        return r;
    for (const QJsonValue &v : obj.value(QStringLiteral("components")).toArray())
        r.components.append(parseComponent(v.toObject()));
    const QJsonObject bg = obj.value(QStringLiteral("background")).toObject();
    r.background.kind = bg.value(QStringLiteral("kind")).toString(QStringLiteral("none"));
    r.background.c0 = num(bg, "c0");
    r.background.cx = num(bg, "cx");
    r.background.cy = num(bg, "cy");
    r.background.fixed = bg.value(QStringLiteral("fixed")).toBool();
    r.c0Err = num(bg, "c0_err");
    r.cxErr = num(bg, "cx_err");
    r.cyErr = num(bg, "cy_err");
    r.nPixels = obj.value(QStringLiteral("n_pixels")).toInt();
    r.nFree = obj.value(QStringLiteral("n_free")).toInt();
    r.residualRms = num(obj, "residual_rms");
    r.converged = obj.value(QStringLiteral("converged")).toBool();
    r.errorMethod = obj.value(QStringLiteral("error_method")).toString();
    r.errorTrials = obj.value(QStringLiteral("error_trials")).toInt();
    for (const QJsonValue &n : obj.value(QStringLiteral("notes")).toArray())
        r.notes.append(n.toString());
    r.bunit = obj.value(QStringLiteral("bunit")).toString();
    r.fluxUnit = obj.value(QStringLiteral("flux_unit")).toString();
    r.frame = obj.value(QStringLiteral("frame")).toString();
    r.pixelScaleArcsec = num(obj, "pixel_scale_arcsec");
    const QJsonValue beam = obj.value(QStringLiteral("beam"));
    if (beam.isObject()) {
        r.hasBeam = true;
        r.beamMajorArcsec = num(beam.toObject(), "major_arcsec");
        r.beamMinorArcsec = num(beam.toObject(), "minor_arcsec");
        r.beamPaDeg = num(beam.toObject(), "pa_deg");
    }
    r.channel = obj.value(QStringLiteral("resolved_channel")).toInt(-1);
    const QJsonObject w = obj.value(QStringLiteral("window")).toObject();
    r.windowX = w.value(QStringLiteral("x0")).toInt();
    r.windowY = w.value(QStringLiteral("y0")).toInt();
    r.windowW = w.value(QStringLiteral("width")).toInt();
    r.windowH = w.value(QStringLiteral("height")).toInt();
    r.model = QByteArray::fromBase64(obj.value(QStringLiteral("model_base64")).toString().toLatin1());
    r.residual =
            QByteArray::fromBase64(obj.value(QStringLiteral("residual_base64")).toString().toLatin1());
    const qsizetype expected = static_cast<qsizetype>(r.windowW) * r.windowH
            * static_cast<qsizetype>(sizeof(float));
    if (r.components.isEmpty() || r.windowW <= 0 || r.windowH <= 0 || r.model.size() != expected
        || r.residual.size() != expected) {
        r.valid = false;
        r.error = QStringLiteral("The fit came back without usable components or maps "
                                 "(%1 components, maps of %2 and %3 bytes for %4 x %5 pixels).")
                          .arg(r.components.size())
                          .arg(r.model.size())
                          .arg(r.residual.size())
                          .arg(r.windowW)
                          .arg(r.windowH);
        r.model.clear();
        r.residual.clear();
    }
    return r;
}

// ── Refit and point regions ─────────────────────────────────────────────────

/// The components a refit starts from: the fitted values, with the flags kept
/// so a parameter held fixed stays fixed.
inline QList<Guess> guessesFromResult(const Result &r)
{
    QList<Guess> out;
    for (const Component &c : r.components) {
        Guess g;
        g.x = c.x.value;
        g.y = c.y.value;
        g.peak = c.peak.value;
        g.majorArcsec = c.major.value;
        g.minorArcsec = c.minor.value;
        g.paDeg = c.pa.value;
        g.fixed = c.fixed;
        out.append(g);
    }
    return out;
}

inline Background backgroundFromResult(const Result &r)
{
    return r.background;
}

// ── The brightness unit a window shows (issue #856) ─────────────────────────
// The backend fits in the file's unit. A window that shows another one (Units >
// Show as: shown = file * scale) reads and types brightnesses in it, so the
// request leaves it for the file's unit and the answer comes back into it.
// Positions, sizes, angles and the integrated flux (which names its own unit)
// are not brightnesses and stay.

/// @p r with the brightnesses typed in the unit shown (a guess's peak, the
/// background level and slopes) in the file's unit. This is also the request a
/// recipe records, as the route takes it.
inline Request toFileUnits(Request r, double scale)
{
    if (scale == 1.0 || !(scale > 0.0) || !std::isfinite(scale))
        return r;
    for (Guess &g : r.guesses)
        g.peak /= scale;
    r.background.c0 /= scale;
    r.background.cx /= scale;
    r.background.cy /= scale;
    return r;
}

/// The brightnesses of a fit that is being set up (guess peaks, background level and
/// slopes) times @p factor: Show as changed the unit they are typed in, and a value the
/// user fixed keeps its physical size (#920).
inline void scaleBrightnesses(QList<Guess> &guesses, Background &background, double factor)
{
    if (factor == 1.0 || !(factor > 0.0) || !std::isfinite(factor))
        return;
    for (Guess &g : guesses)
        g.peak *= factor;   // NaN (not set yet) stays NaN
    background.c0 *= factor;
    background.cx *= factor;
    background.cy *= factor;
}

/// The answer in the unit shown: peaks, background, residual rms (with their
/// errors) and the model and residual maps times @p scale, named @p unit.
inline void toDisplayUnits(Result &r, double scale, const QString &unit)
{
    if (scale == 1.0 || !(scale > 0.0) || !std::isfinite(scale))
        return;
    for (Component &c : r.components) {
        c.peak.value *= scale;
        c.peak.err *= scale;
    }
    for (double *v : { &r.background.c0, &r.background.cx, &r.background.cy, &r.c0Err, &r.cxErr,
                       &r.cyErr, &r.residualRms })
        *v *= scale;
    visivo::units::scaleFloat32Pixels(r.model, scale);
    visivo::units::scaleFloat32Pixels(r.residual, scale);
    if (!unit.isEmpty())
        r.bunit = unit;
}

// ── CSV ─────────────────────────────────────────────────────────────────────

inline QString csvCell(const QString &s)
{
    if (!s.contains(QLatin1Char(',')) && !s.contains(QLatin1Char('"')) && !s.contains(QLatin1Char('\n')))
        return s;
    QString q = s;
    q.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QLatin1Char('"') + q + QLatin1Char('"');
}

inline QString csvNumber(double v)
{
    return std::isfinite(v) ? QString::number(v, 'g', 9) : QString();
}

/// The components as a CSV table. The leading `#` lines say what was fitted
/// and how, so the table can be read on its own: ``provenance`` is written
/// as given, one `# key: value` line per entry, then the fit's own settings.
inline QString toCsv(const Result &r, const QList<QPair<QString, QString>> &provenance)
{
    QString out;
    for (const auto &kv : provenance)
        out += QStringLiteral("# %1: %2\n").arg(kv.first, kv.second.simplified());
    out += QStringLiteral("# error method: %1%2\n")
                   .arg(r.errorMethod)
                   .arg(r.errorMethod == QLatin1String("empirical")
                                ? QStringLiteral(" (%1 refits of the model on source-free image)").arg(r.errorTrials)
                                : QStringLiteral(" (assumes independent pixels)"));
    out += QStringLiteral("# fitted pixels: %1, free parameters: %2, residual rms: %3 %4\n")
                   .arg(r.nPixels)
                   .arg(r.nFree)
                   .arg(csvNumber(r.residualRms), r.bunit);
    if (r.hasBeam)
        out += QStringLiteral("# beam: %1 x %2 arcsec, PA %3 deg\n")
                       .arg(csvNumber(r.beamMajorArcsec), csvNumber(r.beamMinorArcsec),
                            csvNumber(r.beamPaDeg));
    for (const QString &note : r.notes)
        out += QStringLiteral("# warning: %1\n").arg(note.simplified());
    out += QStringLiteral("# background: %1").arg(r.background.kind);
    if (r.background.kind != QLatin1String("none"))
        out += QStringLiteral(" c0=%1+-%2").arg(csvNumber(r.background.c0), csvNumber(r.c0Err));
    if (r.background.kind == QLatin1String("plane"))
        out += QStringLiteral(" cx=%1 cy=%2 per pixel")
                       .arg(csvNumber(r.background.cx), csvNumber(r.background.cy));
    out += QLatin1Char('\n');
    const QString peakUnit = r.bunit;
    const QStringList header{
        QStringLiteral("component"), QStringLiteral("x_pix"), QStringLiteral("x_pix_err"),
        QStringLiteral("y_pix"), QStringLiteral("y_pix_err"),
        QStringLiteral("lon_deg"), QStringLiteral("lat_deg"), QStringLiteral("frame"),
        QStringLiteral("ra_icrs_deg"), QStringLiteral("dec_icrs_deg"),
        QStringLiteral("peak [%1]").arg(peakUnit), QStringLiteral("peak_err"),
        QStringLiteral("flux [%1]").arg(r.fluxUnit), QStringLiteral("flux_err"),
        QStringLiteral("major_fwhm_arcsec"), QStringLiteral("major_fwhm_err"),
        QStringLiteral("minor_fwhm_arcsec"), QStringLiteral("minor_fwhm_err"),
        QStringLiteral("pa_deg_east_of_north"), QStringLiteral("pa_err_deg"),
        QStringLiteral("deconv_major_arcsec"), QStringLiteral("deconv_major_err"),
        QStringLiteral("deconv_major_upper95"), QStringLiteral("deconv_minor_arcsec"),
        QStringLiteral("deconv_minor_err"), QStringLiteral("deconv_pa_deg"),
        QStringLiteral("deconv_pa_err"), QStringLiteral("resolved"),
        QStringLiteral("at_fit_limit") };
    QStringList head;
    for (const QString &h : header)
        head << csvCell(h);
    out += head.join(QLatin1Char(',')) + QLatin1Char('\n');
    int n = 0;
    for (const Component &c : r.components) {
        ++n;
        const Deconvolved &d = c.deconvolved;
        const QStringList row{
            QString::number(n), csvNumber(c.x.value), csvNumber(c.x.err), csvNumber(c.y.value),
            csvNumber(c.y.err), csvNumber(c.lonDeg), csvNumber(c.latDeg), c.frame,
            csvNumber(c.raDeg), csvNumber(c.decDeg), csvNumber(c.peak.value),
            csvNumber(c.peak.err), csvNumber(c.flux.value), csvNumber(c.flux.err),
            csvNumber(c.major.value), csvNumber(c.major.err), csvNumber(c.minor.value),
            csvNumber(c.minor.err), csvNumber(c.pa.value), csvNumber(c.pa.err),
            d.known ? csvNumber(d.major.value) : QString(), d.known ? csvNumber(d.major.err) : QString(),
            d.known ? csvNumber(d.majorUpper) : QString(), d.known ? csvNumber(d.minor.value) : QString(),
            d.known ? csvNumber(d.minor.err) : QString(), d.known ? csvNumber(d.pa.value) : QString(),
            d.known ? csvNumber(d.pa.err) : QString(),
            d.known ? (d.resolved ? QStringLiteral("yes") : QStringLiteral("no")) : QString(),
            // An error left empty above is not a missing one: it is this.
            c.atLimit.join(QLatin1Char(';')) };
        QStringList cells;
        for (const QString &cell : row)
            cells << csvCell(cell);
        out += cells.join(QLatin1Char(',')) + QLatin1Char('\n');
    }
    return out;
}

/// The one-line summary a product row and the status line carry.
inline QString summary(const Result &r)
{
    QString s = QStringLiteral("%1 component%2").arg(r.components.size()).arg(r.components.size() == 1 ? "" : "s");
    if (std::isfinite(r.residualRms))
        s += QStringLiteral(", residual rms %1 %2").arg(QString::number(r.residualRms, 'g', 3), r.bunit);
    if (!r.converged)
        s += QStringLiteral(" (did not converge)");
    return s;
}

}   // namespace visivo::imagefit

#endif
