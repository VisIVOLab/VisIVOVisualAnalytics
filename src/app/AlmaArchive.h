#ifndef AlmaArchive_h
#define AlmaArchive_h

// AlmaArchive.h
// Opening ALMA Science Archive products from a search, fetched by the backend (issue
// #497), as the backend's routes take and answer it: POST /v1/alma/search (an
// ObsCore TAP query), POST /v1/alma/products (what a DataLink lists, with the
// size of each file), POST /v1/alma/preview and POST /v1/tasks/alma_fetch (the
// product brought to the backend, whole or as a SODA cutout). The archive is
// searched and the file fetched by the BACKEND, so a remote backend fetches next
// to itself and nothing passes through this computer; this header holds what
// the window needs on this side: the requests, the answers parsed, the words,
// and the rule on when a size has to be asked about first. Header-only and free
// of widgets so the unit tests reach it.

#include "ByteSize.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace visivo::alma {

inline constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
inline constexpr double kLightSpeed = 299792458.0;

/// A whole product above this is asked about first: a cube of tens of GB is
/// a thing to decide, not to click through.
inline constexpr qint64 kConfirmBytes = qint64(1) << 30;

// ── search ───────────────────────────────────────────────────────────────────

struct SearchRequest
{
    /// A source name (resolved by the backend), or empty when a position is given.
    QString target;
    double ra{ kNaN };       ///< ICRS degrees
    double dec{ kNaN };
    double radiusDeg{ 30.0 / 3600.0 };
    QString band;            ///< "1".."10", empty: any
    double freqMinGhz{ kNaN };
    double freqMaxGhz{ kNaN };
    bool images{ true };
    bool cubes{ true };
    bool ariL{ false };
    bool publicOnly{ false };
    int maxRows{ 500 };
};

inline QJsonObject searchBody(const SearchRequest &r)
{
    QJsonObject body;
    if (!r.target.trimmed().isEmpty())
        body.insert(QStringLiteral("target"), r.target.trimmed());
    if (std::isfinite(r.ra) && std::isfinite(r.dec)) {
        body.insert(QStringLiteral("ra"), r.ra);
        body.insert(QStringLiteral("dec"), r.dec);
    }
    body.insert(QStringLiteral("radius_deg"), r.radiusDeg);
    if (!r.band.isEmpty())
        body.insert(QStringLiteral("band"), r.band);
    if (std::isfinite(r.freqMinGhz))
        body.insert(QStringLiteral("freq_min_ghz"), r.freqMinGhz);
    if (std::isfinite(r.freqMaxGhz))
        body.insert(QStringLiteral("freq_max_ghz"), r.freqMaxGhz);
    QJsonArray kinds;
    if (r.images)
        kinds.append(QStringLiteral("image"));
    if (r.cubes)
        kinds.append(QStringLiteral("cube"));
    body.insert(QStringLiteral("kinds"), kinds);
    body.insert(QStringLiteral("ari_l"), r.ariL);
    body.insert(QStringLiteral("public_only"), r.publicOnly);
    body.insert(QStringLiteral("max_rows"), r.maxRows);
    return body;
}

/// What the Target box holds: a name, or a position in degrees ("160.99 11.70")
/// or sexagesimal ("10:43:57.7 +11:42:13"; right ascension in hours).
struct TargetText
{
    QString name;
    double ra{ kNaN };
    double dec{ kNaN };
    bool isPosition() const { return std::isfinite(ra) && std::isfinite(dec); }
};

/// A "dd:mm:ss.s" / "dd mm ss" value as a number, with its sign; nullopt when it is not one.
inline std::optional<double> sexagesimal(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return std::nullopt;
    const bool negative = trimmed.startsWith(QLatin1Char('-'));
    QString body = trimmed;
    if (body.startsWith(QLatin1Char('-')) || body.startsWith(QLatin1Char('+')))
        body.remove(0, 1);
    const QStringList parts = body.split(QLatin1Char(':'));
    if (parts.size() < 1 || parts.size() > 3)
        return std::nullopt;
    double value = 0.0;
    double scale = 1.0;
    for (const QString &part : parts) {
        bool ok = false;
        const double piece = part.toDouble(&ok);
        if (!ok || piece < 0.0 || !std::isfinite(piece))
            return std::nullopt;
        value += piece / scale;
        scale *= 60.0;
    }
    return negative ? -value : value;
}

inline TargetText parseTarget(const QString &text)
{
    TargetText out;
    const QString trimmed = text.simplified();
    out.name = trimmed;
    // A comma between the two numbers is as good as a blank.
    QString spaced = trimmed;
    spaced.replace(QLatin1Char(','), QLatin1Char(' '));
    const QStringList pair = spaced.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (pair.size() != 2)
        return out;
    const bool sexa = pair.at(0).contains(QLatin1Char(':'));
    std::optional<double> a;
    if (sexa) {
        a = sexagesimal(pair.at(0));
    } else {
        bool ok = false;
        const double degrees = pair.at(0).toDouble(&ok);
        if (ok)
            a = degrees;
    }
    const std::optional<double> d = sexagesimal(pair.at(1));
    if (!a || !d)
        return out;
    const double ra = sexa ? *a * 15.0 : *a;
    if (!(ra >= 0.0 && ra <= 360.0) || !(std::fabs(*d) <= 90.0))
        return out;
    out.ra = ra;
    out.dec = *d;
    out.name.clear();
    return out;
}

struct Observation
{
    QString id;
    QString member;
    QString target;
    QString project;
    QString collection;
    bool ariL{ false };
    QStringList bands;
    QStringList kinds;
    double ra{ kNaN };
    double dec{ kNaN };
    double fovDeg{ kNaN };
    double freqMinGhz{ kNaN };
    double freqMaxGhz{ kNaN };
    double resolutionArcsec{ kNaN };
    int windows{ 0 };
    QString released;
    bool isPublic{ false };
    QString datalinkUrl;
    qint64 estimatedBytes{ 0 };
};

inline double jsonNumber(const QJsonValue &v)
{
    return v.isDouble() ? v.toDouble() : kNaN;
}

inline QStringList jsonStrings(const QJsonValue &v)
{
    QStringList out;
    for (const QJsonValue &item : v.toArray())
        out << item.toString();
    return out;
}

inline Observation parseObservation(const QJsonObject &o)
{
    Observation r;
    r.id = o.value(QStringLiteral("id")).toString();
    r.member = o.value(QStringLiteral("member")).toString();
    r.target = o.value(QStringLiteral("target")).toString();
    r.project = o.value(QStringLiteral("project")).toString();
    r.collection = o.value(QStringLiteral("collection")).toString();
    r.ariL = o.value(QStringLiteral("ari_l")).toBool();
    r.bands = jsonStrings(o.value(QStringLiteral("bands")));
    r.kinds = jsonStrings(o.value(QStringLiteral("kinds")));
    r.ra = jsonNumber(o.value(QStringLiteral("ra")));
    r.dec = jsonNumber(o.value(QStringLiteral("dec")));
    r.fovDeg = jsonNumber(o.value(QStringLiteral("fov_deg")));
    r.freqMinGhz = jsonNumber(o.value(QStringLiteral("freq_min_ghz")));
    r.freqMaxGhz = jsonNumber(o.value(QStringLiteral("freq_max_ghz")));
    r.resolutionArcsec = jsonNumber(o.value(QStringLiteral("resolution_arcsec")));
    r.windows = o.value(QStringLiteral("windows")).toInt();
    r.released = o.value(QStringLiteral("released")).toString();
    r.isPublic = o.value(QStringLiteral("public")).toBool();
    r.datalinkUrl = o.value(QStringLiteral("datalink_url")).toString();
    r.estimatedBytes = static_cast<qint64>(o.value(QStringLiteral("estimated_bytes")).toDouble());
    return r;
}

struct SearchResult
{
    bool valid{ false };
    QString error;
    QString resolvedName;
    double resolvedRa{ kNaN };
    double resolvedDec{ kNaN };
    QString url;
    QString query;
    QVector<Observation> observations;
    int totalRows{ 0 };
    bool hitRowLimit{ false };
};

inline SearchResult parseSearch(const QJsonObject &o)
{
    SearchResult r;
    r.valid = o.value(QStringLiteral("valid")).toBool(false);
    r.error = o.value(QStringLiteral("error")).toString();
    r.resolvedName = o.value(QStringLiteral("resolved_name")).toString();
    r.resolvedRa = jsonNumber(o.value(QStringLiteral("resolved_ra")));
    r.resolvedDec = jsonNumber(o.value(QStringLiteral("resolved_dec")));
    r.url = o.value(QStringLiteral("url")).toString();
    r.query = o.value(QStringLiteral("query")).toString();
    r.totalRows = o.value(QStringLiteral("total_rows")).toInt();
    r.hitRowLimit = o.value(QStringLiteral("hit_row_limit")).toBool();
    for (const QJsonValue &v : o.value(QStringLiteral("observations")).toArray())
        r.observations.append(parseObservation(v.toObject()));
    return r;
}

// ── products ─────────────────────────────────────────────────────────────────

struct Product
{
    QString name;
    QString url;
    QString kind;        ///< "image" | "cube"
    QString field;       ///< the source field in the file name
    QString role;        ///< "primary-beam corrected", "mask", ...
    QString container;   ///< "fits" | "fits.gz" | "fits.tgz"
    QString spw;
    double frequencyGhz{ kNaN };
    qint64 sizeBytes{ 0 };   ///< 0: the archive did not say
    QString sodaUrl;         ///< non-empty: the archive can cut this one
    bool isCube() const { return kind == QLatin1String("cube"); }
    bool canCutout() const { return !sodaUrl.isEmpty(); }
};

struct ProductList
{
    bool valid{ false };
    QString error;
    QVector<Product> products;
    int other{ 0 };
    qint64 freeBytes{ 0 };
    qint64 previewMaxBytes{ 0 };
};

inline ProductList parseProducts(const QJsonObject &o)
{
    ProductList r;
    r.valid = o.value(QStringLiteral("valid")).toBool(false);
    r.error = o.value(QStringLiteral("error")).toString();
    r.other = o.value(QStringLiteral("other")).toInt();
    r.freeBytes = static_cast<qint64>(o.value(QStringLiteral("free_bytes")).toDouble());
    r.previewMaxBytes = static_cast<qint64>(o.value(QStringLiteral("preview_max_bytes")).toDouble());
    for (const QJsonValue &v : o.value(QStringLiteral("products")).toArray()) {
        const QJsonObject p = v.toObject();
        Product product;
        product.name = p.value(QStringLiteral("name")).toString();
        product.url = p.value(QStringLiteral("url")).toString();
        product.kind = p.value(QStringLiteral("kind")).toString();
        product.field = p.value(QStringLiteral("field")).toString();
        product.role = p.value(QStringLiteral("role")).toString();
        product.container = p.value(QStringLiteral("container")).toString();
        product.spw = p.value(QStringLiteral("spw")).toString();
        product.frequencyGhz = jsonNumber(p.value(QStringLiteral("frequency_ghz")));
        product.sizeBytes = static_cast<qint64>(p.value(QStringLiteral("size_bytes")).toDouble());
        product.sodaUrl = p.value(QStringLiteral("soda_url")).toString();
        r.products.append(product);
    }
    return r;
}

// ── fetch ────────────────────────────────────────────────────────────────────

/// A cutout the archive is asked for (SODA): a circle on the sky, and
/// optionally a frequency range of a cube.
struct Cutout
{
    double ra{ kNaN };
    double dec{ kNaN };
    double radiusDeg{ kNaN };
    double freqMinGhz{ kNaN };   ///< both finite: a BAND (wavelength) is sent
    double freqMaxGhz{ kNaN };
};

inline QJsonObject cutoutJson(const Cutout &c)
{
    QJsonObject o{ { QStringLiteral("ra"), c.ra }, { QStringLiteral("dec"), c.dec },
                   { QStringLiteral("radius_deg"), c.radiusDeg } };
    if (std::isfinite(c.freqMinGhz) && std::isfinite(c.freqMaxGhz) && c.freqMinGhz > 0.0
        && c.freqMaxGhz > 0.0) {
        // A high frequency is a short wavelength: the archive takes metres.
        o.insert(QStringLiteral("band_min_m"), kLightSpeed / (std::max(c.freqMinGhz, c.freqMaxGhz) * 1e9));
        o.insert(QStringLiteral("band_max_m"), kLightSpeed / (std::min(c.freqMinGhz, c.freqMaxGhz) * 1e9));
    }
    return o;
}

inline QJsonObject fetchBody(const Product &product, const std::optional<Cutout> &cutout)
{
    QJsonObject body{ { QStringLiteral("url"), product.url }, { QStringLiteral("name"), product.name } };
    if (!product.sodaUrl.isEmpty())
        body.insert(QStringLiteral("soda_url"), product.sodaUrl);
    if (product.sizeBytes > 0)
        body.insert(QStringLiteral("size_bytes"), static_cast<double>(product.sizeBytes));
    if (cutout)
        body.insert(QStringLiteral("cutout"), cutoutJson(*cutout));
    return body;
}

struct FetchResult
{
    bool valid{ false };
    QString error;
    bool cancelled{ false };   ///< the user stopped it (set by the task follower)
    QString path;              ///< on the BACKEND
    QString name;
    qint64 bytes{ 0 };
    bool cached{ false };
    bool cutout{ false };
    double seconds{ 0.0 };
    qint64 sourceBytes{ 0 };
};

inline FetchResult parseFetch(const QJsonObject &o)
{
    FetchResult r;
    r.valid = o.value(QStringLiteral("valid")).toBool(false);
    r.error = o.value(QStringLiteral("error")).toString();
    r.path = o.value(QStringLiteral("path")).toString();
    r.name = o.value(QStringLiteral("name")).toString();
    r.bytes = static_cast<qint64>(o.value(QStringLiteral("bytes")).toDouble());
    r.cached = o.value(QStringLiteral("cached")).toBool();
    r.cutout = o.value(QStringLiteral("cutout")).toBool();
    r.seconds = o.value(QStringLiteral("seconds")).toDouble();
    r.sourceBytes = static_cast<qint64>(o.value(QStringLiteral("source_bytes")).toDouble());
    return r;
}

// ── words ────────────────────────────────────────────────────────────────────

/// A size, or "size not given": the archive leaves some files unmeasured, and a
/// blank would read as an empty file.
inline QString sizeText(qint64 bytes)
{
    return bytes > 0 ? visivo::formatBytes(bytes) : QStringLiteral("size not given");
}

inline QString frequencyText(double minGhz, double maxGhz)
{
    if (!std::isfinite(minGhz) && !std::isfinite(maxGhz))
        return QString();
    if (!std::isfinite(maxGhz) || !std::isfinite(minGhz) || std::fabs(maxGhz - minGhz) < 0.005)
        return QStringLiteral("%1 GHz").arg(std::isfinite(minGhz) ? minGhz : maxGhz, 0, 'f', 2);
    return QStringLiteral("%1–%2 GHz").arg(minGhz, 0, 'f', 2).arg(maxGhz, 0, 'f', 2);
}

/// "primary-beam corrected cube", "mask image": what a row is, in a few words.
inline QString productKindText(const Product &p)
{
    const QString kind = p.isCube() ? QStringLiteral("cube") : QStringLiteral("image");
    return p.role.isEmpty() ? kind : QStringLiteral("%1 %2").arg(p.role, kind);
}

/// Whether two backend settings name the same backend. A fetched product is a
/// path on the backend that fetched it: opened through another one, the same
/// path may hold a different file, or none. The scheme and host are compared without
/// case and trailing slashes are ignored, but the path keeps its case: a proxy may route
/// /BackendA and /backenda to different backends. The token tells two users of one
/// address apart.
inline bool sameBackend(const QString &urlA, const QString &tokenA, const QString &urlB,
                        const QString &tokenB)
{
    const auto normal = [](QString url) {
        url = url.trimmed();
        while (url.endsWith(QLatin1Char('/')))
            url.chop(1);
        const qsizetype scheme = url.indexOf(QLatin1String("://"));
        const qsizetype hostStart = scheme < 0 ? 0 : scheme + 3;
        qsizetype pathStart = url.indexOf(QLatin1Char('/'), hostStart);
        if (pathStart < 0)
            pathStart = url.size();
        return url.left(pathStart).toLower() + url.mid(pathStart);
    };
    return normal(urlA) == normal(urlB) && tokenA == tokenB;
}

inline QString backendChangedText(const QString &name, const QString &fetchedOn)
{
    return QStringLiteral("%1 was fetched by the backend at %2, which is no longer the active "
                          "backend, so it is not opened (the same path on the active one may "
                          "be a different file).\n\nSwitch back to that backend and fetch it "
                          "again, or open the ALMA window anew on the active one.")
            .arg(name, fetchedOn);
}

/// What asking for a product needs the user to decide before it starts.
enum class SizeGuard {
    Fine,      ///< small, or the archive cuts it: go
    Confirm,   ///< large: say the size and ask
    Refuse,    ///< larger than the backend's free disk: it cannot hold it
};

/// @p cutout: the archive cuts the product and only the cutout is fetched, so
/// the product's size is not what travels.
inline SizeGuard sizeGuard(qint64 productBytes, qint64 freeBytes, bool cutout)
{
    if (cutout || productBytes <= 0)
        return SizeGuard::Fine;
    if (freeBytes > 0 && productBytes > freeBytes)
        return SizeGuard::Refuse;
    return productBytes >= kConfirmBytes ? SizeGuard::Confirm : SizeGuard::Fine;
}

inline QString sizeQuestion(const Product &p, qint64 freeBytes)
{
    QString text = QStringLiteral("%1 is %2. It is fetched to the backend (not to this "
                                  "computer), and opened from there.")
                           .arg(p.name, sizeText(p.sizeBytes));
    if (freeBytes > 0)
        text += QStringLiteral("\n\nThe backend's disk has %1 free.").arg(visivo::formatBytes(freeBytes));
    if (p.canCutout())
        text += QStringLiteral("\n\nThe archive can cut a smaller piece: tick the cutout box "
                               "instead.");
    return text;
}

inline QString sizeRefusal(const Product &p, qint64 freeBytes)
{
    return QStringLiteral("%1 is %2 and the backend's disk has only %3 free, so it cannot be "
                          "fetched there.%4")
            .arg(p.name, sizeText(p.sizeBytes), visivo::formatBytes(freeBytes),
                 p.canCutout() ? QStringLiteral("\n\nAsk the archive for a cutout instead.")
                               : QString());
}

}   // namespace visivo::alma

#endif   // AlmaArchive_h
