// test_catalogue_reproject.cpp
// See TestCatalogueReproject.h.

#include "TestCatalogueReproject.h"

#include "gui/CatalogueReproject.h"

#include <QTest>

#include <cmath>

using namespace visivo::catalogue;

namespace {

// Three sources as installCatalogueOverlay leaves them: a cross of two
// polylines around each anchor; source 2 was given in pixels.
struct Overlay
{
    std::vector<Pixel> pixels{ { 10.0, 20.0 }, { 30.0, 40.0 }, { 50.0, 60.0 } };
    std::vector<Polyline> polylines;
    std::vector<int> first{ 0, 2, 4 };
    std::vector<int> count{ 2, 2, 2 };
    QStringList labels{ QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c") };

    Overlay()
    {
        for (const Pixel &p : pixels) {
            polylines.push_back({ { p[0] - 3.0, p[1] }, { p[0] + 3.0, p[1] } });
            polylines.push_back({ { p[0], p[1] - 3.0 }, { p[0], p[1] + 3.0 } });
        }
    }

    OverlayGeometry geometry() { return { pixels, polylines, first, count, labels }; }
};

}   // namespace

void TestCatalogueReproject::placedSourcesMoveWithTheirMarkers()
{
    Overlay o;
    reprojectSources(
            o.geometry(), [](std::size_t i) { return i == 2; },
            [](std::size_t i, Pixel &anchor) {
                anchor = i == 0 ? Pixel{ 12.5, 18.0 } : Pixel{ 31.0, 44.0 };
                return true;
            });
    QCOMPARE(o.pixels[0], (Pixel{ 12.5, 18.0 }));
    QCOMPARE(o.polylines[0][0], (Pixel{ 9.5, 18.0 }));
    QCOMPARE(o.polylines[1][1], (Pixel{ 12.5, 21.0 }));
    QCOMPARE(o.pixels[1], (Pixel{ 31.0, 44.0 }));
    QCOMPARE(o.polylines[3][0], (Pixel{ 31.0, 41.0 }));
    // Given in pixels: left where it was.
    QCOMPARE(o.pixels[2], (Pixel{ 50.0, 60.0 }));
    QCOMPARE(o.polylines[4][0], (Pixel{ 47.0, 60.0 }));
    QCOMPARE(o.labels, (QStringList{ QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c") }));
}

void TestCatalogueReproject::aRejectedSourceLeavesTheViewButKeepsItsRow()
{
    // Placed on the linear plane, then the header arrives and the projection
    // has no pixel for source 1 (the far side of a SIN grid).
    Overlay o;
    reprojectSources(
            o.geometry(), [](std::size_t) { return false; },
            [](std::size_t i, Pixel &anchor) {
                anchor = { 10.0 * double(i) + 5.0, 7.0 };
                return i != 1;
            });
    QCOMPARE(o.pixels.size(), std::size_t(3));
    QVERIFY(sourcePlaced(o.pixels[0]));
    QVERIFY(!sourcePlaced(o.pixels[1]));
    QVERIFY(sourcePlaced(o.pixels[2]));
    // No marker, no label: nothing is drawn, nothing can be picked.
    QVERIFY(o.polylines[2].empty() && o.polylines[3].empty());
    QVERIFY(o.labels[1].isEmpty());
    for (const Polyline &line : o.polylines)
        for (const Pixel &p : line)
            QVERIFY(std::isfinite(p[0]) && std::isfinite(p[1]));
}

void TestCatalogueReproject::aRejectedSourceCannotBeCentredOn()
{
    Overlay o;
    reprojectSources(
            o.geometry(), [](std::size_t) { return false; },
            [](std::size_t i, Pixel &anchor) {
                anchor = { 1.0, 2.0 };
                return i != 0;
            });
    QVERIFY(!centreOf(o.pixels, 0));
    QCOMPARE(*centreOf(o.pixels, 1), (Pixel{ 1.0, 2.0 }));
    QVERIFY(!centreOf(o.pixels, -1));
    QVERIFY(!centreOf(o.pixels, 3));
    // A projection that answers yes with a NaN is a rejection too.
    Overlay p;
    reprojectSources(
            p.geometry(), [](std::size_t) { return false; },
            [](std::size_t, Pixel &anchor) {
                anchor = { std::nan(""), 1.0 };
                return true;
            });
    QVERIFY(!centreOf(p.pixels, 0) && !centreOf(p.pixels, 1) && !centreOf(p.pixels, 2));
}
