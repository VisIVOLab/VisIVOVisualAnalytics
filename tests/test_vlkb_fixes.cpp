// test_vlkb_fixes.cpp - issue #857.
//
// "Download & Open (3)" gave two layers: the cutouts finish in any order, and
// one was lost between the inventory's queue and the window's. The order logic
// is plain data, so the fake completions below stand in for the three fetches.

#include "TestVlkbFixes.h"

#include "gui/Catalogue3DParser.h"
#include "gui/CatalogueOverlayUtils.h"
#include "gui/VlkbLayerOrder.h"

#include <QFutureWatcher>
#include <QtConcurrent>
#include <QTest>

#include <algorithm>
#include <cmath>
#include <memory>
#include <numeric>

using namespace Qt::StringLiterals;
using visivo::VlkbLayerOrder;

namespace {

QStringList names(const QList<VlkbLayerOrder::Layer> &layers)
{
    QStringList out;
    for (const auto &l : layers)
        out << l.name;
    return out;
}

// One inventory, three Hi-GAL bands selected in this order.
const QStringList kBands{ u"Hi-GAL 70"_s, u"Hi-GAL 160"_s, u"Hi-GAL 250"_s };

}   // namespace

void TestVlkbFixes::completionsInSelectionOrderAreReleasedAtOnce()
{
    VlkbLayerOrder order;
    const int a = order.reserve(), b = order.reserve(), c = order.reserve();
    QCOMPARE(names(order.complete(a, u"/a.fits"_s, kBands[0])), QStringList{ kBands[0] });
    QCOMPARE(names(order.complete(b, u"/b.fits"_s, kBands[1])), QStringList{ kBands[1] });
    QCOMPARE(names(order.complete(c, u"/c.fits"_s, kBands[2])), QStringList{ kBands[2] });
    QCOMPARE(order.outstanding(), 0);
}

void TestVlkbFixes::completionsInAnyOrderComeOutInSelectionOrder()
{
    // Every arrival order of three concurrent fetches, with the layers added
    // as they are released: none lost, none duplicated, selection order kept.
    QList<int> arrival{ 0, 1, 2 };
    do {
        VlkbLayerOrder order;
        const int tickets[3] = { order.reserve(), order.reserve(), order.reserve() };
        QStringList added;
        for (const int i : arrival)
            added << names(order.complete(tickets[i], u"/%1.fits"_s.arg(i), kBands[i]));
        QCOMPARE(added, kBands);
        QCOMPARE(order.outstanding(), 0);
    } while (std::next_permutation(arrival.begin(), arrival.end()));
}

void TestVlkbFixes::aLateFirstCutoutReleasesTheOnesThatWaited()
{
    VlkbLayerOrder order;
    const int a = order.reserve(), b = order.reserve(), c = order.reserve();
    QVERIFY(order.complete(c, u"/c.fits"_s, kBands[2]).isEmpty());
    QVERIFY(order.complete(b, u"/b.fits"_s, kBands[1]).isEmpty());
    QCOMPARE(order.outstanding(), 3);   // finished, but behind the first
    QCOMPARE(names(order.complete(a, u"/a.fits"_s, kBands[0])), kBands);
}

void TestVlkbFixes::theOrderOutlivesTheInventoryThatMadeIt()
{
    // The inventory (the widget) is closed while the first cutout is still out: the requests
    // hold the order state, so the one that finished early is released with the late one.
    auto owner = std::make_shared<VlkbLayerOrder>();
    const std::shared_ptr<VlkbLayerOrder> held = owner;   // what a request captures
    const int a = held->reserve(), b = held->reserve();
    QVERIFY(held->complete(b, u"/b.fits"_s, kBands[1]).isEmpty());
    owner.reset();   // the widget is gone
    QCOMPARE(names(held->complete(a, u"/a.fits"_s, kBands[0])),
             (QStringList{ kBands[0], kBands[1] }));
}

void TestVlkbFixes::aFailedCutoutDoesNotHoldTheOthersBack()
{
    VlkbLayerOrder order;
    const int a = order.reserve(), b = order.reserve(), c = order.reserve();
    QVERIFY(order.complete(c, u"/c.fits"_s, kBands[2]).isEmpty());
    // The failure was shown to the user; the layers behind it go ahead.
    QVERIFY(order.fail(a).isEmpty());   // b is still out, so nothing yet
    QCOMPARE(names(order.complete(b, u"/b.fits"_s, kBands[1])),
             (QStringList{ kBands[1], kBands[2] }));
    QCOMPARE(order.outstanding(), 0);
}

void TestVlkbFixes::everyRequestEndsAsALayerOrAFailure()
{
    // Five requests, one fails: four layers come out, whatever the order.
    QList<int> arrival{ 0, 1, 2, 3, 4 };
    do {
        VlkbLayerOrder order;
        int tickets[5];
        for (int &t : tickets)
            t = order.reserve();
        QStringList added;
        for (const int i : arrival) {
            if (i == 2)
                added << names(order.fail(tickets[i]));
            else
                added << names(order.complete(tickets[i], u"/%1.fits"_s.arg(i), u"L%1"_s.arg(i)));
        }
        QCOMPARE(added, (QStringList{ u"L0"_s, u"L1"_s, u"L3"_s, u"L4"_s }));
        QCOMPARE(order.outstanding(), 0);
    } while (std::next_permutation(arrival.begin(), arrival.end()));
}

void TestVlkbFixes::aSlotSettledTwiceOrNeverIssuedIsIgnored()
{
    VlkbLayerOrder order;
    const int a = order.reserve(), b = order.reserve();
    QVERIFY(order.complete(b, u"/b.fits"_s, kBands[1]).isEmpty());
    // A second answer for b must not replace or duplicate the first.
    QVERIFY(order.complete(b, u"/other.fits"_s, u"other"_s).isEmpty());
    QVERIFY(order.complete(99, u"/x.fits"_s, u"x"_s).isEmpty());
    QCOMPARE(names(order.complete(a, u"/a.fits"_s, kBands[0])),
             (QStringList{ kBands[0], kBands[1] }));
    // ... and a ticket that has been released is not released again.
    QVERIFY(order.complete(a, u"/a.fits"_s, kBands[0]).isEmpty());
}

void TestVlkbFixes::aNewBatchAfterAnOldOneStartsAtOnce()
{
    VlkbLayerOrder order;
    const int a = order.reserve();
    QCOMPARE(names(order.complete(a, u"/a.fits"_s, kBands[0])), QStringList{ kBands[0] });
    const int b = order.reserve();
    QCOMPARE(names(order.complete(b, u"/b.fits"_s, kBands[1])), QStringList{ kBands[1] });
}

void TestVlkbFixes::aWatcherStopsRunningBeforeItsFinishedSlotRuns()
{
    // The root cause of the lost layer. vtkWindowImage::isBusy() asked the
    // layer watcher "isRunning()", which turns false when the FUTURE finishes -
    // before the watcher's finished() slot has run. A layer requested in that
    // gap saw an idle window and started its own load; setFuture() on the one
    // watcher then discarded the pending finished() of the layer before it.
    // isBusy() now also holds m_layerLoadInFlight, which the slot clears.
    QFutureWatcher<int> watcher;
    int finishedSlots = 0;
    QObject::connect(&watcher, &QFutureWatcher<int>::finished, &watcher,
                     [&finishedSlots] { ++finishedSlots; });

    watcher.setFuture(QtConcurrent::run([] { return 1; }));
    watcher.future().waitForFinished();   // no events processed here
    QVERIFY(!watcher.isRunning());        // looks idle ...
    QCOMPARE(finishedSlots, 0);           // ... but the slot has not run

    watcher.setFuture(QtConcurrent::run([] { return 2; }));   // the lost-layer move
    watcher.future().waitForFinished();
    QTest::qWait(50);
    QCOMPARE(finishedSlots, 1);   // the first layer's finished() never came
}

// ── Filaments ────────────────────────────────────────────────────────────────

void TestVlkbFixes::aFilamentCentroidAndLength()
{
    // A 0.3 degree spine along the equator of Galactic coordinates.
    const std::vector<std::array<double, 2>> pts{ { 10.0, 0.0 }, { 10.1, 0.0 },
                                                  { 10.2, 0.0 }, { 10.3, 0.0 } };
    const auto s = CatalogueOverlayUtils::summariseSkyPolyline(pts);
    QVERIFY(s.valid);
    QVERIFY(std::abs(s.lonDeg - 10.15) < 1e-9);
    QVERIFY(std::abs(s.latDeg) < 1e-9);
    QVERIFY(std::abs(s.lengthDeg - 0.3) < 1e-9);

    // Away from the equator a degree of longitude is shorter: 0.2 deg of l at
    // b = 60 is 0.1 deg on the sky.
    const std::vector<std::array<double, 2>> high{ { 30.0, 60.0 }, { 30.2, 60.0 } };
    const auto h = CatalogueOverlayUtils::summariseSkyPolyline(high);
    QVERIFY(h.valid);
    QVERIFY(std::abs(h.lengthDeg - 0.1) < 1e-4);
    QVERIFY(std::abs(h.lonDeg - 30.1) < 1e-4);
}

void TestVlkbFixes::aFilamentAcrossLongitudeZeroIsNotOnTheFarSideOfTheSky()
{
    const std::vector<std::array<double, 2>> pts{ { 359.9, 0.5 }, { 0.1, 0.5 } };
    const auto s = CatalogueOverlayUtils::summariseSkyPolyline(pts);
    QVERIFY(s.valid);
    // A plain mean of the longitudes is 180.
    const double fromZero = std::min(s.lonDeg, 360.0 - s.lonDeg);
    QVERIFY(fromZero < 1e-6);
    QVERIFY(s.lonDeg >= 0.0 && s.lonDeg < 360.0);
    QVERIFY(std::abs(s.lengthDeg - 0.2) < 1e-3);
}

void TestVlkbFixes::anEmptyOrDegenerateOutlineHasNoPosition()
{
    QVERIFY(!CatalogueOverlayUtils::summariseSkyPolyline({}).valid);
    const double nan = std::nan("");
    QVERIFY(!CatalogueOverlayUtils::summariseSkyPolyline({ { nan, nan } }).valid);
    // A non-finite vertex is skipped, not allowed to poison the rest.
    const auto s = CatalogueOverlayUtils::summariseSkyPolyline({ { nan, 1.0 }, { 20.0, 1.0 } });
    QVERIFY(s.valid);
    QVERIFY(std::abs(s.lonDeg - 20.0) < 1e-9);
    QCOMPARE(s.lengthDeg, 0.0);
}

// ── 3-D catalogue sentinels ─────────────────────────────────────────────────

void TestVlkbFixes::theArchivesNoValueMarkersAreMissing()
{
    using Catalogue3DParser::detail::isMissingValue;
    QVERIFY(isMissingValue(QVariant()));
    QVERIFY(isMissingValue(QVariant(-9999)));
    QVERIFY(isMissingValue(QVariant(-9999.0)));
    QVERIFY(isMissingValue(QVariant(u"-9999"_s)));
    QVERIFY(isMissingValue(QVariant(u" -9999.0 "_s)));
    QVERIFY(isMissingValue(QVariant(u"missing"_s)));
    QVERIFY(isMissingValue(QVariant(u"Missing"_s)));
    QVERIFY(isMissingValue(QVariant(u"NaN"_s)));
    QVERIFY(isMissingValue(QVariant(u""_s)));
    QVERIFY(isMissingValue(QVariant(std::nan(""))));
    QVERIFY(!isMissingValue(QVariant(0.0)));
    QVERIFY(!isMissingValue(QVariant(-9998.5)));
    QVERIFY(!isMissingValue(QVariant(12.5)));
    QVERIFY(!isMissingValue(QVariant(u"M31"_s)));
    // Text that merely looks like a marker is a name, not a gap.
    QVERIFY(!isMissingValue(QVariant(u"NA"_s)));
    QVERIFY(!isMissingValue(QVariant(u"None"_s)));
    // In a position column -9999 is a coordinate; the words and NaN still are gaps.
    QVERIFY(!isMissingValue(QVariant(-9999.0), false));
    QVERIFY(!isMissingValue(QVariant(u"-9999"_s), false));
    QVERIFY(isMissingValue(QVariant(u"missing"_s), false));
    QVERIFY(isMissingValue(QVariant(std::nan("")), false));
}

void TestVlkbFixes::missingValuesAreNeverNumbers()
{
    // maybeNumeric feeds the colour scales, the ranges and the size mapping.
    double v = 42.0;
    QVERIFY(!Catalogue3DParser::detail::maybeNumeric(QVariant(-9999.0), v));
    QVERIFY(!Catalogue3DParser::detail::maybeNumeric(QVariant(u"missing"_s), v));
    QVERIFY(!Catalogue3DParser::detail::maybeNumeric(QVariant(u"-9999"_s), v));
    QCOMPARE(v, 42.0);   // left alone
    QVERIFY(Catalogue3DParser::detail::maybeNumeric(QVariant(u"3.5"_s), v));
    QCOMPARE(v, 3.5);
}

namespace {

Catalogue3DSchema xyzSchema()
{
    Catalogue3DSchema s;
    for (const QString &n : { u"name"_s, u"x"_s, u"y"_s, u"z"_s, u"flux"_s }) {
        s.fields.push_back({ n, n == u"name"_s ? u"string"_s : u"float"_s });
        s.headers.append(n);
    }
    s.xFieldName = u"x"_s;
    s.yFieldName = u"y"_s;
    s.zFieldName = u"z"_s;
    return s;
}

QVariantMap xyzRow(const QString &name, const QVariant &x, const QVariant &y, const QVariant &z,
                   const QVariant &flux)
{
    return { { u"name"_s, name }, { u"x"_s, x }, { u"y"_s, y }, { u"z"_s, z },
             { u"flux"_s, flux } };
}

}   // namespace

void TestVlkbFixes::aMissingCoordinateSkipsTheRow()
{
    const auto s = xyzSchema();
    const QList<QVariantMap> rows{
        xyzRow(u"a"_s, 1.0, 2.0, 3.0, 10.0),
        xyzRow(u"b"_s, -9999.0, 2.0, 3.0, 10.0),      // a real position
        xyzRow(u"c"_s, 1.0, u"missing"_s, 3.0, 10.0),  // no position
        xyzRow(u"d"_s, 4.0, 5.0, 6.0, -9999.0) };
    const auto parsed = Catalogue3DParser::parseBackendSubset(s, rows);
    QVERIFY(parsed.valid);
    QCOMPARE(parsed.entries.size(), std::size_t(3));
    QCOMPARE(parsed.skippedEntries, 1);
    // A source at x = -9999 is kept where it is.
    QCOMPARE(parsed.entries[1].sceneX, -9999.0);
    // The row with a missing flux keeps its position, but the flux is no number.
    const auto &d = parsed.entries[2];
    QCOMPARE(d.sceneX, 4.0);
    bool ok = true;
    Catalogue3DParser::detail::fieldDouble(d, s, u"flux"_s, &ok);
    QVERIFY(!ok);
    // ... and the position field itself is read as a number at -9999.
    Catalogue3DParser::detail::fieldDouble(parsed.entries[1], s, u"x"_s, &ok);
    QVERIFY(ok);
}

void TestVlkbFixes::aTableOfXyzHasNoSkyPosition()
{
    const auto s = xyzSchema();
    const auto parsed = Catalogue3DParser::parseBackendSubset(
            s, { xyzRow(u"a"_s, 1.0, 2.0, 3.0, 10.0) });
    QVERIFY(parsed.valid);
    QCOMPARE(parsed.entries.size(), std::size_t(1));
    // NaN, not 0: the table would otherwise say RA = Dec = 0.0000 on every row.
    QVERIFY(std::isnan(parsed.entries[0].raDeg));
    QVERIFY(std::isnan(parsed.entries[0].decDeg));
}

void TestVlkbFixes::aSkyTableKeepsItsPosition()
{
    Catalogue3DSchema s;
    for (const QString &n : { u"RA"_s, u"DEC"_s, u"z"_s }) {
        s.fields.push_back({ n, u"float"_s });
        s.headers.append(n);
    }
    s.raFieldName = u"RA"_s;
    s.decFieldName = u"DEC"_s;
    const QList<QVariantMap> rows{
        { { u"RA"_s, 10.5 }, { u"DEC"_s, -20.0 }, { u"z"_s, 0.02 } },
        { { u"RA"_s, u"missing"_s }, { u"DEC"_s, 5.0 }, { u"z"_s, 0.02 } } };
    const auto parsed = Catalogue3DParser::parseBackendSubset(s, rows);
    QVERIFY(parsed.valid);
    QCOMPARE(parsed.entries.size(), std::size_t(1));
    QCOMPARE(parsed.entries[0].raDeg, 10.5);
    QCOMPARE(parsed.entries[0].decDeg, -20.0);
    QCOMPARE(parsed.skippedEntries, 1);   // the row whose RA is "missing"
}

namespace {

Catalogue3DSchema galacticSchema()
{
    Catalogue3DSchema s;
    for (const QString &n : { u"designationft"_s, u"glonft"_s, u"glatft"_s, u"flux70"_s }) {
        s.fields.push_back({ n, n == u"designationft"_s ? u"string"_s : u"float"_s });
        s.headers.append(n);
    }
    s.glonFieldName = u"glonft"_s;
    s.glatFieldName = u"glatft"_s;
    return s;
}

QVariantMap galacticRow(const QString &name, const QVariant &l, const QVariant &b)
{
    return { { u"designationft"_s, name }, { u"glonft"_s, l }, { u"glatft"_s, b },
             { u"flux70"_s, 1.0 } };
}

}   // namespace

void TestVlkbFixes::aGalacticTableIsReadInItsOwnFrame()
{
    const auto s = galacticSchema();
    QVERIFY(s.isGalactic());
    QVERIFY(!s.isCartesian());
    // The Galactic centre is at RA 266.405, Dec -28.936 (J2000); l = 90, b = 0 at
    // RA 318.0, Dec +48.3; the north Galactic pole is the IAU pole itself.
    const auto parsed = Catalogue3DParser::parseBackendSubset(
            s, { galacticRow(u"G000.000+0.000"_s, 0.0, 0.0), galacticRow(u"b"_s, 90.0, 0.0),
                 galacticRow(u"c"_s, 10.0, 90.0) });
    QVERIFY(parsed.valid);
    QCOMPARE(parsed.entries.size(), std::size_t(3));
    QVERIFY(std::abs(parsed.entries[0].raDeg - 266.405) < 0.01);
    QVERIFY(std::abs(parsed.entries[0].decDeg + 28.936) < 0.01);
    QVERIFY(std::abs(parsed.entries[1].raDeg - 318.0) < 0.1);
    QVERIFY(std::abs(parsed.entries[1].decDeg - 48.33) < 0.1);
    QVERIFY(std::abs(parsed.entries[2].raDeg - 192.859) < 0.01);
    QVERIFY(std::abs(parsed.entries[2].decDeg - 27.128) < 0.01);
    // A positions-only table sits on the celestial sphere: there is no distance.
    QVERIFY(parsed.unplaced.empty());
}

void TestVlkbFixes::aGalacticTableNamesASourceByItsDesignation()
{
    const auto s = galacticSchema();
    QCOMPARE(Catalogue3DParser::detail::detectedNameField(s), u"designationft"_s);
    const auto parsed = Catalogue3DParser::parseBackendSubset(
            s, { galacticRow(u"HIGALBM12.3456+0.1234"_s, 12.3456, 0.1234) });
    QCOMPARE(Catalogue3DParser::detail::entryDisplayName(parsed.entries[0], s),
             u"HIGALBM12.3456+0.1234"_s);
}

void TestVlkbFixes::theRowsLeftOutAreCountedWithTheirReason()
{
    const auto s = galacticSchema();
    const auto parsed = Catalogue3DParser::parseBackendSubset(
            s, { galacticRow(u"a"_s, 10.0, 0.1),
                 galacticRow(u"b"_s, 10.0, -9999.0),            // no latitude on the archive
                 galacticRow(u"c"_s, -9999.0, 0.2),             // no longitude
                 galacticRow(u"d"_s, u"missing"_s, 0.3),        // not a number
                 galacticRow(u"e"_s, 11.0, 0.4) });
    QVERIFY(parsed.valid);
    QCOMPARE(parsed.entries.size(), std::size_t(2));
    QCOMPARE(parsed.skippedEntries, 3);
    int counted = 0;
    for (auto it = parsed.skippedByReason.cbegin(); it != parsed.skippedByReason.cend(); ++it)
        counted += it.value();
    QCOMPARE(counted, parsed.skippedEntries);          // every excluded row has a reason
    QCOMPARE(parsed.skippedByReason.size(), 2);        // off the sky, and no value
    const QString text = parsed.skippedText();
    QVERIFY(text.contains(u"-9999"_s));
    QVERIFY(text.contains(u"glatft"_s));
    QVERIFY(text.contains(u"2 rows"_s) || text.contains(u"1 row"_s));
}
