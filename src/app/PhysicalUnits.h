#pragma once

// PhysicalUnits.h
// The physical units every viewer shows a dataset in, as pure logic: what
// /v1/datasets/open and /v1/datasets/units report (a factor and a unit per
// column; for a simulation volume its values, coordinates and time), how a
// value, a coordinate or a time is labelled with them, and the body of the
// request that types them. The same for a PLUTO run, a VBT field, a FITS cube
// and a Gadget snapshot's columns: the backend's one table
// (backend/app/physical_units.py). Data stay in the file's code units; a viewer
// shows value * factor in the unit the backend names. No widgets, no VTK:
// tests/test_simulation_volume.cpp.

#include <QByteArray>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QVariantMap>
#include <QVector>
#include <QString>

#include <QStringList>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace visivo::units {

/// A number the way a coordinate or value is read on screen: five significant
/// digits, scientific when the magnitude needs it ("1.5e+18", "0.15").
inline QString formatNumber(double value)
{
    if (!std::isfinite(value))
        return QStringLiteral("-");
    if (value == 0.0)
        return QStringLiteral("0");
    return QString::number(value, 'g', 5);
}

/// A coordinate with enough digits to tell neighbouring cells apart: five
/// significant digits read "100" for every cell of a grid on [100, 101], so the
/// count grows with how many steps fit in the value (at most twelve). @p step
/// is the grid's spacing in the same unit; unknown (0, NaN) keeps formatNumber.
inline QString formatNumber(double value, double step)
{
    step = std::fabs(step);
    if (!std::isfinite(value) || !(step > 0.0) || !std::isfinite(step) || value == 0.0)
        return formatNumber(value);
    const int digits = static_cast<int>(std::ceil(std::log10(std::fabs(value) / step))) + 2;
    return QString::number(value, 'g', std::clamp(digits, 5, 12));
}

/// One column's conversion: value * factor is in unit; source is "definitions",
/// "user" or empty (the reader's own unit system, e.g. a Gadget snapshot's).
struct ColumnScale
{
    double factor{ 1.0 };
    QString unit;
    QString source;
};

/// The column names of a volume (the backend's app/physical_units.py): its
/// values, its three coordinates and its time. A Gadget snapshot's columns are
/// its own ("mass", "hsml", ...).
inline const QString &valueColumn() { static const QString n = QStringLiteral("value"); return n; }
inline const QString &timeColumn() { static const QString n = QStringLiteral("time"); return n; }
inline QString axisColumn(int cubeAxis)
{
    return cubeAxis == 0 ? QStringLiteral("x") : (cubeAxis == 1 ? QStringLiteral("y")
                                                                : QStringLiteral("z"));
}

/// The physical units of a dataset, as /v1/datasets/open and
/// /v1/datasets/units report them: one table for every reader (the backend's
/// app/physical_units.py), a factor and a unit per column. A column that is
/// absent has no known conversion.
struct PhysicalUnits
{
    bool active{ false };
    QString source{ QStringLiteral("none") };
    QString origin;          ///< the definitions file the factors came from
    QString variable;
    QString valueQuantity;   ///< density, velocity, pressure, magnetic or empty
    double unitDensity{ std::numeric_limits<double>::quiet_NaN() };
    double unitLength{ std::numeric_limits<double>::quiet_NaN() };
    double unitVelocity{ std::numeric_limits<double>::quiet_NaN() };
    double timeCode{ std::numeric_limits<double>::quiet_NaN() };   ///< the output's time, code units
    QHash<QString, ColumnScale> columns;

    bool has(const QString &column) const { return columns.contains(column); }
    bool hasValue() const { return has(valueColumn()); }
    bool hasLength() const { return has(axisColumn(0)) || has(axisColumn(1)) || has(axisColumn(2)); }
    bool hasTime() const { return has(timeColumn()) && std::isfinite(timeCode); }
};

inline PhysicalUnits parsePhysicalUnits(const QJsonObject &o)
{
    PhysicalUnits u;
    if (o.isEmpty())
        return u;
    const auto number = [&o](const char *key, double fallback) {
        const QJsonValue v = o.value(QLatin1String(key));
        return v.isDouble() ? v.toDouble() : fallback;
    };
    const auto text = [&o](const char *key, const QString &fallback = QString()) {
        const QJsonValue v = o.value(QLatin1String(key));
        return v.isString() ? v.toString() : fallback;
    };
    const double nan = std::numeric_limits<double>::quiet_NaN();
    u.active = o.value(QLatin1String("active")).toBool(false);
    u.source = text("source", u.source);
    u.origin = text("origin");
    u.variable = text("variable");
    u.valueQuantity = text("value_quantity");
    u.unitDensity = number("unit_density", nan);
    u.unitLength = number("unit_length", nan);
    u.unitVelocity = number("unit_velocity", nan);
    u.timeCode = number("time_code", nan);
    const QJsonObject columns = o.value(QLatin1String("columns")).toObject();
    for (auto it = columns.begin(); it != columns.end(); ++it) {
        const QJsonObject c = it.value().toObject();
        const double factor = c.value(QLatin1String("factor")).toDouble(0.0);
        if (factor > 0.0)
            u.columns.insert(it.key(), { factor, c.value(QLatin1String("unit")).toString(),
                                         c.value(QLatin1String("source")).toString() });
    }
    return u;
}

/// What a viewer multiplies the column @p name by (a catalogue or particle
/// column, a volume's "value", one of its "x", "y", "z"): its factor when
/// physical units are on and the column has one, else 1 (the file's code units).
inline double columnScale(const PhysicalUnits &u, const QString &name, bool physical)
{
    const auto it = u.columns.constFind(name);
    return physical && it != u.columns.constEnd() ? it->factor : 1.0;
}

/// The unit column @p name is shown in; @p codeUnit (the header's BUNIT or
/// CUNIT, often empty for a simulation) when physical units are off or the
/// column has none.
inline QString columnUnitLabel(const PhysicalUnits &u, const QString &name, bool physical,
                               const QString &codeUnit)
{
    const auto it = u.columns.constFind(name);
    return physical && it != u.columns.constEnd() ? it->unit : codeUnit;
}

/// A colour bar's title for a field: "density (g/cm^3)", or whichever of the two
/// there is. Every field of a view is titled the same way, the window's own
/// included, so a bar never carries just the unit while its neighbours carry
/// names.
inline QString quantityLabel(const QString &name, const QString &unit)
{
    if (!name.isEmpty() && !unit.isEmpty())
        return QStringLiteral("%1 (%2)").arg(name, unit);
    return name.isEmpty() ? unit : name;
}

/// The output's time, "t = 3 (code units)" or, with physical units on and the
/// run's length and velocity known, "t = 9.5e+12 s". Empty when there is none.
inline QString timeLabel(const PhysicalUnits &u, bool physical)
{
    if (!std::isfinite(u.timeCode))
        return QString();
    if (physical && u.hasTime()) {
        const ColumnScale &t = u.columns[timeColumn()];
        return QStringLiteral("t = %1 %2").arg(formatNumber(u.timeCode * t.factor), t.unit);
    }
    return QStringLiteral("t = %1 (code units)").arg(formatNumber(u.timeCode));
}

/// What the Inspector's units row says: what the values and lengths are shown
/// in, and where the units came from (the run's definitions file, or typed).
inline QString unitsSummary(const PhysicalUnits &u, bool physical)
{
    if (!u.hasValue() && !u.hasLength())
        return QStringLiteral("code units (none known)");
    const ColumnScale value = u.columns.value(valueColumn());
    const ColumnScale length = u.columns.value(axisColumn(0));
    const QString from = (value.source == QStringLiteral("user")
                          || length.source == QStringLiteral("user"))
            ? QStringLiteral("typed") : (u.origin.isEmpty() ? QStringLiteral("run") : u.origin);
    if (!physical)
        return QStringLiteral("code units (physical available, %1)").arg(from);
    QStringList parts;
    if (u.hasValue())
        parts << QStringLiteral("values in %1").arg(
                value.unit.isEmpty() ? QStringLiteral("(dimensionless)") : value.unit);
    if (u.hasLength())
        parts << QStringLiteral("lengths in %1").arg(
                length.unit.isEmpty() ? QStringLiteral("?") : length.unit);
    return QStringLiteral("%1 (%2)").arg(parts.join(QStringLiteral(", ")), from);
}

/// The body of POST /v1/datasets/units: the run's code units (PLUTO) and a
/// factor and unit per column. NaN or non-positive entries are not sent;
/// @p clear forgets everything typed first.
struct UnitsRequest
{
    double unitDensity{ std::numeric_limits<double>::quiet_NaN() };
    double unitLength{ std::numeric_limits<double>::quiet_NaN() };
    double unitVelocity{ std::numeric_limits<double>::quiet_NaN() };
    QHash<QString, ColumnScale> columns;
    bool clear{ false };
};

inline QJsonObject unitsRequestBody(const QString &datasetId, const UnitsRequest &r)
{
    QJsonObject body{ { QStringLiteral("dataset_id"), datasetId },
                      { QStringLiteral("clear"), r.clear } };
    const auto put = [&body](const char *key, double v) {
        if (std::isfinite(v))
            body.insert(QLatin1String(key), v);
    };
    put("unit_density", r.unitDensity);
    put("unit_length", r.unitLength);
    put("unit_velocity", r.unitVelocity);
    QJsonObject columns;
    for (auto it = r.columns.begin(); it != r.columns.end(); ++it)
        if (std::isfinite(it->factor) && it->factor > 0.0)
            columns.insert(it.key(), QJsonObject{ { QStringLiteral("factor"), it->factor },
                                                  { QStringLiteral("unit"), it->unit } });
    if (!columns.isEmpty())
        body.insert(QStringLiteral("columns"), columns);
    return body;
}

/// The answer of POST /v1/datasets/units.
struct UnitsResult
{
    bool valid{ false };
    QString error;
    PhysicalUnits units;
};

inline UnitsResult parseUnitsResult(const QJsonObject &o)
{
    UnitsResult r;
    r.valid = o.value(QStringLiteral("valid")).toBool(false);
    r.error = o.value(QStringLiteral("error")).toString();
    r.units = parsePhysicalUnits(o.value(QStringLiteral("physical_units")).toObject());
    return r;
}

// ── The brightness a map is shown in (issue #582) ───────────────────────────
// A radio map is in the file's BUNIT; the viewer may show it as mJy/beam or
// uJy/beam, K as mK, by one factor over the data on disk. The backend decides
// what a unit can be shown in (POST /v1/units/brightness, parsed with astropy:
// a unit it cannot read gets no offer) and which factor goes with it. The factor
// rides on the dataset's display value scale (BackendClient::setDisplayValueScale),
// the one the simulation units use, so a colour bar, readout, statistics,
// region sums, contours and spectra follow it from the data they read.

/// One unit a brightness can be shown in.
struct BrightnessOption
{
    QString unit;     ///< as shown ("mJy/beam", "µJy/beam")
    QString fits;     ///< as an exported BUNIT spells it ("uJy/beam"): ASCII
    double scale{ 1.0 };   ///< value in the file × scale = value in `unit`
};

struct BrightnessOffers
{
    QString fileUnit;
    QVector<BrightnessOption> options;   ///< the file's own first; empty: no conversion offered

    bool offered() const { return options.size() > 1; }
    /// The option whose unit (as shown or as a header spells it) is @p unit.
    const BrightnessOption *find(const QString &unit) const
    {
        for (const BrightnessOption &o : options)
            if (o.unit == unit || o.fits == unit)
                return &o;
        return nullptr;
    }
};

inline BrightnessOffers parseBrightnessOffers(const QJsonObject &o)
{
    BrightnessOffers offers;
    offers.fileUnit = o.value(QStringLiteral("file_unit")).toString();
    for (const QJsonValue &v : o.value(QStringLiteral("options")).toArray()) {
        const QJsonObject e = v.toObject();
        BrightnessOption option;
        option.unit = e.value(QStringLiteral("unit")).toString();
        option.fits = e.value(QStringLiteral("fits")).toString();
        option.scale = e.value(QStringLiteral("scale")).toDouble(1.0);
        if (!option.unit.isEmpty() && option.scale > 0.0 && std::isfinite(option.scale))
            offers.options.append(option);
    }
    return offers;
}

/// A unit from a FITS header or a backend product, read on screen: the micro
/// sign a header cannot hold ("uJy/beam km/s") is written as one, and the words a
/// pipeline wrote in capitals ("JY/BEAM", "KM/S", "JY/BEAM Hz" after the backend added
/// its own Hz) are put in the usual case ("Jy/beam", "km/s"). Only whole all-capital
/// words are touched, so a spelling with lower case in it (MJy, M_SUN, W/M2) keeps its
/// case; K and mK are left alone (a capital K is the kelvin), and so are MJY and MHZ,
/// which capitals cannot tell from the mega- and the milli- prefix (MJy/sr is megajansky).
/// The one-letter M and S (metre, second) are read as such only when the rest of the unit
/// is in capitals too: "M/S" is a pipeline's m/s, but the S of "S/m" may be siemens.
inline QString prettyUnit(QString unit)
{
    static const QHash<QString, QString> usual = {
        { QStringLiteral("JY"), QStringLiteral("Jy") },
        { QStringLiteral("UJY"), QStringLiteral("uJy") },
        { QStringLiteral("BEAM"), QStringLiteral("beam") },
        { QStringLiteral("PIXEL"), QStringLiteral("pixel") },
        { QStringLiteral("PIX"), QStringLiteral("pix") },
        { QStringLiteral("SR"), QStringLiteral("sr") },
        { QStringLiteral("KM"), QStringLiteral("km") },
        { QStringLiteral("HZ"), QStringLiteral("Hz") },
        { QStringLiteral("KHZ"), QStringLiteral("kHz") },
        { QStringLiteral("GHZ"), QStringLiteral("GHz") },
    };
    static const QRegularExpression lower(QStringLiteral("[a-z]"));
    static const QRegularExpression hertz(QStringLiteral("[kMG]?Hz"));
    // Hz and its prefixed forms are lower case in every spelling; they do not make a unit "mixed".
    QString withoutHertz = unit;
    withoutHertz.remove(hertz);
    const bool capitals = !withoutHertz.contains(lower);
    // Whole words only: M_SUN and W/M2 are not units this table spells.
    static const QRegularExpression word(QStringLiteral("(?<![A-Za-z_0-9])[A-Z]+(?![A-Za-z_0-9])"));
    QString out;
    qsizetype last = 0;
    for (auto it = word.globalMatch(unit); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        out += QStringView(unit).mid(last, m.capturedStart() - last);
        const QString w = m.captured();
        if (usual.contains(w))
            out += usual.value(w);
        else if (capitals && (w == QStringLiteral("M") || w == QStringLiteral("S")))
            out += w.toLower();
        else
            out += w;
        last = m.capturedEnd();
    }
    out += QStringView(unit).mid(last);
    unit = out;
    static const QRegularExpression micro(QStringLiteral("(?<![A-Za-z])u(?=(Jy|K)(?![A-Za-z]))"));
    return unit.replace(micro, QStringLiteral("µ"));
}

/// float32 pixels as an image route sends them, times the dataset's display scale
/// (issue #582), in place. The cube's routes take the scale as a parameter; the image
/// routes answer in the file's unit and the client applies it, one rounding in double.
/// A blank (NaN) stays blank; scale 1 touches nothing.
inline void scaleFloat32Pixels(QByteArray &pixels, double scale)
{
    if (scale == 1.0 || !(scale > 0.0) || !std::isfinite(scale))
        return;
    const qsizetype count = pixels.size() / static_cast<qsizetype>(sizeof(float));
    char *raw = pixels.data();   // detaches: the payload is the caller's own copy
    for (qsizetype i = 0; i < count; ++i) {
        float v;
        std::memcpy(&v, raw + i * sizeof(float), sizeof(float));
        v = static_cast<float>(static_cast<double>(v) * scale);
        std::memcpy(raw + i * sizeof(float), &v, sizeof(float));
    }
}

/// What the values shown are multiplied by when a layer goes from display scale @p oldScale to
/// @p newScale (each: file value x scale = value shown). 1 for a scale that is not a positive
/// number, so a bad one leaves the values alone.
inline double rescaleFactor(double oldScale, double newScale)
{
    if (!(oldScale > 0.0) || !std::isfinite(oldScale) || !(newScale > 0.0) || !std::isfinite(newScale))
        return 1.0;
    return newScale / oldScale;
}

/// Whether the layer a Show-as choice would act on can be converted (issue #882): the base image
/// always (its unit is the dataset's), another layer when it is a file whose header names a unit.
/// A map computed in the window has no file and no unit of its own to convert from.
inline bool layerConvertible(bool isBase, const QString &layerPath, const QString &fileUnit)
{
    return isBase || (!layerPath.isEmpty() && !fileUnit.trimmed().isEmpty());
}

/// The unit a layer's values are named in: the one chosen for it, else its file's own.
inline QString layerShownUnit(const QString &chosen, const QString &fileUnit)
{
    return chosen.isEmpty() ? fileUnit : chosen;
}

/// float pixels held by a layer of the image window (a plain buffer, not a route's payload),
/// times @p scale in place: a layer shown in another brightness unit holds its values in it,
/// as the base image does (scaleFloat32Pixels). A blank (NaN) stays blank.
inline void scaleFloats(float *values, qsizetype count, double scale)
{
    if (!values || scale == 1.0 || !(scale > 0.0) || !std::isfinite(scale))
        return;
    for (qsizetype i = 0; i < count; ++i)
        values[i] = static_cast<float>(static_cast<double>(values[i]) * scale);
}

/// Whether every finite value of @p values times @p scale still fits a float: a layer shown in
/// a much smaller unit (MJy/sr as µJy/sr) can overflow, and an infinity would replace data.
inline bool scaledValuesFit(const float *values, qsizetype count, double scale)
{
    if (!values || !(scale > 0.0) || !std::isfinite(scale))
        return false;
    double peak = 0.0;
    for (qsizetype i = 0; i < count; ++i)
        if (std::isfinite(values[i]))
            peak = std::max(peak, std::abs(static_cast<double>(values[i])));
    return peak * scale <= static_cast<double>(std::numeric_limits<float>::max());
}

/// @p out = the file's values @p file times @p scale (one rounding each). Scale 1 copies them
/// exactly, so a layer back in its own unit holds the file's values, not a product of factors.
inline void fillScaled(const float *file, float *out, qsizetype count, double scale)
{
    std::copy(file, file + count, out);
    scaleFloats(out, count, scale);
}

/// The metrics of POST /v1/products/image_quality that are brightnesses, in the file's
/// unit (the others are fractions, ratios and counts).
inline const QStringList &imageQualityBrightnessKeys()
{
    static const QStringList keys{ QStringLiteral("min"), QStringLiteral("max"),
                                   QStringLiteral("mean"), QStringLiteral("median"),
                                   QStringLiteral("robust_std") };
    return keys;
}

/// The image-quality metrics in the unit the window shows (issue #856): the
/// brightnesses times the dataset's display scale, as every other image route's
/// numbers are; fractions, the dynamic range (a ratio) and the striping metric are
/// unitless and stay. Scale 1 touches nothing.
inline void scaleImageQualityMetrics(QVariantMap &metrics, double scale)
{
    if (scale == 1.0 || !(scale > 0.0) || !std::isfinite(scale))
        return;
    for (const QString &key : imageQualityBrightnessKeys()) {
        auto it = metrics.find(key);
        if (it != metrics.end() && it->canConvert<double>())
            *it = it->toDouble() * scale;
    }
}

}   // namespace visivo::units
