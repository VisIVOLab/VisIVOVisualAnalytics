// test_spectrum_row.cpp
// Unit tests for the spectrum row of the cube window (#843): SpectrumRowModel.h.

#include "TestSpectrumRow.h"

#include "ProfileSaveWording.h"
#include "SpectrumRowModel.h"
#include "SpectrumStatsText.h"

#include <QSet>
#include <QTest>
#include <QTextBoundaryFinder>

#include <array>
#include <cmath>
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

void TestSpectrumRow::groups_tabsGivesEveryCurveItsOwnPlot()
{
    const QList<sr::Curve> c{ curve(u"a"_s), curve(u"b"_s), curve(u"c"_s) };
    const auto g = sr::plotGroups(c, sr::Mode::Tabs);
    QCOMPARE(g.size(), 3);
    QCOMPARE(g[1], (QList<int>{ 1 }));
}

void TestSpectrumRow::groups_noCurvesNoPlots()
{
    QVERIFY(sr::plotGroups({}, sr::Mode::Layered).isEmpty());
    QVERIFY(sr::plotGroups({}, sr::Mode::Tabs).isEmpty());
}

void TestSpectrumRow::groups_tabbedByUnitsOnlyInLayered()
{
    const QList<sr::Curve> same{ curve(u"a"_s), curve(u"b"_s) };
    const QList<sr::Curve> mixed{ curve(u"a"_s), curve(u"b"_s, u"Velocity"_s, u"k"_s) };
    QVERIFY(!sr::tabbedByUnits(same, sr::Mode::Layered));
    QVERIFY(sr::tabbedByUnits(mixed, sr::Mode::Layered));
    // In Tabs the user asked for it: not the units' doing.
    QVERIFY(!sr::tabbedByUnits(mixed, sr::Mode::Tabs));
}

void TestSpectrumRow::groups_twoSpectraOfOneUnitShareOnePlotNotTwoTabs()
{
    // Layered: same unit, same axis, so one plot, whatever the number of spectra.
    const QList<sr::Curve> c{ curve(u"a"_s), curve(u"b"_s) };
    QCOMPARE(sr::plotGroups(c, sr::Mode::Layered).size(), 1);
    // Tabs: one tab each.
    QCOMPARE(sr::plotGroups(c, sr::Mode::Tabs).size(), 2);
}

void TestSpectrumRow::groups_mixedUnitsNeverStackInLayered()
{
    // Three in Jy/beam, two in K: two plots (each a tab), never five and never one.
    const QList<sr::Curve> c{ curve(u"a"_s), curve(u"k1"_s, u"Velocity"_s, u"k"_s), curve(u"b"_s),
                              curve(u"k2"_s, u"Velocity"_s, u"k"_s), curve(u"c"_s) };
    const auto g = sr::plotGroups(c, sr::Mode::Layered);
    QCOMPARE(g.size(), 2);
    QCOMPARE(g[0], (QList<int>{ 0, 2, 4 }));
    QCOMPARE(g[1], (QList<int>{ 1, 3 }));
}

namespace {
sr::Curve named(const QString &id, const QString &label, const QString &unit,
                const QString &x = u"Velocity"_s)
{
    sr::Curve c;
    c.id = id;
    c.label = label;
    c.unit = unit;
    c.x = x;
    c.y = unit.toLower();
    return c;
}
}   // namespace

void TestSpectrumRow::tabTitle_tabsNameEachSpectrum()
{
    const QList<sr::Curve> c{ named(u"a"_s, u"Spectrum 1"_s, u"Jy/beam"_s),
                              named(u"b"_s, u"Stacked (mean, N=3)"_s, u"Jy/beam"_s) };
    const auto g = sr::plotGroups(c, sr::Mode::Tabs);
    QCOMPARE(sr::groupTitle(c, g, 0, sr::Mode::Tabs), u"Spectrum 1"_s);
    QCOMPARE(sr::groupTitle(c, g, 1, sr::Mode::Tabs), u"Stacked (mean, N=3)"_s);
    // A spectrum with no name is its id.
    const QList<sr::Curve> bare{ named(u"x"_s, QString(), u"K"_s) };
    QCOMPARE(sr::groupTitle(bare, sr::plotGroups(bare, sr::Mode::Tabs), 0, sr::Mode::Tabs), u"x"_s);
}

void TestSpectrumRow::tabTitle_layeredNamesTheUnitWhenTheUnitsSplitThePlots()
{
    const QList<sr::Curve> c{ named(u"a"_s, u"Spectrum 1"_s, u"Jy/beam"_s),
                              named(u"k"_s, u"Region"_s, u"K"_s),
                              named(u"b"_s, u"Spectrum 2"_s, u"Jy/beam"_s) };
    const auto g = sr::plotGroups(c, sr::Mode::Layered);
    QCOMPARE(g.size(), 2);
    QCOMPARE(sr::groupTitle(c, g, 0, sr::Mode::Layered), u"Jy/beam (2)"_s);
    QCOMPARE(sr::groupTitle(c, g, 1, sr::Mode::Layered), u"K"_s);
}

void TestSpectrumRow::tabTitle_aLonePlotIsNamedByItsSpectraNotAUnit()
{
    const QList<sr::Curve> one{ named(u"a"_s, u"Spectrum 1"_s, u"Jy/beam"_s) };
    QCOMPARE(sr::groupTitle(one, sr::plotGroups(one, sr::Mode::Layered), 0, sr::Mode::Layered),
             u"Spectrum 1"_s);
    const QList<sr::Curve> two{ named(u"a"_s, u"Spectrum 1"_s, u"Jy/beam"_s),
                                named(u"b"_s, u"Spectrum 2"_s, u"Jy/beam"_s) };
    QCOMPARE(sr::groupTitle(two, sr::plotGroups(two, sr::Mode::Layered), 0, sr::Mode::Layered),
             u"2 spectra"_s);
    QVERIFY(sr::groupTitle(two, {}, 0, sr::Mode::Layered).isEmpty());
}

void TestSpectrumRow::tabTitle_aUnitOnTwoAxesNamesTheAxisToo()
{
    const QList<sr::Curve> c{ named(u"a"_s, u"Spectrum 1"_s, u"Jy/beam"_s, u"Velocity (km/s)"_s),
                              named(u"b"_s, u"Stacked"_s, u"Jy/beam"_s, u"Channel"_s) };
    const auto g = sr::plotGroups(c, sr::Mode::Layered);
    QCOMPARE(g.size(), 2);
    QCOMPARE(sr::groupTitle(c, g, 0, sr::Mode::Layered), u"Jy/beam \u00B7 Velocity (km/s)"_s);
    QCOMPARE(sr::groupTitle(c, g, 1, sr::Mode::Layered), u"Jy/beam \u00B7 Channel"_s);
}

void TestSpectrumRow::tabTitle_theLivePreviewNamesItsTab()
{
    // The tab of a plot is named by its main curve, which is the live preview when it has one.
    QList<sr::Curve> c{ named(u"a"_s, u"Spectrum 1"_s, u"K"_s), named(u"live"_s, u"Live"_s, u"K"_s) };
    c[1].live = true;
    QCOMPARE(sr::groupTitle(c, sr::plotGroups(c, sr::Mode::Tabs), 1, sr::Mode::Tabs), u"Live"_s);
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
    s.mode = sr::Mode::Tabs;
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
    QCOMPARE(int(sr::modeFromToken(u"tabs"_s)), int(sr::Mode::Tabs));
    QCOMPARE(int(sr::modeFromToken(u"TABS"_s)), int(sr::Mode::Tabs));
    // What a layout saved before Tabs wrote: one plot per spectrum, which is Tabs.
    QCOMPARE(int(sr::modeFromToken(u"split"_s)), int(sr::Mode::Tabs));
    QCOMPARE(int(sr::modeFromToken(u"layered"_s)), int(sr::Mode::Layered));
    QCOMPARE(int(sr::modeFromToken(u"nonsense"_s)), int(sr::Mode::Layered));
    QCOMPARE(sr::modeLabel(sr::Mode::Tabs), u"Tabs"_s);
    QCOMPARE(sr::modeToken(sr::Mode::Tabs), u"tabs"_s);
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

void TestSpectrumRow::plotHeight_aLonePlotKeepsItsCurve()
{
    QCOMPARE(sr::curveHeightIn(sr::kLonePlotHeight, false, true), sr::kMinCurveHeight);
    QVERIFY(sr::kMinCurveHeight >= 110);
    QCOMPARE(sr::curveHeightIn(10, false, true), 0);
}

void TestSpectrumRow::rowFloor_countsEverythingAroundTheFirstPlot()
{
    // bar 34, hint 16, header 38: a lone plot opens the row ~300 px tall.
    const int f = sr::rowFloorFor(34, 16, 38, sr::kLonePlotHeight);
    QCOMPARE(f, 34 + 16 + 38 + sr::kLonePlotHeight);
    // The common floor still holds for nothing.
    QCOMPARE(sr::rowFloorFor(34, 0, 0, 0), sr::kMinRowHeight);
    // The ceiling still wins in a short window: the panes keep their share.
    QCOMPARE(sr::rowHeightFor(400, sr::kDefaultFraction, f), 240);
    // A grid tall enough opens at the floor itself.
    QCOMPARE(sr::rowHeightFor(570, sr::kDefaultFraction, f), f);
}

void TestSpectrumRow::yTicks_followTheHeightOfTheAxis()
{
    QCOMPARE(sr::yTickCountFor(110, 5), 3);
    QCOMPARE(sr::yTickCountFor(55, 5), 2);
    QCOMPARE(sr::yTickCountFor(400, 5), 5);
    QCOMPARE(sr::yTickCountFor(0, 5), 2);
    QVERIFY(sr::shortTickLabels(110));
    QVERIFY(!sr::shortTickLabels(260));
}

void TestSpectrumRow::legend_besideAShortPlotWithHysteresis()
{
    QVERIFY(sr::legendBesidePlot(210, false));
    QVERIFY(!sr::legendBesidePlot(320, false));
    // Once beside it stays so until the plot is clearly taller.
    QVERIFY(sr::legendBesidePlot(320, true));
    QVERIFY(!sr::legendBesidePlot(360, true));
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

void TestSpectrumRow::probeText_liveHeldAndKept()
{
    QCOMPARE(sr::probeStateText(sr::ProbeState::Live, 102, 47),
             u"pixel (102, 47)  \u00B7  \U0001F7E2 live"_s);
    QCOMPARE(sr::probeStateText(sr::ProbeState::Kept, 102, 47, u"Spectrum 3"_s),
             u"pixel (102, 47)  \u00B7  \U0001F4BE saved as Spectrum 3"_s);
    QCOMPARE(sr::probeStateText(sr::ProbeState::Held, 102, 47),
             u"\U0001F512 held at pixel (102, 47)  \u00B7  click the slice to resume tracking"_s);
}

void TestSpectrumRow::probeText_heldNeverSaysPinned()
{
    // "Keep (+)" keeps a curve; a frozen probe is held. One word for each.
    const QString held = sr::probeStateText(sr::ProbeState::Held, 1, 2);
    QVERIFY(!held.contains(u"pinned"_s, Qt::CaseInsensitive));
    QVERIFY(!held.contains(u"click again"_s, Qt::CaseInsensitive));
}

void TestSpectrumRow::keepHint_onlyForOneLiveCurve()
{
    QCOMPARE(sr::keepHint(1, sr::LiveKind::Probe),
             u"Keep this spectrum (+), then click another pixel to compare. "
             u"Region spectra are added too."_s);
    // The region case says what to do for a region, not for a pixel.
    const QString region = sr::keepHint(1, sr::LiveKind::Region);
    QVERIFY(region.contains(u"region"_s));
    QVERIFY(!region.contains(u"click another pixel"_s));
    QVERIFY(sr::keepHint(1, sr::LiveKind::None).isEmpty());   // a kept spectrum alone
    QVERIFY(sr::keepHint(2, sr::LiveKind::Probe).isEmpty());  // already comparing
    QVERIFY(sr::keepHint(0, sr::LiveKind::Probe).isEmpty());
}

void TestSpectrumRow::keepChoice_probeOnly()
{
    using K = sr::LiveKind;
    QCOMPARE(sr::keepChoice(K::Probe, true, true, false, false).kind, K::Probe);
    // A probe in the row with nothing probed to save: off.
    QVERIFY(!sr::keepChoice(K::Probe, true, false, false, false).enabled());
}

void TestSpectrumRow::keepChoice_regionOnlyKeepsTheRegionNotAnOldProbe()
{
    using K = sr::LiveKind;
    // An old probe curve exists (probeHasCurve) but the row holds only the region's live one.
    const sr::KeepChoice c = sr::keepChoice(K::Region, false, true, true, true);
    QCOMPARE(c.kind, K::Region);
    // …and with the region not analysable yet, nothing is offered rather than the old probe.
    QVERIFY(!sr::keepChoice(K::Region, false, true, true, false).enabled());
}

void TestSpectrumRow::keepChoice_keptOnlyOffersNothing()
{
    using K = sr::LiveKind;
    // Only kept curves in the row: keeping again would copy one, so Keep is off even though a
    // probed curve is still in memory.
    QVERIFY(!sr::keepChoice(K::None, false, true, false, true).enabled());
}

void TestSpectrumRow::keepChoice_aKeptCurveIsNotOfferedTwice()
{
    // The model of the window: Keep (+) adds a product holding the probed pixel and curve, and a
    // curve is kept while such a product exists, whichever pixels were probed in between.
    using K = sr::LiveKind;
    struct Kept { int px, py; QVector<double> values; };
    QList<Kept> products;
    const QVector<double> a{ 1.0, 2.0, 3.0 }, b{ 4.0, 5.0, 6.0 };
    const auto isKept = [&](int px, int py, const QVector<double> &v) {
        for (const Kept &k : std::as_const(products))
            if (sr::isKeptCopy(px, py, v, k.px, k.py, k.values))
                return true;
        return false;
    };
    const auto keepClick = [&](int px, int py, const QVector<double> &v) {
        if (sr::keepChoice(K::Probe, true, /*probeHasCurve=*/!isKept(px, py, v), false, false).kind
            == K::Probe)
            products.append({ px, py, v });
    };
    keepClick(3, 4, a);
    keepClick(3, 4, a);   // the same curve again, by any path
    QCOMPARE(products.size(), 1);
    QVERIFY(!sr::keepChoice(K::Probe, true, !isKept(3, 4, a), false, false).enabled());

    // Pixel B is a new curve: Keep (+) is on, and keeping it makes a second product.
    QVERIFY(sr::keepChoice(K::Probe, true, !isKept(7, 8, b), false, false).enabled());
    keepClick(7, 8, b);
    QCOMPARE(products.size(), 2);

    // Back to pixel A: still kept, so no third copy.
    QVERIFY(!sr::keepChoice(K::Probe, true, !isKept(3, 4, a), false, false).enabled());
    keepClick(3, 4, a);
    QCOMPARE(products.size(), 2);

    // The same numbers at another pixel, or other numbers at the same pixel, are not it.
    QVERIFY(!isKept(5, 4, a));
    QVERIFY(!isKept(3, 4, b));
    // A product that was removed stops counting.
    products.removeFirst();
    QVERIFY(!isKept(3, 4, a));
    QVERIFY(!sr::isKeptCopy(-1, -1, a, -1, -1, a));   // a region's spectrum has no pixel
}

void TestSpectrumRow::sameCurve_blanksAndRoundingStillMatch()
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    QVERIFY(sr::sameCurve({ 1.0, nan, 3.0 }, { 1.0, nan, 3.0 }));
    QVERIFY(sr::sameCurve({ 1.0, 2.0 }, { 1.0 * (1 + 1e-12), 2.0 }));
    QVERIFY(!sr::sameCurve({ 1.0, 2.0 }, { 1.0, 2.1 }));
    QVERIFY(!sr::sameCurve({ 1.0, nan }, { 1.0, 2.0 }));
    QVERIFY(!sr::sameCurve({ 1.0 }, { 1.0, 2.0 }));
}

void TestSpectrumRow::keepChoice_aKeptRegionSpectrumIsNotOfferedTwice()
{
    using K = sr::LiveKind;
    // regionKeepable is false once the region's spectrum has its product.
    QVERIFY(sr::keepChoice(K::Region, false, false, true, true).enabled());
    QVERIFY(!sr::keepChoice(K::Region, false, false, true, false).enabled());
}

void TestSpectrumRow::keepChoice_bothFollowTheSelectedPlot()
{
    using K = sr::LiveKind;
    QCOMPARE(sr::keepChoice(K::Region, true, true, true, true).kind, K::Region);
    QCOMPARE(sr::keepChoice(K::Probe, true, true, true, true).kind, K::Probe);
    // A kept plot selected: the probe is the default.
    QCOMPARE(sr::keepChoice(K::None, true, true, true, true).kind, K::Probe);
    // The selected plot's kind is not available: the other one is.
    QCOMPARE(sr::keepChoice(K::Probe, true, false, true, true).kind, K::Region);
}

void TestSpectrumRow::saveWording_aSpectrumIsSavedAsASpectrum()
{
    // The cube's plots keep their save buttons (no more Save CSV / Save PNG in Analysis).
    const visivo::ProfileSaveWording w = visivo::profileSaveWording(false, 5, 6);
    QCOMPARE(w.csvButton, u"Save spectrum as CSV…"_s);
    QCOMPARE(w.pngButton, u"Save spectrum as PNG…"_s);
    QCOMPARE(w.csvName, u"spectrum_x5_y6.csv"_s);
}

namespace {
namespace ss = visivo::spectrumstats;
QVector<double> channels(int n)
{
    QVector<double> k;
    for (int i = 0; i < n; ++i)
        k << 10.0 + 2.0 * i;   // 2 km/s wide
    return k;
}
// The line as it reads: without what keeps each statistic on one line.
QString plain(QString t)
{
    return t.replace(QChar(0x00A0), u' ').remove(QChar(0x2060));
}
}

void TestSpectrumRow::stats_carryTheUnitOfTheValueAxis()
{
    const QVector<double> v{ 1.0, 2.0, 3.0, 4.0, 5.0 };
    const QString t = plain(ss::text(ss::compute(channels(5), v), u"Jy/beam"_s, u"km/s"_s));
    QVERIFY(t.contains(u"Min=1 Jy/beam"_s));
    QVERIFY(t.contains(u"Max=5 Jy/beam"_s));
    QVERIFY(t.contains(u"Mean=3 Jy/beam"_s));
    QVERIFY(t.contains(u"Median=3 Jy/beam"_s));
    QVERIFY(t.contains(u"RMS=3.31662 Jy/beam"_s));
    QVERIFY(t.contains(u"\u03c3(MAD)=1.4826 Jy/beam"_s));
    QVERIFY(t.startsWith(u"N=5   "_s));
}

void TestSpectrumRow::stats_noUnitWhenTheAxisNamesNone()
{
    const QVector<double> v{ 1.0, 2.0, 3.0 };
    const QString t = plain(ss::text(ss::compute(channels(3), v), QString(), QString()));
    QVERIFY(t.contains(u"Min=1   "_s));
    QVERIFY(t.contains(u"\u222b=12"_s));
    QVERIFY(!t.contains(u"Jy"_s));
}

void TestSpectrumRow::stats_theIntegralIsInValueTimesAxisUnit()
{
    const QVector<double> v{ 1.0, 2.0, 3.0 };
    // sum 6 x channel width 2
    QCOMPARE(ss::compute(channels(3), v).integral, 12.0);
    QCOMPARE(ss::integralUnit(u"Jy/beam"_s, u"km/s"_s), u"Jy/beam\u00B7km/s"_s);
    QVERIFY(plain(ss::text(ss::compute(channels(3), v), u"Jy/beam"_s, u"km/s"_s))
                    .endsWith(u"\u222b=12 Jy/beam\u00B7km/s"_s));
    // Half a unit is no unit: the integral stays bare when the spectral axis names none.
    QVERIFY(plain(ss::text(ss::compute(channels(3), v), u"Jy/beam"_s, QString()))
                    .endsWith(u"\u222b=12"_s));
    QVERIFY(ss::integralUnit(QString(), u"km/s"_s).isEmpty());
}

void TestSpectrumRow::stats_followShowAs()
{
    // The unit is read from the value-axis title, which Show as rewrites.
    const QVector<double> v{ 1.0, 3.0 };
    const auto unitIn = [&](const QString &title) {
        return plain(ss::text(ss::compute(channels(2), v), sr::writtenUnitOfAxisTitle(title),
                              u"km/s"_s));
    };
    QVERIFY(unitIn(u"Intensity (Jy/beam)"_s).contains(u"Max=3 Jy/beam"_s));
    QVERIFY(unitIn(u"Intensity (K)"_s).contains(u"Max=3 K"_s));
    QVERIFY(unitIn(u"Mean value (mJy/beam)"_s).contains(u"Max=3 mJy/beam"_s));
    QVERIFY(!unitIn(u"Mean value"_s).contains(u"Jy"_s));
}

void TestSpectrumRow::stats_numbersOfAKnownSpectrum()
{
    // NaN and inf are skipped; the median of an even count is the mean of the middle two.
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const QVector<double> v{ 1.0, nan, 2.0, 3.0, std::numeric_limits<double>::infinity(), 10.0 };
    const ss::Stats s = ss::compute(channels(6), v);
    QCOMPARE(s.n, 4);
    QCOMPARE(s.min, 1.0);
    QCOMPARE(s.max, 10.0);
    QCOMPARE(s.mean, 4.0);
    QCOMPARE(s.median, 2.5);
    // |x - 2.5| = 1.5 0.5 0.5 7.5 -> median 1.0
    QCOMPARE(s.sigmaMad, 1.4826);
    // key spacing is 2 and the sum of the finite values 16
    QCOMPARE(s.integral, 32.0);
}

void TestSpectrumRow::stats_aLineBreaksOnlyBetweenStatistics()
{
    const QVector<double> v{ -3e-5, 2e-5, 1e-5 };
    const QString t = ss::text(ss::compute(channels(3), v), u"Jy/beam"_s, u"km/s"_s);
    // Qt's own line-break rules (UAX #14): every place a line may break is after an ordinary
    // space, and those are only between statistics.
    QTextBoundaryFinder breaks(QTextBoundaryFinder::Line, t);
    int found = 0;
    for (qsizetype at = breaks.toNextBoundary(); at > 0 && at < t.size();
         at = breaks.toNextBoundary()) {
        QVERIFY2(t.at(at - 1) == u' ', qPrintable(t.left(at) + u'|' + t.mid(at)));
        ++found;
    }
    QCOMPARE(found, 7);   // N, Min, Max, Mean, RMS, Median, sigma, integral
    QCOMPARE(plain(t).split(u"   "_s).at(1), u"Min=-3e-05 Jy/beam"_s);
}

void TestSpectrumRow::stats_allNaNIsSaidSo()
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    QCOMPARE(ss::text(ss::compute(channels(2), { nan, nan }), u"K"_s, u"km/s"_s),
             u"N=0 (all NaN)"_s);
}

void TestSpectrumRow::retitle_replacesOnlyTheUnit()
{
    QCOMPARE(sr::retitleUnit(u"Mean value (mK)"_s, u"K"_s), u"Mean value (K)"_s);
    QCOMPARE(sr::retitleUnit(u"Intensity (mJy/beam)"_s, u"Jy/beam"_s), u"Intensity (Jy/beam)"_s);
    QCOMPARE(sr::retitleUnit(u"Mean value"_s, u"K"_s), u"Mean value"_s);   // names none
}

void TestSpectrumRow::rescale_aKeptCurveInTheOldUnitFollowsShowAs()
{
    // Show as mK -> K: values x 0.001, the title and the stats unit follow.
    QVector<double> v{ 27624.2, 30000.0 };
    QString title = u"Intensity (mK)"_s, unit;
    QVERIFY(sr::rescaleRecorded(v, title, unit, 0.001, u"mK"_s, u"K"_s));
    QCOMPARE(title, u"Intensity (K)"_s);
    QVERIFY(qAbs(v[0] - 27.6242) < 1e-9);
    const auto stats = visivo::spectrumstats::compute({ 1.0, 2.0 }, v);
    QVERIFY(plain(visivo::spectrumstats::text(stats, sr::writtenUnitOfAxisTitle(title), u"km/s"_s))
                    .contains(u"Min=27.6242 K"_s));
}

void TestSpectrumRow::rescale_aRegionCurveWithARecordedUnitFollows()
{
    // A region's "Mean value" names no unit: its recorded one decides, and is rewritten.
    QVector<double> v{ 2000.0 };
    QString title = u"Mean value (mK)"_s, unit = u"mk"_s;
    QVERIFY(sr::rescaleRecorded(v, title, unit, 0.001, u"mK"_s, u"K"_s));
    QCOMPARE(title, u"Mean value (K)"_s);
    QCOMPARE(unit, sr::foldUnitCase(u"K"_s));
    QCOMPARE(v[0], 2.0);
    // With no unit in the title and none recorded it is the cube's own: it follows too.
    QVector<double> w{ 5.0 };
    QString bare = u"Mean value"_s, none;
    QVERIFY(sr::rescaleRecorded(w, bare, none, 1000.0, u"K"_s, u"mK"_s));
    QCOMPARE(w[0], 5000.0);
    QCOMPARE(bare, u"Mean value"_s);
}

void TestSpectrumRow::rescale_aCurveInAnotherUnitIsLeftAlone()
{
    QVector<double> v{ 4.0 };
    QString title = u"Intensity (Jy/beam)"_s, unit;
    QVERIFY(!sr::rescaleRecorded(v, title, unit, 0.001, u"mK"_s, u"K"_s));
    QCOMPARE(v[0], 4.0);
    QCOMPARE(title, u"Intensity (Jy/beam)"_s);
    QVERIFY(!sr::rescaleRecorded(v, title, unit, 0.001, QString(), u"K"_s));   // cube names no unit
    QVERIFY(!sr::rescaleRecorded(v, title, unit, 0.0, u"Jy/beam"_s, u"K"_s));  // not a factor
}

void TestSpectrumRow::rescale_theLiveProbeIsNotDoneTwice()
{
    // The probe's title is rewritten before the rescale runs: it now names the new unit, so it is
    // not "recorded in the old one" and is not scaled again.
    QVector<double> v{ 1.0 };
    QString title = u"Intensity (K)"_s, unit;
    QVERIFY(!sr::rescaleRecorded(v, title, unit, 0.001, u"mK"_s, u"K"_s));
    QCOMPARE(v[0], 1.0);
}

void TestSpectrumRow::focus_followsTheSpectrumWhenATabBeforeItCloses()
{
    // Three tabs a, b, c with the focus on c (index 2); a closes: c is now index 1, and it keeps
    // the focus (the old index would have put it on nothing, or on a neighbour).
    const QList<sr::PlotSig> after{ { { u"b"_s }, u"b"_s, u"x"_s }, { { u"c"_s }, u"c"_s, u"x"_s } };
    QCOMPARE(sr::focusPlotOf(after, u"c"_s, 2), 1);
    // Layered: the focused spectrum may sit in a plot as a non-main curve.
    const QList<sr::PlotSig> merged{ { { u"b"_s, u"c"_s }, u"b"_s, u"x"_s } };
    QCOMPARE(sr::focusPlotOf(merged, u"c"_s, 2), 0);
}

void TestSpectrumRow::focus_aClosedFocusedTabGivesWayToItsNeighbour()
{
    const QList<sr::PlotSig> plots{ { { u"a"_s }, u"a"_s, u"x"_s }, { { u"c"_s }, u"c"_s, u"x"_s } };
    QCOMPARE(sr::focusPlotOf(plots, u"b"_s, 1), 1);   // b closed: the one now at its place
    QCOMPARE(sr::focusPlotOf(plots, u"b"_s, 2), 1);   // the last one closed: the new last
    QCOMPARE(sr::focusPlotOf(plots, QString(), 5), 1);
    QCOMPARE(sr::focusPlotOf({}, u"a"_s, 3), 0);
}

void TestSpectrumRow::fit_totalColourIsNoKeptSpectrumsColour()
{
    // The fit total used to be orange (255, 140, 0), a hair from the first kept spectrum
    // (255, 158, 32) (#1026). On either plot it is now far from every colour a kept spectrum
    // takes, and from the live curve's blue.
    const auto distance = [](const std::array<int, 3> &a, const std::array<int, 3> &b) {
        int sum = 0;
        for (int i = 0; i < 3; ++i)
            sum += (a[i] - b[i]) * (a[i] - b[i]);
        return std::sqrt(double(sum));
    };
    const std::array<int, 3> oldTotal{ 255, 140, 0 };
    QVERIFY(distance(oldTotal, sr::kPinPalette[0]) < 40.0);   // the clash that was
    const std::array<int, 3> live{ 0, 170, 255 };
    for (const bool dark : { true, false }) {
        const std::array<int, 3> total = sr::fitTotalRgb(dark);
        for (const auto &pin : sr::kPinPalette) {
            QVERIFY(total != pin);
            QVERIFY(distance(total, pin) > 120.0);
        }
        QVERIFY(distance(total, live) > 120.0);
    }
    // It reads against its own plot: light ink on a dark plot, dark ink on a light one.
    QVERIFY(sr::fitTotalRgb(true)[0] > 200);
    QVERIFY(sr::fitTotalRgb(false)[0] < 60);
}

void TestSpectrumRow::tabTitles_changeOnlyWhenALabelOrUnitDoes()
{
    QList<sr::Curve> curves(2);
    curves[0].id = u"live"_s;
    curves[0].label = u"Probe (3, 4)"_s;
    curves[0].unit = u"Jy/beam"_s;
    curves[1].id = u"kept"_s;
    curves[1].label = u"Kept 1"_s;
    curves[1].unit = u"Jy/beam"_s;
    const QList<QList<int>> groups = sr::plotGroups(curves, sr::Mode::Tabs);
    const QStringList before = sr::tabTitles(curves, groups, sr::Mode::Tabs);
    QCOMPARE(before.size(), groups.size());
    // A hover moves the live curve's data, not its title: nothing to write to the tabs.
    QCOMPARE(sr::tabTitles(curves, groups, sr::Mode::Tabs), before);
    curves[0].label = u"Probe (5, 6)"_s;
    QVERIFY(sr::tabTitles(curves, groups, sr::Mode::Tabs) != before);
}
