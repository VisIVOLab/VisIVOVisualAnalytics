// test_line_fit_components.cpp
// See TestLineFitComponents.h.

#include "TestLineFitComponents.h"

#include "BackendSource.h"

#include "LineFitRequest.h"
#include "ProductRecipe.h"
#include "ProductRegistry.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTest>

using namespace Qt::StringLiterals;
namespace lf = visivo::linefit;

namespace {

lf::MultiFitSpec twoLines()
{
    lf::MultiFitSpec spec;
    lf::ComponentSpec first;
    first.rangeLo = 100.05e9;
    first.rangeHi = 100.07e9;
    lf::ComponentSpec second;
    second.type = u"lorentzian"_s;
    second.fwhm = 16e6;
    second.fixFwhm = true;
    spec.components = { first, second };
    return spec;
}

const char kAnswer[] = R"({
  "valid": true, "error": "",
  "components": [
    {"index": 0, "type": "gaussian", "center": 100.06e9, "center_err": 1.2e5,
     "fwhm": 14e6, "fwhm_err": 3e5, "peak": 3.0, "peak_err": 0.05,
     "integrated_flux": 4.5e7, "integrated_flux_err": 1e6,
     "fixed": {"center": false, "fwhm": false, "amplitude": false}},
    {"index": 1, "type": "lorentzian", "center": 100.084e9, "center_err": null,
     "fwhm": 16e6, "fwhm_err": 0.0, "peak": 2.0, "peak_err": 0.04,
     "integrated_flux": 5.0e7, "integrated_flux_err": null,
     "fixed": {"center": false, "fwhm": true, "amplitude": false}}],
  "baseline": {"kind": "linear", "x_ref": 100.08e9, "offset": 0.2, "offset_err": 0.01,
               "slope": 1e-12, "slope_err": null},
  "rms": 0.05, "noise": 0.05, "noise_source": "channel differences",
  "chi2": 150.5, "dof": 148, "reduced_chi2": 1.017, "n_points": 160, "n_free": 11,
  "window": [100.0e9, 100.159e9], "spectral_correlation_factor": 1.0,
  "fit_warning": "",
  "curve": {"x": [1, 2, 3], "total": [1, 2, 1], "baseline": [0.2, 0.2, 0.2],
            "components": [[0.5, 1.5, 0.5], [0.3, 0.3, 0.3]]},
  "residual": {"x": [1, 2, 3], "values": [0.01, -0.02, 0.0]}
})";

lf::MultiFitResult answer()
{
    return lf::parseMultiResponse(QJsonDocument::fromJson(QByteArray(kAnswer)).object());
}

}   // namespace

void TestLineFitComponents::requestKeysAreTheBackendsModel()
{
    const QSet<QString> request =
            backendsource::requestModelFields(u"routers/spectral.py"_s, u"LineFitRequest"_s);
    const QSet<QString> component =
            backendsource::requestModelFields(u"routers/spectral.py"_s, u"LineFitComponent"_s);
    QVERIFY2(request.contains(u"components"_s), "could not read the route's model");
    QVERIFY2(!component.isEmpty(), "could not read the component model");

    // Every field of the body the client sends, the spectrum included.
    const QJsonObject body = lf::multiRequestBody({ 1.0, 2.0 }, { 3.0, 4.0 }, twoLines(),
                                                  lf::windowFromRange(100.0e9, 100.1e9,
                                                                      { 99e9, 101e9 }));
    for (const QString &key : body.keys())
        QVERIFY2(request.contains(key), qPrintable(u"LineFitRequest has no field %1"_s.arg(key)));
    // …and of every component, for every flag.
    lf::ComponentSpec all;
    all.center = 1.0;
    all.fwhm = 2.0;
    all.amplitude = 3.0;
    all.fixCenter = all.fixFwhm = all.fixAmplitude = true;
    all.rangeLo = 0.0;
    all.rangeHi = 5.0;
    const QVariantMap map = lf::componentMap(all);
    QCOMPARE(backendsource::keysOf(map).size(), 8);
    for (const QString &key : map.keys())
        QVERIFY2(component.contains(key), qPrintable(u"LineFitComponent has no field %1"_s.arg(key)));
    // What the client reads of the answer is what the worker writes.
    const QString worker = backendsource::read(u"compute/line_components.py"_s);
    for (const char *key : { "components", "baseline", "chi2", "dof", "reduced_chi2", "curve",
                             "residual", "fit_warning", "integrated_flux_err", "fixed" })
        QVERIFY2(worker.contains(u"\"%1\""_s.arg(QLatin1String(key))), key);
}

void TestLineFitComponents::specProblemRefusesWhatTheBackendRefuses()
{
    lf::MultiFitSpec spec;
    QVERIFY(!lf::specProblem(spec).isEmpty());   // no components
    spec.components.resize(lf::kMaxComponents + 1);
    QVERIFY(lf::specProblem(spec).contains(u"between 1 and 8"_s));
    spec.components.resize(2);
    QVERIFY(lf::specProblem(spec).isEmpty());
    spec.components[1].fixFwhm = true;           // fixed, nothing typed
    QVERIFY(lf::specProblem(spec).contains(u"Component 2"_s));
    spec.components[1].fwhm = -4.0;
    QVERIFY(lf::specProblem(spec).contains(u"positive"_s));
    spec.components[1].fwhm = 4.0;
    spec.components[0].rangeLo = spec.components[0].rangeHi = 3.0;
    QVERIFY(lf::specProblem(spec).contains(u"two different"_s));
}

void TestLineFitComponents::freeParametersCountsWhatIsFitted()
{
    lf::MultiFitSpec spec = twoLines();
    QCOMPARE(lf::freeParameters(spec), 3 + 2 + 2);       // 6 line terms less a fixed width, linear
    spec.baseline = u"none"_s;
    QCOMPARE(lf::freeParameters(spec), 5);
    spec.baseline = u"constant"_s;
    spec.components[0].fixCenter = true;
    QCOMPARE(lf::freeParameters(spec), 5);
}

void TestLineFitComponents::anAnswerIsParsedWithItsErrorsAndFlags()
{
    const lf::MultiFitResult r = answer();
    QVERIFY(r.valid);
    QCOMPARE(r.components.size(), 2);
    QCOMPARE(r.components[0].center, 100.06e9);
    QCOMPARE(r.components[0].centerErr, 1.2e5);
    // null is "no uncertainty", which a fixed value's 0 is not.
    QCOMPARE(r.components[1].centerErr, -1.0);
    QCOMPARE(r.components[1].fwhmErr, 0.0);
    QVERIFY(r.components[1].fixedFwhm && !r.components[1].fixedCenter);
    QCOMPARE(r.components[1].type, u"lorentzian"_s);
    QCOMPARE(r.components[0].curve.size(), 3);
    QCOMPARE(r.baselineKind, u"linear"_s);
    QCOMPARE(r.baselineSlopeErr, -1.0);
    QCOMPARE(r.dof, 148);
    QCOMPARE(r.reducedChi2, 1.017);
    QCOMPARE(r.curveBaseline.size(), 3);
    QCOMPARE(r.residual.size(), 3);
    QVERIFY(lf::fitSummary(r).contains(
            visivo::unbreakableText(u"χ²/dof 150.5 / 148 = 1.02"_s)));
}

void TestLineFitComponents::aFailureAnswerKeepsItsMessage()
{
    const lf::MultiFitResult r = lf::parseMultiResponse(
            { { u"valid"_s, false }, { u"error"_s, u"Need at least 12 finite samples"_s } });
    QVERIFY(!r.valid);
    QVERIFY(r.error.contains(u"Need at least"_s));
    QVERIFY(r.components.isEmpty());
}

void TestLineFitComponents::csvHasTheProvenanceTheRowsAndNanForNoError()
{
    lf::FitProvenance p;
    p.application = u"VisIVO Visual Analytics 1.5"_s;
    p.dataset = u"/data/alma, band6.fits"_s;      // a comma must not split the line
    p.region = u"Circle 1 (circle)"_s;
    p.channelRange = u"channels 1-160 of 160"_s;
    p.restFrequency = u"100.2 GHz"_s;
    p.spectralAxis = u"Frequency (Hz)"_s;
    p.intensity = u"Intensity (Jy/beam)"_s;
    const QString csv = lf::resultCsv(answer(), p);
    const QStringList lines = csv.split(u'\n', Qt::SkipEmptyParts);
    QCOMPARE(lines.first(), u"# VisIVO spectral line fit"_s);
    QVERIFY(csv.contains(u"# dataset: /data/alma; band6.fits"_s));
    QVERIFY(csv.contains(u"# region: Circle 1 (circle)"_s));
    QVERIFY(csv.contains(u"# channel range: channels 1-160 of 160"_s));
    QVERIFY(csv.contains(u"# rest frequency: 100.2 GHz"_s));
    QVERIFY(csv.contains(u"# spectral axis (center, fwhm): Frequency (Hz)"_s));
    QVERIFY(csv.contains(u"# baseline: linear; offset 0.2 +- 0.01 at 1.0008e+11; slope 1e-12 +- nan"_s));
    QVERIFY(csv.contains(u"# chi2 / dof: 150.5 / 148 = 1.017"_s));
    // One header row and one row per component, every row with the same columns.
    int header = -1;
    for (int i = 0; i < lines.size() && header < 0; ++i)
        if (lines[i].startsWith(u"component,type,"_s))
            header = i;
    QVERIFY(header > 0);
    QCOMPARE(lines.size() - header - 1, 2);
    const int columns = lines[header].count(u',');
    for (int i = header + 1; i < lines.size(); ++i)
        QCOMPARE(lines[i].count(u','), columns);
    QVERIFY(lines[header + 2].contains(u",nan,"_s));         // the centre error: none
    QVERIFY(lines[header + 2].endsWith(u",fwhm"_s));         // …and the held width
    QVERIFY(lines[header + 1].endsWith(u","_s));
    // A field the provenance leaves empty is left out.
    p.restFrequency.clear();
    QVERIFY(!lf::resultCsv(answer(), p).contains(u"rest frequency"_s));
}

void TestLineFitComponents::valueAndErrorKeepTheDigitsTheErrorLeaves()
{
    // A centre of 1.0006e11 Hz with an error of 1.2e5 needs nine digits to show it.
    const QString text = lf::valueWithError(100.06e9, 1.2e5, false);
    QVERIFY2(text.startsWith(u"100060000000"_s) || text.startsWith(u"1.0006"_s), qPrintable(text));
    QVERIFY(text.endsWith(u"± 1.2e+05"_s));
    QCOMPARE(lf::valueWithError(4.25, 0.05, false), u"4.25 ± 0.05"_s);
    QCOMPARE(lf::valueWithError(16.0, 0.0, true), u"16 (fixed)"_s);
    QCOMPARE(lf::valueWithError(2.5, -1.0, false), u"2.5"_s);
}

void TestLineFitComponents::aRecordedFitReplaysThroughTheRecipe()
{
    // What the cube window records for a fit on a region: the extraction, then
    // the fit, each under the route's own field names.
    const QJsonObject region{ { u"shape"_s, u"circle"_s }, { u"frame"_s, u"image"_s },
                              { u"unit"_s, u"pix"_s }, { u"center"_s, QJsonArray{ 10.0, 8.0 } },
                              { u"radius"_s, 4.0 } };
    AnalysisProduct p;
    p.productId = u"linefit-spec_1"_s;
    p.kind = u"linefit"_s;
    p.label = u"Line fit: 2 component(s), Circle 1"_s;
    p.parentLabel = u"lines.fits"_s;
    p.parentKey = u"/data/lines.fits"_s;
    p.sourceDatasetId = u"ds_1"_s;
    const lf::FitWindow window = lf::windowFromRange(100.02e9, 100.15e9, { 99e9, 101e9 });
    p.replay = { lf::regionExtractionStep(u"ds_1"_s, region),
                 lf::fitStep(twoLines(), window, u"Window and ranges are in: Frequency (Hz)."_s) };
    const QJsonObject recipe = visivo::productRecipe(p, u"VisIVO 1.5"_s, u"2026-12-01T10:00:00Z"_s);

    const QJsonArray steps = recipe.value(u"product"_s).toObject().value(u"replay"_s).toArray();
    QCOMPARE(steps.size(), 2);
    const QJsonObject extract = steps.at(0).toObject();
    const QJsonObject fit = steps.at(1).toObject();
    QCOMPARE(extract.value(u"route"_s).toString(), u"/v1/spectral/region"_s);
    QCOMPARE(fit.value(u"route"_s).toString(), u"/v1/spectral/linefit"_s);
    QCOMPARE(recipe.value(u"dataset"_s).toObject().value(u"path"_s).toString(), u"/data/lines.fits"_s);

    // The extraction is the region route's model; the region travels as given.
    const QSet<QString> regionModel =
            backendsource::requestModelFields(u"routers/spectral.py"_s, u"SpectralRegionRequest"_s);
    for (const QString &key : extract.value(u"request"_s).toObject().keys())
        QVERIFY2(regionModel.contains(key), qPrintable(key));
    QCOMPARE(extract.value(u"request"_s).toObject().value(u"region"_s).toObject(), region);

    // The fit's request is the route's, without the spectrum, which the body names.
    const QJsonObject request = fit.value(u"request"_s).toObject();
    const QSet<QString> fitModel =
            backendsource::requestModelFields(u"routers/spectral.py"_s, u"LineFitRequest"_s);
    for (const QString &key : request.keys())
        QVERIFY2(fitModel.contains(key), qPrintable(key));
    QVERIFY(!request.contains(u"values"_s) && !request.contains(u"axis"_s));
    QVERIFY(fit.value(u"body"_s).toString().contains(u"previous step"_s));
    QCOMPARE(request.value(u"baseline"_s).toString(), u"linear"_s);
    QCOMPARE(request.value(u"x_min"_s).toDouble(), 100.02e9);
    const QJsonArray components = request.value(u"components"_s).toArray();
    QCOMPARE(components.size(), 2);
    // Numbers as numbers, the dragged range as [lo, hi], the held width flagged.
    QCOMPARE(components.at(0).toObject().value(u"range"_s).toArray().at(1).toDouble(), 100.07e9);
    QCOMPARE(components.at(1).toObject().value(u"fwhm"_s).toDouble(), 16e6);
    QVERIFY(components.at(1).toObject().value(u"fix_fwhm"_s).toBool());
    QCOMPARE(components.at(1).toObject().value(u"type"_s).toString(), u"lorentzian"_s);
}
