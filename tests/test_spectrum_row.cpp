// test_spectrum_row.cpp
// Unit tests for the spectrum row of the cube window (#843): SpectrumRowModel.h.

#include "TestSpectrumRow.h"

#include "SpectrumRowModel.h"

#include <QSet>
#include <QTest>

#include <limits>

using namespace Qt::StringLiterals;
namespace sr = visivo::spectrumrow;

namespace {
sr::Curve curve(const QString &id, const QString &x = u"Velocity"_s,
                const QString &y = u"jy/beam"_s, bool live = false)
{
    return sr::Curve{ id, x, y, live };
}
}

void TestSpectrumRow::height_startsAtAQuarterOfTheGrid()
{
    QCOMPARE(sr::rowHeightFor(1000, sr::kDefaultFraction), 250);
    QCOMPARE(sr::rowHeightFor(800, sr::kDefaultFraction), 200);
}

void TestSpectrumRow::height_neverBelowTheFloorNorAboveTheCeiling()
{
    // A quarter of 400 px is 100, under the floor.
    QCOMPARE(sr::rowHeightFor(400, 0.25), sr::kMinRowHeight);
    // 0.9 is clamped to the ceiling share.
    QCOMPARE(sr::rowHeightFor(1000, 0.9), int(std::lround(1000 * sr::kMaxFraction)));
}

void TestSpectrumRow::height_aTallerFloorIsKept()
{
    // What the open tab needs (here 320) replaces the common floor.
    QCOMPARE(sr::rowHeightFor(1000, 0.1, 320), 320);
    // And still yields to the ceiling in a short window.
    QCOMPARE(sr::rowHeightFor(400, 0.1, 320), 240);
}

void TestSpectrumRow::height_aVeryShortGridKeepsItsPanes()
{
    // 200 px grid: the floor (200) would leave the panes 50 px, the ceiling wins.
    QCOMPARE(sr::rowHeightFor(200, 0.25), 120);
}

void TestSpectrumRow::height_noGridNoHeight()
{
    QCOMPARE(sr::rowHeightFor(0, 0.25), 0);
    QCOMPARE(sr::rowHeightFor(-5, 0.25), 0);
}

void TestSpectrumRow::height_dragRemembersTheShare()
{
    // The user drags the divider to 300 of 1000 px: that share comes back at any grid height.
    const double f = sr::fractionAfterDrag(300, 1000, sr::kDefaultFraction);
    QCOMPARE(f, 0.3);
    QCOMPARE(sr::rowHeightFor(2000, f), 600);
    // Nothing to measure: the previous share stays.
    QCOMPARE(sr::fractionAfterDrag(0, 1000, 0.4), 0.4);
    QCOMPARE(sr::fractionAfterDrag(300, 0, 0.4), 0.4);
    // A drag past the limit is remembered at the limit.
    QCOMPARE(sr::fractionAfterDrag(990, 1000, 0.25), sr::kMaxFraction);
}

void TestSpectrumRow::height_aBadShareFallsBackToTheDefault()
{
    QCOMPARE(sr::sanitisedFraction(0.0), sr::kDefaultFraction);
    QCOMPARE(sr::sanitisedFraction(-1.0), sr::kDefaultFraction);
    QCOMPARE(sr::sanitisedFraction(std::nan("")), sr::kDefaultFraction);
    QCOMPARE(sr::sanitisedFraction(3.0), sr::kMaxFraction);
}

void TestSpectrumRow::height_theCeilingHeldDuringADragIsTheCeilingHeightOfTheGrid()
{
    // The window clamps a drag with rowHeightFor(grid, kMaxFraction); remembering that height
    // gives back exactly the ceiling share, so the clamp and the memory agree.
    const int most = sr::rowHeightFor(1000, sr::kMaxFraction);
    QCOMPARE(most, 600);
    QCOMPARE(sr::fractionAfterDrag(most, 1000, 0.25), sr::kMaxFraction);
    QCOMPARE(sr::rowHeightFor(1000, sr::fractionAfterDrag(most + 200, 1000, 0.25)), most);
}

void TestSpectrumRow::unit_readsTheLastParentheses()
{
    QCOMPARE(sr::unitOfAxisTitle(u"Intensity (Jy/beam)"_s), u"jy/beam"_s);
    QCOMPARE(sr::unitOfAxisTitle(u"Flux (mJy) (Jy/Beam)"_s), u"jy/beam"_s);
    QCOMPARE(sr::unitOfAxisTitle(u"Mean value"_s), QString());
    QCOMPARE(sr::unitOfAxisTitle(u"Mean value ()"_s), QString());
    QCOMPARE(sr::unitOfAxisTitle(QString()), QString());
}

void TestSpectrumRow::unit_keepsTheCaseOfSiPrefixes()
{
    // MJy/sr and mJy/sr are 10^9 apart: they must not share a plot's value axis.
    QVERIFY(sr::unitOfAxisTitle(u"Surface brightness (MJy/sr)"_s)
            != sr::unitOfAxisTitle(u"Surface brightness (mJy/sr)"_s));
    QCOMPARE(sr::unitOfAxisTitle(u"x (MJy/sr)"_s), u"MJy/sr"_s);
    QCOMPARE(sr::unitOfAxisTitle(u"x (mJy/Beam)"_s), u"mjy/beam"_s);
    QCOMPARE(sr::unitOfAxisTitle(u"x (MJY/SR)"_s), u"MJy/sr"_s);
    QCOMPARE(sr::unitOfAxisTitle(u"x (Jy/Beam)"_s), sr::unitOfAxisTitle(u"x (Jy/beam)"_s));
}

void TestSpectrumRow::groups_layeredPutsSameUnitCurvesInOnePlot()
{
    const QList<sr::Curve> c{ curve(u"a"_s), curve(u"b"_s), curve(u"c"_s) };
    const auto g = sr::plotGroups(c, sr::Mode::Layered);
    QCOMPARE(g.size(), 1);
    QCOMPARE(g[0], (QList<int>{ 0, 1, 2 }));
}

void TestSpectrumRow::groups_layeredNeverMixesUnits()
{
    // Two in Jy/beam, one in K: the third gets a plot of its own even in Layered.
    const QList<sr::Curve> c{ curve(u"a"_s), curve(u"b"_s, u"Velocity"_s, u"k"_s), curve(u"c"_s) };
    const auto g = sr::plotGroups(c, sr::Mode::Layered);
    QCOMPARE(g.size(), 2);
    QCOMPARE(g[0], (QList<int>{ 0, 2 }));
    QCOMPARE(g[1], (QList<int>{ 1 }));
}

void TestSpectrumRow::groups_layeredNeverMixesSpectralAxes()
{
    const QList<sr::Curve> c{ curve(u"a"_s), curve(u"b"_s, u"Channel"_s) };
    QCOMPARE(sr::plotGroups(c, sr::Mode::Layered).size(), 2);
}

void TestSpectrumRow::groups_splitGivesEveryCurveItsOwnPlot()
{
    const QList<sr::Curve> c{ curve(u"a"_s), curve(u"b"_s), curve(u"c"_s) };
    const auto g = sr::plotGroups(c, sr::Mode::Split);
    QCOMPARE(g.size(), 3);
    QCOMPARE(g[1], (QList<int>{ 1 }));
}

void TestSpectrumRow::groups_noCurvesNoPlots()
{
    QVERIFY(sr::plotGroups({}, sr::Mode::Layered).isEmpty());
    QVERIFY(sr::plotGroups({}, sr::Mode::Split).isEmpty());
}

void TestSpectrumRow::groups_splitByUnitsOnlyInLayered()
{
    const QList<sr::Curve> same{ curve(u"a"_s), curve(u"b"_s) };
    const QList<sr::Curve> mixed{ curve(u"a"_s), curve(u"b"_s, u"Velocity"_s, u"k"_s) };
    QVERIFY(!sr::splitByUnits(same, sr::Mode::Layered));
    QVERIFY(sr::splitByUnits(mixed, sr::Mode::Layered));
    // In Split the user asked for it: not the units' doing.
    QVERIFY(!sr::splitByUnits(mixed, sr::Mode::Split));
}

void TestSpectrumRow::primary_theLivePreviewElseTheFirst()
{
    const QList<sr::Curve> c{ curve(u"a"_s), curve(u"live"_s, u"Velocity"_s, u"jy/beam"_s, true),
                              curve(u"c"_s) };
    const auto g = sr::plotGroups(c, sr::Mode::Layered);
    QCOMPARE(sr::primaryOfGroup(c, g[0]), 1);
    const QList<sr::Curve> kept{ curve(u"a"_s), curve(u"b"_s) };
    QCOMPARE(sr::primaryOfGroup(kept, sr::plotGroups(kept, sr::Mode::Layered)[0]), 0);
    QCOMPARE(sr::primaryOfGroup(kept, {}), -1);
}

void TestSpectrumRow::groupOf_findsThePlotOfACurve()
{
    const QList<sr::Curve> c{ curve(u"a"_s), curve(u"b"_s, u"Velocity"_s, u"k"_s), curve(u"c"_s) };
    const auto g = sr::plotGroups(c, sr::Mode::Layered);
    QCOMPARE(sr::groupOf(c, g, u"c"_s), 0);
    QCOMPARE(sr::groupOf(c, g, u"b"_s), 1);
    QCOMPARE(sr::groupOf(c, g, u"zzz"_s), -1);
}

void TestSpectrumRow::regroup_onlyWhenTheCubeAxisChanged()
{
    const QString velocity = sr::axisKey(u"Velocity"_s, u"km/s"_s);
    // The axis UI refreshes on every slice: the same axis never regroups.
    QVERIFY(!sr::regroupNeeded(velocity, sr::axisKey(u"Velocity"_s, u"km/s"_s)));
    QVERIFY(sr::regroupNeeded(velocity, sr::axisKey(u"Frequency"_s, u"GHz"_s)));
    QVERIFY(sr::regroupNeeded(velocity, sr::axisKey(u"Velocity"_s, u"m/s"_s)));
    // Nothing grouped yet: the first look at the axis does.
    QVERIFY(sr::regroupNeeded(QString(), velocity));
}

void TestSpectrumRow::colours_areDistinctAndCycle()
{
    QSet<QString> seen;
    for (int i = 0; i < 8; ++i)
        seen.insert(sr::curveColour(i));
    QCOMPARE(seen.size(), 8);
    QCOMPARE(sr::curveColour(8), sr::curveColour(0));
    QCOMPARE(sr::curveColour(-1), sr::curveColour(7));
}

void TestSpectrumRow::state_roundTrips()
{
    sr::State s;
    s.open = true;
    s.fraction = 0.33;
    s.mode = sr::Mode::Split;
    const QString token = sr::encodeState(s);
    QVERIFY(!token.isEmpty());
    QVERIFY(sr::decodeState(token) == s);
    sr::State closed;
    closed.open = false;
    closed.fraction = 0.4;
    closed.mode = sr::Mode::Layered;
    QVERIFY(sr::decodeState(sr::encodeState(closed)) == closed);
}

void TestSpectrumRow::state_aLayoutSavedBeforeTheRowReadsClosed()
{
    const sr::State s = sr::decodeState(QString());
    QVERIFY(!s.open);
    QCOMPARE(s.fraction, sr::kDefaultFraction);
    QCOMPARE(int(s.mode), int(sr::Mode::Layered));
}

void TestSpectrumRow::state_aGarbledTokenReadsAsTheDefault()
{
    for (const QString &bad : { u"open"_s, u"open|x|split"_s, u"a|b"_s, u"open|0.3|split|extra"_s }) {
        const sr::State s = sr::decodeState(bad);
        QVERIFY2(!s.open && s.fraction == sr::kDefaultFraction, qPrintable(bad));
    }
    // A fraction out of range is brought back inside.
    QCOMPARE(sr::decodeState(u"open|9|split"_s).fraction, sr::kMaxFraction);
}

void TestSpectrumRow::state_theDefaultIsNotWritten()
{
    QVERIFY(sr::encodeState(sr::State{}).isEmpty());
    sr::State open;
    open.open = true;
    QVERIFY(!sr::encodeState(open).isEmpty());
}

void TestSpectrumRow::mode_tokens()
{
    QCOMPARE(int(sr::modeFromToken(u"split"_s)), int(sr::Mode::Split));
    QCOMPARE(int(sr::modeFromToken(u"SPLIT"_s)), int(sr::Mode::Split));
    QCOMPARE(int(sr::modeFromToken(u"layered"_s)), int(sr::Mode::Layered));
    QCOMPARE(int(sr::modeFromToken(u"nonsense"_s)), int(sr::Mode::Layered));
    QCOMPARE(sr::modeLabel(sr::Mode::Split), u"Split"_s);
    QCOMPARE(sr::modeLabel(sr::Mode::Layered), u"Layered"_s);
}

void TestSpectrumRow::curveKeys_anEmptyTitleIsTheCubesOwnAxis()
{
    QCOMPARE(sr::curveX(QString(), u"Frequency (Hz)"_s), u"Frequency (Hz)"_s);
    QCOMPARE(sr::curveX(u"Frequency (Hz)"_s, u"Frequency (Hz)"_s), u"Frequency (Hz)"_s);
    // A record keeps the axis it was measured on.
    QCOMPARE(sr::curveX(u"Velocity (km/s)"_s, u"Frequency (Hz)"_s), u"Velocity (km/s)"_s);
}

void TestSpectrumRow::curveKeys_theRecordedUnitWinsOverTheTitle()
{
    QCOMPARE(sr::curveY(u"k"_s, u"Intensity (Jy/beam)"_s, u"jy/beam"_s), u"k"_s);
    QCOMPARE(sr::curveY(QString(), u"Intensity (Jy/Beam)"_s, u"k"_s), u"jy/beam"_s);
    QCOMPARE(sr::curveY(QString(), u"Mean value"_s, u"jy/beam"_s), u"jy/beam"_s);
}

void TestSpectrumRow::layout_sameCurvesOnAnotherAxisAreNotTheSamePlot()
{
    // The live spectrum, drawn again after the axis went from velocity to frequency: same product,
    // same primary, another x. The channel cursor is tied to the x, so the plot is stale.
    const QList<sr::Curve> before{ curve(u"live"_s, u"Velocity (km/s)"_s, u"jy"_s, true) };
    const QList<sr::Curve> after{ curve(u"live"_s, u"Frequency (Hz)"_s, u"jy"_s, true) };
    const auto onScreen = sr::plotSignatures(before, sr::plotGroups(before, sr::Mode::Layered));
    const auto wanted = sr::plotSignatures(after, sr::plotGroups(after, sr::Mode::Layered));
    QVERIFY(!sr::layoutMatches(onScreen, wanted));
    QVERIFY(sr::layoutMatches(onScreen, onScreen));
}

void TestSpectrumRow::layout_theLiveCurveBecomingPrimaryChangesTheLayout()
{
    QList<sr::Curve> c{ curve(u"a"_s), curve(u"b"_s) };
    const auto before = sr::plotSignatures(c, sr::plotGroups(c, sr::Mode::Layered));
    c[1].live = true;
    const auto after = sr::plotSignatures(c, sr::plotGroups(c, sr::Mode::Layered));
    QVERIFY(!sr::layoutMatches(before, after));
}

void TestSpectrumRow::layout_theOrderOfTheOverlaysDoesNotMatter()
{
    const sr::PlotSig a{ { u"p"_s, u"x"_s, u"y"_s }, u"p"_s, u"Velocity"_s };
    const sr::PlotSig b{ { u"p"_s, u"y"_s, u"x"_s }, u"p"_s, u"Velocity"_s };
    QVERIFY(sr::layoutMatches({ a }, { b }));
    QVERIFY(!sr::layoutMatches({ a }, { a, b }));
}

void TestSpectrumRow::layout_aFrequencySwitchKeepsTheCursorOnTheLiveCurve()
{
    // After the switch the live curve is re-derived on the cube's axis, a pinned record is not:
    // the cursor (drawn where the plot's x is the cube's) is on the live plot only.
    const QString cube = u"Frequency (Hz)"_s;
    const QList<sr::Curve> c{ curve(u"live"_s, sr::curveX(u"Frequency (Hz)"_s, cube), u"jy"_s, true),
                              curve(u"pinned"_s, sr::curveX(u"Velocity (km/s)"_s, cube), u"jy"_s) };
    const auto groups = sr::plotGroups(c, sr::Mode::Layered);
    QCOMPARE(groups.size(), 2);   // not drawn on one x axis
    QCOMPARE(c[groups[0][0]].x, cube);
    QVERIFY(c[groups[1][0]].x != cube);
}

void TestSpectrumRow::xAxis_onlyTheBottomOfARunShowsIt()
{
    const QStringList x{ u"v"_s, u"v"_s, u"v"_s };
    QCOMPARE(sr::showXAxis(x), (QList<bool>{ false, false, true }));
    QCOMPARE(sr::showXAxis({ u"v"_s }), (QList<bool>{ true }));
    QVERIFY(sr::showXAxis({}).isEmpty());
}

void TestSpectrumRow::xAxis_aPlotOnAnotherAxisShowsItsOwn()
{
    const QStringList x{ u"f"_s, u"f"_s, u"v"_s, u"f"_s };
    QCOMPARE(sr::showXAxis(x), (QList<bool>{ false, true, true, true }));
}

void TestSpectrumRow::plotHeight_leavesRoomForTheAxisOfTheBottomPlot()
{
    QVERIFY(sr::kMinPlotHeight >= 70 && sr::kMinPlotHeight <= 90);
    QVERIFY(sr::kXAxisAllowance > 0);
}

void TestSpectrumRow::yTitle_stackedPlotsShowTheUnitOnly()
{
    QCOMPARE(sr::shortYLabel(u"Intensity (Jy/beam)"_s), u"Jy/beam"_s);
    QCOMPARE(sr::shortYLabel(u"Mean value"_s), u"Mean value"_s);
    QCOMPARE(sr::shortYLabel(u"Flux ()"_s), u"Flux ()"_s);
}

void TestSpectrumRow::channels_aCutStartsAtItsOriginAndStepsBySpacing()
{
    const QVector<double> at = sr::channelPositions(4, 10.0, 2.0);
    QCOMPARE(at, (QVector<double>{ 10.0, 12.0, 14.0, 16.0 }));
}

void TestSpectrumRow::channels_theWholeCubeIsTheIndex()
{
    QCOMPARE(sr::channelPositions(3, 0.0, 1.0), (QVector<double>{ 0.0, 1.0, 2.0 }));
    QVERIFY(sr::channelPositions(0, 0.0, 1.0).isEmpty());
    QVERIFY(sr::channelPositions(-2, 0.0, 1.0).isEmpty());
}

void TestSpectrumRow::pick_theNearestKeyIsTheChannel()
{
    const QVector<double> key{ 1.0, 2.0, 3.0, 4.0 };
    QCOMPARE(sr::nearestIndex(key, 2.4), 1);
    QCOMPARE(sr::nearestIndex(key, 2.6), 2);
    QCOMPARE(sr::nearestIndex(key, -10.0), 0);
    QCOMPARE(sr::nearestIndex(key, 99.0), 3);
}

void TestSpectrumRow::pick_aDescendingAxisPicksToo()
{
    // A frequency axis runs down as the channel goes up: a spectrum kept on it.
    const QVector<double> key{ 1.42e9, 1.41e9, 1.40e9 };
    QCOMPARE(sr::nearestIndex(key, 1.4101e9), 1);
    QCOMPARE(sr::nearestIndex(key, 1.3e9), 2);
}

void TestSpectrumRow::pick_nothingToPickFrom()
{
    QCOMPARE(sr::nearestIndex({}, 1.0), -1);
    QCOMPARE(sr::nearestIndex({ 1.0, 2.0 }, std::numeric_limits<double>::quiet_NaN()), -1);
}
