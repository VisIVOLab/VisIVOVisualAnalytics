// test_alma_archive.cpp
// See TestAlmaArchive.h.

#include "TestAlmaArchive.h"

#include "app/AlmaArchive.h"
#include "app/BackendClient.h"
#include "app/BackendTaskFollow.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTest>

using namespace Qt::StringLiterals;
namespace alma = visivo::alma;

#ifndef VISIVO_REPO_ROOT
#    define VISIVO_REPO_ROOT "."
#endif

namespace {

QString almaRouter()
{
    QFile file(QStringLiteral(VISIVO_REPO_ROOT "/backend/app/routers/alma.py"));
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

/// The body of `class <name>(BaseModel):` up to the next top-level statement.
QString modelBody(const QString &source, const QString &name)
{
    const QRegularExpression re(u"class %1\\(BaseModel\\):\\n((?:[ \\t].*\\n|\\n)+)"_s.arg(name));
    return re.match(source).captured(1);
}

bool modelHas(const QString &body, const QString &field)
{
    return QRegularExpression(u"^    %1\\s*:"_s.arg(QRegularExpression::escape(field)),
                              QRegularExpression::MultilineOption)
            .match(body)
            .hasMatch();
}

alma::Product aProduct(qint64 size, const QString &soda = QString())
{
    alma::Product p;
    p.name = u"member.uid___A001_X144_X8e.ari_l.NGC_3351_sci.spw0_86469MHz.12m.cube.I.pbcor.fits.tgz"_s;
    p.url = u"https://almascience.eso.org/dataPortal/x.fits.tgz"_s;
    p.kind = u"cube"_s;
    p.container = u"fits.tgz"_s;
    p.sizeBytes = size;
    p.sodaUrl = soda;
    return p;
}

}   // namespace

void TestAlmaArchive::aTargetBoxHoldsANameOrAPosition()
{
    const alma::TargetText name = alma::parseTarget(u"  NGC   3351 "_s);
    QVERIFY(!name.isPosition());
    QCOMPARE(name.name, u"NGC 3351"_s);

    const alma::TargetText degrees = alma::parseTarget(u"160.99 11.70"_s);
    QVERIFY(degrees.isPosition());
    QCOMPARE(degrees.ra, 160.99);
    QCOMPARE(degrees.dec, 11.70);
    QVERIFY(degrees.name.isEmpty());

    const alma::TargetText comma = alma::parseTarget(u"160.99, -11.70"_s);
    QVERIFY(comma.isPosition());
    QCOMPARE(comma.dec, -11.70);

    // Two words that are not numbers are a name, and a position off the sky is not one.
    QVERIFY(!alma::parseTarget(u"Messier 31"_s).isPosition());
    QVERIFY(!alma::parseTarget(u"400 10"_s).isPosition());
    QVERIFY(!alma::parseTarget(u"10 95"_s).isPosition());
    QVERIFY(!alma::parseTarget(QString()).isPosition());
}

void TestAlmaArchive::aSexagesimalPositionIsReadWithItsSignAndRightAscensionInHours()
{
    const alma::TargetText t = alma::parseTarget(u"10:43:57.7 +11:42:13"_s);
    QVERIFY(t.isPosition());
    QVERIFY(qAbs(t.ra - (10.0 + 43.0 / 60.0 + 57.7 / 3600.0) * 15.0) < 1e-9);
    QVERIFY(qAbs(t.dec - (11.0 + 42.0 / 60.0 + 13.0 / 3600.0)) < 1e-9);
    // A minus sign on a declination of less than one degree is not lost.
    const alma::TargetText south = alma::parseTarget(u"00:00:00 -00:30:00"_s);
    QVERIFY(south.isPosition());
    QVERIFY(qAbs(south.dec + 0.5) < 1e-9);
    QVERIFY(!alma::sexagesimal(u"1:2:3:4"_s));
    QVERIFY(!alma::sexagesimal(u"x"_s));
}

void TestAlmaArchive::theSearchBodyCarriesOnlyWhatWasAsked()
{
    alma::SearchRequest r;
    r.target = u" NGC 3351 "_s;
    r.band = u"6"_s;
    r.freqMinGhz = 200.0;
    r.ariL = true;
    r.cubes = false;
    const QJsonObject body = alma::searchBody(r);
    QCOMPARE(body.value(u"target"_s).toString(), u"NGC 3351"_s);
    QVERIFY(!body.contains(u"ra"_s));
    QVERIFY(!body.contains(u"freq_max_ghz"_s));
    QCOMPARE(body.value(u"freq_min_ghz"_s).toDouble(), 200.0);
    QCOMPARE(body.value(u"kinds"_s).toArray(), (QJsonArray{ u"image"_s }));
    QVERIFY(body.value(u"ari_l"_s).toBool());
    QCOMPARE(body.value(u"radius_deg"_s).toDouble(), 30.0 / 3600.0);

    alma::SearchRequest position;
    position.ra = 160.99;
    position.dec = 11.7;
    const QJsonObject withPosition = alma::searchBody(position);
    QCOMPARE(withPosition.value(u"ra"_s).toDouble(), 160.99);
    QVERIFY(!withPosition.contains(u"target"_s));
}

void TestAlmaArchive::theBodiesUseTheBackendModelsFieldNames()
{
    const QString source = almaRouter();
    QVERIFY2(!source.isEmpty(), "backend/app/routers/alma.py not found");
    alma::SearchRequest all;
    all.target = u"x"_s;
    all.ra = 1;
    all.dec = 2;
    all.band = u"3"_s;
    all.freqMinGhz = 1;
    all.freqMaxGhz = 2;
    const QString searchModel = modelBody(source, u"AlmaSearchRequest"_s);
    QVERIFY(!searchModel.isEmpty());
    for (const QString &key : alma::searchBody(all).keys())
        QVERIFY2(modelHas(searchModel, key), qPrintable(u"search: "_s + key));

    alma::Cutout cut;
    cut.ra = 1;
    cut.dec = 2;
    cut.radiusDeg = 0.01;
    cut.freqMinGhz = 200;
    cut.freqMaxGhz = 201;
    const QJsonObject fetch = alma::fetchBody(aProduct(100, u"https://s/soda"_s), cut);
    const QString fetchModel = modelBody(source, u"AlmaFetchRequest"_s);
    QVERIFY(!fetchModel.isEmpty());
    for (const QString &key : fetch.keys())
        QVERIFY2(modelHas(fetchModel, key), qPrintable(u"fetch: "_s + key));
    const QString cutModel = modelBody(source, u"AlmaCutoutRequest"_s);
    for (const QString &key : fetch.value(u"cutout"_s).toObject().keys())
        QVERIFY2(modelHas(cutModel, key), qPrintable(u"cutout: "_s + key));

    // And the answers: what the client reads is what the models declare.
    for (const QString &key : { u"id"_s, u"member"_s, u"target"_s, u"project"_s, u"ari_l"_s,
                                u"bands"_s, u"kinds"_s, u"freq_min_ghz"_s, u"freq_max_ghz"_s,
                                u"resolution_arcsec"_s, u"windows"_s, u"released"_s, u"public"_s,
                                u"datalink_url"_s, u"estimated_bytes"_s })
        QVERIFY2(modelHas(modelBody(source, u"AlmaObservation"_s), key), qPrintable(key));
    for (const QString &key : { u"name"_s, u"url"_s, u"kind"_s, u"field"_s, u"role"_s,
                                u"container"_s, u"frequency_ghz"_s, u"size_bytes"_s, u"soda_url"_s })
        QVERIFY2(modelHas(modelBody(source, u"AlmaProduct"_s), key), qPrintable(key));
    for (const QString &key : { u"path"_s, u"name"_s, u"bytes"_s, u"cached"_s, u"cutout"_s,
                                u"seconds"_s, u"source_bytes"_s })
        QVERIFY2(modelHas(modelBody(source, u"AlmaFetchResponse"_s), key), qPrintable(key));
    for (const QString &key : { u"products"_s, u"other"_s, u"free_bytes"_s, u"preview_max_bytes"_s })
        QVERIFY2(modelHas(modelBody(source, u"AlmaProductsResponse"_s), key), qPrintable(key));
}

void TestAlmaArchive::anObservationAnswerIsRead()
{
    const QJsonObject answer{
        { u"valid"_s, true }, { u"resolved_name"_s, u"ngc 3351"_s },
        { u"resolved_ra"_s, 160.99 }, { u"resolved_dec"_s, 11.7 },
        { u"query"_s, u"SELECT TOP 1"_s }, { u"total_rows"_s, 12 }, { u"hit_row_limit"_s, false },
        { u"observations"_s,
          QJsonArray{ QJsonObject{ { u"target"_s, u"NGC_3351"_s }, { u"project"_s, u"2013.1.00634.S"_s },
                                   { u"ari_l"_s, true }, { u"bands"_s, QJsonArray{ u"3"_s } },
                                   { u"kinds"_s, QJsonArray{ u"cube"_s, u"image"_s } },
                                   { u"freq_min_ghz"_s, 85.53 }, { u"freq_max_ghz"_s, 101.14 },
                                   { u"ra"_s, 160.99 }, { u"dec"_s, 11.70 }, { u"windows"_s, 4 },
                                   { u"public"_s, true },
                                   { u"datalink_url"_s, u"https://x/datalink"_s },
                                   { u"fov_deg"_s, QJsonValue() } } } } };
    const alma::SearchResult r = alma::parseSearch(answer);
    QVERIFY(r.valid);
    QCOMPARE(r.resolvedName, u"ngc 3351"_s);
    QCOMPARE(r.observations.size(), 1);
    const alma::Observation &o = r.observations.first();
    QVERIFY(o.ariL && o.isPublic);
    QCOMPARE(o.bands, (QStringList{ u"3"_s }));
    QCOMPARE(o.windows, 4);
    // A null in the answer is "not known", never zero.
    QVERIFY(std::isnan(o.fovDeg));
    QVERIFY(std::isnan(o.resolutionArcsec));
    QCOMPARE(alma::frequencyText(o.freqMinGhz, o.freqMaxGhz), u"85.53–101.14 GHz"_s);

    const alma::SearchResult refused = alma::parseSearch(
            QJsonObject{ { u"valid"_s, false }, { u"error"_s, u"No."_s } });
    QVERIFY(!refused.valid);
    QCOMPARE(refused.error, u"No."_s);
}

void TestAlmaArchive::aProductListIsReadWithSizesAndTheCutoutService()
{
    const QJsonObject answer{
        { u"valid"_s, true }, { u"other"_s, 10 }, { u"free_bytes"_s, 120.0e9 },
        { u"preview_max_bytes"_s, 67108864 },
        { u"products"_s,
          QJsonArray{
              QJsonObject{ { u"name"_s, u"c.fits.tgz"_s }, { u"url"_s, u"https://a/c"_s },
                           { u"kind"_s, u"image"_s }, { u"role"_s, u"primary-beam corrected"_s },
                           { u"size_bytes"_s, 332805 }, { u"container"_s, u"fits.tgz"_s },
                           { u"frequency_ghz"_s, 93.341 } },
              QJsonObject{ { u"name"_s, u"m.fits"_s }, { u"url"_s, u"https://a/m"_s },
                           { u"kind"_s, u"cube"_s }, { u"size_bytes"_s, QJsonValue() },
                           { u"soda_url"_s, u"https://a/soda?ID=m"_s } } } } };
    const alma::ProductList list = alma::parseProducts(answer);
    QVERIFY(list.valid);
    QCOMPARE(list.products.size(), 2);
    QCOMPARE(list.other, 10);
    QCOMPARE(list.freeBytes, qint64(120000000000));
    QCOMPARE(list.previewMaxBytes, qint64(67108864));
    QCOMPARE(list.products.at(0).sizeBytes, qint64(332805));
    QVERIFY(!list.products.at(0).canCutout());
    QVERIFY(list.products.at(1).canCutout() && list.products.at(1).isCube());
    // The archive left this size out: it must not read as an empty file.
    QCOMPARE(list.products.at(1).sizeBytes, qint64(0));
    QCOMPARE(alma::sizeText(0), u"size not given"_s);
    QCOMPARE(alma::productKindText(list.products.at(0)), u"primary-beam corrected image"_s);
}

void TestAlmaArchive::aCutoutBecomesAWavelengthIntervalInMetres()
{
    alma::Cutout cut;
    cut.ra = 23.268;
    cut.dec = 30.365;
    cut.radiusDeg = 0.003;
    cut.freqMinGhz = 230.0;     // either order is accepted
    cut.freqMaxGhz = 231.0;
    const QJsonObject o = alma::cutoutJson(cut);
    // A high frequency is a short wavelength.
    QVERIFY(qAbs(o.value(u"band_min_m"_s).toDouble() - alma::kLightSpeed / 231.0e9) < 1e-12);
    QVERIFY(qAbs(o.value(u"band_max_m"_s).toDouble() - alma::kLightSpeed / 230.0e9) < 1e-12);
    QVERIFY(o.value(u"band_min_m"_s).toDouble() < o.value(u"band_max_m"_s).toDouble());

    alma::Cutout positionOnly = cut;
    positionOnly.freqMinGhz = alma::kNaN;
    QVERIFY(!alma::cutoutJson(positionOnly).contains(u"band_min_m"_s));
}

void TestAlmaArchive::aFetchBodyAsksForACutoutOnlyWhenOneIsGiven()
{
    const alma::Product product = aProduct(672481545, u"https://a/soda?ID=x"_s);
    const QJsonObject whole = alma::fetchBody(product, std::nullopt);
    QVERIFY(!whole.contains(u"cutout"_s));
    QCOMPARE(whole.value(u"size_bytes"_s).toDouble(), 672481545.0);
    QCOMPARE(whole.value(u"soda_url"_s).toString(), u"https://a/soda?ID=x"_s);

    alma::Cutout cut;
    cut.ra = 1;
    cut.dec = 2;
    cut.radiusDeg = 0.01;
    QVERIFY(alma::fetchBody(product, cut).contains(u"cutout"_s));

    // A product of unknown size sends none: a 0 would be taken for a size.
    QVERIFY(!alma::fetchBody(aProduct(0), std::nullopt).contains(u"size_bytes"_s));
}

void TestAlmaArchive::aFetchAnswerIsRead()
{
    const alma::FetchResult r = alma::parseFetch(QJsonObject{
            { u"valid"_s, true }, { u"path"_s, u"/ws/.archive/ab/x.fits"_s }, { u"name"_s, u"x.fits"_s },
            { u"bytes"_s, 616320 }, { u"cached"_s, false }, { u"cutout"_s, true },
            { u"seconds"_s, 0.7 }, { u"source_bytes"_s, 332805 } });
    QVERIFY(r.valid && r.cutout && !r.cached);
    QCOMPARE(r.path, u"/ws/.archive/ab/x.fits"_s);
    QCOMPARE(r.sourceBytes, qint64(332805));
    const alma::FetchResult refused = alma::parseFetch(QJsonObject{
            { u"valid"_s, false }, { u"error"_s, u"No overlap found."_s } });
    QVERIFY(!refused.valid && refused.path.isEmpty());
    QCOMPARE(refused.error, u"No overlap found."_s);
}

void TestAlmaArchive::aSizeIsAskedAboutBeforeAnythingIsFetched()
{
    using alma::SizeGuard;
    const qint64 GiB = qint64(1) << 30;
    // A small file goes straight away; a cube of tens of GB is asked about.
    QCOMPARE(alma::sizeGuard(300 * 1024, 100 * GiB, false), SizeGuard::Fine);
    QCOMPARE(alma::sizeGuard(40 * GiB, 100 * GiB, false), SizeGuard::Confirm);
    QCOMPARE(alma::sizeGuard(GiB, 100 * GiB, false), SizeGuard::Confirm);
    // More than the backend's disk holds is refused, not tried.
    QCOMPARE(alma::sizeGuard(40 * GiB, 10 * GiB, false), SizeGuard::Refuse);
    // The archive cuts it: the size of the whole product is not what travels.
    QCOMPARE(alma::sizeGuard(40 * GiB, 10 * GiB, true), SizeGuard::Fine);
    // An unknown size cannot be judged; the fetch itself checks the disk.
    QCOMPARE(alma::sizeGuard(0, 10 * GiB, false), SizeGuard::Fine);

    const alma::Product big = aProduct(40 * GiB, u"https://a/soda"_s);
    QVERIFY(alma::sizeQuestion(big, 100 * GiB).contains(u"40.00 GiB"_s));
    QVERIFY(alma::sizeQuestion(big, 100 * GiB).contains(u"cutout"_s));
    QVERIFY(alma::sizeQuestion(aProduct(40 * GiB), 0).contains(u"not to this computer"_s));
    QVERIFY(alma::sizeRefusal(big, 10 * GiB).contains(u"10.00 GiB"_s));
}

void TestAlmaArchive::aFetchedPathBelongsToTheBackendThatFetchedIt()
{
    // The same backend, however the address was typed.
    QVERIFY(alma::sameBackend(u"http://127.0.0.1:8765"_s, u"t"_s, u"http://127.0.0.1:8765/"_s, u"t"_s));
    QVERIFY(alma::sameBackend(u" HTTP://Cluster.example:9000/ "_s, u"t"_s,
                              u"http://cluster.example:9000"_s, u"t"_s));
    // Another address, or the same address with another user's token, is another
    // backend: a path fetched on one is not a path on the other.
    QVERIFY(!alma::sameBackend(u"http://127.0.0.1:8765"_s, u"t"_s, u"http://127.0.0.1:8766"_s, u"t"_s));
    QVERIFY(!alma::sameBackend(u"http://127.0.0.1:8765"_s, u"t"_s, u"https://cluster.example"_s, u"t"_s));
    QVERIFY(!alma::sameBackend(u"http://cluster.example"_s, u"a"_s, u"http://cluster.example"_s, u"b"_s));
    // The path keeps its case: a proxy may route the two to different backends.
    QVERIFY(alma::sameBackend(u"HTTP://Proxy.example/visivo/"_s, u"t"_s,
                              u"http://proxy.example/visivo"_s, u"t"_s));
    QVERIFY(!alma::sameBackend(u"http://proxy.example/BackendA"_s, u"t"_s,
                               u"http://proxy.example/backenda"_s, u"t"_s));
    // The refusal names the file and the backend that has it.
    const QString text = alma::backendChangedText(u"x.fits"_s, u"http://cluster.example"_s);
    QVERIFY(text.contains(u"x.fits"_s) && text.contains(u"http://cluster.example"_s));
    QVERIFY(text.contains(u"no longer the active backend"_s));
    QVERIFY(!text.contains(u'\n'));   // one line: it goes on the window's strip (#1023)
}

void TestAlmaArchive::theWordsSayWhatIsNotKnown()
{
    QVERIFY(alma::frequencyText(alma::kNaN, alma::kNaN).isEmpty());
    QCOMPARE(alma::frequencyText(86.4689, 86.4689), u"86.47 GHz"_s);
    QCOMPARE(alma::frequencyText(alma::kNaN, 100.0), u"100.00 GHz"_s);
}

void TestAlmaArchive::theArchiveRoutesHaveTimeoutsAboveTheBackendsOwn()
{
    // The backend's TAP query may take 180 s; the client waits longer.
    for (const QString &path : { u"/v1/alma/search"_s, u"/v1/alma/products"_s, u"/v1/alma/preview"_s })
        QVERIFY2(BackendClient::requestTimeoutForPath(path).count() > 180000, qPrintable(path));
}

void TestAlmaArchive::theFetchTaskIsKnownToTheTaskFollower()
{
    // Without it a status read would time out at 10 s like a create (#3).
    QVERIFY(visivo::taskCreateKinds().contains(u"alma_fetch"_s));
    QCOMPARE(visivo::taskRequestTimeoutMs(u"/v1/tasks/alma_fetch"_s), 10000);
    QCOMPARE(visivo::taskRequestTimeoutMs(u"/v1/tasks/abc123"_s), 300000);
}
