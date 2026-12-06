#include "TestRaytraceViewRules.h"

#include "gui/RaytraceLoadingState.h"
#include "gui/ScalarColourRange.h"

#include <QtTest/QtTest>

#include <cmath>
#include <limits>

using visivo::RaytraceLoadingState;
using Show = visivo::RaytraceLoadingState::Show;

void TestRaytraceViewRules::nanTakesTheNanColour()
{
    const auto linear = visivo::scalarColourRange(-1.0, 1.0, false);
    const auto log = visivo::scalarColourRange(1.0, 100.0, true);
    const double nan = std::numeric_limits<double>::quiet_NaN();
    QVERIFY(!visivo::colourPosition(nan, linear).has_value());
    QVERIFY(!visivo::colourPosition(nan, log).has_value());
    // 0 is data, not NaN: mid-table in a range about 0 (what NaN used to show).
    QCOMPARE(*visivo::colourPosition(0.0, linear), 0.5);
    // Infinities clamp to the table's ends, as the stills' lookup table does.
    QCOMPARE(*visivo::colourPosition(std::numeric_limits<double>::infinity(), linear), 1.0);
    QCOMPARE(*visivo::colourPosition(-std::numeric_limits<double>::infinity(), linear), 0.0);
}

void TestRaytraceViewRules::theShaderSeesTheWiresNan()
{
    // A row's colour value as the backend packs it (numpy float32 NaN, little
    // endian), read back as the vertex attribute is: the bit test finds it.
    const auto fromBytes = [](std::uint32_t bits) {
        const unsigned char le[4] = { static_cast<unsigned char>(bits),
                                      static_cast<unsigned char>(bits >> 8),
                                      static_cast<unsigned char>(bits >> 16),
                                      static_cast<unsigned char>(bits >> 24) };
        const QByteArray row(reinterpret_cast<const char *>(le), 4);
        return *reinterpret_cast<const float *>(row.constData());
    };
    QVERIFY(visivo::nanBits(fromBytes(0x7fc00000u)));   // numpy's NaN
    QVERIFY(visivo::nanBits(fromBytes(0xffc00000u)));   // negative NaN
    QVERIFY(visivo::nanBits(fromBytes(0x7f800001u)));   // signalling NaN
    QVERIFY(visivo::nanBits(std::numeric_limits<float>::quiet_NaN()));
    QVERIFY(!visivo::nanBits(std::numeric_limits<float>::infinity()));
    QVERIFY(!visivo::nanBits(-std::numeric_limits<float>::infinity()));
    QVERIFY(!visivo::nanBits(-4.599f));
    QVERIFY(!visivo::nanBits(0.0f));
    QVERIFY(!visivo::nanBits(1e-40f));   // subnormal
}

void TestRaytraceViewRules::cgsDensitiesKeepTheirRange()
{
    // A gas density in g/cm³: the former shader floored at 1e-30, so the
    // whole range took the lowest colour.
    const auto log = visivo::scalarColourRange(1e-34, 1e-26, true);
    QVERIFY(log.log);
    QCOMPARE(log.lo, -34.0);
    QCOMPARE(log.span, 8.0);
    QVERIFY(std::abs(*visivo::colourPosition(1e-30, log) - 0.5) < 1e-12);
    QVERIFY(std::abs(*visivo::colourPosition(1e-33, log) - 0.125) < 1e-12);
    // Linear: a span of 1e-35 is a range, not a flat one.
    const auto linear = visivo::scalarColourRange(1e-35, 2e-35, false);
    QVERIFY(linear.span > 0.0);
    QVERIFY(std::abs(*visivo::colourPosition(1.5e-35, linear) - 0.5) < 1e-9);
    // And so is it in the float the shader works in.
    QVERIFY(float(linear.span) > 0.0f);
}

void TestRaytraceViewRules::aLogScaleNeedsAPositiveLowEnd()
{
    // A log range reaching zero is drawn linear, as the stills draw it.
    const auto r = visivo::scalarColourRange(0.0, 10.0, true);
    QVERIFY(!r.log);
    QCOMPARE(*visivo::colourPosition(5.0, r), 0.5);
    // On a log scale, a value at or below zero takes the lowest colour.
    const auto log = visivo::scalarColourRange(1.0, 10.0, true);
    QCOMPARE(*visivo::colourPosition(0.0, log), 0.0);
    QCOMPARE(*visivo::colourPosition(-3.0, log), 0.0);
}

void TestRaytraceViewRules::aFlatRangeTakesTheLowestColour()
{
    const auto flat = visivo::scalarColourRange(2.0, 2.0, false);
    QCOMPARE(flat.span, 0.0);
    QCOMPARE(*visivo::colourPosition(2.0, flat), 0.0);
    QCOMPARE(*visivo::colourPosition(7.0, flat), 0.0);
    const auto bad = visivo::scalarColourRange(std::nan(""), 1.0, false);
    QCOMPARE(bad.span, 0.0);
}

void TestRaytraceViewRules::theFirstLoadCoversTheView()
{
    RaytraceLoadingState s;
    QCOMPARE(s.show(), Show::Nothing);
    s.begin();
    QCOMPARE(s.show(), Show::Cover);
    QVERIFY(s.busy());
    s.frameShown();
    QCOMPARE(s.show(), Show::Nothing);
    QVERIFY(s.hasFrame());
}

void TestRaytraceViewRules::aRefetchOverAFrameIsABadge()
{
    RaytraceLoadingState s;
    s.begin();
    s.frameShown();
    // A radius or filter change: the frame stays, a badge says it is coming.
    s.begin();
    QCOMPARE(s.show(), Show::Badge);
    // Superseded by settings the frame already shows: nothing to wait for.
    s.finish();
    QCOMPARE(s.show(), Show::Nothing);
    s.begin();
    s.frameShown();
    QCOMPARE(s.show(), Show::Nothing);
}

void TestRaytraceViewRules::aStaleFrameDoesNotEndAFetch()
{
    RaytraceLoadingState s;
    s.begin();
    s.frameShown();
    // Fetch B begins; the frame of A's data (or a still) is painted after.
    s.begin();
    s.frameShown(true);
    QCOMPARE(s.show(), Show::Badge);
    QVERIFY(s.busy());
    // Before any frame at all: a still shown during the first fetch.
    RaytraceLoadingState first;
    first.begin();
    first.frameShown(true);
    QVERIFY(first.busy() && first.hasFrame());
    QCOMPARE(first.show(), Show::Badge);
    // B's own frame ends it.
    s.frameShown(false);
    QCOMPARE(s.show(), Show::Nothing);
}

void TestRaytraceViewRules::errorsNeverLeaveASpinner()
{
    RaytraceLoadingState s;
    s.begin();
    s.fail();
    QCOMPARE(s.show(), Show::Cover);   // nothing drawn: said over the view
    QVERIFY(!s.busy() && s.error());
    s.begin();
    QVERIFY(s.busy() && !s.error());
    s.frameShown();
    s.begin();
    s.fail();
    QCOMPARE(s.show(), Show::Badge);   // the frame stays, the badge says why
    QVERIFY(!s.busy());
    // The next frame clears it.
    s.begin();
    s.frameShown();
    QCOMPARE(s.show(), Show::Nothing);
}

void TestRaytraceViewRules::aGpuFailureCoversUntilTheBackendsFrame()
{
    RaytraceLoadingState s;
    s.begin();
    s.frameShown();
    // The GPU view could not start: the backend's frame page is empty.
    s.frameLost();
    s.begin();
    QCOMPARE(s.show(), Show::Cover);
    s.fail();   // its request failed: no spinner left behind
    QCOMPARE(s.show(), Show::Cover);
    QVERIFY(!s.busy());
    s.begin();
    s.frameShown();
    QCOMPARE(s.show(), Show::Nothing);
}

void TestRaytraceViewRules::aResizedViewDrawsItsPictureAgain()
{
    using visivo::pictureNeedsRedraw;
    // The strip beside the picture changing form takes or gives width (#734).
    QVERIFY(pictureNeedsRedraw(700, 500, 580, 500));
    QVERIFY(pictureNeedsRedraw(580, 500, 700, 500));
    // Only the height, as a window is resized.
    QVERIFY(pictureNeedsRedraw(700, 500, 700, 420));
    // The same size is nothing to draw again.
    QVERIFY(!pictureNeedsRedraw(700, 500, 700, 500));
    // The first size, and a view with no area yet (hidden, collapsed), are not changes.
    QVERIFY(!pictureNeedsRedraw(-1, -1, 700, 500));
    QVERIFY(!pictureNeedsRedraw(0, 0, 700, 500));
    QVERIFY(!pictureNeedsRedraw(700, 500, 0, 0));
}

void TestRaytraceViewRules::aStillInTheViewsShapeFillsItsBox()
{
    using namespace visivo;
    // A narrow pane: 1920 wide, as tall as its aspect says, and even.
    int w = 0, h = 0;
    viewShapeSize(600, 800, 1920, &w, &h);
    QCOMPARE(w, 1920);
    QCOMPARE(h, 2560);
    QCOMPARE(stillFillOfView(w, h, 600, 800), 1.0);
    QVERIFY(!stillLetterboxed(w, h, 600, 800));
    // A view with no area yet reads as 16:9; an absurdly tall one stays within the backend's limit.
    viewShapeSize(0, 0, 1920, &w, &h);
    QCOMPARE(h, 1080);
    viewShapeSize(100, 100000, 1920, &w, &h);
    QCOMPARE(h, 8192);
}

void TestRaytraceViewRules::aStillInAnotherShapeIsLetterboxedAndSaysSo()
{
    using namespace visivo;
    // The 1080p default in a 2-pane box 600 x 800: the picture fills about a third of it, which
    // is what made a pane's picture look smaller after Render Still (#738).
    QVERIFY(qAbs(stillFillOfView(1920, 1080, 600, 800) - (600.0 / 800) / (1920.0 / 1080)) < 1e-9);
    QVERIFY(stillLetterboxed(1920, 1080, 600, 800));
    // A box wider than the still is letterboxed the other way.
    QVERIFY(stillLetterboxed(1080, 1920, 1000, 500));
    // Rounding to even pixels is not a letterbox; unknown sizes say nothing.
    QVERIFY(!stillLetterboxed(1920, 1080, 801, 450));
    QCOMPARE(stillFillOfView(0, 1080, 600, 800), 0.0);
    QVERIFY(!stillLetterboxed(1920, 1080, 0, 0));
}
