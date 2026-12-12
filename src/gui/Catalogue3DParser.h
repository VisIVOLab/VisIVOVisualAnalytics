#ifndef Catalogue3DParser_h
#define Catalogue3DParser_h

#include <QHash>
#include <QMap>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantList>

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <vector>

struct Catalogue3DFieldInfo
{
    QString name;
    QString type;
};

// How a source's radial distance is derived from its redshift (R-14). The default
// places sources at their real-space best estimate; RedshiftSpace places them at
// the naive Hubble distance cz/H0 (redshift-space). When a source has an
// INDEPENDENT real-space distance, its displacement between the two modes is the
// line-of-sight peculiar velocity (the RSD); for a redshift-only source the two
// modes differ merely by cz/H0 − comoving D_C(z), which is not a peculiar velocity.
enum class CatalogueDistanceMode
{
    Comoving,        // real-space best estimate (measured/model comoving distance)
    RedshiftSpace,   // naive cz/H0 Hubble distance from redshift alone
};

struct Catalogue3DSchema
{
    QStringList headers;
    std::vector<Catalogue3DFieldInfo> fields;
    QString raFieldName;
    QString decFieldName;
    // Cartesian (3-D) catalogues (.speck / XYZ Mpc): positions are these fields,
    // not RA/Dec + distance. When set (and RA/Dec absent) the parser is Cartesian.
    QString xFieldName;
    QString yFieldName;
    QString zFieldName;
    // Galactic catalogues (the VLKB's tables) carry l/b instead of RA/Dec. They
    // are read in that frame and placed through it; there is no RA/Dec column.
    QString glonFieldName;
    QString glatFieldName;

    // Runtime display choice (R-14): how redshift → radial distance is derived.
    // Carried on the schema (not a call-site param) so every entryDistanceMpc()
    // consumer — scene, hover readout, table, shells — stays mutually consistent.
    CatalogueDistanceMode distanceMode{ CatalogueDistanceMode::Comoving };
    // H0 (km/s/Mpc) of the cosmology the window applied, for the redshift-space
    // distance cz/H0 (issue #260). It used to be Planck18's 67.66 whatever the
    // model, so WMAP9 (69.32) placed redshift-space sources 2.5 % too far.
    double hubbleH0{ 67.66 };

    bool isCartesian() const
    {
        return (raFieldName.isEmpty() || decFieldName.isEmpty())
                && !xFieldName.isEmpty() && !yFieldName.isEmpty() && !zFieldName.isEmpty();
    }

    // Positions are Galactic longitude/latitude columns, and nothing else says
    // where a row is (an RA/Dec pair or X/Y/Z would win).
    bool isGalactic() const
    {
        return (raFieldName.isEmpty() || decFieldName.isEmpty()) && !isCartesian()
                && !glonFieldName.isEmpty() && !glatFieldName.isEmpty();
    }

    // O(1) header → column-index lookup (lazily cached); -1 when absent. Lets
    // each Catalogue3DEntry store its row once as an index-ordered QVariantList
    // (see below) instead of a per-row name→value QMap, which cost gigabytes on
    // multi-million-row catalogues. Headers are set once at open and not mutated
    // afterwards, so a build-once flag is a correct (and robust) cache guard —
    // unlike a size check it does not thrash on duplicate header names (where
    // QHash::size() < headers.size()). For duplicate names, the last index wins.
    int indexOf(const QString &name) const
    {
        if (!this->headerIndexBuilt) {
            this->headerIndex.clear();
            this->headerIndex.reserve(this->headers.size());
            for (int i = 0; i < this->headers.size(); ++i)
                this->headerIndex.insert(this->headers.at(i), i);
            this->headerIndexBuilt = true;
        }
        return this->headerIndex.value(name, -1);
    }

private:
    mutable QHash<QString, int> headerIndex;     // built lazily from headers
    mutable bool headerIndexBuilt{ false };
};

struct Catalogue3DEntry
{
    int id{ 0 };
    // 0-based position of this row in the table as opened on the backend, before
    // any filter, sort or sample; -1 when unknown. SAMP row messages
    // (table.highlight.row, table.select.rowList) name rows by it.
    qint64 sourceRow{ -1 };
    // Row values in schema.headers order. Index access is direct; name access
    // goes through Catalogue3DSchema::indexOf(). This single compact store
    // replaces the old per-row QMap<QString,QVariant> *and* its duplicate
    // QStringList — together gigabytes of redundant keys/copies on
    // multi-million-row catalogues. QVariant preserves full numeric precision.
    QVariantList fields;
    double raDeg{ 0.0 };
    double decDeg{ 0.0 };
    double sceneX{ 0.0 };
    double sceneY{ 0.0 };
    double sceneZ{ 0.0 };
    // Override distance (Mpc) set by the cosmology selector. NaN = no override,
    // so the parser computes from the catalogue fields.
    //
    // NOT 0.0, which this used to be: a source at redshift zero has a genuine
    // comoving distance of 0 Mpc, and overloading that value as "unset" sent such
    // a row through the fallback chain to the 300 Mpc default instead.
    double distanceMpc{ std::numeric_limits<double>::quiet_NaN() };
};

struct Catalogue3DParseResult
{
    bool valid{ false };
    QString errorMessage;
    int skippedEntries{ 0 };
    // Why rows were left out, with how many each: the window says so next to the
    // count, so a row that is not there is explained (issue #864).
    QMap<QString, int> skippedByReason;
    Catalogue3DSchema schema;
    std::vector<Catalogue3DEntry> entries;
    // Rows with a direction but no distance (issue #265): no distance column,
    // and a redshift that is ≤ 0, NaN or missing. They are not in `entries`,
    // so nothing that draws, bounds or picks the scene ever sees them; the
    // window lists them in its "Unplaced sources" table. Which rows these are
    // does not depend on the frame, the distance mode or the cosmology.
    std::vector<Catalogue3DEntry> unplaced;

    // "3 rows without a position (...), 1 row ...": what skippedByReason holds, in words.
    QString skippedText() const
    {
        QStringList parts;
        for (auto it = skippedByReason.cbegin(); it != skippedByReason.cend(); ++it)
            parts << QStringLiteral("%1 %2 %3")
                             .arg(it.value())
                             .arg(it.value() == 1 ? QStringLiteral("row") : QStringLiteral("rows"),
                                  it.key());
        return parts.join(QStringLiteral(", "));
    }
};

namespace Catalogue3DParser {

namespace detail {

inline QString normalizeColName(const QString &raw)
{
    QString s;
    s.reserve(raw.size());
    for (const QChar c : raw) {
        if (c.isLetterOrNumber())
            s += c.toUpper();
    }
    return s;
}

/// The VLKB writes "no value" as -9999 in a number column and as the word
/// "missing" in a text one; other archives use "nan" or leave the cell empty.
/// None of these is a measurement, so none may reach a colour scale or a range.
///
/// -9999 is the archive's marker in a VALUE column only (@p sentinel): in a
/// POSITION column it is a coordinate like any other, and a source at
/// x = -9999 Mpc is not a gap. The backend applies the same rule when it reads
/// the file (_mask_no_value in dependencies.py).
///
/// Called for every cell of a table of millions of rows: no allocation, and a
/// number is not parsed from text twice.
inline bool isMissingValue(const QVariant &raw, bool sentinel = true)
{
    if (!raw.isValid() || raw.isNull())
        return true;
    const int type = raw.metaType().id();
    if (type == QMetaType::Double || type == QMetaType::Float) {
        const double number = raw.toDouble();
        return std::isnan(number) || (sentinel && number == -9999.0);
    }
    if (type == QMetaType::QString) {
        const QString &text = *static_cast<const QString *>(raw.constData());
        const QStringView trimmed = QStringView(text).trimmed();
        if (trimmed.isEmpty())
            return true;
        if (trimmed.size() == 7 && trimmed.compare(u"missing", Qt::CaseInsensitive) == 0)
            return true;
        if (trimmed.size() == 3 && trimmed.compare(u"nan", Qt::CaseInsensitive) == 0)
            return true;
    }
    if (!sentinel)
        return false;
    bool ok = false;
    const double number = raw.toDouble(&ok);
    return ok && number == -9999.0;
}

inline bool maybeNumeric(const QVariant &raw, double &value, bool sentinel = true)
{
    if (isMissingValue(raw, sentinel)) {
        return false;
    }
    bool ok = false;
    const double parsed = raw.toDouble(&ok);
    if (!ok || !std::isfinite(parsed)) {
        return false;
    }
    value = parsed;
    return true;
}

inline bool maybeNumeric(const QString &raw, double &value)
{
    return maybeNumeric(QVariant(raw.trimmed()), value);
}

/// A column that says where a row is (RA/Dec, X/Y/Z): -9999 there is a value.
inline bool isPositionField(const Catalogue3DSchema &schema, const QString &name)
{
    return name == schema.xFieldName || name == schema.yFieldName || name == schema.zFieldName
            || name == schema.raFieldName || name == schema.decFieldName
            || name == QLatin1String("x") || name == QLatin1String("y")
            || name == QLatin1String("z");
}

inline QString fieldString(const Catalogue3DEntry &entry, const Catalogue3DSchema &schema,
                           const QString &fieldName)
{
    const int idx = schema.indexOf(fieldName);
    if (idx < 0 || idx >= entry.fields.size())
        return {};
    return entry.fields.at(idx).toString().trimmed();
}

inline double fieldDouble(const Catalogue3DEntry &entry, const Catalogue3DSchema &schema,
                          const QString &fieldName, bool *ok = nullptr)
{
    const int idx = schema.indexOf(fieldName);
    double parsed = 0.0;
    const bool valid = (idx >= 0 && idx < entry.fields.size())
            && maybeNumeric(entry.fields.at(idx), parsed, !isPositionField(schema, fieldName));
    if (ok) {
        *ok = valid;
    }
    return valid ? parsed : 0.0;
}

inline QString firstExistingField(const QMap<QString, QString> &normalizedToActual,
                                  std::initializer_list<const char *> aliases)
{
    for (const char *alias : aliases) {
        const QString key = QString::fromUtf8(alias);
        const auto it = normalizedToActual.find(key);
        if (it != normalizedToActual.end()) {
            return it.value();
        }
    }
    return {};
}

inline double comovingDistanceMpc(double z)
{
    if (z <= 0.0)
        return 0.0;
    // R-12: Planck 2018 (Planck Collaboration VI 2020, TT,TE,EE+lowE+lensing):
    // H0 = 67.66, Ωm = 0.3111, ΩΛ = 1 − Ωm (flat). The UI labels this local
    // integrator "Planck18 (local)", so the constants must actually BE Planck18
    // — they were Planck 2015 (67.74 / 0.3089), ~1% off, which made the label
    // disagree with the astropy-backed Planck18 used for other models.
    constexpr double H0      = 67.66;
    constexpr double cKms    = 2.99792458e5;
    constexpr double DH      = cKms / H0;
    constexpr double Omega_m = 0.3111;
    constexpr double Omega_L = 1.0 - Omega_m;
    constexpr int    N       = 1000;

    auto E_inv = [&](double zp) -> double {
        const double factor = Omega_m * (1.0 + zp) * (1.0 + zp) * (1.0 + zp) + Omega_L;
        return (factor > 0.0) ? 1.0 / std::sqrt(factor) : 0.0;
    };

    const double dz = z / static_cast<double>(N);
    double integral = 0.5 * (E_inv(0.0) + E_inv(z));
    for (int i = 1; i < N; ++i)
        integral += E_inv(dz * static_cast<double>(i));
    integral *= dz;
    return DH * integral;
}

// Naive redshift-space (Hubble-law) distance cz/H0 (R-14): the recession velocity
// v = cz placed at Hubble flow, ignoring peculiar motion and cosmological curvature.
// This is the *redshift-space* radial coordinate. It differs from an INDEPENDENT
// real-space distance by the line-of-sight peculiar velocity; from the comoving
// integral comovingDistanceMpc(z) it differs only by cz/H0 − D_C(z) (the low-z
// linear approximation vs the exact integral), which is not a peculiar velocity.
// H0 is the applied cosmology's (Catalogue3DSchema::hubbleH0); Planck18's by default.
inline double hubbleDistanceMpc(double z, double h0 = 67.66)
{
    if (z <= 0.0 || !(h0 > 0.0))
        return 0.0;
    constexpr double cKms = 2.99792458e5;
    return cKms * z / h0;
}

inline constexpr double kSpeedOfLightKms = 2.99792458e5;
// Below this recession velocity a distance from the redshift is uncertain:
// peculiar velocities are about 300 km/s (Strauss & Willick 1995, Phys. Rep.
// 261, 271), 30 % of it or more. Such a source is placed, and flagged.
inline constexpr double kUncertainCzKms = 1000.0;
// The precision c·z is compared at when the catalogue has no cz column (issue
// #298): z = cz/c computed from a file's cz = 1000.0 comes back as 999.99999999
// km/s, which the flag counted as below 1000. Far finer than any measured cz.
inline constexpr double kCzPrecisionKms = 1.0e-6;

// The recession velocity c·z in km/s, rounded to kCzPrecisionKms (half up, as
// app/catalogue_positions.py rounds it, so both count the same rows).
inline double recessionVelocityKms(double z)
{
    return std::floor(kSpeedOfLightKms * z / kCzPrecisionKms + 0.5) * kCzPrecisionKms;
}

inline QString detectedNameField(const Catalogue3DSchema &schema)
{
    QMap<QString, QString> normalizedToActual;
    for (const auto &field : schema.fields) {
        normalizedToActual[normalizeColName(field.name)] = field.name;
    }
    // The VLKB's band-merged tables name a source by its designation (G012.345+0.678).
    return firstExistingField(normalizedToActual,
                              { "NAME", "DESIGNATIONFT", "DESIGNATION", "ID", "LABEL",
                                "SOURCENAME", "SOURCE", "OBJNAME", "CLUSTERS", "CLUSTER",
                                "OBJECT" });
}

inline QString detectedMorphologyField(const Catalogue3DSchema &schema)
{
    QMap<QString, QString> normalizedToActual;
    for (const auto &field : schema.fields) {
        normalizedToActual[normalizeColName(field.name)] = field.name;
    }
    return firstExistingField(normalizedToActual,
                              { "MORPHOLOGY", "TYPE", "CLASS", "MORPH", "CLASSIFICATION",
                                "DIFFUSETYPE", "DIFFMORPHFINAL", "DIFFUSEMORPHOLOGY",
                                "RADIOMORPHOLOGY", "RADIOMORPHOLOGYLITERATURE" });
}

inline QString detectedRedshiftField(const Catalogue3DSchema &schema)
{
    if (schema.isCartesian())   // no redshift column — positions are explicit X/Y/Z
        return {};
    QMap<QString, QString> normalizedToActual;
    for (const auto &field : schema.fields) {
        normalizedToActual[normalizeColName(field.name)] = field.name;
    }
    return firstExistingField(normalizedToActual,
                              { "Z", "REDSHIFT", "REDSHIFTZ", "ZSPEC", "ZMEAN", "ZPHOT",
                                "ZPHOTOZ" });
}

inline QString detectedDistanceField(const Catalogue3DSchema &schema)
{
    QMap<QString, QString> normalizedToActual;
    for (const auto &field : schema.fields) {
        normalizedToActual[normalizeColName(field.name)] = field.name;
    }
    return firstExistingField(normalizedToActual,
                              { "COMOVINGDISTANCE", "COMOVINGDIST", "DC", "DCMPC",
                                "DISTANCE", "DIST", "DMPC", "DISTMPC",
                                "DL", "DLMPC", "LUMINOSITYDISTANCE",
                                "DA", "DAMPC", "ANGULARDIAMETERDISTANCE" });
}

// A recession-velocity (cz) column in km/s, used for the cz < 1000 km/s flag
// in place of c·z when a row has one (issue #298): it is the value the file
// shows. Not used to place a source: the redshift does that. A bare VELOCITY
// or V is left out on purpose (a peculiar velocity, a V magnitude).
inline QString detectedVelocityField(const Catalogue3DSchema &schema)
{
    if (schema.isCartesian())
        return {};
    QMap<QString, QString> normalizedToActual;
    for (const auto &field : schema.fields) {
        normalizedToActual[normalizeColName(field.name)] = field.name;
    }
    return firstExistingField(normalizedToActual,
                              { "CZ", "CZKMS", "CZHEL", "CZHELIO", "CZCMB", "VHEL", "VHELIO",
                                "VCMB", "VRAD", "RADIALVELOCITY" });
}

// The KIND of a detected distance column, so a luminosity/angular-diameter
// distance can be converted to the COMOVING radial coordinate the scene uses.
enum class DistanceKind { Comoving, Luminosity, AngularDiameter };

inline DistanceKind distanceFieldKind(const QString &fieldName)
{
    const QString n = normalizeColName(fieldName);
    if (n.startsWith(QStringLiteral("DL")) || n == QStringLiteral("LUMINOSITYDISTANCE"))
        return DistanceKind::Luminosity;
    if (n.startsWith(QStringLiteral("DA")) || n == QStringLiteral("ANGULARDIAMETERDISTANCE"))
        return DistanceKind::AngularDiameter;
    // COMOVINGDISTANCE/DC and the generic DISTANCE/DIST are treated as comoving.
    return DistanceKind::Comoving;
}

inline QString detectedMajorAxisField(const Catalogue3DSchema &schema)
{
    QMap<QString, QString> normalizedToActual;
    for (const auto &field : schema.fields) {
        normalizedToActual[normalizeColName(field.name)] = field.name;
    }
    return firstExistingField(normalizedToActual,
                              { "MAJORAXIS", "MAJAXIS", "BMAJ", "THETAMAJ",
                                "MAJORAXISARCMIN" });
}

inline QString detectedMinorAxisField(const Catalogue3DSchema &schema)
{
    QMap<QString, QString> normalizedToActual;
    for (const auto &field : schema.fields) {
        normalizedToActual[normalizeColName(field.name)] = field.name;
    }
    return firstExistingField(normalizedToActual,
                              { "MINORAXIS", "MINAXIS", "BMIN", "THETAMIN",
                                "MINORAXISARCMIN" });
}

inline QString detectedFluxField(const Catalogue3DSchema &schema)
{
    QMap<QString, QString> normalizedToActual;
    for (const auto &field : schema.fields) {
        normalizedToActual[normalizeColName(field.name)] = field.name;
    }
    return firstExistingField(normalizedToActual,
                              { "FLUX", "FLUXDENSITY", "S", "S14", "SMJY", "FLUXMJY",
                                "DIFFUSEFLUXDENSITY", "DIFFUSEFLUXDENSITYS128GHZMJY",
                                "FLUXDENSITYS128GHZ", "FLUXDENSITYS128GHZTOTALMJY" });
}

inline QString detectedLlsField(const Catalogue3DSchema &schema)
{
    QMap<QString, QString> normalizedToActual;
    for (const auto &field : schema.fields) {
        normalizedToActual[normalizeColName(field.name)] = field.name;
    }
    return firstExistingField(normalizedToActual,
                              { "LLS", "LLSKPC", "SIZE", "SIZELLSAXISMINXMAJKPCXKPC",
                                "SIZEFULLEXTENT", "LARGESTLINEARSIZE" });
}

inline void parseSizePair(const QString &raw, double &minorValue, double &majorValue)
{
    minorValue = 0.0;
    majorValue = 0.0;
    const QRegularExpression re(QStringLiteral("([+-]?\\d+(?:\\.\\d+)?)\\s*x\\s*([+-]?\\d+(?:\\.\\d+)?)"),
                                QRegularExpression::CaseInsensitiveOption);
    const auto match = re.match(raw);
    if (!match.hasMatch()) {
        return;
    }
    bool okMinor = false;
    bool okMajor = false;
    const double first = match.captured(1).toDouble(&okMinor);
    const double second = match.captured(2).toDouble(&okMajor);
    if (okMinor && okMajor) {
        minorValue = std::min(first, second);
        majorValue = std::max(first, second);
    }
}

// Where a source's radial distance came from (issue #265): what the pick
// readout says, and what decides whether the source is placed at all.
enum class DistanceOrigin
{
    None,            // no distance: the source is not placed
    RedshiftSpace,   // cz/H0 (redshift-space mode)
    Column,          // the catalogue's distance column
    Redshift,        // the comoving distance of the redshift
    Cartesian,       // the catalogue's own X/Y/Z
    SkySphere,       // no redshift and no distance COLUMN at all: the celestial sphere
};

// The radius of the celestial sphere a catalogue with no redshift and no
// distance column is shown on (positions only). Not a distance: it only keeps
// such a catalogue viewable in 3-D, at the radius the old default used.
inline constexpr double kSkySphereRadiusMpc = 300.0;

// Why a source has no distance. Every reason implies no usable distance column.
enum class UnplacedReason
{
    None,
    NegativeRedshift,   // z < 0: a peculiar velocity larger than the Hubble flow
    ZeroRedshift,       // z = 0, which in catalogues means "not measured"
    NoRedshift,         // no redshift column, or an empty or non-numeric value
};

struct EntryDistance
{
    double mpc{ std::numeric_limits<double>::quiet_NaN() };
    DistanceOrigin origin{ DistanceOrigin::None };
    UnplacedReason reason{ UnplacedReason::None };
    QString column;               // the distance column, when origin is Column
    bool fromModel{ false };      // Redshift: the selector's backend distance, not Planck18 local
    double redshift{ std::numeric_limits<double>::quiet_NaN() };   // NaN: none read
    // cz in km/s: the row's cz column when it has one, else c·z rounded to
    // kCzPrecisionKms (issue #298). NaN: neither read.
    double czKms{ std::numeric_limits<double>::quiet_NaN() };

    bool placed() const { return origin != DistanceOrigin::None; }
    // Placed from a redshift with 0 < cz < kUncertainCzKms: peculiar velocities
    // make the distance 30 % uncertain or worse. A measured distance is not.
    // Placed from z means z > 0; the cz compared is the one the file shows.
    bool uncertain() const
    {
        return (origin == DistanceOrigin::RedshiftSpace || origin == DistanceOrigin::Redshift)
                && redshift > 0.0 && czKms < kUncertainCzKms;
    }
};

// The redshift and distance columns of a schema, resolved once for a loop over
// many rows (each detection builds a map of the headers).
struct DistanceFields
{
    QString redshift;
    QString distance;
    QString velocity;   // a cz column (km/s), for the uncertain flag only
    explicit DistanceFields(const Catalogue3DSchema &schema)
        : redshift(detectedRedshiftField(schema)), distance(detectedDistanceField(schema)),
          velocity(detectedVelocityField(schema))
    {
    }
};

inline EntryDistance entryDistance(const Catalogue3DEntry &entry, const Catalogue3DSchema &schema,
                                   const DistanceFields &fields)
{
    EntryDistance out;
    // Cartesian catalogues: distance = radial distance of the explicit position
    // from the origin (observer). No redshift/cosmology involved.
    if (schema.isCartesian()) {
        out.mpc = std::sqrt(entry.sceneX * entry.sceneX + entry.sceneY * entry.sceneY
                            + entry.sceneZ * entry.sceneZ);
        out.origin = DistanceOrigin::Cartesian;
        return out;
    }
    // A catalogue of positions only (no redshift column, no distance column):
    // every source on the celestial sphere, so the catalogue keeps a view.
    // A row is unplaced only when the catalogue HAS such a column and the
    // row's value is unusable (issue #265).
    if (fields.redshift.isEmpty() && fields.distance.isEmpty()) {
        out.mpc = kSkySphereRadiusMpc;
        out.origin = DistanceOrigin::SkySphere;
        return out;
    }
    // Redshift (used for the redshift-space mode, the distance-TYPE conversion, and
    // as a fallback).
    bool okRedshift = false;
    const double redshift = fieldDouble(entry, schema, fields.redshift, &okRedshift);
    if (okRedshift)
        out.redshift = redshift;
    // The cz the uncertain flag and the Unplaced table use: the file's own
    // where the row has one, else c·z rounded past floating-point noise.
    bool okVelocity = false;
    const double velocity = fieldDouble(entry, schema, fields.velocity, &okVelocity);
    if (okVelocity && std::isfinite(velocity))
        out.czKms = velocity;
    else if (okRedshift)
        out.czKms = recessionVelocityKms(redshift);
    // z > 0, deliberately: a redshift column holding 0.0 means "not measured" in
    // essentially every real catalogue, and a source genuinely AT z = 0 would sit
    // at the observer's own position, which no catalogue entry does. A negative
    // z (M31, M81: a peculiar velocity) gives no distance either.
    const bool hasRedshift = okRedshift && redshift > 0.0;
    // Redshift-space mode (R-14): place the source at the naive Hubble distance
    // cz/H0 from its redshift alone — deliberately ignoring measured/model
    // (real-space) distances and any cosmology-selector override. Against a source
    // that also has an independent real-space distance, the mode toggle exposes its
    // line-of-sight peculiar-velocity displacement. Falls through to the real-space
    // logic when the source has no usable redshift.
    if (schema.distanceMode == CatalogueDistanceMode::RedshiftSpace && hasRedshift) {
        out.mpc = hubbleDistanceMpc(redshift, schema.hubbleH0);
        out.origin = DistanceOrigin::RedshiftSpace;
        return out;
    }
    // A measured distance wins under every cosmology (issue #265): the
    // selector's override is a distance from the redshift, which a measurement
    // beats. It used to be checked first, so WMAP9 replaced a catalogue's DIST.
    bool okDistance = false;
    const double distance = fieldDouble(entry, schema, fields.distance, &okDistance);
    if (okDistance && distance > 0.0) {
        // Convert a luminosity/angular-diameter distance to the COMOVING radial
        // coordinate the scene places sources at (D_L = (1+z)·D_C ⇒ D_C = D_L/(1+z);
        // D_A = D_C/(1+z) ⇒ D_C = D_A·(1+z)). Without a redshift we can't convert,
        // so the value is used as-is (the best available). A bare DISTANCE column
        // is assumed comoving.
        const DistanceKind kind = distanceFieldKind(fields.distance);
        out.mpc = distance;
        if (kind != DistanceKind::Comoving && hasRedshift)
            out.mpc = kind == DistanceKind::Luminosity ? distance / (1.0 + redshift)
                                                       : distance * (1.0 + redshift);
        out.origin = DistanceOrigin::Column;
        out.column = fields.distance;
        return out;
    }
    if (hasRedshift) {
        // The cosmology selector's distance for this redshift when it gave one,
        // else the local Planck18 integral.
        out.fromModel = std::isfinite(entry.distanceMpc);
        out.mpc = out.fromModel ? entry.distanceMpc : comovingDistanceMpc(redshift);
        out.origin = DistanceOrigin::Redshift;
        return out;
    }
    // No distance at all: not placed (NaN), and counted. A default distance
    // (it was 300 Mpc) put M31 on a shell around the survey.
    out.reason = !okRedshift          ? UnplacedReason::NoRedshift
                 : redshift < 0.0     ? UnplacedReason::NegativeRedshift
                                      : UnplacedReason::ZeroRedshift;
    return out;
}

inline EntryDistance entryDistance(const Catalogue3DEntry &entry, const Catalogue3DSchema &schema)
{
    return entryDistance(entry, schema, DistanceFields(schema));
}

// The radial distance in Mpc; NaN for a source that has none (see entryDistance).
inline double entryDistanceMpc(const Catalogue3DEntry &entry, const Catalogue3DSchema &schema)
{
    return entryDistance(entry, schema).mpc;
}

// The Reason column of the "Unplaced sources" table.
inline QString unplacedReasonText(UnplacedReason reason)
{
    switch (reason) {
    case UnplacedReason::NegativeRedshift:
        return QStringLiteral("z ≤ 0");
    case UnplacedReason::ZeroRedshift:
        return QStringLiteral("z = 0 (not measured)");
    case UnplacedReason::NoRedshift:
        return QStringLiteral("no redshift");
    case UnplacedReason::None:
        break;
    }
    return {};
}

inline QString entryDisplayName(const Catalogue3DEntry &entry, const Catalogue3DSchema &schema,
                                const QString &nameField)
{
    const QString name = fieldString(entry, schema, nameField);
    if (!name.isEmpty())
        return name;
    // Unnamed: its row in the original table, counted from 1 as the status
    // line and TOPCAT count it. entry.id restarts with every page Load more
    // brings, so row 149998 showed as "Source 49997"; it is the fallback only
    // for a backend that does not report rows.
    return entry.sourceRow >= 0 ? QStringLiteral("Row %1").arg(entry.sourceRow + 1)
                                : QStringLiteral("Source %1").arg(entry.id);
}

inline QString entryDisplayName(const Catalogue3DEntry &entry, const Catalogue3DSchema &schema)
{
    return entryDisplayName(entry, schema, detectedNameField(schema));
}

// The per-row readers below come in two forms: one that detects the column itself, for a
// single row, and one given the column (detected*Field of the schema, once) for a loop over
// many rows: each detection builds a map of the headers, which for a 100 000-row loop was
// most of its time (#625).
inline QString entryMorphology(const Catalogue3DEntry &entry, const Catalogue3DSchema &schema,
                               const QString &field)
{
    const QString morph = fieldString(entry, schema, field).toLower().trimmed();
    return morph.isEmpty() ? QStringLiteral("other") : morph;
}

inline QString entryMorphology(const Catalogue3DEntry &entry, const Catalogue3DSchema &schema)
{
    return entryMorphology(entry, schema, detectedMorphologyField(schema));
}

inline double entryMajorAxisArcmin(const Catalogue3DEntry &entry, const Catalogue3DSchema &schema,
                                   const QString &field)
{
    return fieldDouble(entry, schema, field);
}

inline double entryMajorAxisArcmin(const Catalogue3DEntry &entry, const Catalogue3DSchema &schema)
{
    return entryMajorAxisArcmin(entry, schema, detectedMajorAxisField(schema));
}

inline double entryMinorAxisArcmin(const Catalogue3DEntry &entry, const Catalogue3DSchema &schema,
                                   const QString &field)
{
    return fieldDouble(entry, schema, field);
}

inline double entryMinorAxisArcmin(const Catalogue3DEntry &entry, const Catalogue3DSchema &schema)
{
    return entryMinorAxisArcmin(entry, schema, detectedMinorAxisField(schema));
}

inline double entryFluxMJy(const Catalogue3DEntry &entry, const Catalogue3DSchema &schema)
{
    return fieldDouble(entry, schema, detectedFluxField(schema));
}

inline double entryLlsMajorKpc(const Catalogue3DEntry &entry, const Catalogue3DSchema &schema,
                               const QString &llsField)
{
    double minor = 0.0;
    double major = 0.0;
    parseSizePair(fieldString(entry, schema, llsField), minor, major);
    return major;
}

inline double entryLlsMajorKpc(const Catalogue3DEntry &entry, const Catalogue3DSchema &schema)
{
    return entryLlsMajorKpc(entry, schema, detectedLlsField(schema));
}

inline double entryLlsMinorKpc(const Catalogue3DEntry &entry, const Catalogue3DSchema &schema,
                               const QString &llsField)
{
    double minor = 0.0;
    double major = 0.0;
    parseSizePair(fieldString(entry, schema, llsField), minor, major);
    return minor;
}

inline double entryLlsMinorKpc(const Catalogue3DEntry &entry, const Catalogue3DSchema &schema)
{
    return entryLlsMinorKpc(entry, schema, detectedLlsField(schema));
}

// J2000 equatorial position of a Galactic one (IAU 1958 pole and node, as
// the standard transformation of Blaauw et al. fixed in ICRS: the north Galactic
// pole at RA 192.85948, Dec 27.12825 and the ascending node of the plane at
// l = 122.93192). Good to a fraction of an arcsecond, far below what a scene
// resolves; wcscon does the rest of the conversions in the window.
inline void galacticToJ2000(double lDeg, double bDeg, double &raDeg, double &decDeg)
{
    constexpr double kPi = 3.14159265358979323846;
    constexpr double toRad = kPi / 180.0;
    constexpr double raNgp = 192.85948 * toRad;
    constexpr double decNgp = 27.12825 * toRad;
    constexpr double lNcp = 122.93192 * toRad;
    const double l = lDeg * toRad;
    const double b = bDeg * toRad;
    const double sinDec = std::sin(decNgp) * std::sin(b)
            + std::cos(decNgp) * std::cos(b) * std::cos(lNcp - l);
    const double dec = std::asin(std::max(-1.0, std::min(1.0, sinDec)));
    const double y = std::cos(b) * std::sin(lNcp - l);
    const double x = std::cos(decNgp) * std::sin(b)
            - std::sin(decNgp) * std::cos(b) * std::cos(lNcp - l);
    double ra = raNgp + std::atan2(y, x);
    ra = std::fmod(ra / toRad, 360.0);
    raDeg = ra < 0.0 ? ra + 360.0 : ra;
    decDeg = dec / toRad;
}

// FK5 scene position at radial distance @p d (NaN for an unplaced source, which
// is never in a window's entries).
inline std::array<double, 3> cartesianAt(const Catalogue3DEntry &e, double d)
{
    constexpr double pi = 3.14159265358979323846;
    const double ra  = e.raDeg * pi / 180.0;
    const double dec = e.decDeg * pi / 180.0;
    return { d * std::cos(dec) * std::cos(ra), d * std::cos(dec) * std::sin(ra),
             d * std::sin(dec) };
}

inline void fillCartesian(Catalogue3DEntry &e, double d)
{
    const std::array<double, 3> p = cartesianAt(e, d);
    e.sceneX = p[0];
    e.sceneY = p[1];
    e.sceneZ = p[2];
}

/// Whether the row already sits at @p p (NaN equals NaN: an unplaced distance stays so).
inline bool sceneAt(const Catalogue3DEntry &e, const std::array<double, 3> &p)
{
    const auto same = [](double a, double b) { return a == b || (std::isnan(a) && std::isnan(b)); };
    return same(e.sceneX, p[0]) && same(e.sceneY, p[1]) && same(e.sceneZ, p[2]);
}

inline void fillCartesian(Catalogue3DEntry &e, const Catalogue3DSchema &schema)
{
    fillCartesian(e, entryDistanceMpc(e, schema));
}

} // namespace detail

// `rowIndex` (optional) holds each row's position in the original table, as
// the backend's query returns it; it is kept per entry (sourceRow) even when
// invalid rows are skipped, which is why it cannot be recomputed afterwards.
inline Catalogue3DParseResult parseBackendSubset(const Catalogue3DSchema &schema,
                                                 const QList<QVariantMap> &rows,
                                                 const QList<qint64> &rowIndex = {})
{
    const bool haveRowIndex = rowIndex.size() == rows.size();
    Catalogue3DParseResult result;
    result.schema = schema;
    const bool cartesian = schema.isCartesian();
    const bool galactic = schema.isGalactic();
    if (!cartesian && !galactic && (schema.raFieldName.isEmpty() || schema.decFieldName.isEmpty())) {
        result.errorMessage = QStringLiteral("Backend catalogue schema does not provide RA/Dec, Galactic l/b or X/Y/Z coordinate fields.");
        return result;
    }
    const auto skip = [&result](const QString &reason) {
        ++result.skippedEntries;
        ++result.skippedByReason[reason];
    };

    const detail::DistanceFields distanceFields(schema);
    int entryId = 0;
    int unplacedId = 0;
    for (qsizetype rowPos = 0; rowPos < rows.size(); ++rowPos) {
        const QVariantMap &row = rows.at(rowPos);
        Catalogue3DEntry entry;
        entry.sourceRow = haveRowIndex ? rowIndex.at(rowPos) : -1;

        if (cartesian) {
            double x = 0.0, y = 0.0, z = 0.0;
            // A coordinate that is absent ("missing", empty, NaN) is no
            // position: the row is skipped. -9999 is NOT absent here: it is a
            // coordinate like another.
            if (!detail::maybeNumeric(row.value(schema.xFieldName), x, false)
                || !detail::maybeNumeric(row.value(schema.yFieldName), y, false)
                || !detail::maybeNumeric(row.value(schema.zFieldName), z, false)) {
                skip(QStringLiteral("without an X, Y or Z value (empty, missing or not a number)"));
                continue;
            }
            // Positions are columns here, so there is no sky position to show:
            // NaN says "none" where 0.0 read as RA = Dec = 0 on every row.
            entry.raDeg = std::numeric_limits<double>::quiet_NaN();
            entry.decDeg = std::numeric_limits<double>::quiet_NaN();
            // Positions ARE the X/Y/Z fields — feed them straight into the scene
            // so the default "computed:x/y/z" axis mapping renders them directly.
            entry.sceneX = x;
            entry.sceneY = y;
            entry.sceneZ = z;
        } else if (galactic) {
            double lDeg = 0.0, bDeg = 0.0;
            if (!detail::maybeNumeric(row.value(schema.glonFieldName), lDeg, false)
                || !detail::maybeNumeric(row.value(schema.glatFieldName), bDeg, false)) {
                skip(QStringLiteral("without a position (%1 or %2 empty or missing)")
                             .arg(schema.glonFieldName, schema.glatFieldName));
                continue;
            }
            // The archive writes -9999 where a band-merged source has no position
            // in that column; a latitude past the poles is no place on the sky.
            const bool badLat = std::abs(bDeg) > 90.0;
            if (badLat || std::abs(lDeg) > 720.0) {
                skip(QStringLiteral("whose position is not on the sky (%1 or %2 is out of range, "
                                    "for instance -9999 where the archive has no position)")
                             .arg(schema.glonFieldName, schema.glatFieldName));
                continue;
            }
            // Read in the Galactic frame; the scene turns it into the frame the
            // window shows (the window opens on Galactic), so the row keeps one
            // sky position, in the J2000 the other catalogues are held in.
            detail::galacticToJ2000(lDeg, bDeg, entry.raDeg, entry.decDeg);
        } else {
            double raDeg = 0.0, decDeg = 0.0;
            if (!detail::maybeNumeric(row.value(schema.raFieldName), raDeg, false)
                || !detail::maybeNumeric(row.value(schema.decFieldName), decDeg, false)) {
                skip(QStringLiteral("without an RA or Dec value (empty, missing or not a number)"));
                continue;
            }
            entry.raDeg = raDeg;
            entry.decDeg = decDeg;
        }

        // Store the row once, in schema.headers order (index access; name
        // access via schema.indexOf()). QVariant keeps full numeric precision.
        entry.fields.reserve(schema.headers.size());
        for (const QString &header : schema.headers) {
            entry.fields.append(row.value(header));
        }
        if (!cartesian) {
            const detail::EntryDistance d = detail::entryDistance(entry, schema, distanceFields);
            if (!d.placed()) {
                // Kept apart, with ids of their own: entries' ids stay their
                // index in the scene.
                entry.id = unplacedId++;
                result.unplaced.push_back(std::move(entry));
                continue;
            }
            detail::fillCartesian(entry, d.mpc);
        }
        entry.id = entryId++;
        result.entries.push_back(std::move(entry));
    }

    if (result.entries.empty() && result.unplaced.empty()) {
        result.errorMessage = cartesian
                ? QStringLiteral("No valid X/Y/Z entries were returned by the backend subset.")
                : galactic
                ? QStringLiteral("No valid Galactic l/b entries were returned by the backend subset.")
                : QStringLiteral("No valid RA/Dec entries were returned by the backend subset.");
        return result;
    }
    if (result.entries.empty()) {
        // Valid (a page of a larger table, or a filter, may hold only these),
        // but a window opened on it would show nothing: it says why.
        result.errorMessage = QStringLiteral(
                "None of the %1 sources has a distance: there is no distance column, and "
                "their redshifts are ≤ 0 or missing.").arg(result.unplaced.size());
    }

    result.valid = true;
    return result;
}

} // namespace Catalogue3DParser

#endif // Catalogue3DParser_h
