#ifndef MASSFUNCTIONS_H
#define MASSFUNCTIONS_H

// MassFunctions.h
// The galaxy stellar mass function and the black-hole luminosity function of a
// simulated box (issue #602): the number of objects per comoving volume and per
// dex, with Poisson errors, from the object table of #596 (the stellar masses)
// and from the accretion rate of every black hole of the snapshot (the BHMD
// block, read by /v1/tasks/box_population together with the box's volume).
//
// Header-only, no widgets and no VTK, so it can be tested. The one binning
// below serves both functions; the backend returns the unbinned rates, so the
// efficiency, the bin width and the volume can change without reading the
// snapshot again. The files written here (CSV, FITS) carry every definition.

#include "ParticleProfiles.h"   // the null-aware number readers

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

namespace visivo::massfn {

inline constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// ── Luminosity from the accretion rate ───────────────────────────────────────

/// The constants of the backend's reader (gadget_snapshot.MSUN_G, YEAR_S): the same
/// numbers on both sides, so that 1 Msun/yr is the same number of g/s here and there.
inline constexpr double kMsunG = 1.989e33;
inline constexpr double kYearS = 3.15576e7;
inline constexpr double kLightCmS = 2.99792458e10;
/// The radiative efficiency the luminosity starts from: L = eps * Mdot * c^2.
inline constexpr double kDefaultEfficiency = 0.1;

/// erg/s that one Msun/yr is, as mass: Mdot * c^2 (5.66e46 for 1 Msun/yr).
inline double ergPerSecondPerMsunYr()
{
    return kMsunG / kYearS * kLightCmS * kLightCmS;
}

/// The bolometric luminosity, erg/s, of a black hole accreting @p mdotMsunYr Msun/yr at
/// radiative efficiency @p efficiency: L = eps Mdot c^2. The accretion rate is the one the
/// snapshot states; a code that stores the growth rate of the black hole (Mdot (1 - eps))
/// would need Mdot / (1 - eps).
inline double bolometricLuminosity(double mdotMsunYr, double efficiency)
{
    return efficiency * mdotMsunYr * ergPerSecondPerMsunYr();
}

// ── What the backend says about the box ──────────────────────────────────────

/// The comoving volume of the box, under both conventions of h, and what says that it is a
/// zoom-in: the particles of the types of a low-resolution region.
struct Volume
{
    double mpc3{ kNaN };      ///< comoving Mpc^3 (the snapshot's h removed from the lengths)
    double mpcH3{ kNaN };     ///< comoving (Mpc/h)^3
    double h{ kNaN };         ///< the header's
    double redshift{ kNaN };
    bool cosmological{ true };
    bool zoomSuspected{ false };
    QString lowResolution;    ///< "type 2: 543870, type 3: 1606625"
    QStringList notes;
};

struct Population
{
    bool valid{ false };
    bool cancelled{ false };
    QString error;
    Volume volume;
    bool haveBlackHoles{ false };
    qint64 blackHoles{ 0 }, accreting{ 0 };
    QVector<double> ratesMsunYr;   ///< the accreting black holes' Mdot, Msun/yr
    QString definition;            ///< what the rate is, in the backend's words
    QStringList warnings;
};

/// The body of POST /v1/tasks/box_population: @p datasetId any particle table of the
/// snapshot (the header gives the box), @p blackHoleDatasetId its type 5 table, or empty for
/// the volume alone.
inline QJsonObject populationBody(const QString &datasetId, const QString &blackHoleDatasetId)
{
    QJsonObject body{ { QStringLiteral("dataset_id"), datasetId } };
    if (!blackHoleDatasetId.isEmpty())
        body.insert(QStringLiteral("bh_dataset_id"), blackHoleDatasetId);
    return body;
}

inline Population parsePopulation(const QJsonObject &object)
{
    Population out;
    out.valid = object.value(QStringLiteral("valid")).toBool(false);
    out.error = object.value(QStringLiteral("error")).toString();
    const QJsonObject v = object.value(QStringLiteral("volume")).toObject();
    out.volume.mpc3 = visivo::profiles::detail::number(v.value(QStringLiteral("volume_mpc3")));
    out.volume.mpcH3 = visivo::profiles::detail::number(v.value(QStringLiteral("volume_mpc_h3")));
    out.volume.h = visivo::profiles::detail::number(v.value(QStringLiteral("hubble_param")));
    out.volume.redshift = visivo::profiles::detail::number(v.value(QStringLiteral("redshift")));
    out.volume.cosmological = v.value(QStringLiteral("cosmological")).toBool(true);
    out.volume.zoomSuspected = v.value(QStringLiteral("zoom_suspected")).toBool(false);
    const QJsonObject low = v.value(QStringLiteral("low_resolution_particles")).toObject();
    QStringList parts;
    for (auto it = low.begin(); it != low.end(); ++it)
        parts << QStringLiteral("type %1: %2").arg(it.key()).arg(static_cast<qint64>(it.value().toDouble()));
    out.volume.lowResolution = parts.join(QStringLiteral(", "));
    for (const QJsonValue &n : v.value(QStringLiteral("notes")).toArray())
        out.volume.notes << n.toString();
    const QJsonObject b = object.value(QStringLiteral("black_holes")).toObject();
    out.haveBlackHoles = !b.isEmpty();
    out.blackHoles = static_cast<qint64>(b.value(QStringLiteral("n_total")).toDouble(0));
    out.accreting = static_cast<qint64>(b.value(QStringLiteral("n_accreting")).toDouble(0));
    out.ratesMsunYr = visivo::profiles::detail::numbers(b.value(QStringLiteral("rates_msun_yr")));
    out.definition = b.value(QStringLiteral("definition")).toString();
    for (const QJsonValue &w : object.value(QStringLiteral("warnings")).toArray())
        out.warnings << w.toString();
    if (out.valid && out.haveBlackHoles && out.ratesMsunYr.size() != out.accreting) {
        out.valid = false;
        out.error = QStringLiteral("The answer lists %1 accretion rates for %2 accreting black holes.")
                            .arg(out.ratesMsunYr.size()).arg(out.accreting);
    }
    if (out.valid && !(out.volume.mpc3 > 0.0)) {
        out.valid = false;
        out.error = QStringLiteral("The answer has no volume of the box.");
    }
    return out;
}

// ── The function ─────────────────────────────────────────────────────────────

struct Bin
{
    double logLo{ 0 }, logHi{ 0 };
    qint64 count{ 0 };
    double phi{ kNaN }, phiError{ kNaN };      ///< per comoving Mpc^3 per dex (per dex when no volume)
    double phiH{ kNaN }, phiHError{ kNaN };    ///< per comoving (Mpc/h)^3 per dex
    double logCentre() const { return 0.5 * (logLo + logHi); }
};

struct Function
{
    QString name;               ///< "SMF" or "BHLF"
    double width{ 0 };          ///< dex
    double volumeMpc3{ kNaN };  ///< NaN: not normalised, the bins are counts per dex
    double h{ kNaN };
    double minLog{ kNaN };      ///< objects below it were left out (NaN: none)
    qint64 used{ 0 };           ///< objects counted
    qint64 dropped{ 0 };        ///< no value, or not positive
    qint64 belowMinimum{ 0 };
    QVector<Bin> bins;          ///< every bin from the lowest to the highest value, empty ones too

    bool normalised() const { return std::isfinite(volumeMpc3) && volumeMpc3 > 0.0; }
};

/// Number density per dex of the logarithms @p logValues: Phi = N / (V dlog), in bins of
/// @p width dex whose edges are multiples of it (so two runs share their bins), with the
/// Poisson error sqrt(N) / (V dlog). @p volumeMpc3 is the comoving volume; NaN gives counts
/// per dex. @p h, when known, adds the density in (Mpc/h)^-3: V in (Mpc/h)^3 is V h^3, so
/// Phi_h = Phi / h^3. Values that are not finite, and those below @p minLog (NaN: none), are
/// left out and counted.
inline Function makeFunction(const QString &name, const QVector<double> &logValues, double width,
                             double volumeMpc3, double h, double minLog = kNaN)
{
    Function f;
    f.name = name;
    f.width = width;
    f.volumeMpc3 = volumeMpc3;
    f.h = h;
    f.minLog = minLog;
    if (!(width > 0.0))
        return f;
    QVector<double> kept;
    kept.reserve(logValues.size());
    for (const double v : logValues) {
        if (!std::isfinite(v)) {
            ++f.dropped;
        } else if (std::isfinite(minLog) && v < minLog) {
            ++f.belowMinimum;
        } else {
            kept.append(v);
        }
    }
    f.used = kept.size();
    if (kept.isEmpty())
        return f;
    // A value written on an edge (8.2 for the edge of 0.2 dex bins) belongs to the bin that
    // starts there, whatever the last bit of the division says.
    constexpr double kEdgeSlack = 1.0e-9;
    const auto [lo, hi] = std::minmax_element(kept.cbegin(), kept.cend());
    const qint64 first = static_cast<qint64>(std::floor(*lo / width + kEdgeSlack));
    const qint64 last = static_cast<qint64>(std::floor(*hi / width + kEdgeSlack));
    f.bins.resize(static_cast<int>(last - first + 1));
    for (qint64 i = first; i <= last; ++i) {
        Bin &b = f.bins[static_cast<int>(i - first)];
        b.logLo = static_cast<double>(i) * width;
        b.logHi = static_cast<double>(i + 1) * width;
    }
    for (const double v : kept) {
        const qint64 i = static_cast<qint64>(std::floor(v / width + kEdgeSlack));
        ++f.bins[static_cast<int>(i - first)].count;
    }
    const double volume = f.normalised() ? volumeMpc3 : 1.0;
    const double perH3 = std::isfinite(h) && h > 0.0 && f.normalised() ? 1.0 / (h * h * h) : kNaN;
    for (Bin &b : f.bins) {
        b.phi = static_cast<double>(b.count) / (volume * width);
        b.phiError = std::sqrt(static_cast<double>(b.count)) / (volume * width);
        if (std::isfinite(perH3)) {
            b.phiH = b.phi * perH3;
            b.phiHError = b.phiError * perH3;
        }
    }
    return f;
}

/// log10 of the stellar masses (Msun) of the table; no mass, or one that is not positive, is NaN.
inline QVector<double> logOf(const QVector<double> &values)
{
    QVector<double> out;
    out.reserve(values.size());
    for (const double v : values)
        out.append(std::isfinite(v) && v > 0.0 ? std::log10(v) : kNaN);
    return out;
}

/// log10 of the bolometric luminosity (erg/s) of each black hole, from its accretion rate.
inline QVector<double> logLuminosities(const QVector<double> &ratesMsunYr, double efficiency)
{
    QVector<double> out;
    out.reserve(ratesMsunYr.size());
    for (const double r : ratesMsunYr)
        out.append(std::isfinite(r) && r > 0.0 && efficiency > 0.0
                           ? std::log10(bolometricLuminosity(r, efficiency)) : kNaN);
    return out;
}

// ── The observed function ────────────────────────────────────────────────────

/// Baldry et al. 2012 (MNRAS 421, 621; GAMA, z < 0.06; Chabrier IMF; h = 0.7), the double
/// Schechter function of Table 1: with x = M / M*, per dex
///   Phi = ln10 exp(-x) x [phi1 x^alpha1 + phi2 x^alpha2]   in Mpc^-3 dex^-1.
inline constexpr double kBaldryLogMStar = 10.66;
inline constexpr double kBaldryPhi1 = 3.96e-3;
inline constexpr double kBaldryAlpha1 = -0.35;
inline constexpr double kBaldryPhi2 = 0.79e-3;
inline constexpr double kBaldryAlpha2 = -1.47;
inline constexpr double kBaldryH = 0.7;

inline double baldry2012(double logMass)
{
    const double x = std::pow(10.0, logMass - kBaldryLogMStar);
    return std::log(10.0) * std::exp(-x) * x
           * (kBaldryPhi1 * std::pow(x, kBaldryAlpha1) + kBaldryPhi2 * std::pow(x, kBaldryAlpha2));
}

// ── The files ────────────────────────────────────────────────────────────────

/// The text the files and the figure carry, one line per entry: what each number means.
inline QString columnNote(const Function &f)
{
    const QString per = f.normalised() ? QStringLiteral("per comoving Mpc^3 per dex")
                                       : QStringLiteral("per dex (no volume: counts)");
    return QStringLiteral("phi = N / (V dlog) %1; error = sqrt(N) / (V dlog) (Poisson); "
                          "phi_h = phi / h^3, per comoving (Mpc/h)^3 per dex").arg(per);
}

namespace detail {

inline QString number(double v)
{
    return std::isfinite(v) ? QString::number(v, 'g', 9) : QString();
}

}   // namespace detail

/// Both functions as one CSV: a line per bin, the function in its first column, and the
/// definitions on the first lines as comments.
inline QString toCsv(const QVector<Function> &functions, const QStringList &definitions)
{
    QString out;
    for (const QString &line : definitions)
        out += QStringLiteral("# ") + line + QLatin1Char('\n');
    out += QStringLiteral("function,log10_x_low,log10_x_high,log10_x_centre,count,phi,phi_error,"
                          "phi_h,phi_h_error\n");
    for (const Function &f : functions)
        for (const Bin &b : f.bins)
            out += QStringLiteral("%1,%2,%3,%4,%5,%6,%7,%8,%9\n")
                           .arg(f.name, detail::number(b.logLo), detail::number(b.logHi),
                                detail::number(b.logCentre()), QString::number(b.count),
                                detail::number(b.phi), detail::number(b.phiError),
                                detail::number(b.phiH), detail::number(b.phiHError));
    return out;
}

namespace detail {

/// One 80-character header card.
inline QByteArray card(const QString &text)
{
    // FITS headers are printable ASCII only: accents lose their mark ('é' -> 'e'), anything
    // else that is not printable becomes '?'.
    QByteArray bytes;
    for (const QChar c : text.normalized(QString::NormalizationForm_D)) {
        const char16_t u = c.unicode();
        if (u >= 0x20 && u < 0x7f)
            bytes += static_cast<char>(u);
        else if (c.category() != QChar::Mark_NonSpacing)
            bytes += '?';
    }
    bytes = bytes.left(80);
    return bytes.leftJustified(80, ' ');
}

inline QByteArray keyCard(const QString &key, const QString &value, const QString &comment = {})
{
    QString body = QStringLiteral("%1= %2").arg(key.leftJustified(8), value.rightJustified(20));
    if (!comment.isEmpty())
        body += QStringLiteral(" / ") + comment;
    return card(body);
}

inline QByteArray stringCard(const QString &key, const QString &value)
{
    // Cut at the card's width without halving a doubled quote.
    QString quoted;
    for (const QChar c : value) {
        const int need = c == QLatin1Char('\'') ? 2 : 1;
        if (quoted.size() + need > 68)
            break;
        quoted += c == QLatin1Char('\'') ? QStringLiteral("''") : QString(c);
    }
    return card(QStringLiteral("%1= '%2'").arg(key.leftJustified(8), quoted));
}

/// COMMENT cards of @p text, cut at word boundaries to the 72 characters a card holds.
inline QByteArray commentCards(const QString &text)
{
    QByteArray out;
    QString line;
    const QStringList words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const auto flush = [&]() {
        if (!line.isEmpty())
            out += card(QStringLiteral("COMMENT ") + line);
        line.clear();
    };
    for (QString word : words) {
        while (word.size() > 72) {
            flush();
            line = word.left(72);
            word = word.mid(72);
            flush();
        }
        if (!line.isEmpty() && line.size() + 1 + word.size() > 72)
            flush();
        line += (line.isEmpty() ? QString() : QStringLiteral(" ")) + word;
    }
    flush();
    return out;
}

inline QByteArray padded(QByteArray block, char fill)
{
    const int rest = block.size() % 2880;
    if (rest)
        block.append(QByteArray(2880 - rest, fill));
    return block;
}

inline void appendBigEndian(QByteArray &out, double v)
{
    quint64 bits;
    static_assert(sizeof(bits) == sizeof(v));
    std::memcpy(&bits, &v, sizeof bits);
    for (int shift = 56; shift >= 0; shift -= 8)
        out.append(static_cast<char>((bits >> shift) & 0xFF));
}

}   // namespace detail

/// Both functions as a FITS file: an empty primary header and one binary table per function
/// (extension SMF, BHLF), a double per column (the counts too), the definitions as COMMENT
/// cards of every extension.
inline QByteArray toFits(const QVector<Function> &functions, const QStringList &definitions,
                         const QVector<std::pair<QString, QString>> &cards = {})
{
    using namespace detail;
    QByteArray file;
    QByteArray primary = keyCard(QStringLiteral("SIMPLE"), QStringLiteral("T"))
                         + keyCard(QStringLiteral("BITPIX"), QStringLiteral("8"))
                         + keyCard(QStringLiteral("NAXIS"), QStringLiteral("0"))
                         + keyCard(QStringLiteral("EXTEND"), QStringLiteral("T"))
                         + stringCard(QStringLiteral("CREATOR"),
                                      QStringLiteral("VisIVO Visual Analytics mass functions"));
    primary += card(QStringLiteral("END"));
    file += padded(primary, ' ');
    static const char *const columns[] = { "LOG_LOW", "LOG_HIGH", "LOG_CENTRE", "COUNT", "PHI",
                                           "PHI_ERR", "PHI_H", "PHI_H_ERR" };
    constexpr int nColumns = 8;
    for (const Function &f : functions) {
        QByteArray header = stringCard(QStringLiteral("XTENSION"), QStringLiteral("BINTABLE"))
                            + keyCard(QStringLiteral("BITPIX"), QStringLiteral("8"))
                            + keyCard(QStringLiteral("NAXIS"), QStringLiteral("2"))
                            + keyCard(QStringLiteral("NAXIS1"), QString::number(8 * nColumns))
                            + keyCard(QStringLiteral("NAXIS2"), QString::number(f.bins.size()))
                            + keyCard(QStringLiteral("PCOUNT"), QStringLiteral("0"))
                            + keyCard(QStringLiteral("GCOUNT"), QStringLiteral("1"))
                            + keyCard(QStringLiteral("TFIELDS"), QString::number(nColumns));
        for (int c = 0; c < nColumns; ++c) {
            header += stringCard(QStringLiteral("TTYPE%1").arg(c + 1), QLatin1String(columns[c]));
            header += stringCard(QStringLiteral("TFORM%1").arg(c + 1), QStringLiteral("1D"));
        }
        header += stringCard(QStringLiteral("EXTNAME"), f.name);
        header += keyCard(QStringLiteral("BIN_DEX"), QString::number(f.width, 'g', 9),
                          QStringLiteral("bin width"));
        header += keyCard(QStringLiteral("NUSED"), QString::number(f.used),
                          QStringLiteral("objects counted"));
        if (f.normalised())
            header += keyCard(QStringLiteral("VOL_MPC3"), QString::number(f.volumeMpc3, 'g', 12),
                              QStringLiteral("comoving volume, Mpc^3"));
        if (std::isfinite(f.h))
            header += keyCard(QStringLiteral("HUBBLE"), QString::number(f.h, 'g', 9), QStringLiteral("h"));
        for (const auto &[key, value] : cards)
            header += stringCard(key.left(8), value);
        header += commentCards(columnNote(f));
        for (const QString &line : definitions)
            header += commentCards(line);
        header += card(QStringLiteral("END"));
        file += padded(header, ' ');
        QByteArray data;
        for (const Bin &b : f.bins)
            for (const double v : { b.logLo, b.logHi, b.logCentre(), static_cast<double>(b.count),
                                    b.phi, b.phiError, b.phiH, b.phiHError })
                appendBigEndian(data, v);   // NaN where not known
        file += padded(data, '\0');
    }
    return file;
}

/// @p text broken into lines of at most @p width characters at spaces (a word longer than
/// the width stays whole): a figure's caption has no wrapping of its own.
inline QStringList wrapText(const QString &text, int width)
{
    QStringList lines;
    QString line;
    for (const QString &word : text.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        if (!line.isEmpty() && line.size() + 1 + word.size() > width) {
            lines << line;
            line.clear();
        }
        line += (line.isEmpty() ? QString() : QStringLiteral(" ")) + word;
    }
    if (!line.isEmpty())
        lines << line;
    return lines;
}

}   // namespace visivo::massfn

#endif
