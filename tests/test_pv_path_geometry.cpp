#include "TestPvPathGeometry.h"

#include "gui/PvPathGeometry.h"

#include <QtTest>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

using pvpath::Path;
using pvpath::Vertex;

void TestPvPathGeometry::widthInArcsecAndBackToPixels()
{
    QCOMPARE(pvpath::widthArcsec(3, 1.5), 4.5);
    QCOMPARE(pvpath::widthPixelsForArcsec(4.5, 1.5), 3);
    QCOMPARE(pvpath::widthPixelsForArcsec(4.0, 1.5), 3);    // the nearest whole width
    QCOMPARE(pvpath::widthPixelsForArcsec(0.2, 1.5), 1);    // never below one pixel
    QCOMPARE(pvpath::widthPixelsForArcsec(10.0, 0.0), 1);   // scale unknown
    QCOMPARE(pvpath::widthText(3, 1.5), QStringLiteral("3 px (4.5 arcsec)"));
    QCOMPARE(pvpath::widthText(3, 0.0), QStringLiteral("3 px"));
}

void TestPvPathGeometry::bandEdgesAreTheBackendsBand()
{
    const pvpath::SkyMatrix square{ 1.0, 0.0, 0.0, 1.0 };
    const Path along{ { 0, 0 }, { 10, 0 } };
    QVERIFY(pvpath::bandEdges(along, 1, square).upper.empty());   // one pixel: no band
    // Three samples across: one step to each side of the path, along the normal.
    const auto band = pvpath::bandEdges(along, 3, square);
    QCOMPARE(band.upper.size(), std::size_t(2));
    QCOMPARE(band.upper[0], (Vertex{ 0.0, 1.0 }));
    QCOMPARE(band.lower[1], (Vertex{ 10.0, -1.0 }));
    // Pixels twice as tall as wide on the sky: the band is measured on the sky,
    // so a 1-step offset across a horizontal path is half a pixel in y.
    const pvpath::SkyMatrix tall{ 1.0, 0.0, 0.0, 2.0 };
    QCOMPARE(pvpath::sampleStep(tall), 1.0);
    const auto b2 = pvpath::bandEdges(along, 3, tall);
    QVERIFY(std::abs(b2.upper[0][1] - 0.5) < 1e-12);
}

void TestPvPathGeometry::bandPolygonGoesAlongAndBack()
{
    const pvpath::SkyMatrix square{ 1.0, 0.0, 0.0, 1.0 };
    const auto poly = pvpath::bandPolygon({ { 0, 0 }, { 10, 0 }, { 10, 8 } }, 3, square);
    QCOMPARE(poly.size(), std::size_t(6));        // three on each edge
    QCOMPARE(poly.front()[0], 0.0);               // starts at the first vertex's upper edge
    QCOMPARE(poly[2], (Vertex{ 9.0, 8.0 }));      // last vertex, upper edge ...
    QCOMPARE(poly[3], (Vertex{ 11.0, 8.0 }));     // ... and straight back along the lower one
    QVERIFY(pvpath::bandPolygon({ { 0, 0 }, { 10, 0 } }, 1, square).empty());
}

void TestPvPathGeometry::verticesAreNumberedFromOne()
{
    QCOMPARE(pvpath::vertexName(0), QStringLiteral("1"));
    QCOMPARE(pvpath::vertexName(4), QStringLiteral("5"));
    QCOMPARE(pvpath::vertexListText({ { 12.0, 4.5 }, { 30.0, 8.0 } }),
             QStringLiteral("1 (12.0, 4.5); 2 (30.0, 8.0)"));
}

void TestPvPathGeometry::hitVertexPicksTheNearestWithinTolerance()
{
    const Path pts{ { 0, 0 }, { 10, 0 }, { 12, 0 } };
    QCOMPARE(pvpath::hitVertex(pts, { 11.2, 0.5 }, 3.0), 2);   // nearer to 12 than to 10
    QCOMPARE(pvpath::hitVertex(pts, { 0.5, 0.5 }, 3.0), 0);
    QCOMPARE(pvpath::hitVertex(pts, { 5, 5 }, 3.0), -1);
}

void TestPvPathGeometry::hitSegmentReportsSegmentAndPosition()
{
    const Path pts{ { 0, 0 }, { 10, 0 }, { 10, 10 } };
    const auto h = pvpath::hitSegment(pts, { 2.5, 1.0 }, 2.0);
    QCOMPARE(h.segment, 0);
    QVERIFY(std::abs(h.t - 0.25) < 1e-12);
    QVERIFY(std::abs(h.distance - 1.0) < 1e-12);
    QCOMPARE(pvpath::hitSegment(pts, { 11, 6 }, 2.0).segment, 1);
    QCOMPARE(pvpath::hitSegment(pts, { 5, 5 }, 2.0).segment, -1);
}

void TestPvPathGeometry::translateAndRotate()
{
    const Path pts{ { 0, 0 }, { 2, 0 } };
    const Path moved = pvpath::translated(pts, 1.5, -2.0);
    QCOMPARE(moved[1][0], 3.5);
    QCOMPARE(moved[1][1], -2.0);
    const Vertex c = pvpath::centroid(pts);
    QCOMPARE(c[0], 1.0);
    const Path turned = pvpath::rotated(pts, c, M_PI / 2);
    QVERIFY(std::abs(turned[0][0] - 1.0) < 1e-12 && std::abs(turned[0][1] + 1.0) < 1e-12);
    QVERIFY(std::abs(turned[1][0] - 1.0) < 1e-12 && std::abs(turned[1][1] - 1.0) < 1e-12);
    QVERIFY(std::abs(pvpath::length(turned) - 2.0) < 1e-12);   // rigid
    QVERIFY(std::abs(pvpath::angleAround({ 0, 0 }, { 0, 3 }) - M_PI / 2) < 1e-12);
}

void TestPvPathGeometry::insertAndRemoveVertices()
{
    const Path pts{ { 0, 0 }, { 10, 0 } };
    const Path three = pvpath::withVertexInserted(pts, 0, { 5, 1 });
    QCOMPARE(three.size(), std::size_t(3));
    QCOMPARE(three[1][0], 5.0);
    QCOMPARE(pvpath::withVertexInserted(pts, 1, { 5, 1 }).size(), std::size_t(2));   // no segment 1
    QCOMPARE(pvpath::withVertexRemoved(three, 1), pts);
    QCOMPARE(pvpath::withVertexRemoved(pts, 0), pts);   // a path keeps two vertices
}

void TestPvPathGeometry::smoothCurvePassesThroughControlVertices()
{
    const Path control{ { 0, 0 }, { 10, 10 }, { 20, 0 }, { 40, 5 } };
    const Path curve = pvpath::smoothed(control, 8);
    QCOMPARE(curve.size(), std::size_t(3 * 8 + 1));
    for (std::size_t i = 0; i < control.size(); ++i) {
        const Vertex &onCurve = curve[i * 8];
        QVERIFY2(std::hypot(onCurve[0] - control[i][0], onCurve[1] - control[i][1]) < 1e-9,
                 qPrintable(QString::number(i)));
    }
    // Smooth, not a polyline: the midpoint of the first span is off the chord.
    const Vertex &mid = curve[4];
    QVERIFY(std::abs(mid[0] - mid[1]) > 0.1);
    QVERIFY(pvpath::length(curve) > pvpath::length(control));
}

void TestPvPathGeometry::smoothCurveOfTwoVerticesIsTheLine()
{
    const Path two{ { 1, 2 }, { 3, 4 } };
    QCOMPARE(pvpath::smoothed(two, 8), two);
}

void TestPvPathGeometry::controlVerticesAreMarkedOnTheSmoothCurveOnly()
{
    const Path control{ { 0, 0 }, { 10, 10 }, { 20, 0 }, { 40, 5 } };
    const int s = pvpath::kSmoothSamplesPerSegment;
    const Path curve = pvpath::smoothed(control, s);
    const auto at = pvpath::controlIndices(control.size(), s, curve.size());
    // One mark per control vertex, not one per sample of the curve.
    QCOMPARE(at.size(), control.size());
    QVERIFY(curve.size() > control.size());
    // Offsets along the curve, as the backend reports them for the samples it cut.
    std::vector<double> offset{ 0.0 };
    for (std::size_t i = 1; i < curve.size(); ++i)
        offset.push_back(offset.back() + std::hypot(curve[i][0] - curve[i - 1][0],
                                                    curve[i][1] - curve[i - 1][1]));
    double previous = -1.0;
    for (std::size_t i = 0; i < control.size(); ++i) {
        // The sample is the control vertex itself...
        QVERIFY(std::hypot(curve[at[i]][0] - control[i][0], curve[at[i]][1] - control[i][1]) < 1e-9);
        // ...so its offset is the curve's arc length up to that vertex.
        QVERIFY(offset[at[i]] > previous);
        previous = offset[at[i]];
    }
    QCOMPARE(offset[at.front()], 0.0);
    QCOMPARE(offset[at.back()], offset.back());
    // The marks are further along than the polyline's own lengths: the curve bends.
    QVERIFY(offset[at.back()] > pvpath::length(control));
    // A path that is not that curve gets no marks rather than wrong ones.
    QVERIFY(pvpath::controlIndices(control.size(), s, curve.size() + 1).empty());
}

void TestPvPathGeometry::controlIndicesOfAnUnsmoothedPathAreTheVertices()
{
    const Path control{ { 0, 0 }, { 10, 10 }, { 20, 0 }, { 40, 5 } };
    const auto same = pvpath::controlIndices(control.size(), 1, control.size());
    QCOMPARE(same, (std::vector<std::size_t>{ 0, 1, 2, 3 }));
    // Two vertices stay a straight cut with smoothing on.
    const auto two = pvpath::controlIndices(2, pvpath::kSmoothSamplesPerSegment,
                                            pvpath::smoothed({ { 1, 2 }, { 3, 4 } }).size());
    QCOMPARE(two, (std::vector<std::size_t>{ 0, 1 }));
    QVERIFY(pvpath::controlIndices(0, 8, 1).empty());
}

void TestPvPathGeometry::descendingSpectralAxisRowsAreReversed()
{
    // 2 samples × 3 channels; emission in channel 2 (row 2 in channel order).
    const std::vector<double> rows{ 0, 0, 0, 0, 7, 9 };
    // CDELT3 < 0: channel 2 is the LOWEST velocity → it must become row 0.
    const auto desc = pvpath::rowsOnUniformSpectralGrid(rows, 2, 3, { 500, 498, 496 });
    QCOMPARE(desc.rows, 3);
    QCOMPARE(desc.values, (std::vector<double>{ 7, 9, 0, 0, 0, 0 }));
    // Ascending axis: unchanged.
    QCOMPARE(pvpath::rowsOnUniformSpectralGrid(rows, 2, 3, { 1, 2, 3 }).values, rows);
    // Inconsistent sizes: untouched rather than garbled.
    QCOMPARE(pvpath::rowsOnUniformSpectralGrid(rows, 2, 3, { 3, 2 }).values, rows);
}

void TestPvPathGeometry::nonLinearSpectralAxisIsPlacedByValue()
{
    // 1 sample × 3 channels at coordinates 0, 1, 10: a uniform plot grid with the
    // finest spacing (1) has 11 rows; rows 0 and 1 are channels 0 and 1, rows
    // 2..5 are nearest to channel 1, rows 6..10 to channel 2. The middle channel
    // is NOT stretched to the middle of the axis (5).
    const auto g = pvpath::rowsOnUniformSpectralGrid({ 100, 200, 300 }, 1, 3, { 0, 1, 10 });
    QCOMPARE(g.rows, 11);
    QCOMPARE(g.values, (std::vector<double>{ 100, 200, 200, 200, 200, 200, 300, 300, 300, 300, 300 }));

    // 5000 mildly non-linear channels: no channel may be dropped.
    std::vector<double> values, spectral;
    for (int i = 0; i < 5000; ++i) {
        values.push_back(i);
        spectral.push_back(i + 1e-5 * i * i);
    }
    const auto big = pvpath::rowsOnUniformSpectralGrid(values, 1, 5000, spectral);
    std::vector<bool> seen(5000, false);
    for (double v : big.values)
        seen[std::size_t(v)] = true;
    QVERIFY(std::all_of(seen.begin(), seen.end(), [](bool b) { return b; }));

    // An outlier coordinate makes the fine grid too large: one row per channel,
    // in value order, none lost.
    const auto far = pvpath::rowsOnUniformSpectralGrid({ 10, 20, 30, 40 }, 1, 4, { 0, 1, 2, 10000 });
    QCOMPARE(far.rows, 4);
    QCOMPARE(far.values, (std::vector<double>{ 10, 20, 30, 40 }));
}

void TestPvPathGeometry::diagramNumbersReuseTheLowestFreeOne()
{
    QCOMPARE(pvpath::nextDiagramNumber({}), 1);
    QCOMPARE(pvpath::nextDiagramNumber({ 1 }), 2);
    QCOMPARE(pvpath::nextDiagramNumber({ 1, 2, 3 }), 4);
    // A removed one is taken again, so the rows stay 1..N.
    QCOMPARE(pvpath::nextDiagramNumber({ 1, 3 }), 2);
    QCOMPARE(pvpath::nextDiagramNumber({ 2, 3 }), 1);
}

void TestPvPathGeometry::diagramIdAndLabelAreNumbered()
{
    // The first cut keeps the plain stem and label; the next ones are numbered, and no two
    // numbers give the same id.
    QCOMPARE(pvpath::diagramIdStem(1), u"pv"_s);
    QCOMPARE(pvpath::diagramLabel(1), u"PV diagram"_s);
    QCOMPARE(pvpath::diagramIdStem(2), u"pv2"_s);
    QCOMPARE(pvpath::diagramLabel(2), u"PV diagram 2"_s);
    QCOMPARE(pvpath::diagramLabel(12), u"PV diagram 12"_s);
    QSet<QString> ids;
    for (int n = 1; n <= 20; ++n)
        ids.insert(pvpath::diagramIdStem(n));
    QCOMPARE(ids.size(), 20);
}

void TestPvPathGeometry::newPvRowStaysHighlightedWhileItsPaneIsInFront()
{
    // Just created: selected, in the pane it was selected in, same view: stays.
    QVERIFY(pvpath::keepPvRowHighlighted(true, 0, 0, true));
    // The user selected another row (the moment), or the PV is not the selection any more.
    QVERIFY(!pvpath::keepPvRowHighlighted(false, 0, 0, true));
    // Another pane came to the front, or the pane got another view: the row follows the pane.
    QVERIFY(!pvpath::keepPvRowHighlighted(true, 0, 1, true));
    QVERIFY(!pvpath::keepPvRowHighlighted(true, 0, 0, false));
    // Nothing was pinned.
    QVERIFY(!pvpath::keepPvRowHighlighted(true, -1, -1, true));
}
