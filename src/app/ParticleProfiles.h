#ifndef ParticleProfiles_h
#define ParticleProfiles_h

// ParticleProfiles.h
// Profiles (spherical, cylindrical, along an axis), phase diagrams and
// physical totals of a particle selection (issue #426), as POST
// /v1/catalogue/profile, /v1/catalogue/phase_diagram and /v1/catalogue/totals
// (and their task routes) take and answer them: the request fields, the parsed answers,
// and the text the dialog shows and saves. The filters and dataset come from
// the tabular query body BackendClient builds; these functions add the rest.
// Header-only and free of widgets so the unit tests reach it.

#include <QDir>
#include <QHash>
#include <QMultiHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QPointF>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QVector>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>

namespace visivo::profiles {

inline constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

/// Where the profile, or a phase diagram's radius, is measured from.
enum class CentreMode { ShrinkingSphere, Point, Target };

struct CentreChoice
{
    CentreMode mode{ CentreMode::ShrinkingSphere };
    std::array<double, 3> point{ kNaN, kNaN, kNaN };
    /// A row of another open catalogue (a SubFind group or subhalo).
    QString targetDatasetId;
    qint64 targetRow{ -1 };
    /// How the dialog names it: "subhalo 12 of fof_subhalo_tab_099".
    QString label;
    /// Where a Target is, as its catalogue lists it, for the dialog to show
    /// (the backend finds the row itself and does not read this); NaN: unknown.
    std::array<double, 3> targetPosition{ kNaN, kNaN, kNaN };
    /// The columns of the target's catalogue, for the radius units that read
    /// one of them (R_200, R_500; #597). Empty: not known.
    QStringList targetColumns;
    /// ShrinkingSphere: where the search starts and how large its first sphere
    /// is, to find the density peak near a known place (a movie following an
    /// object from output to output, #395). NaN: the backend's own start, the
    /// selection's centre of mass, and its largest distance from it.
    std::array<double, 3> start{ kNaN, kNaN, kNaN };
    double initialRadius{ kNaN };

    bool hasTargetPosition() const
    {
        return std::isfinite(targetPosition[0]) && std::isfinite(targetPosition[1])
                && std::isfinite(targetPosition[2]);
    }

    bool usable() const
    {
        switch (mode) {
        case CentreMode::ShrinkingSphere:
            return true;
        case CentreMode::Point:
            return std::isfinite(point[0]) && std::isfinite(point[1]) && std::isfinite(point[2]);
        case CentreMode::Target:
            return !targetDatasetId.isEmpty() && targetRow >= 0;
        }
        return false;
    }
};

/// The SubFind object a run was centred on (its catalogue and row); none for
/// any other centre. Kept apart for a run under way and for the result on show:
/// a result is only ever labelled by the run that made it.
struct ObjectIdentity
{
    QString catalogue;
    qint64 row{ -1 };

    static ObjectIdentity of(const CentreChoice &centre)
    {
        if (centre.mode != CentreMode::Target || centre.targetRow < 0)
            return {};
        return { centre.targetDatasetId, centre.targetRow };
    }
    bool is(const CentreChoice &target) const
    {
        return row >= 0 && catalogue == target.targetDatasetId && row == target.targetRow;
    }
};

/// What the Selection Diagnostics' Point (x, y, z) fields do for a centre
/// mode: typed into for Point, read-only and showing the target's position for
/// Target (when it is selected and has one), unused for the shrinking sphere.
struct PointFieldsState
{
    bool enabled{ false };
    bool readOnly{ false };
    /// What to write into the fields now; none: leave them as they are.
    std::optional<std::array<double, 3>> show;
};

inline PointFieldsState pointFieldsFor(CentreMode mode,
                                       const std::optional<CentreChoice> &target)
{
    PointFieldsState state;
    state.enabled = mode != CentreMode::ShrinkingSphere;
    state.readOnly = mode == CentreMode::Target;
    if (mode == CentreMode::Target && target && target->mode == CentreMode::Target
        && target->hasTargetPosition())
        state.show = target->targetPosition;
    return state;
}

inline QJsonObject centreJson(const CentreChoice &centre)
{
    switch (centre.mode) {
    case CentreMode::Point:
        return QJsonObject{ { QStringLiteral("mode"), QStringLiteral("point") },
                            { QStringLiteral("point"),
                              QJsonArray{ centre.point[0], centre.point[1], centre.point[2] } } };
    case CentreMode::Target:
        return QJsonObject{ { QStringLiteral("mode"), QStringLiteral("target") },
                            { QStringLiteral("target_dataset_id"), centre.targetDatasetId },
                            { QStringLiteral("target_row"), centre.targetRow } };
    case CentreMode::ShrinkingSphere:
        break;
    }
    QJsonObject object{ { QStringLiteral("mode"), QStringLiteral("shrinking_sphere") } };
    if (std::isfinite(centre.start[0]) && std::isfinite(centre.start[1])
        && std::isfinite(centre.start[2]))
        object.insert(QStringLiteral("start"),
                      QJsonArray{ centre.start[0], centre.start[1], centre.start[2] });
    if (std::isfinite(centre.initialRadius) && centre.initialRadius > 0.0)
        object.insert(QStringLiteral("initial_radius"), centre.initialRadius);
    return object;
}

// ── Profile ──────────────────────────────────────────────────────────────────

/// Spherical shells in r, cylindrical annuli in R (the distance from the
/// axis) or slabs in z (the signed height along it).
enum class Geometry { Spherical, Cylindrical, Axial };

inline QString geometryName(Geometry g)
{
    switch (g) {
    case Geometry::Cylindrical:
        return QStringLiteral("cylindrical");
    case Geometry::Axial:
        return QStringLiteral("axial");
    case Geometry::Spherical:
        break;
    }
    return QStringLiteral("spherical");
}

inline Geometry geometryFrom(const QString &name)
{
    if (name == QLatin1String("cylindrical"))
        return Geometry::Cylindrical;
    if (name == QLatin1String("axial"))
        return Geometry::Axial;
    return Geometry::Spherical;
}

struct ProfileRequest
{
    QString datasetId;
    CentreChoice centre;
    double rMin{ kNaN };   ///< NaN: the backend's default
    double rMax{ kNaN };
    int bins{ 32 };
    /// Profiled per shell besides the density: mass-weighted mean, σ and
    /// 16/50/84 percentiles of each.
    QStringList columns;
    /// The polar axis of the polar and azimuthal velocity components; none:
    /// the angular momentum of the central particles, as the backend picks.
    std::optional<std::array<double, 3>> axis;
    Geometry geometry{ Geometry::Spherical };
    /// Cylindrical: the slab z_min <= z < z_max (both or neither); axial: the
    /// range of the slabs (NaN: the backend's default).
    double zMin{ kNaN };
    double zMax{ kNaN };
    /// What rMin, rMax, zMin and zMax are measured in: "table" (the table's own
    /// length unit), "kpc" (physical), "r200" or "r500" (units of the target
    /// object's radius; #597). radiusReference: a length in table units that
    /// one "r200" / "r500" stands for, NaN to read it from the target's row.
    QString radiusUnit{ QStringLiteral("table") };
    double radiusReference{ kNaN };
};

/// Adds the profile's own fields to @p body, which already carries the
/// dataset and the filters.
inline void addProfileFields(QJsonObject &body, const ProfileRequest &req)
{
    body.remove(QStringLiteral("limit"));
    body.remove(QStringLiteral("offset"));
    body.insert(QStringLiteral("centre"), centreJson(req.centre));
    body.insert(QStringLiteral("bins"), std::clamp(req.bins, 4, 256));
    body.insert(QStringLiteral("columns"), QJsonArray::fromStringList(req.columns));
    // An axial profile has no inner radius: the backend refuses one.
    if (std::isfinite(req.rMin) && req.rMin > 0.0 && req.geometry != Geometry::Axial)
        body.insert(QStringLiteral("r_min"), req.rMin);
    if (std::isfinite(req.rMax) && req.rMax > 0.0)
        body.insert(QStringLiteral("r_max"), req.rMax);
    if (req.axis)
        body.insert(QStringLiteral("axis"),
                    QJsonArray{ (*req.axis)[0], (*req.axis)[1], (*req.axis)[2] });
    if (req.geometry != Geometry::Spherical) {
        body.insert(QStringLiteral("geometry"), geometryName(req.geometry));
        // The slab is both bounds or none.
        if (std::isfinite(req.zMin) && std::isfinite(req.zMax) && req.zMin < req.zMax) {
            body.insert(QStringLiteral("z_min"), req.zMin);
            body.insert(QStringLiteral("z_max"), req.zMax);
        }
    }
    if (req.radiusUnit != QLatin1String("table")) {
        body.insert(QStringLiteral("radius_unit"), req.radiusUnit);
        if (std::isfinite(req.radiusReference) && req.radiusReference > 0.0)
            body.insert(QStringLiteral("radius_reference"), req.radiusReference);
    }
}

struct ColumnProfile
{
    QString name;
    QVector<double> mean, std, p16, median, p84;
};

struct VelocityProfile
{
    bool present{ false };
    std::array<double, 3> centreVelocity{ kNaN, kNaN, kNaN };
    /// The polar axis the components were taken about.
    std::array<double, 3> axis{ kNaN, kNaN, kNaN };
    QString centreVelocityFrom;
    QVector<double> meanRadial, meanAzimuthal, sigmaR, sigmaTheta, sigmaPhi, sigma1d, beta;
    /// Cylindrical and axial profiles: the components about the axis (v_R,
    /// v_φ, v_z) instead of the spherical ones.
    bool cylindricalComponents{ false };
    QVector<double> meanCylindricalRadial, meanVertical, sigmaCylindricalR, sigmaZ;
};

/// The bin edges again in the unit the request asked for (physical kpc, R_200,
/// R_500; #597): profile.radius_axis. Absent for the table's own unit.
struct RadiusAxis
{
    bool present{ false };
    QString unit;     ///< "kpc", "R_200", "R_500"
    double factor{ kNaN };   ///< multiplies a table value
    QString note;
    QVector<double> lo, hi, mid, mean;
};

struct ProfileResult
{
    bool valid{ false };
    bool cancelled{ false };
    QString error;
    Geometry geometry{ Geometry::Spherical };
    /// The bins: r (spherical), R (cylindrical) or z (axial).
    QVector<double> rLo, rHi, rMid, rMean;
    QVector<bool> complete;
    /// `density` is empty for a cylinder without a slab and an axial profile
    /// without a radius limit (no volume to divide by).
    QVector<double> count, mass, density, enclosedMass;
    QVector<double> surfaceDensity;   ///< cylindrical
    QVector<double> linearDensity;    ///< axial
    /// The range of the bins (r, R or z).
    double rMin{ kNaN }, rMax{ kNaN }, completeRadius{ kNaN };
    qint64 selectedRows{ 0 };
    /// Below the first bin and past the last (inside r_min / below z_min,
    /// outside r_max / above z_max), in no bin.
    qint64 insideRMinCount{ 0 }, outsideRMaxCount{ 0 };
    /// Outside the slab (cylindrical) or the radius limit (axial), in no bin.
    qint64 outsideRegionCount{ 0 };
    /// Cylindrical: the slab, NaN without one; axial: the radius limit in
    /// zMin's place, NaN without one.
    double zMin{ kNaN }, zMax{ kNaN }, rLimit{ kNaN };
    /// Cylindrical and axial: the axis and where it comes from.
    std::array<double, 3> axisVector{ kNaN, kNaN, kNaN };
    QString axisFrom;
    QVector<ColumnProfile> columns;
    VelocityProfile velocity;
    std::array<double, 3> centre{ kNaN, kNaN, kNaN };
    QString centreMode;
    QJsonObject centreObject, units, provenance;
    RadiusAxis radiusAxis;

    /// The bins' mid points as the plot and the CSV state them: in the unit
    /// asked for when the backend gave one.
    const QVector<double> &shownMid() const { return radiusAxis.present ? radiusAxis.mid : rMid; }
};

namespace detail {

/// A JSON array of numbers with nulls (empty shells) as NaN.
inline QVector<double> numbers(const QJsonValue &value)
{
    QVector<double> out;
    const QJsonArray array = value.toArray();
    out.reserve(array.size());
    for (const QJsonValue &v : array)
        out.append(v.isDouble() ? v.toDouble() : kNaN);
    return out;
}

inline double number(const QJsonValue &value)
{
    return value.isDouble() ? value.toDouble() : kNaN;
}

inline std::array<double, 3> triple(const QJsonValue &value)
{
    const QVector<double> v = numbers(value);
    if (v.size() != 3)
        return { kNaN, kNaN, kNaN };
    return { v[0], v[1], v[2] };
}

inline QString text(const QJsonValue &value)
{
    if (value.isString())
        return value.toString();
    if (value.isObject())
        return QString::fromUtf8(QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
    if (value.isArray())
        return QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
    if (value.isDouble())
        return QString::number(value.toDouble(), 'g', 17);
    if (value.isBool())
        return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    return QString();
}

}   // namespace detail

inline ProfileResult parseProfile(const QJsonObject &object)
{
    ProfileResult out;
    out.valid = object.value(QStringLiteral("valid")).toBool(false);
    out.error = object.value(QStringLiteral("error")).toString();
    const QJsonObject p = object.value(QStringLiteral("profile")).toObject();
    out.geometry = geometryFrom(p.value(QStringLiteral("geometry")).toString());
    const bool axial = out.geometry == Geometry::Axial;
    const auto key = [axial](const char *suffix) {
        return QLatin1String(axial ? "z_" : "r_") + QLatin1String(suffix);
    };
    out.rLo = detail::numbers(p.value(key("lo")));
    out.rHi = detail::numbers(p.value(key("hi")));
    out.rMid = detail::numbers(p.value(key("mid")));
    out.rMean = detail::numbers(p.value(key("mean")));
    out.surfaceDensity = detail::numbers(p.value(QStringLiteral("surface_density")));
    out.linearDensity = detail::numbers(p.value(QStringLiteral("linear_density")));
    for (const QJsonValue &v : p.value(QStringLiteral("complete")).toArray())
        out.complete.append(v.toBool(false));
    out.count = detail::numbers(p.value(QStringLiteral("count")));
    out.mass = detail::numbers(p.value(QStringLiteral("mass")));
    out.density = detail::numbers(p.value(QStringLiteral("density")));
    out.enclosedMass = detail::numbers(p.value(QStringLiteral("enclosed_mass")));
    out.rMin = detail::number(p.value(key("min")));
    out.rMax = detail::number(p.value(key("max")));
    out.completeRadius = detail::number(p.value(QStringLiteral("complete_radius")));
    out.selectedRows = static_cast<qint64>(p.value(QStringLiteral("selected_rows")).toDouble(0));
    const auto countOf = [&p](const char *name) {
        return static_cast<qint64>(p.value(QLatin1String(name)).toObject()
                                           .value(QStringLiteral("count")).toDouble(0));
    };
    out.insideRMinCount = countOf(axial ? "below_z_min" : "inside_r_min");
    out.outsideRMaxCount = countOf(axial ? "above_z_max" : "outside_r_max");
    out.outsideRegionCount = countOf(axial ? "outside_r_limit" : "outside_z_range");
    if (axial) {
        out.rLimit = detail::number(p.value(QStringLiteral("r_limit")));
    } else {
        const QVector<double> slab = detail::numbers(p.value(QStringLiteral("z_range")));
        if (slab.size() == 2) {
            out.zMin = slab[0];
            out.zMax = slab[1];
        }
    }
    const QJsonObject axis = p.value(QStringLiteral("axis")).toObject();
    out.axisVector = detail::triple(axis.value(QStringLiteral("vector")));
    out.axisFrom = detail::text(axis.value(QStringLiteral("from")));
    const QJsonObject radiusAxis = p.value(QStringLiteral("radius_axis")).toObject();
    if (!radiusAxis.isEmpty()) {
        RadiusAxis &ra = out.radiusAxis;
        ra.unit = radiusAxis.value(QStringLiteral("unit")).toString();
        ra.factor = radiusAxis.value(QStringLiteral("factor")).toDouble(kNaN);
        ra.note = radiusAxis.value(QStringLiteral("note")).toString();
        ra.lo = detail::numbers(radiusAxis.value(key("lo")));
        ra.hi = detail::numbers(radiusAxis.value(key("hi")));
        ra.mid = detail::numbers(radiusAxis.value(key("mid")));
        ra.mean = detail::numbers(radiusAxis.value(key("mean")));
        // Edges that do not line up with the shells would be read against the
        // wrong shell: the table's own unit then, and the answer says why not.
        ra.present = !ra.unit.isEmpty() && ra.mid.size() == out.rMid.size()
                && ra.lo.size() == out.rMid.size() && ra.hi.size() == out.rMid.size();
    }
    const QJsonObject columns = p.value(QStringLiteral("columns")).toObject();
    for (auto it = columns.constBegin(); it != columns.constEnd(); ++it) {
        const QJsonObject c = it.value().toObject();
        ColumnProfile column;
        column.name = it.key();
        column.mean = detail::numbers(c.value(QStringLiteral("mean")));
        column.std = detail::numbers(c.value(QStringLiteral("std")));
        column.p16 = detail::numbers(c.value(QStringLiteral("p16")));
        column.median = detail::numbers(c.value(QStringLiteral("median")));
        column.p84 = detail::numbers(c.value(QStringLiteral("p84")));
        out.columns.append(column);
    }
    const QJsonValue velocity = p.value(QStringLiteral("velocity"));
    if (velocity.isObject()) {
        const QJsonObject v = velocity.toObject();
        VelocityProfile &vp = out.velocity;
        vp.present = true;
        vp.centreVelocity = detail::triple(v.value(QStringLiteral("centre_velocity")));
        vp.axis = detail::triple(v.value(QStringLiteral("axis")));
        vp.centreVelocityFrom = detail::text(v.value(QStringLiteral("centre_velocity_from")));
        vp.meanRadial = detail::numbers(v.value(QStringLiteral("mean_radial")));
        vp.meanAzimuthal = detail::numbers(v.value(QStringLiteral("mean_azimuthal")));
        vp.sigmaR = detail::numbers(v.value(QStringLiteral("sigma_r")));
        vp.sigmaTheta = detail::numbers(v.value(QStringLiteral("sigma_theta")));
        vp.sigmaPhi = detail::numbers(v.value(QStringLiteral("sigma_phi")));
        vp.sigma1d = detail::numbers(v.value(QStringLiteral("sigma_1d")));
        vp.beta = detail::numbers(v.value(QStringLiteral("beta")));
        vp.cylindricalComponents = v.contains(QStringLiteral("sigma_R"));
        vp.meanCylindricalRadial = detail::numbers(v.value(QStringLiteral("mean_cylindrical_radial")));
        vp.meanVertical = detail::numbers(v.value(QStringLiteral("mean_vertical")));
        vp.sigmaCylindricalR = detail::numbers(v.value(QStringLiteral("sigma_R")));
        vp.sigmaZ = detail::numbers(v.value(QStringLiteral("sigma_z")));
    }
    out.centreObject = object.value(QStringLiteral("centre")).toObject();
    out.centre = detail::triple(out.centreObject.value(QStringLiteral("centre")));
    out.centreMode = out.centreObject.value(QStringLiteral("mode")).toString();
    out.units = object.value(QStringLiteral("units")).toObject();
    out.provenance = object.value(QStringLiteral("provenance")).toObject();
    // A valid answer whose arrays disagree would be plotted shell against
    // the wrong shell: refused here instead.
    if (out.valid) {
        const qsizetype n = out.rMid.size();
        // A density without a volume to divide by is null (empty) for the
        // cylinder and the axis; a spherical profile always has one.
        const auto fits = [n](const QVector<double> &v, bool required) {
            return v.size() == n || (!required && v.isEmpty());
        };
        const bool consistent = n > 0 && out.rLo.size() == n && out.rHi.size() == n
                && fits(out.density, out.geometry == Geometry::Spherical)
                && out.count.size() == n && out.enclosedMass.size() == n
                && fits(out.surfaceDensity, out.geometry == Geometry::Cylindrical)
                && fits(out.linearDensity, out.geometry == Geometry::Axial);
        if (!consistent) {
            out.valid = false;
            out.error = QStringLiteral("The profile answer has shells of different lengths.");
        }
    }
    return out;
}

/// The unit of @p key ("radius", "mass", "density", "velocity") or of column
/// @p key under units.columns, as the table states it; empty when none.
inline QString unitOf(const QJsonObject &units, const QString &key)
{
    const QJsonValue direct = units.value(key);
    if (direct.isString())
        return direct.toString();
    return units.value(QStringLiteral("columns")).toObject().value(key).toString();
}

/// "radius [kpc/h]", or the name alone without a unit.
inline QString axisTitle(const QString &name, const QString &unit)
{
    // A pure ratio (the radial Mach number) has no bracket to show.
    const QString u = unit.trimmed() == QLatin1String("dimensionless") ? QString() : unit.trimmed();
    return u.isEmpty() ? name : QStringLiteral("%1 [%2]").arg(name, u);
}

inline QString csvNumber(double v)
{
    return std::isfinite(v) ? QString::number(v, 'g', 17) : QString();
}

/// Provenance as comment lines, the way the histogram's CSV starts.
inline QString provenanceComments(const QJsonObject &provenance, const QJsonObject &centre,
                                  const QJsonObject &units)
{
    QString out;
    const auto line = [&out](const QString &key, const QString &value) {
        QString v = value;
        v.replace(QLatin1Char('\n'), QLatin1Char(' '));
        out += QStringLiteral("# %1,%2\n").arg(key, v);
    };
    for (auto it = provenance.constBegin(); it != provenance.constEnd(); ++it)
        line(it.key(), detail::text(it.value()));
    line(QStringLiteral("centre"), detail::text(QJsonValue(centre)));
    line(QStringLiteral("units"), detail::text(QJsonValue(units)));
    return out;
}

/// "(0.12, -0.05, 0.99)"; empty for an axis with no finite component.
inline QString vectorText(const std::array<double, 3> &v)
{
    if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2]))
        return QString();
    return QStringLiteral("(%1, %2, %3)")
            .arg(v[0], 0, 'g', 4)
            .arg(v[1], 0, 'g', 4)
            .arg(v[2], 0, 'g', 4);
}

/// The length unit of the bins: the height along the axis for an axial
/// profile, the radius otherwise.
inline QString binUnit(const ProfileResult &r)
{
    // The unit the request asked for (physical kpc, R_200...), when it was one.
    if (r.radiusAxis.present)
        return r.radiusAxis.unit;
    if (r.geometry == Geometry::Axial) {
        const QString height = unitOf(r.units, QStringLiteral("height"));
        if (!height.isEmpty())
            return height;
    }
    return unitOf(r.units, QStringLiteral("radius"));
}

/// A density (volume, surface or linear) in physical units: the factor from the
/// table's value and the unit the backend names for it.
struct PhysicalDensity
{
    bool present{ false };
    double factor{ 1.0 };
    QString unit;   ///< "Msun/kpc^3" as the backend writes it
};

/// The density @p key ("density", "surface_density", "linear_density") in physical
/// units, offered only when the radius of the profile is physical kpc, so the two
/// axes agree. The factor is the backend's units.physical entry: the mass factor
/// over the length factor to the power of the dimension, which for a comoving
/// Gadget run in Hubble units is 1e10 h^2 / a^3 (Msun/kpc^3) from the snapshot's
/// own a and h. Absent when the reader declares no physical mass.
inline PhysicalDensity physicalDensity(const ProfileResult &r, const QString &key)
{
    PhysicalDensity out;
    if (!r.radiusAxis.present || r.radiusAxis.unit != QLatin1String("kpc"))
        return out;
    const QJsonObject entry = r.units.value(QStringLiteral("physical")).toObject()
                                      .value(key).toObject();
    const double factor = entry.value(QStringLiteral("factor")).toDouble(kNaN);
    const QString unit = entry.value(QStringLiteral("unit")).toString();
    if (!std::isfinite(factor) || !(factor > 0.0) || unit.isEmpty())
        return out;
    out.present = true;
    out.factor = factor;
    out.unit = unit;
    return out;
}

/// @p values times the factor of @p scale (NaN stays NaN).
inline QVector<double> scaledBy(QVector<double> values, const PhysicalDensity &scale)
{
    if (scale.present)
        for (double &v : values)
            v *= scale.factor;
    return values;
}

/// "kpc", "R_200" -> "r200": a unit as a column-name suffix.
inline QString radiusUnitTag(const QString &unit)
{
    QString tag = unit.toLower();
    tag.remove(QLatin1Char('_'));
    return tag;
}

inline QString profileCsv(const ProfileResult &r)
{
    QString out = provenanceComments(r.provenance, r.centreObject, r.units);
    out += QStringLiteral("# geometry,%1\n").arg(geometryName(r.geometry));
    if (r.radiusAxis.present) {
        out += QStringLiteral("# radius_axis_unit,%1\n").arg(r.radiusAxis.unit);
        out += QStringLiteral("# radius_axis_factor,%1 (a table value times it)\n")
                       .arg(csvNumber(r.radiusAxis.factor));
        out += QStringLiteral("# radius_axis_note,%1\n")
                       .arg(QString(r.radiusAxis.note).replace(QLatin1Char(','), QLatin1Char(';')));
    }
    if (r.geometry != Geometry::Spherical) {
        out += QStringLiteral("# axis,%1\n").arg(vectorText(r.axisVector).replace(',', ';'));
        out += QStringLiteral("# axis_from,%1\n").arg(QString(r.axisFrom).replace(',', ';'));
        if (r.geometry == Geometry::Cylindrical && std::isfinite(r.zMin))
            out += QStringLiteral("# slab_z,%1;%2\n").arg(csvNumber(r.zMin), csvNumber(r.zMax));
        if (r.geometry == Geometry::Axial && std::isfinite(r.rLimit))
            out += QStringLiteral("# r_limit,%1\n").arg(csvNumber(r.rLimit));
    }
    const VelocityProfile &v = r.velocity;
    if (v.present) {
        out += QStringLiteral("# velocity_axis,%1\n").arg(vectorText(v.axis).replace(',', ';'));
        out += QStringLiteral("# centre_velocity,%1\n")
                       .arg(vectorText(v.centreVelocity).replace(',', ';'));
        out += QStringLiteral("# velocities,peculiar (without the Hubble flow) relative to "
                              "the centre velocity\n");
    }
    // The densities again in physical units when the radius is physical: the
    // table-unit columns stay, the new ones come last, and a comment says the unit.
    const PhysicalDensity physVolume = physicalDensity(r, QStringLiteral("density"));
    const PhysicalDensity physSurface = physicalDensity(r, QStringLiteral("surface_density"));
    const PhysicalDensity physLinear = physicalDensity(r, QStringLiteral("linear_density"));
    const auto physComment = [&out](const char *column, const PhysicalDensity &p) {
        if (p.present)
            out += QStringLiteral("# %1_physical_unit,%2 (a table value times %3)\n")
                           .arg(QLatin1String(column), p.unit, csvNumber(p.factor));
    };
    physComment("density", physVolume);
    if (r.geometry == Geometry::Cylindrical)
        physComment("surface_density", physSurface);
    if (r.geometry == Geometry::Axial)
        physComment("linear_density", physLinear);
    const bool axial = r.geometry == Geometry::Axial;
    const QString b = axial ? QStringLiteral("z") : QStringLiteral("r");
    QStringList header{ b + QStringLiteral("_lo"), b + QStringLiteral("_hi"),
                        b + QStringLiteral("_mid"), b + QStringLiteral("_mean"),
                        QStringLiteral("complete"), QStringLiteral("count"),
                        QStringLiteral("mass"), QStringLiteral("density"),
                        QStringLiteral("enclosed_mass") };
    if (r.geometry == Geometry::Cylindrical)
        header << QStringLiteral("surface_density");
    if (axial)
        header << QStringLiteral("linear_density");
    for (const ColumnProfile &c : r.columns)
        for (const char *stat : { "mean", "std", "p16", "median", "p84" })
            header << QStringLiteral("%1_%2").arg(c.name, QLatin1String(stat));
    if (v.present && v.cylindricalComponents)
        header << QStringLiteral("mean_cylindrical_radial") << QStringLiteral("mean_azimuthal")
               << QStringLiteral("mean_vertical") << QStringLiteral("sigma_R")
               << QStringLiteral("sigma_phi") << QStringLiteral("sigma_z")
               << QStringLiteral("sigma_1d");
    else if (v.present)
        header << QStringLiteral("mean_radial") << QStringLiteral("mean_azimuthal")
               << QStringLiteral("sigma_r") << QStringLiteral("sigma_theta")
               << QStringLiteral("sigma_phi") << QStringLiteral("sigma_1d")
               << QStringLiteral("beta");
    // The edges again in the unit asked for, after every column a reader of
    // the table-unit file already knows: named for the unit (r_mid_kpc).
    const QString tag = r.radiusAxis.present ? radiusUnitTag(r.radiusAxis.unit) : QString();
    if (r.radiusAxis.present)
        for (const char *edge : { "lo", "hi", "mid", "mean" })
            header << QStringLiteral("%1_%2_%3").arg(b, QLatin1String(edge), tag);
    if (physVolume.present)
        header << QStringLiteral("density_physical");
    if (r.geometry == Geometry::Cylindrical && physSurface.present)
        header << QStringLiteral("surface_density_physical");
    if (axial && physLinear.present)
        header << QStringLiteral("linear_density_physical");
    out += header.join(QLatin1Char(',')) + QLatin1Char('\n');
    const auto at = [](const QVector<double> &values, qsizetype i) {
        return i < values.size() ? csvNumber(values[i]) : QString();
    };
    const QVector<double> volumeShown = scaledBy(r.density, physVolume);
    const QVector<double> surfaceShown = scaledBy(r.surfaceDensity, physSurface);
    const QVector<double> linearShown = scaledBy(r.linearDensity, physLinear);
    for (qsizetype i = 0; i < r.rMid.size(); ++i) {
        QStringList row{ at(r.rLo, i), at(r.rHi, i), at(r.rMid, i), at(r.rMean, i),
                         i < r.complete.size() && r.complete[i] ? QStringLiteral("1")
                                                                 : QStringLiteral("0"),
                         at(r.count, i), at(r.mass, i), at(r.density, i),
                         at(r.enclosedMass, i) };
        if (r.geometry == Geometry::Cylindrical)
            row << at(r.surfaceDensity, i);
        if (axial)
            row << at(r.linearDensity, i);
        for (const ColumnProfile &c : r.columns)
            row << at(c.mean, i) << at(c.std, i) << at(c.p16, i) << at(c.median, i)
                << at(c.p84, i);
        if (v.present && v.cylindricalComponents)
            row << at(v.meanCylindricalRadial, i) << at(v.meanAzimuthal, i)
                << at(v.meanVertical, i) << at(v.sigmaCylindricalR, i) << at(v.sigmaPhi, i)
                << at(v.sigmaZ, i) << at(v.sigma1d, i);
        else if (v.present)
            row << at(v.meanRadial, i) << at(v.meanAzimuthal, i) << at(v.sigmaR, i)
                << at(v.sigmaTheta, i) << at(v.sigmaPhi, i) << at(v.sigma1d, i)
                << at(v.beta, i);
        if (r.radiusAxis.present)
            row << at(r.radiusAxis.lo, i) << at(r.radiusAxis.hi, i) << at(r.radiusAxis.mid, i)
                << at(r.radiusAxis.mean, i);
        if (physVolume.present)
            row << at(volumeShown, i);
        if (r.geometry == Geometry::Cylindrical && physSurface.present)
            row << at(surfaceShown, i);
        if (axial && physLinear.present)
            row << at(linearShown, i);
        out += row.join(QLatin1Char(',')) + QLatin1Char('\n');
    }
    return out;
}

// ── Phase diagram ────────────────────────────────────────────────────────────

struct PhaseAxis
{
    QString field;
    bool log{ false };
    int bins{ 64 };
    double min{ kNaN };   ///< both or neither: the backend refuses one alone
    double max{ kNaN };
};

struct PhaseRequest
{
    QString datasetId;
    PhaseAxis x, y;
    QString weightField;   ///< empty: counts
    std::optional<CentreChoice> centre;
    /// Fractions of the binned weight the backend outlines, each with the
    /// faintest bin that holds it (diagram.contours); empty for none.
    QVector<double> contourFractions{ 0.5, 0.9, 0.99 };
    /// "fits" and/or "csv": the backend writes the histogram into the
    /// Workspace Exports in the same pass (#594), named @p exportBasename
    /// (empty: its default name).
    QStringList exportFormats;
    QString exportBasename;
};

/// The request of a diagram on show, asked again for the one file the user
/// wants saved: same axes, weight and centre, and an export of @p format only
/// (nothing is written until a Save asks for it; a basename already set stays).
inline PhaseRequest phaseRequestForExport(PhaseRequest shown, const QString &format)
{
    shown.exportFormats = { format };
    return shown;
}

/// "radius", "radial_velocity" and "mach_radial" are measured from a centre
/// (the last also needs the velocities, like radial_velocity, and sound_speed).
inline bool needsCentre(const QString &field)
{
    return field == QLatin1String("radius") || field == QLatin1String("radial_velocity")
            || field == QLatin1String("mach_radial");
}

/// The derived gas column the backend divides the radial velocity by (#598).
inline const QString &soundSpeedField()
{
    static const QString name = QStringLiteral("sound_speed");
    return name;
}

/// What a derived field is called where a person picks it; the field name for any other.
inline QString derivedLabel(const QString &field)
{
    if (field == QLatin1String("mach_radial"))
        return QStringLiteral("Radial Mach number v_r / c_s");
    return field;
}

/// The derived fields a profile can take as columns for a table with @p numericFields:
/// radial_velocity always, mach_radial only with a sound_speed column (the backend
/// refuses it otherwise).
inline QStringList derivedProfileColumns(const QStringList &numericFields)
{
    QStringList out{ QStringLiteral("radial_velocity") };
    if (numericFields.contains(soundSpeedField()))
        out << QStringLiteral("mach_radial");
    return out;
}

/// The phase diagram's axes: the table's columns, then radius and the radial derived fields.
inline QStringList phaseAxisFields(const QStringList &numericFields)
{
    return numericFields + QStringList{ QStringLiteral("radius") }
            + derivedProfileColumns(numericFields);
}

inline QJsonObject axisJson(const PhaseAxis &axis)
{
    QJsonObject o{ { QStringLiteral("field"), axis.field },
                   { QStringLiteral("scale"),
                     axis.log ? QStringLiteral("log") : QStringLiteral("linear") },
                   { QStringLiteral("bins"), std::clamp(axis.bins, 4, 512) } };
    if (std::isfinite(axis.min) && std::isfinite(axis.max) && axis.min < axis.max) {
        o.insert(QStringLiteral("min"), axis.min);
        o.insert(QStringLiteral("max"), axis.max);
    }
    return o;
}

inline void addPhaseFields(QJsonObject &body, const PhaseRequest &req)
{
    body.remove(QStringLiteral("limit"));
    body.remove(QStringLiteral("offset"));
    body.insert(QStringLiteral("x"), axisJson(req.x));
    body.insert(QStringLiteral("y"), axisJson(req.y));
    body.insert(QStringLiteral("weight_field"), req.weightField);
    if (req.centre && (needsCentre(req.x.field) || needsCentre(req.y.field)))
        body.insert(QStringLiteral("centre"), centreJson(*req.centre));
    QJsonArray fractions;
    for (const double f : req.contourFractions)
        fractions.append(f);
    body.insert(QStringLiteral("contour_fractions"), fractions);
    if (!req.exportFormats.isEmpty()) {
        body.insert(QStringLiteral("export_formats"),
                    QJsonArray::fromStringList(req.exportFormats));
        if (!req.exportBasename.trimmed().isEmpty())
            body.insert(QStringLiteral("export_basename"), req.exportBasename.trimmed());
    }
}

/// One contour of a phase diagram: the smallest set of bins holding
/// @p fraction of the binned weight. @p level is the weight of its faintest
/// bin, in the unit of the diagram's weights; ties are taken together, so
/// enclosedFraction >= fraction.
struct PhaseContour
{
    double fraction{ 0.0 };
    double level{ 0.0 };
    qint64 bins{ 0 };
    double enclosedWeight{ 0.0 };
    double enclosedFraction{ 0.0 };
};

/// A file the backend wrote into the Workspace Exports with the run.
struct PhaseExport
{
    QString format;     ///< "fits" or "csv"
    QString filename;   ///< its name in the Workspace Exports (what downloadExport takes)
    qint64 size{ 0 };
};

struct PhaseResult
{
    bool valid{ false };
    bool cancelled{ false };
    QString error;
    QVector<double> xEdges, yEdges;
    /// [x][y], as the backend indexes them.
    QVector<QVector<double>> counts, weights;
    qint64 selectedRows{ 0 }, binnedRows{ 0 }, outsideRows{ 0 }, droppedRows{ 0 };
    double selectedWeight{ 0.0 }, binnedWeight{ 0.0 }, outsideWeight{ 0.0 },
            droppedWeight{ 0.0 };
    qint64 invalidWeightRows{ 0 };
    QString xUnit, yUnit, weightUnit;
    QJsonObject centreObject, units, provenance;
    QVector<PhaseContour> contours;
    /// units.weight_physical: the factor from the stored weights to
    /// @p weightPhysicalUnit (M_sun for a mass); 1 and empty without one.
    double weightFactor{ 1.0 };
    QString weightPhysicalUnit;
    QVector<PhaseExport> exports;

    /// The export written in @p format, if the run asked for it. A copy: the
    /// list is replaced by every new result, and a caller that waits on a
    /// file picker must not hold a pointer into it.
    std::optional<PhaseExport> exportOf(const QString &format) const
    {
        for (const PhaseExport &e : exports)
            if (e.format == format)
                return e;
        return std::nullopt;
    }
};

inline PhaseResult parsePhase(const QJsonObject &object)
{
    PhaseResult out;
    out.valid = object.value(QStringLiteral("valid")).toBool(false);
    out.error = object.value(QStringLiteral("error")).toString();
    const QJsonObject d = object.value(QStringLiteral("diagram")).toObject();
    out.xEdges = detail::numbers(d.value(QStringLiteral("x_edges")));
    out.yEdges = detail::numbers(d.value(QStringLiteral("y_edges")));
    for (const QJsonValue &row : d.value(QStringLiteral("counts")).toArray())
        out.counts.append(detail::numbers(row));
    for (const QJsonValue &row : d.value(QStringLiteral("weights")).toArray())
        out.weights.append(detail::numbers(row));
    const auto rows = [&d](const char *key) {
        return static_cast<qint64>(d.value(QLatin1String(key)).toDouble(0));
    };
    const auto weight = [&d](const char *key) { return d.value(QLatin1String(key)).toDouble(0); };
    out.selectedRows = rows("selected_rows");
    out.binnedRows = rows("binned_rows");
    out.outsideRows = rows("outside_rows");
    out.droppedRows = rows("dropped_rows");
    out.invalidWeightRows = rows("invalid_weight_rows");
    out.selectedWeight = weight("selected_weight");
    out.binnedWeight = weight("binned_weight");
    out.outsideWeight = weight("outside_weight");
    out.droppedWeight = weight("dropped_weight");
    out.centreObject = object.value(QStringLiteral("centre")).toObject();
    out.units = object.value(QStringLiteral("units")).toObject();
    out.xUnit = out.units.value(QStringLiteral("x")).toString();
    out.yUnit = out.units.value(QStringLiteral("y")).toString();
    out.weightUnit = out.units.value(QStringLiteral("weight")).toString();
    out.provenance = object.value(QStringLiteral("provenance")).toObject();
    for (const QJsonValue &v : d.value(QStringLiteral("contours")).toArray()) {
        const QJsonObject c = v.toObject();
        PhaseContour contour;
        contour.fraction = c.value(QStringLiteral("fraction")).toDouble(kNaN);
        contour.level = c.value(QStringLiteral("level")).toDouble(kNaN);
        contour.bins = static_cast<qint64>(c.value(QStringLiteral("bins")).toDouble(0));
        contour.enclosedWeight = c.value(QStringLiteral("enclosed_weight")).toDouble(kNaN);
        contour.enclosedFraction = c.value(QStringLiteral("enclosed_fraction")).toDouble(kNaN);
        if (std::isfinite(contour.fraction) && std::isfinite(contour.level))
            out.contours.append(contour);
    }
    // weight_physical is null without a mass weight; a factor that is not
    // positive is no factor.
    const QJsonObject physical = out.units.value(QStringLiteral("weight_physical")).toObject();
    const double factor = physical.value(QStringLiteral("factor")).toDouble(kNaN);
    if (std::isfinite(factor) && factor > 0.0) {
        out.weightFactor = factor;
        out.weightPhysicalUnit = physical.value(QStringLiteral("unit")).toString();
    }
    for (const QJsonValue &v : object.value(QStringLiteral("exports")).toArray()) {
        const QJsonObject e = v.toObject();
        const QString name = e.value(QStringLiteral("workspace_filename")).toString();
        if (!name.isEmpty())
            out.exports.append({ e.value(QStringLiteral("format")).toString(), name,
                                 static_cast<qint64>(e.value(QStringLiteral("size")).toDouble(0)) });
    }
    if (out.valid) {
        const qsizetype nx = out.xEdges.size() - 1;
        const qsizetype ny = out.yEdges.size() - 1;
        bool consistent = nx > 0 && ny > 0 && out.counts.size() == nx
                && out.weights.size() == nx;
        for (qsizetype i = 0; consistent && i < nx; ++i)
            consistent = out.counts[i].size() == ny && out.weights[i].size() == ny;
        if (!consistent) {
            out.valid = false;
            out.error = QStringLiteral("The phase diagram's bins do not match its edges.");
        }
    }
    return out;
}

/// "1,234,567 selected: 1,200,000 binned, 30,000 outside the range,
/// 4,567 dropped (non-finite or ≤ 0 on a log axis)", plus the weights and
/// the rows with an invalid weight when weighted.
inline QString closureText(const PhaseResult &r, bool weighted)
{
    QString text = QStringLiteral("%L1 selected rows: %L2 binned, %L3 outside the range, "
                                  "%L4 dropped (non-finite, or ≤ 0 on a log axis)")
                           .arg(r.selectedRows)
                           .arg(r.binnedRows)
                           .arg(r.outsideRows)
                           .arg(r.droppedRows);
    if (weighted) {
        // In the physical unit when the backend gives the factor, as the figure shows it.
        const bool physical = !r.weightPhysicalUnit.isEmpty();
        const double f = physical ? r.weightFactor : 1.0;
        text += QStringLiteral(". Weight %1: %2 binned, %3 outside, %4 dropped")
                        .arg(r.selectedWeight * f, 0, 'g', 6)
                        .arg(r.binnedWeight * f, 0, 'g', 6)
                        .arg(r.outsideWeight * f, 0, 'g', 6)
                        .arg(r.droppedWeight * f, 0, 'g', 6);
        const QString unit = physical ? r.weightPhysicalUnit : r.weightUnit;
        if (!unit.isEmpty())
            text += QStringLiteral(" [%1]").arg(unit);
    }
    if (r.invalidWeightRows > 0)
        text += QStringLiteral(". %L1 rows have an invalid weight and carry none")
                        .arg(r.invalidWeightRows);
    return text + QLatin1Char('.');
}

/// The rows the totals do not account for: 0 when the answer closes. Rows
/// with an invalid weight are counted apart from the dropped ones.
inline qint64 closureGap(const PhaseResult &r)
{
    return r.selectedRows - r.binnedRows - r.outsideRows - r.droppedRows
            - r.invalidWeightRows;
}

inline QString phaseCsv(const PhaseResult &r, bool weighted)
{
    QString out = provenanceComments(r.provenance, r.centreObject, r.units);
    out += QStringLiteral("# closure,%1\n").arg(closureText(r, weighted).replace(',', ';'));
    out += QStringLiteral("x_lo,x_hi,y_lo,y_hi,count,weight\n");
    for (qsizetype i = 0; i + 1 < r.xEdges.size() && i < r.counts.size(); ++i)
        for (qsizetype j = 0; j + 1 < r.yEdges.size() && j < r.counts[i].size(); ++j)
            out += QStringList{ csvNumber(r.xEdges[i]), csvNumber(r.xEdges[i + 1]),
                                csvNumber(r.yEdges[j]), csvNumber(r.yEdges[j + 1]),
                                csvNumber(r.counts[i][j]),
                                csvNumber(j < r.weights.value(i).size() ? r.weights[i][j]
                                                                        : kNaN) }
                           .join(QLatin1Char(','))
                    + QLatin1Char('\n');
    return out;
}

// ── Phase diagram of all the gas in a snapshot (#594) ────────────────────────

/// What a snapshot's component offers for the one-click gas phase diagram
/// (density against temperature, mass-weighted, both axes logarithmic).
struct GasPhasePreset
{
    /// Some phase diagram of the gas is offered: the derived one (n_H or overdensity against
    /// temperature, `derivedAvailable`) or the stored-temperature one (`storedTemperatureAvailable`).
    bool available{ false };
    /// The derived diagram has its columns (density block, internal energy, mass).
    bool derivedAvailable{ false };
    /// Why the preset is not offered (empty when it is).
    QString unavailableReason;
    /// Why the derived diagram is not offered while the stored-temperature one is.
    QString derivedUnavailableReason;
    /// overdensity is a choice only when the gas component lists it (the
    /// snapshot states Omega_b and the run is comoving).
    bool overdensityAvailable{ false };
    QString overdensityReason;
    /// The snapshot stores its own temperature (the TEMP block, `temperature_block`): the
    /// simulation group's diagram uses it, in code units of density, counting particles (#707).
    bool storedTemperatureAvailable{ false };
};

/// Decides the preset from the format the backend read and its description
/// of the component (BackendCatalogueInfo::component): the particles of type
/// 0 of a Gadget snapshot, with n_h, temperature and mass among its columns.
inline GasPhasePreset gasPhasePreset(const QString &format, const QJsonObject &component)
{
    GasPhasePreset preset;
    const QString gasOnly = QStringLiteral("The phase diagram of all the gas is for the gas "
                                           "(type 0) of a Gadget snapshot.");
    if (format != QLatin1String("gadget") || component.isEmpty()
        || component.value(QStringLiteral("type")).toInt(-1) != 0
        || component.value(QStringLiteral("catalogue_kind")).toString()
                != QLatin1String("particles")) {
        preset.unavailableReason = gasOnly;
        return preset;
    }
    const QJsonObject derived = component.value(QStringLiteral("derived")).toObject();
    const QJsonArray columns = component.value(QStringLiteral("columns")).toArray();
    const bool hasMass = columns.contains(QStringLiteral("mass"));
    QStringList missing;
    if (!derived.contains(QStringLiteral("n_h")))
        missing << QStringLiteral("density (the Density block, for n_H)");
    if (!derived.contains(QStringLiteral("temperature")))
        missing << QStringLiteral("temperature (the InternalEnergy block)");
    if (!hasMass)
        missing << QStringLiteral("mass");
    // The group's diagram needs the stored blocks only (no internal energy, no mass): it is offered
    // whether or not the derived ones are.
    preset.storedTemperatureAvailable = columns.contains(QStringLiteral("temperature_block"))
            && columns.contains(QStringLiteral("rho"));
    if (!missing.isEmpty()) {
        const QString reason = QStringLiteral("This gas component has no %1.")
                                       .arg(missing.join(QStringLiteral(", ")));
        if (preset.storedTemperatureAvailable) {
            preset.available = true;
            preset.derivedUnavailableReason = reason;
        } else {
            preset.unavailableReason = reason;
        }
        return preset;
    }
    preset.available = true;
    preset.derivedAvailable = true;
    preset.overdensityAvailable = derived.contains(QStringLiteral("overdensity"));
    if (!preset.overdensityAvailable)
        preset.overdensityReason =
                QStringLiteral("The snapshot does not state the baryon density parameter "
                               "(OmegaBaryon) of a comoving run, so ρ / ⟨ρ_b⟩ is not defined; "
                               "n_H is.");
    return preset;
}

/// The request of the preset: x = n_h (or overdensity) and y = temperature,
/// both logarithmic, weighted by mass, over every gas particle.
inline PhaseRequest gasPhaseRequest(const QString &datasetId, bool overdensity)
{
    PhaseRequest req;
    req.datasetId = datasetId;
    req.x = { overdensity ? QStringLiteral("overdensity") : QStringLiteral("n_h"), true, 64 };
    req.y = { QStringLiteral("temperature"), true, 64 };
    req.weightField = QStringLiteral("mass");
    return req;
}

/// The simulation group's own phase diagram (#707): x the density block in code units, y the
/// temperature block the run stores (not derived from the internal energy), both logarithmic, one
/// count per particle, 500 bins over the data range.
inline PhaseRequest gasPhaseReferenceRequest(const QString &datasetId)
{
    PhaseRequest req;
    req.datasetId = datasetId;
    req.x = { QStringLiteral("rho"), true, 500 };
    req.y = { QStringLiteral("temperature_block"), true, 500 };
    req.weightField = QString();
    return req;
}

// ── The same run on another snapshot of a series (#601) ──────────────────────

/// A request asked again on the dataset @p datasetId: the same fields,
/// weights, centre mode, range and binning, nothing else changed.
inline ProfileRequest onDataset(ProfileRequest req, const QString &datasetId)
{
    req.datasetId = datasetId;
    return req;
}

inline PhaseRequest onDataset(PhaseRequest req, const QString &datasetId)
{
    req.datasetId = datasetId;
    return req;
}

/// Empty when a run centred as @p centre can be asked again on another output
/// of the series, otherwise why not. A SubFind target is a row of the
/// catalogue of the output it was picked in: its row in the next output's
/// catalogue is another object (or none), and no identity across outputs is
/// assumed. A point stays the point; the shrinking sphere finds its own centre.
inline QString rerunRefusal(const std::optional<CentreChoice> &centre)
{
    if (centre && centre->mode == CentreMode::Target)
        return QStringLiteral("The centre is a SubFind object of the output it was picked in: "
                              "it is not carried to another output, which has its own "
                              "catalogue. Choose the shrinking sphere or a point for the "
                              "centre, then run again.");
    return {};
}

/// What the dialog says about the centre of a rerun, so that a point kept
/// from the first output is not taken for one found in the next; empty for a
/// centre the backend finds itself.
inline QString rerunCentreNote(const std::optional<CentreChoice> &centre)
{
    if (centre && centre->mode == CentreMode::Point)
        return QStringLiteral("The centre is the same point as before, not the same object.");
    return {};
}

/// A unit as the axis shows it: cm^-3 as cm⁻³, Msun as M☉, and the backend's
/// "physical" qualifier set apart; a pure ratio has none.
inline QString unitDisplay(const QString &unit)
{
    QString u = unit.trimmed();
    if (u == QLatin1String("dimensionless"))
        return QString();
    if (u.endsWith(QLatin1String(" physical")))
        u = u.left(u.size() - 9) + QStringLiteral(", physical");
    u.replace(QStringLiteral("^-3"), QStringLiteral("⁻³"));
    u.replace(QStringLiteral("^-2"), QStringLiteral("⁻²"));
    u.replace(QStringLiteral("^-1"), QStringLiteral("⁻¹"));
    u.replace(QStringLiteral("^3"), QStringLiteral("³"));
    u.replace(QStringLiteral("^2"), QStringLiteral("²"));
    u.replace(QStringLiteral("Msun"), QStringLiteral("M☉"));
    return u;
}

/// The name an axis field is shown under: n_H and T for the gas preset, the
/// field's own name for any other.
inline QString phaseFieldLabel(const QString &field)
{
    if (field == QLatin1String("n_h"))
        return QStringLiteral("n_H");
    if (field == QLatin1String("overdensity"))
        return QStringLiteral("ρ / ⟨ρ_b⟩");
    if (field == QLatin1String("temperature"))
        return QStringLiteral("temperature");
    return derivedLabel(field);   // "Radial Mach number v_r / c_s", or the name
}

/// "n_H [cm⁻³, physical]" for a field and the unit the backend states.
inline QString phaseAxisTitle(const QString &field, const QString &unit)
{
    const QString u = unitDisplay(unit);
    const QString name = phaseFieldLabel(field);
    return u.isEmpty() ? name : QStringLiteral("%1 [%2]").arg(name, u);
}

/// The colour bar's title: the weight (or the count) per bin, in the
/// physical unit when the backend gives the factor to it.
inline QString colourBarTitle(const PhaseResult &r, const QString &weightField)
{
    if (weightField.isEmpty())
        return QStringLiteral("log10 particle count per bin");
    const QString unit = unitDisplay(r.weightPhysicalUnit.isEmpty() ? r.weightUnit
                                                                    : r.weightPhysicalUnit);
    return QStringLiteral("log10 Σ %1 per bin%2")
            .arg(weightField, unit.isEmpty() ? QString() : QStringLiteral(" [%1]").arg(unit));
}

/// Where h and a, which turn the stored comoving values to physical ones,
/// are named for the figure: "physical units, h = 0.6774, a = 0.25 (z = 3);
/// X_H = 0.76, Ω_b = 0.0486". Empty without conversions in the provenance
/// (a diagram of columns that need none).
inline QString conversionNote(const QJsonObject &provenance)
{
    const QJsonObject conv = provenance.value(QStringLiteral("conversions")).toObject();
    const auto number = [&conv](const char *key) {
        const QJsonValue v = conv.value(QLatin1String(key));
        return v.isDouble() ? QStringLiteral("%1").arg(v.toDouble(), 0, 'g', 5) : QString();
    };
    QStringList head, tail;
    if (const QString h = number("hubble_param"); !h.isEmpty())
        head << QStringLiteral("h = %1").arg(h);
    if (const QString a = number("scale_factor"); !a.isEmpty()) {
        const QString z = number("redshift");
        head << (z.isEmpty() ? QStringLiteral("a = %1").arg(a)
                             : QStringLiteral("a = %1 (z = %2)").arg(a, z));
    }
    if (const QString xh = number("hydrogen_mass_fraction"); !xh.isEmpty())
        tail << QStringLiteral("X_H = %1").arg(xh);
    if (const QString ob = number("omega_baryon"); !ob.isEmpty())
        tail << QStringLiteral("Ω_b = %1").arg(ob);
    if (head.isEmpty() && tail.isEmpty())
        return QString();
    QString text = QStringLiteral("physical units");
    if (!head.isEmpty())
        text += QStringLiteral(", ") + head.join(QStringLiteral(", "));
    if (!tail.isEmpty())
        text += QStringLiteral("; ") + tail.join(QStringLiteral(", "));
    return text;
}

/// "50 % of the mass" for a contour of a map weighted by @p weightField
/// ("50 % of Σ temperature" for any other weight).
inline QString contourLabel(const PhaseContour &c, const QString &weightField)
{
    return QStringLiteral("%1 % of %2")
            .arg(c.fraction * 100.0, 0, 'g', 4)
            .arg(weightField == QLatin1String("mass") ? QStringLiteral("the mass")
                                                      : QStringLiteral("Σ ") + weightField);
}

/// The outline of the bins holding at least @p level, as closed paths of bin
/// corners: (i, j) is the lower corner of bin [i][j], so a corner maps to an
/// edge value by x_edges[i], y_edges[j]. Exactly the set the backend counts
/// (a bin on the level is inside), drawn on the bin boundaries.
inline QVector<QVector<QPointF>> contourPaths(const QVector<QVector<double>> &weights,
                                              double level)
{
    QVector<QVector<QPointF>> paths;
    const qsizetype nx = weights.size();
    if (nx == 0 || !std::isfinite(level) || !(level > 0.0))
        return paths;
    const qsizetype ny = weights[0].size();
    const auto inside = [&](qsizetype i, qsizetype j) {
        return i >= 0 && i < nx && j >= 0 && j < ny && j < weights[i].size()
                && weights[i][j] >= level;
    };
    struct Edge
    {
        qint64 from, to;
        bool used;
    };
    const qint64 stride = ny + 1;
    const auto vertex = [stride](qsizetype i, qsizetype j) { return qint64(i) * stride + j; };
    // Directed so the enclosed bin is on the left: every outline is followed
    // the same way round, and two outlines touching at a corner stay apart.
    QVector<Edge> edges;
    QMultiHash<qint64, int> startingAt;
    const auto add = [&](qsizetype i0, qsizetype j0, qsizetype i1, qsizetype j1) {
        startingAt.insert(vertex(i0, j0), int(edges.size()));
        edges.append({ vertex(i0, j0), vertex(i1, j1), false });
    };
    for (qsizetype i = 0; i < nx; ++i)
        for (qsizetype j = 0; j < ny; ++j) {
            if (!inside(i, j))
                continue;
            if (!inside(i, j - 1))
                add(i, j, i + 1, j);
            if (!inside(i + 1, j))
                add(i + 1, j, i + 1, j + 1);
            if (!inside(i, j + 1))
                add(i + 1, j + 1, i, j + 1);
            if (!inside(i - 1, j))
                add(i, j + 1, i, j);
        }
    const auto corner = [stride](qint64 v) { return QPointF(double(v / stride), double(v % stride)); };
    for (int first = 0; first < edges.size(); ++first) {
        if (edges[first].used)
            continue;
        QVector<QPointF> path{ corner(edges[first].from) };
        int current = first;
        while (true) {
            edges[current].used = true;
            path.append(corner(edges[current].to));
            if (edges[current].to == edges[first].from)
                break;
            int next = -1;
            for (const int candidate : startingAt.values(edges[current].to))
                if (!edges[candidate].used) {
                    next = candidate;
                    break;
                }
            if (next < 0)
                break;
            current = next;
        }
        paths.append(path);
    }
    return paths;
}

// ── Physical totals ──────────────────────────────────────────────────────────

/// One total: `value` in physical units (empty when it cannot be given, with
/// `reason`), and as stored in the table's own units when the field exists.
/// A scalar has one component, a vector (velocity, momentum) three.
struct TotalsQuantity
{
    QString name;
    QVector<double> value;
    QString unit;
    bool hasStored{ false };
    QVector<double> storedValue;
    QString storedUnit;
    QString reason;
};

struct TotalsResult
{
    bool valid{ false };
    bool cancelled{ false };
    QString error;
    qint64 count{ 0 };
    qint64 selectedRows{ 0 }, withMass{ 0 }, withVelocity{ 0 }, withEnergy{ 0 };
    double massWithVelocity{ kNaN };
    QVector<TotalsQuantity> quantities;
    QJsonObject provenance;
};

/// The order the dialog lists them in (the backend's names).
inline const QStringList &totalsOrder()
{
    static const QStringList order{
        QStringLiteral("mass"), QStringLiteral("centre_of_mass_velocity"),
        QStringLiteral("momentum"), QStringLiteral("momentum_magnitude"),
        QStringLiteral("kinetic_energy"), QStringLiteral("kinetic_energy_com_frame"),
        QStringLiteral("velocity_dispersion_1d"), QStringLiteral("thermal_energy") };
    return order;
}

/// "Kinetic energy (centre-of-mass frame)" for kinetic_energy_com_frame.
inline QString totalsLabel(const QString &name)
{
    static const QHash<QString, QString> labels{
        { QStringLiteral("mass"), QStringLiteral("Mass") },
        { QStringLiteral("centre_of_mass_velocity"), QStringLiteral("Centre-of-mass velocity") },
        { QStringLiteral("momentum"), QStringLiteral("Momentum") },
        { QStringLiteral("momentum_magnitude"), QStringLiteral("|Momentum|") },
        { QStringLiteral("kinetic_energy"), QStringLiteral("Kinetic energy") },
        { QStringLiteral("kinetic_energy_com_frame"),
          QStringLiteral("Kinetic energy (centre-of-mass frame)") },
        { QStringLiteral("velocity_dispersion_1d"), QStringLiteral("Velocity dispersion (1-D)") },
        { QStringLiteral("thermal_energy"), QStringLiteral("Thermal energy") } };
    return labels.value(name, name);
}

namespace detail {

/// A number or an array of numbers, as one or three components.
inline QVector<double> components(const QJsonValue &value)
{
    if (value.isArray())
        return numbers(value);
    if (value.isDouble())
        return { value.toDouble() };
    return {};
}

}   // namespace detail

inline TotalsResult parseTotals(const QJsonObject &object)
{
    TotalsResult out;
    out.valid = object.value(QStringLiteral("valid")).toBool(false);
    out.error = object.value(QStringLiteral("error")).toString();
    const QJsonObject t = object.value(QStringLiteral("totals")).toObject();
    out.count = static_cast<qint64>(t.value(QStringLiteral("count")).toDouble(0));
    const QJsonObject rows = t.value(QStringLiteral("rows")).toObject();
    const auto rowsOf = [&rows](const char *name) {
        return static_cast<qint64>(rows.value(QLatin1String(name)).toDouble(0));
    };
    out.selectedRows = rowsOf("selected");
    out.withMass = rowsOf("with_mass");
    out.withVelocity = rowsOf("with_velocity");
    out.withEnergy = rowsOf("with_energy");
    out.massWithVelocity = detail::number(t.value(QStringLiteral("mass_with_velocity")));
    const QJsonObject quantities = t.value(QStringLiteral("quantities")).toObject();
    QStringList names = totalsOrder();
    for (auto it = quantities.constBegin(); it != quantities.constEnd(); ++it)
        if (!names.contains(it.key()))
            names << it.key();   // a total a newer backend adds
    for (const QString &name : names) {
        if (!quantities.contains(name))
            continue;
        const QJsonObject q = quantities.value(name).toObject();
        TotalsQuantity quantity;
        quantity.name = name;
        quantity.value = detail::components(q.value(QStringLiteral("value")));
        quantity.unit = q.value(QStringLiteral("unit")).toString();
        quantity.reason = q.value(QStringLiteral("reason")).toString();
        const QJsonValue stored = q.value(QStringLiteral("stored"));
        if (stored.isObject()) {
            quantity.hasStored = true;
            quantity.storedValue = detail::components(stored.toObject().value(QStringLiteral("value")));
            quantity.storedUnit = stored.toObject().value(QStringLiteral("unit")).toString();
        }
        out.quantities.append(quantity);
    }
    out.provenance = object.value(QStringLiteral("provenance")).toObject();
    return out;
}

/// "1.234e+10" or "(12.3, -4.5, 0.6)"; empty for no value.
inline QString componentsText(const QVector<double> &v, int precision = 6)
{
    QStringList parts;
    for (double x : v)
        parts << (std::isfinite(x) ? QString::number(x, 'g', precision) : QStringLiteral("—"));
    if (parts.size() == 1)
        return parts.front();
    return parts.isEmpty() ? QString()
                           : QStringLiteral("(%1)").arg(parts.join(QStringLiteral(", ")));
}

inline QString totalsCsv(const TotalsResult &r)
{
    QString out = provenanceComments(r.provenance, QJsonObject(), QJsonObject());
    out += QStringLiteral("# rows,selected %1; with_mass %2; with_velocity %3; with_energy %4\n")
                   .arg(r.selectedRows)
                   .arg(r.withMass)
                   .arg(r.withVelocity)
                   .arg(r.withEnergy);
    out += QStringLiteral("quantity,component,value,unit,stored_value,stored_unit,reason\n");
    for (const TotalsQuantity &q : r.quantities) {
        const qsizetype n = std::max(q.value.size(), q.storedValue.size());
        for (qsizetype i = 0; i < std::max<qsizetype>(n, 1); ++i) {
            QString reason = q.reason;
            reason.replace(QLatin1Char(','), QLatin1Char(';')).replace(QLatin1Char('\n'), QLatin1Char(' '));
            out += QStringList{ q.name,
                                n > 1 ? QString::number(i) : QString(),
                                i < q.value.size() ? csvNumber(q.value[i]) : QString(),
                                q.unit,
                                i < q.storedValue.size() ? csvNumber(q.storedValue[i]) : QString(),
                                q.storedUnit, reason }
                           .join(QLatin1Char(','))
                    + QLatin1Char('\n');
        }
    }
    return out;
}

// ── Radius units of a profile or an aperture (#597) ──────────────────────────

/// One entry of the "Radius in" choice: the unit the request names, how the
/// dialog calls it, and why it cannot be chosen now (empty when it can).
struct RadiusUnitChoice
{
    QString unit;    ///< "table", "kpc", "r200", "r500"
    QString label;
    QString unavailableReason;
    bool available() const { return unavailableReason.isEmpty(); }
};

/// The catalogue column a "r200" / "r500" unit is read from (the HDF5 SubFind
/// blocks Group_R_Crit200 and Group_R_Crit500; the legacy group_tab has
/// neither). The same names the backend reads.
inline QString radiusReferenceColumn(const QString &unit)
{
    return unit == QLatin1String("r200") ? QStringLiteral("group_r_crit200")
            : unit == QLatin1String("r500") ? QStringLiteral("r500")
                                            : QString();
}

/// The units a radius can be given in for a run centred as @p mode on @p
/// target (the SubFind target as the window gives it, when there is one), over
/// a table described by @p component (BackendCatalogueInfo::component; empty
/// when the caller does not know it: kpc is then left to the backend to refuse).
/// R_200 and R_500 are the radii of the target object: they are listed greyed,
/// with the reason, for any other centre and for a catalogue without the column.
inline QVector<RadiusUnitChoice> radiusUnitChoices(CentreMode mode,
                                                   const std::optional<CentreChoice> &target,
                                                   const QJsonObject &component,
                                                   bool allowTable = true)
{
    QVector<RadiusUnitChoice> out;
    if (allowTable)
        out.append({ QStringLiteral("table"), QStringLiteral("Table units"), QString() });
    RadiusUnitChoice kpc{ QStringLiteral("kpc"), QStringLiteral("Physical kpc"), QString() };
    if (!component.isEmpty()) {
        const QJsonObject physical = component.value(QStringLiteral("physical")).toObject();
        const QJsonObject x = physical.value(QStringLiteral("x")).toObject();
        if (x.value(QStringLiteral("unit")).toString() != QLatin1String("kpc")
            || !(x.value(QStringLiteral("factor")).toDouble(0.0) > 0.0))
            kpc.unavailableReason = QStringLiteral(
                    "This table does not declare its positions in kpc (a Gadget snapshot does).");
    }
    out.append(kpc);
    for (const char *name : { "r200", "r500" }) {
        const QString unit = QLatin1String(name);
        RadiusUnitChoice choice{ unit,
                                 unit == QLatin1String("r200") ? QStringLiteral("R_200 of the object")
                                                               : QStringLiteral("R_500 of the object"),
                                 QString() };
        const QString column = radiusReferenceColumn(unit);
        if (mode != CentreMode::Target) {
            choice.unavailableReason = QStringLiteral(
                    "The radius of an object is read from its catalogue row: choose a SubFind "
                    "target as the centre.");
        } else if (!target) {
            choice.unavailableReason = QStringLiteral(
                    "No SubFind target is selected: its catalogue row gives the radius.");
        } else if (!target->targetColumns.isEmpty()
                   && !target->targetColumns.contains(column, Qt::CaseInsensitive)) {
            choice.unavailableReason = QStringLiteral(
                    "The target's catalogue has no %1 column (an HDF5 SubFind catalogue has; "
                    "the legacy group_tab has neither R_200 nor R_500).").arg(column);
        }
        out.append(choice);
    }
    return out;
}

// ── Star formation of one object (#597) ──────────────────────────────────────

/// The Gadget particle types the star formation needs.
inline constexpr int kGasType = 0;
inline constexpr int kStarType = 4;

/// The reference of particle type @p type of the snapshot @p path names (any of
/// its types); empty when @p path is no Gadget type reference.
inline QString siblingReference(const QString &path, int type)
{
    const QString separator = QStringLiteral("::gadget-type=");
    const qsizetype at = path.lastIndexOf(separator);
    return at < 0 ? QString() : path.left(at) + separator + QString::number(type);
}

// ── Which gas belongs to a SubFind catalogue ─────────────────────────────────

/// How sure a catalogue and a snapshot are of being one output (or two).
enum class SnapshotIdentity { No, Unknown, Yes };

/// The number a Gadget file name ends in ("fof_subhalo_tab_010.hdf5",
/// "group_tab_148.0", "snap_148.0.hdf5"), the output the file is of; -1 when
/// the name has none.
inline int gadgetOutputNumber(const QString &fileName)
{
    static const QRegularExpression re(QStringLiteral(R"(_(\d{3,})(\.\d+)?(\.hdf5|\.h5)?$)"));
    const QRegularExpressionMatch m = re.match(fileName);
    return m.hasMatch() ? m.captured(1).toInt() : -1;
}

/// Whether the particle snapshot at @p snapshotPath (a file of it, or its
/// type reference) is the one the SubFind catalogue at @p cataloguePath was
/// written with, from where the files lie, as the backend looks for the
/// snapshot beside a catalogue (the catalogue's folder or the one above it;
/// a multi-file snapshot's folder is its "snapdir_NNN"): the same output
/// number and that folder. Another output number is another snapshot (No);
/// the same number somewhere else, or a name with no number, cannot be told
/// (Unknown: the headers say).
inline SnapshotIdentity snapshotOfCatalogue(const QString &cataloguePath,
                                            const QString &snapshotPath)
{
    const auto parentOf = [](const QString &path) {
        const qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
        return slash <= 0 ? QString() : path.left(slash);
    };
    const auto nameOf = [](const QString &path) {
        return path.mid(path.lastIndexOf(QLatin1Char('/')) + 1);
    };
    // A reference ("<file>::gadget-type=0") names its file.
    const auto fileOf = [](QString path) {
        const qsizetype at = path.lastIndexOf(QStringLiteral("::gadget-type="));
        if (at >= 0)
            path.truncate(at);
        return QDir::cleanPath(path);
    };
    const QString catalogue = fileOf(cataloguePath), snapshot = fileOf(snapshotPath);
    const int number = gadgetOutputNumber(nameOf(catalogue));
    const int snapshotNumber = gadgetOutputNumber(nameOf(snapshot));
    if (number < 0 || snapshotNumber < 0)
        return SnapshotIdentity::Unknown;
    if (number != snapshotNumber)
        return SnapshotIdentity::No;
    QString folder = parentOf(snapshot);
    const QString folderName = nameOf(folder);
    if (folderName.startsWith(QStringLiteral("snapdir_")) && folderName.mid(8).toInt() == number)
        folder = parentOf(folder);
    const QString catalogueFolder = parentOf(catalogue);
    if (folder.isEmpty() || catalogueFolder.isEmpty())
        return SnapshotIdentity::Unknown;
    return folder == catalogueFolder || folder == parentOf(catalogueFolder)
            ? SnapshotIdentity::Yes : SnapshotIdentity::Unknown;
}

/// What two headers say of being one output: every key both state must agree
/// (the time, the box and the cosmology, which the legacy group_tab takes from
/// the snapshot beside it); Unknown when they share none.
inline SnapshotIdentity snapshotHeadersAgree(const QJsonObject &a, const QJsonObject &b)
{
    bool compared = false;
    for (const QString &key : { QStringLiteral("scale_factor"), QStringLiteral("time"),
                                QStringLiteral("box_size"), QStringLiteral("hubble_param"),
                                QStringLiteral("omega0") }) {
        const double mine = a.value(key).toDouble(kNaN);
        const double theirs = b.value(key).toDouble(kNaN);
        if (!std::isfinite(mine) || !std::isfinite(theirs))
            continue;
        compared = true;
        if (std::abs(mine - theirs) > 1e-6 * std::max(std::abs(mine), std::abs(theirs)))
            return SnapshotIdentity::No;
    }
    return compared ? SnapshotIdentity::Yes : SnapshotIdentity::Unknown;
}

/// Whether a SubFind catalogue is of the snapshot a particle table was opened
/// from, given what the files' places and the headers say (see
/// snapshotOfCatalogue, snapshotHeadersAgree): the files decide when they can,
/// the headers when they cannot, and a doubt is a No. A region or a profile is
/// never centred on an object of another snapshot.
inline bool catalogueMatchesSnapshot(SnapshotIdentity files, SnapshotIdentity headers)
{
    if (files == SnapshotIdentity::Yes)
        return true;
    return files == SnapshotIdentity::Unknown && headers == SnapshotIdentity::Yes;
}

/// One open gas window, as seen from a SubFind catalogue.
struct GasWindowCandidate
{
    SnapshotIdentity identity{ SnapshotIdentity::Unknown };   ///< by where the files lie
    SnapshotIdentity header{ SnapshotIdentity::Unknown };     ///< by the headers
    double redshift{ kNaN };
};

struct GasWindowChoice
{
    int index{ -1 };   ///< into the candidates; -1 when none is chosen
    QString why;       ///< what to tell the user then
};

/// The gas window the catalogue's profiles and star formation are computed
/// from. The file the gas was opened from decides first; the headers only
/// when the files' places cannot, and then for a single window. Zero or
/// several windows is a refusal, never a pick.
inline GasWindowChoice chooseGasWindow(const QVector<GasWindowCandidate> &candidates)
{
    GasWindowChoice out;
    QVector<int> same, pool, sameHeader;
    double otherRedshift = kNaN;
    for (int i = 0; i < candidates.size(); ++i) {
        const GasWindowCandidate &c = candidates[i];
        if (c.identity == SnapshotIdentity::Yes) {
            same.append(i);
        } else if (c.identity == SnapshotIdentity::No || c.header == SnapshotIdentity::No) {
            if (!std::isfinite(otherRedshift))
                otherRedshift = c.redshift;
        } else {
            pool.append(i);
            if (c.header == SnapshotIdentity::Yes)
                sameHeader.append(i);
        }
    }
    if (same.size() == 1) {
        out.index = same.first();
    } else if (same.size() > 1) {
        out.why = QStringLiteral("Several windows of the gas of this snapshot are open: close "
                                 "all but the one to compute from.");
    } else if (sameHeader.size() == 1) {
        out.index = sameHeader.first();
    } else if (!pool.isEmpty() && sameHeader.isEmpty()) {
        // Nothing ties these tables to the catalogue: neither where their
        // files lie nor their headers. Not even a single one is taken.
        out.why = QStringLiteral("Which gas table belongs to this catalogue's snapshot cannot "
                                 "be told from where the files lie or from the headers: open "
                                 "the gas of that snapshot (File > Open, component gas).");
    } else if (!pool.isEmpty()) {
        out.why = QStringLiteral("Several gas tables are open and which of them is of this "
                                 "catalogue's snapshot cannot be told from where the files lie "
                                 "or from their headers: close the others.");
    } else if (!candidates.isEmpty()) {
        out.why = std::isfinite(otherRedshift)
                ? QStringLiteral("The gas open in this session is of another snapshot "
                                 "(z = %1): open the gas of the snapshot this catalogue "
                                 "belongs to (File > Open, component gas).")
                          .arg(otherRedshift, 0, 'g', 4)
                : QStringLiteral("The gas open in this session is of another snapshot: open the "
                                 "gas of the snapshot this catalogue belongs to (File > Open, "
                                 "component gas).");
    } else {
        out.why = QStringLiteral("Open the gas of the snapshot this catalogue belongs to "
                                 "(File > Open, component gas): the profiles and star formation "
                                 "are computed from its particles.");
    }
    return out;
}

/// Whether the star formation can be computed from the dataset a dialog is on.
struct StarFormationAvailability
{
    bool available{ false };
    QString reason;   ///< why not (empty when available)
    int ownType{ -1 };   ///< 0 gas or 4 stars when available
};

/// The dialog's own dataset must be the gas or the stars of a Gadget snapshot
/// (not a SubFind catalogue) that opened from a reference the other type can
/// be derived from, with the block the half of the work it holds needs: the
/// gas its SFR, the stars their AGE. The other type is found in the session
/// or opened by the backend when the run starts.
inline StarFormationAvailability starFormationAvailability(const QString &format,
                                                           const QString &path,
                                                           const QJsonObject &component)
{
    StarFormationAvailability out;
    if (component.isEmpty() || path.isEmpty()) {
        out.reason = QStringLiteral("Open the gas or the stars of a Gadget snapshot and use "
                                    "this dialog from its window.");
        return out;
    }
    const int type = component.value(QStringLiteral("type")).toInt(-1);
    if (format != QLatin1String("gadget")
        || component.value(QStringLiteral("catalogue_kind")).toString()
                != QLatin1String("particles")
        || (type != kGasType && type != kStarType)) {
        out.reason = QStringLiteral("The star formation is computed from the gas (type 0) and "
                                    "the stars (type 4) of a Gadget snapshot.");
        return out;
    }
    if (siblingReference(path, type == kGasType ? kStarType : kGasType).isEmpty()) {
        out.reason = QStringLiteral("The gas and the stars of this snapshot cannot be told "
                                    "from the way it was opened: open it again with File > Open.");
        return out;
    }
    const QJsonArray columns = component.value(QStringLiteral("columns")).toArray();
    const QString needed = type == kGasType ? QStringLiteral("sfr") : QStringLiteral("age");
    if (!columns.contains(needed)) {
        out.reason = type == kGasType
                ? QStringLiteral("This gas has no star formation rate (the SFR block).")
                : QStringLiteral("These stars have no formation time (the AGE block).");
        return out;
    }
    out.available = true;
    out.ownType = type;
    return out;
}

struct StarFormationRequest
{
    QString gasDatasetId, starDatasetId;
    /// A point or a SubFind target; no centre is searched.
    CentreChoice centre;
    double aperture{ kNaN };
    QString radiusUnit{ QStringLiteral("kpc") };
    double radiusReference{ kNaN };
    double binWidthMyr{ 100.0 };
    QStringList exportFormats;   ///< "fits" and/or "csv", written into the Workspace Exports
    QString exportBasename;
};

/// The body of POST /v1/catalogue/star_formation and /v1/tasks/star_formation.
inline QJsonObject starFormationBody(const StarFormationRequest &req)
{
    QJsonObject body{ { QStringLiteral("gas_dataset_id"), req.gasDatasetId },
                      { QStringLiteral("star_dataset_id"), req.starDatasetId },
                      { QStringLiteral("centre"), centreJson(req.centre) },
                      { QStringLiteral("aperture"), req.aperture },
                      { QStringLiteral("radius_unit"), req.radiusUnit },
                      { QStringLiteral("bin_width_myr"), req.binWidthMyr } };
    if (std::isfinite(req.radiusReference) && req.radiusReference > 0.0)
        body.insert(QStringLiteral("radius_reference"), req.radiusReference);
    if (!req.exportFormats.isEmpty()) {
        body.insert(QStringLiteral("export_formats"), QJsonArray::fromStringList(req.exportFormats));
        if (!req.exportBasename.isEmpty())
            body.insert(QStringLiteral("export_basename"), req.exportBasename);
    }
    return body;
}

/// Why a request cannot go out, empty when it can: the dialog says it before
/// the backend is asked.
inline QString starFormationRefusal(const StarFormationRequest &req)
{
    if (req.centre.mode == CentreMode::ShrinkingSphere || !req.centre.usable())
        return QStringLiteral("The centre is a point or a SubFind target: the aperture belongs "
                              "to an object already found.");
    if (!(std::isfinite(req.aperture) && req.aperture > 0.0))
        return QStringLiteral("The aperture radius must be positive.");
    if (!(std::isfinite(req.binWidthMyr) && req.binWidthMyr > 0.0))
        return QStringLiteral("The bin width must be positive.");
    if ((req.radiusUnit == QLatin1String("r200") || req.radiusUnit == QLatin1String("r500"))
        && req.centre.mode != CentreMode::Target && !(req.radiusReference > 0.0))
        return QStringLiteral("The radius of an object is read from its catalogue row: choose "
                              "a SubFind target as the centre.");
    return {};
}

/// The instantaneous rate of the gas inside the aperture.
struct StarFormationRate
{
    bool present{ false };
    double sfrMsunYr{ kNaN };
    qint64 gasRows{ 0 }, starFormingRows{ 0 }, invalidSfrRows{ 0 };
    double gasMassMsun{ kNaN }, starFormingGasMassMsun{ kNaN };
};

/// The mass formed per bin of lookback time.
struct StarFormationHistory
{
    bool present{ false };
    double binWidthMyr{ kNaN };
    QVector<double> lookbackEdgesMyr, cosmicEdgesMyr, widthMyr, massMsun, sfrMsunYr, count,
            cumulativeMassMsun;
    qint64 selectedRows{ 0 }, binnedRows{ 0 }, invalidAgeRows{ 0 }, invalidMassRows{ 0 };
    double binnedMassMsun{ kNaN }, snapshotCosmicTimeMyr{ kNaN };
    QString massField, massDefinition;
};

struct StarFormationResult
{
    bool valid{ false };
    bool cancelled{ false };
    QString error;
    QJsonObject centreObject, aperture, cosmology, units, provenance;
    StarFormationRate rate;
    StarFormationHistory history;
    QVector<PhaseExport> exports;

    std::optional<PhaseExport> exportOf(const QString &format) const
    {
        for (const PhaseExport &e : exports)
            if (e.format == format)
                return e;
        return std::nullopt;
    }
};

inline StarFormationResult parseStarFormation(const QJsonObject &object)
{
    StarFormationResult out;
    out.valid = object.value(QStringLiteral("valid")).toBool(false);
    out.error = object.value(QStringLiteral("error")).toString();
    out.centreObject = object.value(QStringLiteral("centre")).toObject();
    out.aperture = object.value(QStringLiteral("aperture")).toObject();
    out.cosmology = object.value(QStringLiteral("cosmology")).toObject();
    out.units = object.value(QStringLiteral("units")).toObject();
    out.provenance = object.value(QStringLiteral("provenance")).toObject();
    const auto count = [](const QJsonObject &o, const char *key) {
        return static_cast<qint64>(o.value(QLatin1String(key)).toDouble(0));
    };
    const QJsonValue sfr = object.value(QStringLiteral("sfr"));
    if (sfr.isObject()) {
        const QJsonObject s = sfr.toObject();
        StarFormationRate &r = out.rate;
        r.present = true;
        r.sfrMsunYr = s.value(QStringLiteral("sfr_msun_yr")).toDouble(kNaN);
        r.gasRows = count(s, "gas_rows");
        r.starFormingRows = count(s, "star_forming_rows");
        r.invalidSfrRows = count(s, "invalid_sfr_rows");
        r.gasMassMsun = s.value(QStringLiteral("gas_mass_msun")).toDouble(kNaN);
        r.starFormingGasMassMsun =
                s.value(QStringLiteral("star_forming_gas_mass_msun")).toDouble(kNaN);
    }
    const QJsonValue history = object.value(QStringLiteral("history"));
    if (history.isObject()) {
        const QJsonObject h = history.toObject();
        StarFormationHistory &s = out.history;
        s.present = true;
        s.binWidthMyr = h.value(QStringLiteral("bin_width_myr")).toDouble(kNaN);
        s.lookbackEdgesMyr = detail::numbers(h.value(QStringLiteral("lookback_edges_myr")));
        s.cosmicEdgesMyr = detail::numbers(h.value(QStringLiteral("cosmic_edges_myr")));
        s.widthMyr = detail::numbers(h.value(QStringLiteral("width_myr")));
        s.massMsun = detail::numbers(h.value(QStringLiteral("mass_msun")));
        s.sfrMsunYr = detail::numbers(h.value(QStringLiteral("sfr_msun_yr")));
        s.count = detail::numbers(h.value(QStringLiteral("count")));
        s.cumulativeMassMsun = detail::numbers(h.value(QStringLiteral("cumulative_mass_msun")));
        s.selectedRows = count(h, "selected_rows");
        s.binnedRows = count(h, "binned_rows");
        s.invalidAgeRows = count(h, "invalid_age_rows");
        s.invalidMassRows = count(h, "invalid_mass_rows");
        s.binnedMassMsun = h.value(QStringLiteral("binned_mass_msun")).toDouble(kNaN);
        s.snapshotCosmicTimeMyr =
                h.value(QStringLiteral("snapshot_cosmic_time_myr")).toDouble(kNaN);
        s.massField = h.value(QStringLiteral("mass_field")).toString();
        s.massDefinition = h.value(QStringLiteral("mass_definition")).toString();
    }
    for (const QJsonValue &v : object.value(QStringLiteral("exports")).toArray()) {
        const QJsonObject e = v.toObject();
        const QString name = e.value(QStringLiteral("workspace_filename")).toString();
        if (!name.isEmpty())
            out.exports.append({ e.value(QStringLiteral("format")).toString(), name,
                                 static_cast<qint64>(e.value(QStringLiteral("size")).toDouble(0)) });
    }
    // Bins whose arrays disagree would be drawn against the wrong time.
    if (out.valid && out.history.present) {
        const StarFormationHistory &h = out.history;
        const qsizetype n = h.massMsun.size();
        const bool consistent = n > 0 && h.lookbackEdgesMyr.size() == n + 1
                && h.cosmicEdgesMyr.size() == n + 1 && h.sfrMsunYr.size() == n
                && h.widthMyr.size() == n && h.count.size() == n
                && h.cumulativeMassMsun.size() == n;
        if (!consistent) {
            out.valid = false;
            out.error = QStringLiteral("The star formation history has bins of different lengths.");
        }
    }
    if (out.valid && !out.rate.present && !out.history.present) {
        out.valid = false;
        out.error = QStringLiteral("The answer holds neither a rate nor a history.");
    }
    return out;
}

/// The columns of the history table, as the backend's FITS and CSV name them.
struct HistoryColumn
{
    const char *name;
    const char *unit;
    const char *what;
};

inline const QVector<HistoryColumn> &historyColumns()
{
    static const QVector<HistoryColumn> columns{
        { "lookback_lo", "Myr", "lookback time from the snapshot, start of the bin" },
        { "lookback_hi", "Myr", "lookback time from the snapshot, end of the bin" },
        { "cosmic_lo", "Myr", "cosmic time at the start of the bin (Big Bang = 0)" },
        { "cosmic_hi", "Myr", "cosmic time at the end of the bin" },
        { "mass_formed", "Msun", "mass formed in the bin" },
        { "sfr", "Msun/yr", "mass formed over the bin's width" },
        { "count", "", "stars formed in the bin" },
        { "cumulative_mass", "Msun", "mass formed from the Big Bang to the end of the bin" } };
    return columns;
}

/// The history as a CSV of the backend's own layout (`#` lines, the units of
/// each column, a header, one row per bin): for a result whose run wrote no
/// CSV export, so a Save never needs another pass over the stars.
inline QString starFormationCsv(const StarFormationResult &r)
{
    const auto oneLine = [](QString text) {
        text.replace(QLatin1Char('\n'), QLatin1Char(' '));
        return text;
    };
    QString out = provenanceComments(r.provenance, r.centreObject, r.units);
    out += QStringLiteral("# aperture,%1\n").arg(oneLine(detail::text(QJsonValue(r.aperture))));
    out += QStringLiteral("# cosmology,%1\n").arg(oneLine(detail::text(QJsonValue(r.cosmology))));
    const StarFormationHistory &h = r.history;
    out += QStringLiteral("# mass,%1: %2\n")
                   .arg(h.massField, oneLine(h.massDefinition).replace(QLatin1Char(','), QLatin1Char(';')));
    QStringList names;
    for (const HistoryColumn &c : historyColumns()) {
        out += QStringLiteral("# %1 [%2]: %3\n")
                       .arg(QLatin1String(c.name),
                            *c.unit ? QLatin1String(c.unit) : QLatin1String("count"),
                            QLatin1String(c.what));
        names << QLatin1String(c.name);
    }
    out += names.join(QLatin1Char(',')) + QLatin1Char('\n');
    const auto at = [](const QVector<double> &v, qsizetype i) {
        return i < v.size() ? csvNumber(v[i]) : QString();
    };
    const qsizetype n = h.massMsun.size();
    for (qsizetype i = 0; i < n; ++i) {
        // Cosmic time runs forward: the bin that starts at lookback_hi starts at cosmic_lo.
        const QStringList row{ at(h.lookbackEdgesMyr, i), at(h.lookbackEdgesMyr, i + 1),
                               at(h.cosmicEdgesMyr, i + 1), at(h.cosmicEdgesMyr, i),
                               at(h.massMsun, i), at(h.sfrMsunYr, i),
                               QString::number(static_cast<qint64>(h.count.value(i))),
                               at(h.cumulativeMassMsun, i) };
        out += row.join(QLatin1Char(',')) + QLatin1Char('\n');
    }
    return out;
}

/// What the summary line says of the answer: the rate, the aperture, the
/// history's closure and the mass it sums, so the number is never read without
/// its definition.
inline QString starFormationSummary(const StarFormationResult &r)
{
    QStringList parts;
    const QString unit = r.aperture.value(QStringLiteral("unit")).toString();
    const double radius = r.aperture.value(QStringLiteral("radius")).toDouble(kNaN);
    QString aperture = QStringLiteral("Aperture %1 %2").arg(radius, 0, 'g', 6).arg(unit);
    const double kpc = r.aperture.value(QStringLiteral("radius_kpc")).toDouble(kNaN);
    if (std::isfinite(kpc) && unit != QLatin1String("kpc"))
        aperture += QStringLiteral(" (%1 kpc)").arg(kpc, 0, 'g', 6);
    parts << aperture;
    if (r.rate.present)
        parts << QStringLiteral("instantaneous SFR %1 M☉/yr (%L2 gas particles, %L3 star-forming)")
                         .arg(r.rate.sfrMsunYr, 0, 'g', 6)
                         .arg(r.rate.gasRows)
                         .arg(r.rate.starFormingRows);
    if (r.history.present) {
        const StarFormationHistory &h = r.history;
        QString text = QStringLiteral("%L1 stars in the aperture: %L2 in %3 bins of %4 Myr")
                               .arg(h.selectedRows)
                               .arg(h.binnedRows)
                               .arg(h.massMsun.size())
                               .arg(h.binWidthMyr, 0, 'g', 6);
        if (h.invalidAgeRows > 0 || h.invalidMassRows > 0)
            text += QStringLiteral(", %L1 left out for no valid formation time and %L2 for no "
                                   "valid mass")
                            .arg(h.invalidAgeRows)
                            .arg(h.invalidMassRows);
        text += QStringLiteral("; total formed %1 M☉").arg(h.binnedMassMsun, 0, 'g', 6);
        parts << text;
        if (!h.massDefinition.isEmpty())
            parts << QStringLiteral("mass: %1").arg(h.massDefinition);
    }
    const QJsonObject c = r.cosmology;
    if (!c.isEmpty())
        parts << QStringLiteral("cosmology of the snapshot: Ω0 = %1, ΩΛ = %2, h = %3")
                         .arg(c.value(QStringLiteral("omega0")).toDouble(kNaN), 0, 'g', 5)
                         .arg(c.value(QStringLiteral("omega_lambda")).toDouble(kNaN), 0, 'g', 5)
                         .arg(c.value(QStringLiteral("hubble_param")).toDouble(kNaN), 0, 'g', 5);
    return parts.join(QStringLiteral(". ")) + QLatin1Char('.');
}

}   // namespace visivo::profiles

#endif   // ParticleProfiles_h
