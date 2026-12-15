// test_image_fit_request.cpp
// See TestImageFitRequest.h.

#include "TestImageFitRequest.h"

#include "ImageFitRegions.h"
#include "ImageFitReplay.h"
#include "ImageFitRequest.h"
#include "RegionModel.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QTest>

#include <cmath>
#include <cstring>

using namespace Qt::StringLiterals;
namespace imf = visivo::imagefit;
namespace rg = visivo::regions;

namespace {

QString backendSource(const QString &relative)
{
    QFile f(QString::fromUtf8(VISIVO_REPO_ROOT) + u"/backend/app/"_s + relative);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(f.readAll());
}

/// The fields `class ImageFitRequest(BaseModel):` declares.
QSet<QString> imageFitFields()
{
    const QString src = backendSource(u"routers/photometry.py"_s);
    const qsizetype start = src.indexOf(u"class ImageFitRequest(BaseModel):"_s);
    if (start < 0)
        return {};
    const qsizetype end = src.indexOf(u"\n\n\n"_s, start);
    const QString body = src.mid(start, end > start ? end - start : -1);
    QSet<QString> fields;
    static const QRegularExpression field(u"^    (\\w+): "_s, QRegularExpression::MultilineOption);
    for (auto it = field.globalMatch(body); it.hasNext();)
        fields.insert(it.next().captured(1));
    return fields;
}

imf::Request sampleRequest()
{
    imf::Request r;
    r.useChannel = true;
    r.channel = 7;
    r.region = QJsonObject{ { u"shape"_s, u"box"_s }, { u"frame"_s, u"image"_s } };
    imf::Guess g;
    g.x = 10.5;
    g.y = 20.0;
    g.majorArcsec = 3.0;
    g.fixed[3] = true;   // the major axis is held
    r.guesses.append(g);
    r.background.kind = u"plane"_s;
    r.originX = 4;
    r.originY = 5;
    return r;
}

QJsonObject componentJson(double x, bool deconvolved)
{
    QJsonObject c{
        { u"x"_s, x }, { u"y"_s, 20.0 }, { u"x_err"_s, 0.1 }, { u"y_err"_s, 0.2 },
        { u"peak"_s, 1.5 }, { u"peak_err"_s, 0.05 },
        { u"integrated_flux"_s, 0.8 }, { u"integrated_flux_err"_s, 0.04 },
        { u"integrated_flux_unit"_s, u"Jy"_s },
        { u"major_fwhm_arcsec"_s, 8.0 }, { u"major_fwhm_err_arcsec"_s, 0.3 },
        { u"minor_fwhm_arcsec"_s, 5.0 }, { u"minor_fwhm_err_arcsec"_s, 0.2 },
        { u"pa_deg"_s, 100.0 }, { u"pa_err_deg"_s, 4.0 },
        { u"world"_s, QJsonObject{ { u"lon_deg"_s, 150.0 }, { u"lat_deg"_s, 2.0 },
                                   { u"ra_deg"_s, 150.0 }, { u"dec_deg"_s, 2.0 },
                                   { u"frame"_s, u"icrs"_s } } },
        { u"ellipse"_s, QJsonObject{ { u"semi_axes"_s, QJsonArray{ 4.0, 2.5 } },
                                     { u"angle_deg"_s, 10.0 } } },
        { u"fixed"_s, QJsonObject{ { u"major_fwhm_arcsec"_s, true } } } };
    if (deconvolved)
        c.insert(u"deconvolved"_s,
                 QJsonObject{ { u"major_arcsec"_s, 0.0 }, { u"minor_arcsec"_s, 0.0 },
                              { u"pa_deg"_s, QJsonValue::Null }, { u"resolved"_s, false },
                              { u"major_err_arcsec"_s, 0.4 }, { u"major_upper_arcsec"_s, 0.9 } });
    else
        c.insert(u"deconvolved"_s, QJsonValue::Null);
    return c;
}

QJsonObject answerJson(int nComp, int w, int h, int mapBytes = -1, bool deconvolved = true)
{
    const int bytes = mapBytes >= 0 ? mapBytes : w * h * 4;
    const QByteArray map(bytes, '\0');
    QJsonArray comps;
    for (int i = 0; i < nComp; ++i)
        comps.append(componentJson(10.0 + 30.0 * i, deconvolved));
    return QJsonObject{
        { u"valid"_s, true }, { u"components"_s, comps },
        { u"background"_s, QJsonObject{ { u"kind"_s, u"constant"_s }, { u"c0"_s, 0.01 },
                                        { u"c0_err"_s, 0.001 } } },
        { u"n_pixels"_s, 500 }, { u"n_free"_s, 8 }, { u"residual_rms"_s, 0.02 },
        { u"converged"_s, true }, { u"error_method"_s, u"empirical"_s },
        { u"error_trials"_s, 60 }, { u"bunit"_s, u"Jy/beam"_s }, { u"flux_unit"_s, u"Jy"_s },
        { u"frame"_s, u"icrs"_s }, { u"pixel_scale_arcsec"_s, 1.0 },
        { u"beam"_s, QJsonObject{ { u"major_arcsec"_s, 6.0 }, { u"minor_arcsec"_s, 4.0 },
                                  { u"pa_deg"_s, 30.0 } } },
        { u"resolved_channel"_s, 7 },
        { u"window"_s, QJsonObject{ { u"x0"_s, 3 }, { u"y0"_s, 4 }, { u"width"_s, w },
                                    { u"height"_s, h } } },
        { u"model_base64"_s, QString::fromLatin1(map.toBase64()) },
        { u"residual_base64"_s, QString::fromLatin1(map.toBase64()) } };
}

rg::Region areaRegion(rg::Shape shape, const QString &name)
{
    rg::Region r;
    r.shape = shape;
    r.name = name;
    r.center = { 50.0, 50.0 };
    r.size = { 20.0, 20.0 };
    r.radius = 10.0;
    r.semiAxes = { 12.0, 8.0 };
    return r;
}

}   // namespace

void TestImageFitRequest::bodyUsesTheRoutesFieldNames()
{
    const QSet<QString> fields = imageFitFields();
    QVERIFY2(!fields.isEmpty(), "ImageFitRequest not found in backend/app/routers/photometry.py");
    const QJsonObject body = imf::requestBody(sampleRequest());
    for (const QString &key : body.keys())
        QVERIFY2(fields.contains(key), qPrintable(u"the backend has no field '%1'"_s.arg(key)));
    QCOMPARE(body.value(u"channel"_s).toInt(), 7);
    QCOMPARE(body.value(u"error_method"_s).toString(), u"empirical"_s);
    const QJsonArray origin = body.value(u"pixel_origin"_s).toArray();
    QCOMPARE(origin.at(0).toInt(), 4);
    QCOMPARE(origin.at(1).toInt(), 5);

    // The keys of one component are the ones the backend reads.
    const QString src = backendSource(u"compute/image_components.py"_s);
    for (const QString &key : body.value(u"components"_s).toArray().at(0).toObject().keys())
        QVERIFY2(src.contains(u"\"%1\""_s.arg(key)),
                 qPrintable(u"image_components.py does not read '%1'"_s.arg(key)));
    for (const char *flag : imf::fixKeys())
        QVERIFY2(src.contains(u"\"%1\""_s.arg(QLatin1String(flag))),
                 qPrintable(u"image_components.py does not read '%1'"_s.arg(QLatin1String(flag))));
}

void TestImageFitRequest::bodyOmitsUnsetValuesAndSendsTheFlags()
{
    const QJsonObject comp =
            imf::requestBody(sampleRequest()).value(u"components"_s).toArray().at(0).toObject();
    QVERIFY(comp.contains(u"x"_s) && comp.contains(u"y"_s));
    QVERIFY(comp.contains(u"major_fwhm_arcsec"_s));
    // Left to the backend: the peak from the pixel, the minor axis from the beam.
    QVERIFY(!comp.contains(u"peak"_s));
    QVERIFY(!comp.contains(u"minor_fwhm_arcsec"_s));
    QVERIFY(!comp.contains(u"pa_deg"_s));
    QCOMPARE(comp.value(u"fix_major"_s).toBool(), true);
    QVERIFY(!comp.contains(u"fix_x"_s));
}

void TestImageFitRequest::bodyAsksForPeaksWhenNoComponentIsListed()
{
    imf::Request r;
    r.autoComponents = 3;
    r.background.kind = u"none"_s;
    const QJsonObject body = imf::requestBody(r);
    QCOMPARE(body.value(u"auto_components"_s).toInt(), 3);
    QVERIFY(!body.contains(u"components"_s));
    QCOMPARE(body.value(u"background"_s).toString(), u"none"_s);
    QVERIFY(!body.contains(u"channel"_s));   // an image has no channel to name
    QVERIFY(!body.contains(u"region"_s));
}

void TestImageFitRequest::replayStepUsesTheRoutesFieldNames()
{
    const ReplayStep step = imf::step(sampleRequest(), u"dataset_id: the one opened."_s);
    QCOMPARE(step.route, u"/v1/photometry/image_fit/{dataset_id}"_s);
    const QSet<QString> fields = imageFitFields();
    for (const QString &key : step.request.keys())
        QVERIFY2(fields.contains(key), qPrintable(u"the backend has no field '%1'"_s.arg(key)));
    QVERIFY(backendSource(u"routers/photometry.py"_s).contains(u"/v1/photometry/image_fit/{dataset_id}"_s));
}

void TestImageFitRequest::parseResultReadsComponentsAndDeconvolution()
{
    const imf::Result r = imf::parseResult(answerJson(2, 6, 4));
    QVERIFY2(r.valid, qPrintable(r.error));
    QCOMPARE(r.components.size(), 2);
    const imf::Component &c = r.components.at(0);
    QCOMPARE(c.major.value, 8.0);
    QCOMPARE(c.major.err, 0.3);
    QCOMPARE(c.flux.value, 0.8);
    QCOMPARE(c.fluxUnit, u"Jy"_s);
    QCOMPARE(c.frame, u"icrs"_s);
    QCOMPARE(c.semiMajorPx, 4.0);
    QCOMPARE(c.semiMinorPx, 2.5);
    QVERIFY(c.fixed[3]);       // major
    QVERIFY(!c.fixed[0]);
    QVERIFY(c.deconvolved.known);
    QVERIFY(!c.deconvolved.resolved);
    QCOMPARE(c.deconvolved.majorUpper, 0.9);
    QVERIFY(!std::isfinite(c.deconvolved.pa.value));   // null: unresolved
    QCOMPARE(r.windowX, 3);
    QCOMPARE(r.windowW, 6);
    QCOMPARE(r.model.size(), 6 * 4 * 4);
    QVERIFY(r.hasBeam);
    QCOMPARE(r.background.kind, u"constant"_s);
    QCOMPARE(r.c0Err, 0.001);
    QCOMPARE(r.channel, 7);

    // Without a beam there is nothing to deconvolve.
    const imf::Result nb = imf::parseResult(answerJson(1, 3, 3, -1, /*deconvolved=*/false));
    QVERIFY(nb.valid);
    QVERIFY(!nb.components.at(0).deconvolved.known);
}

void TestImageFitRequest::parseResultRefusesMapsOfTheWrongSize()
{
    const imf::Result r = imf::parseResult(answerJson(1, 6, 4, /*mapBytes=*/10));
    QVERIFY(!r.valid);
    QVERIFY(r.error.contains(u"6 x 4"_s));
    QVERIFY(r.model.isEmpty());
    // An answer with no component is not a fit.
    QVERIFY(!imf::parseResult(answerJson(0, 6, 4)).valid);
}

void TestImageFitRequest::parseResultReadsARefusal()
{
    const imf::Result r = imf::parseResult(
            QJsonObject{ { u"detail"_s, u"The region is outside the image."_s } });
    QVERIFY(!r.valid);
    QCOMPARE(r.error, u"The region is outside the image."_s);
}

void TestImageFitRequest::refitStartsFromTheFittedValuesAndKeepsFixedFlags()
{
    const imf::Result r = imf::parseResult(answerJson(2, 6, 4));
    const QList<imf::Guess> g = imf::guessesFromResult(r);
    QCOMPARE(g.size(), 2);
    QCOMPARE(g.at(1).x, 40.0);
    QCOMPARE(g.at(0).majorArcsec, 8.0);
    QCOMPARE(g.at(0).paDeg, 100.0);
    QVERIFY(g.at(0).fixed[3]);
    QVERIFY(!g.at(0).fixed[4]);
    QCOMPARE(imf::backgroundFromResult(r).kind, u"constant"_s);
    QCOMPARE(imf::backgroundFromResult(r).c0, 0.01);
}

void TestImageFitRequest::csvCarriesProvenanceAndLeavesMissingCellsEmpty()
{
    imf::Result r = imf::parseResult(answerJson(2, 6, 4));
    r.components[1].deconvolved.known = false;
    const QString csv = imf::toCsv(r, { { u"map"_s, u"sdp9.fits"_s }, { u"region"_s, u"{a, b}"_s } });
    const QStringList lines = csv.split(u'\n', Qt::SkipEmptyParts);
    QVERIFY(lines.at(0).startsWith(u"# map: sdp9.fits"_s));
    QVERIFY(lines.at(1).startsWith(u"# region: {a, b}"_s));
    QVERIFY(csv.contains(u"# error method: empirical (60 refits"_s));
    QVERIFY(csv.contains(u"# beam: 6 x 4 arcsec, PA 30 deg"_s));
    QVERIFY(csv.contains(u"# background: constant c0=0.01+-0.001"_s));
    int rows = 0, header = -1;
    for (int i = 0; i < lines.size(); ++i) {
        if (lines.at(i).startsWith(u"component,"_s))
            header = i;
        else if (header >= 0)
            ++rows;
    }
    QVERIFY(header > 0);
    QCOMPARE(rows, 2);
    const int columns = lines.at(header).count(u',') + 1;
    // Every row has the header's columns, the empty ones included.
    QCOMPARE(lines.at(header + 1).count(u',') + 1, columns);
    QCOMPARE(lines.at(header + 2).count(u',') + 1, columns);
    QVERIFY(lines.at(header).contains(u"flux [Jy]"_s));
    // The component without a deconvolution ends in empty cells.
    QVERIFY(lines.at(header + 2).endsWith(u",,,,,,,"_s));
    // A cell with a comma is quoted.
    QCOMPARE(imf::csvCell(u"a,b"_s), u"\"a,b\""_s);
}

void TestImageFitRequest::parametersOnAFitLimitReachTheCsvAndTheText()
{
    QJsonObject answer = answerJson(2, 6, 4);
    QJsonArray comps = answer.value(u"components"_s).toArray();
    QJsonObject stuck = comps.at(1).toObject();
    for (const char *key : { "x_err", "peak_err", "major_fwhm_err_arcsec" })
        stuck.insert(QLatin1String(key), QJsonValue::Null);
    stuck.insert(u"at_limit"_s, QJsonArray{ u"major"_s, u"minor"_s, u"y"_s });
    comps.replace(1, stuck);
    answer.insert(u"components"_s, comps);
    answer.insert(u"notes"_s, QJsonArray{ u"component 2: major and minor width at the fit limit"_s });
    const imf::Result r = imf::parseResult(answer);
    QVERIFY(r.valid);
    QVERIFY(r.components.at(0).atLimit.isEmpty());
    QVERIFY(imf::atLimitText(r.components.at(0)).isEmpty());
    // A null error is an absent one, not zero or a tiny number.
    QVERIFY(!r.components.at(1).x.hasError());
    QCOMPARE(imf::atLimitText(r.components.at(1)),
             u"major width, minor width, y position"_s);
    const QString csv = imf::toCsv(r, {});
    QVERIFY(csv.contains(u"# warning: component 2: major and minor width at the fit limit"_s));
    const QStringList lines = csv.split(u'\n', Qt::SkipEmptyParts);
    qsizetype header = -1;
    for (qsizetype i = 0; i < lines.size(); ++i)
        if (lines.at(i).startsWith(u"component,"_s))
            header = i;
    QVERIFY(header > 0);
    QVERIFY(lines.at(header).endsWith(u",at_fit_limit"_s));
    QVERIFY(lines.at(header + 1).endsWith(u",no,"_s));
    QVERIFY(lines.at(header + 2).endsWith(u",major;minor;y"_s));
    QCOMPARE(lines.at(header + 2).count(u',') + 1, lines.at(header).count(u',') + 1);
}

void TestImageFitRequest::fitRegionIsTheSelectedRegionWithAnArea()
{
    rg::RegionList list;
    QVERIFY(imf::fitRegionOf(list) == nullptr);
    rg::Region point = areaRegion(rg::Shape::Point, u"P"_s);
    const int pid = list.add(point);
    QVERIFY2(imf::fitRegionOf(list) == nullptr, "a point has no area");
    const int bid = list.add(areaRegion(rg::Shape::Box, u"B"_s));
    QCOMPARE(imf::fitRegionOf(list)->name, u"B"_s);
    list.select(pid);
    QVERIFY(imf::fitRegionOf(list) == nullptr);
    list.select(bid);
    // A ring is not a place to fit, and neither is the fit's own ellipse.
    const int ring = list.add(areaRegion(rg::Shape::Annulus, u"R"_s));
    list.select(ring);
    QVERIFY(imf::fitRegionOf(list) == nullptr);
    imf::Component c;
    c.x = { 50.0, 0.1 };
    c.y = { 50.0, 0.1 };
    c.semiMajorPx = 5.0;
    c.semiMinorPx = 3.0;
    c.angleDeg = 20.0;
    const int own = list.add(imf::ellipseRegion(c, 1, 1));
    list.select(own);
    QVERIFY(imf::fitRegionOf(list) == nullptr);
}

void TestImageFitRequest::pointRegionsBecomeComponents()
{
    rg::RegionList list;
    for (int i = 0; i < 3; ++i) {
        rg::Region p = areaRegion(rg::Shape::Point, u"P"_s);
        p.center = { 10.0 + i, 20.0 - i };
        p.visible = (i != 1);
        list.add(p);
    }
    list.add(areaRegion(rg::Shape::Box, u"B"_s));
    const QList<imf::Guess> g = imf::guessesFromPointRegions(list);
    QCOMPARE(g.size(), 2);   // the hidden point is not offered
    QCOMPARE(g.at(0).x, 10.0);
    QCOMPARE(g.at(1).y, 18.0);
    QVERIFY(!std::isfinite(g.at(0).peak));
}

static imf::Result twoComponents()
{
    imf::Result r;
    r.valid = true;
    for (int i = 0; i < 2; ++i) {
        imf::Component c;
        c.x = { 30.0 + 20.0 * i, 0.1 };
        c.y = { 40.0, 0.1 };
        c.semiMajorPx = 5.0;
        c.semiMinorPx = 3.0;
        c.angleDeg = 25.0;
        r.components.append(c);
    }
    return r;
}

void TestImageFitRequest::aRunDrawsOneEllipsePerComponent()
{
    rg::RegionList list;
    const std::vector<int> ids = imf::drawRun(list, twoComponents(), 1);
    QCOMPARE(int(ids.size()), 2);
    const rg::Region *e = list.find(ids.front());
    QVERIFY(e);
    QCOMPARE(e->shape, rg::Shape::Ellipse);
    QCOMPARE(e->center[0], 30.0);
    QCOMPARE(e->semiAxes[0], 5.0);
    QCOMPARE(e->semiAxes[1], 3.0);
    QCOMPARE(e->angleDeg, 25.0);
    QCOMPARE(imf::runOf(*e), 1);
    QCOMPARE(e->name, u"Fit 1.1"_s);
}

void TestImageFitRequest::aNewRunReplacesTheEllipsesNotKept()
{
    rg::RegionList list;
    list.add(areaRegion(rg::Shape::Box, u"mine"_s));
    imf::drawRun(list, twoComponents(), 1);
    QCOMPARE(list.count(), 3);
    imf::drawRun(list, twoComponents(), 2);
    QCOMPARE(list.count(), 3);   // the box, and the two of run 2
    for (const rg::Region &r : list.regions())
        if (r.shape == rg::Shape::Ellipse)
            QCOMPARE(imf::runOf(r), 2);
}

void TestImageFitRequest::drawingARunKeepsTheFitRegionSelected()
{
    rg::RegionList list;
    const int box = list.add(areaRegion(rg::Shape::Box, u"B"_s));
    QVERIFY(imf::fitRegionOf(list) != nullptr);
    // After the run the box is still the region the next Fit reads, so the
    // request carries it instead of fitting the whole image.
    imf::drawRun(list, twoComponents(), 1);
    QCOMPARE(list.selectedId(), box);
    QVERIFY(imf::fitRegionOf(list) != nullptr);
    QCOMPARE(imf::fitRegionOf(list)->name, u"B"_s);
    // Again, from the replaced ellipses of the first run.
    imf::drawRun(list, twoComponents(), 2);
    QCOMPARE(list.selectedId(), box);
    QVERIFY(imf::fitRegionOf(list) != nullptr);
    // With nothing selected before, the list selects the first ellipse as for
    // any add; that one is not a fit region, and the user selects another.
    rg::RegionList other;
    imf::drawRun(other, twoComponents(), 1);
    QVERIFY(imf::fitRegionOf(other) == nullptr);
}

void TestImageFitRequest::aUnitChangeKeepsTheTypedBrightnessesPhysical()
{
    // Issue #920: a peak fixed at 1000 mJy/beam is 1 Jy/beam once Show as says Jy/beam.
    QList<imf::Guess> guesses;
    imf::Guess g;
    g.x = 4;
    g.y = 5;
    g.peak = 1000.0;   // mJy/beam, fixed
    g.fixed[2] = true;
    guesses.append(g);
    imf::Guess unset;   // a component whose peak is not set yet
    guesses.append(unset);
    imf::Background background;
    background.kind = u"plane"_s;
    background.c0 = 3.0;
    imf::scaleBrightnesses(guesses, background, 1.0 / 1000.0);
    QCOMPARE(guesses.first().peak, 1.0);
    QCOMPARE(guesses.first().x, 4.0);   // positions are not brightnesses
    QVERIFY(guesses.first().fixed[2]);
    QVERIFY(std::isnan(guesses.last().peak));
    QCOMPARE(background.c0, 0.003);
    QVERIFY(std::isnan(background.cx));
    // Back again, and a factor that is no scale changes nothing.
    imf::scaleBrightnesses(guesses, background, 1000.0);
    QCOMPARE(guesses.first().peak, 1000.0);
    imf::scaleBrightnesses(guesses, background, 0.0);
    QCOMPARE(guesses.first().peak, 1000.0);
}

void TestImageFitRequest::brightnessesFollowTheUnitTheWindowShows()
{
    // Issue #856: a map shown as mJy/beam (shown = file * 1000) is read and typed there; the
    // route and the recipe take the file's Jy/beam.
    imf::Request shown;
    imf::Guess g;
    g.x = 4;
    g.y = 5;
    g.peak = 250.0;   // mJy/beam
    shown.guesses.append(g);
    shown.background.kind = u"plane"_s;
    shown.background.c0 = 3.0;
    shown.background.cx = 0.5;
    const imf::Request file = imf::toFileUnits(shown, 1000.0);
    QCOMPARE(file.guesses.first().peak, 0.25);
    QCOMPARE(file.guesses.first().x, 4.0);   // positions are not brightnesses
    QCOMPARE(file.background.c0, 0.003);
    QVERIFY(std::isnan(file.background.cy));   // a value that was not set stays unset
    QCOMPARE(imf::toFileUnits(shown, 1.0).guesses.first().peak, 250.0);

    imf::Result r;
    r.valid = true;
    r.bunit = u"Jy/beam"_s;
    imf::Component c;
    c.peak = { 0.25, 0.01 };
    c.major = { 6.0, 0.2 };
    r.components.append(c);
    r.background.c0 = 0.003;
    r.residualRms = 0.0004;
    const float model[2] = { 0.5f, -0.25f };
    r.model = QByteArray(reinterpret_cast<const char *>(model), sizeof(model));
    imf::toDisplayUnits(r, 1000.0, u"mJy/beam"_s);
    QCOMPARE(r.bunit, u"mJy/beam"_s);
    QCOMPARE(r.components.first().peak.value, 250.0);
    QCOMPARE(r.components.first().peak.err, 10.0);
    QCOMPARE(r.components.first().major.value, 6.0);   // sizes stay
    QCOMPARE(r.background.c0, 3.0);
    QCOMPARE(r.residualRms, 0.4);
    float scaled[2];
    std::memcpy(scaled, r.model.constData(), sizeof(scaled));
    QCOMPARE(scaled[0], 500.0f);
    QCOMPARE(scaled[1], -250.0f);
    // the file's own unit touches nothing
    imf::Result same;
    same.bunit = u"Jy/beam"_s;
    imf::toDisplayUnits(same, 1.0, u"Jy/beam"_s);
    QCOMPARE(same.bunit, u"Jy/beam"_s);
}

void TestImageFitRequest::keptEllipsesAreOrdinaryRegions()
{
    rg::RegionList list;
    imf::drawRun(list, twoComponents(), 1);
    QCOMPARE(imf::keepRun(list), 2);
    for (const rg::Region &r : list.regions())
        QCOMPARE(imf::runOf(r), 0);
    // The next run leaves them alone and draws its own.
    imf::drawRun(list, twoComponents(), 2);
    QCOMPARE(list.count(), 4);
    // A kept ellipse can be the next fit's region, as any ellipse can.
    list.select(list.regions().front().id);
    QVERIFY(imf::fitRegionOf(list) != nullptr);
}

void TestImageFitRequest::erasingARunTakesOnlyItsEllipses()
{
    rg::RegionList list;
    imf::drawRun(list, twoComponents(), 1);
    imf::keepRun(list);
    imf::drawRun(list, twoComponents(), 2);
    QVERIFY(imf::eraseRun(list, 2));
    QCOMPARE(list.count(), 2);   // the two kept ones remain
    QVERIFY(!imf::eraseRun(list, 2));
}
