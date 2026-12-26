#ifndef LineFitRequest_h
#define LineFitRequest_h

// LineFitRequest.h
// The line fit's request and answer (POST /v1/spectral/linefit), and
// the rules around them that decide whether a fit is right: which part of the
// spectrum is fitted, and when the result has to be flagged.
//
// One route, two shapes (issue #492). Without components it is the single
// Gaussian + linear baseline the SPECTRUM panel's quick button runs. With
// components (1 to 8, Gaussian or Lorentzian, each with typed or fixed
// parameters or a range dragged on the profile) and a baseline kind it is the
// many-component fit: that request, its answer, the CSV the parameter table is
// saved as and the replay steps a recorded fit is kept as are at the end of
// this header.
//
// A fit over the whole spectrum locks onto whatever is strongest anywhere in
// it, an edge spike as readily as the line (issue #416). The profiler
// therefore fits what the user is looking at by default. Header-only and free
// of widgets so the unit tests can exercise it directly.

#include "BackendClient.h"
#include "ProductRegistry.h"
#include "ToolTipText.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <limits>

namespace visivo::linefit {

/// Which part of the spectrum the fit sees.
enum class RangeMode {
    Visible,   ///< the x-range currently shown on the plot
    Typed,     ///< a range the user typed
    Whole,     ///< every channel
};

/// The fit window sent to the backend. Inactive means "fit everything", and
/// then no x_min/x_max is sent at all.
struct FitWindow
{
    bool active{ false };
    double xMin{ 0.0 };
    double xMax{ 0.0 };
};

/// A window from a range on the x axis, in either order. It is active only
/// when it leaves some of the data out: a zoomed-out plot fits the whole
/// spectrum, and saying so with an explicit window would change nothing but
/// the request.
inline FitWindow windowFromRange(double lower, double upper, const QVector<double> &keys)
{
    FitWindow window;
    if (!std::isfinite(lower) || !std::isfinite(upper) || lower == upper)
        return window;
    if (lower > upper)
        std::swap(lower, upper);
    bool leavesSomethingOut = false;
    for (double key : keys) {
        if (std::isfinite(key) && (key < lower || key > upper)) {
            leavesSomethingOut = true;
            break;
        }
    }
    if (!leavesSomethingOut)
        return window;
    window.active = true;
    window.xMin = lower;
    window.xMax = upper;
    return window;
}

/// Finite channels the fit would see through @p window.
inline int channelsInWindow(const QVector<double> &keys, const QVector<double> &values,
                            const FitWindow &window)
{
    int count = 0;
    const int n = static_cast<int>(std::min(keys.size(), values.size()));
    for (int i = 0; i < n; ++i) {
        const double key = keys.at(i);
        if (!std::isfinite(key) || !std::isfinite(values.at(i)))
            continue;
        if (window.active && (key < window.xMin || key > window.xMax))
            continue;
        ++count;
    }
    return count;
}

inline QJsonObject requestBody(const QVector<double> &values, const QVector<double> &axis,
                               bool withBaseline, const FitWindow &window)
{
    QJsonArray valueArray;
    QJsonArray axisArray;
    for (double value : values)
        valueArray.append(value);
    for (double key : axis)
        axisArray.append(key);
    QJsonObject body{
        { QStringLiteral("values"), valueArray },
        { QStringLiteral("axis"), axisArray },
        { QStringLiteral("with_baseline"), withBaseline },
    };
    if (window.active) {
        body.insert(QStringLiteral("x_min"), window.xMin);
        body.insert(QStringLiteral("x_max"), window.xMax);
    }
    return body;
}

inline BackendLineFitResult parseResponse(const QJsonObject &obj)
{
    BackendLineFitResult result;
    result.valid          = obj.value(QStringLiteral("valid")).toBool();
    result.error          = obj.value(QStringLiteral("error")).toString();
    result.peak           = obj.value(QStringLiteral("peak")).toDouble();
    result.center         = obj.value(QStringLiteral("center")).toDouble();
    result.sigma          = obj.value(QStringLiteral("sigma")).toDouble();
    result.fwhm           = obj.value(QStringLiteral("fwhm")).toDouble();
    result.integratedFlux = obj.value(QStringLiteral("integrated_flux")).toDouble();
    result.continuum      = obj.value(QStringLiteral("continuum")).toDouble();
    result.rms            = obj.value(QStringLiteral("rms")).toDouble();
    // Errors are null when the covariance was undefined; keep the -1 sentinel so
    // the caller can tell "no uncertainty available" from "uncertainty of zero".
    const auto err = [&obj](const char *key) -> double {
        const QJsonValue v = obj.value(QLatin1String(key));
        return v.isDouble() ? v.toDouble() : -1.0;
    };
    result.peakErr           = err("peak_err");
    result.centerErr         = err("center_err");
    result.sigmaErr          = err("sigma_err");
    result.fwhmErr           = err("fwhm_err");
    result.integratedFluxErr = err("integrated_flux_err");
    // 0 = the field is ABSENT (a backend older than this correction), which is not
    // the same as 1 = "measured, and the channels are independent".
    result.spectralCorrelationFactor =
            obj.value(QStringLiteral("spectral_correlation_factor")).toDouble(0.0);
    result.spectralCorrelationNote =
            obj.value(QStringLiteral("spectral_correlation_note")).toString();
    result.fitWarning = obj.value(QStringLiteral("fit_warning")).toString();
    const QJsonArray baseline = obj.value(QStringLiteral("baseline")).toArray();
    if (baseline.size() >= 2) {
        result.baselineIntercept = baseline.at(0).toDouble();
        result.baselineSlope     = baseline.at(1).toDouble();
    }
    return result;
}

/// An emission spectrum rises further above its median than it falls below
/// it. Only the channels inside @p window count: that is the spectrum fitted.
inline bool looksLikeEmission(const QVector<double> &keys, const QVector<double> &values,
                              const FitWindow &window)
{
    QVector<double> inside;
    const int n = static_cast<int>(std::min(keys.size(), values.size()));
    for (int i = 0; i < n; ++i) {
        const double key = keys.at(i);
        const double value = values.at(i);
        if (!std::isfinite(key) || !std::isfinite(value))
            continue;
        if (window.active && (key < window.xMin || key > window.xMax))
            continue;
        inside.append(value);
    }
    if (inside.size() < 3)
        return true;
    std::sort(inside.begin(), inside.end());
    const double median = inside.at(inside.size() / 2);
    return inside.last() - median >= median - inside.first();
}

/// What the user has to be told about a fit, or an empty string. The
/// backend's own warning comes first; a negative peak on an emission
/// spectrum is said whether or not the backend said anything, because that
/// fit has found a dip in the baseline or the noise, not the line.
inline QString warningText(const BackendLineFitResult &fit, bool emission)
{
    QStringList parts;
    if (!fit.fitWarning.trimmed().isEmpty())
        parts.append(fit.fitWarning.trimmed());
    if (emission && std::isfinite(fit.peak) && fit.peak < 0.0) {
        parts.append(QStringLiteral(
                "The fitted peak is negative on an emission spectrum: the fit found a dip "
                "in the baseline or the noise, not the line. Zoom on the line, or type a "
                "fit range around it, and fit again."));
    }
    return parts.join(QLatin1Char('\n'));
}

// ── Several components (issue #492) ──────────────────────────────────────────

constexpr int kMaxComponents = 8;
constexpr double kUnset = std::numeric_limits<double>::quiet_NaN();

/// One line of the fit. Anything left unset (NaN) is found by the fit; the
/// "fix" flags hold the typed value instead of fitting it.
struct ComponentSpec
{
    QString type{ QStringLiteral("gaussian") };   ///< "gaussian" | "lorentzian"
    double center{ kUnset };
    double fwhm{ kUnset };
    double amplitude{ kUnset };   ///< peak height above the baseline
    bool fixCenter{ false };
    bool fixFwhm{ false };
    bool fixAmplitude{ false };
    double rangeLo{ kUnset };     ///< the span dragged on the profile
    double rangeHi{ kUnset };

    bool hasRange() const { return std::isfinite(rangeLo) && std::isfinite(rangeHi); }
};

struct MultiFitSpec
{
    QVector<ComponentSpec> components;
    QString baseline{ QStringLiteral("linear") };   ///< "none" | "constant" | "linear"
};

/// What stops a fit being asked for, or an empty string. A fixed parameter
/// needs the value it is fixed at.
inline QString specProblem(const MultiFitSpec &spec)
{
    if (spec.components.isEmpty() || spec.components.size() > kMaxComponents)
        return QStringLiteral("Give between 1 and %1 components.").arg(kMaxComponents);
    for (int i = 0; i < spec.components.size(); ++i) {
        const ComponentSpec &c = spec.components.at(i);
        const QString tag = QStringLiteral("Component %1").arg(i + 1);
        if ((c.fixCenter && !std::isfinite(c.center)) || (c.fixFwhm && !std::isfinite(c.fwhm))
            || (c.fixAmplitude && !std::isfinite(c.amplitude)))
            return tag + QStringLiteral(": a fixed parameter needs its value.");
        if (std::isfinite(c.fwhm) && c.fwhm <= 0.0)
            return tag + QStringLiteral(": the FWHM must be positive.");
        if (c.hasRange() && c.rangeLo == c.rangeHi)
            return tag + QStringLiteral(": the range needs two different values.");
    }
    return {};
}

/// Parameters the fit has to find: three per component and the baseline terms,
/// less the fixed ones. The backend wants one channel more than this.
inline int freeParameters(const MultiFitSpec &spec)
{
    int n = spec.baseline == QLatin1String("linear")     ? 2
            : spec.baseline == QLatin1String("constant") ? 1
                                                         : 0;
    for (const ComponentSpec &c : spec.components)
        n += 3 - int(c.fixCenter) - int(c.fixFwhm) - int(c.fixAmplitude);
    return n;
}

inline QVariantMap componentMap(const ComponentSpec &c)
{
    QVariantMap m{ { QStringLiteral("type"), c.type } };
    if (std::isfinite(c.center))
        m.insert(QStringLiteral("center"), c.center);
    if (std::isfinite(c.fwhm))
        m.insert(QStringLiteral("fwhm"), c.fwhm);
    if (std::isfinite(c.amplitude))
        m.insert(QStringLiteral("amplitude"), c.amplitude);
    if (c.fixCenter)
        m.insert(QStringLiteral("fix_center"), true);
    if (c.fixFwhm)
        m.insert(QStringLiteral("fix_fwhm"), true);
    if (c.fixAmplitude)
        m.insert(QStringLiteral("fix_amplitude"), true);
    if (c.hasRange())
        m.insert(QStringLiteral("range"), QVariantList{ c.rangeLo, c.rangeHi });
    return m;
}

/// The request without the spectrum: what a recorded fit replays with, under
/// the route's own field names.
inline QVariantMap multiRequestMap(const MultiFitSpec &spec, const FitWindow &window)
{
    QVariantList components;
    for (const ComponentSpec &c : spec.components)
        components.append(componentMap(c));
    QVariantMap m{ { QStringLiteral("components"), components },
                   { QStringLiteral("baseline"), spec.baseline } };
    if (window.active) {
        m.insert(QStringLiteral("x_min"), window.xMin);
        m.insert(QStringLiteral("x_max"), window.xMax);
    }
    return m;
}

inline QJsonObject multiRequestBody(const QVector<double> &values, const QVector<double> &axis,
                                    const MultiFitSpec &spec, const FitWindow &window)
{
    QJsonObject body = QJsonObject::fromVariantMap(multiRequestMap(spec, window));
    QJsonArray valueArray;
    QJsonArray axisArray;
    for (double value : values)
        valueArray.append(value);
    for (double key : axis)
        axisArray.append(key);
    body.insert(QStringLiteral("values"), valueArray);
    body.insert(QStringLiteral("axis"), axisArray);
    return body;
}

struct ComponentResult
{
    QString type;
    double center{ 0.0 }, fwhm{ 0.0 }, peak{ 0.0 }, integratedFlux{ 0.0 };
    /// 1-sigma; negative when the covariance was undefined, 0 for a fixed value.
    double centerErr{ -1.0 }, fwhmErr{ -1.0 }, peakErr{ -1.0 }, integratedFluxErr{ -1.0 };
    bool fixedCenter{ false }, fixedFwhm{ false }, fixedAmplitude{ false };
    QVector<double> curve;   ///< the component alone, on MultiFitResult::curveX
};

struct MultiFitResult
{
    bool valid{ false };
    QString error;
    QVector<ComponentResult> components;
    QString baselineKind;
    double baselineOffset{ 0.0 }, baselineSlope{ 0.0 }, baselineRef{ 0.0 };
    double baselineOffsetErr{ -1.0 }, baselineSlopeErr{ -1.0 };
    double chi2{ 0.0 }, reducedChi2{ -1.0 }, noise{ 0.0 }, rms{ 0.0 };
    int dof{ 0 }, nPoints{ 0 };
    double windowLo{ 0.0 }, windowHi{ 0.0 };   ///< the channels the fit saw
    double correlationFactor{ 0.0 };
    QString warning;
    QVector<double> curveX, curveTotal, curveBaseline;
    QVector<double> residualX, residual;
};

inline QVector<double> doubleArray(const QJsonValue &v)
{
    QVector<double> out;
    for (const QJsonValue &e : v.toArray())
        out.append(e.toDouble(std::numeric_limits<double>::quiet_NaN()));
    return out;
}

inline MultiFitResult parseMultiResponse(const QJsonObject &obj)
{
    MultiFitResult r;
    r.valid = obj.value(QStringLiteral("valid")).toBool();
    r.error = obj.value(QStringLiteral("error")).toString();
    if (!r.valid)
        return r;
    // Errors are null when the covariance was undefined: keep -1 for "none",
    // which a fixed parameter's 0 is not.
    const auto err = [](const QJsonObject &o, const char *key) -> double {
        const QJsonValue v = o.value(QLatin1String(key));
        return v.isDouble() ? v.toDouble() : -1.0;
    };
    const QJsonObject curve = obj.value(QStringLiteral("curve")).toObject();
    r.curveX = doubleArray(curve.value(QStringLiteral("x")));
    r.curveTotal = doubleArray(curve.value(QStringLiteral("total")));
    r.curveBaseline = doubleArray(curve.value(QStringLiteral("baseline")));
    const QJsonArray curves = curve.value(QStringLiteral("components")).toArray();
    const QJsonArray comps = obj.value(QStringLiteral("components")).toArray();
    for (int i = 0; i < comps.size(); ++i) {
        const QJsonObject c = comps.at(i).toObject();
        ComponentResult cr;
        cr.type = c.value(QStringLiteral("type")).toString();
        cr.center = c.value(QStringLiteral("center")).toDouble();
        cr.fwhm = c.value(QStringLiteral("fwhm")).toDouble();
        cr.peak = c.value(QStringLiteral("peak")).toDouble();
        cr.integratedFlux = c.value(QStringLiteral("integrated_flux")).toDouble();
        cr.centerErr = err(c, "center_err");
        cr.fwhmErr = err(c, "fwhm_err");
        cr.peakErr = err(c, "peak_err");
        cr.integratedFluxErr = err(c, "integrated_flux_err");
        const QJsonObject fixed = c.value(QStringLiteral("fixed")).toObject();
        cr.fixedCenter = fixed.value(QStringLiteral("center")).toBool();
        cr.fixedFwhm = fixed.value(QStringLiteral("fwhm")).toBool();
        cr.fixedAmplitude = fixed.value(QStringLiteral("amplitude")).toBool();
        cr.curve = doubleArray(curves.at(i));
        r.components.append(cr);
    }
    const QJsonObject base = obj.value(QStringLiteral("baseline")).toObject();
    r.baselineKind = base.value(QStringLiteral("kind")).toString();
    r.baselineOffset = base.value(QStringLiteral("offset")).toDouble();
    r.baselineSlope = base.value(QStringLiteral("slope")).toDouble();
    r.baselineRef = base.value(QStringLiteral("x_ref")).toDouble();
    r.baselineOffsetErr = err(base, "offset_err");
    r.baselineSlopeErr = err(base, "slope_err");
    r.chi2 = obj.value(QStringLiteral("chi2")).toDouble();
    r.reducedChi2 = err(obj, "reduced_chi2");
    r.dof = obj.value(QStringLiteral("dof")).toInt();
    r.noise = obj.value(QStringLiteral("noise")).toDouble();
    r.rms = obj.value(QStringLiteral("rms")).toDouble();
    r.nPoints = obj.value(QStringLiteral("n_points")).toInt();
    const QJsonArray window = obj.value(QStringLiteral("window")).toArray();
    if (window.size() == 2) {
        r.windowLo = window.at(0).toDouble();
        r.windowHi = window.at(1).toDouble();
    }
    r.correlationFactor = obj.value(QStringLiteral("spectral_correlation_factor")).toDouble(0.0);
    r.warning = obj.value(QStringLiteral("fit_warning")).toString();
    const QJsonObject residual = obj.value(QStringLiteral("residual")).toObject();
    r.residualX = doubleArray(residual.value(QStringLiteral("x")));
    r.residual = doubleArray(residual.value(QStringLiteral("values")));
    return r;
}

/// Where a spectrum came from, for the saved table and the product's record.
/// Every field is optional; an empty one is left out of the file.
struct FitProvenance
{
    QString application;    ///< name and version
    QString exported;       ///< ISO 8601, UTC
    QString dataset;        ///< the cube's path
    QString product;        ///< the spectrum product's label
    QString region;         ///< "circle, radius 4 px, centre (10, 8)" or the probed pixel
    QString channelRange;   ///< "channels 41-120 of 160"
    QString restFrequency;  ///< "100.2 GHz"
    QString spectralAxis;   ///< axis title with its unit: what centre and FWHM are in
    QString intensity;      ///< intensity title with its unit
};

inline QString csvCell(const QString &text)
{
    // The table is comma separated: a label with a comma would split a column.
    QString t = text;
    t.replace(QLatin1Char(','), QLatin1Char(';'));
    t.replace(QLatin1Char('\n'), QLatin1Char(' '));
    return t.trimmed();
}

/// The parameter table as CSV: a "#" preamble that says what was fitted and
/// where, the baseline and goodness-of-fit lines, then one row per component.
/// An uncertainty the backend could not give is written as "nan"; a fixed
/// parameter has uncertainty 0 and its flag set.
inline QString resultCsv(const MultiFitResult &r, const FitProvenance &p)
{
    const auto num = [](double v) { return QString::number(v, 'g', 10); };
    const auto errCell = [&num](double e) { return e >= 0.0 ? num(e) : QStringLiteral("nan"); };
    QStringList lines{ QStringLiteral("# VisIVO spectral line fit") };
    const auto add = [&lines](const QString &label, const QString &value) {
        if (!value.trimmed().isEmpty())
            lines << QStringLiteral("# %1: %2").arg(label, csvCell(value));
    };
    add(QStringLiteral("generated by"), p.application);
    add(QStringLiteral("exported"), p.exported);
    add(QStringLiteral("dataset"), p.dataset);
    add(QStringLiteral("spectrum"), p.product);
    add(QStringLiteral("region"), p.region);
    add(QStringLiteral("channel range"), p.channelRange);
    add(QStringLiteral("rest frequency"), p.restFrequency);
    add(QStringLiteral("spectral axis (center, fwhm)"), p.spectralAxis);
    add(QStringLiteral("intensity (peak)"), p.intensity);
    add(QStringLiteral("fit window"), QStringLiteral("%1 to %2 (%3 channels)")
                                              .arg(num(r.windowLo), num(r.windowHi))
                                              .arg(r.nPoints));
    QString base = r.baselineKind;
    if (r.baselineKind != QLatin1String("none")) {
        base += QStringLiteral("; offset %1 +- %2 at %3")
                        .arg(num(r.baselineOffset), errCell(r.baselineOffsetErr), num(r.baselineRef));
        if (r.baselineKind == QLatin1String("linear"))
            base += QStringLiteral("; slope %1 +- %2")
                            .arg(num(r.baselineSlope), errCell(r.baselineSlopeErr));
    }
    add(QStringLiteral("baseline"), base);
    add(QStringLiteral("chi2 / dof"),
        QStringLiteral("%1 / %2 = %3 (noise %4 per channel)")
                .arg(num(r.chi2))
                .arg(r.dof)
                .arg(r.reducedChi2 >= 0.0 ? num(r.reducedChi2) : QStringLiteral("nan"))
                .arg(num(r.noise)));
    add(QStringLiteral("rms of the residual"), num(r.rms));
    add(QStringLiteral("integrated flux"), QStringLiteral("intensity x spectral axis unit"));
    if (!r.warning.trimmed().isEmpty())
        add(QStringLiteral("warning"), r.warning.simplified());
    lines << QStringLiteral("component,type,center,center_err,fwhm,fwhm_err,peak,peak_err,"
                            "integrated_flux,integrated_flux_err,fixed");
    for (int i = 0; i < r.components.size(); ++i) {
        const ComponentResult &c = r.components.at(i);
        QStringList fixed;
        if (c.fixedCenter)
            fixed << QStringLiteral("center");
        if (c.fixedFwhm)
            fixed << QStringLiteral("fwhm");
        if (c.fixedAmplitude)
            fixed << QStringLiteral("peak");
        lines << QStringList{ QString::number(i + 1), c.type, num(c.center), errCell(c.centerErr),
                              num(c.fwhm), errCell(c.fwhmErr), num(c.peak), errCell(c.peakErr),
                              num(c.integratedFlux), errCell(c.integratedFluxErr),
                              fixed.join(QLatin1Char('+')) }
                         .join(QLatin1Char(','));
    }
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

/// "value ± err" with the digits the error leaves meaningful (a centre of
/// 1.0006e11 Hz needs ten); "(fixed)" for a held value, the bare number when
/// the covariance gave no error.
inline QString valueWithError(double value, double err, bool fixed)
{
    if (fixed)
        return QString::number(value, 'g', 10) + QStringLiteral(" (fixed)");
    if (!(err > 0.0) || !std::isfinite(value))
        return QString::number(value, 'g', 6);
    const double scale = std::max(std::abs(value), err);
    const int digits = std::clamp(int(std::ceil(std::log10(scale / err))) + 2, 3, 15);
    return QStringLiteral("%1 ± %2")
            .arg(QString::number(value, 'g', digits), QString::number(err, 'g', 2));
}

/// "Gaussian" / "Lorentzian" for a component's type token.
inline QString componentTypeLabel(const QString &type)
{
    return type == QStringLiteral("lorentzian") ? QStringLiteral("Lorentzian")
                                                : QStringLiteral("Gaussian");
}

/// What the profile's legend calls a fitted line (@p line is 1-based): "Fit: line 2
/// (Lorentzian)". No numbers: those stay in the Parameters block (#1026).
inline QString fitLineLegendName(int line, const QString &type)
{
    return QStringLiteral("Fit: line %1 (%2)").arg(line).arg(componentTypeLabel(type));
}

/// The legend entry of the sum of the fitted lines and the baseline.
inline QString fitTotalLegendName() { return QStringLiteral("Fit: total"); }

/// The line under the table: how good the fit is.
inline QString fitSummary(const MultiFitResult &r)
{
    // Each figure stays with its label when the line wraps (#1056).
    QString chi2 = QStringLiteral("χ²/dof %1 / %2").arg(r.chi2, 0, 'g', 5).arg(r.dof);
    if (r.reducedChi2 >= 0.0)
        chi2 += QStringLiteral(" = %1").arg(r.reducedChi2, 0, 'g', 3);
    QString text = QStringLiteral("%1 component(s), ").arg(r.components.size()) + unbreakableText(chi2);
    text += QStringLiteral(" · ") + unbreakableText(QStringLiteral("residual rms %1").arg(r.rms, 0, 'g', 3));
    // The same gate as the single fit's note: a factor that rounds to 1.0 says nothing.
    if (r.correlationFactor > 0.0 && std::sqrt(r.correlationFactor) >= 1.05)
        text += QStringLiteral(" · ")
                + unbreakableText(QStringLiteral("errors ×%1")
                                          .arg(std::sqrt(r.correlationFactor), 0, 'f', 1))
                + QStringLiteral(" for correlated channels");
    return text;
}

/// The fit as a replay step. The route takes the spectrum itself, which the
/// step before it (the extraction) answers; the record names that rather than
/// carrying a thousand channels. Ranges and the window are in the axis the
/// profile was showing, which @p axisNote says.
inline ReplayStep fitStep(const MultiFitSpec &spec, const FitWindow &window, const QString &axisNote)
{
    return ReplayStep{ QStringLiteral("/v1/spectral/linefit"), multiRequestMap(spec, window),
                       QStringLiteral("values and axis: the answer of the previous step "
                                      "(values, spectral_axis), blank channels dropped. %1")
                               .arg(axisNote)
                               .trimmed() };
}

/// The extraction of a region's mean spectrum (POST /v1/spectral/region).
inline ReplayStep regionExtractionStep(const QString &datasetId, const QJsonObject &canonicalRegion)
{
    return ReplayStep{ QStringLiteral("/v1/spectral/region"),
                       { { QStringLiteral("dataset_id"), datasetId },
                         { QStringLiteral("region"), canonicalRegion.toVariantMap() } },
                       {} };
}

/// The extraction of one pixel's spectrum (POST /v1/spectral/probe).
inline ReplayStep probeExtractionStep(const QString &datasetId, double x, double y)
{
    return ReplayStep{ QStringLiteral("/v1/spectral/probe"),
                       { { QStringLiteral("dataset_id"), datasetId },
                         { QStringLiteral("x"), x },
                         { QStringLiteral("y"), y } },
                       {} };
}

}   // namespace visivo::linefit

#endif   // LineFitRequest_h
