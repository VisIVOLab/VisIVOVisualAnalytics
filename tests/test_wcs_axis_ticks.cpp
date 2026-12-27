#include "TestWcsAxisTicks.h"

#include "gui/WcsAxisTicks.h"

#include <QtTest>

#include <cmath>

using namespace Qt::StringLiterals;
using visivo::AxisVoxel;

void TestWcsAxisTicks::theXAxisIsReadAlongTheBottomEdge()
{
    for (double t : { 0.0, 0.25, 0.5, 1.0 }) {
        const AxisVoxel v = visivo::xAxisTickVoxel(t, 10.0, 690.0, 5.0);
        QCOMPARE(v.x, 10.0 + t * 680.0);
        QCOMPARE(v.y, 5.0);   // the axis' own height, whatever t
    }
}

void TestWcsAxisTicks::theYAxisIsReadAlongTheLeftEdge()
{
    for (double t : { 0.0, 0.25, 0.5, 1.0 }) {
        const AxisVoxel v = visivo::yAxisTickVoxel(t, 5.0, 695.0, 10.0);
        QCOMPARE(v.x, 10.0);   // the axis' own column, whatever t
        QCOMPARE(v.y, 5.0 + t * 690.0);
    }
}

void TestWcsAxisTicks::aRotatedFrameLabelsTheLeftEdgeNotTheDiagonal()
{
    // HCG 44 in Galactic coordinates, to first order: b falls by ~1.5° across
    // the 700 columns and rises by ~0.45° up the 700 rows (astropy:
    // b(0,0) = 55.58, b(699,0) = 54.10, b(0,699) = 56.02).
    const auto latitude = [](double x, double y) { return 55.58 - 0.00212 * x + 0.00063 * y; };
    const double xMin = 0.0, xMax = 699.0, yMin = 0.0, yMax = 699.0;
    // The top label: read at the top-left corner, as the hover readout there says.
    const AxisVoxel top = visivo::yAxisTickVoxel(1.0, yMin, yMax, xMin);
    QVERIFY(std::abs(latitude(top.x, top.y) - 56.02) < 0.01);
    // Read on the diagonal it was the top-RIGHT corner's latitude, ~1.5° away:
    // the axis ran the wrong way against the readout.
    QVERIFY(std::abs(latitude(xMax, yMax) - latitude(top.x, top.y)) > 1.0);
    // Labels grow upwards, as b does along the left edge.
    double previous = -1e9;
    for (double t : { 0.0, 0.25, 0.5, 0.75, 1.0 }) {
        const AxisVoxel v = visivo::yAxisTickVoxel(t, yMin, yMax, xMin);
        const double b = latitude(v.x, v.y);
        QVERIFY(b > previous);
        previous = b;
    }
}

void TestWcsAxisTicks::aSmallFieldKeepsEveryTickLabelDistinct()
{
    // A 2 arcsec field of the Galactic continuum: five ticks 0.5 arcsec apart at
    // l = 230.7512. Two decimals printed "230.75" on every one of them.
    const double span = 2.0 / 3600.0;
    QVERIFY(visivo::degreeTickDecimals(span) >= 5);
    QSet<QString> labels;
    for (int i = 0; i < 5; ++i)
        labels.insert(visivo::formatDegreeTick(230.7512 + i * span / 4.0, span));
    QCOMPARE(labels.size(), 5);
    // A wide field and an unknown span (the hover readout) keep two decimals.
    QCOMPARE(visivo::degreeTickDecimals(2.0), 2);
    QCOMPARE(visivo::degreeTickDecimals(-1.0), 2);
    QCOMPARE(visivo::formatDegreeTick(29.5312, -1.0), QStringLiteral("29.53"));
    // The origin never reads "-0.000".
    QCOMPARE(visivo::formatDegreeTick(-1e-9, 0.01), QStringLiteral("0.0000"));
}

void TestWcsAxisTicks::aSpanAcrossZeroIsTheShortWayRound()
{
    QVERIFY(std::abs(visivo::angularAxisSpan(359.99, 0.01) - 0.02) < 1e-9);
    QCOMPARE(visivo::angularAxisSpan(10.0, 30.0), 20.0);
}

void TestWcsAxisTicks::theYTitleClearsLongLabels()
{
    // Short labels leave the title where it was.
    QCOMPARE(visivo::yAxisTitleX(136.0, 56.0, 8.0, 5, 7.5, 10.0), 56.0);
    // "230.751234" (10 characters) would run under it: it moves left, clear of them.
    const double x = visivo::yAxisTitleX(136.0, 56.0, 8.0, 10, 7.5, 10.0);
    QVERIFY(x < 56.0);
    QVERIFY(x + 9.0 <= 136.0 - 10.0 - 10 * 7.5);
    // ...but never off the window.
    QCOMPARE(visivo::yAxisTitleX(136.0, 56.0, 8.0, 40, 7.5, 10.0), 8.0);
}

void TestWcsAxisTicks::theGutterGrowsToTheLabelsAndTheTitle()
{
    // Sexagesimal labels with decimals (about 112 px at font 16) and an 18 px
    // thick title: the default 136 px gutter is short of the room they need, and
    // the title, put at the window's edge, would sit over the labels.
    const double needed = visivo::yAxisGutterNeeded(112.0, 18.0);
    QVERIFY(needed > 136.0);
    // In a gutter that size the title's left side is at the edge margin and its
    // right side is the gap short of the labels (the axis is at x = needed).
    const double axisX = needed;
    const double centre = axisX - 10.0 - 112.0 - 6.0 - 9.0;
    QCOMPARE(centre - 9.0, 4.0);
    // Short labels fit the default gutter, which is then left as it is.
    QVERIFY(visivo::yAxisGutterNeeded(60.0, 18.0) < 136.0);
}

void TestWcsAxisTicks::theGutterFollowsTheViewport()
{
    // A wide gutter measured in a wide window is cut back when the window narrows.
    QCOMPARE(visivo::yAxisGutterUsed(300.0, 1000.0), 300.0);
    QCOMPARE(visivo::yAxisGutterUsed(300.0, 500.0), 200.0);
    // Never under the default, even in a tiny pane.
    QCOMPARE(visivo::yAxisGutterUsed(300.0, 200.0), 136.0);
    QCOMPARE(visivo::yAxisGutterUsed(50.0, 1000.0), 136.0);
    // It grows to the labels at once, and shrinks back only past the slack.
    QCOMPARE(visivo::yAxisGutterNext(136.0, 180.0, 1000.0), 180.0);
    QCOMPARE(visivo::yAxisGutterNext(180.0, 175.0, 1000.0), 180.0);
    QCOMPARE(visivo::yAxisGutterNext(180.0, 140.0, 1000.0), 140.0);
    QCOMPARE(visivo::yAxisGutterNext(180.0, 100.0, 1000.0), 136.0);
    // Labels wider than the cap do not ask for more than it allows.
    QCOMPARE(visivo::yAxisGutterNext(200.0, 400.0, 500.0), 200.0);
}

void TestWcsAxisTicks::theRightMarginHoldsHalfTheLastXLabel()
{
    // "39.70" at about 70 px: half of it and a pad is more than the plain view's 34 px,
    // which is what cut the last digit in a narrow panel (#776).
    const double needed = visivo::xAxisRightGutterNeeded(70.0);
    QCOMPARE(needed, 39.0);
    QVERIFY(needed > 34.0);
    // The margin is never under the plain view's 34 px, a short label leaves it there...
    QCOMPARE(visivo::yAxisGutterUsed(10.0, 600.0, 34.0), 34.0);
    QCOMPARE(visivo::yAxisGutterNext(34.0, visivo::xAxisRightGutterNeeded(40.0), 600.0, 34.0), 34.0);
    // ...a wider one takes it at once, and it is kept against a flicker between two widths.
    QCOMPARE(visivo::yAxisGutterNext(34.0, needed, 600.0, 34.0), 39.0);
    QCOMPARE(visivo::yAxisGutterNext(39.0, needed - 3.0, 600.0, 34.0), 39.0);
    // A sexagesimal label (about 110 px) asks for 59; in a pane 100 px wide the cap is 40 %,
    // but never under 34.
    QCOMPARE(visivo::xAxisRightGutterNeeded(110.0), 59.0);
    QCOMPARE(visivo::yAxisGutterNext(34.0, 59.0, 100.0, 34.0), 40.0);
    QCOMPARE(visivo::yAxisGutterNext(34.0, 59.0, 60.0, 34.0), 34.0);
    // No label measured, no room asked for beyond the pad.
    QCOMPARE(visivo::xAxisRightGutterNeeded(0.0), 4.0);
}

void TestWcsAxisTicks::oneMeasuringPassSettlesBothGutters()
{
    // The first frame of a panel layout: the right margin is still the plain view's 34 px and
    // the last label (70 px) needs 39. One pass reports it, so the caller refits the picture
    // in the same pass instead of leaving it to the next frame (#776).
    auto step = visivo::wcsGutterStep(136.0, 40.0, 18.0, 34.0, 70.0, 600.0, true);
    QVERIFY(step.changed);
    QCOMPARE(step.right, 39.0);
    QCOMPARE(step.left, 136.0);   // the y labels fit the default gutter
    // Measured again with the new margin, nothing moves: the pass ends there.
    step = visivo::wcsGutterStep(step.left, 40.0, 18.0, step.right, 70.0, 600.0, true);
    QVERIFY(!step.changed);
    // The two are measured apart: every y label blank, the x ones still ask for room.
    step = visivo::wcsGutterStep(136.0, 0.0, 18.0, 34.0, 70.0, 600.0, true);
    QCOMPARE(step.left, 136.0);
    QCOMPARE(step.right, 39.0);
    // ...and the other way round, wide y labels grow the left gutter at once.
    step = visivo::wcsGutterStep(136.0, 140.0, 18.0, 34.0, 0.0, 600.0, true);
    QVERIFY(step.left > 136.0);
    QCOMPARE(step.right, 34.0);
    // The plain view never measures the right margin.
    step = visivo::wcsGutterStep(136.0, 40.0, 18.0, 34.0, 200.0, 600.0, false);
    QVERIFY(!step.changed);
    QCOMPARE(step.right, 34.0);
}

void TestWcsAxisTicks::aLinearAxisPrintsZeroNotRoundingNoise()
{
    // x = 0 of a 0..3 AU axis came out of the pixel-to-world map as 1.63e-16.
    QCOMPARE(visivo::formatLinearTick(1.63e-16, 3.0), QStringLiteral("0"));
    QCOMPARE(visivo::formatLinearTick(-1.63e-16, 3.0), QStringLiteral("0"));
    QCOMPARE(visivo::formatLinearTick(1.5, 3.0), QStringLiteral("1.5"));
    // A genuinely small axis keeps its small values.
    QCOMPARE(visivo::formatLinearTick(2e-24, 4e-24), QStringLiteral("2e-24"));
    // Span unknown (the hover readout): printed as is.
    QCOMPARE(visivo::formatLinearTick(1.63e-16, -1.0), QStringLiteral("1.63e-16"));
}

void TestWcsAxisTicks::aLinearWcsIsNotNamedAfterASkyFrame()
{
    QCOMPARE(visivo::linearFrameLabel(QStringLiteral("X"), QStringLiteral("Z")),
             QStringLiteral("linear (X, Z)"));
    QCOMPARE(visivo::linearFrameLabel(QString(), QString()), QStringLiteral("pixel"));
}

void TestWcsAxisTicks::aLinearAxisReadsAsTheImagesOwnXOrY()
{
    QCOMPARE(visivo::axisTitleFromCtype(QStringLiteral("LINEAR"), 0), QStringLiteral("X"));
    QCOMPARE(visivo::axisTitleFromCtype(QStringLiteral(" linear "), 1), QStringLiteral("Y"));
    QCOMPARE(visivo::axisTitleFromCtype(QString(), 1), QStringLiteral("Y"));
    // A named axis keeps its name.
    QCOMPARE(visivo::axisTitleFromCtype(QStringLiteral("Z"), 0), QStringLiteral("Z"));
    QCOMPARE(visivo::axisTitleFromCtype(QStringLiteral("RA---TAN"), 0), QStringLiteral("RA---TAN"));
}

void TestWcsAxisTicks::anAxisFollowsTheImageOnScreenAndReadsItsEnds()
{
    // A 400-pixel-wide image centred in an 1100-pixel viewport at 1.4 px per
    // voxel: it spans screen 270..830, not the 136..1066 the axis used to cover.
    const double px = 1.4;
    const visivo::AxisFit fit = visivo::fitAxisToImage(1100.0, 200.0, px, 0.0, 400.0, 136.0, 34.0);
    QVERIFY(fit.valid);
    QVERIFY(std::abs(fit.screenLo - 270.0) < 1e-9);
    QVERIFY(std::abs(fit.screenHi - 830.0) < 1e-9);
    // The axis ends read the image's own ends.
    QVERIFY(std::abs(fit.worldLo - 0.0) < 1e-9);
    QVERIFY(std::abs(fit.worldHi - 400.0) < 1e-9);
    // Zoomed in until the image overflows the viewport: the viewport's room
    // wins, and the ends read what is under them.
    const visivo::AxisFit zoomed = visivo::fitAxisToImage(1100.0, 200.0, 10.0, 0.0, 400.0, 136.0, 34.0);
    QCOMPARE(zoomed.screenLo, 136.0);
    QCOMPARE(zoomed.screenHi, 1066.0);
    QVERIFY(std::abs(zoomed.worldLo - (200.0 + (136.0 - 550.0) / 10.0)) < 1e-9);
    // Too little of the image on screen to label: no axis fit, the caller keeps its default.
    QVERIFY(!visivo::fitAxisToImage(1100.0, 5000.0, 1.0, 0.0, 400.0, 136.0, 34.0).valid);
    QVERIFY(!visivo::fitAxisToImage(1100.0, 200.0, 0.0, 0.0, 400.0, 136.0, 34.0).valid);
    // A panned camera moves the axis with the image; a small pane may label a
    // shorter axis than the default 60 px.
    const visivo::AxisFit panned = visivo::fitAxisToImage(1100.0, 100.0, px, 0.0, 400.0, 136.0, 34.0);
    QVERIFY(std::abs(panned.screenLo - (550.0 - 100.0 * px)) < 1e-9);
    QVERIFY(std::abs(panned.worldLo - 0.0) < 1e-9);
    const visivo::AxisFit narrow = visivo::fitAxisToImage(200.0, 20.0, 1.0, 0.0, 40.0, 80.0, 70.0);
    QVERIFY(!narrow.valid);
    QVERIFY(visivo::fitAxisToImage(200.0, 20.0, 1.0, 0.0, 40.0, 80.0, 70.0, 16.0).valid);
}

namespace {
// What the label at a full-resolution pixel reads for a linear FITS axis.
double headerValue(double crval, double crpix, double cdelt, double fullResPixel)
{
    return crval + (fullResPixel + 1.0 - crpix) * cdelt;
}

// The world extent a VTK image with this grid covers (vtkImageData::GetBounds on
// one axis): origin to origin + (samples - 1) * spacing.
struct GridAxis
{
    int samples;
    double origin;
    double spacing;
    double lo() const { return origin; }
    double hi() const { return origin + (samples - 1) * spacing; }
};

// The label span an axis laid on this grid prints, over the full-resolution
// pixels it shows: the ratio to CDELT x those pixels is 1 when the labels are right.
double labelSpanRatio(const GridAxis &grid, double trueStride)
{
    const double cdelt = -1.027777777717e-06;   // SDP9 continuum
    const double viewportPx = 1100.0;
    const double pxPerUnit = 0.07;   // the whole image fits
    const double focal = 0.5 * (grid.lo() + grid.hi());
    const visivo::AxisFit fit = visivo::fitAxisToImage(viewportPx, focal, pxPerUnit, grid.lo(),
                                                       grid.hi(), 136.0, 34.0);
    const double span = std::fabs(headerValue(136.9, 5185.0, cdelt, fit.worldHi)
                                  - headerValue(136.9, 5185.0, cdelt, fit.worldLo));
    const double fullResPixelsShown = trueStride * (fit.screenHi - fit.screenLo) / pxPerUnit
            / grid.spacing;
    return span / (std::fabs(cdelt) * fullResPixelsShown);
}
}   // namespace

void TestWcsAxisTicks::aDecimatedImageLabelsItsAxisInFullResolutionPixels()
{
    // Level 0, then the three ways an image reaches the screen reduced by 2
    // (issue #539): a tile level, a block-mean preview (origin half a cell in)
    // and a cube slice read 1 in 2 from a region's corner.
    QVERIFY(std::abs(labelSpanRatio({ 10368, 0.0, 1.0 }, 1.0) - 1.0) < 1e-9);
    QVERIFY(std::abs(labelSpanRatio({ 5184, 0.0, 2.0 }, 2.0) - 1.0) < 1e-9);
    QVERIFY(std::abs(labelSpanRatio({ 5184, 0.5, 2.0 }, 2.0) - 1.0) < 1e-9);
    QVERIFY(std::abs(labelSpanRatio({ 2000, 3000.0, 2.0 }, 2.0) - 1.0) < 1e-9);
    // The wrong mapping: the displayed voxel read as the pixel (spacing 1 on a
    // grid that is really 2 apart) halves the span.
    QVERIFY(std::abs(labelSpanRatio({ 5184, 0.0, 1.0 }, 2.0) - 0.5) < 1e-9);
}

void TestWcsAxisTicks::tickLabelsAreThinnedToTheRoomTheyHave()
{
    // Five ticks, four intervals, labels 60 px wide with 10 px between them.
    // Room for all five: every label.
    QCOMPARE(visivo::tickLabelStride(400.0, 60.0, 10.0, 4), 1);
    // About 250 px wide: 62 px per interval, too little next to the right-
    // justified last label (1.5 × 60 + 10 = 100), so every other label.
    QCOMPARE(visivo::tickLabelStride(250.0, 60.0, 10.0, 4), 2);
    // About 175 px wide (issue #544): the ends only.
    QCOMPARE(visivo::tickLabelStride(175.0, 60.0, 10.0, 4), 4);
    // 300 px: 75 px per interval would fit centred labels, but the last pair
    // (centred, then right-justified) would overlap by 15 px: every other label.
    QCOMPARE(visivo::tickLabelStride(300.0, 60.0, 10.0, 4), 2);
    // Wider labels (more digits) need more room for the same axis.
    QCOMPARE(visivo::tickLabelStride(400.0, 95.0, 10.0, 4), 2);
    QCOMPARE(visivo::tickLabelStride(250.0, 95.0, 10.0, 4), 4);
    // The chosen stride always leaves the gap, unless only the ends are left.
    for (double axisPx = 120.0; axisPx < 900.0; axisPx += 7.0) {
        const int k = visivo::tickLabelStride(axisPx, 70.0, 10.0, 4);
        QVERIFY(k == 1 || k == 2 || k == 4);
        if (k < 4)
            QVERIFY(k * axisPx / 4.0 >= 1.5 * 70.0 + 10.0);
    }
    // Unusable input keeps the ends.
    QCOMPARE(visivo::tickLabelStride(0.0, 60.0, 10.0, 4), 4);
    QCOMPARE(visivo::tickLabelStride(400.0, 60.0, 10.0, 1), 1);
}

void TestWcsAxisTicks::theFrameComesFromTheCtypeAndTheSystemCards()
{
    using visivo::SkyFrame;
    const double none = std::numeric_limits<double>::quiet_NaN();
    const auto frame = [&](const char *c1, const char *c2, const char *radesys, double equinox) {
        return visivo::skyFrameFromHeader(QString::fromLatin1(c1), QString::fromLatin1(c2),
                                          QString::fromLatin1(radesys), equinox);
    };
    // RA/DEC: RADESYS names the system.
    QCOMPARE(frame("RA---TAN", "DEC--TAN", "FK5", 2000.0), SkyFrame::Fk5);
    QCOMPARE(frame("RA---SIN", "DEC--SIN", "ICRS", none), SkyFrame::Icrs);
    QCOMPARE(frame("RA---TAN", "DEC--TAN", "FK4", 1950.0), SkyFrame::Fk4);
    // FK4 without E-terms is its own frame: libwcs cannot convert it.
    QCOMPARE(frame("RA---TAN", "DEC--TAN", "fk4-no-e ", 1950.0), SkyFrame::Fk4NoE);
    QVERIFY(!visivo::skyFrameConvertible(SkyFrame::Fk4NoE));
    QVERIFY(visivo::skyFrameConvertible(SkyFrame::Fk4));
    QCOMPARE(visivo::equatorialAxisTitle(0, SkyFrame::Fk4NoE), QStringLiteral("RA (FK4-NO-E)"));
    QCOMPARE(visivo::initialDisplayFrame(SkyFrame::Fk4NoE), SkyFrame::Fk5);
    QCOMPARE(visivo::skyFrameEquinox(SkyFrame::Fk4NoE, std::numeric_limits<double>::quiet_NaN()),
             1950.0);
    // Without it the equinox decides, as the standard has it: before 1984 FK4,
    // from then FK5; with neither the frame is ICRS.
    QCOMPARE(frame("RA---TAN", "DEC--TAN", "", 1950.0), SkyFrame::Fk4);
    QCOMPARE(frame("RA---TAN", "DEC--TAN", "", 2000.0), SkyFrame::Fk5);
    QCOMPARE(frame("RA---TAN", "DEC--TAN", "", none), SkyFrame::Icrs);
    // A system the viewer does not know falls back the same way.
    QCOMPARE(frame("RA---TAN", "DEC--TAN", "GAPPT", 2000.0), SkyFrame::Fk5);
    // Galactic and ecliptic CTYPEs are those frames, whatever the cards say.
    QCOMPARE(frame("GLON-CAR", "GLAT-CAR", "", none), SkyFrame::Galactic);
    QCOMPARE(frame("GLON-CAR", "GLAT-CAR", "FK5", 2000.0), SkyFrame::Galactic);
    QCOMPARE(frame("ELON-TAN", "ELAT-TAN", "", none), SkyFrame::Ecliptic);
    // Not the sky: a linear WCS, a time-frequency plane, a mixed pair.
    QCOMPARE(frame("X", "Y", "", none), SkyFrame::None);
    QCOMPARE(frame("TIME", "FREQ", "", none), SkyFrame::None);
    QCOMPARE(frame("RA---TAN", "GLAT-CAR", "", none), SkyFrame::None);
    QCOMPARE(frame("", "", "", none), SkyFrame::None);

    // The equinox the coordinates are at.
    QCOMPARE(visivo::skyFrameEquinox(SkyFrame::Fk4, none), 1950.0);
    QCOMPARE(visivo::skyFrameEquinox(SkyFrame::Fk4, 1950.0), 1950.0);
    QCOMPARE(visivo::skyFrameEquinox(SkyFrame::Fk5, none), 2000.0);
    QCOMPARE(visivo::skyFrameEquinox(SkyFrame::Fk5, 1975.0), 1975.0);
    QCOMPARE(visivo::skyFrameEquinox(SkyFrame::Icrs, 1975.0), 2000.0);
    QCOMPARE(visivo::skyFrameEquinox(SkyFrame::Galactic, 1950.0), 2000.0);
}

void TestWcsAxisTicks::aWindowOpensInTheFilesOwnFrame()
{
    using visivo::SkyFrame;
    // The bug (#575): a J2000 image opened in Galactic.
    QCOMPARE(visivo::initialDisplayFrame(SkyFrame::Fk5), SkyFrame::Fk5);
    QCOMPARE(visivo::initialDisplayFrame(SkyFrame::Icrs), SkyFrame::Fk5);
    QCOMPARE(visivo::initialDisplayFrame(SkyFrame::Fk4), SkyFrame::Fk5);
    QCOMPARE(visivo::initialDisplayFrame(SkyFrame::Galactic), SkyFrame::Galactic);
    QCOMPARE(visivo::initialDisplayFrame(SkyFrame::Ecliptic), SkyFrame::Ecliptic);
    QCOMPARE(visivo::initialDisplayFrame(SkyFrame::None), SkyFrame::None);

    // Equatorial axes are titled with the system they are read in.
    QCOMPARE(visivo::equatorialAxisTitle(0, SkyFrame::Fk5), QStringLiteral("RA (J2000)"));
    QCOMPARE(visivo::equatorialAxisTitle(1, SkyFrame::Fk5), QStringLiteral("Dec (J2000)"));
    QCOMPARE(visivo::equatorialAxisTitle(0, SkyFrame::Icrs), QStringLiteral("RA (ICRS)"));
    QCOMPARE(visivo::equatorialAxisTitle(1, SkyFrame::Icrs), QStringLiteral("Dec (ICRS)"));
    // An FK4 file shown as FK5 is converted: its axes are J2000.
    QCOMPARE(visivo::equatorialAxisTitle(0, SkyFrame::Fk4), QStringLiteral("RA (J2000)"));
    // A Galactic file shown as FK5 likewise.
    QCOMPARE(visivo::equatorialAxisTitle(1, SkyFrame::Galactic), QStringLiteral("Dec (J2000)"));
}

void TestWcsAxisTicks::theAxesRunPastTheImageWithTheWorldUnderThem()
{
    // An Orion-like TAN image: 1000 pixels at 2 arcsec, crpix at the centre,
    // read the way the viewer reads it (a linear plane about CRPIX).
    const double crval = 83.82;
    const double crpix = 500.0;
    const double cdelt = -2.0 / 3600.0;
    // The view is 1100 px wide and the image, 1000 voxels at 0.4 px each, covers
    // 400 of them: the image is the middle of the view.
    const double viewportPx = 1100.0;
    const double pxPerUnit = 0.4;
    const double focal = 499.5;
    const visivo::AxisFit stops =
            visivo::fitAxisToImage(viewportPx, focal, pxPerUnit, 0.0, 999.0, 136.0, 34.0);
    QVERIFY(stops.valid);
    QVERIFY(stops.worldLo >= 0.0 - 1e-9);   // as before: the image's border ends the axis
    QVERIFY(stops.worldHi <= 999.0 + 1e-9);
    const visivo::AxisFit spans = visivo::fitAxisToImage(viewportPx, focal, pxPerUnit, 0.0, 999.0,
                                                         136.0, 34.0, 60.0, /*spanViewport=*/true);
    QVERIFY(spans.valid);
    // The axis is the whole room the labels leave...
    QCOMPARE(spans.screenLo, 136.0);
    QCOMPARE(spans.screenHi, 1066.0);
    // ...and each end reads the voxel under it, beyond the image's own ends.
    QVERIFY(std::abs(spans.worldLo - (focal + (136.0 - 550.0) / pxPerUnit)) < 1e-9);
    QVERIFY(std::abs(spans.worldHi - (focal + (1066.0 - 550.0) / pxPerUnit)) < 1e-9);
    QVERIFY(spans.worldLo < 0.0);
    QVERIFY(spans.worldHi > 999.0);
    // The header turns those into a longitude past the image's, and increasing
    // voxel x lowers RA (CDELT1 < 0).
    const double raLo = headerValue(crval, crpix, cdelt, spans.worldLo);
    const double raHi = headerValue(crval, crpix, cdelt, spans.worldHi);
    QVERIFY(raLo > headerValue(crval, crpix, cdelt, 0.0));
    QVERIFY(raHi < headerValue(crval, crpix, cdelt, 999.0));
    // A pan that leaves the image off screen keeps the axis; the old rule had
    // nothing to label.
    QVERIFY(!visivo::fitAxisToImage(viewportPx, 5000.0, pxPerUnit, 0.0, 999.0, 136.0, 34.0).valid);
    QVERIFY(visivo::fitAxisToImage(viewportPx, 5000.0, pxPerUnit, 0.0, 999.0, 136.0, 34.0, 60.0,
                                   true).valid);
    // The camera's zoom is still unusable at zero.
    QVERIFY(!visivo::fitAxisToImage(viewportPx, focal, 0.0, 0.0, 999.0, 136.0, 34.0, 60.0,
                                    true).valid);

    // Where the plane leaves the sky, the tick is not printed.
    QVERIFY(visivo::skyCoordinateDefined(83.8, -5.4));
    QVERIFY(visivo::skyCoordinateDefined(0.0, 90.0));
    QVERIFY(!visivo::skyCoordinateDefined(83.8, 90.5));
    QVERIFY(!visivo::skyCoordinateDefined(83.8, -123.0));
    QVERIFY(!visivo::skyCoordinateDefined(std::numeric_limits<double>::quiet_NaN(), 10.0));
    QVERIFY(!visivo::skyCoordinateDefined(10.0, std::numeric_limits<double>::infinity()));
}

void TestWcsAxisTicks::theFrameRowNamesTheFrameTheAxesAreDrawnIn()
{
    using visivo::displayedFrameLabel;
    using visivo::SkyFrame;
    // An FK5, an ICRS and a Galactic file each open in the frame their axes use (#751).
    const SkyFrame slotOf[] = { visivo::initialDisplayFrame(SkyFrame::Fk5),
                                visivo::initialDisplayFrame(SkyFrame::Icrs),
                                visivo::initialDisplayFrame(SkyFrame::Galactic) };
    QCOMPARE(displayedFrameLabel(SkyFrame::Fk5, slotOf[0]), QStringLiteral("FK5"));
    QCOMPARE(displayedFrameLabel(SkyFrame::Icrs, slotOf[1]), QStringLiteral("ICRS"));
    QCOMPARE(displayedFrameLabel(SkyFrame::Galactic, slotOf[2]), QStringLiteral("Galactic"));
    // FK4-NO-E is shown as written, in the equatorial slot, and says so; FK4 is converted.
    QCOMPARE(displayedFrameLabel(SkyFrame::Fk4NoE, SkyFrame::Fk5), QStringLiteral("FK4-NO-E"));
    QCOMPARE(displayedFrameLabel(SkyFrame::Fk4, SkyFrame::Fk5), QStringLiteral("FK5"));
    // A choice from the menu names the frame chosen, whatever the file's own.
    QCOMPARE(displayedFrameLabel(SkyFrame::Fk5, SkyFrame::Galactic), QStringLiteral("Galactic"));
    QCOMPARE(displayedFrameLabel(SkyFrame::Galactic, SkyFrame::Fk5), QStringLiteral("FK5"));
    QCOMPARE(displayedFrameLabel(SkyFrame::Icrs, SkyFrame::Ecliptic), QStringLiteral("Ecliptic"));
}

void TestWcsAxisTicks::aLatitudeFirstCubeIsNotCalledNonCelestial()
{
    // A cube listing GLAT before GLON is on the sky; only a box of X, Y, Z is not.
    QVERIFY(visivo::skyAxesLatitudeFirst(u"GLAT-CAR"_s, u"GLON-CAR"_s));
    QVERIFY(visivo::skyAxesLatitudeFirst(u" elat---tan"_s, u"ELON-TAN"_s));
    QVERIFY(visivo::skyAxesLatitudeFirst(u"DEC--TAN"_s, u"RA---TAN"_s));
    QVERIFY(!visivo::skyAxesLatitudeFirst(u"GLON-CAR"_s, u"GLAT-CAR"_s));
    QVERIFY(!visivo::skyAxesLatitudeFirst(u"X"_s, u"Y"_s));
    QVERIFY(!visivo::skyAxesLatitudeFirst(QString(), QString()));
    QCOMPARE(visivo::wcsMenuTitleWithoutSkyChoice(u"GLAT-CAR"_s, u"GLON-CAR"_s),
             u"WCS (latitude axis first)"_s);
    QCOMPARE(visivo::wcsMenuTitleWithoutSkyChoice(u"X"_s, u"Y"_s), u"WCS (no celestial axes)"_s);
    QVERIFY(visivo::wcsMenuToolTipWithoutSkyChoice(u"GLAT-CAR"_s, u"GLON-CAR"_s)
                    .contains(u"GLAT-CAR"_s));
    // The frame reader still refuses it: nothing converts a swapped pair.
    QCOMPARE(visivo::skyFrameFromHeader(u"GLAT-CAR"_s, u"GLON-CAR"_s, QString(), 2000.0),
             visivo::SkyFrame::None);
}

void TestWcsAxisTicks::outlinesAreClippedToTheFrameOfTheAxes()
{
    // Issue #916: the planes keep what is inside the frame the axes are drawn along.
    const auto planes = visivo::frameClipPlanes(10.0, 90.0, 20.0, 60.0);
    const auto kept = [&planes](double x, double y) {
        for (const auto &p : planes)
            if (p.normalX * (x - p.originX) + p.normalY * (y - p.originY) < 0.0)
                return false;
        return true;
    };
    QVERIFY(kept(50.0, 40.0));
    QVERIFY(kept(10.0, 20.0));    // the frame's own corner is in
    QVERIFY(kept(90.0, 60.0));
    QVERIFY(!kept(9.0, 40.0));    // each side of the frame, one by one
    QVERIFY(!kept(91.0, 40.0));
    QVERIFY(!kept(50.0, 19.0));
    QVERIFY(!kept(50.0, 61.0));
    QVERIFY(!kept(-500.0, 900.0));
    // The two ends of an axis may come either way round (a flipped image).
    const auto flipped = visivo::frameClipPlanes(90.0, 10.0, 60.0, 20.0);
    for (std::size_t i = 0; i < planes.size(); ++i) {
        QCOMPARE(flipped[i].originX, planes[i].originX);
        QCOMPARE(flipped[i].originY, planes[i].originY);
        QCOMPARE(flipped[i].normalX, planes[i].normalX);
        QCOMPARE(flipped[i].normalY, planes[i].normalY);
    }
}

void TestWcsAxisTicks::sexagesimalDecimalsGrowWithTheZoom()
{
    // A wide field and a readout keep the usual decimals.
    QCOMPARE(visivo::sexagesimalTickDecimals(1.0, 3600.0, 0), 0);
    QCOMPARE(visivo::sexagesimalTickDecimals(1.0, 240.0, 1), 1);
    QCOMPARE(visivo::sexagesimalTickDecimals(-1.0, 3600.0, 0), 0);
    QCOMPARE(visivo::sexagesimalTickDecimals(0.0, 240.0, 1), 1);
    // Ticks 0.1 arcsec apart: the last decimal is half that or less.
    QCOMPARE(visivo::sexagesimalTickDecimals(0.4 / 3600.0, 3600.0, 0), 2);
    // Never past what libwcs can print.
    QCOMPARE(visivo::sexagesimalTickDecimals(1e-15, 3600.0, 0), 6);
}

void TestWcsAxisTicks::aLinearAxisZoomedFarFromTheOriginKeepsLabelsDistinct()
{
    const double span = 4e-6;
    QSet<QString> labels;
    for (int i = 0; i < 5; ++i)
        labels.insert(visivo::formatLinearTick(1500.0 + i * span / 4.0, span));
    QCOMPARE(labels.size(), 5);
    // Far from the origin it takes every digit a double has.
    QSet<QString> far;
    for (int i = 0; i < 5; ++i)
        far.insert(visivo::formatLinearTick(1e9 + i * 1e-6, 4e-6));
    QCOMPARE(far.size(), 5);
    // Microarcsecond ticks on the sky, in degrees.
    QSet<QString> microarcsec;
    for (int i = 0; i < 5; ++i)
        microarcsec.insert(visivo::formatDegreeTick(230.7512 + i * 1e-9, 4e-9));
    QCOMPARE(microarcsec.size(), 5);
    // An exact value still reads short.
    QCOMPARE(visivo::formatLinearTick(1500.0, span), QStringLiteral("1500"));
}

void TestWcsAxisTicks::onlyALongitudeSpanWraps()
{
    QVERIFY(std::abs(visivo::axisTickSpan(359.999, 0.001, true) - 0.002) < 1e-9);
    QCOMPARE(visivo::axisTickSpan(0.0, 300.0, false), 300.0);
}

void TestWcsAxisTicks::theEndsOfAShortXAxisDoNotBothFit()
{
    QVERIFY(visivo::xTickEndsFit(100.0, 60.0, 10.0));
    QVERIFY(!visivo::xTickEndsFit(99.0, 60.0, 10.0));
}

void TestWcsAxisTicks::yLabelsThinOutInAShortView()
{
    // Issue #916: five y labels of 20 px with a 4 px gap need 24 px between neighbours.
    QCOMPARE(visivo::yTickLabelStride(400.0, 20.0, 4.0, 4), 1);    // 100 px apart
    QCOMPARE(visivo::yTickLabelStride(96.0, 20.0, 4.0, 4), 1);     // exactly 24 px apart
    QCOMPARE(visivo::yTickLabelStride(60.0, 20.0, 4.0, 4), 2);     // 15 px apart: every second
    QCOMPARE(visivo::yTickLabelStride(30.0, 20.0, 4.0, 4), 4);     // only the two ends
    // Not even the ends clear one another: none is drawn.
    QCOMPARE(visivo::yTickLabelStride(18.0, 20.0, 4.0, 4), 0);
    QCOMPARE(visivo::yTickLabelStride(0.0, 20.0, 4.0, 4), 0);
}

void TestWcsAxisTicks::theLastXLabelStopsShortOfTheColourBar()
{
    // The axis ends where the picture does, 10 px before the bar; "10:08:13" is about 55 px wide
    // (#1092: centred on the last tick it ran 17 px into the bar).
    constexpr int intervals = 4;
    const double axisLeft = 100.0, axisRight = 500.0, barLeft = axisRight + 10.0, width = 55.0;
    for (int i = 0; i <= intervals; ++i) {
        const double tick = axisLeft + i * (axisRight - axisLeft) / intervals;
        const double right = visivo::xTickLabelEndsAtTick(i, intervals) ? tick : tick + width / 2;
        QVERIFY(right < barLeft);
    }
    QVERIFY(visivo::xTickLabelEndsAtTick(intervals, intervals));
    QVERIFY(!visivo::xTickLabelEndsAtTick(intervals - 1, intervals));
}
