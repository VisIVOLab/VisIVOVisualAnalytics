#ifndef OBJECTPROPERTIES_H
#define OBJECTPROPERTIES_H

// ObjectProperties.h
// The client side of the per-object properties of a SubFind/FoF catalogue
// (issue #596): the request the dialog builds (and the defaults it starts
// from), the answer of /v1/tasks/object_properties, the link between a row of
// the object table and an object of the catalogue, a filter on the rows, and
// the observed black-hole mass - stellar mass relations drawn over the scatter.
//
// Header-only, no widgets and no VTK, so it can be tested. The science (what a
// member is, where the centre is, which black hole counts) is the backend's:
// this only asks for it and shows what came back.

#include "ParticleProfiles.h"   // PhaseExport, the null-aware number readers

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace visivo::objprops {

inline constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// ── What the snapshot offers ─────────────────────────────────────────────────

/// What the dialog knows before asking: read from the catalogue window and the
/// snapshot's description, never from a pass over the particles.
struct Facts
{
    bool subhalo{ true };           ///< a subhalo catalogue (else FoF groups)
    bool legacyFof{ false };        ///< a Gadget-2/3 group_tab: its offsets index a separate ID list
    bool starPotential{ false };    ///< the stars carry the POT block
    bool blackHoles{ true };        ///< the snapshot has black-hole particles
    bool gasSfr{ true };            ///< the gas carries the SFR block
};

/// A legacy FoF catalogue is a file named group_tab_NNN[.N]; the backend reads
/// it with the centre of mass and no per-object offsets into the particles.
inline bool isLegacyFofPath(const QString &path)
{
    static const QRegularExpression re(QStringLiteral(R"((^|/)group_tab_\d+(\.\d+)?(::.*)?$)"));
    return re.match(path).hasMatch();
}

/// Whether the snapshot description (its "blocks" object, as the backend
/// describes it) lists @p block for particle @p type. The backend names a
/// block's types either as a list or per type.
inline bool snapshotHasBlock(const QJsonObject &snapshot, const QString &block, int type)
{
    const QJsonObject b = snapshot.value(QStringLiteral("blocks")).toObject()
                                  .value(block).toObject();
    if (b.isEmpty())
        return false;
    for (const QJsonValue &t : b.value(QStringLiteral("types")).toArray())
        if (t.toInt(-1) == type)
            return true;
    return b.value(QStringLiteral("by_type")).toObject().contains(QString::number(type));
}

/// The facts a catalogue window and its snapshot give.
inline Facts factsOf(const QString &cataloguePath, const QString &objectKind,
                     const QJsonObject &snapshot)
{
    Facts f;
    f.subhalo = objectKind != QLatin1String("group");
    f.legacyFof = isLegacyFofPath(cataloguePath);
    f.starPotential = snapshotHasBlock(snapshot, QStringLiteral("POT"), 4);
    f.gasSfr = snapshotHasBlock(snapshot, QStringLiteral("SFR"), 0);
    const QJsonArray counts = snapshot.value(QStringLiteral("npart_total")).toArray();
    // Unknown counts: the open of the type says (and the run goes without black holes).
    f.blackHoles = counts.size() < 6 || counts.at(5).toDouble(0) > 0.0;
    return f;
}

// ── The request ──────────────────────────────────────────────────────────────

struct Request
{
    QString catalogueDatasetId, starDatasetId, gasDatasetId, bhDatasetId;
    QString membership{ QStringLiteral("aperture") };   ///< catalogue | members | aperture
    double aperture{ 30.0 };
    QString apertureUnit{ QStringLiteral("kpc") };       ///< kpc | half_mass_radius
    double halfMassSearchKpc{ 100.0 };
    QString centre{ QStringLiteral("catalogue") };       ///< catalogue | potential_minimum | stellar_centre
    double centreSearchKpc{ kNaN };                      ///< NaN: each object's R_200c
    QString bhRule{ QStringLiteral("most_massive") };    ///< most_massive | closest | lowest_potential | sum
    /// A named definition of the simulation group's scripts (#707): "" (the settings above),
    /// nearest_bh or central_aperture. The backend then fills in membership, black-hole rule,
    /// the search radius and the aperture itself, so none of them is sent.
    QString definition;
    double minGroupMassMsun{ 0.0 };                      ///< central_aperture: groups above this mass
    bool centralsOnly{ false };
    qint64 mostMassive{ 0 };                             ///< 0: every object
    double minStellarMassMsun{ 0.0 };
    int minStarParticles{ 0 };
    QStringList exportFormats;
    QString exportBasename;
};

/// The centre the aperture is about by default, and why: a legacy FoF
/// catalogue states the group's centre of mass (850 kpc from the potential
/// minimum of the first group of a zoom-in production snapshot), which is not where its
/// galaxy is, so with a potential on the stars the centre is their potential
/// minimum. A SubFind catalogue's own centre already is that point.
struct CentreDefault
{
    QString centre;
    QString why;
};

inline CentreDefault defaultCentre(const Facts &facts)
{
    if (facts.legacyFof && facts.starPotential)
        return { QStringLiteral("potential_minimum"),
                 QStringLiteral("A legacy FoF catalogue gives each group's centre of mass, which "
                                "for a cluster can lie hundreds of kpc from its galaxy. The star "
                                "with the lowest potential within the object's R_200c is the "
                                "centre here.") };
    if (facts.legacyFof)
        return { QStringLiteral("catalogue"),
                 QStringLiteral("This FoF catalogue gives each group's centre of mass, which for "
                                "a cluster can lie hundreds of kpc from its galaxy, and the "
                                "stars carry no potential to find the minimum from: the "
                                "apertures are about that centre. The shrinking-sphere centre "
                                "is the alternative.") };
    return { QStringLiteral("catalogue"),
             QStringLiteral("SubFind's own centre is the potential minimum of the object.") };
}

/// The request the dialog starts from; the dataset ids are filled when the run goes out.
inline Request defaultRequest(const Facts &facts)
{
    Request r;
    r.centre = defaultCentre(facts).centre;
    // The relation is a relation of central galaxies; a satellite is one click away.
    r.centralsOnly = facts.subhalo;
    return r;
}

/// Why a request cannot go out, empty when it can: the backend's own rules, said
/// before it is asked. @p haveStars and the others: the particle tables the run
/// would read.
inline QString refusal(const Request &r, const Facts &facts, bool haveStars, bool haveGas,
                       bool haveBlackHoles)
{
    if (!r.definition.isEmpty()) {
        // The group's scripts: the catalogue's own SMST[4] and the snapshot's black holes, and
        // for the analysis script the stars of the centrals' own ID lists.
        if (!facts.subhalo)
            return QStringLiteral("The group's definitions are for a subhalo catalogue.");
        if (facts.legacyFof)
            return QStringLiteral("The group's definitions read SubFind's subhalo catalogue "
                                  "(sub_NNN), not a legacy FoF group_tab.");
        if (!haveBlackHoles)
            return QStringLiteral("The snapshot's black holes are needed for this definition.");
        if (r.definition == QLatin1String("central_aperture") && !haveStars)
            return QStringLiteral("The snapshot's stars are needed for this definition.");
        if (!(r.minGroupMassMsun >= 0.0) || !(r.minStellarMassMsun >= 0.0) || r.minStarParticles < 0
            || r.mostMassive < 0)
            return QStringLiteral("The minimums cannot be negative.");
        return {};
    }
    const bool aperture = r.membership == QLatin1String("aperture");
    if (r.membership != QLatin1String("catalogue") && !haveStars && !haveGas && !haveBlackHoles)
        return QStringLiteral("The snapshot's stars, gas or black holes are needed for this "
                              "definition.");
    if (aperture && !(std::isfinite(r.aperture) && r.aperture > 0.0))
        return QStringLiteral("The aperture must be positive.");
    if (aperture && r.apertureUnit == QLatin1String("half_mass_radius") && !haveStars)
        return QStringLiteral("An aperture in half-mass radii is measured from the stars.");
    if (aperture && r.apertureUnit == QLatin1String("half_mass_radius")
        && !(std::isfinite(r.halfMassSearchKpc) && r.halfMassSearchKpc > 0.0))
        return QStringLiteral("The half-mass search radius must be positive.");
    if (r.membership == QLatin1String("members") && facts.legacyFof)
        return QStringLiteral("A legacy FoF catalogue indexes its own list of particle IDs, which "
                              "the snapshot does not carry: choose the aperture.");
    if (r.membership == QLatin1String("catalogue")) {
        if (r.centre != QLatin1String("catalogue"))
            return QStringLiteral("The catalogue's own masses are about its own centre.");
        if (r.bhRule != QLatin1String("sum"))
            return QStringLiteral("The catalogue holds the sum of an object's black holes only.");
    }
    if (r.centre != QLatin1String("catalogue") && !haveStars)
        return QStringLiteral("This centre is found from the stars of the snapshot.");
    if (r.centre == QLatin1String("potential_minimum") && !facts.starPotential)
        return QStringLiteral("The stars carry no potential (the POT block) to find its minimum "
                              "from.");
    if ((r.minStellarMassMsun > 0.0 || r.minStarParticles > 0)
        && r.membership != QLatin1String("catalogue") && !haveStars)
        return QStringLiteral("A minimum stellar mass or star count needs the stars.");
    if (r.centralsOnly && !facts.subhalo)
        return QStringLiteral("Centrals only is for a subhalo catalogue: a group is its own "
                              "central.");
    if (!(r.minStellarMassMsun >= 0.0) || r.minStarParticles < 0 || r.mostMassive < 0)
        return QStringLiteral("The minimums cannot be negative.");
    return {};
}

/// The body of POST /v1/tasks/object_properties. Fields left out take the
/// backend's own default; a particle table that is not given is not read.
inline QJsonObject body(const Request &r)
{
    QJsonObject b{ { QStringLiteral("catalogue_dataset_id"), r.catalogueDatasetId },
                   { QStringLiteral("min_stellar_mass_msun"), r.minStellarMassMsun },
                   { QStringLiteral("min_star_particles"), r.minStarParticles } };
    if (!r.definition.isEmpty()) {
        // A field the request states wins over the definition's own: state none of them.
        b.insert(QStringLiteral("definition"), r.definition);
        if (r.minGroupMassMsun > 0.0)
            b.insert(QStringLiteral("min_group_mass_msun"), r.minGroupMassMsun);
    } else {
        b.insert(QStringLiteral("membership"), r.membership);
        b.insert(QStringLiteral("centre"), r.centre);
        b.insert(QStringLiteral("bh_rule"), r.bhRule);
        b.insert(QStringLiteral("centrals_only"), r.centralsOnly);
    }
    if (!r.starDatasetId.isEmpty())
        b.insert(QStringLiteral("star_dataset_id"), r.starDatasetId);
    if (!r.gasDatasetId.isEmpty())
        b.insert(QStringLiteral("gas_dataset_id"), r.gasDatasetId);
    if (!r.bhDatasetId.isEmpty())
        b.insert(QStringLiteral("bh_dataset_id"), r.bhDatasetId);
    if (r.definition.isEmpty() && r.membership == QLatin1String("aperture")) {
        b.insert(QStringLiteral("aperture"), r.aperture);
        b.insert(QStringLiteral("aperture_unit"), r.apertureUnit);
        b.insert(QStringLiteral("half_mass_search_kpc"), r.halfMassSearchKpc);
    }
    if (r.definition.isEmpty() && std::isfinite(r.centreSearchKpc) && r.centreSearchKpc > 0.0
        && r.centre != QLatin1String("catalogue"))
        b.insert(QStringLiteral("centre_search_kpc"), r.centreSearchKpc);
    if (r.mostMassive > 0)
        b.insert(QStringLiteral("most_massive"), static_cast<double>(r.mostMassive));
    if (!r.exportFormats.isEmpty()) {
        b.insert(QStringLiteral("export_formats"), QJsonArray::fromStringList(r.exportFormats));
        if (!r.exportBasename.isEmpty())
            b.insert(QStringLiteral("export_basename"), r.exportBasename);
    }
    return b;
}

// ── The answer ───────────────────────────────────────────────────────────────

/// The columns in the order the table shows them; any other column follows,
/// by name. A JSON object has no order of its own.
inline const QStringList &preferredColumns()
{
    static const QStringList columns{
        QStringLiteral("index"),               QStringLiteral("group"),
        QStringLiteral("central"),             QStringLiteral("stellar_mass_msun"),
        QStringLiteral("bh_mass_msun"),        QStringLiteral("gas_mass_msun"),
        QStringLiteral("sfr_msun_yr"),         QStringLiteral("catalogue_mass_msun"),
        QStringLiteral("bh_total_mass_msun"),  QStringLiteral("bh_id"),
        QStringLiteral("bh_distance_kpc"),     QStringLiteral("bh_distance_table"),
        QStringLiteral("star_mass_from_ids"),  QStringLiteral("n_star"),
        QStringLiteral("n_gas"),               QStringLiteral("n_bh"),
        QStringLiteral("half_mass_radius_kpc"), QStringLiteral("aperture_kpc"),
        QStringLiteral("centre_shift_kpc"),    QStringLiteral("x"),
        QStringLiteral("y"),                   QStringLiteral("z") };
    return columns;
}

/// A short name for a column, as a header and an axis show it.
inline QString columnTitle(const QString &name)
{
    static const QHash<QString, QString> titles{
        { QStringLiteral("index"), QStringLiteral("row") },
        { QStringLiteral("group"), QStringLiteral("group") },
        { QStringLiteral("central"), QStringLiteral("central") },
        { QStringLiteral("stellar_mass_msun"), QStringLiteral("M★") },
        { QStringLiteral("gas_mass_msun"), QStringLiteral("M_gas") },
        { QStringLiteral("sfr_msun_yr"), QStringLiteral("SFR") },
        { QStringLiteral("bh_mass_msun"), QStringLiteral("M_BH") },
        { QStringLiteral("bh_total_mass_msun"), QStringLiteral("M_BH (all)") },
        { QStringLiteral("catalogue_mass_msun"), QStringLiteral("M_catalogue") },
        { QStringLiteral("bh_id"), QStringLiteral("BH id") },
        { QStringLiteral("bh_distance_kpc"), QStringLiteral("BH distance") },
        { QStringLiteral("bh_distance_table"), QStringLiteral("BH distance (table units)") },
        { QStringLiteral("star_mass_from_ids"), QStringLiteral("M★ from ID list") },
        { QStringLiteral("n_star"), QStringLiteral("N_star") },
        { QStringLiteral("n_gas"), QStringLiteral("N_gas") },
        { QStringLiteral("n_bh"), QStringLiteral("N_BH") },
        { QStringLiteral("aperture_kpc"), QStringLiteral("aperture") },
        { QStringLiteral("half_mass_radius_kpc"), QStringLiteral("r_half") },
        { QStringLiteral("centre_shift_kpc"), QStringLiteral("centre shift") } };
    return titles.value(name, name);
}

/// The unit the backend declared for @p column, shown in brackets after its title.
inline QString columnLabel(const QString &name, const QString &unit)
{
    const QString title = columnTitle(name);
    return unit.isEmpty() ? title : QStringLiteral("%1 [%2]").arg(title, unit);
}

struct Result
{
    bool valid{ false };
    bool cancelled{ false };
    QString error;
    qint64 rows{ 0 };
    QStringList columns;                      ///< in display order
    QHash<QString, QVector<double>> table;    ///< NaN where the backend sent null
    /// The "bh_id" column as integers, 0 where there is none: a 64-bit ID must not pass
    /// through a double (the table above holds it as one, for showing).
    QVector<qint64> bhIds;
    QHash<QString, QString> units, descriptions;
    QJsonObject catalogue, definitions, cosmology, provenance, timing;
    QStringList warnings;
    QVector<visivo::profiles::PhaseExport> exports;
    /// The catalogue row of every table row, and the way back.
    QHash<qint64, int> rowOfIndex;

    bool has(const QString &column) const { return table.contains(column); }
    const QVector<double> &column(const QString &name) const
    {
        static const QVector<double> none;
        const auto it = table.constFind(name);
        return it == table.constEnd() ? none : it.value();
    }
    /// The catalogue row (what the window frames) of table row @p row; -1 out of range.
    qint64 indexAt(int row) const
    {
        const QVector<double> &index = column(QStringLiteral("index"));
        if (row < 0 || row >= index.size() || !std::isfinite(index[row]))
            return -1;
        return static_cast<qint64>(index[row]);
    }
    /// The table row of the object at catalogue row @p index; -1 when the run does not list it
    /// (a satellite with "centrals only", an object below a minimum).
    int rowOf(qint64 index) const { return rowOfIndex.value(index, -1); }

    std::optional<visivo::profiles::PhaseExport> exportOf(const QString &format) const
    {
        for (const visivo::profiles::PhaseExport &e : exports)
            if (e.format == format)
                return e;
        return std::nullopt;
    }
};

inline Result parse(const QJsonObject &object)
{
    Result out;
    out.valid = object.value(QStringLiteral("valid")).toBool(false);
    out.error = object.value(QStringLiteral("error")).toString();
    out.rows = static_cast<qint64>(object.value(QStringLiteral("rows")).toDouble(0));
    const QJsonObject table = object.value(QStringLiteral("table")).toObject();
    QStringList names = table.keys();
    for (const QString &name : preferredColumns())
        if (names.contains(name)) {
            out.columns << name;
            names.removeAll(name);
        }
    out.columns << names;
    for (const QString &name : std::as_const(out.columns))
        out.table.insert(name, visivo::profiles::detail::numbers(table.value(name)));
    for (const QJsonValue &v : table.value(QStringLiteral("bh_id")).toArray())
        out.bhIds.append(v.isDouble() ? v.toInteger(0) : 0);
    const QJsonObject units = object.value(QStringLiteral("units")).toObject();
    const QJsonObject descriptions = object.value(QStringLiteral("descriptions")).toObject();
    for (const QString &name : std::as_const(out.columns)) {
        out.units.insert(name, units.value(name).toString());
        out.descriptions.insert(name, descriptions.value(name).toString());
    }
    out.catalogue = object.value(QStringLiteral("catalogue")).toObject();
    out.definitions = object.value(QStringLiteral("definitions")).toObject();
    out.cosmology = object.value(QStringLiteral("cosmology")).toObject();
    out.provenance = object.value(QStringLiteral("provenance")).toObject();
    out.timing = object.value(QStringLiteral("timing_s")).toObject();
    for (const QJsonValue &w : object.value(QStringLiteral("warnings")).toArray())
        out.warnings << w.toString();
    for (const QJsonValue &v : object.value(QStringLiteral("exports")).toArray()) {
        const QJsonObject e = v.toObject();
        const QString name = e.value(QStringLiteral("workspace_filename")).toString();
        if (!name.isEmpty())
            out.exports.append({ e.value(QStringLiteral("format")).toString(), name,
                                 static_cast<qint64>(e.value(QStringLiteral("size")).toDouble(0)) });
    }
    // Columns that disagree in length would put a value on the wrong object.
    if (out.valid) {
        for (const QString &name : std::as_const(out.columns))
            if (out.table.value(name).size() != out.rows) {
                out.valid = false;
                out.error = QStringLiteral("The answer's column %1 has %2 values for %3 objects.")
                                    .arg(name).arg(out.table.value(name).size()).arg(out.rows);
                break;
            }
    }
    if (out.valid) {
        const QVector<double> &index = out.column(QStringLiteral("index"));
        for (int row = 0; row < index.size(); ++row)
            if (std::isfinite(index[row]))
                out.rowOfIndex.insert(static_cast<qint64>(index[row]), row);
    }
    return out;
}

// ── Choosing and filtering what is shown ─────────────────────────────────────

/// The columns that can be put on an axis: not the row number or the flags.
inline bool isPlottable(const QString &column)
{
    return column != QLatin1String("index") && column != QLatin1String("group")
           && column != QLatin1String("central") && column != QLatin1String("bh_id");
}

/// The preset axes: M★ against M_BH when the answer has both; else the first
/// two plottable columns, so a catalogue run still opens on something.
inline std::optional<std::pair<QString, QString>> presetAxes(const Result &r)
{
    const QString x = QStringLiteral("stellar_mass_msun"), y = QStringLiteral("bh_mass_msun");
    if (r.has(x) && r.has(y))
        return std::make_pair(x, y);
    QStringList usable;
    for (const QString &c : r.columns)
        if (isPlottable(c))
            usable << c;
    if (usable.size() < 2)
        return std::nullopt;
    return std::make_pair(usable[0], usable[1]);
}

/// A condition on one column of the table; an empty column keeps every row.
struct RowFilter
{
    QString column;
    double min{ -std::numeric_limits<double>::infinity() };
    double max{ std::numeric_limits<double>::infinity() };
    /// Rows with no value in the column (an object with no black hole) stay only when
    /// the filter has no column; a limit on a value cannot be met by no value.
    bool matches(const Result &r, int row) const
    {
        if (column.isEmpty())
            return true;
        const QVector<double> &values = r.column(column);
        if (row < 0 || row >= values.size())
            return false;
        const double v = values[row];
        return std::isfinite(v) && v >= min && v <= max;
    }
};

/// The table rows that pass @p filter, in the table's order.
inline QVector<int> rowsPassing(const Result &r, const RowFilter &filter)
{
    QVector<int> out;
    out.reserve(static_cast<int>(r.rows));
    for (int row = 0; row < r.rows; ++row)
        if (filter.matches(r, row))
            out.append(row);
    return out;
}

/// The points of a scatter plot: the rows of @p rows with a value on both axes (and a
/// positive one on a logarithmic axis, which cannot draw zero).
struct Points
{
    QVector<double> x, y;
    QVector<int> row;   ///< the table row of each point
    qint64 dropped{ 0 };   ///< rows that pass the filter but cannot be drawn
};

inline Points plotPoints(const Result &r, const QString &xColumn, const QString &yColumn,
                         bool logX, bool logY, const QVector<int> &rows)
{
    Points p;
    const QVector<double> &xs = r.column(xColumn), &ys = r.column(yColumn);
    for (const int row : rows) {
        if (row < 0 || row >= xs.size() || row >= ys.size())
            continue;
        const double x = xs[row], y = ys[row];
        if (!std::isfinite(x) || !std::isfinite(y) || (logX && x <= 0.0) || (logY && y <= 0.0)) {
            ++p.dropped;
            continue;
        }
        p.x.append(x);
        p.y.append(y);
        p.row.append(row);
    }
    return p;
}

/// The point nearest to a click, in pixels, within @p tolerancePx; -1 when none is
/// that near. @p xPixel and @p yPixel are the points on screen, @p x, @p y the click.
inline int nearestPoint(const QVector<double> &xPixel, const QVector<double> &yPixel, double x,
                        double y, double tolerancePx)
{
    int best = -1;
    double bestSquared = tolerancePx * tolerancePx;
    const int n = static_cast<int>(std::min(xPixel.size(), yPixel.size()));
    for (int i = 0; i < n; ++i) {
        const double dx = xPixel[i] - x, dy = yPixel[i] - y;
        const double d = dx * dx + dy * dy;
        if (d <= bestSquared) {
            bestSquared = d;
            best = i;
        }
    }
    return best;
}

// ── The observed relations ───────────────────────────────────────────────────

/// An observed relation log10(M_BH / Msun) = alpha + beta log10(M / pivot), with
/// its intrinsic scatter in dex about it.
struct Relation
{
    QString id, name, reference, note;
    double alpha{ 0.0 };   ///< log10 of M_BH in Msun at the pivot mass
    double beta{ 1.0 };
    double pivotMsun{ 1.0e11 };
    double scatterDex{ 0.0 };

    double log10Mbh(double massMsun) const { return alpha + beta * std::log10(massMsun / pivotMsun); }
    double mbh(double massMsun) const { return std::pow(10.0, log10Mbh(massMsun)); }
};

/// The relations of black-hole mass with the mass of the bulge, as published. They are
/// relations with the BULGE mass of observed galaxies: the stellar mass of a whole
/// galaxy (or of a halo) is larger by the disc, so a simulated object's total stellar
/// mass lies to the right of where its bulge would, and the comparison says which.
inline const QVector<Relation> &relations()
{
    // Kormendy & Ho 2013, ARA&A 51, 511, Eq. 10 (classical bulges and ellipticals, the
    // symmetric least-squares fit that leaves out the "monsters"):
    //   M_BH / 1e9 Msun = 0.49 (+0.06 -0.05) (M_bulge / 1e11 Msun)^(1.16 +- 0.08),
    //   intrinsic scatter 0.29 dex.
    // Checked against arXiv:1304.7762; log10(0.49 * 1e9) = 8.690.
    //
    // McConnell & Ma 2013, ApJ 764, 184, Table 2 and abstract (35 galaxies with
    // dynamical bulge masses, MPFITEXY):
    //   log10(M_BH / Msun) = 8.46 (+-0.08) + 1.05 (+-0.11) log10(M_bulge / 1e11 Msun),
    //   intrinsic scatter 0.34 dex.
    // Checked against arXiv:1211.2816.
    static const QVector<Relation> list{
        { QStringLiteral("kh13"), QStringLiteral("Kormendy & Ho 2013"),
          QStringLiteral("Kormendy & Ho 2013, ARA&A 51, 511 (Eq. 10)"),
          QStringLiteral("classical bulges and ellipticals: M_BH / 1e9 Msun = 0.49 "
                         "(M_bulge / 1e11 Msun)^1.16"),
          std::log10(0.49e9), 1.16, 1.0e11, 0.29 },
        { QStringLiteral("mm13"), QStringLiteral("McConnell & Ma 2013"),
          QStringLiteral("McConnell & Ma 2013, ApJ 764, 184 (Table 2)"),
          QStringLiteral("log M_BH = 8.46 + 1.05 log (M_bulge / 1e11 Msun)"), 8.46, 1.05, 1.0e11,
          0.34 } };
    return list;
}

inline const Relation *relationById(const QString &id)
{
    for (const Relation &r : relations())
        if (r.id == id)
            return &r;
    return nullptr;
}

/// A relation is of a bulge mass and a black-hole mass: it can be put over a plot that has
/// the stellar mass on x and a black-hole mass on y (the columns are in Msun).
inline bool relationApplies(const QString &xColumn, const QString &yColumn)
{
    return xColumn == QLatin1String("stellar_mass_msun")
           && (yColumn == QLatin1String("bh_mass_msun")
               || yColumn == QLatin1String("bh_total_mass_msun"));
}

/// The curve of a relation over [@p xMin, @p xMax] (Msun, both positive), on @p n points
/// spaced in the logarithm, with the lines @p scatterDex above and below it.
struct Curve
{
    QVector<double> x, y, low, high;
};

inline Curve relationCurve(const Relation &relation, double xMin, double xMax, int n = 64)
{
    Curve c;
    if (!(xMin > 0.0) || !(xMax > xMin) || n < 2)
        return c;
    const double lo = std::log10(xMin), hi = std::log10(xMax);
    const double spread = std::pow(10.0, relation.scatterDex);
    for (int i = 0; i < n; ++i) {
        const double x = std::pow(10.0, lo + (hi - lo) * i / (n - 1));
        const double y = relation.mbh(x);
        c.x.append(x);
        c.y.append(y);
        c.low.append(y / spread);
        c.high.append(y * spread);
    }
    return c;
}

/// How many of the plotted points lie within the scatter of @p relation (a fraction of
/// those with a mass of both kinds); NaN when none can be told.
inline double fractionWithinScatter(const Relation &relation, const Points &p)
{
    int tested = 0, within = 0;
    for (int i = 0; i < p.x.size(); ++i) {
        if (!(p.x[i] > 0.0) || !(p.y[i] > 0.0))
            continue;
        ++tested;
        if (std::abs(std::log10(p.y[i]) - relation.log10Mbh(p.x[i])) <= relation.scatterDex)
            ++within;
    }
    return tested > 0 ? static_cast<double>(within) / tested : kNaN;
}

/// @p path with one @p suffix ("png") at its end: added when missing, and a suffix the
/// file dialog repeated ("op.png.png", as a native picker does when the name typed already
/// has it) cut back to one. Case of an existing suffix is kept.
inline QString withFileSuffix(QString path, const QString &suffix)
{
    if (path.isEmpty() || suffix.isEmpty())
        return path;
    const QString dot = QStringLiteral(".") + suffix;
    if (!path.endsWith(dot, Qt::CaseInsensitive))
        return path + dot;
    while (path.size() > 2 * dot.size() && path.endsWith(dot + dot, Qt::CaseInsensitive))
        path.chop(dot.size());
    return path;
}

}   // namespace visivo::objprops

#endif
